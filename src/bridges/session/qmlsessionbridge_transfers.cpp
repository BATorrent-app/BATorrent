// SPDX-License-Identifier: MIT
// Copyright (c) 2024-2026 Mateus Cruz
// See LICENSE file for details
//
// QmlSessionBridge: make-room list + active/seeding/resume projections.

#include "bridges/session/qmlsessionbridge.h"
#include "torrent/sessionmanager.h"
#include "services/metadata/metadataresolver.h"
#include "services/platform/utils.h"
#include "services/discovery/deadreleases.h"

#include <QVariantList>
#include <QVariantMap>
#include <QSettings>
#include <QDateTime>
#include <QTimer>

QVariantList QmlSessionBridge::makeRoomList() const
{
    QVariantList out;
    const int n = m_session->torrentCount();
    out.reserve(n);
    for (int i = 0; i < n; ++i) {
        const TorrentInfo info = m_session->torrentAt(i);
        QVariantMap m;
        m["infoHash"]   = m_session->torrentHashAt(i);
        m["name"]       = info.name;
        m["sizeBytes"]  = static_cast<qint64>(info.totalSize);
        m["size"]       = formatSize(info.totalSize);
        m["addedTime"]  = info.addedTime;
        m["category"]   = info.category;
        m["paused"]     = info.paused;
        m["completed"]  = info.completed || info.finished;
        m["seeding"]    = info.completed && !info.paused && info.uploadRate > 0;
        out << m;
    }
    return out;
}

// A release removed after looking for its metadata a while found nobody: the
// search list and "next episode" keep it at the bottom from then on.
void QmlSessionBridge::noteIfNeverOpened(int row)
{
    const TorrentInfo info = m_session->torrentAt(row);
    if (info.fetchingMetadata && info.fetchingSecs >= DeadReleases::kMinSearchSecs)
        DeadReleases::mark(m_session->torrentHashAt(row));
}

void QmlSessionBridge::removeTorrentByHash(const QString &hash, bool deleteFiles, bool permanent)
{
    if (hash.isEmpty()) return;
    const int n = m_session->torrentCount();
    for (int i = 0; i < n; ++i) {
        if (m_session->torrentHashAt(i) != hash) continue;
        noteIfNeverOpened(i);
        m_session->removeTorrent(i, deleteFiles, permanent);
        if (m_selectedIndex == i) { m_selectedIndex = -1; emit selectionChanged(); emit selectionListsChanged(); }
        return;
    }
}

// Currently-downloading torrents for the nav-rail mini card: cover + name + % +
// down speed. Stable order (torrentAt index) so the QML carousel stays consistent.
QVariantList QmlSessionBridge::activeDownloads() const
{
    QVariantList out;
    const int n = m_session->torrentCount();
    for (int i = 0; i < n; ++i) {   // navigate via hover arrows, so no cap
        const TorrentInfo info = m_session->torrentAt(i);
        // Actually moving, nothing else. Paused and queued ones stay out so this
        // card and the Downloading chip beside it count the same thing under the
        // same word. An empty card is a true statement: nothing is in flight.
        if (info.completed || info.finished || info.paused || info.queued) continue;
        const QString hash = m_session->torrentHashAt(i);
        QString poster;
        QString title = info.name;   // the matched title, not the release name
        if (m_resolver && m_resolver->hasCached(hash)) {
            const auto meta = m_resolver->cached(hash);
            if (!meta.posterPath.isEmpty())
                poster = QUrl::fromLocalFile(meta.posterPath).toString();
            if (!meta.title.isEmpty()) title = meta.title;
        }
        QVariantMap m;
        m["infoHash"]  = hash;
        m["title"]     = title;
        m["progress"]  = double(info.progress);
        m["downSpeed"] = formatSize(info.downloadRate) + QStringLiteral("/s");
        m["paused"]    = info.paused;
        m["poster"]    = poster;
        // active (moving) downloads lead; paused/stalled fall to the back
        if (!info.paused && info.downloadRate > 0) out.prepend(m); else out << m;
    }
    return out;
}

QVariantList QmlSessionBridge::seedingTransfers() const
{
    QVariantList out;
    const int n = m_session->torrentCount();
    for (int i = 0; i < n; ++i) {
        const TorrentInfo info = m_session->torrentAt(i);
        // finished/seeding come straight from libtorrent; `completed` is only the
        // set the user marked by hand. Filtering on that alone made this fallback
        // return nothing while four torrents were visibly seeding.
        if (!info.finished && !info.seeding && !info.completed) continue;
        const QString hash = m_session->torrentHashAt(i);
        QString poster;
        QString title = info.name;   // the matched title, not the release name
        if (m_resolver && m_resolver->hasCached(hash)) {
            const auto meta = m_resolver->cached(hash);
            if (!meta.posterPath.isEmpty())
                poster = QUrl::fromLocalFile(meta.posterPath).toString();
            if (!meta.title.isEmpty()) title = meta.title;
        }
        QVariantMap m;
        m["infoHash"] = hash;
        m["title"]    = title;
        m["progress"] = 1.0;
        m["seeding"]  = true;
        m["paused"]   = info.paused;
        m["upSpeed"]  = formatSize(info.uploadRate) + QStringLiteral("/s");
        m["ratio"]    = QString::number(double(info.ratio), 'f', 2);
        m["poster"]   = poster;
        // actively-uploading torrents first so the card leads with live sharing
        if (info.uploadRate > 0) out.prepend(m); else out << m;
    }
    return out;
}

