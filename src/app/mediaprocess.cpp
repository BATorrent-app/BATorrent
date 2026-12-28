// SPDX-License-Identifier: MIT
// Copyright (c) 2024-2026 Mateus Cruz
// See LICENSE file for details

#include "app/mediaprocess.h"

#include "app/crashreports.h"
#include "ipc/mediahost.h"
#include "services/platform/logger.h"

#include <QCoreApplication>

int runMediaProcess(int argc, char *argv[], const char *server)
{
    QCoreApplication mapp(argc, argv);
    mapp.setOrganizationName("BATorrent");
    mapp.setApplicationName("BATorrent");
    mapp.setApplicationVersion(APP_VERSION);
    Logger::instance().init(false);   // the app's process owns the session markers
#ifdef BAT_HAVE_SENTRY
    AppRuntime::initSentry(QStringLiteral("media"));
#endif
    MediaHost host(QString::fromLocal8Bit(server), !qEnvironmentVariableIsSet("BAT_MEDIA_NO_SANDBOX"));
    return host.start() ? mapp.exec() : 1;
}
