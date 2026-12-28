// A film's page: the rest of its collection sits beside the art. It is asked
// for after the page opens, so it has to show up when it arrives late.
import QtQuick
import QtTest
import "qrc:/src/qml/views"
import "qrc:/src/qml/theme"

Item {
    id: root
    width: 1400; height: 860

    QtObject { id: i18n; property int language: 0; function t(k) { return k === "search_results_n" ? "%1 here" : k } }
    QtObject {
        id: apiStub
        property string workTitle: "A Film"
        property string workYear: "2012"
        property string workType: "movie"
        property string workOverview: ""
        property string workBackdrop: ""
        property string workPoster: ""
        property string workLogo: ""
        property string workMaker: ""
        property string workCollectionName: "All of it"
        property real workRating: 0
        property int workSeasonCount: 0
        property int workTmdbId: 0
        property var workStills: []
        property var workCast: []
        property var workGenres: []
        property var workCollection: []
        property var filmAddons: []
        property var silentSources: []
        property bool searching: false
        property bool sourcesSettled: true
        property string dubTag: ""
        property string statusText: "426 everywhere"
        property bool canGoBack: false
        property var opened: []
        function openTitle(it) { opened = opened.concat([it.title]) }
        function fetchWorkStills() {}
        function filmAddonRows(url) { return url === "a" ? [{ hash: "h1", label: "", text: "A", sizeBytes: 5 }, { hash: "h2", label: "", text: "B", sizeBytes: 1 }] : [] }
        function indexOfHash(h) { return -1 }
        function queryWordSets() { return [] }
        function relevanceMulti(a, b) { return 1 }
        function bestResultIndex() { return -1 }
        function isKnownGroup(g) { return false }
        function compareBuildVersions(a, b) { return 0 }
    }
    QtObject {
        id: svStub
        property var api: apiStub
        property var results: []
        property var qualityOptions: []
        property var addedHashes: ({})
        property var seasonTabs: []
        property var disco: null
        property real saveFree: -1
        property bool showAdvanced: false
        signal addonsRequested()
        function heroArt(a, b) { return a }
        function typeLabel(t) { return t }
        function canWatch(r) { return true }
        function wasAdded(r) { return false }
        function openDetail(r) {}
    }
    Component {
        id: footComp
        Item {
            id: host
            property var rows: null
            width: 900; height: 60
            SearchResultsFooter {
                anchors.fill: parent
                sv: QtObject {
                    property var api: apiStub
                    property var pageRows: host.rows
                    property var results: []
                    property bool browse: false
                    property bool isTitles: false
                    property bool isFlatList: false
                    property int wontFit: 0
                    property real saveFree: -1
                    property string saveDiskName: ""
                    function fmtSize(b) { return "" }
                }
            }
        }
    }
    Component { id: comp; SearchTitleStage { width: 1400; height: 860; sv: svStub } }

    TestCase {
        name: "SearchTitleStage"
        when: windowShown

        function init() { apiStub.workCollection = []; apiStub.workType = "movie" }

        function test_theCollectionShowsWhenItArrivesLate() {
            var p = createTemporaryObject(comp, root)
            var tiles = findChild(p, "collectionTiles")
            verify(tiles)
            verify(!tiles.visible)
            apiStub.workCollection = [{ title: "Two", type: "movie" }, { title: "Three", type: "movie" }]
            verify(tiles.visible)
            compare(tiles.count, 2)
            // and again after a film of none
            apiStub.workCollection = []
            verify(!tiles.visible)
            apiStub.workCollection = [{ title: "Two", type: "movie" }]
            verify(tiles.visible)
        }
        function test_theAddonsAreOneClickAway() {
            apiStub.filmAddons = [{ url: "a", name: "A", state: "done", count: 2, others: 0, says: "" }]
            var p = createTemporaryObject(comp, root), asked = 0
            var count = function () { asked++ }
            svStub.addonsRequested.connect(count)
            var btn = findChild(findChild(p, "releases"), "openAddons")
            verify(btn && btn.visible)
            btn.clicked()
            svStub.addonsRequested.disconnect(count)
            apiStub.filmAddons = []
            compare(asked, 1)
        }
        function test_theArtFillsThePageBehindThePanel() {
            var p = createTemporaryObject(comp, root)
            var art = findChild(p, "art"), sharp = findChild(p, "sharpArt")
            compare(art.width, p.width)
            compare(sharp.width, p.width)
            var back = findChild(p, "panelBack")
            compare(back.x + back.width, p.width)      // to every edge: no box
            compare(back.height, p.height)
            var stops = findChild(back, "shade").gradient.stops
            compare(stops[0].color.a, 0)               // and it starts from nothing
            fuzzyCompare(stops[4].color.a, p.panelVeil, 0.01)
            verify(back.x + stops[4].position * back.width <= findChild(p, "panelHost").x + 48)
            // the small copy first, the original over it; nobody else has one
            p.artUrl = "http://127.0.0.1:1/image.tmdb.org/t/p/w1280/a.jpg"
            compare(String(sharp.source), "http://127.0.0.1:1/image.tmdb.org/t/p/original/a.jpg")
            p.artUrl = "file:///nowhere/w1280/a.jpg"
            compare(String(sharp.source), "")
        }
        function test_theCollectionIsNeverCutToASliver() {
            var p = createTemporaryObject(comp, root)
            var tiles = findChild(p, "collectionTiles"), films = []
            apiStub.workOverview = "word ".repeat(200)
            for (var n = 1; n <= 9; n++) {
                films = films.concat([{ title: "Film " + n, type: "movie" }])
                apiStub.workCollection = films
                for (var w = 1200; w <= 1900; w += 100) {
                    p.width = w
                    var room = p.panelX - 96, all = n * 166 - 10
                    // the most whole ones that leave room for half of the next
                    var want = all <= room ? all : Math.floor((room - 78) / 166) * 166 + 78
                    tryCompare(tiles, "width", want, 1000, n + " films at " + w)
                    compare(findChild(p, "summary").width, 520)
                }
            }
        }
        function test_thePageCountsTheAddonItLists() {
            var p = createTemporaryObject(comp, root)
            compare(p.addonRows, null)
            apiStub.filmAddons = [{ url: "a", name: "A", state: "done", count: 2, others: 0, says: "" }]
            compare(p.addonRows.length, 2)
            var f = createTemporaryObject(footComp, root, { rows: p.addonRows })
            compare(findChild(f, "count").text, "2 here")
            f.rows = null
            compare(findChild(f, "count").text, "426 everywhere")
            apiStub.filmAddons = []
        }
        function test_aShortWindowKeepsTheNames() {
            var p = createTemporaryObject(comp, root)
            apiStub.workCollection = [{ title: "Two", type: "movie" }]
            p.height = 460
            verify(!findChild(p, "collectionTiles").visible)
            verify(findChild(p, "collectionNames").visible)
            findChild(p, "collectionNames").linkActivated("0")
            compare(apiStub.opened, ["Two"])
        }
    }
}
