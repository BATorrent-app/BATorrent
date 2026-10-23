// SPDX-License-Identifier: MIT
// Copyright (c) 2024-2026 Mateus Cruz
// See LICENSE file for details

// A text field's right-click menu: Cut, Copy, Paste, Select all. TArea and
// TFld open it; a field without it did not act like a text box.
import QtQuick
import "../theme"

DMenu {
    id: menu
    required property Item target   // the TextField or TextArea it edits
    readonly property bool hasSelection: target && target.selectedText.length > 0
    readonly property bool editable: target && !target.readOnly
    implicitWidth: 200

    function openAt(item, x, y) {
        target.forceActiveFocus()
        popup(item, x, y)
    }

    DMenuItem {
        text: (i18n.language, i18n.t("edit_cut"))
        shortcutText: "Ctrl+X"
        enabled: menu.hasSelection && menu.editable
        onTriggered: menu.target.cut()
    }
    DMenuItem {
        text: (i18n.language, i18n.t("edit_copy"))
        shortcutText: "Ctrl+C"
        enabled: menu.hasSelection
        onTriggered: menu.target.copy()
    }
    DMenuItem {
        text: (i18n.language, i18n.t("edit_paste"))
        shortcutText: "Ctrl+V"
        enabled: menu.editable && menu.target.canPaste
        onTriggered: menu.target.paste()
    }
    DMenuSep {}
    DMenuItem {
        text: (i18n.language, i18n.t("edit_select_all"))
        shortcutText: "Ctrl+A"
        enabled: menu.target && menu.target.text.length > 0
        onTriggered: menu.target.selectAll()
    }
}
