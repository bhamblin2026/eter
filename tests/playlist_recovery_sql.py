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


revision_query, _ = prepared(RECOVERY_CODE, "Database::playlistRevision")
reopen_entry, close_log = prepared(RECOVERY_CODE, "Database::reopenInterruptedEntry")
park_entry, identity, delete_record, save_record = prepared(RECOVERY_CODE, "Database::applyParkingRepair")
purge_history, missed_insert, purge_entries = prepared(DB_CODE, "Database::purgeSchedulerEntriesBefore")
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
assert len(original[0]) == 43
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
    db.execute(missed_insert, (2026110102, ",3,4,", ",,"))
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

# Version 32 migration, durable as-played linkage, version writes and transactional restore.
import hashlib
import json

VERSION_CODE = (ROOT / "src/db/PlaylistVersions.cpp").read_text(encoding="utf-8")
SCHEMA = (ROOT / "schema.sql").read_text(encoding="utf-8")
legacy_sql = SCHEMA.split("CREATE TABLE playlist_versions_v1", 1)[0] + "PRAGMA user_version=31; COMMIT;"
versioned = sqlite3.connect(":memory:")
versioned.executescript(legacy_sql)
versioned.execute("PRAGMA foreign_keys=ON")
migration = VERSION_CODE.split("bool Database::initPlaylistHistory", 1)[1].split("\n}\n", 1)[0]
migration_statements = [
    "".join(re.findall(r'"([^"]*)"', statement))
    for statement in re.findall(r'q\.exec\(((?:"[^"]*"\s*)+)\)', migration)
]
assert len(migration_statements) == 13, migration_statements
for _ in range(2):
    with versioned:
        for statement in migration_statements:
            versioned.execute(statement)
assert versioned.execute("PRAGMA user_version").fetchone() == (33,)

with versioned:
    versioned.execute("INSERT INTO categories(id,kind,name) VALUES(1,'music','Fixture')")
    versioned.executemany("INSERT INTO items(id,category_id,title,file_path,duration_ms) VALUES(?,1,'Test',?,60000)",
                          [(1, "one.wav"), (2, "two.wav")])
    versioned.execute("INSERT INTO playlists(id,air_date,hour) VALUES(1,'2026-11-01',1)")
    versioned.executemany(
        "INSERT INTO playlist_entries(id,playlist_id,item_id,position,status,fixed_start_s) VALUES (?,1,?,?,?,?)",
        [(20, 1, 1, "playing", None), (21, 2, 2, "played", 3300), (22, 2, 3, "pending", 3400), (23, 1, 4, "pending", None)],
    )
    versioned.executemany(
        "INSERT INTO play_log(started_at,ended_at,entry_id,item_id,kind,title,player,mode,end_reason) "
        "VALUES (100,?,?,?,'music','Test',1,'auto',?)",
        [(None, 20, 1, None), (160, 21, 2, "finished"), (160, 22, 2, "finished")],
    )
assert versioned.execute("SELECT entry_id,fixed_offset FROM as_played_context_v1 ORDER BY log_id").fetchall() == [
    (20, None), (21, 3300), (22, 3400)
]

# Execute startup cleanup statements against the real open/completed fixture.
housekeeping = DB_CODE.split("void Database::housekeeping()", 1)[1].split("\n}\n", 1)[0]
interrupted_query = re.search(r'interrupted = QStringLiteral\((.*?)\);', housekeeping, re.S)[1]
condition = "".join(re.findall(r'"([^"]*)"', interrupted_query))
hours = re.search(r'interruptedHours = QStringLiteral\("([^"]+)"\)', housekeeping)[1].replace("%1", condition)
delete_stmt = re.search(r'QStringLiteral\("(DELETE FROM playlist_entries [^"]+)"\)', housekeeping)[1].replace("%1", hours)
close_stmt = re.search(r'q\.exec\(("UPDATE play_log .*?)\);', housekeeping, re.S)[1]
close_stmt = "".join(re.findall(r'"([^"]*)"', close_stmt))
with versioned:
    versioned.execute(delete_stmt)
    versioned.execute(close_stmt)
