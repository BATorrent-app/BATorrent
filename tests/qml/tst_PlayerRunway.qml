// SPDX-License-Identifier: MIT
// PlayerRunway: how much of the file is here is asked every second, and the
// window waits for the answer. Once all of it is on disk the asking stops.

import QtQuick
import QtTest
import "qrc:/src/qml/player"

Item {
    id: root
    width: 400
    height: 300

    QtObject {
        id: session
        property int asked: 0
        property real part: 1
        function streamFileStats(hash, file, from) {
            asked++
            return { totalBytes: 1000, downloadedBytes: 1000 * part, progress: part, buffered: part,
                     bufferedFrom: from, bufferedTo: part }
        }
    }
    QtObject {
        id: mockPlayer
        property real duration: 100000
        property real position: 50000
        property int playbackState: 1
    }

    Component {
        id: runwayComp
        PlayerRunway { mediaPlayer: mockPlayer; infoHash: "h"; fileIndex: 1; windowVisible: true }
    }

    TestCase {
        name: "PlayerRunway"
        when: windowShown

        function init() { session.asked = 0; session.part = 1 }

        function test_aWholeFileIsAskedAboutOnce() {
            var r = createTemporaryObject(runwayComp, root)
            wait(2300)
            compare(session.asked, 1)
            verify(!r.stillDownloading)
            compare(r.bufferedFrom, 0)
            compare(r.bufferedTo, 1)
            r.fileIndex = 2          // the next episode is another file
            tryVerify(function () { return session.asked === 2 }, 1500)
        }

        function test_aFileStillArrivingKeepsBeingAsked() {
            session.part = 0.6
            var r = createTemporaryObject(runwayComp, root)
            tryVerify(function () { return session.asked >= 3 }, 3500)
            verify(r.stillDownloading)
            session.part = 1
            tryVerify(function () { return r.complete }, 1500)
        }
    }
}
