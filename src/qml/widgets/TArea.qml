// SPDX-License-Identifier: MIT
// Copyright (c) 2024-2026 Mateus Cruz
// See LICENSE file for details

// Multi-line text field.
import QtQuick
import QtQuick.Controls.Basic
import "../theme"

Rectangle {
    id: ta
    property alias text: input.text
    property alias placeholder: input.placeholderText
    property bool wrap: true

    implicitWidth: 400
    implicitHeight: 88
    radius: Theme.rad(8)
    color: Theme.field
    border.color: input.activeFocus ? Theme.fieldFocus : Theme.hair
    border.width: 1

    ScrollView {
        anchors.fill: parent
        anchors.margins: 11
        clip: true

        TextArea {
            id: input
            color: Theme.t1
            placeholderTextColor: Theme.t4
            font.pixelSize: 12
            font.family: Theme.fontMono
            wrapMode: ta.wrap ? TextArea.Wrap : TextArea.NoWrap
            background: null
            padding: 0
        }
    }

    // The whole box is the text box: a text cursor over all of it, and the
    // edit menu on a right click anywhere (left clicks go to the text).
    property alias field: input
    property alias editMenu: editMenu
    property alias textCursorArea: textCursorArea
    MouseArea {
        id: textCursorArea
        anchors.fill: parent
        acceptedButtons: Qt.RightButton
        cursorShape: Qt.IBeamCursor
        onClicked: function (m) { editMenu.openAt(ta, m.x, m.y) }
    }
    EditMenu { id: editMenu; target: input }
}
