// SPDX-License-Identifier: MIT
// Copyright (c) 2024-2026 Mateus Cruz
// See LICENSE file for details

#include "app/appservices.h"

#include "app/gamecatalogseed.h"
#include "app/mediarefresh.h"
#include "app/vpnwiring.h"
#include "bridges/qmlposterbridge.h"
#include "bridges/qmllibrarymodel.h"
#include "services/discovery/addonmanager.h"
#include "services/discovery/discoveryservice.h"
#include "services/downloads/httpdownloadmanager.h"
#include "services/downloads/httpmergeengine.h"
#include "services/integrations/debridmanager.h"
#include "services/integrations/notifier.h"
#include "services/integrations/rssmanager.h"
#include "services/metadata/metadataresolver.h"
#include "services/platform/translator.h"

#include <memory>
#include "services/platform/utils.h"
#include "services/security/blocklistupdater.h"
#include "services/security/mediaguard.h"
#include "services/vpn/vpnmanager.h"
#include "services/vpn/wgtunnelfactory.h"
#include "ipc/ipcengine.h"
#include "torrent/sessionmanager.h"
#include "webui/streamserver.h"

#include <QApplication>
#include <QCoreApplication>
#include <QDesktopServices>
#include <QFileInfo>
#include <QSettings>

AppServices AppServices::create(QApplication &app)
{
    AppServices svc;

    {
        const bool wantIpc = QSettings().value(QStringLiteral("engineMode")).toString()
                             == QLatin1String("ipc");
        if (wantIpc) {
            svc.ipcEngine = new IpcEngine(QCoreApplication::applicationFilePath(), &app);
            if (!svc.ipcEngine->start()) {
                qWarning() << "[engine] IPC engine failed to start — falling back to in-process";
                svc.ipcEngine->deleteLater();
                svc.ipcEngine = nullptr;
            } else {
                qInfo() << "[engine] running split (engine in child process)";
            }
        }
        if (!svc.ipcEngine) svc.localSession = new SessionManager(&app);
    }
    IEngine *baseEng = svc.localSession ? static_cast<IEngine *>(svc.localSession)
                                        : static_cast<IEngine *>(svc.ipcEngine);

    svc.httpDownloads = new HttpDownloadManager(&app);
    svc.eng = new HttpMergeEngine(baseEng, svc.httpDownloads, &app);

    svc.vpnManager = new VpnManager(makeWgTunnel(&app), &app);
    VpnWiring::wire(&app, svc.vpnManager, svc.eng);

    svc.resolver = new MetadataResolver(&app);
    svc.posterModel = new QmlPosterModel(svc.eng, svc.resolver, &app);
    svc.themeBridge = new QmlThemeBridge(&app);
    svc.sessionBridge = new QmlSessionBridge(svc.eng, svc.resolver, &app);
    svc.sessionBridge->setHttpDownloads(svc.httpDownloads);
    svc.httpDownloads->setDefaultDir(svc.sessionBridge->defaultSavePath());

    auto *mediaGuard = new MediaGuard(svc.eng, &app);
    svc.sessionBridge->setMediaGuard(mediaGuard);
    auto *streamServer = new StreamServer(svc.eng, mediaGuard, &app);
    if (streamServer->start()) {
        svc.sessionBridge->setStreamPort(streamServer->port());
        svc.sessionBridge->setStreamReading([streamServer](const QString &hash) { return streamServer->isReading(hash); });
        qInfo() << "[stream] listening on 127.0.0.1:" << streamServer->port();
    } else {
        qWarning() << "[stream] failed to start local stream server";
    }

    RssManager::instance().setSession(svc.eng, svc.sessionBridge->defaultSavePath());
    svc.rssBridge = new QmlRssBridge(&app);
    svc.settingsBridge = new QmlSettingsBridge(svc.localSession, svc.eng, &app);

    auto *blocklist = new BlocklistUpdater(&app);
    QObject::connect(blocklist, &BlocklistUpdater::ready, &app,
                     [eng = svc.eng](const QString &path, int) { eng->applySetting("autoBlocklistFile", path); });
    QObject::connect(svc.settingsBridge, &QmlSettingsBridge::blockBadPeersToggled, &app,
                     [eng = svc.eng, blocklist](bool on) {
        if (on) blocklist->update();
        else    eng->applySetting("autoBlocklistFile", QString());
    });
    if (QSettings().value("blockBadPeers", false).toBool()) {
        if (QFileInfo::exists(BlocklistUpdater::cachePath()))
            svc.eng->applySetting("autoBlocklistFile", BlocklistUpdater::cachePath());
        if (BlocklistUpdater::cacheStale())
            blocklist->update();
    }

    svc.addonBridge = new QmlAddonBridge(&app);
    QObject::connect(svc.addonBridge, &QmlAddonBridge::openPage, &app, [](const QUrl &page) { QDesktopServices::openUrl(page); });
    svc.searchBridge = new QmlSearchBridge(svc.eng, &app);
    svc.searchBridge->setResolver(svc.resolver);
    svc.searchBridge->setHttpDownloads(svc.httpDownloads);
    svc.discoveryService = new DiscoveryService(&app);
    svc.searchBridge->setDiscovery(svc.discoveryService);

#ifndef BAT_STORE_BUILD
    GameCatalogSeed::apply();
#endif

    svc.logBridge = new QmlLogBridge(&app);
    svc.subtitleBridge = new QmlSubtitleBridge(svc.eng, &app);
    svc.subtitleBridge->setResolver(svc.resolver);
    svc.pairingBridge = new QmlPairingBridge(&app);
    svc.debrid = new DebridManager(&app);
    svc.notificationBridge = new QmlNotificationBridge(&app);
    svc.notificationBridge->setSession(svc.eng);

    QObject::connect(svc.eng, &IEngine::torrentFinished,
                     svc.notificationBridge, &QmlNotificationBridge::onTorrentFinished);
    auto *telegram = new TelegramNotifier(&app);
    QObject::connect(svc.eng, &IEngine::torrentFinished,
                     telegram, &TelegramNotifier::onTorrentFinished);
    QObject::connect(svc.eng, &IEngine::torrentError,
                     svc.notificationBridge, &QmlNotificationBridge::onTorrentError);
    QObject::connect(svc.eng, &IEngine::killSwitchTriggered,
                     svc.notificationBridge, &QmlNotificationBridge::onKillSwitchTriggered);
    QObject::connect(svc.eng, &IEngine::suspiciousFilesDetected,
                     svc.notificationBridge, &QmlNotificationBridge::onSuspiciousFilesDetected);
    QObject::connect(svc.eng, &IEngine::killSwitchTriggered,
                     telegram, &TelegramNotifier::onKillSwitchTriggered);
    QObject::connect(svc.eng, &IEngine::torrentError,
                     telegram, &TelegramNotifier::onTorrentError);

    if (svc.ipcEngine) {
        // Said once per change: the engine reports "up" both when the app
        // reaches it and when it says hello, so a restart read as two notices,
        // and as errors, in English.
        auto engineUp = std::make_shared<bool>(true);
        QObject::connect(svc.ipcEngine, &IpcEngine::engineStatusChanged, svc.notificationBridge,
                         [nb = svc.notificationBridge, engineUp](bool up) {
            if (up == *engineUp) return;
            *engineUp = up;
            emit nb->notify(up ? tr_("engine_back") : tr_("engine_restarting"), QString(), up ? 3 : 1);
        });
        // a respawned engine knows only the saved settings: hand it the VPN's state
        QObject::connect(svc.ipcEngine, &IpcEngine::engineStatusChanged, &app,
                         [vpn = svc.vpnManager, eng = svc.eng](bool up) {
            if (up) VpnWiring::resync(vpn, eng);
        });
    }
    QObject::connect(&RssManager::instance(), &RssManager::itemAutoDownloaded,
                     telegram, &TelegramNotifier::onRssAutoDownloaded);
    svc.settingsBridge->setTelegramNotifier(telegram);

    MediaRefresh::install(&app, svc.eng);

    svc.discordBridge = new DiscordRpcBridge(svc.eng, &app);
    QObject::connect(svc.eng, &IEngine::torrentsUpdated,
                     svc.discordBridge, &DiscordRpcBridge::refresh);
#ifndef BAT_STORE_BUILD
    svc.updaterBridge = new QmlUpdaterBridge(&app);
#endif
    // Cached art outlives the torrents by default: 123 posters for 17 items on
    // one machine. Swept once per start rather than on removal, because the
    // removed history can be restored and would come back without its cover.
    if (svc.resolver && svc.eng) {
        QSet<QString> keep;
        for (int i = 0, n = svc.eng->torrentCount(); i < n; ++i)
            keep.insert(svc.eng->torrentHashAt(i));
        for (const RemovedEntry &e : svc.eng->recentlyRemoved())
            keep.insert(e.hash);
        // A game kept in the HUB after its torrent went keeps its cover.
        QSettings kept;
        kept.beginGroup(QStringLiteral("keptGames"));
        for (const QString &hash : kept.childGroups())
            keep.insert(hash);
        svc.resolver->pruneOrphans(keep);
    }

    QObject::connect(svc.eng, &IEngine::torrentsUpdated,
                     svc.sessionBridge, &QmlSessionBridge::emitStats);
    QObject::connect(svc.resolver, &MetadataResolver::metadataReady,
                     svc.sessionBridge, &QmlSessionBridge::emitStats);
    // The counts behind the filter pills move on a removal too: with the last
    // torrent gone no update tick comes, and "All" kept its old count.
    QObject::connect(svc.eng, &IEngine::torrentRemoved, svc.sessionBridge,
                     [b = svc.sessionBridge](int) { QMetaObject::invokeMethod(b, &QmlSessionBridge::emitStats, Qt::QueuedConnection); });
    QObject::connect(svc.eng, &IEngine::torrentsUpdated,
                     svc.posterModel, &QmlPosterModel::refresh);
    QObject::connect(svc.eng, &IEngine::torrentRemoved,
                     svc.posterModel, &QmlPosterModel::removeRow);
    QObject::connect(svc.eng, &IEngine::torrentRemoved,
                     svc.sessionBridge, &QmlSessionBridge::onTorrentRemoved);
    QObject::connect(svc.resolver, &MetadataResolver::metadataReady,
                     svc.posterModel, &QmlPosterModel::posterResolved);
    // Say so when "Fix cover" matches nothing. Otherwise the dialog closes, the
    // tile stays blank, and there is no way to tell a miss from a bug.
    QObject::connect(svc.resolver, &MetadataResolver::manualResolveFailed,
                     svc.sessionBridge,
                     [bridge = svc.sessionBridge](const QString &, const QString &query) {
        emit bridge->toast(tr_("cover_no_match"), query);
    });
    QObject::connect(svc.sessionBridge, &QmlSessionBridge::queueRefreshNeeded,
                     svc.posterModel, &QmlPosterModel::refreshFull);
    QObject::connect(svc.sessionBridge, &QmlSessionBridge::queueMoved,
                     svc.posterModel, &QmlPosterModel::moveRow);

    // No notice here: what the person just added is already in the activity
    // chip and in Downloads.
    auto handleAdded = [resolver = svc.resolver, eng = svc.eng](
            int index, const QString &hash, const QString &name, qint64 /*totalSize*/,
            const QStringList &fileNames, const QString &hintTitle, int hintType) {
        if (!hash.isEmpty()) {
            if (!hintTitle.isEmpty() && hintType >= 0)
                resolver->resolveManual(hash, hintTitle, static_cast<ContentType>(hintType));
            else
                resolver->resolve(hash, name, fileNames);
        }
        if (AddonManager::instance().autoTrackersEnabled())
            for (const QString &tr : AddonManager::instance().trackerList())
                eng->addTracker(index, tr);
    };
    if (svc.localSession) {
        QObject::connect(svc.localSession, &SessionManager::torrentAdded,
                         &app, [localSession = svc.localSession, handleAdded](int index) {
            const auto info = localSession->torrentAt(index);
            const QString hash = localSession->torrentHashAt(index);
            const auto hint = localSession->takeCoverHint(hash);
            handleAdded(index, hash, info.name, info.totalSize,
                        localSession->torrentFileNames(index), hint.title, hint.type);
        });
    }
    QObject::connect(svc.eng, &IEngine::torrentAddedInfo, &app,
                     [handleAdded](int index, const QString &hash, const QString &name,
                                   qint64 totalSize, const QStringList &fileNames,
                                   const QString &hintTitle, int hintType) {
        handleAdded(index, hash, name, totalSize, fileNames, hintTitle, hintType);
    });
    AddonManager::instance().fetchTrackerList();

    {
        // batchResolve itself skips entries that already have art (or an
        // intentional clearMetadata blank). Pass every hash so title-without-
        // poster (stale AppData path) can refill covers after a migrate.
        QStringList hashes, names;
        for (int i = 0; i < svc.eng->torrentCount(); ++i) {
            QString h = svc.eng->torrentHashAt(i);
            if (h.isEmpty())
                continue;
            hashes << h;
            names << svc.eng->torrentAt(i).name;
        }
        if (!hashes.isEmpty())
            svc.resolver->batchResolve(hashes, names);
    }

    svc.filterProxy = new QmlTorrentFilterProxy(&app);
    svc.filterProxy->setSourceModel(svc.posterModel);
    // Episodes of one series fold into one row here; which groups are open
    // is kept across restarts.
    svc.libraryModel = new QmlLibraryModel(svc.filterProxy, QStringLiteral("library/openGroups"), &app);

    Translator::instance().applySaved();
    svc.i18nBridge = new QmlI18nBridge(&app);
    // the engine words the torrents' states: it changes language with the app
    QObject::connect(svc.i18nBridge, &QmlI18nBridge::languageChanged, &app,
                     [i18n = svc.i18nBridge, eng = svc.eng]() {
        if (eng) eng->applySetting(QStringLiteral("language"), i18n->language());
    });

#ifndef Q_OS_MACOS
    app.setWindowIcon(svc.themeBridge->trayIcon());
#endif
    svc.themeBridge->applySavedAppIcon();

    return svc;
}
