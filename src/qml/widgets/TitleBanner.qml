// SPDX-License-Identifier: MIT
// Copyright (c) 2024-2026 Mateus Cruz
// See LICENSE file for details

// A wide banner for one title: its backdrop, its lettering on the dark side,
// a line of facts and a way in. The billboard rotates these; a search leads
// with one for its best match.
import QtQuick
import QtQuick.Layouts
import "../theme"

Item {
    id: banner
    property var item: null
    property string kicker
    property color kickerColor: Theme.stageT2
    property bool showRating: true
    property var extraFacts: []         // after year and kind: a studio, say
    property string body
    property string status              // a line under the facts: what can be got
    property bool statusDot: true       // the green dot before it
    property bool showType: true        // the kind among the facts (off when the kicker says it)
    property string primaryLabel
    property string secondaryLabel
    // "light" (white), "red" (the one action that gets something), "outline", "dark"
    property string primaryKind: "light"
    property string secondaryKind: "dark"
    property bool centered: false       // text block centred instead of resting on the bottom
    property real textWidth: 500
    // How much of the art is dark behind the text, where the text ends. Low, the
    // art is chosen to have a quiet side; a search shows whatever art comes.
    property real textShade: 0
    readonly property real textEnd: Math.min(0.68, (textCol.x + textCol.width) / Math.max(1, width))
    property real logoWidth: 380
    property real logoHeight: 120
    readonly property alias textBlock: textCol
    readonly property alias textShift: shift
    readonly property alias art: img
    // No wide art: the poster stands whole on the right, over itself dimmed.
    // Stretched across the banner it was a blur of its own middle.
    readonly property bool posterOnly: !!item && (item.backdrop || "").length === 0 && (item.poster || "").length > 0
    // A game has no TMDB id: its lettering is Steam's, asked for by name the
    // way the tiles ask, and again when the banner moves to another title.
    readonly property bool isGameItem: !!item && (item.type || "") === "game"
    readonly property var gameDisco: typeof discovery !== "undefined" ? discovery : null
    property string gameLogo: ""
    function askGameLogo() {
        gameLogo = ""
        if (isGameItem && gameDisco && item.title) gameDisco.fetchGameDetails(item.title, true)
    }
    onItemChanged: askGameLogo()
    Connections {
        target: banner.isGameItem ? banner.gameDisco : null
        ignoreUnknownSignals: true
        function onGameDetailsReady(name, d) {
            if (banner.item && name === (banner.item.title || "").trim() && d.steamLogo) banner.gameLogo = d.steamLogo
        }
    }
    signal primaryClicked()
    signal secondaryClicked()

    function typeLabel(t) {
        return t === "movie" ? i18n.t("search_type_movie")
             : t === "series" ? i18n.t("search_type_series")
             : t === "game" ? i18n.t("search_type_game") : ""
    }

    Image {
        id: img
        anchors.fill: parent
        source: banner.item
            ? ((banner.item.backdrop || "").length > 0 ? banner.item.backdrop : (banner.item.poster || ""))
            : ""
        fillMode: Image.PreserveAspectCrop
        verticalAlignment: Image.AlignTop
        asynchronous: true
        cache: true
        opacity: status !== Image.Ready ? 0 : banner.posterOnly ? 0.25 : 1
        Behavior on opacity { NumberAnimation { duration: Theme.durSlower } }
    }
    Rectangle {
        anchors.fill: parent
        gradient: Gradient {
            orientation: Gradient.Horizontal
            GradientStop { position: 0.0;  color: Theme.stageWash(0.92) }
            GradientStop { position: banner.textShade > 0 ? banner.textEnd : 0.38; color: Theme.stageWash(banner.textShade || 0.58) }
            GradientStop { position: banner.textShade > 0 ? banner.textEnd + 0.3 : 0.72; color: Theme.stageWash(0) }
        }
    }
    Rectangle {
        anchors.fill: parent
        visible: !banner.centered
        gradient: Gradient {
            GradientStop { position: 0.6; color: Theme.stageWash(0) }
            GradientStop { position: 1.0; color: Theme.stageWash(0.7) }
        }
    }

    Image {
        objectName: "wholePoster"
        visible: banner.posterOnly
        anchors.right: parent.right
        anchors.rightMargin: 48
        anchors.verticalCenter: parent.verticalCenter
        height: parent.height - 64
        width: height * 2 / 3
        source: banner.posterOnly ? banner.item.poster : ""
        fillMode: Image.PreserveAspectFit
        asynchronous: true
    }

    ColumnLayout {
        id: textCol
        transform: Translate { id: shift }
        anchors.left: parent.left
        anchors.leftMargin: banner.centered ? 44 : 48
        anchors.bottom: banner.centered ? undefined : parent.bottom
        anchors.bottomMargin: 44
        anchors.verticalCenter: banner.centered ? parent.verticalCenter : undefined
        width: Math.min(banner.textWidth, parent.width - 96)
        spacing: banner.centered ? 14 : 16

        Text {
            visible: banner.kicker.length > 0
            text: banner.kicker
            color: banner.kickerColor
            font.pixelSize: 11; font.weight: Font.DemiBold
            font.letterSpacing: 1.2; font.family: Theme.fontSans
        }
        TitleMark {
            Layout.preferredWidth: maxWidth
            Layout.preferredHeight: maxHeight
            maxWidth: banner.logoWidth
            maxHeight: banner.logoHeight
            fontSize: 40
            tmdbId: banner.item ? (banner.item.tmdbId || 0) : 0
            type: banner.item ? (banner.item.type || "") : ""
            title: banner.item ? (banner.item.title || banner.item.name || "") : ""
            fixedLogo: banner.gameLogo
        }
        Row {
            spacing: 14
            Text {
                visible: banner.showRating && banner.item && (banner.item.rating || 0) > 0
                text: banner.item ? "★ " + (banner.item.rating || 0).toFixed(1) : ""
                // the rating is a fact like the year: no colour of its own
                color: Theme.stageT1
                font.pixelSize: 14; font.weight: Font.DemiBold
                font.family: Theme.fontSans; font.features: Theme.tnum
            }
            Repeater {
                model: banner.item
                       ? [banner.item.year || "", banner.showType ? (i18n.language, banner.typeLabel(banner.item.type || "")) : ""]
                         .concat(banner.extraFacts).filter(function (f) { return f.length > 0 })
                       : []
                Text {
                    required property var modelData
                    text: modelData
                    color: Theme.stageInk
                    font.pixelSize: 14; font.family: Theme.fontSans; font.features: Theme.tnum
                }
            }
        }
        Text {
            Layout.fillWidth: true
            visible: banner.body.length > 0
            text: banner.body
            color: Theme.stageInk
            font.pixelSize: 15
            font.family: Theme.fontSans
            lineHeight: 1.55
            wrapMode: Text.WordWrap
            maximumLineCount: 3
            elide: Text.ElideRight
        }
        Row {
            visible: banner.status.length > 0
            spacing: 8
            Rectangle {
                visible: banner.statusDot
                anchors.verticalCenter: parent.verticalCenter
                width: 6; height: 6; radius: Theme.rad(3)
                color: Theme.grn
            }
            Text {
                text: banner.status
                color: banner.textShade > 0 ? Theme.stageT2 : Theme.stageMuted
                font.pixelSize: 13; font.family: Theme.fontSans; font.features: Theme.tnum
            }
        }
        Row {
            Layout.topMargin: 4
            spacing: 10
            component Cta: Rectangle {
                id: cta
                property alias label: ctaTxt.text
                property string kind: "light"
                readonly property bool light: kind === "light"
                signal clicked()
                visible: label.length > 0
                width: ctaTxt.implicitWidth + 40
                height: 40
                radius: Theme.rad(6)
                color: kind === "red" ? (ctaMa.containsMouse ? Qt.lighter(Theme.accent, 1.08) : Theme.accent)
                     : light ? (ctaMa.containsMouse ? "#ffffff" : Theme.stageT1)
                     : kind === "outline" ? (ctaMa.containsMouse ? Theme.stageHover : "transparent")
                     : (ctaMa.containsMouse ? Qt.rgba(1, 1, 1, 0.16) : Qt.rgba(1, 1, 1, 0.1))
                border.width: kind === "outline" ? 1 : 0
                border.color: Theme.stageEdge
                Behavior on color { ColorAnimation { duration: Theme.durFast } }
                scale: ctaMa.pressed ? Theme.pressScale : 1
                Text {
                    id: ctaTxt
                    anchors.centerIn: parent
                    color: cta.kind === "red" ? Theme.inkOnAccent : cta.light ? Theme.stageBg : Theme.stageT1
                    font.pixelSize: 14
                    font.weight: cta.light || cta.kind === "red" ? Font.DemiBold : Font.Medium
                    font.family: Theme.fontSans
                }
                MouseArea {
                    id: ctaMa
                    anchors.fill: parent
                    hoverEnabled: true
                    cursorShape: Qt.PointingHandCursor
                    onClicked: cta.clicked()
                }
            }
            Cta {
                kind: banner.primaryKind
                label: banner.primaryLabel
                onClicked: banner.primaryClicked()
            }
            Cta {
                kind: banner.secondaryKind
                label: banner.secondaryLabel
                onClicked: banner.secondaryClicked()
            }
        }
    }
}
