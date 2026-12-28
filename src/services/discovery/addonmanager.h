// SPDX-License-Identifier: MIT
// Copyright (c) 2024-2026 Mateus Cruz
// See LICENSE file for details

#ifndef ADDONMANAGER_H
#define ADDONMANAGER_H

#include <QNetworkRequest>
#include <QObject>
#include <QStringList>
#include <QJsonArray>
#include <QVariantList>
#include <functional>

class QNetworkAccessManager;
class QNetworkReply;

// Stremio-compatible addon manifest
struct AddonManifest {
    QString id;
    QString name;
    QString description;
    QString url; // base URL
    QStringList types; // "movie", "series", etc.
    QStringList resources; // "catalog", "stream"
    bool enabled = true;
};

// Catalog item from a Stremio catalog search
struct CatalogItem {
    QString id;   // IMDB ID (e.g. "tt1234567")
    QString type; // "movie" or "series"
    QString name;
    QString poster;
    int year = 0;
};

// Stream result from a Stremio stream endpoint
struct StreamResult {
    QString addonName;
    QString title;    // the addon's own text, every line of it
    QString label;    // the short name it gives the row: "Torrentio\n1080p"
    QString magnet;
    QString quality;  // "1080p", "4K", etc.
    qint64 size = 0;
    // Torrentio and friends point at one file of the torrent: a season or
    // series pack answers an episode with the file that holds it.
    QString torrentName;   // first line of the title
    QString fileName;      // behaviorHints.filename, or the title's file line
    int fileIdx = -1;
    int seeders = -1;      // the title's 👤 count, -1 when it has none
    QString source;        // the title's ⚙️ tracker/site
    QString languages;     // what follows it: "Dual Audio / 🇬🇧 / 🇵🇹"
    bool inPack = false;   // the file is one of several in the torrent
};

// Torrent search result from a compatible API
struct TorrentSearchResult {
    QString name;
    QString infoHash;
    QString magnet;
    qint64 size = 0;
    int seeders = 0;
    int leechers = 0;
    QString category;
    QString provider;   // display name of the source that returned this row
    QString languages;  // the audio languages, when the source lists them ("brazilian, eng")
    QString imdbId;     // the work it is of, when the source says ("tt0133093")
};

// Search provider: a named torrent search engine with URL template + JSON mapping.
struct SearchProvider {
    QString id;
    QString name;
    // {query} and {category} placeholders. One with {imdb} is asked once for a
    // picked title, by its IMDb id, and by the query everywhere else.
    QString urlTemplate;
    // JSON paths for parsing response (dot-separated, array root assumed)
    QString arrayPath = ""; // empty = root array, e.g. "torrents" or "results"
    QString namePath = "name";
    QString hashPath = "info_hash";
    QString sizePath = "size";
    QString seedersPath = "seeders";
    QString leechersPath = "leechers";
    bool enabled = true;
    bool builtIn = false;
    // ISO-ish region/language tag for grouping in the Sources manager:
    // "global" | "ptbr" | "cis" | "es" | "anime" | "self". Empty = global.
    QString region = "global";
    QString note;   // one-line caveat shown under the preset (e.g. "needs self-hosted TorAPI")
};

// A localized search source the user can add with one tap, grouped by region.
struct ProviderPreset {
    SearchProvider provider;   // the template that gets installed
    QString note;              // caveat / description
    bool needsConfig = false;  // URL has an API_KEY / host placeholder to edit first
};

// A curated Stremio addon we either seed out-of-box or offer as one-tap install.
// Keys are NEVER shipped: needsConfig addons open configureUrl in the browser;
// the user pastes the generated manifest URL back into BATorrent.
struct CuratedAddon {
    QString id;              // stable Stremio id (when known)
    QString name;
    QString descKey;         // i18n
    QString description;     // English fallback
    QString url;             // install base (no /manifest.json); empty if configure-only
    QString configureUrl;    // browser page to mint a keyed install URL
    QString lang;            // "pt","es","ru","anime",… ; empty = global
    QStringList types;
    QStringList resources;
    bool seedDefault = false;  // install on first run / seed bump
    bool alwaysOn = false;     // stay enabled; else enabled when lang matches Content language
    bool needsConfig = false;  // must open configureUrl (API key / trial)
    bool needsDebrid = false;  // expects Real-Debrid / TorBox (or addon-own key)
    bool retired = false;      // used to be installed on its own: switched off once, still on offer
};

class AddonManager : public QObject
{
    Q_OBJECT
public:
    static AddonManager &instance();

    // Single source of truth for seeded + suggested Stremio addons.
    static QList<CuratedAddon> curatedCatalog();

    // Install missing curated free addons + enable core/anime/matching-language packs.
    // Safe to call after Content language changes.
    void syncCuratedAddons();
    // What an update brings to an install that already chose its addons: the new
    // ones, and the retired ones switched off. Every other switch stays as it is.
    void addNewCuratedAddons();

    // Addon management (Stremio-compatible)
    void addAddon(const QString &url);
    void removeAddon(int index);
    void setAddonEnabled(int index, bool enabled);
    void moveAddonFirst(int index);
    int addonIndex(const QString &url) const;
    // The same addon under another link (a new configuration): it keeps its
    // place and its switch. The old link stays if the new one does not answer.
    void replaceAddon(const QString &url, const QString &newUrl);
    // Asks the addon whether it has a page to be set up in; see configurePage.
    void askConfigurePage(const QString &url);
    QList<AddonManifest> addons() const;
    void loadAddons();
    void saveAddons();

    // Check addon capabilities
    bool hasCatalogAddon() const;
    bool hasStreamAddon() const;
    bool hasMetaAddon() const;

