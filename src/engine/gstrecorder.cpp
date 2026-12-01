/*
 * Strawberry Music Player
 *
 * Strawberry is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 *
 * Strawberry is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with Strawberry.  If not, see <http://www.gnu.org/licenses/>.
 *
 */

#include "config.h"

#include <atomic>
#include <utility>

#include <glib.h>
#include <gst/gst.h>
#include <gst/app/gstappsrc.h>
#include <gst/audio/audio.h>

#include <QtGlobal>
#include <QObject>
#include <QMutex>
#include <QMutexLocker>
#include <QThreadPool>
#include <QByteArray>
#include <QString>
#include <QUrl>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QDateTime>

#include "core/logging.h"
#include "gstrecorder.h"
#include "recorderutils.h"

using namespace Qt::Literals::StringLiterals;

namespace {

constexpr char kFileExtension[] = "flac";
constexpr char kPartSuffix[] = ".part";

// If the encoder falls this far behind (slow or stalled disk), new audio is dropped instead of letting memory grow without bound. Playback is never blocked.
constexpr guint64 kMaxQueuedBytes = 64ULL * 1024ULL * 1024ULL;

// Recordings shorter than this (e.g. a track skipped right after it started) are discarded.
constexpr guint64 kMinimumDurationMsec = 1000;

// How long a file may take to drain and finalize after EOS before we give up and keep the ".part" file.
constexpr GstClockTime kFinalizeTimeout = 30 * GST_SECOND;

constexpr int kMaxTrackInfos = 8;
constexpr int kMaxDetachedPipelineIds = 32;

QByteArray LocationForFilesink(const QString &filename) {
#ifdef Q_OS_WIN32
  // filesink opens the file with g_fopen(), which expects UTF-8 on Windows.
  return QDir::toNativeSeparators(filename).toUtf8();
#else
  return QFile::encodeName(filename);
#endif
}

void AddStringTag(GstTagList *tags, const char *tag, const QString &value) {
  if (!value.isEmpty()) {
    gst_tag_list_add(tags, GST_TAG_MERGE_REPLACE, tag, value.toUtf8().constData(), nullptr);
  }
}

}  // namespace

struct GstRecorder::BusContext {
  QString filename;
  std::atomic<bool> failed{false};
};

struct GstRecorder::Segment {
  ~Segment() {
    if (pipeline) {
      gst_element_set_state(pipeline, GST_STATE_NULL);
      gst_object_unref(pipeline);
    }
    if (caps) gst_caps_unref(caps);
  }

  GstElement *pipeline = nullptr;
  GstElement *appsrc = nullptr;
  GstCaps *caps = nullptr;
  GstAudioInfo audio_info{};
  int pipeline_id = -1;
  quint64 stream_serial = 0;
  QString filename;
  QString part_filename;
  guint64 frames = 0;
  guint64 dropped_buffers = 0;
  SharedPtr<BusContext> bus_context;
};

GstRecorder::GstRecorder(QObject *parent)
    : QObject(parent),
      enabled_(false),
      directory_(RecorderUtils::DefaultDirectory()),
      failed_stream_(-1, 0),
      blocked_stream_(-1, 0),
      shutting_down_(false) {

  // One worker is enough and keeps finalizations (and therefore the order of the finished signals) sequential.
  finalize_threadpool_.setMaxThreadCount(1);

}

GstRecorder::~GstRecorder() {
  Shutdown();
}

void GstRecorder::SetEnabled(const bool enabled) {

  {
    QMutexLocker l(&mutex_);
    if (shutting_down_ && enabled) return;
    if (enabled_.load() == enabled) return;
    enabled_ = enabled;
    failed_stream_ = StreamKey(-1, 0);
    blocked_stream_ = StreamKey(-1, 0);
    if (!enabled) FinalizeSegmentLocked();
  }

  qLog(Debug) << "Recording" << (enabled ? "enabled" : "disabled");

  Q_EMIT EnabledChanged(enabled);

}

