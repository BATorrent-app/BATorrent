// SPDX-License-Identifier: MIT
// Copyright (c) 2024-2026 Mateus Cruz
// See LICENSE file for details
//
// QmlSearchBridge: work context and title→sources drill-down.

#include "bridges/search/qmlsearchbridge.h"
#include "bridges/search/qmlsearchbridge_util.h"
#include "torrent/iengine.h"
#include "services/metadata/audiomode.h"
#include "services/metadata/episodegroup.h"
#include "services/metadata/metadataresolver.h"
#include "services/discovery/discoveryservice.h"
#include "services/downloads/httpdownloadmanager.h"
#include "services/downloads/filehostresolver.h"
#include "services/metadata/nameparser.h"
#include "services/metadata/releasegroup.h"
#include "services/metadata/releasepick.h"
#include "services/metadata/gamereleasepick.h"
#include "services/metadata/searchranker.h"
#include "services/metadata/releasetrust.h"
#include "services/integrations/rssmanager.h"
#include "services/discovery/addonmanager.h"
#include "services/platform/utils.h"
#include "services/platform/contentlanguage.h"
#include "services/platform/translator.h"

#include <QClipboard>
#include <QDebug>
#include <QGuiApplication>
#include <QNetworkAccessManager>
#include <QNetworkRequest>
#include <QNetworkReply>
#include <QRegularExpression>
#include <QSettings>
#include <QStorageInfo>
#include <QElapsedTimer>
#include <QTimer>
#include <QUrl>
#include <algorithm>

void QmlSearchBridge::setWorkContext(const QVariantMap &work)
{
    m_workType = work.value(QStringLiteral("type")).toString();
    m_workTitle = work.value(QStringLiteral("title")).toString();
    if (m_workTitle.isEmpty()) m_workTitle = work.value(QStringLiteral("name")).toString();
    m_workPoster = work.value(QStringLiteral("poster")).toString();
    m_workYear = work.value(QStringLiteral("year")).toString();
    m_workTmdbId = work.value(QStringLiteral("tmdbId")).toInt();
    m_workStills = work.value(QStringLiteral("stills")).toStringList();
    m_workBackdrop = work.value(QStringLiteral("backdrop")).toString();
    m_workOverview = work.value(QStringLiteral("overview")).toString();
    m_workRating = work.value(QStringLiteral("rating")).toDouble();
    m_workStillsRequested = false;
    m_workLogo.clear();
    // IGDB answers these inline with the title; TMDB fills them on fetchWorkStills.
    m_workGenres = work.value(QStringLiteral("genres")).toStringList();
    m_workCast.clear();
    m_workSeasonCount = 0;
    m_workMaker = work.value(QStringLiteral("maker")).toString();
    m_workImdbId.clear();
    m_addonEpisodesWaiting.clear();
    m_workCollection.clear();
    m_workCollectionName.clear();
    m_workCollectionId = 0;
    m_huntTmdbId = 0;
    emit workCollectionChanged();
    emit workChanged();
    emit workStillsChanged();
    emit workLogoChanged();
    emit workDetailsChanged();
}

void QmlSearchBridge::clearWorkContext()
{
    if (m_workType.isEmpty() && m_workTitle.isEmpty() && m_workTmdbId == 0 && m_workStills.isEmpty()) return;
    m_workType.clear();
    m_workTitle.clear();
    m_workPoster.clear();
    m_workYear.clear();
    m_workTmdbId = 0;
    m_workStills.clear();
    m_workStillsRequested = false;
    m_workGenres.clear();
    m_workCast.clear();
    m_workSeasonCount = 0;
    m_workMaker.clear();
    m_workImdbId.clear();
    m_addonEpisodesWaiting.clear();
    m_workCollection.clear();
    m_workCollectionName.clear();
    m_workCollectionId = 0;
    m_huntTmdbId = 0;
    emit workCollectionChanged();
    emit workChanged();
    emit workStillsChanged();
    emit workDetailsChanged();
}

void QmlSearchBridge::findNextFilm(const QString &infoHash, int collectionId, int tmdbId)
{
    if (!m_discovery || collectionId <= 0 || tmdbId <= 0 || infoHash.isEmpty()) return;
    m_nextFilmAsks.insert(collectionId, qMakePair(infoHash, tmdbId));
    m_discovery->fetchCollection(collectionId);
}

