// SPDX-License-Identifier: MIT
// Copyright (c) 2024-2026 Mateus Cruz
// See LICENSE file for details

import QtQuick
import QtTest
import "qrc:/src/qml/views"

Item {
    id: root
    width: 1000
    height: 1200

    // stands in for VpnManager: a file imports unless "bad" is in its name
    QtObject {
        id: vpn
        property var profiles: []
        property int connState: 0
        property string activeProfileId: ""
        property string lastError: ""
        property string connectedInterface: ""
        property bool tunnelReal: true
        property int forwardedPort: 0
        property int retryIn: 0
        property string why: ""
        function importFromFile(u, n) { why = u.indexOf("bad") >= 0 ? "Check [Interface]." : ""; return why ? "" : "id" }
        function importError() { return why }
        function legacyTunnels() { return [] }
    }
    Component { id: comp; SettingsVpnCard { width: 840 } }

    TestCase {
        name: "SettingsVpnCard"
        when: windowShown

        function test_aFileThatDoesNotImportSaysWhy() {
            var p = createTemporaryObject(comp, root)
            var note = findChild(p, "importError")
            verify(!note.visible)

            // the good one after it must not hide the bad one's reason
            p.importFiles(["file:///C:/My%20VPN/bad%20one.conf", "file:///C:/good.conf"])
            verify(note.visible)
            compare(p.importError, "bad one.conf: Check [Interface].")

            p.importFiles(["file:///C:/good.conf"])
            verify(!note.visible)
        }
    }
}
