// SPDX-License-Identifier: MIT
// Copyright (c) 2024-2026 Mateus Cruz
// See LICENSE file for details

// A film's page, addon by addon: what each one answered, in its order and in
// its own words. Nothing here reads those words. Every addon writes its rows
// its own way, and each one is set up (language, quality, order) on its page.

#include "bridges/search/qmlsearchbridge.h"
#include "bridges/search/qmlsearchbridge_util.h"
#include "services/discovery/addonmanager.h"

#include <QSet>

bool QmlSearchBridge::onFilmPage() const
{
    return m_titleSources && m_mode == QLatin1String("all") && m_workType == QLatin1String("movie");
}

void QmlSearchBridge::wireFilmAddons()
{
    auto &mgr = AddonManager::instance();
    connect(&mgr, &AddonManager::addonAsked, this, [this](const QString &id, const QString &url) {
        if (!onFilmPage() || id.isEmpty() || id != m_workImdbId) return;
        m_filmAddons.insert(url, FilmAddon());
        emit filmAddonsChanged();
    });
    connect(&mgr, &AddonManager::addonAnswered, this,
            [this](const QString &id, const QString &url, const QList<StreamResult> &streams,
                   const QStringList &others, bool ok) {
        const auto it = m_filmAddons.find(url);
        if (id != m_workImdbId || it == m_filmAddons.end()) return;   // another film, or a link since changed
        it->state = ok ? QStringLiteral("done") : QStringLiteral("failed");
        it->others = others;
        it->rows.clear();
        QSet<QString> seen;
        for (const StreamResult &s : streams) {
            const QString hash = SearchBridgeUtil::btihFromMagnet(s.magnet).toLower();
            if (hash.isEmpty() || seen.contains(hash)) continue;   // one torrent, listed once per file of it
            seen.insert(hash);
            // the picker above the list already says whose rows these are
            QString label = s.label.simplified();
            if (label.startsWith(s.addonName, Qt::CaseInsensitive)) label = label.mid(s.addonName.size()).trimmed();
            it->rows << QVariantMap{ { "hash", hash }, { "label", label }, { "text", s.title.trimmed() },
                                     { "sizeBytes", s.size } };
        }
        emit filmAddonsChanged();
    });
    // switched on, or set up again, while its film is on the screen
    connect(&mgr, &AddonManager::addonsChanged, this, [this, &mgr] {
        if (onFilmPage() && !m_workImdbId.isEmpty())
            for (const AddonManifest &a : mgr.addons())
                if (answersFilms(a) && !m_filmAddons.contains(a.url))
                    mgr.getStreamsFor(QStringLiteral("movie"), m_workImdbId, a.url);
        emit filmAddonsChanged();
    });
}

bool QmlSearchBridge::answersFilms(const AddonManifest &a)
{
    return a.enabled && a.resources.contains(QStringLiteral("stream")) && a.types.contains(QStringLiteral("movie"));
}

QVariantList QmlSearchBridge::filmAddons() const
{
    QVariantList out;
    if (!onFilmPage()) return out;
    for (const AddonManifest &a : AddonManager::instance().addons()) {
        if (!answersFilms(a)) continue;
        const auto it = m_filmAddons.constFind(a.url);
        if (it == m_filmAddons.cend() && !m_detailsPending) continue;   // a film with no id to ask by
        const FilmAddon f = it == m_filmAddons.cend() ? FilmAddon() : *it;
        out << QVariantMap{ { "url", a.url }, { "name", a.name }, { "state", f.state },
                            { "count", f.rows.size() }, { "others", f.others.size() },
                            { "says", f.rows.isEmpty() ? f.others.value(0) : QString() } };
    }
    return out;
}

QVariantList QmlSearchBridge::filmAddonRows(const QString &url) const { return m_filmAddons.value(url).rows; }

int QmlSearchBridge::indexOfHash(const QString &hash) const
{
    for (int i = 0; i < m_results.size(); ++i)
        if (m_results.at(i).toMap().value(QStringLiteral("coverHash")).toString().compare(hash, Qt::CaseInsensitive) == 0)
            return i;
    return -1;
}
