// SPDX-License-Identifier: MIT
// Copyright (c) 2024-2026 Mateus Cruz
// See LICENSE file for details

#include "bridges/qmlposterbridge.h"
#include "torrent/sessionmanager.h"
#include "services/metadata/metadataresolver.h"
#include "services/discovery/discoveryservice.h"
#include "services/metadata/episodegroup.h"
#include "services/metadata/nameparser.h"
#include "services/metadata/episodegroup.h"
#include "bridges/librarygroups.h"
#include "services/integrations/rssmanager.h"
#include "services/discovery/addonmanager.h"
#include "services/platform/logger.h"
#include "services/platform/qrcodegen.h"
#include "services/platform/utils.h"
#include "services/platform/translator.h"
#include "services/integrations/geoip.h"
#include "services/integrations/discordrpc.h"
#include "services/integrations/updater.h"
#include "services/integrations/notifier.h"
#include "services/security/secretstore.h"
#include "webui/webserver.h"
#include <QCryptographicHash>
#include <QNetworkAccessManager>
#include <QNetworkRequest>
#include <QNetworkReply>
#include <QDateTime>

#include <QNetworkInterface>

#include <QClipboard>
#include <QDesktopServices>
#include <QDir>
#include <QDirIterator>
#include <QProcess>
#include <QFile>
#include <QFileInfo>
#include <QGuiApplication>
#include <QApplication>
#include <QWindow>
#include <QEvent>
#ifdef Q_OS_WIN
#  include <windows.h>
#  include <dwmapi.h>
#  ifndef DWMWA_USE_IMMERSIVE_DARK_MODE
#    define DWMWA_USE_IMMERSIVE_DARK_MODE 20
#  endif
#endif
#include <QCoreApplication>
#include <QStyleHints>
#include <QPainter>
#include <QSvgRenderer>
#include <QJsonDocument>
#include <QJsonArray>
#include <QJsonObject>
#include <QJsonValue>
#include <cstring>
#include <algorithm>
#include <limits>
#include <QRandomGenerator>
#include <QRegularExpression>
#include <QSettings>
#include <QStandardPaths>
#include <QUrl>

#include <libtorrent/torrent_info.hpp>
#include <libtorrent/file_storage.hpp>
#include <libtorrent/create_torrent.hpp>
#include <libtorrent/bencode.hpp>
#include <libtorrent/version.hpp>
#include <openssl/opensslv.h>
#include <boost/version.hpp>
#include <memory>
#include <sstream>

QmlPosterModel::QmlPosterModel(IEngine *session, MetadataResolver *resolver,
                               QObject *parent)
    : QAbstractListModel(parent), m_session(session), m_resolver(resolver)
{
    m_rowHashes = sessionHashes();
}

// What the views were told, not the session's live count: the two differ for
// the moment between a change in the session and the signal for it.
int QmlPosterModel::rowCount(const QModelIndex &parent) const
{
    return parent.isValid() ? 0 : int(m_rowHashes.size());
}

QStringList QmlPosterModel::sessionHashes() const
{
    const int n = m_session->torrentCount();
    QStringList out;
    out.reserve(n);
    for (int i = 0; i < n; ++i) out << m_session->torrentHashAt(i);
    return out;
}

// Time-to-complete for the classic view. "" when done, "∞" when stalled (no rate
// but bytes remaining). Compact d/h/m/s like qBittorrent.
static QString formatEta(const TorrentInfo &info)
{
    if (info.completed || info.finished) return {};
    const qint64 remaining = info.totalSize - info.totalDone;
    if (remaining <= 0) return {};
    if (info.downloadRate <= 0) return QStringLiteral("∞");
    qint64 secs = remaining / info.downloadRate;
    if (secs >= 100 * 24 * 3600) return QStringLiteral("∞");   // cap absurd ETAs
    const qint64 d = secs / 86400; secs %= 86400;
    const qint64 h = secs / 3600;  secs %= 3600;
    const qint64 m = secs / 60;    secs %= 60;
    if (d > 0) return QStringLiteral("%1d %2h").arg(d).arg(h);
    if (h > 0) return QStringLiteral("%1h %2m").arg(h).arg(m);
    if (m > 0) return QStringLiteral("%1m %2s").arg(m).arg(secs);
    return QStringLiteral("%1s").arg(secs);
}

