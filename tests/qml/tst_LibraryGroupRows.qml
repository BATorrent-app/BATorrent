// SPDX-License-Identifier: MIT
// The library's grid tile and list row with a series group in the model: a
// group row, one of its episodes and a plain torrent all build, the group
// shows its chevron, and the episode-count chip on a group tile opens it.

import QtQuick
import QtTest
import "qrc:/src/qml/widgets"

Item {
    id: root
    width: 900
    height: 700

    // TorrentRow reads the list's hover state from here, as it does from
    // LibraryView's overlay.
    Item { id: listArea; property int hoveredRow: -1 }

    QtObject {
        id: winStub
        function fileUrl(p) { return "" }
        function fmtEta(s) { return "" }
        function textFor(k) { return "#ffffff" }
        function catLabel(c) { return c }
        function openContext(r) {}
        property var pagesOpened: []
        function openTorrentPage(h) { pagesOpened = pagesOpened.concat([h]); return true }
    }
    QtObject {
        id: ctrlStub
        property var selectedRows: []
        property var toggled: []
        property var shown: []
        function showGroupItems(r) { selectedRows = [r]; shown = shown.concat([r]); return true }
        function isRowSelected(r) { return selectedRows.indexOf(r) >= 0 }
        function selectRow(r, m) { selectedRows = [r] }
        function episodeName(t, s, e) { return "" }
        function toggleGroup(r) {
            if (r !== 0) return false
            toggled = toggled.concat([r])
            return true
        }

    }

    function row(name, group, count, open, child) {
        return {
            torrentName: name, metaTitle: name, stateKey: "downloading", progress: 0.5,
            posterPath: "", stateString: "Downloading", stateDetail: "", stateDetailShort: "",
            fileKind: "MKV", category: "", size: "1 GB", downSpeed: "0 B/s", upSpeed: "0 B/s",
            downRate: 0, upRate: 0, sizeBytes: 1000, infoHash: "h-" + name, playable: false,
            downloaded: "0 B", year: 0, genres: "", queuePos: 0, numPeers: 0, numSeeds: 0,
            ratio: 0, availability: 0, eta: "", isGroup: group, groupCount: count,
            groupExpanded: open, groupChild: child,
            season: child ? 1 : -1, episode: child ? 1 : -1, showTmdb: 0, autoCategory: ""
        }
    }

    ListModel { id: rows }

    GridView {
        id: grid
        width: 900; height: 320
        cellWidth: 194; cellHeight: 286
        model: rows
        delegate: PosterTile { win: winStub; controller: ctrlStub }
    }
    ListView {
        id: list
        y: 340
        width: 900; height: 300
        model: rows
        delegate: TorrentRow { win: winStub; controller: ctrlStub }
    }

    TestCase {
        name: "LibraryGroupRows"
        when: windowShown

        function init() {
            rows.clear()
            rows.append(row("Bleach", true, 2, true, false))
            rows.append(row("Bleach S01E01", false, 0, false, true))
            rows.append(row("Dune", false, 0, false, false))
            ctrlStub.toggled = []
            ctrlStub.shown = []
            ctrlStub.selectedRows = []
            winStub.pagesOpened = []
        }

        function test_rowsBuildForGroupEpisodeAndPlainTorrent() {
            tryVerify(function() { return grid.itemAtIndex(2) !== null && list.itemAtIndex(2) !== null })
            verify(grid.itemAtIndex(0).isGroup)
            verify(grid.itemAtIndex(1).groupChild)
            verify(!grid.itemAtIndex(2).isGroup)
            verify(list.itemAtIndex(0).toggleCell.visible, "a group row shows its chevron")
            verify(!list.itemAtIndex(2).toggleCell.visible)
        }

        // The list cut "DOWNLOADING" to "DOWNLO…" to keep "· 8m 28s" beside it,
        // and "Compressed" to "Compress…". The state is never cut for the time
        // left, and the category column holds the longest category.
        function test_theStateAndCategoryAreNotCutInTheList() {
            rows.clear()
            var r = row("Movie", false, 0, false, false)
            r.stateString = "Downloading"; r.eta = "8m 28s"; r.category = "Compressed"
            rows.append(r)
            tryVerify(function() { return list.itemAtIndex(0) !== null && list.itemAtIndex(0).stateLabel !== undefined })
            waitForRendering(list)
            var item = list.itemAtIndex(0)
            verify(!item.stateLabel.truncated, "the state keeps its whole word")
            verify(!item.categoryLabel.truncated, "the category fits its column")
        }

        function test_chipOnGroupTileSelectsTheGroup() {
            tryVerify(function() { return grid.itemAtIndex(0) !== null })
            var tile = grid.itemAtIndex(0)
            waitForRendering(grid)
            mouseClick(tile, 24, 18)
            // the episodes are listed in the inspector, so the chip selects
            // the group rather than expanding it into tiles
            compare(ctrlStub.toggled.length, 0)
            compare(ctrlStub.selectedRows, [0])
        }

        // Reported 2026-10-30: a collection card had no arrow and no way to its
        // films. The chip carries the list's chevron and asks for the items,
        // which also brings out a collapsed inspector.
        function test_groupChipShowsTheItems() {
            tryVerify(function() { return grid.itemAtIndex(2) !== null })
            waitForRendering(grid)
            var chip = findChild(grid.itemAtIndex(0), "groupChip")
            verify(chip !== null, "a group card has the chip")
            verify(chip.visible)
            verify(!findChild(grid.itemAtIndex(2), "groupChip").visible, "a plain film has none")
            mouseClick(chip)
            compare(ctrlStub.shown, [0])
            compare(ctrlStub.toggled.length, 0)
        }

        // Clicking a film that is already selected kept opening Find, when the
        // click was only meant to keep it selected for the toolbar. A single
        // click selects; only a double-click opens the page.
        function test_clickingTheSelectedFilmAgainKeepsItSelected() {
            tryVerify(function() { return grid.itemAtIndex(2) !== null })
            waitForRendering(grid)
            mouseClick(grid.itemAtIndex(2), 80, 100)
            compare(ctrlStub.selectedRows, [2])
            wait(500)   // two clicks, not a double-click
            mouseClick(grid.itemAtIndex(2), 80, 100)
            compare(ctrlStub.selectedRows, [2])
            compare(winStub.pagesOpened.length, 0)
            wait(500)
            mouseDoubleClickSequence(grid.itemAtIndex(2), 80, 100)
            compare(winStub.pagesOpened, ["h-Dune"])
        }
    }
}
