/*
 * Strawberry Music Player
 * Copyright 2022-2025, Jonas Kvinge <jonas@jkvinge.net>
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

#ifndef SPOTIFYBASEREQUEST_H
#define SPOTIFYBASEREQUEST_H

#include "config.h"

#include <QString>

#include "includes/shared_ptr.h"
#include "core/jsonbaserequest.h"

class QNetworkReply;
class NetworkAccessManager;
class SpotifyService;

class SpotifyBaseRequest : public JsonBaseRequest {
  Q_OBJECT

 public:
  explicit SpotifyBaseRequest(SpotifyService *service, const SharedPtr<NetworkAccessManager> network, QObject *parent = nullptr);

  enum class Type {
    None,
    FavouriteArtists,
    FavouriteAlbums,
    FavouriteSongs,
    SearchArtists,
    SearchAlbums,
    SearchSongs,
    SearchPlaylists,
    StreamURL,
  };

  void set_use_search_credentials(const bool use_search_credentials) { use_search_credentials_ = use_search_credentials; }
  void set_use_search_user(const bool use_search_user) { use_search_user_ = use_search_user; }

 protected:
  QString service_name() const override;
  bool authentication_required() const override;
  bool authenticated() const override;
  bool use_authorization_header() const override;
  QByteArray authorization_header() const override;

  QNetworkReply *CreateRequest(const QString &ressource_name, const ParamList &params_provided);
  bool rate_limited() const { return rate_limited_; }
  int last_http_status() const { return last_http_status_; }
  JsonObjectResult ParseJsonObject(QNetworkReply *reply);

 protected:
  SpotifyService *service_;
  bool use_search_credentials_;
  bool use_search_user_;
  bool rate_limited_;
  int last_http_status_;
};

#endif  // SPOTIFYBASEREQUEST_H
