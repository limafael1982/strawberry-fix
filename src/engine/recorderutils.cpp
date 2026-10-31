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

#include <QtGlobal>
#include <QString>
#include <QStringList>
#include <QChar>
#include <QUrl>
#include <QDir>
#include <QFile>
#include <QDateTime>
#include <QStandardPaths>

#include "recorderutils.h"

using namespace Qt::Literals::StringLiterals;

namespace RecorderUtils {

namespace {

// Schemes we know how to classify and that are not tied to a protected streaming service.
// http(s)/rtsp/mms cover internet radio (including SomaFM, Radio Paradise and Radio-Browser), as long as the host isn't one of the blocked services below.
bool IsAllowedScheme(const QString &scheme) {
  return scheme == "file"_L1 || scheme == "cdda"_L1 || scheme == "subsonic"_L1 || scheme == "http"_L1 || scheme == "https"_L1 || scheme == "rtsp"_L1 || scheme == "mms"_L1 || scheme == "mmsh"_L1 || scheme == "spotify"_L1;
}

bool IsBlockedScheme(const QString &scheme) {
  return scheme == "tidal"_L1 || scheme == "qobuz"_L1;
}

bool HostMatches(const QString &host, const QString &domain) {
  return host == domain || host.endsWith(u'.' + domain);
}

// Hosts of the subscription streaming services and their CDNs.
// Mirrors the host checks in Song::SourceFromURL(), plus the Spotify CDN domains.
bool IsBlockedHost(const QString &host) {
  static const QStringList kBlockedDomains = QStringList()  << u"scdn.co"_s << u"tidal.com"_s << u"tidalhifi.com"_s << u"qobuz.com"_s;
  for (const QString &domain : kBlockedDomains) {
    if (HostMatches(host, domain)) return true;
  }
  return false;
}

bool IsBlockedUrl(const QUrl &url) {
  if (url.isEmpty()) return false;
  const QString scheme = url.scheme().toLower();
  if (IsBlockedScheme(scheme)) return true;
  return IsBlockedHost(url.host().toLower());
}

bool IsReservedWindowsName(const QString &name) {

  // Windows treats these as devices regardless of extension, so "CON.flac" and "nul - x.flac" style stems are checked on the part before the first dot, trimmed.
  QString stem = name;
  const qsizetype dot = stem.indexOf(u'.');
  if (dot >= 0) stem.truncate(dot);
  stem = stem.trimmed().toUpper();

  if (stem == "CON"_L1 || stem == "PRN"_L1 || stem == "AUX"_L1 || stem == "NUL"_L1 || stem == "CONIN$"_L1 || stem == "CONOUT$"_L1) return true;
  if (stem.length() == 4 && (stem.startsWith("COM"_L1) || stem.startsWith("LPT"_L1))) {
    const QChar c = stem.at(3);
    // COM0/LPT0 are reserved too since Windows 11; superscript digits are also device names.
    if ((c >= u'0' && c <= u'9') || c == QChar(0x00B9) || c == QChar(0x00B2) || c == QChar(0x00B3)) return true;
  }

  return false;

}

void TrimDotsAndSpaces(QString &s) {
  while (!s.isEmpty() && (s.endsWith(u' ') || s.endsWith(u'.'))) s.chop(1);
  while (!s.isEmpty() && (s.startsWith(u' ') || s.startsWith(u'.'))) s.remove(0, 1);
}

}  // namespace

QString DefaultDirectory() {

  QString music = QStandardPaths::writableLocation(QStandardPaths::MusicLocation);
  if (music.isEmpty()) {
    music = QDir(QStandardPaths::writableLocation(QStandardPaths::HomeLocation)).filePath(u"Music"_s);
  }

  return QDir(music).filePath(u"Strawberry Recordings"_s);

}

bool IsUrlRecordable(const QUrl &media_url, const QUrl &stream_url) {

  if (!media_url.isValid() || media_url.isEmpty()) return false;
  if (IsBlockedUrl(media_url) || IsBlockedUrl(stream_url)) return false;

  return IsAllowedScheme(media_url.scheme().toLower());

}

QString SanitizeFilenameComponent(const QString &name, const qsizetype max_length) {

  QString result;
  result.reserve(name.length());

  bool last_was_space = false;
  for (const QChar c : name) {
    const char16_t u = c.unicode();
    if (u < 0x20 || u == 0x7F || (u >= 0x80 && u < 0xA0)) {
      // Control characters are never valid on Windows; treat them as whitespace so words don't run together.
      if (!last_was_space && !result.isEmpty()) result.append(u' ');
      last_was_space = true;
      continue;
    }
    if (c.isSpace()) {
      if (!last_was_space && !result.isEmpty()) result.append(u' ');
      last_was_space = true;
      continue;
    }
    switch (u) {
      case u'<':
      case u'>':
      case u':':
      case u'"':
      case u'/':
      case u'\\':
      case u'|':
      case u'?':
      case u'*':
        result.append(u'_');
        break;
      default:
        result.append(c);
        break;
    }
    last_was_space = false;
  }

  TrimDotsAndSpaces(result);

  if (max_length > 0 && result.length() > max_length) {
    qsizetype length = max_length;
    // Don't cut a surrogate pair in half.
    if (result.at(length - 1).isHighSurrogate()) --length;
    result.truncate(length);
    TrimDotsAndSpaces(result);
  }

  if (!result.isEmpty() && IsReservedWindowsName(result)) {
    result.prepend(u'_');
  }

  return result;

}

QString BaseFilename(const TrackInfo &info, const QDateTime &timestamp) {

  QString artist = SanitizeFilenameComponent(info.artist);
  if (artist.isEmpty()) artist = SanitizeFilenameComponent(info.albumartist);
  const QString title = SanitizeFilenameComponent(info.title);

  QString name;
  if (!artist.isEmpty() && !title.isEmpty()) {
    name = artist + " - "_L1 + title;
  }
  else if (!title.isEmpty()) {
    name = title;
  }
  else if (!artist.isEmpty()) {
    name = artist;
  }
  else {
    name = u"Recording"_s;
  }

  // Colons are not allowed on Windows, so the time uses dashes.
  const QString suffix = " ("_L1 + timestamp.toString(u"yyyy-MM-dd HH-mm-ss"_s) + u')';

  const qsizetype max_name_length = kMaxBaseFilenameLength - suffix.length();
  if (name.length() > max_name_length) {
    name = SanitizeFilenameComponent(name, max_name_length);
  }

  return name + suffix;

}

QString UniqueFilePath(const QString &directory, const QString &basename, const QString &extension) {

  const QDir dir(directory);
  const QString ext = extension.startsWith(u'.') ? extension.mid(1) : extension;

  for (int i = 1; i < 10000; ++i) {
    const QString candidate_name = (i == 1 ? basename : basename + " ("_L1 + QString::number(i) + u')') + u'.' + ext;
    const QString candidate = dir.filePath(candidate_name);
    if (!QFile::exists(candidate) && !QFile::exists(candidate + ".part"_L1)) {
      return candidate;
    }
  }

  // Practically unreachable; make the name unique with the current time in milliseconds instead.
  return dir.filePath(basename + u' ' + QString::number(QDateTime::currentMSecsSinceEpoch()) + u'.' + ext);

}

}  // namespace RecorderUtils
