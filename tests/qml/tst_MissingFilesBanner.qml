// SPDX-License-Identifier: MIT
// The "files missing" box in the inspector beside the grid had its text and
// both buttons on one line, and the second ran past the panel ("Forçar v…").

import QtQuick
import QtTest
import "qrc:/src/qml/widgets"

Item {
    id: root
    width: 900
    height: 400

    MissingFilesBanner { id: narrow; width: 300; stacked: true }
    MissingFilesBanner { id: wide; y: 200; width: 800; stacked: false }

    TestCase {
        name: "MissingFilesBanner"
        when: windowShown

        function inside(banner, name) {
            var b = findChild(banner, name)
            verify(b !== null, name)
            var p = b.mapToItem(banner, 0, 0)
            verify(p.x >= 0, name + " starts inside")
            verify(p.x + b.width <= banner.width, name + " ends inside: " + (p.x + b.width) + " > " + banner.width)
            verify(p.y + b.height <= banner.height, name + " fits in height")
        }

        function test_theInspectorKeepsBothButtonsInside() {
            waitForRendering(narrow)
            inside(narrow, "missingMove")
            inside(narrow, "missingRecheck")
        }

        function test_theBottomPanelKeepsThemBesideTheText() {
            waitForRendering(wide)
            inside(wide, "missingMove")
            inside(wide, "missingRecheck")
            var b = findChild(wide, "missingRecheck")
            verify(b.mapToItem(wide, 0, 0).x > wide.width / 2)
        }

        function test_theButtonsSayWhatTheyDo() {
            var moved = 0, checked = 0
            narrow.moveRequested.connect(function () { moved++ })
            narrow.recheckRequested.connect(function () { checked++ })
            mouseClick(findChild(narrow, "missingMove"))
            mouseClick(findChild(narrow, "missingRecheck"))
            compare(moved, 1)
            compare(checked, 1)
        }
    }
}