QVariant QmlPosterModel::data(const QModelIndex &index, int role) const
{
    if (!index.isValid() || index.row() >= m_rowHashes.size()
            || index.row() >= m_session->torrentCount())
        return {};

    TorrentInfo info = m_session->torrentAt(index.row());
    QString hash = m_session->torrentHashAt(index.row());

    switch (role) {
    case NameRole:       return info.name;
    case StateKeyRole:   return torrentStateKey(info);
    case InfoHashRole:   return hash;
    case ProgressRole:   return static_cast<qreal>(info.progress);
    case PosterPathRole: {
        if (m_resolver && m_resolver->hasCached(hash)) {
            auto meta = m_resolver->cached(hash);
            if (meta.valid && !meta.posterPath.isEmpty()) {
                // Poster files are keyed by info-hash, so "fix cover" overwrites
                // the same path: append the file's mtime so the URL changes and
                // QML's (cache:true) Image actually reloads the new art.
                const qint64 mt = QFileInfo(meta.posterPath).lastModified().toMSecsSinceEpoch();
                return meta.posterPath + QStringLiteral("?v=") + QString::number(mt);
            }
        }
        return QString();
    }
    case MetaTitleRole: {
        const ParsedName pn = NameParser::parse(info.name);
        QString title;
        if (m_resolver && m_resolver->hasCached(hash)) {
            auto meta = m_resolver->cached(hash);
            if (meta.valid) title = meta.title;
        }
        // No resolved cover yet (or the lookup failed): fall back to the parsed
        // title (grid/list tiles were blank on placeholder posters), then to the
        // raw name if parsing strips everything.
        if (title.isEmpty()) title = pn.cleanTitle.trimmed();
        if (title.isEmpty()) title = info.name;
        // For an episode, append SxxExx so several episodes of the same show are
        // distinguishable: they share one resolved cover/title otherwise. Not
        // for a pack: "Bleach - 001 ~ 366" read as S01E01 under 366 episodes.
        const EpisodeTag tag = EpisodeGroup::classify(info.name);
        if (pn.contentType == ContentType::Series && !tag.pack && tag.season >= 0 && tag.episode >= 0)
            title += QStringLiteral(" S%1E%2")
                         .arg(tag.season, 2, 10, QLatin1Char('0'))
                         .arg(tag.episode, 2, 10, QLatin1Char('0'));
        return title;
    }
    case StateStringRole: return info.stateString;
    case StateDetailRole: return info.stateDetail;
    case StateDetailShortRole: return info.stateDetailShort;
    case DownSpeedRole:   return formatSpeed(info.downloadRate);
    case UpSpeedRole:     return formatSpeed(info.uploadRate);
    case SizeRole:        return formatSize(info.totalSize);
    case CategoryRole:    return info.category;
    case AutoCategoryRole: {
        // Resolver first: a TMDB/IGDB hit is a far better answer than the name.
        // Deliberately avoids filesAt(): that is a blocking call into the
        // libtorrent thread and this role is read while filtering.
        if (m_resolver && !hash.isEmpty() && m_resolver->hasCached(hash)) {
            const MetadataResult meta = m_resolver->cached(hash);
            if (meta.valid) {
                switch (meta.contentType) {
                case ContentType::Movie:  return QStringLiteral("Movies");
                case ContentType::Series: return QStringLiteral("Series");
                case ContentType::Game:   return QStringLiteral("Games");
                case ContentType::Unknown: break;
                }
            }
        }
        switch (NameParser::parse(info.name).contentType) {
        case ContentType::Movie:  return QStringLiteral("Movies");
        case ContentType::Series: return QStringLiteral("Series");
        case ContentType::Game:   return QStringLiteral("Games");
        case ContentType::Unknown: break;
        }
        // Not a title: what kind of file it is (an installer, an archive, a
        // disc image, music). The kind already worked out for the tile when it
        // was drawn, else the name's own extension (a single-file torrent's).
        {
            QString ext = hash.isEmpty() ? QString() : m_fileKindCache.value(hash);
            if (ext.isEmpty()) {
                const int dot = info.name.lastIndexOf(QLatin1Char('.'));
                if (dot > 0 && info.name.size() - dot <= 9) ext = info.name.mid(dot + 1);
            }
            const QString byType = categoryForExtension(ext);
            if (!byType.isEmpty()) return byType;
        }
        return QString();
    }
    case FileKindRole: {
        if (!hash.isEmpty()) {
            const auto it = m_fileKindCache.constFind(hash);
            if (it != m_fileKindCache.constEnd())
                return *it;
        }
        // A magnet without metadata has no files yet: nothing to name. The
        // size is no gate: a direct download whose server sends no length
        // knows its file name from the start, and showed no kind until done.
        const auto files = m_session->filesAt(index.row());
        if (files.empty())
            return QString();
        // Biggest file, not the first: a release folder carries samples, nfos
        // and screenshots, and the payload is the one that matters.
        QString best;
        qint64 bestSize = -1;
        for (const auto &f : files) {
            if (f.size <= bestSize) continue;
            QString p = f.path;
            if (p.endsWith(QLatin1String(".!bt"))) p.chop(4);   // still downloading
            const int dot = p.lastIndexOf(QLatin1Char('.'));
            if (dot < 0 || dot == p.size() - 1) continue;
            const QString ext = p.mid(dot + 1);
            // A "extension" that long is a dot in the name, not a suffix.
            if (ext.size() > 5) continue;
            bestSize = f.size;
            best = ext.toUpper();
        }
        // No usable extension: an extension-less payload, or a name whose only
        // dot belongs to the title. Fall back to what the torrent *is*, which
        // the library already works out for the category filter. A tile with
        // nothing but a title reads as broken, and "GAME" still answers the
        // question the cover would have.
        if (best.isEmpty()) {
            // Resolver before the parser, same order the category filter uses:
            // a plain "Elden Ring" or "Hogwarts Legacy" parses as Unknown, and
            // only the IGDB/TMDB hit knows what it is.
            ContentType kind = ContentType::Unknown;
            if (m_resolver && !hash.isEmpty() && m_resolver->hasCached(hash)) {
                const MetadataResult meta = m_resolver->cached(hash);
                if (meta.valid) kind = meta.contentType;
            }
            if (kind == ContentType::Unknown)
                kind = NameParser::parse(info.name).contentType;
            switch (kind) {
            case ContentType::Movie:  best = QStringLiteral("MOVIE");  break;
            case ContentType::Series: best = QStringLiteral("SERIES"); break;
            case ContentType::Game:   best = QStringLiteral("GAME");   break;
            case ContentType::Unknown: break;
            }
        }
        // Only a real answer is cached: an empty one means we asked too early
        // (metadata or the resolver still in flight) and must be retried.
        if (!hash.isEmpty() && !best.isEmpty())
            m_fileKindCache.insert(hash, best);
        return best;
    }
    case NumPeersRole:    return info.numPeers;
    case DownRateRole:    return info.downloadRate;
    case UpRateRole:      return info.uploadRate;
    case SizeBytesRole:   return static_cast<qint64>(info.totalSize);
    case NumSeedsRole:    return info.numSeeds;
    case RatioRole:       return info.ratio;
    case AvailabilityRole: return info.availability;
    case EtaRole:         return formatEta(info);
    case DownloadedRole:  return formatSize(info.totalDone);
    case PlayableRole: {
        // authoritative movie test, same file rule as the game classifier:
        // any .exe ⇒ game (not playable here); a video with no .exe ⇒ movie.
        if (!hash.isEmpty()) {
            const auto it = m_playableCache.constFind(hash);
            if (it != m_playableCache.constEnd())
                return *it;
        }
        // A magnet with no metadata yet has no files to judge; don't cache the
        // "no" or the verdict would stick after the file list arrives.
        if (info.totalSize <= 0)
            return false;
        bool hasVideo = false, hasExe = false;
        static const QStringList vExt = {".mp4",".mkv",".avi",".mov",".wmv",".flv",".webm",".m4v",".ts",".mpg",".mpeg",".m2ts"};
        for (const auto &f : m_session->filesAt(index.row())) {
            QString fp = f.path.toLower();
            if (fp.endsWith(QLatin1String(".!bt"))) fp.chop(4);
            if (fp.endsWith(QLatin1String(".exe"))) { hasExe = true; break; }
            for (const auto &e : vExt) if (fp.endsWith(e)) { hasVideo = true; break; }
        }
        const bool playable = hasVideo && !hasExe;
        if (!hash.isEmpty())
            m_playableCache.insert(hash, playable);
        return playable;
    }
    case YearRole: {
        if (m_resolver && m_resolver->hasCached(hash)) {
            auto meta = m_resolver->cached(hash);
            if (meta.valid) return meta.year;
        }
        return 0;
    }
    case GenresRole: {
        if (m_resolver && m_resolver->hasCached(hash)) {
            auto meta = m_resolver->cached(hash);
            if (meta.valid && !meta.genres.isEmpty())
                return QStringList(meta.genres.mid(0, 2)).join(QStringLiteral(", "));
        }
        return QString();
    }
    case QueuePosRole:    return info.queuePos;
    case ShowTmdbRole:    return showInfo(hash, info.name).tmdbId;
    case ShowKeyRole:     return showInfo(hash, info.name).key;
    case ShowTitleRole:   return showInfo(hash, info.name).title;
    case SeasonRole:      return showInfo(hash, info.name).season;
    case EpisodeRole:     return showInfo(hash, info.name).episode;
    case CollectionIdRole:   return showInfo(hash, info.name).collectionId;
    case CollectionNameRole: return showInfo(hash, info.name).collectionName;
    }
    return {};
}

