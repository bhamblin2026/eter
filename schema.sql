-- Éter – rádiós adáslebonyolító · SQLite séma, 7. verzió
--
-- Egyezmények:
--   * időtartam és pozíció: egész ezredmásodperc (_ms)
--   * időbélyeg: Unix idő másodpercben, UTC (_at)
--   * naptári nap: 'ÉÉÉÉ-HH-NN' szöveg, helyi idő szerint
--   * a hangkártya-beállítások NEM itt vannak, hanem a gép saját
--     konfigurációs fájljában (~/.config/eter/), hogy az adatbázis
--     másik gépre is átvihető legyen
--
-- Megnyitáskor minden kapcsolaton:
--   PRAGMA foreign_keys = ON;
--   PRAGMA journal_mode = WAL;

PRAGMA foreign_keys = ON;
PRAGMA journal_mode = WAL;

BEGIN;

-- ---------------------------------------------------------------------
-- Általános beállítások (ütemező szabályai, alapértelmezett mix stb.)
-- ---------------------------------------------------------------------
CREATE TABLE settings (
    key   TEXT PRIMARY KEY,
    value TEXT NOT NULL
) STRICT, WITHOUT ROWID;

-- ---------------------------------------------------------------------
-- Hangtár
-- ---------------------------------------------------------------------
CREATE TABLE categories (
    id    INTEGER PRIMARY KEY,
    kind  TEXT NOT NULL CHECK (kind IN ('music','jingle','ad','news','voicetrack','playlist','other')),
    name  TEXT NOT NULL,
    color TEXT,                              -- '#rrggbb', a listák címkéihez
    parent_id INTEGER REFERENCES categories(id) ON DELETE SET NULL   -- alkategória szülője; NULL = gyökér (a típus alatt)
) STRICT;
CREATE UNIQUE INDEX ux_categories_name ON categories (kind, COALESCE(parent_id, 0), name);
CREATE INDEX idx_categories_parent ON categories (parent_id);

