// SPDX-License-Identifier: MIT
// PlayerWindow tells the session when a film is on, so work nobody can see
// waits for it to stop.

import QtQuick
import QtTest
import "qrc:/src/qml/player"

Item {
    id: root
    width: 400
    height: 300

    QtObject {
        id: session
        property bool filmPlaying: false
    }

    Component { id: winComp; PlayerWindow { visible: false } }

    TestCase {
        name: "PlayerWindow"
        when: windowShown

        function test_aHiddenWindowPlaysNothing() {
            var w = createTemporaryObject(winComp, root)
            verify(!!w)
            verify(!w.filmPlaying)
            session.filmPlaying = true
            w.filmPlayingChanged()
            verify(!session.filmPlaying)
        }
    }
}
