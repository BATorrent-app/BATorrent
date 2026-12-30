// SPDX-License-Identifier: MIT
// Copyright (c) 2024-2026 Mateus Cruz
// See LICENSE file for details

#pragma once

#include <QByteArray>
#include <QJsonArray>
#include <QJsonObject>
#include <QList>
#include <QString>
#include <QVariantList>
#include <QVariantMap>

// Pure IGDB response → poster-card mapping (no network).
namespace IgdbParse {

// IGDB has no free flag: drop obvious F2P / live-service / MMO titles that
// dominate popularity lists but aren't torrentable. Substrings stay specific
// enough not to wipe paid franchise entries (e.g. "warzone" ≠ "call of duty").
bool isFreeLiveService(const QString &name);

QList<QJsonObject> objectsFromArray(const QJsonArray &arr);
QList<QJsonObject> objectsFromJson(const QByteArray &jsonArray);

// Cover required, de-duped by title, capped. Rating is IGDB /10 → 0..10 scale.
QVariantList gameCards(const QList<QJsonObject> &objs, int cap);
QVariantList gameCardsFromJson(const QByteArray &jsonArray, int cap);

// /games search → title-search cards (cover + stills, total_rating /10).
// Leaves out what only exists inside another game (see isAddOn).
QVariantList titleSearchRows(const QByteArray &jsonArray);

// IGDB game_type: DLC, episode, pack, update. Remakes, remasters, ports,
// expansions and records that name no type are games.
inline bool isAddOn(int gameType) { return gameType == 1 || gameType == 6 || gameType == 13 || gameType == 14; }

// Steam appid from a game's external_games (0 when IGDB has no Steam record).
int steamAppId(const QJsonObject &game);
// /games lookup for one game by name → the best record as a title row plus
// steamAppId, and steamHero/steamLogo CDN urls when it has one. IGDB's search
// ranks fan ports and mods named exactly like the game (an unofficial "Hollow
// Knight" for the Vita) above it, so the pick is: the name itself with a Steam
// record, then the name itself, then anything on Steam, then the first named
// record. Cover is not required: the page can stand on art alone.
QVariantMap gameDetails(const QByteArray &jsonArray, const QString &wantedName = QString());

// popularity_types: prefer Global Top Sellers → Want to Play → Playing → fallback.
int pickHypeTypeId(const QByteArray &popularityTypesJson, int fallback = 9);

// popularity_primitives → ordered unique game_id list (value desc already in payload).
QList<qint64> orderedGameIds(const QByteArray &primitivesJson);

// Re-sort game objects into the popularity id order (unknown ids last).
QList<QJsonObject> sortObjectsByIdRank(const QList<QJsonObject> &objs,
                                       const QList<qint64> &rankedIds);

} // namespace IgdbParse
