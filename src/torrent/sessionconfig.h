// SPDX-License-Identifier: MIT
// Copyright (c) 2024-2026 Mateus Cruz
// See LICENSE file for details

#pragma once

#include "torrent/types.h"

#include <QString>
#include <QStringList>
#include <QVariant>
#include <QtGlobal>
#include <functional>
#include <string>
#include <vector>
#include <map>

namespace libtorrent { struct settings_pack; }
class QSettings;

// Pure session-config helpers + AdvancedSettings load/apply. SessionManager
// owns the live knobs / lt::session; these keep policy bits testable.
namespace SessionConfig {

QString listenInterfaces(const QString &listenAddr, int port, bool forceIpv4);

// Whether a session can listen on this port, for TCP and for UDP both.
bool portUsable(int port);

// A random high port that `usable` accepts. Windows keeps blocks of a hundred
// ports for Hyper-V, WSL and Docker, and a session told to listen on one of
// them gets no socket at all: it does not even connect out.
int randomListenPort(const std::function<bool(int)> &usable = portUsable);

// Whether the system keeps this port for itself. One that is only busy (the
// app still closing, another client) is not: it comes back.
bool portReserved(int port);

// The port to listen on at start. Drawn the first time, or every time with
// "randomPort", and saved. A saved one the system has reserved since is drawn
// again, unless the user chose it.
int startListenPort(QSettings &s, const std::function<bool(int)> &reserved = portReserved,
                    const std::function<bool(int)> &usable = portUsable);

QString expandOnCompleteCommand(const QString &tmpl,
                                const QString &name,
                                const QString &savePath,
                                const QString &hash,
                                qint64 totalSize);

QStringList parseExtractPasswords(const QString &raw);

qint64 autoCompleteSecondsFromIndex(int index);

int portStatusCode(bool listenOk, bool portmapOk);

std::map<int, std::string> planContentLayout(int mode,
                                             const std::string &torrentName,
                                             const std::vector<std::string> &filePaths);

AdvancedSettings loadAdvanced(const QSettings &s);
// How many peers a second to dial, from how many attempts are still waiting.
// Every attempt takes a slot in the router, and one that nobody answers holds
// it for minutes: a library of old torrents kept hundreds waiting, and no
// program on the computer could open a new connection. Full speed (`ceiling`,
// the user's setting) while peers answer, a trickle once they pile up, and
// back when the pile is gone. `current` is the rate in use now.
int dialRate(int waiting, int current, int ceiling);

void persistAdvanced(QSettings &s, const AdvancedSettings &a);
void fillAdvancedPack(libtorrent::settings_pack &pack, const AdvancedSettings &a);

// Mutates `a` when key is a known adv* setting. Returns false if unknown.
bool patchAdvancedKey(AdvancedSettings &a, const QString &key, const QVariant &v);

// File indexes whose path matches any valid regex in `patterns` (case-insensitive).
// Invalid patterns are skipped. Empty patterns → empty result.
std::vector<int> excludedFileIndexes(const QStringList &patterns,
                                     const QStringList &filePaths);

} // namespace SessionConfig
