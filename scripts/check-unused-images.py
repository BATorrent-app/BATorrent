#!/usr/bin/env python3
"""Every picture embedded in the app is named by the code that shows it.

What src/resources.qrc lists goes inside the program, used or not: a 2.3 MB
cover from an old mockup was in every download for months.
"""
import re
import sys
from pathlib import Path

SRC = Path(__file__).resolve().parent.parent / "src"

# Folders whose file names are put together in QML.
BUILT_NAMES = {"images/theme-shots/": '"qrc:/images/theme-shots/" + '}

code = "".join(f.read_text(encoding="utf-8") for f in sorted(SRC.rglob("*"))
               if f.suffix in {".qml", ".js", ".cpp", ".h", ".mm"})
pictures = [f for f in re.findall(r"<file[^>]*>([^<]+)</file>", (SRC / "resources.qrc").read_text(encoding="utf-8"))
            if f.startswith("images/")]


def used(picture):
    for folder, expression in BUILT_NAMES.items():
        if picture.startswith(folder):
            return expression in code
    return picture.rsplit("/", 1)[1] in code


unused = [p for p in pictures if not used(p)]
for p in unused:
    print(f"unused-images: src/{p} ({(SRC / p).stat().st_size // 1024} KB) is embedded and nothing shows it")
if unused:
    sys.exit(1)
print(f"unused-images: {len(pictures)} embedded pictures, all in use")
