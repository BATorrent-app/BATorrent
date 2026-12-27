#include <catch2/catch_test_macros.hpp>
#include "torrent/sessionconfig.h"
#include "torrent/types.h"
#include <QNetworkProxy>
#include <QSettings>
#include <QTcpServer>
#include <QTemporaryDir>
#include <QUdpSocket>
#include <algorithm>
#include <vector>

TEST_CASE("listenInterfaces: dual-stack by default", "[sessionconfig]") {
    REQUIRE(SessionConfig::listenInterfaces(QStringLiteral("0.0.0.0"), 6881, false)
            == QStringLiteral("0.0.0.0:6881,[::]:6881"));
}

TEST_CASE("listenInterfaces: forceIpv4 or bound IP is single", "[sessionconfig]") {
    REQUIRE(SessionConfig::listenInterfaces(QStringLiteral("0.0.0.0"), 6881, true)
            == QStringLiteral("0.0.0.0:6881"));
    REQUIRE(SessionConfig::listenInterfaces(QStringLiteral("192.168.1.2"), 6881, false)
            == QStringLiteral("192.168.1.2:6881"));
}

TEST_CASE("expandOnCompleteCommand quotes placeholders", "[sessionconfig]") {
    const QString cmd = SessionConfig::expandOnCompleteCommand(
        QStringLiteral("notify %N %D %H %Z %F"),
        QStringLiteral("It's a trap"),
        QStringLiteral("/tmp/dl"),
        QStringLiteral("abc"),
        42);
    REQUIRE(cmd == QStringLiteral(
        "notify 'It'\\''s a trap' '/tmp/dl' 'abc' '42' '/tmp/dl/It'\\''s a trap'"));
}

TEST_CASE("parseExtractPasswords splits on ; and newlines", "[sessionconfig]") {
    const auto pw = SessionConfig::parseExtractPasswords(
        QStringLiteral(" one ;two\n three \n;"));
    REQUIRE(pw == QStringList({QStringLiteral("one"), QStringLiteral("two"),
                               QStringLiteral("three")}));
}

TEST_CASE("autoCompleteSecondsFromIndex maps combo days", "[sessionconfig]") {
    REQUIRE(SessionConfig::autoCompleteSecondsFromIndex(0) == 0);
    REQUIRE(SessionConfig::autoCompleteSecondsFromIndex(1) == 86400);
    REQUIRE(SessionConfig::autoCompleteSecondsFromIndex(5) == 30 * 86400);
    REQUIRE(SessionConfig::autoCompleteSecondsFromIndex(99) == 0);
    REQUIRE(SessionConfig::autoCompleteSecondsFromIndex(-1) == 0);
}

TEST_CASE("portStatusCode", "[sessionconfig]") {
    REQUIRE(SessionConfig::portStatusCode(false, false) == 3);
    REQUIRE(SessionConfig::portStatusCode(true, true) == 1);
    REQUIRE(SessionConfig::portStatusCode(true, false) == 2);
}

TEST_CASE("planContentLayout strips common root", "[sessionconfig]") {
    const auto plan = SessionConfig::planContentLayout(
        2, "Game", {"Game/a.exe", "Game/b.dll"});
    REQUIRE(plan.size() == 2);
    REQUIRE(plan.at(0) == "a.exe");
    REQUIRE(plan.at(1) == "b.dll");
}

TEST_CASE("planContentLayout creates subfolder for single file", "[sessionconfig]") {
    const auto plan = SessionConfig::planContentLayout(1, "Movie", {"movie.mkv"});
    REQUIRE(plan.size() == 1);
    REQUIRE(plan.at(0) == "Movie/movie.mkv");
}

TEST_CASE("planContentLayout no-op for original or mismatched roots", "[sessionconfig]") {
    REQUIRE(SessionConfig::planContentLayout(0, "X", {"a/b"}).empty());
    REQUIRE(SessionConfig::planContentLayout(2, "X", {"A/a", "B/b"}).empty());
}

