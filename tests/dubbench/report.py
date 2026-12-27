#!/usr/bin/env python3
"""How well the app finds and names Brazilian dubs, from fetch.py's replies and dubbench's lists.

    python tests/dubbench/report.py REPLIES.json ROWS.json [CANDIDATES.json] [--wrong]

What counts as dubbed here is decided from everything any source said about a
torrent: its name, its file, the site it came from and the language line the
addons add. It is not read from the audio tracks. Three answers:
  yes    a word, a site or a language line says Portuguese audio
  maybe  could be: MULTI, or Portuguese among many flags that may be subtitles
  no     nothing says it
"""
import collections, json, re, sys
sys.stdout.reconfigure(encoding="utf-8")

FLAG = "[\U0001F1E6-\U0001F1FF]{2}"
PT, BR = "\U0001F1F5\U0001F1F9", "\U0001F1E7\U0001F1F7"
BR_SITES = {"Comando", "BluDV", "MicoLeaoDublado"}
W = lambda p: re.compile(p, re.I)
DUB = W(r"dublad[oa]|dublagem|\bnacional\b|dual[ ._-]?[aá]udio[ ._-]*pt|(?<!sub[ ._-])(?<!leg[ ._-])\bpt[ ._-]?br\b|\bportugu[eê]se?\b|\bbrazilian\b|\b(ita|eng|spa|fre|esp|jpn)[ ._/+-]+por\b|\bpor[ ._/+-]+(ita|eng|spa|fre|esp)\b")
SUBS = W(r"legendad[oa]|multi(ple)?[ ._-]*sub|\bpt[ ._]subs?\b|\bsubs?\b[^\]]*\bpor\b|\[sub:|MSubs|POR-BR\]")
DUAL = W(r"\bdual\b(?![ ._-]?(lat|spa))")
MULTI = W(r"\bmulti\b|multi[ ._-]?(audio|dub|lang)")
OTHER = W(r"\blatino\b|castellano|espa[nñ]ol|spanish|\bita\b|italian|french|\bvff\b|german|\brus\b|hindi|tamil|telugu|korean|[\u0400-\u04ff]")


def hash_of(s):
    m = re.search(r"btih:([0-9a-z]+)", s, re.I)
    return (m[1] if m else s).lower()


def evidence(replies, works=None):
    """(title index, hash) -> [(title index, source, text, site)] from every reply."""
    out = collections.defaultdict(list)
    for r in replies:
        if r["status"] != 200:
            continue
        try:
            d = json.loads(r["body"])
        except ValueError:
            continue
        if r["kind"] == "addon":
            for s in d.get("streams") or []:
                if s.get("infoHash"):
                    t = s.get("title") or s.get("description") or ""
                    site = re.search("⚙\ufe0f?\\s*(.+)", t)
                    out[r["title"], s["infoHash"].lower()].append((r["title"], r["source"], t + "\n" + (s.get("behaviorHints") or {}).get("filename", ""),
                                                       site[1].strip() if site else ""))
            continue
        rows = d if isinstance(d, list) else d.get("results") or d.get("torrents") or d.get("hits") or []
        for x in rows:
            h = x.get("info_hash") or x.get("infohash") or x.get("hash") or ""
            n = x.get("name") or x.get("title") or ""
            if r["source"] == "torrent-indexer":
                imdb = x.get("imdb") or ""          # its search answers with whatever shares a word
                if works and works[r["title"]]["imdbId"] not in imdb: continue
                n += "\n" + (x.get("original_title") or "") + "\nÁudio: " + ",".join(x.get("audio") or [])
            if h:
                out[r["title"], h.lower()].append((r["title"], r["source"], n, "torrent-indexer" if r["source"] == "torrent-indexer" else ""))
    return out


def truth(texts, work):
    best = "no"
    for _, source, text, site in texts:
        flags = re.findall(FLAG, text)
        pt = PT in flags or BR in flags
        subs = bool(SUBS.search(text))
        names = "\n".join(l for l in text.split("\n") if not re.search("👤|" + FLAG, l))
        if source == "Mico-Leão Dublado": return "yes"      # nothing else is in it
        if site == "torrent-indexer":
            if re.search(r"Áudio:.*(portugu|brazil)", text, re.I): return "yes"
            continue
        if work["originalLanguage"] == "pt":
            own = [squash(work[k]) for k in ("title", "englishTitle") if len(squash(work[k])) > 3]
            if not (site or any(o in squash(names) for o in own)): continue   # another title
            if MULTI.search(names) or not OTHER.search(names): return "yes"   # its own audio is Portuguese
            best = "maybe"
            continue
        if DUB.search(names) and not subs: return "yes"
        if re.search(r"dublad[oa]|dublagem", names, re.I): return "yes"
        if site in BR_SITES and (pt or DUAL.search(names)) and not re.search("legendado", names, re.I): return "yes"
        pt_title = squash(work["title"]) not in squash(work["englishTitle"]) and squash(work["title"]) in squash(names)
        if pt_title and DUAL.search(names): return "yes"
        # The addon's own word beside the flags. Flags alone are often subtitles:
        # YTS's English films carry Portugal's.
        if pt and len(flags) <= 3 and not subs and re.search("^(Dual Audio|Dubbed)", text, re.M): return "yes"
        if pt or MULTI.search(names) and not OTHER.search(names) or DUAL.search(names) and not OTHER.search(names) or pt_title:
            best = "maybe"
    return best


