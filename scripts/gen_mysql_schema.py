#!/usr/bin/env python3
"""A schema.sql (SQLite) átírása MariaDB/MySQL nyelvjárásra: schema_mysql.sql.
Az Éter „külső szerver” módja ezt a sémát hozza létre az üres szerveren. A schema.sql a legújabb séma; ha az változik
(új séma-verzió), ezt a szkriptet újra kell futtatni, és a migrációt (Database.cpp, a szerver-ági) is meg kell írni.

  python3 scripts/gen_mysql_schema.py
"""
import os, re, sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
src = open(os.path.join(ROOT, 'schema.sql'), encoding='utf8').read()

# (tábla, oszlop) -> típus; ami kulcsban (PRIMARY/UNIQUE/INDEX) szerepel, nem lehet korlátlan TEXT
OVERRIDE = {
    ('settings', 'key'): 'VARCHAR(128)',
    ('online_meta', 'key'): 'VARCHAR(255)',
    ('categories', 'name'): 'VARCHAR(255)',
    ('clocks', 'name'): 'VARCHAR(255)',
    ('items', 'file_path'): 'VARCHAR(700) COLLATE utf8mb4_bin',
    ('saved_playlists', 'name'): 'VARCHAR(255)',
}
RESERVED = {'key', 'rows'}


def split_top(s, sep=','):
    out, depth, cur, q = [], 0, '', None
    for ch in s:
        if q:
            cur += ch
            if ch == q:
                q = None
            continue
        if ch in "'\"":
            q = ch
            cur += ch
        elif ch == '(':
            depth += 1
            cur += ch
        elif ch == ')':
            depth -= 1
            cur += ch
        elif ch == sep and depth == 0:
            out.append(cur)
            cur = ''
        else:
            cur += ch
    if cur.strip():
        out.append(cur)
    return out


def q(name):
    return '`%s`' % name if name in RESERVED else name


def strip_comments(text):
    out = []
    for line in text.split('\n'):
        i = line.find('--')
        # „--” sztringen belül nem fordul elő ebben a sémában
        out.append(line[:i] if i >= 0 else line)
    return '\n'.join(out)


def convert_table(name, body):
    items = [x.strip() for x in split_top(body)]
    cols, cons, fks, extra_cols = [], [], [], []
    for it in items:
        if re.match(r'(PRIMARY KEY|UNIQUE|CHECK|FOREIGN KEY)\b', it, re.I):
            cons.append(re.sub(r'\bkey\b(?<!PRIMARY KEY)', lambda m: m.group(0), it))
            continue
        m = re.match(r'(\w+)\s+(INTEGER|TEXT|REAL|BLOB)\b(.*)$', it, re.S | re.I)
        if not m:
            raise SystemExit('nem értem: %s: %s' % (name, it))
        col, typ, rest = m.group(1), m.group(2).upper(), m.group(3)
        ref = re.search(r'\bREFERENCES\s+(\w+)\s*\((\w+)\)(\s+ON DELETE (?:CASCADE|SET NULL|RESTRICT))?', rest, re.I)
        if ref:
            action = ref.group(3) or ''
            if name == 'categories' and col == 'parent_id':
                # a generált parent_key oszlop miatt nem lehet SET NULL; az Éter törlés előtt úgyis az alkategóriákat áthelyezi
                action = ' ON DELETE RESTRICT'
            fks.append('FOREIGN KEY (%s) REFERENCES %s(%s)%s' % (q(col), ref.group(1), ref.group(2), action))
            rest = rest.replace(ref.group(0), '')
        pk = re.search(r'\bPRIMARY KEY\b', rest, re.I) is not None
        if (name, col) in OVERRIDE:
            sqltype = OVERRIDE[(name, col)]
        elif typ == 'INTEGER':
            sqltype = 'BIGINT'
        elif typ == 'REAL':
            sqltype = 'DOUBLE'
        elif typ == 'BLOB':
            sqltype = 'LONGBLOB'
        else:
            if re.search(r'\bCHECK\s*\(\s*%s\s+IN\b' % col, rest, re.I):
                sqltype = 'VARCHAR(32)'
            elif col.endswith('_date') or col == 'air_date':
                sqltype = 'VARCHAR(10)'
            elif col in ('from_md', 'to_md'):
                sqltype = 'VARCHAR(5)'
            else:
                sqltype = 'TEXT'
        if col == 'id' and pk and typ == 'INTEGER':
            rest = re.sub(r'\bPRIMARY KEY\b', 'NOT NULL AUTO_INCREMENT PRIMARY KEY', rest, flags=re.I)
        elif pk:
            rest = re.sub(r'\bPRIMARY KEY\b', 'NOT NULL PRIMARY KEY', rest, flags=re.I)
        # TEXT-oszlop alapértéke: kifejezés-alak (MySQL 8.0.13+, MariaDB 10.2.1+)
        if sqltype == 'TEXT' or sqltype.startswith('TEXT'):
            rest = re.sub(r"\bDEFAULT\s+('(?:[^']|'')*')", r'DEFAULT (\1)', rest)
        rest = rest.replace('unixepoch()', 'UNIX_TIMESTAMP()')
        rest = re.sub(r'\s+', ' ', rest).strip()
        cols.append('    %s %s%s' % (q(col), sqltype, (' ' + rest) if rest else ''))
    # a COALESCE-os egyedi index (ux_categories_name) helyett generált oszlop
    if name == 'categories':
        cols.append('    parent_key BIGINT GENERATED ALWAYS AS (COALESCE(parent_id, 0)) STORED')
    parts = cols + ['    ' + c for c in cons] + ['    ' + f for f in fks]
    return 'CREATE TABLE %s (\n%s\n) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4 COLLATE=utf8mb4_bin;' % (name, ',\n'.join(parts))


