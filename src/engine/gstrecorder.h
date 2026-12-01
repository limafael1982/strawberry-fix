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

#ifndef GSTRECORDER_H
#define GSTRECORDER_H

#include "config.h"

#include <atomic>

#include <gst/gst.h>

#include <QtGlobal>
#include <QObject>
#include <QMutex>
#include <QThreadPool>
#include <QList>
#include <QPair>
#include <QString>
#include <QUrl>

#include "includes/shared_ptr.h"
#include "recorderutils.h"

// Writes the audio that is being played to FLAC files, one file per track, while playback continues.
//
// GstEnginePipeline taps the decoded PCM right after the audio queue's converter (before ReplayGain, EBU R 128, equalizer, balance, volume and fading, so the recording is unaffected by those) and hands each buffer to PushBuffer().
// The recorder runs its own small pipeline per file: appsrc ! audioconvert ! flacenc ! filesink.
// That keeps the playback pipeline unchanged and lets a file be finalized (EOS drained, FLAC STREAMINFO rewritten, file renamed from ".part") on a worker thread without stalling playback.
//
// PushBuffer() and PushBlocked() are called from GStreamer streaming threads; everything else from the main thread. Signals may be emitted from any thread.
class GstRecorder : public QObject {
  Q_OBJECT

 public:
  explicit GstRecorder(QObject *parent = nullptr);
  ~GstRecorder() override;

  void SetEnabled(const bool enabled);
  bool enabled() const { return enabled_.load(); }

  void SetDirectory(const QString &directory);
  QString directory() const;

  // Called by the player before a URL is handed to the engine, so the file for that track can be named and tagged when its audio arrives.
  void SetTrackInfo(const QUrl &media_url, const RecorderUtils::TrackInfo &track_info);

  // The pipeline is being stopped, faded out or destroyed: finalize its file and ignore anything it still pushes.
  void DetachPipeline(const int pipeline_id);

  // Finalizes the current file and waits for all pending finalizations to complete.
  void Shutdown();

  // Streaming thread. Does not take ownership of caps or buffer.
  void PushBuffer(const int pipeline_id, const quint64 stream_serial, const QUrl &media_url, GstCaps *caps, GstBuffer *buffer);

  // Streaming thread. The current stream must not be recorded (for example Spotify).
  void PushBlocked(const int pipeline_id, const quint64 stream_serial, const QUrl &media_url);

 Q_SIGNALS:
  void EnabledChanged(const bool enabled);
  void RecordingStarted(const QString &filename);
  void RecordingFinished(const QString &filename);
  void RecordingBlocked(const QString &message);
  void RecordingError(const QString &message);

 private:
  struct BusContext;
  struct Segment;
  using SegmentPtr = SharedPtr<Segment>;

  using StreamKey = QPair<int, quint64>;

  bool OpenSegmentLocked(const int pipeline_id, const quint64 stream_serial, const QUrl &media_url, GstCaps *caps);
  void FinalizeSegmentLocked();
  void FinalizeSegment(SegmentPtr segment);
  void ReportErrorAndDisable(const QString &message);

  static GstBusSyncReply BusSyncCallback(GstBus *bus, GstMessage *msg, gpointer data);
  static void BusContextDestroy(gpointer data);

 private:
  std::atomic<bool> enabled_;

  mutable QMutex mutex_;
  QString directory_;
  QList<QPair<QUrl, RecorderUtils::TrackInfo>> track_infos_;
  QList<int> detached_pipeline_ids_;
  SegmentPtr segment_;
  StreamKey failed_stream_;
  StreamKey blocked_stream_;
  bool shutting_down_;

  QThreadPool finalize_threadpool_;
};

#endif  // GSTRECORDER_H
