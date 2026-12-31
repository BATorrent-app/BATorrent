// SPDX-License-Identifier: MIT
// Copyright (c) 2024-2026 Mateus Cruz
// See LICENSE file for details
//
// Where dubs come from: what an update does to an install's sources, asking
// again when the network drops a request, and the page knowing that everyone
// has answered. Its own binary because AddonManager reads its settings once.

#include <catch2/catch_test_macros.hpp>

#include "httptestserver.h"
#include "bridges/qmladdonbridge.h"
#include "bridges/search/qmlsearchbridge.h"
#include "services/discovery/addonmanager.h"
#include "services/discovery/discoveryservice.h"
#include "services/platform/contentlanguage.h"

#include <QApplication>
#include <QClipboard>
#include <QElapsedTimer>
#include <QSettings>
#include <QSignalSpy>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTimer>

namespace {

template <typename P> bool waitFor(P done, int ms = 8000)
{
    QElapsedTimer t;
    t.start();
    while (!done() && t.elapsed() < ms) QCoreApplication::processEvents(QEventLoop::AllEvents, 10);
    return done();
}

AddonManager &updated();

// Answers a path with its body; the first `drops` requests to it are hung up on.
class Server : public QTcpServer
{
public:
    struct Page { QByteArray body; int drops = 0; int status = 200; int delayMs = 0; int asked = 0; };
    QHash<QString, Page> pages;   // by a piece of the path
    QStringList paths;            // everything asked

