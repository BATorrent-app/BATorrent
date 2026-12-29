// SPDX-License-Identifier: MIT
// Copyright (c) 2024-2026 Mateus Cruz
// See LICENSE file for details

#ifndef SESSIONMANAGER_H
#define SESSIONMANAGER_H

#include "torrent/types.h"
#include "torrent/iengine.h"
#include "services/platform/statshistory.h"
#ifdef BAT_LIBTORRENT_FORK
#include "services/integrations/geoipprovider.h"
#endif
#include <QObject>
#include <QTimer>
#include <QString>
#include <QStringList>
#include <libtorrent/session.hpp>
#include <libtorrent/torrent_handle.hpp>
#include <libtorrent/torrent_status.hpp>
#include <libtorrent/alert_types.hpp>
#include "torrent/proxycontroller.h"
#include <QMap>
#include <QSet>
#include <map>
#include <memory>
#include <vector>
#include <set>

class ArchiveExtractor;

class SessionManager : public IEngine
{
    Q_OBJECT
public:
    explicit SessionManager(QObject *parent = nullptr);
    ~SessionManager();

    void addTorrent(const QString &filePath, const QString &savePath);
    // A clean title + content type known at add time (game catalog → Game,
    // Stremio → Movie/Series). type is ContentType as int, -1 = none.
    struct CoverHint { QString title; int type = -1; };
    // coverHint (optional): used as the instant display name and an accurate,
    // correctly-typed cover-lookup query, so magnet adds don't sit nameless /
    // placeholder (or mis-typed) until metadata arrives.
    void addMagnet(const QString &uri, const QString &savePath,
                   const QString &coverHint = QString(), int coverType = -1);
    CoverHint takeCoverHint(const QString &hash);   // consumes the hint set at add time

    // Same as addTorrent but with up-front file priorities (0..7 per file).
    // Used by AddTorrentDialog so unchecked files never start downloading
    // setting priorities only after add can leak a few KB before libtorrent
    // applies them.
    void addTorrentWithPriorities(const QString &filePath, const QString &savePath,
                                  const std::vector<int> &filePriorities);

    void addTorrentFileWith(const QString &filePath, const AddOptions &opts) override;
    void addMagnetWith(const QString &uri, const AddOptions &opts) override;
    void stageMagnet(const QString &uri) override;
    void commitStaged(const QString &hash, const AddOptions &opts) override;
    void discardStaged(const QString &hash) override;
    void removeTorrent(int index, bool deleteFiles = false, bool permanent = false);
    void pauseTorrent(int index);
    void resumeTorrent(int index);
    void pauseAll();
    void resumeAll();

    int torrentCount() const;
    TorrentInfo torrentAt(int index) const;
    QStringList torrentFileNames(int index) const;   // relative file paths, empty pre-metadata
    bool torrentHasArchives(int index) const;        // any extractable archive present
    bool torrentHasVideo(int index) const;           // any playable video file present
    void extractTorrent(int index, const QString &password);   // manual extract (tries password first)
    std::vector<PeerInfo> peersAt(int index, int maxPeers = 0) const;   // 0 = no cap
    std::vector<FileInfo> filesAt(int index) const;
    std::vector<TrackerInfo> trackersAt(int index) const;
    void addTracker(int index, const QString &url);

    void setFilePriority(int torrentIndex, int fileIndex, int priority);
    void setSequentialDownload(int index, bool sequential);
    bool isSequentialDownload(int index) const;
    // HighPriest #43: a torrent can go around the in-app VPN. It then lives in
    // a second libtorrent session that never gets the VPN's proxy (the same
    // network it would have with the VPN off), so it cannot reach the tunnel
    // and a VPN torrent cannot reach the real address. Switching saves the
    // resume data and re-adds the torrent in the other session, which cuts off
    // a player reading it: the bridge asks first. Kept per hash across runs.
    bool setTorrentDirect(int index, bool direct) override;
    bool torrentDirect(int index) const;
    bool hasDirectSession() const { return m_direct != nullptr; }
    // Exposed for tests: the download limit each session has now (main,
    // direct), bytes/s; the user's one limit is shared between them
    std::pair<int, int> downloadLimitShares() const;
    // Exposed for tests: one-time copy of pre-3.0 resume data into the new dir.
    void migrateLegacyResumeData();   // one-time pull from the pre-3.0 data dir
    QString resumeDataDir() const;
    // Boost piece priority for the first/last pieces of a specific file so
    // streaming players can read container headers (mp4 moov atom, mkv
    // cues) and trailing index data before the bulk download completes.
    void prioritizeFilePieceBoundaries(int torrentIndex, int fileIndex);

