// SPDX-License-Identifier: MIT
// Copyright (c) 2024-2026 Mateus Cruz
// See LICENSE file for details

#include "services/discovery/deadreleases.h"

#include <QDateTime>
#include <QSettings>
#include <QVariantMap>
#include <algorithm>
#include <optional>

namespace {

const char kKey[] = "deadReleases";
constexpr qint64 kKeepSecs = 30LL * 24 * 3600;
constexpr int kMaxKept = 500;

QString norm(const QString &h) { return h.trimmed().toLower(); }

// hash -> unix seconds it was marked. Read from the settings once: every row
// of a search asks, and a search has hundreds.
std::optional<QVariantMap> &cache()
{
    static std::optional<QVariantMap> c;
    return c;
}

QVariantMap &all()
{
    auto &c = cache();
    if (!c) {
        QVariantMap m = QSettings().value(QLatin1String(kKey)).toMap();
        const qint64 now = QDateTime::currentSecsSinceEpoch();
        for (auto it = m.begin(); it != m.end();) {
            if (now - it.value().toLongLong() > kKeepSecs) it = m.erase(it);
            else ++it;
        }
        c = m;
    }
    return *c;
}

void save()
{
    if (all().isEmpty()) QSettings().remove(QLatin1String(kKey));
    else QSettings().setValue(QLatin1String(kKey), all());
}

}

namespace DeadReleases {

void mark(const QString &infoHash)
{
    const QString h = norm(infoHash);
    if (h.isEmpty()) return;
    QVariantMap &m = all();
    m.insert(h, QDateTime::currentSecsSinceEpoch());
    while (m.size() > kMaxKept) {   // the oldest goes first
        auto oldest = std::min_element(m.begin(), m.end(), [](const QVariant &a, const QVariant &b) {
            return a.toLongLong() < b.toLongLong();
        });
        m.erase(oldest);
    }
    save();
}

bool contains(const QString &infoHash)
{
    const QString h = norm(infoHash);
    return !h.isEmpty() && all().contains(h);
}

void forget(const QString &infoHash)
{
    if (all().remove(norm(infoHash)) > 0) save();
}

void clear()
{
    QSettings().remove(QLatin1String(kKey));
    cache().reset();
}

}
