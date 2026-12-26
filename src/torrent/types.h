// SPDX-License-Identifier: MIT
// Copyright (c) 2024-2026 Mateus Cruz
// See LICENSE file for details

#ifndef TORRENT_TYPES_H
#define TORRENT_TYPES_H

#include <QString>
#include <QStringList>
#include <libtorrent/torrent_handle.hpp>

struct TorrentInfo {
    lt::torrent_handle handle;
    QString name;
    QString savePath;
    // Every scalar carries a default: `TorrentInfo t;` is default-initialisation,
    // so anything left out here is read as garbage: an indeterminate `paused`
    // renders a running torrent as stopped.
    qint64 totalSize = 0;
    qint64 totalDone = 0;
    float progress = 0.0f;
    int downloadRate = 0;
    int uploadRate = 0;
    int numPeers = 0;
    int numSeeds = 0;
    QString stateString;
    QString stateDetail;   // why a downloading torrent isn't moving ("" when fine)
    // Same fact for a 178px tile, where the sentence above only elides. Always
    // written next to it so the two cannot say different things.
    QString stateDetailShort;
    bool paused = false;
    bool completed = false;
    // Straight from libtorrent, which counts pieces instead of comparing a
    // float: finished = every piece with priority > 0 is on disk (so it
    // respects deselected files); seeding = every piece, wanted or not.
    bool finished = false;
    bool seeding = false;
    bool filesMissing = false;   // data was deleted/moved off disk under a live torrent
    bool hasError = false;       // libtorrent parked it: disk full, permissions, bad piece storage
    // The error is the disk being full: told by the error code, because the
    // message is the system's and arrives in the system's language.
    bool diskFull = false;
    // From libtorrent's downloading_metadata, never from !hasMetadata: a
    // default-constructed TorrentInfo must not claim to be fetching.
    bool fetchingMetadata = false;
    qint64 fetchingSecs = -1;    // how long it has been looking, -1 when not
    bool queued = false;   // paused by the download-queue cap, not the user
    int queuePos = 0;      // 1-based position among queued torrents
    float ratio = 0.0f;
    float availability = 0;     // distributed copies (swarm health)
    qint64 totalUploaded = 0;
    qint64 addedTime = 0;       // unix seconds
    qint64 completedTime = 0;   // unix seconds it finished, 0 while it hasn't
    bool direct = false;        // goes around the in-app VPN (SessionManager::setTorrentDirect)
    QString category;
    QStringList tags;
};

// Stable classification key for a torrent's state: the token every UI surface
// keys its colour off (grid tile, detail bar, status dot). Distinct from
// TorrentInfo::stateString, which is a *translated label* and therefore useless
// for comparison. Lives here so the poster model and the selection bridge can't
// drift apart.
// libtorrent answers is_finished/is_seeding by comparing wanted-bytes-done to
// wanted-bytes, so a torrent with nothing wanted YET answers yes: a magnet whose
// metadata has not arrived (total_wanted == 0) reports finished and seeding
// while it has never transferred a byte. Every caller has to qualify those two
// flags through this, or a fresh magnet shows up as SEEDING.
inline bool torrentHasWork(bool hasMetadata, long long totalWanted)
{
    return hasMetadata && totalWanted > 0;
}

inline QString formatElapsedShort(qint64 secs)
{
    if (secs < 0) return {};
    if (secs < 60)   return QStringLiteral("%1s").arg(secs);
    if (secs < 3600) return QStringLiteral("%1m %2s").arg(secs / 60).arg(secs % 60);
    return QStringLiteral("%1h %2m").arg(secs / 3600).arg((secs % 3600) / 60, 2, 10, QLatin1Char('0'));
}

inline QString torrentStateKey(const TorrentInfo &info)
{
    // Missing first, then error. filesMissing is itself derived from an errc
    // (no_such_file_or_directory), so testing hasError first would swallow the
    // more specific diagnosis and tell the user "error" when we know exactly
    // which error it is and how to fix it.
    if (info.filesMissing) return QStringLiteral("missing");
    if (info.hasError)     return QStringLiteral("error");
    if (info.completed)    return QStringLiteral("completed");
    if (info.queued)       return QStringLiteral("queued");
    if (info.paused)       return QStringLiteral("paused");
    if (info.fetchingMetadata) return QStringLiteral("fetching");
    // Ask libtorrent, don't compare a float. progress is total_wanted_done over
    // total_wanted in floating point, so a finished torrent can sit at
    // 0.99999994 and never satisfy >= 1.0f: that is a torrent stuck on
    // DOWNLOADING for months over a few bytes it already has. is_finished
    // counts pieces, and already excludes priority-0 files, which is what the
    // old totalDone > 0 guard was reaching for.
    if (info.finished || info.seeding) return QStringLiteral("seeding");
    return QStringLiteral("downloading");
}

