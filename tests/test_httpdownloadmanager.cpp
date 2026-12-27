// SPDX-License-Identifier: MIT
// Copyright (c) 2024-2026 Mateus Cruz
// See LICENSE file for details
//
// HttpDownloadManager: add/finish/remove and the persistence round-trip that
// lets a download survive a restart. Uses the shared local Range server.

#include <catch2/catch_test_macros.hpp>

#include "services/downloads/httpdownloadmanager.h"
#include "services/downloads/httpdownload.h"
#include "services/downloads/httpmergeengine.h"
#include "torrent/sessionmanager.h"
#include "httptestserver.h"

#include <QSignalSpy>
#include <QTemporaryDir>
#include <QStandardPaths>
#include <QFile>
#include <QNetworkReply>

using httptest::makePayload;
using httptest::RangeServer;

namespace {

// The sidecar lives in the (test-mode) AppData store and is loaded on every
// manager construction: wipe it so each case starts from an empty list.
void freshStore()
{
    httptest::ensureApp();
    const QString p = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation)
                      + QStringLiteral("/downloads/http.json");
    // More than once: run from a packaged app (the Claude desktop one), AppData
    // is two layers, and removing the top file uncovers the one below it.
    for (int i = 0; i < 3 && QFile::exists(p); ++i) QFile::remove(p);
    REQUIRE_FALSE(QFile::exists(p));
    QFile::remove(p + QStringLiteral(".corrupt"));
}

bool waitFinished(HttpDownloadManager &mgr, int timeoutMs = 15000)
{
    httptest::ensureApp();
    QSignalSpy spy(&mgr, &HttpDownloadManager::downloadFinished);
    if (spy.isEmpty() && !spy.wait(timeoutMs)) return false;
    return spy.at(0).at(2).toBool();   // (id, name, ok)
}

} // namespace

// A SessionManager asks the internet for its GeoIP database. A name lookup
// still running when the process exits never lets it go on Windows: the case
// printed "All tests passed" and sat there until ctest gave up on it. Outside
// requests have to be refused here, before any lookup.
TEST_CASE("test setup: a request to the internet is refused with no lookup", "[httpmanager]")
{
    httptest::ensureApp();
    QNetworkAccessManager nam;
    QNetworkReply *reply = nam.get(QNetworkRequest(QUrl(QStringLiteral("http://batorrent.invalid/"))));
    QSignalSpy done(reply, &QNetworkReply::finished);
    REQUIRE((reply->isFinished() || done.wait(10000)));
    CHECK(reply->error() == QNetworkReply::ProxyConnectionRefusedError);   // HostNotFoundError: it was looked up
    reply->deleteLater();
}

TEST_CASE("HttpDownloadManager: add downloads a file and tracks it", "[httpmanager]")
{
    freshStore();
    const QByteArray payload = makePayload(60000);
    RangeServer server(payload);
    REQUIRE(server.listen(QHostAddress::LocalHost));

    QTemporaryDir dir;
    HttpDownloadManager mgr;
    const QString id = mgr.add(server.url(), dir.path());

    REQUIRE(!id.isEmpty());
    CHECK(mgr.count() == 1);
    CHECK(mgr.byId(id) != nullptr);
    CHECK(mgr.at(0) == mgr.byId(id));

    REQUIRE(waitFinished(mgr));
    CHECK(mgr.byId(id)->state() == HttpDownload::State::Completed);

    QFile f(mgr.byId(id)->finalPath());
    REQUIRE(f.open(QIODevice::ReadOnly));
    CHECK(f.readAll() == payload);
}

TEST_CASE("HttpDownloadManager: remove with files deletes and drops the row", "[httpmanager]")
{
    freshStore();
    const QByteArray payload = makePayload(20000);
    RangeServer server(payload);
    REQUIRE(server.listen(QHostAddress::LocalHost));

    QTemporaryDir dir;
    HttpDownloadManager mgr;
    const QString id = mgr.add(server.url(), dir.path());
    REQUIRE(waitFinished(mgr));
    const QString path = mgr.byId(id)->finalPath();
    REQUIRE(QFile::exists(path));

    mgr.remove(id, /*deleteFiles=*/true);
    CHECK(mgr.count() == 0);
    CHECK(mgr.byId(id) == nullptr);
    CHECK_FALSE(QFile::exists(path));
}

TEST_CASE("HttpDownloadManager: a completed download survives a restart", "[httpmanager]")
{
    freshStore();

    const QByteArray payload = makePayload(30000);
    RangeServer server(payload);
    REQUIRE(server.listen(QHostAddress::LocalHost));

    QTemporaryDir dir;
    QString id, fileName;
    {
        HttpDownloadManager mgr;
        id = mgr.add(server.url(), dir.path());
        REQUIRE(waitFinished(mgr));
        fileName = mgr.byId(id)->fileName();
    }   // dtor flushes the sidecar

    HttpDownloadManager restored;   // reads the sidecar on construction
    REQUIRE(restored.count() == 1);
    HttpDownload *d = restored.byId(id);
    REQUIRE(d != nullptr);
    CHECK(d->state() == HttpDownload::State::Completed);
    CHECK(d->fileName() == fileName);
}

// A finished direct download whose file was deleted outside the app said
// Completed for ever; a torrent in that state reads as missing, and so does it.
// A direct download the server refused read "Paused · 0/0 B", with no hint it
// had failed: a tester's image links all sat there looking paused.
TEST_CASE("HttpMergeEngine: a failed download reads as an error, with why", "[httpmanager]")
{
    freshStore();
    QTemporaryDir dir;
    HttpDownloadManager mgr;
    mgr.add(QUrl(QStringLiteral("http://127.0.0.1:1/picture.jpg")), dir.path());   // nothing listens there
    REQUIRE_FALSE(waitFinished(mgr));

    SessionManager inner;
    HttpMergeEngine merged(&inner, &mgr);
    const TorrentInfo info = merged.torrentAt(merged.torrentCount() - 1);
    CHECK(info.hasError);
    CHECK(torrentStateKey(info) == QLatin1String("error"));
    CHECK_FALSE(info.stateDetail.isEmpty());
}

TEST_CASE("HttpMergeEngine: a finished download whose file is gone reads as missing", "[httpmanager]")
{
    freshStore();

    const QByteArray payload = makePayload(20000);
    RangeServer server(payload);
    REQUIRE(server.listen(QHostAddress::LocalHost));

    QTemporaryDir dir;
    HttpDownloadManager mgr;
    const QString id = mgr.add(server.url(), dir.path());
    REQUIRE(waitFinished(mgr));
    const QString path = mgr.byId(id)->finalPath();
    REQUIRE(QFile::exists(path));

    SessionManager inner;
    {
        HttpMergeEngine merged(&inner, &mgr);
        const TorrentInfo info = merged.torrentAt(merged.torrentCount() - 1);
        CHECK(info.completed);
        CHECK_FALSE(info.filesMissing);
    }

    REQUIRE(QFile::remove(path));
    // a new engine: the presence check is cached for a few seconds per item
    HttpMergeEngine merged(&inner, &mgr);
    CHECK(merged.torrentAt(merged.torrentCount() - 1).filesMissing);
}
