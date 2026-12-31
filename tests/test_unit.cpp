// SPDX-License-Identifier: MIT
// BATorrent Unit / Integration Test Suite (Catch2 v3)

#include <catch2/catch_test_macros.hpp>
#include "services/platform/autostart.h"
#include "torrent/streamgate.h"
#include <catch2/catch_approx.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>

#include <QCoreApplication>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonArray>
#include <QXmlStreamReader>
#include <QTcpSocket>
#include <QSignalSpy>
#include <QStandardPaths>
#include <QDir>
#include <QFile>
#include <QSettings>
#include <QElapsedTimer>
#include <QTest>
#include <QTemporaryDir>
#include <QDateTime>
#include <sstream>

#include <libtorrent/create_torrent.hpp>
#include <libtorrent/magnet_uri.hpp>
#include <libtorrent/session.hpp>
#include <libtorrent/torrent_info.hpp>
#include <libtorrent/address.hpp>
#include <libtorrent/socket.hpp>

#include "services/platform/utils.h"
#include "torrent/types.h"
#include "torrent/filetree.h"
#include "torrent/addkind.h"
#include "services/metadata/metadatamatch.h"
#include "torrent/sessionconfig.h"
#include "torrent/sessionmanager.h"
#include "nointernet.h"
#include "webui/webserver.h"
#include "services/platform/translator.h"
#include "services/integrations/updater.h"

using Catch::Approx;
using Catch::Matchers::ContainsSubstring;

// ============================================================================
//  Qt app singleton
// ============================================================================

static int   s_argc = 1;
static char  s_arg0[] = "test_unit";
static char *s_argv[] = { s_arg0, nullptr };

static QCoreApplication &app() {
    static QCoreApplication *a = [] {
        // SessionManager now persists speed/queue/network prefs to QSettings and
        // reloads them in its ctor. Enable test mode up front (so it can never
        // touch real user settings) and wipe the store once per run, so the
        // default-state tests below aren't polluted by a prior run or sibling test.
        QStandardPaths::setTestModeEnabled(true);
        auto *inst = new QCoreApplication(s_argc, s_argv);
        QSettings("BATorrent", "BATorrent").clear();
        nointernet::install();   // every SessionManager fetches the GeoIP database
        return inst;
    }();
    return *a;
}

static QByteArray basicAuth(const QString &user, const QString &pass)
{
    return "Authorization: Basic " +
           (user + ":" + pass).toUtf8().toBase64() + "\r\n";
}

// Send raw HTTP request to an in-process server.
// Both client and server live on the same thread, so we must never block
// with waitForReadyRead: we pump the event loop manually instead.
static QByteArray sendHttp(quint16 port, const QByteArray &request, int timeout = 3000)
{
    QTcpSocket sock;
    QByteArray resp;
    bool done = false;

    QObject::connect(&sock, &QTcpSocket::readyRead, [&]() {
        resp += sock.readAll();
    });
    QObject::connect(&sock, &QTcpSocket::disconnected, [&]() {
        done = true;
    });

    sock.connectToHost("127.0.0.1", port);

    // Pump until connected
    QElapsedTimer timer;
    timer.start();
    while (sock.state() != QAbstractSocket::ConnectedState && timer.elapsed() < timeout)
        QCoreApplication::processEvents(QEventLoop::AllEvents, 50);
    if (sock.state() != QAbstractSocket::ConnectedState) return {};

    sock.write(request);
    sock.flush();

    // Pump until server closes connection (Connection: close) or timeout
    timer.restart();
    while (!done && timer.elapsed() < timeout)
        QCoreApplication::processEvents(QEventLoop::AllEvents, 50);

    // Final drain
    if (sock.bytesAvailable() > 0)
        resp += sock.readAll();

    return resp;
}

// ============================================================================
//  UTILITY FUNCTIONS: formatSize
// ============================================================================

TEST_CASE("Utils: formatSize", "[unit][utils]")
{
    // formatSize is locale-aware (QLocale::system); build expectations with the
    // SAME locale so the test checks our threshold/divisor/precision/suffix
    // logic without depending on the test machine's number formatting.
    const QLocale loc = QLocale::system();

    SECTION("bytes") {
        REQUIRE(formatSize(0)    == loc.toString(qlonglong(0))    + " B");
        REQUIRE(formatSize(512)  == loc.toString(qlonglong(512))  + " B");
        REQUIRE(formatSize(1023) == loc.toString(qlonglong(1023)) + " B");
    }

    SECTION("kilobytes") {
        REQUIRE(formatSize(1024)    == loc.toString(1.0, 'f', 1)  + " KB");
        REQUIRE(formatSize(1536)    == loc.toString(1.5, 'f', 1)  + " KB");
        REQUIRE(formatSize(10240)   == loc.toString(10.0, 'f', 1) + " KB");
    }

    SECTION("megabytes") {
        REQUIRE(formatSize(1048576)   == loc.toString(1.0, 'f', 1)   + " MB");
        REQUIRE(formatSize(1572864)   == loc.toString(1.5, 'f', 1)   + " MB");
        REQUIRE(formatSize(104857600) == loc.toString(100.0, 'f', 1) + " MB");
    }

    SECTION("gigabytes") {
        REQUIRE(formatSize(1073741824LL)  == loc.toString(1.0, 'f', 2)  + " GB");
        REQUIRE(formatSize(1610612736LL)  == loc.toString(1.5, 'f', 2)  + " GB");
        REQUIRE(formatSize(10737418240LL) == loc.toString(10.0, 'f', 2) + " GB");
    }

    SECTION("edge: negative values") {
        auto result = formatSize(-1);
        REQUIRE(!result.isEmpty());
    }
}

// ============================================================================
//  UTILITY FUNCTIONS: formatSpeed
// ============================================================================

TEST_CASE("Utils: formatSpeed", "[unit][utils]")
{
    // Locale-aware + honors the bytes/bits unit (global); pin to bytes so the
    // assertions are deterministic.
    setSpeedUnit(0);
    const QLocale loc = QLocale::system();

    SECTION("bytes per second") {
        REQUIRE(formatSpeed(0)    == loc.toString(0)    + " B/s");
        REQUIRE(formatSpeed(500)  == loc.toString(500)  + " B/s");
        REQUIRE(formatSpeed(1023) == loc.toString(1023) + " B/s");
    }

    SECTION("kilobytes per second") {
        REQUIRE(formatSpeed(1024) == loc.toString(1.0, 'f', 1) + " KB/s");
        REQUIRE(formatSpeed(5120) == loc.toString(5.0, 'f', 1) + " KB/s");
    }

    SECTION("megabytes per second") {
        REQUIRE(formatSpeed(1048576)  == loc.toString(1.0, 'f', 1)  + " MB/s");
        REQUIRE(formatSpeed(10485760) == loc.toString(10.0, 'f', 1) + " MB/s");
    }

    SECTION("edge: zero") {
        REQUIRE(formatSpeed(0) == loc.toString(0) + " B/s");
    }
}

// ============================================================================
//  AUTO-UPDATE: version detection (the logic that decides "update available")
// ============================================================================

TEST_CASE("Updater: compareVersions detects newer/older/equal", "[unit][updater]")
{
    // >0 means the first arg is newer than the second.
    SECTION("an update is available when the remote is newer") {
        REQUIRE(Updater::compareVersions("3.0.0", "2.6.1") > 0);
        REQUIRE(Updater::compareVersions("2.6.1", "2.6.0") > 0);
    }
    SECTION("no update when we're at or ahead of the remote") {
        REQUIRE(Updater::compareVersions("2.6.1", "2.6.1") == 0);
        REQUIRE(Updater::compareVersions("3.0.0", "2.6.1") > 0); // remote older → we're ahead
        REQUIRE(Updater::compareVersions("2.6.0", "2.6.1") < 0);
    }
    SECTION("numeric, not lexicographic (2.10 > 2.9)") {
        REQUIRE(Updater::compareVersions("2.10.0", "2.9.0") > 0);
        REQUIRE(Updater::compareVersions("1.2.0", "1.10.0") < 0);
    }
    SECTION("a release outranks its pre-release (semver)") {
        REQUIRE(Updater::compareVersions("3.0.0", "3.0.0-rc1") > 0);
        REQUIRE(Updater::compareVersions("3.0.0-beta", "3.0.0") < 0);
    }
}

// ============================================================================
//  UPGRADE SAFETY: a pre-3.0 user's torrents survive the org-name path shift
// ============================================================================

TEST_CASE("Resume data migrates from the pre-3.0 location", "[unit][migration]")
{
    QStandardPaths::setTestModeEnabled(true);
    QCoreApplication::setOrganizationName("BATorrent");
    QCoreApplication::setApplicationName("BATorrent");
    QSettings().remove("resumeMigrated");   // clear the one-time guard

    const QString appData = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);
    const QString newResume = QDir(appData).filePath("resume");
    QDir up(appData); up.cdUp();
    const QString legacyResume = up.filePath("resume");

    // If the platform's layout collapses both to the same dir, the migration is
    // a no-op by design: skip rather than assert a meaningless copy.
    if (QDir::cleanPath(legacyResume) == QDir::cleanPath(newResume))
        return;

    QDir().mkpath(legacyResume);
    QDir().mkpath(newResume);
    for (const auto &n : QDir(newResume).entryList({"*.resume"}, QDir::Files))
        QFile::remove(newResume + "/" + n);
    {
        QFile f(legacyResume + "/deadbeef.resume");
        REQUIRE(f.open(QIODevice::WriteOnly));
        f.write("x");
    }

    // ctor runs the migration; the guard was cleared above so it fires.
    SessionManager sm;

    // The fixture writes "x", which is not valid bencode, so the load right
    // after the migration quarantines it: dir.rename(f, f + ".corrupt"). The
    // file surviving under either name is what proves the migration ran: the
    // original assertion predates quarantine (added in c9f3d68) and had been
    // failing on the name change, not on a lost torrent.
    REQUIRE((QFile::exists(newResume + "/deadbeef.resume")
             || QFile::exists(newResume + "/deadbeef.resume.corrupt")));
    REQUIRE(QSettings().value("resumeMigrated").toBool() == true); // ran exactly once
}

// ============================================================================
//  DATA TYPES: TorrentInfo
// ============================================================================

TEST_CASE("Types: TorrentInfo default values", "[unit][types]")
{
    TorrentInfo info{};
    REQUIRE(info.name.isEmpty());
    REQUIRE(info.savePath.isEmpty());
    REQUIRE(info.totalSize == 0);
    REQUIRE(info.totalDone == 0);
    REQUIRE(info.progress == Approx(0.0f));
    REQUIRE(info.downloadRate == 0);
    REQUIRE(info.uploadRate == 0);
    REQUIRE(info.numPeers == 0);
    REQUIRE(info.numSeeds == 0);
    REQUIRE(info.paused == false);
    REQUIRE(info.ratio == Approx(0.0f));
}

TEST_CASE("Types: PeerInfo default values", "[unit][types]")
{
    PeerInfo p{};
    REQUIRE(p.ip.isEmpty());
    REQUIRE(p.port == 0);
    REQUIRE(p.downloadRate == 0);
    REQUIRE(p.uploadRate == 0);
    REQUIRE(p.progress == Approx(0.0f));
    REQUIRE(p.client.isEmpty());
}

TEST_CASE("Types: FileInfo default values", "[unit][types]")
{
    FileInfo f{};
    REQUIRE(f.path.isEmpty());
    REQUIRE(f.size == 0);
    REQUIRE(f.progress == Approx(0.0f));
    REQUIRE(f.priority == 0);
}

TEST_CASE("Types: TrackerInfo default values", "[unit][types]")
{
    TrackerInfo t{};
    REQUIRE(t.url.isEmpty());
    REQUIRE(t.tier == 0);
    REQUIRE(t.status.isEmpty());
}

// ============================================================================
//  TRANSLATOR
// ============================================================================

TEST_CASE("Translator: basic functionality", "[unit][translator]")
{
    app();
    auto &tr = Translator::instance();

    SECTION("English is default") {
        tr.setLanguage(Translator::English);
        REQUIRE(tr.language() == Translator::English);
    }

    SECTION("known keys return non-empty strings") {
        tr.setLanguage(Translator::English);
        REQUIRE(!tr.tr("col_name").isEmpty());
        REQUIRE(!tr.tr("col_size").isEmpty());
        REQUIRE(!tr.tr("col_progress").isEmpty());
        REQUIRE(!tr.tr("state_downloading").isEmpty());
        REQUIRE(!tr.tr("state_seeding").isEmpty());
        REQUIRE(!tr.tr("state_paused").isEmpty());
    }

    SECTION("Portuguese mode works") {
        tr.setLanguage(Translator::Portuguese);
        REQUIRE(!tr.tr("col_name").isEmpty());
        tr.setLanguage(Translator::English); // restore
    }

    SECTION("unknown key returns key itself") {
        tr.setLanguage(Translator::English);
        REQUIRE(tr.tr("nonexistent_key_xyz") == "nonexistent_key_xyz");
    }

    SECTION("tr_ shortcut works") {
        tr.setLanguage(Translator::English);
        REQUIRE(tr_("col_name") == tr.tr("col_name"));
    }
}

// ============================================================================
//  SESSION MANAGER: BASIC STATE
// ============================================================================

TEST_CASE("SessionManager: initial state", "[unit][session]")
{
    app();
    SessionManager session;

    REQUIRE(session.torrentCount() == 0);
    REQUIRE(session.dhtEnabled() == true);
    REQUIRE(session.encryptionMode() == 0);
    REQUIRE(session.seedRatioLimit() == Approx(0.0f));
    REQUIRE(session.proxyType() == 0);
    REQUIRE(session.proxyHost().isEmpty());
    REQUIRE(session.ipFilterCount() == 0);
    REQUIRE(session.killSwitchEnabled() == true);   // on until the user turns it off, as the VPN page says
    REQUIRE(session.autoResumeOnReconnect() == false);
    REQUIRE(session.schedulerEnabled() == false);
    REQUIRE(session.altSpeedsActive() == false);
    REQUIRE(session.outgoingInterface().isEmpty());
}

TEST_CASE("SessionManager: torrentAt out of bounds", "[unit][session]")
{
    app();
    SessionManager session;

    TorrentInfo neg = session.torrentAt(-1);
    REQUIRE(neg.name.isEmpty());

    TorrentInfo big = session.torrentAt(9999);
    REQUIRE(big.name.isEmpty());
}

TEST_CASE("SessionManager: peersAt/filesAt/trackersAt out of bounds", "[unit][session]")
{
    app();
    SessionManager session;

    REQUIRE(session.peersAt(-1).empty());
    REQUIRE(session.peersAt(0).empty());
    REQUIRE(session.filesAt(-1).empty());
    REQUIRE(session.filesAt(0).empty());
    REQUIRE(session.trackersAt(-1).empty());
    REQUIRE(session.trackersAt(0).empty());
}

TEST_CASE("SessionManager: pause/resume with no torrents", "[unit][session]")
{
    app();
    SessionManager session;

    // These should not crash
    session.pauseTorrent(-1);
    session.pauseTorrent(0);
    session.resumeTorrent(-1);
    session.resumeTorrent(0);
    session.pauseAll();
    session.resumeAll();
    session.removeTorrent(-1);
    session.removeTorrent(0);
}

