// SPDX-License-Identifier: MIT
// Copyright (c) 2024-2026 Mateus Cruz
// See LICENSE file for details

#include "app/waitingfetch.h"

#include <QEventLoop>
#include <QMutex>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QSet>
#include <QTimer>

namespace {
QMutex g_mutex;
QSet<QEventLoop *> g_waits;
bool g_stopped = false;
}

QByteArray WaitingFetch::get(QNetworkAccessManager &nam, const QString &url, int timeoutMs)
{
    QEventLoop loop;
    {
        QMutexLocker lock(&g_mutex);
        if (g_stopped) return {};
        g_waits.insert(&loop);
    }
    QNetworkRequest req{QUrl(url)};
    req.setTransferTimeout(timeoutMs);
    QNetworkReply *reply = nam.get(req);
    QObject::connect(reply, &QNetworkReply::finished, &loop, &QEventLoop::quit);
    QTimer::singleShot(timeoutMs + 1000, &loop, &QEventLoop::quit);
    // Queued, so a stop that comes before exec() is not lost.
    bool stopped = false;
    {
        QMutexLocker lock(&g_mutex);
        stopped = g_stopped;
    }
    if (!stopped && !reply->isFinished()) loop.exec();
    {
        QMutexLocker lock(&g_mutex);
        g_waits.remove(&loop);
    }
    const bool ok = reply->isFinished() && reply->error() == QNetworkReply::NoError;
    const QByteArray body = ok ? reply->readAll() : QByteArray();
    delete reply;   // no event loop runs on after this on the worker thread
    return body;
}

void WaitingFetch::stopAll()
{
    QMutexLocker lock(&g_mutex);
    g_stopped = true;
    for (QEventLoop *loop : std::as_const(g_waits))
        QMetaObject::invokeMethod(loop, &QEventLoop::quit, Qt::QueuedConnection);
}

void WaitingFetch::resume()
{
    QMutexLocker lock(&g_mutex);
    g_stopped = false;
}
