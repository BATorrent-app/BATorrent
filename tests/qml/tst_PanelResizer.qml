// SPDX-License-Identifier: MIT
// Qt Quick Test for PanelResizer: the torrent inspector beside the grid had a
// fixed width (HighPriest #42). Its left edge drags it wider or narrower,
// within limits, and the width comes back next time.

import QtQuick
import QtTest
import "qrc:/src/qml/widgets"

Item {
    id: root
    width: 1200
    height: 400

    // stands in for the app's settings
    QtObject {
        id: fakeStore
        property var data: ({})
        function get(k) { return data[k] }
        function set(k, v) { var d = data; d[k] = v; data = d }
    }

    Rectangle {
        id: panel
        anchors.right: parent.right
        height: parent.height
        width: rz.clamp(rz.size)
        PanelResizer { id: rz; store: fakeStore; settingsKey: "inspectorWidth" }
    }

    Component {
        id: fresh
        Item {
            width: 400; height: 400
            property alias rz: r
            PanelResizer { id: r; store: fakeStore; settingsKey: "inspectorWidth" }
        }
    }
    // as in the app: the maximum follows the row, which has no width yet
    // when the saved width is read
    Component {
        id: inRow
        Item {
            id: row
            width: 0; height: 400
            property alias rz: r
            readonly property int shown: r.clamp(r.size)
            PanelResizer {
                id: r; store: fakeStore; settingsKey: "inspectorWidth"
                maximum: Math.max(minimum, Math.min(600, Math.floor(row.width / 2)))
            }
        }
    }

    TestCase {
        name: "PanelResizer"
        when: windowShown

        function init() {
            fakeStore.data = ({})
            rz.size = rz.defaultSize
        }

        // in the window's coordinates: the edge moves with the drag
        function drag(dx) {
            var p = rz.mapToItem(root, 3, panel.height / 2)
            mousePress(root, p.x, p.y)
            for (var i = 1; i <= 5; ++i) mouseMove(root, p.x + dx * i / 5, p.y)
            mouseRelease(root, p.x + dx, p.y)
        }

        function test_draggingTheEdgeLeftWidensThePanel() {
            compare(panel.width, 340)
            drag(-100)
            tryCompare(panel, "width", 440, 1000)
            drag(60)
            tryCompare(panel, "width", 380, 1000)
        }

        function test_staysWithinItsLimits() {
            drag(-700)
            tryCompare(panel, "width", rz.maximum, 1000)
            drag(500)
            tryCompare(panel, "width", rz.minimum, 1000)
        }

        function test_theWidthIsSavedAndComesBack() {
            drag(-80)
            tryCompare(panel, "width", 420, 1000)
            compare(fakeStore.data.inspectorWidth, 420)
            var o = createTemporaryObject(fresh, root)
            compare(o.rz.size, 420)
        }

        function test_aSavedWidthOutOfBoundsIsClamped() {
            fakeStore.set("inspectorWidth", 5000)
            var o = createTemporaryObject(fresh, root)
            compare(o.rz.clamp(o.rz.size), o.rz.maximum)
        }

        function test_aSavedWidthSurvivesTheFirstLayout() {
            fakeStore.set("inspectorWidth", 500)
            var o = createTemporaryObject(inRow, root)
            compare(o.shown, o.rz.minimum)      // no room yet
            o.width = 1600                      // laid out
            compare(o.shown, 500)
        }

        function test_doubleClickGoesBackToTheDefault() {
            drag(-120)
            tryCompare(panel, "width", 460, 1000)
            mouseDoubleClickSequence(rz, 3, panel.height / 2)
            tryCompare(panel, "width", 340, 1000)
            compare(fakeStore.data.inspectorWidth, 340)
        }
    }
}
