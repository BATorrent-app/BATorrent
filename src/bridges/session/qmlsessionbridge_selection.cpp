// SPDX-License-Identifier: MIT
// Copyright (c) 2024-2026 Mateus Cruz
// See LICENSE file for details
//
// QmlSessionBridge: selection getters slice. The read-only QML properties that
// project the currently-selected torrent (name/size/hash/speeds/eta/ratio/state
// + the resolved metadata: poster, description, title, info line). Split out of
// qmlsessionbridge.cpp verbatim; no behaviour change.

#include "bridges/session/qmlsessionbridge.h"
#include "torrent/sessionmanager.h"   // full IEngine + TorrentInfo
#include "services/metadata/metadataresolver.h"
#include "services/platform/utils.h"  // formatSize / formatSpeed

#include <QDateTime>
#include <QFileInfo>
#include <cmath>

QString QmlSessionBridge::selectedName() const
{
    if (!hasSelection()) return {};
    return m_session->torrentAt(m_selectedIndex).name;
}

QString QmlSessionBridge::selectedSize() const
{
    if (!hasSelection()) return {};
    return formatSize(m_session->torrentAt(m_selectedIndex).totalSize);
}

QString QmlSessionBridge::selectedHash() const
{
    if (!hasSelection()) return {};
    QString h = m_session->torrentHashAt(m_selectedIndex);
    if (h.size() > 14) return h.left(8) + QStringLiteral("…") + h.right(4);
    return h;
}

QString QmlSessionBridge::selectedInfoHash() const
{
    return hasSelection() ? m_session->torrentHashAt(m_selectedIndex) : QString();
}

QString QmlSessionBridge::selectedDownloaded() const
{
    if (!hasSelection()) return {};
    auto info = m_session->torrentAt(m_selectedIndex);
    // floor, never round: 99.95% must read 99.9; "100%" is a promise
    return QString("%1 (%2%)").arg(formatSize(info.totalDone))
                              .arg(std::floor(info.progress * 1000.0) / 10.0, 0, 'f', 1);
}

QString QmlSessionBridge::selectedDownSpeed() const
{
    if (!hasSelection()) return QStringLiteral("—");
    return formatSpeed(m_session->torrentAt(m_selectedIndex).downloadRate);
}

QString QmlSessionBridge::selectedUpSpeed() const
{
    if (!hasSelection()) return QStringLiteral("—");
    return formatSpeed(m_session->torrentAt(m_selectedIndex).uploadRate);
}

int QmlSessionBridge::selectedDownRate() const
{
    if (!hasSelection()) return 0;
    return m_session->torrentAt(m_selectedIndex).downloadRate;
}

int QmlSessionBridge::selectedUpRate() const
{
    if (!hasSelection()) return 0;
    return m_session->torrentAt(m_selectedIndex).uploadRate;
}

QString QmlSessionBridge::selectedEta() const
{
    if (!hasSelection()) return QStringLiteral("—");
    auto info = m_session->torrentAt(m_selectedIndex);
    if (info.downloadRate <= 0 || info.totalSize <= info.totalDone) return QStringLiteral("—");
    qint64 secs = (info.totalSize - info.totalDone) / info.downloadRate;
    if (secs < 60) return QString("%1s").arg(secs);
    if (secs < 3600) return QString("%1m %2s").arg(secs / 60).arg(secs % 60);
    return QString("%1h %2m").arg(secs / 3600).arg((secs % 3600) / 60);
}

int QmlSessionBridge::selectedSeeds() const
{
    return hasSelection() ? m_session->torrentAt(m_selectedIndex).numSeeds : 0;
}

int QmlSessionBridge::selectedPeers() const
{
    return hasSelection() ? m_session->torrentAt(m_selectedIndex).numPeers : 0;
}

QString QmlSessionBridge::selectedRatio() const
{
    if (!hasSelection()) return {};
    return QString::number(m_session->torrentAt(m_selectedIndex).ratio, 'f', 2);
}

double QmlSessionBridge::selectedProgress() const
{
    if (!hasSelection()) return 0.0;
    return m_session->torrentAt(m_selectedIndex).progress;
}

QString QmlSessionBridge::selectedUploaded() const
{
    if (!hasSelection()) return {};
    return formatSize(m_session->torrentAt(m_selectedIndex).totalUploaded);
}

QString QmlSessionBridge::selectedAvailability() const
{
    if (!hasSelection()) return {};
    return QString::number(m_session->torrentAt(m_selectedIndex).availability, 'f', 2);
}

