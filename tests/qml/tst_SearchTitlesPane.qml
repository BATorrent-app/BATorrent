// SPDX-License-Identifier: MIT
// Find's titles: the best match as a banner, the next ones as tiles. A click
// did nothing: the pane looked the clicked item up in the results by identity,
// and in the app the results are the engine's list turned into JS anew on every
// read, so the item clicked is never the same object. The stub's list here is a
// fixed array, so the cases below click with copies, as the app does.

import QtQuick
import QtQuick.Layouts
import QtTest
import "qrc:/src/qml/views"
import "qrc:/src/qml/widgets"

Item {
    id: root
    width: 1400
    height: 700

    QtObject {
        id: apiStub
        property bool searching: false
        property string activeQuery: "harry potter"
        property string statusText: ""
        property string failure: ""
        property bool online: true
        property int activated: -1
        signal sourceSummary(string title, int count, real bestSize, int maxSeeds)
        function activateResult(i) { activated = i }
        property int wentRaw: 0
        property bool canGoBack: false
        property var categories: []
        property var sources: []
        property string workType: ""
        function searchRaw() { wentRaw++ }
        function summarizeSources(name) {}
    }
    QtObject {
        id: svStub
        property var api: apiStub
        property bool isTitles: true
        property bool browse: false
        property bool visible: true
        property string typeFilter: "all"
        property var owned: null
        property var results: [
            { name: "Harry Potter", type: "series", year: "2026" },
            { name: "Harry Potter and the Philosopher's Stone", type: "movie", year: "2001", rating: 7.9 },
            { name: "Harry Potter and the Chamber of Secrets", type: "movie", year: "2002", rating: 7.7 },
            { name: "Harry Potter and the Prisoner of Azkaban", type: "movie", year: "2004", rating: 8.0 }
        ]
        function typeLabel(t) { return t }
        function runSearch() {}
        function openTitle() {}
        function backTo() {}
        signal addMagnetRequested(string m)
    }

    // what the search bar and the footer read besides
    QtObject {
        id: barStub
        property var api: apiStub
        property var results: svStub.results
        property bool isTitles: true
        property bool titlePicked: false
        property bool browse: false
        property bool isLegacy: false
        property bool docked: true
        property bool catalogAvailable: true
        property bool isFlatList: false
        property string typeFilter: "all"
        property var pageRows: null
        property int wontFit: 0
        property real saveFree: -1
        property string saveDiskName: ""
        function queryEdited(t) {}
        function commitSearch() {}
        function fmtSize(b) { return "" }
    }
    Component { id: barComp; ColumnLayout { width: 1200; FindBar { sv: barStub } } }
    Component { id: footComp; ColumnLayout { width: 1200; SearchResultsFooter { sv: barStub } } }

    Component {
        id: paneComp
        SearchTitlesPane { anchors.fill: parent; sv: svStub }
    }

    TestCase {
        name: "SearchTitlesPane"
        when: windowShown
        property var fixed: null
        function initTestCase() { fixed = svStub.results }
        function cleanup() { svStub.results = fixed; svStub.typeFilter = "all"; apiStub.searching = false; root.height = 700 }

        function tiles(item, out) {
            out = out || []
            for (var i = 0; i < item.children.length; i++) {
                var c = item.children[i]
                if (c.hasOwnProperty("artH") && c.hasOwnProperty("typeLabel") && !c.hasOwnProperty("primaryLabel")) out.push(c)
                tiles(c, out)
            }
            return out
        }

        function copy(o) { return JSON.parse(JSON.stringify(o)) }

        function test_aCopyOfAnItemStillOpensIt() {
            apiStub.activated = -1
            var pane = createTemporaryObject(paneComp, root)
            pane.activate(copy(svStub.results[2]))
            compare(apiStub.activated, 2)
            pane.activate(copy(svStub.results[0]))   // the banner's
            compare(apiStub.activated, 0)
            apiStub.activated = -1
            pane.activate({ name: "Not in the list", type: "movie", year: "1999" })
            compare(apiStub.activated, -1)
        }

        function test_aTileOpensItsTitle() {
            apiStub.activated = -1
            var pane = createTemporaryObject(paneComp, root)
            var t = []
            tryVerify(function () { t = tiles(pane); return t.length >= 2 })
            t[1].activated()   // the second tile: the Chamber of Secrets, results[2]
            compare(apiStub.activated, 2)
            t[0].activated()
            compare(apiStub.activated, 1)
        }

        // "batman" found 38 titles and showed 6: one row, under a heading that
        // said "6 titles", with half the page empty below it.
        function test_everyResultIsThere() {
            var many = []
            for (var i = 0; i < 60; i++) many.push({ name: "Batman " + i, type: "movie", year: String(1950 + i) })
            svStub.results = many
            var pane = createTemporaryObject(paneComp, root)
            var t = []
            tryVerify(function () { t = tiles(pane); return t.length > 12 })
            verify(t.length < 59, "tiles far below the fold wait their turn: " + t.length)

            var flick = findChild(pane, "titlesFlick")
            tryVerify(function () { return flick.contentHeight > flick.height })
            var seen = {}
            for (var y = 0; y <= flick.contentHeight; y += 200) {
                flick.contentY = Math.min(y, flick.contentHeight - flick.height)
                wait(0)
                tiles(pane).forEach(function (x) { seen[x.item.name] = true })
            }
            compare(Object.keys(seen).length, 59)   // all but the banner's
        }

        function some(n) {
            var a = []
            for (var i = 0; i < n; i++) a.push({ name: "Film " + i, type: "movie", year: String(1950 + i), overview: "What it is about." })
            return a
        }

        // One result, a handful or dozens: the best one always spans the page.
        function test_theBestSpansThePage_data() {
            return [{ tag: "1", n: 1 }, { tag: "2", n: 2 }, { tag: "6", n: 6 }, { tag: "60", n: 60 }]
        }
        function test_theBestSpansThePage(d) {
            svStub.results = some(d.n)
            var pane = createTemporaryObject(paneComp, root)
            var hero = findChild(pane, "hero"), flick = findChild(pane, "titlesFlick")
            tryVerify(function () { return hero.width > 1300 })
            if (d.n === 1) {
                // alone it fills the page, and nothing scrolls
                verify(hero.height > flick.height * 0.85, hero.height)
                verify(flick.contentHeight <= flick.height, flick.contentHeight + " in " + flick.height)
            } else {
                tryVerify(function () { return tiles(pane).length > 0 })
                var t = tiles(pane)[0]
                tryVerify(function () { return t.mapToItem(flick, 0, 0).y >= hero.y + hero.height })
                var y = t.mapToItem(flick, 0, 0).y
                verify(y + t.height * 0.6 < flick.height, "the first row shows without scrolling: " + y)
                compare(t.height, t.artH)      // its facts are on the art
            }
        }

        // 640 px is the shortest window: the banner's text still fits in it.
        function test_theBestFitsAShortWindow() {
            svStub.results = some(6)
            root.height = 460
            var pane = createTemporaryObject(paneComp, root)
            var hero = findChild(pane, "hero")
            tryVerify(function () { return hero.height >= 340 && hero.height < 400 })
            var banner = hero.children.filter(function (c) { return c.hasOwnProperty("textBlock") })[0]
            wait(0)
            verify(banner.textBlock.y >= 0, "text starts above the banner: " + banner.textBlock.y)
            root.height = 700
            tryVerify(function () { return hero.height > 400 })
            compare(banner.body, "What it is about.")
            wait(0)
            verify(banner.textBlock.y >= 0, "text starts above the banner: " + banner.textBlock.y)
        }

        // The art can be white: behind the whole width of the text it is dark.
        function test_theTextStandsOnDark() {
            svStub.results = some(6)
            root.width = 1200
            var pane = createTemporaryObject(paneComp, root)
            var hero = findChild(pane, "hero")
            var banner = hero.children.filter(function (c) { return c.hasOwnProperty("textBlock") })[0]
            tryVerify(function () { return hero.width < 1200 && hero.width > 1000 })
            verify(banner.textShade >= 0.7)
            compare(banner.textEnd, (banner.textBlock.x + banner.textBlock.width) / banner.width)
            root.width = 1400
        }

        function test_aPosterIsShownWhole() {
            svStub.results = [{ name: "A", type: "movie", year: "2001", poster: "qrc:/icons/search.svg" }]
            var pane = createTemporaryObject(paneComp, root)
            var p = findChild(pane, "wholePoster")
            verify(p.visible && p.width < p.height)
            svStub.results = [{ name: "A", type: "movie", year: "2001", poster: "qrc:/icons/search.svg", backdrop: "qrc:/icons/search.svg" }]
            verify(!p.visible)
        }

        function named(item, name, out) {
            out = out || []
            for (var i = 0; i < item.children.length; i++) {
                if (item.children[i].objectName === name) out.push(item.children[i])
                named(item.children[i], name, out)
            }
            return out
        }
        function test_theChipsCountWhatWasFound() {
            var bar = createTemporaryObject(barComp, root)
            var c = named(bar, "pillCount")
            compare(c.map(function (t) { return t.text }), ["4", "3", "1", "0"])   // all, films, series, games
            apiStub.searching = true
            verify(!c[0].visible)
            apiStub.searching = false
        }
        function test_theFooterSearchesTheSites() {
            var foot = createTemporaryObject(footComp, root)
            var b = named(foot, "searchSites")
            compare(b.length, 1)
            verify(b[0].visible)
            apiStub.wentRaw = 0
            b[0].clicked()
            compare(apiStub.wentRaw, 1)
        }

        function test_aFilteredTileOpensItsTitleToo() {
            apiStub.activated = -1
            svStub.typeFilter = "movie"
            var pane = createTemporaryObject(paneComp, root)
            var t = []
            // the best of the films is the banner; the tiles are the rest
            tryVerify(function () { t = tiles(pane); return t.length === 2 })
            t[1].activated()   // the Prisoner of Azkaban, results[3]
            compare(apiStub.activated, 3)
            svStub.typeFilter = "all"
        }
    }
}
