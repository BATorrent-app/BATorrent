// SPDX-License-Identifier: MIT
// Copyright (c) 2024-2026 Mateus Cruz
// See LICENSE file for details

#include <catch2/catch_test_macros.hpp>

#include "ipc/playerprogram.h"

#include <QDir>
#include <QFile>
#include <QTemporaryDir>

#ifdef Q_OS_WIN
#include <windows.h>
#endif

// BATorrent Player is started only when it is of the app's own version: an
// update can replace one of the two and leave the other behind.
TEST_CASE("The player beside the app is used only when it matches", "[playerprogram]")
{
    QTemporaryDir dir;
    const QString app = dir.filePath("BATorrent.exe"), player = dir.filePath("BATorrentPlayer.exe");
    CHECK(PlayerProgram::path(app, "5.0.0") == app);          // none there
#ifdef Q_OS_WIN
    { QFile f(player); REQUIRE(f.open(QIODevice::WriteOnly)); f.write("not a program"); }
    CHECK(PlayerProgram::path(app, "5.0.0") == app);
    REQUIRE(QFile::remove(player));

    wchar_t qt[MAX_PATH] = {};                                // any file with a version of its own
    REQUIRE(GetModuleFileNameW(GetModuleHandleW(L"Qt6Core.dll"), qt, MAX_PATH) > 0);
    const QString version = PlayerProgram::productVersion(QString::fromWCharArray(qt));
    REQUIRE(version.startsWith(QLatin1String("6.")));
    REQUIRE(QFile::copy(QString::fromWCharArray(qt), player));
    CHECK(PlayerProgram::path(app, version) == player);
    CHECK(PlayerProgram::path(app, "5.0.1") == app);
    CHECK(PlayerProgram::path(app, "") == app);
#endif
}