void QmlSearchBridge::fetchWorkStills()
{
    if (m_workStillsRequested || !m_workStills.isEmpty()) return;   // inline (games) or already asked
    if (m_workTmdbId <= 0 || !m_discovery) return;
    m_workStillsRequested = true;
    m_discovery->fetchBackdrops(m_workTmdbId, m_workType);
    m_discovery->fetchWorkDetails(m_workTmdbId, m_workType);
}

void QmlSearchBridge::setDiscovery(DiscoveryService *d)
{
    m_discovery = d;
    if (!m_discovery) return;
    connect(m_discovery, &DiscoveryService::logoReady, this,
            [this](int tmdbId, const QString &url) {
        if (tmdbId != m_workTmdbId) return;        // stale reply for a former title
        m_workLogo = url;
        emit workLogoChanged();
    });
    connect(m_discovery, &DiscoveryService::workDetailsReady, this, [this](int tmdbId, const QVariantMap &) {
        if (tmdbId != m_workTmdbId || !m_detailsPending) return;
        m_detailsPending = false;   // answered, or failed: nothing more to wait for
        // last: the slots below ask the addons first
        QTimer::singleShot(0, this, &QmlSearchBridge::sourcesStateChanged);
    });
    // the open title, again in the new language
    connect(m_discovery, &DiscoveryService::languageReloaded, this, [this] {
        if (m_workTmdbId <= 0) return;
        m_workStillsRequested = false;
        m_workStills.clear();
        m_workLogo.clear();
        emit workLogoChanged();
        m_discovery->fetchLogo(m_workTmdbId, m_workType);
        fetchWorkStills();
    });
    // any show's IMDb id, for the player's next episode as much as for the page
    connect(m_discovery, &DiscoveryService::workDetailsReady, this,
            [this](int tmdbId, const QVariantMap &d) {
        const QString imdb = d.value(QStringLiteral("imdbId")).toString();
        if (imdb.isEmpty() || m_imdbByTmdb.value(tmdbId) == imdb) return;
        m_imdbByTmdb.insert(tmdbId, imdb);
        resumeNextAsks();
    });
    connect(m_discovery, &DiscoveryService::workDetailsReady, this,
            [this](int tmdbId, const QVariantMap &d) {
        if (tmdbId != m_workTmdbId || d.isEmpty()) return;   // stale reply for a former title
        m_workGenres = d.value(QStringLiteral("genres")).toStringList();
        m_workCast = d.value(QStringLiteral("cast")).toStringList();
        m_workSeasonCount = d.value(QStringLiteral("seasons")).toInt();
        m_workImdbId = d.value(QStringLiteral("imdbId")).toString();
        // what the rows already listed could not know: the language it was
        // made in, and a title only Portuguese uploaders would use
        m_workOriginalLang = d.value(QStringLiteral("originalLanguage")).toString().toUpper();
        const QString local = AudioMode::squash(m_workTitle);
        const QString others = AudioMode::squash(d.value(QStringLiteral("englishTitle")).toString()
                                                 + d.value(QStringLiteral("originalTitle")).toString());
        m_workLocalTitle = !others.isEmpty() && !others.contains(local) ? local : QString();
        if (!m_results.isEmpty()) { readAudioAgain(); flushAddonRowsSoon(); }
        // a film of a collection: ask for the rest of it
        const int col = m_workType == QLatin1String("movie") ? d.value(QStringLiteral("collectionId")).toInt() : 0;
        if (col > 0 && col != m_workCollectionId) {
            m_workCollectionId = col;
            m_workCollectionName = d.value(QStringLiteral("collectionName")).toString();
            m_discovery->fetchCollection(col);
        }
        // the names uploaders use, for a drill-down opened without them
        if (tmdbId == m_huntTmdbId && m_titleSources && m_mode == QLatin1String("all")) {
            const QStringList more = SearchBridgeUtil::huntTitles(m_activeTitles,
                { d.value(QStringLiteral("englishTitle")).toString(),
                  d.value(QStringLiteral("originalTitle")).toString() });
            if (!more.isEmpty()) {
                qInfo().noquote() << "[search] also hunting under" << more.join(QStringLiteral(" | "));
                huntUnder(more, m_workYear, m_workType);
            }
            // a film's addons answer by its IMDb id (a show's do per episode)
            auto &mgr = AddonManager::instance();
            const int byId = mgr.searchByImdb(m_workImdbId);
            m_pendingSources += byId;
            if (byId > 0 && !m_searching) setSearching(true);
            if (m_workType == QLatin1String("movie") && !m_workImdbId.isEmpty() && mgr.hasStreamAddon())
                mgr.getStreamsFor(QStringLiteral("movie"), m_workImdbId);
        }
        qInfo().noquote() << "[addon] tmdb" << tmdbId << "imdb" << (m_workImdbId.isEmpty() ? QStringLiteral("none") : m_workImdbId);
        emit workDetailsChanged();
        const auto waiting = std::exchange(m_addonEpisodesWaiting, {});
        for (const auto &se : waiting) askEpisodeStreams(se.first, se.second);
    });
    // a player asked what comes after its film
    connect(m_discovery, &DiscoveryService::collectionReady, this,
            [this](int collectionId, const QVariantList &films) {
        const auto ask = m_nextFilmAsks.take(collectionId);
        if (ask.first.isEmpty()) return;
        const QVariantMap next = SearchBridgeUtil::filmAfter(films, ask.second);
        if (!next.isEmpty()) emit nextFilmFound(ask.first, next);
    });
    connect(m_discovery, &DiscoveryService::collectionReady, this,
            [this](int collectionId, const QVariantList &films) {
        if (collectionId != m_workCollectionId) return;   // stale reply for a former film
        QVariantList others;
        for (const QVariant &f : films)
            if (f.toMap().value(QStringLiteral("tmdbId")).toInt() != m_workTmdbId) others << f;
        m_workCollection = others;
        emit workCollectionChanged();
    });
    connect(m_discovery, &DiscoveryService::backdropsReady, this,
            [this](int tmdbId, const QStringList &urls) {
        if (tmdbId != m_workTmdbId || urls.isEmpty()) return;   // stale reply for a former title
        m_workStills = urls;
        emit workStillsChanged();
    });
    connect(m_discovery, &DiscoveryService::titleResults, this,
            [this](const QString &query, const QVariantList &works) {
        if (query != m_titleQuery || m_mode != QLatin1String("titles")) return;   // stale
        m_results.clear();
        m_resultMagnets.clear();
        m_resultTitles.clear();
        m_resultHttp.clear();
        for (const QVariant &v : works)
            m_results << SearchBridgeUtil::titleRowFromWork(v.toMap());
        m_titleCache = m_results;
        setSearching(false);
        // Empty because it failed, or because nothing is called that: the page
        // says which, and for the second looks for what was probably meant.
        const DiscoveryService::SearchFailure fail = m_results.isEmpty() ? m_discovery->lastSearchFailure()
                                                                         : DiscoveryService::NoFailure;
        m_failure = fail == DiscoveryService::Offline ? QStringLiteral("offline")
                  : fail == DiscoveryService::CatalogDown ? QStringLiteral("catalog") : QString();
        if (m_results.isEmpty() && fail == DiscoveryService::NoFailure) m_discovery->suggestTitle(query);
        // Stay in the grid even when empty: the page shows an empty state with a
        // "raw results" escape, so the flow is consistent (never silently flips).
        setStatus(m_results.isEmpty() ? tr_("search_no_titles")
                                      : tr_("search_titles_n").arg(m_results.size()));
        emit statusChanged();
        emit resultsChanged();
    });
    connect(m_discovery, &DiscoveryService::titleSuggestion, this,
            [this](const QString &query, const QVariantMap &work) {
        if (query != m_titleQuery || m_mode != QLatin1String("titles") || work.isEmpty()) return;
        m_suggestion = SearchBridgeUtil::titleRowFromWork(work);
        emit suggestionChanged();
    });
}