void GstRecorder::SetDirectory(const QString &directory) {

  QMutexLocker l(&mutex_);
  directory_ = directory.isEmpty() ? RecorderUtils::DefaultDirectory() : directory;

}

QString GstRecorder::directory() const {

  QMutexLocker l(&mutex_);
  return directory_;

}

void GstRecorder::SetTrackInfo(const QUrl &media_url, const RecorderUtils::TrackInfo &track_info) {

  QMutexLocker l(&mutex_);
  for (qsizetype i = 0; i < track_infos_.count(); ++i) {
    if (track_infos_[i].first == media_url) {
      track_infos_.removeAt(i);
      break;
    }
  }
  track_infos_ << qMakePair(media_url, track_info);
  while (track_infos_.count() > kMaxTrackInfos) track_infos_.removeFirst();

}

void GstRecorder::DetachPipeline(const int pipeline_id) {

  QMutexLocker l(&mutex_);
  if (!detached_pipeline_ids_.contains(pipeline_id)) {
    detached_pipeline_ids_ << pipeline_id;
    while (detached_pipeline_ids_.count() > kMaxDetachedPipelineIds) detached_pipeline_ids_.removeFirst();
  }
  if (segment_ && segment_->pipeline_id == pipeline_id) {
    FinalizeSegmentLocked();
  }

}

void GstRecorder::Shutdown() {

  {
    QMutexLocker l(&mutex_);
    shutting_down_ = true;
    enabled_ = false;
    FinalizeSegmentLocked();
  }

  // The finalize timeout bounds this, so a broken disk can't hang the application on exit forever.
  finalize_threadpool_.waitForDone();

}

void GstRecorder::PushBlocked(const int pipeline_id, const quint64 stream_serial, const QUrl &media_url) {

  if (!enabled_.load()) return;

  const StreamKey key(pipeline_id, stream_serial);
  {
    QMutexLocker l(&mutex_);
    if (!enabled_.load() || detached_pipeline_ids_.contains(pipeline_id)) return;
    if (segment_) FinalizeSegmentLocked();
    if (blocked_stream_ == key) return;
    blocked_stream_ = key;
  }

  qLog(Info) << "Not recording" << media_url << "because this source can't be recorded";

  Q_EMIT RecordingBlocked(tr("Recording is paused: Spotify, Tidal and Qobuz streams can't be saved to disk. Recording continues automatically with the next recordable track."));

}