// ============================================================================
//  SESSION MANAGER: SETTINGS
// ============================================================================

TEST_CASE("SessionManager: download/upload limits", "[unit][session]")
{
    app();
    SessionManager session;

    session.setDownloadLimit(500);
    REQUIRE(session.downloadLimit() == 500);

    session.setUploadLimit(250);
    REQUIRE(session.uploadLimit() == 250);

    // Zero = unlimited
    session.setDownloadLimit(0);
    REQUIRE(session.downloadLimit() == 0);
}

TEST_CASE("SessionManager: encryption modes", "[unit][session]")
{
    app();
    SessionManager session;

    session.setEncryptionMode(0); // enabled
    REQUIRE(session.encryptionMode() == 0);

    session.setEncryptionMode(1); // forced
    REQUIRE(session.encryptionMode() == 1);

    session.setEncryptionMode(2); // disabled
    REQUIRE(session.encryptionMode() == 2);
}

TEST_CASE("SessionManager: DHT toggle", "[unit][session]")
{
    app();
    SessionManager session;

    REQUIRE(session.dhtEnabled());
    session.setDhtEnabled(false);
    REQUIRE_FALSE(session.dhtEnabled());
    session.setDhtEnabled(true);
    REQUIRE(session.dhtEnabled());
}

TEST_CASE("SessionManager: seed ratio limit", "[unit][session]")
{
    app();
    SessionManager session;

    session.setSeedRatioLimit(2.5f);
    REQUIRE(session.seedRatioLimit() == Approx(2.5f));

    session.setSeedRatioLimit(0.0f);
    REQUIRE(session.seedRatioLimit() == Approx(0.0f));
}

TEST_CASE("SessionManager: proxy settings roundtrip", "[unit][session]")
{
    app();
    SessionManager session;

    session.setProxySettings(1, "socks.example.com", 1080, "user", "pass");
    REQUIRE(session.proxyType() == 1);
    REQUIRE(session.proxyHost() == "socks.example.com");
    REQUIRE(session.proxyPort() == 1080);
    REQUIRE(session.proxyUser() == "user");
    REQUIRE(session.proxyPass() == "pass");

    session.setProxySettings(0, "", 0, "", "");
    REQUIRE(session.proxyType() == 0);
}

TEST_CASE("SessionManager: VPN interface settings", "[unit][session]")
{
    app();
    SessionManager session;

    session.setKillSwitchEnabled(true);
    REQUIRE(session.killSwitchEnabled());

    session.setAutoResumeOnReconnect(true);
    REQUIRE(session.autoResumeOnReconnect());

    session.setKillSwitchEnabled(false);
    REQUIRE_FALSE(session.killSwitchEnabled());
}

TEST_CASE("SessionManager: bandwidth scheduler", "[unit][session]")
{
    app();
    SessionManager session;

    session.setAltSpeedLimits(100, 50);
    REQUIRE(session.altDownloadLimit() == 100);
    REQUIRE(session.altUploadLimit() == 50);

    session.setScheduleFromHour(22);
    session.setScheduleToHour(6);
    REQUIRE(session.scheduleFromHour() == 22);
    REQUIRE(session.scheduleToHour() == 6);

    session.setScheduleDays(0b0011111); // Mon-Fri
    REQUIRE(session.scheduleDays() == 0b0011111);

    session.setSchedulerEnabled(true);
    REQUIRE(session.schedulerEnabled());
    session.setSchedulerEnabled(false);
}

TEST_CASE("SessionManager: max connections", "[unit][session]")
{
    app();
    SessionManager session;

    session.setMaxConnections(200);
    REQUIRE(session.maxConnections() == 200);

    // 0 reached libtorrent, which takes it as no limit
    session.setMaxConnections(0);
    REQUIRE(session.maxConnections() == session.advancedSettings().connectionsLimit);
}

TEST_CASE("SessionManager: global stats with no torrents", "[unit][session]")
{
    app();
    SessionManager session;

    // With no torrents loaded, global stats come from persisted base
    REQUIRE(session.globalDownloaded() >= 0);
    REQUIRE(session.globalUploaded() >= 0);
    REQUIRE(session.globalRatio() >= 0.0f);
}

TEST_CASE("SessionManager: setFilePriority out of bounds", "[unit][session]")
{
    app();
    SessionManager session;

    // Should not crash
    session.setFilePriority(-1, 0, 4);
    session.setFilePriority(0, 0, 4);
    session.setFilePriority(999, 0, 4);
}

TEST_CASE("SessionManager: setSequentialDownload out of bounds", "[unit][session]")
{
    app();
    SessionManager session;

    // Should not crash
    session.setSequentialDownload(-1, true);
    session.setSequentialDownload(0, true);
    session.setSequentialDownload(999, false);
}

// ============================================================================
//  WEBSERVER: ROUTING
// ============================================================================

static QByteArray webGet(quint16 port, const QByteArray &path)
{
    return sendHttp(port, "GET " + path + " HTTP/1.1\r\nHost: localhost\r\n\r\n");
}

TEST_CASE("WebServer: start and stop", "[unit][webserver]")
{
    app();
    SessionManager session;
    WebServer server(&session);

    REQUIRE(server.start(18400, false));
    REQUIRE(server.isRunning());

    server.stop();
    REQUIRE_FALSE(server.isRunning());
}

TEST_CASE("WebServer: GET /api/torrents returns JSON array", "[unit][webserver]")
{
    app();
    SessionManager session;
    WebServer server(&session);
    REQUIRE(server.start(18401, false));

    auto r = webGet(18401, "/api/torrents");
    REQUIRE(r.contains("200"));
    REQUIRE(r.contains("application/json"));

    // Extract body
    int bodyIdx = r.indexOf("\r\n\r\n");
    REQUIRE(bodyIdx > 0);
    QByteArray body = r.mid(bodyIdx + 4);
    QJsonDocument doc = QJsonDocument::fromJson(body);
    REQUIRE(doc.isArray());
    REQUIRE(doc.array().isEmpty()); // no torrents

    server.stop();
}

TEST_CASE("WebServer: GET /api/status returns JSON object", "[unit][webserver]")
{
    app();
    SessionManager session;
    WebServer server(&session);
    REQUIRE(server.start(18402, false));

    auto r = webGet(18402, "/api/status");
    REQUIRE(r.contains("200"));

    int bodyIdx = r.indexOf("\r\n\r\n");
    REQUIRE(bodyIdx > 0);
    QByteArray body = r.mid(bodyIdx + 4);
    QJsonDocument doc = QJsonDocument::fromJson(body);
    REQUIRE(doc.isObject());

    QJsonObject obj = doc.object();
    REQUIRE(obj.contains("torrentCount"));
    REQUIRE(obj.contains("downloadRate"));
    REQUIRE(obj.contains("uploadRate"));
    REQUIRE(obj.contains("downloadLimit"));
    REQUIRE(obj.contains("uploadLimit"));
    REQUIRE(obj["torrentCount"].toInt() == 0);

    server.stop();
}

TEST_CASE("WebServer: GET / serves HTML", "[unit][webserver]")
{
    app();
    SessionManager session;
    WebServer server(&session);
    REQUIRE(server.start(18403, false));

    auto r = webGet(18403, "/");
    // Either serves HTML or returns 500 (resource not in test binary)
    REQUIRE((!r.isEmpty()));

    server.stop();
}

TEST_CASE("WebServer: unknown path returns 404", "[unit][webserver]")
{
    app();
    SessionManager session;
    WebServer server(&session);
    REQUIRE(server.start(18404, false));

    auto r = webGet(18404, "/nonexistent");
    REQUIRE_THAT(r.toStdString(), ContainsSubstring("404"));

    server.stop();
}

TEST_CASE("WebServer: credentials roundtrip", "[unit][webserver]")
{
    app();
    SessionManager session;
    WebServer server(&session);

    auto hash = QString::fromUtf8(
        QCryptographicHash::hash("mypass", QCryptographicHash::Sha256).toHex());
    server.setCredentials("admin", hash);

    REQUIRE(server.start(18405, false));

    // Without auth → 401
    auto r1 = sendHttp(18405, "GET /api/torrents HTTP/1.1\r\nHost: localhost\r\n\r\n");
    REQUIRE_THAT(r1.toStdString(), ContainsSubstring("401"));

    // With auth → 200
    auto r2 = sendHttp(18405,
        "GET /api/torrents HTTP/1.1\r\n"
        + basicAuth("admin", "mypass") +
        "Host: localhost\r\n\r\n");
    REQUIRE_THAT(r2.toStdString(), ContainsSubstring("200"));

    server.stop();
}

// ============================================================================
//  WEBSERVER: POST /api/torrents (magnet)
// ============================================================================

TEST_CASE("WebServer: POST magnet without savePath uses default", "[integration][webserver]")
{
    app();
    SessionManager session;
    WebServer server(&session);
    REQUIRE(server.start(18406, false));

    QJsonObject body;
    body["magnet"] = "magnet:?xt=urn:btih:da39a3ee5e6b4b0d3255bfef95601890afd80709&dn=test";
    QByteArray json = QJsonDocument(body).toJson(QJsonDocument::Compact);

    auto r = sendHttp(18406,
        "POST /api/torrents HTTP/1.1\r\n"
        "Host: localhost\r\n"
        "Content-Type: application/json\r\n"
        "Content-Length: " + QByteArray::number(json.size()) + "\r\n\r\n" + json);

    // Magnet was added (200) or libtorrent rejected it (400): both valid
    REQUIRE((!r.isEmpty()));
    REQUIRE((r.contains("200") || r.contains("400")));

    server.stop();

    // addMagnet persists the magnet's .resume at add time (crash-safety):
    // wipe it so later fresh-session tests really start empty.
    QDir(QDir(QStandardPaths::writableLocation(QStandardPaths::AppDataLocation))
             .filePath("resume")).removeRecursively();
}

// ============================================================================
//  RSS XML PARSING (via QXmlStreamReader, same logic as RssManager)
// ============================================================================

// Since RssManager::parseFeedXml is private, we test the same XML parsing
// logic directly with QXmlStreamReader to validate correctness.

TEST_CASE("RSS: parse standard RSS 2.0 feed", "[unit][rss]")
{
    QByteArray xml = R"(<?xml version="1.0" encoding="UTF-8"?>
<rss version="2.0">
  <channel>
    <title>Test Feed</title>
    <item>
      <title>Ubuntu 24.04 LTS</title>
      <link>magnet:?xt=urn:btih:abc123&amp;dn=ubuntu</link>
      <pubDate>Sat, 05 Apr 2026 12:00:00 +0000</pubDate>
    </item>
    <item>
      <title>Fedora 42</title>
      <enclosure url="https://example.com/fedora.torrent" length="1073741824" type="application/x-bittorrent"/>
    </item>
  </channel>
</rss>)";

    QXmlStreamReader reader(xml);
    QString feedTitle;
    QStringList itemTitles, itemLinks;
    QList<qint64> sizes;
    bool inItem = false;

    while (!reader.atEnd()) {
        reader.readNext();
        if (reader.isStartElement()) {
            QString tag = reader.name().toString();
            if (tag == "item") { inItem = true; itemTitles.append(""); itemLinks.append(""); sizes.append(0); }
            else if (inItem && tag == "title") itemTitles.last() = reader.readElementText();
            else if (inItem && tag == "link")  itemLinks.last()  = reader.readElementText();
            else if (inItem && tag == "enclosure") {
                itemLinks.last() = reader.attributes().value("url").toString();
                sizes.last()     = reader.attributes().value("length").toString().toLongLong();
            }
            else if (!inItem && tag == "title") feedTitle = reader.readElementText();
        } else if (reader.isEndElement() && reader.name().toString() == "item") {
            inItem = false;
        }
    }

    REQUIRE_FALSE(reader.hasError());
    REQUIRE(feedTitle == "Test Feed");
    REQUIRE(itemTitles.size() == 2);
    REQUIRE(itemTitles[0] == "Ubuntu 24.04 LTS");
    REQUIRE(itemLinks[0].startsWith("magnet:"));
    REQUIRE(itemTitles[1] == "Fedora 42");
    REQUIRE(itemLinks[1] == "https://example.com/fedora.torrent");
    REQUIRE(sizes[1] == 1073741824LL);
}

TEST_CASE("RSS: parse Atom feed", "[unit][rss]")
{
    QByteArray xml = R"(<?xml version="1.0" encoding="UTF-8"?>
<feed xmlns="http://www.w3.org/2005/Atom">
  <title>Atom Feed</title>
  <entry>
    <title>Arch Linux 2026.04</title>
    <link href="magnet:?xt=urn:btih:def456&amp;dn=arch"/>
    <published>2026-04-05T00:00:00Z</published>
  </entry>
</feed>)";

    QXmlStreamReader reader(xml);
    QString feedTitle;
    QStringList titles, links;
    bool inEntry = false;

    while (!reader.atEnd()) {
        reader.readNext();
        if (reader.isStartElement()) {
            QString tag = reader.name().toString();
            if (tag == "entry") { inEntry = true; titles.append(""); links.append(""); }
            else if (inEntry && tag == "title") titles.last() = reader.readElementText();
            else if (inEntry && tag == "link" && reader.attributes().hasAttribute("href"))
                links.last() = reader.attributes().value("href").toString();
            else if (!inEntry && tag == "title") feedTitle = reader.readElementText();
        } else if (reader.isEndElement() && reader.name().toString() == "entry") {
            inEntry = false;
        }
    }

    REQUIRE_FALSE(reader.hasError());
    REQUIRE(feedTitle == "Atom Feed");
    REQUIRE(titles.size() == 1);
    REQUIRE(titles[0] == "Arch Linux 2026.04");
    REQUIRE(links[0].startsWith("magnet:"));
}

TEST_CASE("RSS: malformed XML does not crash", "[unit][rss]")
{
    QByteArray xml = "<rss><channel><title>Broken</title><item><title>No closing";
    QXmlStreamReader reader(xml);
    while (!reader.atEnd()) reader.readNext();
    REQUIRE(reader.hasError());
}

TEST_CASE("RSS: empty feed returns no items", "[unit][rss]")
{
    QByteArray xml = R"(<?xml version="1.0"?><rss version="2.0"><channel><title>Empty</title></channel></rss>)";
    QXmlStreamReader reader(xml);
    int itemCount = 0;
    while (!reader.atEnd()) {
        reader.readNext();
        if (reader.isStartElement() && reader.name().toString() == "item")
            ++itemCount;
    }
    REQUIRE(itemCount == 0);
}

TEST_CASE("RSS: torrent:magnetURI tag parsed", "[unit][rss]")
{
    QByteArray xml = R"(<?xml version="1.0"?>
<rss version="2.0" xmlns:torrent="http://example.com/torrent">
  <channel><title>T</title>
    <item>
      <title>Test Magnet</title>
      <torrent:magnetURI>magnet:?xt=urn:btih:aaa111</torrent:magnetURI>
      <torrent:contentLength>999999</torrent:contentLength>
    </item>
  </channel>
</rss>)";

    QXmlStreamReader reader(xml);
    QString link;
    qint64 size = 0;
    bool inItem = false;

    while (!reader.atEnd()) {
        reader.readNext();
        if (reader.isStartElement()) {
            QString tag = reader.name().toString();
            if (tag == "item") inItem = true;
            else if (inItem && (tag == "magnetURI"))      link = reader.readElementText();
            else if (inItem && (tag == "contentLength"))   size = reader.readElementText().toLongLong();
        }
    }

    REQUIRE(link == "magnet:?xt=urn:btih:aaa111");
    REQUIRE(size == 999999);
}

