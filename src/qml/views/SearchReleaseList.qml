// SPDX-License-Identifier: MIT
// Copyright (c) 2024-2026 Mateus Cruz
// See LICENSE file for details

// Releases on a title's stage: a film's, a game's, or one episode's sources,
// with the filters that decide between them.
import QtQuick
import QtQuick.Layouts
import "../theme"
import "../widgets"

ColumnLayout {
    id: list
    required property var sv
    required property var logic
    property var rows: []           // already narrowed to this title
    property string sortKey: "seeds"
    property bool isGame: false
    property bool forEpisode: false    // a season pack among one episode's sources says so
    property int season: -1            // the episode a watch is for, so a pack plays that file
    property int episode: -1

    property string quality: ""
    property bool hideCam: true
    property bool onlyDub: false
    property bool fits: false
    function reset() { quality = ""; hideCam = true; onlyDub = false; fits = false }

    // The language dubs are looked for in, "" when that is no question here.
    readonly property string dubTag: !isGame && sv.api ? (sv.api.dubTag || "") : ""

    spacing: 0

    readonly property var shown: logic.sortRows(
        logic.applyFilters(rows, { quality: quality, isGame: isGame, hideCam: hideCam, onlyDub: onlyDub,
                                   fits: fits, free: sv.saveFree }),
        sortKey, sv.api ? function (a, b) { return sv.api.compareBuildVersions(a, b) } : null, bestIdx, floor)
    readonly property real floor: isGame && sv.api
        ? sv.api.gameSizeFloor(rows.map(function (r) { return r.sizeBytes || 0 })) : 0
    // results is read so the pick follows a new batch of releases
    readonly property int bestIdx: sv.api && sv.results.length >= 0 ? sv.api.bestResultIndex() : -1

    function tr(k) { return i18n.t(k) }
    function knownGroup(g) { return !!sv.api && sv.api.isKnownGroup(g) }

    StageFilterBar {
        Layout.fillWidth: true
        Layout.leftMargin: 8
        Layout.rightMargin: 8
        Layout.bottomMargin: 10
        // A game's releases are told apart by who made them, not by a resolution:
        // a dozen names, so a menu and not a strip that runs out of the window.
        asMenu: list.isGame
        qualities: list.isGame
                   ? list.logic.groupCounts(list.rows, list.knownGroup, (i18n.language, i18n.t("find_group_unknown")))
                   : list.logic.qualityCounts(list.rows)
        quality: list.quality
        showCam: list.logic.hasCam(list.rows)
        hideCam: list.hideCam
        // on, it stays: a title with no dub would hide the switch that emptied its list
        showDub: list.dubTag.length > 0 && (list.onlyDub || list.logic.dubCount(list.rows).dub > 0)
        onlyDub: list.onlyDub
        dubLanguage: list.logic.langName(list.dubTag)
        showFits: list.sv.saveFree >= 0
        fits: list.fits
        onQualityPicked: function (v) { list.quality = v }
        onCamToggled: list.hideCam = !list.hideCam
        onDubToggled: list.onlyDub = !list.onlyDub
        onFitsToggled: list.fits = !list.fits
    }

    Text {
        objectName: "dubNotice"
        Layout.fillWidth: true
        Layout.leftMargin: 8
        Layout.rightMargin: 8
        Layout.bottomMargin: 10
        visible: text.length > 0
        text: (i18n.language, list.logic.dubNotice(list.rows, {
                  tag: list.dubTag, settled: !!list.sv.api && list.sv.api.sourcesSettled === true,
                  silent: list.sv.api ? list.sv.api.silentSources : [] }, list.tr))
        textFormat: Text.PlainText
        wrapMode: Text.WordWrap
        color: Theme.stageT2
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
        Layout.fillWidth: true
        Layout.fillHeight: true
        clip: true
        spacing: 4
        topMargin: 6
        bottomMargin: 20
        boundsBehavior: Flickable.StopAtBounds
        model: list.shown
        WheelScroller { flick: view }

        Text {
            anchors.horizontalCenter: parent.horizontalCenter
            y: 40
            visible: view.count === 0
            horizontalAlignment: Text.AlignHCenter
            text: list.sv.api && list.sv.api.searching
                  ? (i18n.language, i18n.t("search_searching2"))
                  : (i18n.language, i18n.t(list.rows.length > 0 ? "find_no_match" : "find_no_releases"))
            color: Theme.stageT4
            font.pixelSize: 13
            font.family: Theme.fontSans
            MouseArea {
                anchors.fill: parent
                enabled: list.rows.length > 0
                cursorShape: enabled ? Qt.PointingHandCursor : Qt.ArrowCursor
                onClicked: list.reset()
            }
        }

        delegate: list.isGame ? gameRow : releaseRow
    }

    Component {
        id: gameRow
        AddonStreamRow {
            required property var modelData
            width: ListView.view.width
            leadWidth: 96
            leadSize: 14
            said: (i18n.language, list.logic.gameGlance(modelData, {
                      best: modelData._idx === list.bestIdx, small: list.logic.tooSmall(modelData, list.floor) }, list.tr))
            added: list.sv.wasAdded(modelData)
            canWatch: false
            onAddRequested: if (list.sv.api) list.sv.api.activateResult(modelData._idx)
            onOpenRequested: list.sv.openDetail(modelData)
        }
    }
    Component {
        id: releaseRow
        StageReleaseRow {
            required property var modelData
            readonly property var dub: (i18n.language, list.logic.dubLabel(modelData, list.dubTag, list.tr))
            width: ListView.view.width
            dubText: dub && dub.tone !== "none" ? dub.text : ""
            dubTone: dub ? dub.tone : ""
            pill: list.logic.bigLabel(modelData, false)
            pillWidth: 56
            pillTone: list.logic.isCam(modelData) ? "cam" : (modelData.quality === "4K" ? "hi" : "")
            raw: modelData.name || ""
            meta: (i18n.language, (dub && dub.tone === "none" ? dub.text + "  ·  " : "")
                                  + list.logic.metaLine(modelData, list.tr, list.dubTag))
                  + (list.forEpisode && !((modelData.episode || 0) > 0)
                     ? "  ·  " + i18n.t("find_season_pack") : "")
                  + (list.forEpisode && modelData.inPack === true
                     ? "  ·  " + i18n.t("find_from_pack") : "")
            warnBadge: (modelData.trustWhy || "").length > 0
                       ? (i18n.language, i18n.t(modelData.trustWhy)) : ""
            best: modelData._idx === list.bestIdx
            sizeText: modelData.sizeStr || ""
            sizeWarn: list.sv.saveFree >= 0 && (modelData.sizeBytes || 0) > list.sv.saveFree
            seedsText: (i18n.language, list.logic.seedsText(modelData, list.tr))
            seeded: (modelData.seedsN || 0) > 0
            added: list.sv.wasAdded(modelData)
            canWatch: list.sv.canWatch(modelData)
            onAddRequested: if (list.sv.api) list.sv.api.activateResult(modelData._idx)
            onWatchRequested: {
                if (!list.sv.api) return
                if (list.forEpisode) list.sv.api.addAndWatchEpisode(modelData._idx, list.season, list.episode)
                else list.sv.api.addAndWatch(modelData._idx)
            }
            onOpenRequested: list.sv.openDetail(modelData)
        }
    }
}
