// SPDX-License-Identifier: MIT
// Qt Quick Test for WheelScroller: a wheel notch moves the list one step and
// it stops there. It used to start a flick, and a list of releases kept
// gliding long after the wheel stopped.

import QtQuick
import QtTest
import "qrc:/src/qml/widgets"

Item {
    id: root
    width: 300
    height: 300

    Flickable {
        id: flick
        anchors.fill: parent
        contentHeight: 5000
        Rectangle { width: 300; height: 5000; color: "gray" }
        WheelScroller { id: ws; flick: flick }
    }

    TestCase {
        name: "WheelScroller"
        when: windowShown

        function init() {
            flick.cancelFlick()
            flick.topMargin = 0
            flick.bottomMargin = 0
            flick.contentY = 0
        }

        // The library's grid keeps air above its first row as a topMargin; the
        // wheel stopped at 0 and left the covers against the filter bar.
        function test_theEndsIncludeTheMargins() {
            flick.topMargin = 20
            flick.bottomMargin = 30
            flick.contentY = 50
            mouseWheel(flick, 150, 150, 0, 120)
            tryCompare(flick, "contentY", -20, 1000)
            flick.contentY = 4690
            mouseWheel(flick, 150, 150, 0, -120)
            tryCompare(flick, "contentY", 5000 - 300 + 30, 1000)
        }

        function test_aNotchMovesOneStepAndStops() {
            mouseWheel(flick, 150, 150, 0, -120)
            tryCompare(flick, "contentY", ws.step, 1000)
            // no glide: nothing moves once the step is done
            wait(300)
            compare(flick.contentY, ws.step)
            verify(!flick.flicking && !flick.moving)
        }

        function test_notchesAddUpAndStopAtTheEnds() {
            mouseWheel(flick, 150, 150, 0, -120)
            mouseWheel(flick, 150, 150, 0, -120)
            mouseWheel(flick, 150, 150, 0, -120)
            tryCompare(flick, "contentY", 3 * ws.step, 1000)
            wait(300)
            compare(flick.contentY, 3 * ws.step)
            // back up past the top: it stops at the top
            for (var i = 0; i < 6; i++) mouseWheel(flick, 150, 150, 0, 120)
            tryCompare(flick, "contentY", 0, 1000)
        }
    }
}
