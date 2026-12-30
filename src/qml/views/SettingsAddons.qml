// SPDX-License-Identifier: MIT
// Copyright (c) 2024-2026 Mateus Cruz
// See LICENSE file for details

// The addons at the head of Settings > Addons: what is installed, the ones on
// first, then installing from a link, then what is worth adding.
// Context: `addons` (QmlAddonBridge).
import QtQuick
import QtQuick.Layouts
import "../theme"
import "../widgets"

ColumnLayout {
    id: page
    spacing: 28

    property var addonsApi: typeof addons !== "undefined" ? addons : null
    property string message: ""
    readonly property int cols: width >= 640 ? 2 : 1

    // Which were off when the page was opened. The order follows that, not the
    // switches: a card must not leave from under the pointer that turned it on.
    property var offAtOpen: ({})
    function noteOff() {
        var off = {}
        var all = addonsApi ? addonsApi.installed : []
        for (var i = 0; i < all.length; i++) if (!all[i].enabled) off[all[i].url] = true
        offAtOpen = off
    }
    Component.onCompleted: noteOff()
    onVisibleChanged: if (visible) noteOff()

    // [{ addon, at }], `at` being its place in the bridge's own list
    readonly property var installed: {
        var on = [], off = []
        var all = addonsApi ? addonsApi.installed : []
        for (var i = 0; i < all.length; i++) (offAtOpen[all[i].url] ? off : on).push({ addon: all[i], at: i })
        return on.concat(off)
    }
    readonly property var suggested: (addonsApi ? addonsApi.suggested : []).filter(function (s) { return !s.installed })

    Connections {
        target: page.addonsApi
        ignoreUnknownSignals: true
        function onError(message) { page.message = message }
    }
    function installUrl(u) {
        var url = (u || "").trim()
        if (url.length === 0 || !addonsApi) return
        message = ""
        addonsApi.addAddon(url)
        urlFld.text = ""
    }

    component Heading: Text {
        Layout.fillWidth: true
        color: Theme.t1
        font.pixelSize: 16
        font.weight: Font.DemiBold
        font.family: Theme.fontSans
    }
    component Note: Text {
        Layout.fillWidth: true
        color: Theme.t3
        font.pixelSize: 14
        font.family: Theme.fontSans
        wrapMode: Text.WordWrap
        lineHeight: 1.4
    }
    component Card: Rectangle {
        Layout.fillWidth: true
        Layout.preferredWidth: 1      // columns of one width, whatever is in them
        Layout.fillHeight: true
        radius: Theme.rad(14)
        color: Theme.panel
        border.color: Theme.hair
        border.width: 1
    }

    ColumnLayout {
        objectName: "installed"
        Layout.fillWidth: true
        spacing: 12

        AddonConfigBar {
            Layout.fillWidth: true
            api: page.addonsApi
        }
        Note {
            visible: page.installed.length === 0
            text: (i18n.language, i18n.t("addon_none_installed"))
        }
        GridLayout {
            Layout.fillWidth: true
            visible: page.installed.length > 0
            columns: page.cols
            columnSpacing: 12
            rowSpacing: 12
            Repeater {
                // a count, so that a switch does not rebuild every card
                model: page.installed.length
                delegate: Card {
                    id: card
                    objectName: "addonCard"
                    required property int index
                    readonly property var entry: page.installed[index] || ({ addon: { name: "", description: "", url: "", enabled: false }, at: -1 })
                    readonly property var addon: entry.addon
                    implicitHeight: inCol.implicitHeight + 26

                    ColumnLayout {
                        id: inCol
                        anchors { left: parent.left; right: parent.right; top: parent.top; leftMargin: 16; rightMargin: 16; topMargin: 14 }
                        spacing: 4
                        RowLayout {
                            Layout.fillWidth: true
                            spacing: 12
                            Text {
                                Layout.fillWidth: true
                                text: card.addon.name
                                color: card.addon.enabled ? Theme.t1 : Theme.t3
                                font.pixelSize: 16
                                font.weight: Font.Medium
                                font.family: Theme.fontSans
                                elide: Text.ElideRight
                            }
                            TToggle {
                                id: power
                                objectName: "power"
                                on: card.addon.enabled
                                onToggled: function (v) { page.addonsApi.setEnabled(card.entry.at, v) }
                                // clicking a switch writes over its binding
                                Connections {
                                    target: card
                                    function onAddonChanged() { power.on = card.addon.enabled }
                                }
                            }
                        }
                        Text {
                            objectName: "about"
                            Layout.fillWidth: true
                            text: (i18n.language, card.addon.descKey ? i18n.t(card.addon.descKey) : (card.addon.description || ""))
                            color: Theme.t3
                            font.pixelSize: 13
                            font.family: Theme.fontSans
                            elide: Text.ElideRight
                            maximumLineCount: 1
                        }
                        Row {
                            Layout.leftMargin: -11
                            BtnFlat { objectName: "configure"; sm: true; ghost: true; text: (i18n.language, i18n.t("addon_configure_btn")); onClicked: page.addonsApi.configure(card.addon.url) }
                            BtnFlat { objectName: "remove"; sm: true; ghost: true; text: (i18n.language, i18n.t("addon_remove")); onClicked: page.addonsApi.removeAddon(card.entry.at) }
                        }
                    }
                }
            }
        }
        Note {
            visible: page.installed.length > 0
            text: (i18n.language, i18n.t("addon_cfg_outside") + " " + i18n.t("addon_oob_note"))
        }
    }

    ColumnLayout {
        objectName: "fromLink"
        Layout.fillWidth: true
        spacing: 10
        Heading { text: (i18n.language, i18n.t("addon_manifest_url")) }
        RowLayout {
            Layout.fillWidth: true
            spacing: Theme.sp2
            TFld {
                id: urlFld
                Layout.fillWidth: true
                Layout.preferredHeight: 40
                mono: true
                placeholder: "https://addon.example.com/manifest.json"
                onEdited: function (t) { page.installUrl(t) }
            }
            BtnFlat { lg: true; primary: true; text: (i18n.language, i18n.t("addon_install_btn")); onClicked: page.installUrl(urlFld.text) }
        }
        Note {
            text: page.message.length > 0 ? page.message : (i18n.language, i18n.t("addon_trust_warn"))
            color: page.message.length > 0 ? Theme.t1 : Theme.t3
        }
    }

    ColumnLayout {
        objectName: "suggested"
        Layout.fillWidth: true
        visible: page.suggested.length > 0
        spacing: 12
        Heading {
            // written in capitals in most languages
            readonly property string word: (i18n.language, i18n.t("addon_suggested2"))
            text: word.charAt(0).toUpperCase() + word.slice(1).toLowerCase()
        }
        GridLayout {
            Layout.fillWidth: true
            columns: page.cols
            columnSpacing: 12
            rowSpacing: 12
            Repeater {
                model: page.suggested
                delegate: Card {
                    id: sug
                    objectName: "suggestedCard"
                    required property var modelData
                    implicitHeight: sugRow.implicitHeight + 28
                    RowLayout {
                        id: sugRow
                        anchors { left: parent.left; right: parent.right; verticalCenter: parent.verticalCenter; leftMargin: 16; rightMargin: 14 }
                        spacing: 12
                        ColumnLayout {
                            Layout.fillWidth: true
                            spacing: 4
                            Text {
                                Layout.fillWidth: true
                                text: sug.modelData.name
                                color: Theme.t1
                                font.pixelSize: 16
                                font.weight: Font.Medium
                                font.family: Theme.fontSans
                                elide: Text.ElideRight
                            }
                            Text {
                                Layout.fillWidth: true
                                text: (i18n.language, sug.modelData.descKey ? i18n.t(sug.modelData.descKey) : (sug.modelData.description || ""))
                                color: Theme.t3
                                font.pixelSize: 13
                                font.family: Theme.fontSans
                                wrapMode: Text.WordWrap
                                elide: Text.ElideRight
                                maximumLineCount: 2
                            }
                            Text {
                                visible: !!(sug.modelData.needsDebrid || sug.modelData.needsConfig)
                                text: (i18n.language, i18n.t(sug.modelData.needsDebrid ? "addon_badge_debrid" : "addon_badge_key"))
                                color: Theme.amber
                                font.pixelSize: 12
                                font.family: Theme.fontSans
                            }
                        }
                        // one that needs a key gives its link on its own page
                        BtnFlat {
                            sm: true
                            text: (i18n.language, i18n.t(sug.modelData.needsConfig ? "addon_configure_btn" : "addon_install_btn"))
                            onClicked: {
                                if (!sug.modelData.needsConfig) { page.installUrl(sug.modelData.url); return }
                                Qt.openUrlExternally(sug.modelData.configureUrl)
                                page.message = i18n.t("addon_configure_hint")
                            }
                        }
                    }
                }
            }
        }
        Note { text: (i18n.language, i18n.t("addon_keys_note")) }
    }
}
