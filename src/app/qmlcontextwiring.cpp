// SPDX-License-Identifier: MIT
// Copyright (c) 2024-2026 Mateus Cruz
// See LICENSE file for details

#include "app/qmlcontextwiring.h"

#include "app/alttap.h"
#include "app/tinticon.h"
#include "bridges/isolatedmediaplayer.h"
#include "bridges/qmlposterbridge.h"
#include "bridges/qmllibrarymodel.h"
#include "services/discovery/discoveryservice.h"
#include "services/integrations/debridmanager.h"
#include "services/vpn/vpnmanager.h"

#include <QQmlContext>
#include <QQmlEngine>
#include <cstdlib>

#include "services/platform/autostart.h"
#include <QCoreApplication>

namespace QmlContextWiring {

void registerProperties(QQmlContext *ctx, const QmlContextObjects &o)
{
    qmlRegisterType<IsolatedMediaPlayer>("BATorrent.Media", 1, 0, "IsolatedMediaPlayer");
    qmlRegisterType<AltTap>("BATorrent.Keys", 1, 0, "AltTap");
    qmlRegisterType<TintIcon>("BATorrent.Icons", 1, 0, "TintIcon");
    ctx->setContextProperty("torrentModel", o.torrentFilter);
    ctx->setContextProperty("torrentFilter", o.torrentFilter);
    ctx->setContextProperty("themeBridge", o.themeBridge);
    ctx->setContextProperty("session", o.session);
    ctx->setContextProperty("rss", o.rss);
    ctx->setContextProperty("settings", o.settings);
    ctx->setContextProperty("addons", o.addons);
    ctx->setContextProperty("search", o.search);
    ctx->setContextProperty("discovery", o.discovery);
#ifdef BAT_STORE_BUILD
    ctx->setContextProperty("isStoreBuild", true);
#else
    ctx->setContextProperty("isStoreBuild", false);
#endif
    // Whether the login-item entry started us, so "start minimized to tray"
    // can apply to the system's launch and not to a deliberate one.
    ctx->setContextProperty("launchedBySystem",
                            Autostart::launchedBySystem(QCoreApplication::arguments()));
    ctx->setContextProperty("logs", o.logs);
    ctx->setContextProperty("subsearch", o.subsearch);
    ctx->setContextProperty("pairing", o.pairing);
    ctx->setContextProperty("debrid", o.debrid);
    ctx->setContextProperty("notifications", o.notifications);
    ctx->setContextProperty("i18n", o.i18n);
    ctx->setContextProperty("batSmokeLoaders", qEnvironmentVariableIsSet("BAT_SMOKE_LOADERS"));
    // whether this build sends crash reports at all: Settings offers the switch only then
#ifdef BAT_HAVE_SENTRY
    ctx->setContextProperty("crashReportsBuilt", true);
#else
    ctx->setContextProperty("crashReportsBuilt", false);
#endif
#ifndef BAT_STORE_BUILD
    ctx->setContextProperty("updater", o.updater);
    ctx->setContextProperty("vpn", o.vpn);
#else
    Q_UNUSED(o.updater);
    Q_UNUSED(o.vpn);
    ctx->setContextProperty("updater", nullptr);
#endif
}

} // namespace QmlContextWiring