QmlPosterModel::ShowInfo QmlPosterModel::showInfo(const QString &hash, const QString &name) const
{
    const auto hit = m_showCache.constFind(hash);
    if (hit != m_showCache.constEnd() && hit->forName == name)
        return *hit;

    ShowInfo out;
    out.forName = name;
    const ParsedName pn = NameParser::parse(name);
    bool series = pn.contentType == ContentType::Series;
    // The resolver outranks the name, both ways: a show added from the Hub
    // carries only its title until the metadata lands, and a film whose name
    // happens to parse like an episode must not join a series.
    if (m_resolver && !hash.isEmpty() && m_resolver->hasCached(hash)) {
        const MetadataResult meta = m_resolver->cached(hash);
        if (meta.valid && meta.contentType != ContentType::Unknown) {
            series = meta.contentType == ContentType::Series;
            if (series) {
                out.tmdbId = meta.tmdbId;
                out.title = meta.title;
            } else if (meta.contentType == ContentType::Movie && meta.collectionId > 0) {
                out.collectionId = meta.collectionId;
                out.collectionName = meta.collectionName;
            }
        }
    }
    if (series) {
        out.key = LibraryGroups::nameKey(pn.cleanTitle);
        if (out.key.isEmpty()) out.key = LibraryGroups::nameKey(out.title);
        if (out.title.isEmpty()) out.title = pn.cleanTitle.trimmed();
        const EpisodeTag tag = EpisodeGroup::classify(name);
        out.season = tag.season >= 0 ? tag.season : pn.season;
        out.episode = tag.episode >= 0 ? tag.episode : (tag.pack ? -1 : pn.episode);
        // Nothing to group by: no id and no name left after parsing.
        if (out.key.isEmpty() && out.tmdbId <= 0) out = ShowInfo{name};
        out.collectionId = 0;   // an episode groups as its show
        out.collectionName.clear();
    }
    if (!hash.isEmpty())
        m_showCache.insert(hash, out);
    return out;
}

