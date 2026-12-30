// SPDX-License-Identifier: MIT
// Copyright (c) 2024-2026 Mateus Cruz
// See LICENSE file for details

import QtQuick
import QtTest
import "qrc:/src/qml/views"

Item {
    id: root
    width: 1300
    height: 900

    QtObject {
        id: api
        property var calls: []
        property string configuring: ""
        property string configuringName: ""
        property bool configReady: false
        property string configError: ""
        property var installed: []
        property var suggested: []
        signal error(string message)
        function configure(u) { calls.push("configure " + u) }
        function setEnabled(i, v) {
            calls.push("enabled " + i + " " + v)
            var l = installed.slice()
            l[i] = Object.assign({}, l[i], { enabled: v })
            installed = l
        }
        function removeAddon(i) { calls.push("remove " + i) }
        function addAddon(u) { calls.push("add " + u) }
    }
    Component { id: comp; SettingsAddons { addonsApi: api; width: 840 } }
    Component { id: schemaComp; SettingsSchema {} }

    TestCase {
        name: "SettingsAddons"
        when: windowShown

        function init() {
            api.calls = []
            api.installed = ["off", "a", "b"].map(function (n) {
                return { name: n, description: "What it does", types: "movie", enabled: n !== "off", url: n }
            })
            api.suggested = [{ name: "have", url: "h", installed: true }, { name: "new", url: "n", installed: false }]
        }
        function cards(p) {
            var out = []
            for (var i = 0; i < 3; i++) out.push(findCard(p, i))
            return out
        }
        function findCard(p, i) {
            var grid = findChild(p, "addonCard").parent, n = 0
            for (var k = 0; k < grid.children.length; k++)
                if (grid.children[k].objectName === "addonCard" && n++ === i) return grid.children[k]
            return null
        }
        function names(p) { return cards(p).map(function (c) { return c.addon.name }).join(" ") }

        function test_theOnesInUseComeFirst() {
            var p = createTemporaryObject(comp, root)
            compare(names(p), "a b off")
            waitForRendering(p)
            compare(cards(p)[0].y, cards(p)[1].y)          // two to a row
            compare(cards(p)[0].width, cards(p)[1].width)
            verify(findChild(p, "fromLink").y > findChild(p, "installed").y)
            p.width = 500
            tryVerify(function () { return cards(p)[1].y > cards(p)[0].y })
        }
        // An addon's own description comes in one language; one the app knows has
        // a translated one, and any other keeps its author's.
        function test_anInstalledAddonIsDescribedInTheAppsLanguage() {
            api.installed = [
                { name: "a", descKey: "addon_sug_torrentio", description: "Provides torrent streams", types: "", enabled: true, url: "a" },
                { name: "b", descKey: "", description: "By a stranger", types: "", enabled: true, url: "b" }]
            var p = createTemporaryObject(comp, root)
            compare(findChild(findCard(p, 0), "about").text, "addon_sug_torrentio")
            compare(findChild(findCard(p, 1), "about").text, "By a stranger")
        }
        // The cards are not in the bridge's order, and its calls go by index.
        function test_aCardActsOnItsOwnAddonAndStaysPut() {
            var p = createTemporaryObject(comp, root)
            findChild(cards(p)[2], "power").toggled(true)
            compare(names(p), "a b off")
            compare(findChild(cards(p)[2], "power").on, true)
            findChild(cards(p)[0], "remove").clicked()
            findChild(cards(p)[1], "configure").clicked()
            compare(api.calls.join(", "), "enabled 0 true, remove 1, configure b")
        }
        function test_onlyWhatIsNotInstalledIsSuggested() {
            var p = createTemporaryObject(comp, root)
            compare(p.suggested.length, 1)
            compare(p.suggested[0].name, "new")
            api.suggested = []
            verify(!findChild(p, "suggested").visible)
        }
        // Main opens Settings at section 7 for them.
        function test_theSectionStartsWithThem() {
            var s = createTemporaryObject(schemaComp, root)
            compare(s.sections[7][1].type, "addons")
        }
    }
}
