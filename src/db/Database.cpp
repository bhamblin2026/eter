#include "i18n.h"
#include "core/ErrorLog.h"
#include "Database.h"
#include "core/FolderWatch.h"
#include <array>
#include <QSet>

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QSqlDatabase>
#include <QJsonDocument>
#include <QSqlError>
#include <QSqlQuery>
#include <QUuid>
#include <memory>
#include <QVariant>

QStringList kindKeys() { return {"music", "jingle", "ad", "news", "voicetrack", "playlist", "other"}; }

QString kindLabel(const QString &kind)
{
    if (kind == "music") return TR("Zene");
    if (kind == "jingle") return TR("Jingle");
    if (kind == "ad") return TR("Reklám");
    if (kind == "news") return TR("Hírek");
    if (kind == "voicetrack") return TR("Voice track");
    if (kind == "playlist") return TR("Playlist");
    if (kind == "note") return TR("Jegyzet");
    if (kind == "mic") return TR("Mikrofon");
    return TR("Egyéb");
}

// The playout database is used on its owning thread. Workers open their own connections.
static thread_local bool *playlistSqlFailure = nullptr;

static bool run(QSqlQuery &q)
{
    if (playlistSqlFailure && *playlistSqlFailure) return false;
    if (q.exec()) return true;
    if (playlistSqlFailure) *playlistSqlFailure = true;
    qWarning("SQL hiba: %s\n  %s", qPrintable(q.lastError().text()), qPrintable(q.lastQuery()));
    return false;
}

#define ETER_ITEM_COLS \
    "i.id, i.category_id, c.name, c.kind, c.color, i.title, i.artist, i.file_path, i.duration_ms, " \
    "COALESCE(i.last_played_at, 0), COALESCE(i.mix_out_ms, i.auto_mix_out_ms, 0), COALESCE(i.mix_out_ms, 0), " \
    "i.cue_in_ms, COALESCE(i.fade_out_ms, -1), COALESCE(i.fade_curve, ''), COALESCE(i.intro_ms, 0), " \
    "COALESCE(i.cue_out_ms, 0), i.energy, i.bpm, i.dayparts, i.volume_env, i.music_key, i.analysis_ver, i.vocal, " \
    "COALESCE(i.auto_intro_ms, -1), i.added_at, i.play_count, COALESCE(i.file_size, 0), " \
    "i.enabled, COALESCE(i.disabled_reason, ''), COALESCE(i.disabled_at, 0), COALESCE(i.trans, ''), i.genre, " \
    "COALESCE(i.mix_in_ms, 0)"
static const int kItemColumns = 34;
static const char *kItemSelect = "SELECT " ETER_ITEM_COLS " FROM items i JOIN categories c ON c.id = i.category_id ";

static Item readItem(const QSqlQuery &q, int o = 0)
{
    Item it;
    it.id = q.value(o).toInt();
    it.categoryId = q.value(o + 1).toInt();
    it.categoryName = q.value(o + 2).toString();
    it.kind = q.value(o + 3).toString();
    it.color = q.value(o + 4).toString();
    it.title = q.value(o + 5).toString();
    it.artist = q.value(o + 6).toString();
    it.path = q.value(o + 7).toString();
    it.durationMs = q.value(o + 8).toLongLong();
    it.lastPlayedAt = q.value(o + 9).toLongLong();
    it.mixOutMs = q.value(o + 10).toLongLong();
    it.userMixOutMs = q.value(o + 11).toLongLong();
    it.cueInMs = q.value(o + 12).toLongLong();
    it.fadeOutMs = q.value(o + 13).toLongLong();
    it.fadeCurve = q.value(o + 14).toString();
    it.introMs = q.value(o + 15).toLongLong();
    it.cueOutMs = q.value(o + 16).toLongLong();
    it.energy = q.value(o + 17).toInt();
    it.bpm = q.value(o + 18).toDouble();
    it.dayparts = q.value(o + 19).toInt();
    it.volumeEnv = q.value(o + 20).toString();
    it.musicKey = q.value(o + 21).toInt();
    it.analysisVer = q.value(o + 22).toInt();
    it.vocal = q.value(o + 23).toInt();
    it.autoIntroMs = q.value(o + 24).toLongLong();
    it.addedAt = q.value(o + 25).toLongLong();
    it.playCount = q.value(o + 26).toInt();
    it.fileSize = q.value(o + 27).toLongLong();
    it.enabled = q.value(o + 28).toInt() != 0;
    it.disabledReason = q.value(o + 29).toString();
    it.disabledAt = q.value(o + 30).toLongLong();
    it.trans = ClockTrans::fromString(q.value(o + 31).toString());
    it.genre = q.value(o + 32).toString();
    it.mixInMs = q.value(o + 33).toLongLong();
    return it;
}

Database::Database(QObject *parent) : QObject(parent) {}

Database::~Database()
{
    if (QSqlDatabase::contains(QSqlDatabase::defaultConnection)) {
        QSqlDatabase::database().close();
    }
}

