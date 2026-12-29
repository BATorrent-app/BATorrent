// SPDX-License-Identifier: MIT
// BATorrent C++<->QML bridge tests (Catch2 v3)
//
// Covers the qmlposterbridge layer that the QML UI depends on but no other test
// exercised. Runs headless via the "offscreen" platform so the GUI-adjacent
// bridges (clipboard, painter, style hints) construct without a display.

#include <catch2/catch_test_macros.hpp>

#include <QApplication>
#include <QSettings>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QFile>
#include <QDir>
#include <QFileInfo>
#include <QVariantMap>
#include <QMetaType>
#include <QSignalSpy>
#include <QRegularExpression>
#include <QJsonDocument>
#include <QJsonObject>

#include <libtorrent/file_storage.hpp>
#include <libtorrent/create_torrent.hpp>
#include <libtorrent/bencode.hpp>

#include "torrent/sessionmanager.h"
#include "bridges/qmlpostermodel.h"
#include "services/metadata/metadataresolver.h"
#include "services/games/playlog.h"
#include "services/discovery/gamesourcemanager.h"
#include "services/platform/translator.h"
#include "torrent/types.h"
#include "bridges/qmlposterbridge.h"
#include "bridges/search/qmlsearchbridge_util.h"
#include "services/discovery/addonmanager.h"
#include "bridges/search/qmlsearchbridge.h"
#include "services/platform/contentlanguage.h"
#include "services/discovery/deadreleases.h"
#include "services/discovery/discoveryservice.h"
#include "app/boothealth.h"
#include "app/redirectionsurface.h"

#include <QMessageBox>
#include <QPushButton>
#include <QSplashScreen>
#include <QTimer>
#include "nointernet.h"
#include "webui/streamserver.h"
#include <QNetworkProxy>
#include <QTcpSocket>
#include <QTcpServer>
#include <QUdpSocket>
#include <QNetworkDatagram>
#include <QScopeGuard>
#include <QTest>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include "httptestserver.h"
#include "bridges/qmlupdaterbridge.h"
#include "services/downloads/httpdownloadmanager.h"
#include "services/downloads/httpdownload.h"
#include "services/downloads/httpmergeengine.h"
#include <QClipboard>
#include <QUuid>
#include <limits>
#include <QGuiApplication>

namespace lt = libtorrent;

// Pump the Qt event loop until pred() holds or the timeout elapses; SessionManager
// adds/renames torrents asynchronously (libtorrent alerts), so reads need to settle.
template <typename Pred>
static bool pumpUntil(Pred pred, int timeoutMs = 8000)
{
    QElapsedTimer t; t.start();
    while (!pred() && t.elapsed() < timeoutMs)
        QCoreApplication::processEvents(QEventLoop::AllEvents, 30);
    return pred();
}

// Build a real, private (offline: no DHT/LSD/PEX) multi-file .torrent under `dir`
// and return its path. Mirrors the create flow in qmlposterbridge.cpp. `tag`
// varies the file content (and thus the info hash) so a test can create several
// distinct fixture torrents without them colliding as duplicates.
static QString makeFixtureTorrent(const QString &dir, const QString &tag = QString())
{
    const QString name = tag.isEmpty() ? QStringLiteral("bat_fixture") : QStringLiteral("bat_fixture_") + tag;
    const QString content = dir + "/" + name;
    QDir().mkpath(content + "/sub");
    auto writeN = [](const QString &p, int n, char c) {
        QFile f(p); f.open(QIODevice::WriteOnly); f.write(QByteArray(n, c)); f.close();
    };
    const char filler = tag.isEmpty() ? 'x' : tag.at(0).toLatin1();
    writeN(content + "/a.txt", 100, filler);
    writeN(content + "/sub/b.txt", 200, filler);

    lt::file_storage fs;
    lt::add_files(fs, content.toStdString());
    lt::create_torrent ct(fs, 16384, lt::create_torrent::v1_only);   // classic v1 → no v2 pad files
    ct.add_tracker("udp://tracker.test:6969/announce", 0);
    ct.set_priv(true);                                  // private → fully offline
    lt::set_piece_hashes(ct, dir.toStdString());        // parent of `name`

    std::vector<char> buf;
    lt::bencode(std::back_inserter(buf), ct.generate());
    const QString out = dir + "/" + name + ".torrent";
    QFile f(out); f.open(QIODevice::WriteOnly);
    f.write(buf.data(), static_cast<qsizetype>(buf.size()));
    f.close();
    return out;
}

// Private multi-file torrent with a video leaf (larger) + a sample text file.
// Used to pin streamUrl / playFile URL shape and priority side-effects.
static QString makeVideoFixtureTorrent(const QString &dir, const QString &tag = QString())
{
    const QString name = tag.isEmpty() ? QStringLiteral("bat_video")
                                       : QStringLiteral("bat_video_") + tag;
    const QString content = dir + "/" + name;
    QDir().mkpath(content);
    auto writeN = [](const QString &p, int n, char c) {
        QFile f(p); f.open(QIODevice::WriteOnly); f.write(QByteArray(n, c)); f.close();
    };
    const char filler = tag.isEmpty() ? 'v' : tag.at(0).toLatin1();
    writeN(content + "/sample.txt", 50, filler);
    writeN(content + "/Show.S01E01.mkv", 400, filler);

    lt::file_storage fs;
    lt::add_files(fs, content.toStdString());
    lt::create_torrent ct(fs, 16384, lt::create_torrent::v1_only);
    ct.add_tracker("udp://tracker.test:6969/announce", 0);
    ct.set_priv(true);
    lt::set_piece_hashes(ct, dir.toStdString());

    std::vector<char> buf;
    lt::bencode(std::back_inserter(buf), ct.generate());
    const QString out = dir + "/" + name + ".torrent";
    QFile f(out); f.open(QIODevice::WriteOnly);
    f.write(buf.data(), static_cast<qsizetype>(buf.size()));
    f.close();
    return out;
}

// ============================================================================
//  Headless Qt app singleton (offscreen) + isolated settings store
// ============================================================================
static int   s_argc = 1;
static char  s_arg0[] = "test_bridge";
static char *s_argv[] = { s_arg0, nullptr };

static QApplication &app()
{
    static QApplication *a = [] {
        qputenv("QT_QPA_PLATFORM", "offscreen");
        // Sandbox all paths + settings: empty session, isolated QSettings, never
        // touches (or migrates from) the user's real BATorrent data.
        QStandardPaths::setTestModeEnabled(true);
        // A dedicated org that shares NOTHING with the real app or other test
        // binaries: so wiping our own data dir can never touch real user data or
        // another suite's fixtures.
        QCoreApplication::setOrganizationName("BATorrentBridgeTest");
        QCoreApplication::setApplicationName("BATorrentBridgeTest");
        // Clear only OUR own leaf dirs so every run starts with an empty session
        // and isolated settings (never the parent: that's another suite's space).
        for (auto loc : { QStandardPaths::AppDataLocation, QStandardPaths::AppConfigLocation }) {
            const QString p = QStandardPaths::writableLocation(loc);
            if (!p.isEmpty()) QDir(p).removeRecursively();
        }
        // SessionManager persists to its own explicit org ("BATorrent"), not the
        // test org above: wipe it too so persisted prefs don't leak across runs.
        QSettings("BATorrent", "BATorrent").clear();
        auto *inst = new QApplication(s_argc, s_argv);
        // "all" searches also query the torrent providers over the network.
        nointernet::install();
        QmlSearchBridge::gameNet() = {};   // UDP goes around the proxy
        return inst;
    }();
    return *a;
}

// ============================================================================
//  QmlPairingBridge: the pairing QR (pure: qrcodegen, no session/GUI)
// ============================================================================
TEST_CASE("Pairing: qrRowsForUrl encodes a square binary matrix", "[bridge][pairing]")
{
    app();
    QmlPairingBridge p;

    const QStringList rows = p.qrRowsForUrl(QStringLiteral("http://192.168.0.10:8080/?pair=YWRtaW46cHc"));
    REQUIRE_FALSE(rows.isEmpty());

    const int n = rows.size();
    for (const QString &r : rows) {
        REQUIRE(r.size() == n);                       // square
        for (const QChar c : r)
            REQUIRE((c == QLatin1Char('0') || c == QLatin1Char('1')));   // binary only
    }
}

TEST_CASE("Pairing: encoding is deterministic", "[bridge][pairing]")
{
    app();
    QmlPairingBridge p;
    const QString url = QStringLiteral("http://10.0.0.5:8080/?pair=dXNlcjpzZWNyZXQ");
    REQUIRE(p.qrRowsForUrl(url) == p.qrRowsForUrl(url));
}

TEST_CASE("Pairing: empty URL yields no QR rows", "[bridge][pairing]")
{
    app();
    QmlPairingBridge p;
    REQUIRE(p.qrRowsForUrl(QString()).isEmpty());     // empty/garbage URL → no matrix
}

// ============================================================================
//  QmlThemeBridge: theme name persistence
// ============================================================================
TEST_CASE("Theme: themeName round-trips through settings", "[bridge][theme]")
{
    app();
    QmlThemeBridge t;
    t.setThemeName(QStringLiteral("midnight"));
    REQUIRE(t.themeName() == QStringLiteral("midnight"));

    QmlThemeBridge t2;                                // a fresh bridge reads the persisted value
    REQUIRE(t2.themeName() == QStringLiteral("midnight"));

    t.setThemeName(QStringLiteral("default"));        // restore
}

TEST_CASE("Theme: the older names and the anime switch migrate once", "[bridge][theme]")
{
    app();
    QSettings s;
    s.remove(QStringLiteral("qmlThemesV2"));
    s.remove(QStringLiteral("qmlBackgroundMode"));
    s.remove(QStringLiteral("qmlCustomProfiles"));
    s.setValue(QStringLiteral("qmlThemeName"), QStringLiteral("dark"));
    s.setValue(QStringLiteral("qmlAnime"), true);
    {
        QmlThemeBridge t;
        REQUIRE(t.themeName() == QStringLiteral("default"));   // "dark" was the app as it is
        REQUIRE(t.backgroundMode() == QStringLiteral("theme"));
        REQUIRE(!QSettings().contains(QStringLiteral("qmlAnime")));
    }
    // an existing install with the art off keeps a clean background
    s.remove(QStringLiteral("qmlThemesV2"));
    s.remove(QStringLiteral("qmlBackgroundMode"));
    s.setValue(QStringLiteral("qmlThemeName"), QStringLiteral("midnight"));
    s.setValue(QStringLiteral("qmlAnime"), false);
    {
        QmlThemeBridge t;
        REQUIRE(t.themeName() == QStringLiteral("midnight"));
        REQUIRE(t.backgroundMode() == QStringLiteral("clean"));
    }
    // the old Custom theme becomes a theme of the user's own
    s.remove(QStringLiteral("qmlThemesV2"));
    s.setValue(QStringLiteral("qmlThemeName"), QStringLiteral("custom"));
    s.setValue(QStringLiteral("qmlCustomProfiles"),
               QByteArray(R"([{"name":"Mine","bg":"#101010","opacity":70}])"));
    {
        QmlThemeBridge t;
        REQUIRE(t.themeName() == QStringLiteral("user"));
        REQUIRE(t.customProfiles().size() == 1);
        const QVariantMap p = t.customProfiles().first().toMap();
        REQUIRE(p.value("dim").toInt() == 30);                 // opacity 70 -> dim 30
        REQUIRE(p.value("base").toString() == QStringLiteral("dark"));
        t.removeProfile(0);                                     // deleting it goes back to Default
        REQUIRE(t.themeName() == QStringLiteral("default"));
    }
    s.remove(QStringLiteral("qmlCustomProfiles"));
}

TEST_CASE("Theme: a theme of one's own is light or dark by its base", "[bridge][theme]")
{
    app();
    QSettings().remove(QStringLiteral("qmlCustomProfiles"));
    QmlThemeBridge t;
    const int i = t.addProfile();
    t.selectProfile(i);
    REQUIRE(t.themeName() == QStringLiteral("user"));
    REQUIRE(!t.isLightTheme(QStringLiteral("user")));
    t.setProfileValue(i, QStringLiteral("base"), QStringLiteral("light"));
    REQUIRE(t.isLightTheme(QStringLiteral("user")));
    REQUIRE(t.duplicateProfile(i) == i + 1);
    REQUIRE(t.customProfiles().size() == 2);
    t.removeProfile(i + 1);
    t.removeProfile(i);
    REQUIRE(t.themeName() == QStringLiteral("default"));
}

// ============================================================================
//  QmlSessionBridge: selection state with no torrents
// ============================================================================
TEST_CASE("Session bridge: empty session has no selection", "[bridge][session]")
{
    app();
    SessionManager session;
    MetadataResolver resolver;
    QmlSessionBridge bridge(&session, &resolver);

    REQUIRE(bridge.torrentCount() == 0);
    REQUIRE_FALSE(bridge.hasSelection());
    REQUIRE(bridge.selectedName().isEmpty());
    REQUIRE(bridge.selectedFiles().isEmpty());
    REQUIRE(bridge.selectedPeerList().isEmpty());
    REQUIRE(bridge.selectedTrackers().isEmpty());
}

TEST_CASE("Session bridge: a torrent with no page says so, so the file opens instead", "[bridge][session]")
{
    app();
    SessionManager session;
    MetadataResolver resolver;
    QmlSessionBridge bridge(&session, &resolver);
    REQUIRE(bridge.torrentPage(QStringLiteral("0000000000000000000000000000000000000000")).isEmpty());
    REQUIRE(bridge.torrentPage(QString()).isEmpty());
}

TEST_CASE("Session bridge: playtime kept in settings moves into the play log", "[bridge][session][games]")
{
    app();
    const QString logPath = QDir(QStandardPaths::writableLocation(QStandardPaths::AppDataLocation))
                                .filePath(QStringLiteral("playlog.json"));
    QFile::remove(logPath);
    {
        QSettings s;
        s.setValue(QStringLiteral("gameSeconds/abc"), 5400);
        s.setValue(QStringLiteral("gamePlayed/abc"), 1700000000000LL);
        s.setValue(QStringLiteral("gameLaunches/abc"), 4);
        s.setValue(QStringLiteral("gameLaunches/onlylaunched"), 1);
    }
    // Twice: the second start must not add the old totals on top again.
    for (int run = 0; run < 2; ++run) {
        SessionManager session;
        MetadataResolver resolver;
        QmlSessionBridge bridge(&session, &resolver);
    }
    // Kept for a build that predates the log.
    REQUIRE(QSettings().contains(QStringLiteral("gameSeconds/abc")));

    const PlayLog log(logPath);
    REQUIRE(log.summary(QStringLiteral("abc")).totalSecs == 5400);
    REQUIRE(log.summary(QStringLiteral("abc")).lastPlayedMs == 1700000000000LL);
    REQUIRE(log.summary(QStringLiteral("abc")).launches == 4);
    REQUIRE(log.summary(QStringLiteral("onlylaunched")).launches == 1);
}

TEST_CASE("Session bridge: an installed game stays in the library after its torrent goes", "[bridge][session][games]")
{
    app();
    QTemporaryDir dir;
    REQUIRE(dir.isValid());
    const QString exe = dir.filePath(QStringLiteral("007FirstLight.exe"));
    { QFile f(exe); REQUIRE(f.open(QIODevice::WriteOnly)); f.write("MZ"); }
    const QString hash = QStringLiteral("5ea0f2bb95a2f71f1f7b433045bcb43d3ef7cd4b");
    {
        QSettings s;
        s.setValue(QStringLiteral("keptGames/") + hash + QStringLiteral("/name"),
                   QStringLiteral("007 First Light [FitGirl Repack]"));
        s.setValue(QStringLiteral("keptGames/") + hash + QStringLiteral("/size"), 38151060554LL);
        s.setValue(QStringLiteral("gameExe/") + hash, exe);
    }
    SessionManager session;   // no torrents: the repack was removed
    MetadataResolver resolver;
    QmlSessionBridge bridge(&session, &resolver);

    auto find = [&]() {
        for (const QVariant &v : bridge.gameLibrary())
            if (v.toMap().value(QStringLiteral("infoHash")).toString() == hash) return v.toMap();
        return QVariantMap();
    };
    const QVariantMap g = find();
    REQUIRE(g.value(QStringLiteral("torrentless")).toBool());
    REQUIRE(g.value(QStringLiteral("title")).toString() == QLatin1String("007 First Light"));
    REQUIRE(g.value(QStringLiteral("group")).toString() == QLatin1String("FitGirl"));
    REQUIRE(g.value(QStringLiteral("installState")).toInt() == 4);   // Ready: Play
    REQUIRE(bridge.gameTorrentless(hash));
    REQUIRE(QDir(bridge.gameFolder(hash)) == QDir(dir.path()));

    // Uninstalled: it drops out on its own.
    QFile::remove(exe);
    REQUIRE(find().isEmpty());
    { QFile f(exe); REQUIRE(f.open(QIODevice::WriteOnly)); f.write("MZ"); }
    REQUIRE_FALSE(find().isEmpty());

    // Removed from the library by the user.
    bridge.forgetGame(hash);
    REQUIRE(find().isEmpty());
    REQUIRE_FALSE(QSettings().contains(QStringLiteral("gameExe/") + hash));
}

// ============================================================================
//  QmlSearchBridge: "Tudo" aggregates every source into one flat result list
// ============================================================================
TEST_CASE("Search bridge: 'Tudo' merges loaded game catalog synchronously", "[bridge][search]")
{
    app();
    SessionManager session;
    QmlSearchBridge bridge(&session);

    // Pre-load a catalog so the aggregate path resolves without the network.
    const QByteArray cat = R"({"name":"Test","downloads":[
        {"title":"Cyberpunk 2077 [FitGirl Repack]","uris":["magnet:?xt=urn:btih:aaaa"],"fileSize":"58 GB"},
        {"title":"Elden Ring [DODI]","uris":["magnet:?xt=urn:btih:bbbb"],"fileSize":"45 GB"}]})";
    REQUIRE(GameSourceManager::instance().indexCatalog("Test", cat) == 2);

    bridge.search("all", "cyberpunk", 0);

    // Games append synchronously; any torrent providers would arrive later (async),
    // so right after the call only the matching game is present.
    REQUIRE(bridge.mode() == "all");
    const QVariantList results = bridge.results();
    REQUIRE(results.size() == 1);
    CHECK(results[0].toMap().value("name").toString() == "Cyberpunk 2077");
    CHECK(results[0].toMap().value("sub").toString() == "Test");
}