def convert_index(stmt, text_cols):
    m = re.match(r'CREATE (UNIQUE )?INDEX (\w+)\s+ON\s+(\w+)\s*\((.*)\)$', stmt.strip(), re.S | re.I)
    uniq, idx, table, cols = m.group(1) or '', m.group(2), m.group(3), m.group(4)
    if idx == 'ux_categories_name':
        return 'CREATE UNIQUE INDEX ux_categories_name ON categories (kind, parent_key, name);'
    out = []
    for c in [x.strip() for x in cols.split(',')]:
        c = re.sub(r'\s+COLLATE\s+NOCASE', '', c, flags=re.I)
        col = c.split()[0]
        if (table, col) in text_cols:
            c = '%s(100)' % c
        out.append(c)
    return 'CREATE %sINDEX %s ON %s (%s);' % (uniq, idx, table, ', '.join(out))


def main():
    text = strip_comments(src)
    stmts = [s.strip() for s in text.split(';') if s.strip()]
    out = ['-- GENERÁLT FÁJL – ne szerkeszd kézzel. Forrása: schema.sql (scripts/gen_mysql_schema.py).',
           '-- Az Éter „külső szerver” módjának sémája (MariaDB 10.5+ / MySQL 8.0.13+).']
    text_cols = set()
    tables = []
    for s in stmts:
        m = re.match(r'CREATE TABLE (\w+)\s*\((.*)\)\s*STRICT(?:,\s*WITHOUT ROWID)?$', s, re.S | re.I)
        if m:
            conv = convert_table(m.group(1), m.group(2))
            tables.append(conv)
            for cm in re.finditer(r'^\s{4}(\w+|`\w+`) TEXT\b', conv, re.M):
                text_cols.add((m.group(1), cm.group(1).strip('`')))
    # a táblák sorrendje: a hivatkozott táblák előbb (a séma már ilyen)
    body = []
    for s in stmts:
        if re.match(r'(PRAGMA|BEGIN|COMMIT)', s, re.I):
            continue
        m = re.match(r'CREATE TABLE (\w+)', s, re.I)
        if m:
            body.append(next(t for t in tables if t.startswith('CREATE TABLE %s (' % m.group(1))))
        elif re.match(r'CREATE (UNIQUE )?INDEX', s, re.I):
            body.append(convert_index(s, text_cols))
        elif re.match(r'INSERT INTO', s, re.I):
            body.append(re.sub(r'\(key,', '(`key`,', s) + ';')
        else:
            raise SystemExit('ismeretlen utasítás: ' + s[:60])
    ver = None
    for s_ in stmts:
        m_ = re.match(r'PRAGMA user_version\s*=\s*(\d+)', s_, re.I)
        if m_:
            ver = int(m_.group(1))
    if ver is None:
        raise SystemExit('nincs PRAGMA user_version a schema.sql-ben')
    body.append('CREATE TABLE schema_info (`k` VARCHAR(32) NOT NULL PRIMARY KEY, `v` VARCHAR(64) NOT NULL) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4 COLLATE=utf8mb4_bin;')
    body.append("INSERT INTO schema_info (`k`, `v`) VALUES ('version', '%d');" % ver)
    out += body
    path = os.path.join(ROOT, 'schema_mysql.sql')
    with open(path, 'w', encoding='utf8') as f:
        f.write('\n'.join(out) + '\n')
    print('schema_mysql.sql: %d utasítás' % len(body))


main()
