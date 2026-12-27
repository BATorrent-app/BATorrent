// SPDX-License-Identifier: MIT
// Copyright (c) 2024-2026 Mateus Cruz
// See LICENSE file for details

// One release beside a title's art, in two short lines: what it is and where
// it is from on the left, how big and how seeded on the right. Dense on
// purpose: the choice is between a dozen of these, not two.
import QtQuick
import QtQuick.Layouts
import QtQuick.Controls.Basic
import "../theme"

Rectangle {
    id: row
    property string pill            // 4K, 1080p, CAM, or a game's release group
    property string pillTone        // "hi" (4K), "cam", "group" (a known group), "muted" (unknown), ""
    property int pillWidth: 56      // a group's name needs more room than "1080p"
    property string raw
    property string meta
    property string warnBadge       // a trust warning, already translated
    property bool best: false
    property string dubText         // "Audio in português", "Maybe in...", "Subtitles in..."; "" says nothing
    property string dubTone         // "dub" is filled, "maybe" and "sub" are outlined
    property string sizeText
    property bool sizeWarn: false
    // In words and in grey. A bar with traffic-light colors made every dub look
    // broken: five seeds are few, and they are enough.
    property string seedsText
    property bool seeded: true
    property bool added: false
    property bool canWatch: false
    signal addRequested()
    signal watchRequested()
    signal openRequested()

    component Badge: Rectangle {
        id: badge
        property alias text: badgeTxt.text
        property string icon
        property int size: 10
        property color ink: Theme.stageT2
        property color fill: "transparent"
        property color edge: "transparent"
        Layout.preferredHeight: size + 6
        Layout.preferredWidth: badgeIn.implicitWidth + 12
        radius: Theme.rad(8)
        color: fill
        border.width: 1
        border.color: edge
        Row {
            id: badgeIn
            anchors.centerIn: parent
            spacing: 4
            IconImg {
                visible: badge.icon.length > 0
                anchors.verticalCenter: parent.verticalCenter
                src: badge.icon; tint: badge.ink; s: badge.size
            }
            Text {
                id: badgeTxt
                color: badge.ink
                font.pixelSize: badge.size; font.weight: Font.DemiBold; font.family: Theme.fontSans
            }
        }
    }

    implicitHeight: 58
    radius: Theme.rad(6)
    color: ma.containsMouse ? Theme.stageHover : "transparent"
    Behavior on color { ColorAnimation { duration: Theme.durFast } }
    opacity: pillTone === "cam" ? 0.7 : 1

    MouseArea {
        id: ma
        anchors.fill: parent
        hoverEnabled: true
        cursorShape: Qt.PointingHandCursor
        onClicked: row.openRequested()
    }

    RowLayout {
        anchors.fill: parent
        anchors.leftMargin: 8
        anchors.rightMargin: 8
        spacing: 12

        Rectangle {
            Layout.preferredWidth: row.pillWidth
            Layout.minimumWidth: row.pillWidth
            Layout.preferredHeight: 20
            radius: Theme.rad(5)
            color: row.pillTone === "cam" ? Theme.sel
                 : row.pillTone === "group" ? Qt.rgba(Theme.accent.r, Theme.accent.g, Theme.accent.b, 0.14)
                 : row.pillTone === "hi" ? Qt.rgba(1, 1, 1, 0.08) : "transparent"
            border.width: 1
            border.color: row.pillTone === "cam" || row.pillTone === "group"
                          ? Qt.rgba(Theme.accent.r, Theme.accent.g, Theme.accent.b, 0.3)
                          : Theme.stageHair
            Text {
                anchors.centerIn: parent
                width: parent.width - 6
                horizontalAlignment: Text.AlignHCenter
                text: row.pill
                color: row.pillTone === "cam" || row.pillTone === "group" ? Theme.accentText
                     : row.pillTone === "muted" ? Theme.stageT4 : Theme.stageT1
                font.pixelSize: 11; font.weight: Font.DemiBold; font.family: Theme.fontSans
                elide: Text.ElideRight
            }
        }

        ColumnLayout {
            Layout.fillWidth: true
            Layout.minimumWidth: 0
            spacing: 3
            RowLayout {
                Layout.fillWidth: true
                spacing: 6
                Badge {
                    visible: row.best
                    text: "★ " + (i18n.language, i18n.t("find_best_pick"))
                    ink: Theme.accentText
                    fill: Theme.accentTint
                }
                Badge {
                    visible: row.warnBadge.length > 0
                    text: "! " + row.warnBadge
                    ink: Theme.accentText
                    fill: Theme.sel
                }
                Text {
                    Layout.fillWidth: true
                    text: row.raw
                    color: Theme.stageRaw
                    font.pixelSize: 13
                    font.family: Theme.fontSans
                    elide: Text.ElideRight
                }
            }
            RowLayout {
                Layout.fillWidth: true
                spacing: 7
                // The language leads the line: it is what the row is chosen by.
                Badge {
                    objectName: "dubBadge"
                    visible: row.dubText.length > 0
                    icon: row.dubTone === "sub" ? "qrc:/icons/subtitles.svg" : "qrc:/icons/volume.svg"
                    text: row.dubText
                    size: 11
                    ink: row.dubTone === "dub" ? Theme.grn : row.dubTone === "maybe" ? Theme.stageT1 : Theme.stageT2
                    fill: row.dubTone === "dub" ? Qt.rgba(Theme.grn.r, Theme.grn.g, Theme.grn.b, 0.14) : "transparent"
                    edge: row.dubTone === "dub" ? "transparent" : row.dubTone === "maybe" ? Theme.stageEdge : Theme.stageHair
                }
                Text {
                    Layout.fillWidth: true
                    text: row.meta
                    color: Theme.stageT4
                    font.pixelSize: 11
                    font.family: Theme.fontSans
                    elide: Text.ElideRight
                }
            }
        }

        ColumnLayout {
            Layout.preferredWidth: 76
            Layout.minimumWidth: 76
            spacing: 4
            Text {
                Layout.alignment: Qt.AlignRight
                text: row.sizeText
                color: row.sizeWarn ? Theme.warn : Theme.stageT1
                font.pixelSize: 12; font.weight: Font.DemiBold; font.family: Theme.fontSans; font.features: Theme.tnum
            }
            Text {
                objectName: "seedsText"
                Layout.alignment: Qt.AlignRight
                text: row.seedsText
                color: row.seeded ? Theme.stageT2 : Theme.stageT4
                font.pixelSize: 11; font.family: Theme.fontSans; font.features: Theme.tnum
            }
        }

        Rectangle {
            Layout.preferredWidth: 28
            Layout.preferredHeight: 28
            visible: row.canWatch
            radius: Theme.rad(7)
            color: watchMa.containsMouse ? Qt.rgba(1, 1, 1, 0.1) : "transparent"
            border.width: 1
            border.color: watchMa.containsMouse ? Theme.stageT2 : Theme.stageHair
            Behavior on color { ColorAnimation { duration: Theme.durFast } }
            IconImg {
                anchors.centerIn: parent
                anchors.horizontalCenterOffset: 1
                src: "qrc:/icons/play.svg"
                tint: watchMa.containsMouse ? Theme.stageT1 : Theme.stageT2
                s: 12
            }
            MouseArea {
                id: watchMa
                anchors.fill: parent
                hoverEnabled: true
                cursorShape: Qt.PointingHandCursor
                onClicked: row.watchRequested()
            }
            ToolTip.visible: watchMa.containsMouse
            ToolTip.delay: 400
            ToolTip.text: (i18n.language, i18n.t("find_add_watch"))
        }

        Rectangle {
            id: btn
            Layout.preferredWidth: 28
            Layout.preferredHeight: 28
            radius: Theme.rad(7)
            readonly property bool hot: btnMa.containsMouse || (ma.containsMouse && !row.added)
            color: row.added ? "transparent" : (hot ? Theme.accent : "transparent")
            border.width: 1
            border.color: row.added ? Qt.rgba(Theme.grn.r, Theme.grn.g, Theme.grn.b, 0.4)
                                    : (hot ? Theme.accent : Theme.stageHair)
            Behavior on color { ColorAnimation { duration: Theme.durFast } }
            IconImg {
                anchors.centerIn: parent
                src: row.added ? "qrc:/icons/check.svg" : "qrc:/icons/download.svg"
                tint: row.added ? Theme.grn : (btn.hot ? Theme.stageT1 : Theme.stageT2)
                s: 14
            }
            MouseArea {
                id: btnMa
                anchors.fill: parent
                hoverEnabled: true
                cursorShape: Qt.PointingHandCursor
                onClicked: row.addRequested()
            }
            ToolTip.visible: btnMa.containsMouse && row.canWatch && !row.added
            ToolTip.delay: 400
            ToolTip.text: (i18n.language, i18n.t("find_only_add"))
        }
    }
}
