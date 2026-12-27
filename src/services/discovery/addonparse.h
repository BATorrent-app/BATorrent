// SPDX-License-Identifier: MIT
// Copyright (c) 2024-2026 Mateus Cruz
// See LICENSE file for details

#pragma once

#include "services/discovery/addonmanager.h"
#include "services/platform/translator.h"

#include <QByteArray>
#include <QJsonValue>
#include <QString>

// Pure addon/provider helpers (no network, no QSettings except torrentioLanguageForApp).
namespace AddonParse {

bool isValidInfoHash(const QString &h);
QString normalizeAddonBaseUrl(QString url);
// Whether a copied text is an install link of this addon, set up differently.
bool isConfiguredLink(const QString &text, const QString &addonUrl);
// Whether the manifest says the addon has a page at <base>/configure.
bool isConfigurable(const QByteArray &manifest);
// The text of what is no torrent in a stream response: links of a debrid
// account, or an addon's word that it has to be set up first.
QStringList nonTorrentTexts(const QByteArray &data);
QString streamBaseUrl(const QString &addonUrl, const QString &torrentioLang);

// Torrentio language= tag for a content language. Empty for English / unknown.
QString torrentioLanguageTag(Translator::Language lang);
// preferNativeLang setting + ContentLanguage::current().
QString torrentioLanguageForApp();

QString magnetTrackerParams();
qint64 parseSizeValue(const QJsonValue &v);

// How long to wait before asking again after a failed try (1 = the first), or
// -1 when asking again would not help.
int retryDelayMs(int httpStatus, const QByteArray &retryAfter, int attempt);

// A provider's search answer: JSON by the provider's paths, or an RSS feed
// with the torrent in namespaced fields (Nyaa's).
QList<TorrentSearchResult> parseProviderResponse(const SearchProvider &p,
                                                 const QByteArray &data);

// Stremio manifest.json body → AddonManifest (url is the install base).
bool parseManifestJson(const QByteArray &data, const QString &baseUrl, AddonManifest *out);

// catalog response metas[] → CatalogItem rows (caller owns dedupe).
QList<CatalogItem> parseCatalogMetas(const QByteArray &data);

// stream response streams[] → StreamResult rows (magnet-only kept).
QList<StreamResult> parseStreamResults(const QByteArray &data, const QString &addonName);

// Fills torrentName, fileName, seeders, size, source, languages and inPack from r.title
// (Torrentio's multi-line text). Keeps a size and file name already set.
void readStreamTitle(StreamResult &r);

// Legacy apibay-shaped root array (searchTorrents).
QList<TorrentSearchResult> parseApibayArray(const QByteArray &data,
                                            const QString &providerName = QStringLiteral("Torrents"));

} // namespace AddonParse