void QmlSearchBridge::openTitle(const QVariantMap &work)
{
    const QString title = work.value(QStringLiteral("title")).toString();
    if (title.isEmpty()) return;
    // No grid to return to: back() lands on an empty titles stage and the
    // page takes the user home from there.
    m_titleCache.clear();
    m_titleQuery.clear();
    m_fromTitles = true;
    setWorkContext(work);
    searchSourcesForWork(title,
                         work.value(QStringLiteral("year")).toString(),
                         work.value(QStringLiteral("type")).toString(),
                         work.value(QStringLiteral("originalTitle")).toString());
}

void QmlSearchBridge::huntUnder(const QStringList &titles, const QString &year, const QString &type)
{
    auto &mgr = AddonManager::instance();
    const int cat = type == QLatin1String("game") ? 400 : 200;   // 400 = games, 200 = video
    const auto providers = mgr.searchProviders();
    const int before = m_pendingSources;
    for (const QString &t : titles) {
        m_activeTitles << t;
        const QString q = SearchBridgeUtil::trackerQuery(t, year, type);
        for (int i = 0; i < providers.size(); ++i)
            if (providers[i].enabled && AddonManager::serves(providers[i], cat)
                && !providers[i].urlTemplate.contains(QLatin1String("{imdb}"))) {
                ++m_pendingSources;
                mgr.searchWithProvider(i, q, cat);
            }
        if (mgr.torrentSearchEnabled()) { ++m_pendingSources; mgr.searchTorrents(q, cat); }
    }
    // a late name reopens a search that had settled
    if (before == 0 && m_pendingSources > 0 && !m_searching) {
        setSearching(true);
        setStatus(tr_("search_searching2"));
    }
}

