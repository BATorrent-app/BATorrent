// SPDX-License-Identifier: MIT
// Copyright (c) 2024-2026 Mateus Cruz
// See LICENSE file for details

#include <catch2/catch_test_macros.hpp>

#include "app/waitingfetch.h"

#include <QCoreApplication>
#include <QElapsedTimer>
#include <QNetworkAccessManager>
#include <QTcpServer>
#include <QTcpSocket>
#include <QThreadPool>
#include <atomic>

// The app would not close with a game's art on its way: its process stayed
// open for minutes, waiting for the thread that waited for the site.
TEST_CASE("Quitting does not wait for a site that never answers", "[waitingfetch]")
{
    static int argc = 1;
    static char arg0[] = "test_waitingfetch";
    static char *argv[] = { arg0, nullptr };
    QCoreApplication app(argc, argv);
    QTcpServer silent;                 // takes the call and says nothing
    REQUIRE(silent.listen(QHostAddress::LocalHost));
    const QString url = QStringLiteral("http://127.0.0.1:%1/art.jpg").arg(silent.serverPort());

    QThreadPool pool;
    std::atomic<int> ended{ 0 };
    const auto job = [&] {
        QNetworkAccessManager nam;
        CHECK(WaitingFetch::get(nam, url, 60000).isEmpty());
        ++ended;
    };
    pool.start(job);
    pool.start(job);
    QElapsedTimer t;
    t.start();
    while (!silent.hasPendingConnections() && t.elapsed() < 5000) app.processEvents(QEventLoop::AllEvents, 10);
    REQUIRE(silent.hasPendingConnections());
    CHECK(ended == 0);

    t.restart();
    WaitingFetch::stopAll();
    pool.start(job);                   // one that only starts now
    CHECK(pool.waitForDone(5000));
    CHECK(t.elapsed() < 3000);
    CHECK(ended == 3);

    WaitingFetch::resume();
    QNetworkAccessManager nam;
    t.restart();
    CHECK(WaitingFetch::get(nam, url, 200).isEmpty());   // and it gives up by itself
    CHECK(t.elapsed() < 3000);
}
