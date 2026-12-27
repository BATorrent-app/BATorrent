// SPDX-License-Identifier: MIT
// Copyright (c) 2024-2026 Mateus Cruz
// See LICENSE file for details

// Encontrar (Find) page: catalog browse (billboard + shelves via FindBrowse)
// that becomes rich search the moment you type. Owns search chrome state
// (filters/sort, detail drawer, recents) and composes Search* leaves.
// Wired to QmlSearchBridge (`search`).
import QtQuick
import QtQuick.Layouts
import QtQuick.Controls.Basic
import "../theme"
import "../widgets"
import "../dialogs"

Rectangle {
    id: page
    color: Theme.pageBg

    readonly property var api: typeof search !== "undefined" ? search : null
    // Converted to JS once per change, into a real array (see plainRows):
    // every pane reads this, never api.results.
    readonly property var results: {
        var t0 = Date.now()
        var r = compute.plainRows(api ? api.results : [])
        console.debug("[find] results to JS " + r.length + " rows " + (Date.now() - t0) + " ms")
        return r
    }
    readonly property string sourceKey: {
        if (!api) return "stremio"
        var s = api.sources
        return (findBar.srcIndex >= 0 && findBar.srcIndex < s.length) ? s[findBar.srcIndex].key : "stremio"
    }
    readonly property bool isLegacy: sourceKey === "legacy"
    readonly property bool isGames: sourceKey === "games" || sourceKey === "all"
    readonly property bool isCatalog: api && api.mode === "catalog"
    readonly property bool isTitles: api && api.mode === "titles"
    readonly property bool isEpisodes: api && api.mode === "episodes"
    readonly property bool showRowThumbs: !(api && api.singleTitleView)
    readonly property bool isFlatList: api && (api.mode === "torrent" || api.mode === "games"
                                              || api.mode === "all" || api.mode === "streams")
    property bool showGameMgr: false
    property bool showSourcesMgr: false
    property var gameList: []
    property int gameCatalogGen: 0

    // ---- client-side filter/sort state ----
    property string qualityFilter: ""
    property string sourceFilter: ""
    property string groupFilter: ""
    property string providerFilter: ""
    property string langFilter: ""
    property string audioModeFilter: ""
    property int minSeeds: 0
    property string sortKey: ""

    property int seasonFilter: -2
    property int episodeFilter: -1
    // episodesReady/fetchEpisodes live on the discovery service, not on the
    // search bridge.
    readonly property var disco: typeof discovery !== "undefined" ? discovery : null
    readonly property bool isSeriesDrill: api && api.singleTitleView && !isEpisodes
    // A picked title opens on its own page. singleTitleView is already true
    // while the grid of candidate titles is still up, so that stage has to be
    // ruled out as well or the page takes the height and shows nothing.
    readonly property bool titlePicked: isSeriesDrill && !isTitles && !browse
                                        && (api.workTitle || "").length > 0
                                        && ["series", "movie", "game"].indexOf(api.workType) >= 0
    // "All releases": the flat table with every filter, for the same title.
    property bool showAdvanced: false
    readonly property bool titleStage: titlePicked && !showAdvanced

    // Hashes added from this page, so a release says so after it is taken.
    property var addedHashes: ({})
    // Something to watch: a film or an episode, as a torrent the player can stream.
    function canWatch(r) {
        return !!r && !!api && !isCatalog && api.workType !== "game" && api.mode !== "games"
               && r.fromCatalog !== true && r.isTitle !== true
    }
    function wasAdded(r) { return !!addedHashes[(r.coverHash || "").toLowerCase()] }
    readonly property bool showAudioModes: typeof i18n !== "undefined" && i18n.language !== 0

    readonly property bool catalogAvailable: !(typeof isStoreBuild !== "undefined" && isStoreBuild)
                                             && typeof discovery !== "undefined"
    property string typeFilter: "all"
    // "See all" opens one shelf as a grid. Separate from showCatalogBrowse,
    // which is the games dump and has its own paging.
    property bool showRowGrid: false
    property string rowGridLabel: ""
    property var rowGridItems: []
    function openRowGrid(l, it) { rowGridLabel = l; rowGridItems = it; showRowGrid = true }
    function closeRowGrid() { showRowGrid = false; rowGridItems = [] }
    readonly property bool browse: findBar.text.trim().length === 0
    property bool showCatalogBrowse: false
    readonly property real browseScrollY: showCatalogBrowse ? catalogBrowsePane.scrollY : browsePane.scrollY
    readonly property bool docked: !browse || (catalogAvailable && browseScrollY > 36)

    property var selected: null
    property int selectedIdx: -1
    signal addonsRequested()   // the window where addons are added and removed
    property bool detailOpen: false
    property string detailPoster: ""

    SearchFormat { id: fmt }
    SearchCompute { id: compute; sv: page }

    readonly property var seasonTabs: compute.seasonTabs
    readonly property int packCount: compute.packCount
    readonly property var episodeTabs: compute.episodeTabs
    readonly property var qualityOptions: compute.qualityOptions
    readonly property var sourceOptions: compute.sourceOptions
    readonly property var groupOptions: compute.groupOptions
    readonly property var providerOptions: compute.providerOptions
    readonly property bool hasVersions: compute.hasVersions
    readonly property var langOptions: compute.langOptions
    readonly property var viewModel: compute.viewModel
    // the releases on the page: one addon's when it shows one, else all of them
    readonly property var pageRows: titleStage && titleStagePane.addonRows ? titleStagePane.addonRows : null
    readonly property double saveFree: compute.saveFree
    readonly property string saveDiskName: compute.saveDiskName
    readonly property int wontFit: compute.wontFit

    function typeLabel(t) { return fmt.typeLabel(t) }
    function fileUrl(p) { return fmt.fileUrl(p) }
    function heroArt(b, p) { return fmt.heroArt(b, p) }
    function langName(c) { return fmt.langName(c) }
    function seedColor(n) { return fmt.seedColor(n) }
    function seedFill(n) { return fmt.seedFill(n) }
    function fmtSize(b) { return fmt.fmtSize(b) }
    function fmtCount(n) { return fmt.fmtCount(n) }

    onBrowseChanged: if (!browse) { showCatalogBrowse = false; showRowGrid = false }
    onTypeFilterChanged: {
        if (typeFilter === "game")
            return
        showCatalogBrowse = false
        groupFilter = ""
        if (catalogBrowsePane) {
            catalogBrowsePane.group = ""
            catalogBrowsePane.pageIndex = 0
        }
    }

    function reloadGames() { gameList = (api ? api.gameSources() : []) }

    function openCatalogBrowse(group) {
        showCatalogBrowse = true
        if (catalogBrowsePane) {
            catalogBrowsePane.pageIndex = 0
            catalogBrowsePane.selectGroup(group || "")
        }
        groupFilter = group || ""
    }

    function closeCatalogBrowse() {
        showCatalogBrowse = false
        groupFilter = ""
        if (catalogBrowsePane) {
            catalogBrowsePane.group = ""
            catalogBrowsePane.pageIndex = 0
        }
    }

    function openDetail(item) {
        if (!item) return
        selected = item
        selectedIdx = item._idx
        detailPoster = fileUrl(item.poster || "")
        detailOpen = true
        if ((!item.poster || item.poster === "") && item.coverHash && api)
            api.resolveCover(item._idx)
        if (api) api.fetchWorkStills()
    }

    function clearFilters() {
        qualityFilter = ""; sourceFilter = ""; groupFilter = ""; providerFilter = ""; langFilter = ""; audioModeFilter = ""; minSeeds = 0; sortKey = ""
        seasonFilter = -2; episodeFilter = -1
        filtersRow.reset()
    }

    Connections {
        target: page.api
        ignoreUnknownSignals: true
        function onGameSourcesChanged() { page.reloadGames(); page.gameCatalogGen++ }
        function onResultsChanged() {
            page.detailOpen = false
            if (page.isEpisodes && page.seasonFilter === -2 && page.seasonTabs.length > 0)
                page.seasonFilter = page.seasonTabs[0]
        }
        function onWorkChanged() { page.seasonFilter = -2; page.episodeFilter = -1; page.showAdvanced = false }
        function onAddedTorrent(hash) {
            var m = Object.assign({}, page.addedHashes)
            m[(hash || "").toLowerCase()] = true
            page.addedHashes = m
        }
        function onModeChanged() {
            if (page.api.mode === "catalog" || page.api.mode === "titles") {
                page.seasonFilter = -2; page.episodeFilter = -1
            }
        }
        function onCoverReady(infoHash, path) {
            if (page.selected && infoHash !== "" && infoHash === (page.selected.coverHash || ""))
                page.detailPoster = page.fileUrl(path)
        }
    }

    Connections {
        target: typeof addons !== "undefined" ? addons : null
        ignoreUnknownSignals: true
        function onChanged() { if (page.api) page.api.refreshSources() }
    }

    onShowGameMgrChanged: if (showGameMgr) reloadGames()
    onVisibleChanged: if (visible) {
        ownedIdx.refresh()
        if (api) api.refreshSources()
        Qt.callLater(function() { findBar.focusInput() })
    }

    // what the person already has, for the tiles and the best match
    OwnedIndex { id: ownedIdx }
    readonly property alias owned: ownedIdx
    Connections {
        target: typeof session !== "undefined" ? session : null
        ignoreUnknownSignals: true
        function onTorrentFinished(name, hash) { if (page.visible) ownedIdx.refresh() }
        function onGamesChanged() { if (page.visible) ownedIdx.refresh() }
    }

    property var recentList: []
    Component.onCompleted: {
        if (typeof settings !== "undefined") {
            try { recentList = JSON.parse(settings.get("searchRecent") || "[]") } catch (e) { recentList = [] }
        }
    }
    function pushRecent(q) {
        q = (q || "").trim()
        if (q.length === 0) return
        var list = recentList.filter(function (x) { return x.toLowerCase() !== q.toLowerCase() })
        list.unshift(q)
        recentList = list.slice(0, 8)
        if (typeof settings !== "undefined") settings.set("searchRecent", JSON.stringify(recentList))
    }

    function runSearch() {
        if (!api) return
        openedFromBrowse = false
        returnPage = -1
        pendingEpisode = null
        clearFilters()
        var cat = (isLegacy && findBar.catIndex >= 0) ? api.categories[findBar.catIndex].code : 0
        api.search(page.sourceKey, findBar.text, cat)
    }
    function commitSearch() { runSearch(); pushRecent(findBar.text) }

    function queryEdited(t) {
        if (t.trim().length >= 2) searchDebounce.restart()
        else searchDebounce.stop()
    }
    Timer {
        id: searchDebounce
        interval: 450; repeat: false
        onTriggered: page.runSearch()
    }

    function pickBest() {
        if (!api) return
        var i = api.bestResultIndex()
        if (i >= 0) api.activateResult(i)
    }

    // Next episode for a player showing something taken from this page.
    function nextEpisodeFor(hash, fileIdx) { return titlePicked ? titleStagePane.nextFor(hash, fileIdx) : null }
    function playNextEpisode(next) { titleStagePane.playNext(next) }
    // The next film of a collection, from a player's card: its page here.
    signal pageWanted()
    function showFilm(card) { pageWanted(); openTitle(card, -1) }

    // A title browse already knows: its page directly, no search to pick it from.
    property bool openedFromBrowse: false
    // Opened from another page (the HUB, Downloads): back goes back there,
    // not to an empty Find.
    property int returnPage: -1
    signal backTo(int page)
    // The season last listed on a title's page: what a waiting player shows
    // for an episode picked from it (its still and its name).
    property var lastSeason: ({ season: -1, episodes: [] })
    function episodeOf(season, episode) {
        if (lastSeason.season !== season) return null
        var eps = lastSeason.episodes || []
        for (var i = 0; i < eps.length; i++) if (eps[i].episode === episode) return eps[i]
        return null
    }
    signal addMagnetRequested()
    // { tmdbId, season, episode } a show opens on (the HUB sends where you are in it).
    property var pendingEpisode: null
    // The views opened inside Find, for the title strip's back/forward:
    // what is open (null when nothing is), how to close it, how to reopen it.
    // A title reached by clicking a search result cannot be reopened from
    // here, so it reports restorable: false and forward stays off.
    property var lastTitle: null
    function subView() {
        if (showAdvanced && titlePicked) return { kind: "advanced" }
        if (api && api.canGoBack) {
            var t = lastTitle
            return (t && api.workTitle === (t.title || "")) ? { kind: "title", item: t }
                                                              : { kind: "title", restorable: false }
        }
        if (browse && showRowGrid) return { kind: "rowgrid", label: rowGridLabel, items: rowGridItems }
        if (browse && showCatalogBrowse) return { kind: "catalog", group: groupFilter }
        return null
    }
    // opened from another page: back returns there, as the old Back did
    readonly property bool subFromElsewhere: returnPage >= 0
    function closeSub(silent) {
        var v = subView()
        if (!v) return
        if (v.kind === "advanced") showAdvanced = false
        else if (v.kind === "title") { if (silent) returnPage = -1; leaveTitle() }
        else if (v.kind === "rowgrid") closeRowGrid()
        else if (v.kind === "catalog") closeCatalogBrowse()
    }
    function restoreSub(v) {
        if (!v) return
        if (v.kind === "advanced") showAdvanced = true
        else if (v.kind === "title" && v.item) openTitle(v.item)
        else if (v.kind === "rowgrid") openRowGrid(v.label, v.items)
        else if (v.kind === "catalog") openCatalogBrowse(v.group)
    }
    function openTitle(item, fromPage) {
        if (!api || !item) return
        lastTitle = item
        pendingEpisode = (item.season >= 0 && item.episode > 0)
            ? { tmdbId: item.tmdbId || 0, season: item.season, episode: item.episode } : null
        findBar.setText(item.title || "")
        searchDebounce.stop()
        clearFilters()
        openedFromBrowse = true
        returnPage = fromPage === undefined ? -1 : fromPage
        api.openTitle(item)
    }
    function leaveTitle() {
        api.back()
        if (openedFromBrowse) { openedFromBrowse = false; findBar.setText("") }
        if (returnPage >= 0) { var p = returnPage; returnPage = -1; backTo(p) }
    }

    function runQuery(text) {
        findBar.setText(text)
        findBar.resetSource()
        commitSearch()
    }

    signal freeSpaceRequested(double targetBytes)

    // Explicit, not fillHeight: a fillHeight child of this StackLayout page kept
    // geometry from before it was shown and took half the page.
    readonly property real bodyHeight: mainCol.height - findBar.height - footer.Layout.preferredHeight

    ColumnLayout {
        id: mainCol
        anchors.fill: parent
        spacing: 0

        Item { Layout.fillHeight: true; visible: page.browse && !page.catalogAvailable }

        SearchLanding {
            Layout.alignment: Qt.AlignHCenter
            Layout.bottomMargin: 20
            visible: page.browse && !page.catalogAvailable
        }

        FindBar { id: findBar; sv: page }

        SearchRecents { sv: page }

        Item { Layout.fillHeight: true; visible: page.browse && !page.catalogAvailable }

        FindBrowse {
            id: browsePane
            Layout.fillWidth: true
            Layout.preferredHeight: mainCol.height - findBar.height
            visible: page.browse && page.catalogAvailable && !page.showCatalogBrowse && !page.showRowGrid
            typeFilter: page.typeFilter
            ownedIndex: ownedIdx
            active: page.visible && page.browse && page.catalogAvailable && !page.showCatalogBrowse && !page.showRowGrid
            showCatalogEntry: {
                var _ = page.gameCatalogGen
                return page.api && page.api.gameSources().length > 0
            }
            onTitleRequested: function(item) { page.openTitle(item) }
            onRowGridRequested: function(l, it) { page.openRowGrid(l, it) }
            onCatalogBrowseRequested: function(group) { page.openCatalogBrowse(group || "") }
        }

        FindRowGrid {
            id: rowGridPane
            sv: page
            Layout.fillWidth: true
            Layout.preferredHeight: mainCol.height - findBar.height
            visible: page.browse && page.showRowGrid
            label: page.rowGridLabel
            items: page.rowGridItems
            onBackRequested: page.closeRowGrid()
            onActivated: function(item) { page.openTitle(item) }
        }

        FindCatalogBrowse {
            id: catalogBrowsePane
            sv: page
            Layout.fillWidth: true
            Layout.preferredHeight: mainCol.height - findBar.height
            visible: page.browse && page.showCatalogBrowse
            onBackRequested: page.closeCatalogBrowse()
        }

        SearchTitleStage {
            id: titleStagePane
            sv: page
            visible: page.titleStage
            Layout.fillWidth: true
            Layout.preferredHeight: page.bodyHeight
        }

        SearchWorkHeader { sv: page }
        SearchFiltersRow { id: filtersRow; sv: page }
        SearchModeBars { sv: page }
        SearchListPane { sv: page; Layout.fillWidth: true; Layout.fillHeight: true }
        SearchTitlesPane { sv: page; Layout.fillWidth: true; Layout.preferredHeight: page.bodyHeight }
        SearchResultsFooter { id: footer; sv: page }
    }

    SearchDetailDrawer { anchors.fill: parent; sv: page }
    SearchGameMgr { sv: page }
    SourcesManager { sv: page }
    SearchFitDialog {
        sv: page
        onFreeSpaceRequested: function(bytes) { page.freeSpaceRequested(bytes) }
    }
}
