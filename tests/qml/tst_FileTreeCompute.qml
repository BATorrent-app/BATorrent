// SPDX-License-Identifier: MIT
// Qt Quick Test for FileTreeCompute — which rows a collapsed folder hides,
// and which files a folder owns, in the add window's and the Files tab's tree.
//
// The rows are one flat run, so "everything under this folder" is a depth
// comparison rather than a parent pointer. The case worth pinning is a
// collapsed folder inside an already-collapsed one: when the inner subtree
// ends, nothing may become visible again while the outer folder is still shut.

import QtQuick
import QtTest
import "qrc:/src/qml/widgets"

Item {
    id: root
    width: 200
    height: 100

    FileTreeCompute { id: compute }

    function dir(depth, path) { return { depth: depth, dir: true, path: path, fileIndex: -1 } }
    function file(depth, idx) { return { depth: depth, dir: false, path: "f" + idx, fileIndex: idx } }
    function shut(paths) { var c = {}; for (var i = 0; i < paths.length; ++i) c[paths[i]] = true; return c }

    TestCase {
        name: "FileTreeCompute"

        function test_nothingHiddenWhenAllOpen() {
            var rows = [dir(0, "A"), file(1, 0), file(1, 1), file(0, 2)]
            compare(compute.shownRows(rows, {}), [0, 1, 2, 3])
        }

        function test_collapsedFolderHidesItsContentsOnly() {
            //  Season 1 (collapsed) / ep1 / ep2 / readme.txt at the root
            var rows = [dir(0, "S1"), file(1, 0), file(1, 1), file(0, 2)]
            compare(compute.shownRows(rows, shut(["S1"])), [0, 3],
                    "the folder stays, its files go, the sibling at root is untouched")
        }

        function test_siblingFolderIsUnaffected() {
            var rows = [dir(0, "A"), file(1, 0), dir(0, "B"), file(1, 1)]
            compare(compute.shownRows(rows, shut(["A"])), [0, 2, 3])
        }

        function test_nestedCollapseDoesNotReopenTheOuterFolder() {
            //  Show (collapsed) / Season 1 (collapsed) / ep1 / extra.nfo
            //  extra.nfo is depth 1: it ends Season 1's subtree but is still
            //  inside Show, so it must stay hidden.
            var rows = [dir(0, "Show"), dir(1, "Show/S1"), file(2, 0), file(1, 1)]
            compare(compute.shownRows(rows, shut(["Show", "Show/S1"])), [0])
        }

        function test_innerCollapseAloneHidesOnlyTheInnerFiles() {
            var rows = [dir(0, "Show"), dir(1, "Show/S1"), file(2, 0), file(1, 1)]
            compare(compute.shownRows(rows, shut(["Show/S1"])), [0, 1, 3])
        }

        function test_emptyListIsFine() {
            compare(compute.shownRows([], {}), [])
            compare(compute.filesUnder([], 0), [])
        }

        function test_folderOwnsEveryFileBelowIt() {
            var rows = [dir(0, "Show"), dir(1, "Show/S1"), file(2, 3), file(1, 1), file(0, 0)]
            compare(compute.filesUnder(rows, 0), [3, 1])
            compare(compute.filesUnder(rows, 1), [3])
        }

        function test_aFileOwnsItself() {
            var rows = [dir(0, "A"), file(1, 5)]
            compare(compute.filesUnder(rows, 1), [5])
        }
    }
}
