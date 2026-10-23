// SPDX-License-Identifier: MIT
// A submenu can leave the menu like an item can: the Advanced submenu of a
// direct download held only torrent actions, and showed them all.

import QtQuick
import QtTest
import "qrc:/src/qml/widgets"

Item {
    id: root
    width: 800
    height: 600

    property bool torrentOnly: false

    DMenu {
        id: menu
        DMenuItem { text: "Open folder" }
        DMenu {
            sub: true
            title: "Advanced"
            hideWhenDisabled: true
            enabled: !root.torrentOnly
            DMenuItem { text: "Force re-check" }
        }
    }

    TestCase {
        name: "DMenu"
        when: windowShown

        function test_aDisabledSubmenuCanLeaveTheMenu() {
            menu.popup(root, 10, 10)
            tryVerify(function() { return menu.opened })
            var row = menu.itemAt(1)
            verify(!!row)
            verify(row.visible)
            root.torrentOnly = true
            tryCompare(row, "visible", false)
            compare(row.implicitHeight, 0)
            root.torrentOnly = false
            tryCompare(row, "visible", true)
            menu.close()
        }
    }
}
