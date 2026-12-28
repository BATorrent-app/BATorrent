// SPDX-License-Identifier: MIT
// Copyright (c) 2024-2026 Mateus Cruz
// See LICENSE file for details

// BATorrentPlayer.exe: the decoder under a name of its own, so Task Manager
// says how much of BATorrent's memory is the video playing.

#include "app/mediaprocess.h"

#include <cstring>

int main(int argc, char *argv[])
{
    if (argc < 3 || std::strcmp(argv[1], "--media") != 0) return 1;   // only the app starts it
    return runMediaProcess(argc, argv, argv[2]);
}
