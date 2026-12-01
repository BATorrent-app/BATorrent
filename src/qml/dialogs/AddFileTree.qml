// SPDX-License-Identifier: MIT
// Copyright (c) 2024-2026 Mateus Cruz
// See LICENSE file for details

// Every file of the Add download window's single item, as a tree. A folder
// ticks everything under it and folds away; the ticks live in the window,
// shared with the groups above.
import QtQuick
import QtQuick.Layouts
import "../theme"
import "../widgets"

Item {
    id: tree
    property var host: null
    property var rows: []
    property bool divider: false

    property var collapsed: ({})
    onRowsChanged: collapsed = ({})

    FileTreeCompute { id: compute }
    readonly property var under: {
        var out = []
        for (var i = 0; i < rows.length; ++i) out.push(compute.filesUnder(rows, i))
        return out
    }
    readonly property var shown: compute.shownRows(rows, collapsed)
    function toggleCollapsed(path) {
        var c = Object.assign({}, collapsed)
        c[path] = c[path] !== true
        collapsed = c
    }

    implicitHeight: visible ? Math.min(shown.length * 36, 288) + (divider ? 1 : 0) : 0
    height: implicitHeight

    Rectangle { visible: tree.divider; width: parent.width; height: 1; color: Theme.hairSoft }

    ListView {
        y: tree.divider ? 1 : 0
        width: parent.width
        height: parent.height - y
        clip: true
        model: tree.shown
        boundsBehavior: Flickable.StopAtBounds
        delegate: Item {
            width: ListView.view.width
            height: 36
            readonly property var row: tree.rows[modelData]
            readonly property var files: tree.under[modelData] || []
            readonly property int on: tree.host.selRev >= 0 ? tree.host.countOn(files) : 0
            RowLayout {
                anchors.fill: parent
                anchors.leftMargin: 14 + row.depth * 18
                anchors.rightMargin: 14
                spacing: 10
                TChk {
                    Layout.alignment: Qt.AlignVCenter
                    on: files.length > 0 && parent.parent.on === files.length
                    partial: parent.parent.on > 0 && parent.parent.on < files.length
                    onToggled: function (v) { tree.host.setFiles(files, parent.parent.on === 0) }
                }
                TreeChevron {
                    Layout.alignment: Qt.AlignVCenter
                    dir: row.dir
                    collapsed: tree.collapsed[row.path] === true
                    onToggled: tree.toggleCollapsed(row.path)
                }
                IconImg {
                    Layout.alignment: Qt.AlignVCenter
                    src: row.dir ? "qrc:/icons/folder.svg" : "qrc:/icons/file.svg"
                    tint: row.dir ? Theme.amber : Theme.t3
                    s: 13
                }
                Text {
                    Layout.fillWidth: true
                    text: row.name
                    color: Theme.t1
                    font.pixelSize: 13; font.weight: row.dir ? Font.DemiBold : Font.Medium
                    font.family: Theme.fontSans
                    elide: Text.ElideMiddle
                }
                Text {
                    visible: !row.dir
                    text: row.size
                    color: Theme.t4; font.pixelSize: 13; font.family: Theme.fontSans; font.features: Theme.tnum
                }
            }
        }
    }
}
