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

#include "gtest_include.h"

#include <QString>
#include <QUrl>
#include <QDate>
#include <QTime>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QTemporaryDir>

#include "engine/recorderutils.h"

using namespace Qt::Literals::StringLiterals;

namespace {

const QDateTime kTimestamp(QDate(2026, 10, 31), QTime(17, 5, 9));

bool Touch(const QString &filename) {
  QFile file(filename);
  return file.open(QIODevice::WriteOnly);
}

}  // namespace

TEST(RecorderUtilsTest, RecordableSources) {

  EXPECT_TRUE(RecorderUtils::IsUrlRecordable(QUrl::fromLocalFile(u"/music/a.flac"_s), QUrl::fromLocalFile(u"/music/a.flac"_s)));
  EXPECT_TRUE(RecorderUtils::IsUrlRecordable(QUrl(u"cdda:///dev/sr0/3"_s), QUrl(u"cdda:///dev/sr0/3"_s)));
  EXPECT_TRUE(RecorderUtils::IsUrlRecordable(QUrl(u"subsonic://123"_s), QUrl(u"https://music.example.org/rest/stream?id=123"_s)));
  EXPECT_TRUE(RecorderUtils::IsUrlRecordable(QUrl(u"https://ice1.somafm.com/groovesalad-256-mp3"_s), QUrl(u"https://ice1.somafm.com/groovesalad-256-mp3"_s)));
  EXPECT_TRUE(RecorderUtils::IsUrlRecordable(QUrl(u"http://radio.example.org:8000/live"_s), QUrl()));

}

TEST(RecorderUtilsTest, ProtectedSourcesAreRefused) {

  // Spotify, by scheme and by host, including its CDNs.
  EXPECT_FALSE(RecorderUtils::IsUrlRecordable(QUrl(u"spotify:track:4uLU6hMCjMI75M1A2tKUQC"_s), QUrl(u"spotify:track:4uLU6hMCjMI75M1A2tKUQC"_s)));
  EXPECT_FALSE(RecorderUtils::IsUrlRecordable(QUrl(u"https://open.spotify.com/track/x"_s), QUrl()));
  EXPECT_FALSE(RecorderUtils::IsUrlRecordable(QUrl(u"https://audio-ak-spotify-com.akamaized.net/x"_s), QUrl(u"https://audio4-fa.scdn.co/audio/x"_s)));
  EXPECT_FALSE(RecorderUtils::IsUrlRecordable(QUrl(u"https://example.org/x"_s), QUrl(u"https://audio-fa.spotifycdn.com/x"_s)));

  // Tidal and Qobuz: the media URL has the service scheme, the stream URL points at the service's CDN.
  EXPECT_FALSE(RecorderUtils::IsUrlRecordable(QUrl(u"tidal:12345"_s), QUrl(u"https://sp-pr-cf.audio.tidal.com/x.flac"_s)));
  EXPECT_FALSE(RecorderUtils::IsUrlRecordable(QUrl(u"qobuz:12345"_s), QUrl(u"https://streaming-qobuz-std.akamaized.net/x"_s)));
  EXPECT_FALSE(RecorderUtils::IsUrlRecordable(QUrl(u"https://www.qobuz.com/x"_s), QUrl()));

  // A look-alike host is not the service.
  EXPECT_TRUE(RecorderUtils::IsUrlRecordable(QUrl(u"https://notspotify.com.example.org/x"_s), QUrl()));

  // Unknown schemes and invalid URLs are refused (allowlist).
  EXPECT_FALSE(RecorderUtils::IsUrlRecordable(QUrl(u"foo://bar"_s), QUrl()));
  EXPECT_FALSE(RecorderUtils::IsUrlRecordable(QUrl(), QUrl()));

}

TEST(RecorderUtilsTest, SanitizeReplacesForbiddenCharacters) {

  EXPECT_EQ(RecorderUtils::SanitizeFilenameComponent(u"AC/DC"_s), u"AC_DC"_s);
  EXPECT_EQ(RecorderUtils::SanitizeFilenameComponent(u"What? <Really>: \"yes\" | no * \\ ok"_s), u"What_ _Really__ _yes_ _ no _ _ ok"_s);
  EXPECT_EQ(RecorderUtils::SanitizeFilenameComponent(u"tab\there\nnewline"_s), u"tab here newline"_s);
  EXPECT_EQ(RecorderUtils::SanitizeFilenameComponent(u"  many    spaces  "_s), u"many spaces"_s);
  EXPECT_EQ(RecorderUtils::SanitizeFilenameComponent(u"Björk – Jóga"_s), u"Björk – Jóga"_s);

}