TEST_CASE("patchAdvancedKey maps known adv keys", "[sessionconfig]") {
    AdvancedSettings a;
    REQUIRE(SessionConfig::patchAdvancedKey(a, QStringLiteral("advAioThreads"), 12));
    REQUIRE(a.aioThreads == 12);
    REQUIRE(SessionConfig::patchAdvancedKey(a, QStringLiteral("advChokingAlgo"), 1));
    REQUIRE(a.chokingAlgorithm == 2);
    REQUIRE(SessionConfig::patchAdvancedKey(a, QStringLiteral("advIgnoreLan"), false));
    REQUIRE_FALSE(a.ignoreLimitsOnLAN);
    REQUIRE_FALSE(SessionConfig::patchAdvancedKey(a, QStringLiteral("advNope"), 1));
}

TEST_CASE("excludedFileIndexes matches case-insensitive regexes", "[sessionconfig]") {
    const QStringList paths{
        QStringLiteral("Movie/feature.mkv"),
        QStringLiteral("Movie/sample.mkv"),
        QStringLiteral("Movie/Subs/en.srt"),
    };
    const auto hit = SessionConfig::excludedFileIndexes(
        {QStringLiteral("sample"), QStringLiteral("\\.srt$"), QStringLiteral("(")},
        paths);
    REQUIRE(hit == std::vector<int>({1, 2}));
    REQUIRE(SessionConfig::excludedFileIndexes({}, paths).empty());
}

TEST_CASE("loadAdvanced: a zeroed block falls back to the defaults", "[sessionconfig]") {
    // What was in a user's registry: every number 0. libtorrent took the 0
    // connection speed as "never dial out", and a torrent sat at three peers.
    QSettings s(QStringLiteral("BATorrentTests"), QStringLiteral("loadAdvanced"));
    s.clear();
    for (const char *k : { "aioThreads", "hashingThreads", "filePoolSize", "checkingMemUsage", "connectionsLimit",
                           "connectionSpeed", "maxUploadsPerTorrent", "maxConnectionsPerTorrent",
                           "unchokeSlotsLimit", "sendBufferWatermark", "diskIOWriteMode" })
        s.setValue(QStringLiteral("adv/") + QLatin1String(k), 0);
    s.setValue(QStringLiteral("adv/maxUploadsPerTorrent"), -1);   // unlimited is a real choice
    const AdvancedSettings a = SessionConfig::loadAdvanced(s);
    const AdvancedSettings def;
    REQUIRE(a.connectionSpeed == def.connectionSpeed);
    REQUIRE(a.unchokeSlotsLimit == def.unchokeSlotsLimit);
    REQUIRE(a.aioThreads == def.aioThreads);
    REQUIRE(a.connectionsLimit == def.connectionsLimit);
    REQUIRE(a.maxConnectionsPerTorrent == def.maxConnectionsPerTorrent);
    REQUIRE(a.maxUploadsPerTorrent == -1);
    REQUIRE(a.diskIOWriteMode == 0);   // 0 is a real mode here
    s.clear();
}

// Hundreds of unanswered attempts filled the router's table, and nothing else on
// the computer could open a connection while the app ran.
TEST_CASE("dialRate: slows down when peers stop answering", "[sessionconfig]") {
    REQUIRE(SessionConfig::dialRate(0, 30, 30) == 30);
    REQUIRE(SessionConfig::dialRate(39, 30, 30) == 30);
    REQUIRE(SessionConfig::dialRate(40, 30, 30) == 4);
    REQUIRE(SessionConfig::dialRate(250, 30, 30) == 4);
    REQUIRE(SessionConfig::dialRate(25, 4, 30) == 4);    // still draining
    REQUIRE(SessionConfig::dialRate(10, 4, 30) == 30);
    REQUIRE(SessionConfig::dialRate(250, 2, 2) == 2);    // never above the user's own

    // A swarm where nobody answers, each attempt waiting 15 s.
    int rate = 30, waiting = 0, dialed = 0, worst = 0;
    std::vector<int> sent;
    for (int s = 0; s < 240; ++s) {
        rate = SessionConfig::dialRate(waiting, rate, 30);
        sent.push_back(rate);
        dialed += rate;
        waiting += rate - (s >= 15 ? sent[size_t(s - 15)] : 0);
        worst = std::max(worst, waiting);
    }
    REQUIRE(worst <= 120);
    REQUIRE(dialed <= 240 * 6);   // 7200 at full speed
}