// QML reads a list property through a reference that calls the getter again
// on every list[i]. A getter that rebuilt the rows on each call made one walk
// over N rows cost N rebuilds of N rows: a series' first search froze the
// window for seconds. The rows are built once per change and handed out as is.
TEST_CASE("Search bridge: results are built once per change, not per read", "[bridge][search]")
{
    app();
    SessionManager session;
    QmlSearchBridge bridge(&session);
    const QByteArray cat = R"({"name":"Once","downloads":[
        {"title":"Oncegame Alpha","uris":["magnet:?xt=urn:btih:4444444444444444444444444444444444444444"],"fileSize":"2 GB"},
        {"title":"Oncegame Beta","uris":["magnet:?xt=urn:btih:5555555555555555555555555555555555555555"],"fileSize":"3 GB"},
        {"title":"Twicegame Gamma","uris":["magnet:?xt=urn:btih:6666666666666666666666666666666666666666"],"fileSize":"4 GB"}]})";
    REQUIRE(GameSourceManager::instance().indexCatalog("Once", cat) == 3);

    bridge.search("all", "oncegame", 0);
    const QVariantList first = bridge.results();
    REQUIRE(first.size() == 2);
    const QVariantList again = bridge.results();
    CHECK(again.isSharedWith(first));                  // no rebuild between changes
    CHECK(first[1].toMap().value("_idx").toInt() == 1);

    // a new list is built once something changed, with its own indexes
    bridge.search("all", "twicegame", 0);
    const QVariantList changed = bridge.results();
    CHECK_FALSE(changed.isSharedWith(first));
    REQUIRE(changed.size() == 1);
    CHECK(changed[0].toMap().value("name").toString() == "Twicegame Gamma");
    CHECK(changed[0].toMap().value("_idx").toInt() == 0);
    CHECK(bridge.results().isSharedWith(changed));
}

TEST_CASE("Search bridge: addAndWatch watches only what it was asked to", "[bridge][search]")
{
    app();
    // The disk-fit check needs a real save volume; the sandbox does not create one.
    QDir().mkpath(QStandardPaths::writableLocation(QStandardPaths::DownloadLocation));
    SessionManager session;
    QmlSearchBridge bridge(&session);
    const QByteArray cat = R"({"name":"W","downloads":[
        {"title":"Watchgame Small","uris":["magnet:?xt=urn:btih:1111111111111111111111111111111111111111"],"fileSize":"1 MB"},
        {"title":"Watchgame Other","uris":["magnet:?xt=urn:btih:2222222222222222222222222222222222222222"],"fileSize":"1 MB"},
        {"title":"Watchgame Huge","uris":["magnet:?xt=urn:btih:3333333333333333333333333333333333333333"],"fileSize":"900000 GB"}]})";
    REQUIRE(GameSourceManager::instance().indexCatalog("W", cat) == 3);
    bridge.search("all", "watchgame", 0);
    const QVariantList rows = bridge.results();
    REQUIRE(rows.size() == 3);
    auto at = [&](const char *name) {
        for (int i = 0; i < rows.size(); ++i)
            if (rows[i].toMap().value("name").toString().endsWith(name)) return i;
        return -1;
    };
    const int small = at("Small"), other = at("Other"), huge = at("Huge");

    QSignalSpy watched(&bridge, &QmlSearchBridge::prepareAndWatch);
    QSignalSpy wontFit(&bridge, &QmlSearchBridge::addWontFit);

    bridge.addAndWatch(small);
    CHECK(watched.count() == 1);
    bridge.activateResult(other);
    CHECK(watched.count() == 1);               // a plain add stays a plain add

    bridge.addAndWatch(huge);
    CHECK(wontFit.count() == 1);
    CHECK(watched.count() == 1);
    bridge.activateResult(huge, true);         // the disk prompt's "add anyway"
    CHECK(watched.count() == 2);

    bridge.addAndWatch(huge);                  // prompt shown, then dismissed...
    bridge.activateResult(other);              // ...and something else added instead
    bridge.activateResult(huge, true);
    CHECK(watched.count() == 2);

    // The adds are real: leave the sandbox session empty for the suites after.
    for (int i = session.torrentCount() - 1; i >= 0; --i)
        session.removeTorrent(i, false, true);
    REQUIRE(pumpUntil([&] { return session.torrentCount() == 0; }));
}

TEST_CASE("Search bridge: openTitle goes straight to one work's releases", "[bridge][search]")
{
    app();
    SessionManager session;
    QmlSearchBridge bridge(&session);

    bridge.openTitle({ { "title", "Dune: Part Two" }, { "type", "movie" }, { "year", "2024" },
                       { "tmdbId", 693134 }, { "backdrop", "b.jpg" } });
    CHECK(bridge.workTitle() == "Dune: Part Two");
    CHECK(bridge.workType() == "movie");
    CHECK(bridge.workBackdrop() == "b.jpg");
    CHECK(bridge.singleTitleView());
    CHECK(bridge.canGoBack());

    // Back has no grid to show: an empty titles stage, and no work left.
    bridge.back();
    CHECK(bridge.mode() == "titles");
    CHECK_FALSE(bridge.singleTitleView());      // the grid is many titles again
    CHECK(bridge.results().isEmpty());
    CHECK(bridge.workTitle().isEmpty());

    bridge.openTitle({ { "type", "movie" } });     // nothing to search for
    CHECK(bridge.workTitle().isEmpty());
}

TEST_CASE("Search bridge: a title row carries everything the hero reads", "[bridge][search]")
{
    const QVariantMap work{
        { "title", "Resident Evil Requiem" }, { "type", "game" }, { "year", "2026" },
        { "poster", "p.jpg" }, { "backdrop", "b.jpg" }, { "tmdbId", 0 },
        { "genres", QStringList{ "Shooter" } }, { "maker", "Capcom" } };
    const QVariantMap row = SearchBridgeUtil::titleRowFromWork(work);
    // The backdrop was once dropped here, so every picked title opened on its
    // poster stretched across the hero.
    CHECK(row.value("backdrop").toString() == "b.jpg");
    CHECK(row.value("genres").toStringList() == QStringList{ "Shooter" });
    CHECK(row.value("maker").toString() == "Capcom");
    CHECK(row.value("name").toString() == "Resident Evil Requiem");
    CHECK(row.value("isTitle").toBool());
}

// ============================================================================
//  QmlSettingsBridge: pairing flag derives from QSettings (post-keychain move)
// ============================================================================
TEST_CASE("Settings bridge: pairingActive reflects settings, not the keychain", "[bridge][settings]")
{
    app();
    QSettings st;
    st.setValue("webUiEnabled", false);              // keep the ctor from starting a server
    SessionManager session;
    QmlSettingsBridge bridge(&session, nullptr);     // no engine: applyWebUi() early-returns

    REQUIRE(bridge.webUiUser() == QStringLiteral("admin"));
    REQUIRE_FALSE(bridge.pairingActive());

    st.setValue("webUiEnabled", true);
    st.setValue("webUiRemoteAccess", true);
    st.setValue("webUiPasswordHash", QStringLiteral("deadbeef"));
    REQUIRE(bridge.pairingActive());

    st.setValue("webUiPasswordHash", QString());     // no credential → not paired
    REQUIRE_FALSE(bridge.pairingActive());

    st.setValue("webUiEnabled", false);
    st.setValue("webUiRemoteAccess", false);
}

// ============================================================================
//  QmlPosterModel / QmlTorrentFilterProxy: empty-model contract
// ============================================================================
TEST_CASE("Poster model: empty model, roles defined", "[bridge][model]")
{
    app();
    SessionManager session;
    MetadataResolver resolver;
    QmlPosterModel model(&session, &resolver);

    REQUIRE(model.rowCount() == 0);
    REQUIRE_FALSE(model.roleNames().isEmpty());

    QmlTorrentFilterProxy proxy;
    proxy.setSourceModel(&model);
    REQUIRE(proxy.rowCount() == 0);
}

// ============================================================================
//  QmlSessionBridge with a REAL loaded torrent: the methods that need content
// ============================================================================
TEST_CASE("Session bridge: a loaded torrent exposes and mutates files/trackers", "[bridge][session][torrent]")
{
    app();
    QTemporaryDir tmp;
    REQUIRE(tmp.isValid());
    const QString torrentPath = makeFixtureTorrent(tmp.path());
    QDir().mkpath(tmp.path() + "/dl");

    SessionManager session;
    MetadataResolver resolver;
    QmlSessionBridge bridge(&session, &resolver);

    session.addTorrent(torrentPath, tmp.path() + "/dl");
    REQUIRE(pumpUntil([&] { return session.torrentCount() == 1; }));

    bridge.setSelectedRows({0});
    REQUIRE(bridge.hasSelection());

    // --- read side (from the torrent metadata, deterministic once loaded) ---
    REQUIRE_FALSE(bridge.selectedName().isEmpty());
    REQUIRE_FALSE(bridge.selectedHash().isEmpty());
    REQUIRE_FALSE(bridge.selectedSize().isEmpty());

    // bat_fixture/ { a.txt, sub/ { b.txt } }: the files tab is a tree
    QVariantList files = bridge.selectedFiles();
    REQUIRE(files.size() == 4);
    REQUIRE(bridge.selectedFileCount() == 2);
    const QVariantMap root = files.value(0).toMap();
    CHECK(root.value("dir").toBool());
    CHECK(root.value("files").toInt() == 2);
    CHECK(root.value("wanted").toInt() == 2);

    const int trackers0 = bridge.selectedTrackers().size();
    REQUIRE(trackers0 >= 1);                              // the tracker baked in at create

    // --- per-file priority ---
    // --- a folder's priority goes to every file under it ---
    bridge.setSelectedFilesPriority({ 0, 1, 99, -1 }, 0);   // out-of-range indices are ignored
    REQUIRE(pumpUntil([&] {
        const QVariantMap r = bridge.selectedFiles().value(0).toMap();
        return r.value("priority").toInt() == 0 && r.value("wanted").toInt() == 0;
    }));
    bridge.setSelectedFilesPriority({ 0 }, 4);
    REQUIRE(pumpUntil([&] {
        const QVariantMap r = bridge.selectedFiles().value(0).toMap();
        return r.value("priority").toInt() == -1 && r.value("wanted").toInt() == 1;
    }));

    // --- add / remove tracker ---
    bridge.addTrackerToSelected("udp://added.test:80/announce");
    REQUIRE(pumpUntil([&] { return bridge.selectedTrackers().size() > trackers0; }));
    bridge.removeTrackerFromSelected("udp://added.test:80/announce");
    REQUIRE(pumpUntil([&] { return bridge.selectedTrackers().size() == trackers0; }));

    // --- rename a file (async libtorrent file_renamed alert) ---
    bridge.renameSelectedFile(0, "renamed_fixture.txt");
    REQUIRE(pumpUntil([&] {
        const QVariantList fl = bridge.selectedFiles();
        for (const QVariant &v : fl)
            if (v.toMap().value("path").toString().contains("renamed_fixture"))
                return true;
        return false;
    }));
}

// Renamed to just the title, the film lost ".mkv": no Watch in its menu any more.
TEST_CASE("Session bridge: renaming a single file keeps its extension", "[bridge][session][rename]")
{
    app();
    QTemporaryDir tmp;
    REQUIRE(tmp.isValid());
    const QString film = tmp.path() + "/Some.Film.2026.1080p.mkv";
    { QFile f(film); REQUIRE(f.open(QIODevice::WriteOnly)); f.write(QByteArray(400, 'r')); }
    lt::file_storage fs;
    lt::add_files(fs, film.toStdString());
    lt::create_torrent ct(fs, 16384, lt::create_torrent::v1_only);
    ct.set_priv(true);
    lt::set_piece_hashes(ct, tmp.path().toStdString());
    std::vector<char> buf;
    lt::bencode(std::back_inserter(buf), ct.generate());
    const QString torrentPath = tmp.path() + "/film.torrent";
    { QFile f(torrentPath); REQUIRE(f.open(QIODevice::WriteOnly)); f.write(buf.data(), static_cast<qsizetype>(buf.size())); }
    QDir().mkpath(tmp.path() + "/dl");

    SessionManager session;
    MetadataResolver resolver;
    QmlSessionBridge bridge(&session, &resolver);
    const int base = session.torrentCount();   // earlier cases share the sandboxed resume data
    session.addTorrent(torrentPath, tmp.path() + "/dl");
    REQUIRE(pumpUntil([&] { return session.torrentCount() == base + 1; }));
    bridge.setSelectedRows({base});
    auto path = [&] { return bridge.selectedFiles().value(0).toMap().value("path").toString(); };

    bridge.renameSelected("Some Film");
    pumpUntil([&] { return path().startsWith("Some Film"); });
    CHECK(path() == "Some Film.mkv");
    // An extension typed by hand is not doubled.
    bridge.renameSelected("Other Film.MKV");
    pumpUntil([&] { return path().startsWith("Other Film"); });
    CHECK(path() == "Other Film.MKV");
}

// ============================================================================
//  Session bridge: removing a multi-row selection removes every row, not just
//  one (reported by a user: "deleting several selected items only removes one
//  at a time").
// ============================================================================
TEST_CASE("Session bridge: removeSelected removes every row in a multi-selection", "[bridge][session][remove]")
{
    app();
    QTemporaryDir tmp;
    REQUIRE(tmp.isValid());
    QDir().mkpath(tmp.path() + "/dl");

    SessionManager session;
    MetadataResolver resolver;
    QmlSessionBridge bridge(&session, &resolver);

    // other test cases in this binary share the same sandboxed resume-data dir
    // and may leave torrents behind, so compare against a baseline instead of
    // an absolute count.
    const int base = session.torrentCount();

    for (const QString &tag : {QStringLiteral("a"), QStringLiteral("b"), QStringLiteral("c")})
        session.addTorrent(makeFixtureTorrent(tmp.path(), tag), tmp.path() + "/dl");
    REQUIRE(pumpUntil([&] { return session.torrentCount() == base + 3; }));

    QList<int> rows;
    for (int i = base; i < base + 3; ++i) rows << i;
    bridge.setSelectedRows(rows);
    REQUIRE(bridge.hasSelection());
    bridge.removeSelected();

    REQUIRE(pumpUntil([&] { return session.torrentCount() == base; }));
}