    Server() { updated(); listen(QHostAddress::LocalHost); }   // the app first: sockets need it
    QString url() const { return QStringLiteral("http://127.0.0.1:%1").arg(serverPort()); }

protected:
    void incomingConnection(qintptr handle) override
    {
        auto *sock = new QTcpSocket(this);
        sock->setSocketDescriptor(handle);
        connect(sock, &QTcpSocket::disconnected, sock, &QObject::deleteLater);
        connect(sock, &QTcpSocket::readyRead, this, [this, sock] {
            const QString path = QString::fromLatin1(sock->readAll().split(' ').value(1));
            paths << path;
            for (auto it = pages.begin(); it != pages.end(); ++it) {
                if (!path.contains(it.key())) continue;
                Page &p = it.value();
                if (++p.asked <= p.drops) { sock->abort(); return; }
                QTimer::singleShot(p.delayMs, sock, [sock, p] {
                    sock->write("HTTP/1.1 " + QByteArray::number(p.status) + " X\r\nConnection: close\r\nContent-Length: "
                                + QByteArray::number(p.body.size()) + "\r\n\r\n" + p.body);
                    sock->disconnectFromHost();
                });
                return;
            }
            sock->abort();
        });
    }
};

const char kHash[] = "0123456789abcdef0123456789abcdef01234567";
const char kHash2[] = "89abcdef0123456789abcdef0123456789abcdef";

QByteArray stream(const QByteArray &name, const QByteArray &hash = kHash, const QByteArray &langs = {})
{
    return "{\"streams\":[{\"infoHash\":\"" + hash + "\",\"title\":\"" + name
         + "\\n\xF0\x9F\x91\xA4 50 \xF0\x9F\x92\xBE 2 GB \xE2\x9A\x99\xEF\xB8\x8F Site" + (langs.isEmpty() ? QByteArray() : "\\n" + langs) + "\"}]}";
}

// An install as 5.0's betas left it, updated: read by the first instance().
AddonManager &updated()
{
    static AddonManager *m = [] {
        qputenv("QT_QPA_PLATFORM", "offscreen");
        static int argc = 1;
        static char arg0[] = "test_dubsources";
        static char *argv[] = { arg0, nullptr };
        QStandardPaths::setTestModeEnabled(true);
        QCoreApplication::setOrganizationName(QStringLiteral("BATorrentDubSourcesTest"));
        QCoreApplication::setApplicationName(QStringLiteral("BATorrentDubSourcesTest"));
        new QApplication(argc, argv);
        nointernet::install();
        QmlSearchBridge::gameNet() = {};   // UDP goes around the proxy
        ContentLanguage::set(Translator::Portuguese);

        QSettings s("BATorrent", "BATorrent");
        s.setValue("addonCatalogSeed", 6);
        const QList<QPair<QString, QString>> had = {
            { "com.stremio.brazuca.addon", "https://94c8cb9f702d-brazuca-torrents.baby-beamup.club" },
            { "", "https://torrentio.strem.fun/providers=comando,bludv,micoleaodublado,yts,eztv,rarbg,1337x|language=portuguese" },
            { "com.torrentsdb.addon", "https://torrentsdb.com" },
        };
        s.beginWriteArray("addons");
        for (int i = 0; i < had.size(); ++i) {
            s.setArrayIndex(i);
            s.setValue("id", had[i].first);
            s.setValue("name", had[i].second);
            s.setValue("url", had[i].second);
            s.setValue("types", QStringList{ "movie", "series" });
            s.setValue("resources", QStringList{ "stream" });
            s.setValue("enabled", i != 2);   // TorrentsDB: switched off by hand
        }
        s.endArray();
        s.setValue("seededProviderIds", QStringList{ "apibay", "nyaa_api", "torrents_csv", "bitsearch" });
        s.beginWriteArray("searchProviders");
        s.setArrayIndex(0);
        s.setValue("id", "nyaa_api");
        s.setValue("name", "Nyaa.si");
        s.setValue("urlTemplate", "https://nyaa.si/api/v2?q={query}&limit=50");
        s.endArray();
        s.sync();
        return &AddonManager::instance();
    }();
    return *m;
}

// Only the sources of the case, on `srv`.
void only(Server &srv, const QStringList &addons, const QStringList &providers)
{
    AddonManager &m = updated();
    while (!m.addons().isEmpty()) m.removeAddon(0);
    while (!m.searchProviders().isEmpty()) m.removeSearchProvider(0);
    m.setTorrentSearchEnabled(false);
    for (const QString &a : addons) {
        srv.pages.insert(a + "/manifest.json", { "{\"id\":\"" + a.toUtf8() + "\",\"name\":\"" + a.toUtf8()
                                                 + "\",\"types\":[\"movie\"],\"resources\":[\"stream\"]}" });
        const int before = m.addons().size();
        m.addAddon(srv.url() + QLatin1Char('/') + a);
        REQUIRE(waitFor([&] { return m.addons().size() > before; }));
    }
    for (const QString &p : providers) {
        SearchProvider s;
        s.id = s.name = p;
        s.urlTemplate = srv.url() + QLatin1Char('/') + p + (p.startsWith("byid") ? "?q={imdb}" : "?q={query}");
        s.arrayPath = QStringLiteral("results");
        s.namePath = QStringLiteral("title");
        m.addSearchProvider(s);
    }
}

QVariantMap details(const QString &imdb)
{
    return { { "imdbId", imdb }, { "originalTitle", "Home Alone" }, { "englishTitle", "Home Alone" },
             { "originalLanguage", "en" } };
}

}

TEST_CASE("An update brings the new sources and leaves the person's switches", "[dubsources]")
{
    AddonManager &m = updated();
    QHash<QString, bool> on;
    for (const AddonManifest &a : m.addons()) on.insert(a.id.isEmpty() ? a.url : a.id, a.enabled);
    CHECK(on.value("brazilian-addon"));                    // Mico-Leão Dublado, new
    CHECK_FALSE(on.value("com.stremio.brazuca.addon", true));   // retired
    CHECK_FALSE(on.value("https://torrentio.strem.fun/providers=comando,bludv,micoleaodublado,yts,eztv,rarbg,1337x|language=portuguese", true));
    CHECK_FALSE(on.value("com.torrentsdb.addon", true));   // off by hand, still off

    QHash<QString, QString> url;
    for (const SearchProvider &p : m.searchProviders()) url.insert(p.id, p.urlTemplate);
    CHECK(url.value("nyaa_api").contains("page=rss"));     // its JSON search is gone
    CHECK(url.value("torrentindexer_ptbr").contains("{imdb}"));
}