    // --- streaming (4.0 embedded player): read by the local StreamServer ---
    // Index of the torrent with this info-hash, or -1. (reverse of torrentHashAt)
    int torrentIndexByInfoHash(const QString &infoHash) const;
    // Absolute on-disk path for a file: the finished file or its ".!bt"
    // in-progress copy, whichever exists. Empty if unavailable.
    QString streamFilePath(int torrentIndex, int fileIndex) const;
    // Total size of a file in bytes (0 if unavailable).
    qint64 streamFileSize(int torrentIndex, int fileIndex) const;
    // Is the byte at `byteInFile` already on disk (its piece complete)?
    bool streamByteAvailable(int torrentIndex, int fileIndex, qint64 byteInFile) const;
    // Contiguous on-disk bytes starting at `fromByte` (capped), so the server
    // reads only what's safely written. 0 if the start byte isn't ready yet.
    qint64 streamContiguousAvailableBytes(int torrentIndex, int fileIndex,
                                          qint64 fromByte, qint64 cap = 8 * 1024 * 1024) const;
    // Download stats for the player: { totalBytes, downloadedBytes, progress,
    // buffered } where progress is the file fraction on disk and buffered is the
    // contiguous fraction from the start (what's safe to seek to).
    QVariantMap streamFileStats(int torrentIndex, int fileIndex) const;
    // Urgency-fetch a window of pieces from `startByte` forward (seek): each
    // piece's deadline is when playback should reach it, from a bitrate guessed
    // off the file size. windowPieces 0 sizes the window to ~30 s of video.
    void streamSetDeadlineWindow(int torrentIndex, int fileIndex, qint64 startByte,
                                 int windowPieces = 0);
    // Everything a reader in another process needs to answer "how much is on
    // disk from here" by itself: {pieceSize, fileOffset, fileSize, have
    // (one bit per piece)}. Marks the torrent as streamed, so pieceFinished
    // keeps that copy current from here on.
    QVariantMap streamGeometry(int torrentIndex, int fileIndex);

    // Rename one file in the torrent (libtorrent's rename_file). The path
    // is interpreted relative to the torrent's save_path.
    void renameFile(int torrentIndex, int fileIndex, const QString &newRelativePath);
    // Move the torrent's whole save folder to a new location. Triggers a
    // force_recheck after the move so libtorrent re-verifies pieces.
    void moveStorage(int torrentIndex, const QString &newSavePath);
    // Replace the tracker list with `urls`. Drops any tracker not in the
    // new list: used by "remove tracker" since libtorrent has no single-
    // tracker delete API.
    void replaceTrackers(int torrentIndex, const QStringList &urls);

    // Categories: each can optionally map to a dedicated save path.
    // When a torrent is assigned a category that has a save path, new
    // downloads auto-use that path instead of the global default.
    void setTorrentCategory(int index, const QString &category);
    QStringList categories() const;
    void setCategorySavePath(const QString &category, const QString &path);
    QString categorySavePath(const QString &category) const;
    QMap<QString, QString> allCategorySavePaths() const;

    // Tags: multiple per torrent, free-form. Persisted under "torrentTags/{hash}"
    // as a comma-joined list. Used in addition to (not instead of) the single
    // category.
    QStringList torrentTags(int index) const;
    void setTorrentTags(int index, const QStringList &tags);
    QStringList allTags() const; // union of every torrent's tags, sorted

    // Piece map
    std::vector<bool> piecesAt(int index) const;

    void setDownloadLimit(int kbps);
    void setUploadLimit(int kbps);
    int downloadLimit() const;
    int uploadLimit() const;

    // Network settings
    void setListenPort(int port);
    int listenPort() const;
    void setMaxConnections(int max);
    int maxConnections() const;
    void setDhtEnabled(bool enabled);
    bool dhtEnabled() const;
    void setEncryptionMode(int mode); // 0=enabled, 1=forced, 2=disabled
    int encryptionMode() const;

    // Transport-layer toggles. uTP is libtorrent's UDP-based reliable
    // transport: disabling it forces all peer traffic to TCP (useful on
    // misconfigured routers where uTP saturates the link with retransmits).
    // The toggle covers both incoming and outgoing.
    void setUtpEnabled(bool enabled);
    bool utpEnabled() const;

    // Anonymous mode hides the client version in the BitTorrent handshake
    // and disables uTP / NAT-PMP / UPnP advertisements. Trades discoverability
    // for less fingerprintable traffic: useful behind a VPN.
    void setAnonymousMode(bool enabled);
    bool anonymousMode() const;

    // Force IPv4-only outgoing connections. Useful on trackers that
    // misbehave with v6 (still common on RU/CN private trackers) and as a
    // simple leak-prevention when the v6 path isn't tunneled.
    void setForceIpv4(bool enabled);
    bool forceIpv4() const;

    // Private-tracker friendly mode. When on: DHT / PEX / LSD off, anonymous
    // handshake forced, announces hit every tracker tier instead of stopping
    // at the first responsive one. Exactly what private-tracker rules
    // (TorrentLeech, M-Team, RuTracker private, etc.) require to avoid bans.
    void setPtMode(bool enabled);
    bool ptMode() const;

    // Block known leecher clients (Xunlei/Thunder, QQDownload, Baidu
    // offline, etc.) that download from peers but never seed back. Detected
    // by peer_id prefix in the BitTorrent handshake. Popular in Chinese PT
    // communities where Xunlei's "vampire" behavior is universally hated.
    void setBlockLeecherClients(bool enabled);
    bool blockLeecherClients() const;
    int blockedLeecherCount() const;

