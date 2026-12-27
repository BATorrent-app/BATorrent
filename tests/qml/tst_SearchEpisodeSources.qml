// SPDX-License-Identifier: MIT
// One episode's release list: only the rows on screen are made, a row says
// where it comes from, one source can be picked, and a new batch of results
// leaves the list where you were.

import QtQuick
import QtTest
import "qrc:/src/qml/views"

Item {
    id: root
    width: 560
    height: 700

    FindTitleLogic { id: logicStub }

    QtObject {
        id: svStub
        property var api: null
        property var results: []
        property real saveFree: -1
        function fmtSize(b) { return String(b) }
        function canWatch(r) { return true }
        function wasAdded(r) { return false }
        function openDetail(r) {}
    }

    QtObject {
        id: apiStub
        property bool sourcesSettled: false
        property var silentSources: ["Peerflix"]
        property string dubTag: "PT-BR"
        property bool searching: false
        function bestResultIndex() { return -1 }
    }

    function rows(n, extra) {
        var out = []
        for (var i = 0; i < n; i++)
            out.push({ name: "Loki.S02E01.1080p.WEB-DL." + i, quality: "1080p", source: "WEB",
                       seedsN: 1000 - i, sizeBytes: 2e9, season: 2, episode: 1, langs: [],
                       audioMode: "original", coverHash: "h" + i,
                       provider: i % 10 === 0 ? "Meu Addon" : "Torrentio",
                       sub: i % 10 === 0 ? "Meu Addon" : "Torrentio / Comando" })
        return out.concat(extra || [])
    }

    Component {
        id: comp
        SearchEpisodeSources {
            anchors.fill: parent
            sv: svStub
            logic: logicStub
            season: 2
            episode: 1
        }
    }

    TestCase {
        name: "SearchEpisodeSources"
        when: windowShown

        function make(n) {
            var s = createTemporaryObject(comp, root, { index: logicStub.seasonIndex(rows(n), 2) })
            var list = findChild(s, "releaseList")
            verify(list)
            waitForRendering(s)
            return { s: s, list: list }
        }

        function rowsMade(list) {
            var n = 0
            for (var i = 0; i < list.contentItem.children.length; i++)
                if (list.contentItem.children[i].modelData !== undefined) n++
            return n
        }

        // 160 rows with their icons, all made and remade on every batch, were
        // what made the list stutter
        function test_onlyTheRowsOnScreenAreMade() {
            var t = make(160)
            compare(t.s.kept.length, 160)
            verify(rowsMade(t.list) < 40, "made " + rowsMade(t.list) + " of 161")
        }

        function test_aRowSaysWhereItComesFrom() {
            var t = make(5)
            var row = null
            for (var i = 0; i < t.list.contentItem.children.length && !row; i++) {
                var c = t.list.contentItem.children[i]
                if (c.item && c.item.origin !== undefined) row = c.item
            }
            verify(row)
            compare(row.origin, "Meu Addon")
            compare(row.raw, "Loki.S02E01.1080p.WEB-DL.0")
        }

        function test_oneSourceCanBePicked() {
            var t = make(40)
            compare(t.s.sourceOptions.map(function (o) { return o.value }), ["", "Torrentio", "Meu Addon"])
            t.s.source = "Meu Addon"
            compare(t.s.kept.length, 4)
            verify(t.s.kept.every(function (r) { return r.provider === "Meu Addon" }))
        }

        // Loki in Portuguese: which are dubbed, only those, and a word when none is
        function test_onlyDubbedAndTheWordWhenThereIsNone() {
            svStub.api = apiStub
            var t = make(6)
            var notice = findChild(t.s, "dubNotice")
            var toggle = findChild(t.s, "onlyDubToggle")
            verify(notice && toggle)
            compare(notice.visible, false)       // someone has still to answer
            apiStub.sourcesSettled = true
            tryCompare(notice, "visible", true)
            verify(!toggle.visible)              // nothing to filter down to
            t.s.index = logicStub.seasonIndex(rows(6, [{ name: "Loki.S02E01.DUAL", season: 2, episode: 1, seedsN: 3, langs: [],
                                                         audioMode: "dub", coverHash: "d", provider: "Torrentio" }]), 2)
            tryCompare(notice, "visible", false)
            verify(toggle.visible)
            compare(t.s.rows[0].audioMode, "dub")
            t.s.onlyDub = true
            compare(t.s.kept.length, 1)
            apiStub.sourcesSettled = false
            svStub.api = null
        }

        function test_aNewBatchKeepsWhereYouWere() {
            var t = make(160)
            t.list.contentY = 2000
            t.s.index = logicStub.seasonIndex(rows(170), 2)
            compare(t.s.kept.length, 170)
            compare(t.list.contentY, 2000)
        }
    }
}