// ============================================================================
//  SessionManager: speed/queue/network prefs persist across a "restart"
//  Regression: the QWidget→QML migration left these setters writing only to the
//  live libtorrent session (never QSettings) and the ctor never reloaded them,
//  so every limit reset to 0/default on relaunch ("settings don't save").
// ============================================================================
TEST_CASE("Session: speed/queue/network prefs survive a restart", "[bridge][session][persist]")
{
    app();
    QSettings("BATorrent", "BATorrent").clear();   // self-contained: don't inherit or leak state
    {
        SessionManager s;                       // user changes settings...
        s.setUploadLimit(123);
        s.setDownloadLimit(456);
        s.setMaxActiveDownloads(7);
        s.setSeedRatioLimit(2.5f);
        s.setMaxConnections(321);
        s.setDhtEnabled(false);
        s.setEncryptionMode(2);
        s.setPreallocate(true);
        s.setAutoRecheck(true);
        QSettings("BATorrent", "BATorrent").sync();   // flush before the "restart"
    }
    {
        SessionManager s2;                      // ...fresh instance = app relaunch
        // member-backed getters: deterministic right after the ctor's reload
        REQUIRE(s2.uploadLimit() == 123);
        REQUIRE(s2.downloadLimit() == 456);
        REQUIRE(s2.maxActiveDownloads() == 7);
        REQUIRE(s2.seedRatioLimit() == 2.5f);
        REQUIRE(s2.dhtEnabled() == false);
        REQUIRE(s2.encryptionMode() == 2);
        REQUIRE(s2.preallocate() == true);
        REQUIRE(s2.autoRecheck() == true);
    }
    // The keys that drive live libtorrent state are verified at the storage layer
    // (the getter reads the async session, which needn't have settled yet).
    QSettings st("BATorrent", "BATorrent");
    REQUIRE(st.value("maxConnections").toInt() == 321);
    REQUIRE(st.value("uploadLimit").toInt() == 123);
    st.clear();   // leave the store clean for sibling tests / the next run
}

// ============================================================================
//  QmlSettingsBridge: UI bool toggles coerce to a real bool on read.
//  Regression: on the Windows registry a bool round-trips as an int (DWORD), so
//  QML's `settings.get(key) !== false` saw `0 !== false` → true and the splash /
//  close-to-tray toggles ignored being switched off.
// ============================================================================
TEST_CASE("Settings bridge: UI bool toggles read back as real bool", "[bridge][settings][persist]")
{
    app();
    SessionManager s;
    QmlSettingsBridge sb(&s, nullptr);

    // Mimic the Windows DWORD readback: store the toggle as an int, not a bool.
    QSettings().setValue(QStringLiteral("showSplash"), 0);
    QSettings().sync();

    const QVariant v = sb.get(QStringLiteral("showSplash"));
    REQUIRE(v.typeId() == QMetaType::Bool);          // coerced: not the raw int 0
    REQUIRE(v.toBool() == false);
    REQUIRE_FALSE(v.toBool() != false);              // the exact compare QML relies on

    sb.set(QStringLiteral("showSplash"), true);
    REQUIRE(sb.get(QStringLiteral("showSplash")).toBool() == true);

    // An unset toggle stays invalid so QML's own `on:` default still applies.
    QSettings().remove(QStringLiteral("randomPort"));
    QSettings().sync();
    REQUIRE_FALSE(sb.get(QStringLiteral("randomPort")).isValid());
}

// Regression: with the engine in a child process the bridge has no session and
// returned every key raw. The registry hands a bool back as the string "true",
// so `welcomeShown !== true` held and the setup wizard opened on every start.
TEST_CASE("Settings bridge: split mode coerces UI bools too", "[bridge][settings][persist]")
{
    app();
    QmlSettingsBridge sb(nullptr, nullptr);   // split engine: no in-process session

    QSettings().setValue(QStringLiteral("welcomeShown"), QStringLiteral("true"));
    QSettings().setValue(QStringLiteral("showSplash"), QStringLiteral("false"));
    QSettings().sync();

    const QVariant w = sb.get(QStringLiteral("welcomeShown"));
    REQUIRE(w.typeId() == QMetaType::Bool);
    REQUIRE(w.toBool() == true);
    const QVariant sp = sb.get(QStringLiteral("showSplash"));
    REQUIRE(sp.typeId() == QMetaType::Bool);
    REQUIRE(sp.toBool() == false);

    QSettings().remove(QStringLiteral("welcomeShown"));
    QSettings().remove(QStringLiteral("showSplash"));
    QSettings().sync();
}

TEST_CASE("Settings bridge: a Polish subtitle choice outlives a restart", "[bridge][settings][persist]")
{
    app();
    {
        QmlSettingsBridge sb(nullptr, nullptr);
        sb.set(QStringLiteral("subLangs"), QStringLiteral("pl,en"));   // Settings: auto-subtitle order
        sb.set(QStringLiteral("subtitleLangs"), QStringLiteral("pl"));  // player: online search pick
    }
    QmlSettingsBridge fresh(nullptr, nullptr);
    REQUIRE(fresh.get(QStringLiteral("subLangs")).toString() == QLatin1String("pl,en"));
    REQUIRE(fresh.get(QStringLiteral("subtitleLangs")).toString() == QLatin1String("pl"));

    QSettings().remove(QStringLiteral("subLangs"));
    QSettings().remove(QStringLiteral("subtitleLangs"));
    QSettings().sync();
}

// ============================================================================
//  playFile / streamUrl / clearResume: behaviour that broke before
// ============================================================================
static QString stripIncompleteSuffix(QString path)
{
    if (path.endsWith(QStringLiteral(".!bt"))) path.chop(4);
    return path;
}

static int findVideoFileIndex(const std::vector<FileInfo> &files)
{
    for (int i = 0; i < int(files.size()); ++i) {
        const QString mp = stripIncompleteSuffix(files[size_t(i)].path);
        if (mp.endsWith(QStringLiteral(".mkv"), Qt::CaseInsensitive)
            || mp.endsWith(QStringLiteral(".mp4"), Qt::CaseInsensitive))
            return i;
    }
    return -1;
}

TEST_CASE("playFile: no-op when port unset, hash missing, or index OOB",
          "[bridge][playback][playFile]")
{
    app();
    QTemporaryDir tmp;
    REQUIRE(tmp.isValid());
    QDir().mkpath(tmp.path() + "/dl");

    SessionManager session;
    MetadataResolver resolver;
    QmlSessionBridge bridge(&session, &resolver);

    const int base = session.torrentCount();
    const QString torrentPath = makeVideoFixtureTorrent(tmp.path(), QStringLiteral("noop"));
    session.addTorrent(torrentPath, tmp.path() + "/dl");
    REQUIRE(pumpUntil([&] { return session.torrentCount() == base + 1; }));

    const int row = base;
    const QString hash = session.torrentHashAt(row);
    REQUIRE_FALSE(hash.isEmpty());
    REQUIRE(pumpUntil([&] { return int(session.filesAt(row).size()) >= 2; }));
    const int nFiles = int(session.filesAt(row).size());

    QSignalSpy spy(&bridge, &QmlSessionBridge::openPlayer);

    bridge.playFile(hash, 0);                                 // port still 0
    bridge.playFile(QStringLiteral("deadbeef"), 0);           // unknown hash
    bridge.setStreamPort(18765);
    bridge.playFile(hash, -1);
    bridge.playFile(hash, nFiles);
    REQUIRE(spy.count() == 0);
}

// "Skip the VPN" is refused while a player has the torrent open, and only
// then: closing the player is what the message asks for, and it used to
// change nothing until the app was restarted.
TEST_CASE("Session bridge: the VPN switch waits for the player, and no longer", "[bridge][session][route]")
{
    app();
    QTemporaryDir tmp;
    REQUIRE(tmp.isValid());
    QDir().mkpath(tmp.path() + "/dl");
    SessionManager session;
    MetadataResolver resolver;
    QmlSessionBridge bridge(&session, &resolver);
    const int row = session.torrentCount();
    session.addTorrent(makeVideoFixtureTorrent(tmp.path(), QStringLiteral("route")), tmp.path() + "/dl");
    REQUIRE(pumpUntil([&] { return session.torrentCount() == row + 1; }));
    const QString hash = session.torrentHashAt(row);
    REQUIRE(pumpUntil([&] { return findVideoFileIndex(session.filesAt(row)) >= 0; }));
    const int video = findVideoFileIndex(session.filesAt(row));

    StreamServer server(&session, nullptr);
    REQUIRE(server.start());
    bridge.setStreamReading([&](const QString &h) { return server.isReading(h); });
    bridge.setSelectedRows({ row });

    QTcpSocket player;
    player.setProxy(QNetworkProxy::NoProxy);
    player.connectToHost(QStringLiteral("127.0.0.1"), server.port());
    REQUIRE(pumpUntil([&] { return player.state() == QAbstractSocket::ConnectedState; }));
    player.write(QStringLiteral("GET /stream/%1/%2 HTTP/1.1\r\n\r\n").arg(hash).arg(video).toUtf8());
    REQUIRE(pumpUntil([&] { return server.isReading(hash); }));
    CHECK_FALSE(bridge.setSelectedDirect(true));

    player.abort();                                             // the player is closed
    REQUIRE(pumpUntil([&] { return !server.isReading(hash); }));
    CHECK(bridge.setSelectedDirect(true));
    REQUIRE(pumpUntil([&] { return session.torrentAt(row).direct; }));
    session.removeTorrent(row, false);
}

TEST_CASE("playFile: emits stream URL, only that file wanted, not sequential",
          "[bridge][playback][playFile]")
{
    app();
    QTemporaryDir tmp;
    REQUIRE(tmp.isValid());
    QDir().mkpath(tmp.path() + "/dl");

    SessionManager session;
    MetadataResolver resolver;
    QmlSessionBridge bridge(&session, &resolver);

    const int base = session.torrentCount();
    const QString torrentPath = makeVideoFixtureTorrent(tmp.path(), QStringLiteral("play"));
    session.addTorrent(torrentPath, tmp.path() + "/dl");
    REQUIRE(pumpUntil([&] { return session.torrentCount() == base + 1; }));

    const int row = base;
    const QString hash = session.torrentHashAt(row);
    REQUIRE_FALSE(hash.isEmpty());
    REQUIRE(pumpUntil([&] { return findVideoFileIndex(session.filesAt(row)) >= 0; }));
    const int videoIdx = findVideoFileIndex(session.filesAt(row));
    REQUIRE(videoIdx >= 0);

    constexpr quint16 port = 18766;
    bridge.setStreamPort(port);
    QSignalSpy spy(&bridge, &QmlSessionBridge::openPlayer);
    bridge.playFile(hash, videoIdx);
    REQUIRE(spy.count() == 1);

    const QString url = spy.at(0).at(0).toString();
    const QString emittedHash = spy.at(0).at(2).toString();
    const int emittedIdx = spy.at(0).at(3).toInt();
    REQUIRE(emittedHash == hash);
    REQUIRE(emittedIdx == videoIdx);
    REQUIRE(url == QStringLiteral("http://127.0.0.1:%1/stream/%2/%3")
                       .arg(port).arg(hash).arg(videoIdx));
    static const QRegularExpression re(
        QStringLiteral("^http://127\\.0\\.0\\.1:\\d+/stream/[0-9a-fA-F]+/\\d+$"));
    REQUIRE(re.match(url).hasMatch());

    // Streaming leaves strict order off: the engine's deadline window and
    // position-based piece priorities feed the player, and outside them
    // rarest-first gets more out of the swarm.
    REQUIRE(pumpUntil([&] {
        if (session.isSequentialDownload(row)) return false;
        const auto files = session.filesAt(row);
        if (videoIdx >= int(files.size())) return false;
        if (files[size_t(videoIdx)].priority != 7) return false;
        for (int i = 0; i < int(files.size()); ++i) {
            if (i == videoIdx) continue;
            if (files[size_t(i)].priority != 0) return false;
        }
        return true;
    }));
}

TEST_CASE("streamUrl: empty without port or video; shape picks largest video",
          "[bridge][playback][streamUrl]")
{
    app();
    QTemporaryDir tmp;
    REQUIRE(tmp.isValid());
    QDir().mkpath(tmp.path() + "/dl");

    SessionManager session;
    MetadataResolver resolver;
    QmlSessionBridge bridge(&session, &resolver);

    // Text-only fixture → no video → empty even with a port.
    {
        const int base = session.torrentCount();
        const QString path = makeFixtureTorrent(tmp.path(), QStringLiteral("txt"));
        session.addTorrent(path, tmp.path() + "/dl");
        REQUIRE(pumpUntil([&] { return session.torrentCount() == base + 1; }));
        const int row = base;
        REQUIRE(bridge.streamUrl(row).isEmpty());           // port 0
        bridge.setStreamPort(18767);
        REQUIRE(bridge.streamUrl(row).isEmpty());           // no video leaf
        REQUIRE(bridge.streamUrl(-1).isEmpty());
        REQUIRE(bridge.streamUrl(session.torrentCount()).isEmpty());
    }

    const int base = session.torrentCount();
    const QString vpath = makeVideoFixtureTorrent(tmp.path(), QStringLiteral("url"));
    session.addTorrent(vpath, tmp.path() + "/dl");
    REQUIRE(pumpUntil([&] { return session.torrentCount() == base + 1; }));
    const int row = base;
    const QString hash = session.torrentHashAt(row);
    REQUIRE(pumpUntil([&] { return findVideoFileIndex(session.filesAt(row)) >= 0; }));
    const int videoIdx = findVideoFileIndex(session.filesAt(row));
    REQUIRE(videoIdx >= 0);

    constexpr quint16 port = 18767;
    bridge.setStreamPort(port);
    const QString url = bridge.streamUrl(row);
    REQUIRE(url == QStringLiteral("http://127.0.0.1:%1/stream/%2/%3")
                       .arg(port).arg(hash).arg(videoIdx));
}

TEST_CASE("clearResume: removes resume_ hash_index and _dur/_at sidecars",
          "[bridge][playback][clearResume]")
{
    app();
    SessionManager session;
    MetadataResolver resolver;
    QmlSessionBridge bridge(&session, &resolver);

    const QString hash = QStringLiteral("abcdef0123456789abcdef0123456789abcdef01");
    constexpr int fileIndex = 3;
    const QString rk = QStringLiteral("resume_%1_%2").arg(hash).arg(fileIndex);
    QSettings s;
    s.setValue(rk, 42.5);
    s.setValue(rk + QStringLiteral("_dur"), 1200.0);
    s.setValue(rk + QStringLiteral("_at"), qint64(1700000000));
    s.sync();
    REQUIRE(s.contains(rk));
    REQUIRE(s.contains(rk + QStringLiteral("_dur")));
    REQUIRE(s.contains(rk + QStringLiteral("_at")));

    bridge.clearResume(hash, fileIndex);
    s.sync();
    REQUIRE_FALSE(s.contains(rk));
    REQUIRE_FALSE(s.contains(rk + QStringLiteral("_dur")));
    REQUIRE_FALSE(s.contains(rk + QStringLiteral("_at")));
}

// A magnet carries its info-hash in the URI, so a re-add is knowable before any
// metadata arrives. Without the guard, add_torrent hands back the EXISTING
// handle and it lands in m_torrents twice: two rows reading one handle (same
// size/speed/progress), and removing either strands the other.
TEST_CASE("addMagnet rejects a duplicate info-hash", "[session][add][magnet]")
{
    app();
    QTemporaryDir tmp;
    REQUIRE(tmp.isValid());
    QDir().mkpath(tmp.path() + "/dl");

    SessionManager session;
    const int base = session.torrentCount();

    // Same info-hash, different tracker/display-name: the "same content from
    // two sources" case: one torrent, two magnet links.
    const QString hash = QStringLiteral("85360c42e678d8f814c54b448f9e49b5db93db8f");
    const QString first  = QStringLiteral("magnet:?xt=urn:btih:%1&dn=Source+A").arg(hash);
    const QString second = QStringLiteral("magnet:?xt=urn:btih:%1&dn=Source+B"
                                          "&tr=udp%3A%2F%2Ftracker.example%3A80").arg(hash);

    session.addMagnet(first, tmp.path() + "/dl", QString(), 0);
    REQUIRE(session.torrentCount() == base + 1);

    session.addMagnet(second, tmp.path() + "/dl", QString(), 0);
    REQUIRE(session.torrentCount() == base + 1);

    // A genuinely different hash still gets through.
    const QString other = QStringLiteral("magnet:?xt=urn:btih:"
        "1111111111111111111111111111111111111111&dn=Other");
    session.addMagnet(other, tmp.path() + "/dl", QString(), 0);
    REQUIRE(session.torrentCount() == base + 2);

    QDir(QDir(QStandardPaths::writableLocation(QStandardPaths::AppDataLocation))
             .filePath("resume")).removeRecursively();
}

