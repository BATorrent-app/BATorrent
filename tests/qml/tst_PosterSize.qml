// SPDX-License-Identifier: MIT
// The library grid's poster sizes: the small one stays what it was, the
// others are bigger and keep the poster's shape, and Ctrl+wheel steps between
// them without leaving the range. A tester found twelve to a row too small.

import QtQuick
import QtTest
import "qrc:/src/qml/widgets"
import "qrc:/src/qml/widgets/PosterSize.js" as PosterSize

Item {
    id: root
    width: 900
    height: 700

    QtObject {
        id: winStub
        function fileUrl(p) { return "" }
        function fmtEta(s) { return "" }
        function textFor(k) { return "#ffffff" }
        function catLabel(c) { return c }
        function openContext(r) {}
        function openTorrentPage(h) { return false }
    }
    QtObject {
        id: ctrlStub
        property var selectedRows: []
        function isRowSelected(r) { return false }
        function selectRow(r, m) {}
        function episodeName(t, s, e) { return "" }
        function toggleGroup(r) { return false }
    }
    ListModel {
        id: rows
        ListElement {
            torrentName: "Dune"; metaTitle: "Dune"; stateKey: "downloading"; progress: 0.5
            posterPath: ""; stateString: "Downloading"; stateDetail: ""; stateDetailShort: ""
            fileKind: "MKV"; category: ""; size: "1 GB"; downSpeed: "0 B/s"; upSpeed: "0 B/s"
            downRate: 0; upRate: 0; sizeBytes: 1000; infoHash: "h-dune"; playable: false
            downloaded: "0 B"; year: 0; genres: ""; queuePos: 0; numPeers: 0; numSeeds: 0
            ratio: 0; availability: 0; eta: ""; isGroup: false; groupCount: 0
            groupExpanded: false; groupChild: false
            season: -1; episode: -1; showTmdb: 0; autoCategory: ""
        }
    }
    property int size: 0
    GridView {
        id: grid
        width: 900; height: 600
        cellWidth: PosterSize.cardWidth(root.size) + 16
        cellHeight: PosterSize.cardHeight(root.size) + 22
        model: rows
        delegate: PosterTile { win: winStub; controller: ctrlStub; posterSize: root.size }
    }

    TestCase {
        name: "PosterSize"
        when: windowShown

        function test_theSmallSizeIsTheOneItAlwaysWas() {
            compare(PosterSize.cardWidth(0), 178)
            compare(PosterSize.posterHeight(0), 237)
            compare(PosterSize.cardHeight(0), 286)
        }

        function test_biggerSizesKeepThePosterShape() {
            verify(PosterSize.cardWidth(1) > PosterSize.cardWidth(0))
            verify(PosterSize.cardWidth(2) > PosterSize.cardWidth(1))
            for (var s = 0; s < 3; s++)
                verify(Math.abs(PosterSize.posterHeight(s) / PosterSize.cardWidth(s) - 237 / 178) < 0.01)
        }

        function test_ctrlWheelStepsWithinTheRange() {
            compare(PosterSize.stepped(0, 120), 1)
            compare(PosterSize.stepped(1, -120), 0)
            compare(PosterSize.stepped(2, 120), 2)
            compare(PosterSize.stepped(0, -120), 0)
            compare(PosterSize.clampSize("x"), 0)
            compare(PosterSize.clampSize(9), 2)
        }

        function test_aTileTakesTheSizeItIsGiven() {
            root.size = 2
            tryVerify(function() { return grid.itemAtIndex(0) !== null })
            var tile = grid.itemAtIndex(0)
            tryCompare(tile, "width", PosterSize.cardWidth(2))
            compare(tile.height, PosterSize.cardHeight(2))
            root.size = 0
            tryCompare(tile, "width", 178)
        }
    }
}
