// SPDX-License-Identifier: MIT
// Fix cover left the menu of the one item that needs it: the film with no cover.

import QtQuick
import QtTest
import "qrc:/src/qml/views"

Item {
    id: root
    width: 800
    height: 900

    // stand-ins for the context properties the menu reads
    QtObject {
        id: session
        property string selectedHash: "abc"
        property string selectedPoster: ""
        property bool selectedPaused: false
        property bool selectedCompleted: false
        property bool selectedDataDone: true
        property bool selectedHasVideo: true
        property bool selectedHasArchives: false
        property bool selectedForceStart: false
        property bool selectedSuperSeeding: false
        property bool selectedDirect: false
        property string selectedCopyKind: "magnet"
        function selectedRows() { return [0] }
        function selectedCategory() { return "Movies" }
        function selectedIsGame() { return false }
        function selectedGameState() { return 0 }
        function selectedOnlyFinishedLinks() { return false }
        function selectedOnlyLinks() { return false }
        function selectedSequential() { return false }
        function selectedStopAfter() { return -1 }
        function selectedMaxSeedDays() { return -1 }
    }
    QtObject {
        id: hostStub
        property var presetCats: []
        function catLabel(c) { return c }
        function customCategories() { return [] }
    }
    QtObject { id: ctrlStub; property int selected: 0; property bool keyedRows: false }
    QtObject { id: dlg }

    LibraryContextMenu {
        id: menu
        host: hostStub
        controller: ctrlStub
        inputPrompt: dlg
        removeDialog: dlg
        setLocationDialog: dlg
        exportDialog: dlg
        diagnoseDialog: dlg
    }

    TestCase {
        name: "LibraryContextMenu"
        when: windowShown

        function rowOf(m, text) {
            for (var i = 0; i < m.count; ++i) {
                var it = m.itemAt(i)
                if (it && it.text === text) return it
            }
            return null
        }

        function test_fixCoverIsThereWithAndWithoutACover_data() {
            return [{ tag: "no cover", poster: "" }, { tag: "cover", poster: "C:/p.jpg" }]
        }
        function test_fixCoverIsThereWithAndWithoutACover(data) {
            session.selectedPoster = data.poster
            menu.popup(root, 10, 10)
            tryVerify(function() { return menu.opened })
            var fix = rowOf(menu, "ctx_fix_cover")
            verify(!!fix)
            verify(fix.visible)
            // only a cover that exists can be taken off
            var none = rowOf(fix.subMenu, "ctx_no_cover")
            verify(!!none)
            compare(none.shown, data.poster.length > 0)
            menu.close()
            tryVerify(function() { return !menu.visible })
        }
    }
}