    // VPN / Interface binding
    void setOutgoingInterface(const QString &interfaceName); // "" = any
    QString outgoingInterface() const;
    void setKillSwitchEnabled(bool enabled);
    bool killSwitchEnabled() const;
    void setAutoResumeOnReconnect(bool enabled);
    bool autoResumeOnReconnect() const;

    // Seed limits
    void setSeedRatioLimit(float ratio);
    float seedRatioLimit() const;

    // Stop seeding when download completes (global default)
    void setStopAfterDownload(bool enabled);
    bool stopAfterDownload() const;
    void setPauseOnMissingData(bool enabled);
    bool pauseOnMissingData() const;

    // Maximum seeding time in seconds (global default, 0 = unlimited)
    void setMaxSeedSeconds(qint64 seconds);
    qint64 maxSeedSeconds() const;

    // Per-torrent overrides (-1 = use global default)
    void setTorrentStopAfterDownload(int index, int value); // -1, 0, or 1
    int torrentStopAfterDownload(int index) const;
    void setTorrentMaxSeedSeconds(int index, qint64 seconds); // -1 = use default
    qint64 torrentMaxSeedSeconds(int index) const;

    // Force pause regardless of state ("stop seeding now")
    void stopSeedingTorrent(int index);

    // Super seeding mode: only sends each piece once to maximize initial
    // distribution. Essential for first seeders of new content.
    void setSuperSeeding(int index, bool on);
    bool isSuperSeeding(int index) const;

    // Force start: exempt this torrent from the active-downloads queue cap.
    // It will keep downloading even when other torrents are queue-paused.
    void setForceStart(int index, bool on);
    bool isForceStart(int index) const;

    // Per-torrent rate caps (KB/s, 0 = unlimited). Persisted by info-hash so
    // limits survive restarts and re-applied on load. Override the global
    // session caps for that torrent only.
    void setTorrentDownloadLimit(int index, int kbps);
    void setTorrentUploadLimit(int index, int kbps);
    int torrentDownloadLimit(int index) const;
    int torrentUploadLimit(int index) const;

    // "Completed": user-frozen state for torrents that are done and should
    // stop participating. Marked torrents are paused, persisted across
    // restarts, and surface in the UI with a distinct (green) state. Calling
    // resumeTorrent() on a completed torrent automatically un-marks it.
    void markCompleted(int index);
    void unmarkCompleted(int index);
    bool isTorrentCompleted(int index) const;

    // Auto-mark a seeding torrent as completed after this many seconds in
    // the seeding state (0 = disabled). Persisted across restarts.
    void setAutoCompleteSeconds(qint64 seconds);
    qint64 autoCompleteSeconds() const;

    // Manual tracker / disk operations
    void forceRecheck(int index);
    // Write the torrent's .torrent metadata to destPath (qBittorrent's "Export").
    bool exportTorrent(int index, const QString &destPath);
    void forceReannounce(int index);

    // info-hash for a torrent at the given index, or empty string if metadata
    // isn't ready yet (magnets still resolving). Used by model/UI code that
    // needs a stable identifier across vector reorders.
    QString torrentHashAt(int index) const;

    // Build a magnet URI for the torrent at `index`. Returns empty if
    // metadata isn't loaded yet (still-resolving magnets, etc.).
    QString torrentMagnetUri(int index) const;

    // Snapshot the .resume bytes for a torrent so an undo path can recover
    // it after removal. Empty if the resume file isn't on disk yet (very
    // recent magnet add, etc.).
    QByteArray captureResumeData(int index) const;
    // Re-add a torrent from a previously captured .resume snapshot.
    // Returns true on success.
    bool restoreFromResumeData(const QByteArray &data);

    // Recently-removed history: persistent ring buffer of the last N removed
    // torrents' resume snapshots, so the user can re-add even after closing
    // the undo toast. Stored as files under <AppData>/removed/{hash}.resume.
    QList<RemovedEntry> recentlyRemoved() const;   // RemovedEntry lives in types.h (shared with IEngine)
    bool restoreRemoved(const QString &hash);
    void clearRemovedHistory();

    // Absolute on-disk root path for the torrent (single file or root folder).
    // Resolves via libtorrent's file_path(0) rather than the torrent's display
    // name, which can drift from disk after rename/sanitization.
    QString torrentRootPath(int index) const;

    // Incomplete downloads path: download to a temp directory, move to the
    // real save path when the torrent finishes. Avoids media servers scanning
    // half-downloaded files and lets users put temp data on a faster drive.
    void setTempPath(const QString &path);
    QString tempPath() const;

    // Content layout: 0=Original, 1=Create subfolder, 2=No subfolder.
    // Controls how multi-file torrents are laid out on disk.
    void setContentLayout(int layout);
    int contentLayout() const;

    // Regex patterns for files to auto-skip (priority 0) on add. One pattern
    // per entry, matched against the file path inside the torrent.
    void setExcludedFilePatterns(const QStringList &patterns);
    QStringList excludedFilePatterns() const;

    // Auto-copy .torrent files to a backup directory when added. Essential
    // for private tracker users who want to keep an archive.
    void setTorrentExportDir(const QString &path);
    QString torrentExportDir() const;