TEST_CASE("A dropped request is asked again, a refusal is not", "[dubsources]")
{
    Server srv;
    only(srv, { "shaky", "refuses" }, {});
    srv.pages.insert("shaky/stream", { stream("Home.Alone.1990.1080p"), 2 });
    srv.pages.insert("refuses/stream", { "no", 0, 404 });
    AddonManager &m = updated();
    QSignalSpy got(&m, &AddonManager::streamsFor), done(&m, &AddonManager::streamsDone);
    m.getStreamsFor("movie", "tt0099785");
    REQUIRE(waitFor([&] { return done.count() == 2; }));
    CHECK(got.count() == 1);
    CHECK(srv.pages.value("shaky/stream").asked == 3);
    CHECK(srv.pages.value("refuses/stream").asked == 1);
}

// One source failing counted twice, and the search ended with others still on
// the way: the page would have said "nothing dubbed" too soon.
TEST_CASE("The page knows when every source has answered, and which did not", "[dubsources]")
{
    Server srv;
    only(srv, { "good", "silent" }, { "broken", "slow" });
    srv.pages.insert("good/stream", { stream("Home.Alone.1990.1080p") });
    srv.pages.insert("silent/stream", { "", 99 });
    srv.pages.insert("broken?", { "", 0, 404 });
    srv.pages.insert("slow?", { "{\"results\":[]}", 0, 200, 600 });
    AddonManager &m = updated();
    QSignalSpy provider(&m, &AddonManager::providerDone);

    QmlSearchBridge bridge(nullptr);
    DiscoveryService disco;
    bridge.setDiscovery(&disco);
    bridge.openTitle({ { "title", "Home Alone" }, { "type", "movie" }, { "tmdbId", 771 }, { "year", "1990" } });
    CHECK_FALSE(bridge.sourcesSettled());
    emit disco.workDetailsReady(771, details("tt0099785"));

    REQUIRE(waitFor([&] { return provider.count() == 1; }));
    CHECK(provider.first().at(0).toString() == "broken");
    CHECK(bridge.searching());              // "slow" is still to answer
    CHECK_FALSE(bridge.sourcesSettled());
    REQUIRE(waitFor([&] { return bridge.sourcesSettled(); }));
    CHECK(provider.count() == 2);
    CHECK(bridge.results().size() == 1);    // settled only once its rows are on the page
    QStringList silent = bridge.silentSources();
    silent.sort();
    CHECK(silent == QStringList{ "broken", "silent" });
}

TEST_CASE("A source asked by IMDb id says the audio, and only of that title", "[dubsources]")
{
    Server srv;
    only(srv, {}, { "byid" });
    srv.pages.insert("byid?q=tt0099785", { QByteArray(
        "{\"results\":["
        "{\"title\":\"Esque\xCE\xBF.1990\",\"info_hash\":\"") + kHash + "\",\"imdb\":\"https://www.imdb.com/title/tt0099785\","
        "\"audio\":[\"brazilian\",\"eng\"]},"
        "{\"title\":\"Another Film\",\"info_hash\":\"" + kHash2 + "\",\"imdb\":\"https://www.imdb.com/title/tt0000001\","
        "\"audio\":[\"brazilian\"]}]}" });
    QmlSearchBridge bridge(nullptr);
    DiscoveryService disco;
    bridge.setDiscovery(&disco);
    bridge.openTitle({ { "title", "Esqueceram de Mim" }, { "type", "movie" }, { "tmdbId", 771 }, { "year", "1990" } });
    emit disco.workDetailsReady(771, details("tt0099785"));
    REQUIRE(waitFor([&] { return bridge.sourcesSettled(); }));
    REQUIRE(bridge.results().size() == 1);
    CHECK(srv.paths == QStringList{ "/byid?q=tt0099785" });   // once, not once per name
    const QVariantMap row = bridge.results().first().toMap();
    CHECK(row.value("byId").toBool());                       // listed whatever its name says
    CHECK(row.value("audioMode").toString() == "dub");
}

