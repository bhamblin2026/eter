CREATE TABLE playlist_versions_v1 (
    id TEXT PRIMARY KEY, playlist_id INTEGER NOT NULL REFERENCES playlists(id) ON DELETE CASCADE,
    parent_id TEXT, created_at INTEGER NOT NULL, source TEXT NOT NULL, description TEXT NOT NULL,
    operator TEXT NOT NULL, pinned INTEGER NOT NULL DEFAULT 0 CHECK(pinned IN (0,1)),
    snapshot BLOB NOT NULL, integrity BLOB NOT NULL
) STRICT;
CREATE INDEX idx_playlist_versions_v1 ON playlist_versions_v1(playlist_id, created_at);
CREATE TABLE as_played_context_v1 (
    log_id INTEGER PRIMARY KEY REFERENCES play_log(id) ON DELETE CASCADE,
    entry_id INTEGER NOT NULL, item_id INTEGER NOT NULL, playlist_id INTEGER NOT NULL,
    civil_date TEXT NOT NULL, civil_hour INTEGER NOT NULL, fixed_offset INTEGER,
    version_id TEXT, recovery_action TEXT
) STRICT;

CREATE TABLE playout_event_metrics_v1 (
    log_id INTEGER PRIMARY KEY REFERENCES play_log(id) ON DELETE CASCADE,
    scheduled_ms INTEGER, schedule_basis TEXT NOT NULL, source TEXT NOT NULL,
    rendered_ms INTEGER, encoder_enabled INTEGER, encoder_connected INTEGER
) STRICT;
CREATE TABLE playlist_outcomes_v1 (
    playlist_id INTEGER NOT NULL, entry_id INTEGER NOT NULL, item_id INTEGER NOT NULL,
    civil_date TEXT NOT NULL, civil_hour INTEGER NOT NULL, fixed_offset INTEGER,
    kind TEXT NOT NULL CHECK(kind IN ('skipped','missed','replaced')),
    title TEXT NOT NULL, observed_at INTEGER NOT NULL, relationship TEXT NOT NULL DEFAULT '',
    PRIMARY KEY(playlist_id,entry_id,kind)
) STRICT;

CREATE INDEX idx_as_played_civil_v1 ON as_played_context_v1(civil_date,civil_hour);
CREATE INDEX idx_playlist_outcomes_civil_v1 ON playlist_outcomes_v1(civil_date,civil_hour);
CREATE INDEX idx_playlist_outcomes_entry_v1 ON playlist_outcomes_v1(entry_id);

