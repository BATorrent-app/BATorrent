// SPDX-License-Identifier: MIT
// Copyright (c) 2024-2026 Mateus Cruz
// See LICENSE file for details

#pragma once

#include <QString>

// Releases that never opened here: added, looked for their metadata for a
// while, found nobody, and were removed. A site's seed count can be stale (a
// tester's Loki S02E01 said 7 seeds and never started, three times), so what
// happened here is worth more than it. Kept by info-hash in the settings for
// 30 days, after which a swarm may have come back.
namespace DeadReleases {

// How long a torrent must have looked for its metadata before its removal
// says it was dead, and not that the user changed their mind.
constexpr qint64 kMinSearchSecs = 30;

void mark(const QString &infoHash);
bool contains(const QString &infoHash);
void forget(const QString &infoHash);
void clear();

}
