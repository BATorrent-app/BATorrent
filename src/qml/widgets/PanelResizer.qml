// SPDX-License-Identifier: MIT
// Copyright (c) 2024-2026 Mateus Cruz
// See LICENSE file for details

// The edge a side panel is dragged by. It sits on the panel's left edge, so
// dragging left widens the panel. The width stays between minimum and
// maximum, is saved under settingsKey when the drag ends, and a double click
// puts it back to the default.
import QtQuick

Item {
    id: rz
    property int defaultSize: 340
    property int minimum: 340
    property int maximum: 600
    property string settingsKey: ""
    // where the width is kept; the app's settings unless a test hands it another
    property var store: typeof settings !== "undefined" ? settings : null
    property int size: defaultSize
    readonly property bool dragging: ma.pressed

    function clamp(w) {
        var hi = Math.max(minimum, maximum)
        return Math.round(Math.max(minimum, Math.min(hi, w)))
    }
    function save() {
        if (store && settingsKey !== "") store.set(settingsKey, size)
    }

    // Kept as saved: whoever shows the panel clamps it (clamp(size)). Clamped
    // here, a maximum that follows the window would still be 0 before the
    // first layout and every saved width would come back as the minimum.
    Component.onCompleted: {
        if (!store || settingsKey === "") return
        var v = Number(store.get(settingsKey))
        if (v > 0) size = Math.round(v)
    }

    width: 6
    anchors.left: parent ? parent.left : undefined
    anchors.top: parent ? parent.top : undefined
    anchors.bottom: parent ? parent.bottom : undefined
    z: 10

    MouseArea {
        id: ma
        anchors.fill: parent
        cursorShape: Qt.SizeHorCursor
        hoverEnabled: true
        property real startX: 0
        property int startSize: 0
        onPressed: function (m) {
            startX = mapToItem(null, m.x, 0).x
            startSize = rz.clamp(rz.size)
        }
        onPositionChanged: function (m) {
            if (!pressed) return
            rz.size = rz.clamp(startSize + (startX - mapToItem(null, m.x, 0).x))
        }
        onReleased: rz.save()
        onDoubleClicked: { rz.size = rz.clamp(rz.defaultSize); rz.save() }
    }
}
