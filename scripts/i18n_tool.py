#!/usr/bin/env python3
"""Fordítóbarát eszköz az Éter felületi szövegeihez.

A szövegek az i18n/*.json fájlokban vannak (kulcs: a magyar szöveg, érték: a fordítás). Ez a szkript táblázatba
(CSV) exportálja őket magyar | angol | célnyelv oszlopokkal, hogy kézzel, táblázatkezelővel vagy MI-vel lehessen
fordítani, majd ellenőrzi és visszaolvassa a kitöltött táblázatot.

  export <nyelv> [--missing] [-o fájl.csv]
        A táblázat előállítása. --missing: csak a még le nem fordított sorok.
  import <nyelv> <fájl.csv> [--name "Español"] [--locale es_ES] [--source]
        A kitöltött táblázat ellenőrzése és mentése.
        Alapból a translations/<nyelv>.json fájlba kerül (futásidőben betölti az Éter, nem kell újrafordítani).
        --source: a beépített nyelvek (en, de, nl, pt, fr) forrásába, az i18n/<nyelv>.json-ba ír
        (utána: python3 scripts/gen_i18n.py és újrafordítás).
  check <nyelv | fájl.json>
        Egy fordítófájl ellenőrzése és a lefedettség kiírása.

Ellenőrzések: a %1…%9 helyettesítők, a sortörések (\\n), a &-gyorsbillentyűk és a HTML-címkék egyezzenek a magyar
szöveggel; az érték ne tartalmazzon egyenes idézőjelet (helyette „ ” vagy “ ” kell).
"""
import argparse, csv, io, json, os, re, sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
BUILTIN = ('en', 'de', 'nl', 'pt', 'fr')


def load_json(path):
    with open(path, encoding='utf8') as f:
        return json.load(f)


def source_path(lang):
    return os.path.join(ROOT, 'i18n', lang + '.json')


def external_path(lang):
    return os.path.join(ROOT, 'translations', lang + '.json')


def existing(lang):
    """A nyelv meglévő fordításai (beépített forrás vagy külső fájl), a metaadatokkal együtt."""
    data = {}
    for p in (source_path(lang), external_path(lang)):
        if os.path.exists(p):
            data.update(load_json(p))
    return data


def tokens(s):
    return (sorted(re.findall(r'%\d', s)), s.count('\\n'), sorted(re.findall(r'</?[a-zA-Z][^>]*>', s)))


def problems(hu, tr):
    """A sor hibái (üres lista: rendben). Az elemek (súly, szöveg): 'E' hiba, 'W' figyelmeztetés."""
    out = []
    if '"' in tr.replace('\\"', ''):
        out.append(('E', 'egyenes idézőjel az értékben (használj „ ” vagy “ ” jelet)'))
    a, b = tokens(hu), tokens(tr)
    if a[0] != b[0]:
        out.append(('E', 'a helyettesítők (%1, %2…) nem egyeznek: {} ↔ {}'.format(' '.join(a[0]) or '–', ' '.join(b[0]) or '–')))
    if a[1] != b[1]:
        out.append(('E', 'a sortörések (\\n) száma nem egyezik: {} ↔ {}'.format(a[1], b[1])))
    if a[2] != b[2]:
        out.append(('W', 'a HTML-címkék nem egyeznek'))
    if hu.count('&') != tr.count('&') and re.search(r'&[^\s&]', hu):
        out.append(('W', 'a &-gyorsbillentyűk száma nem egyezik'))
    return out


def clean_cell(v):
    # Táblázatkezelőből jövő valódi sortörés → a forrás szerinti \n.
    return v.replace('\r\n', '\\n').replace('\n', '\\n').replace('\r', '\\n').strip()


