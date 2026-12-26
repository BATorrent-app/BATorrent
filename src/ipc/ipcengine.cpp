// SPDX-License-Identifier: MIT
// Copyright (c) 2024-2026 Mateus Cruz
// See LICENSE file for details

#include "ipc/ipcengine.h"
#include "ipc/ipcserialize.h"
#include "torrent/streamgate.h"
#include "torrent/sessionconfig.h"
#include <QSettings>
#include <QLocalSocket>
#include <QCoreApplication>
#include <QElapsedTimer>
#include <QTimer>
#include <QDataStream>
#include <QDebug>

IpcEngine::IpcEngine(const QString &exePath, QObject *parent)
    : IEngine(parent), m_exePath(exePath)
{
    m_serverName = QStringLiteral("batorrent-engine-%1").arg(QCoreApplication::applicationPid());
}

IpcEngine::~IpcEngine()
{
    m_shuttingDown = true;
    // Flush resume data before tearing the child down, so a clean UI exit saves
    // state just like the in-process path's SessionManager destructor does.
    if (connected()) { call(QStringLiteral("saveResumeData")); m_sock->flush(); }
    if (m_proc) {
        m_proc->terminate();
        if (!m_proc->waitForFinished(3000)) m_proc->kill();
    }
}

void IpcEngine::spawnEngine()
{
    m_proc = new QProcess(this);
    m_proc->setProcessChannelMode(QProcess::ForwardedChannels);   // engine logs to our console
    connect(m_proc, &QProcess::finished, this, &IpcEngine::onProcFinished);
    m_proc->start(m_exePath, { QStringLiteral("--engine"), m_serverName });
}

bool IpcEngine::start()
{
    spawnEngine();
    m_sock = new QLocalSocket(this);
    connect(m_sock, &QLocalSocket::readyRead, this, &IpcEngine::onSocketReadyRead);
    // the server needs a moment to come up: retry the connect briefly
    QElapsedTimer t; t.start();
    while (t.elapsed() < 5000) {
        m_sock->connectToServer(m_serverName);
        if (m_sock->waitForConnected(100)) break;
        m_sock->abort();
    }
    const bool ok = connected();
    if (!ok) { qWarning() << "[ipc] could not connect to engine" << m_serverName; return false; }

    emit engineStatusChanged(true);
    // Pull the engine's initial snapshot synchronously so the first paint has
    // state (and torrentCount()/torrentAt() are valid right after start()).
    QElapsedTimer s; s.start();
    while (!m_gotSnapshot && connected() && s.elapsed() < 2000) {
        if (!m_sock->waitForReadyRead(100)) continue;
        pumpSocket();
    }
    return true;
}

// Signals can't be emitted from const methods, but the IEngine read API is
// const and must pump the socket while blocking: hence the one const_cast.
void IpcEngine::pumpSocket() const
{
    auto *self = const_cast<IpcEngine *>(this);
    m_buf.append(m_sock->readAll());
    ipc::drainFrames(m_buf, [self](ipc::Kind k, const QByteArray &p) { self->handleFrame(k, p); });
}

bool IpcEngine::connected() const
{
    return m_sock && m_sock->state() == QLocalSocket::ConnectedState;
}

void IpcEngine::onProcFinished(int exitCode, QProcess::ExitStatus status)
{
    if (m_shuttingDown) return;
    emit engineStatusChanged(false);
    if (m_sock) m_sock->abort();
    if (m_proc) { m_proc->deleteLater(); m_proc = nullptr; }
    m_gotSnapshot = false;

    // Crash-loop guard: if the engine keeps dying right after launch, stop
    // respawning so we don't pin a core retrying a broken binary forever.
    if (!m_respawnWindow.isValid() || m_respawnWindow.elapsed() > 30000) {
        m_respawnWindow.restart();
        m_respawnCount = 0;
    }
    if (++m_respawnCount > kMaxRespawns) {
        qCritical() << "[ipc] engine exited code" << exitCode << "status" << status
                    << "—" << m_respawnCount << "crashes in <30s, giving up (UI stays up)";
        return;
    }
    qWarning() << "[ipc] engine exited code" << exitCode << "status" << status
               << "— respawn" << m_respawnCount << "of" << kMaxRespawns;
    // Brief backoff before respawn (torrents reload from resume data engine-side).
    QTimer::singleShot(500, this, [this] { if (!m_shuttingDown) start(); });
}

