// SPDX-License-Identifier: MIT
// Copyright (c) 2024-2026 Mateus Cruz
// See LICENSE file for details
//
// QmlSearchBridge: the next episode for the player when it is not in the
// torrent being watched. The show comes from the resolver, its IMDb numbering
// from Cinemeta, and the release from the stream addons; none of it needs the
// series page to be open.

#include "bridges/search/qmlsearchbridge.h"
#include "services/discovery/deadreleases.h"
#include "bridges/search/qmlsearchbridge_util.h"
#include "torrent/iengine.h"
#include "services/metadata/episodegroup.h"
#include "services/metadata/metadataresolver.h"
#include "services/metadata/nameparser.h"
#include "services/discovery/discoveryservice.h"
#include "services/discovery/addonmanager.h"

#include <QDebug>
#include <QRegularExpression>
#include <QTimer>
#include <QUrl>
#include <algorithm>

namespace {

QString qualityOf(const QString &name)
{
    static const QRegularExpression re(QStringLiteral("(2160p|4k|1080p|720p|480p)"),
                                       QRegularExpression::CaseInsensitiveOption);
    const auto m = re.match(name);
    QString q = m.hasMatch() ? m.captured(1).toLower() : QString();
    return q == QLatin1String("4k") ? QStringLiteral("2160p") : q;
}

}

// A release's name with its episode taken out: the uploader that put out
// "Loki.S02E01.1080p.WEB-DL.DUAL.5.1" names the next one the same way, and
// the same name is the same place, the same language and the same encode.
// The episode's own title between the number and the tags is left out too
// ("Loki.S02E02.Breaking.Brad.1080p..." is the S02E01 "Ouroboros" one's).
// Empty for a name that numbers no single episode, like a season pack.
QString QmlSearchBridge::episodeTemplate(const QString &name)
{
    static const QRegularExpression ep(QStringLiteral("\\bs(\\d{1,2})[ ._-]*e\\d{1,3}\\b"),
                                       QRegularExpression::CaseInsensitiveOption);
    static const QRegularExpression tags(
        QStringLiteral("\\b(2160p|1080p|720p|480p|4k|web|webrip|web[ ._-]?dl|bluray|bdrip|hdtv|dsnp|amzn|nf|hmax|atvp)\\b"),
        QRegularExpression::CaseInsensitiveOption);
    static const QRegularExpression seps(QStringLiteral("[ ._-]+"));
    const auto m = ep.match(name);
    if (!m.hasMatch()) return {};
    QString after = name.mid(m.capturedEnd());
    const auto t = tags.match(after);
    if (t.hasMatch()) after = after.mid(t.capturedStart());
    QString out = name.left(m.capturedStart()) + QStringLiteral(" s") + QString::number(m.captured(1).toInt())
                  + QStringLiteral("e# ") + after;
    return out.toLower().replace(seps, QStringLiteral(" ")).trimmed();
}

int QmlSearchBridge::pickNextRelease(const QList<StreamResult> &streams, const QString &torrentName,
                                     const QString &fileName, bool *sameLanguage)
{
    if (sameLanguage) *sameLanguage = false;
    const QString playing = torrentName + QLatin1Char(' ') + fileName;
    // Whether a release speaks the user's language (dubbed, or in it), read
    // the way the search list reads it for its "your language" mark. A "DUAL"
    // counts: the episode after a Brazilian DUAL is the next Brazilian DUAL.
    auto native = [](const QString &name, const QString &site = QString()) {
        QVariantMap m;
        AudioMode::Hints hints;
        hints.site = site;
        fillMediaAttrs(m, name, hints);
        const QString mode = m.value(QStringLiteral("audioMode")).toString();
        return m.value(QStringLiteral("native")).toBool() || mode == QLatin1String("maybe");
    };
    const bool wantNative = native(playing);
    const QString quality = qualityOf(playing);
    const QString group = detectReleaseGroup(torrentName);
    const QString shape = episodeTemplate(torrentName);
    int best = -1;
    qint64 bestScore = -1;
    for (int i = 0; i < streams.size(); ++i) {
        const StreamResult &s = streams[i];
        if (!s.magnet.startsWith(QLatin1String("magnet:"))) continue;
        const QString name = s.torrentName.isEmpty() ? s.title : s.torrentName;
        // an addon's title carries the language tags the torrent name may not
        const QString text = name + QLatin1Char(' ') + s.title + QLatin1Char(' ') + s.fileName;
        qint64 score = qMax(0, s.seeders);
        // A tester watched episode 1 in Portuguese and "next" played episode 2
        // in English: it had the most seeds. The language outranks the rest.
        const bool same = native(text, s.source) == wantNative;
        if (same) score += 1000000000LL;
        // From the same place: what Stremio does with Torrentio's bingeGroup,
        // read from the name, since the episode playing need not have come
        // from an addon.
        if (!shape.isEmpty() && episodeTemplate(name) == shape) score += 100000000;
        if (!group.isEmpty() && detectReleaseGroup(name).compare(group, Qt::CaseInsensitive) == 0) score += 10000000;
        if (!quality.isEmpty() && qualityOf(text) == quality) score += 1000000;
        // Nobody to download it from, or it never opened here: only if nothing else.
        const bool dead = s.seeders == 0 || DeadReleases::contains(SearchBridgeUtil::btihFromMagnet(s.magnet));
        if (dead) score = 0;
        if (score > bestScore) {
            bestScore = score;
            best = i;
            if (sameLanguage) *sameLanguage = same && !dead;
        }
    }
    return best;
}

