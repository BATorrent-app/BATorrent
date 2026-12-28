// SPDX-License-Identifier: MIT
// Copyright (c) 2024-2026 Mateus Cruz
// See LICENSE file for details

#include <QApplication>
#include <QIcon>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QQuickStyle>
#include <QQuickWindow>
#include <QSplashScreen>
#include <QPixmap>
#include <QStandardPaths>
#include <cstdlib>

#ifdef BAT_HAVE_SENTRY
#include <sentry.h>
#endif
#ifdef BAT_FRAMELESS
#include <QWKQuick/qwkquickglobal.h>
#endif

#include "app/appruntime.h"
#include "app/appservices.h"
#include "app/boothealth.h"
#include "app/enginechild.h"
#include "app/hiddengraphics.h"
#include "app/mediachild.h"
#include "app/qmlboot.h"
#include "app/qmlcontextwiring.h"
#include "app/singleinstance.h"
#include "app/steamartprovider.h"
#include "app/waitingfetch.h"
#include "app/macfileopen.h"
#include "bridges/session/qmlsessionbridge.h"
#include "bridges/qmlupdaterbridge.h"
#include "services/platform/logger.h"
#include "services/security/crashhandler.h"

int main(int argc, char *argv[])
{
    int childExit = 0;
    if (EngineChild::tryRun(argc, argv, &childExit))
        return childExit;
    if (MediaChild::tryRun(argc, argv, &childExit))
        return childExit;

    AppRuntime::applyGraphicsApiPreference();
#ifdef Q_OS_WIN
    // FreeType: grey anti-aliasing with the glyphs still fitted to the pixel
    // grid, the closest match to Chrome, where the design files were made.
    // GDI (Qt 6.7's default) drew IBM Plex light and grey, DirectWrite added
    // ClearType colour fringes that look jagged on the dark surfaces. A
    // QT_QPA_PLATFORM set by the user still wins.
    if (!qEnvironmentVariableIsSet("QT_QPA_PLATFORM"))
        qputenv("QT_QPA_PLATFORM", "windows:fontengine=freetype");
#endif

    QApplication app(argc, argv);
    app.setOrganizationName("BATorrent");
    app.setApplicationName("BATorrent");
    app.setApplicationVersion(APP_VERSION);
#ifndef Q_OS_MACOS
    app.setWindowIcon(QIcon(":/images/logo1.png"));
#endif
    app.setQuitOnLastWindowClosed(false);

    // `--quit` asks a running instance to quit the way the tray's Quit does
    // (session saved, no "ended abnormally" next start). The installer and dev
    // rebuilds need the exe closed; force-killing it is what this replaces.
    // Checked before the log opens and the session sentinels are touched: this
    // process only passes a message on, and must leave no trace of a session.
    if (app.arguments().contains(QStringLiteral("--quit"))) {
        SingleInstance::forwardToRunning(SingleInstance::quitMessage());
        return 0;
    }
    // The same goes for a second launch: with the log open first, it found the
    // running app's session unclosed and wrote it down as a crash (#39).
    if (SingleInstance::forwardToRunning(SingleInstance::collectTorrentArgs(app.arguments())))
        return 0;

    const bool debugFlag = app.arguments().contains("--debug")
                        || app.arguments().contains("-d");
    Logger::instance().init();
    CrashHandler::install(
        QStandardPaths::writableLocation(QStandardPaths::AppDataLocation) + "/crashes",
        APP_VERSION);
#ifdef BAT_HAVE_SENTRY
    AppRuntime::initSentry(QStringLiteral("ui"));
    if (qEnvironmentVariableIsSet("BAT_SENTRY_TEST"))
        sentry_capture_event(sentry_value_new_message_event(
            SENTRY_LEVEL_INFO, "custom", "BATorrent sentry test event"));
#endif
    if (debugFlag) {
        Logger::instance().setLevel(Logger::Trace);
        qputenv("QSG_INFO", "1");
    }
    AppRuntime::installQtMessageHandler();
    AppRuntime::runStartupMigrations();

    SingleInstance instance;
    instance.claim(&app);
    // Before anything slow: macOS posts the open-file event early, and the
    // filter has to be up to catch it.
    MacFileOpen::install(&app, &instance);

    QSplashScreen splash(QPixmap(QStringLiteral(":/images/logo1.png"))
                             .scaled(160, 160, Qt::KeepAspectRatio, Qt::SmoothTransformation));
    splash.show();
    app.processEvents();

    bool safeMode = false;
    switch (BootHealth::checkCrashSentinel(&splash)) {
    case BootHealth::CheckResult::ExitZero: return 0;
    case BootHealth::CheckResult::ExitOne:  return 1;
    case BootHealth::CheckResult::ContinueSafeMode: safeMode = true; break;
    case BootHealth::CheckResult::Continue: break;
    }
    switch (BootHealth::checkLibtorrentAbi()) {
    case BootHealth::CheckResult::ExitZero: return 0;
    case BootHealth::CheckResult::ExitOne:  return 1;
    default: break;
    }

    AppRuntime::loadFonts(app);
    AppRuntime::logDependencyVersions();
    QQuickStyle::setStyle("Basic");
    // The platform's own text rasteriser (FreeType on Windows, see above; Core
    // Text on macOS). Qt's default distance fields drew every weight thinner
    // and greyer than the design files. BAT_TEXT_RENDER=curve|qt brings the
    // others back for comparison.
    {
        const QByteArray mode = qgetenv("BAT_TEXT_RENDER");
        QQuickWindow::setTextRenderType(mode == "curve" ? QQuickWindow::CurveTextRendering
                                        : mode == "qt" ? QQuickWindow::QtTextRendering
                                        : QQuickWindow::NativeTextRendering);
    }

    AppServices svc = AppServices::create(app);

    QQmlApplicationEngine engine;
#ifdef BAT_FRAMELESS
    QWK::registerTypes(&engine);
    // Main.qml loads AppFramelessAgent (which imports QWindowKit) only when set
    engine.rootContext()->setContextProperty(QStringLiteral("framelessWindow"), true);
#endif
    engine.addImageProvider(QStringLiteral("applogo"), AppRuntime::createAppLogoProvider());
    engine.addImageProvider(QStringLiteral("steamart"), new SteamArtProvider);

    QmlContextObjects ctx;
    ctx.torrentFilter = svc.libraryModel;
    ctx.themeBridge = svc.themeBridge;
    ctx.session = svc.sessionBridge;
    ctx.rss = svc.rssBridge;
    ctx.settings = svc.settingsBridge;
    ctx.addons = svc.addonBridge;
    ctx.search = svc.searchBridge;
    ctx.discovery = svc.discoveryService;
    ctx.logs = svc.logBridge;
    ctx.subsearch = svc.subtitleBridge;
    ctx.pairing = svc.pairingBridge;
    ctx.debrid = svc.debrid;
    ctx.notifications = svc.notificationBridge;
    ctx.i18n = svc.i18nBridge;
#ifndef BAT_STORE_BUILD
    ctx.updater = svc.updaterBridge;
    ctx.vpn = svc.vpnManager;
#endif
    QmlContextWiring::registerProperties(engine.rootContext(), ctx);

    app.installEventFilter(new HiddenGraphics(&app));   // before the first window
    const auto loaded = QmlBoot::loadMain(&engine, &app, &splash);
    if (!loaded.ok)
        return 1;

    instance.setSessionBridge(svc.sessionBridge);
    instance.setRootWindow(engine.rootObjects().first());
    instance.flushPending();

    QmlBoot::startHotReloadIfDev(&engine, QmlBoot::rootUrl(), &app);

    if (loaded.window) {
        splash.finish(nullptr);
        QmlBoot::attachFirstFrameHealth(loaded.window, svc.themeBridge, &app);
    } else {
        splash.finish(nullptr);
    }

#ifndef BAT_STORE_BUILD
    if (!safeMode && QSettings().value(QStringLiteral("autoCheckUpdates"), true).toBool())
        svc.updaterBridge->check(true);
#endif

    QmlBoot::armMacDockReopen(engine.rootObjects().first(), &app);

    // One copy, bound to a named list: arguments() returns by value, so
    // at(i) on the temporary hands back a reference that dangles the moment
    // the expression ends.
    const QStringList launchArgs = app.arguments();
    for (int i = 1; i < launchArgs.size(); ++i) {
        svc.sessionBridge->addAnything(launchArgs.at(i));
    }

    const int rc = app.exec();
    WaitingFetch::stopAll();   // ~QApplication waits for the thread pool
    // The event loop ended because the app quit, not because it died. With the
    // engine in a child process this is the only place that sees that.
    Logger::instance().close();
    qInstallMessageHandler(nullptr);
    return rc;
}
