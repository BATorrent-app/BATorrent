// SPDX-License-Identifier: MIT
// Copyright (c) 2024-2026 Mateus Cruz
// See LICENSE file for details

#ifndef RELEASEPICK_H
#define RELEASEPICK_H

#include <QList>
#include <QString>

// Pure "best release" ranking for the one-click Get & Watch flow. Given the
// search results for a title, pick the release a sensible person would: honor
// the user's quality preference (with graceful fallback), respect a max-size
// cap when one is set, then prefer the user's own language, then seeders.
// Dead releases (0 seeders) are never chosen.
namespace ReleasePick {

struct Candidate {
    QString quality;     // "4K" | "1080p" | "720p" | "480p" | "" (unknown)
    bool native = false; // legacy: any match for the user's language (dub or sub)
    int audioRank = 0;   // 3 = dubbed, 2 = maybe dubbed, 1 = subtitled, 0 = original: preferNative uses this ladder
    int seeders = 0;
    qint64 sizeBytes = 0;
};

// Returns the index of the best candidate, or -1 if none is usable.
// preferredQuality: "4K" | "1080p" | "720p" | "Auto"/"" (Auto = 1080p sweet spot).
// maxSizeBytes: 0 = no cap.
// preferNative: when true, language wins over quality using the audio ladder
// (dubbed > maybe > subtitled > original). When false, quality leads and audioRank /
// native is only a tiebreaker.
int best(const QList<Candidate> &cands, const QString &preferredQuality,
         qint64 maxSizeBytes, bool preferNative = true);

// The same preferences over a whole list that already has an order of its own:
// what plays in the user's language first, then their quality, and inside each
// of those groups the order given. What is known to have nobody sharing goes
// last (seeders < 0 is "not said", which is not that). Returns the indexes.
QList<int> arrange(const QList<Candidate> &cands, const QString &preferredQuality, bool preferNative = true);

}

#endif