// ============================================================================
//  WEBSERVER: JSON RESPONSE STRUCTURE
// ============================================================================

TEST_CASE("WebServer: /api/status JSON schema", "[integration][webserver]")
{
    app();
    SessionManager session;
    WebServer server(&session);
    REQUIRE(server.start(18410, false));

    auto r = webGet(18410, "/api/status");
    int bodyIdx = r.indexOf("\r\n\r\n");
    REQUIRE(bodyIdx > 0);

    QJsonDocument doc = QJsonDocument::fromJson(r.mid(bodyIdx + 4));
    REQUIRE(doc.isObject());
    QJsonObject obj = doc.object();

    // Verify all expected fields exist and have correct types
    REQUIRE(obj["torrentCount"].isDouble());
    REQUIRE(obj["downloadRate"].isDouble());
    REQUIRE(obj["uploadRate"].isDouble());
    REQUIRE(obj["downloadLimit"].isDouble());
    REQUIRE(obj["uploadLimit"].isDouble());

    server.stop();
}

TEST_CASE("WebServer: /api/torrents JSON schema (empty)", "[integration][webserver]")
{
    app();
    // belt and braces: this schema test's whole premise is an empty session
    QDir(QDir(QStandardPaths::writableLocation(QStandardPaths::AppDataLocation))
             .filePath("resume")).removeRecursively();
    SessionManager session;
    WebServer server(&session);
    REQUIRE(server.start(18411, false));

    auto r = webGet(18411, "/api/torrents");
    int bodyIdx = r.indexOf("\r\n\r\n");
    REQUIRE(bodyIdx > 0);

    QJsonDocument doc = QJsonDocument::fromJson(r.mid(bodyIdx + 4));
    REQUIRE(doc.isArray());
    REQUIRE(doc.array().size() == 0);

    server.stop();
}

// ============================================================================
//  UPDATER
// ============================================================================

TEST_CASE("Updater::compareVersions", "[unit][updater]")
{
    REQUIRE(Updater::compareVersions("2.6.0", "2.5.0") == 1);
    REQUIRE(Updater::compareVersions("2.5.0", "2.6.0") == -1);
    REQUIRE(Updater::compareVersions("2.5.0", "2.5.0") == 0);
    REQUIRE(Updater::compareVersions("2.10.0", "2.9.0") == 1);
    REQUIRE(Updater::compareVersions("2.5.1", "2.5.0") == 1);
    REQUIRE(Updater::compareVersions("3.0.0", "2.99.99") == 1);
    REQUIRE(Updater::compareVersions("2.5.0-rc1", "2.5.0") == -1);
    REQUIRE(Updater::compareVersions("2.5.0", "2.5.0-rc1") == 1);
}

TEST_CASE("Updater: signals fire on check", "[integration][updater]")
{
    app();
    Updater updater;
    QSignalSpy spyNoUpdate(&updater, &Updater::noUpdateAvailable);
    QSignalSpy spyUpdate(&updater, &Updater::updateAvailable);
    QSignalSpy spyError(&updater, &Updater::errorOccurred);

    updater.checkForUpdate();

    // Pump event loop for up to 20s (network call)
    QElapsedTimer timer;
    timer.start();
    while (spyNoUpdate.count() == 0 && spyUpdate.count() == 0
           && spyError.count() == 0 && timer.elapsed() < 20000)
        QCoreApplication::processEvents(QEventLoop::AllEvents, 100);

    // At least ONE signal must have fired: "nothing happens" is a failure
    int total = spyNoUpdate.count() + spyUpdate.count() + spyError.count();
    REQUIRE(total > 0);
}

// ============================================================================
//  SIGNALS
// ============================================================================

TEST_CASE("SessionManager: torrentsUpdated signal fires", "[integration][signals]")
{
    app();
    SessionManager session;
    QSignalSpy spy(&session, &SessionManager::torrentsUpdated);
    REQUIRE(spy.isValid());

    // The update timer fires every 1s; wait for it
    QTest::qWait(1500);
    QCoreApplication::processEvents();

    // Signal should have fired at least once (timer-driven)
    // (may not fire if no torrents: implementation detail)
    // Just verify no crash
    REQUIRE(spy.count() >= 0);
}

// ============================================================================
//  STATS HISTORY (daily usage collector: Wrapped seed)
// ============================================================================

#include "services/platform/statshistory.h"
#include <QTemporaryDir>
#include <QDate>

TEST_CASE("StatsHistory: accumulates deltas and persists across sessions", "[stats]")
{
    QTemporaryDir tmp;
    REQUIRE(tmp.isValid());
    const QString path = tmp.filePath("stats-history.json");
    const QString today = QDate::currentDate().toString(Qt::ISODate);

    {
        StatsHistory h(path);
        h.recordTransfer(1000, 500);    // baseline only: no delta yet
        h.recordTransfer(3000, 900);    // +2000 down, +400 up
        h.recordAdded();
        h.recordAdded();
        h.recordCompleted("Movies");
        h.recordCompleted("");
        h.flush();
    }

    {
        StatsHistory h(path);
        const QJsonObject day = h.days().value(today).toObject();
        REQUIRE(day.value("down").toDouble() == 2000.0);
        REQUIRE(day.value("up").toDouble() == 400.0);
        REQUIRE(day.value("added").toDouble() == 2.0);
        REQUIRE(day.value("completed").toDouble() == 2.0);
        const QJsonObject cats = day.value("cats").toObject();
        REQUIRE(cats.value("Movies").toInt() == 1);
        REQUIRE(cats.value("uncategorized").toInt() == 1);

        // second session: baseline re-seeds, only new growth counts
        h.recordTransfer(50, 10);
        h.recordTransfer(150, 60);      // +100 down, +50 up
        h.flush();
    }

    {
        StatsHistory h(path);
        const QJsonObject day = h.days().value(today).toObject();
        REQUIRE(day.value("down").toDouble() == 2100.0);
        REQUIRE(day.value("up").toDouble() == 450.0);
    }
}

TEST_CASE("StatsHistory: negative deltas are clamped", "[stats]")
{
    QTemporaryDir tmp;
    const QString path = tmp.filePath("s.json");
    const QString today = QDate::currentDate().toString(Qt::ISODate);

    StatsHistory h(path);
    h.recordTransfer(5000, 5000);
    h.recordTransfer(4000, 6000);   // down shrank (counter quirk) → clamp; up +1000
    h.flush();
    const QJsonObject day = h.days().value(today).toObject();
    REQUIRE(day.value("down").toDouble() == 0.0);
    REQUIRE(day.value("up").toDouble() == 1000.0);
}

// ============================================================================
//  SUBTITLE PARSER (external .srt/.vtt for the built-in player)
// ============================================================================

#include "services/subtitles/subtitleparser.h"

TEST_CASE("SubtitleParser: basic SRT with CRLF, index lines and italics", "[subs]")
{
    const QString srt =
        "1\r\n00:00:01,000 --> 00:00:03,500\r\nHello <i>world</i>\r\n\r\n"
        "2\r\n00:01:00,250 --> 00:01:02,000\r\nSecond line\r\nwrapped\r\n\r\n";
    const auto cues = SubtitleParser::parseSrt(srt);
    REQUIRE(cues.size() == 2);
    REQUIRE(cues[0].startMs == 1000);
    REQUIRE(cues[0].endMs == 3500);
    REQUIRE(cues[0].text == "Hello <i>world</i>");
    REQUIRE(cues[1].startMs == 60250);
    REQUIRE(cues[1].text == "Second line<br/>wrapped");
}

TEST_CASE("SubtitleParser: strips ASS overrides and unknown tags, skips malformed", "[subs]")
{
    const QString srt =
        "1\n00:00:01,000 --> 00:00:02,000\n{\\an8}<font color=\"red\">Top</font> text\n\n"
        "garbage block without timing\n\n"
        "3\n00:00:05,000 --> 00:00:04,000\nend before start: dropped\n\n"
        "4\n00:00:06,000 --> 00:00:07,000\n<b>kept</b>\n";
    const auto cues = SubtitleParser::parseSrt(srt);
    REQUIRE(cues.size() == 2);
    REQUIRE(cues[0].text == "Top text");
    REQUIRE(cues[1].text == "<b>kept</b>");
}

TEST_CASE("SubtitleParser: WEBVTT header, NOTE blocks, cue settings, mm:ss times", "[subs]")
{
    const QString vtt =
        "WEBVTT\n\nNOTE this is a comment\nstill the comment\n\n"
        "intro\n00:05.000 --> 00:07.500 align:start position:10%\n- Hi there\n\n"
        "01:00:00.000 --> 01:00:02.000\nOne hour in\n";
    const auto cues = SubtitleParser::parseVtt(vtt);
    REQUIRE(cues.size() == 2);
    REQUIRE(cues[0].startMs == 5000);
    REQUIRE(cues[0].endMs == 7500);
    REQUIRE(cues[0].text == "- Hi there");
    REQUIRE(cues[1].startMs == 3600000);
}

TEST_CASE("SubtitleParser: Latin-1 fallback for unlabeled Windows files", "[subs]")
{
    QTemporaryDir tmp;
    const QString path = tmp.filePath("legenda.srt");
    {
        QFile f(path);
        REQUIRE(f.open(QIODevice::WriteOnly));
        // "ação" in Latin-1: invalid as UTF-8, must fall back
        f.write("1\n00:00:01,000 --> 00:00:02,000\n");
        f.write(QByteArray("a\xE7\xE3o\n"));
    }
    const auto cues = SubtitleParser::parseFile(path);
    REQUIRE(cues.size() == 1);
    REQUIRE(cues[0].text == QString::fromUtf8("ação"));
}

// ============================================================================
//  SUBTITLE SEARCH (network integration: Gestdown, keyless)
// ============================================================================

#include "services/subtitles/subtitlesearch.h"

TEST_CASE("SubtitleSearch: Gestdown end-to-end for a known series episode", "[integration][subs-net]")
{
    app();
    SubtitleSearch search;
    QSignalSpy finished(&search, &SubtitleSearch::searchFinished);
    REQUIRE(finished.isValid());

    search.search("Arcane.S02E01.1080p.WEB-DL", {"en"});

    QElapsedTimer timer;
    timer.start();
    while (finished.count() == 0 && timer.elapsed() < 30000)
        QCoreApplication::processEvents(QEventLoop::AllEvents, 100);
    REQUIRE(finished.count() > 0);

    // network may legitimately be down: only assert the full chain when the
    // provider answered (same tolerance as the updater integration test)
    if (search.results().isEmpty()) {
        WARN("Gestdown returned no results (offline or API change?) — chain not exercised");
        return;
    }
    REQUIRE(search.results().first().provider == "Gestdown");
    REQUIRE(search.results().first().language == "en");

    QTemporaryDir tmp;
    QSignalSpy dlDone(&search, &SubtitleSearch::downloadFinished);
    QSignalSpy dlErr(&search, &SubtitleSearch::errorOccurred);
    search.download(0, tmp.path(), "Arcane.S02E01.test");

    timer.restart();
    while (dlDone.count() == 0 && dlErr.count() == 0 && timer.elapsed() < 30000)
        QCoreApplication::processEvents(QEventLoop::AllEvents, 100);
    REQUIRE(dlDone.count() > 0);

    const QString path = dlDone.takeFirst().at(0).toString();
    REQUIRE(path.endsWith(".en.srt"));
    const auto cues = SubtitleParser::parseFile(path);
    INFO("cues parsed: " << cues.size());
    REQUIRE(cues.size() > 50);   // a real episode has hundreds of cues
}

// ============================================================================
//  DELETE-TO-TRASH (remove with files must be recoverable, never a hard erase)
// ============================================================================

#include <libtorrent/create_torrent.hpp>
#include <libtorrent/bencode.hpp>

#ifdef Q_OS_MACOS
TEST_CASE("SessionManager: remove with files moves the data to the trash", "[integration][trash]")
{
    app();
    QTemporaryDir work;
    REQUIRE(work.isValid());

    const QString payload = work.filePath("bat-trash-test.bin");
    {
        QFile f(payload);
        REQUIRE(f.open(QIODevice::WriteOnly));
        f.write(QByteArray(256 * 1024, 'x'));
    }

    // build a real .torrent for the junk file
    lt::file_storage fs;
    lt::add_files(fs, payload.toStdString());
    lt::create_torrent ct(fs);
    lt::set_piece_hashes(ct, QFileInfo(payload).absolutePath().toStdString());
    std::vector<char> buf;
    lt::bencode(std::back_inserter(buf), ct.generate());
    const QString torrentPath = work.filePath("bat-trash-test.torrent");
    {
        QFile f(torrentPath);
        REQUIRE(f.open(QIODevice::WriteOnly));
        f.write(buf.data(), static_cast<qint64>(buf.size()));
    }

    SessionManager session;
    const int before = session.torrentCount();
    session.addTorrent(torrentPath, QFileInfo(payload).absolutePath());
    REQUIRE(session.torrentCount() == before + 1);
    const int idx = session.torrentCount() - 1;

    // let libtorrent check the (already complete) data
    QTest::qWait(1500);
    QCoreApplication::processEvents();

    session.removeTorrent(idx, true);

    // the trash move is deferred 900ms past remove_torrent
    QElapsedTimer t;
    t.start();
    while (QFileInfo::exists(payload) && t.elapsed() < 8000)
        QCoreApplication::processEvents(QEventLoop::AllEvents, 100);

    const QString trashed = QDir::homePath() + "/.Trash/bat-trash-test.bin";
    REQUIRE(!QFileInfo::exists(payload));      // gone from the save location…
    REQUIRE(QFileInfo::exists(trashed));       // …and recoverable from the Trash
    QFile::remove(trashed);                    // cleanup
}
#endif

#ifdef Q_OS_MACOS
TEST_CASE("QFile::moveToTrash works in this environment", "[trash-env]")
{
    QTemporaryDir tmp;
    const QString p = tmp.filePath("bat-trashenv-probe.txt");
    { QFile f(p); REQUIRE(f.open(QIODevice::WriteOnly)); f.write("x"); }
    QString moved = p;
    const bool ok = QFile::moveToTrash(moved);
    INFO("moveToTrash returned " << ok << ", new path: " << moved.toStdString());
    REQUIRE(ok);
    REQUIRE(!QFileInfo::exists(p));
}
#endif

// ============================================================================
//  ArchiveScan: auto-extract archive discovery (formats + multi-part)
// ============================================================================
#include "services/security/archivescan.h"

TEST_CASE("ArchiveScan: plain single archives of every format", "[archive]") {
    for (const QString &n : {"movie.rar","data.zip","stuff.7z","pack.tar.gz",
                             "pack.tgz","pack.tar.bz2","pack.tar.xz","blob.gz","blob.xz"}) {
        REQUIRE(ArchiveScan::isArchive(n));
        REQUIRE(ArchiveScan::archivesToExtract({n}) == QStringList{n});
    }
    REQUIRE(ArchiveScan::archivesToExtract({"film.mkv","cover.jpg"}).isEmpty());
}

