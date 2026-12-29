// SPDX-License-Identifier: MIT
// Copyright (c) 2024-2026 Mateus Cruz
// See LICENSE file for details

#pragma once

#include "services/metadata/nameparser.h"

#include <QHash>
#include <QSet>
#include <QSettings>
#include <QStringList>
#include <QVariant>

// The saved positions (resume_<hash>_<file>, and _dur/_at/_watched beside it),
// for code that goes through every episode there is. On Windows a value that is
// not there is looked for in four places of the registry: a few hundred
// episodes held the window for 200 ms. Which ones exist is asked once.
class ResumeRecords
{
public:
    ResumeRecords()
    {
        for (const QString &k : m_settings.childKeys())
            if (k.startsWith(QLatin1String("resume_"))) m_keys.insert(k);
    }
    QVariant value(const QString &key, const QVariant &otherwise) const
    {
        return m_keys.contains(key) ? m_settings.value(key, otherwise) : otherwise;
    }
    // Torrents with a video left in the middle.
    QSet<QString> started() const
    {
        QSet<QString> out;
        for (const QString &key : m_keys) {
            const QStringList part = key.split(QLatin1Char('_'));
            if (part.size() == 3 && m_settings.value(key).toLongLong() > 0) out.insert(part.at(1));
        }
        return out;
    }

private:
    QSettings m_settings;
    QSet<QString> m_keys;
};

// A file's name always reads the same, and the library lists read all of them
// again every few seconds. Window thread only.
inline ParsedName parsedFileName(const QString &name)
{
    static QHash<QString, ParsedName> known;
    const auto it = known.constFind(name);
    if (it != known.constEnd()) return it.value();
    if (known.size() >= 20000) known.clear();
    return *known.insert(name, NameParser::parse(name));
}
