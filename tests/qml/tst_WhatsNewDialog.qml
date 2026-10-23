// SPDX-License-Identifier: MIT
// What's new: the right-hand side of a release (the lead, the items, the
// fixes) speaks the app's language; the letter stays the one the developer
// wrote. The 5.0 news showed in English inside a Portuguese window.
// (The i18n stub hands back keys, so a translated string comes back as its key.)

import QtQuick
import QtTest
import "qrc:/src/qml/dialogs"

Item {
    id: root
    width: 1000
    height: 800

    Component {
        id: dlgComp
        WhatsNewDialog {}
    }

    TestCase {
        name: "WhatsNewDialog"
        when: windowShown

        function test_theNewsIsTranslatedAndTheLetterIsNot() {
            var d = createTemporaryObject(dlgComp, root)
            verify(!!d)
            var r = d.releaseContent["5.0"]
            verify(!!r)
            var isKey = function (s) { return /^wn50_[a-z0-9_]+$/.test(s) }
            verify(isKey(r.lead.title), r.lead.title)
            verify(isKey(r.lead.body), r.lead.body)
            verify(r.items.length > 0)
            for (var i = 0; i < r.items.length; i++) {
                verify(isKey(r.items[i].title), r.items[i].title)
                verify(isKey(r.items[i].body), r.items[i].body)
            }
            verify(r.fixes.length > 0)
            for (var j = 0; j < r.fixes.length; j++) verify(isKey(r.fixes[j]), r.fixes[j])
            // the letter is the developer's own words, in one language
            verify(!isKey(r.note))
            verify(r.note.indexOf("Mateus") >= 0)
        }
    }
}
