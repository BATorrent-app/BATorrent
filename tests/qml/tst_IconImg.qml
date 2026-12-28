// SPDX-License-Identifier: MIT
// An icon is one plain image in its tint: no layer and no effect behind it.
// The interface has hundreds, and each of those held about 270 KB.

import QtQuick
import QtTest
import "qrc:/src/qml/widgets"

Item {
    id: root
    width: 100
    height: 60
    Rectangle { anchors.fill: parent; color: "#101010" }
    Component { id: comp; IconImg { src: "qrc:/icons/play.svg"; s: 40; tint: "#ffffff" } }

    TestCase {
        name: "IconImg"
        when: windowShown

        function count(o) {
            var n = 1
            for (var i = 0; i < o.children.length; i++) n += count(o.children[i])
            return n
        }
        function test_oneItemAndNoEffects() {
            var i = createTemporaryObject(comp, root)
            compare(count(i), 2)
        }
        // the light of the file's grey, in the tint
        function test_takesItsTint() {
            var i = createTemporaryObject(comp, root)
            waitForRendering(i)
            var p = grabImage(root)
            verify(Math.abs(p.red(20, 20) - 162) <= 2, p.red(20, 20))
            i.tint = "#ff8800"
            waitForRendering(i)
            p = grabImage(root)
            verify(Math.abs(p.red(20, 20) - 162) <= 2 && Math.abs(p.green(20, 20) - 87) <= 2 && p.blue(20, 20) <= 2)
            i.src = ""
            waitForRendering(i)
            compare(grabImage(root).red(20, 20), 0x10)
        }
    }
}