    // Auto-extract archives (RAR/ZIP/7z) when a torrent completes.
    void setAutoExtract(bool enabled);
    bool autoExtract() const;
    void setAutoExtractDelete(bool deleteAfter);
    bool autoExtractDelete() const;
    void setExtractPasswords(const QStringList &passwords);
    QStringList extractPasswords() const;

    // Execute a command when a torrent finishes. Template variables:
    // %N = torrent name, %D = save path, %F = content path (first file),
    // %Z = total size, %H = info hash. Empty = disabled.
    void setRunOnComplete(const QString &command);
    QString runOnComplete() const;
    void executeOnComplete(const QString &name, const QString &savePath,
                           const QString &hash, qint64 totalSize);

    // Watch a directory for .torrent files: auto-add when detected.
    void setWatchedFolder(const QString &path);
    QString watchedFolder() const;

    // Auto-move completed downloads
    void setAutoMove(bool enabled, const QString &path);
    bool autoMoveEnabled() const;
    QString autoMovePath() const;

    // Download queue
    void setMaxActiveDownloads(int max);
    int maxActiveDownloads() const;
    void setTorrentQueuePosition(int index, int position);

    // Proxy
    void setProxySettings(int type, const QString &host, int port,
                          const QString &user, const QString &pass);
    // Leak-proof tunnel: route trackers through the proxy too and kill the vectors
    // that announce the real IP behind a proxy (UPnP/NAT-PMP port maps + LSD
    // broadcasts) + anonymous_mode. The libtorrent 2.0 equivalent of the old
    // force_proxy. Re-applies the current proxy when toggled.
    void setProxyLeakProof(bool enabled);
    // The in-app VPN: a SOCKS5 proxy on 127.0.0.1 that every peer, tracker
    // and DHT packet goes through while it is set. Never persisted, and it
    // overrides (without touching) the user's own proxy. port 0 lifts it;
    // port 1 is a proxy that is not there, which stops all traffic: the kill
    // switch while the tunnel is down.
    void setVpnProxy(int port, const QString &user, const QString &pass);
    bool vpnProxyActive() const { return m_vpnProxyPort > 0; }
    // The port the VPN forwards to us: announced to trackers and the DHT in
    // place of the listen port while the VPN proxy is set, so peers reach
    // in through the VPN (over uTP: libtorrent takes no TCP through a proxy).
    void setVpnAnnouncePort(int port);
    bool proxyLeakProof() const;
    int proxyType() const;
    QString proxyHost() const;
    int proxyPort() const;
    QString proxyUser() const;
    QString proxyPass() const;

    // IP filter
    void loadIpFilter(const QString &filePath);
    void loadAutoBlocklist(const QString &filePath);   // auto-updated bad-peer list
    void clearIpFilter();
    QString ipFilterPath() const;
    int ipFilterCount() const;

    // Advanced libtorrent tuning: exposed in Settings → Advanced. The struct
    // lives in types.h (so IEngine/IPC can name it). Each setter applies
    // immediately via settings_pack and persists to QSettings.
    AdvancedSettings advancedSettings() const;
    void setAdvancedSettings(const AdvancedSettings &s);
    bool applySetting(const QString &key, const QVariant &v);   // key→setter routing (shared w/ IPC)
    // ask the router again (UPnP and NAT-PMP), as the Network window offers
    void retryPortMapping();

    // Bandwidth scheduler
    void setAltSpeedLimits(int downKbps, int upKbps);
    int altDownloadLimit() const;
    int altUploadLimit() const;
    void setSchedulerEnabled(bool enabled);
    bool schedulerEnabled() const;
    void setScheduleFromHour(int hour);
    void setScheduleToHour(int hour);
    int scheduleFromHour() const;
    int scheduleToHour() const;
    void setScheduleDays(int daysMask); // bit 0=Mon..6=Sun
    int scheduleDays() const;
    bool altSpeedsActive() const;
    // Manual "turtle" toggle: flip alt speed limits on/off independent of the
    // scheduler. Applies the alt (or normal) ceiling to libtorrent immediately.
    void setAltSpeedsActive(bool active);

    // Pre-allocate the full file size on disk before downloading (vs sparse).
    void setPreallocate(bool on);
    bool preallocate() const;
    // Force a hash recheck when adding a torrent whose data already exists.
    void setAutoRecheck(bool on);
    bool autoRecheck() const;
    // Listen-port reachability heuristic from UPnP/NAT-PMP + listen state.
    // 0=checking, 1=open, 2=firewalled, 3=closed.
    int portStatus() const;

    // Asynchronous "save everything" trigger. Each torrent gets a
    // save_resume_data() request; the writes happen in processAlerts when
    // libtorrent delivers save_resume_data_alert for each one. The GUI
    // thread doesn't block.
    void saveResumeData();
    // Synchronous flush used by the destructor / app shutdown. Requests
    // saves for every torrent and runs a bounded wait loop until either
    // every outstanding write returns or the timeout expires.
    void flushResumeDataBlocking(int timeoutMs = 5000);
    void loadResumeData();