// Translation key for the label that goes with torrentStateKey(), or empty when
// libtorrent's own state enum says more than the key does (checking files,
// fetching metadata: both live under "downloading").
//
// The grid renders a label built from the key and the list renders stateString.
// Deriving them separately (key from TorrentInfo's flags, string from the
// libtorrent enum) lets the same torrent read "Seeding" in one view and
// "Downloading" in the other, so one classification has to feed both.
inline QString torrentStateLabelKey(const TorrentInfo &info)
{
    const QString key = torrentStateKey(info);
    if (key == QLatin1String("missing"))   return QStringLiteral("state_files_missing");
    if (key == QLatin1String("error"))     return QStringLiteral("state_error");
    if (key == QLatin1String("completed")) return QStringLiteral("state_completed");
    if (key == QLatin1String("queued"))    return QStringLiteral("state_queued");
    if (key == QLatin1String("paused"))
        // "Stop seeding after download" pauses the handle directly, so a
        // finished torrent otherwise reads as bare "Paused": ambiguous about
        // whether the download itself got done.
        return info.finished ? QStringLiteral("state_paused_done")
                             : QStringLiteral("state_paused");
    if (key == QLatin1String("seeding"))   return QStringLiteral("state_seeding");
    if (key == QLatin1String("fetching"))  return QStringLiteral("state_metadata");
    return {};
}

struct PeerInfo {
    QString ip;
    int port;
    int downloadRate;
    int uploadRate;
    float progress;
    QString client;
};

// What the Add download window decided for one item: where it goes, which
// files (priority per file in the torrent's order, 0 = skip; empty = all)
// and whether it starts.
struct AddOptions {
    QString savePath;
    std::vector<int> filePriorities;
    bool paused = false;
};

struct FileInfo {
    QString path;
    qint64 size;
    float progress;
    int priority;
};

struct TrackerInfo {
    QString url;
    int tier;
    QString status;
};

// Shared so the IEngine interface (and the IPC layer) can name them: moved out
// of SessionManager's body for the engine/UI split.
struct RemovedEntry {
    QString hash;
    QString name;
    qint64 totalSize;
    qint64 removedAt;     // unix seconds
    QString resumePath;   // absolute path to the snapshot file
};

struct DetailedStats {
    int dhtNodes = 0;
    int peersCount = 0;
    qint64 totalWasted = 0;       // redundant + failed bytes
    int diskReadQueue = 0;
    int diskWriteQueue = 0;
    bool hasIncomingConnections = false;
};

// Advanced libtorrent tuning: exposed in Settings → Advanced. Lives here (not
// nested in SessionManager) so IEngine and the IPC layer can name it.
struct AdvancedSettings {
    int aioThreads = 10;
    int hashingThreads = 2;
    int filePoolSize = 100;
    int checkingMemUsage = 512;   // × 16KB = 8MB default
    int diskIOReadMode = 0;       // 0=EnableOSCache, 1=DisableOSCache
    int diskIOWriteMode = 0;      // 0=EnableOSCache, 1=DisableOSCache, 2=WriteThrough
    int connectionsLimit = 500;
    int connectionSpeed = 30;
    int maxUploadsPerTorrent = 4;
    int maxConnectionsPerTorrent = 100;
    int unchokeSlotsLimit = 20;
    int chokingAlgorithm = 0;     // 0=FixedSlots, 1=RateBased
    int seedChokingAlgorithm = 0; // 0=RoundRobin, 1=FastestUpload, 2=AntiLeech
    int sendBufferWatermark = 500; // KB
    int outgoingPortMin = 0;
    int outgoingPortMax = 0;
    bool rateLimitIpOverhead = false;
    bool ignoreLimitsOnLAN = true;
};

#endif
