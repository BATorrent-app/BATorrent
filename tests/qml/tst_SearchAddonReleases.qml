// SPDX-License-Identifier: MIT
// A film's torrents from one addon: its order and its words, whatever way it
// writes them, and the same configuration steps for every addon.

import QtQuick
import QtTest
import "qrc:/src/qml/views"
import "qrc:/src/qml/widgets"

Item {
    id: root
    width: 520
    height: 700

    FindTitleLogic { id: logicStub }

    QtObject {
        id: apiStub
        property var calls: []
        // three addons, three ways of writing the same things
        property var lists: ({
            a: [ { hash: "h1", label: "1080p", text: "Os Vingadores 1080p Dublado\nseeds 105 / 2.46 GB / BluDV" },
                 { hash: "h2", label: "4k", text: "The.Avengers.2160p\n3 / 40 GB / Site" } ],
            b: [ { hash: "h2", label: "[P2P] B 2160p", text: "file The Avengers.mkv\n51 GiB 12 seeders\nEN PT" } ],
            c: [ { hash: "h9", label: "", text: "DUBLADO MKV" } ] })
        function filmAddonRows(url) { return lists[url] || [] }
        function indexOfHash(h) { return ["h1", "h2"].indexOf(h) }
        function activateResult(i) { calls.push("add" + i) }
        function addAndWatch(i) { calls.push("watch" + i) }
        function copyMagnet(i) { calls.push("copy" + i) }
    }
    QtObject {
        id: svStub
        property var api: apiStub
        property var results: [{ _idx: 0 }, { _idx: 1 }]
        property var opened: null
        function wasAdded(r) { return r.coverHash === "h2" }
        function openDetail(r) { opened = r }
    }
    QtObject {
        id: addonsStub
        property string configuring: ""
        property string configuringName: "A"
        property bool configReady: false
        property string configError: ""
        property int used: 0
        function useCopiedLink() { used++ }
        function dropConfig() { configuring = "" }
    }

    Component { id: comp; SearchAddonReleases { anchors.fill: parent; sv: svStub; logic: logicStub } }
    Component { id: stripComp; StageCollection { width: 500; label: "All of it"; items: [{ title: "One", type: "movie" }, { title: "Two & a half", type: "movie" }] } }
    Component { id: barComp; AddonConfigBar { width: 500; api: addonsStub; onStage: true } }

    TestCase {
        name: "SearchAddonReleases"
        when: windowShown

        function a(url, more) {
            var o = { url: url, name: url.toUpperCase(), state: "done", count: 1, others: 0, says: "" }
            for (var k in more || {}) o[k] = more[k]
            return o
        }
        function make(addon) {
            var l = createTemporaryObject(comp, root, { addon: addon })
            waitForRendering(l)
            return l
        }
        function rowsOf(l) {
            var v = findChild(l, "addonRows"), out = []
            for (var i = 0; i < v.count; i++) out.push(v.itemAtIndex(i))
            return out
        }

        function test_everyWordOfTheAddon() {
            var r = rowsOf(make(a("a")))
            compare(r.length, 2)
            compare(findChild(r[0], "head").mapToItem(root, 0, 0).x, findChild(r[1], "head").mapToItem(root, 0, 0).x)
            compare(findChild(r[0], "head").text, "Os Vingadores 1080p Dublado")
            compare(findChild(r[0], "quality").text, "1080p")
            compare(findChild(r[0], "more").text, "seeds 105 / 2.46 GB / BluDV")   // no shape known: said as it is
            r = rowsOf(make(a("b")))
            compare(findChild(r[0], "quality").text, "4K")
            compare(findChild(r[0], "size").text, "51 GiB 12 seeders")
            compare(findChild(r[0], "more").text, "EN PT")
            r = rowsOf(make(a("c")))
            compare(findChild(r[0], "head").text, "DUBLADO MKV")
            verify(!findChild(r[0], "counts").visible)
            verify(!findChild(r[0], "more").visible)
        }
        function test_onlyAnAddonThatNeedsItOffersToBeSetUp() {
            verify(!findChild(make(a("a")), "setUp").visible)
            verify(!findChild(make(a("none")), "setUp").visible)       // it has nothing, which is not that
            var l = make(a("keyed", { count: 0, others: 1, says: "Set me up" })), url = ""
            l.configureRequested.connect(function (u) { url = u })
            verify(findChild(l, "setUp").visible)
            findChild(l, "setUp").clicked()
            compare(url, "keyed")
        }
        function test_aLongRowIsShortAndWholeOnHover() {
            var words = "A.Release.Name." + "x".repeat(200) + "\n" + "GB / PT / ".repeat(40)
            var lists = apiStub.lists
            apiStub.lists = { a: [{ hash: "h1", label: "", text: words }] }
            var r = rowsOf(make(a("a")))[0]
            verify(findChild(r, "head").lineCount <= 2)
            verify(findChild(r, "more").lineCount <= 2)
            compare(r.said.full, words.trim())
            apiStub.lists = lists
        }
        function test_theActionsReachTheTorrent() {
            var l = make(a("a"))
            apiStub.calls = []
            l.act("activateResult", "h2"); l.act("addAndWatch", "h1"); l.act("copyMagnet", "h2")
            compare(apiStub.calls, ["add1", "watch0", "copy1"])
            l.act("open", "h2")
            compare(svStub.opened._idx, 1)
            l.act("activateResult", "gone")   // not on the page: nothing, not the first row
            compare(apiStub.calls.length, 3)
        }
        // The same facts as Torrentio, Meteor and Comet write them.
        function test_picturesBecomeWords() {
            var t = function (k) { return k === "find_rel_seeds_1" ? "1 seed" : "%1 seeds" }, g = "\u2003"
            var r = logicStub.addonRow({ label: "4k DV | HDR", text:
                "A.Film.2160p\n\uD83D\uDC64 35 \uD83D\uDCBE 65.4 GB \u2699\uFE0F TorrentGalaxy\nMulti Audio / \uD83C\uDDEC\uD83C\uDDE7 / \uD83C\uDDF5\uD83C\uDDF9" }, t)
            compare(r.name, "A.Film.2160p")
            compare(r.facts, "4k DV | HDR" + g + "35 seeds" + g + "65.4 GB" + g + "TorrentGalaxy")
            compare(r.langs, "Multi Audio, GB, PT")
            r = logicStub.addonRow({ label: "[P2P] Meteor 2160p", text:
                "\uD83D\uDCC4 A Film.mkv\n\uD83D\uDCFA 2160p | remux\n\uD83D\uDCBE 51.00 GiB   \uD83D\uDC65 1 seeders   \u2699\uFE0F FraMeSToR" }, t)
            compare(r.name, "A Film.mkv")
            compare(r.facts, "[P2P] Meteor 2160p" + g + "2160p | remux" + g + "51.00 GiB" + g + "1 seeders" + g + "FraMeSToR")
            compare(r.langs, "")
            r = logicStub.addonRow({ label: "[TORRENT\uD83E\uDDF2] Comet 2160p", text:
                "\uD83D\uDCC4 A.mkv\n\uD83D\uDCF9 DV \u2022 HDR | \uD83D\uDD0A TrueHD\n\uD83D\uDC64 1 \uD83D\uDCBE 48.1 GB" }, t)
            compare(r.facts, "[TORRENT] Comet 2160p" + g + "DV \u2022 HDR" + g + "TrueHD" + g + "1 seed" + g + "48.1 GB")
            // nothing to replace, nothing changed
            compare(logicStub.plainWords("\u041C\u0441\u0442 / A [2012] caf\u00E9 5.1", t), "\u041C\u0441\u0442 / A [2012] caf\u00E9 5.1")
        }
        // What is compared down the list, out of three addons' ways of writing it.
        function test_theNumbersStandOut() {
            var t = function (k) { return k === "find_rel_seeds_1" ? "1 semente" : "%1 sementes" }, g = "\u2003"
            var r = logicStub.addonGlance({ label: "4k DV | HDR", text:
                "The.Avengers.2012.2160p.TrueHD.7.1-BEN\nAvengers/A.mkv\n\uD83D\uDC64 35 \uD83D\uDCBE 65.4 GB \u2699\uFE0F TorrentGalaxy\nMulti Audio / \uD83C\uDDEC\uD83C\uDDE7 / \uD83C\uDDF5\uD83C\uDDF9" }, "Torrentio", t)
            compare([r.quality, r.kind, r.seeds, r.seedsText, r.size], ["4K", "DV HDR", 35, "35 sementes", "65.4 GB"])
            compare(r.name, "The Avengers 2012 2160p TrueHD 7.1-BEN")
            compare(r.more, "TorrentGalaxy" + g + "Multi Audio, GB, PT")
            verify(r.full.indexOf("Avengers/A.mkv") > 0)
            r = logicStub.addonGlance({ label: "[P2P] Meteor 2160p", text:
                "\uD83D\uDCC4 A Film.mkv\n\uD83D\uDCFA 2160p | remux\n\uD83D\uDCBE 51.00 GiB   \uD83D\uDC65 1 seeders   \u2699\uFE0F FraMeSToR" }, "Meteor | X", t)
            compare([r.quality, r.kind, r.seeds, r.seedsText, r.size], ["4K", "", 1, "1 semente", "51.00 GiB"])
            compare([r.name, r.more], ["A Film", "remux" + g + "FraMeSToR"])
            compare(logicStub.addonGlance({ label: "", text: "The.A.2012.HDR.BDRip Ita 5.1-X" }, "M", t).name, "The A 2012 HDR BDRip Ita 5.1-X")
            r = logicStub.addonGlance({ label: "", text: "DUBLADO 5.1 MKV 1080P" }, "M", t)
            compare([r.quality, r.name, r.seeds, r.size, r.more], ["1080p", "DUBLADO 5.1 MKV 1080P", -1, "", ""])
        }
        function test_theCollectionIsReachableInAShortWindow() {
            var c = createTemporaryObject(stripComp, root)
            var got = []
            c.activated.connect(function (it) { got.push(it.title) })
            verify(findChild(c, "collectionTiles").visible)
            compare(findChild(c, "collectionTiles").count, 2)
            c.pictures = false
            verify(!findChild(c, "collectionTiles").visible)
            verify(findChild(c, "collectionNames").text.indexOf("Two &amp; a half") > 0)
            findChild(c, "collectionNames").linkActivated("1")
            compare(got, ["Two & a half"])
            c.items = []
            verify(!c.visible)
        }
        function test_whatAnEmptyListSays() {
            var t = function (k) { return k + (k === "addon_err_silent" ? " %1" : k === "find_addon_says" ? " %1 %2" : "") }
            compare(logicStub.addonNotice(a("z", { state: "asking" }), t), "search_searching2")
            compare(logicStub.addonNotice(a("z", { state: "failed" }), t), "addon_err_silent Z")
            compare(logicStub.addonNotice(a("z", { says: "set me up" }), t), "find_addon_says Z set me up")
            compare(logicStub.addonNotice(a("z"), t), "find_no_releases")
        }
        function test_whichAddonThePageOpensOn() {
            var none = a("none", { count: 0 }), down = a("down", { count: 0, state: "failed" })
            var slow = a("slow", { count: 0, state: "asking" }), good = a("good")
            compare(logicStub.pickAddon([none, down, good], null).url, "good")
            compare(logicStub.pickAddon([none, slow, good], null).url, "slow")
            compare(logicStub.pickAddon([none, down], null), null)
            compare(logicStub.pickAddon([good, none], { url: "none", name: "NONE" }).url, "none")
            compare(logicStub.pickAddon([good], { url: "all", name: "" }), null)
            // set up again: another link, the same addon
            compare(logicStub.pickAddon([good, a("none/x", { name: "NONE" })], { url: "none", name: "NONE" }).url, "none/x")
        }
        function test_theConfigurationBar() {
            addonsStub.configuring = ""
            var b = createTemporaryObject(barComp, root)
            verify(!b.visible)
            addonsStub.configuring = "a"
            verify(b.visible)
            compare(findChild(b, "configText").text, "addon_cfg_waiting")
            verify(!findChild(b, "useLink").visible)
            addonsStub.configReady = true
            verify(findChild(b, "useLink").visible)
            waitForRendering(b)
            mouseClick(findChild(b, "useLink"))
            compare(addonsStub.used, 1)
            addonsStub.configError = "no answer"
            compare(findChild(b, "configText").text, "no answer")
        }
    }
}