void IpcEngine::onSocketReadyRead()
{
    if (!m_sock) return;
    pumpSocket();
}

void IpcEngine::handleFrame(ipc::Kind kind, const QByteArray &payload)
{
    switch (kind) {
    case ipc::Kind::Hello:
        emit engineStatusChanged(true);
        break;
    case ipc::Kind::Event: {
        QDataStream in(payload); in.setVersion(ipc::kStreamVersion);
        QString name; QByteArray args; in >> name >> args;
        dispatchEvent(name, args);
        break;
    }
    case ipc::Kind::Reply: {
        QDataStream in(payload); in.setVersion(ipc::kStreamVersion);
        quint32 rid = 0; QByteArray res; in >> rid >> res;
        m_replies.insert(rid, res);
        break;
    }
    case ipc::Kind::Ping:      // UI side never receives these
    case ipc::Kind::Pong:
    case ipc::Kind::Request:   // UI → engine only
        break;
    }
}

void IpcEngine::dispatchEvent(const QString &name, const QByteArray &args)
{
    QDataStream in(args); in.setVersion(ipc::kStreamVersion);
    if (name == QLatin1String("snapshot")) {
        in >> m_snap;
        m_gotSnapshot = true;
        emit torrentsUpdated();
    } else if (name == QLatin1String("torrentFinished")) {
        QString n, h; in >> n >> h; emit torrentFinished(n, h);
    } else if (name == QLatin1String("extractionCompleted")) {
        QString h; bool ok; in >> h >> ok; emit extractionCompleted(h, ok);
    } else if (name == QLatin1String("extractionProgress")) {
        QString h; qint32 pct; in >> h >> pct; emit extractionProgress(h, pct);
    } else if (name == QLatin1String("altSpeedsActiveChanged")) {
        bool a; in >> a; m_snap.altSpeedsActive = a; emit altSpeedsActiveChanged(a);
    } else if (name == QLatin1String("portStatusChanged")) {
        qint32 st; in >> st; m_snap.portStatus = st; emit portStatusChanged(st);
    } else if (name == QLatin1String("pieceFinished")) {
        QString h; qint32 piece; in >> h >> piece;
        const QString prefix = h + QLatin1Char(':');
        for (auto it = m_streamGeo.begin(); it != m_streamGeo.end(); ++it)
            if (it.key().startsWith(prefix) && piece >= 0 && piece < it->have.size()) it->have.setBit(piece);
        emit pieceFinished(h, piece);
    } else if (name == QLatin1String("torrentRemoved")) {
        qint32 idx; in >> idx;
        m_streamGeo.clear();   // a torrent re-added later under the same hash starts from nothing
        emit torrentRemoved(idx);
    } else if (name == QLatin1String("torrentError")) {
        QString msg; in >> msg; emit torrentError(msg);
    } else if (name == QLatin1String("suspicious")) {
        QString n; QStringList files; in >> n >> files; emit suspiciousFilesDetected(n, files);
    } else if (name == QLatin1String("killSwitch")) {
        emit killSwitchTriggered();
    } else if (name == QLatin1String("stagedMetadata")) {
        QString h, n; qint64 size; QStringList paths; QList<qint64> sizes;
        in >> h >> n >> size >> paths >> sizes;
        emit stagedMetadata(h, n, size, paths, sizes);
    } else if (name == QLatin1String("torrentAdded")) {
        qint32 idx; QString hash, n, hintTitle; qint64 size; QStringList files; qint32 hintType;
        in >> idx >> hash >> n >> size >> files >> hintTitle >> hintType;
        emit torrentAddedInfo(idx, hash, n, size, files, hintTitle, hintType);
    }
}

