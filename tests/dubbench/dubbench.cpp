// SPDX-License-Identifier: MIT
// Copyright (c) 2024-2026 Mateus Cruz
// See LICENSE file for details
//
// Not a test: puts the replies fetch.py saved through the app's own search
// (AddonParse, QmlSearchBridge, FindTitleLogic.qml) and writes each title's
// list in the order the page shows it. report.py reads that.
//
//     dubbench REPLIES.json ROWS.json

#include "bridges/search/qmlsearchbridge.h"
#include "services/discovery/addoncatalog.h"
#include "services/discovery/addonmanager.h"
#include "services/discovery/addonparse.h"
#include "services/discovery/discoveryservice.h"
#include "services/platform/contentlanguage.h"

#include <QApplication>
#include <QElapsedTimer>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QQmlComponent>
#include <QQmlContext>
#include <QQmlEngine>
#include <QNetworkProxy>
#include <QStandardPaths>
#include <QTcpServer>
#include <QTcpSocket>
#include <cstdio>

// The page's list: SearchReleasesPanel for a film, SearchEpisodeSources for an episode.
static const char *kPage = R"(
import QtQuick
QtObject {
    property var logic: FindTitleLogic {}
    function film() {
        var sets = api.queryWordSets()
        var rows = logic.onTitle(api.results, function (n) { return api.relevanceMulti(n, sets) })
        rows = logic.applyFilters(rows, { hideCam: true, free: -1 })
        return logic.sortRows(rows, "recommended", null, api.bestResultIndex())
    }
    function episode(s, e) {
        return logic.episodeReleases(logic.seasonIndex(api.results, s), e, { pref: "1080p", myLang: true })
    }
    function list(s, e) { return JSON.stringify(s > 0 ? episode(s, e) : film()) }
}
)";

static void pump(int ms)
{
    QElapsedTimer t;
    t.start();
    while (t.elapsed() < ms) QCoreApplication::processEvents(QEventLoop::AllEvents, 10);
}

int main(int argc, char **argv)
{
    if (argc < 3) return 2;
    qputenv("QT_QPA_PLATFORM", "offscreen");
    QStandardPaths::setTestModeEnabled(true);
    QCoreApplication::setOrganizationName(QStringLiteral("BATorrentDubBench"));
    QCoreApplication::setApplicationName(QStringLiteral("BATorrentDubBench"));
    QApplication app(argc, argv);
    // The saved replies are the only answers: a proxy that hangs up at once keeps
    // the app's own requests off the internet, without the wait a closed port costs.
    QTcpServer closed;
    closed.listen(QHostAddress::LocalHost);
    QObject::connect(&closed, &QTcpServer::newConnection, &closed, [&closed] {
        while (QTcpSocket *c = closed.nextPendingConnection()) { c->abort(); c->deleteLater(); }
    });
    QNetworkProxy::setApplicationProxy(QNetworkProxy(QNetworkProxy::HttpProxy, QStringLiteral("127.0.0.1"), closed.serverPort()));
    ContentLanguage::set(Translator::Portuguese);

    QFile in(QString::fromLocal8Bit(argv[1]));
    if (!in.open(QIODevice::ReadOnly)) return 2;
    const QJsonObject root = QJsonDocument::fromJson(in.readAll()).object();
    const QJsonArray titles = root.value(QStringLiteral("titles")).toArray();
    const QJsonArray replies = root.value(QStringLiteral("replies")).toArray();

    QHash<QString, SearchProvider> providers;
    for (const auto &d : AddonCatalog::defaultProviders()) {
        SearchProvider p;
        p.id = d.id; p.name = d.name; p.arrayPath = d.arr; p.namePath = d.nm;
        p.hashPath = d.hash; p.sizePath = d.sz; p.seedersPath = d.seed; p.leechersPath = d.leech;
        providers.insert(p.id, p);
    }

    auto &mgr = AddonManager::instance();
    QJsonArray out;
    for (int t = 0; t < titles.size(); ++t) {
        const QJsonObject w = titles.at(t).toObject();
        const auto str = [&w](const char *k) { return w.value(QLatin1String(k)).toString(); };
        const int season = w.value(QStringLiteral("season")).toInt();
        const int episode = w.value(QStringLiteral("episode")).toInt();
        const int tmdb = w.value(QStringLiteral("tmdbId")).toInt();

        QmlSearchBridge bridge(nullptr);
        DiscoveryService disco;
        bridge.setDiscovery(&disco);
        bridge.openTitle({ { "title", str("title") }, { "originalTitle", str("originalTitle") },
                           { "type", str("type") }, { "year", str("year") }, { "tmdbId", tmdb } });
        emit disco.workDetailsReady(tmdb, { { "imdbId", str("imdbId") },
                                            { "originalTitle", str("originalTitle") },
                                            { "englishTitle", str("englishTitle") },
                                            { "originalLanguage", str("originalLanguage") } });
        if (season > 0) {
            bridge.fetchEpisodeStreams(season, episode);
            pump(500);   // IMDb's episode list fails without the internet: the page's numbers stand
        }

        for (const auto &v : replies) {
            const QJsonObject r = v.toObject();
            if (r.value(QStringLiteral("title")).toInt() != t || r.value(QStringLiteral("status")).toInt() != 200) continue;
            const QByteArray body = r.value(QStringLiteral("body")).toString().toUtf8();
            const QString source = r.value(QStringLiteral("source")).toString();
            if (r.value(QStringLiteral("kind")).toString() == QLatin1String("addon"))
                emit mgr.streamsFor(r.value(QStringLiteral("id")).toString(), AddonParse::parseStreamResults(body, source));
            else if (providers.contains(source))
                emit mgr.torrentSearchResults(AddonParse::parseProviderResponse(providers.value(source), body));
        }

        QQmlEngine engine;
        engine.rootContext()->setContextProperty(QStringLiteral("api"), &bridge);
        QQmlComponent page(&engine);
        page.setData(kPage, QUrl::fromLocalFile(QStringLiteral(BAT_QML_VIEWS "/DubBench.qml")));
        QScopedPointer<QObject> o(page.create());
        if (!o) { fputs(qPrintable(page.errorString()), stderr); return 1; }
        QVariant json;
        QMetaObject::invokeMethod(o.data(), "list", Q_RETURN_ARG(QVariant, json),
                                  Q_ARG(QVariant, season), Q_ARG(QVariant, episode));
        out.append(QJsonObject{ { QStringLiteral("all"), bridge.results().size() },
                                { QStringLiteral("best"), bridge.bestResultIndex() },
                                { QStringLiteral("rows"), QJsonDocument::fromJson(json.toString().toUtf8()).array() } });
        o.reset();
    }
    QFile f(QString::fromLocal8Bit(argv[2]));
    if (!f.open(QIODevice::WriteOnly)) return 1;
    f.write(QJsonDocument(out).toJson(QJsonDocument::Compact));
    return 0;
}
