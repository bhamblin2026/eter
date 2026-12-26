"""Inspect a closed, standalone SQLite backup only. Never run on live playout."""
import argparse
from pathlib import Path
import sqlite3
from contextlib import closing

HISTORY = {"playlist_versions_v1", "as_played_context_v1",
           "playout_event_metrics_v1", "playlist_outcomes_v1"}

def classify(db):
    version, = db.execute("PRAGMA user_version").fetchone()
    tables = {r[0] for r in db.execute("SELECT name FROM sqlite_schema WHERE type='table'")}
    def columns(table):
        return {r[1] for r in db.execute("SELECT * FROM pragma_table_info(?)", (table,))}
    if not {"clock_slots", "ad_entries", "playlist_entries"} <= tables:
        return "unknown"
    clock, ads = columns("clock_slots"), columns("ad_entries")
    flags = ["own_only" in clock, "due_at" in ads, "expired" in ads]
    if version == 33 and not any(flags) and HISTORY <= tables:
        return "legacy-wmrn-33"
    if HISTORY & tables and not HISTORY <= tables:
        return "partial-history"
    if version in (33, 42) and all(flags):
        return f"native-markers-{version}"
    return "unknown"

def inspect(path):
    path = Path(path).resolve(strict=True)
    if not path.is_file() or any(Path(str(path)+s).exists() for s in ("-wal", "-shm", "-journal")):
        raise ValueError("Expected a closed standalone backup without SQLite sidecars")
    with closing(sqlite3.connect(path.as_uri()+"?mode=ro&immutable=1", uri=True)) as db:
        db.execute("PRAGMA trusted_schema=OFF")
        db.execute("PRAGMA query_only=ON")
        if db.execute("PRAGMA quick_check").fetchall() != [("ok",)]:
            raise ValueError("SQLite integrity check failed")
        return classify(db)

if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("backup")
    try:
        result = inspect(parser.parse_args().backup)
    except (OSError, ValueError, sqlite3.Error) as exc:
        parser.error(str(exc))
    print(result, "- diagnostic only; no migration or startup approval")
    raise SystemExit(0 if result.startswith("native-markers-") else 1)
