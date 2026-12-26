// SPDX-License-Identifier: MIT
// Copyright (c) 2024-2026 Mateus Cruz
// See LICENSE file for details

// The "General" detail pane, shared by the bottom panel (vertical: false;
// cover · main · three KV columns in a row) and the 340px side inspector
// (vertical: true; everything stacked, scrolls when it outgrows the column).
import QtQuick
import QtQuick.Effects
import QtQuick.Layouts
import "../theme"

Flickable {
    id: gen
    property var win
    property bool vertical: false

    contentWidth: width
    contentHeight: body.implicitHeight + body.y * 2
    interactive: vertical && contentHeight > height
    clip: true

    GridLayout {
        id: body
        x: gen.vertical ? 18 : 0
        y: gen.vertical ? 12 : 18
        width: gen.width - x * 2
        columns: 1
        columnSpacing: Theme.sp6
        rowSpacing: Theme.sp4

        // .dcover: only when there's a resolved poster. A generic torrent
        // (Ubuntu ISO, a code archive) has no cover; showing a placeholder
        // logo made it look like something failed, so the cover collapses to
        // zero width and the text column takes the whole row instead.
        readonly property bool hasCover: gen.win.hasSel && session.selectedPoster.length > 0

        // recovery banner: the selected download's files were deleted/moved off
        // disk; offer to point it at where they live now (or a fresh folder to
        // re-download into) and re-check, without hunting through the menu.
        MissingFilesBanner {
            visible: session.selectedFilesMissing
            Layout.columnSpan: body.columns
            Layout.fillWidth: true
            Layout.preferredHeight: implicitHeight
            stacked: gen.vertical
            onMoveRequested: gen.win.promptSetLocation()
            onRecheckRequested: session.forceRecheckSelected()
        }


        // No identity block here: both hosts keep it outside the tabs, so
        // which torrent you are reading survives a jump to Peers or Files.
        // This pane is only the numbers.

        // .dcols: three KV sections (row in the panel, stacked in the inspector)
        GridLayout {
            Layout.alignment: Qt.AlignTop
            Layout.fillWidth: true
            columns: gen.vertical ? 1 : 3
            columnSpacing: 48
            rowSpacing: 11

            DetailKVSection {
                Layout.preferredWidth: 1
                Layout.fillWidth: true
                roomy: !gen.vertical
                Layout.alignment: Qt.AlignTop
                title: (i18n.language, i18n.t("detail_section_storage"))
                model: [
                    { kk: "detail_kv_size",  v: gen.win.hasSel ? session.selectedSize : "—" },
                    { kk: "detail_kv_hash",  v: gen.win.hasSel ? session.selectedHash : "—" },
                    { kk: "detail_kv_added", v: gen.win.hasSel ? session.selectedAdded : "—" },
                    { kk: "detail_kv_path",  v: gen.win.hasSel ? session.selectedPath : "—" }
                ]
            }
            DetailKVSection {
                Layout.preferredWidth: 1
                Layout.fillWidth: true
                roomy: !gen.vertical
                Layout.alignment: Qt.AlignTop
                title: (i18n.language, i18n.t("detail_section_transfer"))
                model: [
                    { kk: "detail_kv_downloaded", v: gen.win.hasSel ? session.selectedDownloaded.split(" (")[0] : "—" },
                    { kk: "detail_kv_uploaded",   v: gen.win.hasSel ? session.selectedUploaded : "—" },
                    { kk: "detail_kv_ratio",      v: gen.win.hasSel ? session.selectedRatio : "—" }
                ]
            }
            DetailKVSection {
                Layout.preferredWidth: 1
                Layout.fillWidth: true
                roomy: !gen.vertical
                Layout.alignment: Qt.AlignTop
                title: (i18n.language, i18n.t("detail_section_health"))
                // Seeding with bytes going out, "Seeds 0 · Peers 4" read as a
                // problem; one line says what is happening instead.
                readonly property bool sending: gen.win.hasSel && session.selectedUpRate > 0 && session.selectedPeers > 0
                                                && session.selectedSeeds === 0
                model: sending
                    ? [ { kk: "detail_kv_peers",        v: (i18n.language, i18n.t("insp_sending_to")).arg(session.selectedPeers) },
                        { kk: "detail_kv_availability", v: session.selectedAvailability } ]
                    : [ { kk: "detail_kv_seeds",        v: gen.win.hasSel ? String(session.selectedSeeds) : "—" },
                        { kk: "detail_kv_peers",        v: gen.win.hasSel ? String(session.selectedPeers) : "—" },
                        { kk: "detail_kv_availability", v: gen.win.hasSel ? session.selectedAvailability : "—" } ]
            }
        }
    }
}