def report(en, tr, label):
    errs = warns = 0
    for hu, v in tr.items():
        if hu.startswith('@'):
            continue
        if hu not in en:
            print('  ismeretlen kulcs (kimarad): %s' % hu[:70])
            continue
        if not v:
            continue
        for sev, msg in problems(hu, v):
            print('  %s [%s] %s' % ('HIBA' if sev == 'E' else 'figy.', hu[:60].replace('\n', ' '), msg))
            if sev == 'E':
                errs += 1
            else:
                warns += 1
    done = sum(1 for k in en if tr.get(k))
    print('%s: %d / %d szöveg lefordítva (%d%%), %d hiba, %d figyelmeztetés' % (label, done, len(en), 100 * done // max(1, len(en)), errs, warns))
    return errs


def cmd_export(a):
    en = load_json(source_path('en'))
    have = existing(a.lang)
    rows = [(k, en[k], have.get(k, '') if a.lang != 'en' else en[k]) for k in en]
    if a.missing:
        rows = [r for r in rows if not r[2]]
    out = a.output or 'translations-%s.csv' % a.lang
    with open(out, 'w', encoding='utf-8-sig', newline='') as f:
        w = csv.writer(f)
        w.writerow(['hungarian', 'english', a.lang])
        w.writerows(rows)
    print('%s: %d sor (%s)' % (out, len(rows), 'csak a hiányzók' if a.missing else 'mind'))


def read_table(path):
    with open(path, encoding='utf-8-sig', newline='') as f:
        text = f.read()
    try:
        dialect = csv.Sniffer().sniff(text[:4096], delimiters=',;\t')
    except csv.Error:
        dialect = csv.excel
    rows = list(csv.reader(io.StringIO(text, newline=''), dialect))
    return rows


def cmd_import(a):
    en = load_json(source_path('en'))
    rows = read_table(a.file)
    if rows and rows[0] and rows[0][0].strip().lower() in ('hungarian', 'magyar', 'hu'):
        rows = rows[1:]
    got = {}
    for r in rows:
        if len(r) < 3:
            continue
        key = clean_cell(r[0])
        val = clean_cell(r[-1])
        if key in en and val:
            got[key] = val
    errs = report(en, got, 'beolvasva')
    if errs:
        print('Hibák vannak, nem mentettem. Javítsd a táblázatot, és futtasd újra.')
        return 1
    if a.source:
        if a.lang not in BUILTIN:
            print('--source csak az en, de, nl, pt nyelvhez van.')
            return 1
        path = source_path(a.lang)
        data = load_json(path) if os.path.exists(path) else {}
        data.update(got)
        with open(path, 'w', encoding='utf8') as f:
            json.dump(data, f, ensure_ascii=False, indent=1)
        print('Mentve: %s – futtasd: python3 scripts/gen_i18n.py' % path)
    else:
        path = external_path(a.lang)
        os.makedirs(os.path.dirname(path), exist_ok=True)
        data = load_json(path) if os.path.exists(path) else {}
        if a.name:
            data['@language'] = a.name
        if a.locale:
            data['@locale'] = a.locale
        data.setdefault('@language', a.lang)
        data.update(got)
        meta = {k: v for k, v in data.items() if k.startswith('@')}
        body = {k: v for k, v in data.items() if not k.startswith('@')}
        with open(path, 'w', encoding='utf8') as f:
            json.dump({**meta, **body}, f, ensure_ascii=False, indent=1)
        print('Mentve: %s – az Éter a translations mappából indulásnál betölti.' % path)
    return 0


def cmd_check(a):
    en = load_json(source_path('en'))
    path = a.target if os.path.exists(a.target) else (external_path(a.target) if os.path.exists(external_path(a.target)) else source_path(a.target))
    if not os.path.exists(path):
        print('Nincs ilyen fájl: %s' % a.target)
        return 1
    return 1 if report(en, load_json(path), os.path.relpath(path, ROOT)) else 0


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    sub = ap.add_subparsers(dest='cmd', required=True)
    e = sub.add_parser('export')
    e.add_argument('lang')
    e.add_argument('--missing', action='store_true')
    e.add_argument('-o', '--output')
    i = sub.add_parser('import')
    i.add_argument('lang')
    i.add_argument('file')
    i.add_argument('--name')
    i.add_argument('--locale')
    i.add_argument('--source', action='store_true')
    c = sub.add_parser('check')
    c.add_argument('target')
    a = ap.parse_args()
    if a.cmd == 'export':
        cmd_export(a)
        return 0
    if a.cmd == 'import':
        return cmd_import(a)
    return cmd_check(a)


if __name__ == '__main__':
    sys.exit(main())
