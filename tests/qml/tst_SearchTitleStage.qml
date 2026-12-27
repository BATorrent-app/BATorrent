// A film's page: the rest of its collection sits beside the art. It is asked
// for after the page opens, so it has to show up when it arrives late.
import QtQuick
import QtTest
import "qrc:/src/qml/views"
import "qrc:/src/qml/theme"

Item {
    id: root
    width: 1400; height: 860

    QtObject { id: i18n; property int language: 0; function t(k) { return k } }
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
        property var opened: []
        function openTitle(it) { opened = opened.concat([it.title]) }
        function fetchWorkStills() {}
        function filmAddonRows(url) { return [] }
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
        function test_theArtFillsThePageBehindThePanel() {
            var p = createTemporaryObject(comp, root)
            var art = findChild(p, "art"), sharp = findChild(p, "sharpArt")
            compare(art.width, p.width)
            compare(sharp.width, p.width)
            verify(p.panelVeil > 0.8 && p.panelVeil < 1)
            // the small copy first, the original over it; nobody else has one
            p.artUrl = "http://127.0.0.1:1/image.tmdb.org/t/p/w1280/a.jpg"
            compare(String(sharp.source), "http://127.0.0.1:1/image.tmdb.org/t/p/original/a.jpg")
            p.artUrl = "file:///nowhere/w1280/a.jpg"
            compare(String(sharp.source), "")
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