QString QmlSessionBridge::selectedAdded() const
{
    if (!hasSelection()) return {};
    const qint64 t = m_session->torrentAt(m_selectedIndex).addedTime;
    if (t <= 0) return QStringLiteral("—");
    const QDateTime dt = QDateTime::fromSecsSinceEpoch(t);
    if (dt.date() == QDate::currentDate())
        return QStringLiteral("Today ") + dt.toString(QStringLiteral("HH:mm"));
    return dt.toString(QStringLiteral("dd MMM HH:mm"));
}

QString QmlSessionBridge::selectedPath() const
{
    if (!hasSelection()) return {};
    return m_session->torrentAt(m_selectedIndex).savePath;
}

bool QmlSessionBridge::selectedDataDone() const
{
    return hasSelection() && m_session->torrentAt(m_selectedIndex).finished;
}

bool QmlSessionBridge::selectedDirect() const
{
    return hasSelection() && m_session->torrentAt(m_selectedIndex).direct;
}

QString QmlSessionBridge::selectedState() const
{
    if (!hasSelection()) return {};
    return m_session->torrentAt(m_selectedIndex).stateString;
}

QString QmlSessionBridge::selectedStateKey() const
{
    if (!hasSelection()) return {};
    return torrentStateKey(m_session->torrentAt(m_selectedIndex));
}

bool QmlSessionBridge::selectedFilesMissing() const
{
    if (!hasSelection()) return false;
    return m_session->torrentAt(m_selectedIndex).filesMissing;
}

QString QmlSessionBridge::selectedPoster() const
{
    if (!hasSelection() || !m_resolver) return {};
    QString hash = m_session->torrentHashAt(m_selectedIndex);
    if (m_resolver->hasCached(hash)) {
        auto meta = m_resolver->cached(hash);
        if (meta.valid && !meta.posterPath.isEmpty()) {
            // mtime cache-bust so "fix cover" refreshes the detail-panel art too
            const qint64 mt = QFileInfo(meta.posterPath).lastModified().toMSecsSinceEpoch();
            return meta.posterPath + QStringLiteral("?v=") + QString::number(mt);
        }
    }
    return {};
}

QString QmlSessionBridge::selectedDescription() const
{
    if (!hasSelection() || !m_resolver) return {};
    QString hash = m_session->torrentHashAt(m_selectedIndex);
    if (m_resolver->hasCached(hash)) {
        auto meta = m_resolver->cached(hash);
        if (meta.valid) return meta.description;
    }
    return {};
}

QString QmlSessionBridge::selectedMetaTitle() const
{
    if (!hasSelection() || !m_resolver) return {};
    QString hash = m_session->torrentHashAt(m_selectedIndex);
    if (m_resolver->hasCached(hash)) {
        auto meta = m_resolver->cached(hash);
        if (meta.valid) return meta.title;
    }
    return {};
}

QString QmlSessionBridge::selectedMetaInfo() const
{
    if (!hasSelection() || !m_resolver) return {};
    QString hash = m_session->torrentHashAt(m_selectedIndex);
    if (!m_resolver->hasCached(hash)) return {};
    auto meta = m_resolver->cached(hash);
    if (!meta.valid) return {};
    QStringList parts;
    if (meta.year > 0) parts << QString::number(meta.year);
    if (!meta.genres.isEmpty()) parts << meta.genres.mid(0, 3).join(QStringLiteral(", "));
    if (meta.rating > 0) parts << QStringLiteral("%1/10").arg(meta.rating, 0, 'f', 1);
    return parts.join(QStringLiteral(" · "));
}

void QmlSessionBridge::setSelectedRows(const QList<int> &rows)
{
    m_selectedRows = rows;
    m_selectedIndex = rows.isEmpty() ? -1 : rows.last();
    emit selectionChanged(); emit selectionListsChanged();
}

bool QmlSessionBridge::selectByInfoHash(const QString &infoHash)
{
    const int row = m_session->torrentIndexByInfoHash(infoHash);
    if (row < 0) return false;
    setSelectedRows({row});
    return true;
}

QList<int> QmlSessionBridge::selectedRows() const { return m_selectedRows; }

void QmlSessionBridge::onTorrentRemoved(int index)
{
    QList<int> updated;
    for (int r : m_selectedRows) {
        if (r == index) continue;          // the selected torrent itself is gone
        updated << (r > index ? r - 1 : r); // rows after it shifted down by one
    }
    bool changed = updated != m_selectedRows;
    m_selectedRows = updated;
    if (m_selectedIndex == index)      { m_selectedIndex = -1; changed = true; }
    else if (m_selectedIndex > index)  { --m_selectedIndex;    changed = true; }
    if (changed) { emit selectionChanged(); emit selectionListsChanged(); }
    emit gamesChanged();   // an installed game stays in the HUB, a downloading one goes
}

bool QmlSessionBridge::hasSelection() const
{
    return m_selectedIndex >= 0 && m_selectedIndex < m_session->torrentCount();
}


