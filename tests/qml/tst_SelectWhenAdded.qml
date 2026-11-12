// SPDX-License-Identifier: MIT
// Qt Quick Test for SelectWhenAdded: "Add & choose files" selects the new
// torrent and opens its Files tab. The engine's list gets the torrent close
// to a second after the add (HighPriest #44); a single try at 400 ms found
// nothing and the Files tab was left on whatever was selected before.

import QtQuick
import QtTest
import "qrc:/src/qml/widgets"

Item {
    id: root

    // a torrent list that only has the new torrent after `lateMs`
    QtObject {
        id: fakeList
        property int lateMs: 900
        property double addedAt: 0
        property string selectedHash: ""
        function select(h) {
            if (Date.now() - addedAt < lateMs) return false
            selectedHash = h
            return true
        }
    }

    SelectWhenAdded {
        id: sel
        trySelect: function (h) { return fakeList.select(h) }
    }
    SignalSpy { id: spy; target: sel; signalName: "selected" }

    TestCase {
        name: "SelectWhenAdded"

        function init() {
            sel.stop()
            spy.clear()
            fakeList.selectedHash = ""
            fakeList.addedAt = Date.now()
        }

        function test_aTorrentThatArrivesLateIsStillSelected() {
            fakeList.lateMs = 900
            sel.begin("abc")
            spy.wait(3000)
            compare(fakeList.selectedHash, "abc")
            compare(spy.signalArguments[0][0], "abc")
            verify(!sel.running)
        }

        function test_itGivesUpOnATorrentThatNeverCame() {
            fakeList.lateMs = 1e9
            sel.maxTries = 3
            sel.begin("gone")
            tryCompare(sel, "running", false, 3000)
            compare(spy.count, 0)
            compare(fakeList.selectedHash, "")
            sel.maxTries = 25
        }
    }
}
