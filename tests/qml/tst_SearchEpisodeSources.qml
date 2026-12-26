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

        function test_aNewBatchKeepsWhereYouWere() {
            var t = make(160)
            t.list.contentY = 2000
            t.s.index = logicStub.seasonIndex(rows(170), 2)
            compare(t.s.kept.length, 170)
            compare(t.list.contentY, 2000)
        }
    }
}
