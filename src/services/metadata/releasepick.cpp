// SPDX-License-Identifier: MIT
// Copyright (c) 2024-2026 Mateus Cruz
// See LICENSE file for details

#include "services/metadata/releasepick.h"

#include <algorithm>

namespace {

// Desirability order of quality tiers given a preference: the preferred tier
// first, then better tiers, then lower ones. Unknown quality always ranks last.
QStringList preferenceOrder(const QString &pref)
{
    if (pref == QLatin1String("4K"))   return {"4K", "1080p", "720p", "480p"};
    if (pref == QLatin1String("720p")) return {"720p", "1080p", "4K", "480p"};
    // "1080p", "Auto", or empty → 1080p is the sweet spot, then up, then down.
    return {"1080p", "4K", "720p", "480p"};
}

// Higher = more desirable. Unknown/unlisted quality scores 0.
int qualityScore(const QString &quality, const QStringList &order)
{
    const int idx = order.indexOf(quality);
    return idx < 0 ? 0 : (order.size() - idx);
}

}

namespace ReleasePick {

int best(const QList<Candidate> &cands, const QString &preferredQuality,
         qint64 maxSizeBytes, bool preferNative)
{
    const QStringList order = preferenceOrder(preferredQuality);

    // Respect the size cap only if at least one alive release fits under it;
    // otherwise the cap is ignored rather than leaving the user with nothing.
    bool anyUnderCap = false;
    if (maxSizeBytes > 0) {
        for (const auto &c : cands)
            if (c.seeders > 0 && c.sizeBytes > 0 && c.sizeBytes <= maxSizeBytes) { anyUnderCap = true; break; }
    }

    int bestIdx = -1;
    int bestQ = -1; int bestAudio = -1; int bestSeeds = -1;
    for (int i = 0; i < cands.size(); ++i) {
        const Candidate &c = cands[i];
        if (c.seeders <= 0) continue;                                  // dead
        if (anyUnderCap && c.sizeBytes > 0 && c.sizeBytes > maxSizeBytes) continue;

        // Prefer the explicit ladder; fall back to the old native bool for callers
        // that haven't been wired to audioRank yet.
        const int audio = c.audioRank > 0 ? c.audioRank : (c.native ? 1 : 0);
        const int q = qualityScore(c.quality, order);
        bool better;
        if (bestIdx < 0) {
            better = true;
        } else if (preferNative && audio != bestAudio) {
            better = audio > bestAudio;              // dubbed > subbed > original
        } else if (q != bestQ) {
            better = q > bestQ;
        } else if (audio != bestAudio) {
            better = audio > bestAudio;              // audio breaks a quality tie
        } else {
            better = c.seeders > bestSeeds;
        }
        if (better) { bestIdx = i; bestQ = q; bestAudio = audio; bestSeeds = c.seeders; }
    }
    return bestIdx;
}

QList<int> arrange(const QList<Candidate> &cands, const QString &preferredQuality, bool preferNative)
{
    const QStringList order = preferenceOrder(preferredQuality);
    QList<int> out;
    out.reserve(cands.size());
    for (int i = 0; i < cands.size(); ++i) out << i;
    std::stable_sort(out.begin(), out.end(), [&](int a, int b) {
        const Candidate &x = cands[a], &y = cands[b];
        if ((x.seeders == 0) != (y.seeders == 0)) return y.seeders == 0;
        if (preferNative && x.audioRank != y.audioRank) return x.audioRank > y.audioRank;
        return qualityScore(x.quality, order) > qualityScore(y.quality, order);
    });
    return out;
}

}