// Blocking request→reply. Events arriving mid-wait are still dispatched (so a
// snapshot pushed while we block isn't lost); only the matching Reply ends it.
QByteArray IpcEngine::request(const QString &method, const QByteArray &args) const
{
    if (!connected()) return {};
    // Prune orphaned replies (a reply that landed after its request timed out)
    // so the map can't grow unbounded over a long session.
    if (m_replies.size() > 64) m_replies.clear();
    const quint32 id = m_nextId++;
    QByteArray payload;
    QDataStream out(&payload, QIODevice::WriteOnly);
    out.setVersion(ipc::kStreamVersion);
    out << id << method << args;
    ipc::writeFrame(m_sock, ipc::Kind::Request, payload);
    m_sock->flush();

    QElapsedTimer t; t.start();
    while (connected() && t.elapsed() < 5000) {
        if (m_replies.contains(id)) break;
        if (!m_sock->waitForReadyRead(200)) continue;
        pumpSocket();
    }
    return m_replies.take(id);   // empty if timed out
}

QByteArray IpcEngine::packIndex(int i)
{
    QByteArray a; QDataStream o(&a, QIODevice::WriteOnly); o.setVersion(ipc::kStreamVersion);
    o << qint32(i); return a;
}

// ---- hot-path reads served from the pushed snapshot (no round-trip) ----
int IpcEngine::torrentCount() const { return int(m_snap.rows.size()); }
TorrentInfo IpcEngine::torrentAt(int i) const
{ return (i >= 0 && i < m_snap.rows.size()) ? m_snap.rows.at(i) : TorrentInfo{}; }
QString IpcEngine::torrentHashAt(int i) const
{ return (i >= 0 && i < m_snap.hashes.size()) ? m_snap.hashes.at(i) : QString{}; }
int IpcEngine::torrentIndexByInfoHash(const QString &h) const { return int(m_snap.hashes.indexOf(h)); }
qint64 IpcEngine::globalUploaded() const { return m_snap.globalUploaded; }
qint64 IpcEngine::globalDownloaded() const { return m_snap.globalDownloaded; }
float IpcEngine::globalRatio() const { return m_snap.globalRatio; }
qint64 IpcEngine::sessionUploaded() const { return m_snap.sessionUploaded; }
qint64 IpcEngine::sessionDownloaded() const { return m_snap.sessionDownloaded; }
int IpcEngine::totalTorrentsAdded() const { return m_snap.totalTorrentsAdded; }
int IpcEngine::portStatus() const { return m_snap.portStatus; }
int IpcEngine::listenPort() const { return m_snap.listenPort; }
int IpcEngine::downloadLimit() const
{ QDataStream in(request(QStringLiteral("downloadLimit"))); in.setVersion(ipc::kStreamVersion); qint32 v = 0; in >> v; return v; }
int IpcEngine::uploadLimit() const
{ QDataStream in(request(QStringLiteral("uploadLimit"))); in.setVersion(ipc::kStreamVersion); qint32 v = 0; in >> v; return v; }
bool IpcEngine::dhtEnabled() const { return m_snap.dhtEnabled; }
bool IpcEngine::altSpeedsActive() const { return m_snap.altSpeedsActive; }
DetailedStats IpcEngine::detailedStats() const { return m_snap.detailed; }

// ---- fire-and-forget mutations ----
void IpcEngine::pauseAll()  { call(QStringLiteral("pauseAll")); }
void IpcEngine::resumeAll() { call(QStringLiteral("resumeAll")); }
void IpcEngine::pauseTorrent(int i)  { call(QStringLiteral("pauseTorrent"), packIndex(i)); }
void IpcEngine::resumeTorrent(int i) { call(QStringLiteral("resumeTorrent"), packIndex(i)); }
void IpcEngine::unmarkCompleted(int i) { call(QStringLiteral("unmarkCompleted"), packIndex(i)); }
void IpcEngine::markCompleted(int i)   { call(QStringLiteral("markCompleted"), packIndex(i)); }
void IpcEngine::stopSeedingTorrent(int i) { call(QStringLiteral("stopSeedingTorrent"), packIndex(i)); }
void IpcEngine::forceRecheck(int i)    { call(QStringLiteral("forceRecheck"), packIndex(i)); }
void IpcEngine::forceReannounce(int i) { call(QStringLiteral("forceReannounce"), packIndex(i)); }
void IpcEngine::saveResumeData() { call(QStringLiteral("saveResumeData")); }
void IpcEngine::clearRemovedHistory() { call(QStringLiteral("clearRemovedHistory")); }
void IpcEngine::setAltSpeedsActive(bool a)
{ QByteArray d; QDataStream o(&d, QIODevice::WriteOnly); o.setVersion(ipc::kStreamVersion); o << a; call(QStringLiteral("setAltSpeedsActive"), d); }

