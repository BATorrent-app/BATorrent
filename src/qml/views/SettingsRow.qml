// SPDX-License-Identifier: MIT
// Copyright (c) 2024-2026 Mateus Cruz
// See LICENSE file for details

// One settings row: label/note/badge on the left, a type-driven control on
// the right. `sw` is the owning SettingsView; dialogs it can't own are signals.
// Controls live in SettingsThemeControls / SettingsFieldControls / SettingsVpnCard.
import QtQuick
import QtQuick.Layouts
import "../theme"
import "../widgets"

ColumnLayout {
    id: rowRoot
    property var sw
    signal colorPickRequested(string role, color cur)
    signal bgImageRequested()          // the window picture of a theme of one's own
    signal userImageRequested()        // "My image" behind a built-in theme
    property var field
    property bool showDivider: true
    property bool isLast: false
    spacing: 0

    readonly property bool rowVisible: (!field.userThemeOnly || Theme.isUser)
                                       && (!field.userImageOnly || (Theme.backgroundMode === "user" && !Theme.isUser))
                                       && (!field.winOnly || Qt.platform.os === "windows")
                                       && field.hidden !== true
    // draws its own cards instead of a label and a control
    readonly property bool ownPage: field.type === "vpn" || field.type === "addons"
    visible: rowVisible
    Layout.preferredHeight: rowVisible ? -1 : 0

    SettingsThemeControls {
        id: themeCtrls
        field: rowRoot.field
        sw: rowRoot.sw
        host: rowRoot
    }
    SettingsFieldControls {
        id: fieldCtrls
        field: rowRoot.field
        sw: rowRoot.sw
    }

    RowLayout {
        id: srow
        visible: field.type !== "warning" && !ownPage
        Layout.fillWidth: true
        Layout.topMargin: Theme.sp4 + 2
        Layout.bottomMargin: Theme.sp4 + 2
        Layout.minimumHeight: 36
        spacing: Theme.sp6

        // a row that belongs to the one above it ("Your image" under Theme)
        Rectangle {
            visible: field.sub === true
            Layout.preferredWidth: 2
            Layout.fillHeight: true
            Layout.leftMargin: 6
            Layout.rightMargin: -Theme.sp6 + 18
            color: Theme.hair
        }

        ColumnLayout {
            Layout.fillWidth: true
            Layout.minimumWidth: 200
            spacing: 4
            RowLayout {
                spacing: Theme.sp2
                Layout.fillWidth: true
                Text {
                    text: field.label
                    color: Theme.t1
                    font.pixelSize: 16
                    font.weight: Font.Medium
                    font.family: Theme.fontSans
                    wrapMode: Text.WordWrap
                    lineHeight: 1.2
                    Layout.fillWidth: true
                }
                Rectangle {
                    visible: field.badge !== undefined
                    implicitWidth: bdg.implicitWidth + 16
                    implicitHeight: 22
                    radius: Theme.rad(999)
                    color: Theme.field
                    border.color: Theme.hair
                    border.width: 1
                    Text { id: bdg; anchors.centerIn: parent; text: field.badge || ""; color: Theme.t3; font.pixelSize: 12; font.family: Theme.fontSans; font.features: Theme.tnum }
                }
            }
            Text {
                visible: field.note !== undefined
                Layout.fillWidth: true
                text: field.note || ""
                color: Theme.t3
                font.pixelSize: 14
                font.family: Theme.fontSans
                wrapMode: Text.WordWrap
                lineHeight: 1.4
            }
        }

        Loader {
            id: ctrl
            Layout.alignment: Qt.AlignRight | Qt.AlignVCenter
            visible: field.type !== "warning"
            sourceComponent: {
                switch (field.type) {
                case "toggle": return themeCtrls.toggle
                case "path": return fieldCtrls.path
                case "timerange": return fieldCtrls.timerange
                case "days": return fieldCtrls.days
                case "langlist": return fieldCtrls.langlist
                case "number": return fieldCtrls.number
                case "text": return fieldCtrls.text
                case "password": return fieldCtrls.text
                case "select": return fieldCtrls.select
                case "segmented": return fieldCtrls.segmented
                case "appicon": return themeCtrls.appicon
                case "debrid": return fieldCtrls.debrid
                case "debridtoken": return fieldCtrls.debridtoken
                case "button": return fieldCtrls.button
                case "updates": return fieldCtrls.updates
                case "iface": return fieldCtrls.iface
                case "userimage": return themeCtrls.userimage
                }
                return null
            }
        }
    }

    // the theme picker and the theme editor sit under their label, across the row
    Loader {
        visible: field.type === "appearance" || field.type === "editor"
        active: visible
        Layout.fillWidth: true
        Layout.topMargin: -2
        Layout.bottomMargin: Theme.sp5
        sourceComponent: field.type === "appearance" ? themeCtrls.appearance
                       : field.type === "editor" ? themeCtrls.editor : null
    }

    RowLayout {
        visible: field.type === "warning"
        Layout.fillWidth: true
        Layout.topMargin: 16
        Layout.bottomMargin: 16
        spacing: Theme.sp3
        IconImg { src: "qrc:/icons/triangle-alert.svg"; tint: Theme.amber; s: 17; Layout.alignment: Qt.AlignTop; Layout.topMargin: 2 }
        Text {
            Layout.fillWidth: true
            visible: field.type === "warning"
            text: field.text || ""
            color: Theme.t2
            font.pixelSize: 14
            font.family: Theme.fontSans
            wrapMode: Text.WordWrap
            lineHeight: 1.4
        }
    }

    Loader {
        visible: rowRoot.ownPage
        active: rowRoot.ownPage
        Layout.fillWidth: true
        Layout.topMargin: 12
        Layout.bottomMargin: 12
        sourceComponent: field.type === "vpn" ? vpnComp : field.type === "addons" ? addonsComp : null
    }
    Component {
        id: vpnComp
        SettingsVpnCard { width: rowRoot.width }
    }
    Component {
        id: addonsComp
        SettingsAddons { width: rowRoot.width }
    }

    Rectangle { visible: showDivider; Layout.fillWidth: true; Layout.preferredHeight: 1; color: Theme.hairSoft }
}
