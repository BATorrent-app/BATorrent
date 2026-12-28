// SPDX-License-Identifier: MIT
// Copyright (c) 2024-2026 Mateus Cruz
// See LICENSE file for details

#ifndef BATORRENT_MEDIAPROCESS_H
#define BATORRENT_MEDIAPROCESS_H

// The isolated decoder's whole life: connects back to the app at `server` and
// runs until it lets go. BATorrent Player's main on Windows, `--media` elsewhere.
int runMediaProcess(int argc, char *argv[], const char *server);

#endif
