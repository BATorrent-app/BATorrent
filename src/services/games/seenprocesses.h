// SPDX-License-Identifier: MIT
// Copyright (c) 2024-2026 Mateus Cruz
// See LICENSE file for details

#pragma once

#include <QHash>
#include <QString>
#include <QStringList>

// Which processes the look for games started outside the app has already
// checked. Opening every process on the machine to read its path took 30 to
// 50 ms every few seconds, enough to skip a frame of the film being watched.
class SeenProcesses
{
public:
    // A look for games in `folders`. Another set of folders starts over: what
    // was ruled out for the old one may belong to the new.
    void begin(const QStringList &folders)
    {
        if (folders != m_folders) { m_folders = folders; m_seen.clear(); }
        m_now.clear();
    }
    bool isNew(quint32 pid, const QString &name)
    {
        m_now.insert(pid, name);
        const auto it = m_seen.constFind(pid);   // a pid is reused: the name tells
        return it == m_seen.constEnd() || it.value() != name;
    }
    void end() { m_seen.swap(m_now); }

private:
    QStringList m_folders;
    QHash<quint32, QString> m_seen, m_now;
};
