// SPDX-License-Identifier: MIT
// The HUB's "ready to watch" card offered Loki with a "Jogar" (play a game)
// button: it used the games' Play, which is "Jogar" in Portuguese. A video is
// watched.

import QtQuick
import QtTest
import "qrc:/src/qml/views"

Item {
    id: root
    width: 1200
    height: 400

    QtObject {
        id: hubStub
        property var continueItems: []
        property var suggestedWatch: ({ title: "Loki", tmdbId: 84958, isSeries: true, infoHash: "496daeb9", fileIndex: 0 })
        property var continuePlaying: []
        property var suggestedGame: null
        property var disco: null
        property var api: null
        function gameStateLabel(g) { return "" }
        function gameStateActionable(g) { return false }
        function gamePrimary(g) {}
        function episodeLabel(w) { return "" }
        function fmtLeft(w) { return "" }
        function fmtAgo(t) { return "" }
        function hours(s) { return "" }
        function openItem(w) {}
    }

    Loader {
        id: loader
        width: root.width
        sourceComponent: Component { HubContinueHeroes { hub: hubStub } }
    }

    TestCase {
        name: "HubContinueHeroes"
        when: windowShown

        function card() { return findChild(loader.item, "watchCard") }

        function test_aVideoReadyToWatchSaysWatchNotPlay() {
            verify(card() !== null)
            compare(card().buttonText, "ov_act_watch")
        }

        function test_aVideoUnderWaySaysResume() {
            hubStub.continueItems = [ { title: "Loki", tmdbId: 84958, isSeries: true, watchedPct: 0.4 } ]
            compare(card().buttonText, "hub_resume")
            hubStub.continueItems = []
        }
    }
}