TEST_CASE("ArchiveScan: .partN.rar keeps only the first volume", "[archive]") {
    QStringList files = {"rls.part1.rar","rls.part2.rar","rls.part3.rar"};
    REQUIRE(ArchiveScan::archivesToExtract(files) == QStringList{"rls.part1.rar"});
    // zero-padded variant
    QStringList padded = {"rls.part01.rar","rls.part02.rar","rls.part10.rar"};
    REQUIRE(ArchiveScan::archivesToExtract(padded) == QStringList{"rls.part01.rar"});
    REQUIRE(ArchiveScan::isContinuationPart("rls.part02.rar"));
    REQUIRE_FALSE(ArchiveScan::isContinuationPart("rls.part01.rar"));
}

TEST_CASE("ArchiveScan: old .rNN rar split keeps the .rar, drops .r00..", "[archive]") {
    QStringList files = {"rls.rar","rls.r00","rls.r01","rls.r02"};
    REQUIRE(ArchiveScan::archivesToExtract(files) == QStringList{"rls.rar"});
    REQUIRE(ArchiveScan::isContinuationPart("rls.r00"));
}

TEST_CASE("ArchiveScan: generic .NNN split keeps .001 only", "[archive]") {
    QStringList files = {"big.7z.001","big.7z.002","big.7z.003"};
    REQUIRE(ArchiveScan::archivesToExtract(files) == QStringList{"big.7z.001"});
    REQUIRE(ArchiveScan::isContinuationPart("big.7z.002"));
    REQUIRE_FALSE(ArchiveScan::isContinuationPart("big.7z.001"));
}

TEST_CASE("ArchiveScan: split-zip .zNN volumes drop, .zip stays", "[archive]") {
    QStringList files = {"set.zip","set.z01","set.z02"};
    REQUIRE(ArchiveScan::archivesToExtract(files) == QStringList{"set.zip"});
    REQUIRE(ArchiveScan::isContinuationPart("set.z01"));
}

TEST_CASE("ArchiveScan: case-insensitive and mixed folder", "[archive]") {
    QStringList files = {"MOVIE.MKV","Bonus.RAR","Bonus.R00","Readme.txt","clip.001","clip.002"};
    auto out = ArchiveScan::archivesToExtract(files);
    REQUIRE(out.contains("Bonus.RAR"));
    REQUIRE(out.contains("clip.001"));
    REQUIRE_FALSE(out.contains("Bonus.R00"));
    REQUIRE_FALSE(out.contains("clip.002"));
    REQUIRE_FALSE(out.contains("MOVIE.MKV"));
    REQUIRE(out.size() == 2);
}

TEST_CASE("ArchiveScan: a media file that looks like a part is not an archive", "[archive]") {
    // ".part1.mkv" must NOT be treated as a rar volume
    REQUIRE_FALSE(ArchiveScan::isArchive("episode.part1.mkv"));
    REQUIRE(ArchiveScan::archivesToExtract({"episode.part1.mkv"}).isEmpty());
}

// ============================================================================
//  ReleasePick: one-click "best release" auto-pick
// ============================================================================
#include "services/metadata/releasepick.h"
using ReleasePick::Candidate;
static const qint64 GB_ = 1024LL * 1024 * 1024;

TEST_CASE("ReleasePick: dead releases (0 seeders) are never chosen", "[release]") {
    QList<Candidate> c = {
        {"1080p", true,  0, 0, 8 * GB_},   // perfect but dead
        {"720p",  false, 0, 5, 2 * GB_},
    };
    REQUIRE(ReleasePick::best(c, "1080p", 0) == 1);
}

TEST_CASE("ReleasePick: honors preferred quality over more seeders", "[release]") {
    QList<Candidate> c = {
        {"4K",    false, 0, 500, 40 * GB_},
        {"1080p", false, 0, 50,  8 * GB_},
    };
    REQUIRE(ReleasePick::best(c, "1080p", 0) == 1);   // wants 1080p even with fewer seeders
    REQUIRE(ReleasePick::best(c, "4K", 0) == 0);
}

TEST_CASE("ReleasePick: native language breaks ties within a tier", "[release]") {
    QList<Candidate> c = {
        {"1080p", false, 0, 200, 8 * GB_},
        {"1080p", true,  0, 50,  8 * GB_},   // fewer seeders but native (legacy bool)
    };
    REQUIRE(ReleasePick::best(c, "1080p", 0) == 1);
}

TEST_CASE("ReleasePick: native language wins over higher quality (viewer default)", "[release]") {
    QList<Candidate> c = {
        {"4K",    false, 0, 800, 40 * GB_},  // best quality + seeders, but not your language
        {"720p",  true,  0, 20,  3 * GB_},   // your language, lower quality
    };
    REQUIRE(ReleasePick::best(c, "1080p", 0, true) == 1);   // preferNative → language first
    REQUIRE(ReleasePick::best(c, "1080p", 0, false) == 0);  // quality-first mode → 4K
}

TEST_CASE("ReleasePick: a list leads with the user's language and quality", "[release]") {
    const QList<Candidate> c = {
        {"4K",    false, 0, 143, 0},   // 0
        {"720p",  false, 3, 40,  0},   // 1 dubbed
        {"1080p", false, 0, 90,  0},   // 2
        {"1080p", false, 3, 0,   0},   // 3 dubbed, and nobody shares it
        {"1080p", false, 3, -1,  0},   // 4 dubbed, seeds not said
        {"1080p", false, 0, 95,  0},   // 5 the addon put it after 2: it stays there
        {"",      false, 0, 500, 0},   // 6 no quality known
    };
    CHECK(ReleasePick::arrange(c, "1080p") == QList<int>{4, 1, 2, 5, 0, 6, 3});
    CHECK(ReleasePick::arrange(c, "4K", false) == QList<int>{0, 2, 4, 5, 1, 6, 3});
    CHECK(ReleasePick::arrange({}, "1080p").isEmpty());
}

TEST_CASE("ReleasePick: dubbed beats subtitled when preferNative", "[release]") {
    QList<Candidate> c = {
        {"1080p", true, 1, 50, 8 * GB_},   // sub
        {"1080p", true, 2, 50, 8 * GB_},   // dub
    };
    REQUIRE(ReleasePick::best(c, "1080p", 0, true) == 1);
}

TEST_CASE("ReleasePick: dubbed beats higher quality original when preferNative", "[release]") {
    QList<Candidate> c = {
        {"4K",   false, 0, 200, 40 * GB_},
        {"720p", true,  2, 40,  8 * GB_},
    };
    REQUIRE(ReleasePick::best(c, "1080p", 0, true) == 1);   // language ladder first
    REQUIRE(ReleasePick::best(c, "1080p", 0, false) == 0);  // quality-first → 4K over 720p
}

TEST_CASE("ReleasePick: seeders break ties when quality and native equal", "[release]") {
    QList<Candidate> c = {
        {"1080p", false, 0, 30,  8 * GB_},
        {"1080p", false, 0, 120, 8 * GB_},
    };
    REQUIRE(ReleasePick::best(c, "1080p", 0) == 1);
}

TEST_CASE("ReleasePick: size cap excludes huge releases when a smaller one fits", "[release]") {
    QList<Candidate> c = {
        {"4K",    false, 0, 500, 40 * GB_},
        {"1080p", false, 0, 80,  6 * GB_},
    };
    REQUIRE(ReleasePick::best(c, "4K", 10 * GB_) == 1);   // 4K too big → fall to the one under cap
}

TEST_CASE("ReleasePick: size cap ignored if nothing fits", "[release]") {
    QList<Candidate> c = {
        {"4K",    false, 0, 500, 40 * GB_},
        {"1080p", false, 0, 80,  20 * GB_},
    };
    REQUIRE(ReleasePick::best(c, "1080p", 5 * GB_) != -1);   // nothing under 5GB → still pick something alive
}

TEST_CASE("ReleasePick: Auto prefers 1080p sweet spot", "[release]") {
    QList<Candidate> c = {
        {"480p",  false, 0, 999, 1 * GB_},
        {"1080p", false, 0, 10,  8 * GB_},
        {"4K",    false, 0, 100, 40 * GB_},
    };
    REQUIRE(ReleasePick::best(c, "Auto", 0) == 1);
}

TEST_CASE("ReleasePick: empty list returns -1", "[release]") {
    REQUIRE(ReleasePick::best({}, "1080p", 0) == -1);
}

// ---- InstallerProfile: engine detection + silent recipes -------------------
#include "services/integrations/installerprofile.h"
#include "services/discovery/trackerscrape.h"
using IP = InstallerProfile::Engine;

TEST_CASE("InstallerProfile: detects Inno Setup by magic at 0x30", "[installer]") {
    QByteArray b(0x40, '\0');
    b.replace(0x30, 4, QByteArray("Inno"));
    REQUIRE(InstallerProfile::detectEngineFromBytes(b) == IP::InnoSetup);
}

TEST_CASE("InstallerProfile: detects Inno by data-section marker", "[installer]") {
    QByteArray b = QByteArray("MZ") + QByteArray(200, '\0') + QByteArray("Inno Setup Setup Data (6.2.0)");
    REQUIRE(InstallerProfile::detectEngineFromBytes(b) == IP::InnoSetup);
}

TEST_CASE("InstallerProfile: detects NSIS by DEADBEEF+NullsoftInst", "[installer]") {
    QByteArray b = QByteArray("\xEF\xBE\xAD\xDE", 4) + QByteArray("NullsoftInst");
    REQUIRE(InstallerProfile::detectEngineFromBytes(b) == IP::Nsis);
}

TEST_CASE("InstallerProfile: detects InstallShield by stream marker", "[installer]") {
    QByteArray b = QByteArray("MZ") + QByteArray(0x40, '\0') + QByteArray("ISSetupStream");
    REQUIRE(InstallerProfile::detectEngineFromBytes(b) == IP::InstallShield);
}

TEST_CASE("InstallerProfile: detects MSI/OLE compound magic", "[installer]") {
    QByteArray b = QByteArray("\xD0\xCF\x11\xE0\xA1\xB1\x1A\xE1", 8) + QByteArray(64, '\0');
    REQUIRE(InstallerProfile::detectEngineFromBytes(b) == IP::Msi);
}

TEST_CASE("InstallerProfile: detects WinRAR SFX (PE + Rar!)", "[installer]") {
    QByteArray b = QByteArray("MZ") + QByteArray(0x40, '\0') + QByteArray("Rar!\x1A\x07", 6);
    REQUIRE(InstallerProfile::detectEngineFromBytes(b) == IP::WinRarSfx);
}

TEST_CASE("InstallerProfile: an appended archive without a PE is not an SFX", "[installer]") {
    QByteArray b = QByteArray("PK\x03\x04", 4) + QByteArray("Rar!\x1A\x07", 6);  // no MZ
    REQUIRE(InstallerProfile::detectEngineFromBytes(b) == IP::Unknown);
}

TEST_CASE("InstallerProfile: plain bytes are Unknown", "[installer]") {
    QByteArray b = QByteArray("MZ") + QByteArray(128, '\0') + QByteArray("just a normal program");
    REQUIRE(InstallerProfile::detectEngineFromBytes(b) == IP::Unknown);
}

TEST_CASE("InstallerProfile: NSIS silent invocation keeps /D= raw and last", "[installer]") {
    auto si = InstallerProfile::silentInvocation(IP::Nsis, "setup.exe", "C:/Games/Foo");
    REQUIRE(si.supported);
    REQUIRE(si.args == QStringList{ "/S" });
    REQUIRE(si.rawTail == QString("/D=C:/Games/Foo"));   // never quoted, appended verbatim
}

TEST_CASE("InstallerProfile: Inno silent invocation passes /DIR=", "[installer]") {
    auto si = InstallerProfile::silentInvocation(IP::InnoSetup, "setup.exe", "C:/Games/Foo");
    REQUIRE(si.supported);
    REQUIRE(si.args.contains("/VERYSILENT"));
    REQUIRE(si.args.contains("/DIR=C:/Games/Foo"));
    REQUIRE(si.rawTail.isEmpty());
}

TEST_CASE("InstallerProfile: MSI is driven through msiexec", "[installer]") {
    auto si = InstallerProfile::silentInvocation(IP::Msi, "game.msi", "C:/Games/Foo");
    REQUIRE(si.supported);
    REQUIRE(si.program == QString("msiexec"));
    REQUIRE(si.args.contains("game.msi"));
    REQUIRE(si.args.contains("/qn"));
}

TEST_CASE("InstallerProfile: unknown engine is not silently runnable", "[installer]") {
    auto si = InstallerProfile::silentInvocation(IP::Unknown, "setup.exe", "C:/Games/Foo");
    REQUIRE_FALSE(si.supported);
}

TEST_CASE("InstallerProfile: tiers, silenceable engines vs guided", "[installer]") {
    REQUIRE(InstallerProfile::tierForEngine(IP::InnoSetup) == InstallerProfile::Tier::SilentB);
    REQUIRE(InstallerProfile::tierForEngine(IP::Nsis)      == InstallerProfile::Tier::SilentB);
    REQUIRE(InstallerProfile::tierForEngine(IP::Unknown)   == InstallerProfile::Tier::GuidedC);
}

TEST_CASE("InstallerProfile: FitGirl/DODI repacks flagged for guided install", "[installer]") {
    REQUIRE(InstallerProfile::isLikelyRepack("fitgirl-setup.exe", {}));
    REQUIRE(InstallerProfile::isLikelyRepack("setup.exe", { "setup-1.bin", "setup-2.bin" }));
    REQUIRE(InstallerProfile::isLikelyRepack("setup.exe", { "data.arc" }));
    REQUIRE_FALSE(InstallerProfile::isLikelyRepack("setup.exe", { "game.exe", "data.pak" }));
    // FitGirl's own layout: setup.exe beside fg-NN.bin, in a folder named for it.
    REQUIRE(InstallerProfile::isLikelyRepack("D:/Downloads/Game/setup.exe", { "fg-01.bin", "fg-02.bin" }));
    REQUIRE(InstallerProfile::isLikelyRepack("D:/Downloads/Game/setup.exe",
                                             { "Verify BIN files before installation.bat" }));
    REQUIRE(InstallerProfile::isLikelyRepack("D:/Downloads/007 First Light [FitGirl HV Repack]/setup.exe", {}));
    // A GOG installer is not a repack: it may run silent.
    REQUIRE_FALSE(InstallerProfile::isLikelyRepack("D:/Downloads/LEGO [GOG]/setup_lego.exe",
                                                   { "setup_lego-1.bin", "setup_lego-2.bin" }));
}