// ============================================================================
//  QmlPosterModel: the grid and the list read the same row
// ============================================================================

// Reported on 4.8.0: the same torrent showed "Seeding" in grid view and
// "Downloading" in classic view. Both views are fed by this one model: the
// grid off StateKeyRole, the list off StateStringRole: and the two roles were
// produced by independent code paths that could disagree.
//
// This is the layer the earlier fix was missing. torrentHasWork() had a unit
// test and it passed while the symptom stayed alive on screen, because nothing
// exercised the roles the UI actually binds to.
TEST_CASE("Poster model: the state key and the state label agree on every row",
          "[bridge][model][regression][state]")
{
    app();
    QTemporaryDir tmp;
    REQUIRE(tmp.isValid());
    // Tagged: an untagged fixture has the same info-hash as the one the
    // selection test adds, and the second add is rejected as a duplicate.
    const QString torrentPath = makeFixtureTorrent(tmp.path(), QStringLiteral("state"));
    QDir().mkpath(tmp.path() + "/dl");

    SessionManager session;
    MetadataResolver resolver;
    QmlPosterModel model(&session, &resolver);

    // Earlier cases leave resume data behind, so this session may already hold
    // torrents. That is useful here: more rows, more states to check.
    const int before = session.torrentCount();
    session.addTorrent(torrentPath, tmp.path() + "/dl");
    REQUIRE(pumpUntil([&] { return session.torrentCount() > before; }));
    model.refreshFull();
    REQUIRE(model.rowCount() == session.torrentCount());

    const QString downloading = tr_(QStringLiteral("state_downloading"));
    const QString seeding     = tr_(QStringLiteral("state_seeding"));

    for (int r = 0; r < model.rowCount(); ++r) {
        INFO("row " << r);
        const QModelIndex row = model.index(r, 0);
        const QString key   = model.data(row, QmlPosterModel::StateKeyRole).toString();
        const QString label = model.data(row, QmlPosterModel::StateStringRole).toString();
        REQUIRE_FALSE(key.isEmpty());
        REQUIRE_FALSE(label.isEmpty());

        // The contradiction itself: the grid must not be able to call a row
        // "seeding" while the list prints the downloading label for it.
        if (key == QStringLiteral("seeding"))
            CHECK(label != downloading);
        if (label == seeding)
            CHECK(key == QStringLiteral("seeding"));

        // And the general invariant: when the key carries a label of its own,
        // that is the label on the row. "queued" is excluded only because its
        // label takes the position as an argument.
        const QString labelKey = torrentStateLabelKey(session.torrentAt(r));
        if (!labelKey.isEmpty() && labelKey != QStringLiteral("state_queued")) {
            INFO("state key: " << key.toStdString());
            CHECK(label == tr_(labelKey));
        }
    }

    // Drive one row to a state the classification owns and libtorrent's enum
    // knows nothing about. If the label wiring is removed from torrentAt(),
    // stateString is left empty and the REQUIRE above fails on every row.
    const int added = session.torrentCount() - 1;
    session.markCompleted(added);
    model.refreshFull();

    const QModelIndex doneRow = model.index(added, 0);
    CHECK(model.data(doneRow, QmlPosterModel::StateKeyRole).toString()
          == QStringLiteral("completed"));
    CHECK(model.data(doneRow, QmlPosterModel::StateStringRole).toString()
          == tr_(QStringLiteral("state_completed")));
    CHECK(model.data(doneRow, QmlPosterModel::StateStringRole).toString() != seeding);
}

namespace {
// Reads a row's hash the way a card does: once when the row appears, again
// only when the model says that row changed. Whatever the model announces
// has to leave this equal to what the model now answers.
struct RowMirror {
    const QAbstractItemModel *m;
    QStringList rows;
    QString at(int r) const { return m->data(m->index(r, 0), QmlPosterModel::InfoHashRole).toString(); }
    void reload() { rows.clear(); for (int r = 0; r < m->rowCount(); ++r) rows << at(r); }
    explicit RowMirror(QAbstractItemModel *model) : m(model)
    {
        reload();
        QObject::connect(model, &QAbstractItemModel::rowsInserted, model, [this](const QModelIndex &, int a, int b) {
            for (int r = a; r <= b; ++r) rows.insert(r, at(r));
        });
        QObject::connect(model, &QAbstractItemModel::rowsRemoved, model, [this](const QModelIndex &, int a, int b) {
            rows.remove(a, b - a + 1);
        });
        QObject::connect(model, &QAbstractItemModel::rowsMoved, model,
                         [this](const QModelIndex &, int a, int, const QModelIndex &, int dest) {
            rows.move(a, dest > a ? dest - 1 : dest);
        });
        QObject::connect(model, &QAbstractItemModel::modelReset, model, [this] { reload(); });
        QObject::connect(model, &QAbstractItemModel::dataChanged, model,
                         [this](const QModelIndex &tl, const QModelIndex &br, const QList<int> &roles) {
            if (!roles.isEmpty() && !roles.contains(QmlPosterModel::InfoHashRole)) return;
            for (int r = tl.row(); r <= br.row() && r < rows.size(); ++r) rows[r] = at(r);
        });
    }
    QStringList truth() const { QStringList t; for (int r = 0; r < m->rowCount(); ++r) t << at(r); return t; }
};
} // namespace

// Reported 2026-11-07: in Downloads, two Loki cards were gone and in their
// place sat second copies of other cards, with the footer still counting every
// torrent. A row reads its torrent by position, and when the session's list
// shifted without a removal or an append at the end, nothing told the views:
// the tick only resends the live roles, so the cards kept the old row's name
// and cover. The model now notices the shift by hash and announces it.
TEST_CASE("Poster model: a card follows its torrent when the list shifts under it",
          "[bridge][model][regression]")
{
    app();
    QTemporaryDir tmp;
    REQUIRE(tmp.isValid());
    QDir().mkpath(tmp.path() + "/dl");

    SECTION("a torrent added before a direct download") {
        // Direct downloads sit after the torrents, so a new torrent lands
        // before them, not at the end.
        httptest::RangeServer server(httptest::makePayload(5000));
        REQUIRE(server.listen(QHostAddress::LocalHost));
        HttpDownloadManager http;
        SessionManager inner;
        while (inner.torrentCount() > 0) inner.removeTorrent(0, false, true);
        while (http.count() > 0) http.remove(http.at(0)->id(), false);
        http.add(server.url(), tmp.path());
        HttpMergeEngine merged(&inner, &http);
        MetadataResolver resolver;
        QmlPosterModel model(&merged, &resolver);
        RowMirror cards(&model);
        REQUIRE(cards.rows.size() == 1);

        inner.addTorrent(makeFixtureTorrent(tmp.path(), QStringLiteral("shiftHttp")), tmp.path() + "/dl");
        REQUIRE(pumpUntil([&] { return inner.torrentCount() == 1; }));
        model.refresh();
        REQUIRE(model.rowCount() == 2);
        CHECK(cards.rows == cards.truth());
        CHECK(cards.rows.at(1) == bat::httpRowHash(http.at(0)->id()));
    }

    SECTION("the session reorders its list on its own") {
        // A queue move made in the engine reaches this process only as a new
        // snapshot, with the same count and the rows in another order.
        SessionManager session;
        while (session.torrentCount() > 0) session.removeTorrent(0, false, true);
        session.addTorrent(makeFixtureTorrent(tmp.path(), QStringLiteral("shiftA")), tmp.path() + "/dl");
        session.addTorrent(makeFixtureTorrent(tmp.path(), QStringLiteral("shiftB")), tmp.path() + "/dl");
        REQUIRE(pumpUntil([&] { return session.torrentCount() == 2; }));
        MetadataResolver resolver;
        QmlPosterModel model(&session, &resolver);
        RowMirror cards(&model);
        const QStringList before = cards.rows;
        REQUIRE(before.size() == 2);

        session.setTorrentQueuePosition(1, 0);
        model.refresh();
        CHECK(cards.rows == cards.truth());
        CHECK(cards.rows == QStringList{before.at(1), before.at(0)});

        // and a removal the views hear of only from the next refresh
        session.removeTorrent(0, false, true);
        model.refresh();
        CHECK(cards.rows == cards.truth());
        CHECK(cards.rows == QStringList{before.at(0)});
        while (session.torrentCount() > 0) session.removeTorrent(0, false, true);
    }
}

// A file that is not a title still has a place: TeoVeo's installers, disc
// images and archives sat in no category, so only "Movies" ever showed.
TEST_CASE("categoryForExtension sorts files that are not titles", "[bridge][category]")
{
    CHECK(QmlPosterModel::categoryForExtension("iso") == "Compressed");   // with the archives, as asked
    CHECK(QmlPosterModel::categoryForExtension("ZIP") == "Compressed");
    CHECK(QmlPosterModel::categoryForExtension("exe") == "Apps");
    CHECK(QmlPosterModel::categoryForExtension("flac") == "Music");
    CHECK(QmlPosterModel::categoryForExtension("png") == "Images");
    CHECK(QmlPosterModel::categoryForExtension("pdf") == "Documents");
    CHECK(QmlPosterModel::categoryForExtension("torrent") == "Torrent");
    // a video is named by what it is (a movie, an episode), not by its type
    CHECK(QmlPosterModel::categoryForExtension("mkv").isEmpty());
    CHECK(QmlPosterModel::categoryForExtension("").isEmpty());
    CHECK(QmlPosterModel::categoryForExtension("nfo").isEmpty());
}

// A tester's filter counts stayed at 1 after the last item went: the engine sent
// no update while the library was empty, and the app (in split mode) kept the
// old list. One more update goes out as it empties, then it is quiet again.
TEST_CASE("Session: one update goes out as the library empties", "[session][tick]")
{
    app();
    QTemporaryDir tmp;
    REQUIRE(tmp.isValid());
    QDir().mkpath(tmp.path() + "/dl");

    SessionManager session;
    while (session.torrentCount() > 0) session.removeTorrent(0, false, true);
    session.addTorrent(makeFixtureTorrent(tmp.path(), QStringLiteral("empties")), tmp.path() + "/dl");
    REQUIRE(pumpUntil([&] { return session.torrentCount() == 1; }));

    QSignalSpy updates(&session, &SessionManager::torrentsUpdated);
    session.removeTorrent(0, false, true);
    REQUIRE(session.torrentCount() == 0);
    // the tick is once a second
    REQUIRE(pumpUntil([&] { return updates.count() > 0; }, 3000));
    const int afterEmpty = updates.count();
    pumpUntil([] { return false; }, 2500);
    CHECK(updates.count() == afterEmpty);
}

// Several items selected, all paused: the toolbar reads Resume. It only did for one.
TEST_CASE("Session bridge: allSelectedPaused covers a multi-selection", "[bridge][session]")
{
    app();
    QTemporaryDir tmp;
    REQUIRE(tmp.isValid());
    QDir().mkpath(tmp.path() + "/dl");

    SessionManager session;
    MetadataResolver resolver;
    QmlSessionBridge bridge(&session, &resolver);
    const int base = session.torrentCount();
    for (const QString &tag : {QStringLiteral("p1"), QStringLiteral("p2")})
        session.addTorrent(makeFixtureTorrent(tmp.path(), tag), tmp.path() + "/dl");
    REQUIRE(pumpUntil([&] { return session.torrentCount() == base + 2; }));

    bridge.setSelectedRows({base, base + 1});
    session.pauseTorrent(base);
    session.pauseTorrent(base + 1);
    REQUIRE(pumpUntil([&] { return session.torrentAt(base).paused && session.torrentAt(base + 1).paused; }));
    CHECK(bridge.allSelectedPaused());

    session.resumeTorrent(base + 1);
    REQUIRE(pumpUntil([&] { return !session.torrentAt(base + 1).paused; }));
    CHECK_FALSE(bridge.allSelectedPaused());
}

// The carousel's resume list asks the engine for the libraries over a call that
// runs the event loop. Built inside the getter, a tick arriving meanwhile
// re-ran the bindings reading it, and QML logged a binding loop on every start.
// The getter hands back the last list; the rebuild runs afterwards.
TEST_CASE("Session bridge: resumeItems is built outside the getter", "[bridge][session][games]")
{
    app();
    QTemporaryDir dir;
    REQUIRE(dir.isValid());
    const QString exe = dir.filePath(QStringLiteral("Played.exe"));
    { QFile f(exe); REQUIRE(f.open(QIODevice::WriteOnly)); f.write("MZ"); }
    const QString hash = QStringLiteral("6fb1a3cc06b3f82f2f8c544156cdc54e4f08de5c");
    QFile::remove(QDir(QStandardPaths::writableLocation(QStandardPaths::AppDataLocation))
                      .filePath(QStringLiteral("playlog.json")));
    {
        QSettings s;
        s.setValue(QStringLiteral("keptGames/") + hash + QStringLiteral("/name"), QStringLiteral("Played Game"));
        s.setValue(QStringLiteral("gameExe/") + hash, exe);
        s.setValue(QStringLiteral("gamePlayed/") + hash, 1700000000000LL);
    }
    SessionManager session;
    MetadataResolver resolver;
    QmlSessionBridge bridge(&session, &resolver);

    CHECK(bridge.resumeItems().isEmpty());   // nothing built yet, and nothing built here
    QSignalSpy changed(&bridge, &QmlSessionBridge::statsChanged);
    REQUIRE(pumpUntil([&] { return !bridge.resumeItems().isEmpty(); }, 3000));
    CHECK(changed.count() > 0);
    CHECK(bridge.resumeItems().first().toMap().value(QStringLiteral("infoHash")).toString() == hash);
    bridge.forgetGame(hash);
}

// The detail panel's Mark button and the menu's Sequential tick read these from
// bindings. In split mode the answer is a call to the engine that runs the
// event loop, and a tick arriving meanwhile re-ran the binding: QML logged a
// loop. The getters hand back the last answer and ask outside the binding.
TEST_CASE("Session bridge: selectedHasVideo is asked of the engine outside the getter", "[bridge][session]")
{
    app();
    QTemporaryDir tmp;
    REQUIRE(tmp.isValid());
    QDir().mkpath(tmp.path() + "/dl");

    SessionManager session;
    MetadataResolver resolver;
    QmlSessionBridge bridge(&session, &resolver);
    const int base = session.torrentCount();
    session.addTorrent(makeVideoFixtureTorrent(tmp.path(), QStringLiteral("flags")), tmp.path() + "/dl");
    REQUIRE(pumpUntil([&] { return session.torrentCount() == base + 1; }));
    REQUIRE(pumpUntil([&] { return session.torrentHasVideo(base); }));

    bridge.setSelectedRows({base});
    CHECK_FALSE(bridge.selectedHasVideo());   // not asked yet, and not asked here
    QSignalSpy changed(&bridge, &QmlSessionBridge::selectionChanged);
    REQUIRE(pumpUntil([&] { return bridge.selectedHasVideo(); }, 3000));
    CHECK(changed.count() > 0);
    CHECK_FALSE(bridge.selectedIsGame());     // a film: no Install in the menu
    CHECK(bridge.selectedGameState() == -1);

    CHECK_FALSE(bridge.selectedSequential());
    bridge.setSelectedSequential(true);
    CHECK(bridge.selectedSequential());       // the setter keeps the answer current
    // the menu's Force start tick reads the same way
    CHECK_FALSE(bridge.selectedForceStart());
    bridge.setSelectedForceStart(true);
    CHECK(bridge.selectedForceStart());
}