bool Database::open(const QString &path, QString *err)
{
    QDir().mkpath(QFileInfo(path).absolutePath());
    QSqlDatabase db = QSqlDatabase::addDatabase("QSQLITE");
    db.setDatabaseName(path);
    if (!db.open()) {
        if (err) *err = db.lastError().text();
        return false;
    }
    path_ = path;
    playlistMutationSession_ = QUuid::createUuid().toString(QUuid::WithoutBraces);
    playlistMutationSequence_ = 0;
    QSqlQuery q;
    q.exec("PRAGMA foreign_keys = ON");
    q.exec("PRAGMA journal_mode = WAL");
    q.exec("PRAGMA synchronous = NORMAL");
    q.exec("PRAGMA user_version");
    const int version = q.next() ? q.value(0).toInt() : 0;
    q.finish();
    int v = version;
    if (v > kSchemaVersion) {
        if (err) *err = TR("Az adatbázis sémája újabb ennél a verziónál.");
        return false;
    }
    if (v == 0) {
        if (!createSchema(err)) return false;
        q.exec(QStringLiteral("PRAGMA user_version = %1").arg(kSchemaVersion));   // a schema.sql mindig a legújabb
        v = kSchemaVersion;
    }
    if (v == 1) {
        // 2. séma: az automatikusan megtalált mix pont eltárolása az ütemező pontosabb tervezéséhez.
        q.exec("ALTER TABLE items ADD COLUMN auto_mix_out_ms INTEGER");
        q.exec("PRAGMA user_version = 2");
        v = 2;
    }
    if (v == 2) {
        // 3. séma: voice track az átmenetekhez.
        q.exec("ALTER TABLE transitions ADD COLUMN vt_item_id INTEGER REFERENCES items(id) ON DELETE SET NULL");
        q.exec("ALTER TABLE transitions ADD COLUMN vt_offset_ms INTEGER NOT NULL DEFAULT 0");
        q.exec("ALTER TABLE transitions ADD COLUMN vt_duck_db REAL NOT NULL DEFAULT -9");
        q.exec("PRAGMA user_version = 3");
        v = 3;
    }
    if (v == 3) {
        // 4. séma: a kimenő elem vége a mix ponttól függetlenül állítható.
        q.exec("ALTER TABLE transitions ADD COLUMN out_end_ms INTEGER");
        q.exec("PRAGMA user_version = 4");
        v = 4;
    }
    if (v == 4) {
        // 5. séma: kézzel készített playlistek (playlist típusú kategória, mentett listák, blokkok a fő playlistben).
        // A kategória típusának ellenőrzése csak a tábla újraépítésével bővíthető.
        q.exec("PRAGMA foreign_keys = OFF");
        bool ok = q.exec("BEGIN");
        ok = ok && q.exec("CREATE TABLE categories_new ("
                          "id INTEGER PRIMARY KEY, "
                          "kind TEXT NOT NULL CHECK (kind IN ('music','jingle','ad','news','voicetrack','playlist','other')), "
                          "name TEXT NOT NULL, color TEXT, UNIQUE (kind, name)) STRICT");
        ok = ok && q.exec("INSERT INTO categories_new (id, kind, name, color) SELECT id, kind, name, color FROM categories");
        ok = ok && q.exec("DROP TABLE categories");
        ok = ok && q.exec("ALTER TABLE categories_new RENAME TO categories");
        ok = ok && q.exec("ALTER TABLE playlist_entries ADD COLUMN group_id INTEGER");
        ok = ok && q.exec("ALTER TABLE playlist_entries ADD COLUMN group_name TEXT");
        ok = ok && q.exec("CREATE TABLE saved_playlists ("
                          "id INTEGER PRIMARY KEY, "
                          "category_id INTEGER NOT NULL REFERENCES categories(id) ON DELETE RESTRICT, "
                          "name TEXT NOT NULL, "
                          "created_at INTEGER NOT NULL DEFAULT (unixepoch()), "
                          "updated_at INTEGER NOT NULL DEFAULT (unixepoch()), "
                          "UNIQUE (category_id, name)) STRICT");
        ok = ok && q.exec("CREATE TABLE saved_playlist_items ("
                          "playlist_id INTEGER NOT NULL REFERENCES saved_playlists(id) ON DELETE CASCADE, "
                          "position INTEGER NOT NULL, "
                          "item_id INTEGER NOT NULL REFERENCES items(id) ON DELETE CASCADE, "
                          "PRIMARY KEY (playlist_id, position)) STRICT, WITHOUT ROWID");
        ok = ok && q.exec("PRAGMA user_version = 5");
        if (ok) ok = q.exec("COMMIT");
        if (!ok) {
            const QString text = q.lastError().text();
            q.exec("ROLLBACK");
            q.exec("PRAGMA foreign_keys = ON");
            if (err) *err = TR("Az adatbázis frissítése nem sikerült: %1").arg(text);
            return false;
        }
        q.exec("PRAGMA foreign_keys = ON");
        v = 5;
    }
    if (v == 5) {
        // 6. séma: cartwall.
        q.exec("CREATE TABLE cartwalls (id INTEGER PRIMARY KEY, name TEXT NOT NULL, color TEXT, "
               "position INTEGER NOT NULL DEFAULT 0) STRICT");
        q.exec("CREATE TABLE carts ("
               "wall_id INTEGER NOT NULL REFERENCES cartwalls(id) ON DELETE CASCADE, "
               "slot INTEGER NOT NULL, "
               "item_id INTEGER REFERENCES items(id) ON DELETE CASCADE, "
               "file_path TEXT, label TEXT NOT NULL DEFAULT '', duration_ms INTEGER NOT NULL DEFAULT 0, "
               "PRIMARY KEY (wall_id, slot)) STRICT, WITHOUT ROWID");
        q.exec("PRAGMA user_version = 6");
        v = 6;
    }
    if (v == 6) {
        // 7. séma: időzített események.
        q.exec("CREATE TABLE timed_events ("
               "id INTEGER PRIMARY KEY, "
               "enabled INTEGER NOT NULL DEFAULT 1 CHECK (enabled IN (0,1)), "
               "item_id INTEGER REFERENCES items(id) ON DELETE CASCADE, "
               "saved_playlist_id INTEGER REFERENCES saved_playlists(id) ON DELETE CASCADE, "
               "action TEXT NOT NULL DEFAULT 'next' CHECK (action IN ('next','end','start')), "
               "time_s INTEGER NOT NULL CHECK (time_s BETWEEN 0 AND 86399), "
               "on_date TEXT, "
               "weekdays INTEGER NOT NULL DEFAULT 0, "
               "last_fired_at INTEGER, "
               "CHECK ((item_id IS NULL) <> (saved_playlist_id IS NULL))) STRICT");
        q.exec("PRAGMA user_version = 7");
        v = 7;
    }
    if (v == 7) {
        // 8. séma: az átmenetre ráfektetett playlist-elemek.
        q.exec("ALTER TABLE playlist_entries ADD COLUMN overlay_offset_ms INTEGER");
        q.exec("ALTER TABLE playlist_entries ADD COLUMN overlay_duck_db REAL NOT NULL DEFAULT 0");
        q.exec("PRAGMA user_version = 8");
        v = 8;
    }
    if (v == 8) {
        // 9. séma: energia, tempó és napszak az elemeken; energiasáv az órasémák helyein (ütemező szabályai).
        q.exec("ALTER TABLE items ADD COLUMN energy INTEGER NOT NULL DEFAULT 0 CHECK (energy BETWEEN 0 AND 5)");
        q.exec("ALTER TABLE items ADD COLUMN bpm REAL NOT NULL DEFAULT 0");
        q.exec("ALTER TABLE items ADD COLUMN dayparts INTEGER NOT NULL DEFAULT 0");
        q.exec("ALTER TABLE clock_slots ADD COLUMN energy_min INTEGER NOT NULL DEFAULT 0");
        q.exec("ALTER TABLE clock_slots ADD COLUMN energy_max INTEGER NOT NULL DEFAULT 0");
        q.exec("PRAGMA user_version = 9");
        v = 9;
    }
    if (v == 9) {
        // 10. séma: három lejátszó (A, B, C) – a naplóban a lejátszó száma 1–3 lehet. Az ellenőrzés csak a tábla
        // újraépítésével bővíthető.
        q.exec("PRAGMA foreign_keys = OFF");
        bool ok = q.exec("BEGIN");
        ok = ok && q.exec("CREATE TABLE play_log_new ("
                          "id INTEGER PRIMARY KEY, started_at INTEGER NOT NULL, ended_at INTEGER, "
                          "item_id INTEGER REFERENCES items(id) ON DELETE SET NULL, "
                          "entry_id INTEGER REFERENCES playlist_entries(id) ON DELETE SET NULL, "
                          "kind TEXT NOT NULL, title TEXT NOT NULL, artist TEXT NOT NULL DEFAULT '', "
                          "player INTEGER NOT NULL CHECK (player IN (1,2,3)), "
                          "mode TEXT NOT NULL CHECK (mode IN ('auto','assist','manual')), "
                          "end_reason TEXT CHECK (end_reason IN ('finished','mixed','faded','stopped','error'))) STRICT");
        ok = ok && q.exec("INSERT INTO play_log_new SELECT id, started_at, ended_at, item_id, entry_id, kind, title, artist, "
                          "player, mode, end_reason FROM play_log");
        ok = ok && q.exec("DROP TABLE play_log");
        ok = ok && q.exec("ALTER TABLE play_log_new RENAME TO play_log");
        ok = ok && q.exec("CREATE INDEX idx_log_started ON play_log(started_at)");
        ok = ok && q.exec("CREATE INDEX idx_log_item ON play_log(item_id, started_at)");
        ok = ok && q.exec("PRAGMA user_version = 10");
        if (ok) ok = q.exec("COMMIT");
        if (!ok) {
            const QString text = q.lastError().text();
            q.exec("ROLLBACK");
            q.exec("PRAGMA foreign_keys = ON");
            if (err) *err = TR("Az adatbázis frissítése nem sikerült: %1").arg(text);
            return false;
        }
        q.exec("PRAGMA foreign_keys = ON");
        v = 10;
    }
    if (v == 10) {
        // 11. séma: az elemek hangerőgörbéje (Mix editor, elemszerkesztő).
        if (!q.exec("ALTER TABLE items ADD COLUMN volume_env TEXT NOT NULL DEFAULT ''") || !q.exec("PRAGMA user_version = 11")) {
            if (err) *err = TR("Az adatbázis frissítése nem sikerült: %1").arg(q.lastError().text());
            return false;
        }
        v = 11;
    }
    if (v == 11) {
        // 12. séma: a darabszámos óraelem lehet „legfeljebb ennyi, amennyi elfér”.
        if (!q.exec("ALTER TABLE clock_slots ADD COLUMN up_to_fit INTEGER NOT NULL DEFAULT 0") || !q.exec("PRAGMA user_version = 12")) {
            if (err) *err = TR("Az adatbázis frissítése nem sikerült: %1").arg(q.lastError().text());
            return false;
        }
        v = 12;
    }
    if (v == 12) {
        // 13. séma: hangnem és a háttérelemzés nyilvántartása.
        if (!q.exec("ALTER TABLE items ADD COLUMN music_key INTEGER NOT NULL DEFAULT 0")
            || !q.exec("ALTER TABLE items ADD COLUMN analysis_ver INTEGER NOT NULL DEFAULT 0") || !q.exec("PRAGMA user_version = 13")) {
            if (err) *err = TR("Az adatbázis frissítése nem sikerült: %1").arg(q.lastError().text());
            return false;
        }
        v = 13;
    }
    if (v == 13) {
        // 14. séma: az ének (vokál) jellege.
        if (!q.exec("ALTER TABLE items ADD COLUMN vocal INTEGER NOT NULL DEFAULT 0") || !q.exec("PRAGMA user_version = 14")) {
            if (err) *err = TR("Az adatbázis frissítése nem sikerült: %1").arg(q.lastError().text());
            return false;
        }
        v = 14;
    }
    if (v == 14) {
        // 15. séma: számkérések a weboldalról.
        if (!q.exec("CREATE TABLE web_requests (id INTEGER PRIMARY KEY, remote_id INTEGER NOT NULL UNIQUE, "
                    "item_id INTEGER NOT NULL, title TEXT NOT NULL DEFAULT '', artist TEXT NOT NULL DEFAULT '', "
                    "requested_at INTEGER NOT NULL, status TEXT NOT NULL, entry_id INTEGER NOT NULL DEFAULT 0, "
                    "updated_at INTEGER NOT NULL) STRICT")
            || !q.exec("PRAGMA user_version = 15")) {
            if (err) *err = TR("Az adatbázis frissítése nem sikerült: %1").arg(q.lastError().text());
            return false;
        }
        v = 15;
    }
    if (v == 15) {
        // 16. séma: „Jegyzet” elem és sweeper az órasémákban, felirat a playlist sorai előtt, több heti rács.
        // A clock_slots és a week_grid ellenőrzése, kulcsa csak a tábla újraépítésével bővíthető.
        q.exec("PRAGMA foreign_keys = OFF");
        bool ok = q.exec("BEGIN");
        ok = ok && q.exec("CREATE TABLE clock_slots_new ("
                          "id INTEGER PRIMARY KEY, clock_id INTEGER NOT NULL REFERENCES clocks(id) ON DELETE CASCADE, "
                          "position INTEGER NOT NULL, "
                          "slot_type TEXT NOT NULL CHECK (slot_type IN ('category','item','fill','note')), "
                          "category_id INTEGER REFERENCES categories(id) ON DELETE RESTRICT, "
                          "item_id INTEGER REFERENCES items(id) ON DELETE CASCADE, "
                          "item_count INTEGER NOT NULL DEFAULT 1 CHECK (item_count >= 1), "
                          "fixed_offset_s INTEGER CHECK (fixed_offset_s BETWEEN 0 AND 3599), "
                          "optional INTEGER NOT NULL DEFAULT 0 CHECK (optional IN (0,1)), "
                          "energy_min INTEGER NOT NULL DEFAULT 0, energy_max INTEGER NOT NULL DEFAULT 0, "
                          "up_to_fit INTEGER NOT NULL DEFAULT 0, note_text TEXT NOT NULL DEFAULT '', "
                          "sweeper_category_id INTEGER REFERENCES categories(id) ON DELETE SET NULL, "
                          "sweeper_duck_db REAL NOT NULL DEFAULT -6, "
                          "UNIQUE (clock_id, position), "
                          "CHECK ((slot_type = 'item' AND item_id IS NOT NULL) "
                          "OR (slot_type IN ('category','fill') AND category_id IS NOT NULL) OR slot_type = 'note')) STRICT");
        ok = ok && q.exec("INSERT INTO clock_slots_new (id, clock_id, position, slot_type, category_id, item_id, item_count, "
                          "fixed_offset_s, optional, energy_min, energy_max, up_to_fit) SELECT id, clock_id, position, slot_type, "
                          "category_id, item_id, item_count, fixed_offset_s, optional, energy_min, energy_max, up_to_fit "
                          "FROM clock_slots");
        ok = ok && q.exec("DROP TABLE clock_slots");
        ok = ok && q.exec("ALTER TABLE clock_slots_new RENAME TO clock_slots");
        ok = ok && q.exec("CREATE TABLE week_grids (id INTEGER PRIMARY KEY, name TEXT NOT NULL DEFAULT '', "
                          "position INTEGER NOT NULL DEFAULT 0) STRICT");
        ok = ok && q.exec("INSERT INTO week_grids (id, name, position) VALUES (1, '', 1)");
        ok = ok && q.exec("CREATE TABLE week_grid_periods (id INTEGER PRIMARY KEY, "
                          "grid_id INTEGER NOT NULL REFERENCES week_grids(id) ON DELETE CASCADE, "
                          "from_date TEXT NOT NULL, to_date TEXT NOT NULL, yearly INTEGER NOT NULL DEFAULT 0) STRICT");
        ok = ok && q.exec("CREATE TABLE week_grid_new (grid_id INTEGER NOT NULL DEFAULT 1 REFERENCES week_grids(id) ON DELETE CASCADE, "
                          "weekday INTEGER NOT NULL CHECK (weekday BETWEEN 0 AND 6), "
                          "hour INTEGER NOT NULL CHECK (hour BETWEEN 0 AND 23), "
                          "clock_id INTEGER NOT NULL REFERENCES clocks(id) ON DELETE RESTRICT, "
                          "PRIMARY KEY (grid_id, weekday, hour)) STRICT, WITHOUT ROWID");
        ok = ok && q.exec("INSERT INTO week_grid_new (grid_id, weekday, hour, clock_id) SELECT 1, weekday, hour, clock_id FROM week_grid");
        ok = ok && q.exec("DROP TABLE week_grid");
        ok = ok && q.exec("ALTER TABLE week_grid_new RENAME TO week_grid");
        ok = ok && q.exec("ALTER TABLE playlist_entries ADD COLUMN note TEXT NOT NULL DEFAULT ''");
        ok = ok && q.exec("PRAGMA user_version = 16");
        if (ok) ok = q.exec("COMMIT");
        if (!ok) {
            const QString text = q.lastError().text();
            q.exec("ROLLBACK");
            q.exec("PRAGMA foreign_keys = ON");
            if (err) *err = TR("Az adatbázis frissítése nem sikerült: %1").arg(text);
            return false;
        }
        q.exec("PRAGMA foreign_keys = ON");
        v = 16;
    }
    if (v == 16) {
        // 17. séma: online adatok gyorsítótára (TheAudioDB: előadói adatlapok, számok keresése).
        if (!q.exec("CREATE TABLE online_meta (key TEXT PRIMARY KEY, found INTEGER NOT NULL DEFAULT 0, "
                    "data TEXT NOT NULL DEFAULT '', fetched_at INTEGER NOT NULL) STRICT")
            || !q.exec("PRAGMA user_version = 17")) {
            if (err) *err = TR("Az adatbázis frissítése nem sikerült: %1").arg(q.lastError().text());
            return false;
        }
        v = 17;
    }
    if (v == 17) {
        // 18. séma: az óraséma elemeinek átmenete (belépés, kilépés), és a playlist sorában is.
        // A 0.40–0.42.1 új adatbázisai már tartalmazták az oszlopokat, de 17-es verziószámmal: ezeknél kihagyjuk.
        auto hasColumn = [](const char *table, const char *column) {
            QSqlQuery c;
            c.exec(QStringLiteral("PRAGMA table_info(%1)").arg(QLatin1String(table)));
            while (c.next())
                if (c.value(1).toString() == QLatin1String(column)) return true;
            return false;
        };
        if ((!hasColumn("clock_slots", "trans") && !q.exec("ALTER TABLE clock_slots ADD COLUMN trans TEXT NOT NULL DEFAULT ''"))
            || (!hasColumn("playlist_entries", "trans") && !q.exec("ALTER TABLE playlist_entries ADD COLUMN trans TEXT NOT NULL DEFAULT ''"))
            || !q.exec("PRAGMA user_version = 18")) {
            if (err) *err = TR("Az adatbázis frissítése nem sikerült: %1").arg(q.lastError().text());
            return false;
        }
        v = 18;
    }
    if (v == 18) {
        // 19. séma: az automatikus intró-felismerés javaslata (Beállítások → Elemzés), külön a kézzel jelölt introtól.
        if (!q.exec("ALTER TABLE items ADD COLUMN auto_intro_ms INTEGER") || !q.exec("PRAGMA user_version = 19")) {
            if (err) *err = TR("Az adatbázis frissítése nem sikerült: %1").arg(q.lastError().text());
            return false;
        }
        v = 19;
    }
    if (v == 19) {
        // 20. séma: a playlist sora kihagyható úgy, hogy a helyén marad (Delete / Shift+Delete, visszaállítható).
        if (!q.exec("ALTER TABLE playlist_entries ADD COLUMN parked INTEGER NOT NULL DEFAULT 0") || !q.exec("PRAGMA user_version = 20")) {
            if (err) *err = TR("Az adatbázis frissítése nem sikerült: %1").arg(q.lastError().text());
            return false;
        }
        v = 20;
    }
    if (v == 20) {
        // 21. séma: kikapcsolt elemek (az „enabled” oszlop eddig nem volt használva) – az ok és az időpont.
        if (!q.exec("ALTER TABLE items ADD COLUMN disabled_reason TEXT") || !q.exec("ALTER TABLE items ADD COLUMN disabled_at INTEGER")
            || !q.exec("UPDATE items SET enabled = 1") || !q.exec("PRAGMA user_version = 21")) {
            if (err) *err = TR("Az adatbázis frissítése nem sikerült: %1").arg(q.lastError().text());
            return false;
        }
        v = 21;
    }
    if (v == 21) {
        // 22. séma: az elem saját kilépése a következő elemre (például a sweeper a következő szám intrójára fekszik).
        if (!q.exec("ALTER TABLE items ADD COLUMN trans TEXT NOT NULL DEFAULT ''") || !q.exec("PRAGMA user_version = 22")) {
            if (err) *err = TR("Az adatbázis frissítése nem sikerült: %1").arg(q.lastError().text());
            return false;
        }
        v = 22;
    }
    if (v == 22) {
        // 23. séma: műfaj (szabad szöveg) az elemeknél: a hangtárban, az ütemező szabályában (azonos műfaj egymás után).
        if (!q.exec("ALTER TABLE items ADD COLUMN genre TEXT NOT NULL DEFAULT ''") || !q.exec("PRAGMA user_version = 23")) {
            if (err) *err = TR("Az adatbázis frissítése nem sikerült: %1").arg(q.lastError().text());
            return false;
        }
        v = 23;
    }
    if (v == 23) {
        // 24. séma: cartwall testreszabása: a fal rácsmérete, gombonkénti szín és méret.
        const char *const steps[] = {
            "ALTER TABLE cartwalls ADD COLUMN cols INTEGER NOT NULL DEFAULT 4",
            "ALTER TABLE cartwalls ADD COLUMN rows INTEGER NOT NULL DEFAULT 4",
            "ALTER TABLE carts ADD COLUMN color TEXT NOT NULL DEFAULT ''",
            "ALTER TABLE carts ADD COLUMN span_w INTEGER NOT NULL DEFAULT 1",
            "ALTER TABLE carts ADD COLUMN span_h INTEGER NOT NULL DEFAULT 1",
            "PRAGMA user_version = 24",
        };
        for (const char *s : steps)
            if (!q.exec(QString::fromLatin1(s))) {
                if (err) *err = TR("Az adatbázis frissítése nem sikerült: %1").arg(q.lastError().text());
                return false;
            }
        v = 24;
    }
    if (v == 24) {
        // 25. séma: egy elem több kategóriában (a fő kategória mellett további kategóriák).
        const char *const steps[] = {
            "CREATE TABLE IF NOT EXISTS item_categories ("
            " id INTEGER PRIMARY KEY,"
            " item_id INTEGER NOT NULL REFERENCES items(id) ON DELETE CASCADE,"
            " category_id INTEGER NOT NULL REFERENCES categories(id) ON DELETE CASCADE,"
            " UNIQUE (item_id, category_id)) STRICT",
            "CREATE INDEX IF NOT EXISTS idx_item_categories_cat ON item_categories(category_id)",
            "PRAGMA user_version = 25",
        };
        for (const char *s : steps)
            if (!q.exec(QString::fromLatin1(s))) {
                if (err) *err = TR("Az adatbázis frissítése nem sikerült: %1").arg(q.lastError().text());
                return false;
            }
        v = 25;
    }
    if (v == 25) {
        // 26. séma: Mix in pont (a következő elem ide illeszkedik az előző outro kezdetéhez).
        if (!q.exec("ALTER TABLE items ADD COLUMN mix_in_ms INTEGER") || !q.exec("PRAGMA user_version = 26")) {
            if (err) *err = TR("Az adatbázis frissítése nem sikerült: %1").arg(q.lastError().text());
            return false;
        }
        v = 26;
    }
    if (v == 26) {
        // 27. séma: súlyozott kategóriaválasztás a nyílásokban, és beszórás az óraséma szintjén.
        if (!q.exec("CREATE TABLE clock_slot_weights (slot_id INTEGER NOT NULL REFERENCES clock_slots(id) ON DELETE CASCADE, "
                    "category_id INTEGER NOT NULL REFERENCES categories(id) ON DELETE CASCADE, "
                    "percent INTEGER NOT NULL CHECK (percent BETWEEN 1 AND 100), position INTEGER NOT NULL DEFAULT 0, "
                    "PRIMARY KEY (slot_id, category_id)) STRICT")
            || !q.exec("CREATE TABLE clock_injects (id INTEGER PRIMARY KEY, "
                       "clock_id INTEGER NOT NULL REFERENCES clocks(id) ON DELETE CASCADE, "
                       "category_id INTEGER NOT NULL REFERENCES categories(id) ON DELETE CASCADE, "
                       "percent INTEGER NOT NULL CHECK (percent BETWEEN 1 AND 100), "
                       "from_md TEXT NOT NULL DEFAULT '', to_md TEXT NOT NULL DEFAULT '', position INTEGER NOT NULL DEFAULT 0) STRICT")
            || !q.exec("PRAGMA user_version = 27")) {
            if (err) *err = TR("Az adatbázis frissítése nem sikerült: %1").arg(q.lastError().text());
            return false;
        }
        v = 27;
    }
    if (v == 27) {
        // 28. séma: reklám – kampányok, spotok, blokkhelyek, a playlist reklámsorai és az adásigazolás.
        static const char *ddl[] = {
            "CREATE TABLE ad_campaigns (id INTEGER PRIMARY KEY, name TEXT NOT NULL, client TEXT NOT NULL DEFAULT '', color TEXT NOT NULL DEFAULT '#f5a524', start_date TEXT NOT NULL, end_date TEXT NOT NULL, min_gap_min INTEGER NOT NULL DEFAULT 20, position INTEGER NOT NULL DEFAULT 0 CHECK (position IN (0,1,2)), enabled INTEGER NOT NULL DEFAULT 1 CHECK (enabled IN (0,1)), grid TEXT NOT NULL DEFAULT '', rot INTEGER NOT NULL DEFAULT 0) STRICT",
            "CREATE TABLE ad_campaign_spots (campaign_id INTEGER NOT NULL REFERENCES ad_campaigns(id) ON DELETE CASCADE, item_id INTEGER NOT NULL REFERENCES items(id) ON DELETE CASCADE, position INTEGER NOT NULL DEFAULT 0, PRIMARY KEY (campaign_id, item_id)) STRICT",
            "CREATE TABLE ad_places (weekday INTEGER NOT NULL CHECK (weekday BETWEEN 0 AND 7), hour INTEGER NOT NULL CHECK (hour BETWEEN 0 AND 23), minute INTEGER NOT NULL CHECK (minute BETWEEN 0 AND 59), PRIMARY KEY (weekday, hour, minute)) STRICT",
            "CREATE TABLE ad_entries (entry_id INTEGER PRIMARY KEY REFERENCES playlist_entries(id) ON DELETE CASCADE, campaign_id INTEGER NOT NULL REFERENCES ad_campaigns(id) ON DELETE CASCADE) STRICT",
            "CREATE TABLE ad_plays (id INTEGER PRIMARY KEY, campaign_id INTEGER NOT NULL REFERENCES ad_campaigns(id) ON DELETE CASCADE, item_id INTEGER, aired_at INTEGER NOT NULL) STRICT",
            "CREATE INDEX idx_ad_plays ON ad_plays (campaign_id, aired_at)",
        };
        for (const char *s : ddl)
            if (!q.exec(QString::fromUtf8(s))) {
                if (err) *err = TR("Az adatbázis frissítése nem sikerült: %1").arg(q.lastError().text());
                return false;
            }
        if (!q.exec("PRAGMA user_version = 28")) {
            if (err) *err = TR("Az adatbázis frissítése nem sikerült: %1").arg(q.lastError().text());
            return false;
        }
        v = 28;
    }
    if (v == 28) {
        // 29. séma: az ütemezett reklámsorok archívuma (a lejátszott és az elmúlt sorokat a tisztítás törli a playlistből).
        static const char *ddl[] = {
            "CREATE TABLE ad_schedule_hist (id INTEGER PRIMARY KEY, campaign_id INTEGER NOT NULL REFERENCES ad_campaigns(id) ON DELETE CASCADE, item_id INTEGER, air_date TEXT NOT NULL, hour INTEGER NOT NULL, block TEXT NOT NULL DEFAULT '', status TEXT NOT NULL) STRICT",
            "CREATE INDEX idx_ad_schedule_hist ON ad_schedule_hist (air_date, campaign_id)",
            "PRAGMA user_version = 29",
        };
        for (const char *s : ddl)
            if (!q.exec(QString::fromUtf8(s))) {
                if (err) *err = TR("Az adatbázis frissítése nem sikerült: %1").arg(q.lastError().text());
                return false;
            }
        v = 29;
    }
    if (v == 29) {
        // 30. séma: a kampány ágazata (az ágazat szerinti elkülönítéshez).
        static const char *ddl[] = {
            "ALTER TABLE ad_campaigns ADD COLUMN sector TEXT NOT NULL DEFAULT ''",
            "PRAGMA user_version = 30",
        };
        for (const char *s : ddl)
            if (!q.exec(QString::fromUtf8(s))) {
                if (err) *err = TR("Az adatbázis frissítése nem sikerült: %1").arg(q.lastError().text());
                return false;
            }
        v = 30;
    }
    if (v == 30) {
        // 31. séma: „Reklámblokk” elem az órasémában (slot_type 'ads': az item_count a blokkhely sorszáma az órában,
        // a backtime a visszaidőzítés). A tábla ellenőrzése csak az újraépítéssel bővíthető.
        q.exec("PRAGMA foreign_keys = OFF");
        bool ok = q.exec("BEGIN");
        ok = ok && q.exec("CREATE TABLE clock_slots_new ("
                          "id INTEGER PRIMARY KEY, clock_id INTEGER NOT NULL REFERENCES clocks(id) ON DELETE CASCADE, "
                          "position INTEGER NOT NULL, "
                          "slot_type TEXT NOT NULL CHECK (slot_type IN ('category','item','fill','note','ads')), "
                          "category_id INTEGER REFERENCES categories(id) ON DELETE RESTRICT, "
                          "item_id INTEGER REFERENCES items(id) ON DELETE CASCADE, "
                          "item_count INTEGER NOT NULL DEFAULT 1 CHECK (item_count >= 1), "
                          "fixed_offset_s INTEGER CHECK (fixed_offset_s BETWEEN 0 AND 3599), "
                          "optional INTEGER NOT NULL DEFAULT 0 CHECK (optional IN (0,1)), "
                          "energy_min INTEGER NOT NULL DEFAULT 0, energy_max INTEGER NOT NULL DEFAULT 0, "
                          "up_to_fit INTEGER NOT NULL DEFAULT 0, note_text TEXT NOT NULL DEFAULT '', "
                          "sweeper_category_id INTEGER REFERENCES categories(id) ON DELETE SET NULL, "
                          "sweeper_duck_db REAL NOT NULL DEFAULT -6, "
                          "trans TEXT NOT NULL DEFAULT '', "
                          "backtime INTEGER NOT NULL DEFAULT 0 CHECK (backtime IN (0,1)), "
                          "UNIQUE (clock_id, position), "
                          "CHECK ((slot_type = 'item' AND item_id IS NOT NULL) "
                          "OR (slot_type IN ('category','fill') AND category_id IS NOT NULL) OR slot_type IN ('note','ads'))) STRICT");
        ok = ok && q.exec("INSERT INTO clock_slots_new (id, clock_id, position, slot_type, category_id, item_id, item_count, fixed_offset_s, optional, energy_min, energy_max, up_to_fit, note_text, sweeper_category_id, sweeper_duck_db, trans) SELECT id, clock_id, position, slot_type, category_id, item_id, item_count, fixed_offset_s, optional, energy_min, energy_max, up_to_fit, note_text, sweeper_category_id, sweeper_duck_db, trans FROM clock_slots");
        ok = ok && q.exec("DROP TABLE clock_slots");
        ok = ok && q.exec("ALTER TABLE clock_slots_new RENAME TO clock_slots");
        ok = ok && q.exec("PRAGMA user_version = 31");
        if (ok) ok = q.exec("COMMIT");
        if (!ok) {
            const QString text = q.lastError().text();
            q.exec("ROLLBACK");
            q.exec("PRAGMA foreign_keys = ON");
            if (err) *err = TR("Az adatbázis frissítése nem sikerült: %1").arg(text);
            return false;
        }
        q.exec("PRAGMA foreign_keys = ON");
        v = 31;
    }
    if (!initPlaylistHistory(err)) return false;
    housekeeping();
    return true;
}

bool Database::createSchema(QString *err)
{
    QFile f(":/schema.sql");
    if (!f.open(QIODevice::ReadOnly)) {
        if (err) *err = TR("A séma nem olvasható");
        return false;
    }
    // Megjegyzések ki, majd utasításonként futtatjuk.
    QString sql;
    for (const QString &line : QString::fromUtf8(f.readAll()).split('\n')) {
        const int c = line.indexOf("--");
        sql += (c >= 0 ? line.left(c) : line) + '\n';
    }
    QSqlQuery q;
    for (const QString &stmt : sql.split(';', Qt::SkipEmptyParts)) {
        const QString s = stmt.trimmed();
        if (s.isEmpty()) continue;
        if (!q.exec(s)) {
            if (err) *err = q.lastError().text() + "\n" + s.left(80);
            q.exec("ROLLBACK");
            return false;
        }
    }
    return true;
}

void Database::housekeeping()
{
    QSqlDatabase db = QSqlDatabase::database();
    if (!db.transaction()) return;
    const QString interrupted = QStringLiteral(
        "status='playing' AND EXISTS(SELECT 1 FROM play_log l WHERE l.entry_id=playlist_entries.id "
        "AND l.item_id=playlist_entries.item_id AND l.ended_at IS NULL)");
    QSqlQuery q(db);
    // Keep the active hour, including completed neighbours, until checkpoint revision validation can compare it.
    const QString interruptedHours = QStringLiteral("SELECT DISTINCT playlist_id FROM playlist_entries WHERE %1").arg(interrupted);
    bool ok = q.exec(QStringLiteral("INSERT INTO ad_schedule_hist (campaign_id,item_id,air_date,hour,block,status) "
        "SELECT a.campaign_id,pe.item_id,p.air_date,p.hour,COALESCE(pe.group_name,''),pe.status "
        "FROM playlist_entries pe JOIN playlists p ON p.id=pe.playlist_id JOIN ad_entries a ON a.entry_id=pe.id "
        "WHERE pe.status<>'pending' AND pe.playlist_id NOT IN (%1)").arg(interruptedHours));
    ok = ok && q.exec(QStringLiteral("DELETE FROM playlist_entries WHERE status<>'pending' AND playlist_id NOT IN (%1)")
                      .arg(interruptedHours));
    const int days = std::clamp(setting("playlist_version_retention_days", "30").toInt(), 1, 365);
    ok = ok && q.exec(QStringLiteral("DELETE FROM playlist_versions_v1 WHERE pinned=0 AND created_at<%1")
        .arg(QDateTime::currentSecsSinceEpoch() - days * 86400LL));
    ok = ok && q.exec("DELETE FROM playlists WHERE id NOT IN (SELECT DISTINCT playlist_id FROM playlist_entries) "
                      "AND id NOT IN (SELECT DISTINCT playlist_id FROM playlist_versions_v1) AND generated_at IS NULL");
    ok = ok && q.exec("UPDATE play_log SET ended_at=started_at,end_reason='error' WHERE ended_at IS NULL "
                      "AND NOT EXISTS(SELECT 1 FROM playlist_entries e WHERE e.id=play_log.entry_id "
                      "AND e.item_id=play_log.item_id AND e.status='playing')");
    ok = ok && q.exec(QStringLiteral("DELETE FROM web_requests WHERE status NOT IN ('pending','queued') AND updated_at < %1")
                      .arg(QDateTime::currentSecsSinceEpoch() - 7 * 86400));
    if (!ok || !db.commit()) db.rollback();
}

