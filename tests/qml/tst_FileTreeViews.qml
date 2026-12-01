// SPDX-License-Identifier: MIT
// Qt Quick Test for the two file trees — the Add download window's and the
// detail panel's Files tab: a folder folds away what is under it, and only that.

import QtQuick
import QtTest
import "qrc:/src/qml/widgets"
import "qrc:/src/qml/dialogs"

Item {
    id: root
    width: 600
    height: 400

    // bat/ { a.txt, sub/ { b.txt } }, as the bridge hands it over
    readonly property var rows: [
        { name: "bat", path: "bat", dir: true, depth: 0, fileIndex: -1, size: "300 B", sizeBytes: 0, progress: 0.5, priority: -1, files: 2, wanted: 1 },
        { name: "a.txt", path: "bat/a.txt", dir: false, depth: 1, fileIndex: 0, size: "100 B", sizeBytes: 100, progress: 1, priority: 4, files: 1, wanted: 1 },
        { name: "sub", path: "bat/sub", dir: true, depth: 1, fileIndex: -1, size: "200 B", sizeBytes: 0, progress: 0, priority: 0, files: 1, wanted: 0 },
        { name: "b.txt", path: "bat/sub/b.txt", dir: false, depth: 2, fileIndex: 1, size: "200 B", sizeBytes: 200, progress: 0, priority: 0, files: 1, wanted: 0 }
    ]

    QtObject {
        id: host
        property int selRev: 0
        property var sel: ({ 0: true, 1: true })
        function countOn(list) { var n = 0; for (var i = 0; i < list.length; ++i) if (sel[list[i]]) ++n; return n }
        function setFiles(list, v) { for (var i = 0; i < list.length; ++i) sel[list[i]] = v; selRev++ }
    }

    DetailFiles { id: detail; width: 600; height: 200; files: root.rows }
    AddFileTree { id: addTree; y: 200; width: 600; host: host; rows: root.rows }

    TestCase {
        name: "FileTreeViews"
        when: windowShown

        function test_filesTabShowsEveryRowUntilAFolderFolds() {
            compare(detail.shown, [0, 1, 2, 3])
            detail.toggleCollapsed("bat/sub")
            compare(detail.shown, [0, 1, 2])
            detail.toggleCollapsed("bat")
            compare(detail.shown, [0])
            detail.toggleCollapsed("bat")
            compare(detail.shown, [0, 1, 2], "reopening the outer folder keeps the inner one shut")
        }

        function test_mixedFolderReadsAsMixed() {
            compare(detail.priName(-1), "priority_mixed")
        }

        function test_addTreeFoldsAndShrinks() {
            compare(addTree.shown.length, 4)
            var tall = addTree.implicitHeight
            addTree.toggleCollapsed("bat")
            compare(addTree.shown, [0])
            verify(addTree.implicitHeight < tall)
        }

        function test_addTreeFolderOwnsItsFiles() {
            compare(addTree.under[0], [0, 1])
            compare(addTree.under[2], [1])
        }
    }
}
