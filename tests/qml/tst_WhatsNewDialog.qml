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
    width: 1100   // room for the whole card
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

        // Broken after the question, the answer was laid out but never drawn.
        function test_theFeedbackLineShowsBothSentences() {
            root.longLine = "Found a bug? I read everything."
            var d = opened()
            var line = findChild(d.card, "feedbackLine")
            compare(line.text, "Found a bug?\nI read everything.")
            compare(line.lineCount, 2)
            verify(line.contentHeight >= line.implicitHeight - 1, line.contentHeight + " of " + line.implicitHeight)
            root.longLine = ""
        }

        function opened() {
            var d = createTemporaryObject(dlgComp, root)
            // the test build has no version: show 5.0, pictures and all
            d.contentVersion = "5.0"
            d.open()
            tryCompare(d, "anim", 1)
            tryVerify(function () { return !!findChild(d.card, "newsItem5") })
            waitForRendering(d.card)
            return d
        }
        function box(d, name) {
            var o = findChild(d.card, name)
            verify(!!o, name)
            var p = o.mapToItem(d.card, 0, 0)
            return { x: p.x, y: p.y, right: p.x + o.width, bottom: p.y + o.height, o: o }
        }

        // The window was off by 6, 8 and 12 px: each block had a margin of its
        // own, and the two footers stood at different heights.
        function test_everythingStandsOnTheSameMargins() {
            var d = opened()
            var w = d.card.width, m = d.margin
            var left = d.letterWidth + m

            compare(box(d, "feedbackLine").x, m)
            compare(box(d, "signature").x, m)
            compare(box(d, "tellMe").right, d.letterWidth - m)

            compare(box(d, "newsTitle").x, left)
            compare(box(d, "leadTitle").x, left)
            compare(box(d, "themeTile0").x, left)
            compare(box(d, "newsItem0").x, left)
            compare(box(d, "fixes").x, left)
            compare(box(d, "fullNotes").x + 14, left)   // its text, not its hover box

            compare(box(d, "gotIt").right, w - m)
            compare(box(d, "newsItem0").right, w - m)
            compare(box(d, "tryThemes").right, w - m)
            var cross = box(d, "closeBtn")
            fuzzyCompare(cross.right - cross.o.inkInset, w - m, 0.5)
        }

        // Linux measures text in fractions of a pixel, and the layout gives a
        // button whole ones: it ended 0.8 px short of the margin there.
        function test_aFractionalLabelStillEndsOnTheMargin() {
            var d = opened()
            var got = findChild(d.card, "gotIt"), tell = findChild(d.card, "tellMe")
            for (var f of [0.17, 0.5, 0.83]) {
                got.implicitWidth = 97 + f
                tell.implicitWidth = 120 + f
                waitForRendering(d.card)
                compare(box(d, "gotIt").right, d.card.width - d.margin, "label " + f)
                compare(box(d, "tellMe").right, d.letterWidth - d.margin, "label " + f)
            }
        }

        // The date ran past the letter's column.
        function test_aSmallWindowKeepsTheMargins() {
            root.width = 900
            var d = opened()
            verify(d.card.width < 800)
            verify(box(d, "releaseDate").right <= d.letterWidth - d.margin, "date to " + box(d, "releaseDate").right)
            compare(box(d, "signature").right, d.letterWidth - d.margin)
            compare(box(d, "tryThemes").right, Math.floor(d.card.width) - d.margin)
            root.width = 1100
        }

        function test_oneFooterUnderBothColumns() {
            var d = opened()
            var line = box(d, "footerLine")
            compare(line.x, 0)
            compare(line.o.width, d.card.width)
            var mid = function (n) { var b = box(d, n); return (b.y + b.bottom) / 2 }
            fuzzyCompare(mid("tellMe"), mid("gotIt"), 0.6)
            fuzzyCompare(mid("fullNotes"), mid("gotIt"), 0.6)
        }

        // The items' text starts where the second theme does, with a picture or not.
        function test_theItemsKeepOneTextColumn() {
            var d = opened()
            var col = box(d, "themeTile1").x
            for (var i = 0; i < d.items.length; i++) {
                var t = findChild(findChild(d.card, "newsItem" + i), "itemText")
                compare(t.mapToItem(d.card, 0, 0).x, col, "item " + i)
            }
        }

        // The button sits among the themes, so that is where it leads.
        function test_tryItLeadsToTheThemes() {
            var d = opened()
            compare(d.lead.themes.length, 7)
            var asked = createTemporaryObject(spyComp, root, { target: d, signalName: "actionRequested" })
            findChild(d.card, "tryThemes").clicked()
            compare(asked.count, 1)
            compare(asked.signalArguments[0][0], "themes")
        }
    }

    Component { id: spyComp; SignalSpy {} }
}