// ---- Számkérések a weboldalról ----

static WebRequest readWebRequest(const QSqlQuery &q)
{
    WebRequest r;
    r.id = q.value(0).toInt();
    r.remoteId = q.value(1).toInt();
    r.itemId = q.value(2).toInt();
    r.title = q.value(3).toString();
    r.artist = q.value(4).toString();
    r.requestedAt = q.value(5).toLongLong();
    r.status = q.value(6).toString();
    r.entryId = q.value(7).toInt();
    return r;
}

static const char *kWebRequestColumns = "id, remote_id, item_id, title, artist, requested_at, status, entry_id";

int Database::addWebRequest(const WebRequest &r)
{
    QSqlQuery q;
    q.prepare("INSERT OR IGNORE INTO web_requests (remote_id, item_id, title, artist, requested_at, status, entry_id, "
              "updated_at) VALUES (?, ?, ?, ?, ?, ?, ?, ?)");
    q.addBindValue(r.remoteId);
    q.addBindValue(r.itemId);
    q.addBindValue(r.title);
    q.addBindValue(r.artist);
    q.addBindValue(r.requestedAt);
    q.addBindValue(r.status);
    q.addBindValue(r.entryId);
    q.addBindValue(QDateTime::currentSecsSinceEpoch());
    if (!q.exec() || q.numRowsAffected() <= 0) return 0;
    return q.lastInsertId().toInt();
}

WebRequest Database::webRequestByRemote(int remoteId)
{
    QSqlQuery q;
    q.prepare(QStringLiteral("SELECT %1 FROM web_requests WHERE remote_id = ?").arg(kWebRequestColumns));
    q.addBindValue(remoteId);
    if (q.exec() && q.next()) return readWebRequest(q);
    return {};
}

QVector<WebRequest> Database::webRequests(const QStringList &statuses)
{
    QVector<WebRequest> out;
    QSqlQuery q;
    QString where;
    if (!statuses.isEmpty()) {
        QStringList quoted;
        for (const QString &s : statuses) quoted << QLatin1Char('\'') + QString(s).remove(QLatin1Char('\'')) + QLatin1Char('\'');
        where = QStringLiteral(" WHERE status IN (%1)").arg(quoted.join(QLatin1Char(',')));
    }
    if (!q.exec(QStringLiteral("SELECT %1 FROM web_requests%2 ORDER BY id").arg(kWebRequestColumns, where))) return out;
    while (q.next()) out << readWebRequest(q);
    return out;
}

void Database::setWebRequestStatus(int id, const QString &status, int entryId)
{
    QSqlQuery q;
    q.prepare(entryId >= 0 ? "UPDATE web_requests SET status = ?, updated_at = ?, entry_id = ? WHERE id = ?"
                           : "UPDATE web_requests SET status = ?, updated_at = ? WHERE id = ?");
    q.addBindValue(status);
    q.addBindValue(QDateTime::currentSecsSinceEpoch());
    if (entryId >= 0) q.addBindValue(entryId);
    q.addBindValue(id);
    q.exec();
}

bool Database::setSetting(const QString &key, const QString &value)
{
    QSqlQuery q;
    q.prepare("INSERT INTO settings (key, value) VALUES (?, ?) ON CONFLICT(key) DO UPDATE SET value = excluded.value");
    q.addBindValue(key);
    // A null QString NULL-ként kötődik, a value oszlop pedig NOT NULL: üres szövegként mentjük.
    q.addBindValue(value.isNull() ? QStringLiteral("") : value);
    return run(q);
}

QString Database::setting(const QString &key, const QString &fallback)
{
    QSqlQuery q;
    q.prepare("SELECT value FROM settings WHERE key = ?");
    q.addBindValue(key);
    return run(q) && q.next() ? q.value(0).toString() : fallback;
}

// ------------------------------------------------------------- kategóriák

QVector<Category> Database::categories()
{
    QVector<Category> out;
    QSqlQuery q("SELECT c.id, c.kind, c.name, COALESCE(c.color, ''), "
                "(SELECT COUNT(*) FROM items i WHERE i.category_id = c.id) + "
                "(SELECT COUNT(*) FROM saved_playlists s WHERE s.category_id = c.id) FROM categories c");
    while (q.next())
        out.push_back({q.value(0).toInt(), q.value(1).toString(), q.value(2).toString(), q.value(3).toString(),
                       q.value(4).toInt()});
    std::sort(out.begin(), out.end(), [](const Category &a, const Category &b) {
        return QString::localeAwareCompare(a.name, b.name) < 0;
    });
    return out;
}

QVector<Category> Database::itemCategories()
{
    QVector<Category> out;
    for (const Category &c : categories())
        if (c.kind != QLatin1String("playlist")) out.push_back(c);
    return out;
}

QVector<Category> Database::playlistCategories()
{
    QVector<Category> out;
    for (const Category &c : categories())
        if (c.kind == QLatin1String("playlist")) out.push_back(c);
    return out;
}

int Database::addCategory(const QString &name, const QString &kind, const QString &color, QString *err)
{
    QSqlQuery q;
    q.prepare("INSERT INTO categories (kind, name, color) VALUES (?, ?, ?)");
    q.addBindValue(kind);
    q.addBindValue(name.trimmed());
    q.addBindValue(color);
    if (!q.exec()) {
        if (err) *err = TR("Ilyen nevű kategória már van ebben a típusban.");
        return 0;
    }
    const int id = q.lastInsertId().toInt();
    emit categoriesChanged();
    return id;
}

bool Database::updateCategory(int id, const QString &name, const QString &kind, const QString &color, QString *err)
{
    QSqlQuery q;
    q.prepare("UPDATE categories SET kind = ?, name = ?, color = ? WHERE id = ?");
    q.addBindValue(kind);
    q.addBindValue(name.trimmed());
    q.addBindValue(color);
    q.addBindValue(id);
    if (!q.exec()) {
        if (err) *err = TR("Ilyen nevű kategória már van ebben a típusban.");
        return false;
    }
    emit categoriesChanged();
    emit itemsChanged();
    return true;
}

bool Database::deleteCategory(int id, QString *err)
{
    // Ha elemek további kategóriája volt, azok is változnak (a kapcsolat kaszkádolva törlődik): a hangtár újratöltődik.
    bool hadExtras = false;
    {
        QSqlQuery c;
        c.prepare("SELECT 1 FROM item_categories WHERE category_id = ? LIMIT 1");
        c.addBindValue(id);
        hadExtras = run(c) && c.next();
    }
    QSqlQuery q;
    q.prepare("DELETE FROM categories WHERE id = ?");
    q.addBindValue(id);
    if (!q.exec()) {
        if (err) *err = TR("A kategória nem törölhető, amíg vannak benne elemek vagy playlistek.");
        return false;
    }
    emit categoriesChanged();
    if (hadExtras) emit itemsChanged();
    return true;
}

// ---------------------------------------------------------------- hangtár

int Database::itemIdByPath(const QString &path)
{
    QSqlQuery q;
    q.prepare("SELECT id FROM items WHERE file_path = ?");
    q.addBindValue(path);
    return run(q) && q.next() ? q.value(0).toInt() : 0;
}

QHash<QString, int> Database::itemPathIds()
{
    QHash<QString, int> out;
    QSqlQuery q;
    q.setForwardOnly(true);
    if (!q.exec("SELECT id, file_path FROM items")) return out;
    while (q.next()) out.insert(q.value(1).toString(), q.value(0).toInt());
    return out;
}

int Database::addItem(const Item &item, QString *err)
{
    const QFileInfo fi(item.path);
    QSqlQuery q;
    q.prepare("INSERT INTO items (category_id, title, artist, file_path, file_size, file_mtime, duration_ms, bpm, music_key, genre) "
              "VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?)");
    q.addBindValue(item.categoryId);
    q.addBindValue(item.title);
    q.addBindValue(item.artist.isNull() ? QStringLiteral("") : item.artist);   // üres, de nem NULL
    q.addBindValue(item.path);
    q.addBindValue(fi.size());
    q.addBindValue(fi.lastModified().toSecsSinceEpoch());
    q.addBindValue(item.durationMs);
    q.addBindValue(item.bpm > 0 ? item.bpm : 0.0);
    q.addBindValue(item.musicKey >= 1 && item.musicKey <= 24 ? item.musicKey : 0);
    q.addBindValue(item.genre.trimmed().isEmpty() ? QStringLiteral("") : item.genre.trimmed());
    if (!q.exec()) {
        if (err) *err = q.lastError().text();
        return 0;
    }
    return q.lastInsertId().toInt();
}

QVector<Item> Database::items()
{
    qint64 changes = -2, version = -2;
    {
        QSqlQuery s;
        if (s.exec(QStringLiteral("SELECT total_changes()")) && s.next()) changes = s.value(0).toLongLong();
        if (s.exec(QStringLiteral("PRAGMA data_version")) && s.next()) version = s.value(0).toLongLong();
    }
    if (changes >= 0 && version >= 0 && changes == itemsCacheChanges_ && version == itemsCacheVersion_) return itemsCache_;
    QVector<Item> out;
    QSqlQuery q(kItemSelect);
    while (q.next()) {
        out.push_back(readItem(q));
        if ((out.size() & 4095) == 0) elog::startupKeepAlive();   // nagy hangtárnál az indítóképernyő életben marad
    }
    out.squeeze();
    {
        // További kategóriák (egy lekérdezéssel, nagy hangtárnál is gyors)
        QHash<int, QVector<int>> extra;
        QSqlQuery x(QStringLiteral("SELECT item_id, category_id FROM item_categories ORDER BY item_id, category_id"));
        while (x.next()) extra[x.value(0).toInt()] << x.value(1).toInt();
        if (!extra.isEmpty())
            for (Item &it : out)
                if (auto e = extra.constFind(it.id); e != extra.constEnd()) it.extraCategories = *e;
    }
    itemsCache_ = out;
    itemsCacheChanges_ = changes;
    itemsCacheVersion_ = version;
    return out;
}

void Database::dropItemsCache()
{
    itemsCache_ = QVector<Item>();
    itemsCacheChanges_ = -1;
    itemsCacheVersion_ = -1;
}

Item Database::item(int id)
{
    QSqlQuery q;
    q.prepare(QString::fromLatin1(kItemSelect) + "WHERE i.id = ?");
    q.addBindValue(id);
    Item it = run(q) && q.next() ? readItem(q) : Item{};
    if (it.id) {
        QSqlQuery x;
        x.prepare(QStringLiteral("SELECT category_id FROM item_categories WHERE item_id = ? ORDER BY category_id"));
        x.addBindValue(id);
        if (run(x))
            while (x.next()) it.extraCategories << x.value(0).toInt();
    }
    return it;
}

int Database::itemCount()
{
    QSqlQuery q("SELECT COUNT(*) FROM items");
    return q.next() ? q.value(0).toInt() : 0;
}

void Database::setItemsCategory(const QVector<int> &ids, int categoryId)
{
    beginBatch();
    QSqlQuery q, d;
    q.prepare("UPDATE items SET category_id = ? WHERE id = ?");
    d.prepare("DELETE FROM item_categories WHERE item_id = ? AND category_id = ?");   // a fő kategória nem lehet további is
    for (int id : ids) {
        q.bindValue(0, categoryId);
        q.bindValue(1, id);
        run(q);
        d.bindValue(0, id);
        d.bindValue(1, categoryId);
        run(d);
    }
    endBatch();
    emit categoriesChanged();
    emit itemsChanged();
}

void Database::addItemsToCategory(const QVector<int> &ids, int categoryId)
{
    if (categoryId <= 0) return;
    beginBatch();
    QSqlQuery q;
    // A fő kategóriájába nem kerül még egyszer.
    q.prepare("INSERT OR IGNORE INTO item_categories (item_id, category_id) "
              "SELECT id, ? FROM items WHERE id = ? AND category_id <> ?");
    for (int id : ids) {
        q.bindValue(0, categoryId);
        q.bindValue(1, id);
        q.bindValue(2, categoryId);
        run(q);
    }
    endBatch();
    emit categoriesChanged();
    emit itemsChanged();
}

void Database::removeItemsFromCategory(const QVector<int> &ids, int categoryId)
{
    beginBatch();
    QSqlQuery q;
    q.prepare("DELETE FROM item_categories WHERE item_id = ? AND category_id = ?");
    for (int id : ids) {
        q.bindValue(0, id);
        q.bindValue(1, categoryId);
        run(q);
    }
    endBatch();
    emit categoriesChanged();
    emit itemsChanged();
}

void Database::setItemExtraCategories(int id, const QVector<int> &categoryIds)
{
    beginBatch();
    QSqlQuery d;
    d.prepare("DELETE FROM item_categories WHERE item_id = ?");
    d.addBindValue(id);
    run(d);
    QSqlQuery q;
    q.prepare("INSERT OR IGNORE INTO item_categories (item_id, category_id) "
              "SELECT id, ? FROM items WHERE id = ? AND category_id <> ?");
    for (int c : categoryIds) {
        q.bindValue(0, c);
        q.bindValue(1, id);
        q.bindValue(2, c);
        run(q);
    }
    endBatch();
    emit categoriesChanged();
    emit itemsChanged();
}

QHash<int, int> Database::extraCategoryCounts()
{
    QHash<int, int> out;
    QSqlQuery q(QStringLiteral("SELECT category_id, COUNT(*) FROM item_categories GROUP BY category_id"));
    while (q.next()) out.insert(q.value(0).toInt(), q.value(1).toInt());
    return out;
}

bool Database::itemInPlaylist(int itemId)
{
    QSqlQuery q;
    q.prepare("SELECT 1 FROM playlist_entries WHERE item_id = ? LIMIT 1");
    q.addBindValue(itemId);
    return run(q) && q.next();
}

void Database::itemExtra(int id, QString *album, int *year)
{
    QSqlQuery q;
    q.prepare("SELECT album, COALESCE(year, 0) FROM items WHERE id = ?");
    q.addBindValue(id);
    if (run(q) && q.next()) {
        if (album) *album = q.value(0).toString();
        if (year) *year = q.value(1).toInt();
    }
}

void Database::updateItemDetails(int id, int categoryId, const QString &title, const QString &artist, const QString &album, int year)
{
    QSqlQuery q;
    q.prepare("UPDATE items SET category_id = ?, title = ?, artist = ?, album = ?, year = ? WHERE id = ?");
    q.addBindValue(categoryId);
    q.addBindValue(title.trimmed());
    q.addBindValue(artist.trimmed().isEmpty() ? QStringLiteral("") : artist.trimmed());
    q.addBindValue(album.trimmed().isEmpty() ? QStringLiteral("") : album.trimmed());
    q.addBindValue(year > 0 ? QVariant(year) : QVariant());
    q.addBindValue(id);
    run(q);
}

QVector<WatchedFile> Database::filesUnder(const QStringList &folders)
{
    QVector<WatchedFile> out;
    QStringList where;
    QVariantList binds;
    for (QString f : folders) {
        f = QDir::fromNativeSeparators(QDir::cleanPath(f));
        if (f.isEmpty()) continue;
        if (!f.endsWith(QLatin1Char('/'))) f += QLatin1Char('/');
#ifdef Q_OS_WIN
        where << QStringLiteral("lower(substr(file_path, 1, ?)) = ?");
        binds << int(f.size()) << f.toLower();
#else
        where << QStringLiteral("substr(file_path, 1, ?) = ?");
        binds << int(f.size()) << f;
#endif
    }
    if (where.isEmpty()) return out;
    QSqlQuery q;
    q.prepare(QStringLiteral("SELECT id, file_path, COALESCE(file_size, 0), COALESCE(file_mtime, 0), duration_ms FROM items WHERE ")
              + where.join(QStringLiteral(" OR ")));
    for (const QVariant &v : binds) q.addBindValue(v);
    if (!q.exec()) return out;
    while (q.next())
        out.push_back(WatchedFile{q.value(0).toInt(), q.value(1).toString(), q.value(2).toLongLong(), q.value(3).toLongLong(),
                                  q.value(4).toLongLong()});
    return out;
}

bool Database::refreshItemFile(int id, const QString &path, qint64 size, qint64 mtime, qint64 durationMs, qint64 oldDurationMs,
                               QString *err)
{
    const qint64 delta = durationMs - oldDurationMs;
    QSqlQuery q;
    q.prepare("UPDATE items SET file_path = ?, file_size = ?, file_mtime = ?, duration_ms = ?, "
              "cue_out_ms = CASE WHEN cue_out_ms IS NULL OR cue_out_ms <= 0 THEN cue_out_ms ELSE MAX(1, MIN(?, cue_out_ms + ?)) END, "
              "mix_out_ms = CASE WHEN mix_out_ms IS NULL OR mix_out_ms <= 0 THEN mix_out_ms ELSE MAX(1, MIN(?, mix_out_ms + ?)) END, "
              "auto_mix_out_ms = NULL, auto_intro_ms = NULL, analysis_ver = 0 WHERE id = ?");
    q.addBindValue(path);
    q.addBindValue(size);
    q.addBindValue(mtime);
    q.addBindValue(std::max<qint64>(0, durationMs));
    q.addBindValue(durationMs);
    q.addBindValue(delta);
    q.addBindValue(durationMs);
    q.addBindValue(delta);
    q.addBindValue(id);
    if (!q.exec()) {
        if (err) *err = q.lastError().text();
        return false;
    }
    QSqlQuery w;
    w.prepare("DELETE FROM waveforms WHERE item_id = ?");
    w.addBindValue(id);
    w.exec();
    return true;
}

bool Database::updateStream(int id, const QString &url, qint64 durationMs, QString *err)
{
    QSqlQuery q;
    q.prepare("UPDATE items SET file_path = ?, duration_ms = ?, mix_out_ms = NULL WHERE id = ?");
    q.addBindValue(url.trimmed());
    q.addBindValue(std::max<qint64>(0, durationMs));
    q.addBindValue(id);
    if (!q.exec()) {
        if (err) *err = q.lastError().text();
        return false;
    }
    return true;
}

void Database::setItemFlow(const QVector<int> &ids, int energy, double bpm, int dayparts)
{
    // energy / dayparts < 0, bpm < 0: az a mező nem változik.
    beginBatch();
    for (int id : ids) {
        QSqlQuery q;
        q.prepare("UPDATE items SET energy = CASE WHEN ? < 0 THEN energy ELSE ? END, "
                  "bpm = CASE WHEN ? < 0 THEN bpm ELSE ? END, "
                  "dayparts = CASE WHEN ? < 0 THEN dayparts ELSE ? END WHERE id = ?");
        const int e = std::min(energy, 5);
        q.addBindValue(e);
        q.addBindValue(e);
        q.addBindValue(bpm);
        q.addBindValue(bpm);
        q.addBindValue(dayparts);
        q.addBindValue(dayparts);
        q.addBindValue(id);
        run(q);
    }
    endBatch();
}