void IpcEngine::removeTorrent(int i, bool del, bool perm)
{ QByteArray d; QDataStream o(&d, QIODevice::WriteOnly); o.setVersion(ipc::kStreamVersion); o << qint32(i) << del << perm; call(QStringLiteral("removeTorrent"), d); }
void IpcEngine::setFilePriority(int ti, int fi, int pr)
{ QByteArray d; QDataStream o(&d, QIODevice::WriteOnly); o.setVersion(ipc::kStreamVersion); o << qint32(ti) << qint32(fi) << qint32(pr); call(QStringLiteral("setFilePriority"), d); }
void IpcEngine::setTorrentQueuePosition(int i, int p)
{ QByteArray d; QDataStream o(&d, QIODevice::WriteOnly); o.setVersion(ipc::kStreamVersion); o << qint32(i) << qint32(p); call(QStringLiteral("setTorrentQueuePosition"), d); }
void IpcEngine::setSequentialDownload(int i, bool seq)
{ QByteArray d; QDataStream o(&d, QIODevice::WriteOnly); o.setVersion(ipc::kStreamVersion); o << qint32(i) << seq; call(QStringLiteral("setSequentialDownload"), d); }
void IpcEngine::prioritizeFilePieceBoundaries(int ti, int fi)
{ QByteArray d; QDataStream o(&d, QIODevice::WriteOnly); o.setVersion(ipc::kStreamVersion); o << qint32(ti) << qint32(fi); call(QStringLiteral("prioritizeFilePieceBoundaries"), d); }
void IpcEngine::addTorrent(const QString &fp, const QString &sp)
{ QByteArray d; QDataStream o(&d, QIODevice::WriteOnly); o.setVersion(ipc::kStreamVersion); o << fp << sp; call(QStringLiteral("addTorrent"), d); }
void IpcEngine::addTorrentWithPriorities(const QString &fp, const QString &sp, const std::vector<int> &pr)
{ QByteArray d; QDataStream o(&d, QIODevice::WriteOnly); o.setVersion(ipc::kStreamVersion);
  o << fp << sp << qint32(pr.size()); for (int v : pr) o << qint32(v); call(QStringLiteral("addTorrentWithPriorities"), d); }