void GstRecorder::PushBuffer(const int pipeline_id, const quint64 stream_serial, const QUrl &media_url, GstCaps *caps, GstBuffer *buffer) {

  if (!enabled_.load() || !caps || !buffer) return;

  QString error;
  {
    QMutexLocker l(&mutex_);

    if (!enabled_.load() || detached_pipeline_ids_.contains(pipeline_id)) return;

    const StreamKey key(pipeline_id, stream_serial);

    // A new track, a new pipeline or a format change (e.g. a different sample rate mid-stream, which FLAC can't express) starts a new file.
    if (segment_ && (segment_->pipeline_id != pipeline_id || segment_->stream_serial != stream_serial || !gst_caps_is_equal(segment_->caps, caps))) {
      FinalizeSegmentLocked();
    }

    // The encoder pipeline posted an error (e.g. the disk is full): stop recording instead of silently losing audio.
    if (segment_ && segment_->bus_context->failed.load()) {
      error = tr("Recording to \"%1\" failed and has been stopped.").arg(QDir::toNativeSeparators(segment_->part_filename));
      enabled_ = false;
      FinalizeSegmentLocked();
    }
    else {
      if (!segment_) {
        if (failed_stream_ == key) return;  // Already failed for this track, don't retry for every buffer.
        if (!OpenSegmentLocked(pipeline_id, stream_serial, media_url, caps)) {
          failed_stream_ = key;
          return;
        }
      }

      Segment *segment = &*segment_;
      const gsize size = gst_buffer_get_size(buffer);
      const guint64 frames = static_cast<guint64>(size) / static_cast<guint64>(GST_AUDIO_INFO_BPF(&segment->audio_info));
      if (frames == 0) return;

      if (gst_app_src_get_current_level_bytes(GST_APP_SRC(segment->appsrc)) > kMaxQueuedBytes) {
        if (segment->dropped_buffers++ == 0) {
          qLog(Warning) << "Recorder can't keep up writing" << segment->part_filename << "- dropping audio";
        }
        return;
      }

      // Shallow copy: shares the audio memory with the playback buffer, so this costs no sample copy.
      // The timestamps are rewritten to be continuous from zero, so seeks and gapless offsets in the playback pipeline don't confuse the encoder.
      GstBuffer *copy = gst_buffer_copy(buffer);
      const gint rate = GST_AUDIO_INFO_RATE(&segment->audio_info);
      const GstClockTime pts = gst_util_uint64_scale_int(segment->frames, GST_SECOND, rate);
      const GstClockTime end = gst_util_uint64_scale_int(segment->frames + frames, GST_SECOND, rate);
      GST_BUFFER_PTS(copy) = pts;
      GST_BUFFER_DTS(copy) = GST_CLOCK_TIME_NONE;
      GST_BUFFER_DURATION(copy) = end - pts;
      GST_BUFFER_OFFSET(copy) = segment->frames;
      GST_BUFFER_OFFSET_END(copy) = segment->frames + frames;
      segment->frames += frames;

      const GstFlowReturn flow = gst_app_src_push_buffer(GST_APP_SRC(segment->appsrc), copy);  // Takes ownership of copy.
      if (flow != GST_FLOW_OK) {
        qLog(Error) << "Recorder failed to push audio for" << segment->part_filename << gst_flow_get_name(flow);
        segment->bus_context->failed = true;
      }
    }
  }

  if (!error.isEmpty()) {
    qLog(Error) << error;
    Q_EMIT EnabledChanged(false);
    Q_EMIT RecordingError(error);
  }

}