def squash(s):
    import unicodedata
    return "".join(c for c in unicodedata.normalize("NFD", s.lower()) if c.isalnum())


def main():
    files = [a for a in sys.argv[1:] if not a.startswith("--")]
    data = json.load(open(files[0], encoding="utf-8"))
    pages = json.load(open(files[1], encoding="utf-8"))
    ev = evidence(data["replies"])
    works = data["titles"]
    nat, foreign = collections.Counter(), collections.Counter()
    tot, wrong, provs = collections.Counter(), [], collections.defaultdict(collections.Counter)
    print("Dub = said to be Portuguese by the evidence; app = what the app marks; pos = first Dub in the list")
    print(f"{'title':32}{'list':>5}{'dub':>5}{'maybe':>6} |{'app':>4}{'right':>6}{'missed':>7}{'wrong':>6} | {'pos':>3}  best pick")
    for ti, (w, p) in enumerate(zip(works, pages)):
        n, pos, best = collections.Counter(), 0, "-"
        for i, r in enumerate(p["rows"]):
            t = truth(ev.get((ti, hash_of(r["coverHash"]))) or [(0, "", r["name"], "")], w)
            # "ownAudio" came with the "maybe" answer; before it, the page also
            # offered what only named the language as being in it
            app = r["audioMode"] == "dub" or "ownAudio" not in r and bool(r["native"]) and r["audioMode"] != "sub"
            if r["audioMode"] == "maybe": n["m_" + t] += 1
            n["dub"] += t == "yes"; n["maybe"] += t == "maybe"; n["app"] += app
            n["right"] += app and t == "yes"; n["missed"] += not app and t == "yes"
            n["wrong"] += app and t == "no"; n["unsure"] += app and t == "maybe"
            provs[r["provider"]]["rows"] += 1; provs[r["provider"]]["dub"] += t == "yes"
            if t == "yes" and not pos: pos = i + 1
            if r["_idx"] == p["best"]: best = f"{t:5} {r['name'][:58]}"
            if (app != (t == "yes")): wrong.append((w["englishTitle"], "missed" if t == "yes" else "WRONG" if t == "no" else "unsure" if app else "maybe", r["name"][:110], r["langs"], r["sub"]))
        n["list"] = len(p["rows"]); tot.update(n)
        (nat if w["originalLanguage"] == "pt" else foreign).update(n)
        tot["has"] += n["dub"] > 0; tot["top"] += pos == 1; tot["bestdub"] += best.startswith("yes")
        print(f"{(w['title'] or '')[:31]:32}{n['list']:5}{n['dub']:5}{n['maybe']:6} |{n['app']:4}{n['right']:6}{n['missed']:7}{n['wrong']:6} | {pos or '-':>3}  {best}")
    for name, x in (("FOREIGN TITLES", foreign), ("MADE IN PORTUGUESE", nat), ("TOTAL", tot)):
        print(f"{name:32}{x['list']:5}{x['dub']:5}{x['maybe']:6} |{x['app']:4}{x['right']:6}{x['missed']:7}{x['wrong']:6} |  marked but unsure {x['unsure']}")
    if tot["m_yes"] + tot["m_maybe"] + tot["m_no"]:
        print(f"said to be maybe dubbed: {tot['m_yes']} are, {tot['m_maybe']} could be, {tot['m_no']} are not; "
              f"of the missed, {tot['missed'] - tot['m_yes']} get no label at all")
    print(f"titles with a dub on the page {tot['has']}/{len(works)}; first in the list {tot['top']}; best pick is one {tot['bestdub']}; app marks unsure {tot['unsure']}")
    print("\nsource rows/dubs on the page:", ", ".join(f"{k} {v['rows']}/{v['dub']}" for k, v in sorted(provs.items(), key=lambda x: -x[1]["dub"])))

    groups = [("used", data["replies"])]
    if len(files) > 2: groups.append(("candidate", json.load(open(files[2], encoding="utf-8"))["replies"]))
    print("\nWhat each source brings (dub = torrents, alone = no other source the app uses has it)")
    allsrc = collections.defaultdict(set)
    for kind, reps in groups:
        for key, e in evidence(reps, works).items():
            for _, s, *_ in e: allsrc[key].add((kind, s))
    merged = evidence([r for _, reps in groups for r in reps], works)
    c = collections.defaultdict(collections.Counter)
    for (t, h), srcs in allsrc.items():
        yes = truth(merged[t, h], works[t]) == "yes"
        used = {s for k, s in srcs if k == "used"}
        for k, s in srcs:
            c[k, s]["all"] += 1; c[k, s]["dub"] += yes
            c[k, s]["alone"] += yes and not (used - {s})
            if yes: c[k, s]["t%d" % t] = 1
    for (k, s), v in sorted(c.items(), key=lambda x: (x[0][0] != "used", -x[1]["dub"])):
        print(f"  {k:10}{s:28}{v['all']:5} torrents {v['dub']:4} dub {v['alone']:4} alone, on {sum(1 for x in v if x[0] == 't')} titles")
    if "--wrong" in sys.argv:
        for x in wrong: print(*x, sep=" | ")


if __name__ == "__main__":
    main()
