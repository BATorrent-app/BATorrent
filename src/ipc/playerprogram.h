// SPDX-License-Identifier: MIT
// Copyright (c) 2024-2026 Mateus Cruz
// See LICENSE file for details

#ifndef BATORRENT_PLAYERPROGRAM_H
#define BATORRENT_PLAYERPROGRAM_H

#include <QString>

namespace PlayerProgram {

// The program to start the decoder with: BATorrentPlayer.exe beside `appPath`
// when it is of this same version, or else the app itself. An update that only
// replaces BATorrent.exe leaves an older player there, which may not understand it.
QString path(const QString &appPath, const QString &version);

QString productVersion(const QString &file);   // Windows version info; empty without one

}

#endif