void Database::setItemMarkers(int id, qint64 cueInMs, qint64 introMs, qint64 outroMs)
{
    QSqlQuery q;
    q.prepare("UPDATE items SET cue_in_ms = ?, intro_ms = ?, mix_out_ms = ? WHERE id = ?");
    q.addBindValue(std::max<qint64>(0, cueInMs));
    q.addBindValue(introMs > 0 ? QVariant(introMs) : QVariant());
    q.addBindValue(outroMs > 0 ? QVariant(outroMs) : QVariant());
    q.addBindValue(id);
    run(q);
}

void Database::setItemEnds(int id, qint64 cueOutMs, qint64 mixInMs)
{
    if (remoteHook) remoteHook("setItemEnds", QJsonObject{{"item", id}, {"cueOut", cueOutMs}, {"mixIn", mixInMs}});
    QSqlQuery q;
    q.prepare("UPDATE items SET cue_out_ms = ?, mix_in_ms = ? WHERE id = ?");
    q.addBindValue(cueOutMs > 0 ? QVariant(cueOutMs) : QVariant());
    q.addBindValue(mixInMs > 0 ? QVariant(mixInMs) : QVariant());
    q.addBindValue(id);
    run(q);
}

void Database::setItemLastPlayed(int id, qint64 unixSecs)
{
    if (unixSecs <= 0) return;
    QSqlQuery q;
    q.prepare("UPDATE items SET last_played_at = MAX(COALESCE(last_played_at, 0), ?) WHERE id = ?");
    q.addBindValue(unixSecs);
    q.addBindValue(id);
    run(q);
}

bool Database::deleteItem(int id, QString *err)
{
    QSqlQuery q;
    q.prepare("DELETE FROM items WHERE id = ?");
    q.addBindValue(id);
    if (!q.exec()) {
        if (err) *err = TR("Az elem a playlistben szerepel, előbb onnan vedd ki.");
        return false;
    }
    return true;
}

void Database::setItemTitleArtist(int id, const QString &title, const QString &artist)
{
    QSqlQuery q;
    q.prepare("UPDATE items SET title = CASE WHEN ? <> '' THEN ? ELSE title END, artist = ? WHERE id = ?");
    q.addBindValue(title);
    q.addBindValue(title);
    q.addBindValue(artist);
    q.addBindValue(id);
    run(q);
}

int Database::mergeItems(int keepId, const QVector<int> &removeIds, QString *err)
{
    // Minden hivatkozás (playlistek, mentett playlistek, órasémák, cartwall, időzített események, adásnapló,
    // számkérések, hangalámondások) átkerül a megtartott elemre; a lejátszások száma összeadódik.
    QSqlDatabase db = QSqlDatabase::database();
    if (!db.transaction()) {
        if (err) *err = db.lastError().text().isEmpty() ? QStringLiteral("transaction") : db.lastError().text();
        return 0;
    }
    QSqlQuery q;
    int done = 0;
    QHash<int, int> merged;
    static const char *refs[][2] = {
        {"playlist_entries", "item_id"}, {"saved_playlist_items", "item_id"}, {"clock_slots", "item_id"},
        {"carts", "item_id"}, {"timed_events", "item_id"}, {"play_log", "item_id"}, {"web_requests", "item_id"},
        {"transitions", "vt_item_id"}};
    for (int id : removeIds) {
        if (id == keepId || id <= 0) continue;
        bool ok = true;
        for (const auto &r : refs) {
            q.prepare(QStringLiteral("UPDATE %1 SET %2 = ? WHERE %2 = ?").arg(QLatin1String(r[0]), QLatin1String(r[1])));
            q.addBindValue(keepId);
            q.addBindValue(id);
            ok = ok && run(q);
        }
        q.prepare("UPDATE items SET play_count = play_count + (SELECT play_count FROM items WHERE id = ?), "
                  "last_played_at = MAX(COALESCE(last_played_at, 0), COALESCE((SELECT last_played_at FROM items WHERE id = ?), 0)) "
                  "WHERE id = ?");
        q.addBindValue(id);
        q.addBindValue(id);
        q.addBindValue(keepId);
        ok = ok && run(q);
        q.prepare("UPDATE items SET last_played_at = NULL WHERE id = ? AND last_played_at = 0");
        q.addBindValue(keepId);
        ok = ok && run(q);
        q.prepare("DELETE FROM items WHERE id = ?");
        q.addBindValue(id);
        ok = ok && run(q);
        if (!ok) {
            db.rollback();
            if (err) *err = q.lastError().text();
            return 0;
        }
        merged.insert(id, keepId);
        ++done;
    }
    if (!db.commit()) {
        if (err) *err = db.lastError().text();
        db.rollback();
        return 0;
    }
    if (done) emit itemsMerged(merged);   // az itemsChanged a hívó dolga (sok csoportnál egyszer, a végén)
    return done;
}

void Database::setItemsEnabled(const QVector<int> &ids, bool enabled, const QString &reason)
{
    if (ids.isEmpty()) return;
    QSqlDatabase::database().transaction();
    QSqlQuery q;
    q.prepare("UPDATE items SET enabled = ?, disabled_reason = ?, disabled_at = ? WHERE id = ?");
    for (int id : ids) {
        q.addBindValue(enabled ? 1 : 0);
        q.addBindValue(enabled ? QVariant() : QVariant(reason));
        q.addBindValue(enabled ? QVariant() : QVariant(QDateTime::currentSecsSinceEpoch()));
        q.addBindValue(id);
        run(q);
    }
    QSqlDatabase::database().commit();
    emit itemsChanged();
}

void Database::setItemDuration(int id, qint64 ms)
{
    QSqlQuery q;
    q.prepare("UPDATE items SET duration_ms = ? WHERE id = ? AND duration_ms <> ?");
    q.addBindValue(ms);
    q.addBindValue(id);
    q.addBindValue(ms);
    run(q);
}

void Database::setItemAutoMix(int id, qint64 mixOutMs)
{
    QSqlQuery q;
    q.prepare("UPDATE items SET auto_mix_out_ms = ? WHERE id = ?");
    q.addBindValue(mixOutMs);
    q.addBindValue(id);
    run(q);
}

void Database::beginBatch() { if (!playlistMutation_) QSqlDatabase::database().transaction(); }
void Database::endBatch() { if (!playlistMutation_) QSqlDatabase::database().commit(); }

Database::PlaylistMutation::PlaylistMutation(Database &db, const QString &source, const QString &description,
                                             const QString &author)
    : db_(db), owner_(db.playlistMutation_), source_(source), description_(description), author_(author)
{
    if (owner_) return;
    owner_ = this;
    db_.playlistMutation_ = this;
    previousFailure_ = playlistSqlFailure;
    active_ = !previousFailure_ && QSqlDatabase::database().transaction();
    failed_ = !active_;
    playlistSqlFailure = &failed_;
}

Database::PlaylistMutation::~PlaylistMutation()
{
    if (owner_ != this || db_.playlistMutation_ != this) return;
    if (active_) QSqlDatabase::database().rollback();
    db_.playlistMutation_ = nullptr;
    playlistSqlFailure = previousFailure_;
}

bool Database::PlaylistMutation::ready() const { return !owner_->failed_; }

bool Database::PlaylistMutation::commit()
{
    if (owner_ != this) return ready();
    if (db_.playlistMutation_ != this) return !failed_;
    bool changed = false;
    for (auto it = before_.cbegin(); !failed_ && it != before_.cend(); ++it) {
        bool ok = false;
        const auto after = db_.playlistVersionRows(it.key(), &ok);
        if (!ok) {
            failed_ = true;
        } else if (after != it.value()) {
            changed = true;
            failed_ = !db_.recordPlaylistChange(it.key(), it.value(), after, source_, description_, author_, true);
        }
    }
    auto connection = QSqlDatabase::database();
    if (active_ && (failed_ || !connection.commit())) {
        connection.rollback();
        failed_ = true;
    }
    active_ = false;
    db_.playlistMutation_ = nullptr;
    playlistSqlFailure = previousFailure_;
    if (!failed_ && changed) ++db_.playlistMutationSequence_;
    if (!failed_ && itemsChanged_) emit db_.itemsChanged();
    return !failed_;
}

void Database::notifyItemsChanged()
{
    if (playlistMutation_) playlistMutation_->itemsChanged_ = true;
    else emit itemsChanged();
}

QString Database::playlistMutationStamp() const
{
    return playlistMutationSession_ + QLatin1Char(':') + QString::number(playlistMutationSequence_);
}

bool Database::trackPlaylistMutation(int playlist)
{
    if (!playlistMutation_) return true;
    auto &edit = *playlistMutation_;
    if (edit.failed_) return false;
    if (edit.before_.contains(playlist)) return true;
    bool ok = false;
    const auto rows = playlistVersionRows(playlist, &ok);
    if (ok && playlist > 0) {
        edit.before_.insert(playlist, rows);
        return true;
    }
    edit.failed_ = true;
    return false;
}

bool Database::trackEntryMutation(int entry)
{
    if (!playlistMutation_) return true;
    QSqlQuery q;
    q.prepare("SELECT playlist_id FROM playlist_entries WHERE id=?");
    q.addBindValue(entry);
    if (!run(q) || !q.next()) {
        playlistMutation_->failed_ = true;
        return false;
    }
    return trackPlaylistMutation(q.value(0).toInt());
}

// --------------------------------------------------------------- playlist

int Database::playlistFor(const QDate &date, int hour, int *key)
{
    if (key) *key = date.toString("yyyyMMdd").toInt() * 100 + hour;
    const QString d = date.toString(Qt::ISODate);
    QSqlQuery q;
    q.prepare("SELECT id FROM playlists WHERE air_date = ? AND hour = ?");
    q.addBindValue(d);
    q.addBindValue(hour);
    if (run(q) && q.next()) return q.value(0).toInt();
    q.prepare("INSERT INTO playlists (air_date, hour) VALUES (?, ?)");
    q.addBindValue(d);
    q.addBindValue(hour);
    run(q);
    return q.lastInsertId().toInt();
}

Entry Database::addEntry(int playlistId, int itemId, const QString &source, int fixedStartS, int groupId, const QString &groupName)
{
    Entry e;
    if (!trackPlaylistMutation(playlistId)) return e;
    QSqlQuery q;
    q.prepare("INSERT INTO playlist_entries (id, playlist_id, position, item_id, source, fixed_start_s, group_id, group_name) "
              "VALUES (MAX(COALESCE((SELECT MAX(id) FROM playlist_entries),0),"
              "COALESCE((SELECT MAX(entry_id) FROM as_played_context_v1),0),"
              "COALESCE((SELECT MAX(entry_id) FROM playlist_outcomes_v1),0))+1,"
              "?, (SELECT COALESCE(MAX(position), 0) + 1 FROM playlist_entries WHERE playlist_id = ?), ?, ?, ?, ?, ?)");
    q.addBindValue(playlistId);
    q.addBindValue(playlistId);
    q.addBindValue(itemId);
    q.addBindValue(source);
    q.addBindValue(fixedStartS >= 0 ? QVariant(fixedStartS) : QVariant());
    q.addBindValue(groupId > 0 ? QVariant(groupId) : QVariant());
    q.addBindValue(groupId > 0 ? QVariant(groupName) : QVariant());
    if (!run(q)) return e;
    e.id = q.lastInsertId().toInt();
    e.groupId = groupId;
    e.groupName = groupName;
    e.playlistId = playlistId;
    e.source = source;
    e.fixedStartS = fixedStartS;
    q.prepare("SELECT CAST(REPLACE(air_date, '-', '') AS INTEGER) * 100 + hour FROM playlists WHERE id = ?");
    q.addBindValue(playlistId);
    if (run(q) && q.next()) e.playlistKey = q.value(0).toInt();
    e.item = item(itemId);
    return e;
}

int Database::nextGroupId()
{
    // A blokk azonosítója csak a futó playlisten belül kell, hogy egyedi legyen; a beállítások között számoljuk.
    const int id = setting("last_group_id", "0").toInt() + 1;
    setSetting("last_group_id", QString::number(id));
    return id;
}

void Database::setEntryOverlay(int entryId, bool on, qint64 offsetMs, double duckDb)
{
    if (!trackEntryMutation(entryId)) return;
    QSqlQuery q;
    q.prepare("UPDATE playlist_entries SET overlay_offset_ms = ?, overlay_duck_db = ? WHERE id = ?");
    q.addBindValue(on ? QVariant(offsetMs) : QVariant());
    q.addBindValue(on ? duckDb : 0.0);
    q.addBindValue(entryId);
    run(q);
}

void Database::setEntryTrans(int entryId, const ClockTrans &t)
{
    if (!trackEntryMutation(entryId)) return;
    QSqlQuery q;
    q.prepare("UPDATE playlist_entries SET trans = ? WHERE id = ?");
    q.addBindValue(t.toString());
    q.addBindValue(entryId);
    run(q);
}

void Database::setEntryNote(int entryId, const QString &note)
{
    if (!trackEntryMutation(entryId)) return;
    QSqlQuery q;
    q.prepare("UPDATE playlist_entries SET note = ? WHERE id = ?");
    q.addBindValue(note.isNull() ? QStringLiteral("") : note);
    q.addBindValue(entryId);
    run(q);
}

void Database::setEntryGroup(int entryId, int groupId, const QString &groupName)
{
    if (!trackEntryMutation(entryId)) return;
    QSqlQuery q;
    q.prepare("UPDATE playlist_entries SET group_id = ?, group_name = ? WHERE id = ?");
    q.addBindValue(groupId > 0 ? QVariant(groupId) : QVariant());
    q.addBindValue(groupId > 0 ? QVariant(groupName) : QVariant());
    q.addBindValue(entryId);
    run(q);
}

// -------------------------------------------------------- időzített események

QVector<TimedEvent> Database::timedEvents()
{
    QVector<TimedEvent> out;
    QSqlQuery q("SELECT e.id, e.enabled, COALESCE(e.item_id, 0), COALESCE(e.saved_playlist_id, 0), e.action, e.time_s, "
                "COALESCE(e.on_date, ''), e.weekdays, COALESCE(e.last_fired_at, 0), COALESCE(i.title, p.name, '') "
                "FROM timed_events e LEFT JOIN items i ON i.id = e.item_id "
                "LEFT JOIN saved_playlists p ON p.id = e.saved_playlist_id ORDER BY e.time_s, e.id");
    while (q.next()) {
        TimedEvent e;
        e.id = q.value(0).toInt();
        e.enabled = q.value(1).toBool();
        e.itemId = q.value(2).toInt();
        e.playlistId = q.value(3).toInt();
        e.action = q.value(4).toString();
        e.timeS = q.value(5).toInt();
        e.date = QDate::fromString(q.value(6).toString(), Qt::ISODate);
        e.weekdays = q.value(7).toInt();
        e.lastFiredAt = q.value(8).toLongLong();
        e.label = q.value(9).toString();
        out.push_back(e);
    }
    return out;
}

int Database::saveTimedEvent(const TimedEvent &e)
{
    QSqlQuery q;
    if (e.id > 0)
        q.prepare("UPDATE timed_events SET enabled = ?, item_id = ?, saved_playlist_id = ?, action = ?, time_s = ?, "
                  "on_date = ?, weekdays = ?, last_fired_at = ? WHERE id = ?");
    else
        q.prepare("INSERT INTO timed_events (enabled, item_id, saved_playlist_id, action, time_s, on_date, weekdays, last_fired_at) "
                  "VALUES (?, ?, ?, ?, ?, ?, ?, ?)");
    q.addBindValue(e.enabled ? 1 : 0);
    q.addBindValue(e.itemId > 0 ? QVariant(e.itemId) : QVariant());
    q.addBindValue(e.itemId > 0 || e.playlistId <= 0 ? QVariant() : QVariant(e.playlistId));
    q.addBindValue(e.action);
    q.addBindValue(std::clamp(e.timeS, 0, 86399));
    q.addBindValue(e.date.isValid() ? QVariant(e.date.toString(Qt::ISODate)) : QVariant());
    q.addBindValue(e.weekdays);
    q.addBindValue(e.lastFiredAt > 0 ? QVariant(e.lastFiredAt) : QVariant());
    if (e.id > 0) q.addBindValue(e.id);
    if (!run(q)) return 0;
    const int id = e.id > 0 ? e.id : q.lastInsertId().toInt();
    emit timedEventsChanged();
    return id;
}

void Database::deleteTimedEvent(int id)
{
    QSqlQuery q;
    q.prepare("DELETE FROM timed_events WHERE id = ?");
    q.addBindValue(id);
    run(q);
    emit timedEventsChanged();
}

void Database::markEventFired(int id, qint64 occurrence, bool disable)
{
    QSqlQuery q;
    q.prepare(disable ? "UPDATE timed_events SET last_fired_at = ?, enabled = 0 WHERE id = ?"
                      : "UPDATE timed_events SET last_fired_at = ? WHERE id = ?");
    q.addBindValue(occurrence);
    q.addBindValue(id);
    run(q);
    emit timedEventsChanged();
}

QVector<Entry> Database::queueFixedEvent(const TimedEvent &event, const QDateTime &at,
                                         const QVector<int> &items, int groupId, const QString &label)
{
    if (items.isEmpty() || !at.isValid()) return {};
    PlaylistMutation mutation(*this, QStringLiteral("fixed-event"), TR("Fix esemény sorba állítása"));
    if (!mutation.ready()) return {};
    QSqlQuery q;
    q.prepare("UPDATE timed_events SET last_fired_at = ?, enabled = ? WHERE id = ? "
              "AND enabled = 1 AND COALESCE(last_fired_at, 0) < ?");
    q.addBindValue(at.toSecsSinceEpoch());
    q.addBindValue(event.date.isValid() ? 0 : 1);
    q.addBindValue(event.id);
    q.addBindValue(at.toSecsSinceEpoch());
    if (!run(q) || q.numRowsAffected() != 1) return {};

    const int playlist = playlistFor(at.date(), at.time().hour());
    const int offset = at.time().minute() * 60 + at.time().second();
    const int mode = event.action == QLatin1String("start") ? 2 : 1;
    QJsonObject timed = QJsonDocument::fromJson(setting("timed_entries", "{}").toUtf8()).object();
    QVector<Entry> added;
    for (const int itemId : items) {
        Entry entry = addEntry(playlist, itemId, QStringLiteral("manual"), added.isEmpty() ? offset : -1, groupId, label);
        if (!entry.id || !entry.item.id || !entry.playlistKey) return {};
        timed.insert(QString::number(entry.id), mode);
        added.push_back(std::move(entry));
    }
    q.prepare("INSERT INTO settings (key, value) VALUES ('timed_entries', ?) "
              "ON CONFLICT(key) DO UPDATE SET value = excluded.value");
    q.addBindValue(QString::fromUtf8(QJsonDocument(timed).toJson(QJsonDocument::Compact)));
    if (!run(q) || !mutation.commit()) return {};
    emit timedEventsChanged();
    return added;
}

// ---------------------------------------------------------------- cartwall

QVector<Cartwall> Database::cartwalls()
{
    QVector<Cartwall> out;
    QSqlQuery q("SELECT id, name, COALESCE(color, ''), cols, rows FROM cartwalls ORDER BY position, id");
    while (q.next())
        out.push_back({q.value(0).toInt(), q.value(1).toString(), q.value(2).toString(), std::clamp(q.value(3).toInt(), 1, 8),
                       std::clamp(q.value(4).toInt(), 1, 8)});
    return out;
}

int Database::addCartwall(const QString &name, const QString &color)
{
    QSqlQuery q;
    q.prepare("INSERT INTO cartwalls (name, color, position) VALUES (?, ?, (SELECT COALESCE(MAX(position), 0) + 1 FROM cartwalls))");
    q.addBindValue(name.trimmed());
    q.addBindValue(color);
    return run(q) ? q.lastInsertId().toInt() : 0;
}

