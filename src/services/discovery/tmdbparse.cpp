// SPDX-License-Identifier: MIT
// Copyright (c) 2024-2026 Mateus Cruz
// See LICENSE file for details

#include "services/discovery/tmdbparse.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonValue>
#include <QVariantMap>

#include <algorithm>
#include <climits>
#include <vector>

namespace TmdbParse {

static void appendBackdrops(QStringList &urls,
                            const QJsonArray &arr,
                            const QString &imageBaseUrl,
                            bool untaggedOnly,
                            int limit)
{
    for (const QJsonValue &v : arr) {
        if (urls.size() >= limit)
            return;
        const QJsonObject o = v.toObject();
        const bool untagged = o.value(QLatin1String("iso_639_1")).isNull();
        if (untaggedOnly != untagged)
            continue;
        const QString path = o.value(QLatin1String("file_path")).toString();
        if (path.isEmpty())
            continue;
        const QString url = imageBaseUrl + path;
        if (!urls.contains(url))
            urls << url;
    }
}

static QString yearFromDate(const QString &date)
{
    return date.length() >= 4 ? date.left(4) : QString();
}

static QVariantMap catalogCard(const QJsonObject &o,
                               bool isTv,
                               const QString &posterBase,
                               const QString &backdropBase)
{
    const QString poster = o.value(QLatin1String("poster_path")).toString();
    if (poster.isEmpty())
        return {};

    const QString date = o.value(isTv ? QLatin1String("first_air_date")
                                      : QLatin1String("release_date")).toString();
    QVariantMap m;
    m.insert(QStringLiteral("title"),
             o.value(isTv ? QLatin1String("name") : QLatin1String("title")).toString());
    // Every card carries its id and original name, whatever list it came
    // from: a tile asks for the title's logo by the id, and opening it hunts
    // releases under the original name as well as the translated one.
    m.insert(QStringLiteral("originalTitle"),
             o.value(isTv ? QLatin1String("original_name")
                          : QLatin1String("original_title")).toString());
    m.insert(QStringLiteral("poster"), posterBase + poster);
    if (!backdropBase.isEmpty()) {
        const QString backdrop = o.value(QLatin1String("backdrop_path")).toString();
        m.insert(QStringLiteral("backdrop"),
                 backdrop.isEmpty() ? QString() : backdropBase + backdrop);
    }
    m.insert(QStringLiteral("year"), yearFromDate(date));
    m.insert(QStringLiteral("rating"), o.value(QLatin1String("vote_average")).toDouble());
    // How many people know it: who rated it, and for one just out, who is looking.
    m.insert(QStringLiteral("known"), o.value(QLatin1String("vote_count")).toDouble()
                                      + 20 * o.value(QLatin1String("popularity")).toDouble());
    m.insert(QStringLiteral("overview"), o.value(QLatin1String("overview")).toString());
    m.insert(QStringLiteral("type"), isTv ? QStringLiteral("series") : QStringLiteral("movie"));
    m.insert(QStringLiteral("tmdbId"), o.value(QLatin1String("id")).toInt());
    return m;
}

static QJsonArray resultsArray(const QByteArray &json)
{
    if (json.isEmpty())
        return {};
    return QJsonDocument::fromJson(json).object().value(QLatin1String("results")).toArray();
}

QString logoUrl(const QByteArray &imagesJson, const QString &imageBaseUrl)
{
    const QJsonArray arr = QJsonDocument::fromJson(imagesJson)
                               .object().value(QLatin1String("logos")).toArray();
    QString best;
    double bestScore = -1.0;
    for (const QJsonValue &v : arr) {
        const QJsonObject o = v.toObject();
        const QString path = o.value(QLatin1String("file_path")).toString();
        if (path.isEmpty()) continue;
        // A PNG keeps its transparency; an SVG does too but Qt will not draw
        // every one TMDB holds, and a logo in a box is worse than no logo.
        if (!path.endsWith(QLatin1String(".png"), Qt::CaseInsensitive)) continue;
        const QString lang = o.value(QLatin1String("iso_639_1")).toString();
        double score = o.value(QLatin1String("vote_average")).toDouble();
        if (lang == QLatin1String("en")) score += 100.0;
        else if (lang.isEmpty())         score += 50.0;
        if (score > bestScore) { bestScore = score; best = path; }
    }
    return best.isEmpty() ? QString() : imageBaseUrl + best;
}

QStringList backdropUrls(const QByteArray &imagesJson,
                         const QString &imageBaseUrl,
                         int limit)
{
    QStringList urls;
    if (imagesJson.isEmpty() || limit <= 0)
        return urls;

    const QJsonArray arr = QJsonDocument::fromJson(imagesJson)
                               .object()
                               .value(QLatin1String("backdrops"))
                               .toArray();
    appendBackdrops(urls, arr, imageBaseUrl, /*untaggedOnly=*/true, limit);
    appendBackdrops(urls, arr, imageBaseUrl, /*untaggedOnly=*/false, limit);
    return urls;
}

QString youtubeTrailerKey(const QByteArray &videosJson)
{
    if (videosJson.isEmpty())
        return {};

    QString teaser;
    const QJsonArray arr = QJsonDocument::fromJson(videosJson)
                               .object()
                               .value(QLatin1String("results"))
                               .toArray();
    for (const QJsonValue &v : arr) {
        const QJsonObject o = v.toObject();
        if (o.value(QLatin1String("site")).toString() != QLatin1String("YouTube"))
            continue;
        const QString type = o.value(QLatin1String("type")).toString();
        const QString key = o.value(QLatin1String("key")).toString();
        if (key.isEmpty())
            continue;
        if (type == QLatin1String("Trailer"))
            return key;
        if (teaser.isEmpty() && type == QLatin1String("Teaser"))
            teaser = key;
    }
    return teaser;
}

QVariantList episodeRows(const QByteArray &seasonJson, const QString &stillBase)
{
    QVariantList eps;
    if (seasonJson.isEmpty())
        return eps;

    const QJsonArray arr = QJsonDocument::fromJson(seasonJson)
                               .object()
                               .value(QLatin1String("episodes"))
                               .toArray();
    eps.reserve(arr.size());
    for (const QJsonValue &v : arr) {
        const QJsonObject o = v.toObject();
        QVariantMap m;
        m.insert(QStringLiteral("episode"), o.value(QLatin1String("episode_number")).toInt());
        m.insert(QStringLiteral("name"), o.value(QLatin1String("name")).toString());
        m.insert(QStringLiteral("air_date"), o.value(QLatin1String("air_date")).toString());
        m.insert(QStringLiteral("overview"), o.value(QLatin1String("overview")).toString());
        m.insert(QStringLiteral("runtime"), o.value(QLatin1String("runtime")).toInt());
        m.insert(QStringLiteral("rating"), o.value(QLatin1String("vote_average")).toDouble());
        const QString still = o.value(QLatin1String("still_path")).toString();
        m.insert(QStringLiteral("still"), still.isEmpty() ? QString() : stillBase + still);
        eps << m;
    }
    return eps;
}

QVariantMap workDetails(const QByteArray &detailsJson, int castLimit)
{
    QVariantMap m;
    const QJsonObject root = QJsonDocument::fromJson(detailsJson).object();
    if (root.isEmpty())
        return m;

    QStringList genres;
    for (const QJsonValue &v : root.value(QLatin1String("genres")).toArray()) {
        const QString name = v.toObject().value(QLatin1String("name")).toString();
        if (!name.isEmpty()) genres << name;
    }

    struct Billed { int order; QString name; };
    std::vector<Billed> billed;
    const QJsonArray cast = root.value(QLatin1String("credits")).toObject()
                                .value(QLatin1String("cast")).toArray();
    for (const QJsonValue &v : cast) {
        const QJsonObject o = v.toObject();
        const QString name = o.value(QLatin1String("name")).toString();
        if (name.isEmpty()) continue;
        billed.push_back({ o.value(QLatin1String("order")).toInt(INT_MAX), name });
    }
    std::stable_sort(billed.begin(), billed.end(),
                     [](const Billed &a, const Billed &b) { return a.order < b.order; });
    QStringList names;
    for (const Billed &b : billed) {
        if (names.size() >= castLimit) break;
        names << b.name;
    }

    m.insert(QStringLiteral("genres"), genres);
    m.insert(QStringLiteral("cast"), names);
    m.insert(QStringLiteral("seasons"), root.value(QLatin1String("number_of_seasons")).toInt());
    // a film carries imdb_id itself, a show only under external_ids
    QString imdb = root.value(QLatin1String("imdb_id")).toString();
    if (imdb.isEmpty())
        imdb = root.value(QLatin1String("external_ids")).toObject().value(QLatin1String("imdb_id")).toString();
    m.insert(QStringLiteral("imdbId"), imdb);
    const QJsonObject col = root.value(QLatin1String("belongs_to_collection")).toObject();
    m.insert(QStringLiteral("collectionId"), col.value(QLatin1String("id")).toInt());
    m.insert(QStringLiteral("collectionName"), col.value(QLatin1String("name")).toString());

    // The names uploaders use: the original, and the English one from the
    // appended translations (the US one first). TMDB leaves the English
    // translation's title empty when the work is English to begin with.
    const bool isTv = root.contains(QLatin1String("original_name"));
    const QLatin1String nameKey = isTv ? QLatin1String("name") : QLatin1String("title");
    const QString original = root.value(isTv ? QLatin1String("original_name")
                                             : QLatin1String("original_title")).toString();
    QString english;
    int englishRank = 0;
    for (const QJsonValue &v : root.value(QLatin1String("translations")).toObject()
                                   .value(QLatin1String("translations")).toArray()) {
        const QJsonObject t = v.toObject();
        if (t.value(QLatin1String("iso_639_1")).toString() != QLatin1String("en")) continue;
        const QString name = t.value(QLatin1String("data")).toObject().value(nameKey).toString().trimmed();
        if (name.isEmpty()) continue;
        const int rank = t.value(QLatin1String("iso_3166_1")).toString() == QLatin1String("US") ? 2 : 1;
        if (rank > englishRank) { englishRank = rank; english = name; }
    }
    if (english.isEmpty() && root.value(QLatin1String("original_language")).toString() == QLatin1String("en"))
        english = original;
    m.insert(QStringLiteral("originalLanguage"), root.value(QLatin1String("original_language")).toString());
    m.insert(QStringLiteral("originalTitle"), original);
    m.insert(QStringLiteral("englishTitle"), english);
    return m;
}

QVariantList collectionParts(const QByteArray &json, const QString &posterBase,
                             const QString &backdropBase)
{
    QVariantList items;
    const QJsonArray parts = QJsonDocument::fromJson(json).object().value(QLatin1String("parts")).toArray();
    for (const QJsonValue &v : parts) {
        const QVariantMap m = catalogCard(v.toObject(), false, posterBase, backdropBase);
        if (!m.isEmpty()) items.append(m);
    }
    std::stable_sort(items.begin(), items.end(), [](const QVariant &a, const QVariant &b) {
        const int ya = a.toMap().value(QStringLiteral("year")).toInt();
        const int yb = b.toMap().value(QStringLiteral("year")).toInt();
        if ((ya > 0) != (yb > 0)) return ya > 0;
        return ya < yb;
    });
    return items;
}

QVariantList recommendationRows(const QByteArray &json,
                                bool isTv,
                                const QString &posterBase,
                                int limit)
{
    QVariantList items;
    if (limit <= 0)
        return items;
    for (const QJsonValue &v : resultsArray(json)) {
        const QVariantMap m = catalogCard(v.toObject(), isTv, posterBase, {});
        if (m.isEmpty())
            continue;
        items.append(m);
        if (items.size() >= limit)
            break;
    }
    return items;
}

QVariantList shelfRows(const QByteArray &json,
                       bool isTv,
                       const QString &posterBase,
                       const QString &backdropBase)
{
    QVariantList items;
    for (const QJsonValue &v : resultsArray(json)) {
        const QVariantMap m = catalogCard(v.toObject(), isTv, posterBase, backdropBase);
        if (!m.isEmpty())
            items.append(m);
    }
    return items;
}

QVariantList multiSearchRows(const QByteArray &json, const QString &posterBase,
                             const QString &backdropBase)
{
    QVariantList items;
    for (const QJsonValue &v : resultsArray(json)) {
        const QJsonObject o = v.toObject();
        const QString mt = o.value(QLatin1String("media_type")).toString();
        if (mt != QLatin1String("movie") && mt != QLatin1String("tv"))
            continue;
        const bool isTv = mt == QLatin1String("tv");
        const QVariantMap m = catalogCard(o, isTv, posterBase, backdropBase);
        if (!m.isEmpty())
            items.append(m);
    }
    return items;
}

} // namespace TmdbParse