// An indexer and an addon often have the same torrent, and only the addon
// knows its audio. The row the indexer listed first kept saying nothing.
TEST_CASE("What one source knows of a torrent counts for the row another listed", "[dubsources]")
{
    Server srv;
    only(srv, {}, {});
    AddonManager &m = updated();
    QmlSearchBridge bridge(nullptr);
    DiscoveryService disco;
    bridge.setDiscovery(&disco);
    bridge.openTitle({ { "title", "Esqueceram de Mim" }, { "type", "movie" }, { "tmdbId", 771 }, { "year", "1990" } });
    TorrentSearchResult t;
    t.name = "Home Alone 1990 1080p DUAL";
    t.infoHash = kHash;
    t.magnet = QStringLiteral("magnet:?xt=urn:btih:%1").arg(QLatin1String(kHash));
    t.imdbId = "tt0099785";   // known to the indexer before the title's own is
    emit m.torrentSearchResults({ t });
    REQUIRE(bridge.results().size() == 1);
    const auto mode = [&] { return bridge.results().first().toMap().value("audioMode").toString(); };
    CHECK(mode() == "maybe");

    emit disco.workDetailsReady(771, details("tt0099785"));
    StreamResult s;
    s.addonName = "Torrentio";
    s.torrentName = s.title = t.name;
    s.magnet = t.magnet;
    s.source = "Comando";
    s.languages = QStringLiteral("Dual Audio / \U0001F1EC\U0001F1E7 / \U0001F1F5\U0001F1F9");
    emit m.streamsFor("tt0099785", { s });
    CHECK(bridge.results().size() == 1);
    CHECK(mode() == "dub");
    CHECK(bridge.results().first().toMap().value("byId").toBool());
}

TEST_CASE("A search in German, Polish or Turkish knows which releases are in it", "[dubsources]")
{
    Server srv;
    only(srv, {}, {});
    AddonManager &m = updated();
    const struct Back { ~Back() { ContentLanguage::set(Translator::Portuguese); } } back;
    const char *web = "Gladiator 2000 1080p ATVP WEB-DL DD 5 1 H 264-PiRaTeS";
    const struct { Translator::Language lang; const char *tag; const char *mine; } cases[] = {
        { Translator::German, "DE", "Gladiator.2000.Extended.1080p.BluRay.German.AC3" },
        { Translator::Polish, "PL", "Gladiator (2000) [1080p] [H264] [Lektor] SYRIX" },
        { Translator::Turkish, "TR", "Gladiator (2000) 1080p WEB-DL [EN-TR] H.264-TURG" },
    };
    for (const auto &c : cases) {
        INFO(c.tag);
        ContentLanguage::set(c.lang);
        QmlSearchBridge bridge(nullptr);
        DiscoveryService disco;
        bridge.setDiscovery(&disco);
        bridge.openTitle({ { "title", "Gladiator" }, { "type", "movie" }, { "tmdbId", 98 }, { "year", "2000" } });
        TorrentSearchResult own, other;
        own.name = c.mine;
        own.infoHash = kHash;
        other.name = web;
        other.infoHash = kHash2;
        emit m.torrentSearchResults({ own, other });
        REQUIRE(bridge.results().size() == 2);
        for (const QVariant &v : bridge.results()) {
            const QVariantMap r = v.toMap();
            const bool mine = r.value("coverHash").toString() == QLatin1String(kHash);
            CHECK(r.value("audioMode").toString() == (mine ? "dub" : "original"));
            CHECK(r.value("langs").toStringList().contains(QLatin1String(c.tag)) == mine);
        }
        CHECK(bridge.dubTag().startsWith(QLatin1String(c.tag)));
    }
}

TEST_CASE("A film made in Portuguese is in Portuguese, under any of its names", "[dubsources]")
{
    Server srv;
    only(srv, {}, {});
    AddonManager &m = updated();
    QmlSearchBridge bridge(nullptr);
    DiscoveryService disco;
    bridge.setDiscovery(&disco);
    bridge.openTitle({ { "title", "Cidade de Deus" }, { "type", "movie" }, { "tmdbId", 598 }, { "year", "2002" } });
    emit disco.workDetailsReady(598, { { "imdbId", "tt0317248" }, { "originalTitle", "Cidade de Deus" },
                                       { "englishTitle", "City of God" }, { "originalLanguage", "pt" } });
    TorrentSearchResult film, other;
    film.name = "City.of.God.2002.1080p.BluRay.x264-CiNEFiLE";
    film.infoHash = kHash;
    film.seeders = 10;
    other.name = "City of Angels 1998 1080p DUAL PT-BR";
    other.infoHash = kHash2;
    other.seeders = 900;
    for (auto *t : { &film, &other }) t->magnet = "magnet:?xt=urn:btih:" + t->infoHash;
    emit m.torrentSearchResults({ film, other });
    REQUIRE(bridge.results().size() == 2);
    int filmAt = -1;
    for (int i = 0; i < 2; ++i) if (bridge.results().at(i).toMap().value("name") == film.name) filmAt = i;
    const QVariantMap row = bridge.results().at(filmAt).toMap();
    CHECK(row.value("audioMode").toString() == "dub");
    CHECK(row.value("ownAudio").toBool());
    // the pick is a film the page lists, not the better seeded one it hides
    CHECK(bridge.bestResultIndex() == filmAt);
}

