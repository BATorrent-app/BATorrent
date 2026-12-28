// SPDX-License-Identifier: MIT
// Copyright (c) 2024-2026 Mateus Cruz
// See LICENSE file for details

#ifndef BATORRENT_CRASHREPORTS_H
#define BATORRENT_CRASHREPORTS_H

#include <QString>

namespace AppRuntime {

// Settings › Security › Send crash reports (on unless turned off).
bool crashReportsWanted();
#ifdef BAT_HAVE_SENTRY
void initSentry(const QString &role);
#endif

} // namespace AppRuntime

#endif