void QmlSearchBridge::searchSourcesForWork(const QString &title, const QString &year,
                                           const QString &type, const QString &originalTitle)
{
    AddonManager::instance().dropSearches();
    m_heard.clear();
    ++m_seedEnrichGen;
    setCheckingSeeds(false);
    m_silentSources.clear();
    m_addonAnswers.clear();
    m_episodeIds.clear();
    m_episodePage.clear();
    m_workOriginalLang.clear();
    m_workLocalTitle.clear();
    m_results.clear();
    m_resultMagnets.clear();
    m_resultTitles.clear();
    m_resultHttp.clear();
    m_torrentCache.clear();
    m_gameCache.clear();
    m_pendingGameQuery.clear();
    m_addonEpisodesAsked.clear();
    emit resultsChanged();

    m_activeQuery = title;
    const bool isGame = (type == QLatin1String("game"));
    m_aggregate = true;
    m_titleSources = true;          // rows are one picked title → page drops per-row covers
    m_isGameSearch = isGame;
    setMode("all");
    setSearching(true);
    setStatus(tr_("search_searching2"));
    m_pendingSources = 0;

    if (isGame) {
        auto &gsm = GameSourceManager::instance();
        if (gsm.gameCount() > 0) appendGameRows(gsm.search(SearchBridgeUtil::withoutEdition(title)));
        else if (!gsm.sources().isEmpty()) { m_pendingGameQuery = SearchBridgeUtil::withoutEdition(title); ++m_pendingSources; gsm.refresh(); }
    }
    // A work is released under different names per language, and the uploader
    // picks one: a Portuguese dub is "Shang-Chi e a Lenda dos Dez Anéis", the
    // original is "Shang-Chi and the Legend of the Ten Rings". Since our TMDB
    // requests carry language=, `title` is already localised: so searching it
    // alone found the dubs and missed everything published under the original
    // name (usually the majority, and the better-seeded half). Hunt under each.
    //
    // Not every way into a title knows its other names (a library item, a
    // shelf), so the work's TMDB details, which carry the original and the
    // English one, add whichever is missing when they arrive.
    //
    // Three names at most, on purpose. Adding TMDB's alternative_titles here
    // would multiply requests per provider, and on a private tracker that is
    // how an account gets banned.
    m_activeTitles.clear();
    huntUnder(SearchBridgeUtil::huntTitles({}, { title, originalTitle,
                                                 isGame ? SearchBridgeUtil::withoutEdition(title) : QString() }), year, type);
    if (isGame) askRepackSite(SearchBridgeUtil::withoutEdition(title));
    m_huntTmdbId = isGame ? 0 : m_workTmdbId;
    m_detailsPending = m_huntTmdbId > 0 && m_discovery;
    if (m_detailsPending) {
        if (m_workStills.isEmpty() && !m_workStillsRequested) fetchWorkStills();
        else m_discovery->fetchWorkDetails(m_huntTmdbId, m_workType);
    }
    if (m_pendingSources == 0) {
        setSearching(false);
        setStatus(tr_("search_results_n").arg(m_results.size()));
    }
}


// Stremio asks Torrentio for "tt0434665:1:3" and gets every torrent that holds
// that episode, season and series packs included, each with the file inside it.
// The indexers above only know release names, so a 366-episode batch with 561
// seeders never reached an episode page. Ask the addons too.
void QmlSearchBridge::fetchEpisodeStreams(int season, int episode, const QString &airDate)
{
    const QString key = QStringLiteral("%1:%2").arg(season).arg(episode);
    if (!airDate.isEmpty()) m_episodeAirDates.insert(key, airDate);
    m_episodePage = key;
    askEpisodeStreams(season, episode);
    emit filmAddonsChanged();
}

