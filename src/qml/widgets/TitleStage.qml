// SPDX-License-Identifier: MIT
// Copyright (c) 2024-2026 Mateus Cruz
// See LICENSE file for details

// A title's page: its art across the left two thirds, fading into a dark
// column on the right where whatever lists it (episodes, releases) lives.
// The identity sits at the bottom left, on the darkest part of the art.
//
// Plain properties rather than an item, like WorkHero: search, the library and
// a game each know a title in their own fields.
import QtQuick
import QtQuick.Layouts
import "../theme"

Item {
    id: stage
    property string title
    property string artUrl
    property string logoUrl
    property real rating: 0
    property var facts: []          // year, "4 Seasons", a studio — in that order
    property string badge           // HD, 4K, PC
    property string summary
    property var cast: []
    property var genres: []
    property int panelWidth: 520
    default property alias panel: panelHost.data
    property alias below: belowHost.data      // under the credits
    property bool hasBelow: false
    property real artVeil: 0.6
    property real panelVeil: 0.85

    readonly property real panelX: width - panelWidth
    // The fade is drawn for a 1440px window; scaled so it always finishes
    // exactly where the panel begins, at any width.
    readonly property real fadeEnd: width > 0 ? panelX / width : 0.64

    Rectangle { anchors.fill: parent; color: Theme.stageBg }

    // The whole page, not just its left. The catalogs hand out a 1280px copy;
    // that one is up at once and the original fades in over it.
    component Art: Image {
        anchors.fill: parent
        fillMode: Image.PreserveAspectCrop
        verticalAlignment: Image.AlignTop
        asynchronous: true
        cache: true
        mipmap: true
        opacity: status === Image.Ready ? 1 : 0
        Behavior on opacity { NumberAnimation { duration: Theme.durSlower } }
    }
    Art { objectName: "art"; source: stage.artUrl }
    Art {
        objectName: "sharpArt"
        source: stage.artUrl.indexOf("image.tmdb.org/t/p/w1280/") >= 0
                ? stage.artUrl.replace("/w1280/", "/original/") : ""
        sourceSize.width: 2560
    }
    // One dark layer over all of the art, so text reads wherever it falls.
    Rectangle {
        anchors.fill: parent
        gradient: Gradient {
            orientation: Gradient.Horizontal
            GradientStop { position: 0.0;                    color: Theme.stageWash(stage.artVeil + 0.12) }
            GradientStop { position: stage.fadeEnd * 0.55;   color: Theme.stageWash(stage.artVeil) }
            GradientStop { position: 1.0;                    color: Theme.stageWash(stage.artVeil) }
        }
    }
    Rectangle {
        anchors.fill: parent
        gradient: Gradient {
            GradientStop { position: 0.55; color: Theme.stageWash(0) }
            GradientStop { position: 1.0;  color: Theme.stageWash(0.9) }
        }
    }

    ColumnLayout {
        id: column
        anchors.left: parent.left
        anchors.bottom: parent.bottom
        anchors.leftMargin: 56
        anchors.bottomMargin: 56
        width: stage.panelX - 96
        readonly property int measure: 520   // the words' own width
        spacing: 18

        LogoImage {
            id: logo
            Layout.preferredWidth: Math.min(420, parent.width)
            Layout.preferredHeight: implicitWidth > 0
                ? Layout.preferredWidth * (implicitHeight / implicitWidth) : 0
            Layout.maximumHeight: 190
            source: stage.logoUrl
            horizontalAlignment: Image.AlignLeft
            visible: status === Image.Ready
        }
        Text {
            Layout.fillWidth: true
            Layout.maximumWidth: column.measure
            visible: !logo.visible
            text: stage.title
            color: Theme.stageT1
            font.pixelSize: 52
            font.weight: Font.Bold
            font.letterSpacing: -0.8
            font.family: Theme.fontSans
            lineHeight: 1.0
            wrapMode: Text.WordWrap
            maximumLineCount: 2
            elide: Text.ElideRight
        }

        Row {
            spacing: 14
            visible: stage.rating > 0 || stage.facts.length > 0 || stage.badge.length > 0
            Text {
                visible: stage.rating > 0
                text: "★ " + stage.rating.toFixed(1)
                color: Theme.stageT1
                font.pixelSize: 14; font.weight: Font.DemiBold
                font.family: Theme.fontSans; font.features: Theme.tnum
            }
            Repeater {
                model: stage.facts
                Text {
                    required property var modelData
                    text: modelData
                    color: Theme.stageInk
                    font.pixelSize: 14; font.family: Theme.fontSans; font.features: Theme.tnum
                }
            }
            Rectangle {
                visible: stage.badge.length > 0
                anchors.verticalCenter: parent.verticalCenter
                width: badgeTxt.implicitWidth + 12
                height: 19
                radius: Theme.rad(3)
                color: "transparent"
                border.width: 1
                border.color: Qt.rgba(1, 1, 1, 0.35)
                Text {
                    id: badgeTxt
                    anchors.centerIn: parent
                    text: stage.badge
                    color: Theme.stageInk
                    font.pixelSize: 11; font.family: Theme.fontSans
                }
            }
        }

        Text {
            objectName: "summary"
            Layout.fillWidth: true
            Layout.maximumWidth: column.measure
            visible: text.length > 0
            text: stage.summary
            color: Theme.stageInk
            font.pixelSize: 15
            font.family: Theme.fontSans
            lineHeight: 1.6
            wrapMode: Text.WordWrap
            maximumLineCount: 4
            elide: Text.ElideRight
        }

        ColumnLayout {
            Layout.maximumWidth: column.measure
            spacing: 5
            visible: stage.cast.length > 0 || stage.genres.length > 0
            component Credit: Text {
                property string label
                property var names: []
                Layout.fillWidth: true
                visible: names.length > 0
                textFormat: Text.StyledText
                text: "<font color='" + Theme.stageT4 + "'>" + label + "&nbsp;&nbsp;</font>"
                      + "<font color='" + Theme.stageT2 + "'>"
                      + names.join(", ").replace(/&/g, "&amp;").replace(/</g, "&lt;") + "</font>"
                font.pixelSize: 13
                font.family: Theme.fontSans
                lineHeight: 1.5
                elide: Text.ElideRight
            }
            Credit {
                label: (i18n.language, i18n.t("find_starring"))
                names: stage.cast
            }
            Credit {
                label: (i18n.language, i18n.t("find_genres"))
                names: stage.genres
            }
        }
        // wider than the words: it may run up to the panel
        ColumnLayout { id: belowHost; Layout.fillWidth: true; visible: stage.hasBelow }
    }

    // The panel is a surface of its own; the art only just shows through it.
    Rectangle {
        objectName: "panelBack"
        x: stage.panelX
        width: stage.panelWidth
        height: parent.height
        color: Qt.alpha(Theme.stagePanel, stage.panelVeil)
        Rectangle { width: 1; height: parent.height; color: Theme.stageHair }
    }
    Item {
        id: panelHost
        anchors.right: parent.right
        anchors.top: parent.top
        anchors.bottom: parent.bottom
        anchors.topMargin: 32
        anchors.rightMargin: 28
        anchors.leftMargin: 20
        width: stage.panelWidth - 48
    }
}