    // Stremio protocol: search catalogs
    void searchCatalog(const QString &query);

    // Stremio protocol: get streams for a specific item
    void getStreams(const QString &type, const QString &id);
    // The same request on its own track, for a page that is not the streams
    // list (a series episode's sources). Emits streamsFor once per addon.
    // `onlyUrl` asks a single addon.
    void getStreamsFor(const QString &type, const QString &id, const QString &onlyUrl = {});

    // Stremio protocol: item meta; the episode list (meta.videos) of a series.
    // Emits metaVideos(id, [{videoId,season,episode,name,released}]).
    void fetchMeta(const QString &type, const QString &id);

    // Pure: base URL for a stream request. For an unconfigured Torrentio addon,
    // asks for the most seeded first, and those in the user's language (dubbed
    // included) before the rest: the same knobs Torrentio users set by hand.
    // Its own order leads with 40 GB copies nobody seeds.
    static QString streamBaseUrl(const QString &addonUrl, const QString &torrentioLang);

    // Auto tracker list (ngosang/trackerslist)
    void fetchTrackerList();
    QStringList trackerList() const;
    bool autoTrackersEnabled() const;
    void setAutoTrackersEnabled(bool enabled);

    // Search providers (multi-engine torrent search)
    QList<SearchProvider> searchProviders() const;
    void addSearchProvider(const SearchProvider &p);
    void removeSearchProvider(int index);
    void setSearchProviderEnabled(int index, bool enabled);
    void setSearchProviderUrl(int index, const QString &urlTemplate);
    // Whether a provider is worth asking for a category (400s = games). Told by
    // its id, so it holds for one saved in the settings before this was known.
    static bool serves(const SearchProvider &p, int category);
    void searchWithProvider(int providerIndex, const QString &query, int category = 0);
    // The providers that know works by IMDb id ({imdb} in their URL), one
    // request each. Returns how many were asked; each ends in torrentSearchFinished.
    int searchByImdb(const QString &imdbId);
    // The providers' answers still on the way are for a page nobody is on.
    void dropSearches() { ++m_searchGen; }

    // Curated localized sources the user can one-tap add, grouped by region.
    // Presets already installed (matched by id) are filtered out by the bridge.
    static QList<ProviderPreset> providerCatalog();

    // Legacy single-URL search (kept for backward compat)
    bool torrentSearchEnabled() const;
    void setTorrentSearchEnabled(bool enabled);
    QString torrentSearchUrl() const;
    void setTorrentSearchUrl(const QString &url);
    void searchTorrents(const QString &query, int category);
    // Lightweight, isolated one-shot lookup: how many sources, the healthiest one's
    // size, and the peak seed count for a title. Does NOT touch the search UI pipeline.
    void summarizeTorrents(const QString &query, int category = 0);

signals:
    void addonAdded(const AddonManifest &manifest);
    void addonError(const QString &error);
    void addonsChanged();
    void addonReplaced(const QString &oldUrl, const QString &newUrl);
    // `page` is empty for an addon that has none
    void configurePage(const QString &url, const QString &page);
    void catalogResults(const QList<CatalogItem> &items);
    void catalogFinished();
    void streamResults(const QList<StreamResult> &streams);
    void streamFinished();
    void streamsFor(const QString &id, const QList<StreamResult> &streams);
    // Around it, for a page that has to know when everyone has answered, and
    // who did not: one pair per addon asked by getStreamsFor.
    void streamsAsked(const QString &id, const QString &addon);
    void streamsDone(const QString &id, const QString &addon, bool ok);
    // The same two, by the addon's link: two of them can carry one name.
    // `others` is the text of what it sent that is no torrent.
    void addonAsked(const QString &id, const QString &url);
    void addonAnswered(const QString &id, const QString &url, const QList<StreamResult> &streams,
                       const QStringList &others, bool ok);
    void providerDone(const QString &provider, bool ok);
    void metaVideos(const QString &id, const QVariantList &videos);
    void trackerListUpdated();
    void torrentSearchResults(const QList<TorrentSearchResult> &results);
    void torrentSearchFinished();
    void torrentSearchError(const QString &error);
    void torrentSummaryReady(const QString &query, int count, qint64 bestSize, int maxSeeds);

private:
    AddonManager();
    void installDefaults();
    void fetchManifest(const QString &url);
    // GET, asked again when the network (not the server's answer) failed it.
    // `wanted` false drops it: no more tries, and `done` is not called.
    void getRetrying(QNetworkRequest req, std::function<bool()> wanted,
                     std::function<void(QNetworkReply *)> done, int triesLeft = 2, qint64 since = 0);
    void askProvider(const SearchProvider &p, QString url, const QString &onlyImdb);

    QNetworkAccessManager *m_net;
    quint32 m_searchGen = 0;
    QList<AddonManifest> m_addons;
    QStringList m_trackerList;
    bool m_autoTrackers = true;
    bool m_torrentSearchEnabled = false;
    QString m_torrentSearchUrl;
    QList<SearchProvider> m_searchProviders;
    void installDefaultProviders();
    void loadSearchProviders();
    void saveSearchProviders();
    int m_pendingCatalog = 0;
    int m_pendingStreams = 0;
    // Generation counters: every searchCatalog / getStreams call bumps the
    // matching counter; in-flight replies from an earlier call carry the
    // old gen and are dropped when they land. Without this, typing
    // "matrix" then "inception" mixes the late "matrix" results into the
    // "inception" list.
    quint32 m_catalogGen = 0;
    quint32 m_streamGen = 0;
    quint32 m_metaGen = 0;
    QList<CatalogItem> m_catalogResults;
    QList<StreamResult> m_streamResults;
};

#endif
