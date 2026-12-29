// SPDX-License-Identifier: MIT
// Copyright (c) 2024-2026 Mateus Cruz
// See LICENSE file for details

#pragma once

#include <QString>
#include <QStringList>
#include <QtGlobal>
#include <cstdint>
#include <string>
#include <utility>
#include <vector>

// Pure resume / remove / finish-alert policy split out of SessionManager so
// it can be tested without an lt::session.
namespace SessionResume {

inline constexpr char kIncompleteSuffix[] = ".!bt";
inline constexpr int kRemovedHistoryKeep = 50;
// "Recently removed" means recently: past this a removed torrent is not
// offered back, and its cover and metadata stop being kept for it.
inline constexpr qint64 kRemovedHistoryMaxAgeSecs = 30LL * 24 * 3600;

QString resumeFileName(const QString &hash);
QString corruptSidecarName(const QString &resumeFileName);
QString removedHistoryDir(const QString &resumeDataDir);
QString partsSidecarName(const QString &hash);

// Pre-3.0 AppData was <APPDATA>/BATorrent; v3+ is <APPDATA>/BATorrent/BATorrent.
// Legacy resumes sit at parent(appData)/resume.
QString legacyResumeDir(const QString &appDataLocation);

// True when a one-shot copy from legacy → new is warranted (caller already
// flipped the resumeMigrated flag; new dir empty; paths differ; legacy has files).
bool shouldCopyLegacyResumes(bool newDirHasResumes,
                             const QString &legacyResumePath,
                             const QString &newResumePath,
                             bool legacyHasResumeOrTorrentFiles);

enum class CorruptResumeAction {
    Quarantine,     // no torrent_info → rename to .corrupt and skip
    RecoverRecheck, // has ti → clear piece state, add, force_recheck
};

CorruptResumeAction corruptResumeAction(bool hasTorrentInfo);

struct DiskFilePresence {
    bool plainIsFile = false;
    qint64 plainSize = 0;
    bool btIsFile = false;
    qint64 btSize = 0;
};

struct SuffixReconcile {
    std::string chosen;          // relative path after .!bt ↔ plain reconcile
    bool wantedFullSize = true;  // false if this file is wanted but neither variant matches size
};

// Prefer full-size plain over full-size .!bt; else keep effective path.
// Unwanted (priority-0) misses do not spoil "all wanted full size".
SuffixReconcile reconcileIncompleteSuffix(const std::string &effectivePath,
                                          std::int64_t wantSize,
                                          bool wanted,
                                          const DiskFilePresence &disk);

bool stripIncompleteSuffix(std::string &path);
std::string withIncompleteSuffix(const std::string &path);

// Windows: another reader (a player, an antivirus) has the file open in a way
// that keeps it from being renamed. libtorrent answers that by copying the
// whole file, gigabytes, while it plays.
bool renameBlocked(const QString &path);

// What an interrupted copy leaves: "X" shorter than the file, beside the whole
// "X.!bt". libtorrent won't rename over it.
bool isLeftoverCopy(const DiskFilePresence &disk, std::int64_t wantSize);

// Top-level names for trash: first path segment, backslash-normalised.
QStringList topLevelTrashNames(const QStringList &filePaths);

// Both base and base.!bt under savePath, plus the .{hash}.parts sidecar.
QStringList trashTargetsForRemoval(const QString &savePath,
                                   const QStringList &topLevelNames,
                                   const QString &hash);

// Permanent vs trash is a caller choice; this only says whether any targets
// should be scheduled when deleteFiles is requested.
bool shouldScheduleFileRemoval(bool deleteFiles, const QStringList &trashTargets);

enum class RemovalDisposition {
    Keep,             // leave data on disk (deleteFiles false, or no targets)
    Trash,            // recoverable OS trash
    PermanentDelete,  // hard delete (permanent flag)
};

// deleteFiles × permanent × non-empty targets → what removeTorrent schedules.
RemovalDisposition removalDisposition(bool deleteFiles,
                                      bool permanent,
                                      const QStringList &trashTargets);

// Paths that still exist: scheduleTrash/Delete skip missing entries (already
// gone, or never created) instead of treating absence as failure.
QStringList existingRemovalTargets(const QStringList &targets);

// True when libtorrent reported payload bytes this session (gates move/pause/
// extract and pairs with shouldEmitTorrentFinished for user-facing notify).
bool downloadedPayloadThisSession(std::int64_t totalPayloadDownload);

// Intended temp→final path wins; else optional auto-move folder; else stay.
QString finishMoveDestination(const QString &intendedPathOrEmpty,
                              bool autoMoveEnabled,
                              const QString &autoMovePath);

// Finish-alert mute: payload==0 (resume verify) OR marked complete at startup.
bool shouldEmitTorrentFinished(bool downloadedThisSession, bool completedAtStartup);

// Oldest-first pairs; when count > keep, return the hashes that must be pruned.
QStringList removedHistoryHashesToPrune(
    const std::vector<std::pair<qint64, QString>> &sortedOldestFirst,
    int keep = kRemovedHistoryKeep);
// The same, and also every entry removed more than maxAgeSecs before nowSecs.
QStringList removedHistoryHashesToPrune(
    const std::vector<std::pair<qint64, QString>> &sortedOldestFirst,
    int keep, qint64 nowSecs, qint64 maxAgeSecs);

} // namespace SessionResume
