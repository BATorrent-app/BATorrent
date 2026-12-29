// SPDX-License-Identifier: MIT
// Copyright (c) 2024-2026 Mateus Cruz
// See LICENSE file for details
//
// QmlSessionBridge: library slice. The movie-library poster projection (folds
// the torrent list into resolved cover cards, games filtered out) and the
// watchlist (persisted in QSettings as JSON). Split out of qmlsessionbridge.cpp
// verbatim; no behaviour change.

#include "bridges/session/qmlsessionbridge.h"
#include "torrent/sessionmanager.h"   // full IEngine + TorrentInfo
#include "services/metadata/metadataresolver.h"
#include "services/metadata/nameparser.h"

#include <QSettings>
#include <QDir>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonArray>
#include <QJsonObject>
#include <QVariantMap>
#include <QVariantList>
#include <QRegularExpression>

QString QmlSessionBridge::episodeCode(const QString &fileName, int season, int episode, bool *absolute)
{
    static const QRegularExpression explicitSe(QStringLiteral("[Ss]\\d{1,2}\\s*[EeXx]\\d{1,4}|\\b\\d{1,2}x\\d{1,3}\\b"));
    const bool abs = season == 1 && episode > 0 && !explicitSe.match(fileName).hasMatch()
                     && fileName.trimmed().startsWith(QLatin1Char('['));
    if (absolute) *absolute = abs;
    if (abs) return QStringLiteral("Ep %1").arg(episode);
    if (season >= 0 && episode >= 0)
        return QStringLiteral("S%1E%2").arg(season, 2, 10, QLatin1Char('0')).arg(episode, 2, 10, QLatin1Char('0'));
    return QString();
}

QVariantList QmlSessionBridge::movieItems(const QSet<QString> *only) const
{
    static const QStringList videoExts = {".mp4",".mkv",".avi",".mov",".wmv",".flv",".webm",".m4v",".ts"};
    auto stripBt = [](const QString &p){ return p.endsWith(QStringLiteral(".!bt")) ? p.chopped(4) : p; };
    const ResumeRecords s;
    auto watchedPct = [&s](const QString &resumeKey) {
        const qint64 at = s.value(resumeKey, 0).toLongLong();
        const qint64 dur = s.value(resumeKey + QStringLiteral("_dur"), 0).toLongLong();
        return (dur > 0 && at > 0) ? double(at) / double(dur) : 0.0;
    };
    QVariantList out;
    const int n = m_session->torrentCount();
    for (int row = 0; row < n; ++row) {
        const QString hash = m_session->torrentHashAt(row);
        if (hash.isEmpty() || (only && !only->contains(hash))) continue;
        if (isGameTorrent(row)) continue;                // a game's bundled .mp4 isn't a movie
        auto files = m_session->filesAt(row);
        struct Vid { int idx; QString name; int season; int episode; float progress; };
        std::vector<Vid> vids;                           // all video files (for episode picking)
        for (int i = 0; i < int(files.size()); ++i) {
            const QString mp = stripBt(files[i].path);
            for (const auto &ext : videoExts)
                if (mp.endsWith(ext, Qt::CaseInsensitive)) {
                    const QString fname = QFileInfo(QDir::fromNativeSeparators(mp)).fileName();
                    const ParsedName pn = parsedFileName(fname);
                    vids.push_back({ i, fname, pn.season, pn.episode, files[i].progress });
                    break;
                }
        }
        const int bestIdx = videoToPlay(hash, files, s);  // where "continue" goes on
        if (bestIdx < 0) continue;                       // no video file

        const TorrentInfo info = m_session->torrentAt(row);
        const float fprog = files[bestIdx].progress;
        const qint64 done = qint64(double(fprog) * files[bestIdx].size);
        const bool watchable = info.completed || fprog >= 0.02f || done > 5 * 1024 * 1024;
        if (!watchable) continue;                        // not enough buffered to start

        // Order episodes by season then episode (loose files first stay by index),
        // and flag each as watched from its resume record.
        std::sort(vids.begin(), vids.end(), [](const Vid &a, const Vid &b) {
            if (a.season != b.season) return a.season < b.season;
            if (a.episode != b.episode) return a.episode < b.episode;
            return a.idx < b.idx;
        });
        QVariantList videos;
        bool isSeries = false;
        for (const Vid &v : vids) {
            const QString vrk = QStringLiteral("resume_%1_%2").arg(hash).arg(v.idx);
            QVariantMap vf;
            vf["idx"] = v.idx;
            vf["name"] = v.name;
            vf["season"] = v.season;
            vf["episode"] = v.episode;
            vf["code"] = episodeCode(v.name, v.season, v.episode);
            vf["watched"] = s.value(vrk + QStringLiteral("_watched"), false).toBool();
            vf["watchedPct"] = watchedPct(vrk);
            vf["resumeAt"] = s.value(vrk + QStringLiteral("_at"), 0).toLongLong();   // when last played
            // Its own file, not the torrent's: in a season pack episode 1 can
            // be finished while episode 8 has not started, and a series screen
            // that shows one number for both is lying about seven of them.
            vf["progress"] = double(v.progress);
            videos << vf;
            if (v.season >= 0 && v.episode >= 0) isSeries = true;
        }

        QString poster, title = info.name, description;
        int year = 0, tmdbId = 0;
        QStringList genres;
        if (m_resolver && m_resolver->hasCached(hash)) {
            const auto meta = m_resolver->cached(hash);
            if (meta.valid) {
                if (!meta.posterPath.isEmpty()) poster = QUrl::fromLocalFile(meta.posterPath).toString();
                if (!meta.title.isEmpty()) title = meta.title;
                year = meta.year;
                tmdbId = meta.tmdbId;
                genres = meta.genres;
                description = meta.description;
            }
        }

        const QString rk = QStringLiteral("resume_%1_%2").arg(hash).arg(bestIdx);
        const qint64 resumeMs = s.value(rk, 0).toLongLong();
        const qint64 durMs    = s.value(rk + QStringLiteral("_dur"), 0).toLongLong();
        const qint64 resumeAt = s.value(rk + QStringLiteral("_at"), 0).toLongLong();

        QVariantMap m;
        m["infoHash"]   = hash;
        m["title"]      = title;
        m["year"]       = year > 0 ? QString::number(year) : QString();
        m["poster"]     = poster;
        m["fileIndex"]  = bestIdx;
        m["videos"]     = videos;                         // [{idx,name,season,episode,watched,watchedPct,progress}] sorted
        m["isSeries"]   = isSeries;                       // has SxxExx markers → group by season
        m["tmdbId"]     = tmdbId;                          // for TMDB episode-title lookup
        m["genres"]     = genres;                          // taste signal for HUB recommendations
        m["description"] = description;                    // synopsis for the HUB detail drawer
        m["progress"]   = double(fprog);                 // download progress 0..1
        // A torrent paused or finished in an earlier session never fired the
        // finish this flag remembers; libtorrent's piece count still knows.
        m["completed"]  = info.completed || info.finished;
        m["paused"]     = info.paused && !info.queued;
        m["size"]       = info.totalSize;
        m["addedTime"]  = qint64(info.addedTime);
        m["resumeMs"]   = resumeMs;
        m["durMs"]      = durMs;
        m["resumeAt"]   = resumeAt;                       // last-watched timestamp (ms)
        m["watchedPct"] = watchedPct(rk);
        out << m;
    }
    return out;
}

