// SPDX-License-Identifier: MIT
// Copyright (c) 2024-2026 Mateus Cruz
// See LICENSE file for details

// What's new, shown once after an update. A letter on the left (the
// version, the developer's note, a way to write back) and what changed on
// the right: the main change with a picture of it and a way to try it, the
// others in a line each, and the fixes apart from the news.
//
// From 5.0 on everything here goes through i18n, the note included: in one
// language it read as a window half translated. Older notes stay as they were
// written. Key by
// "major.minor" so hotfix bumps keep the release's message; an exact-version
// key still wins. A release can carry date, lead {title, body, action, themes},
// items [{title, body, showMe, image}] and fixes []; older ones only have
// highlights, which show as plain items. An image is a picture of the app
// bundled under qrc:/images/whatsnew/ (16:10 for an item).
import QtQuick
import QtQuick.Layouts
import "../theme"
import "../widgets"
import "../widgets/TimeAgo.js" as TimeAgo

ModalShell {
    id: dlg
    cardWidth: 960
    cardHeight: 740
    cardRadius: 14
    // leaving any way counts as having read it
    function dismiss() { close(); done() }

    signal done()                                  // Got it
    signal actionRequested(string action)          // "add", "downloads", "themes"
    signal releaseNotesRequested(string version)   // "" = this one

    readonly property string appVer: (typeof themeBridge !== "undefined" && themeBridge.appVersion) ? themeBridge.appVersion : ""
    property string contentVersion: appVer         // a test shows a release of its choice
    readonly property string shortVer: contentVersion.split(".").slice(0, 2).join(".")
    readonly property string feedbackUrl: "https://docs.google.com/forms/d/e/1FAIpQLScdwLxWC-LB4wLuMI6_D3-QNPLNJPpzbob5LU0Y2yMnhaBFrg/viewform"

    function t(key) { return i18n.t(key) }
    function ghLink(user) { return "<a href=\"https://github.com/" + user + "\">" + user + "</a>" }
    readonly property var releaseContent: (i18n.language, {
        "5.0": {
            date: "2026-12-29",
            lead: { title: t("wn50_lead_t"), body: t("wn50_lead_b"),
                    action: "themes",
                    themes: [ { name: t("theme_default"), shot: "default-bg" },
                              { name: t("theme_cinema"), shot: "dark-bg" },
                              { name: t("set_theme_light"), shot: "light-bg" },
                              { name: "Midnight", shot: "midnight-bg" },
                              { name: "Sakura", shot: "sakura-bg" },
                              { name: "Dark Star", shot: "darkstar-bg" },
                              { name: "Matrix", shot: "matrix-bg" } ] },
            items: [
                { title: t("wn50_vpn_t"), body: t("wn50_vpn_b"), image: "qrc:/images/whatsnew/vpn.jpg" },
                { title: t("wn50_series_t"), body: t("wn50_series_b"), image: "qrc:/images/whatsnew/series.jpg" },
                { title: t("wn50_col_t"), body: t("wn50_col_b"), image: "qrc:/images/whatsnew/collections.jpg" },
                { title: t("wn50_player_t"), body: t("wn50_player_b"), image: "qrc:/images/whatsnew/player.jpg" },
                { title: t("wn50_game_t"), body: t("wn50_game_b"), image: "qrc:/images/whatsnew/game.jpg" },
                { title: t("wn50_upd_t"), body: t("wn50_upd_b") }
            ],
            fixes: [ t("wn50_fix_port"), t("wn50_fix_tray"), t("wn50_fix_folders"),
                     t("wn50_fix_screen"), t("wn50_fix_deleted"), t("wn50_fix_ratio") ],
            note: [ t("wn50_note_1"), t("wn50_note_2"), t("wn50_note_3"),
                    t("wn50_note_4").replace("%1", ghLink("TeoVeo")).replace("%2", ghLink("HighPriest")) ].join("<br><br>"),
            highlights: [
                "Every screen redone, with seven themes",
                "A VPN inside the app: only BATorrent goes through it",
                "Series have their own page, and episodes fold into one row",
                "A film's collection in Find, in the library and after it ends",
                "Picture in picture and skip intro in the player",
                "Games have a page: saves, extras, launch options",
                "Fixed: deleted data downloading again on its own"
            ]
        },
        "4.9": {
            date: "2026-10-09",
            lead: { title: "One Add button for everything",
                    body: "Magnet, link, info-hash or file, several at a time. Each one says what it is and where it goes before you add it.",
                    action: "add" },
            items: [
                { title: "Folders in the file list", body: "One checkbox takes everything inside it, and the size follows what you tick." },
                { title: "A magnet still searching says so", body: "With how long it has been looking, instead of sitting at 0%." },
                { title: "Tiles say why something isn't moving", body: "No peers, no seeds or choked, right on the card.", showMe: "downloads" },
                { title: "Categories count what's in them", body: "And mark the one you are in." },
                { title: "Motion throughout", body: "Tabs slide, rows settle in, progress glides between updates." }
            ],
            fixes: [
                "Opening a magnet from the browser could do nothing, or close the app",
                "The setup wizard came back on every launch"
            ],
            note: "We are back! It's been a few quiet months. Most of this one is things you reported, plus a long list of requests from one user who had clearly been keeping notes.<br><br>Adding is one button now. Paste a magnet, a link, an info-hash or a path, or pick a .torrent file. The app works out the rest, and folders in the file list finally behave like folders.<br><br>A magnet still looking for its file list says so, and a torrent that isn't moving tells you why.<br><br>Also fixed: opening a magnet from your browser could do nothing at all, or close the app.<br><br><b>Found a bug or have an idea? <a href=\"https://docs.google.com/forms/d/e/1FAIpQLScdwLxWC-LB4wLuMI6_D3-QNPLNJPpzbob5LU0Y2yMnhaBFrg/viewform\">Tell me here</a></b>, I read everything.<br>Mateus"
            , highlights: [
                "One Add button: magnet, link, info-hash or file, several at a time",
                "Folders in the file list, with a checkbox that takes its contents",
                "A magnet hunting for its file list says so, and for how long",
                "Tiles say why a torrent is stalled: no peers, no seeds, choked",
                "The category menu counts what is in each one",
                "Fixed: opening a magnet from the browser could do nothing, or crash",
                "Fixed: the setup wizard coming back on every launch",
                "Motion throughout, and a design pass over bars, icons and the top bar"
            ]
        },
        "4.8": {
            note: "You can now point BATorrent at your own VPN. Set it up in Settings and only this app goes through it, and if the tunnel drops transfers stop instead of falling back to your normal connection.<br>It also downloads any direct link now, not just torrents. Paste it or drop it on the window.<br>First run has a wizard, so the app looks the way you want from the start. There is a new typeface, and a long list of design fixes throughout.<br>A hug to <a href=\"https://github.com/teoveo\">@teoveo</a>, who is where most of the ideas in this version came from.<br><b>Found a bug or have an idea? <a href=\"https://docs.google.com/forms/d/e/1FAIpQLScdwLxWC-LB4wLuMI6_D3-QNPLNJPpzbob5LU0Y2yMnhaBFrg/viewform\">Tell me here</a></b>, I read everything.<br>Mateus"
            , highlights: [
                "Point BATorrent at your own VPN — only this app goes through it",
                "Download any direct link, not just torrents",
                "A wizard on first run: language, theme and layout, applied as you click",
                "New typeface, and a design pass over the whole app",
                "Every state has its own progress bar, including one for files that vanished",
                "The detail panel keeps the torrent on screen while you change tabs",
                "Search warns about password bait, impossible file sizes and cam rips",
                "Watch more than one video at once, each in its own window"
            ]
        },
        "4.7": {
            note: "This one's called Cinema, and it's mostly about the player. Audio, subtitles and playback speed used to be spread across three menus — now they're one panel. Hover the seek bar for a frame preview, get a next-episode countdown as a movie ends, skip intros and credits when the file has chapters, and the picture's colors spill softly into the black bars. Less \"torrent client playing a file\", more just watching something.<br><br>Also: Linux stopped crashing at launch (a packaging slip on my end — sorry), waiting downloads finally say they're queued, and the save dialogs remember your favorite folders.<br><br><b>Found a bug or have an idea? <a href=\"https://docs.google.com/forms/d/e/1FAIpQLScdwLxWC-LB4wLuMI6_D3-QNPLNJPpzbob5LU0Y2yMnhaBFrg/viewform\">Tell me here</a></b> — I read everything.<br><br>— Mateus"
            , highlights: [
                "Reworked player: audio, subtitles and speed in one panel",
                "Frame preview on the seek bar, next-episode countdown, skip intro/credits",
                "Ambient glow — the video's colors bleed into the black bars (optional)",
                "Waiting downloads show a Queued filter and status",
                "Favorite folders in the save dialogs, each with its free space",
                "Linux: fixed the launch crash (shipped the wrong libtorrent)",
                "Windows: per-type file associations + a toolbar Refresh button"
            ]
        },
        "4.5": {
            note: "First thing you'll notice: navigation moved to a bar at the top. If you prefer the old sidebar, Settings > Appearance brings it back.<br><br>Search and Discover are now one page. Browse the catalog or just start typing, it all lives in the same place.<br><br>Games in the HUB got better too: Play works like you expect, and if a launch fails the app tells you instead of staying quiet. A bunch of smaller bugs are gone as well.<br><br><b>Found a bug or have an idea? <a href=\"https://docs.google.com/forms/d/e/1FAIpQLScdwLxWC-LB4wLuMI6_D3-QNPLNJPpzbob5LU0Y2yMnhaBFrg/viewform\">Tell me here</a></b>, I read everything.<br><br>Mateus"
            , highlights: [
                "New look: navigation moved to the top (the classic sidebar is in Settings)",
                "Search and Discover merged into one Find page",
                "Better games experience in the HUB, Play works like you expect",
                "Windows: faster wheel scrolling and a tray menu that opens where you click",
                "Seeding limits now mark torrents as completed automatically",
                "Crash protection for broken updates",
                "Light theme contrast fixes"
            ]
        },
        "4.4.1": {
            note: "Quick one: 4.4.0 wasn't opening on Windows for anyone. Sorry about that — fixed now in 4.4.1.<br><br>Everything below is what 4.4 was actually about.<br><br>This release came from my own annoyance: finding stuff dubbed or subtitled in my language was always a fight. Not anymore — turn on \"Prefer my language\" and releases in YOUR language (dubbed included) show up first. Running Jackett? Your indexers now plug straight into search too.<br><br><b>Found a bug or have an idea? <a href=\"https://docs.google.com/forms/d/e/1FAIpQLScdwLxWC-LB4wLuMI6_D3-QNPLNJPpzbob5LU0Y2yMnhaBFrg/viewform\">Tell me here</a></b> — I read everything.<br><br>— Mateus"
            , highlights: [
                "The app opens again on Windows (4.4.0 didn't, for anyone)",
                "Dubbed / your-language releases first in streams and search",
                "Jackett preset — your local indexers inside BATorrent search",
                "Free up space without leaving the app — one click from the sidebar",
                "Progress shows 99.9% until it's truly done — 100% is a promise again",
                "Web UI password now stored hardened (PBKDF2)"
            ]
        },
        "4.4": {
            note: "This release started with my own frustration: finding anything dubbed or subtitled in my language was a fight. Not anymore — with \"Prefer my language\" on, releases in YOUR language (dubbed included) now lead the list, whatever language the app speaks. And if you run Jackett, your own indexers now plug straight into search.<br><br>Also fixed a couple of crashes people ran into. Got a bug or an idea? <a href=\"https://docs.google.com/forms/d/e/1FAIpQLScdwLxWC-LB4wLuMI6_D3-QNPLNJPpzbob5LU0Y2yMnhaBFrg/viewform\">tell me here</a>.<br><br>— Mateus"
            , highlights: [
                "Dubbed / your-language releases first in streams and search",
                "Jackett preset — your local indexers inside BATorrent search",
                "Free up space without leaving the app — one click from the sidebar",
                "Fixed a couple of real crashes found via crash reporting",
                "Progress shows 99.9% until it's truly done — 100% is a promise again",
                "Web UI password now stored hardened (PBKDF2)"
            ]
        },
        "4.3": {
            note: "First, the elephant: 4.3.0 refused to start on Windows — a packaging mistake on my side, fixed in 4.3.1. Everything below is what 4.3 was meant to bring you.\n\nOver 3,000 of you have downloaded BATorrent — thank you, genuinely. I build this solo in my spare time, and I'm now looking for contributors to help it grow: if you write C++/QML (or want to translate it), come say hi on GitHub. New here? Press Ctrl/⌘+K anywhere — it's the fastest way around the whole app.\n\n— Mateus"
            , highlights: [
                "Resume your last movie or game right from the HUB",
                "Rebuilt player with resume that finally sticks",
                "Real seeds + best size in Discover and Search",
                "Paused torrents stay paused after a restart",
                "\"Delete permanently\" for when you're low on disk"
            ]
        },
        "4.2": {
            note: "This one is about feel. No new pages \u2014 hundreds of small fixes instead: every dialog answers Esc, stalled torrents finally explain WHY, and deleting sends files to the trash, not the void. Press Ctrl/\u2318+K \u2014 that one's my favorite.\n\n\u2014 Mateus"
            , highlights: [
                "Command palette (Ctrl/\u2318+K) \u2014 fuzzy-find any torrent or action",
                "Stalled torrents explain why on hover",
                "\"Remove with files\" now uses the system trash \u2014 recoverable",
                "Unified window look on macOS + keyboard focus everywhere"
            ]
        },
        "4.0": {
            note: "Over 2,000 of you have downloaded BATorrent — thank you, it means a lot. I build this in my spare time; your support keeps it going.\n\n— Mateus"
            , highlights: [
                "Guided first-run tour of the whole app",
                "Choose your own app icon — independent of the theme",
                "This welcome / what's-new screen, so I can actually reach you between releases"
            ]
        }
    })
    readonly property var content: releaseContent[contentVersion]
        || releaseContent[shortVer]
        || ({ note: "", highlights: [] })
    // the letter without its own sign-off and feedback line: the column has both
    readonly property string noteText: {
        var n = content.note || ""
        if (n.length === 0) return (i18n.language, i18n.t("whatsnew_generic_note"))
        n = n.replace(/(<br>\s*)*<b>Found a bug[\s\S]*$/i, "")
             .replace(/(<br>|\n)+\s*(—\s*)?Mateus\s*$/, "")
        var paras = n.split(/(?:<br>\s*){2,}|\n\n/).map(function (p) { return p.replace(/^(<br>)+|(<br>)+$/g, "").trim() })
        return paras.filter(function (p) { return p.length > 0 }).join(" ")
    }
    readonly property var noteParas: noteText.split(" ")
    readonly property var items: content.items ? content.items
                                : (content.highlights || []).slice(content.lead ? 0 : 1).map(function (h) { return { title: h, body: "" } })
    readonly property var lead: content.lead ? content.lead
                               : (content.highlights && content.highlights.length > 0 ? { title: content.highlights[0], body: "" } : null)
    function fmtBytes(b) { return typeof session !== "undefined" ? session.humanSize(b) : "" }
    function fmtDate(d) { return TimeAgo.date(d, i18n.localeName, true) }

    // One grid for the whole card: the same margin on both sides of both
    // columns, four columns of pictures on the right, one footer line across.
    readonly property int margin: 32
    readonly property int gap: 12
    readonly property int footerHeight: Math.max(72, feedbackLine.implicitHeight + 28)
    // the letter takes the odd pixels, so four pictures end on the margin
    readonly property int letterWidth: {
        var w = Math.round(Math.min(420, card.width * 0.4))
        return w + (Math.floor(card.width) - w - 2 * margin - 3 * gap) % 4
    }
    readonly property int newsWidth: Math.floor(card.width) - letterWidth - 2 * margin
    readonly property int picColumns: newsWidth < 380 ? 2 : 4
    readonly property int picWidth: (newsWidth - 3 * gap) / 4
    readonly property int tileWidth: picColumns === 4 ? picWidth : (newsWidth - gap) / 2
    readonly property bool itemsHavePics: items.some(function (i) { return !!i.image })
    function act(a) { close(); done(); actionRequested(a) }

    // a 16:10 picture of the app
    component Pic: Item {
        property string source
        implicitHeight: Math.round(width * 10 / 16)
        RoundedImage {
            anchors.fill: parent
            radius: Theme.rad(6)
            sources: [parent.source]
            sourceWidth: 320
        }
        Rectangle { anchors.fill: parent; radius: Theme.rad(6); color: "transparent"; border.color: Theme.hair; border.width: 1 }
    }

    // ================= the letter =================
    Item {
        id: letterPane
        width: dlg.letterWidth
        anchors { top: parent.top; bottom: footerLine.top }
        Flickable {
            id: letter
            anchors.fill: parent
            clip: true
            contentWidth: width
            contentHeight: letterCol.y + letterCol.height + dlg.margin
            boundsBehavior: Flickable.StopAtBounds
            WheelScroller { flick: letter }
            ColumnLayout {
                id: letterCol
                x: dlg.margin; y: 10
                width: letter.width - 2 * dlg.margin
                // the signature sits at the foot when the letter is short
                height: Math.max(implicitHeight, letter.height - y - dlg.margin)
                spacing: 0
                Text {
                    objectName: "bigVersion"
                    // the digits' ink starts on the margin, not their box
                    Layout.leftMargin: -versionInk.tightBoundingRect.x
                    text: dlg.shortVer
                    color: Theme.t1; font.family: "New Rocker"; font.pixelSize: 104; lineHeight: 0.85
                    TextMetrics { id: versionInk; text: dlg.shortVer; font.family: "New Rocker"; font.pixelSize: 104 }
                }
                GridLayout {
                    Layout.fillWidth: true
                    Layout.bottomMargin: 22
                    // the date goes under the name when they don't fit in a line
                    columns: brand.implicitWidth + releaseDate.implicitWidth + dlg.gap <= letterCol.width ? 2 : 1
                    Text {
                        id: brand
                        Layout.alignment: Qt.AlignBaseline
                        text: "<font color=\"" + Theme.down + "\">BAT</font>orrent"
                        textFormat: Text.StyledText
                        color: Theme.t1; font.family: "New Rocker"; font.pixelSize: 28
                    }
                    Text {
                        id: releaseDate
                        objectName: "releaseDate"
                        Layout.alignment: Qt.AlignBaseline
                        Layout.fillWidth: true
                        horizontalAlignment: parent.columns === 2 ? Text.AlignRight : Text.AlignLeft
                        text: (i18n.language, dlg.fmtDate(dlg.content.date))
                        color: Theme.t3; font.pixelSize: 13; font.family: Theme.fontSans
                    }
                }
                Repeater {
                    model: dlg.noteParas
                    delegate: Text {
                        required property var modelData
                        required property int index
                        Layout.fillWidth: true
                        Layout.topMargin: index > 0 ? 14 : 0
                        text: modelData
                        textFormat: Text.StyledText
                        linkColor: Theme.accentText
                        color: Theme.t1; font.pixelSize: 15; font.family: Theme.fontSans
                        wrapMode: Text.WordWrap; lineHeight: 1.4
                        onLinkActivated: function (link) { Qt.openUrlExternally(link) }
                    }
                }
                Item { Layout.fillHeight: true; Layout.minimumHeight: 24 }
                RowLayout {
                    objectName: "signature"
                    Layout.fillWidth: true
                    spacing: dlg.gap
                    RoundedImage {
                        Layout.preferredWidth: 40; Layout.preferredHeight: 40
                        radius: 20
                        sources: ["qrc:/images/avatar-mateus.jpg"]
                        sourceWidth: 80
                    }
                    ColumnLayout {
                        Layout.fillWidth: true
                        spacing: 0
                        Text { text: "Mateus"; color: Theme.t1; font.family: "New Rocker"; font.pixelSize: 19 }
                        Text { Layout.fillWidth: true; elide: Text.ElideRight; text: (i18n.language, i18n.t("wn_builds_solo")); color: Theme.t3; font.pixelSize: 12; font.family: Theme.fontSans }
                    }
                }
            }
        }
        ScrollHint { flick: letter; anchors.bottom: parent.bottom }
    }

    // ================= what changed =================
    Item {
        id: newsPane
        anchors { left: letterPane.right; right: parent.right; top: parent.top; bottom: footerLine.top }
        Text {
            id: newsTitle
            objectName: "newsTitle"
            x: dlg.margin
            anchors.verticalCenter: closeBtn.verticalCenter
            text: (i18n.language, i18n.t("whatsnew_title"))
            color: Theme.t2; font.pixelSize: 14; font.weight: Font.Medium; font.family: Theme.fontSans
        }
        CloseButton {
            id: closeBtn
            objectName: "closeBtn"
            // the drawn cross ends on the margin; its hover box runs past it
            readonly property real inkInset: (size - iconSize) / 2 + iconSize * 5 / 24
            anchors.right: parent.right
            anchors.rightMargin: dlg.margin - inkInset
            y: 25
            iconSize: 18
            onClicked: dlg.dismiss()
        }
        Flickable {
            id: news
            anchors { fill: parent; topMargin: 68 }
            clip: true
            contentWidth: width
            contentHeight: newsCol.implicitHeight + dlg.margin
            boundsBehavior: Flickable.StopAtBounds
            WheelScroller { flick: news }
            ColumnLayout {
                id: newsCol
                x: dlg.margin
                width: dlg.newsWidth
                spacing: 0

                // the main change
                Text {
                    objectName: "leadTitle"
                    Layout.fillWidth: true
                    visible: dlg.lead !== null
                    text: dlg.lead ? dlg.lead.title : ""
                    color: Theme.t1; font.pixelSize: 23; font.weight: Font.Bold; font.family: Theme.fontSans
                    wrapMode: Text.WordWrap; lineHeight: 1.15
                }
                Text {
                    Layout.fillWidth: true
                    Layout.topMargin: 6
                    visible: text !== ""
                    text: dlg.lead ? dlg.lead.body : ""
                    color: Theme.t2; font.pixelSize: 14; font.family: Theme.fontSans
                    wrapMode: Text.WordWrap; lineHeight: 1.25
                }
                // the themes, a picture each, and the way to them in the last cell
                GridLayout {
                    id: themeGrid
                    Layout.topMargin: 16
                    visible: !!(dlg.lead && dlg.lead.themes)
                    columns: dlg.picColumns
                    columnSpacing: dlg.gap
                    rowSpacing: dlg.gap
                    Repeater {
                        model: dlg.lead && dlg.lead.themes ? dlg.lead.themes : []
                        delegate: ColumnLayout {
                            id: tile
                            required property var modelData
                            required property int index
                            objectName: "themeTile" + index
                            spacing: 5
                            Pic {
                                Layout.preferredWidth: dlg.tileWidth
                                source: "qrc:/images/theme-shots/" + tile.modelData.shot + ".png"
                            }
                            Text {
                                Layout.preferredWidth: dlg.tileWidth
                                text: tile.modelData.name
                                elide: Text.ElideRight
                                color: Theme.t3; font.pixelSize: 12; font.family: Theme.fontSans
                            }
                        }
                    }
                    BtnFlat {
                        objectName: "tryThemes"
                        Layout.alignment: Qt.AlignTop
                        Layout.preferredWidth: dlg.tileWidth
                        Layout.preferredHeight: Math.round(dlg.tileWidth * 10 / 16)
                        radius: Theme.rad(6)
                        text: (i18n.language, i18n.t("wn_try_it"))
                        onClicked: dlg.act(dlg.lead.action)
                    }
                }
                BtnFlat {
                    Layout.topMargin: 14
                    visible: !!(dlg.lead && dlg.lead.action && !dlg.lead.themes)
                    primary: true
                    text: (i18n.language, i18n.t("wn_try_it"))
                    onClicked: dlg.act(dlg.lead.action)
                }
                // a picture of it: the Add window's own rows, with made-up items
                Rectangle {
                    Layout.topMargin: 16
                    visible: !!(dlg.lead && dlg.lead.action === "add")
                    Layout.fillWidth: true
                    implicitHeight: pvCol.implicitHeight + 2
                    radius: Theme.rad(6)
                    color: Theme.elev
                    border.color: Theme.hair; border.width: 1
                    clip: true
                    Column {
                        id: pvCol
                        x: 1; y: 1
                        width: parent.width - 2
                        AddItemRow {
                            width: pvCol.width; first: true; removable: false
                            name: "Hollow Knight"; tag: "HK"
                            source: (i18n.language, i18n.t("addw_src_torrent"))
                            meta: (i18n.language, i18n.t("addw_type_game"))
                            size: dlg.fmtBytes(7.4e9)
                        }
                        AddItemRow {
                            width: pvCol.width; removable: false
                            name: "ubuntu-24.04-desktop-amd64.iso"; tag: "ISO"
                            source: (i18n.language, i18n.t("addw_src_direct"))
                            meta: (i18n.language, "releases.ubuntu.com · " + i18n.t("addw_resumable"))
                            size: dlg.fmtBytes(5.7e9)
                        }
                    }
                }

                // the others, a line each
                Rectangle {
                    Layout.fillWidth: true
                    Layout.topMargin: 18
                    Layout.preferredHeight: 1
                    visible: dlg.lead !== null && dlg.items.length > 0
                    color: Theme.hairSoft
                }
                Repeater {
                    model: dlg.items
                    delegate: RowLayout {
                        id: it
                        required property var modelData
                        required property int index
                        objectName: "newsItem" + index
                        Layout.fillWidth: true
                        Layout.topMargin: 18
                        spacing: dlg.gap
                        // one without a picture keeps the others' text column
                        Item {
                            visible: dlg.itemsHavePics
                            Layout.preferredWidth: dlg.picWidth
                            Layout.preferredHeight: it.modelData.image ? itemPic.implicitHeight : 0
                            Pic {
                                id: itemPic
                                width: parent.width; height: implicitHeight
                                visible: !!it.modelData.image
                                source: it.modelData.image || ""
                            }
                        }
                        ColumnLayout {
                            objectName: "itemText"
                            Layout.fillWidth: true
                            spacing: 3
                            Text { Layout.fillWidth: true; text: it.modelData.title; color: Theme.t1; font.pixelSize: 15; font.weight: Font.DemiBold; font.family: Theme.fontSans; wrapMode: Text.WordWrap }
                            Text { Layout.fillWidth: true; visible: text !== ""; text: it.modelData.body || ""; color: Theme.t2; font.pixelSize: 13; font.family: Theme.fontSans; wrapMode: Text.WordWrap }
                        }
                        BtnFlat {
                            visible: !!it.modelData.showMe
                            text: (i18n.language, i18n.t("wn_show_me"))
                            onClicked: dlg.act(it.modelData.showMe)
                        }
                    }
                }

                // fixed, apart from the news
                ColumnLayout {
                    id: fixes
                    objectName: "fixes"
                    Layout.fillWidth: true
                    Layout.topMargin: 18
                    visible: (dlg.content.fixes || []).length > 0
                    spacing: 8
                    Rectangle { Layout.fillWidth: true; Layout.bottomMargin: 8; Layout.preferredHeight: 1; color: Theme.hairSoft }
                    Text { text: (i18n.language, i18n.t("rn_fixed")); color: Theme.t1; font.pixelSize: 15; font.weight: Font.DemiBold; font.family: Theme.fontSans }
                    Repeater {
                        model: dlg.content.fixes || []
                        delegate: Text {
                            required property var modelData
                            Layout.fillWidth: true
                            text: modelData
                            color: Theme.t2; font.pixelSize: 13; font.family: Theme.fontSans; wrapMode: Text.WordWrap
                        }
                    }
                }
            }
        }
        ScrollHint { flick: news; anchors.bottom: parent.bottom }
    }

    // ================= one footer under both =================
    Rectangle {
        id: footerLine
        objectName: "footerLine"
        width: parent.width; height: 1
        y: parent.height - dlg.footerHeight - 1
        color: Theme.hair
    }
    Rectangle {
        id: columnLine
        x: letterPane.width - 1
        width: 1; height: parent.height
        color: Theme.hair
    }
    RowLayout {
        x: dlg.margin
        width: letterPane.width - 2 * dlg.margin
        anchors { top: footerLine.bottom; bottom: parent.bottom }
        spacing: dlg.gap
        Text {
            id: feedbackLine
            objectName: "feedbackLine"
            Layout.fillWidth: true
            wrapMode: Text.WordWrap
            // The question on a line of its own when it fits. Measured from the
            // column: a text that depends on its own width loses its last line.
            readonly property real room: dlg.letterWidth - 2 * dlg.margin - dlg.gap - tellMe.implicitWidth
            readonly property string line: (i18n.language, i18n.t("wn_feedback"))
            readonly property int cut: line.indexOf("? ") + 1
            text: cut > 0 && question.advanceWidth < room ? line.slice(0, cut) + "\n" + line.slice(cut + 1) : line
            TextMetrics { id: question; text: feedbackLine.line.slice(0, feedbackLine.cut); font: feedbackLine.font }
            color: Theme.t2; font.pixelSize: 13; font.family: Theme.fontSans
        }
        BtnFlat {
            id: tellMe
            objectName: "tellMe"
            Layout.preferredHeight: 36
            Layout.preferredWidth: Math.ceil(implicitWidth)
            text: (i18n.language, i18n.t("wn_tell_me")) + "  ↗"
            onClicked: Qt.openUrlExternally(dlg.feedbackUrl)
        }
    }
    RowLayout {
        id: newsFooter
        anchors { left: letterPane.right; right: parent.right; top: footerLine.bottom; bottom: parent.bottom
                  leftMargin: dlg.margin; rightMargin: dlg.margin }
        spacing: 0
        // quiet links: their text starts on the margin, the hover box around it
        BtnFlat {
            id: fullNotes
            objectName: "fullNotes"
            Layout.leftMargin: -14
            ghost: true
            text: (i18n.language, i18n.t("whatsnew_full_notes"))
            onClicked: { dlg.close(); dlg.done(); dlg.releaseNotesRequested(dlg.appVer) }
        }
        BtnFlat {
            objectName: "previousVersions"
            ghost: true
            visible: fullNotes.implicitWidth + implicitWidth + gotIt.implicitWidth < newsFooter.width
            text: (i18n.language, i18n.t("wn_previous"))
            onClicked: { dlg.close(); dlg.done(); dlg.releaseNotesRequested("previous") }
        }
        Item { Layout.fillWidth: true }
        BtnFlat {
            id: gotIt
            objectName: "gotIt"
            Layout.preferredHeight: 36
            Layout.preferredWidth: Math.ceil(implicitWidth) + 12   // whole pixels, or it ends short of the margin
            primary: true
            text: (i18n.language, i18n.t("wn_got_it"))
            onClicked: { dlg.close(); dlg.done() }
        }
    }
}
