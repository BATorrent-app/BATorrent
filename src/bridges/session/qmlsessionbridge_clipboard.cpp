// SPDX-License-Identifier: MIT
// Copyright (c) 2024-2026 Mateus Cruz
// See LICENSE file for details
//
// QmlSessionBridge: clipboard / smart-paste helpers. Split out of
// qmlsessionbridge.cpp verbatim; no behaviour change.

#include "bridges/session/qmlsessionbridge.h"
#include "torrent/addkind.h"
#include "torrent/sessionmanager.h"
#include "services/platform/translator.h"
#include "services/downloads/httpdownloadmanager.h"   // bat::isHttpRowHash

#include <QClipboard>
#include <QGuiApplication>
#include <QThread>
#include <QUrl>
#include <QRegularExpression>
#include <QFileInfo>
#include <QDir>

// On Windows another process (a clipboard manager, the OS) can briefly hold the
// clipboard, and QClipboard::setText then fails silently; reported as "copy
// almost never works". Retry a few times and verify it actually stuck.
static void setClipboardRobust(const QString &text)
{
    if (text.isEmpty()) return;
    QClipboard *cb = QGuiApplication::clipboard();
    for (int i = 0; i < 6; ++i) {
        cb->setText(text);
        if (cb->text() == text) return;
        QThread::msleep(15);
    }
}

// The rows Copy works on: every selected one, or the focused one.
static QList<int> copyRows(const QList<int> &rows, int idx)
{
    if (!rows.isEmpty()) return rows;
    return idx >= 0 ? QList<int>{idx} : QList<int>{};
}

// A magnet for a torrent, the address for a direct download; with several
// selected, one per line.
void QmlSessionBridge::copyMagnetLink()
{
    QStringList out;
    const int n = m_session->torrentCount();
    for (int r : copyRows(m_selectedRows, m_selectedIndex)) {
        if (r < 0 || r >= n) continue;
        const QString uri = m_session->torrentMagnetUri(r);
        if (!uri.isEmpty()) out << uri;
    }
    setClipboardRobust(out.join(QLatin1Char('\n')));
}

QString QmlSessionBridge::selectedCopyKind() const
{
    bool links = false, magnets = false;
    const int n = m_session->torrentCount();
    for (int r : copyRows(m_selectedRows, m_selectedIndex)) {
        if (r < 0 || r >= n) continue;
        (bat::isHttpRowHash(m_session->torrentHashAt(r)) ? links : magnets) = true;
    }
    return links && magnets ? QStringLiteral("mixed")
         : links ? QStringLiteral("link")
         : magnets ? QStringLiteral("magnet") : QString();
}

bool QmlSessionBridge::selectedOnlyLinks() const
{
    return selectedCopyKind() == QLatin1String("link");
}

bool QmlSessionBridge::selectedOnlyFinishedLinks() const
{
    if (!selectedOnlyLinks()) return false;
    const int n = m_session->torrentCount();
    for (int r : copyRows(m_selectedRows, m_selectedIndex))
        if (r >= 0 && r < n && !m_session->torrentAt(r).completed) return false;
    return true;
}

void QmlSessionBridge::copyInfoHash()
{
    if (!hasSelection()) return;
    setClipboardRobust(m_session->torrentHashAt(m_selectedIndex));
}

QString QmlSessionBridge::normalizeClipboardMagnet(const QString &clip)
{
    // Thin over classifyAdd so the clipboard cannot drift from the drop
    // overlay and the command line, which is what it had done: thunder://
    // links and bare info-hashes worked here and nowhere else.
    const AddTarget t = classifyAdd(clip);
    return t.kind == AddKind::Magnet ? t.value : QString();
}

QString QmlSessionBridge::smartPaste()
{
    QString clip = QGuiApplication::clipboard()->text().trimmed();
    if (clip.isEmpty()) { emit toast(tr_("toast_paste_none"), QString()); return QString(); }
    QString magnet = normalizeClipboardMagnet(clip);
    if (!magnet.isEmpty()) {
        // no confirmation: the item shows in the activity chip and in Downloads
        addMagnetUri(magnet);
        return QString();
    }
    const AddTarget t = classifyAdd(clip);
    if (t.kind == AddKind::TorrentFile) {
        addTorrentFile(t.value);
        return QString();
    }
    // a download link or a .torrent on the web: the Add window shows it first
    if (t.kind == AddKind::WebFile || t.kind == AddKind::TorrentUrl) return t.value;
    emit toast(tr_("toast_paste_none"), QString());
    return QString();
}

QString QmlSessionBridge::clipboardMagnet() const
{
    return normalizeClipboardMagnet(QGuiApplication::clipboard()->text().trimmed());
}

QString QmlSessionBridge::clipboardMagnetIfNew()
{
    QString clip = QGuiApplication::clipboard()->text().trimmed();
    if (clip.isEmpty()) return QString();
    QString magnet = normalizeClipboardMagnet(clip);
    if (magnet.isEmpty() || magnet == m_lastClipboardMagnet) return QString();
    m_lastClipboardMagnet = magnet;
    // never offer a magnet that's already in the session (added moments ago
    // via drop/click while its link still sits on the clipboard)
    static const QRegularExpression btih(QStringLiteral("btih:([0-9A-Fa-f]{40})"));
    const auto m = btih.match(magnet);
    if (m.hasMatch() && m_session->torrentIndexByInfoHash(m.captured(1).toLower()) >= 0)
        return QString();
    return magnet;
}

void QmlSessionBridge::copySelectedName()
{
    if (!hasSelection()) return;
    setClipboardRobust(m_session->torrentAt(m_selectedIndex).name);
}

void QmlSessionBridge::copySelectedContentPath()
{
    if (!hasSelection()) return;
    const QString path = m_session->torrentRootPath(m_selectedIndex);
    if (path.isEmpty()) return;
    setClipboardRobust(QDir::toNativeSeparators(path));
    emit toast(tr_("ctx_path_copied"), QDir::toNativeSeparators(path));
}

void QmlSessionBridge::copyToClipboard(const QString &text)
{
    setClipboardRobust(text);
}