bool GstRecorder::OpenSegmentLocked(const int pipeline_id, const quint64 stream_serial, const QUrl &media_url, GstCaps *caps) {

  GstAudioInfo audio_info;
  if (!gst_audio_info_from_caps(&audio_info, caps) || GST_AUDIO_INFO_BPF(&audio_info) <= 0 || GST_AUDIO_INFO_RATE(&audio_info) <= 0) {
    qLog(Error) << "Recorder can't handle audio format" << QString::fromUtf8(gst_caps_to_string(caps));
    return false;
  }

  QDir dir(directory_);
  if (!dir.mkpath(u"."_s)) {
    const QString error = tr("Could not create the recording folder \"%1\".").arg(QDir::toNativeSeparators(directory_));
    qLog(Error) << error;
    Q_EMIT RecordingError(error);
    return false;
  }

  RecorderUtils::TrackInfo track_info;
  bool have_track_info = false;
  for (qsizetype i = track_infos_.count() - 1; i >= 0; --i) {
    if (track_infos_[i].first == media_url) {
      track_info = track_infos_[i].second;
      have_track_info = true;
      break;
    }
  }
  if (!have_track_info && media_url.isLocalFile()) {
    track_info.title = QFileInfo(media_url.toLocalFile()).completeBaseName();
  }

  SegmentPtr segment = std::make_shared<Segment>();
  segment->pipeline_id = pipeline_id;
  segment->stream_serial = stream_serial;
  segment->audio_info = audio_info;
  segment->caps = gst_caps_ref(caps);
  segment->filename = RecorderUtils::UniqueFilePath(directory_, RecorderUtils::BaseFilename(track_info, QDateTime::currentDateTime()), QLatin1String(kFileExtension));
  segment->part_filename = segment->filename + QLatin1String(kPartSuffix);

  segment->pipeline = gst_pipeline_new("recorder");
  GstElement *appsrc = gst_element_factory_make("appsrc", "recorder_src");
  GstElement *convert = gst_element_factory_make("audioconvert", "recorder_convert");
  GstElement *encoder = gst_element_factory_make("flacenc", "recorder_encoder");
  GstElement *filesink = gst_element_factory_make("filesink", "recorder_sink");
  if (!segment->pipeline || !appsrc || !convert || !encoder || !filesink) {
    for (GstElement *element : {appsrc, convert, encoder, filesink}) {
      if (element) gst_object_unref(element);
    }
    const QString error = tr("Recording needs the GStreamer elements appsrc, audioconvert, flacenc and filesink. Check that the GStreamer \"good\" plugins are installed.");
    qLog(Error) << error;
    Q_EMIT RecordingError(error);
    return false;
  }

  gst_bin_add_many(GST_BIN(segment->pipeline), appsrc, convert, encoder, filesink, nullptr);
  if (!gst_element_link_many(appsrc, convert, encoder, filesink, nullptr)) {
    qLog(Error) << "Failed to link recorder elements";
    return false;
  }
  segment->appsrc = appsrc;

  g_object_set(G_OBJECT(appsrc), "caps", caps, "format", GST_FORMAT_TIME, "is-live", FALSE, "block", FALSE, "max-bytes", static_cast<guint64>(0), nullptr);
  g_object_set(G_OBJECT(filesink), "location", LocationForFilesink(segment->part_filename).constData(), nullptr);

  // FLAC writes its Vorbis comments in the header, so the tags must be set before the first buffer.
  GstTagList *tags = gst_tag_list_new_empty();
  AddStringTag(tags, GST_TAG_TITLE, track_info.title);
  AddStringTag(tags, GST_TAG_ARTIST, track_info.artist);
  AddStringTag(tags, GST_TAG_ALBUM_ARTIST, track_info.albumartist);
  AddStringTag(tags, GST_TAG_ALBUM, track_info.album);
  AddStringTag(tags, GST_TAG_GENRE, track_info.genre);
  if (track_info.track > 0) gst_tag_list_add(tags, GST_TAG_MERGE_REPLACE, GST_TAG_TRACK_NUMBER, static_cast<guint>(track_info.track), nullptr);
  if (track_info.disc > 0) gst_tag_list_add(tags, GST_TAG_MERGE_REPLACE, GST_TAG_ALBUM_VOLUME_NUMBER, static_cast<guint>(track_info.disc), nullptr);
  if (track_info.year > 0) {
    GstDateTime *date_time = gst_date_time_new_y(track_info.year);
    if (date_time) {
      gst_tag_list_add(tags, GST_TAG_MERGE_REPLACE, GST_TAG_DATE_TIME, date_time, nullptr);
      gst_date_time_unref(date_time);
    }
  }
  AddStringTag(tags, GST_TAG_COMMENT, u"Recorded with Strawberry"_s);
  if (GST_IS_TAG_SETTER(encoder)) {
    gst_tag_setter_merge_tags(GST_TAG_SETTER(encoder), tags, GST_TAG_MERGE_REPLACE);
  }
  gst_tag_list_unref(tags);

  segment->bus_context = std::make_shared<BusContext>();
  segment->bus_context->filename = segment->part_filename;
  {
    GstBus *bus = gst_element_get_bus(segment->pipeline);
    gst_bus_set_sync_handler(bus, BusSyncCallback, new SharedPtr<BusContext>(segment->bus_context), BusContextDestroy);
    gst_object_unref(bus);
  }

  if (gst_element_set_state(segment->pipeline, GST_STATE_PLAYING) == GST_STATE_CHANGE_FAILURE) {
    gst_element_set_state(segment->pipeline, GST_STATE_NULL);
    QFile::remove(segment->part_filename);
    const QString error = tr("Could not start recording to \"%1\".").arg(QDir::toNativeSeparators(segment->part_filename));
    qLog(Error) << error;
    Q_EMIT RecordingError(error);
    return false;
  }

  qLog(Info) << "Recording to" << segment->part_filename;

  segment_ = segment;

  Q_EMIT RecordingStarted(segment->filename);

  return true;

}

void GstRecorder::FinalizeSegmentLocked() {

  if (!segment_) return;

  SegmentPtr segment = std::move(segment_);
  segment_.reset();

  // Signal EOS right away so no buffer pushed after this point can end up in the file, then wait for the drain on the worker thread.
  gst_app_src_end_of_stream(GST_APP_SRC(segment->appsrc));

  finalize_threadpool_.start([this, segment]() { FinalizeSegment(segment); });

}

