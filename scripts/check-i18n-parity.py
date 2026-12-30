#!/usr/bin/env python3
"""Fail CI when translation locales drift, duplicate keys, or referenced keys miss.

Parity:   every translations/*.json must share the same key set as en.json.
Dupes:    no file may repeat a key (json.loads keeps last-wins silently).
Usage:    every i18n.t("key") / tr_("key") in src/ must exist in en.json.
Shipped:  every translations/*.json is bundled in src/resources.qrc, and the
          qrc bundles no locale without a file.
Leftover: no locale repeats an English sentence or calls the Find tab "Find".
In code:  no Portuguese text in src/, and no fixed sentence in a QML text.

Run:      python3 scripts/check-i18n-parity.py
Exit 0 on success, 1 on drift. Prints a concise report either way.
"""
from __future__ import annotations

import json
import re
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
TRANS = ROOT / "translations"
SRC = ROOT / "src"
QRC = SRC / "resources.qrc"

# Keys that are built dynamically (prefix + suffix): skip exact-match requirement
# when the source only has the prefix. Listed explicitly so we still verify the
# composed forms that are known at check time.
DYNAMIC_PREFIXES = (
    "hub_gs_",  # hub game state fragments assembled in QML
)


def _load_object(path: Path) -> tuple[dict, list[str]]:
    """Parse a JSON object; return (data, duplicate_keys)."""
    dups: list[str] = []

    def hook(pairs: list[tuple[str, object]]) -> dict:
        out: dict = {}
        for k, v in pairs:
            if k in out:
                dups.append(k)
            out[k] = v
        return out

    data = json.loads(path.read_text(encoding="utf-8"), object_pairs_hook=hook)
    if not isinstance(data, dict):
        raise SystemExit(f"{path.name}: expected a JSON object")
    return data, dups


def load_locales() -> tuple[dict[str, set[str]], list[str]]:
    out: dict[str, set[str]] = {}
    errs: list[str] = []
    for p in sorted(TRANS.glob("*.json")):
        data, dups = _load_object(p)
        out[p.name] = set(data)
        if dups:
            uniq = sorted(set(dups))
            sample = uniq[:5]
            more = f" (+{len(uniq) - 5} more)" if len(uniq) > 5 else ""
            errs.append(f"{p.name}: {len(uniq)} duplicate key(s) (e.g. {sample}){more}")
    if "en.json" not in out:
        raise SystemExit("translations/en.json missing")
    return out, errs


def check_parity(locales: dict[str, set[str]]) -> list[str]:
    en = locales["en.json"]
    errs: list[str] = []
    for name, keys in locales.items():
        missing = sorted(en - keys)
        extra = sorted(keys - en)
        if missing:
            errs.append(f"{name}: missing {len(missing)} keys (e.g. {missing[:5]})")
        if extra:
            errs.append(f"{name}: extra {len(extra)} keys not in en (e.g. {extra[:5]})")
    return errs


# i18n.t("key") / i18n.t('key') and C++ tr_("key")
KEY_RE = re.compile(
    r"""(?:i18n\.t|tr_)\(\s*(["'])([A-Za-z0-9_.-]+)\1"""
)
# keys the addon tables hand to QML, which translates them there
TABLE_KEY_RE = re.compile(r'"((?:addon_sug|src_note)_[a-z0-9_]+)"')


def collect_used_keys() -> set[str]:
    used: set[str] = set()
    for path in list(SRC.rglob("*.qml")) + list(SRC.rglob("*.cpp")) + list(SRC.rglob("*.h")):
        text = path.read_text(encoding="utf-8", errors="replace")
        for m in KEY_RE.finditer(text):
            used.add(m.group(2))
        used.update(TABLE_KEY_RE.findall(text))
    return used


def check_used(en: set[str], used: set[str]) -> list[str]:
    errs: list[str] = []
    missing = sorted(
        k for k in used
        if k not in en and not any(k.startswith(p) for p in DYNAMIC_PREFIXES)
    )
    if missing:
        sample = missing[:20]
        more = f" (+{len(missing) - 20} more)" if len(missing) > 20 else ""
        errs.append(f"referenced keys missing from en.json: {sample}{more}")
    return errs


QRC_LOCALE_RE = re.compile(r"<file>\.\./translations/([^<]+\.json)</file>")


def check_bundled(locales: dict[str, set[str]]) -> list[str]:
    bundled = set(QRC_LOCALE_RE.findall(QRC.read_text(encoding="utf-8")))
    errs: list[str] = []
    unbundled = sorted(set(locales) - bundled)
    stale = sorted(bundled - set(locales))
    if unbundled:
        errs.append(f"locales not bundled in {QRC.name}: {unbundled}")
    if stale:
        errs.append(f"{QRC.name} bundles locales with no file: {stale}")
    return errs


