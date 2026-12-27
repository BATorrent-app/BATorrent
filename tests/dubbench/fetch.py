#!/usr/bin/env python3
"""Asks every source for every title in titles.json, as the app does, and saves the replies.

    python tests/dubbench/fetch.py OUT_DIR [--candidates | --sites]

BitSearch has a daily limit per address (HTTP 429 once spent, for the app too): do
not run this several times in a row.

Connections are kept open and few per host. A request that gets no answer is
tried again: OUT_DIR says for each one whether the first try worked, because
the app tries once. --candidates asks sources the app does not use instead,
--sites asks each Brazilian site of torrent-indexer about a few titles.
"""
import http.client, json, os, socket, ssl, sys, threading, time, unicodedata
from concurrent.futures import ThreadPoolExecutor
from urllib.parse import quote, urlsplit

HERE = os.path.dirname(os.path.abspath(__file__))
DEADLINE = 60          # seconds for the whole run
DOWN_AFTER = 6         # requests in a row without one answer: stop asking that site
PER_HOST = 4           # open connections to one site
SLOW = {"torrent-indexer.darklyn.org": 1, "apibay.org": 6, "torrents-csv.com": 6}
CTX = ssl.create_default_context()
try:                    # Python on Windows only knows the roots Windows already used
    import certifi
    CTX.load_verify_locations(certifi.where())
except ImportError:
    pass
sys.stdout.reconfigure(encoding="utf-8")

TORRENTIO = "https://torrentio.strem.fun"
ADDONS = {
    "Torrentio": TORRENTIO + "/language=portuguese",
    "TorrentsDB": "https://torrentsdb.com",
    "Peerflix": "https://peerflix.mov",
    "Brazuca Torrents": "https://94c8cb9f702d-brazuca-torrents.baby-beamup.club",
    "Torrentio · Anime (Nyaa)": TORRENTIO + "/providers=nyaasi,tokyotosho,anidex,horriblesubs,nekobt",
    "Torrentio · Português": TORRENTIO + "/providers=comando,bludv,micoleaodublado,yts,eztv,rarbg,1337x|language=portuguese",
}
INDEXERS = {
    "apibay": "https://apibay.org/q.php?q={q}&cat=200",
    "nyaa_api": "https://nyaa.si/api/v2?q={q}&limit=50",
    "torrents_csv": "https://torrents-csv.com/service/search?q={q}&size=50",
    "bitsearch": "https://bitsearch.eu/api/v1/search?q={q}&limit=50",
}
# not in the app: measured to decide whether they should be
TI = "https://torrent-indexer.darklyn.org"
CAND_ADDONS = {"Torrentio BR": TORRENTIO + "/providers=comando,bludv,micoleaodublado",
               "Mico-Leão Dublado": "https://27a5b2bfe3c0-stremio-brazilian-addon.baby-beamup.club"}
TI_SITES = ["comando_torrents", "bludv", "torrent-dos-filmes", "filme_torrent",
            "rede_torrent", "vaca_torrent", "starck-filmes"]


def fold(s):
    s = unicodedata.normalize("NFD", s).lower()
    return "".join(c for c in s if c.isalnum())


def tracker_query(title, year, kind):          # SearchBridgeUtil::trackerQuery
    q = "".join("" if c in "'\u2018\u2019" else c if c.isalnum() or c == "-" or c.isspace() else " " for c in title)
    q = " ".join(q.split())
    return q + " " + year if kind == "movie" and year else q


def names(t):                                  # SearchBridgeUtil::huntTitles
    out = []
    for n in (t["title"], t["originalTitle"], t["englishTitle"]):
        if n and fold(n) not in [fold(o) for o in out]:
            out.append(n)
    return out[:3]