void IpcEngine::addMagnet(const QString &uri, const QString &sp, const QString &hint, int ct)
{ QByteArray d; QDataStream o(&d, QIODevice::WriteOnly); o.setVersion(ipc::kStreamVersion); o << uri << sp << hint << qint32(ct); call(QStringLiteral("addMagnet"), d); }
void IpcEngine::addTorrentFileWith(const QString &fp, const AddOptions &opts)
{ QByteArray d; QDataStream o(&d, QIODevice::WriteOnly); o.setVersion(ipc::kStreamVersion); o << fp << opts; call(QStringLiteral("addTorrentFileWith"), d); }
void IpcEngine::addMagnetWith(const QString &uri, const AddOptions &opts)
{ QByteArray d; QDataStream o(&d, QIODevice::WriteOnly); o.setVersion(ipc::kStreamVersion); o << uri << opts; call(QStringLiteral("addMagnetWith"), d); }
void IpcEngine::stageMagnet(const QString &uri)
{ QByteArray d; QDataStream o(&d, QIODevice::WriteOnly); o.setVersion(ipc::kStreamVersion); o << uri; call(QStringLiteral("stageMagnet"), d); }
void IpcEngine::commitStaged(const QString &h, const AddOptions &opts)
{ QByteArray d; QDataStream o(&d, QIODevice::WriteOnly); o.setVersion(ipc::kStreamVersion); o << h << opts; call(QStringLiteral("commitStaged"), d); }
void IpcEngine::discardStaged(const QString &h)
{ QByteArray d; QDataStream o(&d, QIODevice::WriteOnly); o.setVersion(ipc::kStreamVersion); o << h; call(QStringLiteral("discardStaged"), d); }
void IpcEngine::renameFile(int ti, int fi, const QString &p)
{ QByteArray d; QDataStream o(&d, QIODevice::WriteOnly); o.setVersion(ipc::kStreamVersion); o << qint32(ti) << qint32(fi) << p; call(QStringLiteral("renameFile"), d); }
void IpcEngine::extractTorrent(int i, const QString &pw)
{ QByteArray d; QDataStream o(&d, QIODevice::WriteOnly); o.setVersion(ipc::kStreamVersion); o << qint32(i) << pw; call(QStringLiteral("extractTorrent"), d); }
void IpcEngine::setTorrentUploadLimit(int i, int k)
{ QByteArray d; QDataStream o(&d, QIODevice::WriteOnly); o.setVersion(ipc::kStreamVersion); o << qint32(i) << qint32(k); call(QStringLiteral("setTorrentUploadLimit"), d); }
void IpcEngine::setTorrentDownloadLimit(int i, int k)
{ QByteArray d; QDataStream o(&d, QIODevice::WriteOnly); o.setVersion(ipc::kStreamVersion); o << qint32(i) << qint32(k); call(QStringLiteral("setTorrentDownloadLimit"), d); }
void IpcEngine::setTorrentTags(int i, const QStringList &t)
{ QByteArray d; QDataStream o(&d, QIODevice::WriteOnly); o.setVersion(ipc::kStreamVersion); o << qint32(i) << t; call(QStringLiteral("setTorrentTags"), d); }
void IpcEngine::setTorrentStopAfterDownload(int i, int v)
{ QByteArray d; QDataStream o(&d, QIODevice::WriteOnly); o.setVersion(ipc::kStreamVersion); o << qint32(i) << qint32(v); call(QStringLiteral("setTorrentStopAfterDownload"), d); }
void IpcEngine::setTorrentMaxSeedSeconds(int i, qint64 s)
{ QByteArray d; QDataStream o(&d, QIODevice::WriteOnly); o.setVersion(ipc::kStreamVersion); o << qint32(i) << s; call(QStringLiteral("setTorrentMaxSeedSeconds"), d); }
void IpcEngine::setTorrentCategory(int i, const QString &c)
{ QByteArray d; QDataStream o(&d, QIODevice::WriteOnly); o.setVersion(ipc::kStreamVersion); o << qint32(i) << c; call(QStringLiteral("setTorrentCategory"), d); }
void IpcEngine::setSuperSeeding(int i, bool on)
{ QByteArray d; QDataStream o(&d, QIODevice::WriteOnly); o.setVersion(ipc::kStreamVersion); o << qint32(i) << on; call(QStringLiteral("setSuperSeeding"), d); }
void IpcEngine::setForceStart(int i, bool on)
{ QByteArray d; QDataStream o(&d, QIODevice::WriteOnly); o.setVersion(ipc::kStreamVersion); o << qint32(i) << on; call(QStringLiteral("setForceStart"), d); }
void IpcEngine::moveStorage(int ti, const QString &p)
{ QByteArray d; QDataStream o(&d, QIODevice::WriteOnly); o.setVersion(ipc::kStreamVersion); o << qint32(ti) << p; call(QStringLiteral("moveStorage"), d); }
void IpcEngine::addTracker(int i, const QString &u)
{ QByteArray d; QDataStream o(&d, QIODevice::WriteOnly); o.setVersion(ipc::kStreamVersion); o << qint32(i) << u; call(QStringLiteral("addTracker"), d); }
void IpcEngine::replaceTrackers(int ti, const QStringList &u)
{ QByteArray d; QDataStream o(&d, QIODevice::WriteOnly); o.setVersion(ipc::kStreamVersion); o << qint32(ti) << u; call(QStringLiteral("replaceTrackers"), d); }

// ---- blocking detail/occasional queries ----
std::vector<FileInfo> IpcEngine::filesAt(int i) const
{ QDataStream in(request(QStringLiteral("filesAt"), packIndex(i))); in.setVersion(ipc::kStreamVersion);
  std::vector<FileInfo> v; readVec(in, v); return v; }
