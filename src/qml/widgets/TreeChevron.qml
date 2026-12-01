// SPDX-License-Identifier: MIT
// Copyright (c) 2024-2026 Mateus Cruz
// See LICENSE file for details

// A folder row's expand/collapse toggle. A file row keeps the empty slot so
// a folder and a file at one depth line their names up.
import QtQuick
import "../theme"

Item {
    id: chev
    property bool dir: false
    property bool collapsed: false
    signal toggled()

    implicitWidth: 14
    implicitHeight: 14

    IconImg {
        anchors.centerIn: parent
        visible: chev.dir
        src: "qrc:/icons/chevron.svg"
        tint: chevMa.containsMouse ? Theme.t1 : Theme.t3
        s: 12
        rotation: chev.collapsed ? -90 : 0
        Behavior on rotation { NumberAnimation { duration: Theme.durFast; easing.type: Theme.easeOut } }
    }
    MouseArea {
        id: chevMa
        anchors.fill: parent
        anchors.margins: -5
        enabled: chev.dir
        hoverEnabled: chev.dir
        cursorShape: Qt.PointingHandCursor
        onClicked: chev.toggled()
    }
}
