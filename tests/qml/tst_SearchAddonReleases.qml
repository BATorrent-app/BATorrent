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

        function test_everyLineAsTheAddonWroteIt() {
            var r = rowsOf(make(a("a")))
            compare(r.length, 2)
            compare(findChild(r[0], "head").text, "Os Vingadores 1080p Dublado")
            compare(findChild(r[0], "label").text, "1080p")
            compare(findChild(r[0], "rest").text, "seeds 105 / 2.46 GB / BluDV")
            r = rowsOf(make(a("b")))
            compare(findChild(r[0], "rest").text, "51 GiB 12 seeders\nEN PT")
            r = rowsOf(make(a("c")))
            compare(findChild(r[0], "head").text, "DUBLADO MKV")
            verify(!findChild(r[0], "rest").visible)
        }
        function test_aLongRowIsNotCut() {
            var words = "A.Release.Name." + "x".repeat(200) + "\n" + "GB / PT / ".repeat(40)
            var lists = apiStub.lists
            apiStub.lists = { a: [{ hash: "h1", label: "", text: words }] }
            var r = rowsOf(make(a("a")))[0]
            verify(!findChild(r, "head").truncated)
            verify(!findChild(r, "rest").truncated)
            verify(r.height >= findChild(r, "head").height + findChild(r, "rest").height)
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
        function test_wordsTyped() {
            var l = make(a("a"))
            l.find = "bludv  1080P"
            compare(l.shown.map(function (r) { return r.hash }), ["h1"])
            l.find = "nothing"
            compare(findChild(l, "nothing").text, "find_no_words")
        }
        function test_whatAnEmptyListSays() {
            var t = function (k) { return k + (k === "addon_err_silent" ? " %1" : k === "find_addon_says" ? " %1 %2" : "") }
            compare(logicStub.addonNotice(a("z", { state: "asking" }), 0, t), "search_searching2")
            compare(logicStub.addonNotice(a("z", { state: "failed" }), 0, t), "addon_err_silent Z")
            compare(logicStub.addonNotice(a("z", { says: "set me up" }), 0, t), "find_addon_says Z set me up")
            compare(logicStub.addonNotice(a("z"), 0, t), "find_no_releases")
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