TEST_CASE("A dub with no torrent name takes the film's", "[dubsources]")
{
    Server srv;
    only(srv, {}, {});
    QmlSearchBridge bridge(nullptr);
    DiscoveryService disco;
    bridge.setDiscovery(&disco);
    bridge.openTitle({ { "title", "Shrek" }, { "type", "movie" }, { "tmdbId", 808 }, { "year", "2001" } });
    emit disco.workDetailsReady(808, { { "imdbId", "tt0126029" }, { "originalTitle", "Shrek" }, { "englishTitle", "Shrek" } });
    StreamResult s;
    s.addonName = QStringLiteral("Mico-Leão Dublado");
    s.torrentName = s.title = "DUBLADO MP4 720P (580 MB)";
    s.magnet = QStringLiteral("magnet:?xt=urn:btih:%1").arg(QLatin1String(kHash));
    emit updated().streamsFor("tt0126029", { s });
    REQUIRE(bridge.results().size() == 1);
    CHECK(bridge.results().first().toMap().value("name").toString() == "Shrek (2001) DUBLADO MP4 720P (580 MB)");
    CHECK(bridge.results().first().toMap().value("audioMode").toString() == "dub");
}

// Three ways of writing a row: a film's page keeps each addon's words and place,
// and tells a torrent from what is not one.
TEST_CASE("A film's page keeps each addon's answer as it came", "[dubsources]")
{
    Server srv;
    only(srv, { "one", "two", "keyed", "down" }, {});
    srv.pages.insert("one/stream", { QByteArray("{\"streams\":[{\"name\":\"one\\n4k\",\"title\":\"B\\n3 seeds\",\"infoHash\":\"") + kHash2
        + "\"},{\"name\":\"one\\n1080p\",\"title\":\"A\\n105 seeds\",\"infoHash\":\"" + kHash
        + "\"},{\"name\":\"one\\n1080p\",\"title\":\"A, another file\",\"infoHash\":\"" + kHash
        + "\"},{\"name\":\"one\\n720p\",\"title\":\"C DUBLADO\\n1 seeds\",\"infoHash\":\"cccccccccccccccccccccccccccccccccccccccc\"}]}" });
    srv.pages.insert("two/stream", { QByteArray("{\"streams\":[{\"name\":\"[P2P] x\",\"description\":\"A.mkv\\n1 GiB\",\"infoHash\":\"") + kHash
        + "\"},{\"name\":\"rd\",\"url\":\"https://debrid.example/f.mkv\"}]}" });
    srv.pages.insert("keyed/stream", { "{\"streams\":[{\"name\":\"k\",\"description\":\"Set me up first\",\"externalUrl\":\"https://k\"}]}" });
    srv.pages.insert("down/stream", { "", 0, 404 });
    updated();

    QmlSearchBridge bridge(nullptr);
    DiscoveryService disco;
    bridge.setDiscovery(&disco);
    bridge.openTitle({ { "title", "Home Alone" }, { "type", "movie" }, { "tmdbId", 771 }, { "year", "1990" } });
    emit disco.workDetailsReady(771, details("tt0099785"));
    REQUIRE(bridge.filmAddons().size() == 4);
    CHECK(bridge.filmAddons().first().toMap().value("state") == "asking");
    REQUIRE(waitFor([&] { return bridge.sourcesSettled(); }));

    const QVariantList a = bridge.filmAddons();
    const auto of = [&](int i, const char *k) { return a.at(i).toMap().value(k); };
    REQUIRE(a.size() == 4);
    const QVariantList one = bridge.filmAddonRows(of(0, "url").toString());
    REQUIRE(one.size() == 3);                                       // a torrent once, not per file
    // set up by nobody: the app's language first, then 1080p before 4K
    CHECK(one.at(0).toMap().value("text").toString() == "C DUBLADO\n1 seeds");
    CHECK(one.at(1).toMap().value("text").toString() == "A\n105 seeds");
    CHECK(one.at(2).toMap().value("label").toString() == "4k");
    const QVariantMap two = bridge.filmAddonRows(of(1, "url").toString()).value(0).toMap();
    CHECK(two.value("text").toString() == "A.mkv\n1 GiB");
    CHECK(two.value("label").toString() == "[P2P] x");
    CHECK(two.contains("sizeBytes"));                               // the footer counts what does not fit
    CHECK(of(1, "others").toInt() == 1);
    CHECK(of(2, "count").toInt() == 0);
    CHECK(of(2, "says").toString() == "Set me up first");
    CHECK(of(3, "state").toString() == "failed");
    // both addons' copies are the one torrent the page can add
    CHECK(bridge.indexOfHash(kHash) >= 0);
    CHECK(bridge.indexOfHash(kHash2) >= 0);
    CHECK(bridge.indexOfHash("nope") == -1);
}

