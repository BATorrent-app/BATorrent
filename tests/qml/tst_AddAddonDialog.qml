// SPDX-License-Identifier: MIT
// Copyright (c) 2024-2026 Mateus Cruz
// See LICENSE file for details

import QtQuick
import QtTest
import "qrc:/src/qml/dialogs"

Item {
    id: root
    width: 900
    height: 760

    QtObject {
        id: api
        property var calls: []
        property string configuring: ""
        property string configuringName: ""
        property bool configReady: false
        property string configError: ""
        property var installed: [
            { name: "Torrentio", description: "Torrents from many sites", types: "movie, series", enabled: true, url: "t" },
            { name: "Cinemeta", description: "Catalogues", types: "movie, series", enabled: true, url: "c" } ]
        property var suggested: []
        property bool autoTrackers: true
        property int trackerCount: 0
        property bool torrentSearchEnabled: false
        property string torrentSearchUrl: ""
        signal error(string message)
        function configure(u) { calls.push("configure " + u) }
        function setEnabled(i, v) { calls.push("enabled " + i + " " + v) }
        function removeAddon(i) { calls.push("remove " + i) }
        function addAddon(u) { calls.push("add " + u) }
    }
    Component { id: comp; AddAddonDialog { addonsApi: api } }

    TestCase {
        name: "AddAddonDialog"
        when: windowShown

        // Opened from a film to look after what is there: not to paste a link.
        function test_opensOnTheInstalledAddons() {
            var d = createTemporaryObject(comp, root)
            d.open()
            var have = findChild(d, "installed"), link = findChild(d, "fromLink")
            verify(have && link)
            tryVerify(function () { return have.height > 100 })
            compare(have.y, 0)
            verify(link.y >= have.y + have.height)
        }
    }
}
