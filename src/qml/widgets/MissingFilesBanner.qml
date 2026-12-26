// SPDX-License-Identifier: MIT
// Copyright (c) 2024-2026 Mateus Cruz
// See LICENSE file for details

// The selected download's files were deleted or moved off disk: point it at
// where they live now (or a fresh folder to download into again) and check
// it, without hunting through the menu. In the narrow inspector the text
// goes on top and the buttons under it, wrapping: side by side there, the
// second button ran past the panel's edge ("Forçar v…").
import QtQuick
import QtQuick.Layouts
import "../theme"

Rectangle {
    id: banner
    property bool stacked: false     // the inspector beside the grid
    signal moveRequested()
    signal recheckRequested()

    implicitHeight: content.implicitHeight + Theme.sp4 * 2
    radius: Theme.rad(10)
    color: Qt.rgba(Theme.accent.r, Theme.accent.g, Theme.accent.b, 0.10)
    border.color: Qt.rgba(Theme.accent.r, Theme.accent.g, Theme.accent.b, 0.35)
    border.width: 1

    GridLayout {
        id: content
        anchors.fill: parent
        anchors.margins: Theme.sp4
        columns: banner.stacked ? 1 : 2
        columnSpacing: Theme.sp4
        rowSpacing: Theme.sp3
        ColumnLayout {
            Layout.fillWidth: true
            spacing: 2
            Text {
                text: (i18n.language, i18n.t("state_files_missing"))
                color: Theme.accentText; font.pixelSize: 13; font.weight: Font.Bold; font.family: Theme.fontSans
            }
            Text {
                Layout.fillWidth: true
                text: (i18n.language, i18n.t("missing_recover_msg"))
                color: Theme.t3; font.pixelSize: 11; font.family: Theme.fontSans
                wrapMode: Text.WordWrap
            }
        }
        Flow {
            id: actions
            Layout.fillWidth: banner.stacked
            Layout.preferredWidth: banner.stacked ? -1 : moveBtn.width + spacing + recheckBtn.width
            Layout.alignment: Qt.AlignVCenter
            spacing: 8
            Rectangle {
                id: moveBtn
                objectName: "missingMove"
                height: 28
                width: locTxt.implicitWidth + 22
                radius: Theme.rad(7)
                color: locMa.containsMouse ? Theme.hover : Theme.elev
                border.color: Theme.hair; border.width: 1
                Text { id: locTxt; anchors.centerIn: parent; text: (i18n.language, i18n.t("ctx_move_storage")); color: Theme.t1; font.pixelSize: 11; font.weight: Font.DemiBold; font.family: Theme.fontSans }
                MouseArea { id: locMa; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: banner.moveRequested() }
            }
            Rectangle {
                id: recheckBtn
                objectName: "missingRecheck"
                height: 28
                width: reTxt.implicitWidth + 22
                radius: Theme.rad(7)
                color: reMa.containsMouse ? Qt.darker(Theme.accent, 1.1) : Theme.accent
                Text { id: reTxt; anchors.centerIn: parent; text: (i18n.language, i18n.t("ctx_force_recheck")); color: "#ffffff"; font.pixelSize: 11; font.weight: Font.DemiBold; font.family: Theme.fontSans }
                MouseArea { id: reMa; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: banner.recheckRequested() }
            }
        }
    }
}