// Copy hands out what gets the item again: a magnet for a torrent, the address
// for a direct download (it copied nothing for those), one per line for several.
// The toolbar and the menu name it by selectedCopyKind.
TEST_CASE("Session bridge: Copy gives a direct download's address and names it", "[bridge][session][copy]")
{
    app();
    QTemporaryDir tmp;
    REQUIRE(tmp.isValid());
    QDir().mkpath(tmp.path() + "/dl");

    httptest::RangeServer server(httptest::makePayload(5000));
    REQUIRE(server.listen(QHostAddress::LocalHost));
    HttpDownloadManager http;
    SessionManager inner;
    while (inner.torrentCount() > 0) inner.removeTorrent(0, false, true);
    inner.addTorrent(makeFixtureTorrent(tmp.path(), QStringLiteral("copy")), tmp.path() + "/dl");
    REQUIRE(pumpUntil([&] { return inner.torrentCount() == 1; }));
    while (http.count() > 0) http.remove(http.at(0)->id(), false);
    http.add(server.url(), tmp.path());
    HttpMergeEngine merged(&inner, &http);
    MetadataResolver resolver;
    QmlSessionBridge bridge(&merged, &resolver);
    REQUIRE(merged.torrentCount() == 2);   // the torrent, then the direct download

    bridge.setSelectedRows({1});
    CHECK(bridge.selectedCopyKind() == QLatin1String("link"));
    bridge.copyMagnetLink();
    CHECK(QGuiApplication::clipboard()->text() == server.url().toString());

    bridge.setSelectedRows({0});
    CHECK(bridge.selectedCopyKind() == QLatin1String("magnet"));

    bridge.setSelectedRows({0, 1});
    CHECK(bridge.selectedCopyKind() == QLatin1String("mixed"));
    bridge.copyMagnetLink();
    const QStringList lines = QGuiApplication::clipboard()->text().split(QLatin1Char('\n'));
    REQUIRE(lines.size() == 2);
    CHECK(lines.at(0).startsWith(QLatin1String("magnet:?")));
    CHECK(lines.at(1) == server.url().toString());
}

// A direct download's right-click menu offered re-check, re-announce, export
// .torrent and seeding rules, and the toolbar offered Pause on one that had
// finished: none of it does anything for a link. The menu and the toolbar ask
// what the selection is made of.
TEST_CASE("Session bridge: the selection says when it is only direct downloads", "[bridge][session][links]")
{
    app();
    QTemporaryDir tmp;
    REQUIRE(tmp.isValid());
    QDir().mkpath(tmp.path() + "/dl");
    httptest::RangeServer server(httptest::makePayload(5000));
    REQUIRE(server.listen(QHostAddress::LocalHost));
    HttpDownloadManager http;
    SessionManager inner;
    while (inner.torrentCount() > 0) inner.removeTorrent(0, false, true);
    inner.addTorrent(makeFixtureTorrent(tmp.path(), QStringLiteral("links")), tmp.path() + "/dl");
    REQUIRE(pumpUntil([&] { return inner.torrentCount() == 1; }));
    while (http.count() > 0) http.remove(http.at(0)->id(), false);
    http.add(server.url(), tmp.path());
    REQUIRE(pumpUntil([&] { return http.at(0)->state() == HttpDownload::State::Completed; }));
    HttpMergeEngine merged(&inner, &http);
    MetadataResolver resolver;
    QmlSessionBridge bridge(&merged, &resolver);
    REQUIRE(merged.torrentCount() == 2);   // the torrent, then the direct download

    bridge.setSelectedRows({1});
    CHECK(bridge.selectedOnlyLinks());
    CHECK(bridge.selectedOnlyFinishedLinks());
    bridge.setSelectedRows({0, 1});
    CHECK_FALSE(bridge.selectedOnlyLinks());
    CHECK_FALSE(bridge.selectedOnlyFinishedLinks());
    bridge.setSelectedRows({0});
    CHECK_FALSE(bridge.selectedOnlyLinks());
}

// Ctrl+V on a copied download link said "Copy a magnet link or .torrent URL
// first". A link goes to the Add window, which shows what it is before adding
// (a page's address would otherwise download its HTML); only text that is no
// link at all gets the toast.
TEST_CASE("Session bridge: Ctrl+V on a download link opens Add with it", "[bridge][session][clipboard]")
{
    app();
    SessionManager session;
    MetadataResolver resolver;
    QmlSessionBridge bridge(&session, &resolver);
    QSignalSpy toasts(&bridge, &QmlSessionBridge::toast);

    const QString link = QStringLiteral("https://example.com/files/ABDownloadManager_1.11.1_windows_x64.exe");
    QGuiApplication::clipboard()->setText(link);
    CHECK(bridge.smartPaste() == link);
    CHECK(toasts.isEmpty());

    QGuiApplication::clipboard()->setText(QStringLiteral("just some words"));
    CHECK(bridge.smartPaste().isEmpty());
    CHECK(toasts.size() == 1);
}

// The copied magnet popped the Add prompt once; cancelled, the Add button came
// up empty although the magnet was still on the clipboard.
TEST_CASE("Session bridge: Add offers the copied magnet again after its prompt was cancelled", "[bridge][session][clipboard]")
{
    app();
    SessionManager session;
    MetadataResolver resolver;
    QmlSessionBridge bridge(&session, &resolver);
    const QString magnet = QStringLiteral("magnet:?xt=urn:btih:0123456789abcdef0123456789abcdef01234567&dn=Film");
    QGuiApplication::clipboard()->setText(magnet);
    CHECK(bridge.clipboardMagnetIfNew() == magnet);
    CHECK(bridge.clipboardMagnetIfNew().isEmpty());   // the prompt is offered once
    CHECK(bridge.clipboardMagnet() == magnet);          // the Add button still finds it
    QGuiApplication::clipboard()->setText(QStringLiteral("not a link"));
    CHECK(bridge.clipboardMagnet().isEmpty());
}

// After a film, the player offers the next one of its TMDB collection: the
// library's copy when there is one, else what TMDB says comes next.
TEST_CASE("Search util: filmAfter picks the next film of a collection", "[bridge][search][collection]")
{
    const QVariantList films = { QVariantMap{{"tmdbId", 671}, {"title", "Stone"}},
                                 QVariantMap{{"tmdbId", 672}, {"title", "Chamber"}},
                                 QVariantMap{{"tmdbId", 673}, {"title", "Azkaban"}} };
    CHECK(SearchBridgeUtil::filmAfter(films, 671).value("tmdbId").toInt() == 672);
    CHECK(SearchBridgeUtil::filmAfter(films, 672).value("title").toString() == QStringLiteral("Azkaban"));
    CHECK(SearchBridgeUtil::filmAfter(films, 673).isEmpty());   // the last
    CHECK(SearchBridgeUtil::filmAfter(films, 9).isEmpty());     // not in it
}

// A picked title is hunted under each name uploaders use, a few at most: the
// translated one first, then the English and the original ones, the ones a
// search already ran skipped. Names that arrive later (the details come back
// after the search started) only add what is missing.
TEST_CASE("Search util: a game's edition is not part of its name", "[bridge][search]")
{
    using SearchBridgeUtil::withoutEdition;
    CHECK(withoutEdition("The Witcher 3: Wild Hunt - Game of the Year Edition") == "The Witcher 3: Wild Hunt");
    CHECK(withoutEdition("Persona 4 Golden: Digital Deluxe Edition") == "Persona 4 Golden");
    CHECK(withoutEdition("Skyrim Special Edition") == "Skyrim Special Edition");   // another build
    CHECK(withoutEdition("Persona 5 Royal") == "Persona 5 Royal");
}

// The Witcher 3's Game of the Year page led with a 21 MB file, and FitGirl's own
// release was missing from it: its name does not say "Game of the Year".
TEST_CASE("Search bridge: a game's edition page finds the game and not the fakes", "[bridge][search]")
{
    app();
    REQUIRE(GameSourceManager::instance().indexCatalog("Hunt", R"({"downloads":[
        {"title":"The Hunter 3: Wild Chase - Remastered, v5.00b + All DLCs [FitGirl Repack]",
         "uris":["magnet:?xt=urn:btih:3398e9ca1dcb84e58e0d5c40ab1074d7121e1067"]}]})") == 1);
    SessionManager session;
    QmlSearchBridge bridge(&session);
    bridge.openTitle({ { "title", "The Hunter 3: Wild Chase - Game of the Year Edition" }, { "type", "game" } });
    const auto result = [](const QString &name, int n, int seeds, qint64 size) {
        TorrentSearchResult t;
        t.name = name;
        t.infoHash = QStringLiteral("%1").arg(n, 40, 16, QLatin1Char('0'));
        t.magnet = QStringLiteral("magnet:?xt=urn:btih:") + t.infoHash;
        t.seeders = seeds;
        t.size = size;
        return t;
    };
    const QString goty = QStringLiteral("The Hunter 3 Wild Chase Game of the Year Edition ");
    QList<TorrentSearchResult> found;
    for (int i = 1; i <= 15; ++i) found << result(goty + "PROPER-GOG", i, 5000 + i, 22 * 1024 * 1024);
    for (int i = 16; i <= 18; ++i) found << result(goty + "by Someone", i, 6, qint64(i) << 30);
    emit AddonManager::instance().torrentSearchResults(found);

    const auto at = [&](int i) { return bridge.results().at(i).toMap(); };
    REQUIRE(bridge.bestResultIndex() >= 0);
    CHECK(at(bridge.bestResultIndex()).value("version").toString() == "5.00b");
    CHECK(at(bridge.bestResultIndex()).value("fullName").toString().contains("Remastered"));

    // the catalog did not say its size, and an indexer with the same torrent does
    auto same = result("The Hunter 3 Wild Chase Remastered [FitGirl]", 0, 184, qint64(50) << 30);
    same.infoHash = "3398e9ca1dcb84e58e0d5c40ab1074d7121e1067";
    same.magnet = "magnet:?xt=urn:btih:" + same.infoHash;
    emit AddonManager::instance().torrentSearchResults({ same });
    CHECK(at(bridge.bestResultIndex()).value("sizeBytes").toLongLong() == qint64(50) << 30);
    CHECK(at(bridge.bestResultIndex()).value("seedsN").toInt() == 184);

    // a torrent two indexers have shows the higher count, not the first to answer
    const auto seedsOf = [&](const QString &hash) {
        for (const QVariant &v : bridge.results())
            if (v.toMap().value("coverHash").toString() == hash) return v.toMap().value("seedsN").toInt();
        return -1;
    };
    const auto more = result(goty + "by Someone", 16, 288, qint64(16) << 30);
    emit AddonManager::instance().torrentSearchResults({ more });
    CHECK(seedsOf(more.infoHash) == 288);
    emit AddonManager::instance().torrentSearchResults({ result(goty + "by Someone", 16, 3, qint64(16) << 30) });
    CHECK(seedsOf(more.infoHash) == 288);
}

// Persona 5 Royal's page: a torrent the site calls 6000 seeds has nobody, and the
// one from FitGirl's own site is known by its hash. Both are asked before the
// page recommends anything.
TEST_CASE("Search bridge: a game's seeds are counted and FitGirl's own torrent is known", "[bridge][search]")
{
    app();
    const QString own = QString(40, QLatin1Char('a')), fake = QString(40, QLatin1Char('b')), old = QString(40, QLatin1Char('c'));

    // The suite's proxy cannot carry UDP, not even to this machine.
    struct Udp : QNetworkProxyFactory {
        QList<QNetworkProxy> queryProxy(const QNetworkProxyQuery &q) override
        {
            return { q.queryType() == QNetworkProxyQuery::UdpSocket ? QNetworkProxy(QNetworkProxy::NoProxy)
                                                                    : QNetworkProxy(QNetworkProxy::HttpProxy, "127.0.0.1", 1) };
        }
    };
    QNetworkProxyFactory::setApplicationProxyFactory(new Udp);
    const auto restore = qScopeGuard([] { QmlSearchBridge::gameNet() = {}; nointernet::install(); });

    // a tracker (BEP 15) with 197 on hers and nobody on the rest
    QUdpSocket tracker;
    REQUIRE(tracker.bind(QHostAddress::LocalHost, 0));
    QObject::connect(&tracker, &QUdpSocket::readyRead, &tracker, [&] {
        while (tracker.hasPendingDatagrams()) {
            const QNetworkDatagram d = tracker.receiveDatagram();
            const QByteArray q = d.data();
            QByteArray a = q.mid(8, 8);   // action, transaction
            if (q.size() == 16) a += QByteArray(8, 'x');
            else for (int i = 16; i + 20 <= q.size(); i += 20) {
                const int seeds = q.mid(i, 20).toHex() == own.toLatin1() ? 197 : 0;
                a += QByteArray(3, '\0') + char(seeds) + QByteArray(8, '\0');
            }
            tracker.writeDatagram(d.makeReply(a));
        }
    });
    QTcpServer site;
    REQUIRE(site.listen(QHostAddress::LocalHost));
    QString asked;
    QObject::connect(&site, &QTcpServer::newConnection, &site, [&] {
        QTcpSocket *s = site.nextPendingConnection();
        QObject::connect(s, &QTcpSocket::readyRead, s, [&asked, s, own, old] {
            asked = QString::fromLatin1(s->readAll().split(' ').value(1));
            const auto post = [](const QString &title, const QString &date, const QString &hash) {
                return QJsonObject{ { "date", date }, { "title", QJsonObject{ { "rendered", title } } },
                                    { "content", QJsonObject{ { "rendered", "Repack Size: from 16 GB <a href=\"magnet:?xt=urn:btih:" + hash + "\">" } } } };
            };
            const QByteArray body = QJsonDocument(QJsonArray{ post("Mask Heist 5 Royal, v1.3B", "2025-12-20", own),
                                                              post("Mask Heist 5 Royal, v1.0.0", "2022-10-23", old),
                                                              post("Another Thing", "2026-01-01", QString(40, 'd')) }).toJson();
            s->write("HTTP/1.1 200 OK\r\nConnection: close\r\nContent-Length: " + QByteArray::number(body.size()) + "\r\n\r\n" + body);
            s->disconnectFromHost();
        });
    });
    QmlSearchBridge::gameNet() = { QStringLiteral("http://127.0.0.1:%1").arg(site.serverPort()),
                                   { QStringLiteral("127.0.0.1:%1").arg(tracker.localPort()) } };

    SessionManager session;
    QmlSearchBridge bridge(&session);
    bridge.openTitle({ { "title", "Mask Heist 5 Royal" }, { "type", "game" } });
    const auto said = [](const QString &name, const QString &hash, int seeds) {
        TorrentSearchResult t;
        t.name = name; t.infoHash = hash; t.magnet = "magnet:?xt=urn:btih:" + hash;
        t.seeders = seeds; t.size = qint64(19) << 30;
        return t;
    };
    emit AddonManager::instance().torrentSearchResults({ said("Mask Heist 5 Royal v9.9 [FitGirl]", fake, 6000),
                                                         said("Mask Heist 5 Royal", own, 3) });
    auto unsized = said("Mask Heist 5 Royal by Someone", old, 3);
    unsized.size = 0;
    emit AddonManager::instance().torrentSearchResults({ unsized });
    const auto row = [&](const QString &hash) {
        for (const QVariant &v : bridge.results())
            if (v.toMap().value("coverHash").toString() == hash) return v.toMap();
        return QVariantMap();
    };
    REQUIRE(QTest::qWaitFor([&] { return row(own).contains("live"); }, 45000));
    CHECK(asked.contains("search=Mask"));
    CHECK(row(own).value("live").toInt() == 197);
    CHECK(row(own).value("seedsN").toInt() == 197);
    CHECK(row(own).value("official").toBool());
    CHECK(row(own).value("version").toString() == "1.3B");
    CHECK(row(own).value("sizeBytes").toLongLong() == qint64(19) << 30);   // the torrent's, not the post's "from 16 GB"
    CHECK(row(fake).value("seedsN").toInt() == 0);                         // whatever the site said
    CHECK(row(old).value("uploadDate").toString() == "2022-10-23");
    CHECK(row(old).value("sizeStr").toString() == "16 GB");                // no indexer said it, the site does
    CHECK(row(QString(40, 'd')).isEmpty());
    CHECK_FALSE(bridge.checkingSeeds());
    const QVariantMap best = bridge.results().at(bridge.bestResultIndex()).toMap();
    CHECK(best.value("coverHash").toString() == own);
    CHECK(bridge.results().at(bridge.gameOrder().first().toInt()).toMap().value("coverHash").toString() == own);

    // a site that answers late does not raise what was counted
    emit AddonManager::instance().torrentSearchResults({ said("Mask Heist 5 Royal", fake, 9000) });
    CHECK(row(fake).value("seedsN").toInt() == 0);
    // nor does another name for the torrent take its version away
    emit AddonManager::instance().torrentSearchResults({ said("Mask Heist 5 Royal MULTI Dual Audio", own, 3) });
    CHECK(row(own).value("version").toString() == "1.3B");
}

