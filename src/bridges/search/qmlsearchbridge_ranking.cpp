// SPDX-License-Identifier: MIT
// Copyright (c) 2024-2026 Mateus Cruz
// See LICENSE file for details
//
// QmlSearchBridge: relevance ranking and best-release pick.

#include "bridges/search/qmlsearchbridge.h"
#include "bridges/search/qmlsearchbridge_util.h"
#include "torrent/iengine.h"
#include "services/metadata/audiomode.h"
#include "services/metadata/episodegroup.h"
#include "services/metadata/metadataresolver.h"
#include "services/discovery/discoveryservice.h"
#include "services/downloads/httpdownloadmanager.h"
#include "services/downloads/filehostresolver.h"
#include "services/metadata/nameparser.h"
#include "services/metadata/releasegroup.h"
#include "services/metadata/releasepick.h"
#include "services/metadata/gamereleasepick.h"
#include "services/metadata/searchranker.h"
#include "services/metadata/releasetrust.h"
#include "services/integrations/rssmanager.h"
#include "services/discovery/addonmanager.h"
#include "services/discovery/gamesourcemanager.h"
#include "services/platform/utils.h"
#include "services/platform/contentlanguage.h"
#include "services/platform/translator.h"

#include <QClipboard>
#include <QGuiApplication>
#include <QNetworkAccessManager>
#include <QNetworkRequest>
#include <QNetworkReply>
#include <QRegularExpression>
#include <QSettings>
#include <QStorageInfo>
#include <QUrl>
#include <algorithm>

QStringList QmlSearchBridge::queryWords() const
{
    return SearchRanker::significantWords(m_activeQuery);
}

int QmlSearchBridge::relevance(const QString &name, const QStringList &words) const
{
    return SearchRanker::relevanceScore(name, words);
}

QVariantList QmlSearchBridge::queryWordSets() const
{
    QVariantList out;
    // the names this drill-down was actually searched under; falls back to the
    // typed query for a flat/raw search, where there is no picked work
    const QStringList titles = m_activeTitles.isEmpty() ? QStringList{ m_activeQuery }
                                                        : m_activeTitles;
    for (const QString &t : titles) {
        const QStringList w = SearchRanker::significantWords(t);
        if (!w.isEmpty()) out << QVariant(w);
    }
    return out;
}

int QmlSearchBridge::relevanceMulti(const QString &name, const QVariantList &sets) const
{
    QList<QStringList> ws;
    ws.reserve(sets.size());
    for (const QVariant &v : sets) ws << v.toStringList();
    return SearchRanker::bestRelevance(name, ws);
}

QList<GameReleasePick::Candidate> QmlSearchBridge::gameCandidates() const
{
    QStringList words;
    for (const QVariant &set : queryWordSets()) words << set.toStringList();
    QList<GameReleasePick::Candidate> cands;
    cands.reserve(m_results.size());
    for (int i = 0; i < m_results.size(); ++i) {
        const bool hasUri = (i < m_resultMagnets.size() && !m_resultMagnets[i].isEmpty())
                         || (i < m_resultHttp.size() && !m_resultHttp[i].isEmpty());
        const QVariantMap row = m_results[i].toMap();
        GameReleasePick::Candidate c = SearchBridgeUtil::gameCandFromRow(row, hasUri);
        const QString full = row.value(QStringLiteral("fullName")).toString();
        c.otherName = GameReleasePick::namesAnother(full.isEmpty() ? row.value(QStringLiteral("name")).toString() : full, words);
        cands.append(c);
    }
    return cands;
}

QVariantList QmlSearchBridge::gameOrder() const
{
    const QList<GameReleasePick::Candidate> cands = gameCandidates();
    const QVariantList sets = queryWordSets();
    QList<int> idx;
    for (int i = 0; i < cands.size(); ++i)
        if (!cands[i].otherName && relevanceMulti(m_results[i].toMap().value(QStringLiteral("name")).toString(), sets) >= 100) idx << i;
    std::stable_sort(idx.begin(), idx.end(), [&cands](int a, int b) {
        return GameReleasePick::compareCandidates(cands[a], cands[b]) > 0;
    });
    QVariantList out;
    for (int i : idx) out << i;
    return out;
}

