// SPDX-License-Identifier: MIT
// Copyright (c) 2024-2026 Mateus Cruz
// See LICENSE file for details

// Selects a torrent that was just added, once the list has it. The engine
// runs in another process, so a new torrent shows up close to a second
// later; one try at 400 ms found nothing and "Add & choose files" landed on
// no torrent at all. It keeps trying for a few seconds.
import QtQuick

Timer {
    id: t
    property string hash: ""
    property int tries: 0
    property int maxTries: 25
    // function(hash) -> true once it is selected
    property var trySelect: null
    signal selected(string hash)

    function begin(h) {
        hash = h
        tries = 0
        restart()
    }

    interval: 200
    repeat: true
    onTriggered: {
        tries++
        if (hash !== "" && trySelect && trySelect(hash)) {
            stop()
            selected(hash)
            return
        }
        if (tries >= maxTries) stop()
    }
}
