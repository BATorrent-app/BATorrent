// SPDX-License-Identifier: MIT
// Copyright (c) 2024-2026 Mateus Cruz
// See LICENSE file for details

// A film's torrents from one addon, in the addon's order and words. What the
// list should lead with is set up in the addon, not here: this only finds text.
import QtQuick
import QtQuick.Layouts
import "../theme"
import "../widgets"

ColumnLayout {
    id: list
    required property var sv
    required property var logic
    property var addon: null        // one of api.filmAddons
    property string find: ""

    readonly property var rows: addon && sv.api ? sv.api.filmAddonRows(addon.url) : []
    readonly property var shown: logic.withWords(rows, find)

    spacing: 0

    // The torrent of a row, where the page keeps them: its actions go by index.
    function at(hash) { return sv.api ? sv.api.indexOfHash(hash) : -1 }
    function act(name, hash) {
        var i = at(hash)
        if (i < 0) return
        if (name === "open") sv.openDetail(sv.results[i])
        else sv.api[name](i)
    }

    TFld {
        id: field
        Layout.fillWidth: true
        Layout.leftMargin: 8
        Layout.rightMargin: 8
        Layout.bottomMargin: 10
        visible: list.rows.length > 0
        icon: "qrc:/icons/search.svg"
        clearable: true
        placeholder: (i18n.language, i18n.t("find_in_list"))
        onTextChanged: list.find = text
    }
    Text {
        objectName: "leftOut"
        Layout.fillWidth: true
        Layout.leftMargin: 8
        Layout.rightMargin: 8
        Layout.bottomMargin: 10
        visible: list.rows.length > 0 && !!list.addon && list.addon.others > 0
        text: visible ? (i18n.language, i18n.t(list.addon.others === 1 ? "find_not_torrent_1" : "find_not_torrent"))
                            .arg(list.addon.others) : ""
        wrapMode: Text.WordWrap
        color: Theme.stageT4
        font.pixelSize: 12
        font.family: Theme.fontSans
    }
    Rectangle {
        Layout.fillWidth: true
        Layout.preferredHeight: 1
        Layout.leftMargin: 8
        Layout.rightMargin: 8
        color: Theme.stageHair
    }

    ListView {
        id: view
        objectName: "addonRows"
        Layout.fillWidth: true
        Layout.fillHeight: true
        clip: true
        spacing: 2
        topMargin: 6
        bottomMargin: 20
        boundsBehavior: Flickable.StopAtBounds
        model: list.shown
        WheelScroller { flick: view }

        Text {
            objectName: "nothing"
            anchors.horizontalCenter: parent.horizontalCenter
            y: 40
            width: parent.width - 48
            visible: view.count === 0
            horizontalAlignment: Text.AlignHCenter
            wrapMode: Text.WordWrap
            textFormat: Text.PlainText
            text: (i18n.language, list.logic.addonNotice(list.addon, list.rows.length, i18n.t))
            color: Theme.stageT4
            font.pixelSize: 13
            font.family: Theme.fontSans
        }

        delegate: AddonStreamRow {
            required property var modelData
            width: view.width
            label: modelData.label
            words: modelData.text
            added: list.sv.wasAdded({ coverHash: modelData.hash })
            onAddRequested: list.act("activateResult", modelData.hash)
            onWatchRequested: list.act("addAndWatch", modelData.hash)
            onOpenRequested: list.act("open", modelData.hash)
            onMenuRequested: { rowMenu.hash = modelData.hash; rowMenu.popup() }
        }
    }

    BatMenu {
        id: rowMenu
        property string hash
        implicitWidth: 200
        BatMenuItem { text: (i18n.language, i18n.t("find_add_watch")); onTriggered: list.act("addAndWatch", rowMenu.hash) }
        BatMenuItem { text: (i18n.language, i18n.t("find_only_add")); onTriggered: list.act("activateResult", rowMenu.hash) }
        BatMenuItem { text: (i18n.language, i18n.t("search_copy_magnet")); onTriggered: list.act("copyMagnet", rowMenu.hash) }
    }
}