QHash<int, QByteArray> QmlPosterModel::roleNames() const
{
    return {
        {NameRole,        "torrentName"},
        {StateKeyRole,    "stateKey"},
        {InfoHashRole,    "infoHash"},
        {ProgressRole,    "progress"},
        {PosterPathRole,  "posterPath"},
        {MetaTitleRole,   "metaTitle"},
        {StateStringRole, "stateString"},
        {StateDetailRole, "stateDetail"},
        {StateDetailShortRole, "stateDetailShort"},
        {DownSpeedRole,   "downSpeed"},
        {UpSpeedRole,     "upSpeed"},
        {CategoryRole,    "category"},
        {NumPeersRole,    "numPeers"},
        {DownRateRole,    "downRate"},
        {UpRateRole,      "upRate"},
        {SizeRole,        "size"},
        {SizeBytesRole,   "sizeBytes"},
        {NumSeedsRole,    "numSeeds"},
        {RatioRole,       "ratio"},
        {AvailabilityRole, "availability"},
        {EtaRole,         "eta"},
        {DownloadedRole,  "downloaded"},
        {PlayableRole,    "playable"},
        {YearRole,        "year"},
        {GenresRole,      "genres"},
        {QueuePosRole,    "queuePos"},
        {AutoCategoryRole, "autoCategory"},
        {FileKindRole,    "fileKind"},
        {ShowTmdbRole,    "showTmdb"},
        {ShowKeyRole,     "showKey"},
        {ShowTitleRole,   "showTitle"},
        {SeasonRole,      "season"},
        {EpisodeRole,     "episode"},
        {CollectionIdRole,   "collectionId"},
        {CollectionNameRole, "collectionName"}
    };
}