std::vector<TrackerInfo> IpcEngine::trackersAt(int i) const
{ QDataStream in(request(QStringLiteral("trackersAt"), packIndex(i))); in.setVersion(ipc::kStreamVersion);
  std::vector<TrackerInfo> v; readVec(in, v); return v; }
std::vector<PeerInfo> IpcEngine::peersAt(int i, int maxPeers) const
{ QByteArray d; QDataStream o(&d, QIODevice::WriteOnly); o.setVersion(ipc::kStreamVersion); o << qint32(i) << qint32(maxPeers);
  QDataStream in(request(QStringLiteral("peersAt"), d)); in.setVersion(ipc::kStreamVersion);
  std::vector<PeerInfo> v; readVec(in, v); return v; }
std::vector<bool> IpcEngine::piecesAt(int i) const
{ QDataStream in(request(QStringLiteral("piecesAt"), packIndex(i))); in.setVersion(ipc::kStreamVersion);
  std::vector<bool> v; readBoolVec(in, v); return v; }
QString IpcEngine::torrentRootPath(int i) const
{ QDataStream in(request(QStringLiteral("torrentRootPath"), packIndex(i))); in.setVersion(ipc::kStreamVersion); QString s; in >> s; return s; }
bool IpcEngine::torrentHasVideo(int i) const
{ QDataStream in(request(QStringLiteral("torrentHasVideo"), packIndex(i))); in.setVersion(ipc::kStreamVersion); bool b = false; in >> b; return b; }
bool IpcEngine::torrentHasArchives(int i) const
{ QDataStream in(request(QStringLiteral("torrentHasArchives"), packIndex(i))); in.setVersion(ipc::kStreamVersion); bool b = false; in >> b; return b; }
int IpcEngine::torrentDownloadLimit(int i) const
{ QDataStream in(request(QStringLiteral("torrentDownloadLimit"), packIndex(i))); in.setVersion(ipc::kStreamVersion); qint32 v = 0; in >> v; return v; }
int IpcEngine::torrentUploadLimit(int i) const
{ QDataStream in(request(QStringLiteral("torrentUploadLimit"), packIndex(i))); in.setVersion(ipc::kStreamVersion); qint32 v = 0; in >> v; return v; }
QStringList IpcEngine::torrentTags(int i) const
{ QDataStream in(request(QStringLiteral("torrentTags"), packIndex(i))); in.setVersion(ipc::kStreamVersion); QStringList t; in >> t; return t; }
int IpcEngine::torrentStopAfterDownload(int i) const
{ QDataStream in(request(QStringLiteral("torrentStopAfterDownload"), packIndex(i))); in.setVersion(ipc::kStreamVersion); qint32 v = 0; in >> v; return v; }
qint64 IpcEngine::torrentMaxSeedSeconds(int i) const
{ QDataStream in(request(QStringLiteral("torrentMaxSeedSeconds"), packIndex(i))); in.setVersion(ipc::kStreamVersion); qint64 v = 0; in >> v; return v; }
QString IpcEngine::torrentMagnetUri(int i) const
{ QDataStream in(request(QStringLiteral("torrentMagnetUri"), packIndex(i))); in.setVersion(ipc::kStreamVersion); QString s; in >> s; return s; }
QStringList IpcEngine::torrentFileNames(int i) const
{ QDataStream in(request(QStringLiteral("torrentFileNames"), packIndex(i))); in.setVersion(ipc::kStreamVersion); QStringList t; in >> t; return t; }
QString IpcEngine::streamFilePath(int ti, int fi) const
{ QByteArray d; QDataStream o(&d, QIODevice::WriteOnly); o.setVersion(ipc::kStreamVersion); o << qint32(ti) << qint32(fi);
  QDataStream in(request(QStringLiteral("streamFilePath"), d)); in.setVersion(ipc::kStreamVersion); QString s; in >> s; return s; }