void QmlSearchBridge::askEpisodeStreams(int season, int episode)
{
    if (m_workType != QLatin1String("series") || !m_titleSources || season < 0 || episode <= 0) {
        qInfo().noquote() << "[addon] episode streams skipped: type" << m_workType
                          << "titleSources" << m_titleSources << "S" << season << "E" << episode;
        return;
    }
    auto &mgr = AddonManager::instance();
    if (!mgr.hasStreamAddon()) { qInfo() << "[addon] episode streams skipped: no stream addon enabled"; return; }
    if (m_workImdbId.isEmpty()) {
        qInfo().noquote() << "[addon] episode streams wait for the IMDb id: tmdb" << m_workTmdbId
                          << "S" << season << "E" << episode;
        // the title's details (and its IMDb id) are still on the way
        const QPair<int, int> se(season, episode);
        if (!m_addonEpisodesWaiting.contains(se)) m_addonEpisodesWaiting << se;
        emit sourcesStateChanged();
        return;
    }
    const QString key = QStringLiteral("%1:%2").arg(season).arg(episode);
    if (m_addonEpisodesAsked.contains(key)) return;
    if (!m_cinemetaVideos.contains(m_workImdbId)) {
        // IMDb's numbering first; this episode is asked again once it is in
        const QPair<int, int> se(season, episode);
        if (!m_addonEpisodesWaiting.contains(se)) m_addonEpisodesWaiting << se;
        emit sourcesStateChanged();
        fetchCinemeta(m_workImdbId);
        return;
    }
    m_addonEpisodesAsked.insert(key);
    const Cinemeta::Number n = Cinemeta::mapByAirDate(m_cinemetaVideos.value(m_workImdbId),
                                                      QDate::fromString(m_episodeAirDates.value(key), Qt::ISODate),
                                                      season, episode);
    const QString imdbKey = QStringLiteral("%1:%2").arg(n.season).arg(n.episode);
    m_imdbToPage.insert(imdbKey, { season, episode });
    if (imdbKey != key)
        qInfo().noquote() << "[addon] TMDB" << key << "is IMDb" << imdbKey << "(aired" << m_episodeAirDates.value(key) + ")";
    const QString videoId = m_workImdbId + QLatin1Char(':') + imdbKey;
    m_episodeIds.insert(key, videoId);
    mgr.getStreamsFor(QStringLiteral("series"), videoId);
}

void QmlSearchBridge::fetchCinemeta(const QString &imdbId)
{
    if (imdbId.isEmpty() || m_cinemetaLoading.contains(imdbId)) return;
    m_cinemetaLoading.insert(imdbId);
    if (!m_cinemetaNet) m_cinemetaNet = new QNetworkAccessManager(this);
    QNetworkRequest req(Cinemeta::metaUrl(imdbId));
    req.setHeader(QNetworkRequest::UserAgentHeader, QStringLiteral("BATorrent"));
    req.setTransferTimeout(10000);
    QNetworkReply *r = m_cinemetaNet->get(req);
    connect(r, &QNetworkReply::finished, this, [this, r, imdbId] {
        r->deleteLater();
        m_cinemetaLoading.remove(imdbId);
        // an empty list (unreachable, unknown show) keeps TMDB's numbers
        m_cinemetaVideos.insert(imdbId, Cinemeta::videos(r->readAll()));
        qInfo().noquote() << "[addon] cinemeta" << imdbId << m_cinemetaVideos.value(imdbId).size() << "episodes";
        resumeNextAsks();
        if (imdbId != m_workImdbId) return;
        const auto waiting = std::exchange(m_addonEpisodesWaiting, {});
        for (const auto &se : waiting) askEpisodeStreams(se.first, se.second);
    });
}

void QmlSearchBridge::notifyResults(const char *why)
{
    QElapsedTimer t;
    t.start();
    emit resultsChanged();
    qDebug().noquote() << "[find]" << why << "update:" << m_results.size() << "rows,"
                       << t.elapsed() << "ms in bindings";
}