int QmlSearchBridge::pickBestResult(bool torrentOnly) const
{
    if (m_isGameSearch || m_workType == QLatin1String("game")) {
        const QList<GameReleasePick::Candidate> cands = gameCandidates();
        // The page only lists what names the whole title: last year's game, with
        // a known group and a higher version, is no pick for this one.
        const QVariantList sets = queryWordSets();
        QList<GameReleasePick::Candidate> named = cands;
        for (int i = 0; i < named.size(); ++i) {
            if (torrentOnly && (i >= m_resultMagnets.size() || m_resultMagnets[i].isEmpty())) named[i].hasUri = false;
            if ((m_titleSources && named[i].otherName)
                || relevanceMulti(m_results[i].toMap().value(QStringLiteral("name")).toString(), sets) < 100) {
                named[i].hasUri = false;
                named[i].sizeBytes = 0;
            }
        }
        const int pick = GameReleasePick::best(named);
        // A picked title with nothing usable says so; it never becomes another game.
        return pick >= 0 || m_titleSources ? pick : GameReleasePick::best(cands);
    }

    // The page only lists what names the whole title, and a pick it does not
    // list is no pick: "The Lion King" went to another film the indexers added.
    QList<bool> listed(m_results.size(), true);
    if (m_titleSources && m_workType == QLatin1String("movie")) {
        const QVariantList sets = queryWordSets();
        for (int i = 0; i < m_results.size(); ++i) {
            const QVariantMap m = m_results.at(i).toMap();
            listed[i] = m.value(QStringLiteral("fromAddon")).toBool() || m.value(QStringLiteral("byId")).toBool()
                     || relevanceMulti(m.value(QStringLiteral("name")).toString(), sets) >= 100;
        }
    }

    // A box set holds the film too (an addon names the file), but one film's
    // pick is that film: sets only count when there is nothing else.
    bool anySingle = false;
    for (int i = 0; i < m_results.size(); ++i) {
        const QVariantMap m = m_results.at(i).toMap();
        if (listed[i] && !m.value(QStringLiteral("inPack")).toBool() && m.value(QStringLiteral("seedsN")).toInt() > 0) {
            anySingle = true;
            break;
        }
    }
    QList<ReleasePick::Candidate> cands;
    cands.reserve(m_results.size());
    for (int i = 0; i < m_results.size(); ++i) {
        const QVariantMap m = m_results.at(i).toMap();
        const bool skip = !listed[i] || (anySingle && m.value(QStringLiteral("inPack")).toBool());
        const int audioRank = SearchBridgeUtil::audioRank(m);
        cands.append({ m.value(QStringLiteral("quality")).toString(),
                       m.value(QStringLiteral("native")).toBool() || audioRank > 0,
                       audioRank,
                       skip ? 0 : m.value(QStringLiteral("seedsN")).toInt(),   // 0 seeds: never picked
                       m.value(QStringLiteral("sizeBytes")).toLongLong() });
    }
    const QSettings s(QStringLiteral("BATorrent"), QStringLiteral("BATorrent"));
    const QString prefQ = SearchBridgeUtil::preferredQuality();
    const qint64 maxBytes = s.value(QStringLiteral("preferMaxSize"), 0).toLongLong() * 1024 * 1024;
    const bool preferNative = s.value(QStringLiteral("preferNativeLang"), true).toBool();
    return ReleasePick::best(cands, prefQ, maxBytes, preferNative);
}

double QmlSearchBridge::gameSizeFloor(const QVariantList &sizes) const
{
    QList<qint64> bytes;
    for (const QVariant &s : sizes) bytes << s.toLongLong();
    return double(GameReleasePick::sizeFloor(bytes));
}

int QmlSearchBridge::compareBuildVersions(const QString &a, const QString &b) const
{
    return GameReleasePick::compareVersions(a, b);
}

QVariantMap QmlSearchBridge::newerBuild(const QString &title, const QString &installedRelease) const
{
    const QString have = GameReleasePick::parseVersion(installedRelease);
    if (have.isEmpty() || title.trimmed().isEmpty()) return {};
    const QString want = NameParser::parse(title).cleanTitle;
    QVariantMap best;
    QString bestVersion = have;
    for (const GameDownload &g : GameSourceManager::instance().search(title, 60)) {
        // the same game, not a sequel or a soundtrack that shares words with it
        if (NameParser::parse(g.cleanTitle).cleanTitle.compare(want, Qt::CaseInsensitive) != 0) continue;
        const QString v = GameReleasePick::parseVersion(g.title);
        if (v.isEmpty() || GameReleasePick::compareVersions(v, bestVersion) <= 0) continue;
        bestVersion = v;
        best = { { QStringLiteral("version"), v }, { QStringLiteral("size"), g.fileSize },
                 { QStringLiteral("name"), g.title } };
    }
    return best;
}

int QmlSearchBridge::compareGameReleases(const QVariantMap &a, const QVariantMap &b) const
{
    // strcmp-style: positive means a ranks above b (matches GameReleasePick::compareCandidates).
    return GameReleasePick::compareCandidates(
        SearchBridgeUtil::gameCandFromRow(a, a.value(QStringLiteral("hasUri"), true).toBool()),
        SearchBridgeUtil::gameCandFromRow(b, b.value(QStringLiteral("hasUri"), true).toBool()));
}