TEST_CASE("Search util: huntTitles adds the names not searched yet", "[bridge][search]")
{
    using SearchBridgeUtil::huntTitles;
    CHECK(huntTitles({}, {"Viva: A Vida é Uma Festa", "Coco"}) == QStringList{"Viva: A Vida é Uma Festa", "Coco"});
    CHECK(huntTitles({}, {"Coco", "coco", ""}) == QStringList{"Coco"});
    // opened without its original name, then the details arrive
    CHECK(huntTitles({"Harry Potter e a Pedra Filosofal"},
                     {"Harry Potter and the Philosopher's Stone", "Harry Potter and the Philosopher's Stone"})
          == QStringList{"Harry Potter and the Philosopher's Stone"});
    // already hunted under both: nothing new
    CHECK(huntTitles({"Viva: A Vida é Uma Festa", "Coco"}, {"Coco", "Coco"}).isEmpty());
    // an anime: the English name joins the translated and the Japanese ones
    CHECK(huntTitles({"Jujutsu Kaisen: O Filme", "呪術廻戦"}, {"Jujutsu Kaisen 0", "呪術廻戦"})
          == QStringList{"Jujutsu Kaisen 0"});
    // never more than three names in all: each is a request per provider
    CHECK(huntTitles({"A", "B", "C"}, {"D"}).isEmpty());
}

// Indexers match words, and The Pirate Bay finds nothing at all for a query
// with an apostrophe: "Harry Potter and the Philosopher's Stone 2001" got 0
// rows where "Philosophers" gets 21. Release names drop the punctuation too.
TEST_CASE("Search util: trackerQuery drops the punctuation release names drop", "[bridge][search]")
{
    using SearchBridgeUtil::trackerQuery;
    CHECK(trackerQuery("Harry Potter and the Philosopher's Stone", "2001", "movie")
          == QStringLiteral("Harry Potter and the Philosophers Stone 2001"));
    CHECK(trackerQuery(QStringLiteral("Ocean\u2019s Eleven"), "2001", "movie")
          == QStringLiteral("Oceans Eleven 2001"));
    CHECK(trackerQuery("Viva: A Vida é Uma Festa", "2017", "movie")
          == QStringLiteral("Viva A Vida é Uma Festa 2017"));
    CHECK(trackerQuery("Spider-Man: No Way Home", "", "movie") == QStringLiteral("Spider-Man No Way Home"));
    // a show or a game searches cleaner without the year
    CHECK(trackerQuery("Grey's Anatomy", "2005", "series") == QStringLiteral("Greys Anatomy"));
    CHECK(trackerQuery("呪術廻戦", "2020", "series") == QStringLiteral("呪術廻戦"));
}

// The indexers only match release names; a film's stream addons (Torrentio and
// friends) answer by its IMDb id with releases from sites the indexers never
// see. Episodes asked them already; films never did, and a Harry Potter page
// in Portuguese listed eight releases.
TEST_CASE("Search bridge: a film's page lists what its addons have under its IMDb id", "[bridge][search]")
{
    app();
    SessionManager session;
    QmlSearchBridge bridge(&session);
    DiscoveryService disco;
    bridge.setDiscovery(&disco);
    bridge.openTitle({ { "title", "Harry Potter e a Pedra Filosofal" }, { "type", "movie" },
                       { "tmdbId", 671 }, { "year", "2001" } });
    emit disco.workDetailsReady(671, { { "imdbId", "tt0241527" },
                                       { "originalTitle", "Harry Potter and the Philosopher's Stone" },
                                       { "englishTitle", "Harry Potter and the Philosopher's Stone" } });

    StreamResult s;
    s.addonName = QStringLiteral("Torrentio");
    s.torrentName = QStringLiteral("Harry.Potter.and.the.Philosophers.Stone.2001.1080p.BluRay.x264-OFT");
    s.title = s.torrentName;
    s.magnet = QStringLiteral("magnet:?xt=urn:btih:0123456789abcdef0123456789abcdef01234567");
    s.seeders = 457;
    s.size = 2000000000;
    StreamResult other = s;
    other.torrentName = other.title = QStringLiteral("Some.Other.Film.2001.1080p");
    other.magnet = QStringLiteral("magnet:?xt=urn:btih:89abcdef0123456789abcdef0123456789abcdef");
    auto &mgr = AddonManager::instance();
    emit mgr.streamsFor(QStringLiteral("tt0241527"), { s, s });       // two addons, one torrent
    emit mgr.streamsFor(QStringLiteral("tt9999999"), { other });      // another film's answer

    auto rowsNamed = [&](const QString &name) {
        int n = 0;
        for (const QVariant &v : bridge.results())
            if (v.toMap().value("name").toString() == name) ++n;
        return n;
    };
    REQUIRE(pumpUntil([&] { return rowsNamed(s.torrentName) > 0; }, 3000));
    CHECK(rowsNamed(s.torrentName) == 1);
    CHECK(rowsNamed(other.torrentName) == 0);
    for (const QVariant &v : bridge.results()) {
        const QVariantMap m = v.toMap();
        if (m.value("name").toString() != s.torrentName) continue;
        CHECK(m.value("seedsN").toInt() == 457);
        CHECK(m.value("coverHash").toString() == QStringLiteral("0123456789abcdef0123456789abcdef01234567"));
        CHECK(m.value("episode").toInt() == 0);
    }
}

// A film's addons answer with box sets too: the file is in there, but the best
// pick for one film is that film, not 8 of them in one download.
TEST_CASE("Search bridge: the best pick for a film is the film, not a box set", "[bridge][search]")
{
    app();
    SessionManager session;
    QmlSearchBridge bridge(&session);
    DiscoveryService disco;
    bridge.setDiscovery(&disco);
    bridge.openTitle({ { "title", "Harry Potter e a Pedra Filosofal" }, { "type", "movie" },
                       { "tmdbId", 671 }, { "year", "2001" } });
    emit disco.workDetailsReady(671, { { "imdbId", "tt0241527" } });

    StreamResult box;
    box.addonName = QStringLiteral("Torrentio");
    box.torrentName = box.title = QStringLiteral("Harry.Potter.Complete.Collection.2001-2011.1080p.BluRay.x264");
    box.magnet = QStringLiteral("magnet:?xt=urn:btih:aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa");
    box.seeders = 900;
    box.inPack = true;
    box.fileIdx = 0;
    StreamResult film = box;
    film.torrentName = film.title = QStringLiteral("Harry.Potter.and.the.Philosophers.Stone.2001.1080p.BluRay.x264");
    film.magnet = QStringLiteral("magnet:?xt=urn:btih:bbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbb");
    film.seeders = 100;
    film.inPack = false;
    film.fileIdx = -1;
    emit AddonManager::instance().streamsFor(QStringLiteral("tt0241527"), { box, film });

    REQUIRE(pumpUntil([&] { return bridge.results().size() >= 2; }, 3000));
    const int best = bridge.bestResultIndex();
    REQUIRE(best >= 0);
    CHECK(bridge.results().at(best).toMap().value("name").toString() == film.torrentName);
}

// The splash stayed on top of the recovery box and covered its text and
// buttons: a blank window whose buttons include "Reset settings".
TEST_CASE("Boot health: the recovery box is not under the splash", "[bridge][boothealth]")
{
    app();
    QSettings st;
    st.setValue("bootCrashes", 2);
    st.setValue("bootInProgress", false);
    QSplashScreen splash(QPixmap(16, 16));
    splash.show();

    bool boxOpened = false, splashShown = true;
    QTimer poll;
    QObject::connect(&poll, &QTimer::timeout, [&] {
        auto *box = qobject_cast<QMessageBox *>(QApplication::activeModalWidget());
        if (!box) return;
        boxOpened = true;
        splashShown = splash.isVisible();
        for (QAbstractButton *b : box->buttons())
            if (b->text() == QStringLiteral("Continue anyway")) b->click();
    });
    poll.start(20);
    CHECK(BootHealth::checkCrashSentinel(&splash) == BootHealth::CheckResult::ContinueSafeMode);
    poll.stop();
    CHECK(boxOpened);
    CHECK_FALSE(splashShown);
    st.remove("bootCrashes");
    st.remove("bootInProgress");
}

// With the variable set, Windows gives the box no surface to paint on: it came
// up blank, with no text and no buttons to get past it.
TEST_CASE("Boot health: the recovery box opens with a surface to paint on", "[bridge][boothealth]")
{
    app();
    QSettings st;
    st.setValue("bootCrashes", 2);
    st.setValue("bootInProgress", false);
    qputenv(RedirectionSurface::kEnv, "1");

    bool boxOpened = false, disabledWhileOpen = true;
    QTimer poll;
    QObject::connect(&poll, &QTimer::timeout, [&] {
        auto *box = qobject_cast<QMessageBox *>(QApplication::activeModalWidget());
        if (!box) return;
        boxOpened = true;
        disabledWhileOpen = qEnvironmentVariableIsSet(RedirectionSurface::kEnv);
        for (QAbstractButton *b : box->buttons())
            if (b->text() == QStringLiteral("Continue anyway")) b->click();
    });
    poll.start(20);
    BootHealth::checkCrashSentinel();
    poll.stop();
    CHECK(boxOpened);
    CHECK_FALSE(disabledWhileOpen);
    // The main window still needs it.
    CHECK(qgetenv(RedirectionSurface::kEnv) == "1");
    qunsetenv(RedirectionSurface::kEnv);
    st.remove("bootCrashes");
    st.remove("bootInProgress");
}

TEST_CASE("Boot: only Direct3D windows go without a redirection surface", "[bridge][boothealth]")
{
    CHECK(RedirectionSurface::canDisableFor(QString()));
    CHECK(RedirectionSurface::canDisableFor(QStringLiteral("d3d11")));
    CHECK_FALSE(RedirectionSurface::canDisableFor(QStringLiteral("opengl")));
    CHECK_FALSE(RedirectionSurface::canDisableFor(QStringLiteral("software")));
}

TEST_CASE("Session bridge: nextFilmInLibrary finds the library's next film of the collection", "[bridge][session][collection]")
{
    app();
    QTemporaryDir tmp;
    REQUIRE(tmp.isValid());
    QDir().mkpath(tmp.path() + "/dl");
    SessionManager session;
    while (session.torrentCount() > 0) session.removeTorrent(0, false, true);
    for (const QString &tag : {QStringLiteral("hp1"), QStringLiteral("hp3"), QStringLiteral("hp2")})
        session.addTorrent(makeFixtureTorrent(tmp.path(), tag), tmp.path() + "/dl");
    REQUIRE(pumpUntil([&] { return session.torrentCount() == 3; }));

    // what the resolver would have cached for them: three films of one collection
    const QString metaDir = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation) + "/metadata";
    QDir().mkpath(metaDir);
    const int ids[] = {671, 673, 672};
    const int years[] = {2001, 2004, 2002};
    for (int i = 0; i < 3; ++i) {
        QFile f(metaDir + "/" + session.torrentHashAt(i).toLower() + ".json");
        REQUIRE(f.open(QIODevice::WriteOnly));
        f.write(QJsonDocument(QJsonObject{{"title", QStringLiteral("HP %1").arg(i)}, {"year", years[i]},
                                          {"tmdbId", ids[i]}, {"collectionId", 1241},
                                          {"collectionName", "Harry Potter Collection"},
                                          {"collectionChecked", true}, {"contentType", "movie"}}).toJson());
    }
    MetadataResolver resolver;
    QmlSessionBridge bridge(&session, &resolver);

    const QVariantMap afterFirst = bridge.nextFilmInLibrary(session.torrentHashAt(0));
    CHECK(afterFirst.value("infoHash").toString() == session.torrentHashAt(2));   // 2002, not 2004
    CHECK(afterFirst.value("year").toInt() == 2002);
    const QVariantMap afterLast = bridge.nextFilmInLibrary(session.torrentHashAt(1));
    CHECK(afterLast.value("infoHash").toString().isEmpty());   // nothing later in the library
    CHECK(afterLast.value("collectionId").toInt() == 1241);    // so TMDB is asked
    CHECK(afterLast.value("tmdbId").toInt() == 673);
}

// A tester asked for Settings to say where updates stand: the installed version,
// whether it is current, what is out, when it was last checked, and why a check
// failed. The status survives a restart; a failure keeps the last good time.
TEST_CASE("Updater bridge: the last check's outcome is kept and said", "[bridge][updates]")
{
    app();
    {
        QSettings s;
        for (const char *k : {"lastUpdateStatus", "lastUpdateLatest", "lastUpdateFailure", "lastUpdateCheck"})
            s.remove(QLatin1String(k));
    }
    {
        QmlUpdaterBridge up;
        CHECK(up.status().isEmpty());
        CHECK(up.lastChecked() == 0);
        QSignalSpy changed(&up, &QmlUpdaterBridge::statusChanged);

        up.noteNone();
        CHECK(up.status() == QStringLiteral("current"));
        CHECK(up.latestVersion() == QStringLiteral(APP_VERSION));
        CHECK(up.lastChecked() > 0);
        CHECK(changed.count() > 0);

        up.noteFound(QStringLiteral("9.9.9"));
        CHECK(up.status() == QStringLiteral("available"));
        CHECK(up.latestVersion() == QStringLiteral("9.9.9"));

        const qint64 goodAt = up.lastChecked();
        QSettings().setValue("lastUpdateCheck", goodAt - 100);   // as if the good one were older
        up.noteFailed(QStringLiteral("offline"));
        CHECK(up.status() == QStringLiteral("failed"));
        CHECK(up.failure() == QStringLiteral("offline"));
        CHECK(up.latestVersion() == QStringLiteral("9.9.9"));
        CHECK(up.lastChecked() == goodAt - 100);   // a failure is not a check that answered
    }
    QmlUpdaterBridge restarted;   // what Settings shows after a restart
    CHECK(restarted.status() == QStringLiteral("failed"));
    CHECK(restarted.failure() == QStringLiteral("offline"));
}

// A tester watched episode 1 in Portuguese and "next" played episode 2 in
// English: the next release was the one with the most seeds.
TEST_CASE("Search bridge: the next episode keeps the language of the one playing", "[bridge][search][next]")
{
    app();
    ContentLanguage::set(Translator::Portuguese);
    auto stream = [](const QString &name, int seeds, const QString &title = QString()) {
        StreamResult s;
        s.torrentName = name;
        s.title = title.isEmpty() ? name : title;
        s.fileName = name + QStringLiteral(".mkv");
        s.magnet = QStringLiteral("magnet:?xt=urn:btih:") + QString::number(qHash(name), 16);
        s.seeders = seeds;
        return s;
    };
    const QList<StreamResult> streams = {
        stream(QStringLiteral("Loki.S02E02.2160p.DSNP.WEB-DL.DDP5.1.H.265-NTb"), 480),
        stream(QStringLiteral("Loki.S02E02.1080p.WEB-DL.DUAL.5.1.x264-OTHER"), 25),
        stream(QStringLiteral("Loki.S02E02.1080p.WEB.H264-ENGLISH"), 120),
    };

    // dubbed in, dubbed out, though English has twenty times the seeds
    CHECK(QmlSearchBridge::pickNextRelease(streams, QStringLiteral("Loki.S02E01.1080p.WEB-DL.DUAL.5.1.x264-GRP"),
                                           QStringLiteral("Loki.S02E01.mkv")) == 1);
    // original in, original out: a dub is not slipped in either
    CHECK(QmlSearchBridge::pickNextRelease(streams, QStringLiteral("Loki.S02E01.2160p.DSNP.WEB-DL.DDP5.1.H.265-NTb"),
                                           QStringLiteral("Loki.S02E01.mkv")) == 0);

    // an addon's flag says the language its torrent name does not
    const QList<StreamResult> flagged = {
        stream(QStringLiteral("Loki.S02E02.1080p.WEB.H264-XYZ"), 300),
        stream(QStringLiteral("Loki.S02E02.1080p.WEB.H264-ABC"), 20,
               QStringLiteral("Loki.S02E02.1080p.WEB.H264-ABC\n\U0001F1E7\U0001F1F7 / \U0001F1EC\U0001F1E7")),
    };
    CHECK(QmlSearchBridge::pickNextRelease(flagged, QStringLiteral("Loki.S02E01.1080p.Dublado"),
                                           QStringLiteral("Loki.S02E01.mkv")) == 1);

    // nobody seeding the dub: the episode still plays, in English
    const QList<StreamResult> deadDub = {
        stream(QStringLiteral("Loki.S02E02.1080p.WEB-DL.DUAL.5.1.x264-OTHER"), 0),
        stream(QStringLiteral("Loki.S02E02.1080p.WEB.H264-ENGLISH"), 50),
    };
    CHECK(QmlSearchBridge::pickNextRelease(deadDub, QStringLiteral("Loki.S02E01.1080p.DUAL"),
                                          QStringLiteral("Loki.S02E01.mkv")) == 1);
    CHECK(QmlSearchBridge::pickNextRelease({}, QStringLiteral("x"), QStringLiteral("y")) == -1);

    // Found playing Loki: after a DUAL episode, "next" chose this Italian,
    // English and Spanish pack (14 seeds) over the English one (533).
    const QList<StreamResult> loki = {
        stream(QStringLiteral("Loki (2021) Season 2 S02 (1080p DSNP WEB-DL x265 HEVC 10bit EAC3 5.1 Silence) [QxR]"), 533),
        stream(QStringLiteral("Loki S02e01-06 (1080p Ita Eng Spa h265 10bit SubS) byMe7alh"), 14),
    };
    CHECK(QmlSearchBridge::pickNextRelease(loki, QStringLiteral("Loki S02E01 WEB-DL 1080p x264 DUAL 5.1"),
                                           QStringLiteral("Loki S02E01 WEB-DL 1080p x264 DUAL 5.1.mkv")) == 0);
    ContentLanguage::followApp();
}