// Torrentio maps by IMDb, which files Thousand-Year Blood War as Bleach season
// 17: its "S17E03" came back for 1:3. A file that names another season, or
// another show's numbering, is not this episode.
bool QmlSearchBridge::otherEpisode(const StreamResult &s, int season, int imdbSeason) const
{
    const QString name = s.torrentName.isEmpty() ? s.title : s.torrentName;
    const QString file = (s.fileName.isEmpty() ? name : s.fileName).section(QLatin1Char('/'), -1);
    const EpisodeTag tag = EpisodeGroup::classify(file, m_activeTitles);
    return (tag.season > 1 && tag.season != season && tag.season != imdbSeason)
        || (tag.episode < 0 && EpisodeGroup::classify(file).episode > 0);
}

void QmlSearchBridge::appendAddonEpisodeRows(const QString &videoId, const QList<StreamResult> &streams)
{
    QElapsedTimer merge;
    merge.start();
    const QStringList parts = videoId.split(QLatin1Char(':'));
    if (parts.size() != 3 || parts.at(0) != m_workImdbId) return;   // another title
    if (m_mode != QLatin1String("all") || !m_titleSources) return;
    // asked in IMDb's numbers, listed in the page's
    const int imdbSeason = parts.at(1).toInt();
    const QPair<int, int> page = m_imdbToPage.value(parts.at(1) + QLatin1Char(':') + parts.at(2),
                                                     { imdbSeason, parts.at(2).toInt() });
    const int season = page.first;
    const int episode = page.second;
    if (!m_addonEpisodesAsked.contains(QStringLiteral("%1:%2").arg(season).arg(episode))) return;   // list was reset since

    // One row per torrent per episode: two addons often answer with the same one.
    QSet<QString> seen;
    for (const QVariant &v : std::as_const(m_results)) {
        const QVariantMap r = v.toMap();
        if (!r.value(QStringLiteral("fromAddon")).toBool()) continue;
        seen.insert(r.value(QStringLiteral("coverHash")).toString() + QLatin1Char(':')
                    + r.value(QStringLiteral("season")).toString() + QLatin1Char(':')
                    + r.value(QStringLiteral("episode")).toString());
    }
    int added = 0;
    QSet<QString> news;
    for (const StreamResult &s : streams) {
        const QString hash = SearchBridgeUtil::btihFromMagnet(s.magnet).toLower();
        if (hash.isEmpty()) continue;
        if (hearStream(s, hash)) news.insert(hash);
        const QString key = hash + QLatin1Char(':') + QString::number(season) + QLatin1Char(':')
                          + QString::number(episode);
        if (seen.contains(key)) continue;
        seen.insert(key);
        const QString name = s.torrentName.isEmpty() ? s.title : s.torrentName;
        if (otherEpisode(s, season, imdbSeason)) continue;
        QVariantMap m = addonRow(s, name, hash);
        // Listed as the episode it was asked for, whatever the torrent's size:
        // only that file is fetched when it is played.
        m["season"] = season;
        m["episode"] = episode;
        m["pack"] = false;
        appendAddonRow(m, s.magnet, name);
        ++added;
    }
    if (!news.isEmpty()) readAudioAgain(news);
    qInfo().noquote() << "[addon]" << videoId << "rows added" << added << "of" << streams.size()
                      << "in" << merge.elapsed() << "ms";
    if (added > 0 || !news.isEmpty()) flushAddonRowsSoon();
}

// A film's stream addons answer by its IMDb id, with releases from sites the
// indexers never see and whatever language they were named in; the indexers
// only match release names, so a film opened in Portuguese missed most of them.
void QmlSearchBridge::appendAddonMovieRows(const QString &imdbId, const QList<StreamResult> &streams)
{
    if (m_workType != QLatin1String("movie") || imdbId.isEmpty() || imdbId != m_workImdbId) return;   // another title
    if (m_mode != QLatin1String("all") || !m_titleSources) return;
    QSet<QString> seen;
    for (const QVariant &v : std::as_const(m_results))
        seen.insert(v.toMap().value(QStringLiteral("coverHash")).toString());
    int added = 0;
    QSet<QString> news;
    for (const StreamResult &s : streams) {
        const QString hash = SearchBridgeUtil::btihFromMagnet(s.magnet).toLower();
        if (hash.isEmpty()) continue;
        if (hearStream(s, hash)) news.insert(hash);
        if (seen.contains(hash)) continue;   // two addons, or an indexer, had it
        seen.insert(hash);
        QString name = s.torrentName.isEmpty() ? s.title : s.torrentName;
        // Mico-Leão Dublado says "DUBLADO MP4 BLURAY 1080P" and not of what.
        const QString asTitle = AudioMode::squash(m_workTitle);
        if (s.source.isEmpty() && s.fileName.isEmpty() && s.seeders < 0 && !asTitle.isEmpty()
            && !AudioMode::squash(name).contains(asTitle))
            name = m_workTitle + (m_workYear.isEmpty() ? QString() : QStringLiteral(" (%1)").arg(m_workYear.left(4)))
                 + QLatin1Char(' ') + name;
        appendAddonRow(addonRow(s, name, hash), s.magnet, name);
        ++added;
    }
    if (!news.isEmpty()) readAudioAgain(news);
    qInfo().noquote() << "[addon] movie" << imdbId << "rows added" << added << "of" << streams.size();
    if (added > 0 || !news.isEmpty()) flushAddonRowsSoon();
}

