// SPDX-License-Identifier: MIT
// Copyright (c) 2024-2026 Mateus Cruz
// See LICENSE file for details

import QtQuick
import QtQuick.Layouts
import QtQuick.Controls.Basic
import QtQuick.Dialogs
import "../theme"
import "../widgets"
import "../dialogs"

Rectangle {
    id: win
    color: Theme.pageBg

    property int sec: 0
    property int reloadTick: 0       // bumped by a reset to force the rows to re-read their values
    property bool isCurrent: false   // true when this is the active nav page (gates the Esc/⌘W shortcuts)
    signal closed()                  // wired by Main to jump back to Downloads

    // a stored bool pref, falling back to the field's `on` default when unset:
    // so a default-on toggle reads ON on a fresh profile (matches runtime behavior).
    function boolPref(field) {
        if (typeof settings === "undefined" || field.key === undefined) return field.on === true
        return settings.getBool(field.key, field.on === true)
    }

    // Instant-apply settings: Esc / ⌘W just leave the page (nothing to confirm).
    Shortcut { enabled: win.isCurrent; sequences: [StandardKey.Cancel]; onActivated: win.closed() }
    Shortcut { enabled: win.isCurrent; sequences: [StandardKey.Close];  onActivated: win.closed() }

    SettingsSchema { id: schema }
    // the open section's name, for the title strip
    readonly property string sectionTitle: (schema.heads[win.sec] || {}).h || ""
    readonly property var schemaLanguages: schema.prefLanguages

    // group consecutive fields into { label, rows[] } blocks (a "group" field starts a new card).
    property string query: ""

    // Called from the command palette to jump straight to an option (fills the
    // search box, which drives the global filter below).
    function searchFor(text) { searchFld.text = text }

    function fieldMatches(f, q) {
        if (!f || f.type === "group" || f.type === "warning") return false
        var hay = (String(f.label || "") + " " + String(f.note || "") + " " + String(f.key || "")).toLowerCase()
        return hay.indexOf(q) >= 0
    }
    // Global search: when the box has text, gather matching fields from EVERY
    // section (not just the open one): otherwise a search finds nothing useful.
    function searchBlocks(q) {
        var matched = []
        for (var s = 0; s < schema.sections.length; s++) {
            var fields = schema.sections[s]
            for (var i = 0; i < fields.length; i++)
                if (fieldMatches(fields[i], q)) matched.push(fields[i])
        }
        return buildBlocks(matched)
    }

    // ---- reset to defaults ----
    // The schema is the single source of truth for a field's default: a toggle's
    // `on`, a select/segmented/number's `value`, else empty. set() applies live,
    // exactly like a user edit: so a reset needs no separate defaults table.
    function defaultForField(f) {
        if (!f || f.key === undefined) return undefined      // no key ⇒ not resettable here
        if (f.type === "toggle") return f.on === true
        if (f.value !== undefined) return f.value
        return ""                                            // text / password / path
    }
    // Keys a reset must NOT slam back to a fixed schema value: the listen port is
    // machine-specific and its schema "6881" is the throttled/colliding port the
    // app deliberately migrated away from: resetting it there can cripple speed.
    readonly property var resetSkip: ["listenPort"]
    function resetFields(fields) {
        if (typeof settings === "undefined") return
        for (var i = 0; i < fields.length; i++) {
            if (win.resetSkip.indexOf(fields[i].key) >= 0) continue
            var d = win.defaultForField(fields[i])
            if (d !== undefined) settings.set(fields[i].key, d)
        }
        win.reloadTick++                                     // rebuild the rows so they show the defaults
    }
    function resetSection() { win.resetFields(schema.sections[win.sec]) }
    function resetAll() {
        for (var s = 0; s < schema.sections.length; s++) win.resetFields(schema.sections[s])
    }

    // Hidden rows are dropped, and a group with no remaining rows is omitted entirely
    // (so we never render an orphan header over an empty card).
    function buildBlocks(fields) {
        var blocks = []
        var cur = null
        for (var i = 0; i < fields.length; i++) {
            var f = fields[i]
            if (f.type === "group") {
                cur = { label: f.label, rows: [] }
            } else {
                if (f.hidden === true) continue
                if (!cur) { cur = { label: "", rows: [] } }
                if (cur.rows.length === 0 && blocks.indexOf(cur) < 0) blocks.push(cur)
                cur.rows.push(f)
            }
        }
        return blocks
    }

    // The blocks on screen: every section's matches while searching, else the
    // open section's groups.
    readonly property var curBlocks: win.query.length > 0 ? win.searchBlocks(win.query)
                                                           : (win.reloadTick, win.buildBlocks(schema.sections[win.sec]))
    // The group the reader has scrolled to: drives the sub-list under the open
    // section in the sidebar.
    property int activeGroup: 0
    onSecChanged: { activeGroup = 0; contentScroll.contentY = 0 }

    function goGroup(i) {
        var it = groupRep.itemAt(i)
        if (!it) return
        var maxY = Math.max(0, contentScroll.contentHeight - contentScroll.height)
        contentScroll.contentY = Math.min(maxY, Math.max(0, contentCol.y + it.y - 28))
    }
    function trackGroup() {
        var a = 0
        for (var i = 0; i < groupRep.count; i++) {
            var it = groupRep.itemAt(i)
            if (it && contentCol.y + it.y - 80 <= contentScroll.contentY) a = i
        }
        if (contentScroll.contentY + contentScroll.height >= contentScroll.contentHeight - 4)
            a = groupRep.count - 1
        if (a !== win.activeGroup) win.activeGroup = Math.max(0, a)
    }

    RowLayout {
        anchors.fill: parent
        spacing: 0

        // ----- sidebar -----
        Rectangle {
            Layout.preferredWidth: 260
            Layout.fillHeight: true
            color: Theme.panel
            Rectangle { anchors.right: parent.right; width: 1; height: parent.height; color: Theme.hair }

            ColumnLayout {
                anchors.fill: parent
                anchors.topMargin: 20
                anchors.bottomMargin: 20
                anchors.leftMargin: 14
                anchors.rightMargin: 14
                spacing: 18

                TFld {
                    id: searchFld
                    Layout.fillWidth: true
                    Layout.preferredHeight: 42
                    radius: Theme.rad(10)
                    fontSize: 15
                    iconSize: 15
                    icon: "qrc:/icons/search.svg"
                    clearable: true
                    placeholder: (i18n.language, i18n.t("set_search_config_ph"))
                    onTextChanged: win.query = text.trim().toLowerCase()
                }

                Flickable {
                    id: navScroll
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    clip: true
                    contentWidth: width
                    contentHeight: navCol.implicitHeight
                    boundsBehavior: Flickable.StopAtBounds

                    Column {
                        id: navCol
                        width: navScroll.width
                        spacing: 2

                        Repeater {
                            model: schema.navs
                            delegate: Column {
                                id: navItem
                                required property var modelData
                                required property int index
                                readonly property bool on: win.query.length === 0 && win.sec === index
                                width: navCol.width

                                Rectangle {
                                    width: parent.width
                                    height: 44
                                    radius: Theme.rad(9)
                                    color: navItem.on ? Theme.sel : (nrMa.containsMouse ? Theme.hover : "transparent")
                                    RowLayout {
                                        anchors.fill: parent
                                        anchors.leftMargin: 12
                                        anchors.rightMargin: 12
                                        spacing: 12
                                        IconImg {
                                            Layout.alignment: Qt.AlignVCenter
                                            src: navItem.modelData.icon
                                            tint: navItem.on ? Theme.accent : Theme.t3
                                            s: 17
                                        }
                                        Text {
                                            Layout.fillWidth: true
                                            text: navItem.modelData.nav
                                            color: navItem.on || nrMa.containsMouse ? Theme.t1 : Theme.t2
                                            font.pixelSize: 15
                                            font.weight: navItem.on ? Font.DemiBold : Font.Medium
                                            font.family: Theme.fontSans
                                            elide: Text.ElideRight
                                        }
                                    }
                                    MouseArea {
                                        id: nrMa
                                        anchors.fill: parent
                                        hoverEnabled: true
                                        cursorShape: Qt.PointingHandCursor
                                        onClicked: { searchFld.text = ""; win.sec = navItem.index }
                                    }
                                }

                                // the open section's groups, for jumping down a long page
                                Item {
                                    visible: navItem.on && win.curBlocks.length > 1
                                    width: parent.width
                                    height: visible ? subCol.implicitHeight + 12 : 0
                                    Rectangle {
                                        x: 20; y: 4
                                        width: 1
                                        height: subCol.implicitHeight
                                        color: Theme.hair
                                    }
                                    Column {
                                        id: subCol
                                        x: 20; y: 4
                                        width: parent.width - 20
                                        Repeater {
                                            model: navItem.on ? win.curBlocks : []
                                            delegate: Item {
                                                required property var modelData
                                                required property int index
                                                readonly property bool cur: index === win.activeGroup
                                                visible: modelData.label !== ""
                                                width: subCol.width
                                                height: visible ? 34 : 0
                                                Rectangle {
                                                    visible: parent.cur
                                                    width: 2; height: 20; radius: Theme.rad(1)
                                                    anchors.verticalCenter: parent.verticalCenter
                                                    color: Theme.accent
                                                }
                                                Text {
                                                    anchors.left: parent.left; anchors.leftMargin: 12
                                                    anchors.right: parent.right
                                                    anchors.verticalCenter: parent.verticalCenter
                                                    text: modelData.label
                                                    color: parent.cur || subMa.containsMouse ? Theme.t1 : Theme.t3
                                                    font.pixelSize: 14
                                                    font.family: Theme.fontSans
                                                    elide: Text.ElideRight
                                                }
                                                MouseArea {
                                                    id: subMa
                                                    anchors.fill: parent
                                                    hoverEnabled: true
                                                    cursorShape: Qt.PointingHandCursor
                                                    onClicked: win.goGroup(index)
                                                }
                                            }
                                        }
                                    }
                                }
                            }
                        }
                    }
                }
            }
        }

        ColumnLayout {
            Layout.fillWidth: true
            Layout.fillHeight: true
            spacing: 0

            // ----- content -----
            Flickable {
                id: contentScroll
                Layout.fillWidth: true
                Layout.fillHeight: true
                clip: true
                contentWidth: width
                contentHeight: contentCol.implicitHeight + Theme.sp6 + Theme.sp2 + 2 * Theme.sp6
                boundsBehavior: Flickable.StopAtBounds
                // Tester feedback: the default glide over-ran the target setting.
                // Decelerate harder and cap the top speed so a wheel notch lands
                // precisely, while staying smooth (no per-notch jump).
                flickDeceleration: 6500
                maximumFlickVelocity: 2500
                WheelScroller { flick: contentScroll }
                onContentYChanged: win.trackGroup()

                ColumnLayout {
                    id: contentCol
                    // a reading column, centred: rows stretched across a wide
                    // window put the switch a long way from its label
                    width: Math.min(840, contentScroll.width - 2 * (Theme.sp6 + Theme.sp4))
                    x: Math.round((contentScroll.width - width) / 2)
                    y: Theme.sp6 + Theme.sp2
                    spacing: Theme.sp6 + Theme.sp2

                    RowLayout {
                        Layout.fillWidth: true
                        spacing: Theme.sp5
                        ColumnLayout {
                            Layout.fillWidth: true
                            spacing: 6
                            Text {
                                Layout.fillWidth: true
                                text: win.query.length > 0 ? (i18n.language, i18n.t("set_search_title"))
                                                           : schema.heads[win.sec].h
                                color: Theme.t1
                                font.pixelSize: Theme.displaySize(34)
                                font.weight: Theme.tWeight(Font.Bold)
                                font.letterSpacing: Theme.tTrack(34, -0.6)
                                font.family: Theme.fontDisplay
                                font.capitalization: Theme.tCaps
                                font.italic: Theme.tItalic
                                elide: Text.ElideRight
                            }
                            Text {
                                visible: text.length > 0
                                Layout.fillWidth: true
                                wrapMode: Text.WordWrap
                                text: win.query.length > 0 ? "" : schema.heads[win.sec].sub
                                color: Theme.t3
                                font.pixelSize: 16
                                font.family: Theme.fontSans
                                lineHeight: 1.4
                            }
                        }
                        // reset just this section; hidden while searching (the
                        // filtered view spans sections, so it'd be ambiguous)
                        BtnFlat {
                            lg: true
                            Layout.alignment: Qt.AlignBottom
                            visible: win.query.length === 0
                            text: (i18n.language, i18n.t("set_reset_section"))
                            onClicked: { confirmReset.scope = "section"; confirmReset.open() }
                        }
                    }

                    Rectangle {
                        visible: win.query.length > 0 && win.curBlocks.length === 0
                        Layout.fillWidth: true
                        Layout.preferredHeight: 140
                        radius: Theme.rad(14)
                        color: "transparent"
                        border.color: Theme.hair
                        border.width: 1
                        Text {
                            anchors.centerIn: parent
                            width: parent.width - 48
                            horizontalAlignment: Text.AlignHCenter
                            wrapMode: Text.WordWrap
                            text: (i18n.language, i18n.t("set_no_match")).arg(searchFld.text.trim())
                            color: Theme.t3
                            font.pixelSize: 16
                            font.family: Theme.fontSans
                        }
                    }

                    // blocks (group title + card)
                    Repeater {
                        id: groupRep
                        model: win.curBlocks
                        delegate: ColumnLayout {
                            id: blk
                            required property var modelData
                            required property int index
                            Layout.fillWidth: true
                            spacing: 12
                            // a page that draws its own cards (VPN, Addons) is not boxed in another
                            readonly property bool bare: modelData.rows.length === 1
                                                 && ["vpn", "addons"].indexOf(modelData.rows[0].type) >= 0

                            Text {
                                visible: modelData.label !== ""
                                Layout.leftMargin: 4
                                text: modelData.label
                                color: Theme.t1
                                font.pixelSize: Theme.displaySize(19)
                                font.weight: Theme.tWeight(Font.DemiBold)
                                font.letterSpacing: Theme.tTrack(19, -0.2)
                                font.family: Theme.fontDisplay
                                font.capitalization: Theme.tCaps
                                font.italic: Theme.tItalic
                            }

                            Rectangle {
                                Layout.fillWidth: true
                                radius: Theme.rad(14)
                                color: blk.bare ? "transparent" : Theme.panel
                                border.color: Theme.hair
                                border.width: blk.bare ? 0 : 1
                                implicitHeight: rowsCol.implicitHeight

                                ColumnLayout {
                                    id: rowsCol
                                    anchors.left: parent.left
                                    anchors.right: parent.right
                                    anchors.leftMargin: blk.bare ? 0 : Theme.sp5
                                    anchors.rightMargin: blk.bare ? 0 : Theme.sp5
                                    spacing: 0

                                    Repeater {
                                        model: modelData.rows
                                        delegate: SettingsRow {
                                            required property var modelData
                                            required property int index
                                            Layout.fillWidth: true
                                            sw: win
                                            field: modelData
                                            // the card's own edge closes the last row
                                            showDivider: index < blk.modelData.rows.length - 1
                                            onColorPickRequested: function (role, cur) { colorDlg.targetRole = role; colorDlg.selectedColor = cur; colorDlg.open() }
                                            onBgImageRequested: { bgImageDlg.target = "theme"; bgImageDlg.open() }
                                            onUserImageRequested: { bgImageDlg.target = "user"; bgImageDlg.open() }
                                        }
                                    }
                                }
                            }
                        }
                    }
                }
            }

            // ----- footer -----
            Rectangle {
                Layout.fillWidth: true
                Layout.preferredHeight: 64
                color: Theme.panel
                Rectangle { anchors.top: parent.top; width: parent.width; height: 1; color: Theme.hair }
                RowLayout {
                    anchors.fill: parent
                    anchors.leftMargin: Theme.sp5
                    anchors.rightMargin: Theme.sp5
                    spacing: Theme.sp2
                    // Every edit applies and saves at once, so the status only ever
                    // says so; it pulses on a change so the save is visible.
                    Rectangle {
                        id: savedDot
                        width: 7; height: 7; radius: Theme.rad(3.5)
                        color: Theme.grn
                        transformOrigin: Item.Center
                        SequentialAnimation {
                            id: savedPop
                            NumberAnimation { target: savedDot; property: "scale"; from: 1; to: 2.2; duration: 150; easing.type: Easing.OutBack }
                            NumberAnimation { target: savedDot; property: "scale"; to: 1.0; duration: Theme.durSlow; easing.type: Theme.easeOut }
                        }
                    }
                    Text {
                        text: savedFlash.running ? (i18n.language, i18n.t("set_saved_now"))
                                                 : (i18n.language, i18n.t("set_all_saved"))
                        color: Theme.grn
                        font.pixelSize: 14
                        font.weight: savedFlash.running ? Font.DemiBold : Font.Medium
                        font.family: Theme.fontSans
                    }
                    Timer { id: savedFlash; interval: 1800 }
                    Connections {
                        target: typeof settings !== "undefined" ? settings : null
                        function onChanged() { savedFlash.restart(); savedPop.restart() }
                    }
                    Item { Layout.fillWidth: true }
                    BtnFlat {
                        lg: true
                        text: (i18n.language, i18n.t("set_reset_all"))
                        onClicked: { confirmReset.scope = "all"; confirmReset.open() }
                    }
                    // "Done" (not "Close"): nothing is discarded; every edit is
                    // already saved, so the button just dismisses the page
                    BtnFlat { lg: true; primary: true; text: (i18n.language, i18n.t("btn_done")); onClicked: win.closed() }
                }
            }
        }
    }

    // theme dialogs: a colour of one's own theme, and a picture (the window
    // picture of that theme, or "My image" behind a built-in one)
    ColorDialog {
        id: colorDlg
        property string targetRole: ""
        // QML color.toString() is "#AARRGGBB" (alpha first); the last 6 hex
        // digits are RRGGBB: slice(0,7) would wrongly keep '#'+alpha+RR.
        onAccepted: if (typeof themeBridge !== "undefined" && targetRole !== "")
                        themeBridge.setProfileColor(themeBridge.activeProfile, targetRole,
                                                    "#" + selectedColor.toString().slice(-6))
    }
    FileDialog {
        id: bgImageDlg
        property string target: "theme"
        title: (i18n.language, i18n.t("set_choose_image"))
        nameFilters: ["Images (*.png *.jpg *.jpeg *.webp *.bmp)"]
        // Store a decoded plain filesystem path (selectedFile is a percent-
        // encoded URL); Theme re-encodes it for Image.source.
        onAccepted: if (typeof themeBridge !== "undefined") {
            var u = decodeURIComponent(selectedFile.toString().replace(/^file:\/\/\/?/, Qt.platform.os === "windows" ? "" : "/"))
            if (target === "user") themeBridge.userImage = u
            else themeBridge.setProfileImage(themeBridge.activeProfile, u)
        }
    }
    // action buttons (default-app / pair phone)
    function runButtonAction(a) {
        if (a === "default") {
            var ok = (typeof settings !== "undefined") && settings.setAsDefaultApp()
            infoDlg.title = (i18n.language, i18n.t("set_default_app"))
            infoDlg.message = ok ? (i18n.language, i18n.t("settings_default_success"))
                                 : (i18n.language, i18n.t("settings_default_failed"))
            infoDlg.open()
        } else if (a === "pair") {
            pairDlg.open()
        } else if (a === "telegram") {
            if (typeof settings !== "undefined") settings.testTelegram()
        } else if (a === "defender") {
            var dok = (typeof settings !== "undefined") && settings.excludeFromDefender()
            infoDlg.title = "Windows Defender"
            infoDlg.message = dok ? i18n.t("defender_exclude_ok").replace(/:?\s*%1\s*$/, "")
                                  : (i18n.language, i18n.t("defender_exclude_fail"))
            infoDlg.open()
        } else if (a === "proxyMullvad") {
            if (typeof settings !== "undefined") settings.applyProxyPreset("mullvad")
            win.showInfo(i18n.t("set_proxy_presets"), i18n.t("set_proxy_preset_applied"))
        } else if (a === "proxyLeakTest") {
            if (typeof settings !== "undefined") settings.proxyLeakTest()
            win.showInfo(i18n.t("set_proxy_leaktest"), i18n.t("set_proxy_leaktest_running"))
        } else if (a === "exportSettings") { backupSaveDlg.mode = "export"; backupSaveDlg.currentFile = "batorrent_settings.json"; backupSaveDlg.open() }
        else if (a === "fullBackup")      { backupSaveDlg.mode = "backup"; backupSaveDlg.currentFile = "batorrent-backup.bat"; backupSaveDlg.open() }
        else if (a === "importSettings")  { backupOpenDlg.mode = "import"; backupOpenDlg.open() }
        else if (a === "fullRestore")     { backupOpenDlg.mode = "restore"; backupOpenDlg.open() }
        else if (a === "achExport")       { backupSaveDlg.mode = "achievements"; backupSaveDlg.currentFile = "batorrent-achievements.json"; backupSaveDlg.open() }
        else if (a === "achImport")       { backupOpenDlg.mode = "achievements"; backupOpenDlg.open() }
    }
    function showInfo(title, msg) { infoDlg.title = title; infoDlg.message = msg; infoDlg.open() }
    FileDialog {
        id: backupSaveDlg
        property string mode: ""
        fileMode: FileDialog.SaveFile
        nameFilters: mode === "backup" ? ["BATorrent backup (*.bat)"] : ["JSON (*.json)"]
        onAccepted: {
            var p = selectedFile.toString()
            // Achievements report through the session's toast, not a dialog.
            if (mode === "achievements") { if (typeof session !== "undefined") session.exportAchievements(p); return }
            if (typeof settings !== "undefined")
                win.showInfo(i18n.t("settings_advanced"), mode === "backup" ? settings.fullBackup(p) : settings.exportSettings(p))
        }
    }
    FileDialog {
        id: backupOpenDlg
        property string mode: ""
        fileMode: FileDialog.OpenFile
        nameFilters: mode === "restore" ? ["BATorrent backup (*.bat)"] : ["JSON (*.json)"]
        onAccepted: {
            var p = selectedFile.toString()
            if (mode === "achievements") { if (typeof session !== "undefined") session.importAchievements(p); return }
            if (typeof settings !== "undefined")
                win.showInfo(i18n.t("settings_advanced"), mode === "restore" ? settings.fullRestore(p) : settings.importSettings(p))
        }
    }

    Connections {
        target: typeof settings !== "undefined" ? settings : null
        ignoreUnknownSignals: true
        function onTelegramTestResult(ok, message) {
            infoDlg.title = (i18n.language, i18n.t("settings_telegram_test"))
            infoDlg.message = message
            infoDlg.open()
        }
        function onProxyLeakTestResult(ok, message) {
            infoDlg.title = (i18n.language, i18n.t("set_proxy_leaktest"))
            infoDlg.message = ok ? i18n.t("set_proxy_leaktest_ok").replace("%1", message)
                                 : i18n.t("set_proxy_leaktest_fail").replace("%1", message)
            infoDlg.open()
        }
    }

    function openPathPicker(key, isFile) {
        if (isFile) { pathFileDlg.targetKey = key; pathFileDlg.open() }
        else { pathFolderDlg.targetKey = key; pathFolderDlg.open() }
    }
    function decodeLocalPath(u) {
        var s = u.toString()
        // file:///C:/x → C:/x (win) ; file:///Users/x → /Users/x (mac/linux) ;
        // file://server/share → //server/share (UNC)
        if (s.startsWith("file:///")) s = s.substring(Qt.platform.os === "windows" ? 8 : 7)
        else if (s.startsWith("file://")) s = "//" + s.substring(7)
        return decodeURIComponent(s)
    }
    FolderDialog {
        id: pathFolderDlg
        property string targetKey: ""
        onAccepted: if (typeof settings !== "undefined" && targetKey !== "")
                        settings.set(targetKey, win.decodeLocalPath(selectedFolder))
    }
    FileDialog {
        id: pathFileDlg
        property string targetKey: ""
        onAccepted: if (typeof settings !== "undefined" && targetKey !== "")
                        settings.set(targetKey, win.decodeLocalPath(selectedFile))
    }

    PairingDialog { id: pairDlg }

    // BatDialog, not QtQuick Dialog: the native dialog ignored the app theme
    // (white card in dark mode) and localized its OK button to the OS language
    // (Arabic for some users) instead of the app's language.
    BatDialog {
        id: infoDlg
        property string message: ""
        cardW: 440; cardH: 260
        showCancel: false
        Text {
            Layout.fillWidth: true
            text: infoDlg.message
            color: Theme.t2; font.pixelSize: 13; font.family: Theme.fontSans
            wrapMode: Text.WordWrap; lineHeight: 1.4
        }
    }

    // confirm a reset-to-defaults (section or all) before it wipes the user's edits
    BatDialog {
        id: confirmReset
        property string scope: "section"
        cardW: 440; cardH: 240
        showCancel: true
        title: (i18n.language, i18n.t("set_reset_confirm_title"))
        okText: (i18n.language, i18n.t("set_reset_all"))
        onAccepted: scope === "all" ? win.resetAll() : win.resetSection()
        Text {
            Layout.fillWidth: true
            text: confirmReset.scope === "all"
                  ? (i18n.language, i18n.t("set_reset_confirm_all"))
                  : (i18n.language, i18n.t("set_reset_confirm_section"))
            color: Theme.t2; font.pixelSize: 13; font.family: Theme.fontSans
            wrapMode: Text.WordWrap; lineHeight: 1.4
        }
    }

}