// The same tester, after the language fix: episode 2 came in Spanish. Each
// addon answers on its own, and "next" took the best of the first answer,
// which had no Portuguese release; Torrentio, answering later, had one.
TEST_CASE("Search bridge: the next episode waits for an addon with its language", "[bridge][search][next]")
{
    app();
    ContentLanguage::set(Translator::Portuguese);
    auto stream = [](const QString &name, int seeds, const QString &title = QString()) {
        StreamResult s;
        s.torrentName = name;
        s.title = title.isEmpty() ? name : title;
        s.fileName = name + QStringLiteral(".mkv");
        s.magnet = QStringLiteral("magnet:?xt=urn:btih:") + QString::number(qHash(name), 16);
        s.seeders = seeds;
        return s;
    };
    const QString playing = QStringLiteral("Loki S02E01 WEB-DL 1080p x264 DUAL 5.1");
    const QList<StreamResult> firstAddon = {
        stream(QStringLiteral("Loki (2021) Season 2 S02 (1080p DSNP WEB-DL x265 HEVC 10bit EAC3 5.1 Silence) [QxR]"), 533),
        stream(QStringLiteral("Loki S02e01-06 (1080p Ita Eng Spa h265 10bit SubS) byMe7alh"), 14),
    };
    const QList<StreamResult> torrentio = {
        stream(QStringLiteral("Loki.S02E02.1080p.WEB-DL.DUAL.5.1"), 15,
               QStringLiteral("Loki.S02E02.1080p.WEB-DL.DUAL.5.1\n15 seeds\nDual Audio / \U0001F1EC\U0001F1E7 / \U0001F1F5\U0001F1F9")),
    };
    auto &addons = AddonManager::instance();

    QmlSearchBridge bridge(nullptr);
    QSignalSpy found(&bridge, &QmlSearchBridge::nextEpisodeFound);
    const QString id = QStringLiteral("tt9140554:2:2");

    SECTION("a later addon with the language playing is waited for") {
        bridge.expectNextRelease(id, playing, playing + QStringLiteral(".mkv"), 5000);
        emit addons.streamsFor(id, firstAddon);
        CHECK(found.isEmpty());
        emit addons.streamsFor(id, torrentio);
        REQUIRE(found.count() == 1);
        CHECK(found.first().at(2).toMap().value(QStringLiteral("name")).toString()
              == QStringLiteral("Loki.S02E02.1080p.WEB-DL.DUAL.5.1"));
    }
    SECTION("with none in it, the best of what came plays after a short wait") {
        bridge.expectNextRelease(id, playing, playing + QStringLiteral(".mkv"), 200);
        emit addons.streamsFor(id, firstAddon);
        CHECK(found.isEmpty());
        REQUIRE(pumpUntil([&] { return found.count() == 1; }, 3000));
        CHECK(found.first().at(2).toMap().value(QStringLiteral("name")).toString().contains(QStringLiteral("QxR")));
    }
    ContentLanguage::followApp();
}

// A tester's Loki S02E01 said 7 seeds on the site and never started, three
// times: nothing remembered it. A release removed after looking for its
// metadata a while is kept, and stays at the bottom from then on.
TEST_CASE("Dead releases: one that never opened is remembered and passed over", "[bridge][search][dead]")
{
    app();
    DeadReleases::clear();
    const QString dead = QStringLiteral("16bda628a4dd9cf2524197be42c373937160776f");
    const QString alive = QStringLiteral("496daeb9fb2a5f95c95abd96b1b4f193b8eda86c");
    CHECK_FALSE(DeadReleases::contains(dead));
    DeadReleases::mark(dead.toUpper());
    CHECK(DeadReleases::contains(dead));
    CHECK_FALSE(DeadReleases::contains(alive));

    // the next episode takes the other one, though it has fewer seeds
    auto stream = [](const QString &hash, const QString &name, int seeds) {
        StreamResult s;
        s.torrentName = name; s.title = name; s.fileName = name + QStringLiteral(".mkv");
        s.magnet = QStringLiteral("magnet:?xt=urn:btih:") + hash;
        s.seeders = seeds;
        return s;
    };
    const QList<StreamResult> streams = {
        stream(dead, QStringLiteral("Loki.S02E02.1080p.WEB-DL.DUAL.5.1"), 15),
        stream(alive, QStringLiteral("Loki S02E02 WEB-DL 1080p x264 DUAL 5.1"), 4),
    };
    bool same = false;
    CHECK(QmlSearchBridge::pickNextRelease(streams, QStringLiteral("Loki S02E01 1080p DUAL"),
                                           QStringLiteral("Loki S02E01.mkv"), &same) == 1);
    CHECK(same);
    // ...and still plays it when nothing else is there
    CHECK(QmlSearchBridge::pickNextRelease({ streams[0] }, QStringLiteral("Loki S02E01 1080p DUAL"),
                                           QStringLiteral("Loki S02E01.mkv"), &same) == 0);
    CHECK_FALSE(same);

    DeadReleases::forget(dead);
    CHECK_FALSE(DeadReleases::contains(dead));
    DeadReleases::clear();
}

// Stremio plays the next episode from the same place (Torrentio's
// bingeGroup). The uploader that put out an episode names the next one the
// same way, so the same name with the next number is that place.
TEST_CASE("Search bridge: the next episode comes from the same uploader", "[bridge][search][next]")
{
    app();
    ContentLanguage::set(Translator::Portuguese);
    using B = QmlSearchBridge;
    CHECK(B::episodeTemplate(QStringLiteral("Loki.S02E01.1080p.WEB-DL.DUAL.5.1"))
          == B::episodeTemplate(QStringLiteral("Loki.S02E02.1080p.WEB-DL.DUAL.5.1")));
    // the episode's own title is not part of the shape
    CHECK(B::episodeTemplate(QStringLiteral("Loki.S02E01.Ouroboros.1080p.DSNP.WEB-DL.DDP5.1.H.264-NTb"))
          == B::episodeTemplate(QStringLiteral("Loki.S02E02.Breaking.Brad.1080p.DSNP.WEB-DL.DDP5.1.H.264-NTb")));
    // another uploader, another season, or a pack: not the same place
    CHECK(B::episodeTemplate(QStringLiteral("Loki S02E01 WEB-DL 1080p x264 DUAL 5.1"))
          != B::episodeTemplate(QStringLiteral("Loki.S02E02.1080p.WEB-DL.DUAL.5.1")));
    CHECK(B::episodeTemplate(QStringLiteral("Loki.S01E06.1080p.WEB-DL.DUAL.5.1"))
          != B::episodeTemplate(QStringLiteral("Loki.S02E01.1080p.WEB-DL.DUAL.5.1")));
    CHECK(B::episodeTemplate(QStringLiteral("Loki.S02.1080p.x265-ELiTE")).isEmpty());

    auto stream = [](const QString &name, int seeds) {
        StreamResult s;
        s.torrentName = name; s.title = name; s.fileName = name + QStringLiteral(".mkv");
        s.magnet = QStringLiteral("magnet:?xt=urn:btih:") + QString::number(qHash(name), 16);
        s.seeders = seeds;
        return s;
    };
    // both dubbed and 1080p: the one from the same uploader, not the better seeded
    const QList<StreamResult> streams = {
        stream(QStringLiteral("Loki.S02E02.1080p.WEB-DL.DUAL.5.1"), 15),
        stream(QStringLiteral("Loki S02E02 WEB-DL 1080p x264 DUAL 5.1"), 4),
    };
    CHECK(B::pickNextRelease(streams, QStringLiteral("Loki S02E01 WEB-DL 1080p x264 DUAL 5.1"),
                             QStringLiteral("Loki S02E01 WEB-DL 1080p x264 DUAL 5.1.mkv")) == 1);
    CHECK(B::pickNextRelease(streams, QStringLiteral("Loki.S02E01.1080p.WEB-DL.DUAL.5.1"),
                             QStringLiteral("Loki.S02E01.1080p.WEB-DL.DUAL.5.1.mkv")) == 0);
    // "Dual.YG" is Latin American Spanish: not the next of a Brazilian DUAL
    CHECK(B::pickNextRelease({ stream(QStringLiteral("Loki.S02E02.1080p.WEBRip.x264.Dual.YG"), 40),
                               stream(QStringLiteral("Loki.S02E02.720p.DUAL.5.1"), 3) },
                             QStringLiteral("Loki.S02E01.1080p.WEB-DL.DUAL.5.1"),
                             QStringLiteral("Loki.S02E01.1080p.WEB-DL.DUAL.5.1.mkv")) == 1);
    ContentLanguage::followApp();
}

// "Next episode" picked a Loki S02 pack nobody shared, and "choose another
// release" on the wait only closed the player: there was no list behind it.
// It now plays the next best of what the addons offered for that episode.
TEST_CASE("Search bridge: another release after the next episode's had nobody", "[bridge][search][next]")
{
    app();
    ContentLanguage::set(Translator::Portuguese);
    DeadReleases::clear();
    auto stream = [](const QString &hash, const QString &name, int seeds) {
        StreamResult s;
        s.torrentName = name; s.title = name; s.fileName = name + QStringLiteral(".mkv");
        s.magnet = QStringLiteral("magnet:?xt=urn:btih:") + hash;
        s.seeders = seeds;
        return s;
    };
    const QString pack = QStringLiteral("43205f71880c2805c8f221277d3780de40535b07");
    const QString single = QStringLiteral("5741794239f2dd5a8e587ea4ee5444e081c7f97e");
    const QList<StreamResult> streams = {
        stream(pack, QStringLiteral("Loki.S2.2023.COMPLETE.1080p.WEB-DL.DUAL.5.1"), 4),
        stream(single, QStringLiteral("Loki.S02E02.1080p.WEB-DL.DUAL.5.1"), 3),
    };
    QmlSearchBridge bridge(nullptr);
    QSignalSpy found(&bridge, &QmlSearchBridge::nextEpisodeFound);
    const QString id = QStringLiteral("tt9140554:2:2");
    bridge.expectNextRelease(id, QStringLiteral("Loki S02E01 WEB-DL 1080p x264 DUAL 5.1"),
                             QStringLiteral("Loki S02E01.mkv"), 5000);
    emit AddonManager::instance().streamsFor(id, streams);
    REQUIRE(found.count() == 1);
    const QVariantMap first = found.first().at(2).toMap();
    REQUIRE(SearchBridgeUtil::btihFromMagnet(first.value(QStringLiteral("magnet")).toString()).toLower() == pack);

    const QVariantMap other = bridge.anotherReleaseFor(pack.toUpper());
    CHECK(DeadReleases::contains(pack));
    REQUIRE_FALSE(other.isEmpty());
    CHECK(SearchBridgeUtil::btihFromMagnet(other.value(QStringLiteral("magnet")).toString()).toLower() == single);
    // that one had nobody either: nothing left, and the player goes back to Find
    CHECK(bridge.anotherReleaseFor(single).isEmpty());
    // a hash "next episode" never picked is none of its business
    CHECK(bridge.anotherReleaseFor(QStringLiteral("ffffffffffffffffffffffffffffffffffffffff")).isEmpty());
    DeadReleases::clear();
    ContentLanguage::followApp();
}

// Too slow is not dead: another release is offered, and the slow one keeps
// its place in the lists.
TEST_CASE("Search bridge: another release for a slow next episode does not mark it", "[bridge][search][next]")
{
    app();
    ContentLanguage::set(Translator::Portuguese);
    DeadReleases::clear();
    auto stream = [](const QString &hash, const QString &name, int seeds) {
        StreamResult s;
        s.torrentName = name; s.title = name; s.fileName = name + QStringLiteral(".mkv");
        s.magnet = QStringLiteral("magnet:?xt=urn:btih:") + hash;
        s.seeders = seeds;
        return s;
    };
    const QString slow = QStringLiteral("43205f71880c2805c8f221277d3780de40535b07");
    const QString other = QStringLiteral("5741794239f2dd5a8e587ea4ee5444e081c7f97e");
    QmlSearchBridge bridge(nullptr);
    QSignalSpy found(&bridge, &QmlSearchBridge::nextEpisodeFound);
    const QString id = QStringLiteral("tt9140554:2:2");
    bridge.expectNextRelease(id, QStringLiteral("Loki S02E01 WEB-DL 1080p x264 DUAL 5.1"),
                             QStringLiteral("Loki S02E01.mkv"), 5000);
    emit AddonManager::instance().streamsFor(id, {
        stream(slow, QStringLiteral("Loki.S2.2023.COMPLETE.1080p.WEB-DL.DUAL.5.1"), 4),
        stream(other, QStringLiteral("Loki.S02E02.1080p.WEB-DL.DUAL.5.1"), 3) });
    REQUIRE(found.count() == 1);
    const QVariantMap next = bridge.anotherReleaseFor(slow, false);
    CHECK(SearchBridgeUtil::btihFromMagnet(next.value(QStringLiteral("magnet")).toString()).toLower() == other);
    CHECK_FALSE(DeadReleases::contains(slow));
    DeadReleases::clear();
    ContentLanguage::followApp();
}

// "Next episode" after a dubbed Loki S02E01 fetched a 34 GB 4K pack: its
// Torrentio title listed Portuguese among its subtitles ("Multi Subs / ..."),
// read as a dub. Flags after "Multi Subs" are subtitles, not the audio.
TEST_CASE("Search bridge: subtitle flags do not make a release a dub", "[bridge][search][next]")
{
    app();
    ContentLanguage::set(Translator::Portuguese);
    DeadReleases::clear();
    auto stream = [](const QString &name, int seeds, const QString &title) {
        StreamResult s;
        s.torrentName = name; s.title = title; s.fileName = name + QStringLiteral(".mkv");
        s.magnet = QStringLiteral("magnet:?xt=urn:btih:") + QString::number(qHash(name), 16);
        s.seeders = seeds;
        return s;
    };
    const QString br = QStringLiteral("\U0001F1E7\U0001F1F7"), pt = QStringLiteral("\U0001F1F5\U0001F1F9"),
                  gb = QStringLiteral("\U0001F1EC\U0001F1E7");
    const QString pack4k = QStringLiteral("Loki (2023) Season 2 (S02E01-E06) (2160p DSNP WEB-DL x265 DV HDR10) "
                                          "(Multilingual-MultiSubs) (elladajarek)");
    const QList<StreamResult> firstAnswer = {
        stream(pack4k, 14, pack4k + QStringLiteral("\nLoki S02E02 Breaking Brad.mkv\nMulti Subs / ") + gb
                               + QStringLiteral(" / ") + pt + QStringLiteral(" / ") + br),
        stream(QStringLiteral("Loki.S02E02.Breaking.Brad.1080p.DSNP.WEB-DL.DDP5.1.H.264-NTb"), 10,
               QStringLiteral("Loki.S02E02.Breaking.Brad.1080p.DSNP.WEB-DL.DDP5.1.H.264-NTb")),
    };
    bool same = true;
    CHECK(QmlSearchBridge::pickNextRelease(firstAnswer, QStringLiteral("Loki S02E01 WEB-DL 1080p x264 DUAL 5.1"),
                                           QStringLiteral("Loki S02E01.mkv"), &same) == 1);
    CHECK_FALSE(same);   // nothing dubbed here: wait for the other addons

    // flags after "Dual Audio" are still the audio
    const QList<StreamResult> dual = {
        stream(QStringLiteral("Loki.S02E02.1080p.WEB-DL.5.1"), 3,
               QStringLiteral("Loki.S02E02.1080p.WEB-DL.5.1\nDual Audio / ") + gb + QStringLiteral(" / ") + pt),
    };
    CHECK(QmlSearchBridge::pickNextRelease(dual, QStringLiteral("Loki S02E01 WEB-DL 1080p x264 DUAL 5.1"),
                                           QStringLiteral("Loki S02E01.mkv"), &same) == 0);
    CHECK(same);
    ContentLanguage::followApp();
}