    // Global statistics
    qint64 globalDownloaded() const;
    qint64 globalUploaded() const;
    float globalRatio() const;
    QVariantMap statsWrapped(int year) const;   // "Year in Torrents" aggregation

    // Per-session statistics
    qint64 sessionDownloaded() const;
    qint64 sessionUploaded() const;

    // Detailed session metrics (from libtorrent session_stats)
    DetailedStats detailedStats() const;   // DetailedStats now in types.h (shared with IEngine)

    // Torrent count tracking
    void incrementTorrentCount();
    void scheduleTrash(const QStringList &targets, int attempt);
    void scheduleDelete(const QStringList &targets, int attempt);   // permanent, skips Trash
    void checkMemoryGuard();   // circuit breaker: pause/bail if RSS runs away
    void scanTorrentForThreats(const lt::torrent_handle &h, const QString &name);
    void noteTorrentFault(const lt::torrent_handle &h, const QString &name);   // auto-pause a thrashing torrent
    void saveSecurityWarned();
    void maybeAutoExcludeDefender(const QString &savePath);   // opt-in, Windows-only
    int totalTorrentsAdded() const;

    int importFromQBittorrent(const QString &defaultSavePath);

signals:
    void torrentAdded(int index);
    void extractionStarted(const QString &infoHash);
    void interfaceRestored();
    // torrentsUpdated / torrentFinished / extractionCompleted /
    // altSpeedsActiveChanged / portStatusChanged / torrentRemoved / torrentError /
    // suspiciousFilesDetected / killSwitchTriggered are inherited from IEngine.

private slots:
    void updateStats();

private:
    static QString stateToString(lt::torrent_status::state_t state);
    void processAlerts();   // pumps the libtorrent alert queue, dispatches one per type
    void onStateUpdate(const lt::state_update_alert *su);
    void onTorrentFinished(const lt::torrent_finished_alert *fa);
    void onTorrentError(const lt::torrent_error_alert *ea);
    void onFileError(const lt::file_error_alert *fe);
    void onStorageMovedFailed(const lt::storage_moved_failed_alert *sm);
    void onListenFailed(const lt::listen_failed_alert *lf);
    void onListenSucceeded();
    void onPortmapSucceeded();
    void onPortmapFailed();
    void onMetadataFailed(const lt::metadata_failed_alert *mf);
    void onResumeDataReady(const lt::save_resume_data_alert *rd);
    void onResumeDataFailed(const lt::save_resume_data_failed_alert *rf);
    void onPieceFinished(const lt::piece_finished_alert *pf);
    void onAlertsDropped(const lt::alerts_dropped_alert *ad);
    void onFastresumeRejected(const lt::fastresume_rejected_alert *fr);
    void onTorrentChecked(const lt::torrent_checked_alert *tc);
    void onMetadataReceived(const lt::metadata_received_alert *mr);
    void onFileCompleted(const lt::file_completed_alert *fc);
    // Take ".!bt" off a finished file; one that is open waits until it closes.
    void dropIncompleteSuffix(const lt::torrent_handle &h, lt::file_index_t file);
#ifdef BAT_LIBTORRENT_FORK
    void onExternalIp(const lt::external_ip_alert *ea);
    // Installs the same-country peer-ranking classifier once both our external
    // IP and the GeoIP DB are known (either can arrive first). One-shot.
    void tryInstallGeoClassifier();
#endif
    void checkSeedRatios();
    void checkSeedingLimits();
    void checkInterfaceStatus();
    void checkBandwidthSchedule();
    // Rename every file in the torrent's add_torrent_params to have a ".!bt"
    // suffix so media servers ignore in-progress files. Stripped back as
    // each file completes (see file_completed_alert handling).
    void applyIncompleteSuffix(lt::add_torrent_params &atp);
    // Set sparse vs full allocation on a torrent being added (pre-allocate option).
    void applyStorageMode(lt::add_torrent_params &atp);
    // Recompute the port-reachability heuristic from listen/portmap state.
    void updatePortStatus();
    // Request an immediate resume-data write for a handle (so a freshly-added,
    // never-downloaded torrent survives a restart). Mirrors the piece_finished path.
    void stageResumeSave(const lt::torrent_handle &h);
    // Persist a metadata-less magnet's add params as its .resume file:
    // saveResumeData() skips torrents without metadata, so without this a
    // crash mid-fetch silently drops the torrent from the list.
    void persistMagnetParams(lt::add_torrent_params atp, const QString &hash,
                             const QString &finalSavePath);
    QString torrentHash(int index) const;
    // Fetch the cached torrent_status for a handle, falling back to a live
    // status() call only when the cache hasn't been populated yet (just after
    // add, before the first state_update_alert).
    lt::torrent_status cachedStatus(const lt::torrent_handle &h) const;
    // true if a torrent with this info-hash is already in m_torrents (used to
    // reject re-adding a duplicate; checks our list, not the lingering
    // libtorrent handle after an async removal).
    bool isDuplicate(const lt::info_hash_t &ih) const;
    // the shared tail of every metadata-first add (a .torrent file, a staged
    // magnet whose metadata came in)
    void addTorrentInfo(std::shared_ptr<lt::torrent_info> ti, const QString &savePath,
                        const std::vector<int> &filePriorities, bool paused);
    // staged magnets (see stageMagnet): hash -> handle, and the URI to fall
    // back to when one is committed before its metadata arrives
    struct Staged { lt::torrent_handle handle; QString uri; };
    std::map<QString, Staged> m_staged;
    bool isStaged(const lt::torrent_handle &h) const;
    void onStagedMetadata(const lt::torrent_handle &h);
    // A magnet added paused (or "choose files") before its metadata: a paused
    // torrent never fetches it, so the file list would never come. It runs in
    // upload mode (metadata, no pieces) and is paused the moment it arrives.
    std::set<lt::torrent_handle> m_pauseOnMetadata;
    void holdUntilMetadata(const lt::torrent_handle &h, const QString &uri,
                           const QString &hash, const QString &savePath);
    // what a magnet's arriving metadata sets up (.!bt names, private
    // blackout, hash rekey, resume save, threat scan), by handle
    void handleMetadata(const lt::torrent_handle &h);
    bool effectiveStopAfterDownload(const QString &hash) const;
    qint64 effectiveMaxSeedSeconds(const QString &hash) const;