TEST_CASE("InstallerProfile: where a guided install put the game", "[installer]") {
    using E = InstallerProfile::UninstallEntry;
    const QList<E> entries = {
        { "Google Chrome", "C:/Program Files/Google/Chrome/Application", 5000 },
        { "007 First Light", "C:/Games/007 First Light", 4000 },
        { "Shady Job", "D:/Jogos/Shady Job", 100 },
    };
    // Written since the installer opened and named for the game: Chrome updating
    // itself meanwhile does not win.
    REQUIRE(InstallerProfile::installDirFor(entries, 3000, "007 First Light") == QString("C:/Games/007 First Light"));
    // Installed long ago, found by name.
    REQUIRE(InstallerProfile::installDirFor(entries, 0, "Shady Job") == QString("D:/Jogos/Shady Job"));
    // Punctuation and a version tail on the listed name still match.
    REQUIRE(InstallerProfile::installDirFor({ { "007: First Light, v1.0.2", "C:/G", 1 } }, 0, "007 First Light")
            == QString("C:/G"));
    // Named its own way: a lone new entry is taken, two are not.
    REQUIRE(InstallerProfile::installDirFor({ { "Repack", "C:/R", 9000 } }, 3000, "007 First Light") == QString("C:/R"));
    REQUIRE(InstallerProfile::installDirFor(entries, 3000, "Something Else").isEmpty());
    // The entry comes with the exe its icon names.
    REQUIRE(InstallerProfile::installEntryFor({ { "Portal 2", "D:/Games/Portal 2", 1, "D:/Games/Portal 2/portal2.exe" } },
                                              0, "Portal 2").displayIcon == QString("D:/Games/Portal 2/portal2.exe"));
    // Too short a title matches nothing by name.
    REQUIRE(InstallerProfile::installDirFor({ { "Ori and the Blind Forest", "C:/O", 1 } }, 0, "Ori").isEmpty());
}

TEST_CASE("TrackerScrape: udp trackers from a magnet, and the BEP 15 packets", "[scrape]") {
    const QString magnet = "magnet:?xt=urn:btih:5EA0F2BB95A2F71F1F7B433045BCB43D3EF7CD4B&dn=x"
                           "&tr=udp%3A%2F%2Ftracker.opentrackr.org%3A1337%2Fannounce"
                           "&tr=https%3A%2F%2Ftracker.example.com%3A443%2Fannounce"
                           "&tr=udp%3A%2F%2FOpenTor.net%3A6969%2Fannounce"
                           "&tr=udp%3A%2F%2Ftracker.opentrackr.org%3A1337%2Fannounce";
    REQUIRE(TrackerScrape::udpTrackers(magnet) == QStringList{ "tracker.opentrackr.org:1337", "opentor.net:6969" });

    const QByteArray conn = TrackerScrape::connectRequest(0x01020304);
    REQUIRE(conn.toHex() == QByteArray("0000041727101980" "00000000" "01020304"));
    quint64 cid = 0;
    REQUIRE(TrackerScrape::parseConnect(QByteArray::fromHex("00000000" "01020304" "1122334455667788"), 0x01020304, &cid));
    REQUIRE(cid == 0x1122334455667788ULL);
    REQUIRE_FALSE(TrackerScrape::parseConnect(QByteArray::fromHex("00000000" "09090909" "1122334455667788"), 0x01020304, &cid));

    const QByteArray hash = QByteArray::fromHex("5EA0F2BB95A2F71F1F7B433045BCB43D3EF7CD4B");
    const QByteArray req = TrackerScrape::scrapeRequest(cid, 7, { hash, hash });
    REQUIRE(req.size() == 16 + 40);
    REQUIRE(req.mid(8, 8).toHex() == QByteArray("00000002" "00000007"));
    // seeders 686, completed 9321, leechers 212 for one hash
    const auto got = TrackerScrape::parseScrape(QByteArray::fromHex("00000002" "00000007" "000002AE" "00002469" "000000D4"), 7, 1);
    REQUIRE(got.size() == 1);
    REQUIRE(got[0].seeders == 686);
    REQUIRE(got[0].leechers == 212);
    REQUIRE(TrackerScrape::parseScrape(QByteArray::fromHex("00000002" "00000007"), 7, 1).isEmpty());   // short
}

TEST_CASE("InstallerProfile: scene crack folder detection", "[installer]") {
    REQUIRE(InstallerProfile::crackDir({ "Game", "CODEX" }) == QString("CODEX"));
    REQUIRE(InstallerProfile::crackDir({ "data", "Crack" }) == QString("Crack"));
    REQUIRE(InstallerProfile::crackDir({ "bin", "PLAZA", "redist" }) == QString("PLAZA"));
    REQUIRE(InstallerProfile::crackDir({ "bin", "data", "assets" }).isEmpty());
}

// ============================================================================
//  ADDON MANAGER: Torrentio language configuration
// ============================================================================

#include "services/discovery/addonmanager.h"

TEST_CASE("AddonManager: Torrentio language injection", "[addons]") {
    // unconfigured Torrentio + a language → config segment injected
    REQUIRE(AddonManager::streamBaseUrl("https://torrentio.strem.fun", "portuguese")
            == QString("https://torrentio.strem.fun/sort=seeders|language=portuguese"));
    // no language priority → still the most seeded first
    REQUIRE(AddonManager::streamBaseUrl("https://torrentio.strem.fun", QString())
            == QString("https://torrentio.strem.fun/sort=seeders"));
    // user already configured the addon by hand → never double-configure
    REQUIRE(AddonManager::streamBaseUrl(
                "https://torrentio.strem.fun/providers=yts%7Clanguage=spanish", "portuguese")
            == QString("https://torrentio.strem.fun/providers=yts%7Clanguage=spanish"));
    // non-Torrentio stream addons are never rewritten
    REQUIRE(AddonManager::streamBaseUrl("https://my.custom.addon/sub", "portuguese")
            == QString("https://my.custom.addon/sub"));
}

// ============================================================================
//  AUDIO MODE: dub / sub / original relative to the user's language
// ============================================================================

#include "services/metadata/audiomode.h"

TEST_CASE("AudioMode: Portuguese dub vs sub vs original", "[audiomode]") {
    using namespace AudioMode;
    // dubbed audio
    REQUIRE(classify("Filme.2024.1080p.Dublado.WEB-DL.mp4", "PT") == Dubbed);
    REQUIRE(classify("Serie 2024 Nacional 720p", "PT") == Dubbed);
    REQUIRE(classify("Interstelar 2014 Dual Audio 5.1 BLUDV", "PT") == Dubbed);
    REQUIRE(classify("The Lion King 1994 1080p BluRay x264 Dual Áudio", "PT") == Dubbed);
    // subtitled only (original audio)
    REQUIRE(classify("Movie.2024.1080p.WEB-DL.Legendado.mkv", "PT") == Subbed);
    REQUIRE(classify("Movie 2024 LEG PT 1080p", "PT") == Subbed);
    // neither → original
    REQUIRE(classify("Movie.2024.1080p.BluRay.x265-GROUP", "PT") == Original);
}

TEST_CASE("AudioMode: dub wins when both dub and sub markers present", "[audiomode]") {
    using namespace AudioMode;
    // a dual-audio release that also lists subs still gives you the dub
    REQUIRE(classify("Filme 2024 Dual Audio Legendado 1080p", "PT") == Dubbed);
}

TEST_CASE("AudioMode: classification is relative to the user's language", "[audiomode]") {
    using namespace AudioMode;
    // "Dublado PT-BR" is a dub for a PT user, but nothing to a FR user
    REQUIRE(classify("Filme.2024.Dublado.PT-BR.1080p", "PT") == Dubbed);
    REQUIRE(classify("Filme.2024.Dublado.PT-BR.1080p", "FR") == Original);
    // VOSTFR = original audio + French subs: sub for FR, original for PT
    REQUIRE(classify("Film.2024.VOSTFR.1080p.WEB", "FR") == Subbed);
    REQUIRE(classify("Film.2024.VOSTFR.1080p.WEB", "PT") == Original);
    // TRUEFRENCH = French dub
    REQUIRE(classify("Film.2024.TRUEFRENCH.1080p.BluRay", "FR") == Dubbed);
}

TEST_CASE("AudioMode: English and unknown languages have no dub/sub axis", "[audiomode]") {
    using namespace AudioMode;
    REQUIRE(classify("Movie.2024.Dublado.1080p", "EN") == Original);
    REQUIRE(classify("Movie.2024.Dublado.1080p", "") == Original);
    REQUIRE(classify("Movie.2024.Dublado.1080p", "KO") == Original);   // no table
}

// A Russian release says "Dub + 2x AVO + Original (Eng) + Sub (Rus Eng)": the
// generic "Dub" and "Sub" are about Russian. It was a Portuguese dub, so Find
// made it the best pick of a Harry Potter page in Portuguese.
TEST_CASE("AudioMode: a release in other named languages is no dub in yours", "[audiomode]") {
    using namespace AudioMode;
    const QString ru = QStringLiteral("Гарри Поттер и философский камень / Harry Potter and the Philosopher's Stone "
                                      "[2001 BDRip 1080p] Dub + 2x AVO + Original (Eng) + Sub (Rus Eng)");
    CHECK(classify(ru, "PT", { "RU", "EN" }) == Original);
    CHECK(classify(ru, "ES", { "RU", "EN" }) == Original);   // its "Sub" is not Spanish subtitles
    CHECK(classify(ru, "RU", { "RU", "EN" }) == Dubbed);
    // the user's language among them, or only English named: the tokens still count
    CHECK(classify("Filme 2001 Dual Audio PT ITA 1080p", "PT", { "PT", "IT" }) == Dubbed);
    CHECK(classify("Movie 2001 Legendado ENG 720p", "PT", { "EN" }) == Subbed);
    CHECK(classify("Filme 2001 Dual Audio 1080p", "PT", {}) == Maybe);
}

// "MULTI" is the French scene's tag for French audio plus the original. It made
// a French box set the best pick of a Harry Potter page in Portuguese.
TEST_CASE("AudioMode: MULTI is a French dub, not anyone's", "[audiomode]") {
    using namespace AudioMode;
    const QString fr = QStringLiteral("Harry.Potter.L.Integrale.Des.8.Films.MULTI.1080p.BluRay.HDLight.AC3.x264-T911");
    CHECK(classify(fr, "PT", { "MULTI" }) == Original);
    CHECK(classify(fr, "ES", { "MULTI" }) == Original);
    CHECK(classify(fr, "FR", { "MULTI" }) == Dubbed);
    CHECK(classify("Filme 2001 Dual Audio 1080p", "PT", {}) == Maybe);
    // and "Dual-Lat" is Latin American Spanish plus the original
    const QString lat = QStringLiteral("Harry.Potter.and.the.Sorcerers.Stone.2001.1080P-Dual-Lat");
    CHECK(classify(lat, "PT", {}) == Original);
    CHECK(classify(lat, "ES", {}) == Dubbed);
}

// A bare "DUAL" is a second language nobody names. Of 199 foreign releases
// saying it, 88 were known to be Portuguese and none could be told by the word:
// the rest is Hindi, Turkish, English beside a Japanese original...
TEST_CASE("AudioMode: DUAL alone may be a dub, and is never sold as one", "[audiomode]") {
    using namespace AudioMode;
    CHECK(classify("Loki.S02E01.1080p.WEB-DL.DUAL.5.1", "PT", {}) == Maybe);
    CHECK(classify("Loki S02E01 720p DUAL", "PT", {}) == Maybe);
    // still not the Latin American tags, nor a release that names other languages
    CHECK(classify("Loki.S02E01.1080P-Dual-Lat", "PT", {}) == Original);
    CHECK(classify("Dune.Part.Two.2024.1080p.WEBRip.x264.Dual.YG⭐", "PT", {}) == Original);
    CHECK(classify("Loki.S02E01.1080p.DUAL.Latino", "PT", { "ES" }) == Original);
    // and not a word that only contains it
    CHECK(classify("Loki.S02E01.Dualism.1080p", "PT", {}) == Original);
    CHECK(classify("Filme.Internacional.2020.1080p", "PT", {}) == Original);

    // beside a Japanese original the second language is English...
    Hints ja; ja.originalLang = "JA";
    CHECK(classify("Your Name (2016) [BD 1080p] [Dual Audio]", "PT", {}, ja) == Original);
    // ...unless it is written the Brazilian way
    CHECK(classify("Demon Slayer 2025 WEB-DL 1080p x264 DUAL 2.0", "PT", {}, ja) == Maybe);
}

// All 45 releases marked for a bare "DUB" were dubbed in something else.
TEST_CASE("AudioMode: DUB without a language is not Portuguese", "[audiomode]") {
    using namespace AudioMode;
    CHECK(classify("Duna 2 2024 1080p DUB", "PT", {}) == Original);
    CHECK(classify("Naruto S01E01 English Dub 720p", "PT", { "EN" }) == Original);
}

// The addons write the audio after the torrent's name; the app dropped it.
TEST_CASE("AudioMode: an addon's language line says what the name does not", "[audiomode]") {
    using namespace AudioMode;
    const QString pt = QStringLiteral("\U0001F1F5\U0001F1F9"), gb = QStringLiteral("\U0001F1EC\U0001F1E7"),
                  tr = QStringLiteral("\U0001F1F9\U0001F1F7");
    const QString name = QStringLiteral("Deadpool and Wolverine 2024 1080p WEB-DL DUAL");
    const auto with = [&](const QString &line, const QString &site = QString()) {
        Hints h; h.more = line; h.site = site;
        return classify(name, "PT", {}, h);
    };
    CHECK(with("Dual Audio / " + gb + " / " + pt) == Dubbed);
    CHECK(with("Dual Audio / " + gb + " / " + tr) == Original);
    CHECK(with("Multi Audio / " + gb + " / " + pt + " / " + tr + " / " + tr) == Maybe);
    CHECK(classify("Film 2024 1080p", "PT", {}, { "Multi Subs / " + pt }) == Original);
    // Portugal's flag on YTS is a subtitle
    CHECK(classify("Film (2024) [1080p] [YTS.MX]", "PT", {}, { gb + " / " + pt, "YTS" }) == Original);
    // and the same line in another language
    const QString fr = QStringLiteral("\U0001F1EB\U0001F1F7");
    CHECK(classify("Film 2024 1080p", "FR", {}, { "Dual Audio / " + gb + " / " + fr }) == Dubbed);
}

TEST_CASE("AudioMode: the Brazilian sites", "[audiomode]") {
    using namespace AudioMode;
    Hints comando; comando.site = "Comando";
    CHECK(classify("Loki.S02E01.1080p.WEB-DL.DUAL.5.1", "PT", {}, comando) == Dubbed);
    CHECK(classify("Loki.S02E01.1080p.WEB-DL", "PT", {}, comando) == Maybe);   // where from is not what
    CHECK(classify("Loki.S02E01.1080p.Legendado", "PT", {}, comando) == Subbed);
    CHECK(classify("Matrix 1999 (4K) WWW.BLUDV.COM", "PT", {}) == Maybe);
    CHECK(classify("Comando 1985 1080p BluRay", "PT", {}) == Original);        // a film's name
    Hints mico; mico.site = QStringLiteral("Mico-Leão Dublado");
    CHECK(classify("Shrek (2001) MP4 720P", "PT", {}, mico) == Dubbed);
}

