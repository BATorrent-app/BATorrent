// SPDX-License-Identifier: MIT
// What's new: the whole of a release (the letter, the lead, the items, the
// fixes) speaks the app's language. The 5.0 letter showed in English inside a
// Portuguese window.
// (The i18n stub hands back keys, so a translated string comes back as its key.)

import QtQuick
import QtTest
import "qrc:/src/qml/dialogs"

Item {
    id: root
    width: 1000
    height: 800

    // The dialog finds this i18n before main.cpp's stub: same keys back, and
    // a line as long as a test asks for.
    property string longLine: ""
    readonly property var i18n: QtObject {
        property string language: "en"
        property string localeName: "en_US"
        function t(k) { return k === "wn_feedback" && root.longLine.length > 0 ? root.longLine : k }
    }

    Component {
        id: dlgComp
        WhatsNewDialog {}
    }

    TestCase {
        name: "WhatsNewDialog"
        when: windowShown

        function test_theLetterAndTheNewsAreTranslated() {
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
            var paras = r.note.split("<br><br>")
            compare(paras.length, 4)
            for (var k = 0; k < paras.length; k++) verify(isKey(paras[k]), paras[k])
        }

        // Polish and Turkish pushed the letter's column under the other one.
        function test_aLongFeedbackLineWraps() {
            root.longLine = "word ".repeat(30)
            var d = createTemporaryObject(dlgComp, root)
            d.open()
            var line = null
            tryVerify(function () { line = findChild(d.card, "feedbackLine"); return !!line && line.width > 0 })
            compare(line.text, root.longLine)
            tryVerify(function () { return line.width <= d.card.width * 0.4 }, 2000, "wide as " + line.width)
            verify(line.lineCount > 1)
            root.longLine = ""
        }
    }
}