void Database::updateCartwall(int id, const QString &name, const QString &color)
{
    QSqlQuery q;
    q.prepare("UPDATE cartwalls SET name = ?, color = ? WHERE id = ?");
    q.addBindValue(name.trimmed());
    q.addBindValue(color);
    q.addBindValue(id);
    run(q);
}

void Database::setCartwallGrid(int id, int cols, int rows)
{
    QSqlQuery q;
    q.prepare("UPDATE cartwalls SET cols = ?, rows = ? WHERE id = ?");
    q.addBindValue(std::clamp(cols, 1, 8));
    q.addBindValue(std::clamp(rows, 1, 8));
    q.addBindValue(id);
    run(q);
}

void Database::deleteCartwall(int id)
{
    QSqlQuery q;
    q.prepare("DELETE FROM cartwalls WHERE id = ?");
    q.addBindValue(id);
    run(q);
}

QVector<Cart> Database::carts(int wallId)
{
    QVector<Cart> out;
    QSqlQuery q;
    // Hangtárelemnél az útvonal és a hossz mindig a hangtárból jön; a felirat felülírható.
    q.prepare("SELECT c.slot, COALESCE(c.item_id, 0), COALESCE(i.file_path, c.file_path, ''), "
              "CASE WHEN c.label <> '' THEN c.label ELSE COALESCE(i.title, '') END, "
              "COALESCE(i.duration_ms, c.duration_ms), c.color, c.span_w, c.span_h "
              "FROM carts c LEFT JOIN items i ON i.id = c.item_id WHERE c.wall_id = ? ORDER BY c.slot");
    q.addBindValue(wallId);
    if (run(q))
        while (q.next()) {
            Cart c;
            c.slot = q.value(0).toInt();
            c.itemId = q.value(1).toInt();
            c.path = q.value(2).toString();
            c.label = q.value(3).toString();
            c.durationMs = q.value(4).toLongLong();
            c.color = q.value(5).toString();
            c.spanW = std::clamp(q.value(6).toInt(), 1, 2);
            c.spanH = std::clamp(q.value(7).toInt(), 1, 2);
            out.push_back(c);
        }
    return out;
}

void Database::setCart(int wallId, const Cart &cart)
{
    QSqlQuery q;
    q.prepare("INSERT INTO carts (wall_id, slot, item_id, file_path, label, duration_ms, color, span_w, span_h) "
              "VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?) "
              "ON CONFLICT(wall_id, slot) DO UPDATE SET item_id = excluded.item_id, file_path = excluded.file_path, "
              "label = excluded.label, duration_ms = excluded.duration_ms, color = excluded.color, "
              "span_w = excluded.span_w, span_h = excluded.span_h");
    q.addBindValue(wallId);
    q.addBindValue(cart.slot);
    q.addBindValue(cart.itemId > 0 ? QVariant(cart.itemId) : QVariant());
    q.addBindValue(cart.itemId > 0 ? QVariant() : QVariant(cart.path));
    q.addBindValue(cart.label.isEmpty() ? QStringLiteral("") : cart.label);   // üres, de nem NULL
    q.addBindValue(cart.durationMs);
    q.addBindValue(cart.color.isEmpty() ? QStringLiteral("") : cart.color);
    q.addBindValue(std::clamp(cart.spanW, 1, 2));
    q.addBindValue(std::clamp(cart.spanH, 1, 2));
    run(q);
}

void Database::clearCart(int wallId, int slot)
{
    QSqlQuery q;
    q.prepare("DELETE FROM carts WHERE wall_id = ? AND slot = ?");
    q.addBindValue(wallId);
    q.addBindValue(slot);
    run(q);
}

// ------------------------------------------------------ mentett playlistek

QVector<SavedPlaylist> Database::savedPlaylists()
{
    QVector<SavedPlaylist> out;
    QSqlQuery q("SELECT s.id, s.category_id, s.name, c.name, COALESCE(c.color, ''), "
                "(SELECT COUNT(*) FROM saved_playlist_items x WHERE x.playlist_id = s.id), "
                "(SELECT COALESCE(SUM(i.duration_ms), 0) FROM saved_playlist_items x JOIN items i ON i.id = x.item_id "
                " WHERE x.playlist_id = s.id) "
                "FROM saved_playlists s JOIN categories c ON c.id = s.category_id");
    while (q.next()) {
        SavedPlaylist p;
        p.id = q.value(0).toInt();
        p.categoryId = q.value(1).toInt();
        p.name = q.value(2).toString();
        p.categoryName = q.value(3).toString();
        p.color = q.value(4).toString();
        p.count = q.value(5).toInt();
        p.durationMs = q.value(6).toLongLong();
        out.push_back(p);
    }
    std::sort(out.begin(), out.end(), [](const SavedPlaylist &a, const SavedPlaylist &b) {
        const int c = QString::localeAwareCompare(a.categoryName, b.categoryName);
        return c != 0 ? c < 0 : QString::localeAwareCompare(a.name, b.name) < 0;
    });
    return out;
}

QVector<Item> Database::savedPlaylistItems(int playlistId)
{
    QVector<Item> out;
    QSqlQuery q;
    q.prepare(QStringLiteral("SELECT " ETER_ITEM_COLS " FROM saved_playlist_items x JOIN items i ON i.id = x.item_id "
                             "JOIN categories c ON c.id = i.category_id WHERE x.playlist_id = ? ORDER BY x.position"));
    q.addBindValue(playlistId);
    if (run(q))
        while (q.next()) out.push_back(readItem(q, 0));
    return out;
}

int Database::saveSavedPlaylist(int id, int categoryId, const QString &name, const QVector<int> &itemIds, QString *err)
{
    QSqlQuery q;
    q.exec("BEGIN");
    if (id > 0) {
        q.prepare("UPDATE saved_playlists SET category_id = ?, name = ?, updated_at = unixepoch() WHERE id = ?");
        q.addBindValue(categoryId);
        q.addBindValue(name.trimmed());
        q.addBindValue(id);
    } else {
        q.prepare("INSERT INTO saved_playlists (category_id, name) VALUES (?, ?)");
        q.addBindValue(categoryId);
        q.addBindValue(name.trimmed());
    }
    if (!q.exec()) {
        q.exec("ROLLBACK");
        if (err) *err = TR("Ilyen nevű playlist már van ebben a kategóriában.");
        return 0;
    }
    if (id <= 0) id = q.lastInsertId().toInt();
    q.prepare("DELETE FROM saved_playlist_items WHERE playlist_id = ?");
    q.addBindValue(id);
    run(q);
    int pos = 0;
    for (int itemId : itemIds) {
        q.prepare("INSERT INTO saved_playlist_items (playlist_id, position, item_id) VALUES (?, ?, ?)");
        q.addBindValue(id);
        q.addBindValue(++pos);
        q.addBindValue(itemId);
        run(q);
    }
    q.exec("COMMIT");
    emit savedPlaylistsChanged();
    emit categoriesChanged();
    return id;
}

void Database::deleteSavedPlaylist(int id)
{
    QSqlQuery q;
    q.prepare("DELETE FROM saved_playlists WHERE id = ?");
    q.addBindValue(id);
    run(q);
    emit savedPlaylistsChanged();
    emit categoriesChanged();
}

bool Database::playlistGenerated(int playlistId)
{
    QSqlQuery q;
    q.prepare("SELECT generated_at IS NOT NULL FROM playlists WHERE id = ?");
    q.addBindValue(playlistId);
    return run(q) && q.next() && q.value(0).toBool();
}

int Database::playlistEntryCount(int playlistId)
{
    QSqlQuery q;
    q.prepare("SELECT COUNT(*) FROM playlist_entries WHERE playlist_id = ?");
    q.addBindValue(playlistId);
    return run(q) && q.next() ? q.value(0).toInt() : 0;
}

void Database::markGenerated(int playlistId, int clockId)
{
    QSqlQuery q;
    q.prepare("UPDATE playlists SET generated_at = unixepoch(), clock_id = ? WHERE id = ?");
    q.addBindValue(clockId);
    q.addBindValue(playlistId);
    run(q);
}

static const char *kKeyExpr = "(CAST(REPLACE(air_date, '-', '') AS INTEGER) * 100 + hour)";

bool Database::replaceablePlaylist(int playlist)
{
    if (playlistReplacementLocked && playlistReplacementLocked(playlist)) return false;
    if (!setting(QStringLiteral("playlist_repair_parking_v1/%1").arg(playlist)).isEmpty()) return false;
    const QString protectedIds = QLatin1Char(',') + setting("schedule_protected_items") + QLatin1Char(',');
    QSqlQuery q;
    q.prepare("SELECT 1 FROM playlist_entries WHERE playlist_id=? AND "
              "(status='playing' OR (source='scheduler' AND (parked<>0 OR instr(?,',' || item_id || ',')<>0))) LIMIT 1");
    q.addBindValue(playlist);
    q.addBindValue(protectedIds);
    return run(q) && !q.next();
}

bool Database::deleteSchedulerEntriesAt(int key)
{
    const int playlist = existingPlaylistForHour(key);
    if (!playlist) return true;
    if (!replaceablePlaylist(playlist) || !trackPlaylistMutation(playlist)) return false;
    QSqlQuery q;
    q.prepare("DELETE FROM playlist_entries WHERE source='scheduler' AND status='pending' AND playlist_id=?");
    q.addBindValue(playlist);
    if (!run(q)) return false;
    q.prepare("UPDATE playlists SET generated_at=NULL WHERE id=?");
    q.addBindValue(playlist);
    return run(q);
}

void Database::purgeSchedulerEntriesBefore(int beforeKey, const QSet<int> &retained)
{
    QSqlDatabase connection = QSqlDatabase::database();
    if (!connection.transaction()) return;
    QSqlQuery q(connection);
    const QString protectedIds = QLatin1Char(',') + setting("schedule_protected_items") + QLatin1Char(',');
    QStringList retainedIds;
    for (int id : retained) retainedIds << QString::number(id);
    const QString deferred = QLatin1Char(',') + retainedIds.join(QLatin1Char(',')) + QLatin1Char(',');
    // Az elmúlt, adásba nem ment reklámsorok az ütemezett riporthoz megmaradnak („missed”).
    q.prepare(QStringLiteral("INSERT INTO ad_schedule_hist (campaign_id, item_id, air_date, hour, block, status) "
                             "SELECT a.campaign_id, pe.item_id, p.air_date, p.hour, COALESCE(pe.group_name, ''), 'missed' FROM playlist_entries pe "
                             "JOIN playlists p ON p.id = pe.playlist_id JOIN ad_entries a ON a.entry_id = pe.id "
                             "WHERE pe.source = 'scheduler' AND pe.status = 'pending' AND (CAST(REPLACE(p.air_date, '-', '') AS INTEGER) * 100 + p.hour) < ? "
                             "AND pe.parked = 0 AND instr(?, ',' || pe.id || ',') = 0 AND instr(?, ',' || pe.item_id || ',') = 0"));
    q.addBindValue(beforeKey);
    q.addBindValue(deferred);
    q.addBindValue(protectedIds);
    if (!run(q)) {
        connection.rollback();
        return;
    }
    q.prepare("INSERT OR IGNORE INTO playlist_outcomes_v1(playlist_id,entry_id,item_id,civil_date,civil_hour,"
              "fixed_offset,kind,title,observed_at) "
              "SELECT p.id,e.id,e.item_id,p.air_date,p.hour,e.fixed_start_s,'missed',i.title,unixepoch() "
              "FROM playlist_entries e JOIN playlists p ON p.id=e.playlist_id JOIN items i ON i.id=e.item_id "
              "WHERE e.source='scheduler' AND e.status='pending' AND (CAST(REPLACE(p.air_date,'-','') AS INTEGER)*100+p.hour) < ? "
              "AND e.parked=0 AND instr(?, ',' || e.id || ',')=0 AND instr(?, ',' || e.item_id || ',')=0");
    q.addBindValue(beforeKey);
    q.addBindValue(deferred);
    q.addBindValue(protectedIds);
    if (!run(q)) {
        connection.rollback();
        return;
    }
    q.prepare(QStringLiteral("DELETE FROM playlist_entries WHERE source = 'scheduler' AND status = 'pending' "
                             "AND playlist_id IN (SELECT id FROM playlists WHERE %1 < ?) "
                             "AND parked = 0 AND instr(?, ',' || id || ',') = 0 AND instr(?, ',' || item_id || ',') = 0").arg(kKeyExpr));
    q.addBindValue(beforeKey);
    q.addBindValue(deferred);
    q.addBindValue(protectedIds);
    if (!run(q) || !connection.commit()) connection.rollback();
}

void Database::setEntryStatus(int entryId, const QString &status)
{
    if (status == QLatin1String("skipped") && !trackEntryMutation(entryId)) return;
    QSqlQuery q;
    q.prepare("UPDATE playlist_entries SET status = ? WHERE id = ?");
    q.addBindValue(status);
    q.addBindValue(entryId);
    run(q);
}

void Database::setEntryParked(int entryId, bool parked)
{
    if (!trackEntryMutation(entryId)) return;
    QSqlQuery q;
    q.prepare("UPDATE playlist_entries SET parked = ? WHERE id = ?");
    q.addBindValue(parked ? 1 : 0);
    q.addBindValue(entryId);
    run(q);
}

void Database::deleteEntry(int entryId)
{
    if (!trackEntryMutation(entryId)) return;
    QSqlQuery q;
    q.prepare("DELETE FROM playlist_entries WHERE id = ?");
    q.addBindValue(entryId);
    run(q);
}

int Database::openEntriesForItem(int itemId)
{
    QSqlQuery q;
    q.prepare("SELECT COUNT(*) FROM playlist_entries WHERE item_id = ? AND status IN ('pending','playing')");
    q.addBindValue(itemId);
    return q.exec() && q.next() ? q.value(0).toInt() : 0;
}

void Database::deleteDoneEntriesForItem(int itemId)
{
    QSqlQuery q;
    q.prepare("DELETE FROM playlist_entries WHERE item_id = ? AND status IN ('played','skipped')");
    q.addBindValue(itemId);
    run(q);
}

void Database::saveOrder(const QVector<QPair<int, int>> &rows)
{
    // Csak a ténylegesen elmozdult sorok íródnak (egy nagy listában korábban minden változásnál minden sor, kétszer:
    // lassú lemezen, és bekapcsolt SQL-szinkronnál a szinkronnaplóba is, ez pillanatnyi megakadást okozott).
    // Két menetben, hogy az (óra, pozíció) egyediség közben se sérüljön.
    QHash<int, QPair<int, int>> cur;           // azonosító → (óra, pozíció) az adatbázisban
    {
        QSet<int> pls;
        for (const auto &r : rows) pls.insert(r.second);
        QStringList in;
        for (int p : std::as_const(pls)) in << QString::number(p);
        QSqlQuery s;
        if (in.isEmpty()) return;
        s.prepare(QStringLiteral("SELECT id, playlist_id, position FROM playlist_entries WHERE playlist_id IN (%1)")
                        .arg(in.join(QLatin1Char(','))));
        if (!run(s)) return;
        while (s.next()) cur.insert(s.value(0).toInt(), {s.value(1).toInt(), s.value(2).toInt()});
    }
    QVector<std::array<int, 3>> moved;         // azonosító, óra, új pozíció
    QHash<int, int> counter;
    for (const auto &r : rows) {
        const int pos = ++counter[r.second];
        const auto it = cur.constFind(r.first);
        if (it == cur.constEnd() || it->first != r.second || it->second != pos) moved.push_back({r.first, r.second, pos});
    }
    if (moved.isEmpty()) return;
    for (const auto &m : moved)
        if (!trackPlaylistMutation(m[1]) || !trackEntryMutation(m[0])) return;
    beginBatch();
    QSqlQuery q;
    q.prepare("UPDATE playlist_entries SET playlist_id = ?, position = ? WHERE id = ?");
    for (int pass = 0; pass < 2; ++pass)
        for (const auto &m : std::as_const(moved)) {
            q.bindValue(0, m[1]);
            q.bindValue(1, pass == 0 ? -m[0] : m[2]);     // átmenetileg −azonosító: biztosan egyedi
            q.bindValue(2, m[0]);
            run(q);
        }
    endBatch();
}

QVector<Entry> Database::pendingEntries()
{
    QVector<Entry> out;
    QSqlQuery q(QStringLiteral(
        "SELECT e.id, e.playlist_id, CAST(REPLACE(p.air_date, '-', '') AS INTEGER) * 100 + p.hour, "
        ETER_ITEM_COLS ", e.source, COALESCE(e.fixed_start_s, -1), COALESCE(e.group_id, 0), COALESCE(e.group_name, ''), "
        "e.overlay_offset_ms, e.overlay_duck_db, e.note, e.trans, e.parked "
        "FROM playlist_entries e JOIN playlists p ON p.id = e.playlist_id "
        "JOIN items i ON i.id = e.item_id JOIN categories c ON c.id = i.category_id "
        "WHERE e.status = 'pending' ORDER BY p.air_date, p.hour, e.position"));
    while (q.next()) {
        Entry e;
        e.id = q.value(0).toInt();
        e.playlistId = q.value(1).toInt();
        e.playlistKey = q.value(2).toInt();
        e.item = readItem(q, 3);
        e.source = q.value(3 + kItemColumns).toString();
        e.fixedStartS = q.value(4 + kItemColumns).toInt();
        e.groupId = q.value(5 + kItemColumns).toInt();
        e.groupName = q.value(6 + kItemColumns).toString();
        e.overlay = !q.value(7 + kItemColumns).isNull();
        e.overlayOffsetMs = q.value(7 + kItemColumns).toLongLong();
        e.overlayDuckDb = q.value(8 + kItemColumns).toDouble();
        e.note = q.value(9 + kItemColumns).toString();
        e.trans = ClockTrans::fromString(q.value(10 + kItemColumns).toString());
        e.parked = q.value(11 + kItemColumns).toInt() != 0;
        out.push_back(e);
    }
    return out;
}

// ------------------------------------------------------------- adásnapló

int Database::logStart(const Item &item, int entryId, int player, const QString &mode)
{
    const qint64 now = QDateTime::currentSecsSinceEpoch();
    QSqlQuery q;
    q.prepare("INSERT INTO play_log (started_at, item_id, entry_id, kind, title, artist, player, mode) "
              "VALUES (?, ?, ?, ?, ?, ?, ?, ?)");
    q.addBindValue(now);
    q.addBindValue(item.id);
    q.addBindValue(entryId > 0 ? QVariant(entryId) : QVariant());
    q.addBindValue(item.kind);
    q.addBindValue(item.title);
    q.addBindValue(item.artist);
    q.addBindValue(player);
    q.addBindValue(mode);
    if (!run(q)) return 0;
    const int id = q.lastInsertId().toInt();
    if (entryId > 0) {
        // Reklámsor: az adásigazoláshoz és a kampány teljesüléséhez.
        QSqlQuery a;
        a.prepare("INSERT INTO ad_plays (campaign_id, item_id, aired_at) SELECT campaign_id, ?, ? FROM ad_entries WHERE entry_id = ?");
        a.addBindValue(item.id);
        a.addBindValue(now);
        a.addBindValue(entryId);
        run(a);
    }
    q.prepare("UPDATE items SET last_played_at = ?, play_count = play_count + 1 WHERE id = ?");
    q.addBindValue(now);
    q.addBindValue(item.id);
    run(q);
    // Nem itemsChanged: az a teljes hangtárat újratöltetné (nagy hangtárnál minden elem indulásakor másodpercekre
    // megállítva a felületet, és vele a mix pontokat). A lejátszás csak a „Legutóbb adásban” adatot érinti.
    emit itemPlayed(item.id, now);
    return id;
}