    lt::session m_session;
    // The session for torrents that skip the VPN (setTorrentDirect): made the
    // first time one needs it. Settings applied through applySettings() reach
    // it too, except the ones that pick the route (proxy, interfaces, ports).
    std::unique_ptr<lt::session> m_direct;
    std::set<lt::torrent_handle> m_directHandles;
    std::vector<lt::alert *> m_alertDrainDirect;
    // a switch waiting for its resume data: handle -> goes direct
    std::map<lt::torrent_handle, bool> m_routeMoves;
    // after a switch: the new handle waits paused until the old session lets
    // go of the files (its torrent_removed_alert), hash -> resume it then
    QMap<QString, std::pair<lt::torrent_handle, bool>> m_routeHandover;
    // the new handle reads its resume data a moment before it knows its
    // pieces: until it catches up (or 10 s), the list keeps the old numbers
    // instead of flashing 0 B. handle -> (bytes it had, until when)
    std::map<lt::torrent_handle, std::pair<qint64, qint64>> m_routeCarry;
    qint64 m_totalDownLimit = 0;   // bytes/s the user set for both sessions together
    qint64 m_totalUpLimit = 0;
    int m_dialCeiling = 30;        // peers dialed per second at most: the user's setting
    int m_dialRate = 30;           // what paceDialing has it at now
    int m_dialWaiting = 0;         // attempts nobody has answered yet, main session
    int m_dialWaitingDirect = 0;   // and the direct one
    lt::session &sessionOf(const lt::torrent_handle &h);
    lt::session &directSession();
    lt::session &sessionForNew(const QString &hash);   // where a torrent with this hash is added
    lt::torrent_handle addToSession(const lt::add_torrent_params &atp);
    void applySettings(const lt::settings_pack &pack);
    void applyDirectRoute();
    void balanceRateLimits();
    void paceDialing();
    void finishRouteMove(const lt::torrent_handle &from, lt::add_torrent_params atp, bool direct);
    void rekeyHandle(const lt::torrent_handle &from, const lt::torrent_handle &to);
    void dispatchAlert(lt::alert *a, bool fromDirect, std::set<lt::torrent_handle> &renamed);
    void onTorrentRemovedAlert(const lt::torrent_removed_alert *tr);
    std::vector<lt::torrent_handle> m_torrents;
    // Snapshot of the most recent libtorrent state for each handle. Updated
    // from state_update_alert; consumed by every UI getter so we don't call
    // handle.status(), a synchronous cross-thread call, once per row per
    // tick on top of all the other periodic checks.
    mutable std::map<lt::torrent_handle, lt::torrent_status> m_statusCache;
    QTimer m_updateTimer;
    std::vector<lt::alert *> m_alertDrain;   // in-flight pop batch; never pop while non-empty
    bool m_alertDrainScheduled = false;
    std::unique_ptr<StatsHistory> m_statsHistory;
#ifdef BAT_LIBTORRENT_FORK
    GeoIpProvider m_geoIp;
    uint32_t m_externalIp = 0;      // our public IPv4 (host order), 0 = unknown
    bool m_geoInstalled = false;    // classifier installed (one-shot)
#endif
    bool m_dhtEnabled = true;
    int m_encryptionMode = 0;
    bool m_utpEnabled = true;
    bool m_anonymousMode = false;
    bool m_diskAutoPaused = false;   // hysteresis: active downloads paused due to critically low disk
    qint64 m_cachedDiskFree = -1;    // bytes; refreshed off the GUI thread
    QString m_cachedDiskPath;
    void refreshDiskFreeAsync(const QString &savePath);
    bool m_forceIpv4 = false;
    bool m_ptMode = false;
    bool m_blockLeechers = false;
    int m_blockedLeecherCount = 0;
    void checkAndBlockLeechers();
    float m_seedRatioLimit = 0.0f; // 0 = no limit

