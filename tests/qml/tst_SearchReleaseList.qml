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
        function isKnownGroup(g) { return false }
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

        function test_aGameSaysWhoMadeItAndWhatIsTooSmall() {
            var l = make([ row("crack", "original", { releaseGroup: "P2P", sizeBytes: 100, version: "1.2" }),
                           row("game", "original", { releaseGroup: "", sizeStr: "60 GB" }),
                           row("repack", "original", { releaseGroup: "FitGirl", sizeStr: "61 GB" }) ], { isGame: true })
            compare(l.shown[2].name, "crack")
            compare(findChild(l, "quality").visible, false)            // no group: nothing, not a "?"
            var said = logicStub.gameGlance(l.shown[2], { small: true, best: false }, function (k) { return k })
            compare([said.quality, said.kind, said.tag, said.warn], ["P2P", "v1.2", "find_too_small", true])
            verify(findChild(l, "groupMenu").visible)
            verify(findChild(l, "groupMenu").width <= l.width)
        }
        function test_aGameIsNotAskedAboutDubs() {
            var l = make([ row("game", "original") ], { isGame: true })
            verify(!findChild(l, "dubNotice").visible)
            compare(badges(l, []).length, 0)
        }
    }
}