// A Mikrofon (ON AIR) gomb bekapcsolása az adásnaplóban (elem nélkül; a kikapcsolás a logEnd).
int Database::logMic(const QString &title, const QString &mode)
{
    QSqlQuery q;
    q.prepare("INSERT INTO play_log (started_at, item_id, entry_id, kind, title, artist, player, mode) "
              "VALUES (?, NULL, NULL, 'mic', ?, '', 1, ?)");
    q.addBindValue(QDateTime::currentSecsSinceEpoch());
    q.addBindValue(title);
    q.addBindValue(mode);
    if (!run(q)) return 0;
    return q.lastInsertId().toInt();
}

void Database::logEnd(int logId, const QString &reason)
{
    if (logId <= 0) return;
    QSqlQuery q;
    q.prepare("UPDATE play_log SET ended_at = ?, end_reason = ? WHERE id = ?");
    q.addBindValue(QDateTime::currentSecsSinceEpoch());
    q.addBindValue(reason);
    q.addBindValue(logId);
    run(q);
}

QVector<LogRow> Database::log(int limit)
{
    QVector<LogRow> out;
    QSqlQuery q;
    q.prepare("SELECT started_at, COALESCE(ended_at, 0), kind, title, artist, mode, COALESCE(end_reason, ''), player, "
              "COALESCE(item_id, 0) FROM play_log ORDER BY started_at DESC, id DESC LIMIT ?");
    q.addBindValue(limit);
    if (!run(q)) return out;
    while (q.next()) {
        LogRow r;
        r.startedAt = q.value(0).toLongLong();
        r.endedAt = q.value(1).toLongLong();
        r.kind = q.value(2).toString();
        r.title = q.value(3).toString();
        r.artist = q.value(4).toString();
        r.mode = q.value(5).toString();
        r.endReason = q.value(6).toString();
        r.player = q.value(7).toInt();
        r.itemId = q.value(8).toInt();
        out.push_back(r);
    }
    return out;
}

QVector<Database::TopRow> Database::topPlayed(qint64 since, int limit)
{
    QVector<TopRow> out;
    QSqlQuery q;
    q.prepare("SELECT l.item_id, i.title, i.artist, COUNT(*) AS c FROM play_log l JOIN items i ON i.id = l.item_id "
              "WHERE l.started_at >= ? AND (l.kind = 'music' OR l.kind = '') "
              "GROUP BY l.item_id ORDER BY c DESC, MAX(l.started_at) DESC LIMIT ?");
    q.addBindValue(since);
    q.addBindValue(limit);
    if (!run(q)) return out;
    while (q.next()) out.push_back({q.value(0).toInt(), q.value(1).toString(), q.value(2).toString(), q.value(3).toInt()});
    return out;
}

// ---------------------------------------------------------------- ütemező

static qint64 gClockOffsetMs = 0;
QDateTime eter::now() { return QDateTime::currentDateTime().addMSecs(gClockOffsetMs); }
void eter::setClockOffsetMs(qint64 ms) { gClockOffsetMs = ms; }

QVector<Clock> Database::clocks()
{
    QVector<Clock> out;
    QSqlQuery q("SELECT id, name, COALESCE(color, '') FROM clocks");
    while (q.next()) out.push_back({q.value(0).toInt(), q.value(1).toString(), q.value(2).toString()});
    std::sort(out.begin(), out.end(), [](const Clock &a, const Clock &b) {
        return QString::localeAwareCompare(a.name, b.name) < 0;
    });
    return out;
}

int Database::addClock(const QString &name, const QString &color, QString *err)
{
    QSqlQuery q;
    q.prepare("INSERT INTO clocks (name, color) VALUES (?, ?)");
    q.addBindValue(name.trimmed());
    q.addBindValue(color);
    if (!q.exec()) {
        if (err) *err = TR("Ilyen nevű óraséma már van.");
        return 0;
    }
    const int id = q.lastInsertId().toInt();
    emit clocksChanged();
    return id;
}

bool Database::updateClock(int id, const QString &name, const QString &color, QString *err)
{
    QSqlQuery q;
    q.prepare("UPDATE clocks SET name = ?, color = ? WHERE id = ?");
    q.addBindValue(name.trimmed());
    q.addBindValue(color);
    q.addBindValue(id);
    if (!q.exec()) {
        if (err) *err = TR("Ilyen nevű óraséma már van.");
        return false;
    }
    emit clocksChanged();
    return true;
}

void Database::deleteClock(int id)
{
    QSqlQuery q;
    for (const char *sql : {"DELETE FROM week_grid WHERE clock_id = ?", "DELETE FROM grid_overrides WHERE clock_id = ?",
                            "DELETE FROM clocks WHERE id = ?"}) {
        q.prepare(sql);
        q.addBindValue(id);
        run(q);
    }
    emit clocksChanged();
}

int Database::duplicateClock(int id, const QString &newName)
{
    QString color;
    for (const Clock &c : clocks())
        if (c.id == id) color = c.color;
    const int copy = addClock(newName, color);
    if (!copy) return 0;
    for (ClockSlot s : clockSlots(id)) {
        s.clockId = copy;
        addSlot(s);
    }
    QVector<ClockInject> rules = clockInjects(id);
    if (!rules.isEmpty()) setClockInjects(copy, rules);
    emit clocksChanged();
    return copy;
}

QVector<ClockSlot> Database::clockSlots(int clockId)
{
    QVector<ClockSlot> out;
    QSqlQuery q;
    q.prepare("SELECT s.id, s.position, s.slot_type, COALESCE(s.category_id, 0), COALESCE(s.item_id, 0), s.item_count, "
              "COALESCE(s.fixed_offset_s, -1), c.name, c.kind, c.color, i.title, i.artist, ic.kind, ic.color, s.energy_min, s.energy_max, s.up_to_fit, "
              "s.note_text, COALESCE(s.sweeper_category_id, 0), s.sweeper_duck_db, s.trans, s.backtime "
              "FROM clock_slots s LEFT JOIN categories c ON c.id = s.category_id "
              "LEFT JOIN items i ON i.id = s.item_id LEFT JOIN categories ic ON ic.id = i.category_id "
              "WHERE s.clock_id = ? ORDER BY s.position");
    q.addBindValue(clockId);
    if (!run(q)) return out;
    while (q.next()) {
        ClockSlot s;
        s.id = q.value(0).toInt();
        s.clockId = clockId;
        s.position = q.value(1).toInt();
        s.type = q.value(2).toString();
        s.categoryId = q.value(3).toInt();
        s.itemId = q.value(4).toInt();
        s.count = q.value(5).toInt();
        s.fixedOffsetS = q.value(6).toInt();
        s.energyMin = q.value(14).toInt();
        s.energyMax = q.value(15).toInt();
        s.upToFit = q.value(16).toInt() != 0;
        s.note = q.value(17).toString();
        s.sweeperCategoryId = q.value(18).toInt();
        s.sweeperDuckDb = q.value(19).toDouble();
        s.trans = ClockTrans::fromString(q.value(20).toString());
        s.backtime = q.value(21).toInt() != 0;
        s.weights = slotWeights(s.id);
        if (s.type == "note") {
            s.label = s.note;
            s.kind = QStringLiteral("note");
        } else if (s.type == "ads") {
            s.label = TR("Reklámblokk");
            s.kind = QStringLiteral("ad");
            s.color = QStringLiteral("#f5a524");
        } else if (s.type == "item") {
            const QString artist = q.value(11).toString();
            s.label = q.value(10).toString() + (artist.isEmpty() ? QString() : QStringLiteral(" – ") + artist);
            s.kind = q.value(12).toString();
            s.color = q.value(13).toString();
        } else {
            s.label = q.value(7).toString();
            s.kind = q.value(8).toString();
            s.color = q.value(9).toString();
        }
        out.push_back(s);
    }
    return out;
}

int Database::addSlot(const ClockSlot &slot)
{
    QSqlQuery q;
    q.prepare("INSERT INTO clock_slots (clock_id, position, slot_type, category_id, item_id, item_count, fixed_offset_s, energy_min, energy_max, up_to_fit, "
              "note_text, sweeper_category_id, sweeper_duck_db, trans, backtime) "
              "VALUES (?, (SELECT COALESCE(MAX(position), 0) + 1 FROM clock_slots WHERE clock_id = ?), ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?)");
    q.addBindValue(slot.clockId);
    q.addBindValue(slot.clockId);
    q.addBindValue(slot.type);
    q.addBindValue(slot.type != "item" && slot.categoryId ? QVariant(slot.categoryId) : QVariant());
    q.addBindValue(slot.type == "item" && slot.itemId ? QVariant(slot.itemId) : QVariant());
    q.addBindValue(std::max(1, slot.count));
    q.addBindValue(slot.fixedOffsetS >= 0 ? QVariant(slot.fixedOffsetS) : QVariant());
    q.addBindValue(std::clamp(slot.energyMin, 0, 5));
    q.addBindValue(std::clamp(slot.energyMax, 0, 5));
    q.addBindValue(slot.upToFit ? 1 : 0);
    q.addBindValue(slot.type == "note" ? (slot.note.isNull() ? QStringLiteral("") : slot.note) : QStringLiteral(""));
    q.addBindValue(slot.sweeperCategoryId > 0 ? QVariant(slot.sweeperCategoryId) : QVariant());
    q.addBindValue(std::clamp(slot.sweeperDuckDb, -30.0, 0.0));
    q.addBindValue(slot.type == "note" ? QString("") : slot.trans.toString());
    q.addBindValue(slot.type == "ads" && slot.backtime ? 1 : 0);
    if (!run(q)) return 0;
    const int id = q.lastInsertId().toInt();
    if (id && !slot.weights.isEmpty()) setSlotWeights(id, slot.weights);
    return id;
}

QVector<QPair<int, int>> Database::slotWeights(int slotId)
{
    QVector<QPair<int, int>> out;
    QSqlQuery q;
    q.prepare("SELECT category_id, percent FROM clock_slot_weights WHERE slot_id = ? ORDER BY position, category_id");
    q.addBindValue(slotId);
    if (run(q))
        while (q.next()) out.push_back({q.value(0).toInt(), q.value(1).toInt()});
    return out;
}

void Database::setSlotWeights(int slotId, const QVector<QPair<int, int>> &weights)
{
    QSqlQuery q;
    q.prepare("DELETE FROM clock_slot_weights WHERE slot_id = ?");
    q.addBindValue(slotId);
    run(q);
    int pos = 0;
    QSet<int> seen;
    for (const auto &w : weights) {
        if (w.first <= 0 || seen.contains(w.first)) continue;
        seen.insert(w.first);
        QSqlQuery i;
        i.prepare("INSERT INTO clock_slot_weights (slot_id, category_id, percent, position) VALUES (?, ?, ?, ?)");
        i.addBindValue(slotId);
        i.addBindValue(w.first);
        i.addBindValue(std::clamp(w.second, 1, 100));
        i.addBindValue(pos++);
        run(i);
    }
}

QVector<AdCampaign> Database::adCampaigns()
{
    QVector<AdCampaign> out;
    QSqlQuery q;
    if (!q.exec("SELECT id, name, client, color, start_date, end_date, min_gap_min, position, enabled, grid, rot, sector FROM ad_campaigns "
                "ORDER BY enabled DESC, end_date DESC, name"))
        return out;
    while (q.next()) {
        AdCampaign c;
        c.id = q.value(0).toInt();
        c.name = q.value(1).toString();
        c.client = q.value(2).toString();
        c.color = q.value(3).toString();
        c.startDate = QDate::fromString(q.value(4).toString(), Qt::ISODate);
        c.endDate = QDate::fromString(q.value(5).toString(), Qt::ISODate);
        c.minGapMin = q.value(6).toInt();
        c.position = q.value(7).toInt();
        c.enabled = q.value(8).toInt() != 0;
        c.grid = q.value(9).toString().toLatin1();
        if (c.grid.size() != 168) c.grid = QByteArray(168, '0');
        c.rot = q.value(10).toInt();
        c.sector = q.value(11).toString();
        out.push_back(c);
    }
    QSqlQuery s;
    for (AdCampaign &c : out) {
        s.prepare("SELECT item_id FROM ad_campaign_spots WHERE campaign_id = ? ORDER BY position, item_id");
        s.addBindValue(c.id);
        if (run(s))
            while (s.next()) c.spots << s.value(0).toInt();
    }
    return out;
}

int Database::saveAdCampaign(const AdCampaign &c)
{
    QSqlQuery q;
    if (c.id)
        q.prepare("UPDATE ad_campaigns SET name = ?, client = ?, color = ?, start_date = ?, end_date = ?, min_gap_min = ?, "
                  "position = ?, enabled = ?, grid = ?, sector = ? WHERE id = ?");
    else
        q.prepare("INSERT INTO ad_campaigns (name, client, color, start_date, end_date, min_gap_min, position, enabled, grid, sector) "
                  "VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?)");
    q.addBindValue(c.name.trimmed().isEmpty() ? TR("Új kampány") : c.name.trimmed());
    q.addBindValue(c.client.trimmed().isEmpty() ? QStringLiteral("") : c.client.trimmed());
    q.addBindValue(c.color.isEmpty() ? QStringLiteral("#f5a524") : c.color);
    q.addBindValue(c.startDate.toString(Qt::ISODate));
    q.addBindValue(c.endDate.toString(Qt::ISODate));
    q.addBindValue(std::max(0, c.minGapMin));
    q.addBindValue(std::clamp(c.position, 0, 2));
    q.addBindValue(c.enabled ? 1 : 0);
    q.addBindValue(QString::fromLatin1(c.grid.size() == 168 ? c.grid : QByteArray(168, '0')));
    q.addBindValue(c.sector.trimmed().isEmpty() ? QStringLiteral("") : c.sector.trimmed());
    if (c.id) q.addBindValue(c.id);
    if (!run(q)) return 0;
    const int id = c.id ? c.id : q.lastInsertId().toInt();
    QSqlQuery d;
    d.prepare("DELETE FROM ad_campaign_spots WHERE campaign_id = ?");
    d.addBindValue(id);
    run(d);
    int pos = 0;
    for (int item : c.spots) {
        QSqlQuery i;
        i.prepare("INSERT OR IGNORE INTO ad_campaign_spots (campaign_id, item_id, position) VALUES (?, ?, ?)");
        i.addBindValue(id);
        i.addBindValue(item);
        i.addBindValue(pos++);
        run(i);
    }
    return id;
}

void Database::deleteAdCampaign(int id)
{
    QSqlQuery q;
    q.prepare("DELETE FROM ad_campaigns WHERE id = ?");
    q.addBindValue(id);
    run(q);
}

void Database::setAdCampaignRot(int id, int rot)
{
    QSqlQuery q;
    q.prepare("UPDATE ad_campaigns SET rot = ? WHERE id = ?");
    q.addBindValue(rot);
    q.addBindValue(id);
    run(q);
}

QHash<int, QVector<int>> Database::adPlaces(int weekday)
{
    QHash<int, QVector<int>> out;
    QSqlQuery q;
    q.prepare("SELECT hour, minute FROM ad_places WHERE weekday = ? AND minute >= 0 ORDER BY hour, minute");
    q.addBindValue(weekday);
    if (run(q))
        while (q.next()) out[q.value(0).toInt()] << q.value(1).toInt();
    return out;
}

bool Database::adPlacesOwn(int weekday)
{
    if (weekday == 0) return true;
    return setting(QStringLiteral("ad_places_own_%1").arg(weekday), "0") == QLatin1String("1");
}

void Database::setAdPlaces(int weekday, const QHash<int, QVector<int>> &places, bool own)
{
    beginBatch();
    QSqlQuery d;
    d.prepare("DELETE FROM ad_places WHERE weekday = ?");
    d.addBindValue(weekday);
    run(d);
    for (auto it = places.begin(); it != places.end(); ++it)
        for (int m : it.value()) {
            QSqlQuery i;
            i.prepare("INSERT OR IGNORE INTO ad_places (weekday, hour, minute) VALUES (?, ?, ?)");
            i.addBindValue(weekday);
            i.addBindValue(it.key());
            i.addBindValue(m);
            run(i);
        }
    if (weekday > 0) setSetting(QStringLiteral("ad_places_own_%1").arg(weekday), own ? "1" : "0");
    endBatch();
}

QVector<int> Database::adPlacesAt(const QDate &day, int hour)
{
    const int wd = day.dayOfWeek();
    QVector<int> out = adPlaces(adPlacesOwn(wd) ? wd : 0).value(hour);
    std::sort(out.begin(), out.end());
    return out;
}

void Database::markAdEntry(int entryId, int campaignId)
{
    QSqlQuery q;
    q.prepare("INSERT OR REPLACE INTO ad_entries (entry_id, campaign_id) VALUES (?, ?)");
    q.addBindValue(entryId);
    q.addBindValue(campaignId);
    run(q);
}

QHash<int, int> Database::adEntryCampaigns(const QVector<int> &entryIds)
{
    QHash<int, int> out;
    if (entryIds.isEmpty()) return out;
    QStringList ids;
    for (int id : entryIds) ids << QString::number(id);
    QSqlQuery q;
    if (q.exec(QStringLiteral("SELECT entry_id, campaign_id FROM ad_entries WHERE entry_id IN (%1)").arg(ids.join(QLatin1Char(',')))))
        while (q.next()) out.insert(q.value(0).toInt(), q.value(1).toInt());
    return out;
}

QHash<int, int> Database::adPlayedCounts(qint64 from, qint64 to)
{
    QHash<int, int> out;
    QSqlQuery q;
    q.prepare("SELECT campaign_id, COUNT(*) FROM ad_plays WHERE aired_at >= ? AND aired_at < ? GROUP BY campaign_id");
    q.addBindValue(from);
    q.addBindValue(to);
    if (run(q))
        while (q.next()) out.insert(q.value(0).toInt(), q.value(1).toInt());
    return out;
}

QVector<Database::AdPlay> Database::adPlays(qint64 from, qint64 to)
{
    QVector<AdPlay> out;
    QSqlQuery q;
    q.prepare("SELECT p.aired_at, p.campaign_id, c.name, c.client, COALESCE(i.title, ''), COALESCE(i.duration_ms, 0) FROM ad_plays p "
              "JOIN ad_campaigns c ON c.id = p.campaign_id LEFT JOIN items i ON i.id = p.item_id "
              "WHERE p.aired_at >= ? AND p.aired_at < ? ORDER BY p.aired_at");
    q.addBindValue(from);
    q.addBindValue(to);
    if (run(q))
        while (q.next())
            out.push_back(AdPlay{q.value(0).toLongLong(), q.value(1).toInt(), q.value(2).toString(), q.value(3).toString(),
                                 q.value(4).toString(), q.value(5).toLongLong()});
    return out;
}

QVector<Database::AdScheduled> Database::adScheduled(const QDate &from, const QDate &to)
{
    QVector<AdScheduled> out;
    QSqlQuery q;
    q.prepare("SELECT d, h, blk, cid, c.name, c.client, COALESCE(i.title, ''), st FROM ("
              " SELECT p.air_date AS d, p.hour AS h, COALESCE(pe.group_name, '') AS blk, a.campaign_id AS cid, pe.item_id AS iid, pe.status AS st, pe.position AS pos "
              "  FROM playlist_entries pe JOIN playlists p ON p.id = pe.playlist_id JOIN ad_entries a ON a.entry_id = pe.id "
              " UNION ALL "
              " SELECT air_date, hour, block, campaign_id, item_id, status, 0 FROM ad_schedule_hist) "
              "JOIN ad_campaigns c ON c.id = cid LEFT JOIN items i ON i.id = iid "
              "WHERE d >= ? AND d <= ? ORDER BY d, h, blk, pos");
    q.addBindValue(from.toString(Qt::ISODate));
    q.addBindValue(to.toString(Qt::ISODate));
    if (run(q))
        while (q.next())
            out.push_back(AdScheduled{QDate::fromString(q.value(0).toString(), Qt::ISODate), q.value(1).toInt(), q.value(3).toInt(),
                                      q.value(2).toString(), q.value(4).toString(), q.value(5).toString(), q.value(6).toString(),
                                      q.value(7).toString()});
    return out;
}