void QmlSearchBridge::expectNextRelease(const QString &videoId, const QString &torrentName,
                                        const QString &fileName, int waitMs)
{
    NextAsk ask;
    ask.torrentName = torrentName;
    ask.fileName = fileName;
    ask.asked = true;
    m_nextWaitMs = waitMs;
    m_nextByVideoId.insert(videoId, ask);
}

void QmlSearchBridge::findNextEpisode(const QString &infoHash, int fileIndex)
{
    const int row = m_session->torrentIndexByInfoHash(infoHash);
    if (row < 0 || !m_resolver || !m_resolver->hasCached(infoHash) || !m_discovery) return;
    const MetadataResult meta = m_resolver->cached(infoHash);
    if (!meta.valid || meta.tmdbId <= 0) return;
    const auto files = m_session->filesAt(row);
    if (fileIndex < 0 || fileIndex >= int(files.size())) return;
    const QString leaf = QString(files[size_t(fileIndex)].path).replace(QLatin1Char('\\'), QLatin1Char('/'))
                             .section(QLatin1Char('/'), -1);
    const EpisodeTag tag = EpisodeGroup::classify(leaf);
    if (tag.episode <= 0) return;   // a film, or a file that names no episode

    NextAsk ask;
    ask.infoHash = infoHash;
    ask.fileIndex = fileIndex;
    ask.tmdbId = meta.tmdbId;
    ask.show = meta.title;
    ask.season = tag.season;
    ask.episode = tag.episode;
    ask.torrentName = m_session->torrentAt(row).name;
    ask.fileName = leaf;
    m_nextAsks.removeIf([&](const NextAsk &a) { return a.infoHash == infoHash && a.fileIndex == fileIndex; });
    m_nextAsks << ask;

    if (m_imdbByTmdb.contains(meta.tmdbId)) { resumeNextAsks(); return; }
    // the IMDb id comes with the show's details
    m_discovery->fetchWorkDetails(meta.tmdbId, QStringLiteral("series"));
}

void QmlSearchBridge::resumeNextAsks()
{
    for (NextAsk &ask : m_nextAsks) {
        if (ask.asked) continue;
        const QString imdb = m_imdbByTmdb.value(ask.tmdbId);
        if (imdb.isEmpty()) continue;
        if (!m_cinemetaVideos.contains(imdb)) { fetchCinemeta(imdb); continue; }

        ask.asked = true;
        const Cinemeta::Number next = Cinemeta::nextAfter(m_cinemetaVideos.value(imdb), ask.season, ask.episode);
        if (next.season < 0) continue;   // the last one, or a numbering we can't place
        ask.nextSeason = next.season;
        ask.nextEpisode = next.episode;
        const QString videoId = QStringLiteral("%1:%2:%3").arg(imdb).arg(next.season).arg(next.episode);
        m_nextByVideoId.insert(videoId, ask);
        qInfo().noquote() << "[next]" << ask.infoHash.left(8) << "after" << ask.season << ask.episode
                          << "asks" << videoId;
        AddonManager::instance().getStreamsFor(QStringLiteral("series"), videoId);
    }
    m_nextAsks.removeIf([](const NextAsk &a) { return a.asked; });
}

void QmlSearchBridge::takeNextStreams(const QString &videoId, const QList<StreamResult> &streams)
{
    auto it = m_nextByVideoId.find(videoId);
    if (it == m_nextByVideoId.end()) return;
    // Each addon answers on its own. The first one to answer had no
    // Portuguese release of Loki S02E02 and another had one, so a release in
    // the language playing is taken at once, and anything else waits for the
    // other addons for a few seconds.
    it->streams += streams;
    bool sameLanguage = false;
    if (pickNextRelease(it->streams, it->torrentName, it->fileName, &sameLanguage) >= 0 && sameLanguage) {
        settleNext(videoId);
        return;
    }
    if (it->waiting) return;
    it->waiting = true;
    QTimer::singleShot(m_nextWaitMs, this, [this, videoId] {
        auto w = m_nextByVideoId.find(videoId);
        if (w == m_nextByVideoId.end()) return;
        w->waiting = false;   // nothing at all yet: the next answer settles it
        settleNext(videoId);
    });
}