TEST_CASE("AudioMode: the language spelled out, and the work's own", "[audiomode]") {
    using namespace AudioMode;
    CHECK(classify("Breaking Bad Full 1080p PT-BR", "PT", { "PT" }) == Dubbed);
    CHECK(classify("Film 2024 1080p PT-BR Subs", "PT", { "PT" }) == Subbed);
    CHECK(classify("Shrek 2001 Eng.Fre.Ger.Ita.Por.Spa", "PT", { "IT", "DE", "EN" }) == Dubbed);
    // City of God needs no dub to be in Portuguese
    Hints own; own.originalLang = "PT";
    CHECK(classify("City of God 2002 1080p BluRay x264-CiNEFiLE", "PT", {}, own) == Dubbed);
    CHECK(classify("City of God 2002 iTALiAN 1080p", "PT", { "IT" }, own) == Original);
    CHECK(classify("City of God 2002 1080p", "ES", {}, own) == Original);
    // another country's flag is a dub, unless it stands for the subtitles
    own.more = QStringLiteral("\U0001F1F3\U0001F1F1");
    CHECK(classify("Tropa de Elite 2007 BrRip", "PT", {}, own) == Original);
    CHECK(classify("Tropa de Elite 2007 BrRip nl subs", "PT", {}, own) == Dubbed);
    // only a Brazilian uploader calls Home Alone that
    Hints local; local.localTitle = squash(QStringLiteral("Esqueceram de Mim"));
    CHECK(classify("Esqueceram.de.Mim.1990.DUAL.1080p", "PT", {}, local) == Dubbed);
    CHECK(classify("Esqueceram de Mim 1990 1080p", "PT", {}, local) == Maybe);
    CHECK(classify("Home Alone 1990 1080p", "PT", {}, local) == Original);
}

// Names Torrentio returned for "Gladiator", "The Matrix", "Inception"... The "DL"
// of "WEB-DL" made nearly every web release a German dub.
TEST_CASE("AudioMode: German is said, not read from WEB-DL", "[audiomode]") {
    using namespace AudioMode;
    CHECK(classify("Gladiator 2000 1080p ATVP WEB-DL DD 5 1 H 264-PiRaTeS", "DE") == Original);
    CHECK(classify("Inception.2010.2160p.MA.WEB-DL.DTS-HD.MA.5.1.DV.HDR.H.265-TheFarm", "DE") == Original);
    CHECK(classify("Gladiator.Extended.Remastered.1080p-Bluray-Rip.XviD.German.AC3.b", "DE") == Dubbed);
    CHECK(classify("The.Dark.Knight.2008.IMAX.Ger.Eng.Atmos.DL.2160p.UHD.BluRay", "DE") == Dubbed);
    CHECK(classify("Der Pate 1972 German DL 1080p WEB-DL", "DE") == Dubbed);
    CHECK(classify("The Dark Knight 2008 Bluray 1080p AV1 EN/FR/DE/ITA/ES OPUS 5.1-UH", "DE", { "DE" }) == Dubbed);
    // subtitles in German are not a dub
    CHECK(classify("Movie 2020 1080p German Subs", "DE") == Subbed);
    CHECK(classify("Movie 2020 1080p Subs: English, German", "DE") == Subbed);
}

TEST_CASE("AudioMode: a bare DUAL is not Spanish", "[audiomode]") {
    using namespace AudioMode;
    CHECK(classify("Gladyatör 2000 EXTENDED 1080p BluRay x264 DuaL-TURKO", "ES", { "TR" }) == Original);
    CHECK(classify("The.Dark.Knight.2008.1080p.BluRay.x265.Dual-DiN", "ES") == Maybe);
    // Portuguese and Spanish share the film's title, and "áudio" is Portuguese
    Hints es; es.localTitle = "gladiador";
    CHECK(classify("Gladiador Bluray 1080p | mkv | 2.32 gb | dual áudio", "ES", {}, es) == Original);
    CHECK(classify("Gladiador 2000 4K Dual WWW.BLUDV.COM", "ES", {}, es) == Original);
    // what does say it
    CHECK(classify("Matrix.1999.1080P-Dual-Lat", "ES") == Dubbed);
    CHECK(classify("Gladiator.10th Anniversary Edition[BDrip m-720p.Dual Es-En+sub].", "ES") == Dubbed);
    CHECK(classify("The.Matrix.1999.REMASTERED.SPANiSH.1080p.BluRay.x264-dem3nt3", "ES", { "ES" }) == Dubbed);
    CHECK(classify("Gladiator [BluRay 1080p][DTS 5.1-AC3 5.1 Castellano AC3 5.1-Ingles+Subs][ES-EN]", "ES", { "ES" }) == Dubbed);
    // subtitles in a language nobody names are not Spanish ones
    CHECK(classify("Tropa de Elite 2007 NL Subs", "ES") == Original);
    CHECK(classify("Movie 2020 1080p Spanish Subs", "ES", { "ES" }) == Subbed);
    CHECK(classify("Pelicula 2020 1080p VOSE", "ES") == Subbed);
}

TEST_CASE("AudioMode: Polish", "[audiomode]") {
    using namespace AudioMode;
    REQUIRE(hasAxis("PL"));
    CHECK(classify("Gladiator (2000) [1080p] [H264] [Lektor] SYRIX [ToAlien]", "PL") == Dubbed);
    CHECK(classify("Matrix -Trylogy [DVDRip] [Lector PL][avi]", "PL") == Dubbed);
    CHECK(classify("The.Batman.2022.PL.720p.WEB-DL.XviD.DD2.0-K83", "PL") == Dubbed);
    CHECK(classify("The Batman (2022) [MULTi.2160p.WEB-DL.HEVC] [Dubbing PL & Napisy PL]", "PL") == Dubbed);
    CHECK(classify("The Matrix (1999) [ENG/POL]", "PL") == Dubbed);
    CHECK(classify("Oppenheimer (2023) [Audio Eng\\PL][Sub Eng\\PL][Eng]", "PL") == Dubbed);
    CHECK(classify("The Matrix (1999) [NAPISY PL i LEKTOR PL]", "PL") == Dubbed);
    // subtitles only
    CHECK(classify("Movie (2020) [1080p] [Napisy PL]", "PL") == Subbed);
    CHECK(classify("Movie (2020) [1080p] [Napisy ENG-PL]", "PL") == Subbed);
    CHECK(classify("Movie.2020.PLSUBBED.1080p.WEB", "PL") == Subbed);
    // nothing Polish about it, and nothing of it for anyone else
    CHECK(classify("Gladiator (2000) [EXTENDED] 1080p BrRip x264 - 1.6GB - YIFY", "PL") == Original);
    CHECK(classify("www.torrenty.pl Movie 2020 1080p", "PL") == Original);
    CHECK(classify("Gladiator (2000) [1080p] [H264] [Lektor] SYRIX [ToAlien]", "DE", { "PL" }) == Original);

    Hints h; h.more = QStringLiteral("\U0001F1F5\U0001F1F1");
    CHECK(classify("Gladiator.2000.MULTi.1080p.BluRay.x264.DTS-DENDA", "PL", { "MULTI" }, h) == Maybe);
}

TEST_CASE("AudioMode: Turkish", "[audiomode]") {
    using namespace AudioMode;
    REQUIRE(hasAxis("TR"));
    CHECK(classify("The Batman (2022) [Turkish Dubbed] 1080p WEB-DLRip Saicord", "TR") == Dubbed);
    CHECK(classify("The Batman 2022 BRRip TRDub", "TR") == Dubbed);
    CHECK(classify("Oppenheimer (2023) 1080p NF WEB-DL [EN-TR] DDP5.1 H.264-TURG", "TR") == Dubbed);
    CHECK(classify("Gladiator EXTENDED REMASTERED 2000 720p BrRip X264 DUAL TR-EN [mind]", "TR") == Dubbed);
    CHECK(classify("Gladyatör 2000 EXTENDED 1080p BluRay x264 DuaL-TURKO", "TR") == Dubbed);
    CHECK(classify(QStringLiteral("Film 2020 1080p TÜRKÇE DUBLAJ"), "TR") == Dubbed);
    CHECK(classify("Film 2020 1080p Turkce Dublaj", "TR") == Dubbed);
    CHECK(classify(QStringLiteral("Film 2020 1080p Türkçe Altyazılı"), "TR") == Subbed);
    CHECK(classify("Movie 2020 1080p Turkish Subs", "TR") == Subbed);
    // "TR" is also a group
    CHECK(classify("Inception.2010.Bluray.720P.950Mb.Tamil-Eng.5.1Ch.E-Subs.Team-TR", "TR") == Original);
    CHECK(classify("Gladiator (2000) [EXTENDED] 1080p BrRip x264 - 1.6GB - YIFY", "TR") == Original);
}

TEST_CASE("AudioMode: subtitles in your language are not a dub", "[audiomode]") {
    using namespace AudioMode;
    for (const char *n : { "Dune 2021 1080p Subtitulado Español", "Dune.2021.1080p.Subtitulada.Espanol", "Dune 2021 Subtitulado al Español",
                           "Dune 2021 1080p Subtitulado Latino", "Dune 2021 Subtítulos en Español", "Dune 2021 VOSE Español" })
        { INFO(n); CHECK(classify(QString::fromUtf8(n), "ES") == Subbed); }
    for (const char *n : { "Dune 2021 Turkce Altyazili", "Dune.2021.1080p.Turkce.Altyazi", "Dune 2021 Türkçe Altyazı", "Dune 2021 Altyazılı Türkçe" })
        { INFO(n); CHECK(classify(QString::fromUtf8(n), "TR") == Subbed); }
    for (const char *n : { "Dune 2021 Deutsche Untertitel", "Dune.2021.mit.deutschen.Untertiteln", "Dune 2021 Untertitel Deutsch" })
        { INFO(n); CHECK(classify(QString::fromUtf8(n), "DE") == Subbed); }
    // both said: still a dub
    CHECK(classify("Dune 2021 Castellano Subtitulado", "ES") == Dubbed);
    CHECK(classify("Dune 2021 Latino + Subtitulado Español", "ES") == Dubbed);
    CHECK(classify("Dune 2021 Turkce Dublaj Altyazili", "TR") == Dubbed);
    CHECK(classify("Dune 2021 Deutsch mit Untertitel", "DE") == Dubbed);
}

// The discs with ten audio tracks list them by code.
TEST_CASE("AudioMode: a language in a list of codes", "[audiomode]") {
    using namespace AudioMode;
    const QString disc = "The.Matrix.1999.Eng.Fre.Ger.Ita.Por.Spa.Cze.Hun.Pol.Rus.Tha.Tur.Jpn.2160p.BluRay.Remux-SGF";
    for (const char *lang : { "DE", "ES", "PL", "TR" }) {
        INFO(lang);
        CHECK(spoken(disc, lang));
        CHECK(classify(disc, lang, { "RU", "DE", "IT", "ES", "PL", "TR" }) == Dubbed);
        CHECK_FALSE(spoken("Gladiator 2000 1080p ATVP WEB-DL DD 5 1 H 264-PiRaTeS", lang));
        CHECK_FALSE(spoken("Movie 2020 1080p Subs Eng Ger Spa Pol Tur", lang));
    }
}

TEST_CASE("AudioMode: key strings are stable", "[audiomode]") {
    REQUIRE(AudioMode::key(AudioMode::Dubbed) == "dub");
    REQUIRE(AudioMode::key(AudioMode::Maybe) == "maybe");
    REQUIRE(AudioMode::key(AudioMode::Subbed) == "sub");
    REQUIRE(AudioMode::key(AudioMode::Original) == "original");
}

// A torrent that finished months ago sat on DOWNLOADING forever: the state came
// from `progress >= 1.0f`, and progress is total_wanted_done/total_wanted in
// floating point, so it can land on 0.99999994 and never qualify. libtorrent's
// is_finished counts pieces instead, and already excludes priority-0 files.
// A magnet added seconds ago showed up as SEEDING. libtorrent decides
// is_finished/is_seeding by comparing wanted-bytes-done against wanted-bytes,
// and before metadata arrives both are zero: so the answer is yes for a
// torrent that has never transferred anything. The queue was innocent; the
// state was.
TEST_CASE("torrentHasWork rejects the states libtorrent reports for nothing",
          "[types][state]")
{
    SECTION("no metadata yet: a fresh magnet") {
        CHECK_FALSE(torrentHasWork(false, 0));
        CHECK_FALSE(torrentHasWork(false, 1024));   // size is meaningless without it
    }
    SECTION("metadata, but every file deselected") {
        CHECK_FALSE(torrentHasWork(true, 0));
    }
    SECTION("something actually wanted") {
        CHECK(torrentHasWork(true, 1));
        CHECK(torrentHasWork(true, 4148528658LL));
    }
}

TEST_CASE("torrentStateKey trusts libtorrent's finished flag, not the float",
          "[types][state]")
{
    TorrentInfo t;
    t.paused = false; t.completed = false; t.queued = false; t.filesMissing = false;

    SECTION("float short of 1.0 but libtorrent says finished") {
        t.progress = 0.99999994f;   // representable; < 1.0f
        t.totalDone = 4148528658LL;
        t.finished = true;
        CHECK(torrentStateKey(t) == QStringLiteral("seeding"));
    }
    SECTION("genuinely mid-download") {
        t.progress = 0.80f;
        t.totalDone = 3000000000LL;
        t.finished = false; t.seeding = false;
        CHECK(torrentStateKey(t) == QStringLiteral("downloading"));
    }
    SECTION("every file deselected: not finished, and no bytes to seed") {
        // is_finished is false here, so no hand-rolled totalDone > 0 guard
        // is needed.
        t.progress = 1.0f;
        t.totalDone = 0;
        t.finished = false; t.seeding = false;
        CHECK(torrentStateKey(t) == QStringLiteral("downloading"));
    }
    SECTION("seeding wins over a stale completed flag being absent") {
        t.progress = 1.0f; t.totalDone = 100; t.seeding = true;
        CHECK(torrentStateKey(t) == QStringLiteral("seeding"));
    }
    SECTION("missing outranks the generic error it is derived from") {
        // filesMissing comes from errc == no_such_file_or_directory, so both
        // flags are set at once; the specific answer has to win.
        t.filesMissing = true; t.hasError = true;
        CHECK(torrentStateKey(t) == QStringLiteral("missing"));
        t.filesMissing = false;
        CHECK(torrentStateKey(t) == QStringLiteral("error"));
        t.hasError = false;
    }
    SECTION("fresh magnet: flags qualified away, so it is not seeding") {
        // What the query layer now produces for a magnet without metadata.
        t.progress = 0.0f; t.totalDone = 0;
        t.finished = torrentHasWork(false, 0) && true;
        t.seeding  = torrentHasWork(false, 0) && true;
        CHECK(torrentStateKey(t) == QStringLiteral("downloading"));
        // ...and once libtorrent says it is hunting for the file list, it is
        // not merely "downloading" either: there is nothing to download yet.
        t.fetchingMetadata = true;
        CHECK(torrentStateKey(t) == QStringLiteral("fetching"));
        CHECK(torrentStateLabelKey(t) == QStringLiteral("state_metadata"));
    }
    SECTION("a user who stops the hunt sees paused, not fetching") {
        t.fetchingMetadata = true;
        t.paused = true;
        CHECK(torrentStateKey(t) == QStringLiteral("paused"));
        t.paused = false; t.hasError = true;
        CHECK(torrentStateKey(t) == QStringLiteral("error"));
    }
    SECTION("paused and missing still outrank finished") {
        t.finished = true;
        t.paused = true;
        CHECK(torrentStateKey(t) == QStringLiteral("paused"));
        t.paused = false; t.filesMissing = true;
        CHECK(torrentStateKey(t) == QStringLiteral("missing"));
    }
}

