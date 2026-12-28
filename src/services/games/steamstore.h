// SPDX-License-Identifier: MIT
// Copyright (c) 2024-2026 Mateus Cruz
// See LICENSE file for details

#pragma once

#include <QByteArray>
#include <QSize>
#include <QString>

// Finding a game on Steam by name, and the public art Steam keeps per appid.
namespace SteamStore {

// The title without an edition tail ("… - Complete Edition", "GOTY"): Steam's
// search finds nothing for the long form, and renames editions freely.
QString searchTerm(const QString &title);

// store.steampowered.com/api/storesearch → the app whose name is the title
// once both drop their edition words. Never the first hit blindly: that is
// as often a soundtrack or a DLC. 0 when nothing matches.
int bestAppId(const QByteArray &searchJson, const QString &title);

// A game's library art as image://steamart/<kind>/<appid>, for the steamart
// provider: newer games only have it under hashed paths the store API names.
QString heroUrl(int appId);   // library_hero.jpg, composed to sit behind the logo
QString logoUrl(int appId);

// IStoreBrowseService/GetItems for one app, with its asset paths. No key needed.
QString storeItemsUrl(int appId);
// The full URL of an asset from that answer: kind "hero", "logo" or "poster"
// (the 600x900 library capsule). Empty when
// the game has no such art (many have no logo) or the answer is not one.
QString assetUrl(const QByteArray &storeItemsJson, const QString &kind);
// What a game page shows when IGDB has no record of the game (adult games,
// small releases): from the same GetItems answer.
struct StoreDetails {
    QString name;
    QString description;
    int year = 0;
    QString posterUrl;
};
StoreDetails details(const QByteArray &storeItemsJson);

// The size to keep that art at for a picture asked for at `asked`: enough to
// cover it, never larger than the file. A side left at 0 follows the other.
QSize artSize(const QSize &file, const QSize &asked);

// The old unhashed path, for when the store answer could not be had at all.
QString legacyArtUrl(int appId, const QString &kind);

} // namespace SteamStore