QVariantList QmlSessionBridge::watchlist() const
{
    const QByteArray raw = QSettings().value(QStringLiteral("watchlist")).toString().toUtf8();
    return QJsonDocument::fromJson(raw).array().toVariantList();
}

bool QmlSessionBridge::inWatchlist(const QString &title, const QString &type) const
{
    const QVariantList list = watchlist();
    for (const QVariant &v : list) {
        const QVariantMap m = v.toMap();
        if (m.value(QStringLiteral("title")).toString() == title
            && m.value(QStringLiteral("type")).toString() == type)
            return true;
    }
    return false;
}

void QmlSessionBridge::toggleWatchlist(const QVariantMap &item)
{
    const QString title = item.value(QStringLiteral("title")).toString();
    const QString type = item.value(QStringLiteral("type")).toString();
    if (title.isEmpty()) return;
    QVariantList list = watchlist();
    bool removed = false;
    for (int i = 0; i < list.size(); ++i) {
        const QVariantMap m = list[i].toMap();
        if (m.value(QStringLiteral("title")).toString() == title
            && m.value(QStringLiteral("type")).toString() == type) {
            list.removeAt(i); removed = true; break;
        }
    }
    if (!removed) list.prepend(item);
    QSettings().setValue(QStringLiteral("watchlist"),
                         QString::fromUtf8(QJsonDocument(QJsonArray::fromVariantList(list)).toJson(QJsonDocument::Compact)));
    emit watchlistChanged();
}

QVariantMap QmlSessionBridge::torrentPage(const QString &infoHash) const
{
    const int row = m_session->torrentIndexByInfoHash(infoHash);
    if (row < 0) return {};
    if (isGameTorrent(row)) return { { QStringLiteral("kind"), QStringLiteral("game") } };
    // Only a title TMDB matched has a page to open: a guess from the file name
    // would land on somebody else's film.
    if (!m_resolver || !m_resolver->hasCached(infoHash)) return {};
    const auto meta = m_resolver->cached(infoHash);
    if (!meta.valid || meta.tmdbId <= 0
        || (meta.contentType != ContentType::Movie && meta.contentType != ContentType::Series))
        return {};
    const QString kind = meta.contentType == ContentType::Series ? QStringLiteral("series") : QStringLiteral("movie");
    return { { QStringLiteral("kind"), kind },
             { QStringLiteral("type"), kind },
             { QStringLiteral("title"), meta.title },
             { QStringLiteral("year"), meta.year > 0 ? QString::number(meta.year) : QString() },
             { QStringLiteral("tmdbId"), meta.tmdbId },
             { QStringLiteral("poster"), meta.posterPath.isEmpty() ? QString()
                                         : QUrl::fromLocalFile(meta.posterPath).toString() } };
}