void QmlPosterModel::moveRow(int from, int to)
{
    const int n = int(m_rowHashes.size());
    if (from < 0 || to < 0 || from == to || from >= n || to >= n) { syncRows(); return; }
    // A queue move animates as a move only when the session already shows it
    // (in the engine's own process it does; across the IPC split the next
    // snapshot brings it, and syncRows() takes it from there).
    QStringList moved = m_rowHashes;
    moved.move(from, to);
    if (sessionHashes() != moved) {
        if (syncRows()) emitRows(true);
        return;
    }
    const int destRow = to > from ? to + 1 : to;
    beginMoveRows(QModelIndex(), from, from, QModelIndex(), destRow);
    m_rowHashes = moved;
    endMoveRows();
}

bool QmlPosterModel::syncRows()
{
    const QStringList cur = sessionHashes();
    if (cur == m_rowHashes) return false;

    // Keep the rows whose torrent is still there, in the session's order;
    // whatever does not fit that order goes and comes back where it now is.
    const int oldN = int(m_rowHashes.size());
    QVector<int> keptAt(oldN, -1);
    QVector<bool> used(cur.size(), false);
    for (int i = 0, from = 0; i < oldN; ++i) {
        const int k = int(cur.indexOf(m_rowHashes.at(i), from));
        if (k < 0) continue;
        keptAt[i] = k;
        used[k] = true;
        from = k + 1;
    }
    for (int i = oldN - 1; i >= 0;) {
        if (keptAt[i] >= 0) { --i; continue; }
        const int last = i;
        while (i >= 0 && keptAt[i] < 0) --i;
        const int first = i + 1;
        beginRemoveRows(QModelIndex(), first, last);
        m_rowHashes.remove(first, last - first + 1);
        endRemoveRows();
    }
    // What is left now matches the session up to each gap: insert the gaps.
    for (int p = 0; p < cur.size();) {
        if (used[p]) { ++p; continue; }
        int q = p;
        while (q + 1 < cur.size() && !used[q + 1]) ++q;
        beginInsertRows(QModelIndex(), p, q);
        for (int k = p; k <= q; ++k) m_rowHashes.insert(k, cur.at(k));
        endInsertRows();
        p = q + 1;
    }
    return true;
}

