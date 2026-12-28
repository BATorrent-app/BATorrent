// SPDX-License-Identifier: MIT
// Copyright (c) 2024-2026 Mateus Cruz
// See LICENSE file for details

// One episode's sources: each addon's own list, as on a film's page, or all of
// them together: its own releases first, then the season packs that hold it. Where they come from is said once at the top, with the person's
// language, and picks one source; "Only what fits" is the other filter.
// A ListView, so only the rows on screen exist: 160 rows with their icons,
// remade on every batch of results, made scrolling and loading stutter.
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "../theme"
import "../widgets"

ColumnLayout {
    id: src
    required property var sv
    required property var logic
    property var index
    property int season
    property int episode
    property int seasonEpisodes: 0     // how many the season has: a one-season pack holds them all
    property string title
    property string pref: "1080p"      // the preferred quality: offered first
    // your language before the rest, unless the setting says not to
    property bool myLangFirst: typeof settings === "undefined" || settings.getBool("preferNativeLang", true)
    signal backRequested()

    property bool onlyFits: false
    // kept from episode to episode, like the source: it is how a season is watched
    property bool onlyDub: false
    readonly property string dubTag: sv.api ? (sv.api.dubTag || "") : ""
    // one addon or indexer, "" for all; kept from episode to episode
    property string source: ""
    onEpisodeChanged: { onlyFits = false; list.contentY = list.originY }
    spacing: 0

    readonly property var rows: index ? logic.episodeReleases(index, episode, { pref: pref, myLang: myLangFirst }) : []
    readonly property var kept: {
        var k = logic.applyFilters(logic.fromSource(rows, source), { onlyDub: onlyDub })
        return onlyFits ? k.filter(function (r) { return logic.fitOf(r, sv.saveFree).fits }) : k
    }
    readonly property var own: kept.filter(function (r) { return (r.episode || 0) > 0 })
    readonly property var packs: kept.filter(function (r) { return !((r.episode || 0) > 0) })
    // results is read so the pick follows a new batch of releases
    readonly property int bestIdx: logic.recommendedIdx(own.concat(packs),
                                                        sv.api && sv.results.length >= 0 ? sv.api.bestResultIndex() : -1,
                                                        sv.saveFree, pref)

    // the list as it is drawn: each group's heading, then its releases
    readonly property var flat: {
        i18n.language
        var out = []
        if (own.length > 0) {
            out.push({ _hdr: true, label: i18n.t("find_rel_just_this"), count: String(own.length) })
            out = out.concat(own)
        }
        if (packs.length > 0) {
            out.push({ _hdr: true, label: i18n.t("find_rel_packs_with"),
                       count: i18n.t("find_rel_whole_season").arg(packs.length) })
            out = out.concat(packs)
        }
        return out
    }
    // A new batch of results keeps where you were in the list (a new model
    // would put it back at the top).
    onFlatChanged: {
        var y = list.contentY
        list.model = flat
        list.contentY = Math.max(list.originY, Math.min(y, list.originY + Math.max(0, list.contentHeight - list.height)))
    }
    Component.onCompleted: list.model = flat

    // "PT-BR", the tag the language line uses for the person's own language
    readonly property string myTag: {
        if (dubTag.length > 0) return dubTag
        var n = String(i18n.localeName || "")
        return n.length > 0 ? n.replace("_", "-").toUpperCase() : String(i18n.code || "").toUpperCase()
    }
    readonly property string myLangName: {
        var l = Qt.locale(i18n.localeName || "")
        var n = l.nativeLanguageName || ""
        n = n.length > 0 ? n.charAt(0).toUpperCase() + n.slice(1) : ""
        var t = String(i18n.localeName || "").split("_")[1] || ""
        return t.length > 0 ? n + " (" + t + ")" : n
    }
    // the source filter: "from 6 sources", then "only from Torrentio (53)"…
    readonly property var sourceOptions: {
        i18n.language
        var counts = logic.sourceCounts(rows)
        var out = []
        for (var i = 0; i < counts.length; i++) {
            var c = counts[i]
            if (c.value === "")
                out.push({ value: "", label: counts.length === 2
                           ? i18n.t("find_rel_all_from").arg(counts[1].value)
                           : i18n.t("find_rel_from_n").arg(counts.length - 1) })
            else
                out.push({ value: c.value, label: i18n.t("find_rel_only_from").arg(c.value) + " (" + c.count + ")" })
        }
        // a source picked on another episode that has nothing here still shows
        if (source.length > 0 && !out.some(function (o) { return o.value === source }))
            out.push({ value: source, label: i18n.t("find_rel_only_from").arg(source) + " (0)" })
        return out
    }

    // ---- header: back, the episode, where its releases come from, the filters ----
    RowLayout {
        Layout.fillWidth: true
        Layout.leftMargin: 8; Layout.rightMargin: 8; Layout.bottomMargin: 14
        spacing: 12
        Rectangle {
            Layout.preferredWidth: 32; Layout.preferredHeight: 32
            Layout.alignment: Qt.AlignTop
            radius: Theme.rad(6)
            color: backMa.containsMouse ? Theme.stageHover : "transparent"
            border.width: 1; border.color: Theme.stageEdge
            IconImg { anchors.centerIn: parent; src: "qrc:/icons/arrow-left.svg"; tint: Theme.stageT1; s: 14 }
            MouseArea { id: backMa; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: src.backRequested() }
        }
        ColumnLayout {
            Layout.fillWidth: true
            spacing: 3
            Text {
                Layout.fillWidth: true
                textFormat: Text.PlainText
                text: (i18n.language, i18n.t("search_season_abbr")).arg(src.season) + " "
                      + (i18n.language, i18n.t("search_episode_abbr")).arg(src.episode)
                      + (src.title.length > 0 ? " · " + src.title : "")
                color: Theme.stageT1
                font.pixelSize: 17; font.weight: Font.DemiBold; font.family: Theme.fontSans
                elide: Text.ElideRight
            }
            RowLayout {
                objectName: "together"
                Layout.fillWidth: true
                visible: bar.addon === null
                spacing: 0
                Text {
                    textFormat: Text.PlainText
                    text: (i18n.language, i18n.t(src.rows.length === 1 ? "find_rel_n_1" : "find_rel_n")).arg(src.rows.length) + " · "
                    color: Theme.stageMuted
                    font.pixelSize: 13; font.family: Theme.fontSans; font.features: Theme.tnum
                }
                StageSelect {
                    visible: src.sourceOptions.length > 1
                    bare: true
                    fontSize: 13
                    options: src.sourceOptions
                    value: src.source
                    onPicked: function (v) { src.source = v; list.contentY = list.originY }
                }
                Text {
                    Layout.fillWidth: true
                    textFormat: Text.PlainText
                    visible: src.myLangName.length > 0
                    text: " · " + (i18n.language, i18n.t("find_rel_yours")).arg(src.myLangName)
                    color: Theme.stageMuted
                    font.pixelSize: 13; font.family: Theme.fontSans
                    elide: Text.ElideRight
                }
            }
        }
        Row {
            visible: bar.addon === null && src.dubTag.length > 0 && (src.onlyDub || src.logic.dubCount(src.rows).dub > 0)
            Layout.alignment: Qt.AlignTop
            spacing: 10
            Text {
                anchors.verticalCenter: parent.verticalCenter
                text: (i18n.language, i18n.t("find_only_dubbed")).arg(src.logic.langName(src.dubTag))
                color: Theme.stageT1; font.pixelSize: 14; font.family: Theme.fontSans
            }
            TToggle {
                objectName: "onlyDubToggle"
                anchors.verticalCenter: parent.verticalCenter
                on: src.onlyDub
                onToggled: function (v) { src.onlyDub = v; list.contentY = list.originY }
            }
        }
        Row {
            visible: bar.addon === null && src.sv.saveFree >= 0
            Layout.alignment: Qt.AlignTop
            spacing: 10
            Text {
                anchors.verticalCenter: parent.verticalCenter
                text: (i18n.language, i18n.t("find_rel_only_fits"))
                color: Theme.stageT1; font.pixelSize: 14; font.family: Theme.fontSans
            }
            TToggle {
                anchors.verticalCenter: parent.verticalCenter
                on: src.onlyFits
                onToggled: function (v) { src.onlyFits = v }
            }
        }
    }

    SearchAddonBar {
        id: bar
        Layout.fillWidth: true
        sv: src.sv
        logic: src.logic
    }
    SearchAddonReleases {
        Layout.fillWidth: true
        Layout.fillHeight: true
        visible: bar.addon !== null
        sv: src.sv
        logic: src.logic
        addon: bar.addon
        season: src.season
        episode: src.episode
        onConfigureRequested: function (url) { bar.addonsApi.configure(url) }
    }

    Text {
        objectName: "dubNotice"
        Layout.fillWidth: true
        Layout.leftMargin: 8; Layout.rightMargin: 8; Layout.bottomMargin: 12
        visible: bar.addon === null && text.length > 0
        text: (i18n.language, src.logic.dubNotice(src.rows, {
                  tag: src.dubTag, settled: !!src.sv.api && src.sv.api.sourcesSettled === true,
                  silent: src.sv.api ? src.sv.api.silentSources : [] }, i18n.t))
        textFormat: Text.PlainText
        wrapMode: Text.WordWrap
        color: Theme.stageT1
        font.pixelSize: 13; font.family: Theme.fontSans
    }

    ListView {
        id: list
        objectName: "releaseList"
        visible: bar.addon === null
        Layout.fillWidth: true
        Layout.fillHeight: true
        clip: true
        boundsBehavior: Flickable.StopAtBounds
        // a few screens of rows made ahead, so a fast wheel never meets a blank
        cacheBuffer: 600
        bottomMargin: 24
        spacing: 4
        ScrollBar.vertical: ScrollBar { policy: ScrollBar.AsNeeded }
        WheelScroller { flick: list }

        delegate: Loader {
            id: cell
            required property var modelData
            required property int index
            width: ListView.view.width
            sourceComponent: modelData._hdr === true ? heading : release
            Component {
                id: heading
                Heading { label: cell.modelData.label; count: cell.modelData.count; first: cell.index === 0 }
            }
            Component {
                id: release
                ReleaseRow {
                    readonly property var r: cell.modelData
                    readonly property var fit: src.logic.fitOf(r, src.sv.saveFree)
                    quality: r.quality || "?"
                    name: src.logic.readableName(r, i18n.t)
                    raw: r.name || ""
                    origin: src.logic.originOf(r)
                    recommended: r._idx === src.bestIdx
                    langBits: (i18n.language, src.logic.langBits(r, src.myTag, i18n.t, src.dubTag.length > 0))
                    sizeText: r.sizeStr || ""
                    seedsText: (i18n.language, src.logic.seedsText(r, i18n.t))
                    deadBefore: r.deadBefore === true
                    shortBy: fit.fits ? "" : src.sv.fmtSize(fit.short)
                    // a season pack says how many episodes it holds (a span of seasons doesn't know)
                    extra: !((r.episode || 0) > 0) && src.seasonEpisodes > 0
                           && !src.logic.seasonSpan(r.name)
                           ? (i18n.language, i18n.t("find_rel_n_eps")).arg(src.seasonEpisodes) : ""
                    canWatch: src.sv.canWatch(r)
                    added: src.sv.wasAdded(r)
                    onAddRequested: if (src.sv.api) src.sv.api.activateResult(r._idx)
                    onWatchRequested: if (src.sv.api) src.sv.api.addAndWatchEpisode(r._idx, src.season, src.episode)
                    onOpenRequested: src.sv.openDetail(r)
                }
            }
        }

        Text {
            visible: src.kept.length === 0
            width: list.width
            topPadding: 30
            horizontalAlignment: Text.AlignHCenter
            text: src.sv.api && src.sv.api.searching
                  ? (i18n.language, i18n.t("search_searching2"))
                  : (i18n.language, i18n.t(src.rows.length > 0 ? "find_no_match" : "find_no_releases"))
            color: Theme.stageMuted
            font.pixelSize: 13; font.family: Theme.fontSans
        }
    }

    // a group's heading: what it is, and how many; space above all but the first
    component Heading: Item {
        id: hd
        property string label
        property string count
        property bool first: false
        implicitHeight: (first ? 0 : 18) + 24
        RowLayout {
            anchors.left: parent.left; anchors.right: parent.right
            anchors.bottom: parent.bottom; anchors.bottomMargin: 4
            Text {
                Layout.leftMargin: 8
                Layout.fillWidth: true
                text: hd.label
                color: Theme.stageMuted
                font.pixelSize: 11; font.weight: Font.DemiBold; font.letterSpacing: 0.9
                font.capitalization: Font.AllUppercase; font.family: Theme.fontSans
            }
            Text {
                Layout.rightMargin: 8
                text: hd.count
                color: Theme.stageMuted
                font.pixelSize: 12; font.family: Theme.fontSans; font.features: Theme.tnum
            }
        }
    }
}
