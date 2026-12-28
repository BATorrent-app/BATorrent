// SPDX-License-Identifier: MIT
// Copyright (c) 2024-2026 Mateus Cruz
// See LICENSE file for details

// Above a film's releases or an episode's: whose list this is. Each addon has
// its own; what they and the torrent sites have together is one more choice.
import QtQuick
import QtQuick.Layouts
import "../theme"
import "../widgets"

ColumnLayout {
    id: bar
    required property var sv
    required property var logic
    property bool offered: true         // a game has no addons
    readonly property var addonList: offered && sv.api && sv.api.filmAddons ? sv.api.filmAddons : []
    property var chosenAddon: null      // kept from episode to episode
    readonly property var addon: logic.pickAddon(addonList, chosenAddon)
    readonly property string work: sv.api ? (sv.api.workTitle || "") + (sv.api.workYear || "") : ""
    onWorkChanged: chosenAddon = null
    readonly property var addonsApi: typeof addons !== "undefined" ? addons : null

    spacing: 0

    component StageBtn: Rectangle {
        id: sb
        property string text
        property string icon
        signal clicked()
        Layout.preferredHeight: 34
        Layout.preferredWidth: text.length > 0 ? sbTxt.implicitWidth + 24 : 34
        radius: Theme.rad(4)
        color: Qt.rgba(1, 1, 1, 0.08)
        border.width: 1
        border.color: sbMa.containsMouse ? Theme.stageGhost : Theme.stageEdge
        Text {
            id: sbTxt
            anchors.centerIn: parent
            text: sb.text
            color: Theme.stageT1
            font.pixelSize: 13
            font.weight: Font.Medium
            font.family: Theme.fontSans
        }
        IconImg { anchors.centerIn: parent; visible: sb.icon.length > 0; src: sb.icon; tint: Theme.stageT2; s: 14 }
        MouseArea { id: sbMa; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: sb.clicked() }
    }

    RowLayout {
        Layout.fillWidth: true
        Layout.leftMargin: 8
        Layout.rightMargin: 8
        Layout.bottomMargin: 10
        visible: bar.addonList.length > 0
        spacing: 8
        StageSelect {
            objectName: "addonPicker"
            Layout.fillWidth: true
            Layout.minimumWidth: 0
            implicitHeight: 34
            fontSize: 14
            options: bar.addonList.map(function (a) {
                return { value: a.url, label: a.count > 0 ? a.name + "  ·  " + a.count : a.name }
            }).concat([{ value: "all", label: (i18n.language, i18n.t("find_all_sources")) }])
            value: bar.addon ? bar.addon.url : "all"
            onPicked: function (v) {
                var a = bar.addonList.filter(function (x) { return x.url === v })[0]
                bar.chosenAddon = { url: v, name: a ? a.name : "" }
            }
        }
        StageBtn {
            objectName: "openAddons"
            text: (i18n.language, i18n.t("addon_heading"))
            onClicked: bar.sv.addonsRequested()
        }
        StageBtn {
            id: more
            visible: bar.addon !== null && bar.addonsApi !== null
            icon: "qrc:/icons/ellipsis.svg"
            onClicked: addonMenu.popup(more, 0, more.height + 4)
        }
    }
    AddonMenu {
        id: addonMenu
        api: bar.addonsApi
        url: bar.addon ? bar.addon.url : ""
        first: bar.addonList.length > 0 && bar.addonList[0].url === url
        onAllRequested: bar.sv.showAdvanced = true
    }
    AddonConfigBar {
        Layout.fillWidth: true
        Layout.leftMargin: 8
        Layout.rightMargin: 8
        Layout.bottomMargin: visible ? 10 : 0
        visible: bar.addonList.length > 0 && !!api && (api.configuring || "").length > 0
        api: bar.addonsApi
        onStage: true
    }
}