void QmlPosterModel::emitRows(bool fullRoles)
{
    const int n = int(m_rowHashes.size());
    if (n <= 0) return;
    // The per-second tick only changes live stats; re-reading the immutable
    // roles (poster/name/size) every tick re-ran the cover's layer+MultiEffect
    // pipeline and made the proxy re-sort live. Send only the volatile roles on
    // the tick; full edits (rename/category/restore) use fullRoles.
    static const QList<int> volatileRoles = {
        ProgressRole, StateKeyRole, StateStringRole, StateDetailRole,
        StateDetailShortRole,
        DownSpeedRole, UpSpeedRole, NumPeersRole, DownRateRole, UpRateRole,
        // size resolves once a magnet's metadata arrives: without it the grid
        // (and list) stay stuck at "0 B" until some full refresh happens.
        SizeRole, SizeBytesRole, DownloadedRole,
        // queue position shifts as items are added / finish / are reordered
        QueuePosRole };
    if (fullRoles)
        emit dataChanged(index(0), index(n - 1));
    else
        emit dataChanged(index(0), index(n - 1), volatileRoles);
}

// A row that stayed may have been read while the list under it was shifting,
// so after any change in which rows there are, every role is sent again.
void QmlPosterModel::refresh()      { emitRows(syncRows()); }
void QmlPosterModel::refreshFull()  { m_showCache.clear(); syncRows(); emitRows(true); }

// The engine names an index, but across the IPC split its snapshot can still
// hold the old list: the rows follow the session's hashes, not the index.
void QmlPosterModel::removeRow(int)
{
    if (syncRows()) emitRows(true);
}

void QmlPosterModel::posterResolved(const QString &hash)
{
    m_showCache.remove(hash);
    // No early return: a hash can legitimately back more than one row (a resume
    // round-trip mid-add, or a list that predates the addMagnet duplicate guard).
    // Stopping at the first match left the other tile blank with no way to fix it.
    for (int row = 0; row < m_rowHashes.size(); ++row) {
        if (m_rowHashes.at(row) == hash) {
            emit dataChanged(index(row), index(row),
                             {PosterPathRole, MetaTitleRole, YearRole, GenresRole,
                              AutoCategoryRole, ShowTmdbRole, ShowKeyRole, ShowTitleRole,
                              CollectionIdRole, CollectionNameRole});
        }
    }
}

// Filter proxy

QmlTorrentFilterProxy::QmlTorrentFilterProxy(QObject *parent)
    : QSortFilterProxyModel(parent) {}

void QmlTorrentFilterProxy::setFilterState(const QString &state)
{
    if (state == m_filterState) return;
    m_filterState = state;
    invalidateFilter();
}

void QmlTorrentFilterProxy::setCategoryFilter(const QString &category)
{
    if (category == m_categoryFilter) return;
    m_categoryFilter = category;
    invalidateFilter();
}

void QmlTorrentFilterProxy::setSearchText(const QString &text)
{
    if (text == m_searchText) return;
    m_searchText = text;
    invalidateFilter();
}

void QmlTorrentFilterProxy::setSortColumn(const QString &column, bool ascending)
{
    m_sortColumn = column;
    sort(0, ascending ? Qt::AscendingOrder : Qt::DescendingOrder);
}

void QmlTorrentFilterProxy::clearSort()
{
    m_sortColumn.clear();
    sort(-1);
}