void QmlSearchBridge::settleNext(const QString &videoId)
{
    auto it = m_nextByVideoId.find(videoId);
    if (it == m_nextByVideoId.end()) return;
    const int pick = pickNextRelease(it->streams, it->torrentName, it->fileName);
    if (pick < 0) return;   // another addon may still answer
    const NextAsk ask = *it;
    m_nextByVideoId.erase(it);
    const QVariantMap next = nextFrom(ask, pick);
    qInfo().noquote() << "[next]" << ask.infoHash.left(8) << "found" << next.value(QStringLiteral("label")).toString()
                      << next.value(QStringLiteral("name")).toString() << ask.streams[pick].seeders << "seeds";
    emit nextEpisodeFound(ask.infoHash, ask.fileIndex, next);
}

// The map the player plays a found episode from, for `ask.streams[pick]`.
// The streams it was picked from are kept under its hash: if nobody turns out
// to share it, "choose another release" picks again from them.
QVariantMap QmlSearchBridge::nextFrom(const NextAsk &ask, int pick)
{
    const StreamResult &best = ask.streams[pick];
    const QString name = best.torrentName.isEmpty() ? best.title : best.torrentName;
    QString magnet = best.magnet;
    if (!magnet.contains(QStringLiteral("&dn=")))
        magnet += QStringLiteral("&dn=") + QString::fromLatin1(QUrl::toPercentEncoding(name));
    QVariantMap next;
    next[QStringLiteral("show")] = ask.show;
    next[QStringLiteral("season")] = ask.nextSeason;
    next[QStringLiteral("episode")] = ask.nextEpisode;
    next[QStringLiteral("label")] = QStringLiteral("S%1E%2").arg(ask.nextSeason, 2, 10, QLatin1Char('0'))
                                        .arg(ask.nextEpisode, 2, 10, QLatin1Char('0'));
    next[QStringLiteral("magnet")] = magnet;
    next[QStringLiteral("fileIdx")] = best.fileIdx;
    next[QStringLiteral("fileName")] = best.fileName;
    next[QStringLiteral("name")] = name;
    next[QStringLiteral("seeds")] = best.seeders;
    m_nextPlayed.insert(SearchBridgeUtil::btihFromMagnet(best.magnet).toLower(), ask);
    return next;
}

// A next episode's release that nobody shared: remembered as never opening,
// and the best of the other releases the addons offered for that episode, or
// an empty map when there is none (then the player goes back to Find).
QVariantMap QmlSearchBridge::anotherReleaseFor(const QString &infoHash, bool neverOpened)
{
    const QString hash = infoHash.toLower();
    if (!m_nextPlayed.contains(hash)) return {};
    if (neverOpened) DeadReleases::mark(hash);
    NextAsk ask = m_nextPlayed.take(hash);
    ask.streams.erase(std::remove_if(ask.streams.begin(), ask.streams.end(), [&](const StreamResult &s) {
        return SearchBridgeUtil::btihFromMagnet(s.magnet).toLower() == hash;
    }), ask.streams.end());
    const int pick = pickNextRelease(ask.streams, ask.torrentName, ask.fileName);
    if (pick < 0) return {};
    const QVariantMap next = nextFrom(ask, pick);
    qInfo().noquote() << "[next]" << hash.left(8) << "had nobody; another" << next.value(QStringLiteral("label")).toString()
                      << next.value(QStringLiteral("name")).toString() << ask.streams[pick].seeders << "seeds";
    return next;
}

void QmlSearchBridge::playFoundEpisode(const QVariantMap &next)
{
    const QString magnet = next.value(QStringLiteral("magnet")).toString();
    const QString hash = SearchBridgeUtil::btihFromMagnet(magnet);
    if (hash.isEmpty()) return;
    const bool hadIt = m_session->torrentIndexByInfoHash(hash) >= 0;
    m_session->addMagnet(magnet, m_savePath, next.value(QStringLiteral("show")).toString(),
                         static_cast<int>(ContentType::Series));
    emit addedTorrent(hash);
    // only that episode's file is fetched, as when it is picked on the page
    QVariantMap target;
    target[QStringLiteral("fileIdx")] = next.value(QStringLiteral("fileIdx"));
    target[QStringLiteral("fileName")] = next.value(QStringLiteral("fileName"));
    target[QStringLiteral("season")] = next.value(QStringLiteral("season"));
    target[QStringLiteral("episode")] = next.value(QStringLiteral("episode"));
    emit prepareAndWatch(hash, next.value(QStringLiteral("show")).toString(), target);
    // The wait picks the file once the metadata is in; a wait that ends first
    // (closed, or nobody seemed to share it) left a Loki season pack to fetch
    // all 34 GB. This keeps it to the episode whenever the metadata comes.
    target.insert(QStringLiteral("hadTorrent"), hadIt);
    emit pickFileWhenReady(hash, target);
}
