// SPDX-License-Identifier: MIT
// A film's release list for someone looking for a dub: the badge on each row,
// the filter, and what it says when there is none.

import QtQuick
import QtTest
import "qrc:/src/qml/views"
import "qrc:/src/qml/theme"

Item {
    id: root
    width: 640
    height: 600

    FindTitleLogic { id: logicStub }

    QtObject {
        id: apiStub
        property bool searching: false
        property bool sourcesSettled: true
        property var silentSources: []
        property string dubTag: "PT-BR"
        function bestResultIndex() { return -1 }
        property bool checkingSeeds: false
        property var order: []
        property var got: []
        function gameOrder() { return order }
        function activateResult(i) { got = got.concat([i]) }
        function isKnownGroup(g) { return g === "FitGirl" }
        function compareBuildVersions(a, b) { return 0 }
        function gameSizeFloor(sizes) { return Math.max.apply(null, sizes) / 50 }
    }
    QtObject {
        id: svStub
        property var api: apiStub
        property var results: []
        property real saveFree: -1
        function canWatch(r) { return false }
        function wasAdded(r) { return false }
        function openDetail(r) {}
    }

    function row(name, mode, more) {
        var r = { name: name, quality: "1080p", source: "WEB", seedsN: 5, seeds: "5", sizeBytes: 1e9, langs: [],
                  audioMode: mode, provider: "Torrentio" }
        for (var k in more || {}) r[k] = more[k]
        return r
    }

    Component {
        id: comp
        SearchReleaseList {
            anchors.fill: parent
            sv: svStub
            logic: logicStub
            sortKey: "recommended"
        }
    }

    TestCase {
        name: "SearchReleaseList"
        when: windowShown

        function make(rows, more) {
            var props = { rows: logicStub.tagged(rows) }
            for (var k in more || {}) props[k] = more[k]
            var l = createTemporaryObject(comp, root, props)
            waitForRendering(l)
            return l
        }
        function badges(item, out) {
            for (var i = 0; i < item.children.length; i++) {
                var c = item.children[i]
                if (c.objectName === "dubBadge" && c.visible) out.push(c.text)
                badges(c, out)
            }
            return out
        }

        function test_theBadgesAndTheFilter() {
            var l = make([ row("plain", "original"), row("dual", "maybe"), row("dub", "dub") ])
            compare(l.shown.map(function (r) { return r.name }), ["dub", "dual", "plain"])
            compare(badges(l, []).length, 2)     // the third says it in its small line
            compare(findChild(l, "dubNotice").visible, false)
            l.onlyDub = true
            compare(l.shown.length, 1)
        }

        // A dub with few seeds was an orange bar, so a list of dubs looked broken.
        function test_fewSeedsAreNotAnAlarm() {
            var l = make([ row("five", "dub"), row("none", "dub", { seedsN: 0, seeds: "0" }) ])
            var t = findChild(l, "seedsText")
            verify(t.visible)
            compare(t.color, Theme.stageT2)
            verify(t.text.indexOf("find_rel_seeds") >= 0)
        }

        function test_noDubIsSaid() {
            var l = make([ row("plain", "original"), row("dual", "maybe") ])
            verify(findChild(l, "dubNotice").visible)
            apiStub.sourcesSettled = false
            verify(!findChild(l, "dubNotice").visible)
            apiStub.sourcesSettled = true
        }

        function test_aGameLeadsWithOnePick() {
            apiStub.order = [2, 1, 0]
            apiStub.got = []
            var l = make([ row("crack", "original", { releaseGroup: "P2P", sizeBytes: 100, version: "1.2" }),
                           row("game", "original", { releaseGroup: "", sizeStr: "60 GB" }),
                           row("repack", "original", { releaseGroup: "FitGirl", sizeStr: "61 GB", official: true, live: 12 }) ], { isGame: true })
            verify(findChild(l, "pickCard").visible)
            compare(findChild(l, "pickTitle").text, "FitGirl")
            compare(l.lead.name, "repack")
            compare(l.shown.length, 0)
            verify(findChild(l, "knownToggle").visible)
            mouseClick(findChild(l, "pickGet"))
            compare(apiStub.got, [2])
            l.onlyKnown = false
            waitForRendering(l)
            compare(l.shown.map(function (r) { return r.name }), ["game"])
            compare(findChild(l, "quality").visible, false)            // no group: nothing, not a "?"
            // the crack is a line until asked for
            compare(findChild(l, "tag").visible, false)
            mouseClick(findChild(l, "hiddenLine"))
            verify(l.showHidden)
        }
        function test_noPickWhileTheSeedsAreCounted() {
            apiStub.order = [0]
            apiStub.checkingSeeds = true
            var l = make([ row("repack", "original", { releaseGroup: "FitGirl", live: 12 }) ], { isGame: true })
            verify(!findChild(l, "pickCard").visible)
            compare(findChild(l, "pickNotice").text, "find_pick_looking")
            compare(l.shown.length, 1)
            apiStub.checkingSeeds = false
            verify(findChild(l, "pickCard").visible)
            compare(l.shown.length, 0)
        }
        // the card grew after the list was placed, and its top was cut off
        function test_thePickStartsInSight() {
            var rows = []
            for (var i = 0; i < 9; i++)
                rows.push(row("repack " + i, "original", { releaseGroup: "FitGirl", live: 90 - i, official: true, version: "1." + i }))
            apiStub.order = rows.map(function (r, at) { return at })
            var l = make(rows, { isGame: true })
            wait(100)
            compare(findChild(l, "pickCard").mapToItem(findChild(l, "releaseView"), 0, 0).y, 12)
        }
        function test_aGameWithNobodyToTrustSaysSo() {
            apiStub.order = [0]
            var l = make([ row("game", "original", { releaseGroup: "Someone", live: 90 }) ], { isGame: true })
            verify(!findChild(l, "pickCard").visible)
            compare(findChild(l, "pickNotice").text, "find_pick_none")
            compare(l.shown.length, 1)
            verify(!findChild(l, "knownToggle").visible)
        }
        function test_aGameIsNotAskedAboutDubs() {
            var l = make([ row("game", "original") ], { isGame: true })
            verify(!findChild(l, "dubNotice").visible)
            compare(badges(l, []).length, 0)
        }
    }
}