void GstRecorder::FinalizeSegment(SegmentPtr segment) {

  GstBus *bus = gst_element_get_bus(segment->pipeline);
  GstMessage *msg = gst_bus_timed_pop_filtered(bus, kFinalizeTimeout, static_cast<GstMessageType>(GST_MESSAGE_EOS | GST_MESSAGE_ERROR));
  gst_object_unref(bus);

  const bool eos = msg && GST_MESSAGE_TYPE(msg) == GST_MESSAGE_EOS;
  const bool timed_out = !msg;
  if (msg) gst_message_unref(msg);

  // Going to NULL closes the file. flacenc has already rewritten the STREAMINFO header (total samples, MD5) when it handled EOS.
  gst_element_set_state(segment->pipeline, GST_STATE_NULL);

  const bool failed = !eos || segment->bus_context->failed.load();
  const guint64 duration_msec = gst_util_uint64_scale_int(segment->frames, 1000, GST_AUDIO_INFO_RATE(&segment->audio_info));

  if (failed) {
    const QString error = timed_out ? tr("Recording \"%1\" did not finish in time; the incomplete file was kept.").arg(QDir::toNativeSeparators(segment->part_filename)) : tr("Recording \"%1\" failed; the incomplete file was kept.").arg(QDir::toNativeSeparators(segment->part_filename));
    qLog(Error) << error;
    Q_EMIT RecordingError(error);
    return;
  }

  if (duration_msec < kMinimumDurationMsec) {
    qLog(Debug) << "Discarding" << duration_msec << "ms recording" << segment->part_filename;
    QFile::remove(segment->part_filename);
    return;
  }

  QString filename = segment->filename;
  if (QFile::exists(filename)) {
    // Someone created a file with our name meanwhile; don't overwrite it.
    const QFileInfo fileinfo(filename);
    filename = RecorderUtils::UniqueFilePath(fileinfo.absolutePath(), fileinfo.completeBaseName(), fileinfo.suffix());
  }

  if (!QFile::rename(segment->part_filename, filename)) {
    const QString error = tr("Could not rename \"%1\" to \"%2\".").arg(QDir::toNativeSeparators(segment->part_filename), QDir::toNativeSeparators(filename));
    qLog(Error) << error;
    Q_EMIT RecordingError(error);
    return;
  }

  if (segment->dropped_buffers > 0) {
    qLog(Warning) << "Recording" << filename << "is missing" << segment->dropped_buffers << "buffers because the disk was too slow";
  }

  qLog(Info) << "Finished recording" << filename << duration_msec << "ms";

  Q_EMIT RecordingFinished(filename);

}

GstBusSyncReply GstRecorder::BusSyncCallback(GstBus *bus, GstMessage *msg, gpointer data) {

  Q_UNUSED(bus)

  const SharedPtr<BusContext> &context = *reinterpret_cast<SharedPtr<BusContext>*>(data);

  switch (GST_MESSAGE_TYPE(msg)) {
    case GST_MESSAGE_EOS:
      // Keep it for FinalizeSegment(), which pops it from the bus.
      return GST_BUS_PASS;
    case GST_MESSAGE_ERROR:{
      GError *error = nullptr;
      gchar *debugs = nullptr;
      gst_message_parse_error(msg, &error, &debugs);
      qLog(Error) << "Recorder error for" << context->filename << (error ? QString::fromUtf8(error->message) : QString()) << (debugs ? QString::fromUtf8(debugs) : QString());
      if (error) g_error_free(error);
      if (debugs) g_free(debugs);
      context->failed = true;
      return GST_BUS_PASS;
    }
    default:
      // Nobody watches this bus while recording, so drop everything else instead of letting it queue up.
      return GST_BUS_DROP;
  }

}

void GstRecorder::BusContextDestroy(gpointer data) {
  delete reinterpret_cast<SharedPtr<BusContext>*>(data);
}