// A port the system refuses left the app with no socket: nothing downloaded,
// and the port was saved, so it stayed that way.
TEST_CASE("SessionConfig: the random listen port is one that can be used", "[sessionconfig]")
{
    int asked = 0;
    const int port = SessionConfig::randomListenPort([&](int) { return ++asked == 4; });
    CHECK(asked == 4);          // three refused, the fourth kept
    CHECK(port >= 49152);
    CHECK(port <= 65535);
    CHECK(SessionConfig::portUsable(SessionConfig::randomListenPort()));
}

TEST_CASE("SessionConfig: a port taken for UDP alone is not usable", "[sessionconfig]")
{
    const int port = SessionConfig::randomListenPort();
    QUdpSocket taken;
    REQUIRE(taken.bind(QHostAddress::AnyIPv4, quint16(port), QAbstractSocket::DontShareAddress));
    CHECK_FALSE(SessionConfig::portUsable(port));
    taken.close();
    CHECK(SessionConfig::portUsable(port));
    // an application proxy does not change what the port is
    const QNetworkProxy before = QNetworkProxy::applicationProxy();
    QNetworkProxy::setApplicationProxy(QNetworkProxy(QNetworkProxy::HttpProxy, QStringLiteral("127.0.0.1"), 1));
    CHECK(SessionConfig::portUsable(port));
    QNetworkProxy::setApplicationProxy(before);
}

// The blocks Windows reserves move between restarts: a port that worked can be
// in one the next day. The app gets out of it by itself.
TEST_CASE("SessionConfig: a drawn port the system took is drawn again at start", "[sessionconfig]")
{
    QTemporaryDir dir;
    QSettings s(dir.filePath("s.ini"), QSettings::IniFormat);
    const auto yes = [](int) { return true; };
    const auto no = [](int) { return false; };
    const QString key = QStringLiteral("listenPort");

    const int first = SessionConfig::startListenPort(s, no, yes);      // first start
    CHECK(s.value(key).toInt() == first);
    CHECK(SessionConfig::startListenPort(s, no, yes) == first);        // kept: a port forward stays valid

    const int next = SessionConfig::startListenPort(s, [&](int p) { return p == first; },
                                                    [&](int p) { return p != first; });
    CHECK(next != first);
    CHECK(s.value(key).toInt() == next);

    s.setValue(key, 51413);                                           // the user's own choice
    CHECK(SessionConfig::startListenPort(s, yes, yes) == 51413);
    CHECK(s.value(key).toInt() == 51413);

    // settings from before the app noted which port was its own
    QSettings old(dir.filePath("old.ini"), QSettings::IniFormat);
    old.setValue(key, 6881);
    CHECK(SessionConfig::startListenPort(old, yes, yes) == 6881);      // never one it draws
    old.clear();
    old.setValue(key, 57481);
    CHECK(SessionConfig::startListenPort(old, [](int p) { return p == 57481; },
                                         [](int p) { return p != 57481; }) != 57481);
}

TEST_CASE("SessionConfig: a port that is only busy is not a reserved one", "[sessionconfig]")
{
    const int port = SessionConfig::randomListenPort();
    QTcpServer tcp;
    QUdpSocket udp;
    REQUIRE(tcp.listen(QHostAddress::AnyIPv4, quint16(port)));
    REQUIRE(udp.bind(QHostAddress::AnyIPv4, quint16(port), QAbstractSocket::DontShareAddress));
    CHECK_FALSE(SessionConfig::portUsable(port));
    CHECK_FALSE(SessionConfig::portReserved(port));
}
