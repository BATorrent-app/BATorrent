// SPDX-License-Identifier: MIT
// Copyright (c) 2024-2026 Mateus Cruz
// See LICENSE file for details

// The one release a game's page recommends, with the reasons in words, or the
// line that says there is none to recommend.
import QtQuick
import QtQuick.Layouts
import "../theme"
import "../widgets"

Item {
    id: pick
    property var said: null         // FindTitleLogic.pickGlance; null = no pick
    property string notice          // what to say instead
    property bool added: false
    signal addRequested()
    signal openRequested()

    implicitHeight: said ? card.height + 18 : notice.length > 0 ? noticeText.implicitHeight + 28 : 0

    Text {
        id: noticeText
        objectName: "pickNotice"
        x: 8
        y: 14
        width: parent.width - 16
        visible: pick.said === null && text.length > 0
        text: pick.notice
        textFormat: Text.PlainText
        wrapMode: Text.WordWrap
        color: Theme.stageT2
        font.pixelSize: 13
        font.family: Theme.fontSans
    }

    Rectangle {
        id: card
        objectName: "pickCard"
        visible: pick.said !== null
        y: 6
        width: parent.width
        height: body.implicitHeight + 28
        radius: Theme.rad(10)
        color: ma.containsMouse ? Qt.rgba(1, 1, 1, 0.09) : Qt.rgba(1, 1, 1, 0.06)

        component Line: Text {
            Layout.fillWidth: true
            textFormat: Text.PlainText
            wrapMode: Text.WordWrap
            color: Theme.stageT2
            font.pixelSize: 12
            font.family: Theme.fontSans
        }

        MouseArea {
            id: ma
            anchors.fill: parent
            hoverEnabled: true
            cursorShape: Qt.PointingHandCursor
            onClicked: pick.openRequested()
        }
        ColumnLayout {
            id: body
            anchors { left: parent.left; right: parent.right; top: parent.top; margins: 14 }
            spacing: 5
            Line {
                text: (i18n.language, i18n.t("find_best_pick"))
                color: Theme.accentText
                font.weight: Font.DemiBold
            }
            Line {
                objectName: "pickTitle"
                text: pick.said ? pick.said.title : ""
                color: Theme.stageT1
                font.pixelSize: 17
                font.weight: Font.DemiBold
            }
            RowLayout {
                spacing: 12
                Line {
                    objectName: "pickPeople"
                    Layout.fillWidth: false
                    text: pick.said ? pick.said.people : ""
                    color: pick.said && pick.said.checked ? Theme.grn : Theme.stageT1
                    font.pixelSize: 14; font.weight: Font.DemiBold; font.features: Theme.tnum
                }
                Line {
                    text: pick.said ? pick.said.size : ""
                    color: Theme.stageT1
                    font.pixelSize: 14; font.features: Theme.tnum
                }
            }
            Repeater {
                model: pick.said ? pick.said.why : []
                RowLayout {
                    id: reason
                    required property var modelData
                    spacing: 7
                    IconImg {
                        Layout.alignment: Qt.AlignTop
                        Layout.topMargin: 2
                        src: reason.modelData.good ? "qrc:/icons/check.svg" : "qrc:/icons/info.svg"
                        tint: reason.modelData.good ? Theme.grn : Theme.stageMuted
                        s: 12
                    }
                    Line { objectName: "why"; text: reason.modelData.text }
                }
            }
            Line {
                text: pick.said ? pick.said.name : ""
                color: Theme.stageMuted
                maximumLineCount: 2; elide: Text.ElideRight
            }
            Rectangle {
                objectName: "pickGet"
                Layout.topMargin: 6
                Layout.preferredWidth: getRow.implicitWidth + 32
                Layout.preferredHeight: 34
                radius: Theme.rad(8)
                readonly property color ink: pick.added ? Theme.stageT1 : Theme.inkOn(Theme.accent)
                color: pick.added ? Qt.rgba(1, 1, 1, 0.09) : getMa.containsMouse ? Qt.lighter(Theme.accent, 1.1) : Theme.accent
                Row {
                    id: getRow
                    anchors.centerIn: parent
                    spacing: 8
                    IconImg {
                        anchors.verticalCenter: parent.verticalCenter
                        src: pick.added ? "qrc:/icons/check.svg" : "qrc:/icons/download.svg"
                        tint: getRow.parent.ink
                        s: 14
                    }
                    Text {
                        text: (i18n.language, i18n.t(pick.added ? "find_added" : "find_get"))
                        color: getRow.parent.ink
                        font.pixelSize: 13; font.weight: Font.DemiBold; font.family: Theme.fontSans
                    }
                }
                MouseArea {
                    id: getMa
                    anchors.fill: parent
                    hoverEnabled: true
                    cursorShape: Qt.PointingHandCursor
                    onClicked: if (!pick.added) pick.addRequested()
                }
            }
        }
    }
}