# Names, the same in every language.
SAME_AS_ENGLISH = {"rss_title", "set_igdb_secret2", "set_nav_vpn", "set_tmdb2"}
FIND_TAB_RE = re.compile(r"(?<![A-Za-z])Find(?![A-Za-z])")


def check_leftovers() -> list[str]:
    en = json.loads((TRANS / "en.json").read_text(encoding="utf-8"))
    errs: list[str] = []
    for p in sorted(TRANS.glob("*.json")):
        if p.name == "en.json":
            continue
        for key, text in json.loads(p.read_text(encoding="utf-8")).items():
            if FIND_TAB_RE.search(text):
                errs.append(f'{p.name}: {key} says "Find"; the tab has a name in this language (nav_find)')
            words = re.findall(r"[A-Za-z]{3,}", re.sub(r"https?\S+|%\w", "", text))
            if text == en.get(key) and len(words) >= 3 and key not in SAME_AS_ENGLISH:
                errs.append(f"{p.name}: {key} is still in English: {text[:60]}")
    return errs


LITERAL_RE = re.compile(r'"((?:[^"\\]|\\.)*)"')
PORTUGUESE_RE = re.compile(r"\b(?:não|você|para|uma|sua|seus|dos|das|só|noturna)\b", re.I)
QML_TEXT_RE = re.compile(r'\b(?:text|title|placeholder)\s*:\s*"([^"<-][^"<]*?[A-Za-z]{3,} [^"<]*[A-Za-z]{3,}[^"<]*)"')
# names, and the line under the picture people share
FIXED_TEXT = {"Hollow Knight", "Made with BATorrent"}
# the notes of versions before 5.0 stay in the language they came out in
FIXED_TEXT_FILES = {"WhatsNewDialog.qml"}


def check_text_in_code() -> list[str]:
    errs: list[str] = []
    for path in sorted(p for ext in ("qml", "cpp", "h") for p in SRC.rglob(f"*.{ext}")):
        lines = path.read_text(encoding="utf-8", errors="replace").splitlines()
        for n, line in enumerate(lines, 1):
            line = re.sub(r"(?<!:)//.*", "", line)
            where = f"{path.relative_to(ROOT).as_posix()}:{n}"
            for text in LITERAL_RE.findall(line):
                # with a \\b it is a pattern for release names, not text
                if " " in text and "\\\\" not in text and PORTUGUESE_RE.search(text):
                    errs.append(f"{where}: Portuguese in the code: {text[:60]}")
            m = QML_TEXT_RE.search(line) if path.suffix == ".qml" else None
            if m and m.group(1) not in FIXED_TEXT and path.name not in FIXED_TEXT_FILES:
                errs.append(f"{where}: text outside translations/: {m.group(1)[:60]}")
    return errs


# What the app shows from C++: a signal, a status, an error kept for the screen.
CPP_SHOWN_RE = re.compile(r"\bemit \w+\(|\b(?:setStatus|failJob|finish|send)\(|\bm_error = ")
# their messages only reach the log
LOG_ONLY_FILES = {"mediafeed.cpp", "blocklistupdater.cpp", "steamartprovider.cpp"}


def check_messages_in_cpp() -> list[str]:
    errs: list[str] = []
    for path in sorted(SRC.rglob("*.cpp")):
        if path.name in LOG_ONLY_FILES:
            continue
        for n, line in enumerate(path.read_text(encoding="utf-8", errors="replace").splitlines(), 1):
            line = re.sub(r"(?<!:)//.*", "", line)
            shown = CPP_SHOWN_RE.search(line)
            # the app has no Qt catalog of its own: tr("...") always gives English
            texts = re.findall(r'(?<![\w:])tr\(\s*"([^"]+)"', line)
            if shown:
                texts += [t for t in LITERAL_RE.findall(line[shown.start():])
                          if re.search(r"[A-Za-z]{2,} [A-Za-z]{2,}", t)]
            if texts:
                errs.append(f"{path.relative_to(ROOT).as_posix()}:{n}: text outside translations/: {texts[0][:60]}")
    return errs


def main() -> int:
    locales, errs = load_locales()
    errs.extend(check_parity(locales))
    errs.extend(check_bundled(locales))
    used = collect_used_keys()
    errs.extend(check_used(locales["en.json"], used))
    errs.extend(check_leftovers())
    errs.extend(check_text_in_code())
    errs.extend(check_messages_in_cpp())

    print(f"i18n: {len(locales)} locales, {len(locales['en.json'])} en keys, "
          f"{len(used)} referenced keys scanned")
    if errs:
        for e in errs:
            print(f"ERROR: {e}", file=sys.stderr)
        return 1
    print("i18n parity + key usage OK")
    return 0


if __name__ == "__main__":
    sys.exit(main())
