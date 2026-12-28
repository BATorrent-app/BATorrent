// SPDX-License-Identifier: MIT
// Qt Quick Test for the startup splash. Drives the real Splash component
// headless (offscreen) and asserts the skip-to-finish contract: a click or a
// key press dismisses it and emits finished(), and exit() is idempotent.

import QtQuick
import QtTest
import "qrc:/src/qml/overlays"

Item {
    id: root
    width: 800
    height: 600

    SignalSpy { id: finishedSpy; signalName: "finished" }

    Component {
        id: splashComp
        Splash { anchors.fill: parent }
    }

    // The logo as the file has it, where the finished animation leaves it.
    Component {
        id: officialComp
        Rectangle {
            property real side: 0
            anchors.fill: parent
            color: "#0b090a"
            property alias status: picture.status
            Image {
                id: picture
                source: "qrc:/images/logo.svg"
                width: parent.side; height: parent.side
                sourceSize: Qt.size(width, height)
                x: (parent.width - width) / 2
                y: (parent.height - height) / 2 - 80 * width / 512
            }
        }
    }

    TestCase {
        id: tc
        name: "Splash"
        when: windowShown
        width: 800
        height: 600

        function test_clickDismissesAndEmitsFinished() {
            var splash = createTemporaryObject(splashComp, root)
            verify(!!splash, "Object exists")
            finishedSpy.target = splash
            finishedSpy.clear()
            mouseClick(splash, 400, 300)
            tryCompare(finishedSpy, "count", 1)
        }

        function test_keyPressDismissesAndEmitsFinished() {
            var splash = createTemporaryObject(splashComp, root)
            verify(!!splash, "Object exists")
            splash.forceActiveFocus()
            finishedSpy.target = splash
            finishedSpy.clear()
            keyClick(Qt.Key_Space)
            tryCompare(finishedSpy, "count", 1)
        }

        function test_exitIsIdempotent() {
            var splash = createTemporaryObject(splashComp, root)
            verify(!!splash, "Object exists")
            finishedSpy.target = splash
            finishedSpy.clear()
            splash.exit(true)
            splash.exit(true)   // the morphing guard must swallow the second call
            tryCompare(finishedSpy, "count", 1)
            wait(300)
            compare(finishedSpy.count, 1)
        }

        // What the animation leaves on screen is the logo, not a likeness.
        function test_endsOnTheOfficialLogo() {
            var splash = createTemporaryObject(splashComp, root, { playing: false, clock: 2500 })
            // a size that puts both on whole pixels, so only the shapes count
            splash.box = 192
            var a = grabImage(splash)
            var logo = createTemporaryObject(officialComp, root, { side: splash.box })
            compare(logo.status, Image.Ready)
            splash.visible = false   // it stays above everything, also in the grab
            var b = grabImage(logo)
            var lit = 0, off = 0
            var top = Math.round(300 - splash.box * 0.65), bottom = Math.round(300 + splash.box * 0.3)
            for (var y = top; y < bottom; y += 2) {
                for (var x = 260; x < 540; x += 2) {
                    var logoLit = b.red(x, y) > 120
                    if (logoLit) lit++
                    if (Math.abs(a.red(x, y) - b.red(x, y)) > 110
                            || Math.abs(a.green(x, y) - b.green(x, y)) > 110) off++
                }
            }
            verify(lit > 1000, "the logo is there to compare: " + lit)
            verify(off < lit * 0.01, off + " of " + lit + " points differ")
        }

        function test_startsEmptyAndOpensTheName() {
            var splash = createTemporaryObject(splashComp, root, { playing: false })
            verify(!findChild(splash, "body").visible)
            verify(!findChild(splash, "leftWing").visible)
            verify(!findChild(splash, "name").visible)
            splash.clock = 1000
            verify(findChild(splash, "leftWing").visible)
            verify(findChild(splash, "rightWing").visible)
            verify(!findChild(splash, "name").visible)
            splash.clock = 1500
            verify(findChild(splash, "name").visible)
            verify(findChild(splash, "nameLeft").x > 0)
            splash.clock = 2300
            compare(findChild(splash, "nameLeft").x, 0)
            compare(findChild(splash, "nameRight").x, 0)
        }

        // A wing that starts inside the window pops up out of nowhere.
        function test_theWingsComeFromOutsideTheWindow() {
            var splash = createTemporaryObject(splashComp, root, { playing: false, clock: 301 })
            var shot = grabImage(splash)
            var stray = 0
            for (var y = 0; y < 600; y += 3)
                for (var x = 0; x < 800; x += 3)
                    if (Math.abs(x - 400) > splash.box / 2 && shot.red(x, y) > 40) stray++
            compare(stray, 0)
        }

        // Loading can hold the window for seconds; the animation must go on
        // from where it was, not jump to the end.
        function test_aStalledWindowDoesNotSkipTheAnimation() {
            var splash = createTemporaryObject(splashComp, root, { playing: false })
            splash.advance(5000)
            verify(splash.clock <= 34, "clock " + splash.clock)
        }

        function test_endsByItself() {
            var splash = createTemporaryObject(splashComp, root, { clock: 2700 })
            finishedSpy.target = splash
            finishedSpy.clear()
            tryCompare(finishedSpy, "count", 1, 8000)
        }

        function test_withoutMotionEverythingIsInPlaceAtOnce() {
            var splash = createTemporaryObject(splashComp, root, { playing: false, still: true })
            verify(findChild(splash, "body").visible)
            verify(findChild(splash, "rightWing").visible)
            compare(findChild(splash, "nameLeft").x, 0)
            var before = splash.t
            splash.advance(30)
            compare(splash.t, before)
        }
    }
}