TEST(RecorderUtilsTest, SanitizeStripsDotsAndEmpty) {

  EXPECT_EQ(RecorderUtils::SanitizeFilenameComponent(u"..\\..\\Windows"_s), u"_.._Windows"_s);
  EXPECT_EQ(RecorderUtils::SanitizeFilenameComponent(u"../../etc/passwd"_s), u"_.._etc_passwd"_s);
  EXPECT_EQ(RecorderUtils::SanitizeFilenameComponent(u"Title..."_s), u"Title"_s);
  EXPECT_EQ(RecorderUtils::SanitizeFilenameComponent(u"...."_s), QString());
  EXPECT_EQ(RecorderUtils::SanitizeFilenameComponent(u"   "_s), QString());
  EXPECT_EQ(RecorderUtils::SanitizeFilenameComponent(QString()), QString());

}

TEST(RecorderUtilsTest, SanitizeGuardsReservedWindowsNames) {

  EXPECT_EQ(RecorderUtils::SanitizeFilenameComponent(u"CON"_s), u"_CON"_s);
  EXPECT_EQ(RecorderUtils::SanitizeFilenameComponent(u"nul"_s), u"_nul"_s);
  EXPECT_EQ(RecorderUtils::SanitizeFilenameComponent(u"com1"_s), u"_com1"_s);
  EXPECT_EQ(RecorderUtils::SanitizeFilenameComponent(u"LPT9.mix"_s), u"_LPT9.mix"_s);
  EXPECT_EQ(RecorderUtils::SanitizeFilenameComponent(u"Console"_s), u"Console"_s);
  EXPECT_EQ(RecorderUtils::SanitizeFilenameComponent(u"COM10"_s), u"COM10"_s);

}

TEST(RecorderUtilsTest, SanitizeTruncates) {

  const QString long_name(300, u'a');
  EXPECT_EQ(RecorderUtils::SanitizeFilenameComponent(long_name).length(), RecorderUtils::kMaxComponentLength);

  // Truncation must not leave half a surrogate pair (U+1F3B5 is two UTF-16 units).
  const QString note = QString::fromUcs4(U"\U0001F3B5");
  const QString emoji_name = QString(RecorderUtils::kMaxComponentLength - 1, u'b') + note;
  const QString truncated = RecorderUtils::SanitizeFilenameComponent(emoji_name);
  EXPECT_EQ(truncated, QString(RecorderUtils::kMaxComponentLength - 1, u'b'));

  // Truncation must not leave a trailing dot or space either.
  const QString dotted = QString(RecorderUtils::kMaxComponentLength - 1, u'c') + u". tail"_s;
  EXPECT_EQ(RecorderUtils::SanitizeFilenameComponent(dotted), QString(RecorderUtils::kMaxComponentLength - 1, u'c'));

}

TEST(RecorderUtilsTest, BaseFilename) {

  RecorderUtils::TrackInfo info;
  info.artist = u"Daft Punk"_s;
  info.title = u"One More Time"_s;
  EXPECT_EQ(RecorderUtils::BaseFilename(info, kTimestamp), u"Daft Punk - One More Time (2026-10-31 17-05-09)"_s);

  info.artist.clear();
  info.albumartist = u"Various: Artists"_s;
  EXPECT_EQ(RecorderUtils::BaseFilename(info, kTimestamp), u"Various_ Artists - One More Time (2026-10-31 17-05-09)"_s);

  RecorderUtils::TrackInfo empty;
  EXPECT_EQ(RecorderUtils::BaseFilename(empty, kTimestamp), u"Recording (2026-10-31 17-05-09)"_s);

  RecorderUtils::TrackInfo huge;
  huge.artist = QString(500, u'x');
  huge.title = QString(500, u'y');
  const QString name = RecorderUtils::BaseFilename(huge, kTimestamp);
  EXPECT_LE(name.length(), RecorderUtils::kMaxBaseFilenameLength);
  EXPECT_TRUE(name.endsWith(u" (2026-10-31 17-05-09)"_s));

}

TEST(RecorderUtilsTest, UniqueFilePath) {

  QTemporaryDir dir;
  ASSERT_TRUE(dir.isValid());

  const QString first = RecorderUtils::UniqueFilePath(dir.path(), u"Song"_s, u"flac"_s);
  EXPECT_EQ(first, QDir(dir.path()).filePath(u"Song.flac"_s));
  ASSERT_TRUE(Touch(first));

  const QString second = RecorderUtils::UniqueFilePath(dir.path(), u"Song"_s, u".flac"_s);
  EXPECT_EQ(second, QDir(dir.path()).filePath(u"Song (2).flac"_s));

  // A ".part" file of a recording in progress also reserves the name.
  ASSERT_TRUE(Touch(second + u".part"_s));
  EXPECT_EQ(RecorderUtils::UniqueFilePath(dir.path(), u"Song"_s, u"flac"_s), QDir(dir.path()).filePath(u"Song (3).flac"_s));

}

TEST(RecorderUtilsTest, DefaultDirectory) {

  const QString directory = RecorderUtils::DefaultDirectory();
  EXPECT_FALSE(directory.isEmpty());
  EXPECT_TRUE(directory.endsWith(u"Strawberry Recordings"_s));

}
