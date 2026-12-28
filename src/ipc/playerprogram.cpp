// SPDX-License-Identifier: MIT
// Copyright (c) 2024-2026 Mateus Cruz
// See LICENSE file for details

#include "ipc/playerprogram.h"

#include <QDir>
#include <QFileInfo>

#ifdef Q_OS_WIN
#  ifndef NOMINMAX
#    define NOMINMAX
#  endif
#  include <windows.h>
#  include <vector>
#endif

QString PlayerProgram::productVersion(const QString &file)
{
#ifdef Q_OS_WIN
    const std::wstring name = QDir::toNativeSeparators(file).toStdWString();
    const DWORD size = GetFileVersionInfoSizeW(name.c_str(), nullptr);
    if (!size) return {};
    std::vector<char> info(size);
    if (!GetFileVersionInfoW(name.c_str(), 0, size, info.data())) return {};
    struct Lang { WORD language, codepage; } *lang = nullptr;
    UINT length = 0;
    if (!VerQueryValueW(info.data(), L"\\VarFileInfo\\Translation", reinterpret_cast<void **>(&lang), &length)
        || length < sizeof(Lang))
        return {};
    const QString key = QStringLiteral("\\StringFileInfo\\%1%2\\ProductVersion")
                            .arg(lang->language, 4, 16, QLatin1Char('0')).arg(lang->codepage, 4, 16, QLatin1Char('0'));
    wchar_t *value = nullptr;
    if (!VerQueryValueW(info.data(), key.toStdWString().c_str(), reinterpret_cast<void **>(&value), &length) || !length)
        return {};
    return QString::fromWCharArray(value).trimmed();
#else
    Q_UNUSED(file);
    return {};
#endif
}

QString PlayerProgram::path(const QString &appPath, const QString &version)
{
#ifdef Q_OS_WIN
    const QString player = QFileInfo(appPath).dir().filePath(QStringLiteral("BATorrentPlayer.exe"));
    if (!version.isEmpty() && productVersion(player) == version) return player;
#else
    Q_UNUSED(version);
#endif
    return appPath;
}