// The same 34 GB pack fetched every file: the wait that would have narrowed it
// to the episode ended before the metadata came. The episode is asked for on
// its own as well, for whenever the metadata arrives.
TEST_CASE("Search bridge: a next episode from a pack fetches only that episode", "[bridge][search][next]")
{
    app();
    SessionManager session;
    QmlSearchBridge search(&session);
    QSignalSpy pick(&search, &QmlSearchBridge::pickFileWhenReady);
    QSignalSpy watch(&search, &QmlSearchBridge::prepareAndWatch);
    QVariantMap next;
    next[QStringLiteral("show")] = QStringLiteral("Loki");
    next[QStringLiteral("season")] = 2;
    next[QStringLiteral("episode")] = 2;
    next[QStringLiteral("magnet")] = QStringLiteral("magnet:?xt=urn:btih:552c38040353bac55744f1dd86f8932bd7f3a899&dn=Loki");
    next[QStringLiteral("fileIdx")] = 1;
    next[QStringLiteral("fileName")] = QStringLiteral("Loki S02E02 Breaking Brad.mkv");
    search.playFoundEpisode(next);
    REQUIRE(watch.count() == 1);
    REQUIRE(pick.count() == 1);
    CHECK(pick.first().at(0).toString().toLower() == QStringLiteral("552c38040353bac55744f1dd86f8932bd7f3a899"));
    const QVariantMap target = pick.first().at(1).toMap();
    CHECK(target.value(QStringLiteral("fileIdx")).toInt() == 1);
    CHECK(target.value(QStringLiteral("episode")).toInt() == 2);
    CHECK_FALSE(target.value(QStringLiteral("hadTorrent")).toBool());
    const int row = session.torrentIndexByInfoHash(QStringLiteral("552c38040353bac55744f1dd86f8932bd7f3a899"));
    if (row >= 0) session.removeTorrent(row, false);
}

// The finished file was open in the player: libtorrent could not rename it and
// copied its 4 GB instead. Closing the app halfway left a cut "episode 1.mkv".
TEST_CASE("a finished file that is open keeps its name until it closes", "[session][rename]")
{
    app();
    QTemporaryDir tmp;
    REQUIRE(tmp.isValid());
    const QString torrentPath = makeVideoFixtureTorrent(tmp.path(), QStringLiteral("open"));
    const QString plain = tmp.path() + "/bat_video_open/Show.S01E01.mkv", bt = plain + ".!bt";
    REQUIRE(QFile::rename(plain, bt));
    REQUIRE(QFile::rename(tmp.path() + "/bat_video_open/sample.txt", tmp.path() + "/bat_video_open/sample.txt.!bt"));
    QFile player(bt);
    REQUIRE(player.open(QIODevice::ReadOnly));

    SessionManager session;
    const int row = session.torrentCount();
    session.addTorrent(torrentPath, tmp.path());
    REQUIRE(pumpUntil([&] { return session.torrentCount() == row + 1; }));
    // the other file of the torrent, which nobody holds, gets its name
    REQUIRE(pumpUntil([&] { return QFile::exists(tmp.path() + "/bat_video_open/sample.txt"); }));
#ifdef Q_OS_WIN
    pumpUntil([] { return false; }, 1000);
    CHECK_FALSE(QFile::exists(plain));
    CHECK(QFile::exists(bt));
#endif
    player.close();
    REQUIRE(pumpUntil([&] { return QFile::exists(plain) && !QFile::exists(bt); }));
    CHECK(QFileInfo(plain).size() == 400);
    session.removeTorrent(row, false);
}

// What that cut copy left behind: libtorrent never renames over a file, so the
// whole one would have stayed "episode 1.mkv.!bt" for good.
TEST_CASE("the whole file takes its name back from an unfinished copy", "[session][rename]")
{
    app();
    QTemporaryDir tmp;
    REQUIRE(tmp.isValid());
    const QString torrentPath = makeVideoFixtureTorrent(tmp.path(), QStringLiteral("cut"));
    const QString plain = tmp.path() + "/bat_video_cut/Show.S01E01.mkv", bt = plain + ".!bt";
    REQUIRE(QFile::rename(plain, bt));
    // the two share a piece: without this one the torrent is not complete
    REQUIRE(QFile::rename(tmp.path() + "/bat_video_cut/sample.txt", tmp.path() + "/bat_video_cut/sample.txt.!bt"));
    QFile cut(plain);
    REQUIRE(cut.open(QIODevice::WriteOnly));
    cut.write(QByteArray(150, 'c'));
    cut.close();

    SessionManager session;
    const int row = session.torrentCount();
    session.addTorrent(torrentPath, tmp.path());
    REQUIRE(pumpUntil([&] { return session.torrentCount() == row + 1; }));
    REQUIRE(pumpUntil([&] { return !QFile::exists(bt) && QFileInfo(plain).size() == 400; }));
    session.removeTorrent(row, false);
}

// Rebuilt every few seconds while a film plays: it asked the engine for the
// files of every torrent, and the window stood still for up to 250 ms.
TEST_CASE("Session bridge: the resume list only reads torrents left in the middle", "[bridge][playback]")
{
    app();
    class Counting : public SessionManager
    {
    public:
        std::vector<FileInfo> filesAt(int i) const override { ++asked[i]; return SessionManager::filesAt(i); }
        mutable QHash<int, int> asked;
    };
    QTemporaryDir tmp;
    REQUIRE(tmp.isValid());
    Counting session;
    MetadataResolver resolver;
    QmlSessionBridge bridge(&session, &resolver);
    const int base = session.torrentCount();
    for (const char *tag : { "rone", "rtwo", "rthree" }) {
        const QString torrent = makeVideoFixtureTorrent(tmp.path(), QString::fromLatin1(tag));
        const QString in = tmp.path() + "/bat_video_" + tag;   // whole, under the name a download has
        for (const char *name : { "/Show.S01E01.mkv", "/sample.txt" })
            REQUIRE(QFile::rename(in + name, in + name + ".!bt"));
        session.addTorrent(torrent, tmp.path());
    }
    REQUIRE(pumpUntil([&] { return session.torrentCount() == base + 3; }));
    REQUIRE(pumpUntil([&] { return session.torrentAt(base + 1).progress >= 1.0f; }));
    const QString hash = session.torrentHashAt(base + 1);
    int video = -1;
    const auto files = session.filesAt(base + 1);
    for (int i = 0; i < int(files.size()); ++i)
        if (files[size_t(i)].path.contains(QLatin1String("S01E01"))) video = i;
    REQUIRE(video >= 0);
    const QString key = QStringLiteral("resume_%1_%2").arg(hash).arg(video);
    QSettings().setValue(key, 313792);
    QSettings().setValue(key + QStringLiteral("_dur"), 1000000);

    auto listed = [&] {
        for (const QVariant &v : bridge.resumeItems())
            if (v.toMap().value(QStringLiteral("infoHash")).toString() == hash) return true;
        return false;
    };
    bridge.resumeItems();
    session.asked.clear();
    REQUIRE(pumpUntil(listed, 10000));
    CHECK(session.asked.value(base) == 0);
    CHECK(session.asked.value(base + 2) == 0);
    bridge.clearResume(hash, video);
    for (int i = 2; i >= 0; --i) session.removeTorrent(base + i, false);
}

TEST_CASE("Session bridge: the resume list waits for the film to stop", "[bridge][playback]")
{
    app();
    class Counting : public SessionManager
    {
    public:
        int torrentCount() const override { ++asked; return SessionManager::torrentCount(); }
        mutable int asked = 0;
    };
    Counting session;
    MetadataResolver resolver;
    QmlSessionBridge bridge(&session, &resolver);
    pumpUntil([] { return false; }, 300);

    auto askedBy = [&] {   // what one read of the list sets off, with no engine tick in between
        QCoreApplication::processEvents();
        session.asked = 0;
        bridge.resumeItems();
        QCoreApplication::sendPostedEvents();
        QCoreApplication::processEvents(QEventLoop::AllEvents, 5);
        return session.asked;
    };
    REQUIRE(bridge.setProperty("filmPlaying", true));
    CHECK(askedBy() == 0);
    REQUIRE(bridge.setProperty("filmPlaying", false));
    CHECK(askedBy() > 0);
}

#if defined(Q_OS_WIN)
// Every episode cost several looks in the registry, most for a record that was
// never there. A long series held the window for 200 ms.
TEST_CASE("Session bridge: a long series does not read the registry per episode", "[bridge][playback]")
{
    app();
    QTemporaryDir tmp;
    REQUIRE(tmp.isValid());
    constexpr int kEpisodes = 300;
    const QString dir = tmp.path() + "/bat_long";
    REQUIRE(QDir().mkpath(dir));
    lt::file_storage fs;
    for (int i = 1; i <= kEpisodes; ++i) {
        QFile f(dir + QStringLiteral("/Show.S01E%1.1080p.mkv").arg(i, 3, 10, QLatin1Char('0')));
        REQUIRE(f.open(QIODevice::WriteOnly));
        f.write(QUuid::createUuid().toRfc4122());
    }
    lt::add_files(fs, dir.toStdString());
    lt::create_torrent ct(fs, 16384, lt::create_torrent::v1_only);
    lt::set_piece_hashes(ct, tmp.path().toStdString());
    std::vector<char> buf;
    lt::bencode(std::back_inserter(buf), ct.generate());
    const QString torrent = tmp.filePath("long.torrent");
    {
        QFile f(torrent);
        REQUIRE(f.open(QIODevice::WriteOnly));
        f.write(buf.data(), qsizetype(buf.size()));
    }
    for (const QString &name : QDir(dir).entryList(QDir::Files))
        REQUIRE(QFile::rename(dir + '/' + name, dir + '/' + name + ".!bt"));
    SessionManager session;
    MetadataResolver resolver;
    QmlSessionBridge bridge(&session, &resolver);
    const int row = session.torrentCount();
    session.addTorrent(torrent, tmp.path());
    REQUIRE(pumpUntil([&] { return session.torrentCount() == row + 1; }));
    REQUIRE(pumpUntil([&] { return session.torrentAt(row).progress >= 1.0f; }, 30000));

    auto best = [](auto work) {
        qint64 least = std::numeric_limits<qint64>::max();
        for (int i = 0; i < 5; ++i) { QElapsedTimer t; t.start(); work(); least = std::min(least, t.nsecsElapsed()); }
        return least;
    };
    const QString hash = session.torrentHashAt(row);
    int episodes = 0;
    const qint64 library = best([&] {
        episodes = 0;
        for (const QVariant &v : bridge.movieLibrary())
            if (v.toMap().value("infoHash").toString() == hash) episodes = int(v.toMap().value("videos").toList().size());
    });
    const qint64 reads = best([&] {   // the price of two looks per episode
        QSettings s;
        for (int i = 0; i < kEpisodes * 2; ++i) s.value(QStringLiteral("resume_none_%1").arg(i));
    });
    CHECK(episodes == kEpisodes);
    INFO("library " << library / 1000 << " us, two looks per episode " << reads / 1000 << " us");
    CHECK(library < reads);
    session.removeTorrent(row, false);
}
#endif

// The player asks this every second. One question per piece held the engine,
// and the window with it, for 30 ms on a film of a thousand pieces.
TEST_CASE("streamFileStats does not ask for each piece in turn", "[session][stream]")
{
    app();
    QTemporaryDir tmp;
    REQUIRE(tmp.isValid());
    constexpr int kPieces = 3000, kPiece = 16 * 1024;
    const QString dir = tmp.path() + "/bat_pieces";
    REQUIRE(QDir().mkpath(dir));
    {
        QFile f(dir + "/Film.mkv");
        REQUIRE(f.open(QIODevice::WriteOnly));
        f.write(QUuid::createUuid().toRfc4122());
        REQUIRE(f.resize(qint64(kPieces) * kPiece));
    }
    lt::file_storage fs;
    lt::add_files(fs, dir.toStdString());
    lt::create_torrent ct(fs, kPiece, lt::create_torrent::v1_only);
    lt::set_piece_hashes(ct, tmp.path().toStdString());
    std::vector<char> buf;
    lt::bencode(std::back_inserter(buf), ct.generate());
    const QString torrent = tmp.filePath("pieces.torrent");
    {
        QFile f(torrent);
        REQUIRE(f.open(QIODevice::WriteOnly));
        f.write(buf.data(), qsizetype(buf.size()));
    }
    REQUIRE(QFile::rename(dir + "/Film.mkv", dir + "/Film.mkv.!bt"));
    SessionManager session;
    const int row = session.torrentCount();
    session.addTorrent(torrent, tmp.path());
    REQUIRE(pumpUntil([&] { return session.torrentCount() == row + 1; }));
    REQUIRE(pumpUntil([&] { return session.torrentAt(row).progress >= 1.0f; }, 30000));

    auto best = [](auto work) {   // the least of a few runs: a busy machine only adds
        qint64 least = std::numeric_limits<qint64>::max();
        for (int i = 0; i < 5; ++i) { QElapsedTimer t; t.start(); work(); least = std::min(least, t.nsecsElapsed()); }
        return least;
    };
    QVariantMap stats;
    const qint64 all = best([&] { stats = session.streamFileStats(row, 0); });
    const qint64 fifth = best([&] {   // the price of asking for a fifth of them one by one
        for (int i = 0; i < kPieces / 5; ++i) session.streamContiguousAvailableBytes(row, 0, qint64(i) * kPiece, 1);
    });
    CHECK(all < fifth);
    CHECK(stats.value("buffered").toDouble() == 1.0);
    CHECK(stats.value("progress").toDouble() == 1.0);
    CHECK(stats.value("headReceived").toLongLong() == 3 * 1024 * 1024);
    session.removeTorrent(row, false);
}

TEST_CASE("Session bridge: playing a torrent opens the episode left in the middle", "[bridge][playback]")
{
    app();
    QTemporaryDir tmp;
    REQUIRE(tmp.isValid());
    QDir().mkpath(tmp.path() + "/dl");
    const QString extra = tmp.path() + "/bat_video_cont";
    QDir().mkpath(extra);
    QFile e2(extra + "/Show.S01E02.mkv");               // larger than episode 1
    REQUIRE(e2.open(QIODevice::WriteOnly));
    e2.write(QByteArray(900, 'e'));
    e2.close();

    SessionManager session;
    MetadataResolver resolver;
    QmlSessionBridge bridge(&session, &resolver);
    bridge.setStreamPort(18768);
    const int row = session.torrentCount();
    session.addTorrent(makeVideoFixtureTorrent(tmp.path(), QStringLiteral("cont")), tmp.path() + "/dl");
    REQUIRE(pumpUntil([&] { return session.torrentCount() == row + 1; }));
    REQUIRE(pumpUntil([&] { return session.filesAt(row).size() == 3; }));
    const QString hash = session.torrentHashAt(row);
    int first = -1;
    const auto files = session.filesAt(row);
    for (int i = 0; i < int(files.size()); ++i)
        if (files[size_t(i)].path.contains(QLatin1String("S01E01"))) first = i;
    REQUIRE(first >= 0);
    const QString key = QStringLiteral("resume_%1_%2").arg(hash).arg(first);
    QSettings().setValue(key, 313792);
    QSettings().setValue(key + QStringLiteral("_at"), qint64(1000));

    QSignalSpy opened(&bridge, &QmlSessionBridge::openPlayer);
    bridge.playByHash(hash);
    REQUIRE(opened.count() == 1);
    CHECK(opened.at(0).at(3).toInt() == first);
    CHECK(bridge.watchState(hash).value(QStringLiteral("fileIndex")).toInt() == first);
    bridge.clearResume(hash, first);
    session.removeTorrent(row, false);
}