def jobs(titles, mode):
    for i, t in enumerate(titles):
        vid = t["imdbId"] if t["type"] == "movie" else f'{t["imdbId"]}:{t["season"]}:{t["episode"]}'
        for name, base in ({} if mode == "--sites" else CAND_ADDONS if mode else ADDONS).items():
            yield dict(title=i, kind="addon", source=name, id=vid, url=f'{base}/stream/{t["type"]}/{vid}.json')
        if not mode:
            for n in names(t):
                for src, tpl in INDEXERS.items():
                    q = tracker_query(n, t["year"], t["type"])
                    yield dict(title=i, kind="indexer", source=src, id=q, url=tpl.format(q=quote(q, safe="")))
        elif mode == "--candidates":
            for n in names(t)[:1]:
                q = tracker_query(n, "", "")
                yield dict(title=i, kind="candidate", source="torrent-indexer", id=q, url=f"{TI}/search?limit=50&q={quote(q)}")
        elif t["englishTitle"] in ("Dune: Part Two", "The Matrix", "Everybody Hates Chris"):
            q = tracker_query(t["title"], "", "")
            for site in TI_SITES:
                yield dict(title=i, kind="candidate", source="ti:" + site, id=q,
                           url=f"{TI}/indexers/{site}?filter_results=true&q={quote(q)}")


class Pool:
    """A few kept-open connections to one site."""
    def __init__(self, host, n):
        self.host, self.local = host, threading.local()
        self.ex = ThreadPoolExecutor(n)
        self.answered, self.failed = False, 0

    def get(self, path, stop):
        first = None
        tries, start = 0, time.time()
        status, body, err = 0, b"", ""
        if not self.answered and self.failed >= DOWN_AFTER:
            return dict(status=0, firstTry=False, tries=0, ms=0, error="site is down", body="")
        while time.time() < stop:
            tries += 1
            c = getattr(self.local, "c", None)
            reused = c is not None
            try:
                if c is None:
                    c = http.client.HTTPSConnection(self.host, timeout=4, context=CTX)
                    c.connect()
                    c.sock.settimeout(12)
                    self.local.c = c
                c.request("GET", path, headers={"User-Agent": "BATorrent/5.0", "Accept": "application/json"})
                r = c.getresponse()
                status, body, err = r.status, r.read(), ""
                if r.will_close:
                    c.close(); self.local.c = None
            except (OSError, http.client.HTTPException) as e:
                self.local.c = None
                status, err = 0, type(e).__name__
                if reused:          # the site closed an idle connection: not a failure
                    tries -= 1
                    continue
            if first is None:
                first = status == 200
            if status == 200 or (status in (400, 404)) or tries >= (6 if self.answered else 3):
                break
            if status:
                time.sleep(min(6, 1.5 * tries) if status == 429 else 0.5)
                if status != 429 and tries >= 3:
                    break
        self.answered |= status == 200
        self.failed += status != 200
        return dict(status=status, firstTry=bool(first), tries=tries, ms=int((time.time() - start) * 1000),
                    error=err, body=body.decode("utf-8", "replace") if status == 200 else "")


def main():
    out = sys.argv[1]
    os.makedirs(out, exist_ok=True)
    titles = json.load(open(os.path.join(HERE, "titles.json"), encoding="utf-8"))
    start = time.time()
    pools, waiting = {}, []
    for j in jobs(titles, sys.argv[2] if len(sys.argv) > 2 else ""):
        u = urlsplit(j["url"])
        path = quote(u.path, safe="/=:%") + ("?" + u.query if u.query else "")
        if u.netloc not in pools:
            pools[u.netloc] = Pool(u.netloc, SLOW.get(u.netloc, PER_HOST))
        p = pools[u.netloc]
        waiting.append((j, p.ex.submit(p.get, path, start + DEADLINE)))
    replies = [dict(j, **f.result()) for j, f in waiting]
    json.dump(dict(when=time.strftime("%Y-%m-%d %H:%M"), titles=titles, replies=replies),
              open(os.path.join(out, "replies.json"), "w", encoding="utf-8"), ensure_ascii=False)

    by = {}
    for r in replies:
        b = by.setdefault(r["source"], [0, 0, 0, []])
        b[0] += 1; b[1] += r["firstTry"]; b[2] += r["status"] == 200; b[3].append(r["ms"])
    print(f"{'source':28} asked first-try answered median-ms")
    for s, (n, a, b, ms) in by.items():
        print(f"{s:28} {n:5} {a:9} {b:8} {sorted(ms)[len(ms)//2]:9}")
    print(f"{len(replies)} requests in {time.time() - start:.0f} s")


if __name__ == "__main__":
    main()