QVariantMap IpcEngine::streamFileStats(int ti, int fi) const
{ QByteArray d; QDataStream o(&d, QIODevice::WriteOnly); o.setVersion(ipc::kStreamVersion); o << qint32(ti) << qint32(fi);
  QDataStream in(request(QStringLiteral("streamFileStats"), d)); in.setVersion(ipc::kStreamVersion); QVariantMap m; in >> m; return m; }
QVariantMap IpcEngine::statsWrapped(int year) const
{ QDataStream in(request(QStringLiteral("statsWrapped"), packIndex(year))); in.setVersion(ipc::kStreamVersion); QVariantMap m; in >> m; return m; }
bool IpcEngine::isSuperSeeding(int i) const
{ QDataStream in(request(QStringLiteral("isSuperSeeding"), packIndex(i))); in.setVersion(ipc::kStreamVersion); bool b = false; in >> b; return b; }
bool IpcEngine::isSequentialDownload(int i) const
{ QDataStream in(request(QStringLiteral("isSequentialDownload"), packIndex(i))); in.setVersion(ipc::kStreamVersion); bool b = false; in >> b; return b; }
bool IpcEngine::isForceStart(int i) const
{ QDataStream in(request(QStringLiteral("isForceStart"), packIndex(i))); in.setVersion(ipc::kStreamVersion); bool b = false; in >> b; return b; }
bool IpcEngine::restoreRemoved(const QString &hash)
{ QByteArray d; QDataStream o(&d, QIODevice::WriteOnly); o.setVersion(ipc::kStreamVersion); o << hash;
  QDataStream in(request(QStringLiteral("restoreRemoved"), d)); in.setVersion(ipc::kStreamVersion); bool b = false; in >> b; return b; }
QList<RemovedEntry> IpcEngine::recentlyRemoved() const
{ QDataStream in(request(QStringLiteral("recentlyRemoved"))); in.setVersion(ipc::kStreamVersion); QList<RemovedEntry> l; in >> l; return l; }
int IpcEngine::importFromQBittorrent(const QString &p)
{ QByteArray d; QDataStream o(&d, QIODevice::WriteOnly); o.setVersion(ipc::kStreamVersion); o << p;
  QDataStream in(request(QStringLiteral("importFromQBittorrent"), d)); in.setVersion(ipc::kStreamVersion); qint32 v = 0; in >> v; return v; }
bool IpcEngine::setTorrentDirect(int i, bool direct)
{ QByteArray d; QDataStream o(&d, QIODevice::WriteOnly); o.setVersion(ipc::kStreamVersion); o << qint32(i) << direct;
  QDataStream in(request(QStringLiteral("setTorrentDirect"), d)); in.setVersion(ipc::kStreamVersion); bool b = false; in >> b; return b; }
bool IpcEngine::exportTorrent(int i, const QString &dest)
{ QByteArray d; QDataStream o(&d, QIODevice::WriteOnly); o.setVersion(ipc::kStreamVersion); o << qint32(i) << dest;
  QDataStream in(request(QStringLiteral("exportTorrent"), d)); in.setVersion(ipc::kStreamVersion); bool b = false; in >> b; return b; }
QStringList IpcEngine::categories() const
{ QDataStream in(request(QStringLiteral("categories"))); in.setVersion(ipc::kStreamVersion); QStringList t; in >> t; return t; }
QMap<QString, QString> IpcEngine::allCategorySavePaths() const
{ QDataStream in(request(QStringLiteral("allCategorySavePaths"))); in.setVersion(ipc::kStreamVersion); QMap<QString, QString> m; in >> m; return m; }

// ---- proxy / advanced (Settings) ----
void IpcEngine::setProxySettings(int type, const QString &host, int port, const QString &user, const QString &pass)
{ QByteArray d; QDataStream o(&d, QIODevice::WriteOnly); o.setVersion(ipc::kStreamVersion);
  o << qint32(type) << host << qint32(port) << user << pass; call(QStringLiteral("setProxySettings"), d); }
