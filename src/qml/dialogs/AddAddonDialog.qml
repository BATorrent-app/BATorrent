// SPDX-License-Identifier: MIT
// Copyright (c) 2024-2026 Mateus Cruz
// See LICENSE file for details

// Add-addon dialog, backed by QmlAddonBridge (`addons`).
import QtQuick
import QtQuick.Layouts
import "../theme"
import "../widgets"

BatDialog {
    id: dlg
    title: (i18n.language, i18n.t("addon_heading"))
    cardW: 560
    cardH: 600
    okText: (i18n.language, i18n.t("release_notes_close"))
    showCancel: false
    footHint: errorText.length > 0 ? errorText : (i18n.language, i18n.t("addon_trust_warn"))

    property string errorText: ""
    readonly property var addonsApi: typeof addons !== "undefined" ? addons : null

    Connections {
        target: dlg.addonsApi
        ignoreUnknownSignals: true
        function onError(message) { dlg.errorText = message }
    }

    // 1. eyebrow + title + sub
    ColumnLayout {
        Layout.fillWidth: true
        spacing: Theme.sp1
        Eyebrow { text: (i18n.language, i18n.t("addon_eyebrow2")); red: true }
        Text {
            text: (i18n.language, i18n.t("addon_heading2"))
            color: Theme.t1
            font.pixelSize: 19
            font.weight: Font.DemiBold
            font.letterSpacing: -0.3
            font.family: Theme.fontSans
        }
        Text {
            Layout.fillWidth: true
            Layout.maximumWidth: 460
            wrapMode: Text.WordWrap
            text: (i18n.language, i18n.t("addon_intro"))
            color: Theme.t3
            font.pixelSize: 12
            font.family: Theme.fontSans
        }
        Text {
            Layout.fillWidth: true
            Layout.maximumWidth: 460
            wrapMode: Text.WordWrap
            text: (i18n.language, i18n.t("addon_keys_note"))
            color: Theme.t4
            font.pixelSize: 11
            font.family: Theme.fontSans
        }
        Text {
            Layout.fillWidth: true
            Layout.maximumWidth: 460
            wrapMode: Text.WordWrap
            text: (i18n.language, i18n.t("addon_oob_note"))
            color: Theme.t4
            font.pixelSize: 11
            font.family: Theme.fontSans
        }
    }

    // 2. install via manifest URL
    ColumnLayout {
        Layout.fillWidth: true
        spacing: 7
        Text { text: (i18n.language, i18n.t("addon_manifest_url")); color: Theme.t3; font.pixelSize: 11; font.weight: Font.DemiBold; font.family: Theme.fontSans }
        RowLayout {
            Layout.fillWidth: true
            spacing: Theme.sp2
            TFld {
                id: urlFld
                Layout.fillWidth: true
                mono: true
                placeholder: "https://addon.exemplo.com/manifest.json"
                onEdited: function(t) { dlg.installUrl(t) }
            }
            BtnFlat { primary: true; text: (i18n.language, i18n.t("addon_install_btn")); onClicked: dlg.installUrl(urlFld.text) }
        }
    }

    function installUrl(u) {
        var url = (u || "").trim()
        if (url.length === 0 || !dlg.addonsApi) return
        dlg.errorText = ""
        dlg.addonsApi.addAddon(url)
        urlFld.text = ""
    }

    AddonConfigBar {
        Layout.fillWidth: true
        api: dlg.addonsApi
    }

    // 3. installed addons
    ColumnLayout {
        Layout.fillWidth: true
        spacing: Theme.sp2
        Text {
            text: (i18n.language, i18n.t("addon_installed2"))
            color: Theme.t4
            font.pixelSize: 10; font.weight: Font.Bold; font.letterSpacing: 0.8
            font.family: Theme.fontSans; font.capitalization: Font.AllUppercase
        }

        // empty state
        Rectangle {
            Layout.fillWidth: true
            visible: !dlg.addonsApi || dlg.addonsApi.installed.length === 0
            implicitHeight: 56
            radius: Theme.rad(11)
            color: Theme.panel
            border.color: Theme.hair
            border.width: 1
            Text {
                anchors.centerIn: parent
                text: (i18n.language, i18n.t("addon_none_installed"))
                color: Theme.t4; font.pixelSize: 12; font.family: Theme.fontSans
            }
        }

        Rectangle {
            Layout.fillWidth: true
            visible: dlg.addonsApi && dlg.addonsApi.installed.length > 0
            radius: Theme.rad(11)
            color: Theme.panel
            border.color: Theme.hair
            border.width: 1
            implicitHeight: instCol.implicitHeight

            ColumnLayout {
                id: instCol
                anchors.left: parent.left; anchors.right: parent.right
                anchors.leftMargin: 14; anchors.rightMargin: 14
                spacing: 0

                Repeater {
                    model: dlg.addonsApi ? dlg.addonsApi.installed : []
                    delegate: ColumnLayout {
                        required property var modelData
                        required property int index
                        Layout.fillWidth: true
                        spacing: 0

                        RowLayout {
                            Layout.fillWidth: true
                            Layout.topMargin: 12
                            Layout.bottomMargin: 12
                            spacing: 12

                            Rectangle {
                                Layout.preferredWidth: 36; Layout.preferredHeight: 36
                                radius: Theme.rad(9); color: Theme.field
                                border.color: Theme.hair; border.width: 1
                                IconImg { anchors.centerIn: parent; src: "qrc:/icons/rss.svg"; tint: Theme.accentText; s: 18 }
                            }
                            ColumnLayout {
                                Layout.fillWidth: true
                                spacing: 2
                                Text { text: modelData.name; color: Theme.t1; font.pixelSize: 13; font.weight: Font.DemiBold; font.family: Theme.fontSans; elide: Text.ElideRight; Layout.fillWidth: true }
                                Text {
                                    visible: modelData.description.length > 0
                                    text: modelData.description; color: Theme.t4; font.pixelSize: 11; font.family: Theme.fontSans
                                    elide: Text.ElideRight; Layout.fillWidth: true
                                }
                                Text {
                                    visible: modelData.types.length > 0
                                    text: modelData.types; color: Theme.t4; font.pixelSize: 10; font.family: Theme.fontSans; font.features: Theme.tnum
                                }
                            }
                            TToggle {
                                on: modelData.enabled
                                onToggled: function(v) { if (dlg.addonsApi) dlg.addonsApi.setEnabled(index, v) }
                            }
                            BtnFlat { sm: true; text: (i18n.language, i18n.t("addon_configure_btn")); onClicked: if (dlg.addonsApi) dlg.addonsApi.configure(modelData.url) }
                            BtnFlat { sm: true; text: (i18n.language, i18n.t("addon_remove")); onClicked: if (dlg.addonsApi) dlg.addonsApi.removeAddon(index) }
                        }
                        Rectangle { visible: index < (dlg.addonsApi ? dlg.addonsApi.installed.length - 1 : 0); Layout.fillWidth: true; Layout.preferredHeight: 1; color: Theme.hairSoft }
                    }
                }
            }
        }
    }

    // 4. suggested (from bridge)
    ColumnLayout {
        Layout.fillWidth: true
        spacing: Theme.sp2
        Text {
            text: (i18n.language, i18n.t("addon_suggested2"))
            color: Theme.t4
            font.pixelSize: 10; font.weight: Font.Bold; font.letterSpacing: 0.8
            font.family: Theme.fontSans; font.capitalization: Font.AllUppercase
        }

        Rectangle {
            Layout.fillWidth: true
            radius: Theme.rad(11)
            color: Theme.panel
            border.color: Theme.hair
            border.width: 1
            implicitHeight: sugCol.implicitHeight

            ColumnLayout {
                id: sugCol
                anchors.left: parent.left; anchors.right: parent.right
                anchors.leftMargin: 14; anchors.rightMargin: 14
                spacing: 0

                Repeater {
                    model: dlg.addonsApi ? dlg.addonsApi.suggested : []
                    delegate: ColumnLayout {
                        required property var modelData
                        required property int index
                        Layout.fillWidth: true
                        spacing: 0

                        RowLayout {
                            Layout.fillWidth: true
                            Layout.topMargin: 12; Layout.bottomMargin: 12
                            spacing: 12

                            Rectangle {
                                Layout.preferredWidth: 36; Layout.preferredHeight: 36
                                radius: Theme.rad(9); color: Theme.field
                                border.color: Theme.hair; border.width: 1
                                IconImg { anchors.centerIn: parent; src: "qrc:/icons/rss.svg"; tint: Theme.accentText; s: 18 }
                            }
                            ColumnLayout {
                                Layout.fillWidth: true
                                spacing: 2
                                RowLayout {
                                    Layout.fillWidth: true
                                    spacing: 6
                                    Text { text: modelData.name; color: Theme.t1; font.pixelSize: 13; font.weight: Font.DemiBold; font.family: Theme.fontSans }
                                    Rectangle {
                                        visible: !!(modelData.lang && modelData.lang.length)
                                        implicitWidth: langBadge.implicitWidth + 10
                                        implicitHeight: 16
                                        radius: Theme.rad(4)
                                        color: Qt.rgba(Theme.accent.r, Theme.accent.g, Theme.accent.b, 0.18)
                                        Text {
                                            id: langBadge; anchors.centerIn: parent
                                            text: (modelData.lang || "").toUpperCase()
                                            color: Theme.accent; font.pixelSize: 9; font.weight: Font.DemiBold
                                            font.family: Theme.fontSans
                                        }
                                    }
                                    Rectangle {
                                        visible: !!(modelData.needsDebrid || modelData.needsConfig)
                                        implicitWidth: keyBadge.implicitWidth + 10
                                        implicitHeight: 16
                                        radius: Theme.rad(4)
                                        color: "#22f5a623"
                                        Text {
                                            id: keyBadge; anchors.centerIn: parent
                                            text: modelData.needsDebrid
                                                  ? (i18n.language, i18n.t("addon_badge_debrid"))
                                                  : (i18n.language, i18n.t("addon_badge_key"))
                                            color: "#f5a623"; font.pixelSize: 9; font.weight: Font.DemiBold
                                            font.family: Theme.fontSans
                                        }
                                    }
                                }
                                Text {
                                    Layout.fillWidth: true
                                    text: (i18n.language, modelData.descKey && modelData.descKey.length
                                           ? i18n.t(modelData.descKey) : modelData.description)
                                    color: Theme.t4; font.pixelSize: 11; font.family: Theme.fontSans
                                    elide: Text.ElideRight; wrapMode: Text.WordWrap; maximumLineCount: 2
                                }
                            }
                            Row {
                                visible: modelData.installed
                                spacing: 6
                                IconImg { anchors.verticalCenter: parent.verticalCenter; src: "qrc:/icons/play.svg"; tint: Theme.up; s: 14 }
                                Text { anchors.verticalCenter: parent.verticalCenter; text: (i18n.language, i18n.t("addon_installed_chip")); color: Theme.up; font.pixelSize: 11; font.family: Theme.fontSans }
                            }
                            // Free install
                            BtnFlat {
                                visible: !modelData.installed && !modelData.needsConfig && modelData.url && modelData.url.length
                                sm: true
                                text: (i18n.language, i18n.t("addon_install_btn"))
                                onClicked: if (dlg.addonsApi) dlg.addonsApi.addAddon(modelData.url)
                            }
                            // Keyed / configurable: open vendor page, then paste the install URL above
                            BtnFlat {
                                visible: !modelData.installed && modelData.needsConfig && modelData.configureUrl && modelData.configureUrl.length
                                sm: true
                                primary: true
                                text: (i18n.language, i18n.t("addon_configure_btn"))
                                onClicked: {
                                    Qt.openUrlExternally(modelData.configureUrl)
                                    dlg.errorText = i18n.t("addon_configure_hint")
                                }
                            }
                        }
                        Rectangle { visible: index < (dlg.addonsApi ? dlg.addonsApi.suggested.length - 1 : 0); Layout.fillWidth: true; Layout.preferredHeight: 1; color: Theme.hairSoft }
                    }
                }
            }
        }
    }

    // 5. auto-trackers + torrent search
    ColumnLayout {
        Layout.fillWidth: true
        spacing: Theme.sp2
        Text {
            text: (i18n.language, i18n.t("addon_automatic"))
            color: Theme.t4
            font.pixelSize: 10; font.weight: Font.Bold; font.letterSpacing: 0.8
            font.family: Theme.fontSans; font.capitalization: Font.AllUppercase
        }

        Rectangle {
            Layout.fillWidth: true
            radius: Theme.rad(11)
            color: Theme.panel
            border.color: Theme.hair
            border.width: 1
            implicitHeight: autoCol.implicitHeight

            ColumnLayout {
                id: autoCol
                anchors.left: parent.left; anchors.right: parent.right
                anchors.leftMargin: 14; anchors.rightMargin: 14
                spacing: 0

                RowLayout {
                    Layout.fillWidth: true
                    Layout.topMargin: 12; Layout.bottomMargin: 12
                    spacing: 12
                    ColumnLayout {
                        Layout.fillWidth: true
                        spacing: 2
                        Text { text: (i18n.language, i18n.t("addon_auto_trackers2")); color: Theme.t1; font.pixelSize: 13; font.family: Theme.fontSans }
                        Text { text: (dlg.addonsApi ? dlg.addonsApi.trackerCount : 0) + " " + (i18n.language, i18n.t("word_trackers_loaded")); color: Theme.t4; font.pixelSize: 11; font.family: Theme.fontSans }
                    }
                    TToggle {
                        on: dlg.addonsApi ? dlg.addonsApi.autoTrackers : false
                        onToggled: function(v) { if (dlg.addonsApi) dlg.addonsApi.autoTrackers = v }
                    }
                }
                Rectangle { Layout.fillWidth: true; Layout.preferredHeight: 1; color: Theme.hairSoft }

                RowLayout {
                    Layout.fillWidth: true
                    Layout.topMargin: 12; Layout.bottomMargin: 12
                    spacing: 12
                    ColumnLayout {
                        Layout.fillWidth: true
                        spacing: 2
                        Text { text: (i18n.language, i18n.t("set_torrent_search_enable")); color: Theme.t1; font.pixelSize: 13; font.family: Theme.fontSans }
                        Text { text: (i18n.language, i18n.t("addon_search_enable_hint")); color: Theme.t4; font.pixelSize: 11; font.family: Theme.fontSans }
                    }
                    TToggle {
                        on: dlg.addonsApi ? dlg.addonsApi.torrentSearchEnabled : false
                        onToggled: function(v) { if (dlg.addonsApi) dlg.addonsApi.torrentSearchEnabled = v }
                    }
                }
                Rectangle { visible: dlg.addonsApi && dlg.addonsApi.torrentSearchEnabled; Layout.fillWidth: true; Layout.preferredHeight: 1; color: Theme.hairSoft }

                TFld {
                    visible: dlg.addonsApi && dlg.addonsApi.torrentSearchEnabled
                    Layout.fillWidth: true
                    Layout.topMargin: 12; Layout.bottomMargin: 12
                    mono: true
                    text: dlg.addonsApi ? dlg.addonsApi.torrentSearchUrl : ""
                    placeholder: (i18n.language, i18n.t("addon_search_api_url"))
                    onEdited: function(t) { if (dlg.addonsApi) dlg.addonsApi.torrentSearchUrl = t }
                }
            }
        }
    }
}
