// SPDX-License-Identifier: MIT
// Copyright (c) 2024-2026 Mateus Cruz
// See LICENSE file for details

#include "app/crashreports.h"

#include <QCoreApplication>
#include <QDebug>
#include <QFileInfo>
#include <QSettings>
#include <QStandardPaths>

#ifdef BAT_HAVE_SENTRY
#include <sentry.h>
#endif

namespace AppRuntime {

bool crashReportsWanted()
{
    return QSettings().value(QStringLiteral("sendCrashReports"), true).toBool();
}

#ifdef BAT_HAVE_SENTRY
void initSentry(const QString &role)
{
    // Settings › Security › Send crash reports. Read at start by each process
    // (the UI, the engine, the player), so a change counts from the next start.
    if (!crashReportsWanted()) {
        qInfo().noquote() << "[sentry] off: the user turned crash reports off (" + role + ")";
        return;
    }
    sentry_options_t *o = sentry_options_new();
#ifdef BAT_SENTRY_DSN
    sentry_options_set_dsn(o, BAT_SENTRY_DSN);
#endif
    {
        QString handler = QCoreApplication::applicationDirPath()
                          + QStringLiteral("/crashpad_handler");
#ifdef Q_OS_WIN
        handler += QStringLiteral(".exe");
#endif
#ifdef BAT_SENTRY_HANDLER
        if (!QFileInfo::exists(handler)) handler = QStringLiteral(BAT_SENTRY_HANDLER);
#endif
        if (QFileInfo::exists(handler))
            sentry_options_set_handler_path(o, handler.toUtf8().constData());
    }
    const QString db = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation)
                       + QStringLiteral("/sentry-") + role;
    sentry_options_set_database_path(o, db.toUtf8().constData());
    sentry_options_set_release(o, "batorrent@" APP_VERSION);
#ifdef QT_DEBUG
    sentry_options_set_environment(o, "development");
#else
    sentry_options_set_environment(o, "production");
#endif
    if (qEnvironmentVariableIsSet("BAT_SENTRY_TEST"))
        sentry_options_set_debug(o, 1);
    sentry_init(o);
    qAddPostRoutine([]{ sentry_close(); });
}
#endif

} // namespace AppRuntime