// The same page for an episode: asked as "tt:season:episode", kept per episode.
TEST_CASE("An episode's page keeps each addon's answer, episode by episode", "[dubsources]")
{
    Server srv;
    only(srv, { "one", "two" }, {});
    srv.pages.insert("one/stream/series/tt0397306:1:1", { stream("American Dad S01 1080p", kHash) });
    srv.pages.insert("one/stream/series/tt0397306:1:2", { stream("American Dad S01 720p", kHash2) });
    srv.pages.insert("two/stream", { "{\"streams\":[]}" });
    // the helper's addons are for films
    for (const char *a : { "one", "two" })
        srv.pages[QLatin1String(a) + "/manifest.json"].body.replace("[\"movie\"]", "[\"movie\",\"series\"]");
    AddonManager &m = updated();
    while (!m.addons().isEmpty()) m.removeAddon(0);
    for (const char *a : { "one", "two" }) {
        const int before = m.addons().size();
        m.addAddon(srv.url() + QLatin1Char('/') + QLatin1String(a));
        REQUIRE(waitFor([&] { return m.addons().size() > before; }));
    }

    QmlSearchBridge bridge(nullptr);
    DiscoveryService disco;
    bridge.setDiscovery(&disco);
    bridge.openTitle({ { "title", "American Dad!" }, { "type", "series" }, { "tmdbId", 1433 }, { "year", "2005" } });
    CHECK(bridge.filmAddons().isEmpty());              // no episode open yet
    bridge.fetchEpisodeStreams(1, 1);
    CHECK(bridge.filmAddons().isEmpty());              // no IMDb id (no TMDB here), nothing to ask by
    emit disco.workDetailsReady(1433, details("tt0397306"));
    REQUIRE(bridge.filmAddons().size() == 2);          // its episode numbers are on the way
    CHECK(bridge.filmAddons().first().toMap().value("state") == "asking");
    const auto rows = [&] { return bridge.filmAddonRows(srv.url() + "/one"); };
    REQUIRE(waitFor([&] { return rows().size() == 1; }));
    CHECK(rows().first().toMap().value("hash").toString() == kHash);
    REQUIRE(waitFor([&] { return bridge.indexOfHash(kHash, 1, 1) >= 0; }));

    bridge.fetchEpisodeStreams(1, 2);
    REQUIRE(waitFor([&] { return rows().size() == 1 && rows().first().toMap().value("hash").toString() == kHash2; }));
    const int asked = srv.paths.size();
    bridge.fetchEpisodeStreams(1, 1);                  // back to the first: kept, not asked again
    CHECK(rows().first().toMap().value("hash").toString() == kHash);
    CHECK(srv.paths.size() == asked);
}

