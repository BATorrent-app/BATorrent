// SPDX-License-Identifier: MIT
// Copyright (c) 2024-2026 Mateus Cruz
// See LICENSE file for details

// One torrent of an addon, or of a game, laid out to be compared down the
// list: the resolution (a game's group) in a column of its own, seeds and size beside it, and the
// release's name quiet underneath. Resting on it shows the addon's own text.
import QtQuick
import QtQuick.Layouts
import QtQuick.Controls.Basic
import "../theme"

Rectangle {
    id: row
    required property var said          // FindTitleLogic.addonGlance or gameGlance
    property int leadWidth: 58
    property int leadSize: 16
    readonly property bool counted: said.seeds >= 0 || said.size.length > 0
    property bool added: false
    property bool canWatch: true
    signal addRequested()
    signal watchRequested()
    signal openRequested()
    signal menuRequested()

    implicitHeight: Math.max(48, lines.implicitHeight + 24)
    radius: Theme.rad(10)
    color: ma.containsMouse ? Theme.stageHover : "transparent"

    component Words: Text {
        Layout.fillWidth: true
        visible: text.length > 0
        textFormat: Text.PlainText
        wrapMode: Text.Wrap
        font.family: Theme.fontSans
    }
    component Act: Rectangle {
        id: act
        property alias icon: img.src
        property alias tip: tipTxt.text
        property color ink: Theme.stageT1
        signal clicked()
        Layout.preferredWidth: 30
        Layout.preferredHeight: 30
        Layout.alignment: Qt.AlignTop
        radius: Theme.rad(8)
        color: actMa.containsMouse ? Qt.rgba(1, 1, 1, 0.2) : Qt.rgba(1, 1, 1, 0.09)
        IconImg { id: img; anchors.centerIn: parent; tint: act.ink; s: 14 }
        MouseArea {
            id: actMa
            anchors.fill: parent
            hoverEnabled: true
            cursorShape: Qt.PointingHandCursor
            onClicked: act.clicked()
        }
        ToolTip {
            id: tipTxt
            visible: actMa.containsMouse && text.length > 0
            delay: 400
        }
    }

    MouseArea {
        id: ma
        anchors.fill: parent
        hoverEnabled: true
        cursorShape: Qt.PointingHandCursor
        acceptedButtons: Qt.LeftButton | Qt.RightButton
        onClicked: function (e) { if (e.button === Qt.RightButton) row.menuRequested(); else row.openRequested() }
    }

    ToolTip {
        id: whole
        parent: row
        visible: ma.containsMouse
        delay: 700
        width: Math.min(row.width, 460)
        y: row.height + 2
        contentItem: Text {
            objectName: "whole"
            text: row.said.full
            textFormat: Text.PlainText
            wrapMode: Text.Wrap
            color: Theme.stageT1
            font.pixelSize: 12
            font.family: Theme.fontSans
        }
        background: Rectangle { color: Theme.stagePanel; radius: Theme.rad(8); border.width: 1; border.color: Theme.stageEdge }
        padding: 10
    }

    RowLayout {
        anchors.fill: parent
        anchors.margins: 12
        anchors.leftMargin: 8
        anchors.rightMargin: 8
        spacing: 8
        ColumnLayout {
            Layout.minimumWidth: row.leadWidth
            Layout.preferredWidth: row.leadWidth
            Layout.maximumWidth: row.leadWidth
            Layout.alignment: Qt.AlignTop
            spacing: 2
            Words { objectName: "quality"; text: row.said.quality; color: Theme.stageT1; font.pixelSize: row.leadSize; font.weight: Font.DemiBold; font.features: Theme.tnum
                    // "InsaneRamZes" on one line, a little smaller
                    wrapMode: Text.NoWrap; fontSizeMode: Text.HorizontalFit; minimumPixelSize: 11; elide: Text.ElideRight }
            Words { objectName: "kind"; text: row.said.kind; color: Theme.stageT2; font.pixelSize: 11 }
        }
        ColumnLayout {
            id: lines
            Layout.fillWidth: true
            Layout.minimumWidth: 0
            Layout.alignment: Qt.AlignTop
            spacing: 5
            Words {
                objectName: "tag"
                text: row.said.tag || ""
                color: row.said.warn ? Theme.warn : Theme.accentText
                font.pixelSize: 12; font.weight: Font.DemiBold
            }
            RowLayout {
                objectName: "counts"
                Layout.fillWidth: true
                Layout.preferredHeight: 21
                visible: row.counted
                spacing: 0
                Words {
                    objectName: "seeds"
                    Layout.fillWidth: false
                    Layout.preferredWidth: 96
                    text: row.said.seedsText
                    color: row.said.seeds >= 50 ? Theme.grn : row.said.seeds >= 1 ? Theme.stageT1 : Theme.stageT4
                    font.pixelSize: 14; font.weight: Font.DemiBold; font.features: Theme.tnum
                }
                Words {
                    objectName: "size"
                    text: row.said.size
                    color: Theme.stageT1
                    wrapMode: Text.NoWrap; elide: Text.ElideRight
                    font.pixelSize: 14; font.weight: Font.Medium; font.features: Theme.tnum
                }
            }
            Words {
                objectName: "head"
                text: row.said.name
                color: row.counted ? Theme.stageRaw : Theme.stageT1
                font.pixelSize: 13
                maximumLineCount: 2; elide: Text.ElideRight
            }
            Words {
                objectName: "more"
                text: row.said.more
                color: Theme.stageT2
                opacity: 0.8
                font.pixelSize: 12
                maximumLineCount: 2; elide: Text.ElideRight
            }
        }
        Act {
            visible: row.canWatch
            icon: "qrc:/icons/play.svg"
            tip: (i18n.language, i18n.t("find_add_watch"))
            onClicked: row.watchRequested()
        }
        Act {
            icon: row.added ? "qrc:/icons/check.svg" : "qrc:/icons/download.svg"
            ink: row.added ? Theme.grn : Theme.stageT1
            tip: (i18n.language, i18n.t(row.added ? "find_added" : "find_only_add"))
            onClicked: if (!row.added) row.addRequested()
        }
    }
}