bool QmlTorrentFilterProxy::lessThan(const QModelIndex &l, const QModelIndex &r) const
{
    const QAbstractItemModel *src = sourceModel();
    if (!src) return false;

    auto raw = [&](int role) {
        return std::make_pair(src->data(l, role), src->data(r, role));
    };

    if (m_sortColumn == QStringLiteral("name") || m_sortColumn.isEmpty()) {
        auto [a, b] = raw(QmlPosterModel::NameRole);
        return a.toString().toLower() < b.toString().toLower();
    }
    if (m_sortColumn == QStringLiteral("size")) {
        auto [a, b] = raw(QmlPosterModel::SizeBytesRole);
        return a.toLongLong() < b.toLongLong();
    }
    if (m_sortColumn == QStringLiteral("progress")) {
        auto [a, b] = raw(QmlPosterModel::ProgressRole);
        return a.toReal() < b.toReal();
    }
    if (m_sortColumn == QStringLiteral("down")) {
        auto [a, b] = raw(QmlPosterModel::DownRateRole);
        return a.toInt() < b.toInt();
    }
    if (m_sortColumn == QStringLiteral("up")) {
        auto [a, b] = raw(QmlPosterModel::UpRateRole);
        return a.toInt() < b.toInt();
    }
    if (m_sortColumn == QStringLiteral("state")) {
        auto [a, b] = raw(QmlPosterModel::StateStringRole);
        return a.toString() < b.toString();
    }
    if (m_sortColumn == QStringLiteral("category")) {
        auto [a, b] = raw(QmlPosterModel::CategoryRole);
        return a.toString() < b.toString();
    }
    if (m_sortColumn == QStringLiteral("peers")) {
        auto [a, b] = raw(QmlPosterModel::NumPeersRole);
        return a.toInt() < b.toInt();
    }
    if (m_sortColumn == QStringLiteral("seeds")) {
        auto [a, b] = raw(QmlPosterModel::NumSeedsRole);
        return a.toInt() < b.toInt();
    }
    if (m_sortColumn == QStringLiteral("ratio")) {
        auto [a, b] = raw(QmlPosterModel::RatioRole);
        return a.toReal() < b.toReal();
    }
    if (m_sortColumn == QStringLiteral("avail")) {
        auto [a, b] = raw(QmlPosterModel::AvailabilityRole);
        return a.toReal() < b.toReal();
    }
    if (m_sortColumn == QStringLiteral("eta")) {
        // sort by real time-to-finish: remaining/rate. Stalled (no rate) sorts last.
        auto secs = [&](const QModelIndex &i) -> qint64 {
            const qint64 rate = src->data(i, QmlPosterModel::DownRateRole).toInt();
            const qint64 rem = src->data(i, QmlPosterModel::SizeBytesRole).toLongLong()
                               * (1.0 - src->data(i, QmlPosterModel::ProgressRole).toReal());
            if (rem <= 0) return -1;                 // done → top when ascending
            if (rate <= 0) return std::numeric_limits<qint64>::max();   // stalled → bottom
            return rem / rate;
        };
        return secs(l) < secs(r);
    }
    return false;
}

int QmlTorrentFilterProxy::mapToSource(int proxyRow) const
{
    if (proxyRow < 0 || proxyRow >= rowCount()) return -1;
    return QSortFilterProxyModel::mapToSource(index(proxyRow, 0)).row();
}

int QmlTorrentFilterProxy::mapFromSource(int sourceRow) const
{
    if (!sourceModel() || sourceRow < 0 || sourceRow >= sourceModel()->rowCount())
        return -1;
    QModelIndex src = sourceModel()->index(sourceRow, 0);
    return QSortFilterProxyModel::mapFromSource(src).row();
}