CREATE TABLE items (
    id            INTEGER PRIMARY KEY,
    category_id   INTEGER NOT NULL REFERENCES categories(id) ON DELETE RESTRICT,
    title         TEXT NOT NULL,
    artist        TEXT NOT NULL DEFAULT '',
    album         TEXT NOT NULL DEFAULT '',
    year          INTEGER,

    -- fájl
    file_path     TEXT NOT NULL UNIQUE,
    file_size     INTEGER,
    file_mtime    INTEGER,                   -- változásfigyeléshez
    duration_ms   INTEGER NOT NULL CHECK (duration_ms >= 0),

    -- jelölőpontok: a szám saját alapértelmezései
    -- (Mix editor: „Alapértelmezés a számokhoz")
    cue_in_ms     INTEGER NOT NULL DEFAULT 0,   -- innen indul a lejátszás
    intro_ms      INTEGER,                      -- intro vége (ének kezdete)
    mix_out_ms    INTEGER,                      -- itt indul a következő elem; NULL = automatikus
    cue_out_ms    INTEGER,                      -- itt áll meg; NULL = fájl vége
    mix_in_ms     INTEGER,                      -- a következő elem ide illeszkedik az előző outro kezdetéhez; NULL = a kezdőpont
    fade_out_ms   INTEGER,                      -- NULL = globális alapérték
    fade_curve    TEXT CHECK (fade_curve IN ('linear','log','scurve')),
    hook_in_ms    INTEGER,                      -- hook: a hook-ajánlóba kerülő részlet eleje és vége; NULL = nincs megjelölve
    hook_out_ms   INTEGER,
    auto_mix_out_ms INTEGER,                    -- a program által megtalált mix pont (a hullámformából)
    auto_intro_ms INTEGER,                      -- a háttérelemzés intró-javaslata; NULL = nem nézte, 0 = nem talált
    auto_intro_conf INTEGER,                    -- az intró-javaslat bizonyossága 0..100; NULL = régi módszer vagy nem nézte, -1 = újraszámolásra vár
    volume_env    TEXT NOT NULL DEFAULT '',     -- hangerőgörbe: "ms:dB;ms:dB" (üres = változatlan)

    -- az ütemező szabályaihoz
    energy        INTEGER NOT NULL DEFAULT 0 CHECK (energy BETWEEN 0 AND 5),   -- 1 nyugodt … 5 pörgős; 0 = nincs megadva
    bpm           REAL NOT NULL DEFAULT 0,                                    -- tempó; 0 = nem ismert
    music_key     INTEGER NOT NULL DEFAULT 0,                                 -- hangnem 1..24 (core/MusicKey.h); 0 = nem ismert
    analysis_ver  INTEGER NOT NULL DEFAULT 0,
    vocal         INTEGER NOT NULL DEFAULT 0,                                 -- ének: 0 nem ismert, 1 férfi, 2 női, 3 együttes, 4 vegyes, 5 instrumentális (core/Vocal.h)                                 -- a háttérelemzés ezzel a verzióval nézte meg
    dayparts      INTEGER NOT NULL DEFAULT 0,                                 -- napszakok bitmaszkja; 0 = bármikor
    gain_db       REAL NOT NULL DEFAULT 0,

    -- érvényesség (főleg reklámhoz)
    enabled       INTEGER NOT NULL DEFAULT 1 CHECK (enabled IN (0,1)),   -- 0: kikapcsolva (az ütemező nem választja)
    disabled_reason TEXT,                                                -- miért kapcsolták ki (kézzel / sérült fájl …)
    disabled_at   INTEGER,                                               -- mikor (unix mp)
    trans         TEXT NOT NULL DEFAULT '',                              -- kilépés a következő elemre (ClockTrans; üres: a kategória szerint)
    genre         TEXT NOT NULL DEFAULT '',                              -- műfaj (szabad szöveg, a fájl címkéjéből vagy kézzel); üres = nincs megadva
    comment       TEXT NOT NULL DEFAULT '',                              -- megjegyzés (szabad szöveg)
    ending        INTEGER NOT NULL DEFAULT 0 CHECK (ending BETWEEN 0 AND 2),   -- befejezés: 0 automatikus, 1 kiúszó, 2 hirtelen
    rest_h        INTEGER NOT NULL DEFAULT 0,                            -- rotáció: legalább ennyi óra két lejátszás között; 0 = a szabály szerint
    modified_at   INTEGER,                                               -- az adatainak utolsó kézi módosítása (unix mp)
    valid_from    TEXT,                                                  -- „ÉÉÉÉ-HH-NN” vagy „ÉÉÉÉ-HH-NN ÓÓ:PP”; NULL = nincs korlát
    valid_until   TEXT,
    cart_no       INTEGER NOT NULL DEFAULT 0,                            -- a szám (reklám, promó …); 0 = nincs
    version       INTEGER NOT NULL DEFAULT 0,                            -- a szám változata (1, 2 …); 0 = nincs
    client        TEXT NOT NULL DEFAULT '',                              -- ügyfél
    talent        TEXT NOT NULL DEFAULT '',                              -- bemondó
    out_cue       TEXT NOT NULL DEFAULT '',                              -- kimenő szöveg (az utolsó szavak)
    coop_name     TEXT NOT NULL DEFAULT '',                              -- közös reklám: a partner; üres = nem közös
    coop_pct      INTEGER NOT NULL DEFAULT 0,                            -- a partner része (%)
    valid_days    INTEGER NOT NULL DEFAULT 0,                            -- a hét napjai bitmaszkként (1 = hétfő … 64 = vasárnap); 0 = minden nap
    lufs          REAL,                                                  -- mért integrált hangosság (LUFS); NULL = nincs megmérve, -99 = végig csend
    peak_db       REAL,                                                  -- mért true peak (dBTP)
    gain_manual   INTEGER NOT NULL DEFAULT 0,                            -- 1: a gain_db kézi beállítás, a mérés nem írja át
    rot_weight    INTEGER NOT NULL DEFAULT 1,                            -- a változat súlya a szám rotációjában

    -- statisztika, az ismétlési szabályokhoz
    added_at       INTEGER NOT NULL DEFAULT (unixepoch()),
    last_played_at INTEGER,
    play_count     INTEGER NOT NULL DEFAULT 0,
    request_count  INTEGER NOT NULL DEFAULT 0    -- ennyiszer kérték (a web_requests lezárt sorai egy hét után törlődnek)
) STRICT;

CREATE INDEX idx_items_category    ON items(category_id, enabled);
CREATE INDEX idx_items_artist      ON items(artist COLLATE NOCASE);
CREATE INDEX idx_items_title       ON items(title  COLLATE NOCASE);
CREATE INDEX idx_items_last_played ON items(last_played_at);
CREATE INDEX idx_items_cart        ON items(cart_no, version);

-- Előre kiszámolt hullámforma, külön táblában, hogy az items könnyű maradjon
CREATE TABLE waveforms (
    item_id        INTEGER PRIMARY KEY REFERENCES items(id) ON DELETE CASCADE,
    samples_per_px INTEGER NOT NULL,         -- felbontás
    peaks          BLOB NOT NULL             -- min/max párok, int8
) STRICT;

-- ---------------------------------------------------------------------
-- Ütemező: órasémák és heti rács
-- ---------------------------------------------------------------------
CREATE TABLE clocks (
    id    INTEGER PRIMARY KEY,
    name  TEXT NOT NULL UNIQUE,
    color TEXT
) STRICT;

-- Blokkcsoportok: a kampány csak a saját csoportja blokkhelyeire kerülhet; ad_group_id NULL = az alapcsoport (beállításai: settings, ad_block_…)
CREATE TABLE ad_groups (
    id            INTEGER PRIMARY KEY,
    name          TEXT NOT NULL,
    color         TEXT NOT NULL DEFAULT '#5cb0ff',
    max_s         INTEGER NOT NULL DEFAULT 180,
    max_n         INTEGER NOT NULL DEFAULT 6,
    ad_intro_item INTEGER REFERENCES items(id) ON DELETE SET NULL,
    ad_outro_item INTEGER REFERENCES items(id) ON DELETE SET NULL,
    hard          INTEGER NOT NULL DEFAULT 0,
    target_s      INTEGER NOT NULL DEFAULT 0,          -- célhossz (mp); 0 = nincs
    tol_s         INTEGER NOT NULL DEFAULT 5,
    fill          INTEGER NOT NULL DEFAULT 0,          -- automatikus feltöltés a célhosszig
    fill_pos      INTEGER NOT NULL DEFAULT 0,          -- 0 reklámok után, 1 előttük, 2 közöttük
    fill_src      TEXT NOT NULL DEFAULT ''             -- kategória:blokkonként_legfeljebb,…
) STRICT;

-- Hook-ajánlók a playlistben: miből készül a hangjuk (a számok a soruk után következők)
CREATE TABLE hook_promos (
    item_id    INTEGER PRIMARY KEY REFERENCES items(id) ON DELETE CASCADE,
    hook_count INTEGER NOT NULL DEFAULT 3,
    len_s      INTEGER NOT NULL DEFAULT 8,
    marked     INTEGER NOT NULL DEFAULT 0,
    intro_item INTEGER REFERENCES items(id) ON DELETE SET NULL,
    sfx_item   INTEGER REFERENCES items(id) ON DELETE SET NULL,
    outro_item INTEGER REFERENCES items(id) ON DELETE SET NULL,
    sig        TEXT NOT NULL DEFAULT '',
    pick       INTEGER NOT NULL DEFAULT 0,
    window_min INTEGER NOT NULL DEFAULT 60,
    skip_n     INTEGER NOT NULL DEFAULT 0,
    uniq       INTEGER NOT NULL DEFAULT 0,
    picked     TEXT NOT NULL DEFAULT ''          -- a legutóbb kiválasztott számok
) STRICT;

CREATE TABLE clock_slots (
    id             INTEGER PRIMARY KEY,
    clock_id       INTEGER NOT NULL REFERENCES clocks(id) ON DELETE CASCADE,
    position       INTEGER NOT NULL,         -- sorrend a sémán belül
    slot_type      TEXT NOT NULL CHECK (slot_type IN ('category','item','fill','note','ads')),
    category_id    INTEGER REFERENCES categories(id) ON DELETE RESTRICT,
    item_id        INTEGER REFERENCES items(id)      ON DELETE CASCADE,
    item_count     INTEGER NOT NULL DEFAULT 1 CHECK (item_count >= 1),  -- pl. reklámblokk: 3 szpot
    fixed_offset_s INTEGER CHECK (fixed_offset_s BETWEEN 0 AND 3599),   -- fix idő az órán belül; NULL = folytatólagos
    optional       INTEGER NOT NULL DEFAULT 0 CHECK (optional IN (0,1)), -- pl. „voice track, ha van"
    energy_min     INTEGER NOT NULL DEFAULT 0,  -- a választható elemek energiája (0 = nincs korlát)
    energy_max     INTEGER NOT NULL DEFAULT 0,
    up_to_fit      INTEGER NOT NULL DEFAULT 0,  -- legfeljebb item_count darab, de csak amennyi a következő fix pontig elfér
    note_text      TEXT NOT NULL DEFAULT '',    -- 'note': a playlistben megjelenő felirat
    sweeper_category_id INTEGER REFERENCES categories(id) ON DELETE SET NULL,  -- sweeper az ide vezető átmenetre
    sweeper_duck_db REAL NOT NULL DEFAULT -6,   -- ennyivel halkul alatta a zene
    trans          TEXT NOT NULL DEFAULT '',    -- az elem átmenete: „be:ki:igazítás:halkítás” (üres = automatikus)
    backtime       INTEGER NOT NULL DEFAULT 0 CHECK (backtime IN (0,1)),  -- 'ads': a blokk a következő fix pontnál ér véget
    own_only       INTEGER NOT NULL DEFAULT 0 CHECK (own_only IN (0,1)),  -- 'category'/'fill': csak a saját elemei (az alkategóriák nélkül)
    hook_count     INTEGER NOT NULL DEFAULT 0,  -- > 0: hook-ajánló ennyi számmal (a slot_type ilyenkor 'note')
    hook_len_s     INTEGER NOT NULL DEFAULT 8,  -- a részlet hossza, ha a számnak nincs megjelölt hookja
    hook_marked    INTEGER NOT NULL DEFAULT 0,  -- 1: csak a megjelölt hookú számok
    hook_pick      INTEGER NOT NULL DEFAULT 0,  -- 0: a következő számok, 1: véletlenszerűen az órából, 2: időablakból
    hook_window    INTEGER NOT NULL DEFAULT 60, -- időablak percben
    hook_skip      INTEGER NOT NULL DEFAULT 0,  -- az ajánló utáni ennyi számot nem ajánlja
    hook_uniq      INTEGER NOT NULL DEFAULT 0,  -- 1: egy szám ne legyen az óra két ajánlójában
    hook_intro_item INTEGER REFERENCES items(id) ON DELETE SET NULL,          -- nyitó jingle: elem vagy kategória
    hook_intro_category_id INTEGER REFERENCES categories(id) ON DELETE SET NULL,
    hook_sfx_item  INTEGER REFERENCES items(id) ON DELETE SET NULL,           -- effekt a hookok között
    hook_sfx_category_id INTEGER REFERENCES categories(id) ON DELETE SET NULL,
    hook_outro_item INTEGER REFERENCES items(id) ON DELETE SET NULL,          -- záró jingle
    hook_outro_category_id INTEGER REFERENCES categories(id) ON DELETE SET NULL,
    ad_group_id    INTEGER REFERENCES ad_groups(id) ON DELETE CASCADE,        -- ads: ennek a blokkcsoportnak az item_count-odik helye
    UNIQUE (clock_id, position),
    CHECK ( (slot_type = 'item' AND item_id IS NOT NULL)
         OR (slot_type IN ('category','fill') AND category_id IS NOT NULL)
         OR slot_type IN ('note','ads') )
) STRICT;

-- Heti rácsok (előbeállítások): egy az aktív, a többire időszakok szerint vált a program
CREATE TABLE week_grids (
    id       INTEGER PRIMARY KEY,
    name     TEXT NOT NULL DEFAULT '',
    position INTEGER NOT NULL DEFAULT 0
) STRICT;

-- Időszakok: ezalatt a megadott rács érvényes (yearly = 1: minden évben, csak a hónap-nap számít)
CREATE TABLE week_grid_periods (
    id        INTEGER PRIMARY KEY,
    grid_id   INTEGER NOT NULL REFERENCES week_grids(id) ON DELETE CASCADE,
    from_date TEXT NOT NULL,                 -- ÉÉÉÉ-HH-NN
    to_date   TEXT NOT NULL,
    yearly    INTEGER NOT NULL DEFAULT 0
) STRICT;

-- Általános hét: nap (0 = hétfő … 6 = vasárnap) × óra → óraséma
CREATE TABLE week_grid (
    grid_id  INTEGER NOT NULL DEFAULT 1 REFERENCES week_grids(id) ON DELETE CASCADE,
    weekday  INTEGER NOT NULL CHECK (weekday BETWEEN 0 AND 6),
    hour     INTEGER NOT NULL CHECK (hour BETWEEN 0 AND 23),
    clock_id INTEGER NOT NULL REFERENCES clocks(id) ON DELETE RESTRICT,
    PRIMARY KEY (grid_id, weekday, hour)
) STRICT, WITHOUT ROWID;

-- Eltérés egy konkrét napon (ünnepnap, különkiadás)
CREATE TABLE grid_overrides (
    air_date TEXT NOT NULL,
    hour     INTEGER NOT NULL CHECK (hour BETWEEN 0 AND 23),
    clock_id INTEGER NOT NULL REFERENCES clocks(id) ON DELETE RESTRICT,
    PRIMARY KEY (air_date, hour)
) STRICT, WITHOUT ROWID;

-- ---------------------------------------------------------------------
-- Playlist: óránként egy, benne a sorba rendezett elemek
-- ---------------------------------------------------------------------
CREATE TABLE playlists (
    id           INTEGER PRIMARY KEY,
    air_date     TEXT NOT NULL,
    hour         INTEGER NOT NULL CHECK (hour BETWEEN 0 AND 24),   -- 24 csak az őszi óraátállítás napján
    clock_id     INTEGER REFERENCES clocks(id) ON DELETE SET NULL,  -- miből generálódott
    generated_at INTEGER,                    -- NULL = kézzel készült
    reserved     INTEGER NOT NULL DEFAULT 0, -- foglalt óra (nem generálódik): programs.id, vagy −1 (szándékosan üres)
    locked       INTEGER NOT NULL DEFAULT 0, -- 1 = zárolt óra: a generálás és az igazítás nem nyúl hozzá
    lock_info    TEXT NOT NULL DEFAULT '',   -- ki, mikor, miért (JSON)
    UNIQUE (air_date, hour)
) STRICT;

CREATE TABLE playlist_entries (
    id            INTEGER PRIMARY KEY,
    playlist_id   INTEGER NOT NULL REFERENCES playlists(id) ON DELETE CASCADE,
    position      INTEGER NOT NULL,
    item_id       INTEGER NOT NULL REFERENCES items(id) ON DELETE RESTRICT,
    fixed_start_s INTEGER CHECK (fixed_start_s BETWEEN 0 AND 3599),  -- fix idejű elem
    source        TEXT NOT NULL DEFAULT 'manual' CHECK (source IN ('scheduler','manual')),
    status        TEXT NOT NULL DEFAULT 'pending'
                  CHECK (status IN ('pending','playing','played','skipped')),
    group_id      INTEGER,                   -- kézzel készített playlist blokkja a fő playlistben
    group_name    TEXT,
    overlay_offset_ms INTEGER,               -- ráfektetett elem: a kezdése a szomszédos átmenet mix pontjához képest
    overlay_duck_db   REAL NOT NULL DEFAULT 0, -- ennyivel halkul alatta a zene
    note          TEXT NOT NULL DEFAULT '',  -- felirat a sor előtt (órasémák „Jegyzet” eleme)
    trans         TEXT NOT NULL DEFAULT '',  -- az óraséma szerinti átmenet (lásd clock_slots.trans)
    parked        INTEGER NOT NULL DEFAULT 0, -- kihagyva, de a helyén marad (visszaállítható); nem szól, nem számít az időbe
    locked        INTEGER NOT NULL DEFAULT 0, -- 1 = zárolt elem, 2 = zárolt sorrend (a szomszédos ilyenek közé nem kerül semmi)
    lock_info     TEXT NOT NULL DEFAULT '',   -- ki, mikor, miért (JSON)
    aside         INTEGER NOT NULL DEFAULT 0, -- egy védett műsor miatt félretéve (programs.id); nincs a playlistben, visszaállítható
    rot           INTEGER NOT NULL DEFAULT 0, -- cart-rotáció: 0 = ez a változat, 1 = betöltéskor dől el, 2 = rotálva eldőlt
    UNIQUE (playlist_id, position)
) STRICT;

CREATE INDEX idx_entries_item ON playlist_entries(item_id);

-- Védett műsorok: egy playlist-blokk (group_id), amelyet fix pont, időzítés és az automatikus igazítás nem bont meg.
CREATE TABLE programs (
    id          INTEGER PRIMARY KEY,
    group_id    INTEGER NOT NULL,
    name        TEXT NOT NULL,
    start_at    INTEGER NOT NULL,            -- tervezett kezdés és vég (unix mp)
    end_at      INTEGER NOT NULL,
    status      TEXT NOT NULL DEFAULT 'planned' CHECK (status IN ('planned','running','done','cancelled')),
    settings    TEXT NOT NULL DEFAULT '',    -- GuardSettings JSON
    progress    TEXT NOT NULL DEFAULT '',    -- az elemei és hol tart (újraindítás utáni folytatáshoz), JSON
    missed      TEXT NOT NULL DEFAULT '',    -- ami a műsor miatt elmaradt, JSON
    moved       TEXT NOT NULL DEFAULT ''     -- az áthelyezett reklámsorok eredeti helye, JSON
) STRICT;

-- Egy nap playlistjének mentett változatai (beolvasás, újragenerálás és zárolt rész módosítása előtt, vagy kézzel).
CREATE TABLE log_versions (
    id        INTEGER PRIMARY KEY,
    air_date  TEXT NOT NULL,
    made_at   INTEGER NOT NULL,              -- unix mp
    kind      TEXT NOT NULL,                 -- first, import, regen, locked, restore, manual
    label     TEXT NOT NULL DEFAULT '',
    who       TEXT NOT NULL DEFAULT '',
    data      BLOB NOT NULL                  -- tömörített JSON (DayPlan)
) STRICT;

-- Kézzel készített, elmentett playlistek (Playlist szerkesztő); playlist típusú kategóriába kerülnek.
CREATE TABLE saved_playlists (
    id          INTEGER PRIMARY KEY,
    category_id INTEGER NOT NULL REFERENCES categories(id) ON DELETE RESTRICT,
    name        TEXT NOT NULL,
    created_at  INTEGER NOT NULL DEFAULT (unixepoch()),
    updated_at  INTEGER NOT NULL DEFAULT (unixepoch()),
    UNIQUE (category_id, name)
) STRICT;

CREATE TABLE saved_playlist_items (
    playlist_id INTEGER NOT NULL REFERENCES saved_playlists(id) ON DELETE CASCADE,
    position    INTEGER NOT NULL,
    item_id     INTEGER NOT NULL REFERENCES items(id) ON DELETE CASCADE,
    PRIMARY KEY (playlist_id, position)
) STRICT, WITHOUT ROWID;

-- Egyedi mix két szomszédos playlist-elem között
-- (Mix editor: „Csak ez az átmenet"). Ha a sorrend megváltozik, és a
-- from_entry már nem a to_entry közvetlen előzője, a sor érvényét veszti.
CREATE TABLE transitions (
    to_entry_id    INTEGER PRIMARY KEY REFERENCES playlist_entries(id) ON DELETE CASCADE,
    from_entry_id  INTEGER NOT NULL    REFERENCES playlist_entries(id) ON DELETE CASCADE,

    -- kimenő elem
    mix_out_ms     INTEGER NOT NULL,         -- a kimenő elem ezen pontján indul a bejövő
    fade_out_ms    INTEGER NOT NULL DEFAULT 0,
    fade_out_curve TEXT NOT NULL DEFAULT 'linear' CHECK (fade_out_curve IN ('linear','log','scurve')),
    out_gain_db    REAL NOT NULL DEFAULT 0,

    -- bejövő elem
    cue_in_ms      INTEGER NOT NULL DEFAULT 0,
    fade_in_ms     INTEGER NOT NULL DEFAULT 0,
    start_level_db REAL NOT NULL DEFAULT 0,  -- a beúsztatás kezdő szintje
    in_gain_db     REAL NOT NULL DEFAULT 0,

    -- voice track az átmenet fölött
    vt_item_id     INTEGER REFERENCES items(id) ON DELETE SET NULL,
    vt_offset_ms   INTEGER NOT NULL DEFAULT 0,   -- kezdés a mix ponthoz képest (negatív: előtte)
    vt_duck_db     REAL NOT NULL DEFAULT -9,     -- ennyivel halkul alatta a zene
    out_end_ms     INTEGER,                      -- a kimenő elem itt hallgat el; NULL = mix pont + kiúsztatás

    updated_at     INTEGER NOT NULL DEFAULT (unixepoch())
) STRICT;

-- ---------------------------------------------------------------------
-- Cartwall: színes gombfalak azonnal indítható hangokkal. Egy gomb vagy
-- hangtárelemre mutat (item_id), vagy közvetlenül egy fájlra (file_path).
-- ---------------------------------------------------------------------
CREATE TABLE cartwalls (
    id       INTEGER PRIMARY KEY,
    name     TEXT NOT NULL,
    color    TEXT,
    position INTEGER NOT NULL DEFAULT 0,
    cols     INTEGER NOT NULL DEFAULT 4,        -- a rács mérete (24. séma)
    rows     INTEGER NOT NULL DEFAULT 4,
    owner    TEXT NOT NULL DEFAULT ''           -- csak ez a felhasználó látja; üres: közös (47. séma)
) STRICT;

CREATE TABLE carts (
    wall_id     INTEGER NOT NULL REFERENCES cartwalls(id) ON DELETE CASCADE,
    slot        INTEGER NOT NULL,
    item_id     INTEGER REFERENCES items(id) ON DELETE CASCADE,
    file_path   TEXT,
    label       TEXT NOT NULL DEFAULT '',
    duration_ms INTEGER NOT NULL DEFAULT 0,
    color       TEXT NOT NULL DEFAULT '',          -- a gomb saját színe, üres: a fal színe (24. séma)
    span_w      INTEGER NOT NULL DEFAULT 1,        -- a gomb mérete rácshelyekben
    span_h      INTEGER NOT NULL DEFAULT 1,
    loop_play   INTEGER NOT NULL DEFAULT 0,        -- 1 = ismétlődik, amíg le nem állítják (39. séma)
    PRIMARY KEY (wall_id, slot)
) STRICT, WITHOUT ROWID;

-- ---------------------------------------------------------------------
-- Időzített események: egy hangtárelem vagy egy mentett playlist adott
-- időpontban a playlistbe kerül (következőként vagy a végére), vagy elindul.
-- Egyszeri (on_date) vagy hetente ismétlődő (weekdays: 1. bit hétfő … 7. bit vasárnap).
-- ---------------------------------------------------------------------
CREATE TABLE timed_events (
    id                INTEGER PRIMARY KEY,
    enabled           INTEGER NOT NULL DEFAULT 1 CHECK (enabled IN (0,1)),
    item_id           INTEGER REFERENCES items(id) ON DELETE CASCADE,
    saved_playlist_id INTEGER REFERENCES saved_playlists(id) ON DELETE CASCADE,
    action            TEXT NOT NULL DEFAULT 'next' CHECK (action IN ('next','end','start')),
    time_s            INTEGER NOT NULL CHECK (time_s BETWEEN 0 AND 86399),
    on_date           TEXT,
    weekdays          INTEGER NOT NULL DEFAULT 0,
    last_fired_at     INTEGER,
    program           TEXT NOT NULL DEFAULT '', -- nem üres: védett műsorként indul (GuardSettings JSON)
    category_id       INTEGER REFERENCES categories(id) ON DELETE CASCADE, -- véletlen elem ebből a kategóriából
    CHECK ((item_id IS NOT NULL) + (saved_playlist_id IS NOT NULL) + (category_id IS NOT NULL) = 1)
) STRICT;

-- ---------------------------------------------------------------------
-- Adásnapló: mi szólt ténylegesen (jogdíjjelentéshez is)
-- A cím és az előadó másolatként is bekerül, hogy a napló akkor is
-- olvasható maradjon, ha az elemet később törlik a hangtárból.
-- ---------------------------------------------------------------------
CREATE TABLE play_log (
    id         INTEGER PRIMARY KEY,
    started_at INTEGER NOT NULL,
    ended_at   INTEGER,
    item_id    INTEGER REFERENCES items(id) ON DELETE SET NULL,
    entry_id   INTEGER REFERENCES playlist_entries(id) ON DELETE SET NULL,
    kind       TEXT NOT NULL,
    title      TEXT NOT NULL,
    artist     TEXT NOT NULL DEFAULT '',
    player     INTEGER NOT NULL CHECK (player IN (1,2,3)),
    mode       TEXT NOT NULL CHECK (mode IN ('auto','assist','manual')),
    end_reason TEXT CHECK (end_reason IN ('finished','mixed','faded','stopped','error'))
) STRICT;

CREATE INDEX idx_log_started ON play_log(started_at);
CREATE INDEX idx_log_item    ON play_log(item_id, started_at);

-- ---------------------------------------------------------------------
-- Számkérések a weboldalról (Beállítások → Weboldal)
-- ---------------------------------------------------------------------
CREATE TABLE web_requests (
    id           INTEGER PRIMARY KEY,
    remote_id    INTEGER NOT NULL UNIQUE,     -- a kérés azonosítója a weboldalon
    item_id      INTEGER NOT NULL,
    title        TEXT NOT NULL DEFAULT '',
    artist       TEXT NOT NULL DEFAULT '',
    requested_at INTEGER NOT NULL,            -- unix mp
    status       TEXT NOT NULL,               -- pending, queued, played, rejected, invalid, removed
    entry_id     INTEGER NOT NULL DEFAULT 0,  -- a playlist sora, amíg benne van
    updated_at   INTEGER NOT NULL
) STRICT;

-- Online adatok gyorsítótára (TheAudioDB): "a:<előadó>" előadói adatlap, "t:<elem>" szám keresése
CREATE TABLE online_meta (
    key        TEXT PRIMARY KEY,
    found      INTEGER NOT NULL DEFAULT 0,
    data       TEXT NOT NULL DEFAULT '',     -- JSON
    fetched_at INTEGER NOT NULL
) STRICT;

-- ---------------------------------------------------------------------
-- Kezdőadatok
-- ---------------------------------------------------------------------
INSERT INTO settings (key, value) VALUES
    ('artist_separation_min', '90'),
    ('title_separation_min',  '240'),
    ('generate_ahead_hours',  '24'),
    ('fixed_time_policy',     'fade'),       -- 'fade' = futó elem kiúsztatása | 'wait' = megvárja a végét
    ('default_fade_out_ms',   '2500'),
    ('default_fade_curve',    'linear'),
    ('fix_auto_follow',       '1'),          -- az Auto igazítás az üzemmódot követi (régebbi adatbázisban nincs: kézi kapcsoló)
    ('auto_mix_threshold_db', '-24');        -- automatikus mix pont: a szám vége előtt eddig halkul

INSERT INTO week_grids (id, name, position) VALUES (1, '', 1);

-- Kategóriákat a felhasználó hoz létre, ezért nincs előre feltöltött lista.

-- Egy elem több kategóriában (25. séma): a fő kategória (items.category_id) mellett további kategóriák.
CREATE TABLE item_categories (
    id          INTEGER PRIMARY KEY,
    item_id     INTEGER NOT NULL REFERENCES items(id) ON DELETE CASCADE,
    category_id INTEGER NOT NULL REFERENCES categories(id) ON DELETE CASCADE,
    UNIQUE (item_id, category_id)
) STRICT;
CREATE INDEX idx_item_categories_cat ON item_categories(category_id);

-- Súlyozott kategóriaválasztás: a „category” nyílás a sorokban felsorolt kategóriákból húz, a százalékok arányában.
-- (Ha nincs sora, a nyílás egy kategóriájából választ.)
CREATE TABLE clock_slot_weights (
    slot_id     INTEGER NOT NULL REFERENCES clock_slots(id) ON DELETE CASCADE,
    category_id INTEGER NOT NULL REFERENCES categories(id)  ON DELETE CASCADE,
    percent     INTEGER NOT NULL CHECK (percent BETWEEN 1 AND 100),
    position    INTEGER NOT NULL DEFAULT 0,
    PRIMARY KEY (slot_id, category_id)
) STRICT;

-- Beszórás: az óraséma zenei nyílásainak elemét adott valószínűséggel egy másodlagos kategóriából vett elem váltja.
-- from_md / to_md: „HH-NN” (évente ismétlődő időablak, a határnapok is benne vannak); üres = mindig él.
CREATE TABLE clock_injects (
    id          INTEGER PRIMARY KEY,
    clock_id    INTEGER NOT NULL REFERENCES clocks(id)     ON DELETE CASCADE,
    category_id INTEGER NOT NULL REFERENCES categories(id) ON DELETE CASCADE,
    percent     INTEGER NOT NULL CHECK (percent BETWEEN 1 AND 100),
    from_md     TEXT NOT NULL DEFAULT '',
    to_md       TEXT NOT NULL DEFAULT '',
    position    INTEGER NOT NULL DEFAULT 0
) STRICT;

-- ---------------------------------------------------------------------
-- Reklám: kampányok (érvényesség, heti rács: napi 24 óra × 7 nap adásszám, „grid” 168 számjegy, hétfővel kezdve),
-- spotjaik (forgatva), a blokkhelyek (weekday 0 = minden nap, 1–7 = hétfő–vasárnap saját beállítása), a playlist
-- reklámsorai és ami adásba ment (teljesülés, adásigazolás).
-- ---------------------------------------------------------------------
CREATE TABLE ad_campaigns (id INTEGER PRIMARY KEY, name TEXT NOT NULL, client TEXT NOT NULL DEFAULT '', color TEXT NOT NULL DEFAULT '#f5a524', start_date TEXT NOT NULL, end_date TEXT NOT NULL, min_gap_min INTEGER NOT NULL DEFAULT 20, position INTEGER NOT NULL DEFAULT 0 CHECK (position IN (0,1,2)), enabled INTEGER NOT NULL DEFAULT 1 CHECK (enabled IN (0,1)), grid TEXT NOT NULL DEFAULT '', rot INTEGER NOT NULL DEFAULT 0, sector TEXT NOT NULL DEFAULT '', category_id INTEGER REFERENCES categories(id) ON DELETE SET NULL, ad_group_id INTEGER REFERENCES ad_groups(id) ON DELETE RESTRICT) STRICT;
CREATE TABLE ad_campaign_spots (campaign_id INTEGER NOT NULL REFERENCES ad_campaigns(id) ON DELETE CASCADE, item_id INTEGER NOT NULL REFERENCES items(id) ON DELETE CASCADE, position INTEGER NOT NULL DEFAULT 0, PRIMARY KEY (campaign_id, item_id)) STRICT;
CREATE TABLE ad_places (weekday INTEGER NOT NULL CHECK (weekday BETWEEN 0 AND 7), hour INTEGER NOT NULL CHECK (hour BETWEEN 0 AND 23), minute INTEGER NOT NULL CHECK (minute BETWEEN 0 AND 59), ad_group_id INTEGER REFERENCES ad_groups(id) ON DELETE CASCADE, PRIMARY KEY (weekday, hour, minute)) STRICT;
CREATE TABLE ad_entries (entry_id INTEGER PRIMARY KEY REFERENCES playlist_entries(id) ON DELETE CASCADE, campaign_id INTEGER NOT NULL REFERENCES ad_campaigns(id) ON DELETE CASCADE, due_at INTEGER, expired INTEGER NOT NULL DEFAULT 0 CHECK (expired IN (0,1))) STRICT;
CREATE TABLE ad_plays (id INTEGER PRIMARY KEY, campaign_id INTEGER NOT NULL REFERENCES ad_campaigns(id) ON DELETE CASCADE, item_id INTEGER, aired_at INTEGER NOT NULL) STRICT;
CREATE INDEX idx_ad_plays ON ad_plays (campaign_id, aired_at);
CREATE TABLE ad_schedule_hist (id INTEGER PRIMARY KEY, campaign_id INTEGER NOT NULL REFERENCES ad_campaigns(id) ON DELETE CASCADE, item_id INTEGER, air_date TEXT NOT NULL, hour INTEGER NOT NULL, block TEXT NOT NULL DEFAULT '', status TEXT NOT NULL) STRICT;
CREATE INDEX idx_ad_schedule_hist ON ad_schedule_hist (air_date, campaign_id);

-- Cart- és változatszámok: egy szám és változat csak egy elemé lehet (a kulcs őrzi, két gép egyszerre sem adhatja ki).
-- item_id NULL: lefoglalt szám (note), vagy törölt elemé volt (released_at, unix mp). A visszavonható tömeges számozások.
CREATE TABLE cart_numbers (
    cart_no     INTEGER NOT NULL,
    version     INTEGER NOT NULL DEFAULT 0,
    item_id     INTEGER REFERENCES items(id) ON DELETE SET NULL,
    title       TEXT NOT NULL DEFAULT '',
    note        TEXT NOT NULL DEFAULT '',
    who         TEXT NOT NULL DEFAULT '',
    released_at INTEGER NOT NULL DEFAULT 0,
    PRIMARY KEY (cart_no, version)
) STRICT;
CREATE INDEX idx_cart_numbers_item ON cart_numbers(item_id);
CREATE TABLE cart_history (
    id      INTEGER PRIMARY KEY,
    made_at INTEGER NOT NULL,
    who     TEXT NOT NULL DEFAULT '',
    label   TEXT NOT NULL DEFAULT '',
    data    BLOB NOT NULL,                  -- JSON: [[elem, régi szám, régi változat, új szám, új változat], …]
    undone  INTEGER NOT NULL DEFAULT 0
) STRICT;

-- Egy cart-szám változatainak rotációja (nincs sora: nem rotál). mode: off, order, random, weighted; fallback: skip, other, last.
CREATE TABLE cart_rotation (
    cart_no   INTEGER PRIMARY KEY,
    mode      TEXT NOT NULL DEFAULT 'off',
    no_repeat INTEGER NOT NULL DEFAULT 0,
    fallback  TEXT NOT NULL DEFAULT 'skip',
    other_no  INTEGER NOT NULL DEFAULT 0,
    state     TEXT NOT NULL DEFAULT ''          -- JSON: hol tart
) STRICT;

PRAGMA user_version = 46;

COMMIT;