    // Stop-seeding rules (globals)
    bool m_stopAfterDownload = false;
    qint64 m_maxSeedSeconds = 0; // 0 = unlimited

    // User-marked-as-completed info-hashes. Persisted to QSettings under
    // "completedTorrents". A torrent in this set is paused on resume and
    // displayed in the green "completed" state regardless of seeding flags.
    QSet<QString> m_completedTorrents;
    // Snapshot of completed hashes at startup: a torrent that resumes already
    // complete re-fires torrent_finished_alert (and may re-verify a sliver),
    // so we suppress its "download complete" notification to avoid spamming it
    // on every launch.
    QSet<QString> m_completedAtStartup;
    // Info-hashes that bypass the active-downloads queue cap.
    QSet<QString> m_forceStartHashes;
    qint64 m_autoCompleteSeconds = 0; // 0 = disabled
    void saveCompletedSet();
    void checkAutoComplete();

    // Per-torrent overrides (info_hash -> value; -1 = use global)
    QMap<QString, int> m_perTorrentStopAfter;
    QMap<QString, qint64> m_perTorrentMaxSeed;
    // Per-torrent rate caps (info_hash -> KB/s; 0 = unlimited)
    QMap<QString, int> m_perTorrentDownLimit;
    QMap<QString, int> m_perTorrentUpLimit;

    // Number of save_resume_data requests outstanding. processAlerts
    // decrements this as each save_resume_data_alert /
    // save_resume_data_failed_alert lands.
    int m_resumeOutstanding = 0;
    // Per-handle epoch-seconds of last "fast" tick (download_rate above
    // kSlowTorrentThresholdBps). Used by enforceDownloadQueue to skip
    // torrents that haven't transferred meaningfully for >60 s when
    // counting active downloads: a stalled torrent shouldn't permanently
    // hog one of the user's queue slots.
    std::map<lt::torrent_handle, qint64> m_lastFastAt;
    // The deadline window last set per streamed torrent: the same first
    // missing piece again is a no-op, a jump outside it clears the old one.
    struct StreamWindow { int file = -1; int firstMissing = -1; int first = -1; int last = -1; };
    std::map<lt::torrent_handle, StreamWindow> m_streamWindows;
    std::map<lt::torrent_handle, QString> m_streamed;   // torrents a player reads → their hash, for pieceFinished
    // Per-handle "epoch seconds of last resume save" so piece_finished_alert
    // can request a save without thrashing the disk on every piece. Saved
    // only if the last save was more than kMinResumeSaveIntervalSec ago.
    std::map<lt::torrent_handle, qint64> m_lastResumeSaveAt;
    // Fault isolation: count clustered errors per torrent; once a torrent keeps
    // thrashing we pause it so it can't destabilize the rest of the app.
    std::map<lt::torrent_handle, int> m_faultCount;
    std::map<lt::torrent_handle, qint64> m_faultLastAt;
    // Info-hashes of recently removed torrents. Used to drop in-flight
    // save_resume_data_alerts that arrive after removeTorrent, which would
    // otherwise re-create the .resume file we just deleted.
    QSet<QString> m_removedHashes;

    // Handles loaded from resume data that still need a deferred ".!bt"
    // strip pass for files already 100% complete. Calling file_progress()
    // inline right after add_torrent throws "invalid torrent handle":
    // libtorrent hasn't bound storage yet. We process them in the alert
    // loop the first time state_update_alert delivers a status with the
    // file storage attached, then drop them from the set.
    std::set<lt::torrent_handle> m_pendingResumeStripCheck;
    std::set<std::pair<lt::torrent_handle, lt::file_index_t>> m_openWhenFinished;   // see dropIncompleteSuffix
    // Persist a save_resume_data_alert payload to its .resume file under
    // resumeDataDir(). Returns true on success.
    bool persistResumeAlert(const struct lt::save_resume_data_alert *rd);

    // Temp path for incomplete downloads
    QString m_tempPath;
    // Hash -> intended final save path (only when temp path is active)
    QMap<QString, QString> m_torrentIntendedPath;
    // Real info-hash (from the magnet URI) for magnets added this session, so a
    // row has a stable, unique key before metadata arrives: without it,
    // torrentHash() returns empty pre-metadata and the cover/name never resolve.
    std::map<lt::torrent_handle, QString> m_magnetHashes;
    // Hash -> clean-title + type cover hint (game catalog / Stremio), consumed once.
    QMap<QString, CoverHint> m_coverHints;

    // Content layout: 0=Original, 1=CreateSubfolder, 2=NoSubfolder
    int m_contentLayout = 0;
    void applyContentLayout(lt::add_torrent_params &atp);

    // Excluded file name patterns (regex)
    QStringList m_excludedFilePatterns;
    void applyExcludedPatterns(lt::add_torrent_params &atp);

