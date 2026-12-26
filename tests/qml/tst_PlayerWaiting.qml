// SPDX-License-Identifier: MIT
// The wait before a stream plays. A tester's Loki S02E02 sat at 27 KB of the
// 3 MB it needed with nothing arriving: the title read "Slow start ·", the
// bar "27 / 3.0 MB" (27 MB of 3?), and there was no way out but closing.

import QtQuick
import QtTest
import "qrc:/src/qml/player"

Item {
    id: root
    width: 1200
    height: 700

    PlayerFormat { id: fmt }
    QtObject {
        id: pwStub
        property var waiting: ({ hash: "43205f71", title: "Loki", season: 2, episode: 2, candidates: [] })
        property var waitInfo: ({ meta: true, have: 27 * 1024, need: 3 * 1024 * 1024, down: 0,
                                  peers: 2, seeds: 2, elapsed: 80 })
        property int chosen: -1
        function fmtBytes(b) { return fmt.fmtBytes(b) }
        function chooseOtherRelease(neverOpened) { chosen = neverOpened ? 1 : 0 }
        function cancelWait(back) {}
    }

    PlayerWaiting { id: waiting; anchors.fill: parent; pw: pwStub }

    TestCase {
        name: "PlayerWaiting"
        when: windowShown

        function test_haveOfNeedSaysBothUnitsWhenTheyDiffer() {
            compare(waiting.haveOfNeed(27 * 1024, 3 * 1024 * 1024), "27 KB / 3.0 MB")
            compare(waiting.haveOfNeed(1.2 * 1024 * 1024, 3 * 1024 * 1024), "1.2 / 3.0 MB")
        }

        function test_nothingArrivingSaysSoInsteadOfAnEmptyEta() {
            compare(waiting.slowTitle(Infinity), "wait_t_stalled")
            verify(waiting.slowTitle(90) !== "wait_t_stalled")
        }

        function test_slowWithNoBetterReleaseOffersAnother() {
            verify(waiting.slow)
            compare(waiting.betterRelease, null)
            var btn = findChild(waiting, "slowChooseOther")
            verify(btn !== null)
            verify(btn.visible)
            btn.clicked()
            compare(pwStub.chosen, 0)   // slow, not dead: not marked as never opening
        }
    }
}
