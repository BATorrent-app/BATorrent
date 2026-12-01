// SPDX-License-Identifier: MIT
// Copyright (c) 2024-2026 Mateus Cruz
// See LICENSE file for details

// Files pane for the detail panel. Data: session.selectedFiles, a tree of
// { name, path, dir, depth, fileIndex, size, progress, priority, files, wanted }
// where a folder's numbers cover everything under it. A folder's tick or
// priority applies to every file under it.
import QtQuick
import QtQuick.Layouts
import QtQuick.Controls.Basic
import "../theme"

ColumnLayout {
    id: pane
    property var files: []
    signal renameFile(int idx, string current)
    property int menuRow: -1
    spacing: 0

    property var collapsed: ({})
    readonly property string owner: typeof session !== "undefined" ? session.selectedInfoHash : ""
    onOwnerChanged: collapsed = ({})

    FileTreeCompute { id: compute }
    readonly property var shown: compute.shownRows(files, collapsed)

    function toggleCollapsed(path) {
        var c = Object.assign({}, collapsed)
        c[path] = c[path] !== true
        collapsed = c
    }
    function setPriority(row, p) { session.setSelectedFilesPriority(compute.filesUnder(files, row), p) }
    function toggleWanted(row) { setPriority(row, files[row].wanted === 0 ? 4 : 0) }

    function priName(p) {
        switch (p) {
        case -1: return (i18n.language, i18n.t("priority_mixed"))
        case 0: return (i18n.language, i18n.t("priority_skip"))
        case 1: return (i18n.language, i18n.t("priority_low"))
        case 7: return (i18n.language, i18n.t("priority_high"))
        }
        return (i18n.language, i18n.t("priority_normal"))
    }

    // shared right-click menu: rename a file, set the priority of a file or a whole folder
    BatMenu {
        id: fileMenu
        implicitWidth: 200
        readonly property bool onFile: pane.menuRow >= 0 && pane.menuRow < pane.files.length && !pane.files[pane.menuRow].dir
        BatMenuItem {
            enabled: fileMenu.onFile
            hideWhenDisabled: true
            text: (i18n.language, i18n.t("ctx_rename"))
            onTriggered: { var r = pane.files[pane.menuRow]; pane.renameFile(r.fileIndex, r.path) }
        }
        BatMenuSep { visible: fileMenu.onFile; height: visible ? implicitHeight : 0 }
        BatMenuItem { text: (i18n.language, i18n.t("priority_skip"));   onTriggered: pane.setPriority(pane.menuRow, 0) }
        BatMenuItem { text: (i18n.language, i18n.t("priority_low"));    onTriggered: pane.setPriority(pane.menuRow, 1) }
        BatMenuItem { text: (i18n.language, i18n.t("priority_normal")); onTriggered: pane.setPriority(pane.menuRow, 4) }
        BatMenuItem { text: (i18n.language, i18n.t("priority_high"));   onTriggered: pane.setPriority(pane.menuRow, 7) }
    }

    Rectangle {
        Layout.fillWidth: true
        Layout.preferredHeight: 30
        color: "transparent"
        Rectangle { anchors.bottom: parent.bottom; width: parent.width; height: 1; color: Theme.hair }
        RowLayout {
            anchors.fill: parent; anchors.leftMargin: Theme.sp5; anchors.rightMargin: Theme.sp5
            Text { text: (i18n.language, i18n.t("search_col_name2")); Layout.fillWidth: true; color: Theme.t4; font.pixelSize: 10; font.weight: Font.DemiBold; font.letterSpacing: 0.6; font.family: Theme.fontSans }
            Text { text: (i18n.language, i18n.t("detailfiles_progress")); Layout.preferredWidth: 128; color: Theme.t4; font.pixelSize: 10; font.weight: Font.DemiBold; font.letterSpacing: 0.6; font.family: Theme.fontSans }
            Text { text: (i18n.language, i18n.t("search_col_size2")); Layout.preferredWidth: 74; horizontalAlignment: Text.AlignRight; color: Theme.t4; font.pixelSize: 10; font.weight: Font.DemiBold; font.letterSpacing: 0.6; font.family: Theme.fontSans }
            Text { text: (i18n.language, i18n.t("detailfiles_priority")); Layout.preferredWidth: 70; color: Theme.t4; font.pixelSize: 10; font.weight: Font.DemiBold; font.letterSpacing: 0.6; font.family: Theme.fontSans }
        }
    }
    Text {
        visible: pane.files.length === 0
        Layout.fillWidth: true; Layout.topMargin: 18
        horizontalAlignment: Text.AlignHCenter
        text: (i18n.language, i18n.t("detailfiles_empty")); color: Theme.t4; font.pixelSize: 11; font.family: Theme.fontSans
    }
    ListView {
        Layout.fillWidth: true; Layout.fillHeight: true; clip: true; model: pane.shown
        visible: pane.files.length > 0
        boundsBehavior: Flickable.StopAtBounds
        delegate: Rectangle {
            id: row
            readonly property var f: pane.files[modelData]
            width: ListView.view.width; height: 34
            color: rowMa.containsMouse ? Theme.hover : "transparent"
            Rectangle { anchors.bottom: parent.bottom; width: parent.width; height: 1; color: Theme.hairSoft }
            MouseArea {
                id: rowMa
                anchors.fill: parent; hoverEnabled: true
                acceptedButtons: Qt.LeftButton | Qt.RightButton
                onDoubleClicked: {
                    if (row.f.dir) pane.toggleCollapsed(row.f.path)
                    else pane.renameFile(row.f.fileIndex, row.f.path)
                }
                onClicked: function(mouse) {
                    if (mouse.button === Qt.RightButton) { pane.menuRow = modelData; fileMenu.popup() }
                }
            }
            RowLayout {
                anchors.fill: parent; anchors.leftMargin: Theme.sp5; anchors.rightMargin: Theme.sp5; spacing: 12
                RowLayout {
                    Layout.fillWidth: true
                    Layout.leftMargin: row.f.depth * 16
                    spacing: 8
                    TChk {
                        Layout.alignment: Qt.AlignVCenter
                        on: row.f.files > 0 && row.f.wanted === row.f.files
                        partial: row.f.wanted > 0 && row.f.wanted < row.f.files
                        onToggled: pane.toggleWanted(modelData)
                    }
                    TreeChevron {
                        Layout.alignment: Qt.AlignVCenter
                        dir: row.f.dir
                        collapsed: pane.collapsed[row.f.path] === true
                        onToggled: pane.toggleCollapsed(row.f.path)
                    }
                    IconImg {
                        Layout.alignment: Qt.AlignVCenter
                        src: row.f.dir ? "qrc:/icons/folder.svg" : "qrc:/icons/file.svg"
                        tint: row.f.dir ? Theme.amber : Theme.t3
                        s: 13
                    }
                    Text {
                        text: row.f.name; Layout.fillWidth: true
                        color: row.f.wanted === 0 ? Theme.t3 : Theme.t1
                        font.pixelSize: 12; font.weight: row.f.dir ? Font.DemiBold : Font.Normal
                        font.family: Theme.fontSans; elide: Text.ElideMiddle
                    }
                }
                RowLayout {
                    Layout.preferredWidth: 128; spacing: 9
                    Rectangle {
                        Layout.fillWidth: true; Layout.preferredHeight: 5; radius: Theme.rad(3); color: Theme.track; clip: true
                        Rectangle { anchors.left: parent.left; height: parent.height; width: parent.width * (row.f.progress || 0); radius: Theme.rad(3); color: Theme.down }
                    }
                    Text { text: Math.floor((row.f.progress || 0) * 100) + "%"; Layout.preferredWidth: 34; horizontalAlignment: Text.AlignRight; color: Theme.t2; font.pixelSize: 11; font.family: Theme.fontSans; font.features: Theme.tnum }
                }
                Text { text: row.f.size; Layout.preferredWidth: 74; horizontalAlignment: Text.AlignRight; color: Theme.t3; font.pixelSize: 11; font.family: Theme.fontSans }
                Text {
                    text: pane.priName(row.f.priority); Layout.preferredWidth: 70
                    color: row.f.priority === 0 ? Theme.t4 : row.f.priority === 7 ? Theme.accentText : Theme.t2
                    font.pixelSize: 11; font.family: Theme.fontSans
                }
            }
        }
    }
}
