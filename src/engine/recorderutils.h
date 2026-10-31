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

#ifndef RECORDERUTILS_H
#define RECORDERUTILS_H

#include <QtGlobal>
#include <QString>
#include <QUrl>
#include <QDateTime>

// Helpers for GstRecorder that do not depend on GStreamer, so they can be unit tested on their own.
namespace RecorderUtils {

// Maximum length of a single sanitized name component, in UTF-16 code units.
constexpr qsizetype kMaxComponentLength = 80;

// Maximum length of the generated base filename (without directory and extension), in UTF-16 code units.
// Together with a normal music folder this keeps the full path well below the classic 260 character Windows limit.
constexpr qsizetype kMaxBaseFilenameLength = 160;

// Metadata for the track being recorded, used for the filename and the FLAC Vorbis comments.
struct TrackInfo {
  QString title;
  QString artist;
  QString albumartist;
  QString album;
  QString genre;
  int track = -1;
  int disc = -1;
  int year = -1;
};

// The default output folder: "<Music folder>/Strawberry Recordings".
QString DefaultDirectory();

// Returns true if audio from this track may be written to disk.
// This is an allowlist: local files, CDs, Subsonic and plain internet radio/HTTP streams are allowed.
// Spotify, Tidal and Qobuz are refused, both by scheme and by streaming host, and so is anything with an unknown scheme.
// Spotify audio is only playable because the plugin decrypts a DRM protected stream, so saving it would bypass that protection, and the subscription services' terms only allow streaming.
bool IsUrlRecordable(const QUrl &media_url, const QUrl &stream_url);

// Makes a single file name component safe on Windows, macOS and Linux.
// Removes control characters, replaces <>:"/\|?* with '_', collapses whitespace, strips leading and trailing dots and spaces, guards reserved Windows device names (CON, NUL, COM1, ...) and truncates to max_length.
// Returns an empty string if nothing usable is left.
QString SanitizeFilenameComponent(const QString &name, const qsizetype max_length = kMaxComponentLength);

// Builds "Artist - Title (yyyy-MM-dd HH-mm-ss)" from the track info, falling back to "Recording" when there are no tags.
QString BaseFilename(const TrackInfo &info, const QDateTime &timestamp);

// Returns "<directory>/<basename>.<extension>", adding " (2)", " (3)", ... when that file, or its ".part" temporary file, already exists.
QString UniqueFilePath(const QString &directory, const QString &basename, const QString &extension);

}  // namespace RecorderUtils

#endif  // RECORDERUTILS_H