QVector<Database::AdBlockInfo> Database::adBlocksOn(const QDate &day)
{
    QVector<AdBlockInfo> out;
    QSqlQuery q;
    q.prepare("SELECT p.hour, COALESCE(pe.group_name, ''), COUNT(*), SUM(i.duration_ms) FROM playlist_entries pe "
              "JOIN playlists p ON p.id = pe.playlist_id JOIN ad_entries a ON a.entry_id = pe.id JOIN items i ON i.id = pe.item_id "
              "WHERE p.air_date = ? GROUP BY p.hour, COALESCE(pe.group_id, -pe.id) ORDER BY p.hour, MIN(pe.position)");
    q.addBindValue(day.toString(Qt::ISODate));
    if (run(q))
        while (q.next())
            out.push_back(AdBlockInfo{q.value(0).toInt(), q.value(1).toString(), q.value(2).toInt(), q.value(3).toLongLong()});
    return out;
}

QVector<ClockInject> Database::clockInjects(int clockId)
{
    QVector<ClockInject> out;
    QSqlQuery q;
    q.prepare("SELECT i.id, i.category_id, i.percent, i.from_md, i.to_md, c.name, c.color FROM clock_injects i "
              "JOIN categories c ON c.id = i.category_id WHERE i.clock_id = ? ORDER BY i.position, i.id");
    q.addBindValue(clockId);
    if (run(q))
        while (q.next()) {
            ClockInject r;
            r.id = q.value(0).toInt();
            r.clockId = clockId;
            r.categoryId = q.value(1).toInt();
            r.percent = q.value(2).toInt();
            r.fromMd = q.value(3).toString();
            r.toMd = q.value(4).toString();
            r.label = q.value(5).toString();
            r.color = q.value(6).toString();
            out.push_back(r);
        }
    return out;
}

void Database::setClockInjects(int clockId, const QVector<ClockInject> &rules)
{
    QSqlQuery q;
    q.prepare("DELETE FROM clock_injects WHERE clock_id = ?");
    q.addBindValue(clockId);
    run(q);
    int pos = 0;
    for (const ClockInject &r : rules) {
        if (r.categoryId <= 0) continue;
        QSqlQuery i;
        i.prepare("INSERT INTO clock_injects (clock_id, category_id, percent, from_md, to_md, position) VALUES (?, ?, ?, ?, ?, ?)");
        i.addBindValue(clockId);
        i.addBindValue(r.categoryId);
        i.addBindValue(std::clamp(r.percent, 1, 100));
        i.addBindValue(r.fromMd.isNull() ? QStringLiteral("") : r.fromMd);   // a NULL nem engedett
        i.addBindValue(r.toMd.isNull() ? QStringLiteral("") : r.toMd);
        i.addBindValue(pos++);
        run(i);
    }
    emit clocksChanged();
}

// Az „HH-NN” időablak: a mai nap benne van-e (az év végén átfordulhat, például 12-20 … 01-05).
bool ClockInject::activeOn(const QDate &day) const
{
    if (fromMd.isEmpty() && toMd.isEmpty()) return true;
    auto parse = [](const QString &s) {
        const QStringList p = s.split(QLatin1Char('-'));
        return p.size() == 2 ? p[0].toInt() * 100 + p[1].toInt() : 0;
    };
    const int from = fromMd.isEmpty() ? 101 : parse(fromMd), to = toMd.isEmpty() ? 1231 : parse(toMd);
    const int today = day.month() * 100 + day.day();
    return from <= to ? (today >= from && today <= to) : (today >= from || today <= to);
}

void Database::updateSlot(const ClockSlot &slot)
{
    QSqlQuery q;
    q.prepare("UPDATE clock_slots SET slot_type = ?, category_id = ?, item_id = ?, item_count = ?, fixed_offset_s = ?, "
              "energy_min = ?, energy_max = ?, up_to_fit = ?, note_text = ?, sweeper_category_id = ?, sweeper_duck_db = ?, trans = ?, backtime = ? WHERE id = ?");
    q.addBindValue(slot.type);
    q.addBindValue(slot.type != "item" && slot.categoryId ? QVariant(slot.categoryId) : QVariant());
    q.addBindValue(slot.type == "item" && slot.itemId ? QVariant(slot.itemId) : QVariant());
    q.addBindValue(std::max(1, slot.count));
    q.addBindValue(slot.fixedOffsetS >= 0 ? QVariant(slot.fixedOffsetS) : QVariant());
    q.addBindValue(std::clamp(slot.energyMin, 0, 5));
    q.addBindValue(std::clamp(slot.energyMax, 0, 5));
    q.addBindValue(slot.upToFit ? 1 : 0);
    q.addBindValue(slot.type == "note" ? (slot.note.isNull() ? QStringLiteral("") : slot.note) : QStringLiteral(""));
    q.addBindValue(slot.sweeperCategoryId > 0 ? QVariant(slot.sweeperCategoryId) : QVariant());
    q.addBindValue(std::clamp(slot.sweeperDuckDb, -30.0, 0.0));
    q.addBindValue(slot.type == "note" ? QString("") : slot.trans.toString());
    q.addBindValue(slot.type == "ads" && slot.backtime ? 1 : 0);
    q.addBindValue(slot.id);
    run(q);
    setSlotWeights(slot.id, slot.type == "category" ? slot.weights : QVector<QPair<int, int>>());
}

void Database::deleteSlot(int slotId)
{
    QSqlQuery q;
    q.prepare("DELETE FROM clock_slots WHERE id = ?");
    q.addBindValue(slotId);
    run(q);
}

void Database::reorderSlots(int clockId, const QVector<int> &slotIds)
{
    Q_UNUSED(clockId);
    beginBatch();
    QSqlQuery q;
    q.prepare("UPDATE clock_slots SET position = ? WHERE id = ?");
    for (int pass = 0; pass < 2; ++pass) {
        for (int i = 0; i < slotIds.size(); ++i) {
            q.bindValue(0, pass == 0 ? -slotIds[i] : i + 1);
            q.bindValue(1, slotIds[i]);
            run(q);
        }
    }
    endBatch();
}

QHash<int, int> Database::weekGrid() { return weekGrid(gridFor(QDate::currentDate())); }

QHash<int, int> Database::weekGrid(int gridId)
{
    QHash<int, int> out;
    QSqlQuery q;
    q.prepare("SELECT weekday, hour, clock_id FROM week_grid WHERE grid_id = ?");
    q.addBindValue(gridId);
    if (!run(q)) return out;
    while (q.next()) out.insert(q.value(0).toInt() * 100 + q.value(1).toInt(), q.value(2).toInt());
    return out;
}

int Database::clockAt(const QDate &date, int hour)
{
    QSqlQuery q;
    q.prepare("SELECT clock_id FROM week_grid WHERE grid_id = ? AND weekday = ? AND hour = ?");
    q.addBindValue(gridFor(date));
    q.addBindValue(date.dayOfWeek() - 1);
    q.addBindValue(hour);
    return run(q) && q.next() ? q.value(0).toInt() : 0;
}

bool Database::hasWeekGrid()
{
    QSqlQuery q("SELECT 1 FROM week_grid LIMIT 1");
    return q.next();
}

void Database::setGrid(int weekday, int hour, int clockId) { setGrid(activeWeekGrid(), weekday, hour, clockId); }

void Database::setGrid(int gridId, int weekday, int hour, int clockId)
{
    QSqlQuery q;
    if (clockId > 0) {
        q.prepare("INSERT INTO week_grid (grid_id, weekday, hour, clock_id) VALUES (?, ?, ?, ?) "
                  "ON CONFLICT(grid_id, weekday, hour) DO UPDATE SET clock_id = excluded.clock_id");
        q.addBindValue(gridId);
        q.addBindValue(weekday);
        q.addBindValue(hour);
        q.addBindValue(clockId);
    } else {
        q.prepare("DELETE FROM week_grid WHERE grid_id = ? AND weekday = ? AND hour = ?");
        q.addBindValue(gridId);
        q.addBindValue(weekday);
        q.addBindValue(hour);
    }
    run(q);
}

QString Database::gridDisplayName(const WeekGrid &g)
{
    return g.name.trimmed().isEmpty() ? (g.id == 1 ? TR("Alap") : TR("Rács %1").arg(g.id)) : g.name;
}

QVector<WeekGrid> Database::weekGrids()
{
    QVector<WeekGrid> out;
    QSqlQuery q("SELECT id, name, position FROM week_grids ORDER BY position, id");
    while (q.next()) out.push_back({q.value(0).toInt(), q.value(1).toString(), q.value(2).toInt()});
    if (out.isEmpty()) {
        // Nem fordulhat elő, de az 1-es rácsnak mindig lennie kell.
        q.exec("INSERT OR IGNORE INTO week_grids (id, name, position) VALUES (1, '', 1)");
        out.push_back({1, QString(), 1});
    }
    return out;
}

int Database::addWeekGrid(const QString &name, int copyFrom)
{
    QSqlQuery q;
    q.prepare("INSERT INTO week_grids (name, position) VALUES (?, (SELECT COALESCE(MAX(position), 0) + 1 FROM week_grids))");
    q.addBindValue(name.trimmed());
    if (!run(q)) return 0;
    const int id = q.lastInsertId().toInt();
    if (copyFrom > 0) {
        q.prepare("INSERT INTO week_grid (grid_id, weekday, hour, clock_id) SELECT ?, weekday, hour, clock_id FROM week_grid WHERE grid_id = ?");
        q.addBindValue(id);
        q.addBindValue(copyFrom);
        run(q);
    }
    emit weekGridsChanged();
    return id;
}

void Database::renameWeekGrid(int id, const QString &name)
{
    QSqlQuery q;
    q.prepare("UPDATE week_grids SET name = ? WHERE id = ?");
    q.addBindValue(name.trimmed());
    q.addBindValue(id);
    run(q);
    emit weekGridsChanged();
}

bool Database::deleteWeekGrid(int id)
{
    const QVector<WeekGrid> all = weekGrids();
    if (all.size() <= 1) return false;
    QSqlQuery q;
    for (const char *sql : {"DELETE FROM week_grid WHERE grid_id = ?", "DELETE FROM week_grid_periods WHERE grid_id = ?",
                            "DELETE FROM week_grids WHERE id = ?"}) {
        q.prepare(sql);
        q.addBindValue(id);
        run(q);
    }
    if (activeWeekGrid() == id) setActiveWeekGrid(weekGrids().value(0).id);
    emit weekGridsChanged();
    return true;
}

int Database::activeWeekGrid()
{
    const int id = setting("active_week_grid", "1").toInt();
    for (const WeekGrid &g : weekGrids())
        if (g.id == id) return id;
    return weekGrids().value(0).id;
}

void Database::setActiveWeekGrid(int id)
{
    setSetting("active_week_grid", QString::number(id));
    emit weekGridsChanged();
}

int Database::gridFor(const QDate &date)
{
    // A később felvett időszak az erősebb (például a nyári rácson belül egy ünnepi hét).
    const QVector<WeekGridPeriod> periods = weekGridPeriods();
    for (int i = int(periods.size()) - 1; i >= 0; --i)
        if (periods[i].contains(date)) return periods[i].gridId;
    return activeWeekGrid();
}

QVector<WeekGridPeriod> Database::weekGridPeriods()
{
    QVector<WeekGridPeriod> out;
    QSqlQuery q("SELECT p.id, p.grid_id, p.from_date, p.to_date, p.yearly FROM week_grid_periods p "
                "JOIN week_grids g ON g.id = p.grid_id ORDER BY p.id");
    while (q.next()) {
        WeekGridPeriod p;
        p.id = q.value(0).toInt();
        p.gridId = q.value(1).toInt();
        p.from = QDate::fromString(q.value(2).toString(), Qt::ISODate);
        p.to = QDate::fromString(q.value(3).toString(), Qt::ISODate);
        p.yearly = q.value(4).toInt() != 0;
        if (p.from.isValid() && p.to.isValid()) out.push_back(p);
    }
    return out;
}

int Database::addWeekGridPeriod(const WeekGridPeriod &p)
{
    QSqlQuery q;
    q.prepare("INSERT INTO week_grid_periods (grid_id, from_date, to_date, yearly) VALUES (?, ?, ?, ?)");
    q.addBindValue(p.gridId);
    q.addBindValue(p.from.toString(Qt::ISODate));
    q.addBindValue(p.to.toString(Qt::ISODate));
    q.addBindValue(p.yearly ? 1 : 0);
    if (!run(q)) return 0;
    emit weekGridsChanged();
    return q.lastInsertId().toInt();
}

void Database::updateWeekGridPeriod(const WeekGridPeriod &p)
{
    QSqlQuery q;
    q.prepare("UPDATE week_grid_periods SET grid_id = ?, from_date = ?, to_date = ?, yearly = ? WHERE id = ?");
    q.addBindValue(p.gridId);
    q.addBindValue(p.from.toString(Qt::ISODate));
    q.addBindValue(p.to.toString(Qt::ISODate));
    q.addBindValue(p.yearly ? 1 : 0);
    q.addBindValue(p.id);
    run(q);
    emit weekGridsChanged();
}

void Database::deleteWeekGridPeriod(int id)
{
    QSqlQuery q;
    q.prepare("DELETE FROM week_grid_periods WHERE id = ?");
    q.addBindValue(id);
    run(q);
    emit weekGridsChanged();
}

// -------------------------------------------------------------------- mix

Transition Database::transition(int toEntryId)
{
    Transition t;
    QSqlQuery q;
    q.prepare("SELECT from_entry_id, mix_out_ms, fade_out_ms, fade_out_curve, cue_in_ms, fade_in_ms, start_level_db, "
              "COALESCE(vt_item_id, 0), vt_offset_ms, vt_duck_db, COALESCE(out_end_ms, 0) FROM transitions WHERE to_entry_id = ?");
    q.addBindValue(toEntryId);
    if (!run(q) || !q.next()) return t;
    t.toEntryId = toEntryId;
    t.fromEntryId = q.value(0).toInt();
    t.mixOutMs = q.value(1).toLongLong();
    t.fadeOutMs = q.value(2).toLongLong();
    t.fadeOutCurve = q.value(3).toString();
    t.cueInMs = q.value(4).toLongLong();
    t.fadeInMs = q.value(5).toLongLong();
    t.startLevelDb = q.value(6).toDouble();
    t.vtItemId = q.value(7).toInt();
    t.vtOffsetMs = q.value(8).toLongLong();
    t.vtDuckDb = q.value(9).toDouble();
    t.outEndMs = q.value(10).toLongLong();
    return t;
}

void Database::saveTransition(const Transition &t)
{
    if (!remoteHook) {
        Database::PlaylistMutation mutation(*this, QStringLiteral("mix-editor"), TR("Playlist-átmenet módosítása"));
        if (!mutation.ready() || !trackEntryMutation(t.toEntryId)) return;
        const auto before = transition(t.toEntryId);
        if ((before.fromEntryId && !trackEntryMutation(before.fromEntryId)) ||
            (t.fromEntryId && !trackEntryMutation(t.fromEntryId))) return;
        writeTransition(t);
        mutation.commit();
        return;
    }
    if (remoteHook)
        remoteHook("saveTransition", QJsonObject{{"to", t.toEntryId}, {"from", t.fromEntryId}, {"mix", t.mixOutMs}, {"outEnd", t.outEndMs},
                                                 {"fadeOut", t.fadeOutMs}, {"curve", t.fadeOutCurve}, {"cueIn", t.cueInMs},
                                                 {"fadeIn", t.fadeInMs}, {"startLevel", t.startLevelDb}, {"vt", t.vtItemId},
                                                 {"vtOffset", t.vtOffsetMs}, {"vtDuck", t.vtDuckDb}});
    writeTransition(t);
}

void Database::writeTransition(const Transition &t)
{
    QSqlQuery q;
    q.prepare("INSERT INTO transitions (to_entry_id, from_entry_id, mix_out_ms, fade_out_ms, fade_out_curve, "
              "cue_in_ms, fade_in_ms, start_level_db, vt_item_id, vt_offset_ms, vt_duck_db, out_end_ms) "
              "VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?) "
              "ON CONFLICT(to_entry_id) DO UPDATE SET from_entry_id = excluded.from_entry_id, "
              "mix_out_ms = excluded.mix_out_ms, fade_out_ms = excluded.fade_out_ms, "
              "fade_out_curve = excluded.fade_out_curve, cue_in_ms = excluded.cue_in_ms, "
              "fade_in_ms = excluded.fade_in_ms, start_level_db = excluded.start_level_db, "
              "vt_item_id = excluded.vt_item_id, vt_offset_ms = excluded.vt_offset_ms, vt_duck_db = excluded.vt_duck_db, "
              "out_end_ms = excluded.out_end_ms, "
              "updated_at = unixepoch()");
    q.addBindValue(t.toEntryId);
    q.addBindValue(t.fromEntryId);
    q.addBindValue(t.mixOutMs);
    q.addBindValue(t.fadeOutMs);
    q.addBindValue(t.fadeOutCurve);
    q.addBindValue(t.cueInMs);
    q.addBindValue(t.fadeInMs);
    q.addBindValue(t.startLevelDb);
    q.addBindValue(t.vtItemId > 0 ? QVariant(t.vtItemId) : QVariant());
    q.addBindValue(t.vtOffsetMs);
    q.addBindValue(t.vtDuckDb);
    q.addBindValue(t.outEndMs > 0 ? QVariant(t.outEndMs) : QVariant());
    run(q);
}

void Database::deleteTransition(int toEntryId)
{
    std::unique_ptr<PlaylistMutation> mutation;
    if (remoteHook) {
        remoteHook("deleteTransition", QJsonObject{{"to", toEntryId}});
    } else {
        mutation = std::make_unique<PlaylistMutation>(*this, QStringLiteral("mix-editor"), TR("Playlist-átmenet törlése"));
        if (!mutation->ready() || !trackEntryMutation(toEntryId)) return;
        const auto before = transition(toEntryId);
        if (before.fromEntryId && !trackEntryMutation(before.fromEntryId)) return;
    }
    QSqlQuery q;
    q.prepare("DELETE FROM transitions WHERE to_entry_id = ?");
    q.addBindValue(toEntryId);
    run(q);
    if (mutation) mutation->commit();
}

QHash<int, int> Database::transitionPairs()
{
    QHash<int, int> out;
    QSqlQuery q("SELECT to_entry_id, from_entry_id FROM transitions");
    while (q.next()) out.insert(q.value(0).toInt(), q.value(1).toInt());
    return out;
}

void Database::setItemMixDefaults(int itemId, qint64 mixOutMs, qint64 fadeOutMs, const QString &curve, qint64 cueOutMs)
{
    if (remoteHook)
        remoteHook("setItemMixDefaults", QJsonObject{{"item", itemId}, {"mix", mixOutMs}, {"fadeOut", fadeOutMs}, {"curve", curve},
                                                     {"cueOut", cueOutMs}});
    QSqlQuery q;
    q.prepare("UPDATE items SET mix_out_ms = ?, fade_out_ms = ?, fade_curve = ?, cue_out_ms = ? WHERE id = ?");
    q.addBindValue(mixOutMs);
    q.addBindValue(fadeOutMs);
    q.addBindValue(curve);
    q.addBindValue(cueOutMs > 0 ? QVariant(cueOutMs) : QVariant());
    q.addBindValue(itemId);
    run(q);
}

void Database::clearItemMixDefaults(int itemId)
{
    if (remoteHook) remoteHook("clearItemMixDefaults", QJsonObject{{"item", itemId}});
    QSqlQuery q;
    q.prepare("UPDATE items SET mix_out_ms = NULL, fade_out_ms = NULL, fade_curve = NULL, cue_out_ms = NULL WHERE id = ?");
    q.addBindValue(itemId);
    run(q);
}