TEST_CASE("What Settings says of a source is a text to translate", "[dubsources]")
{
    const auto save = [](const QString &array, const QList<QMap<QString, QString>> &rows) {
        QSettings s("BATorrent", "BATorrent");
        s.beginWriteArray(array, rows.size());
        for (int i = 0; i < rows.size(); ++i) {
            s.setArrayIndex(i);
            for (auto it = rows[i].begin(); it != rows[i].end(); ++it) s.setValue(it.key(), it.value());
        }
        s.endArray();
    };
    Server srv;
    only(srv, {}, {});
    const QString own = QStringLiteral("Provides torrent streams from scraped providers");
    save("addons", {
        { { "id", "com.stremio.torrentio.addon" }, { "url", "https://torrentio.strem.fun/language=german" }, { "description", own } },
        { { "id", "com.stremio.torrentio.addon" }, { "url", "https://torrentio.strem.fun/sort=size" }, { "description", own } },
        { { "id", "org.stranger" }, { "url", "https://stranger.example" }, { "description", own } } });
    save("searchProviders", {
        { { "id", "jackett_local" }, { "name", "Jackett (todos os seus indexers)" }, { "note", "Uma fonte cobre TODOS" } },
        { { "id", "bitsearch" }, { "name", "BitSearch (multi-idioma)" }, { "note", "" } } });
    AddonManager &m = updated();
    m.loadAddons();
    m.loadSearchProviders();

    QmlAddonBridge bridge;
    const auto addons = bridge.installed();
    REQUIRE(addons.size() == 3);
    CHECK(addons[0].toMap().value("descKey") == "addon_sug_torrentio_de");   // by its address first
    CHECK(addons[1].toMap().value("descKey") == "addon_sug_torrentio");
    CHECK(addons[2].toMap().value("descKey").toString().isEmpty());
    CHECK(addons[2].toMap().value("description") == own);

    const auto sources = bridge.searchProviders();
    REQUIRE(sources.size() == 2);
    CHECK(sources[0].toMap().value("name") == "Jackett");
    CHECK(sources[0].toMap().value("noteKey") == "src_note_jackett");
    CHECK(sources[1].toMap().value("name") == "BitSearch");
    for (const auto &s : bridge.sourceCatalog())
        CHECK(s.toMap().value("noteKey").toString().startsWith("src_note_"));
}

TEST_CASE("Any addon is set up on its own page and keeps its place", "[dubsources]")
{
    Server srv;
    only(srv, { "first", "plain", "conf" }, {});
    AddonManager &m = updated();
    const QString conf = srv.url() + "/conf", set = srv.url() + "/conf/lang=pt";
    srv.pages.remove("conf/manifest.json");
    const QByteArray manifest = "{\"id\":\"conf\",\"name\":\"conf\",\"types\":[\"movie\"],\"resources\":[\"stream\"],"
                                "\"behaviorHints\":{\"configurable\":true}}";
    srv.pages.insert("/conf/manifest.json", { manifest });
    srv.pages.insert("lang=pt/manifest.json", { manifest });
    m.setAddonEnabled(2, false);

    QmlAddonBridge bridge;
    QSignalSpy page(&bridge, &QmlAddonBridge::openPage);
    bridge.configure(srv.url() + "/plain");
    REQUIRE(waitFor([&] { return !bridge.configError().isEmpty(); }));   // it has no page
    CHECK(page.isEmpty());

    bridge.configure(conf);
    REQUIRE(waitFor([&] { return !page.isEmpty(); }));
    CHECK(page.first().first().toUrl().toString() == conf + "/configure");

    QClipboard *clip = QGuiApplication::clipboard();
    clip->setText("https://elsewhere.example/x/manifest.json");
    bridge.readClipboard();
    CHECK_FALSE(bridge.configReady());          // a link of another site is not offered
    clip->setText(conf + "/manifest.json");
    bridge.readClipboard();
    CHECK_FALSE(bridge.configReady());          // nor the one in use
    clip->setText(set + "/manifest.json");
    bridge.readClipboard();
    REQUIRE(bridge.configReady());
    bridge.useCopiedLink();
    REQUIRE(waitFor([&] { return m.addonIndex(set) >= 0; }));
    CHECK(m.addonIndex(set) == 2);              // same place, same switch
    CHECK(m.addonIndex(conf) == -1);
    CHECK_FALSE(m.addons().at(2).enabled);
    CHECK(bridge.configuring().isEmpty());

    // a link that does not answer leaves the addon as it was
    clip->setText(srv.url() + "/conf/dead/manifest.json");
    srv.pages.insert("/conf/dead/", { "", 0, 404 });
    bridge.pasteLink(set);
    REQUIRE(waitFor([&] { return !bridge.configError().isEmpty(); }));
    CHECK(m.addonIndex(set) == 2);
    clip->setText("hello");
    bridge.pasteLink(set);
    CHECK(m.addonIndex(set) == 2);

    bridge.showFirst(set);
    CHECK(m.addonIndex(set) == 0);
    CHECK(m.addons().size() == 3);
}

