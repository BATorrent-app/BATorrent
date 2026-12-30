// SPDX-License-Identifier: MIT
// The stripes and the fetching sweep move for a while, then hold still: a torrent
// can stay missing or without metadata for weeks, and an endless animation kept
// the window redrawing.

import QtQuick
import QtTest
import "qrc:/src/qml/widgets"

Item {
    id: root
    width: 300; height: 60

    Component { id: trackComp; ProgressTrack { width: 178; height: 9; progress: 0.6 } }

    TestCase {
        name: "ProgressTrack"
        when: windowShown

        function moves(stripes) {
            var before = stripes.x
            wait(120)
            return stripes.x !== before
        }

        function test_stripesStopMarching_data() {
            return [{ tag: "missing" }, { tag: "error" }]
        }
        function test_stripesStopMarching(data) {
            var t = createTemporaryObject(trackComp, root, { troubleCycles: 1, stateKey: data.tag })
            var stripes = findChild(t, "stripes")
            verify(moves(stripes))
            wait(900)
            verify(!moves(stripes))
            verify(stripes.visible)
        }

        function test_newTroubleMarchesAgain() {
            var t = createTemporaryObject(trackComp, root, { troubleCycles: 1, stateKey: "missing" })
            var stripes = findChild(t, "stripes")
            wait(900)
            verify(!moves(stripes))
            t.stateKey = "downloading"
            t.stateKey = "missing"
            verify(moves(stripes))
        }

        function test_fetchingRestsAndANewFetchMovesAgain() {
            var t = createTemporaryObject(trackComp, root, { fetchCycles: 1, stateKey: "fetching" })
            var seek = findChild(t, "seek")
            verify(seek.animate)
            tryCompare(seek, "animate", false, 4000)
            verify(seek.visible)
            t.stateKey = "downloading"
            t.stateKey = "fetching"
            verify(seek.animate)
        }

        function test_theDefaultsAreFinite() {
            var t = createTemporaryObject(trackComp, root)
            verify(t.troubleCycles > 0)
            verify(t.fetchCycles > 0)
        }

        function test_healthyStatesHoldStill() {
            var t = createTemporaryObject(trackComp, root, { stateKey: "paused" })
            verify(!moves(findChild(t, "stripes")))
        }
    }
}