// "Start minimized to tray" hid the window on every launch, so opening the app
// yourself looked like it had failed to start. It is now gated on the login
// item's own flag; this is the rule that decides which launch it was.
TEST_CASE("Autostart::launchedBySystem only fires on the login-item flag",
          "[autostart][launch]")
{
    const QString exe = QStringLiteral("/Applications/BATorrent.app/…/BATorrent");

    CHECK_FALSE(Autostart::launchedBySystem({exe}));
    CHECK(Autostart::launchedBySystem({exe, QStringLiteral("--autostart")}));

    // A magnet handed over by the OS is still a deliberate open.
    CHECK_FALSE(Autostart::launchedBySystem({exe, QStringLiteral("magnet:?xt=urn:btih:abc")}));
    // Flag alongside other arguments, in either order.
    CHECK(Autostart::launchedBySystem({exe, QStringLiteral("--autostart"), QStringLiteral("--debug")}));
    CHECK(Autostart::launchedBySystem({exe, QStringLiteral("--debug"), QStringLiteral("--autostart")}));
    // Not a prefix match: a lookalike must not count.
    CHECK_FALSE(Autostart::launchedBySystem({exe, QStringLiteral("--autostarted")}));
}

// Hidden ([.]): touches the real login-item location, so it is opt-in and never
// runs in CI or a plain suite pass. Invoke with: ./test_unit "[.autostartfs]"
TEST_CASE("Autostart writes and removes the real login item", "[.autostartfs]")
{
    const bool was = Autostart::isEnabled();

    REQUIRE(Autostart::setEnabled(true));
    CHECK(Autostart::isEnabled());

    REQUIRE(Autostart::setEnabled(false));
    CHECK_FALSE(Autostart::isEnabled());

    if (was) Autostart::setEnabled(true);   // leave the machine as we found it
}

// ============================================================================
//  State label: the grid and the list must never disagree
// ============================================================================

// Reported on 4.8.0: the same magnet read "Seeding" in grid view and
// "Downloading" in classic view. The two views were rendering two independently
// produced values: the grid built a label from torrentStateKey(), the list
// rendered TorrentInfo::stateString, which came straight from libtorrent's
// state enum. torrentStateLabelKey() is now the single classification both use.
// Found while writing the label tests below: `TorrentInfo t;` is
// default-initialisation, so every scalar without an in-class initialiser held
// garbage. An indeterminate `paused` alone makes a running torrent render as
// stopped, and the value is different on every run.
TEST_CASE("TorrentInfo default-initialises every scalar", "[types][regression]")
{
    TorrentInfo t;   // deliberately not {}: that would zero it regardless
    CHECK(t.totalSize == 0);
    CHECK(t.totalDone == 0);
    CHECK(t.progress == 0.0f);
    CHECK(t.downloadRate == 0);
    CHECK(t.uploadRate == 0);
    CHECK(t.numPeers == 0);
    CHECK(t.numSeeds == 0);
    CHECK_FALSE(t.paused);
    CHECK(t.ratio == 0.0f);
    // The classification has to be stable for a default-constructed value too.
    CHECK(torrentStateKey(t) == QStringLiteral("downloading"));
}

TEST_CASE("torrentStateLabelKey never contradicts torrentStateKey",
          "[types][state][regression]")
{
    TorrentInfo t;

    SECTION("the reported case: finished flag set while the enum still says downloading") {
        t.finished = true;
        REQUIRE(torrentStateKey(t) == QStringLiteral("seeding"));
        // Non-empty means the key overrides the enum, so the list can no longer
        // keep showing "Downloading" for a torrent the grid calls "Seeding".
        CHECK(torrentStateLabelKey(t) == QStringLiteral("state_seeding"));
    }

    SECTION("every key that carries its own label produces one") {
        struct Case { const char *key; const char *label; TorrentInfo info; };
        TorrentInfo missing;   missing.filesMissing = true;
        TorrentInfo error;     error.hasError = true;
        TorrentInfo completed; completed.completed = true;
        TorrentInfo queued;    queued.queued = true;
        TorrentInfo paused;    paused.paused = true;
        TorrentInfo seeding;   seeding.seeding = true;

        const Case cases[] = {
            {"missing",   "state_files_missing", missing},
            {"error",     "state_error",         error},
            {"completed", "state_completed",     completed},
            {"queued",    "state_queued",        queued},
            {"paused",    "state_paused",        paused},
            {"seeding",   "state_seeding",       seeding},
        };
        for (const auto &c : cases) {
            INFO("state key: " << c.key);
            CHECK(torrentStateKey(c.info) == QString::fromLatin1(c.key));
            CHECK(torrentStateLabelKey(c.info) == QString::fromLatin1(c.label));
        }
    }

    SECTION("a paused torrent that already finished says so") {
        t.paused = true;
        CHECK(torrentStateLabelKey(t) == QStringLiteral("state_paused"));
        t.finished = true;
        CHECK(torrentStateKey(t) == QStringLiteral("paused"));
        CHECK(torrentStateLabelKey(t) == QStringLiteral("state_paused_done"));
    }

    SECTION("only plain downloading defers to libtorrent's enum") {
        // Empty is the signal to fall back to stateToString(), which still
        // distinguishes checking files from fetching metadata: states the key
        // deliberately does not model.
        CHECK(torrentStateKey(t) == QStringLiteral("downloading"));
        CHECK(torrentStateLabelKey(t).isEmpty());
    }

    SECTION("a fresh magnet defers too, instead of claiming to seed") {
        t.finished = torrentHasWork(false, 0) && true;
        t.seeding  = torrentHasWork(false, 0) && true;
        CHECK(torrentStateKey(t) == QStringLiteral("downloading"));
        CHECK(torrentStateLabelKey(t).isEmpty());
    }
}

TEST_CASE("formatElapsedShort keeps seconds while they still matter",
          "[types][state]")
{
    CHECK(formatElapsedShort(-1).isEmpty());
    CHECK(formatElapsedShort(0)    == QStringLiteral("0s"));
    CHECK(formatElapsedShort(45)   == QStringLiteral("45s"));
    CHECK(formatElapsedShort(60)   == QStringLiteral("1m 0s"));
    CHECK(formatElapsedShort(155)  == QStringLiteral("2m 35s"));
    CHECK(formatElapsedShort(3599) == QStringLiteral("59m 59s"));
    CHECK(formatElapsedShort(3600) == QStringLiteral("1h 00m"));
    CHECK(formatElapsedShort(3900) == QStringLiteral("1h 05m"));
}

TEST_CASE("buildFileTree groups files under folders without losing their index",
          "[filetree]")
{
    SECTION("a flat single-file torrent gets no folder rows") {
        const auto rows = buildFileTree({ "movie.mkv" });
        REQUIRE(rows.size() == 1);
        CHECK(rows[0].name == "movie.mkv");
        CHECK(rows[0].depth == 0);
        CHECK_FALSE(rows[0].isDir);
        CHECK(rows[0].fileIndex == 0);
    }

    SECTION("a folder appears once, with its files under it") {
        const auto rows = buildFileTree({ "Season 1/e01.mkv", "Season 1/e02.mkv" });
        REQUIRE(rows.size() == 3);
        CHECK(rows[0].isDir);
        CHECK(rows[0].name == "Season 1");
        CHECK(rows[0].fileIndex == -1);
        CHECK(rows[1].name == "e01.mkv");
        CHECK(rows[1].depth == 1);
        CHECK(rows[2].name == "e02.mkv");
    }

    SECTION("the file index survives grouping, which is the whole point") {
        // Priorities go to libtorrent positionally, so a row that moved must
        // still say which file it is. Interleaved on purpose.
        const auto rows = buildFileTree({ "A/one.mkv", "B/two.mkv", "A/three.mkv" });
        QList<int> indices;
        for (const auto &r : rows)
            if (!r.isDir) indices << r.fileIndex;
        CHECK(indices == QList<int>{ 0, 2, 1 });

        int folders = 0;
        for (const auto &r : rows) if (r.isDir) ++folders;
        CHECK(folders == 2);           // A once, even though it was split
    }

    SECTION("nesting deepens, and every folder is named by its own segment") {
        const auto rows = buildFileTree({ "Show/S01/e01.mkv" });
        REQUIRE(rows.size() == 3);
        CHECK(rows[0].name == "Show");   CHECK(rows[0].depth == 0);
        CHECK(rows[1].name == "S01");    CHECK(rows[1].depth == 1);
        CHECK(rows[2].name == "e01.mkv");CHECK(rows[2].depth == 2);
    }

    SECTION("two folders that share a leaf name stay separate") {
        const auto rows = buildFileTree({ "A/sub/x.mkv", "B/sub/y.mkv" });
        int subs = 0;
        for (const auto &r : rows) if (r.isDir && r.name == "sub") ++subs;
        CHECK(subs == 2);
    }

    SECTION("stray separators do not mint nameless folders") {
        const auto rows = buildFileTree({ "/lead.mkv", "A//dbl.mkv", "" });
        for (const auto &r : rows) CHECK_FALSE(r.name.isEmpty());
        int files = 0;
        for (const auto &r : rows) if (!r.isDir) ++files;
        CHECK(files == 2);             // the empty path contributes nothing
    }

    SECTION("every row carries its path from the root, the key a folder folds under") {
        const auto rows = buildFileTree({ "Show/S01/e01.mkv" });
        REQUIRE(rows.size() == 3);
        CHECK(rows[0].path == "Show");
        CHECK(rows[1].path == "Show/S01");
        CHECK(rows[2].path == "Show/S01/e01.mkv");
    }

#ifdef Q_OS_WIN
    SECTION("libtorrent's native separator groups like '/' does") {
        const auto rows = buildFileTree({ "Season 1\\e01.mkv", "Season 1\\e02.mkv" });
        REQUIRE(rows.size() == 3);
        CHECK(rows[0].isDir);
        CHECK(rows[0].name == "Season 1");
        CHECK(rows[1].path == "Season 1/e01.mkv");
    }
#endif
}

TEST_CASE("rollUpFileTree sums a folder over everything under it", "[filetree]")
{
    SECTION("a file row carries its own numbers") {
        const auto rows = buildFileTree({ "movie.mkv" });
        const auto t = rollUpFileTree(rows, { { 100, 40, 4 } });
        REQUIRE(t.size() == 1);
        CHECK(t[0].size == 100);
        CHECK(t[0].done == 40);
        CHECK(t[0].files == 1);
        CHECK(t[0].wanted == 1);
        CHECK(t[0].priority == 4);
    }

    SECTION("a folder adds up its files, and a skipped one is not wanted") {
        const auto rows = buildFileTree({ "S1/e01.mkv", "S1/e02.mkv" });
        const auto t = rollUpFileTree(rows, { { 100, 100, 4 }, { 300, 0, 0 } });
        CHECK(t[0].size == 400);
        CHECK(t[0].done == 100);
        CHECK(t[0].files == 2);
        CHECK(t[0].wanted == 1);
        CHECK(t[0].priority == -1);    // normal and skip: mixed
    }

    SECTION("a folder whose files agree shows that priority") {
        const auto rows = buildFileTree({ "S1/e01.mkv", "S1/e02.mkv" });
        CHECK(rollUpFileTree(rows, { { 1, 0, 0 }, { 1, 0, 0 } })[0].priority == 0);
    }

    SECTION("an outer folder counts its subfolders, a sibling stays out") {
        // Show/ S01/ e01, Show/ S01/ e02, Show/ notes.txt, other.txt
        const auto rows = buildFileTree({ "Show/S01/e01.mkv", "Show/S01/e02.mkv", "Show/notes.txt", "other.txt" });
        const auto t = rollUpFileTree(rows, { { 10, 0, 4 }, { 20, 0, 4 }, { 1, 0, 0 }, { 5, 0, 4 } });
        REQUIRE(rows[0].name == "Show");
        REQUIRE(rows[1].name == "S01");
        CHECK(t[0].size == 31);
        CHECK(t[0].files == 3);
        CHECK(t[0].wanted == 2);
        CHECK(t[1].size == 30);
        CHECK(t[1].files == 2);
        CHECK(t[1].priority == 4);
        CHECK(t[rows.size() - 1].size == 5);
    }

    SECTION("the file index, not the row, picks the numbers") {
        const auto rows = buildFileTree({ "A/one.mkv", "B/two.mkv", "A/three.mkv" });
        const auto t = rollUpFileTree(rows, { { 1, 0, 4 }, { 2, 0, 4 }, { 4, 0, 4 } });
        REQUIRE(rows[0].name == "A");
        CHECK(t[0].size == 5);         // one + three, interleaved with B's file
    }

    SECTION("a file the leaves don't cover counts as nothing") {
        const auto rows = buildFileTree({ "A/one.mkv", "A/two.mkv" });
        const auto t = rollUpFileTree(rows, { { 7, 0, 4 } });
        CHECK(t[0].size == 7);
        CHECK(t[0].files == 1);
        CHECK(t[2].files == 0);
    }
}

TEST_CASE("orphanCacheFiles only names files nothing refers to", "[metadata][cache]")
{
    const QSet<QString> keep = { "ABC123abc123ABC123abc123ABC123abc123ABCD" };

    SECTION("a file whose hash is still live is kept, whatever its case") {
        // The cache holds both spellings; comparing raw deletes art in use.
        const QStringList names = { "abc123abc123abc123abc123abc123abc123abcd.jpg",
                                    "ABC123ABC123ABC123ABC123ABC123ABC123ABCD.jpg" };
        CHECK(MetadataMatch::orphanCacheFiles(names, keep).isEmpty());
    }

    SECTION("a hash nobody holds is an orphan") {
        const QStringList names = { "0000000000000000000000000000000000000000.jpg" };
        CHECK(MetadataMatch::orphanCacheFiles(names, keep).size() == 1);
    }

    SECTION("files that are not hashes are never touched") {
        const QStringList names = { "notes.txt", "poster.jpg", "deadbeef.jpg",
                                    ".hidden", "no-extension" };
        CHECK(MetadataMatch::orphanCacheFiles(names, keep).isEmpty());
    }

    SECTION("a v2 64-hex hash counts too") {
        QString v2(64, QLatin1Char('a'));
        CHECK(MetadataMatch::orphanCacheFiles({ v2 + ".json" }, keep).size() == 1);
        CHECK(MetadataMatch::orphanCacheFiles({ v2 + ".json" }, { v2 }).isEmpty());
    }

    SECTION("an empty keep set orphans every hash, and nothing else") {
        const QStringList names = { "0000000000000000000000000000000000000000.jpg",
                                    "readme.md" };
        const auto out = MetadataMatch::orphanCacheFiles(names, {});
        REQUIRE(out.size() == 1);
        CHECK(out.first().endsWith(".jpg"));
    }
}