void Database::setItemCueIn(int itemId, qint64 cueInMs)
{
    if (remoteHook) remoteHook("setItemCueIn", QJsonObject{{"item", itemId}, {"ms", cueInMs}});
    QSqlQuery q;
    q.prepare("UPDATE items SET cue_in_ms = ? WHERE id = ?");
    q.addBindValue(std::max<qint64>(0, cueInMs));
    q.addBindValue(itemId);
    run(q);
}

void Database::setItemVolumeEnvelope(int itemId, const QString &envelope)
{
    if (remoteHook) remoteHook("setItemEnvelope", QJsonObject{{"item", itemId}, {"env", envelope}});
    QSqlQuery q;
    q.prepare("UPDATE items SET volume_env = ? WHERE id = ?");
    q.addBindValue(envelope.isEmpty() ? QStringLiteral("") : envelope);   // üres, nem NULL
    q.addBindValue(itemId);
    run(q);
}

void Database::setItemVocal(const QVector<int> &ids, int vocal)
{
    if (vocal < 0 || vocal > 5) return;
    if (remoteHook)
        for (int id : ids) remoteHook("setItemVocal", QJsonObject{{"item", id}, {"vocal", vocal}});
    beginBatch();
    for (int id : ids) {
        QSqlQuery q;
        q.prepare("UPDATE items SET vocal = ? WHERE id = ?");
        q.addBindValue(vocal);
        q.addBindValue(id);
        run(q);
    }
    endBatch();
}

void Database::setItemGenre(const QVector<int> &ids, const QString &genre)
{
    const QString g = genre.simplified().left(80);
    if (remoteHook)
        for (int id : ids) remoteHook("setItemGenre", QJsonObject{{"item", id}, {"genre", g}});
    beginBatch();
    for (int id : ids) {
        QSqlQuery q;
        q.prepare("UPDATE items SET genre = ? WHERE id = ?");
        q.addBindValue(g);            // üres, nem NULL
        q.addBindValue(id);
        run(q);
    }
    endBatch();
}

QStringList Database::genres()
{
    // Kisbetű-nagybetű különbség nélkül egy műfaj; a leggyakoribb írásmódot mutatja.
    QSqlQuery q("SELECT genre, COUNT(*) FROM items WHERE genre <> '' GROUP BY genre");
    QHash<QString, QPair<QString, int>> best;
    while (q.next()) {
        const QString g = q.value(0).toString();
        auto &b = best[g.toLower()];
        if (q.value(1).toInt() > b.second) b = {g, q.value(1).toInt()};
    }
    QStringList out;
    for (const auto &b : best) out << b.first;
    out.sort(Qt::CaseInsensitive);
    return out;
}

void Database::setItemTrans(const QVector<int> &ids, const ClockTrans &trans)
{
    ClockTrans t = trans;
    t.in = QStringLiteral("auto");                    // az elemhez csak a kilépés tartozik
    const QString text = t.toString();
    if (remoteHook)
        for (int id : ids) remoteHook("setItemTrans", QJsonObject{{"item", id}, {"trans", text}});
    beginBatch();
    for (int id : ids) {
        QSqlQuery q;
        q.prepare("UPDATE items SET trans = ? WHERE id = ?");
        q.addBindValue(text);
        q.addBindValue(id);
        run(q);
    }
    endBatch();
}

void Database::setItemKey(const QVector<int> &ids, int key)
{
    if (key < 0 || key > 24) return;
    if (remoteHook)
        for (int id : ids) remoteHook("setItemKey", QJsonObject{{"item", id}, {"key", key}});
    beginBatch();
    for (int id : ids) {
        QSqlQuery q;
        q.prepare("UPDATE items SET music_key = ? WHERE id = ?");
        q.addBindValue(key);
        q.addBindValue(id);
        run(q);
    }
    endBatch();
}

// A teendő feltétele: a tempó vagy a hangnem hiányzik, és ez a verzió még nem nézte meg; vagy (ha be van kapcsolva)
// az intró nincs megjelölve, és még nem kereste.
static QString analysisNeed(int version, bool intro)
{
    QString s = QStringLiteral("(i.analysis_ver < %1 AND (i.bpm <= 0 OR i.music_key = 0))").arg(version);
    if (intro) s = QStringLiteral("(%1 OR (i.auto_intro_ms IS NULL AND COALESCE(i.intro_ms, 0) = 0))").arg(s);
    return s;
}

QVector<AnalysisJob> Database::analysisJobs(int version, int limit, bool intro)
{
    // A legrégebben felvettek előbb (az azonosító szerint), hogy az elemzés kiszámíthatóan haladjon.
    QVector<AnalysisJob> out;
    QSqlQuery q;
    q.prepare(QStringLiteral("SELECT i.id, i.file_path, i.analysis_ver < ? AND i.bpm <= 0, i.analysis_ver < ? AND i.music_key = 0, "
                             "i.auto_intro_ms IS NULL AND COALESCE(i.intro_ms, 0) = 0, i.bpm "
                             "FROM items i JOIN categories c ON c.id = i.category_id "
                             "WHERE c.kind = 'music' AND %1 ORDER BY i.id LIMIT ?").arg(analysisNeed(version, intro)));
    q.addBindValue(version);
    q.addBindValue(version);
    q.addBindValue(limit);
    if (!run(q)) return out;
    while (q.next()) {
        AnalysisJob j{q.value(0).toInt(), q.value(1).toString(), q.value(2).toBool(), q.value(3).toBool()};
        j.needIntro = intro && q.value(4).toBool();
        j.bpm = q.value(5).toDouble();
        out.push_back(j);
    }
    return out;
}

void Database::analysisCounts(int version, int *pending, int *total, bool intro)
{
    QSqlQuery q;
    q.prepare(QStringLiteral("SELECT COUNT(*), SUM(CASE WHEN %1 THEN 1 ELSE 0 END) "
                             "FROM items i JOIN categories c ON c.id = i.category_id WHERE c.kind = 'music'").arg(analysisNeed(version, intro)));
    if (run(q) && q.next()) {
        if (total) *total = q.value(0).toInt();
        if (pending) *pending = q.value(1).toInt();
    }
}

void Database::setItemAnalysis(int itemId, int version, double bpm, int key)
{
    // Csak az üres mezőt tölti ki: a kézzel (vagy címkéből) megadott értéket soha nem írja felül.
    QSqlQuery q;
    q.prepare("UPDATE items SET bpm = CASE WHEN bpm <= 0 AND ? > 0 THEN ? ELSE bpm END, "
              "music_key = CASE WHEN music_key = 0 AND ? BETWEEN 1 AND 24 THEN ? ELSE music_key END, "
              "analysis_ver = MAX(analysis_ver, ?) WHERE id = ?");
    q.addBindValue(bpm);
    q.addBindValue(bpm);
    q.addBindValue(key);
    q.addBindValue(key);
    q.addBindValue(version);
    q.addBindValue(itemId);
    run(q);
}

void Database::resetAnalysis()
{
    QSqlQuery q;
    if (!q.exec("UPDATE items SET analysis_ver = 0, auto_intro_ms = NULL")) qWarning("SQL hiba: %s", qPrintable(q.lastError().text()));
}

void Database::resetAnalysis(const QVector<int> &ids)
{
    beginBatch();
    QSqlQuery q;
    q.prepare("UPDATE items SET analysis_ver = 0, auto_intro_ms = NULL WHERE id = ?");
    for (int id : ids) {
        q.addBindValue(id);
        run(q);
    }
    endBatch();
}

void Database::setItemAutoIntro(int itemId, qint64 ms, bool apply)
{
    // A javaslat mindig eltárolódik; apply: az intró helyére is beírja, de csak ha ott még nincs semmi.
    QSqlQuery q;
    q.prepare("UPDATE items SET auto_intro_ms = ? WHERE id = ?");
    q.addBindValue(std::max<qint64>(0, ms));
    q.addBindValue(itemId);
    run(q);
    if (apply && ms > 0) {
        q.prepare("UPDATE items SET intro_ms = ? WHERE id = ? AND COALESCE(intro_ms, 0) = 0");
        q.addBindValue(ms);
        q.addBindValue(itemId);
        run(q);
    }
}

int Database::acceptAutoIntros(const QVector<int> &ids)
{
    int n = 0;
    beginBatch();
    QSqlQuery q;
    q.prepare("UPDATE items SET intro_ms = auto_intro_ms WHERE id = ? AND auto_intro_ms > 0 AND COALESCE(intro_ms, 0) = 0");
    for (int id : ids) {
        q.addBindValue(id);
        if (run(q)) n += q.numRowsAffected();
    }
    endBatch();
    if (n) emit itemsChanged();
    return n;
}

void Database::setItemIntro(int itemId, qint64 introMs)
{
    if (remoteHook) remoteHook("setItemIntro", QJsonObject{{"item", itemId}, {"ms", introMs}});
    QSqlQuery q;
    q.prepare("UPDATE items SET intro_ms = ? WHERE id = ?");
    q.addBindValue(introMs > 0 ? QVariant(introMs) : QVariant());
    q.addBindValue(itemId);
    run(q);
}

int Database::voiceTrackCategory()
{
    for (const Category &c : categories())
        if (c.kind == "voicetrack") return c.id;
    return addCategory(TR("Voice track"), "voicetrack", "#7fd6e8");
}

// ------------------------------------------------------- távoli szerkesztő

QVector<Transition> Database::transitionsFor(const QVector<int> &toEntryIds)
{
    QVector<Transition> out;
    const QHash<int, int> pairs = transitionPairs();
    for (int id : toEntryIds)
        if (pairs.contains(id)) out.push_back(transition(id));
    return out;
}

// A hangtár tükre: a kategóriák és az elemek a playout azonosítóival. A playlist tükre ezzel törlődik,
// utána újra kell tölteni (mirrorState).
bool Database::mirrorUpsertItem(const Item &it, const Category &category)
{
    // A szerkesztő tükrébe: a playouton most létrejött elem (feltöltés után), még a következő hangtárküldés előtt.
    QSqlQuery q;
    if (category.id) {
        QSqlQuery c;
        c.prepare("INSERT OR IGNORE INTO categories (id, kind, name, color) VALUES (?, ?, ?, ?)");
        c.addBindValue(category.id);
        c.addBindValue(category.kind);
        c.addBindValue(category.name);
        c.addBindValue(category.color);
        if (c.exec() && c.numRowsAffected() > 0) emit categoriesChanged();
    }
    q.prepare("INSERT OR REPLACE INTO items (id, category_id, title, artist, file_path, duration_ms, cue_in_ms) VALUES (?, ?, ?, ?, ?, ?, 0)");
    q.addBindValue(it.id);
    q.addBindValue(it.categoryId);
    q.addBindValue(it.title);
    q.addBindValue(it.artist);
    q.addBindValue(it.path);
    q.addBindValue(std::max<qint64>(0, it.durationMs));
    if (!run(q)) return false;
    emit itemsChanged();
    return true;
}

bool Database::mirrorLibrary(const QVector<Category> &categories, const QVector<Item> &items)
{
    QSqlQuery q;
    bool ok = q.exec("BEGIN");
    ok = ok && q.exec("DELETE FROM transitions") && q.exec("DELETE FROM playlist_entries") && q.exec("DELETE FROM playlists");
    ok = ok && q.exec("DELETE FROM cartwalls") && q.exec("DELETE FROM timed_events") && q.exec("DELETE FROM saved_playlist_items")
         && q.exec("DELETE FROM saved_playlists") && q.exec("DELETE FROM clock_slots") && q.exec("DELETE FROM items")
         && q.exec("DELETE FROM categories");
    QSqlQuery ins;
    ok = ok && ins.prepare("INSERT INTO categories (id, kind, name, color) VALUES (?, ?, ?, ?)");
    for (const Category &c : categories) {
        if (!ok) break;
        ins.addBindValue(c.id);
        ins.addBindValue(c.kind);
        ins.addBindValue(c.name);
        ins.addBindValue(c.color);
        ok = ins.exec();
    }
    ok = ok && ins.prepare("INSERT INTO items (id, category_id, title, artist, file_path, duration_ms, last_played_at, cue_in_ms, "
                           "intro_ms, mix_out_ms, cue_out_ms, fade_out_ms, fade_curve, auto_mix_out_ms, energy, bpm, dayparts, volume_env, "
                           "music_key, analysis_ver, vocal, genre) VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?)");
    QSet<QString> paths;
    for (const Item &it : items) {
        if (!ok) break;
        QString path = it.path;
        if (paths.contains(path)) path += QStringLiteral("#%1").arg(it.id);   // két playout-útvonal ugyanoda képződött le
        paths.insert(path);
        ins.addBindValue(it.id);
        ins.addBindValue(it.categoryId);
        ins.addBindValue(it.title);
        ins.addBindValue(it.artist);
        ins.addBindValue(path);
        ins.addBindValue(std::max<qint64>(0, it.durationMs));
        ins.addBindValue(it.lastPlayedAt > 0 ? QVariant(it.lastPlayedAt) : QVariant());
        ins.addBindValue(it.cueInMs);
        ins.addBindValue(it.introMs > 0 ? QVariant(it.introMs) : QVariant());
        ins.addBindValue(it.userMixOutMs > 0 ? QVariant(it.userMixOutMs) : QVariant());
        ins.addBindValue(it.cueOutMs > 0 ? QVariant(it.cueOutMs) : QVariant());
        ins.addBindValue(it.fadeOutMs >= 0 ? QVariant(it.fadeOutMs) : QVariant());
        ins.addBindValue(it.fadeCurve.isEmpty() ? QVariant() : QVariant(it.fadeCurve));
        ins.addBindValue(it.userMixOutMs <= 0 && it.mixOutMs > 0 ? QVariant(it.mixOutMs) : QVariant());
        ins.addBindValue(std::clamp(it.energy, 0, 5));
        ins.addBindValue(it.bpm);
        ins.addBindValue(it.dayparts);
        ins.addBindValue(it.volumeEnv.isEmpty() ? QStringLiteral("") : it.volumeEnv);
        ins.addBindValue(it.musicKey);
        ins.addBindValue(it.analysisVer);
        ins.addBindValue(it.vocal);
        ins.addBindValue(it.genre);
        ok = ins.exec();
    }
    if (!ok) {
        qWarning("A hangtár tükrözése nem sikerült: %s %s", qPrintable(q.lastError().text()), qPrintable(ins.lastError().text()));
        q.exec("ROLLBACK");
        return false;
    }
    q.exec("COMMIT");
    emit categoriesChanged();
    emit itemsChanged();
    return true;
}

bool Database::mirrorState(const QVector<MirrorRow> &rows, const QVector<Transition> &transitions)
{
    QSqlQuery q;
    bool ok = q.exec("BEGIN");
    ok = ok && q.exec("DELETE FROM transitions") && q.exec("DELETE FROM playlist_entries") && q.exec("DELETE FROM playlists");
    QSqlQuery pl, en;
    ok = ok && pl.prepare("INSERT OR IGNORE INTO playlists (id, air_date, hour) VALUES (?, ?, ?)");
    ok = ok && en.prepare("INSERT INTO playlist_entries (id, playlist_id, position, item_id, fixed_start_s, source, status, "
                          "group_id, group_name, overlay_offset_ms, overlay_duck_db, note, trans) VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?)");
    QHash<int, int> position;
    QSet<int> playlists;
    for (const MirrorRow &r : rows) {
        if (!ok) break;
        const Entry &e = r.entry;
        if (!playlists.contains(e.playlistId)) {
            playlists.insert(e.playlistId);
            const QDate d = QDate::fromString(QString::number(e.playlistKey / 100), "yyyyMMdd");
            pl.addBindValue(e.playlistId);
            pl.addBindValue(d.isValid() ? d.toString(Qt::ISODate) : QStringLiteral("2000-01-01"));
            pl.addBindValue(std::clamp(e.playlistKey % 100, 0, 23));
            ok = pl.exec();
            if (!ok) break;
        }
        en.addBindValue(e.id);
        en.addBindValue(e.playlistId);
        en.addBindValue(++position[e.playlistId]);
        en.addBindValue(e.item.id);
        en.addBindValue(e.fixedStartS >= 0 ? QVariant(e.fixedStartS) : QVariant());
        en.addBindValue(e.source == QLatin1String("scheduler") ? QStringLiteral("scheduler") : QStringLiteral("manual"));
        en.addBindValue(r.status);
        en.addBindValue(e.groupId > 0 ? QVariant(e.groupId) : QVariant());
        en.addBindValue(e.groupId > 0 ? QVariant(e.groupName) : QVariant());
        en.addBindValue(e.overlay ? QVariant(e.overlayOffsetMs) : QVariant());
        en.addBindValue(e.overlay ? e.overlayDuckDb : 0.0);
        en.addBindValue(e.note.isNull() ? QStringLiteral("") : e.note);
        en.addBindValue(e.trans.toString());
        ok = en.exec();
    }
    if (!ok) {
        qWarning("A playlist tükrözése nem sikerült: %s %s %s", qPrintable(q.lastError().text()), qPrintable(pl.lastError().text()), qPrintable(en.lastError().text()));
        q.exec("ROLLBACK");
        return false;
    }
    q.exec("COMMIT");
    // Az átmenetek a mentéssel azonos úton, de a továbbítás nélkül.
    auto hook = std::move(remoteHook);
    remoteHook = nullptr;
    for (const Transition &t : transitions) writeTransition(t);
    remoteHook = std::move(hook);
    return true;
}

// ---- Online adatok (TheAudioDB) ----

Database::OnlineMeta Database::onlineMeta(const QString &key)
{
    OnlineMeta m;
    QSqlQuery q;
    q.prepare("SELECT found, data, fetched_at FROM online_meta WHERE key = ?");
    q.addBindValue(key);
    if (run(q) && q.next()) {
        m.known = true;
        m.found = q.value(0).toInt() != 0;
        m.data = q.value(1).toString();
        m.fetchedAt = q.value(2).toLongLong();
    }
    return m;
}

void Database::setOnlineMeta(const QString &key, bool found, const QString &data)
{
    QSqlQuery q;
    q.prepare("INSERT INTO online_meta (key, found, data, fetched_at) VALUES (?, ?, ?, ?) "
              "ON CONFLICT(key) DO UPDATE SET found = excluded.found, data = excluded.data, fetched_at = excluded.fetched_at");
    q.addBindValue(key);
    q.addBindValue(found ? 1 : 0);
    q.addBindValue(data.isNull() ? QStringLiteral("") : data);
    q.addBindValue(QDateTime::currentSecsSinceEpoch());
    run(q);
}

QHash<QString, qint64> Database::onlineMetaTimes(const QString &prefix, bool found)
{
    QHash<QString, qint64> out;
    QSqlQuery q;
    q.prepare("SELECT key, fetched_at FROM online_meta WHERE substr(key, 1, ?) = ? AND found = ?");
    q.addBindValue(int(prefix.size()));
    q.addBindValue(prefix);
    q.addBindValue(found ? 1 : 0);
    if (run(q))
        while (q.next()) out.insert(q.value(0).toString(), q.value(1).toLongLong());
    return out;
}

void Database::clearOnlineMeta()
{
    QSqlQuery q;
    q.exec("DELETE FROM online_meta");
}

void Database::fillAlbumYear(int itemId, const QString &album, int year)
{
    QSqlQuery q;
    if (!album.trimmed().isEmpty()) {
        q.prepare("UPDATE items SET album = ? WHERE id = ? AND album = ''");
        q.addBindValue(album.trimmed());
        q.addBindValue(itemId);
        run(q);
    }
    if (year > 1800 && year < 3000) {
        q.prepare("UPDATE items SET year = ? WHERE id = ? AND (year IS NULL OR year = 0)");
        q.addBindValue(year);
        q.addBindValue(itemId);
        run(q);
    }
}

QHash<int, QPair<QString, int>> Database::albumYears()
{
    QHash<int, QPair<QString, int>> out;
    QSqlQuery q("SELECT id, album, COALESCE(year, 0) FROM items");
    while (q.next()) out.insert(q.value(0).toInt(), {q.value(1).toString(), q.value(2).toInt()});
    return out;
}
