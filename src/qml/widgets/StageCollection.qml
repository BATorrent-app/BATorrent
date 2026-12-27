// SPDX-License-Identifier: MIT
// Copyright (c) 2024-2026 Mateus Cruz
// See LICENSE file for details

// The other films of a collection, under a title's own words: small tiles, or
// their names in one line when the window is too short for pictures.
import QtQuick
import QtQuick.Layouts
import "../theme"

ColumnLayout {
    id: strip
    property string label
    property var items: []
    property bool pictures: true
    signal activated(var item)

    visible: items.length > 0
    spacing: 10

    function names() {
        return items.map(function (it, i) {
            return "<a href='" + i + "' style='text-decoration:none'>"
                 + (it.title || "").replace(/&/g, "&amp;").replace(/</g, "&lt;") + "</a>"
        }).join(", ")
    }

    Text {
        objectName: "collectionNames"
        Layout.fillWidth: true
        textFormat: Text.StyledText
        text: "<font color='" + Theme.stageT4 + "'>" + strip.label.replace(/&/g, "&amp;").replace(/</g, "&lt;")
              + "</font>" + (strip.pictures ? "" : "&nbsp;&nbsp;" + strip.names())
        color: Theme.stageT2
        linkColor: Theme.stageT2
        font.pixelSize: 13
        font.family: Theme.fontSans
        elide: Text.ElideRight
        onLinkActivated: function (i) { strip.activated(strip.items[Number(i)]) }
        HoverHandler { cursorShape: parent.hoveredLink.length > 0 ? Qt.PointingHandCursor : Qt.ArrowCursor }
    }
    ListView {
        id: view
        objectName: "collectionTiles"
        // All of them when they fit; else the last one shown is cut in half,
        // which says there is more. Never a sliver.
        readonly property int step: 156 + spacing
        readonly property int whole: Math.max(1, Math.floor((strip.width + spacing) / step))
        // a maximum, not a fixed width: that would hold the strip open when the window shrinks
        Layout.fillWidth: true
        Layout.minimumWidth: 0
        Layout.maximumWidth: count <= whole ? count * step - spacing
            : (strip.width >= whole * step + 78 ? whole : Math.max(1, whole - 1)) * step + 78
        Layout.preferredHeight: 114
        visible: strip.pictures
        orientation: ListView.Horizontal
        spacing: 10
        clip: true
        boundsBehavior: Flickable.StopAtBounds
        model: strip.pictures ? strip.items : []
        delegate: TitleTile {
            required property var modelData
            width: 156
            item: modelData
            metaInk: Theme.stageT2
            watchlistEnabled: false
            onActivated: strip.activated(modelData)
        }
    }
}
