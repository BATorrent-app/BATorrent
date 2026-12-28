// SPDX-License-Identifier: MIT
// The release lists beside a picked title's art: ordering, the per-episode
// index (packs included), the library overlay and the status line.

import QtQuick
import QtTest
import "qrc:/src/qml/views"

TestCase {
    name: "FindTitleLogic"

    FindTitleLogic { id: logic }

    function tr(k) { return k + "(%1)" }

    function rel(o) {
        var base = { name: "", quality: "", source: "", seedsN: 0, sizeBytes: 0,
                     provider: "", langs: [], audioMode: "original", season: -1,
                     episode: -1, version: "", trustWhy: "" }
        for (var k in o) base[k] = o[k]
        return base
    }

    function test_sortsBySeedsByDefaultAndKeepTheBridgeIndex() {
        var rows = logic.sortRows(logic.tagged([ rel({ name: "a", seedsN: 5 }),
                                                 rel({ name: "b", seedsN: 900 }),
                                                 rel({ name: "c", seedsN: 40 }) ]), "seeds")
        compare(rows.map(function (r) { return r.name }), ["b", "c", "a"])
        compare(rows[0]._idx, 1)
    }

    function test_sortsBySizeBothWays() {
        var rows = logic.tagged([ rel({ name: "s", sizeBytes: 1 }), rel({ name: "l", sizeBytes: 9 }) ])
        compare(logic.sortRows(rows, "size_desc")[0].name, "l")
        compare(logic.sortRows(rows, "size_asc")[0].name, "s")
    }

    function test_gamesAreNewestBuildFirstThenSeeds() {
        function cmp(a, b) { return a === b ? 0 : (a > b ? 1 : -1) }
        var rows = logic.sortRows(logic.tagged([ rel({ name: "old", version: "1.0.0", seedsN: 900 }),
                                                 rel({ name: "new-dodi", version: "1.0.3", seedsN: 311 }),
                                                 rel({ name: "new-fg", version: "1.0.3", seedsN: 842 }) ]),
                                  "newest", cmp)
        compare(rows.map(function (r) { return r.name }), ["new-fg", "new-dodi", "old"])
    }

    function cmpVersion(a, b) { return a === b ? 0 : (a > b ? 1 : -1) }
    function split(rows, more) {
        var o = { order: rows.map(function (r) { return r._idx }), floor: 10, onlyKnown: true, fits: false, free: -1,
                  key: "recommended", compare: cmpVersion, known: function (g) { return g === "FitGirl" || g === "DODI" } }
        for (var k in more || {}) o[k] = more[k]
        var g = logic.gameSplit(rows, o)
        var names = function (l) { return l.map(function (r) { return r.name }) }
        return { pick: g.pick ? g.pick.name : "", newer: g.newer ? g.newer.name : "", others: names(g.others),
                 hidden: names(g.hidden), hasOthers: g.hasOthers }
    }

    function test_aGameHasOnePickAndHidesWhatNobodyShares() {
        var rows = logic.tagged([ rel({ name: "stranger", version: "2.0", seedsN: 40, live: 40 }),
                                  rel({ name: "own", releaseGroup: "FitGirl", version: "1.3B", live: 197 }),
                                  rel({ name: "dodi", releaseGroup: "DODI", live: 13, sizeBytes: 90 }),
                                  rel({ name: "fake", releaseGroup: "FitGirl", version: "9", seedsN: 6000, live: 0 }),
                                  rel({ name: "crack", live: 50, sizeBytes: 1 }),
                                  rel({ name: "ost", notGame: "extra", live: 50 }) ])
        compare(split(rows), { pick: "own", newer: "stranger", others: ["dodi"], hidden: ["fake", "crack", "ost"], hasOthers: true })
        compare(split(rows, { onlyKnown: false }).others, ["stranger", "dodi"])
        compare(split(rows, { onlyKnown: false, order: [2, 1, 0] }).others, ["own", "stranger"])
        compare(split(rows, { fits: true, free: 50 }).others, [])
        // no known group with anyone on it: nothing recommended, everything shown
        var none = split([rows[0], rows[3]])
        compare([none.pick, none.others, none.hasOthers], ["", ["stranger"], false])
        // the only known one names another game: not a pick
        compare(split([rows[1]], { order: [] }).pick, "")
        // nobody asked the trackers: what a site says stands, and nothing is hidden for it
        compare(split(logic.tagged([ rel({ name: "a", releaseGroup: "DODI", seedsN: 0 }) ])).pick, "a")
        // a build number is not a newer version
        compare(split(logic.tagged([ rel({ name: "a", releaseGroup: "DODI", version: "1.4" }),
                                     rel({ name: "b", version: "1703" }) ])).newer, "")
    }

    function test_thePickSaysWhy() {
        function tr(k) { return k }
        var own = rel({ releaseGroup: "FitGirl", version: "1.3B", official: true, live: 197 })
        function why(r, newer) { return logic.pickGlance(r, newer, tr).why.map(function (w) { return (w.good ? "+" : "-") + w.text }) }
        compare(why(own, null), ["+find_why_official", "+find_why_newest", "+find_why_checked"])
        compare(why(own, rel({ version: "2" }))[1], "-find_why_newer")
        compare(why(rel({ releaseGroup: "DODI", live: 2 }), null), ["+find_why_known", "-find_note_no_version", "-find_why_few"])
        var silent = logic.pickGlance(rel({ releaseGroup: "DODI", seedsN: 9 }), null, tr)
        compare([silent.checked, silent.why[2].text], [false, "find_why_unchecked"])
    }

    function test_theOthersSayHowTheyDiffer() {
        function tr(k) { return k }
        var pick = rel({ version: "1.3" })
        function note(o) { return logic.versionNote(rel(o), pick, cmpVersion, tr) }
        compare(note({}), "find_note_no_version")
        compare(note({ version: "1.4" }), "find_note_newer")
        compare(note({ version: "1.3" }), "find_note_same")
        compare(note({ version: "1.0" }), "find_note_older")
        compare(note({ version: "1.0", uploadDate: "2022-10-23" }), "find_note_older_year")
        compare(note({ version: "1.0", fullName: "Game + Switch Emulators" }), "find_note_emulator")
        compare(note({ version: "1703" }), "")
        compare(logic.gameGlance(rel({ version: "1.4" }), { pick: pick, compare: cmpVersion }, tr).more, "find_note_newer")
        compare(logic.gameGlance(rel({ notGame: "extra" }), {}, tr).tag, "find_not_the_game")
        compare(logic.gameGlance(rel({ notGame: "console" }), {}, tr).tag, "find_not_for_pc")
        verify(logic.gameGlance(rel({ notGame: "console" }), {}, tr).warn)
        compare(logic.gameGlance(rel({ name: "x", fullName: "Game, v1.3B" }), {}, tr).name, "Game, v1.3B")
    }

    function test_filtersNarrowWhatTheListShows() {
        var rows = [ rel({ name: "4k", quality: "4K", sizeBytes: 50 }),
                     rel({ name: "cam", quality: "1080p", source: "CAM", sizeBytes: 5 }),
                     rel({ name: "dub", quality: "1080p", audioMode: "dub", sizeBytes: 5 }) ]
        function names(f) { return logic.applyFilters(rows, f).map(function (r) { return r.name }) }
        compare(names({ quality: "1080p" }), ["cam", "dub"])
        compare(names({ hideCam: true }), ["4k", "dub"])
        compare(names({ onlyDub: true }), ["dub"])
        compare(names({ fits: true, free: 10 }), ["cam", "dub"])
        compare(names({ fits: true, free: -1 }).length, 3)      // unknown disk hides nothing
    }

    function test_qualityChipsCountWhatIsThere() {
        var c = logic.qualityCounts([ rel({ quality: "1080p" }), rel({ quality: "4K" }),
                                      rel({ quality: "1080p" }), rel({ quality: "" }) ])
        compare(c, [ { value: "", count: 4 }, { value: "4K", count: 1 }, { value: "1080p", count: 2 } ])
    }

    function test_metaLineNamesSourceAndLanguage() {
        compare(logic.metaLine(rel({ provider: "YTS", langs: ["EN"] }), tr), "YTS  ·  EN")
        compare(logic.metaLine(rel({ provider: "BitSearch", audioMode: "dub", langs: ["PT", "EN"] }), tr),
                "BitSearch  ·  PT/EN")   // the dub is a badge of its own
        compare(logic.metaLine(rel({ provider: "FitGirl", langs: ["A", "B", "C", "D"] }), tr),
                "FitGirl  ·  find_n_languages(4)")
    }

    function test_aPackIsOfferedOnEveryEpisodeNotCountedAsOne() {
        var idx = logic.seasonIndex([ rel({ name: "e1", season: 1, episode: 1, quality: "1080p", seedsN: 10 }),
                                  rel({ name: "pack", season: 1, episode: -1, seedsN: 50 }),
                                  rel({ name: "s2", season: 2, episode: 1 }) ], 1)
        compare(Object.keys(idx.byEp), ["1"])
        compare(idx.packs.length, 1)
        var own = logic.episodeReleases(idx, 1)
        compare(own.map(function (r) { return r.name }), ["e1", "pack"])
        compare(logic.episodeReleases(idx, 4).map(function (r) { return r.name }), ["pack"])
    }

    function test_aSeasonSizedEpisodeIsOfferedAsAPack() {
        var GB = 1000 * 1000 * 1000
        // Next to a 27 GB pack, a 27 GB "episode 1" is the season under an episode's name.
        var idx = logic.seasonIndex([ rel({ name: "fake e1", season: 1, episode: 1, sizeBytes: 27 * GB }),
                                      rel({ name: "e1", season: 1, episode: 1, sizeBytes: 3 * GB }),
                                      rel({ name: "pack", season: 1, episode: -1, sizeBytes: 27 * GB }) ], 1)
        compare(idx.byEp["1"].map(function (r) { return r.name }), ["e1"])
        compare(idx.packs.length, 2)
        // No pack listed: many times the usual episode gives it away.
        idx = logic.seasonIndex([ rel({ name: "fake e1", season: 1, episode: 1, sizeBytes: 27 * GB }),
                                  rel({ name: "e2", season: 1, episode: 2, sizeBytes: 3 * GB }),
                                  rel({ name: "e3", season: 1, episode: 3, sizeBytes: 3 * GB }),
                                  rel({ name: "e4", season: 1, episode: 4, sizeBytes: 3 * GB }) ], 1)
        verify(idx.byEp["1"] === undefined)
        compare(idx.packs.map(function (r) { return r.name }), ["fake e1"])
        // A 4K episode beside 1080p ones is just a bigger episode.
        idx = logic.seasonIndex([ rel({ name: "4k e1", season: 1, episode: 1, sizeBytes: 9 * GB }),
                                  rel({ name: "e2", season: 1, episode: 2, sizeBytes: 3 * GB }),
                                  rel({ name: "e3", season: 1, episode: 3, sizeBytes: 3 * GB }) ], 1)
        compare(idx.byEp["1"][0].name, "4k e1")
        compare(idx.packs.length, 0)
    }

    // Loki S02E01 opened on thirteen 4K rows: best-first put every 1080p
    // release under them. Now 1080p (or the quality you set), 720p, then 4K.
    function test_episodeSourcesArePreferredQualityFirstNot4K() {
        var idx = logic.seasonIndex([ rel({ name: "4k", season: 2, episode: 1, quality: "4K", seedsN: 72 }),
                                      rel({ name: "720", season: 2, episode: 1, quality: "720p", seedsN: 40 }),
                                      rel({ name: "4k hdr", season: 2, episode: 1, quality: "4K", seedsN: 63 }),
                                      rel({ name: "1080 few", season: 2, episode: 1, quality: "1080p", seedsN: 12 }),
                                      rel({ name: "1080", season: 2, episode: 1, quality: "1080p", seedsN: 30 }),
                                      rel({ name: "cam", season: 2, episode: 1, quality: "1080p", source: "CAM", seedsN: 900 }),
                                      rel({ name: "480", season: 2, episode: 1, quality: "480p", seedsN: 99 }) ], 2)
        function names(o) { return logic.episodeReleases(idx, 1, o).map(function (r) { return r.name }) }
        compare(names(), ["1080", "1080 few", "720", "4k", "4k hdr", "480", "cam"])
        // someone who set 4K gets 4K first, the rest as before
        compare(names({ pref: "4K" }), ["4k", "4k hdr", "1080", "1080 few", "720", "480", "cam"])
    }

    function test_episodeSourcesInYourLanguageComeFirst() {
        var idx = logic.seasonIndex([ rel({ name: "4k", season: 2, episode: 1, quality: "4K", seedsN: 72 }),
                                      rel({ name: "ru", season: 2, episode: 1, quality: "1080p", seedsN: 90, langs: ["RU", "EN"] }),
                                      rel({ name: "1080", season: 2, episode: 1, quality: "1080p", seedsN: 50 }),
                                      rel({ name: "leg", season: 2, episode: 1, quality: "1080p", seedsN: 30, audioMode: "sub" }),
                                      rel({ name: "dual 720", season: 2, episode: 1, quality: "720p", seedsN: 8, audioMode: "dub", native: true }),
                                      rel({ name: "dual", season: 2, episode: 1, quality: "1080p", seedsN: 5, audioMode: "dub", native: true }),
                                      rel({ name: "pack ru", season: 2, episode: -1, seedsN: 300, langs: ["RU"] }),
                                      rel({ name: "pack pt", season: 2, episode: -1, seedsN: 3, native: true }) ], 2)
        function names(o) { return logic.episodeReleases(idx, 1, o).map(function (r) { return r.name }) }
        compare(names(), ["dual", "dual 720", "leg", "1080", "4k", "ru", "pack pt", "pack ru"])
        // the setting off: quality, then seeds, whatever the language
        compare(names({ myLang: false }), ["ru", "1080", "leg", "dual", "dual 720", "4k", "pack ru", "pack pt"])
    }

    // Loki S02E01's 7-seed Portuguese release never opened, three times, and
    // stayed on top of the list. One that never opened here goes last.
    function test_aReleaseThatNeverOpenedGoesLast() {
        var idx = logic.seasonIndex([ rel({ name: "dead pt", season: 2, episode: 1, quality: "1080p", seedsN: 7,
                                            audioMode: "dub", native: true, deadBefore: true }),
                                      rel({ name: "pt", season: 2, episode: 1, quality: "1080p", seedsN: 4,
                                            audioMode: "dub", native: true }),
                                      rel({ name: "en", season: 2, episode: 1, quality: "1080p", seedsN: 500 }) ], 2)
        compare(logic.episodeReleases(idx, 1).map(function (r) { return r.name }), ["pt", "en", "dead pt"])
        var rows = logic.tagged([ rel({ name: "dead", seedsN: 900, deadBefore: true }), rel({ name: "live", seedsN: 3 }) ])
        compare(logic.sortRows(rows, "seeds")[0].name, "live")
        compare(logic.mainRelease(rows, "").name, "live")
        // all dead: still offered
        compare(logic.mainRelease([ rel({ name: "only", deadBefore: true }) ], "").name, "only")
    }

    // A row never said where it came from, and an addon you trust could not
    // be picked out of the six.
    function test_aReleaseSaysWhereItComesFromAndCanBeFilteredBy() {
        var rows = [ rel({ name: "a", provider: "Torrentio", sub: "Torrentio / Comando" }),
                     rel({ name: "b", provider: "Torrentio", sub: "Torrentio / BluDV" }),
                     rel({ name: "c", provider: "Meu Addon", sub: "Meu Addon" }),
                     rel({ name: "d", provider: "1337x", sub: "" }) ]
        compare(logic.originOf(rows[0]), "Torrentio · Comando")
        compare(logic.originOf(rows[2]), "Meu Addon")
        compare(logic.originOf(rows[3]), "1337x")
        compare(logic.sourceCounts(rows), [ { value: "", count: 4 }, { value: "Torrentio", count: 2 },
                                            { value: "1337x", count: 1 }, { value: "Meu Addon", count: 1 } ])
        compare(logic.fromSource(rows, "Meu Addon").map(function (r) { return r.name }), ["c"])
        compare(logic.fromSource(rows, "").length, 4)
    }

    function test_theRecommendedEpisodeIsYourQualityNotTheBiggest() {
        var rows = logic.tagged([ rel({ name: "4k", quality: "4K", seedsN: 300, sizeBytes: 100 }),
                                  rel({ name: "1080", quality: "1080p", seedsN: 300, sizeBytes: 100 }) ])
        compare(logic.recommendedIdx(rows, -1, -1), 1)
        compare(logic.recommendedIdx(rows, -1, -1, "4K"), 0)
    }

    function test_anAddonRowStandsForItsPackOnThatEpisode() {
        var GB = 1000 * 1000 * 1000
        // Torrentio's row for E3 of a 321 GB batch, and the same batch as the
        // season pack an indexer found: one row, the one that knows the file.
        var idx = logic.seasonIndex([
            rel({ name: "batch e3", season: 1, episode: 3, sizeBytes: 1.3 * GB, seedsN: 561,
                  fromAddon: true, inPack: true, fileIdx: 2, coverHash: "aa" }),
            rel({ name: "batch", season: 1, episode: -1, sizeBytes: 321 * GB, seedsN: 400, coverHash: "aa" }),
            rel({ name: "other pack", season: 1, episode: -1, sizeBytes: 30 * GB, seedsN: 20, coverHash: "bb" }),
            rel({ name: "single e3", season: 1, episode: 3, sizeBytes: 0.4 * GB, seedsN: 1, coverHash: "cc" }) ], 1)
        compare(logic.episodeReleases(idx, 3).map(function (r) { return r.name }),
                ["batch e3", "single e3", "other pack"])
        // on another episode the indexer's pack row is still offered
        compare(logic.episodeReleases(idx, 4).map(function (r) { return r.name }), ["batch", "other pack"])
    }

    function test_anAddonRowIsNeverMovedToThePacks() {
        var GB = 1000 * 1000 * 1000
        var idx = logic.seasonIndex([
            rel({ name: "addon e1", season: 1, episode: 1, sizeBytes: 40 * GB, fromAddon: true, coverHash: "aa" }),
            rel({ name: "pack", season: 1, episode: -1, sizeBytes: 27 * GB, coverHash: "bb" }) ], 1)
        compare(idx.byEp["1"].map(function (r) { return r.name }), ["addon e1"])
        compare(idx.packs.length, 1)
    }

    function test_mainReleaseHonoursThePreferenceThenFallsBackToBest() {
        var rows = [ rel({ name: "4k", quality: "4K", seedsN: 5 }),
                     rel({ name: "hd", quality: "1080p", seedsN: 1 }),
                     rel({ name: "cam", quality: "1080p", source: "CAM", seedsN: 999 }) ]
        compare(logic.mainRelease(rows, "1080p").name, "hd")
        compare(logic.mainRelease(rows, "720p").name, "4k")
        compare(logic.mainRelease([], "4K"), null)
    }

    function test_episodeRowsCrossTmdbIndexersAndTheLibrary() {
        var idx = logic.seasonIndex([ rel({ name: "e2", season: 1, episode: 2, quality: "4K", seedsN: 30 }),
                                  rel({ name: "e9", season: 1, episode: 9, quality: "720p" }) ], 1)
        var lib = logic.libraryEpisodes([ { tmdbId: 7, videos: [ { season: 1, episode: 1, watched: true, progress: 1 } ] },
                                      { tmdbId: 8, videos: [ { season: 1, episode: 2, watched: true, progress: 1 } ] } ], 7)
        var rows = logic.episodeRows([ { episode: 1, name: "One" }, { episode: 2, name: "Two" },
                                   { episode: 3, name: "Three" } ], idx, lib, 1, "4K")
        compare(rows.map(function (r) { return r.episode }), [1, 2, 3, 9])
        verify(rows[0].lib !== null)
        verify(rows[1].lib === null)                 // another show's file is not ours
        compare(rows[1].main.name, "e2")
        compare(rows[2].offered, false)
        compare(rows[3].title, "")                   // indexers have it, TMDB does not list it
    }

    function test_theStatusLineSaysWhatTheEpisodeIs() {
        compare(logic.episodeStatus({ lib: { watched: true, progress: 1 } }).key, "find_ep_watched")
        compare(logic.episodeStatus({ lib: { progress: 1, watchedPct: 0.42 } }).arg, 42)
        compare(logic.episodeStatus({ lib: { progress: 0.3 } }).key, "hub_ep_coming")
        compare(logic.episodeStatus({ lib: { progress: 1 } }).key, "find_ep_in_library")
        compare(logic.episodeStatus({ lib: null, main: rel({}) }).key, "")
        compare(logic.episodeStatus({ lib: null, main: null, pack: rel({}) }).key, "find_ep_in_pack")
        compare(logic.episodeStatus({ lib: null, main: null, pack: null }).tone, "dim")
    }

    function test_bigLabelAndPreference() {
        compare(logic.bigLabel(rel({ quality: "4K" })), "4K")
        compare(logic.bigLabel(rel({ quality: "1080p", source: "CAM" })), "CAM")
        compare(logic.preferredQuality(3), "4K")
        compare(logic.preferredQuality(0), "1080p")
    }

    function test_onlyRowsNamingTheWholeTitleReachTheStage() {
        var rows = logic.onTitle([ rel({ name: "Resident Evil 2026" }), rel({ name: "Evil Dead" }) ],
                             function (n) { return n.indexOf("Resident") >= 0 ? 100 : 50 })
        compare(rows.length, 1)
        compare(rows[0]._idx, 0)
    }

    // An addon answers by the film's IMDb id: its row is this film whatever its
    // name says ("Sorcerer's Stone", a collection pack). Most of the 223 rows
    // of a Harry Potter page were dropped for not naming the searched title.
    function test_anAddonRowIsTheTitleWhateverItsName() {
        var rows = logic.onTitle([ rel({ name: "Harry Potter 1-8 Complete Collection", fromAddon: true }),
                                   rel({ name: "Harry Potter and the Chamber of Secrets" }) ],
                                 function (n) { return 50 })
        compare(rows.length, 1)
        compare(rows[0]._idx, 0)
    }

    // A Harry Potter page in Portuguese, sorted by seeds alone, opened on three
    // Russian releases. Recommended: the pick, then your language, then the
    // original or unmarked, then other languages; seeds within each.
    function test_recommendedPutsYourLanguageBeforeOthers() {
        var rows = logic.tagged([ rel({ name: "ru", langs: ["RU", "EN"], seedsN: 580 }),
                                  rel({ name: "en", langs: [], seedsN: 575 }),
                                  rel({ name: "pt-dub", langs: ["PT"], native: true, seedsN: 10 }),
                                  rel({ name: "pt-sub", langs: ["PT"], native: true, seedsN: 40 }),
                                  rel({ name: "eng", langs: ["EN"], seedsN: 445 }),
                                  rel({ name: "fr", langs: ["FR"], seedsN: 900 }) ])
        var names = function (out) { return out.map(function (r) { return r.name }) }
        compare(names(logic.sortRows(rows, "recommended", null, 2)),
                [ "pt-dub", "pt-sub", "en", "eng", "fr", "ru" ])
        // no pick in the list: the same order without it up front
        compare(names(logic.sortRows(rows, "recommended", null, -1)),
                [ "pt-sub", "pt-dub", "en", "eng", "fr", "ru" ])
        // seeds alone stays as it was
        compare(names(logic.sortRows(rows, "seeds", null, 2))[0], "fr")
    }

    // What someone looking for a dub sees: dubbed, then what may be, then
    // subtitled, then what says nothing, then other languages.
    function test_dubbedThenMaybeThenTheRest() {
        var rows = logic.tagged([ rel({ name: "en", seedsN: 900 }),
                                  rel({ name: "es", langs: ["ES"], seedsN: 800 }),
                                  rel({ name: "leg", audioMode: "sub", seedsN: 90 }),
                                  rel({ name: "dual", audioMode: "maybe", seedsN: 70 }),
                                  rel({ name: "dub", audioMode: "dub", native: true, seedsN: 2 }) ])
        var order = ["dub", "dual", "leg", "en", "es"]
        compare(logic.sortRows(rows, "recommended", null, -1).map(function (r) { return r.name }), order)
        rows.forEach(function (r) { r.season = 1; r.episode = 1 })
        compare(logic.episodeReleases(logic.seasonIndex(rows, 1), 1).map(function (r) { return r.name }), order)
        // the filter keeps what is certain, not what may be
        compare(logic.applyFilters(rows, { onlyDub: true }).map(function (r) { return r.name }), ["dub"])
    }

    function test_everyRowAnswersWhetherItIsDubbed() {
        function label(o) { var l = logic.dubLabel(rel(o), "PT-BR", tr); return l.tone + " " + l.text }
        compare(label({ audioMode: "dub" }), "dub find_rel_dub(português)")
        compare(label({ audioMode: "dub", ownAudio: true }), "dub find_rel_dub(português)")   // a Brazilian film's own audio
        compare(label({ audioMode: "maybe" }), "maybe find_rel_maybe(português)")
        compare(label({ audioMode: "sub" }), "sub find_rel_sub(português)")
        compare(label({}), "none find_rel_no_sign(português)")
        compare(logic.dubLabel(rel({ audioMode: "dub" }), "", tr), null)   // in English there is no question
        compare(logic.langBits(rel({ audioMode: "maybe" }), "PT-BR", tr, true)[0].text, "find_rel_maybe(português)")
        compare(logic.langBits(rel({}), "PT-BR", tr, true)[0].text, "find_rel_no_sign(português)")
        // the badge says the language, so the small line doesn't again
        compare(logic.metaLine(rel({ provider: "P", langs: ["PT", "EN"] }), tr, "PT-BR"), "P  ·  EN")
        compare(logic.langName("ES"), "español")
        compare(logic.langName(""), "")
    }

    function test_seedsAreSaidInWords() {
        compare(logic.seedsText(rel({ seedsN: 5, seeds: "5" }), tr), "find_rel_seeds(5)")
        compare(logic.seedsText(rel({ seedsN: 1, seeds: "1" }), tr), "find_rel_seeds_1(%1)")
        compare(logic.seedsText(rel({ seeds: "0" }), tr), "state_s_no_seeds(%1)")
        compare(logic.seedsText(rel({ fromAddon: true }), tr), "find_rel_seeds(?)")   // not said is not none
    }

    function test_nothingDubbedIsSaidOnceEveryoneAnswered() {
        var none = [ rel({}), rel({ audioMode: "maybe" }) ]
        var o = { tag: "PT-BR", settled: true, silent: [] }
        compare(logic.dubNotice(none, o, tr), "find_dub_none(PT-BR) find_dub_some_maybe(1)")
        compare(logic.dubNotice([], { tag: "PT-BR", settled: true, silent: ["A", "B"] }, tr),
                "find_dub_none(PT-BR) find_dub_silent(A, B)")
        compare(logic.dubNotice(none, { tag: "PT-BR", settled: false }, tr), "")
        compare(logic.dubNotice(none, { tag: "", settled: true }, tr), "")
        compare(logic.dubNotice(none.concat([ rel({ audioMode: "dub" }) ]), o, tr), "")
    }

    function test_aReleaseAskedByIdIsTheTitleWhateverItsName() {
        compare(logic.onTitle([ rel({ name: "x", byId: true }), rel({ name: "y" }) ],
                              function (n) { return 0 }).length, 1)
    }

    // A box set of every film had more seeds than the film alone and sat right
    // under the pick. Within a group the film comes first; the sets follow.
    function test_recommendedPutsTheFilmBeforeItsBoxSets() {
        var rows = logic.tagged([ rel({ name: "box", langs: ["PT"], native: true, seedsN: 60, inPack: true }),
                                  rel({ name: "film", langs: ["PT"], native: true, seedsN: 3 }),
                                  rel({ name: "en-box", langs: [], seedsN: 500, inPack: true }),
                                  rel({ name: "en-film", langs: [], seedsN: 40 }) ])
        compare(logic.sortRows(rows, "recommended", null, -1).map(function (r) { return r.name }),
                [ "film", "box", "en-film", "en-box" ])
    }

    function test_theNextEpisodeIsTheNextOneOnOffer() {
        var res = [ rel({ name: "e3", season: 1, episode: 3, quality: "1080p", seedsN: 5 }),
                    rel({ name: "e4-720", season: 1, episode: 4, quality: "720p", seedsN: 50 }),
                    rel({ name: "e4-1080", season: 1, episode: 4, quality: "1080p", seedsN: 9 }),
                    rel({ name: "s2e1", season: 2, episode: 1, quality: "1080p" }) ]
        var n = logic.nextEpisode(res, 1, 3, "1080p")
        compare(n.episode, 4)
        compare(n.release.name, "e4-1080")          // the preferred quality, not the best seeded
        n = logic.nextEpisode(res, 1, 4, "1080p")
        compare([n.season, n.episode, n.release.name], [2, 1, "s2e1"])   // across the season break
        compare(logic.nextEpisode(res, 2, 1, "1080p"), null)
    }

    function test_aPackAloneSendsYouToChoose() {
        var res = [ rel({ name: "pack", season: 1, episode: -1 }) ]
        var n = logic.nextEpisode(res, 1, 2, "1080p")
        compare(n.episode, 3)
        compare(n.release, null)
    }

    function test_fitFraction() {
        compare(logic.fitFraction(100, 25), 0.25)
        compare(logic.fitFraction(100, 400), 1)
        compare(logic.fitFraction(0, 10), 0)
        compare(logic.fitFraction(100, -1), 0)
    }

    // ---- one episode's releases ----

    function test_anEpisodeIsNamedByWhatItIs() {
        compare(logic.readableName(rel({ name: "True.Detective.S01E01.1080p.BluRay.DDP5.1.x264", source: "BluRay",
                                         season: 1, episode: 1 }), tr), "BluRay · 5.1")
        // nothing to say: the raw name stays
        compare(logic.readableName(rel({ name: "weird name", season: 1, episode: 1 }), tr), "weird name")
    }

    function test_aPackSaysWhichSeasons() {
        compare(logic.readableName(rel({ name: "Show S01-S04 Complete 1080p", season: 1, source: "WEB" }), tr),
                "find_rel_seasons(1) · find_rel_complete(%1) · WEB")
        compare(logic.readableName(rel({ name: "Show Season 1 Extended 1080p", season: 1, source: "BluRay" }), tr),
                "find_rel_season(1) · find_rel_extended(%1) · BluRay")
    }

    function test_theLanguageLinePutsYoursFirstAndStrong() {
        var bits = logic.langBits(rel({ name: "Show S01E01 DUAL 1080p", audioMode: "dub", langs: ["PT", "EN"], codec: "x264" }),
                                  "PT-BR", tr)
        compare(bits[0].mine, true)
        compare(bits[0].text, "find_rel_dub_sub(português)")
        compare(bits[1].text, "find_rel_audio(EN)")
        compare(bits[2].text, "H.264")
        // no data, no text
        compare(logic.langBits(rel({ name: "x" }), "PT-BR", tr).length, 0)
        // named PT-BR without dub or sub: still yours, and said so
        bits = logic.langBits(rel({ name: "Loki.S02E01.1080p.WEB-DL.PT-BR", langs: ["PT"], native: true }), "PT-BR", tr)
        compare(bits.length, 1)
        compare(bits[0].text, "find_rel_dub(português)")
        compare(bits[0].mine, true)
    }

    function test_recommendedPrefersYourLanguageThenPicture() {
        var rows = logic.tagged([ rel({ name: "a", quality: "4K", seedsN: 500, sizeBytes: 100 }),
                                  rel({ name: "b", quality: "1080p", seedsN: 80, sizeBytes: 100, audioMode: "dub" }),
                                  rel({ name: "c", quality: "1080p", seedsN: 10, sizeBytes: 100, audioMode: "dub" }) ])
        // the bridge's pick wins when it is in the list
        compare(logic.recommendedIdx(rows, 0, -1), 0)
        // otherwise: dubbed in your language, well seeded, before a bigger picture
        compare(logic.recommendedIdx(rows, -1, -1), 1)
        // what does not fit is never the pick
        compare(logic.recommendedIdx([rows[0]], -1, 50), -1)
    }

    function test_fewSeedsAndWhatDoesNotFit() {
        verify(logic.hasFewSeeds(rel({ seedsN: 29 })))
        verify(!logic.hasFewSeeds(rel({ seedsN: 30 })))
        var f = logic.fitOf(rel({ sizeBytes: 500 }), 200)
        verify(!f.fits)
        compare(f.short, 300)
        verify(logic.fitOf(rel({ sizeBytes: 500 }), -1).fits)
    }
}
