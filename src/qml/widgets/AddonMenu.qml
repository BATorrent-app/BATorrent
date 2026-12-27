// SPDX-License-Identifier: MIT
// Copyright (c) 2024-2026 Mateus Cruz
// See LICENSE file for details

// What can be done with an addon, the same for every one of them. Its own
// choices (language, quality, order, a debrid account) are on its own page.
import QtQuick

BatMenu {
    id: menu
    property var api                // the `addons` bridge
    property string url
    property bool first: false      // already the first of the list
    signal manageRequested()
    signal allRequested()

    implicitWidth: 230

    BatMenuItem {
        text: (i18n.language, i18n.t("addon_configure_btn"))
        onTriggered: menu.api.configure(menu.url)
    }
    BatMenuItem {
        text: (i18n.language, i18n.t("addon_paste_link"))
        onTriggered: menu.api.pasteLink(menu.url)
    }
    BatMenuItem {
        text: (i18n.language, i18n.t("addon_copy_link"))
        onTriggered: menu.api.copyLink(menu.url)
    }
    BatMenuSep {}
    BatMenuItem {
        enabled: !menu.first
        text: (i18n.language, i18n.t("addon_show_first"))
        onTriggered: menu.api.showFirst(menu.url)
    }
    BatMenuItem {
        text: (i18n.language, i18n.t("addon_switch_off"))
        onTriggered: menu.api.switchOff(menu.url)
    }
    BatMenuItem {
        text: (i18n.language, i18n.t("addon_manage"))
        onTriggered: menu.manageRequested()
    }
    BatMenuSep {}
    BatMenuItem {
        text: (i18n.language, i18n.t("find_all_releases"))
        onTriggered: menu.allRequested()
    }
}