assert versioned.execute("SELECT id,status FROM playlist_entries ORDER BY id").fetchall() == [
    (20, "playing"), (21, "played"), (22, "pending"), (23, "pending")
]
assert versioned.execute("SELECT ended_at FROM play_log WHERE entry_id=20").fetchone() == (None,)
with versioned:
    versioned.execute("DELETE FROM playlist_entries WHERE id=21")
evidence_sql, = prepared(VERSION_CODE, "Database::reconciliationEvidence")
evidence = dict((r[0], r) for r in versioned.execute(evidence_sql, (1, 1)))
assert evidence[20][6] == 1 and evidence[21][4] == 1 and evidence[21][3] == 3300 and evidence[22][12] == 1
complete_row, link_repair = prepared(VERSION_CODE, "Database::reconcileCompletedEntries")
with versioned:
    assert versioned.execute(complete_row, (1, 22, 2, 3400)).rowcount == 1
    assert versioned.execute(link_repair, ("reconcile:fixture", 1, 22, 2, 3400)).rowcount == 1
    assert versioned.execute(complete_row, (1, 22, 2, 3400)).rowcount == 0
    assert versioned.execute(complete_row, (1, 20, 1, -1)).rowcount == 0
assert versioned.execute("SELECT recovery_action FROM as_played_context_v1 WHERE entry_id=22").fetchone() == ("reconcile:fixture",)

latest_version, insert_version, prune_versions = prepared(VERSION_CODE, "Database::recordPlaylistChange")
pin_version, = prepared(VERSION_CODE, "Database::pinPlaylistVersion")
def seal(revision, parent, data):
    meta = json.dumps([1, revision, parent or "", 123, "fixture", "Approved", ""], separators=(",", ":")).encode()
    return hashlib.sha256(meta + data).digest()

with versioned:
    for i in range(7):
        revision, parent = f"rev-{i}", f"rev-{i-1}" if i else None
        data = f"[[{i}]]".encode()
        versioned.execute(insert_version, (revision, 1, parent, 123, "fixture", "Approved", "", data, seal(revision, parent, data)))
    assert versioned.execute(pin_version, (1, 1, "rev-0", 1, 1)).rowcount == 1
    versioned.execute(prune_versions, (1, 2))
assert versioned.execute("SELECT id FROM playlist_versions_v1 ORDER BY rowid").fetchall() == [("rev-0",), ("rev-5",), ("rev-6",)]
r = versioned.execute("SELECT id,parent_id,snapshot,integrity FROM playlist_versions_v1 WHERE id='rev-6'").fetchone()
assert seal(r[0], r[1], r[2]) == r[3] and seal(r[0], r[1], r[2] + b"x") != r[3]
assert versioned.execute(latest_version, (1,)).fetchone()[0] == "rev-6"

_, prior_log, remove, stage, move, insert = prepared(VERSION_CODE, "Database::restorePlaylistVersion")
assert versioned.execute(prior_log, (1, 21, 2, 21, 2)).fetchone() == (1,)
with versioned:
    versioned.execute("INSERT INTO playlists(id,air_date,hour) VALUES(2,'2027-11-01',1)")
    versioned.execute("INSERT INTO playlist_entries(id,playlist_id,item_id,position) VALUES(30,2,1,1),(31,2,2,2)")
original_version = versioned.execute(revision_query, (2,)).fetchall()
try:
    with versioned:
        assert versioned.execute(remove, (2, 30)).rowcount == 1
        assert versioned.execute(stage, (2,)).rowcount == 1
        assert versioned.execute(move, (1, 0, "", "", "manual", 2, 31)).rowcount == 1
        versioned.execute(insert, (2, 2, 1, "manual", 0, "", ""))
        versioned.execute(insert_version, ("interrupted-restore", 2, None, 123, "fixture", "Restore", "",
                                          b"[]", hashlib.sha256(b"[]").digest()))
        raise ValueError("interrupted restoration")