// The addon's whole word on a torrent: its names, the site, the languages.
bool QmlSearchBridge::hearStream(const StreamResult &s, const QString &hash)
{
    QStringList said{ s.torrentName.isEmpty() ? s.title : s.torrentName };
    if (!s.fileName.isEmpty() && s.fileName != said.first()) said << s.fileName;
    if (!s.languages.isEmpty()) said << s.languages;
    return hear(hash, said.join(QLatin1Char('\n')),
                s.source.isEmpty() ? s.addonName : s.source);
}

QVariantMap QmlSearchBridge::addonRow(const StreamResult &s, const QString &name, const QString &hash) const
{
    const int seeds = qMax(0, s.seeders);
    QVariantMap m;
    m["name"] = name;
    m["inPack"] = s.inPack;
    m["fileIdx"] = s.fileIdx;
    m["fileName"] = s.fileName;
    m["fromAddon"] = true;
    m["sub"] = s.source.isEmpty() ? s.addonName : s.addonName + QStringLiteral(" / ") + s.source;
    m["provider"] = s.addonName;
    m["sizeStr"] = s.size > 0 ? formatSize(s.size) : QString();
    m["seeds"] = s.seeders >= 0 ? QString::number(s.seeders) : QString();
    m["leech"] = QString();
    m["hasSeeds"] = seeds > 0;
    m["releaseGroup"] = detectReleaseGroup(name);
    m["poster"] = ""; m["coverHash"] = hash;
    m["seedsN"] = seeds; m["sizeBytes"] = static_cast<qlonglong>(s.size);
    m["fromCatalog"] = false;
    m["uploadDate"] = QString();
    m["hasUri"] = true;
    return m;
}

void QmlSearchBridge::appendAddonRow(QVariantMap m, QString magnet, const QString &name)
{
    fillMediaAttrs(m, name, hintsFor(m));
    fillTrust(m, name);
    if (!magnet.contains(QStringLiteral("&dn=")))
        magnet += QStringLiteral("&dn=") + QString::fromLatin1(QUrl::toPercentEncoding(name));
    m_results << m;
    m_resultMagnets << magnet;
    m_resultHttp << QString();
    m_resultTitles << QString();
}

void QmlSearchBridge::flushAddonRowsSoon()
{
    if (!m_addonRowsFlush) {
        m_addonRowsFlush = new QTimer(this);
        m_addonRowsFlush->setSingleShot(true);
        m_addonRowsFlush->setInterval(400);
        connect(m_addonRowsFlush, &QTimer::timeout, this, [this]() {
            notifyResults("addon rows");
            emit sourcesStateChanged();
        });
    }
    if (!m_addonRowsFlush->isActive()) m_addonRowsFlush->start();
}

// What to play out of the torrent a row adds: the addon's file, else the
// episode the page is on.
QVariantMap QmlSearchBridge::fileTargetFor(const QVariantMap &row) const
{
    int season = m_watchSeason, episode = m_watchEpisode;
    if (row.value(QStringLiteral("episode")).toInt() > 0) {
        season = row.value(QStringLiteral("season")).toInt();
        episode = row.value(QStringLiteral("episode")).toInt();
    }
    const int fileIdx = row.value(QStringLiteral("fileIdx"), -1).toInt();
    const QString fileName = row.value(QStringLiteral("fileName")).toString();
    if (episode <= 0 && fileIdx < 0 && fileName.isEmpty()) return {};
    return { { QStringLiteral("season"), season }, { QStringLiteral("episode"), episode },
             { QStringLiteral("fileIdx"), fileIdx }, { QStringLiteral("fileName"), fileName } };
}
