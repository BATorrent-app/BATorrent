// SPDX-License-Identifier: MIT
// Copyright (c) 2024-2026 Mateus Cruz
// See LICENSE file for details

#ifndef WAITINGFETCH_H
#define WAITINGFETCH_H

#include <QByteArray>
#include <QString>

class QNetworkAccessManager;

// A GET waited for on a worker thread. The app waits for its thread pool when
// it quits, so a fetch still waiting then kept the process open for good.
namespace WaitingFetch {
QByteArray get(QNetworkAccessManager &nam, const QString &url, int timeoutMs = 15000);   // empty on failure
void stopAll();     // ends every wait, and any get() from here on, at once
void resume();      // for the tests
}

#endif