int IpcEngine::proxyType() const
{ QDataStream in(request(QStringLiteral("proxyType"))); in.setVersion(ipc::kStreamVersion); qint32 v = 0; in >> v; return v; }
QString IpcEngine::proxyHost() const
{ QDataStream in(request(QStringLiteral("proxyHost"))); in.setVersion(ipc::kStreamVersion); QString s; in >> s; return s; }
int IpcEngine::proxyPort() const
{ QDataStream in(request(QStringLiteral("proxyPort"))); in.setVersion(ipc::kStreamVersion); qint32 v = 0; in >> v; return v; }
QString IpcEngine::proxyUser() const
{ QDataStream in(request(QStringLiteral("proxyUser"))); in.setVersion(ipc::kStreamVersion); QString s; in >> s; return s; }
QString IpcEngine::proxyPass() const
{ QDataStream in(request(QStringLiteral("proxyPass"))); in.setVersion(ipc::kStreamVersion); QString s; in >> s; return s; }
AdvancedSettings IpcEngine::advancedSettings() const
{
    // A reply that never came reads as all zeros; the saved values are what
    // the engine runs with anyway.
    const QByteArray reply = request(QStringLiteral("advancedSettings"));
    if (reply.isEmpty())
        return SessionConfig::loadAdvanced(QSettings(QStringLiteral("BATorrent"), QStringLiteral("BATorrent")));
    QDataStream in(reply); in.setVersion(ipc::kStreamVersion); AdvancedSettings a; in >> a; return a;
}
void IpcEngine::setAdvancedSettings(const AdvancedSettings &a)
{ QByteArray d; QDataStream o(&d, QIODevice::WriteOnly); o.setVersion(ipc::kStreamVersion); o << a; call(QStringLiteral("setAdvancedSettings"), d); }
bool IpcEngine::applySetting(const QString &key, const QVariant &v)
{ QByteArray d; QDataStream o(&d, QIODevice::WriteOnly); o.setVersion(ipc::kStreamVersion); o << key << v;
  QDataStream in(request(QStringLiteral("applySetting"), d)); in.setVersion(ipc::kStreamVersion); bool b = false; in >> b; return b; }

// ---- streaming hooks (embedded player) ----
// The stream server asks these for every chunk it serves. A blocking round
// trip each time stalled both the stream and the UI whenever the engine was
// busy, so the file's map is fetched once and answered here after that.
const IpcEngine::StreamGeo *IpcEngine::streamGeo(int ti, int fi) const
{
    const QString hash = torrentHashAt(ti);
    if (hash.isEmpty()) return nullptr;
    const QString key = hash + QLatin1Char(':') + QString::number(fi);
    auto it = m_streamGeo.constFind(key);
    if (it != m_streamGeo.constEnd()) return &it.value();
    QByteArray d; QDataStream o(&d, QIODevice::WriteOnly); o.setVersion(ipc::kStreamVersion); o << qint32(ti) << qint32(fi);
    QDataStream in(request(QStringLiteral("streamGeometry"), d)); in.setVersion(ipc::kStreamVersion);
    QVariantMap m; in >> m;
    if (m.isEmpty()) return nullptr;   // no metadata yet: ask again next time
    StreamGeo g;
    g.pieceSize = m.value(QStringLiteral("pieceSize")).toLongLong();
    g.fileOffset = m.value(QStringLiteral("fileOffset")).toLongLong();
    g.fileSize = m.value(QStringLiteral("fileSize")).toLongLong();
    g.have = m.value(QStringLiteral("have")).toBitArray();
    return &m_streamGeo.insert(key, g).value();
}
qint64 IpcEngine::streamFileSize(int ti, int fi) const
{
    const StreamGeo *g = streamGeo(ti, fi);
    return g ? g->fileSize : 0;
}
qint64 IpcEngine::streamContiguousAvailableBytes(int ti, int fi, qint64 fromByte, qint64 cap) const
{
    const StreamGeo *g = streamGeo(ti, fi);
    return g ? StreamGate::contiguousRun(g->have, g->pieceSize, g->fileOffset, g->fileSize, fromByte, cap) : 0;
}
void IpcEngine::streamSetDeadlineWindow(int ti, int fi, qint64 startByte, int windowPieces)
{ QByteArray d; QDataStream o(&d, QIODevice::WriteOnly); o.setVersion(ipc::kStreamVersion); o << qint32(ti) << qint32(fi) << startByte << qint32(windowPieces);
  call(QStringLiteral("streamSetDeadlineWindow"), d); }