    // Torrent export: auto-copy .torrent files to a backup directory
    QString m_torrentExportDir;
    // Run on complete
    QString m_runOnComplete;
    // Watched folder
    QString m_watchedFolder;
    QTimer *m_watchedFolderTimer = nullptr;
    void scanWatchedFolder();
    // Auto-extract
    bool m_autoExtract = false;
    bool m_autoExtractDelete = false;
    bool m_warnSuspiciousFiles = true;
    bool m_autoDefenderExclude = false;
    QSet<QString> m_securityWarned;          // info-hashes already warned about (warn once)
    QSet<QString> m_defenderExcludedRoots;   // save roots already sent to Defender
    QStringList m_extractPasswords;
    ArchiveExtractor *m_extractor = nullptr;   // owns the QProcess extraction orchestration
    void extractArchives(const QString &savePath, const QString &torrentName,
                         const QString &priorityPassword = QString(),
                         const QString &infoHash = QString());

    // Auto-move
    bool m_autoMoveEnabled = false;
    QString m_autoMovePath;

    // Download queue
    int m_maxActiveDownloads = 0; // 0 = unlimited
    std::set<lt::torrent_handle> m_queuePaused; // torrents paused by queue logic
    void enforceDownloadQueue();

    // Global stats (accumulated from previous sessions)
    qint64 m_globalDownBase = 0;
    qint64 m_globalUpBase = 0;

    // Categories per torrent (hash -> category name)
    QMap<QString, QString> m_categories;
    // Per-category save paths (category name -> save path)
    QMap<QString, QString> m_categorySavePaths;
    // Tags per torrent (hash -> list of tag names)
    QMap<QString, QStringList> m_torrentTags;

    // VPN / Interface binding
    QString m_outgoingInterface;
    bool m_killSwitchEnabled = false;
    bool m_autoResume = false;
    bool m_killSwitchActive = false;
    std::set<lt::torrent_handle> m_killSwitchPaused;

    // Proxy (SOCKS5/HTTP + leak-proof mode): config + settings-building live here.
    bat::ProxyController m_proxy;
    int m_vpnProxyPort = 0;
    int m_vpnAnnouncePort = 0;
    QString m_vpnProxyUser;
    QString m_vpnProxyPass;
    // the user's proxy, or the VPN's while it is set
    void applyProxy();

    // IP filter
    QString m_ipFilterPath;
    QString m_autoBlocklistPath;   // cached auto-updated bad-peer list (merged with the manual one)
    int m_ipFilterCount = 0;
    void rebuildIpFilter();        // merge manual + auto lists into one ip_filter

    // Tracks when each magnet was added so a still-fetching-metadata torrent
    // can show "looking for peers (Xm)" via stateDetail instead of the app
    // silently giving up and deleting it.
    std::map<lt::torrent_handle, qint64> m_magnetAddedAt;
    void checkMagnetTimeouts();   // prunes m_magnetAddedAt once metadata arrives (or the handle dies)

    // Info-hashes whose content is no longer on disk. libtorrent only raises
    // no_such_file_or_directory once it actually reads the file, so a seeding
    // torrent nobody requests never errors and keeps claiming to hold data that
    // was deleted months ago (reported on 4.8.0). We stat for it ourselves.
    // Deleting data is a human action, so 10s is far more resolution than the
    // user needs, and stat-ing every torrent every tick is not free on a NAS.
    // BAT_MISSING_PROBE_MS overrides it: an end-to-end test would otherwise
    // spend half a minute of wall clock per assertion waiting out the
    // confirmation loop, which is how it ends up too slow to run in CI.
    static constexpr int kMissingProbeMs = 10000;
    const int m_missingProbeMs = qEnvironmentVariableIntValue("BAT_MISSING_PROBE_MS") > 0
                                 ? qEnvironmentVariableIntValue("BAT_MISSING_PROBE_MS")
                                 : kMissingProbeMs;
    QSet<QString> m_missingHashes;   // confirmed gone: seen by two probes in a row
    QSet<QString> m_missingSeen;     // the raw result of the previous probe
    QSet<QString> m_contentSeen;     // found on disk by some probe: only these can go missing
    bool m_missingProbeRunning = false;
    qint64 m_lastMissingProbe = 0;
    void checkMissingFiles();
    void pruneRemovedHistory();   // keep the newest 50, removed within 30 days
    // Pausing on confirmed-missing data stops the silent re-download of a
    // torrent whose files the user deleted on purpose. Torrents paused this way
    // are remembered so a manual resume is not undone on the next probe.
    void pauseMissing(const QSet<QString> &confirmed);
    QSet<QString> m_missingPaused;
    bool m_pauseOnMissingData = true;

    // Bandwidth scheduler
    int m_altDownLimit = 0;
    int m_altUpLimit = 0;
    bool m_schedulerEnabled = false;
    int m_scheduleFromHour = 1;
    int m_scheduleToHour = 7;
    int m_scheduleDays = 0x7F; // all days
    bool m_altSpeedsActive = false;
    bool m_preallocate = false;
    bool m_autoRecheck = false;
    bool m_emptyAnnounced = false;   // the last tick before an empty library went out
    int m_portStatus = 0;     // 0=checking,1=open,2=firewalled,3=closed
    bool m_listenOk = false;
    bool m_portmapOk = false;
    int m_normalDownLimit = 0;
    int m_normalUpLimit = 0;
};

#endif