// Continue watching / playing for the nav-rail slot when you're on the Downloads
// tab (the downloads are already on screen there, so show what's resumable instead).
//
// Building it asks the engine for the movie and game libraries over a
// synchronous call that runs the event loop. Done inside the getter, a stats
// tick arriving meanwhile re-evaluated the bindings reading it while they were
// being evaluated (QML: binding loop on the carousel's resumeList and
// dlItem). So the getter only hands back the last list and, when it is over
// 8 s old, queues a rebuild that runs outside any binding.
QVariantList QmlSessionBridge::resumeItems() const
{
    const qint64 now = QDateTime::currentSecsSinceEpoch();
    if (!m_resumeQueued && (m_resumeBuiltAt == 0 || now - m_resumeBuiltAt >= 8)) {
        m_resumeQueued = true;
        QTimer::singleShot(0, const_cast<QmlSessionBridge *>(this), [this]() {
            const_cast<QmlSessionBridge *>(this)->rebuildResumeItems();
        });
    }
    return m_resumeItems;
}

void QmlSessionBridge::rebuildResumeItems()
{
    m_resumeQueued = false;
    m_resumeBuiltAt = QDateTime::currentSecsSinceEpoch();

    auto fmtPlay = [](qint64 s) {
        const qint64 h = s / 3600, m = (s % 3600) / 60;
        return h > 0 ? QStringLiteral("%1h %2m").arg(h).arg(m) : QStringLiteral("%1m").arg(m);
    };
    QVector<QPair<qint64, QVariantMap>> rows;   // (recency ms, item)
    QSet<QString> started;   // torrents with a video left in the middle
    {
        const QSettings s;
        for (const QString &key : s.childKeys()) {   // resume_<hash>_<file>, and _dur/_at/_watched beside it
            const QStringList part = key.split(QLatin1Char('_'));
            if (part.size() == 3 && part.first() == QLatin1String("resume") && s.value(key).toLongLong() > 0)
                started.insert(part.at(1));
        }
    }
    for (const QVariant &v : movieItems(&started)) {
        const QVariantMap mv = v.toMap();
        if (mv.value(QStringLiteral("resumeMs")).toLongLong() <= 0) continue;
        const double pct = mv.value(QStringLiteral("watchedPct")).toDouble();
        QVariantMap o;
        o["kind"] = QStringLiteral("movie");
        o["infoHash"]  = mv.value(QStringLiteral("infoHash"));
        o["fileIndex"] = mv.value(QStringLiteral("fileIndex"));
        o["title"]     = mv.value(QStringLiteral("title"));
        o["poster"]    = mv.value(QStringLiteral("poster"));
        o["progress"]  = pct;
        o["metric"]    = QString::number(int(pct * 100)) + QStringLiteral("%");
        // the episode being continued, for the chip ("S01E02")
        const int fi = mv.value(QStringLiteral("fileIndex")).toInt();
        for (const QVariant &vv : mv.value(QStringLiteral("videos")).toList()) {
            const QVariantMap vf = vv.toMap();
            if (vf.value(QStringLiteral("idx")).toInt() != fi) continue;
            const QString code = vf.value(QStringLiteral("code")).toString();
            if (!code.isEmpty()) o["code"] = code;
            break;
        }
        rows.append({ mv.value(QStringLiteral("resumeAt")).toLongLong(), o });
    }
    for (const QVariant &v : gameItems(true)) {
        const QVariantMap g = v.toMap();
        if (g.value(QStringLiteral("lastPlayed")).toLongLong() <= 0) continue;
        QVariantMap o;
        o["kind"] = QStringLiteral("game");
        o["infoHash"] = g.value(QStringLiteral("infoHash"));
        o["title"]    = g.value(QStringLiteral("title"));
        o["poster"]   = g.value(QStringLiteral("poster"));
        o["progress"] = 0.0;
        o["metric"]   = fmtPlay(g.value(QStringLiteral("playSeconds")).toLongLong());
        rows.append({ g.value(QStringLiteral("lastPlayed")).toLongLong(), o });
    }
    std::sort(rows.begin(), rows.end(), [](const auto &a, const auto &b){ return a.first > b.first; });
    QVariantList out;
    for (int i = 0; i < rows.size() && i < 8; ++i) out << rows[i].second;
    if (out == m_resumeItems) return;
    m_resumeItems = out;
    emit statsChanged();   // the property's notifier: the carousel reads it again
}