except ValueError:
    pass
assert versioned.execute(revision_query, (2,)).fetchall() == original_version
assert not versioned.execute("SELECT 1 FROM playlist_versions_v1 WHERE id='interrupted-restore'").fetchone()
with versioned:
    versioned.execute("UPDATE playlist_entries SET note='concurrent edit' WHERE id=31")
assert versioned.execute(revision_query, (2,)).fetchall() != original_version
with versioned:
    versioned.execute("INSERT INTO playlist_entries(id,playlist_id,item_id,position) VALUES(99,2,2,3)")
    versioned.execute("INSERT INTO play_log(started_at,ended_at,entry_id,item_id,kind,title,player,mode,end_reason) "
                      "VALUES(200,230,99,2,'music','Test',1,'auto','finished')")
    versioned.execute("DELETE FROM playlist_entries WHERE id=99")
    added_id = versioned.execute(add_entry, (2, 2, 2, "manual", None, None, None)).lastrowid
    assert added_id > 99
assert versioned.execute("PRAGMA integrity_check").fetchone() == ("ok",)
print("SQLite version 31→33 migration, startup preservation, immutable as-played evidence, retention and restoration checks passed")

# Broadcast reports use scheduled civil identity even after queue and playlist cleanup.
REPORT_CODE = (ROOT / "src/db/BroadcastReport.cpp").read_text(encoding="utf-8")
metrics, = prepared(REPORT_CODE, "Database::setLocalPlayMetrics")
end_play, render_time = prepared(REPORT_CODE, "Database::finishLocalPlay")
local_events, outcome_events = prepared(REPORT_CODE, "Database::broadcastReport")
version_rows, = prepared(VERSION_CODE, "Database::playlistVersionRows")
with versioned:
    versioned.execute("INSERT INTO playlists(id,air_date,hour) VALUES(3,'2027-11-01',2)")
    versioned.execute(
        "INSERT INTO playlist_entries(id,playlist_id,item_id,position,source,fixed_start_s) "
        "VALUES(110,3,1,1,'scheduler',120),(200,3,2,2,'scheduler',240)"
    )
    versioned.execute("INSERT INTO transitions(to_entry_id,from_entry_id,mix_out_ms) VALUES(200,110,1000)")
    before_segue = versioned.execute(version_rows, (3,)).fetchall()
    versioned.execute("UPDATE transitions SET mix_out_ms=2000 WHERE to_entry_id=200")
    assert versioned.execute(version_rows, (3,)).fetchall() != before_segue
    for started, duration in [(1230, 3150), (1250, 0), (1255, 4100)]:
        log = versioned.execute(
            "INSERT INTO play_log(started_at,item_id,entry_id,kind,title,mode,player) "
            "VALUES(?,1,110,'music','Test','auto',1)", (started,)
        ).lastrowid
        versioned.execute(metrics, (log, 1220000, "fixed", "scheduler", 2, 1))
        assert versioned.execute(end_play, ("finished", log)).rowcount == 1
        versioned.execute(render_time, (duration, log))
        assert versioned.execute(end_play, ("error", log)).rowcount == 0
    versioned.execute("UPDATE playlist_entries SET status='skipped' WHERE id=200")
    versioned.execute("DELETE FROM playlists WHERE id=3")

observed = versioned.execute(local_events, ("2027-11-01", 2)).fetchall()
assert len(observed) == 3 and len({event[0] for event in observed}) == 3
assert [event[14:18] for event in observed] == [(3150, 2, 1, 2), (0, 2, 1, 2), (4100, 2, 1, 2)]
assert all(event[11:14] == (1220000, "fixed", "scheduler") for event in observed)
assert versioned.execute(outcome_events, ("2027-11-01", 2)).fetchone()[:5] == (200, 2, "Test", 240, "skipped")
assert versioned.execute(add_entry, (2, 2, 1, "manual", None, None, None)).lastrowid > 200

