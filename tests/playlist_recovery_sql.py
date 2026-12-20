"""Exercise the production recovery statements with the real schema on disposable SQLite."""
import re
import sqlite3
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
DB_CODE = (ROOT / "src/db/Database.cpp").read_text(encoding="utf-8")
RECOVERY_CODE = (ROOT / "src/db/PlaylistRecovery.cpp").read_text(encoding="utf-8")


def prepared(source, function):
    body = source.split(function, 1)[1].split("\n}\n", 1)[0]
    return [
        "".join(re.findall(r'"([^"]*)"', statement))
        for statement in re.findall(r'\b\w+\.prepare\((.*?)\);', body, re.S)
    ]


revision_query, = prepared(RECOVERY_CODE, "Database::playlistRevision")
reopen_entry, close_log = prepared(RECOVERY_CODE, "Database::reopenInterruptedEntry")
park_entry, identity, delete_record, save_record = prepared(RECOVERY_CODE, "Database::applyParkingRepair")
purge_history, purge_entries = prepared(DB_CODE, "Database::purgeSchedulerEntriesBefore")
purge_entries = purge_entries.replace("%1", re.search(r'kKeyExpr = "([^"]+)"', DB_CODE)[1])

db = sqlite3.connect(":memory:")
db.executescript((ROOT / "schema.sql").read_text(encoding="utf-8"))
db.execute("PRAGMA foreign_keys = ON")
db.execute("INSERT INTO categories(id, kind, name) VALUES (1,'music','Fixture')")
db.execute("INSERT INTO items(id,category_id,title,file_path,duration_ms) VALUES (1,1,'Test','synthetic.wav',120000)")
db.execute("INSERT INTO playlists(id,air_date,hour) VALUES (1,'2026-11-01',1), (2,'2026-11-01',2)")
db.executemany(
    "INSERT INTO playlist_entries(id,playlist_id,item_id,position,source,status,fixed_start_s) VALUES (?,?,1,?,'scheduler',?,?)",
    [(1, 1, 1, "pending", None), (2, 1, 2, "pending", None), (3, 1, 3, "pending", 3590),
     (4, 1, 4, "playing", None), (5, 2, 1, "pending", None)],
)
db.execute("INSERT INTO play_log(started_at,item_id,entry_id,kind,title,player,mode) VALUES(100,1,4,'music','Test',1,'auto')")
db.commit()

def snapshot(playlist):
    return db.execute(revision_query, (playlist,)).fetchall()

def apply(revision, entries):
    try:
        with db:
            if snapshot(1) != revision:
                raise ValueError("stale")
            for entry in entries:
                if db.execute(park_entry, (1, entry, 1, 0, ",,")).rowcount != 1:
                    raise ValueError("parking not eligible")
            assert db.execute(save_record, ("parking", "fixture")).rowcount == 1
    except ValueError:
        return False
    return True

original = snapshot(1)
assert len(original[0]) == 36
assert not apply(original, [1, 3])  # A fixed marker rejects the full transaction.
assert snapshot(1) == original
assert not apply(original, [1, 4])  # An active row rejects the full transaction.
assert snapshot(1) == original
with db:
    db.execute("UPDATE playlist_entries SET note = 'operator edit' WHERE id = 2")
assert not apply(original, [1])                 # Stale preview after an operator change.
assert apply(snapshot(1), [1, 2])
assert db.execute(identity, (1, 1)).fetchone() == (1, 1)
assert db.execute("SELECT parked FROM playlist_entries WHERE id = 1").fetchone() == (1,)
with db:
    assert db.execute(park_entry, (0, 1, 1, 1, ",,")).rowcount == 1
    assert db.execute(park_entry, (0, 2, 1, 1, ",,")).rowcount == 1
    assert db.execute(delete_record, ("parking",)).rowcount == 1
assert db.execute("SELECT SUM(parked) FROM playlist_entries").fetchone() == (0,)

with db:
    assert db.execute(reopen_entry, (4, 1, 1)).rowcount == 1
    db.execute(close_log, (115, 4))
    assert db.execute(reopen_entry, (4, 1, 1)).rowcount == 0  # An already claimed start cannot be reopened twice.
assert db.execute("SELECT ended_at,end_reason FROM play_log").fetchone() == (115, "error")

with db:
    db.execute(park_entry, (1, 2, 1, 0, ",,"))
    db.execute(purge_history, (2026110102, ",3,4,", ",,"))
    db.execute(purge_entries, (2026110102, ",3,4,", ",,"))
