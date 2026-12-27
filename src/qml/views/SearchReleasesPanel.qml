// SPDX-License-Identifier: MIT
// Copyright (c) 2024-2026 Mateus Cruz
// See LICENSE file for details

// A film's or a game's releases, beside its art. A film's are ordered by who
// is sharing them; a game's by build, because the newest patch is the one
// worth having. A game also says up front whether the disk can take it.
import QtQuick
import QtQuick.Layouts
import "../theme"
import "../widgets"

ColumnLayout {
    id: panel
    required property var sv
    required property var logic
    property bool isGame: false

    spacing: 0

    component StageBtn: Rectangle {
        id: sb
        property string text
        property string icon
        signal clicked()
        Layout.preferredHeight: 34
        Layout.preferredWidth: text.length > 0 ? sbTxt.implicitWidth + 24 : 34
        radius: Theme.rad(4)
        color: Theme.stageField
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

    property string sortKey: isGame ? "newest" : "recommended"
    readonly property var rows: {
        if (!sv.api || !visible) return []   // a series' page has its own lists
        var api = sv.api
        var qsets = api.queryWordSets()
        return logic.onTitle(sv.results, function (n) { return api.relevanceMulti(n, qsets) })
    }
    readonly property var sortOptions: (isGame ? [{ value: "newest", label: (i18n.language, i18n.t("find_newest_first")) }]
                                               : [{ value: "recommended", label: (i18n.language, i18n.t("find_recommended_first")) }])
        .concat([{ value: "seeds", label: (i18n.language, i18n.t("find_most_seeded")) },
                 { value: "size_desc", label: (i18n.language, i18n.t("find_largest_first")) },
                 { value: "size_asc", label: (i18n.language, i18n.t("find_smallest_first")) }])
    // A film's addons, each with its own list; what they and the torrent sites
    // have together is one more choice, with the app's own order.
    readonly property var addonList: !isGame && sv.api && sv.api.filmAddons ? sv.api.filmAddons : []
    property var chosenAddon: null
    readonly property var addon: logic.pickAddon(addonList, chosenAddon)
    readonly property string work: sv.api ? (sv.api.workTitle || "") + (sv.api.workYear || "") : ""
    onWorkChanged: chosenAddon = null
    readonly property var addonsApi: typeof addons !== "undefined" ? addons : null

    // Size of the release the list leads with: the one most people will take.
    readonly property double need: list.shown.length > 0 ? (list.shown[0].sizeBytes || 0) : 0
    readonly property var volume: (typeof session !== "undefined" && session.diskVolumes
                                   && session.diskVolumes.length > 0) ? session.diskVolumes[0] : null

    StageHeading {
        Layout.fillWidth: true
        title: (i18n.language, i18n.t("find_releases"))
        linkText: (i18n.language, i18n.t("find_all_releases"))
        onLinkClicked: panel.sv.showAdvanced = true
        noteLead: StageSelect {
            visible: panel.addon === null
            bare: true
            options: panel.sortOptions
            value: panel.sortKey
            onPicked: function (v) { panel.sortKey = v }
        }
    }

    RowLayout {
        Layout.fillWidth: true
        Layout.leftMargin: 8
        Layout.rightMargin: 8
        Layout.bottomMargin: 10
        visible: panel.addonList.length > 0
        spacing: 8
        StageSelect {
            objectName: "addonPicker"
            Layout.fillWidth: true
            Layout.minimumWidth: 0
            implicitHeight: 34
            fontSize: 13
            options: panel.addonList.map(function (a) {
                return { value: a.url, label: a.count > 0 ? a.name + "  ·  " + a.count : a.name }
            }).concat([{ value: "all", label: (i18n.language, i18n.t("find_all_sources")) }])
            value: panel.addon ? panel.addon.url : "all"
            onPicked: function (v) {
                var a = panel.addonList.filter(function (x) { return x.url === v })[0]
                panel.chosenAddon = { url: v, name: a ? a.name : "" }
            }
        }
        StageBtn {
            id: setUp
            objectName: "setUpAddon"
            visible: panel.addon !== null && panel.addonsApi !== null
            text: (i18n.language, i18n.t("addon_configure_btn"))
            onClicked: panel.addonsApi.configure(panel.addon.url)
        }
        StageBtn {
            id: more
            visible: setUp.visible
            icon: "qrc:/icons/ellipsis.svg"
            onClicked: addonMenu.popup(more, 0, more.height + 4)
        }
    }
    AddonMenu {
        id: addonMenu
        api: panel.addonsApi
        url: panel.addon ? panel.addon.url : ""
        first: panel.addonList.length > 0 && panel.addonList[0].url === url
        onManageRequested: panel.sv.addonsRequested()
    }
    AddonConfigBar {
        Layout.fillWidth: true
        Layout.leftMargin: 8
        Layout.rightMargin: 8
        Layout.bottomMargin: visible ? 10 : 0
        visible: panel.addonList.length > 0 && !!api && (api.configuring || "").length > 0
        api: panel.addonsApi
        onStage: true
    }

    ColumnLayout {
        id: disk
        Layout.fillWidth: true
        Layout.leftMargin: 8
        Layout.rightMargin: 8
        Layout.bottomMargin: 16
        visible: panel.isGame && panel.need > 0 && panel.volume !== null
        spacing: 8
        readonly property bool fits: panel.volume ? panel.volume.freeBytes >= panel.need : true
        RowLayout {
            Layout.fillWidth: true
            Text {
                Layout.fillWidth: true
                text: (i18n.language, i18n.t("find_needs")).arg(list.shown.length > 0 ? list.shown[0].sizeStr : "")
                color: Theme.stageMuted
                font.pixelSize: 12; font.family: Theme.fontSans; font.features: Theme.tnum
            }
            Text {
                text: panel.volume ? (i18n.language, i18n.t("find_free_on"))
                                        .arg(panel.volume.free).arg(panel.volume.name) : ""
                color: disk.fits ? Theme.stageMuted : Theme.warn
                font.pixelSize: 12; font.family: Theme.fontSans; font.features: Theme.tnum
            }
        }
        Rectangle {
            Layout.fillWidth: true
            Layout.preferredHeight: 3
            radius: Theme.rad(2)
            color: Qt.rgba(1, 1, 1, 0.08)
            clip: true
            Rectangle {
                height: parent.height
                width: parent.width * panel.logic.fitFraction(
                           panel.need, panel.volume ? panel.volume.freeBytes : -1)
                color: disk.fits ? Theme.grn : Theme.warn
                Behavior on width { NumberAnimation { duration: Theme.durSlow; easing.type: Theme.easeOut } }
            }
        }
    }

    SearchAddonReleases {
        Layout.fillWidth: true
        Layout.fillHeight: true
        visible: panel.addon !== null
        sv: panel.sv
        logic: panel.logic
        addon: panel.addon
    }
    SearchReleaseList {
        id: list
        visible: panel.addon === null
        Layout.fillWidth: true
        Layout.fillHeight: true
        sv: panel.sv
        logic: panel.logic
        isGame: panel.isGame
        rows: panel.rows
        sortKey: panel.sortKey
    }

    // The rest of the film's TMDB collection, in release order: the next one
    // is a click away. Not there for a film of none.
    PosterShelf {
        Layout.fillWidth: true
        Layout.topMargin: 18
        // the shelf keeps the HUB's inset; here it lines up with "Releases"
        Layout.leftMargin: 8 - Theme.sp5
        Layout.rightMargin: 8 - Theme.sp5
        visible: !panel.isGame && items.length > 0
        landscape: true
        showSeeAll: false
        label: (i18n.language, panel.sv.api && panel.sv.api.workCollectionName.length > 0
                ? panel.sv.api.workCollectionName : i18n.t("find_same_collection"))
        items: panel.sv.api ? panel.sv.api.workCollection : []
        flickH: 100000   // always in view: it sits at the foot of a page that does not scroll
        onActivated: function (it) { if (panel.sv.api) panel.sv.api.openTitle(it) }
    }
}
