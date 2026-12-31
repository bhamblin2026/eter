-- GENERÁLT FÁJL – ne szerkeszd kézzel. Forrása: schema.sql (scripts/gen_mysql_schema.py).
-- Az Éter „külső szerver” módjának sémája (MariaDB 10.5+ / MySQL 8.0.13+).
CREATE TABLE settings (
    `key` VARCHAR(128) NOT NULL PRIMARY KEY,
    value TEXT NOT NULL
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4 COLLATE=utf8mb4_bin;
CREATE TABLE categories (
    id BIGINT NOT NULL AUTO_INCREMENT PRIMARY KEY,
    kind VARCHAR(32) NOT NULL CHECK (kind IN ('music','jingle','ad','news','voicetrack','playlist','other')),
    name VARCHAR(255) NOT NULL,
    color TEXT,
    parent_id BIGINT,
    parent_key BIGINT GENERATED ALWAYS AS (COALESCE(parent_id, 0)) STORED,
    FOREIGN KEY (parent_id) REFERENCES categories(id) ON DELETE RESTRICT
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4 COLLATE=utf8mb4_bin;
CREATE UNIQUE INDEX ux_categories_name ON categories (kind, parent_key, name);
CREATE INDEX idx_categories_parent ON categories (parent_id);
CREATE TABLE items (
    id BIGINT NOT NULL AUTO_INCREMENT PRIMARY KEY,
    category_id BIGINT NOT NULL,
    title TEXT NOT NULL,
    artist TEXT NOT NULL DEFAULT (''),
    album TEXT NOT NULL DEFAULT (''),
    year BIGINT,
    file_path VARCHAR(700) COLLATE utf8mb4_bin NOT NULL UNIQUE,
    file_size BIGINT,
    file_mtime BIGINT,
    duration_ms BIGINT NOT NULL CHECK (duration_ms >= 0),
    cue_in_ms BIGINT NOT NULL DEFAULT 0,
    intro_ms BIGINT,
    mix_out_ms BIGINT,
    cue_out_ms BIGINT,
    mix_in_ms BIGINT,
    fade_out_ms BIGINT,
    fade_curve VARCHAR(32) CHECK (fade_curve IN ('linear','log','scurve')),
    hook_in_ms BIGINT,
    hook_out_ms BIGINT,
    auto_mix_out_ms BIGINT,
    auto_intro_ms BIGINT,
    auto_intro_conf BIGINT,
    volume_env TEXT NOT NULL DEFAULT (''),
    energy BIGINT NOT NULL DEFAULT 0 CHECK (energy BETWEEN 0 AND 5),
    bpm DOUBLE NOT NULL DEFAULT 0,
    music_key BIGINT NOT NULL DEFAULT 0,
    analysis_ver BIGINT NOT NULL DEFAULT 0,
    vocal BIGINT NOT NULL DEFAULT 0,
    dayparts BIGINT NOT NULL DEFAULT 0,
    gain_db DOUBLE NOT NULL DEFAULT 0,
    enabled BIGINT NOT NULL DEFAULT 1 CHECK (enabled IN (0,1)),
    disabled_reason TEXT,
    disabled_at BIGINT,
    trans TEXT NOT NULL DEFAULT (''),
    genre TEXT NOT NULL DEFAULT (''),
    comment TEXT NOT NULL DEFAULT (''),
    ending BIGINT NOT NULL DEFAULT 0 CHECK (ending BETWEEN 0 AND 2),
    rest_h BIGINT NOT NULL DEFAULT 0,
    modified_at BIGINT,
    valid_from TEXT,
    valid_until TEXT,
    cart_no BIGINT NOT NULL DEFAULT 0,
    version BIGINT NOT NULL DEFAULT 0,
    client TEXT NOT NULL DEFAULT (''),
    talent TEXT NOT NULL DEFAULT (''),
    out_cue TEXT NOT NULL DEFAULT (''),
    coop_name TEXT NOT NULL DEFAULT (''),
    coop_pct BIGINT NOT NULL DEFAULT 0,
    valid_days BIGINT NOT NULL DEFAULT 0,
    lufs DOUBLE,
    peak_db DOUBLE,
    gain_manual BIGINT NOT NULL DEFAULT 0,
    rot_weight BIGINT NOT NULL DEFAULT 1,
    added_at BIGINT NOT NULL DEFAULT (UNIX_TIMESTAMP()),
    last_played_at BIGINT,
    play_count BIGINT NOT NULL DEFAULT 0,
    request_count BIGINT NOT NULL DEFAULT 0,
    FOREIGN KEY (category_id) REFERENCES categories(id) ON DELETE RESTRICT
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4 COLLATE=utf8mb4_bin;
CREATE INDEX idx_items_category ON items (category_id, enabled);
CREATE INDEX idx_items_artist ON items (artist(100));
CREATE INDEX idx_items_title ON items (title(100));
CREATE INDEX idx_items_last_played ON items (last_played_at);
CREATE INDEX idx_items_cart ON items (cart_no, version);
CREATE TABLE waveforms (
    item_id BIGINT NOT NULL PRIMARY KEY,
    samples_per_px BIGINT NOT NULL,
    peaks LONGBLOB NOT NULL,
    FOREIGN KEY (item_id) REFERENCES items(id) ON DELETE CASCADE
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4 COLLATE=utf8mb4_bin;
CREATE TABLE clocks (
    id BIGINT NOT NULL AUTO_INCREMENT PRIMARY KEY,
    name VARCHAR(255) NOT NULL UNIQUE,
    color TEXT
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4 COLLATE=utf8mb4_bin;
CREATE TABLE ad_groups (
    id BIGINT NOT NULL AUTO_INCREMENT PRIMARY KEY,
    name TEXT NOT NULL,
    color TEXT NOT NULL DEFAULT ('#5cb0ff'),
    max_s BIGINT NOT NULL DEFAULT 180,
    max_n BIGINT NOT NULL DEFAULT 6,
    ad_intro_item BIGINT,
    ad_outro_item BIGINT,
    hard BIGINT NOT NULL DEFAULT 0,
    target_s BIGINT NOT NULL DEFAULT 0,
    tol_s BIGINT NOT NULL DEFAULT 5,
    fill BIGINT NOT NULL DEFAULT 0,
    fill_pos BIGINT NOT NULL DEFAULT 0,
    fill_src TEXT NOT NULL DEFAULT (''),
    FOREIGN KEY (ad_intro_item) REFERENCES items(id) ON DELETE SET NULL,
    FOREIGN KEY (ad_outro_item) REFERENCES items(id) ON DELETE SET NULL
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4 COLLATE=utf8mb4_bin;
CREATE TABLE hook_promos (
    item_id BIGINT NOT NULL PRIMARY KEY,
    hook_count BIGINT NOT NULL DEFAULT 3,
    len_s BIGINT NOT NULL DEFAULT 8,
    marked BIGINT NOT NULL DEFAULT 0,
    intro_item BIGINT,
    sfx_item BIGINT,
    outro_item BIGINT,
    sig TEXT NOT NULL DEFAULT (''),
    pick BIGINT NOT NULL DEFAULT 0,
    window_min BIGINT NOT NULL DEFAULT 60,
    skip_n BIGINT NOT NULL DEFAULT 0,
    uniq BIGINT NOT NULL DEFAULT 0,
    picked TEXT NOT NULL DEFAULT (''),
    FOREIGN KEY (item_id) REFERENCES items(id) ON DELETE CASCADE,
    FOREIGN KEY (intro_item) REFERENCES items(id) ON DELETE SET NULL,
    FOREIGN KEY (sfx_item) REFERENCES items(id) ON DELETE SET NULL,
    FOREIGN KEY (outro_item) REFERENCES items(id) ON DELETE SET NULL
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4 COLLATE=utf8mb4_bin;
CREATE TABLE clock_slots (
    id BIGINT NOT NULL AUTO_INCREMENT PRIMARY KEY,
    clock_id BIGINT NOT NULL,
    position BIGINT NOT NULL,
    slot_type VARCHAR(32) NOT NULL CHECK (slot_type IN ('category','item','fill','note','ads')),
    category_id BIGINT,
    item_id BIGINT,
    item_count BIGINT NOT NULL DEFAULT 1 CHECK (item_count >= 1),
    fixed_offset_s BIGINT CHECK (fixed_offset_s BETWEEN 0 AND 3599),
    optional BIGINT NOT NULL DEFAULT 0 CHECK (optional IN (0,1)),
    energy_min BIGINT NOT NULL DEFAULT 0,
    energy_max BIGINT NOT NULL DEFAULT 0,
    up_to_fit BIGINT NOT NULL DEFAULT 0,
    note_text TEXT NOT NULL DEFAULT (''),
    sweeper_category_id BIGINT,
    sweeper_duck_db DOUBLE NOT NULL DEFAULT -6,
    trans TEXT NOT NULL DEFAULT (''),
    backtime BIGINT NOT NULL DEFAULT 0 CHECK (backtime IN (0,1)),
    own_only BIGINT NOT NULL DEFAULT 0 CHECK (own_only IN (0,1)),
    hook_count BIGINT NOT NULL DEFAULT 0,
    hook_len_s BIGINT NOT NULL DEFAULT 8,
    hook_marked BIGINT NOT NULL DEFAULT 0,
    hook_pick BIGINT NOT NULL DEFAULT 0,
    hook_window BIGINT NOT NULL DEFAULT 60,
    hook_skip BIGINT NOT NULL DEFAULT 0,
    hook_uniq BIGINT NOT NULL DEFAULT 0,
    hook_intro_item BIGINT,
    hook_intro_category_id BIGINT,
    hook_sfx_item BIGINT,
    hook_sfx_category_id BIGINT,
    hook_outro_item BIGINT,
    hook_outro_category_id BIGINT,
    ad_group_id BIGINT,
    UNIQUE (clock_id, position),
    CHECK ( (slot_type = 'item' AND item_id IS NOT NULL)
         OR (slot_type IN ('category','fill') AND category_id IS NOT NULL)
         OR slot_type IN ('note','ads') ),
    FOREIGN KEY (clock_id) REFERENCES clocks(id) ON DELETE CASCADE,
    FOREIGN KEY (category_id) REFERENCES categories(id) ON DELETE RESTRICT,
    FOREIGN KEY (item_id) REFERENCES items(id)      ON DELETE CASCADE,
    FOREIGN KEY (sweeper_category_id) REFERENCES categories(id) ON DELETE SET NULL,
    FOREIGN KEY (hook_intro_item) REFERENCES items(id) ON DELETE SET NULL,
    FOREIGN KEY (hook_intro_category_id) REFERENCES categories(id) ON DELETE SET NULL,
    FOREIGN KEY (hook_sfx_item) REFERENCES items(id) ON DELETE SET NULL,
    FOREIGN KEY (hook_sfx_category_id) REFERENCES categories(id) ON DELETE SET NULL,
    FOREIGN KEY (hook_outro_item) REFERENCES items(id) ON DELETE SET NULL,
    FOREIGN KEY (hook_outro_category_id) REFERENCES categories(id) ON DELETE SET NULL,
    FOREIGN KEY (ad_group_id) REFERENCES ad_groups(id) ON DELETE CASCADE
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4 COLLATE=utf8mb4_bin;
CREATE TABLE week_grids (
    id BIGINT NOT NULL AUTO_INCREMENT PRIMARY KEY,
    name TEXT NOT NULL DEFAULT (''),
    position BIGINT NOT NULL DEFAULT 0
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4 COLLATE=utf8mb4_bin;
CREATE TABLE week_grid_periods (
    id BIGINT NOT NULL AUTO_INCREMENT PRIMARY KEY,
    grid_id BIGINT NOT NULL,
    from_date VARCHAR(10) NOT NULL,
    to_date VARCHAR(10) NOT NULL,
    yearly BIGINT NOT NULL DEFAULT 0,
    FOREIGN KEY (grid_id) REFERENCES week_grids(id) ON DELETE CASCADE
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4 COLLATE=utf8mb4_bin;
CREATE TABLE week_grid (
    grid_id BIGINT NOT NULL DEFAULT 1,
    weekday BIGINT NOT NULL CHECK (weekday BETWEEN 0 AND 6),
    hour BIGINT NOT NULL CHECK (hour BETWEEN 0 AND 23),
    clock_id BIGINT NOT NULL,
    PRIMARY KEY (grid_id, weekday, hour),
    FOREIGN KEY (grid_id) REFERENCES week_grids(id) ON DELETE CASCADE,
    FOREIGN KEY (clock_id) REFERENCES clocks(id) ON DELETE RESTRICT
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4 COLLATE=utf8mb4_bin;
CREATE TABLE grid_overrides (
    air_date VARCHAR(10) NOT NULL,
    hour BIGINT NOT NULL CHECK (hour BETWEEN 0 AND 23),
    clock_id BIGINT NOT NULL,
    PRIMARY KEY (air_date, hour),
    FOREIGN KEY (clock_id) REFERENCES clocks(id) ON DELETE RESTRICT
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4 COLLATE=utf8mb4_bin;
CREATE TABLE playlists (
    id BIGINT NOT NULL AUTO_INCREMENT PRIMARY KEY,
    air_date VARCHAR(10) NOT NULL,
    hour BIGINT NOT NULL CHECK (hour BETWEEN 0 AND 24),
    clock_id BIGINT,
    generated_at BIGINT,
    reserved BIGINT NOT NULL DEFAULT 0,
    locked BIGINT NOT NULL DEFAULT 0,
    lock_info TEXT NOT NULL DEFAULT (''),
    UNIQUE (air_date, hour),
    FOREIGN KEY (clock_id) REFERENCES clocks(id) ON DELETE SET NULL
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4 COLLATE=utf8mb4_bin;
CREATE TABLE playlist_entries (
    id BIGINT NOT NULL AUTO_INCREMENT PRIMARY KEY,
    playlist_id BIGINT NOT NULL,
    position BIGINT NOT NULL,
    item_id BIGINT NOT NULL,
    fixed_start_s BIGINT CHECK (fixed_start_s BETWEEN 0 AND 3599),
    source VARCHAR(32) NOT NULL DEFAULT 'manual' CHECK (source IN ('scheduler','manual')),
    status VARCHAR(32) NOT NULL DEFAULT 'pending' CHECK (status IN ('pending','playing','played','skipped')),
    group_id BIGINT,
    group_name TEXT,
    overlay_offset_ms BIGINT,
    overlay_duck_db DOUBLE NOT NULL DEFAULT 0,
    note TEXT NOT NULL DEFAULT (''),
    trans TEXT NOT NULL DEFAULT (''),
    parked BIGINT NOT NULL DEFAULT 0,
    locked BIGINT NOT NULL DEFAULT 0,
    lock_info TEXT NOT NULL DEFAULT (''),
    aside BIGINT NOT NULL DEFAULT 0,
    rot BIGINT NOT NULL DEFAULT 0,
    UNIQUE (playlist_id, position),
    FOREIGN KEY (playlist_id) REFERENCES playlists(id) ON DELETE CASCADE,
    FOREIGN KEY (item_id) REFERENCES items(id) ON DELETE RESTRICT
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4 COLLATE=utf8mb4_bin;
CREATE INDEX idx_entries_item ON playlist_entries (item_id);
CREATE TABLE programs (
    id BIGINT NOT NULL AUTO_INCREMENT PRIMARY KEY,
    group_id BIGINT NOT NULL,
    name TEXT NOT NULL,
    start_at BIGINT NOT NULL,
    end_at BIGINT NOT NULL,
    status VARCHAR(32) NOT NULL DEFAULT 'planned' CHECK (status IN ('planned','running','done','cancelled')),
    settings TEXT NOT NULL DEFAULT (''),
    progress TEXT NOT NULL DEFAULT (''),
    missed TEXT NOT NULL DEFAULT (''),
    moved TEXT NOT NULL DEFAULT ('')
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4 COLLATE=utf8mb4_bin;
CREATE TABLE log_versions (
    id BIGINT NOT NULL AUTO_INCREMENT PRIMARY KEY,
    air_date VARCHAR(10) NOT NULL,
    made_at BIGINT NOT NULL,
    kind TEXT NOT NULL,
    label TEXT NOT NULL DEFAULT (''),
    who TEXT NOT NULL DEFAULT (''),
    data LONGBLOB NOT NULL
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4 COLLATE=utf8mb4_bin;
CREATE TABLE saved_playlists (
    id BIGINT NOT NULL AUTO_INCREMENT PRIMARY KEY,
    category_id BIGINT NOT NULL,
    name VARCHAR(255) NOT NULL,
    created_at BIGINT NOT NULL DEFAULT (UNIX_TIMESTAMP()),
    updated_at BIGINT NOT NULL DEFAULT (UNIX_TIMESTAMP()),
    UNIQUE (category_id, name),
    FOREIGN KEY (category_id) REFERENCES categories(id) ON DELETE RESTRICT
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4 COLLATE=utf8mb4_bin;
CREATE TABLE saved_playlist_items (
    playlist_id BIGINT NOT NULL,
    position BIGINT NOT NULL,
    item_id BIGINT NOT NULL,
    PRIMARY KEY (playlist_id, position),
    FOREIGN KEY (playlist_id) REFERENCES saved_playlists(id) ON DELETE CASCADE,
    FOREIGN KEY (item_id) REFERENCES items(id) ON DELETE CASCADE
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4 COLLATE=utf8mb4_bin;
CREATE TABLE transitions (
    to_entry_id BIGINT NOT NULL PRIMARY KEY,
    from_entry_id BIGINT NOT NULL,
    mix_out_ms BIGINT NOT NULL,
    fade_out_ms BIGINT NOT NULL DEFAULT 0,
    fade_out_curve VARCHAR(32) NOT NULL DEFAULT 'linear' CHECK (fade_out_curve IN ('linear','log','scurve')),
    out_gain_db DOUBLE NOT NULL DEFAULT 0,
    cue_in_ms BIGINT NOT NULL DEFAULT 0,
    fade_in_ms BIGINT NOT NULL DEFAULT 0,
    start_level_db DOUBLE NOT NULL DEFAULT 0,
    in_gain_db DOUBLE NOT NULL DEFAULT 0,
    vt_item_id BIGINT,
    vt_offset_ms BIGINT NOT NULL DEFAULT 0,
    vt_duck_db DOUBLE NOT NULL DEFAULT -9,
    out_end_ms BIGINT,
    updated_at BIGINT NOT NULL DEFAULT (UNIX_TIMESTAMP()),
    FOREIGN KEY (to_entry_id) REFERENCES playlist_entries(id) ON DELETE CASCADE,
    FOREIGN KEY (from_entry_id) REFERENCES playlist_entries(id) ON DELETE CASCADE,
    FOREIGN KEY (vt_item_id) REFERENCES items(id) ON DELETE SET NULL
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4 COLLATE=utf8mb4_bin;
CREATE TABLE cartwalls (
    id BIGINT NOT NULL AUTO_INCREMENT PRIMARY KEY,
    name TEXT NOT NULL,
    color TEXT,
    position BIGINT NOT NULL DEFAULT 0,
    cols BIGINT NOT NULL DEFAULT 4,
    `rows` BIGINT NOT NULL DEFAULT 4,
    owner VARCHAR(64) NOT NULL DEFAULT ''
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4 COLLATE=utf8mb4_bin;
CREATE TABLE carts (
    wall_id BIGINT NOT NULL,
    slot BIGINT NOT NULL,
    item_id BIGINT,
    file_path TEXT,
    label TEXT NOT NULL DEFAULT (''),
    duration_ms BIGINT NOT NULL DEFAULT 0,
    color TEXT NOT NULL DEFAULT (''),
    span_w BIGINT NOT NULL DEFAULT 1,
    span_h BIGINT NOT NULL DEFAULT 1,
    loop_play BIGINT NOT NULL DEFAULT 0,
    PRIMARY KEY (wall_id, slot),
    FOREIGN KEY (wall_id) REFERENCES cartwalls(id) ON DELETE CASCADE,
    FOREIGN KEY (item_id) REFERENCES items(id) ON DELETE CASCADE
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4 COLLATE=utf8mb4_bin;
CREATE TABLE timed_events (
    id BIGINT NOT NULL AUTO_INCREMENT PRIMARY KEY,
    enabled BIGINT NOT NULL DEFAULT 1 CHECK (enabled IN (0,1)),
    item_id BIGINT,
    saved_playlist_id BIGINT,
    action VARCHAR(32) NOT NULL DEFAULT 'next' CHECK (action IN ('next','end','start')),
    time_s BIGINT NOT NULL CHECK (time_s BETWEEN 0 AND 86399),
    on_date VARCHAR(10),
    weekdays BIGINT NOT NULL DEFAULT 0,
    last_fired_at BIGINT,
    program TEXT NOT NULL DEFAULT (''),
    category_id BIGINT,
    CHECK ((item_id IS NOT NULL) + (saved_playlist_id IS NOT NULL) + (category_id IS NOT NULL) = 1),
    FOREIGN KEY (item_id) REFERENCES items(id) ON DELETE CASCADE,
    FOREIGN KEY (saved_playlist_id) REFERENCES saved_playlists(id) ON DELETE CASCADE,
    FOREIGN KEY (category_id) REFERENCES categories(id) ON DELETE CASCADE
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4 COLLATE=utf8mb4_bin;
CREATE TABLE play_log (
    id BIGINT NOT NULL AUTO_INCREMENT PRIMARY KEY,
    started_at BIGINT NOT NULL,
    ended_at BIGINT,
    item_id BIGINT,
    entry_id BIGINT,
    kind TEXT NOT NULL,
    title TEXT NOT NULL,
    artist TEXT NOT NULL DEFAULT (''),
    player BIGINT NOT NULL CHECK (player IN (1,2,3)),
    mode VARCHAR(32) NOT NULL CHECK (mode IN ('auto','assist','manual')),
    end_reason VARCHAR(32) CHECK (end_reason IN ('finished','mixed','faded','stopped','error')),
    FOREIGN KEY (item_id) REFERENCES items(id) ON DELETE SET NULL,
    FOREIGN KEY (entry_id) REFERENCES playlist_entries(id) ON DELETE SET NULL
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4 COLLATE=utf8mb4_bin;
CREATE INDEX idx_log_started ON play_log (started_at);
CREATE INDEX idx_log_item ON play_log (item_id, started_at);
CREATE TABLE web_requests (
    id BIGINT NOT NULL AUTO_INCREMENT PRIMARY KEY,
    remote_id BIGINT NOT NULL UNIQUE,
    item_id BIGINT NOT NULL,
    title TEXT NOT NULL DEFAULT (''),
    artist TEXT NOT NULL DEFAULT (''),
    requested_at BIGINT NOT NULL,
    status TEXT NOT NULL,
    entry_id BIGINT NOT NULL DEFAULT 0,
    updated_at BIGINT NOT NULL
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4 COLLATE=utf8mb4_bin;
CREATE TABLE online_meta (
    `key` VARCHAR(255) NOT NULL PRIMARY KEY,
    found BIGINT NOT NULL DEFAULT 0,
    data TEXT NOT NULL DEFAULT (''),
    fetched_at BIGINT NOT NULL
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4 COLLATE=utf8mb4_bin;
INSERT INTO settings (`key`, value) VALUES
    ('artist_separation_min', '90'),
    ('title_separation_min',  '240'),
    ('generate_ahead_hours',  '24'),
    ('fixed_time_policy',     'fade'),       
    ('default_fade_out_ms',   '2500'),
    ('default_fade_curve',    'linear'),
    ('fix_auto_follow',       '1'),          
    ('auto_mix_threshold_db', '-24');
INSERT INTO week_grids (id, name, position) VALUES (1, '', 1);
CREATE TABLE item_categories (
    id BIGINT NOT NULL AUTO_INCREMENT PRIMARY KEY,
    item_id BIGINT NOT NULL,
    category_id BIGINT NOT NULL,
    UNIQUE (item_id, category_id),
    FOREIGN KEY (item_id) REFERENCES items(id) ON DELETE CASCADE,
    FOREIGN KEY (category_id) REFERENCES categories(id) ON DELETE CASCADE
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4 COLLATE=utf8mb4_bin;
CREATE INDEX idx_item_categories_cat ON item_categories (category_id);
CREATE TABLE clock_slot_weights (
    slot_id BIGINT NOT NULL,
    category_id BIGINT NOT NULL,
    percent BIGINT NOT NULL CHECK (percent BETWEEN 1 AND 100),
    position BIGINT NOT NULL DEFAULT 0,
    PRIMARY KEY (slot_id, category_id),
    FOREIGN KEY (slot_id) REFERENCES clock_slots(id) ON DELETE CASCADE,
    FOREIGN KEY (category_id) REFERENCES categories(id)  ON DELETE CASCADE
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4 COLLATE=utf8mb4_bin;
CREATE TABLE clock_injects (
    id BIGINT NOT NULL AUTO_INCREMENT PRIMARY KEY,
    clock_id BIGINT NOT NULL,
    category_id BIGINT NOT NULL,
    percent BIGINT NOT NULL CHECK (percent BETWEEN 1 AND 100),
    from_md VARCHAR(5) NOT NULL DEFAULT '',
    to_md VARCHAR(5) NOT NULL DEFAULT '',
    position BIGINT NOT NULL DEFAULT 0,
    FOREIGN KEY (clock_id) REFERENCES clocks(id)     ON DELETE CASCADE,
    FOREIGN KEY (category_id) REFERENCES categories(id) ON DELETE CASCADE
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4 COLLATE=utf8mb4_bin;
CREATE TABLE ad_campaigns (
    id BIGINT NOT NULL AUTO_INCREMENT PRIMARY KEY,
    name TEXT NOT NULL,
    client TEXT NOT NULL DEFAULT (''),
    color TEXT NOT NULL DEFAULT ('#f5a524'),
    start_date VARCHAR(10) NOT NULL,
    end_date VARCHAR(10) NOT NULL,
    min_gap_min BIGINT NOT NULL DEFAULT 20,
    position BIGINT NOT NULL DEFAULT 0 CHECK (position IN (0,1,2)),
    enabled BIGINT NOT NULL DEFAULT 1 CHECK (enabled IN (0,1)),
    grid TEXT NOT NULL DEFAULT (''),
    rot BIGINT NOT NULL DEFAULT 0,
    sector TEXT NOT NULL DEFAULT (''),
    category_id BIGINT,
    ad_group_id BIGINT,
    FOREIGN KEY (category_id) REFERENCES categories(id) ON DELETE SET NULL,
    FOREIGN KEY (ad_group_id) REFERENCES ad_groups(id) ON DELETE RESTRICT
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4 COLLATE=utf8mb4_bin;
CREATE TABLE ad_campaign_spots (
    campaign_id BIGINT NOT NULL,
    item_id BIGINT NOT NULL,
    position BIGINT NOT NULL DEFAULT 0,
    PRIMARY KEY (campaign_id, item_id),
    FOREIGN KEY (campaign_id) REFERENCES ad_campaigns(id) ON DELETE CASCADE,
    FOREIGN KEY (item_id) REFERENCES items(id) ON DELETE CASCADE
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4 COLLATE=utf8mb4_bin;
CREATE TABLE ad_places (
    weekday BIGINT NOT NULL CHECK (weekday BETWEEN 0 AND 7),
    hour BIGINT NOT NULL CHECK (hour BETWEEN 0 AND 23),
    minute BIGINT NOT NULL CHECK (minute BETWEEN 0 AND 59),
    ad_group_id BIGINT,
    PRIMARY KEY (weekday, hour, minute),
    FOREIGN KEY (ad_group_id) REFERENCES ad_groups(id) ON DELETE CASCADE
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4 COLLATE=utf8mb4_bin;
CREATE TABLE ad_entries (
    entry_id BIGINT NOT NULL PRIMARY KEY,
    campaign_id BIGINT NOT NULL,
    due_at BIGINT,
    expired BIGINT NOT NULL DEFAULT 0 CHECK (expired IN (0,1)),
    FOREIGN KEY (entry_id) REFERENCES playlist_entries(id) ON DELETE CASCADE,
    FOREIGN KEY (campaign_id) REFERENCES ad_campaigns(id) ON DELETE CASCADE
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4 COLLATE=utf8mb4_bin;
CREATE TABLE ad_plays (
    id BIGINT NOT NULL AUTO_INCREMENT PRIMARY KEY,
    campaign_id BIGINT NOT NULL,
    item_id BIGINT,
    aired_at BIGINT NOT NULL,
    FOREIGN KEY (campaign_id) REFERENCES ad_campaigns(id) ON DELETE CASCADE
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4 COLLATE=utf8mb4_bin;
CREATE INDEX idx_ad_plays ON ad_plays (campaign_id, aired_at);
CREATE TABLE ad_schedule_hist (
    id BIGINT NOT NULL AUTO_INCREMENT PRIMARY KEY,
    campaign_id BIGINT NOT NULL,
    item_id BIGINT,
    air_date VARCHAR(10) NOT NULL,
    hour BIGINT NOT NULL,
    block TEXT NOT NULL DEFAULT (''),
    status TEXT NOT NULL,
    FOREIGN KEY (campaign_id) REFERENCES ad_campaigns(id) ON DELETE CASCADE
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4 COLLATE=utf8mb4_bin;
CREATE INDEX idx_ad_schedule_hist ON ad_schedule_hist (air_date, campaign_id);
CREATE TABLE cart_numbers (
    cart_no BIGINT NOT NULL,
    version BIGINT NOT NULL DEFAULT 0,
    item_id BIGINT,
    title TEXT NOT NULL DEFAULT (''),
    note TEXT NOT NULL DEFAULT (''),
    who TEXT NOT NULL DEFAULT (''),
    released_at BIGINT NOT NULL DEFAULT 0,
    PRIMARY KEY (cart_no, version),
    FOREIGN KEY (item_id) REFERENCES items(id) ON DELETE SET NULL
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4 COLLATE=utf8mb4_bin;
CREATE INDEX idx_cart_numbers_item ON cart_numbers (item_id);
CREATE TABLE cart_history (
    id BIGINT NOT NULL AUTO_INCREMENT PRIMARY KEY,
    made_at BIGINT NOT NULL,
    who TEXT NOT NULL DEFAULT (''),
    label TEXT NOT NULL DEFAULT (''),
    data LONGBLOB NOT NULL,
    undone BIGINT NOT NULL DEFAULT 0
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4 COLLATE=utf8mb4_bin;
CREATE TABLE cart_rotation (
    cart_no BIGINT NOT NULL PRIMARY KEY,
    mode TEXT NOT NULL DEFAULT ('off'),
    no_repeat BIGINT NOT NULL DEFAULT 0,
    fallback TEXT NOT NULL DEFAULT ('skip'),
    other_no BIGINT NOT NULL DEFAULT 0,
    state TEXT NOT NULL DEFAULT ('')
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4 COLLATE=utf8mb4_bin;
CREATE TABLE schema_info (`k` VARCHAR(32) NOT NULL PRIMARY KEY, `v` VARCHAR(64) NOT NULL) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4 COLLATE=utf8mb4_bin;
INSERT INTO schema_info (`k`, `v`) VALUES ('version', '46');