assert db.execute("SELECT id FROM playlist_entries ORDER BY id").fetchall() == [(2,), (3,), (4,), (5,)]
claim, _ = prepared(DB_CODE, "Database::queueFixedEvent")
with db:
    db.execute("INSERT INTO timed_events(id,enabled,item_id,time_s,action) VALUES(1,1,1,3590,'start')")
    assert db.execute(claim, (200, 1, 1, 200)).rowcount == 1
    assert db.execute(claim, (200, 1, 1, 200)).rowcount == 0
    db.execute("UPDATE playlist_entries SET status='played' WHERE id=3")
    assert db.execute(reopen_entry, (3, 1, 1)).rowcount == 0
assert db.execute("PRAGMA integrity_check").fetchone() == ("ok",)
# The combined transaction inserts before fixed anchors and preserves the displaced entries.
add_entry = prepared(DB_CODE, "Entry Database::addEntry")[0]
park_combined, = prepared(RECOVERY_CODE, "bool parkRepairEntry")
shift_out, shift_back = prepared(RECOVERY_CODE, "bool shiftRepairPositions")
anchor, _, _, committed, slot, place = prepared(RECOVERY_CODE, "Database::applyPlaylistRepair")
delete_added, _ = prepared(RECOVERY_CODE, "Database::restorePlaylistRepair")
save_history, = prepared(RECOVERY_CODE, "bool writeRepairRecord")
with db:
    db.execute("INSERT INTO playlists(id,air_date,hour) VALUES(3,'2026-11-01',3)")
    db.executemany("INSERT INTO items(id,category_id,title,file_path,duration_ms) VALUES(?,1,'Filler',?,20000)",
                   [(6, "filler-6.wav"), (7, "filler-7.wav")])
    db.executemany(
        "INSERT INTO playlist_entries(id,playlist_id,item_id,position,source,status,fixed_start_s) VALUES (?,3,1,?,'scheduler',?,?)",
        [(20, 1, "playing", None), (21, 2, "pending", None), (22, 3, "pending", 1200),
         (23, 4, "pending", None), (24, 5, "pending", 2400), (25, 6, "pending", None)],
    )
combined_before = snapshot(3)

def shift(playlist, start, delta, exclude=0):
    db.execute(shift_out, (playlist, start, exclude))
    db.execute(shift_back, (delta, playlist, -start, exclude))

def combined(expected, proposal, windows, inject=False):
    with db:
        if db.execute("SELECT 1 FROM settings WHERE key=?", (proposal,)).fetchone():
            return "duplicate", []
        if snapshot(3) != expected:
            return "stale", []
        inserted = []
        for boundary, park, fill in windows:
            if db.execute(park_combined, (1, park, 3, 0, ",,")).rowcount != 1:
                raise ValueError("protected or committed")
            target, = db.execute(anchor, (boundary, 3)).fetchone()
            assert not db.execute(committed, (3, target)).fetchone()
            for filler in fill:
                row = db.execute(add_entry, (3, 3, filler, "scheduler", None, None, None)).lastrowid
                db.execute(slot, (row,))
                shift(3, target, 1, row)
                assert db.execute(place, (target, row)).rowcount == 1
                inserted.append(row)
                target += 1
        db.execute(save_history, (proposal, "fixture journal"))
        if inject:
            raise ValueError("simulated interruption before commit")
    return "applied", inserted

edits = [(22, 21, [6]), (24, 23, [7])]
try:
    combined(combined_before, "repair-injected", edits, inject=True)
except ValueError:
    pass
else:
    raise AssertionError("expected injected failure")
assert snapshot(3) == combined_before
assert not db.execute("SELECT 1 FROM settings WHERE key='repair-injected'").fetchone()
assert combined(original, "repair-good", edits)[0] == "stale"
assert db.execute(park_combined, (1, 20, 3, 0, ",,")).rowcount == 0
assert db.execute(park_combined, (1, 21, 3, 0, ",1,")).rowcount == 0
db.commit()
status, created = combined(combined_before, "repair-good", edits)
assert status == "applied" and len(created) == 2
assert combined(combined_before, "repair-good", edits)[0] == "duplicate"
assert db.execute("SELECT id,parked FROM playlist_entries WHERE playlist_id=3 ORDER BY position").fetchall() == [
    (20, 0), (21, 1), (created[0], 0), (22, 0), (23, 1), (created[1], 0), (24, 0), (25, 0)
]
with db:
    for row in reversed(created):
        _, position = db.execute(identity, (row, 3)).fetchone()
        assert db.execute(delete_added, (row, 3)).rowcount == 1
        shift(3, position + 1, -1)
    for row in [21, 23]:
        assert db.execute(park_combined, (0, row, 3, 1, ",,")).rowcount == 1
assert snapshot(3) == combined_before
assert combined(combined_before, "repair-good", edits)[0] == "duplicate"
assert db.execute("PRAGMA integrity_check").fetchone() == ("ok",)
print("SQLite stale checks, idempotency, combined insert/parking, rollback, restoration and interruption checks passed")
