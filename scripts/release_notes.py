#!/usr/bin/env python3
"""A GitHub-kiadás leírása a CHANGELOG.md-ből: az előző kiadás (git címke) óta készült összes szakasz pontjai egy listában,
a legújabbal kezdve, az új verzió címsora alatt. A build munkafolyamat hívja, így a kiadás oldalát nem kell kézzel szerkeszteni.
    python3 scripts/release_notes.py v0.57.0 [--prev v0.55.0] [--out release-notes.md]
Előző kiadás: a --prev, különben a legnagyobb, a mostaninál kisebb verziójú „v…” címke (git tag).
Gyors javító kiadásnál az előző kiadás jegyzete is benne maradhat: ha a verzió szakaszában ott a
<!-- release-notes-since: 0.115.0 --> sor, akkor az ennél újabb szakaszok mind bekerülnek."""
import pathlib
import re
import subprocess
import sys


def key(v):
    return tuple(int(x) for x in v.lstrip("v").split("."))


def main():
    args = sys.argv[1:]
    if not args:
        sys.exit(__doc__)
    tag = args[0]
    prev = args[args.index("--prev") + 1] if "--prev" in args else None
    out = args[args.index("--out") + 1] if "--out" in args else None
    if prev is None:
        try:
            tags = subprocess.run(["git", "tag", "--list", "v[0-9]*"], capture_output=True, text=True, check=True).stdout.split()
        except Exception:
            tags = []
        older = [t for t in tags if re.fullmatch(r"v\d+\.\d+\.\d+", t) and key(t) < key(tag)]
        prev = max(older, key=key) if older else None
    text = (pathlib.Path(__file__).resolve().parent.parent / "CHANGELOG.md").read_text(encoding="utf-8")
    sections = re.findall(r"^## (\d+\.\d+\.\d+)[^\n]*\n(.*?)(?=^## |\Z)", text, re.S | re.M)
    since = re.compile(r"^<!-- release-notes-since: (\d+\.\d+\.\d+) -->\n*", re.M)
    if "--prev" not in args:
        own = next((c for v, c in sections if key(v) == key(tag)), "")
        if m := since.search(own):
            prev = m.group(1)
    body = []
    for ver, content in sections:                       # a CHANGELOG-ban a legújabb van elöl
        if key(ver) > key(tag):
            continue
        if prev and key(ver) <= key(prev):
            continue
        content = since.sub("", content).strip()
        if content:
            body.append(content)
    ver = tag.lstrip("v")
    notes = f"## {ver}\n\n" + ("\n\n".join(body) if body else "See CHANGELOG.md for the changes.") + "\n"
    if out:
        pathlib.Path(out).write_text(notes, encoding="utf-8")
    else:
        sys.stdout.write(notes)


main()
