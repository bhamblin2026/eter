#!/usr/bin/env python3
"""A fordítótáblák előállítása: i18n/en.json, de.json, nl.json, pt.json, fr.json -> src/i18n_<nyelv>.cpp.
A kulcsok és az értékek C-forráskód szerinti alakban vannak (\\n, \\" stb.), pontosan úgy,
ahogy a forrásban a TR("...") belsejében állnak. A német és a holland táblában csak a lefordított
szövegek kellenek; ami hiányzik, az angolul jelenik meg."""
import json, os
root = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
langs = [('en', 'kEnglish'), ('de', 'kGerman'), ('nl', 'kDutch'), ('pt', 'kPortuguese'), ('fr', 'kFrench')]
english = json.load(open(os.path.join(root, 'i18n', 'en.json'), encoding='utf8'))
for code, name in langs:
    path = os.path.join(root, 'i18n', code + '.json')
    table = json.load(open(path, encoding='utf8')) if os.path.exists(path) else {}
    # Csak az ismert (az angol táblában is szereplő) kulcsok; az elavultak kimaradnak.
    table = {k: v for k, v in table.items() if k in english and v}
    with open(os.path.join(root, 'src', 'i18n_%s.cpp' % code), 'w', encoding='utf8') as out:
        out.write('// GENERÁLT FÁJL – ne szerkeszd kézzel. Forrása: i18n/%s.json (scripts/gen_i18n.py).\n' % code)
        out.write('struct I18nPair { const char *hu; const char *en; };\n')
        out.write('extern const I18nPair %s[];\nextern const int %sCount;\n' % (name, name))
        out.write('const I18nPair %s[] = {\n' % name)
        for hu, tr in table.items():
            out.write('    {"%s",\n     "%s"},\n' % (hu, tr))
        if not table:
            out.write('    {"", ""},\n')
        out.write('};\nconst int %sCount = %d;\n' % (name, len(table)))
    print(code, len(table), '/', len(english), 'szöveg')
