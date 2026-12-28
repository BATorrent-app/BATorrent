// SPDX-License-Identifier: MIT
// Copyright (c) 2024-2026 Mateus Cruz
// See LICENSE file for details

#include "app/steamartprovider.h"

#include "app/waitingfetch.h"
#include "services/games/steamstore.h"

#include <QHash>
#include <QImage>
#include <QMutex>
#include <QNetworkAccessManager>
#include <QQuickTextureFactory>
#include <QRunnable>
#include <QThreadPool>

namespace {

// Store answers by appid, kept for the session: hero and logo share one, and a
// library of tiles asks for the same games again as it scrolls.
QMutex g_storeMutex;
QHash<int, QByteArray> g_store;   // empty value: asked, and the API did not answer

class SteamArtResponse : public QQuickImageResponse, public QRunnable
{
public:
    SteamArtResponse(const QString &id, const QSize &requestedSize)
        : m_id(id), m_size(requestedSize) { setAutoDelete(false); }

    QQuickTextureFactory *textureFactory() const override
    {
        return QQuickTextureFactory::textureFactoryForImage(m_image);
    }
    QString errorString() const override { return m_error; }

    void run() override
    {
        resolve();
        emit finished();
    }

private:
    void resolve()
    {
        const QString kind = m_id.section(QLatin1Char('/'), 0, 0);
        const int appId = m_id.section(QLatin1Char('/'), 1, 1).toInt();
        if (appId <= 0 || (kind != QLatin1String("hero") && kind != QLatin1String("logo"))) {
            m_error = QStringLiteral("bad steamart id: ") + m_id;
            return;
        }
        QNetworkAccessManager nam;

        QByteArray store;
        bool known = false;
        {
            QMutexLocker lock(&g_storeMutex);
            if (g_store.contains(appId)) { store = g_store.value(appId); known = true; }
        }
        if (!known) {
            store = WaitingFetch::get(nam, SteamStore::storeItemsUrl(appId));
            QMutexLocker lock(&g_storeMutex);
            g_store.insert(appId, store);
        }

        // The store's path first. It no longer lists library_logo for many
        // games (Hollow Knight among them) whose logo.png is still on the old
        // path, so a missing store path, or no store answer, falls back to it.
        QString url = store.isEmpty() ? QString() : SteamStore::assetUrl(store, kind);
        QByteArray data = url.isEmpty() ? QByteArray() : WaitingFetch::get(nam, url);
        if (data.isEmpty()) {
            url = SteamStore::legacyArtUrl(appId, kind);
            data = WaitingFetch::get(nam, url);
        }
        if (data.isEmpty()) {
            m_error = QStringLiteral("no %1 art for app %2").arg(kind).arg(appId);
            return;
        }
        if (!m_image.loadFromData(data)) {
            m_error = QStringLiteral("could not load ") + url;
            return;
        }
        const QSize kept = SteamStore::artSize(m_image.size(), m_size);
        if (kept != m_image.size())
            m_image = m_image.scaled(kept, Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
    }

    QString m_id;
    QSize m_size;
    QImage m_image;
    QString m_error;
};

} // namespace

QQuickImageResponse *SteamArtProvider::requestImageResponse(const QString &id, const QSize &requestedSize)
{
    auto *response = new SteamArtResponse(id, requestedSize);
    QThreadPool::globalInstance()->start(response);
    return response;
}