# Use two connections to model a remote editor arriving while a scheduler transaction holds the write lock.
import tempfile
with tempfile.TemporaryDirectory() as directory:
    path = Path(directory) / "version-edits.sqlite"
    writer = sqlite3.connect(path, timeout=0)
    competing = sqlite3.connect(path, timeout=0)
    try:
        writer.executescript(SCHEMA)
        for statement in migration_statements:
            writer.execute(statement)
        with writer:
            writer.execute("INSERT INTO categories(id,kind,name) VALUES(1,'music','Fixture')")
            writer.execute("INSERT INTO items(id,category_id,title,file_path,duration_ms) VALUES(1,1,'Test','fixture.wav',1000)")
            writer.execute("INSERT INTO playlists(id,air_date,hour) VALUES(1,'2027-11-01',1)")
        payload = b"[]"
        arguments = ("rev-fixture", 1, None, 123, "fixture", "Approved", "", payload, seal("rev-fixture", None, payload))
        try:
            with writer:
                writer.execute(add_entry, (1, 1, 1, "scheduler", None, None, None))
                try:
                    competing.execute(add_entry, (1, 1, 1, "manual", None, None, None))
                except sqlite3.OperationalError as error:
                    assert "locked" in str(error)
                    competing.rollback()
                else:
                    raise AssertionError("Concurrent edit unexpectedly bypassed SQLite's write lock")
                writer.execute(insert_version, arguments)
                writer.execute(insert_version, arguments)  # Simulate version write failure after the queue edit.
        except sqlite3.IntegrityError:
            pass
        else:
            raise AssertionError("Injected revision failure was not raised")
        assert competing.execute(version_rows, (1,)).fetchall() == []
        assert competing.execute(latest_version, (1,)).fetchone() is None
        with competing:
            competing.execute(add_entry, (1, 1, 1, "manual", None, None, None))
            competing.execute(insert_version, arguments)
        assert writer.execute(version_rows, (1,)).fetchone()[6] == "manual"
        assert writer.execute(latest_version, (1,)).fetchone()[0] == "rev-fixture"
    finally:
        competing.close()
        writer.close()
print("SQLite report evidence, duplicate completion, durable outcomes, concurrent writes and interrupted revision rollback checks passed")

# The bounded preflight journal uses the same atomic settings write as native acknowledgement.
import json
from tempfile import TemporaryDirectory

(preflight_write,) = prepared(DB_CODE, "bool Database::setSetting(")
with TemporaryDirectory() as folder:
    db_path = Path(folder) / "preflight.sqlite"
    fixture = sqlite3.connect(db_path)
    fixture.executescript((ROOT / "schema.sql").read_text(encoding="utf8"))
    key = "preflight_journal_v1"
    issue = {"id": "2026122019:41:23:0", "first": 100, "last": 120, "occurrences": 1,
             "resolved": 0, "acknowledged": 125, "visible": True}
    with fixture:
        fixture.execute(preflight_write, (key, json.dumps({"scan": 120, "records": {issue["id"]: issue}})))
    fixture.close()
    fixture = sqlite3.connect(db_path)
    saved = json.loads(fixture.execute("SELECT value FROM settings WHERE key=?", (key,)).fetchone()[0])
    assert saved["records"][issue["id"]]["acknowledged"] == 125
    fixture.execute(preflight_write, (key, "{}"))
    fixture.rollback()
    assert json.loads(fixture.execute("SELECT value FROM settings WHERE key=?", (key,)).fetchone()[0]) == saved
    fixture.close()
print("Preflight acknowledgement persists across reopen and survives a rolled-back write.")
