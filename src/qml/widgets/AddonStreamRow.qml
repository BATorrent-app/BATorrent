// SPDX-License-Identifier: MIT
// Copyright (c) 2024-2026 Mateus Cruz
// See LICENSE file for details

// One torrent as its addon wrote it, whole: its name, what it says of it, and
// the languages it lists.
import QtQuick
import QtQuick.Layouts
import QtQuick.Controls.Basic
import "../theme"

Rectangle {
    id: row
    property string head
    property string facts
    property string langs
    property bool added: false
    property bool canWatch: true
    signal addRequested()
    signal watchRequested()
    signal openRequested()
    signal menuRequested()

    implicitHeight: Math.max(48, lines.implicitHeight + 20)
    radius: Theme.rad(6)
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
        radius: Theme.rad(7)
        color: actMa.containsMouse ? Qt.rgba(1, 1, 1, 0.2) : Qt.rgba(1, 1, 1, 0.09)
        border.width: 1
        border.color: actMa.containsMouse ? Theme.stageT2 : Theme.stageEdge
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

    RowLayout {
        anchors.fill: parent
        anchors.margins: 10
        anchors.leftMargin: 8
        anchors.rightMargin: 8
        spacing: 8
        ColumnLayout {
            id: lines
            Layout.fillWidth: true
            Layout.minimumWidth: 0
            Layout.alignment: Qt.AlignTop
            spacing: 3
            Words { objectName: "head"; text: row.head; color: Theme.stageT1; font.pixelSize: 13; font.weight: Font.Medium }
            Words { objectName: "facts"; text: row.facts; color: Theme.stageT2; font.pixelSize: 12; font.features: Theme.tnum }
            Words { objectName: "langs"; text: row.langs; color: Theme.stageMuted; font.pixelSize: 12 }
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
