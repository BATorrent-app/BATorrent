// SPDX-License-Identifier: MIT
// Copyright (c) 2024-2026 Mateus Cruz
// See LICENSE file for details

#include "services/discovery/discoverysearch.h"

#include <QSet>
#include <QVariantMap>
#include <algorithm>
#include <cmath>
#include <vector>

namespace DiscoverySearch {

// Case, accents, punctuation and a leading "the" never decide a match.
static QString folded(const QString &s)
{
    QString out;
    for (const QChar c : s.normalized(QString::NormalizationForm_D).toLower()) {
        if (c.isMark()) continue;
        if (c.isLetterOrNumber()) out += c;
        else if (!out.isEmpty() && !out.endsWith(QLatin1Char(' '))) out += QLatin1Char(' ');
    }
    out = out.trimmed();
    return out.startsWith(QLatin1String("the ")) ? out.mid(4) : out;
}

static double nameMatch(const QString &query, const QString &title)
{
    const QString t = folded(title);
    if (t.isEmpty() || query.isEmpty()) return 0;
    if (t == query) return 2.0;
    if (t.startsWith(query)) return 0.5;
    return t.contains(query) ? 0.4 : 0;
}

// The name counts as much as a hundred times the audience: an exact name wins
// among titles people know, and a namesake nobody rated does not pass them.
static double score(const QString &query, const QVariantMap &m)
{
    const double name = std::max(nameMatch(query, m.value(QStringLiteral("title")).toString()),
                                 nameMatch(query, m.value(QStringLiteral("originalTitle")).toString()));
    // Fewer people rate a game on IGDB, or a series on TMDB, than a film as well known.
    const QString type = m.value(QStringLiteral("type")).toString();
    const double scale = type == QLatin1String("game") ? 8 : type == QLatin1String("series") ? 3 : 1;
    return name + std::log10(1 + scale * std::max(0.0, m.value(QStringLiteral("known")).toDouble()));
}

QVariantList rankAndMerge(const QString &query, const QVariantList &works, const QList<QVariantList> &more)
{
    struct Entry { double score; double rating; QVariant work; };
    std::vector<Entry> all;
    const QString q = folded(query);
    auto add = [&](const QVariantList &page) {
        for (const QVariant &v : page) {
            const QVariantMap m = v.toMap();
            all.push_back({ score(q, m), m.value(QStringLiteral("rating")).toDouble(), v });
        }
    };
    add(works);
    for (const QVariantList &page : more) add(page);
    std::stable_sort(all.begin(), all.end(), [](const Entry &a, const Entry &b) {
        return a.score != b.score ? a.score > b.score : a.rating > b.rating;
    });

    QVariantList out;
    QSet<QString> seen;
    for (const Entry &e : all) {
        const QVariantMap m = e.work.toMap();
        const QString key = m.value(QStringLiteral("title")).toString().toLower()
                          + QLatin1Char('|')
                          + m.value(QStringLiteral("year")).toString()
                          + QLatin1Char('|')
                          + m.value(QStringLiteral("type")).toString();
        if (seen.contains(key)) continue;
        seen.insert(key);
        out.append(e.work);
    }
    return out;
}

} // namespace DiscoverySearch