// The built-in category a file type belongs to, by its extension; empty for
// video (named by what it is: a movie, an episode) and anything unknown.
QString QmlPosterModel::categoryForExtension(const QString &extension)
{
    static const QHash<QString, QString> map = [] {
        QHash<QString, QString> m;
        auto put = [&m](const char *cat, std::initializer_list<const char *> exts) {
            for (const char *e : exts) m.insert(QLatin1String(e), QLatin1String(cat));
        };
        // disc images sit with archives: both are a container to open (TeoVeo)
        put("Compressed", {"zip", "rar", "7z", "tar", "gz", "tgz", "xz", "bz2", "zst", "cab",
                           "iso", "img", "bin", "cue", "nrg", "mdf", "dmg", "vhd", "vhdx"});
        put("Apps", {"exe", "msi", "msix", "appx", "apk", "appimage", "deb", "rpm", "pkg", "bat", "jar"});
        put("Music", {"mp3", "flac", "wav", "ogg", "oga", "m4a", "aac", "opus", "wma", "alac", "ape", "aiff"});
        put("Images", {"jpg", "jpeg", "png", "gif", "webp", "bmp", "tif", "tiff", "heic", "avif", "svg", "psd", "raw"});
        put("Documents", {"pdf", "epub", "mobi", "azw3", "djvu", "doc", "docx", "odt", "rtf", "txt",
                          "xls", "xlsx", "ods", "csv", "ppt", "pptx", "odp", "cbz", "cbr"});
        put("Torrent", {"torrent"});
        return m;
    }();
    return map.value(extension.toLower());
}

QString QmlTorrentFilterProxy::effectiveCategory(const QModelIndex &idx) const
{
    const QAbstractItemModel *src = sourceModel();
    if (!src) return {};
    QString cat = src->data(idx, QmlPosterModel::CategoryRole).toString();
    // A direct download carries its file type as its category ("zip",
    // "pdf"), for the chip on its tile: no category in the menu is called
    // that, so it was in none. Its type's category is where it belongs.
    if (!cat.isEmpty() && cat == cat.toLower() && cat.size() <= 8) {
        const QString byType = QmlPosterModel::categoryForExtension(cat);
        if (!byType.isEmpty()) return byType;
    }
    if (cat.isEmpty())
        cat = src->data(idx, QmlPosterModel::AutoCategoryRole).toString();
    return cat;
}

QVariantMap QmlTorrentFilterProxy::categoryCounts() const
{
    QVariantMap out;
    const QAbstractItemModel *src = sourceModel();
    if (!src) return out;
    for (int r = 0, n = src->rowCount(); r < n; ++r) {
        const QString cat = effectiveCategory(src->index(r, 0));
        if (cat.isEmpty()) continue;
        out[cat] = out.value(cat, 0).toInt() + 1;
    }
    return out;
}

bool QmlTorrentFilterProxy::filterAcceptsRow(int sourceRow, const QModelIndex &sourceParent) const
{
    const QAbstractItemModel *src = sourceModel();
    if (!src) return true;
    QModelIndex idx = src->index(sourceRow, 0, sourceParent);

    if (!m_searchText.isEmpty()) {
        QString name = src->data(idx, QmlPosterModel::NameRole).toString();
        QString meta = src->data(idx, QmlPosterModel::MetaTitleRole).toString();
        if (!name.contains(m_searchText, Qt::CaseInsensitive)
            && !meta.contains(m_searchText, Qt::CaseInsensitive))
            return false;
    }

    if (!m_categoryFilter.isEmpty()) {
        // Manual category wins where the user set one; otherwise fall back to
        // what the torrent is. Comparing only against the manual field hid
        // every item, because nothing carries a manual category by default.
        if (effectiveCategory(idx) != m_categoryFilter)
            return false;
    }

    if (m_filterState == QStringLiteral("all"))
        return true;

    if (m_filterState == QStringLiteral("active")) {
        // active = actually transferring (down or up), matching activeCount
        return src->data(idx, QmlPosterModel::DownRateRole).toLongLong() > 0
            || src->data(idx, QmlPosterModel::UpRateRole).toLongLong() > 0;
    }
    QString key = src->data(idx, QmlPosterModel::StateKeyRole).toString();
    // Done is finished, whether or not it is still seeding; Problems is
    // whatever needs a hand (files gone, an engine error).
    if (m_filterState == QStringLiteral("completed"))
        return key == QStringLiteral("completed") || key == QStringLiteral("seeding");
    if (m_filterState == QStringLiteral("problems"))
        return key == QStringLiteral("missing") || key == QStringLiteral("error");
    return key == m_filterState;
}

// Session bridge

