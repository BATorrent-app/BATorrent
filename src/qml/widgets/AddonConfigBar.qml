// SPDX-License-Identifier: MIT
// Copyright (c) 2024-2026 Mateus Cruz
// See LICENSE file for details

// While an addon is being set up in the browser: what to do there, and the
// link it gave as soon as it is copied.
import QtQuick
import QtQuick.Layouts
import "../theme"

Rectangle {
    id: bar
    property var api                // the `addons` bridge
    property bool onStage: false    // beside a title's art, which is dark in every theme
    readonly property bool failed: !!api && (api.configError || "").length > 0

    visible: !!api && (api.configuring || "").length > 0
    implicitHeight: visible ? row.implicitHeight + 20 : 0
    radius: Theme.rad(8)
    color: onStage ? Theme.stageField : Theme.field
    border.width: 1
    border.color: onStage ? Theme.stageEdge : Theme.hair

    RowLayout {
        id: row
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.verticalCenter: parent.verticalCenter
        anchors.leftMargin: 12
        anchors.rightMargin: 8
        spacing: 10
        Text {
            objectName: "configText"
            Layout.fillWidth: true
            text: !bar.api ? "" : bar.failed ? bar.api.configError
                : (i18n.language, i18n.t(bar.api.configReady ? "addon_cfg_ready" : "addon_cfg_waiting"))
                      .arg(bar.api.configuringName)
            textFormat: Text.PlainText
            wrapMode: Text.WordWrap
            color: bar.onStage ? Theme.stageT2 : Theme.t2
            font.pixelSize: 12
            font.family: Theme.fontSans
        }
        BtnFlat {
            objectName: "useLink"
            visible: !!bar.api && bar.api.configReady
            sm: true
            primary: true
            text: (i18n.language, i18n.t("addon_cfg_use"))
            onClicked: bar.api.useCopiedLink()
        }
        IconImg {
            src: "qrc:/icons/close.svg"
            s: 12
            tint: bar.onStage ? Theme.stageT2 : Theme.t3
            MouseArea {
                anchors.fill: parent
                anchors.margins: -8
                cursorShape: Qt.PointingHandCursor
                onClicked: bar.api.dropConfig()
            }
        }
    }
}
