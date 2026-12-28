// SPDX-License-Identifier: MIT
// Copyright (c) 2024-2026 Mateus Cruz
// See LICENSE file for details

// The release lists a picked title's page shows beside its art: a film's and a
// game's releases, a season's episodes, one episode's sources. Pure functions
// over the bridge's flat result rows, so tst_FindTitleLogic can drive them.
import QtQuick
import "../widgets/ReleaseRules.js" as Rules

QtObject {
    id: root

    readonly property var qualities: ["4K", "1080p", "720p", "480p"]

    function qualityRank(q) {
        var i = qualities.indexOf(q || "")
        return i < 0 ? 0 : qualities.length - i
    }

    // The settings combo stores 2160p; everything on screen says 4K.
    function preferredQuality(settingIndex) {
        var opts = ["", "1080p", "720p", "4K"]
        return opts[settingIndex] || "1080p"
    }

    function isCam(r) { return (r.source || "") === "CAM" }

    // The pill at the head of a row.
    function bigLabel(r) {
        if (isCam(r)) return "CAM"
        return r.quality || "—"
    }

    function tagged(results) {
        var out = []
        for (var i = 0; i < (results || []).length; i++) {
            var r = results[i]
            if (r._idx === undefined) r._idx = i
            out.push(r)
        }
        return out
    }

    // Only rows that name the whole title. Indexers pad a title search with
    // anything sharing a word; the full table under "All releases" keeps them.
    // An addon's row, and a source asked by id, came by the title's IMDb id, so
    // it is this title whatever its name says.
    function onTitle(results, relevanceOf) {
        return tagged(results).filter(function (r) {
            return r.fromAddon || r.byId === true || relevanceOf(r.name || "") >= 100
        })
    }

    // A release that never opened here goes under every other, whatever the
    // site says of its seeds (it said 7 for a Loki episode nobody seeded).
    function deadLast(a, b) { return (a.deadBefore === true ? 1 : 0) - (b.deadBefore === true ? 1 : 0) }

    function bySeeds(a, b) {
        var dead = deadLast(a, b)
        if (dead !== 0) return dead
        var d = (b.seedsN || 0) - (a.seedsN || 0)
        return d !== 0 ? d : a._idx - b._idx
    }

    // Newest build first for a game: a repack of the latest patch beats a
    // better-seeded copy of an older one, because the older one is what you
    // then patch.
    // Recommended, for a film: the pick, then what is dubbed, what may be, what
    // has your language some other way (subtitles), then the original or
    // unmarked ones, then those in languages you didn't ask for; seeds within
    // each. By seeds alone a page in Portuguese opened on three Russian releases.
    function langTier(r) {
        if (r.audioMode === "dub") return 0
        if (r.audioMode === "maybe") return 1
        if (r.audioMode === "sub" || r.native === true) return 2
        var other = (r.langs || []).some(function (l) { return l !== "EN" && l !== "MULTI" })
        return other ? 4 : 3
    }

    // How many releases of a list are dubbed for sure, and how many may be.
    function dubCount(rows) {
        var out = { dub: 0, maybe: 0 }
        for (var i = 0; i < rows.length; i++) {
            if (rows[i].audioMode === "dub") out.dub++
            else if (rows[i].audioMode === "maybe") out.maybe++
        }
        return out
    }

    // What a list with nothing dubbed says above itself, once everyone has
    // answered; "" when there is a dub, or no telling yet.
    // o: { tag: "PT-BR" ("" = dubs are not a question), settled, silent: [names] }
    function dubNotice(rows, o, tr) {
        if (!o.tag || !o.settled) return ""
        var n = dubCount(rows)
        if (n.dub > 0) return ""
        var out = [tr("find_dub_none").arg(o.tag)]
        if (n.maybe > 0) out.push(tr("find_dub_some_maybe").arg(n.maybe))
        if ((o.silent || []).length > 0) out.push(tr("find_dub_silent").arg(o.silent.join(", ")))
        return out.join(" ")
    }

    // The addon a film's page shows. chosen: { url, name }, null to leave it to
    // the user's order, { url: "all" } for every source in one list (null here).
    // A new configuration changes an addon's link and not its name.
    function pickAddon(addons, chosen) {
        if (chosen && chosen.url === "all") return null
        var i
        if (chosen) {
            for (i = 0; i < addons.length; i++) if (addons[i].url === chosen.url) return addons[i]
            for (i = 0; i < addons.length; i++) if (addons[i].name === chosen.name) return addons[i]
        }
        for (i = 0; i < addons.length; i++)
            if (addons[i].count > 0 || addons[i].state === "asking") return addons[i]
        return null
    }

    // An addon's text without its pictograms. Which line means what is still
    // for the reader: a person before a number becomes the word, a flag its two
    // letters, and any other picture the space it stood for.
    function plainWords(text, tr) {
        var gap = "\u2003"
        var pic = "(?:[\uD83C-\uD83E][\uDC00-\uDFFF]|[\u2300-\u23FF\u2600-\u27BF\u2B00-\u2BFF])[\uFE0F\u200D]*"
        return (text || "").split("\n").map(function (line) {
            var flags = 0
            line = line.replace(/\uD83C([\uDDE6-\uDDFF])\uD83C([\uDDE6-\uDDFF])/g, function (m, a, b) {
                flags++
                return String.fromCharCode(a.charCodeAt(0) - 0xDDE6 + 65, b.charCodeAt(0) - 0xDDE6 + 65)
            })
            if (flags > 0) line = line.replace(/\s*\/\s*/g, ", ")
            line = line.replace(/(?:\uD83D[\uDC64\uDC65]|\uD83C\uDF31)\uFE0F?\s*(\d+)\b(?!\s*(?:seed|peer))/gi, function (m, n) {
                return gap + (n === "1" ? tr("find_rel_seeds_1") : tr("find_rel_seeds").replace("%1", n)) + gap
            })
            line = line.replace(new RegExp("\\s*\\|?\\s*(?:" + pic + ")+\\s*", "g"), gap)
            return line.replace(/\s*\u2003\s*/g, gap).replace(/\u2003(?=[\])])/g, "")
                       .replace(/([\[(])\u2003/g, "$1").trim()
        }).filter(function (l) { return l.length > 0 }).join("\n")
    }

    // The same in the three inks of a row: the name, the facts run together,
    // and the languages (a line of flags) on their own.
    function addonRow(r, tr) {
        var name = "", facts = [], langs = []
        var lines = (r.text || "").split("\n")
        for (var i = 0; i < lines.length; i++) {
            var plain = plainWords(lines[i], tr)
            if (plain.length === 0) continue
            if (name.length === 0) name = plain
            else if (/\uD83C[\uDDE6-\uDDFF]/.test(lines[i])) langs.push(plain)
            else facts.push(plain)
        }
        var label = plainWords(r.label, tr)
        return { name: name, facts: (label.length > 0 ? [label] : []).concat(facts).join("\u2003"), langs: langs.join("\n") }
    }

    // What the eye looks for first, lifted out of those words by its shape (a
    // resolution, "N seeds", "N GB") and never by which addon wrote it. What has
    // no such shape stays in `more`, and `full` is the text as it came.
    function addonGlance(r, addonName, tr) {
        var gap = "\u2003", res = /\b(4320|2160|1440|1080|720|576|480)[pi]\b|\b[48]k\b/i
        var d = addonRow(r, function (k) { return k === "find_rel_seeds_1" ? "1 seeds" : "%1 seeds" })
        var label = plainWords(r.label, tr), rest = d.facts.split(gap)
        if (label.length > 0) rest.splice(0, label.split(gap).length)
        var tidy = function (s) {
            return s.replace(res, "").replace(/\s*\|\s*(?=\||$)|^\s*\|\s*/g, "").replace(/\s+/g, " ").trim()
        }
        var m = res.exec(label) || res.exec(d.facts) || res.exec(d.name)
        var q = m ? m[0].toLowerCase() : ""
        q = q === "2160p" || q === "4k" ? "4K" : q === "4320p" || q === "8k" ? "8K" : q
        var seeds = -1, size = "", more = []
        for (var i = 0; i < rest.length; i++) {
            var n = /^(\d+)\s*(?:seed|peer)\w*$/i.exec(rest[i])
            if (n && seeds < 0) { seeds = parseInt(n[1]); continue }
            if (size.length === 0 && /^\d[\d.,]*\s*[KMGT]i?B\b/i.test(rest[i])) { size = rest[i]; continue }
            if (/\.(mkv|mp4|avi|m2ts|ts)$/i.test(rest[i])) continue    // the file's name, said again
            var t = tidy(rest[i])
            if (t.length > 0) more.push(t)
        }
        var brand = (addonName || "").split(/[\s|]/)[0].toLowerCase()
        var kind = tidy(label.replace(/\[[^\]]*\]/g, " ")).split(" ")
                       .filter(function (w) { return w !== "|" && w.toLowerCase() !== brand }).join(" ")
        if (kind.length > 12) { more.unshift(kind); kind = "" }
        // dots written for spaces, but not the one in "5.1"
        var name = d.name.replace(/\.(mkv|mp4|avi|m2ts|ts)$/i, "")
        if (name.split(".").length > name.split(" ").length)
            name = name.replace(/(\d?)\.(?=(\d?))/g, function (dot, a, b, at, all) {
                var lone = a && b && !/\d/.test(all.charAt(at - 1)) && !/\d/.test(all.charAt(at + 3))
                return lone ? dot : a + " "
            })
        if (d.langs.length > 0) more.push(d.langs.replace(/\n/g, ", "))
        return { quality: q, kind: kind, name: name, size: size, more: more.join(gap), seeds: seeds,
                 seedsText: seeds < 0 ? "" : seeds === 1 ? tr("find_rel_seeds_1") : tr("find_rel_seeds").replace("%1", seeds),
                 full: [r.label, r.text].map(function (s) { return plainWords(s, tr) })
                           .filter(function (s) { return s.length > 0 }).join("\n") }
    }

    // A game's release in the same row: who made it where a film says its
    // resolution, that being what a game torrent is chosen by. pick: the release
    // the page recommends, which this one says how it differs from.
    function gameGlance(r, o, tr) {
        var version = (r.version || "").length > 0 ? "v" + r.version : ""
        var tag = r.notGame === "console" ? tr("find_not_for_pc") : r.notGame === "extra" ? tr("find_not_the_game")
                : o.small ? tr("find_too_small") : (r.trustWhy || "").length > 0 ? tr(r.trustWhy) : ""
        var more = [o.pick && tag.length === 0 ? versionNote(r, o.pick, o.compare, tr) : "", metaLine(r, tr, "")]
                       .filter(function (s) { return s.length > 0 }).join("  ·  ")
        var name = r.fullName || r.name || ""
        return { quality: r.releaseGroup || "", kind: version, name: name,
                 seeds: r.seedsN || 0, seedsText: seedsText(r, tr), size: r.sizeStr || "", more: more,
                 tag: tag, warn: tag.length > 0,
                 full: [name, [version, more].filter(function (s) { return s.length > 0 }).join("  ·  ")].join("\n") }
    }

    // A version two releases can be compared by. "1703" is somebody's build
    // number, and would beat every 1.4.
    function plainVersion(r) { return /^\d{4,}$/.test(r.version || "") ? "" : (r.version || "") }

    function versionNote(r, pick, compare, tr) {
        if (/\bemulators?\b/i.test(r.fullName || r.name || "")) return tr("find_note_emulator")
        if ((r.version || "").length === 0) return tr("find_note_no_version")
        var mine = plainVersion(r), its = plainVersion(pick)
        if (mine.length === 0 || its.length === 0) return ""
        var c = compare(mine, its)
        if (c > 0) return tr("find_note_newer")
        if (c === 0) return tr("find_note_same")
        var year = String(r.uploadDate || "").substring(0, 4)
        return year.length === 4 ? tr("find_note_older_year").arg(year) : tr("find_note_older")
    }

    // Nobody shares it: the trackers just said so, or, unasked, it never opened here.
    function nobodyShares(r) { return r.live !== undefined ? r.live === 0 : r.deadBefore === true }

    // A game's list in the parts its page shows: the release to take, the
    // others, and what nobody should.
    // o: { order (bridge.gameOrder), floor, known, onlyKnown, fits, free, key, compare }
    function gameSplit(rows, o) {
        var place = ({}), i
        for (i = 0; i < o.order.length; i++) place[o.order[i]] = i
        var rank = function (r) { return place[r._idx] === undefined ? o.order.length + r._idx : place[r._idx] }
        var hidden = [], fair = []
        for (i = 0; i < rows.length; i++) {
            var r = rows[i]
            if (o.fits && o.free >= 0 && (r.sizeBytes || 0) > o.free) continue
            if (tooSmall(r, o.floor) || (r.notGame || "").length > 0 || nobodyShares(r)) hidden.push(r)
            else fair.push(r)
        }
        fair.sort(function (a, b) { return rank(a) - rank(b) })
        var trusted = fair.filter(function (r) { return o.known(r.releaseGroup || "") })
        // a row out of the order names some other game
        var pick = trusted.length > 0 && place[trusted[0]._idx] !== undefined ? trusted[0] : null
        var others = (o.onlyKnown && trusted.length > 0 ? trusted : fair).filter(function (r) { return r !== pick })
        var newer = null
        if (pick && plainVersion(pick).length > 0)
            for (i = 0; i < fair.length; i++)
                if (place[fair[i]._idx] !== undefined && plainVersion(fair[i]).length > 0
                    && o.compare(plainVersion(fair[i]), plainVersion(newer || pick)) > 0) newer = fair[i]
        return { pick: pick, newer: newer, hidden: hidden, hasOthers: trusted.length > 0 && trusted.length < fair.length,
                 others: o.key === "recommended" ? others : sortRows(others, o.key, o.compare, -1) }
    }

    // The recommended release and why, one reason a line.
    function pickGlance(r, newer, tr) {
        var checked = r.live !== undefined
        var why = [{ good: true, text: r.official === true ? tr("find_why_official") : tr("find_why_known").arg(r.releaseGroup) }]
        if ((r.version || "").length === 0) why.push({ good: false, text: tr("find_note_no_version") })
        else if (newer) why.push({ good: false, text: tr("find_why_newer").arg(newer.releaseGroup || newer.provider || "?").arg(newer.version) })
        else if (plainVersion(r).length > 0) why.push({ good: true, text: tr("find_why_newest") })
        if (!checked) why.push({ good: false, text: tr("find_why_unchecked") })
        else why.push(r.live < 5 ? { good: false, text: tr("find_why_few") } : { good: true, text: tr("find_why_checked") })
        return { title: (r.version || "").length > 0 ? tr("find_pick_title").arg(r.releaseGroup).arg(r.version) : r.releaseGroup,
                 checked: checked, size: r.sizeStr || "", name: r.fullName || r.name || "", why: why,
                 people: !checked ? ((r.seedsN || 0) > 0 ? seedsText(r, tr) : "")
                         : r.live === 1 ? tr("find_people_1") : tr("find_people").arg(r.live) }
    }

    // What an addon's empty list says.
    function addonNotice(addon, tr) {
        if (!addon) return ""
        if (addon.state === "asking") return tr("search_searching2")
        if (addon.state === "failed") return tr("addon_err_silent").arg(addon.name)
        if ((addon.says || "").length > 0) return tr("find_addon_says").arg(addon.name).arg(plainWords(addon.says, tr))
        return tr("find_no_releases")
    }

    function langName(tag) { return Rules.langName(tag) }

    // Seeds in words. Few is normal for a dub, so only none at all stands out.
    function seedsText(r, tr) {
        if (r.fromAddon === true && (r.seeds || "").length === 0) return tr("find_rel_seeds").arg("?")
        var n = r.seedsN || 0
        return n <= 0 ? tr("state_s_no_seeds") : n === 1 ? tr("find_rel_seeds_1") : tr("find_rel_seeds").arg(n)
    }

    // A release's label for the person looking for a dub: { text, tone }, tone
    // "dub" | "maybe" | "sub" | "none". Null when dubs are not a question. It
    // names the language: "Dubbed" alone doesn't say in what.
    function dubLabel(r, tag, tr) {
        if (!tag) return null
        var lang = langName(tag)
        if (r.audioMode === "dub") return { text: tr("find_rel_dub").arg(lang), tone: "dub" }
        if (r.audioMode === "maybe") return { text: tr("find_rel_maybe").arg(lang), tone: "maybe" }
        if (r.audioMode === "sub") return { text: tr("find_rel_sub").arg(lang), tone: "sub" }
        return { text: tr("find_rel_no_sign").arg(lang), tone: "none" }
    }

    // floor: sizes under it are not the game itself (bridge.gameSizeFloor)
    function tooSmall(r, floor) { return (r.sizeBytes || 0) > 0 && r.sizeBytes < (floor || 0) }
    function sortRows(rows, key, compareVersions, bestIdx) {
        var out = rows.slice()
        if (!key) return out
        if (key === "recommended")
            out.sort(function (a, b) {
                var pa = a._idx === bestIdx ? 0 : 1, pb = b._idx === bestIdx ? 0 : 1
                return pa - pb || deadLast(a, b) || langTier(a) - langTier(b)
                    || (a.inPack ? 1 : 0) - (b.inPack ? 1 : 0) || bySeeds(a, b)
            })
        else if (key === "size_desc")
            out.sort(function (a, b) { return (b.sizeBytes || 0) - (a.sizeBytes || 0) || bySeeds(a, b) })
        else if (key === "size_asc")
            out.sort(function (a, b) { return (a.sizeBytes || 0) - (b.sizeBytes || 0) || bySeeds(a, b) })
        else if (key === "newest" && compareVersions)
            out.sort(function (a, b) {
                var pa = a._idx === bestIdx ? 0 : 1, pb = b._idx === bestIdx ? 0 : 1
                return pa - pb || deadLast(a, b)
                    || compareVersions(b.version || "", a.version || "") || bySeeds(a, b)
            })
        else
            out.sort(bySeeds)
        return out
    }

    // f: { quality, hideCam, onlyDub, fits, free } — free < 0 when unknown.
    function applyFilters(rows, f) {
        return rows.filter(function (r) {
            if (f.quality && r.quality !== f.quality) return false
            if (f.hideCam && isCam(r)) return false
            if (f.onlyDub && r.audioMode !== "dub") return false
            if (f.fits && f.free >= 0 && (r.sizeBytes || 0) > f.free) return false
            return true
        })
    }

    // The quality chips: every quality present, in rank order, with its count.
    function qualityCounts(rows) {
        var counts = ({})
        for (var i = 0; i < rows.length; i++) {
            var q = rows[i].quality || ""
            if (q) counts[q] = (counts[q] || 0) + 1
        }
        var out = [{ value: "", count: rows.length }]
        for (var j = 0; j < qualities.length; j++)
            if (counts[qualities[j]]) out.push({ value: qualities[j], count: counts[qualities[j]] })
        return out
    }


    function hasCam(rows) {
        for (var i = 0; i < rows.length; i++) if (isCam(rows[i])) return true
        return false
    }

    // The meta line of a compact row: where it is from, what it speaks (the
    // dub label is a badge of its own, so `tag`'s language is not said again).
    function metaLine(r, tr, tag) {
        var parts = [r.sub || r.provider || ""]
        var mine = String(tag || "").split("-")[0].toUpperCase()
        var ls = (r.langs || []).filter(function (l) { return mine.length === 0 || String(l).toUpperCase() !== mine })
        if (ls.length > 3) parts.push(tr("find_n_languages").arg(ls.length))
        else if (ls.length > 0) parts.push(ls.join("/"))
        return parts.filter(function (p) { return p.length > 0 }).join("  ·  ")
    }

    // What a season's results hold, per episode. A pack (season, no episode)
    // covers every episode of its season, so it is kept apart and offered on
    // each one instead of being counted as an episode of its own.
    function seasonIndex(results, season) {
        var byEp = ({})
        var packs = []
        var rows = tagged(results)
        for (var i = 0; i < rows.length; i++) {
            var r = rows[i]
            if (r.season !== season) continue
            if ((r.episode || 0) > 0) {
                if (!byEp[r.episode]) byEp[r.episode] = []
                byEp[r.episode].push(r)
            } else {
                packs.push(r)
            }
        }
        // A name can claim one episode while the size says season: a 27 GB
        // "episode 1" next to 2 GB episodes. One that weighs most of a pack,
        // or several times the usual episode, is offered as a pack instead.
        var smallestPack = 0
        for (var p = 0; p < packs.length; p++) {
            var ps = packs[p].sizeBytes || 0
            if (ps > 0 && (smallestPack === 0 || ps < smallestPack)) smallestPack = ps
        }
        var sizes = []
        for (var e in byEp)
            for (var j = 0; j < byEp[e].length; j++)
                if ((byEp[e][j].sizeBytes || 0) > 0) sizes.push(byEp[e][j].sizeBytes)
        sizes.sort(function (a, b) { return a - b })
        var median = sizes.length >= 3 ? sizes[Math.floor(sizes.length / 2)] : 0
        for (var ep in byEp) {
            byEp[ep] = byEp[ep].filter(function (x) {
                // an addon row names the file inside the torrent; its size is that file's
                if (x.fromAddon === true) return true
                var s = x.sizeBytes || 0
                var seasonSized = (smallestPack > 0 && s >= smallestPack * 0.6) || (median > 0 && s > median * 5)
                if (seasonSized) packs.push(x)
                return !seasonSized
            })
            if (byEp[ep].length === 0) delete byEp[ep]
        }
        for (var k in byEp) byEp[k].sort(bySeeds)
        packs.sort(bySeeds)
        return { byEp: byEp, packs: packs }
    }

    // The order qualities are offered in: the preferred one, then 1080p, 720p,
    // 4K, 480p, then rows that don't say. Best-first put a page of 15 GB 4K
    // releases above every 1080p one. 0 is first.
    function prefRank(q, pref) {
        if (q && q === pref) return 0
        var order = ["1080p", "720p", "4K", "480p"]
        var i = order.indexOf(q || "")
        return i < 0 ? order.length + 1 : i + 1
    }


    // o: { pref, myLang } — pref a quality ("1080p"), myLang whether your
    // language goes first (the preferNativeLang setting).
    function episodeOrder(o) {
        var pref = (o && o.pref) || "1080p"
        var myLang = !o || o.myLang !== false
        return function (a, b) {
            return deadLast(a, b)
                || (myLang ? langTier(a) - langTier(b) : 0)
                || (isCam(a) ? 1 : 0) - (isCam(b) ? 1 : 0)
                || prefRank(a.quality, pref) - prefRank(b.quality, pref)
                || bySeeds(a, b)
        }
    }

    // One episode's sources: its own releases, then the season packs that
    // contain it, each in episodeOrder. A torrent is listed once: the stream
    // addons answer with packs the indexers also found, and their row, which
    // knows the episode's file, is the one kept.
    function episodeReleases(index, episode, o) {
        var order = episodeOrder(o)
        var own = (index.byEp[episode] || []).slice().sort(order)
        var all = own.concat(index.packs.slice().sort(order))
        var keep = ({})
        for (var i = 0; i < all.length; i++) {
            var h = all[i].coverHash || ""
            if (h.length > 0 && (!keep[h] || (all[i].fromAddon === true && keep[h].fromAddon !== true)))
                keep[h] = all[i]
        }
        return all.filter(function (r) {
            var h = r.coverHash || ""
            return h.length === 0 || keep[h] === r
        })
    }

    // ---- where a release comes from ----

    // The addon or indexer that answered: what the source filter picks by.
    function sourceOf(r) { return r.provider || r.sub || "" }

    // Where it comes from as a row says it: the addon and, when the addon
    // says it, the site it found it on ("Torrentio · Comando").
    function originOf(r) {
        var s = String(r.sub || "")
        if (s.length === 0) return r.provider || ""
        return s.split(" / ").filter(function (p) { return p.length > 0 }).join(" · ")
    }

    // The source filter's options: every source present, most releases first.
    function sourceCounts(rows) {
        var counts = ({})
        for (var i = 0; i < rows.length; i++) {
            var s = sourceOf(rows[i])
            if (s) counts[s] = (counts[s] || 0) + 1
        }
        var names = Object.keys(counts)
        names.sort(function (a, b) { return counts[b] - counts[a] || a.localeCompare(b) })
        var out = [{ value: "", count: rows.length }]
        for (var j = 0; j < names.length; j++) out.push({ value: names[j], count: counts[names[j]] })
        return out
    }

    function fromSource(rows, source) {
        if (!source) return rows
        return rows.filter(function (r) { return sourceOf(r) === source })
    }

    // The release a row speaks for: the preferred quality when someone has
    // it, otherwise the best quality on offer.
    function mainRelease(rows, pref) {
        var pool = (rows || []).filter(function (r) { return !isCam(r) })
        var alive = pool.filter(function (r) { return r.deadBefore !== true })
        if (alive.length > 0) pool = alive
        var wanted = pool.filter(function (r) { return r.quality === pref })
        if (wanted.length > 0) pool = wanted
        pool.sort(function (a, b) {
            var q = qualityRank(b.quality) - qualityRank(a.quality)
            return q !== 0 ? q : bySeeds(a, b)
        })
        return pool.length > 0 ? pool[0] : null
    }

    // The episode after (season, episode) among the results, and the release to
    // take for it. A season pack is never that release: playing one opens its
    // largest file, which is rarely the episode asked for.
    function nextEpisode(results, season, episode, pref) {
        var here = seasonIndex(results, season)
        var own = here.byEp[episode + 1]
        if (own) return { season: season, episode: episode + 1, release: mainRelease(own, pref) || own[0] }
        var after = seasonIndex(results, season + 1).byEp[1]
        if (after) return { season: season + 1, episode: 1, release: mainRelease(after, pref) || after[0] }
        // only a pack holds it: the episode's sources are where to choose
        if (here.packs.length > 0) return { season: season, episode: episode + 1, release: null }
        return null
    }

    // season_episode -> what is on this disk, for one show.
    function libraryEpisodes(groups, tmdbId) {
        var out = ({})
        if (!(tmdbId > 0)) return out
        for (var g = 0; g < (groups || []).length; g++) {
            if (groups[g].tmdbId !== tmdbId) continue
            var vids = groups[g].videos || []
            for (var v = 0; v < vids.length; v++)
                out[vids[v].season + "_" + vids[v].episode] = vids[v]
        }
        return out
    }

    // An episode row on the search screen: TMDB's listing, what the indexers
    // offer for it, and whether it is already here.
    function episodeRows(tmdbEpisodes, index, library, season, pref) {
        var rows = []
        var listed = ({})
        var eps = tmdbEpisodes || []
        function row(n, title, still) {
            var own = index.byEp[n] || []
            var main = mainRelease(own, pref) || (own.length > 0 ? own[0] : null)
            var lib = library[season + "_" + n] || null
            return { episode: n, title: title || "", still: still || "",
                     main: main, pack: !main && index.packs.length > 0 ? index.packs[0] : null,
                     lib: lib,
                     offered: own.length > 0 || index.packs.length > 0 }
        }
        for (var e = 0; e < eps.length; e++) {
            listed[eps[e].episode] = true
            rows.push(row(eps[e].episode, eps[e].name, eps[e].still))
        }
        for (var k in index.byEp) {
            var n = Number(k)
            if (!listed[n]) rows.push(row(n, "", ""))
        }
        rows.sort(function (a, b) { return a.episode - b.episode })
        return rows
    }

    // The line under an episode's title, as { key, arg, tone }. tone picks the
    // colour: "dim" no source, "ok" on disk, "accent" part-watched, "" plain.
    function episodeStatus(ep) {
        var lib = ep.lib
        if (lib) {
            if (lib.watched === true) return { key: "find_ep_watched", arg: "", tone: "ok" }
            if ((lib.progress || 0) < 1)
                return { key: "hub_ep_coming", arg: Math.floor((lib.progress || 0) * 100), tone: "" }
            if ((lib.watchedPct || 0) > 0)
                return { key: "find_ep_pct_watched", arg: Math.round(lib.watchedPct * 100), tone: "accent" }
            return { key: "find_ep_in_library", arg: "", tone: "ok" }
        }
        if (ep.main) return { key: "", arg: "", tone: "" }
        if (ep.pack) return { key: "find_ep_in_pack", arg: "", tone: "" }
        return { key: "find_ep_no_sources", arg: "", tone: "dim" }
    }

    function isSlow(r) { return !!r && (r.seedsN || 0) < 10 }

    // ---- one episode's releases, as people read them ----

    // Under this many seeds a release says so, in orange.
    function hasFewSeeds(r) { return !!r && Rules.fewSeeds(r.seedsN || 0) }

    // The release's name as a person would say it: what it was made from and
    // how it sounds for an episode ("BluRay · 5.1"); which season(s) and cut
    // for a pack ("Season 1 · BluRay", "Seasons 1–4 · complete"). The raw
    // name stays in the tooltip. tr: i18n.t.
    function readableName(r, tr) {
        var n = r.name || ""
        var bits = []
        if (!((r.episode || 0) > 0)) {
            var span = seasonSpan(n)
            if (span && parseInt(span[2]) > parseInt(span[1])) {
                bits.push(tr("find_rel_seasons").arg(parseInt(span[1])).arg(parseInt(span[2])))
                if (/complete/i.test(n)) bits.push(tr("find_rel_complete"))
            } else if ((r.season || 0) > 0) {
                bits.push(tr("find_rel_season").arg(r.season))
            }
            if (/\bextended\b/i.test(n)) bits.push(tr("find_rel_extended"))
        }
        if (r.hdr === true) bits.push(r.quality === "4K" ? "4K HDR" : "HDR")
        else if ((r.source || "").length > 0 && r.source !== "CAM") bits.push(r.source)
        var ch = /\b(?:DDP?|AAC|DTS(?:-HD)?|AC3|E-?AC-?3|TrueHD|Atmos)?[ ._]?([257])[ ._]([01])\b/i.exec(n)
        if (ch && (r.episode || 0) > 0) bits.push(ch[1] + "." + ch[2])
        if (bits.length > 0) return bits.join(" · ")
        // nothing it is made of: who released it, then the raw name
        return (r.releaseGroup || "").length > 0 ? r.releaseGroup : n
    }

    // "S01-S04", "Seasons 1–3": [match, first, last], or null. NameParser
    // (C++) finds the same marker, but only keeps the first season.
    function seasonSpan(name) {
        return /\bS(?:eason)?[ ._-]?0?(\d{1,2})\s*[-–~]\s*S?(?:eason)?[ ._-]?0?(\d{1,2})\b/i.exec(name || "")
    }

    // H.264 / H.265 the way players name them, from x264, AVC, HEVC...
    function codecName(c) {
        var k = String(c || "").toLowerCase()
        if (k === "x264" || k === "h264" || k === "avc" || k === "h.264") return "H.264"
        if (k === "x265" || k === "h265" || k === "hevc" || k === "h.265") return "H.265"
        return c || ""
    }

    // The line under the name: the person's language first and strong ("Audio
    // and subtitles in português"), the others plain, then the codec. [{text, mine}]; empty
    // parts never show (no data, no text). myTag is "PT-BR" style. asked: a dub
    // is a question here, so a release with no sign of one says that too.
    function langBits(r, myTag, tr, asked) {
        var out = []
        var mode = r.audioMode || ""
        var mine = String(myTag || "").split("-")[0].toUpperCase()
        var lang = langName(myTag)
        // made in your language: that is its audio, whatever the name says of subs
        if (mode === "dub" && r.ownAudio === true) out.push({ text: tr("find_rel_dub").arg(lang), mine: true })
        else if (mode === "maybe") out.push({ text: tr("find_rel_maybe").arg(lang), mine: true })
        // dubbed and also subtitled: the name says DUAL, legendado or subs
        else if (mode === "dub" && /\b(dual|legendad[oa]|subs?|multi[ ._-]?subs?)\b/i.test(r.name || ""))
            out.push({ text: tr("find_rel_dub_sub").arg(lang), mine: true })
        else if (mode === "dub") out.push({ text: tr("find_rel_dub").arg(lang), mine: true })
        else if (mode === "sub") out.push({ text: tr("find_rel_sub").arg(lang), mine: true })
        // named in your language without saying dub or sub ("WEB-DL.PT-BR"):
        // it is in your language all the same, and the line used to leave it out
        else if (mine.length > 0 && (r.langs || []).some(function (l) { return String(l).toUpperCase() === mine }))
            out.push({ text: tr("find_rel_dub").arg(lang), mine: true })
        // nothing says it is: a quiet word, so every row answers the question
        else if (mode === "original" && asked === true)
            out.push({ text: tr("find_rel_no_sign").arg(lang), mine: false })
        var others = (r.langs || []).filter(function (l) { return String(l).toUpperCase() !== mine })
        var multi = others.some(function (l) { return String(l).toUpperCase() === "MULTI" })
        if (others.length > 3 || multi) out.push({ text: tr("find_rel_multi"), mine: false })
        else if (others.length > 0) out.push({ text: tr("find_rel_audio").arg(others.join("/")), mine: false })
        var codec = codecName(r.codec)
        if (codec.length > 0) out.push({ text: codec, mine: false })
        return out
    }

    // The one to mark Recommended in a list: the bridge's pick when it is in
    // the list, else the first that fits and is well seeded (the list comes
    // sorted by language, quality, then seeds). -1 when none qualifies.
    // pref: the preferred quality, as episodeOrder takes it.
    function recommendedIdx(rows, bridgeBest, freeBytes, pref) {
        for (var i = 0; i < rows.length; i++) if (rows[i]._idx === bridgeBest) return bridgeBest
        var best = -1, bestScore = -1
        for (var j = 0; j < rows.length; j++) {
            var r = rows[j]
            if (hasFewSeeds(r) || !fitOf(r, freeBytes).fits) continue
            var score = recommendScore(r, pref)
            if (score > bestScore) { bestScore = score; best = r._idx }
        }
        return best
    }
    // Seeds × quality × size × the person's language: in their language first,
    // then the quality they prefer (1080p unless set), then the healthier
    // swarm, then the smaller file.
    function recommendScore(r, pref) {
        var mine = 4 - Math.min(3, langTier(r))   // 4 dubbed … 1 the original
        var seeds = Math.min(1, Math.log((r.seedsN || 0) + 1) / Math.log(1000))
        var gb = (r.sizeBytes || 0) / 1073741824
        var q = 6 - prefRank(r.quality, pref || "1080p")
        return mine * 1000 + q * 100 + seeds * 50 - Math.min(20, gb)
    }

    // How a release sits on the save disk: {fits, short} with short the bytes missing.
    function fitOf(r, freeBytes) {
        var need = r.sizeBytes || 0
        if (!(freeBytes >= 0) || need <= freeBytes) return { fits: true, short: 0 }
        return { fits: false, short: need - freeBytes }
    }

    // How much of the space a game needs is free: the fill of the disk bar.
    function fitFraction(needBytes, freeBytes) {
        if (!(needBytes > 0) || freeBytes < 0) return 0
        return Math.max(0, Math.min(1, freeBytes / needBytes))
    }
}