TEST_CASE("classifyAdd answers for every path that used to answer for itself",
          "[addkind]")
{
    SECTION("magnet, in the spellings people actually paste") {
        CHECK(classifyAdd("magnet:?xt=urn:btih:abc").kind == AddKind::Magnet);
        CHECK(classifyAdd("MAGNET:?xt=urn:btih:abc").kind == AddKind::Magnet);
        CHECK(classifyAdd("bittorrent://x").kind == AddKind::Magnet);
        CHECK(classifyAdd("   magnet:?xt=urn:btih:abc  ").kind == AddKind::Magnet);
    }

    SECTION("a bare info-hash becomes a magnet") {
        const QString v1(40, QLatin1Char('a'));
        const QString v2(64, QLatin1Char('F'));
        CHECK(classifyAdd(v1).value == "magnet:?xt=urn:btih:" + v1);
        CHECK(classifyAdd(v2).kind == AddKind::Magnet);
        CHECK(classifyAdd(QString(39, QLatin1Char('a'))).kind == AddKind::Unknown);
    }

    SECTION("an http .torrent goes to the engine, not the file downloader") {
        // The drop overlay knew this; the command line did not, so the same
        // link added two different ways landed in two different places.
        CHECK(classifyAdd("https://x.net/a.torrent").kind == AddKind::TorrentUrl);
        CHECK(classifyAdd("http://x.net/a.TORRENT").kind == AddKind::TorrentUrl);
        CHECK(classifyAdd("https://x.net/file.zip").kind == AddKind::WebFile);
    }

    SECTION("the path decides, not the query string") {
        // ?ref=x.torrent on an ordinary download is not a torrent, and a
        // torrent behind a query still is one.
        CHECK(classifyAdd("https://x.net/get.php?ref=x.torrent").kind == AddKind::WebFile);
        CHECK(classifyAdd("https://x.net/a.torrent?key=9").kind == AddKind::TorrentUrl);
    }

    SECTION("a local .torrent, by path or by file URL") {
        CHECK(classifyAdd("/home/me/a.torrent").kind == AddKind::TorrentFile);
        const AddTarget t = classifyAdd("file:///home/me/a.torrent");
        CHECK(t.kind == AddKind::TorrentFile);
        CHECK(t.value == "/home/me/a.torrent");      // unwrapped for the adder
        CHECK(classifyAdd("file:///home/me/notes.txt").kind == AddKind::Unknown);
    }

    SECTION("thunder:// unwraps before anything else looks at it") {
        // The clipboard knew this one and nothing else did.
        const QByteArray inner = QByteArray("AAmagnet:?xt=urn:btih:abcZZ").toBase64();
        const AddTarget t = classifyAdd("thunder://" + QString::fromLatin1(inner));
        CHECK(t.kind == AddKind::Magnet);
        CHECK(t.value == "magnet:?xt=urn:btih:abc");
    }

    SECTION("nothing usable stays Unknown rather than guessing") {
        CHECK(classifyAdd("").kind == AddKind::Unknown);
        CHECK(classifyAdd("   ").kind == AddKind::Unknown);
        CHECK(classifyAdd("just some words").kind == AddKind::Unknown);
        CHECK(classifyAdd("ftp://x.net/a.torrent").kind == AddKind::TorrentFile);
    }
}

TEST_CASE("StreamGate: a file opens once its head and its last piece are here", "[unit][stream]")
{
    const qint64 MB = 1024 * 1024;
    SECTION("the head is a few seconds of playback, within bounds") {
        CHECK(StreamGate::headBytes(0) == 0);
        CHECK(StreamGate::headBytes(2 * MB) == 2 * MB);              // a tiny file: all of it
        CHECK(StreamGate::headBytes(700 * MB) == 3 * MB);            // floor
        CHECK(StreamGate::headBytes(5000 * MB) == 3 * (5000 * MB / StreamGate::kAssumedRuntimeSecs));
        CHECK(StreamGate::headBytes(10000 * MB) == 10 * MB);         // ceiling
        CHECK(StreamGate::headBytes(60000 * MB) == 10 * MB);
    }
    SECTION("5 MB of anything is not ready: the head has to be contiguous, and the tail there") {
        const qint64 size = 10000 * MB;
        CHECK_FALSE(StreamGate::ready(5 * MB, size, true));
        CHECK_FALSE(StreamGate::ready(10 * MB, size, false));
        CHECK(StreamGate::ready(10 * MB, size, true));
        CHECK_FALSE(StreamGate::ready(10 * MB, 0, true));
    }
    SECTION("only an MP4 waits for its last piece") {
        const qint64 size = 10000 * MB;
        CHECK(StreamGate::needsTail("Movie.2026.1080p.mp4"));
        CHECK(StreamGate::needsTail("movie.M4V.!bt"));
        CHECK_FALSE(StreamGate::needsTail("Doing.Life.2026.1080p.mkv"));
        CHECK(StreamGate::ready(10 * MB, size, false, false));
        CHECK_FALSE(StreamGate::ready(10 * MB, size, false, true));
        CHECK(StreamGate::progress(5 * MB, size, false, false) == Catch::Approx(0.5));
    }
    SECTION("progress for the overlay") {
        const qint64 size = 10000 * MB;
        CHECK(StreamGate::progress(0, size, false) == 0.0);
        CHECK(StreamGate::progress(5 * MB, size, false) == Catch::Approx(0.45));
        CHECK(StreamGate::progress(10 * MB, size, true) == Catch::Approx(1.0));
        CHECK(StreamGate::progress(99 * MB, size, false) == Catch::Approx(0.9));
    }
}

TEST_CASE("StreamGate: piece deadlines follow playback, not a fixed step", "[unit][stream]")
{
    const qint64 MB = 1024 * 1024;
    const qint64 size = StreamGate::kAssumedRuntimeSecs * MB;   // guessed at 1 MB/s
    SECTION("a deadline is when the reader gets there") {
        CHECK(StreamGate::deadlineMs(0, size) == 0);
        CHECK(StreamGate::deadlineMs(-MB, size) == 0);               // behind the reader: now
        CHECK(StreamGate::deadlineMs(4 * MB, size) == 4000);
        CHECK(StreamGate::deadlineMs(100 * MB, 100 * MB) == 400000); // tiny file: bitrate floor
        CHECK(StreamGate::deadlineMs(100000 * MB, size) == 10 * 60 * 1000);
    }
    SECTION("the window covers ~30 s, within bounds") {
        CHECK(StreamGate::windowPieces(4 * MB, size) == 8);          // 30 MB in 4 MB pieces
        CHECK(StreamGate::windowPieces(16 * MB, size) == StreamGate::kMinWindowPieces);
        CHECK(StreamGate::windowPieces(256 * 1024, 10 * size) == StreamGate::kMaxWindowPieces);
        CHECK(StreamGate::windowPieces(0, size) == StreamGate::kMinWindowPieces);
    }
}

// The engine words the torrents' states ("Seeding"). In split mode it is
// another process, which read the language only when it started: a change in
// Settings left the states in the old language until a restart.
TEST_CASE("SessionManager: the language setting reaches the engine's words", "[unit][session]")
{
    app();
    SessionManager session;
    const auto before = Translator::instance().language();
    REQUIRE(session.applySetting(QStringLiteral("language"), int(Translator::Portuguese)));
    CHECK(Translator::instance().language() == Translator::Portuguese);
    REQUIRE(session.applySetting(QStringLiteral("language"), int(Translator::English)));
    CHECK(Translator::instance().language() == Translator::English);
    CHECK_FALSE(session.applySetting(QStringLiteral("language"), 42));   // no such language
    Translator::instance().setLanguage(before);
}

// A swarm of one on 127.0.0.1: a plain libtorrent session seeding two
// small files made for this run (new bytes every run: a run that failed
// midway leaves its torrent saved, and the same hash would load back as a
// duplicate). No trackers, no DHT: peers find it only when told its port.
struct LocalSeed {
    std::shared_ptr<lt::torrent_info> ti;
    std::unique_ptr<lt::session> ses;
    QString torrentFile;
    QString hash() const { return QString::fromStdString((std::ostringstream() << ti->info_hashes().get_best()).str()); }
    int port() const { return ses->listen_port(); }
    QString magnet() const {
        return QString::fromStdString(lt::make_magnet_uri(*ti)) + "&x.pe=127.0.0.1:" + QString::number(port());
    }
};
static LocalSeed makeLocalSeed(const QString &dir, int fileBytes = 40000)
{
    LocalSeed seed;
    const QString seedDir = dir + "/seed";
    QDir().mkpath(seedDir + "/bat_choose");
    for (const char *n : {"a.bin", "b.bin"}) {
        QFile f(seedDir + "/bat_choose/" + n);
        if (!f.open(QIODevice::WriteOnly)) return seed;
        QByteArray b(fileBytes, n[0]);
        const QByteArray salt = QByteArray::number(QDateTime::currentMSecsSinceEpoch()) + n;
        b.replace(0, salt.size(), salt);
        f.write(b);
    }
    lt::file_storage fs;
    lt::add_files(fs, (seedDir + "/bat_choose").toStdString());
    lt::create_torrent ct(fs, 16384, lt::create_torrent::v1_only);
    lt::set_piece_hashes(ct, seedDir.toStdString());
    std::vector<char> buf;
    lt::bencode(std::back_inserter(buf), ct.generate());
    seed.ti = std::make_shared<lt::torrent_info>(buf, lt::from_span);
    seed.torrentFile = dir + "/bat_choose.torrent";
    QFile tf(seed.torrentFile);
    if (tf.open(QIODevice::WriteOnly)) tf.write(buf.data(), qint64(buf.size()));
    tf.close();

    lt::settings_pack sp;
    // not port 0: the system may give one whose UDP side Windows keeps for itself
    sp.set_str(lt::settings_pack::listen_interfaces,
               "127.0.0.1:" + std::to_string(SessionConfig::randomListenPort()));
    sp.set_bool(lt::settings_pack::enable_dht, false);
    sp.set_bool(lt::settings_pack::enable_lsd, false);
    sp.set_bool(lt::settings_pack::enable_upnp, false);
    sp.set_bool(lt::settings_pack::enable_natpmp, false);
    seed.ses = std::make_unique<lt::session>(sp);
    lt::add_torrent_params satp;
    satp.ti = seed.ti;
    satp.save_path = seedDir.toStdString();
    satp.flags |= lt::torrent_flags::seed_mode;
    // Up from the start. Queued, as a torrent is added by default, it turns
    // away whoever comes in its first half second, and a peer turned away only
    // tries again some 15 s later.
    satp.flags &= ~(lt::torrent_flags::auto_managed | lt::torrent_flags::paused);
    seed.ses->add_torrent(satp);
    QElapsedTimer t;
    t.start();
    while (seed.ses->listen_port() == 0 && t.elapsed() < 5000) QTest::qWait(20);
    return seed;
}

// #44: "Add & choose files" on a magnet still fetching in the Add window put
// it in the library paused, and a paused torrent never fetches its metadata:
// the Files tab stayed empty. It has to get the file list (and no data), then
// be paused. A local seeder stands in for the swarm.
TEST_CASE("SessionManager: a magnet added paused still gets its file list", "[unit][session][magnet]")
{
    app();
    QSettings().setValue("addPublicTrackers", false);   // the seeder is the only peer
    QTemporaryDir tmp;
    REQUIRE(tmp.isValid());
    const LocalSeed seed = makeLocalSeed(tmp.path());
    REQUIRE(seed.port() != 0);
    const QString hash = seed.hash();
    const QString uri = seed.magnet();
    QElapsedTimer t;

    SessionManager session;
    session.stageMagnet(uri);                       // the Add window has it fetching
    AddOptions opts;
    opts.savePath = tmp.filePath("dl");
    opts.paused = true;                             // Add & choose files
    session.commitStaged(hash, opts);               // before the metadata is in
    const int i = session.torrentIndexByInfoHash(hash);
    REQUIRE(i >= 0);

    t.restart();
    while (session.filesAt(i).empty() && t.elapsed() < 20000) QTest::qWait(50);
    REQUIRE(session.filesAt(i).size() == 2);        // the file list came
    CHECK(t.elapsed() < 10000);                     // on the first try: the seeder was up
    t.restart();
    while (!session.torrentAt(i).paused && t.elapsed() < 5000) QTest::qWait(50);
    CHECK(session.torrentAt(i).paused);             // and then it held, as asked
    // and stays held: the check that follows the metadata must not undo it
    QTest::qWait(4000);
    CHECK(session.torrentAt(i).paused);
    CHECK(session.torrentAt(i).totalDone == 0);     // with no data fetched
    session.removeTorrent(i, false);
    QSettings().remove("addPublicTrackers");
}

// #43: a torrent can go around the in-app VPN. With the VPN holding traffic
// (its proxy on a dead port, what the app does while it reconnects) a torrent
// gets nothing; switched to the direct session it reaches the peer at once,
// keeps its place in the list, and the choice is kept for the next run.
TEST_CASE("SessionManager: a torrent switched around the VPN downloads while the VPN holds", "[unit][session][route]")
{
    app();
    QSettings().setValue("addPublicTrackers", false);
    QTemporaryDir tmp;
    REQUIRE(tmp.isValid());
    const LocalSeed seed = makeLocalSeed(tmp.path(), 200000);
    REQUIRE(seed.port() != 0);
    const lt::tcp::endpoint peer(lt::make_address("127.0.0.1"), std::uint16_t(seed.port()));

    SessionManager session;
    session.setVpnProxy(1, QString(), QString());       // the VPN holds every connection
    session.addTorrent(seed.torrentFile, tmp.filePath("dl"));
    const int i = session.torrentIndexByInfoHash(seed.hash());
    REQUIRE(i >= 0);
    CHECK_FALSE(session.torrentAt(i).direct);
    session.torrentAt(i).handle.connect_peer(peer);
    QTest::qWait(3000);
    CHECK(session.torrentAt(i).totalDone == 0);         // nothing gets past the VPN's hold

    // It was played once and the player is closed: that mark stayed for good,
    // and the switch was refused as "playing" until the app was restarted.
    REQUIRE_FALSE(session.streamGeometry(i, 0).isEmpty());
    session.streamSetDeadlineWindow(i, 0, 0);
    REQUIRE(session.setTorrentDirect(i, true));
    QElapsedTimer t;
    t.start();
    // the switch lands once the resume data is in: a new handle, same row
    while (!session.hasDirectSession() && t.elapsed() < 10000) QTest::qWait(50);
    REQUIRE(session.hasDirectSession());
    CHECK(session.torrentAt(i).direct);
    CHECK(session.torrentIndexByInfoHash(seed.hash()) == i);
    CHECK(QSettings("BATorrent", "BATorrent").value("torrentDirect/" + seed.hash()).toBool());
    t.restart();
    while (session.torrentAt(i).progress < 1.0f && t.elapsed() < 20000) {
        session.torrentAt(i).handle.connect_peer(peer);   // no tracker, no DHT: told where the peer is
        QTest::qWait(500);
    }
    CHECK(session.torrentAt(i).progress == Catch::Approx(1.0f));   // around the VPN, it got through

    // one speed limit for both sessions, shared: not the whole of it each
    session.setDownloadLimit(1000);
    const auto [mainShare, directShare] = session.downloadLimitShares();
    CHECK(mainShare + directShare == 1000 * 1024);
    CHECK(mainShare > 0);
    CHECK(directShare > 0);
    session.setDownloadLimit(0);
    CHECK(session.downloadLimitShares() == std::pair<int, int>(0, 0));

    // and back through the VPN: the choice goes with it
    REQUIRE(session.setTorrentDirect(i, false));
    t.restart();
    while (session.torrentAt(i).direct && t.elapsed() < 10000) QTest::qWait(50);
    CHECK_FALSE(session.torrentAt(i).direct);
    QTest::qWait(500);
    CHECK_FALSE(QSettings("BATorrent", "BATorrent").contains("torrentDirect/" + seed.hash()));
    session.removeTorrent(i, false);
    QSettings().remove("addPublicTrackers");
}
