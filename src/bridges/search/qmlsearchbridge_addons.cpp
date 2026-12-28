// SPDX-License-Identifier: MIT
// Copyright (c) 2024-2026 Mateus Cruz
// See LICENSE file for details

// A film's page or an episode's, addon by addon: what each one answered, in its own words.
// The rows in the app's language and preferred quality come first, so nobody
// has to set an addon up for that; the rest of the order is the addon's.

#include "bridges/search/qmlsearchbridge.h"
#include "bridges/search/qmlsearchbridge_util.h"
#include "services/discovery/addonmanager.h"
#include "services/metadata/releasepick.h"

#include <QSet>
#include <QSettings>

QString QmlSearchBridge::addonPageId() const
{
    if (!m_titleSources || m_mode != QLatin1String("all")) return {};
    if (m_workType == QLatin1String("movie")) return m_workImdbId;
    if (m_workType == QLatin1String("series")) return m_episodeIds.value(m_episodePage);
    return {};
}

bool QmlSearchBridge::addonPagePending() const
{
    if (!m_titleSources || m_mode != QLatin1String("all")) return false;
    if (m_workType == QLatin1String("movie")) return m_detailsPending;
    if (m_workType != QLatin1String("series") || m_episodePage.isEmpty() || m_episodeIds.contains(m_episodePage)) return false;
    return m_detailsPending || !m_workImdbId.isEmpty();   // its IMDb numbering is on the way
}

void QmlSearchBridge::wireFilmAddons()
{
    auto &mgr = AddonManager::instance();
    connect(&mgr, &AddonManager::addonAsked, this, [this](const QString &id, const QString &url) {
        if (id.isEmpty() || (id != addonPageId() && !m_episodeIds.values().contains(id))) return;
        m_addonAnswers[id].insert(url, FilmAddon());
        emit filmAddonsChanged();
    });
    connect(&mgr, &AddonManager::addonAnswered, this,
            [this](const QString &id, const QString &url, const QList<StreamResult> &streams,
                   const QStringList &others, bool ok) {
        const auto page = m_addonAnswers.find(id);
        if (page == m_addonAnswers.end()) return;   // another title
        const auto it = page->find(url);
        if (it == page->end()) return;
        const int imdbSeason = id.section(QLatin1Char(':'), 1, 1).toInt();   // 0 for a film
        const int season = m_episodeIds.key(id).section(QLatin1Char(':'), 0, 0).toInt();
        it->state = ok ? QStringLiteral("done") : QStringLiteral("failed");
        it->others = others;
        it->rows.clear();
        QSet<QString> seen;
        for (const StreamResult &s : streams) {
            const QString hash = SearchBridgeUtil::btihFromMagnet(s.magnet).toLower();
            if (hash.isEmpty() || seen.contains(hash)) continue;   // one torrent, listed once per file of it
            if (id.contains(QLatin1Char(':')) && otherEpisode(s, season, imdbSeason)) continue;
            seen.insert(hash);
            // the picker above the list already says whose rows these are
            QString label = s.label.simplified();
            if (label.startsWith(s.addonName, Qt::CaseInsensitive)) label = label.mid(s.addonName.size()).trimmed();
            QVariantMap row{ { "hash", hash }, { "label", label }, { "text", s.title.trimmed() },
                             { "sizeBytes", s.size }, { "seeders", s.seeders },
                             { "coverHash", hash }, { "fromAddon", true } };
            AudioMode::Hints hints = hintsFor(row);
            hints.more = s.title;
            fillMediaAttrs(row, label + QLatin1Char(' ') + s.title.trimmed().section(QLatin1Char('\n'), 0, 0), hints);
            it->rows << row;
        }
        emit filmAddonsChanged();
    });
    // switched on, or set up again, while its film is on the screen
    connect(&mgr, &AddonManager::addonsChanged, this, [this, &mgr] {
        const QString id = addonPageId();
        const QList<AddonManifest> all = mgr.addons();
        for (const AddonManifest &a : all)
            if (!id.isEmpty() && answersPage(a) && !m_addonAnswers.value(id).contains(a.url))
                mgr.getStreamsFor(m_workType, id, a.url);
        emit filmAddonsChanged();
    });
}

bool QmlSearchBridge::answersPage(const AddonManifest &a) const
{
    return a.enabled && a.resources.contains(QStringLiteral("stream")) && a.types.contains(m_workType);
}

QVariantList QmlSearchBridge::filmAddons() const
{
    QVariantList out;
    const QString id = addonPageId();
    const bool pending = id.isEmpty() && addonPagePending();
    if (id.isEmpty() && !pending) return out;
    const QHash<QString, FilmAddon> answers = m_addonAnswers.value(id);
    for (const AddonManifest &a : AddonManager::instance().addons()) {
        if (!answersPage(a)) continue;
        if (!pending && !answers.contains(a.url)) continue;
        const FilmAddon f = answers.value(a.url);
        out << QVariantMap{ { "url", a.url }, { "name", a.name }, { "state", f.state },
                            { "count", f.rows.size() }, { "others", f.others.size() },
                            { "says", f.rows.isEmpty() ? f.others.value(0) : QString() } };
    }
    return out;
}

QVariantList QmlSearchBridge::filmAddonRows(const QString &url) const
{
    const QVariantList rows = m_addonAnswers.value(addonPageId()).value(url).rows;
    QList<ReleasePick::Candidate> cands;
    cands.reserve(rows.size());
    for (const QVariant &v : rows) {
        const QVariantMap m = v.toMap();
        // filmed in a cinema: whatever it says of its quality, it is not that
        const bool cam = m.value(QStringLiteral("source")).toString() == QLatin1String("CAM");
        ReleasePick::Candidate c;
        c.quality = cam ? QString() : m.value(QStringLiteral("quality")).toString();
        c.audioRank = SearchBridgeUtil::audioRank(m);
        c.seeders = m.value(QStringLiteral("seeders")).toInt();
        cands << c;
    }
    const QSettings s(QStringLiteral("BATorrent"), QStringLiteral("BATorrent"));
    QVariantList out;
    out.reserve(rows.size());
    for (int i : ReleasePick::arrange(cands, SearchBridgeUtil::preferredQuality(),
                                      s.value(QStringLiteral("preferNativeLang"), true).toBool()))
        out << rows.at(i);
    return out;
}

int QmlSearchBridge::indexOfHash(const QString &hash, int season, int episode) const
{
    int any = -1;
    for (int i = 0; i < m_results.size(); ++i) {
        const QVariantMap m = m_results.at(i).toMap();
        if (m.value(QStringLiteral("coverHash")).toString().compare(hash, Qt::CaseInsensitive) != 0) continue;
        if (season < 0 || (m.value(QStringLiteral("season")).toInt() == season
                           && m.value(QStringLiteral("episode")).toInt() == episode)) return i;
        if (any < 0) any = i;
    }
    return any;
}
