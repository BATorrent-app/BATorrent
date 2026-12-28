// SPDX-License-Identifier: MIT
// Qt keeps a picture's decoded pixels in memory, and the app reached 1 GB with
// covers kept at twice the size they are drawn, some at the file's own.

import QtQuick
import QtTest
import "qrc:/src/qml/theme"
import "qrc:/src/qml/views"
import "qrc:/src/qml/widgets"

Item {
    id: root
    width: 1300
    height: 700
    readonly property string pic: "qrc:/images/themes/midnight-rhone.jpg"

    Image { id: whole; source: root.pic; visible: false }
    Component { id: title; TitleTile { width: 252; item: ({ title: "A", type: "movie", backdrop: root.pic }) } }
    Component { id: card; PosterCard { posterW: 150; poster: root.pic } }
    Component { id: resume; HubContinueCard { width: 600; artSources: [root.pic]; title: "A" } }


    TestCase {
        name: "PictureSize"
        when: windowShown

        function pictures(o, out) {
            if (o.paintedWidth !== undefined && o.sourceSize !== undefined && String(o.source) === root.pic) out.push(o)
            for (var i = 0; i < o.children.length; i++) pictures(o.children[i], out)
            return out
        }
        function test_keptAtTheSizeDrawn_data() {
            return [{ tag: "TitleTile", c: title }, { tag: "PosterCard", c: card }, { tag: "HubContinueCard", c: resume }]
        }
        function test_keptAtTheSizeDrawn(d) {
            var o = createTemporaryObject(d.c, root)
            var p = pictures(o, [])
            compare(p.length, 1)
            tryCompare(p[0], "status", Image.Ready)
            // enough to cover it, and no more than a step beyond
            var dpr = p[0].Screen.devicePixelRatio
            var need = Math.max(p[0].width / whole.implicitWidth, p[0].height / whole.implicitHeight) * dpr
            var kept = p[0].implicitWidth / whole.implicitWidth
            verify(need < 0.8, "the test's picture is too small: " + need)
            verify(kept >= need - 0.01, "kept " + kept + " of " + need)
            verify(kept <= need * 1.25, "kept " + kept + " of " + need)
        }
        // a window being resized does not fetch every picture again
        function test_steps() {
            compare(Theme.decodePx(250, 1), Theme.decodePx(256, 1))
            compare(Theme.decodePx(252, 2), 512)
            compare(Theme.decodePx(1310, 1), Theme.decodePx(1590, 1))
            compare(Theme.decodePx(3000, 1, 1280), 1280)
            verify(Theme.decodePx(0, 1) > 0)
        }
    }
}