// With nothing usable of the title, Get & Install took last year's game and Get & Watch another film.
TEST_CASE("Nothing of the picked title is no pick, not another title", "[dubsources]")
{
    Server srv;
    only(srv, {}, {});
    AddonManager &m = updated();
    const auto pick = [&](const QString &title, const QString &type, const QStringList &names) {
        QmlSearchBridge bridge(nullptr);
        bridge.openTitle({ { "title", title }, { "type", type } });
        QList<TorrentSearchResult> found;
        for (const QString &n : names) {
            TorrentSearchResult t;
            t.name = n;
            t.infoHash = found.isEmpty() ? kHash : kHash2;
            t.magnet = "magnet:?xt=urn:btih:" + t.infoHash;
            t.seeders = found.isEmpty() ? 900 : 5;
            t.size = 20LL << 30;
            found << t;
        }
        emit m.torrentSearchResults(found);
        REQUIRE(bridge.results().size() == names.size());
        const int i = bridge.bestResultIndex();
        return i < 0 ? QString() : bridge.results().at(i).toMap().value("name").toString();
    };
    CHECK(pick("Football Manager 2026", "game", { "Football Manager 2025 v25.4-FitGirl" }).isEmpty());
    CHECK(pick("The Lion King", "movie", { "The Jungle Book 2016 1080p BluRay x264" }).isEmpty());
    CHECK(pick("Football Manager 2026", "game", { "Football Manager 2025 v25.4-FitGirl", "Football Manager 2026-RUNE" })
          .startsWith("Football Manager 2026"));

    srv.pages["/other"].body = "{\"results\":[{\"title\":\"Football Manager 2025 v25.4-FitGirl\"}]}";
    QmlSearchBridge bridge(nullptr);
    QSignalSpy none(&bridge, &QmlSearchBridge::watchNoRelease);
    bridge.getAndWatch("Football Manager 2026", "2026", "game");
    CHECK(waitFor([&] { return none.size() == 1; }));
}

// BitSearch calls files nobody has 6000 seeds, and a game's page was full of
// them. Saved in the settings and switched on, it still answers for films.
TEST_CASE("A source full of fake games is not asked for games, and still is for films", "[dubsources]")
{
    Server srv;
    only(srv, {}, { "bitsearch", "other" });
    for (const char *p : { "/bitsearch", "/other" }) srv.pages[p].body = "{\"results\":[]}";
    const auto asked = [&](const QString &type) {
        srv.paths.clear();
        QmlSearchBridge bridge(nullptr);
        bridge.openTitle({ { "title", "Some Name" }, { "type", type } });
        REQUIRE(waitFor([&] { return !bridge.searching(); }));
        return QPair<bool, bool>{ !srv.paths.filter("/bitsearch").isEmpty(), !srv.paths.filter("/other").isEmpty() };
    };
    CHECK(asked("game") == QPair<bool, bool>{ false, true });
    CHECK(asked("movie") == QPair<bool, bool>{ true, true });
    CHECK(asked("series") == QPair<bool, bool>{ true, true });
    CHECK(updated().searchProviders().first().enabled);

    // the one line a search shows about its best match
    srv.paths.clear();
    QmlSearchBridge bridge(nullptr);
    QSignalSpy said(&updated(), &AddonManager::torrentSummaryReady);
    bridge.summarizeSources("Some Game", "game");
    REQUIRE(waitFor([&] { return said.size() == 1; }));
    CHECK(srv.paths.filter("/bitsearch").isEmpty());
    bridge.summarizeSources("Some Film", "movie");
    REQUIRE(waitFor([&] { return said.size() == 2; }));
    CHECK_FALSE(srv.paths.filter("/bitsearch").isEmpty());
}
