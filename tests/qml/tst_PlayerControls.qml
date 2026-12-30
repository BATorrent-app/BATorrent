// SPDX-License-Identifier: MIT
// The player's control line: the next button names the episode or says
// "Next episode" (it said "Next:" with nothing after it), and the seek bar
// draws one progress, not a red download tick over the playhead.

import QtQuick
import QtTest
import "qrc:/src/qml/player"

Item {
    id: root
    width: 800
    height: 500

    PlayerFormat { id: fmtHelper }

    function tr(k) { return k + "(%1)" }

    Component {
        id: scrubComp
        PlayerScrubber {
            width: 760
            formatHelper: fmtHelper
            controlsShown: false
            stillDownloading: true
            buffered: 0.3
            bufferedFrom: 0.002
        }
    }

    // the chrome with a stand-in window that has a next episode
    QtObject {
        id: pwStub
        property bool controlsShown: true
        property bool waiting: false
        property bool hasNext: true
        property string nextTitle: "Loki"
        property string nextSubtitle: ""
        property bool extSubsActive: false
        property string subLine: ""
        property bool pipMode: false
        property bool muted: false
        property real volume: 1
        property bool stillDownloading: false
        property real downloadedToMs: 0
        property real bufferedTo: 0
        property real bufferedFrom: 0
        property var chapters: []
        property string localFile: ""
        property string headerTitle: "Loki"
        property string resolvedSubtitle: "S02E01"
        property string mediaQuality: "1080p"
        property string mediaFileName: "Loki.S02E01.mkv"
        property bool frameless: false
        property bool buttonsOverTitle: false
        property int nexts: 0
        function playNext() { nexts++ }
        function showControls() {}
    }
    Component {
        id: chromeComp
        Item {
            width: 800; height: 450
            PlayerChrome { pw: pwStub; formatHelper: fmtHelper }
        }
    }

    TestCase {
        name: "PlayerControls"
        when: windowShown

        function test_theChromeShowsTheNextEpisodeApartFromPlay() {
            var host = createTemporaryObject(chromeComp, root)
            verify(host)
            waitForRendering(host)
            var label = findText(host, "player_next_label")
            verify(label, "the next button names the episode")
            mouseClick(label)
            compare(pwStub.nexts, 1)
        }

        // The 10 inside the back/forward rings had about 3 px either side and
        // read as squeezed. The ring (radius 9.5 of 24, the line inside it)
        // must leave it at least 5 px of air on each side.
        function test_theTenHasRoomInsideItsRing() {
            var host = createTemporaryObject(chromeComp, root)
            waitForRendering(host)
            var ten = findText(host, "10")
            verify(ten)
            var ring = null
            for (var i = 0; i < ten.parent.children.length; i++)
                if (ten.parent.children[i].src !== undefined) ring = ten.parent.children[i]
            verify(ring)
            var inner = (2 * 9.5 - 1.3) * ring.s / 24
            var air = (inner - ten.contentWidth) / 2
            verify(air >= 5, "air each side: " + air.toFixed(1) + " px")
        }

        // The macOS window buttons sat on top of the film's name.
        function test_theTitleClearsTheMacButtons() {
            var host = createTemporaryObject(chromeComp, root)
            waitForRendering(host)
            var title = findText(host, "Loki")
            verify(title)
            compare(title.mapToItem(host, 0, 0).x, 24)
            pwStub.buttonsOverTitle = true
            waitForRendering(host)
            var at = title.mapToItem(host, 0, title.height / 2)
            pwStub.buttonsOverTitle = false
            verify(at.x >= 80, "title starts at " + at.x)
            verify(Math.abs(at.y - 15) <= 2, "title centre is at " + at.y)
        }

        function findText(item, s) {
            for (var i = 0; i < item.children.length; i++) {
                var c = item.children[i]
                if (c.text === s && c.visible) return c
                var r = findText(c, s)
                if (r) return r
            }
            return null
        }

        function test_theNextButtonSaysWhatComesNext() {
            compare(fmtHelper.nextLabel("Loki", "S02E02 · Breaking Brad", tr), "player_next_label(S02E02 · Breaking Brad)")
            compare(fmtHelper.nextLabel("Loki", "", tr), "player_next_label(Loki)")
            // nothing names it: the plain label, never "Next:" alone
            compare(fmtHelper.nextLabel("", "", tr), "player_next(%1)")
        }

        // a visible 2 x 12 tick anywhere in the scrubber: the old download mark;
        // the track itself is 4 px high
        function accentMarks(item, out) {
            for (var i = 0; i < item.children.length; i++) {
                var c = item.children[i]
                if (c.visible && c.color !== undefined
                        && c.width === 2 && c.height === 12)
                    out.push(c)
                accentMarks(c, out)
            }
            return out
        }

        function test_onlyOneProgressIsDrawnOnTheSeekBar() {
            var s = createTemporaryObject(scrubComp, root)
            verify(s)
            waitForRendering(s)
            compare(accentMarks(s, []).length, 0)
        }
    }
}
