#include "core/Paths.h"
#include "core/Genres.h"
#include "core/Station.h"
#include <QMutex>
#include <atomic>
#include <chrono>
#include <thread>
#include "i18n.h"
#include "db/DbMigrate.h"
#include <QStandardPaths>
#include <QStorageInfo>
#include <QDir>
#include <QTimer>
#include <QDataStream>
#include "core/ErrorLog.h"
#include "Database.h"
#include "core/CartNumbers.h"
#include "core/CartRotation.h"
#include "core/FolderWatch.h"
#include <array>
#include <functional>
#include <QRegularExpression>
#include <QSet>

#include <QDateTime>
#include <QDir>
#include <QFile>
#include "ui/DateText.h"
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QUuid>
#include <QHash>
#include <QSqlDatabase>
#include <QSqlError>
#include "db/Dialect.h"
#include "db/ServerSync.h"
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

static bool run(DbQuery &q)
{
    if (q.exec()) return true;
    if (!dialect::quiet()) qWarning("SQL hiba: %s\n  %s", qPrintable(q.lastError().text()), qPrintable(q.lastQuery()));
    return false;
}

// Egy sikertelen írás szövege a felhasználónak: az ütközésé (`conflict`) csak akkor, ha tényleg az az ok.
static QString writeError(const DbQuery &q, const QString &conflict)
{
    if (dialect::isServer() && dialect::offline()) return TR("Az adatbázis-szerver most nem érhető el, a változás nem menthető.");
    if (dialect::isServer() && dialect::readOnly()) return TR("Ez a gép most csak olvassa az adatbázist, a változás nem menthető.");
    const QSqlError e = q.lastError();
    const int code = e.nativeErrorCode().toInt();
    // SQLite: 19 és a bővített kódjai; MariaDB, MySQL: ismétlődő kulcs, hivatkozott vagy hiányzó sor.
    const bool constraint = dialect::isServer() ? code == 1062 || code == 1022 || code == 1451 || code == 1452 : (code & 0xff) == 19;
    if (constraint) return conflict;
    return TR("Az adatbázisba írás nem sikerült: %1").arg(e.databaseText().isEmpty() ? e.text() : e.databaseText());
}

#define ETER_ITEM_COLS \
    "i.id, i.category_id, c.name, c.kind, c.color, i.title, i.artist, i.file_path, i.duration_ms, " \
    "COALESCE(i.last_played_at, 0), COALESCE(i.mix_out_ms, i.auto_mix_out_ms, 0), COALESCE(i.mix_out_ms, 0), " \
    "i.cue_in_ms, COALESCE(i.fade_out_ms, -1), COALESCE(i.fade_curve, ''), COALESCE(i.intro_ms, 0), " \
    "COALESCE(i.cue_out_ms, 0), i.energy, i.bpm, i.dayparts, i.volume_env, i.music_key, i.analysis_ver, i.vocal, " \
    "COALESCE(i.auto_intro_ms, -1), i.added_at, i.play_count, COALESCE(i.file_size, 0), " \
    "i.enabled, COALESCE(i.disabled_reason, ''), COALESCE(i.disabled_at, 0), COALESCE(i.trans, ''), i.genre, " \
    "COALESCE(i.mix_in_ms, 0), i.comment, i.ending, i.rest_h, COALESCE(i.modified_at, 0), " \
    "COALESCE(i.valid_from, ''), COALESCE(i.valid_until, ''), " \
    "i.cart_no, i.version, i.client, i.talent, i.out_cue, i.coop_name, i.coop_pct, i.valid_days, i.gain_db, COALESCE(i.lufs, 0), " \
    "COALESCE(i.peak_db, 0), i.gain_manual, i.rot_weight, COALESCE(i.auto_intro_conf, -1), COALESCE(i.hook_in_ms, 0), COALESCE(i.hook_out_ms, 0)"
static const int kItemColumns = 56;
static const char *kItemSelect = "SELECT " ETER_ITEM_COLS " FROM items i JOIN categories c ON c.id = i.category_id ";

// Alkategóriák: az elem kategóriájának neve a teljes útvonal („THE MIX › 80s › Rock”); a Database tölti (ensureCatPaths).
static const QHash<int, QString> *s_catPath = nullptr;

// Az érvényesség szövege: „ÉÉÉÉ-HH-NN” (egész nap) vagy „ÉÉÉÉ-HH-NN ÓÓ:PP”.
static void parseValidity(const QString &s, int *day, int *minute)
{
    if (s.isEmpty()) return;
    *day = Item::dayKey(QDate::fromString(s.left(10), Qt::ISODate));
    if (const QTime t = QTime::fromString(s.mid(11, 5), QStringLiteral("HH:mm")); t.isValid()) *minute = t.hour() * 60 + t.minute();
}
static QVariant validityText(int day, int minute, int whole)
{
    if (!day) return {};
    QString s = QDate(day / 10000, day / 100 % 100, day % 100).toString(Qt::ISODate);
    if (minute != whole) s += QStringLiteral(" %1:%2").arg(minute / 60, 2, 10, QLatin1Char('0')).arg(minute % 60, 2, 10, QLatin1Char('0'));
    return s;
}

static Item readItem(const DbQuery &q, int o = 0, const QHash<int, QString> *paths = nullptr)
{
    Item it;
    it.id = q.value(o).toInt();
    it.categoryId = q.value(o + 1).toInt();
    it.categoryName = q.value(o + 2).toString();
    if (!paths) paths = s_catPath;
    if (paths)
        if (auto p = paths->constFind(it.categoryId); p != paths->constEnd()) it.categoryName = *p;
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
    it.comment = q.value(o + 34).toString();
    it.ending = q.value(o + 35).toInt();
    it.restHours = q.value(o + 36).toInt();
    it.modifiedAt = q.value(o + 37).toLongLong();
    parseValidity(q.value(o + 38).toString(), &it.validFrom, &it.validFromMin);
    parseValidity(q.value(o + 39).toString(), &it.validUntil, &it.validUntilMin);
    it.cartNo = q.value(o + 40).toInt();
    it.version = q.value(o + 41).toInt();
    it.client = q.value(o + 42).toString();
    it.talent = q.value(o + 43).toString();
    it.outCue = q.value(o + 44).toString();
    it.coopName = q.value(o + 45).toString();
    it.coopPct = q.value(o + 46).toInt();
    it.validDays = q.value(o + 47).toInt();
    it.gainDb = q.value(o + 48).toDouble();
    it.lufs = q.value(o + 49).toDouble();
    it.peakDb = q.value(o + 50).toDouble();
    it.gainManual = q.value(o + 51).toInt() != 0;
    it.rotWeight = std::max(1, q.value(o + 52).toInt());
    it.autoIntroConf = q.value(o + 53).toInt();
    it.hookInMs = q.value(o + 54).toLongLong();
    it.hookOutMs = q.value(o + 55).toLongLong();
    return it;
}

Database::Database(QObject *parent) : QObject(parent)
{
    connect(this, &Database::categoriesChanged, this, [this] { catParentsValid_ = false; catPathsValid_ = false; });
}

Database::~Database()
{
    if (s_catPath == &catPath_) s_catPath = nullptr;
    if (QSqlDatabase::contains(QSqlDatabase::defaultConnection)) {
        QSqlDatabase::database().close();
    }
}

bool Database::open(const QString &path, QString *err)
{
    clearSettingsCache();
    dropItemsCache();
    QDir().mkpath(QFileInfo(path).absolutePath());
    QSqlDatabase db = QSqlDatabase::addDatabase("QSQLITE");
    db.setDatabaseName(path);
    if (!db.open()) {
        if (err) *err = db.lastError().text();
        return false;
    }
    path_ = path;
    DbQuery q;
    q.exec("PRAGMA foreign_keys = ON");
    q.exec("PRAGMA journal_mode = WAL");
    q.exec("PRAGMA synchronous = NORMAL");
    q.exec("PRAGMA user_version");
    const int version = q.next() ? q.value(0).toInt() : 0;
    q.finish();
    if (version > kSchemaVersion) {
        if (err) *err = TR("Ezt az adatbázist az Éter egy újabb verziója készítette (%1. séma, ez a program a(z) %2. sémát ismeri). "
                           "Telepíts újabb Étert, vagy állíts vissza egy korábbi mentést. A frissítések előtti mentések mappája: %3")
                            .arg(version).arg(kSchemaVersion).arg(QDir::toNativeSeparators(QFileInfo(path).absolutePath() + QStringLiteral("/frissites-elott")));
        db.close();
        return false;
    }
    int v = version;
    if (v == 0) {
        if (!createSchema(err)) return false;
        q.exec(QStringLiteral("PRAGMA user_version = %1").arg(kSchemaVersion));   // a schema.sql mindig a legújabb
        v = kSchemaVersion;
    }
    // Régebbi séma: előbb biztonsági másolat, és a táblák sorainak száma az utólagos ellenőrzéshez.
    migration_ = {};
    QHash<QString, qint64> before;
    const qint64 migStart = QDateTime::currentMSecsSinceEpoch();
    if (v < kSchemaVersion) {
        if (!backupBeforeMigration(v, err)) return false;
        before = tableCounts();
    }
    if (v == 1) {
        notifyMigrationVersion(v);
        // 2. séma: az automatikusan megtalált mix pont eltárolása az ütemező pontosabb tervezéséhez.
        q.exec("ALTER TABLE items ADD COLUMN auto_mix_out_ms INTEGER");
        q.exec("PRAGMA user_version = 2");
        v = 2;
    }
    if (v == 2) {
        notifyMigrationVersion(v);
        // 3. séma: voice track az átmenetekhez.
        q.exec("ALTER TABLE transitions ADD COLUMN vt_item_id INTEGER REFERENCES items(id) ON DELETE SET NULL");
        q.exec("ALTER TABLE transitions ADD COLUMN vt_offset_ms INTEGER NOT NULL DEFAULT 0");
        q.exec("ALTER TABLE transitions ADD COLUMN vt_duck_db REAL NOT NULL DEFAULT -9");
        q.exec("PRAGMA user_version = 3");
        v = 3;
    }
    if (v == 3) {
        notifyMigrationVersion(v);
        // 4. séma: a kimenő elem vége a mix ponttól függetlenül állítható.
        q.exec("ALTER TABLE transitions ADD COLUMN out_end_ms INTEGER");
        q.exec("PRAGMA user_version = 4");
        v = 4;
    }
    if (v == 4) {
        notifyMigrationVersion(v);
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
        notifyMigrationVersion(v);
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
        notifyMigrationVersion(v);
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
        notifyMigrationVersion(v);
        // 8. séma: az átmenetre ráfektetett playlist-elemek.
        q.exec("ALTER TABLE playlist_entries ADD COLUMN overlay_offset_ms INTEGER");
        q.exec("ALTER TABLE playlist_entries ADD COLUMN overlay_duck_db REAL NOT NULL DEFAULT 0");
        q.exec("PRAGMA user_version = 8");
        v = 8;
    }
    if (v == 8) {
        notifyMigrationVersion(v);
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
        notifyMigrationVersion(v);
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
        notifyMigrationVersion(v);
        // 11. séma: az elemek hangerőgörbéje (Mix editor, elemszerkesztő).
        if (!q.exec("ALTER TABLE items ADD COLUMN volume_env TEXT NOT NULL DEFAULT ''") || !q.exec("PRAGMA user_version = 11")) {
            if (err) *err = TR("Az adatbázis frissítése nem sikerült: %1").arg(q.lastError().text());
            return false;
        }
        v = 11;
    }
    if (v == 11) {
        notifyMigrationVersion(v);
        // 12. séma: a darabszámos óraelem lehet „legfeljebb ennyi, amennyi elfér”.
        if (!q.exec("ALTER TABLE clock_slots ADD COLUMN up_to_fit INTEGER NOT NULL DEFAULT 0") || !q.exec("PRAGMA user_version = 12")) {
            if (err) *err = TR("Az adatbázis frissítése nem sikerült: %1").arg(q.lastError().text());
            return false;
        }
        v = 12;
    }
    if (v == 12) {
        notifyMigrationVersion(v);
        // 13. séma: hangnem és a háttérelemzés nyilvántartása.
        if (!q.exec("ALTER TABLE items ADD COLUMN music_key INTEGER NOT NULL DEFAULT 0")
            || !q.exec("ALTER TABLE items ADD COLUMN analysis_ver INTEGER NOT NULL DEFAULT 0") || !q.exec("PRAGMA user_version = 13")) {
            if (err) *err = TR("Az adatbázis frissítése nem sikerült: %1").arg(q.lastError().text());
            return false;
        }
        v = 13;
    }
    if (v == 13) {
        notifyMigrationVersion(v);
        // 14. séma: az ének (vokál) jellege.
        if (!q.exec("ALTER TABLE items ADD COLUMN vocal INTEGER NOT NULL DEFAULT 0") || !q.exec("PRAGMA user_version = 14")) {
            if (err) *err = TR("Az adatbázis frissítése nem sikerült: %1").arg(q.lastError().text());
            return false;
        }
        v = 14;
    }
    if (v == 14) {
        notifyMigrationVersion(v);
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
        notifyMigrationVersion(v);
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
        notifyMigrationVersion(v);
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
        notifyMigrationVersion(v);
        // 18. séma: az óraséma elemeinek átmenete (belépés, kilépés), és a playlist sorában is.
        // A 0.40–0.42.1 új adatbázisai már tartalmazták az oszlopokat, de 17-es verziószámmal: ezeknél kihagyjuk.
        auto hasColumn = [](const char *table, const char *column) {
            DbQuery c;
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
        notifyMigrationVersion(v);
        // 19. séma: az automatikus intró-felismerés javaslata (Beállítások → Elemzés), külön a kézzel jelölt introtól.
        if (!q.exec("ALTER TABLE items ADD COLUMN auto_intro_ms INTEGER") || !q.exec("PRAGMA user_version = 19")) {
            if (err) *err = TR("Az adatbázis frissítése nem sikerült: %1").arg(q.lastError().text());
            return false;
        }
        v = 19;
    }
    if (v == 19) {
        notifyMigrationVersion(v);
        // 20. séma: a playlist sora kihagyható úgy, hogy a helyén marad (Delete / Shift+Delete, visszaállítható).
        if (!q.exec("ALTER TABLE playlist_entries ADD COLUMN parked INTEGER NOT NULL DEFAULT 0") || !q.exec("PRAGMA user_version = 20")) {
            if (err) *err = TR("Az adatbázis frissítése nem sikerült: %1").arg(q.lastError().text());
            return false;
        }
        v = 20;
    }
    if (v == 20) {
        notifyMigrationVersion(v);
        // 21. séma: kikapcsolt elemek (az „enabled” oszlop eddig nem volt használva) – az ok és az időpont.
        if (!q.exec("ALTER TABLE items ADD COLUMN disabled_reason TEXT") || !q.exec("ALTER TABLE items ADD COLUMN disabled_at INTEGER")
            || !q.exec("UPDATE items SET enabled = 1") || !q.exec("PRAGMA user_version = 21")) {
            if (err) *err = TR("Az adatbázis frissítése nem sikerült: %1").arg(q.lastError().text());
            return false;
        }
        v = 21;
    }
    if (v == 21) {
        notifyMigrationVersion(v);
        // 22. séma: az elem saját kilépése a következő elemre (például a sweeper a következő szám intrójára fekszik).
        if (!q.exec("ALTER TABLE items ADD COLUMN trans TEXT NOT NULL DEFAULT ''") || !q.exec("PRAGMA user_version = 22")) {
            if (err) *err = TR("Az adatbázis frissítése nem sikerült: %1").arg(q.lastError().text());
            return false;
        }
        v = 22;
    }
    if (v == 22) {
        notifyMigrationVersion(v);
        // 23. séma: műfaj (szabad szöveg) az elemeknél: a hangtárban, az ütemező szabályában (azonos műfaj egymás után).
        if (!q.exec("ALTER TABLE items ADD COLUMN genre TEXT NOT NULL DEFAULT ''") || !q.exec("PRAGMA user_version = 23")) {
            if (err) *err = TR("Az adatbázis frissítése nem sikerült: %1").arg(q.lastError().text());
            return false;
        }
        v = 23;
    }
    if (v == 23) {
        notifyMigrationVersion(v);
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
        notifyMigrationVersion(v);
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
        notifyMigrationVersion(v);
        // 26. séma: Mix in pont (a következő elem ide illeszkedik az előző outro kezdetéhez).
        if (!q.exec("ALTER TABLE items ADD COLUMN mix_in_ms INTEGER") || !q.exec("PRAGMA user_version = 26")) {
            if (err) *err = TR("Az adatbázis frissítése nem sikerült: %1").arg(q.lastError().text());
            return false;
        }
        v = 26;
    }
    if (v == 26) {
        notifyMigrationVersion(v);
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
        notifyMigrationVersion(v);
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
        notifyMigrationVersion(v);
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
        notifyMigrationVersion(v);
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
        notifyMigrationVersion(v);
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
    if (v == 31) {
        notifyMigrationVersion(v);
        // 32. séma: alkategóriák (categories.parent_id; a név egyedisége a szülőn belül) és az óraséma elemén
        // „csak a saját elemei” (clock_slots.own_only).
        q.exec("PRAGMA foreign_keys = OFF");
        bool ok = q.exec("BEGIN");
        ok = ok && q.exec("CREATE TABLE categories_new ("
                          "id INTEGER PRIMARY KEY, "
                          "kind TEXT NOT NULL CHECK (kind IN ('music','jingle','ad','news','voicetrack','playlist','other')), "
                          "name TEXT NOT NULL, color TEXT, "
                          "parent_id INTEGER REFERENCES categories(id) ON DELETE SET NULL) STRICT");
        ok = ok && q.exec("INSERT INTO categories_new (id, kind, name, color) SELECT id, kind, name, color FROM categories");
        ok = ok && q.exec("DROP TABLE categories");
        ok = ok && q.exec("ALTER TABLE categories_new RENAME TO categories");
        ok = ok && q.exec("CREATE UNIQUE INDEX ux_categories_name ON categories (kind, COALESCE(parent_id, 0), name)");
        ok = ok && q.exec("CREATE INDEX idx_categories_parent ON categories (parent_id)");
        ok = ok && q.exec("ALTER TABLE clock_slots ADD COLUMN own_only INTEGER NOT NULL DEFAULT 0 CHECK (own_only IN (0,1))");
        ok = ok && q.exec("PRAGMA user_version = 32");
        if (ok) ok = q.exec("COMMIT");
        if (!ok) {
            const QString text = q.lastError().text();
            q.exec("ROLLBACK");
            q.exec("PRAGMA foreign_keys = ON");
            if (err) *err = TR("Az adatbázis frissítése nem sikerült: %1").arg(text);
            return false;
        }
        q.exec("PRAGMA foreign_keys = ON");
        v = 32;
    }
    if (v == 32) {
        notifyMigrationVersion(v);
        // 33. séma: a reklámsor tervezett ideje (ad_entries.due_at, unix mp) – a késve induló spot ennyi idő után kimarad.
        if (!q.exec("ALTER TABLE ad_entries ADD COLUMN due_at INTEGER")
            || !q.exec("ALTER TABLE ad_entries ADD COLUMN expired INTEGER NOT NULL DEFAULT 0 CHECK (expired IN (0,1))")
            || !q.exec("PRAGMA user_version = 33")) {
            if (err) *err = TR("Az adatbázis frissítése nem sikerült: %1").arg(q.lastError().text());
            return false;
        }
        v = 33;
    }
    if (v == 33) {
        notifyMigrationVersion(v);
        // 34. séma: megjegyzés, a befejezés fajtája, saját rotáció és a módosítás ideje az elemeken.
        bool ok = q.exec("BEGIN");
        ok = ok && q.exec("ALTER TABLE items ADD COLUMN comment TEXT NOT NULL DEFAULT ''");
        ok = ok && q.exec("ALTER TABLE items ADD COLUMN ending INTEGER NOT NULL DEFAULT 0 CHECK (ending BETWEEN 0 AND 2)");
        ok = ok && q.exec("ALTER TABLE items ADD COLUMN rest_h INTEGER NOT NULL DEFAULT 0");
        ok = ok && q.exec("ALTER TABLE items ADD COLUMN modified_at INTEGER");
        ok = ok && q.exec("PRAGMA user_version = 34");
        if (ok) ok = q.exec("COMMIT");
        if (!ok) {
            const QString text = q.lastError().text();
            q.exec("ROLLBACK");
            if (err) *err = TR("Az adatbázis frissítése nem sikerült: %1").arg(text);
            return false;
        }
        v = 34;
    }
    if (v == 34) {
        notifyMigrationVersion(v);
        // 35. séma: szám és változat, ügyfél, bemondó, kimenő szöveg, közös reklám, érvényes napok, mért hangosság.
        bool ok = q.exec("BEGIN");
        for (const char *col : {"cart_no INTEGER NOT NULL DEFAULT 0", "version INTEGER NOT NULL DEFAULT 0", "client TEXT NOT NULL DEFAULT ''", "talent TEXT NOT NULL DEFAULT ''", "out_cue TEXT NOT NULL DEFAULT ''", "coop_name TEXT NOT NULL DEFAULT ''", "coop_pct INTEGER NOT NULL DEFAULT 0",
                                "valid_days INTEGER NOT NULL DEFAULT 0", "lufs REAL", "peak_db REAL", "gain_manual INTEGER NOT NULL DEFAULT 0"})
            ok = ok && q.exec(QStringLiteral("ALTER TABLE items ADD COLUMN ") + QLatin1String(col));
        ok = ok && q.exec("CREATE INDEX IF NOT EXISTS idx_items_cart ON items(cart_no, version)");
        ok = ok && q.exec("PRAGMA user_version = 35");
        if (ok) ok = q.exec("COMMIT");
        if (!ok) {
            const QString text = q.lastError().text();
            q.exec("ROLLBACK");
            if (err) *err = TR("Az adatbázis frissítése nem sikerült: %1").arg(text);
            return false;
        }
        v = 35;
    }
    if (v == 35) {
        notifyMigrationVersion(v);
        // 36. séma: az őszi óraátállítás napján 25 óra van (a playlists.hour 24 is lehet, lásd StationTime.h).
        q.exec("PRAGMA foreign_keys = OFF");
        bool ok = q.exec("BEGIN");
        ok = ok && q.exec("CREATE TABLE playlists_new ("
                          "id INTEGER PRIMARY KEY, air_date TEXT NOT NULL, hour INTEGER NOT NULL CHECK (hour BETWEEN 0 AND 24), "
                          "clock_id INTEGER REFERENCES clocks(id) ON DELETE SET NULL, generated_at INTEGER, UNIQUE (air_date, hour)) STRICT");
        ok = ok && q.exec("INSERT INTO playlists_new (id, air_date, hour, clock_id, generated_at) SELECT id, air_date, hour, clock_id, generated_at FROM playlists");
        ok = ok && q.exec("DROP TABLE playlists");
        ok = ok && q.exec("ALTER TABLE playlists_new RENAME TO playlists");
        ok = ok && q.exec("PRAGMA user_version = 36");
        if (ok) ok = q.exec("COMMIT");
        if (!ok) {
            const QString text = q.lastError().text();
            q.exec("ROLLBACK");
            q.exec("PRAGMA foreign_keys = ON");
            if (err) *err = TR("Az adatbázis frissítése nem sikerült: %1").arg(text);
            return false;
        }
        q.exec("PRAGMA foreign_keys = ON");
        v = 36;
    }
    if (v == 36) {
        notifyMigrationVersion(v);
        // 37. séma: védett műsorok (programs), félretett sorok, foglalt órák.
        bool ok = q.exec("BEGIN");
        ok = ok && q.exec("ALTER TABLE playlists ADD COLUMN reserved INTEGER NOT NULL DEFAULT 0");
        ok = ok && q.exec("ALTER TABLE playlist_entries ADD COLUMN aside INTEGER NOT NULL DEFAULT 0");
        ok = ok && q.exec("ALTER TABLE timed_events ADD COLUMN program TEXT NOT NULL DEFAULT ''");
        ok = ok && q.exec("CREATE TABLE programs (id INTEGER PRIMARY KEY, group_id INTEGER NOT NULL, name TEXT NOT NULL, start_at INTEGER NOT NULL, "
                          "end_at INTEGER NOT NULL, status TEXT NOT NULL DEFAULT 'planned' CHECK (status IN ('planned','running','done','cancelled')), "
                          "settings TEXT NOT NULL DEFAULT '', progress TEXT NOT NULL DEFAULT '', missed TEXT NOT NULL DEFAULT '', "
                          "moved TEXT NOT NULL DEFAULT '') STRICT");
        ok = ok && q.exec("PRAGMA user_version = 37");
        if (ok) ok = q.exec("COMMIT");
        if (!ok) {
            const QString text = q.lastError().text();
            q.exec("ROLLBACK");
            if (err) *err = TR("Az adatbázis frissítése nem sikerült: %1").arg(text);
            return false;
        }
        v = 37;
    }
    if (v == 37) {
        notifyMigrationVersion(v);
        // 38. séma: zárolás (óra, elem, sorrend), a napok mentett változatai.
        bool ok = q.exec("BEGIN");
        for (const char *t : {"playlists", "playlist_entries"}) {
            ok = ok && q.exec(QStringLiteral("ALTER TABLE %1 ADD COLUMN locked INTEGER NOT NULL DEFAULT 0").arg(QLatin1String(t)));
            ok = ok && q.exec(QStringLiteral("ALTER TABLE %1 ADD COLUMN lock_info TEXT NOT NULL DEFAULT ''").arg(QLatin1String(t)));
        }
        ok = ok && q.exec("CREATE TABLE log_versions (id INTEGER PRIMARY KEY, air_date TEXT NOT NULL, made_at INTEGER NOT NULL, kind TEXT NOT NULL, "
                          "label TEXT NOT NULL DEFAULT '', who TEXT NOT NULL DEFAULT '', data BLOB NOT NULL) STRICT");
        ok = ok && q.exec("PRAGMA user_version = 38");
        if (ok) ok = q.exec("COMMIT");
        if (!ok) {
            const QString text = q.lastError().text();
            q.exec("ROLLBACK");
            if (err) *err = TR("Az adatbázis frissítése nem sikerült: %1").arg(text);
            return false;
        }
        v = 38;
    }
    if (v == 38) {
        notifyMigrationVersion(v);
        // 39. séma: ismétlődő cartwall-gomb.
        if (!q.exec("ALTER TABLE carts ADD COLUMN loop_play INTEGER NOT NULL DEFAULT 0") || !q.exec("PRAGMA user_version = 39")) {
            if (err) *err = TR("Az adatbázis frissítése nem sikerült: %1").arg(q.lastError().text());
            return false;
        }
        v = 39;
    }
    if (v == 39) {
        notifyMigrationVersion(v);
        // 40. séma: cart- és változatszámok (egy pár csak egyszer), és a tömeges számozások előzménye.
        bool ok = q.exec("BEGIN");
        ok = ok && q.exec("CREATE TABLE cart_numbers (cart_no INTEGER NOT NULL, version INTEGER NOT NULL DEFAULT 0, "
                          "item_id INTEGER REFERENCES items(id) ON DELETE SET NULL, title TEXT NOT NULL DEFAULT '', note TEXT NOT NULL DEFAULT '', "
                          "who TEXT NOT NULL DEFAULT '', released_at INTEGER NOT NULL DEFAULT 0, PRIMARY KEY (cart_no, version)) STRICT");
        ok = ok && q.exec("CREATE INDEX idx_cart_numbers_item ON cart_numbers(item_id)");
        ok = ok && q.exec("CREATE TABLE cart_history (id INTEGER PRIMARY KEY, made_at INTEGER NOT NULL, who TEXT NOT NULL DEFAULT '', "
                          "label TEXT NOT NULL DEFAULT '', data BLOB NOT NULL, undone INTEGER NOT NULL DEFAULT 0) STRICT");
        ok = ok && q.exec("PRAGMA user_version = 40");
        if (ok) ok = q.exec("COMMIT");
        if (!ok) {
            const QString text = q.lastError().text();
            q.exec("ROLLBACK");
            if (err) *err = TR("Az adatbázis frissítése nem sikerült: %1").arg(text);
            return false;
        }
        v = 40;
    }
    if (v == 40) {
        notifyMigrationVersion(v);
        // 41. séma: egy szám változatainak rotációja.
        bool ok = q.exec("BEGIN");
        ok = ok && q.exec("ALTER TABLE items ADD COLUMN rot_weight INTEGER NOT NULL DEFAULT 1");
        ok = ok && q.exec("ALTER TABLE playlist_entries ADD COLUMN rot INTEGER NOT NULL DEFAULT 0");
        ok = ok && q.exec("CREATE TABLE cart_rotation (cart_no INTEGER PRIMARY KEY, mode TEXT NOT NULL DEFAULT 'off', no_repeat INTEGER NOT NULL DEFAULT 0, "
                          "fallback TEXT NOT NULL DEFAULT 'skip', other_no INTEGER NOT NULL DEFAULT 0, state TEXT NOT NULL DEFAULT '') STRICT");
        ok = ok && q.exec("PRAGMA user_version = 41");
        if (ok) ok = q.exec("COMMIT");
        if (!ok) {
            const QString text = q.lastError().text();
            q.exec("ROLLBACK");
            if (err) *err = TR("Az adatbázis frissítése nem sikerült: %1").arg(text);
            return false;
        }
        v = 41;
    }
    if (v == 41) {
        notifyMigrationVersion(v);
        // 42. séma: az intró-javaslat bizonyossága.
        bool ok = q.exec("BEGIN");
        ok = ok && q.exec("ALTER TABLE items ADD COLUMN auto_intro_conf INTEGER");
        ok = ok && q.exec("PRAGMA user_version = 42");
        if (ok) ok = q.exec("COMMIT");
        if (!ok) {
            const QString text = q.lastError().text();
            q.exec("ROLLBACK");
            if (err) *err = TR("Az adatbázis frissítése nem sikerült: %1").arg(text);
            return false;
        }
        v = 42;
    }
    if (v == 42) {
        notifyMigrationVersion(v);
        // 43. séma: időzítés véletlen elemmel egy kategóriából (a CHECK feltétel miatt a tábla újraépül).
        bool ok = q.exec("BEGIN");
        ok = ok && q.exec("CREATE TABLE timed_events_new (id INTEGER PRIMARY KEY, enabled INTEGER NOT NULL DEFAULT 1 CHECK (enabled IN (0,1)), "
                          "item_id INTEGER REFERENCES items(id) ON DELETE CASCADE, "
                          "saved_playlist_id INTEGER REFERENCES saved_playlists(id) ON DELETE CASCADE, "
                          "action TEXT NOT NULL DEFAULT 'next' CHECK (action IN ('next','end','start')), "
                          "time_s INTEGER NOT NULL CHECK (time_s BETWEEN 0 AND 86399), on_date TEXT, weekdays INTEGER NOT NULL DEFAULT 0, "
                          "last_fired_at INTEGER, program TEXT NOT NULL DEFAULT '', "
                          "category_id INTEGER REFERENCES categories(id) ON DELETE CASCADE, "
                          "CHECK ((item_id IS NOT NULL) + (saved_playlist_id IS NOT NULL) + (category_id IS NOT NULL) = 1)) STRICT");
        ok = ok && q.exec("INSERT INTO timed_events_new (id, enabled, item_id, saved_playlist_id, action, time_s, on_date, weekdays, last_fired_at, program) "
                          "SELECT id, enabled, item_id, saved_playlist_id, action, time_s, on_date, weekdays, last_fired_at, program FROM timed_events");
        ok = ok && q.exec("DROP TABLE timed_events");
        ok = ok && q.exec("ALTER TABLE timed_events_new RENAME TO timed_events");
        ok = ok && q.exec("PRAGMA user_version = 43");
        if (ok) ok = q.exec("COMMIT");
        if (!ok) {
            const QString text = q.lastError().text();
            q.exec("ROLLBACK");
            if (err) *err = TR("Az adatbázis frissítése nem sikerült: %1").arg(text);
            return false;
        }
        v = 43;
    }
    if (v == 43) {
        notifyMigrationVersion(v);
        // 44. séma: reklámkampány véletlen elemmel egy kategóriából.
        static const char *ddl[] = {
            "ALTER TABLE ad_campaigns ADD COLUMN category_id INTEGER REFERENCES categories(id) ON DELETE SET NULL",
            "PRAGMA user_version = 44",
        };
        for (const char *s : ddl)
            if (!q.exec(QString::fromUtf8(s))) {
                if (err) *err = TR("Az adatbázis frissítése nem sikerült: %1").arg(q.lastError().text());
                return false;
            }
        v = 44;
    }
    if (v == 44) {
        notifyMigrationVersion(v);
        // 45. séma: hook jelölők a számokon, hook-ajánló az óraséma elemei között.
        static const char *ddl[] = {
            "ALTER TABLE items ADD COLUMN hook_in_ms INTEGER",
            "ALTER TABLE items ADD COLUMN hook_out_ms INTEGER",
            "ALTER TABLE clock_slots ADD COLUMN hook_count INTEGER NOT NULL DEFAULT 0",
            "ALTER TABLE clock_slots ADD COLUMN hook_len_s INTEGER NOT NULL DEFAULT 8",
            "ALTER TABLE clock_slots ADD COLUMN hook_marked INTEGER NOT NULL DEFAULT 0",
            "ALTER TABLE clock_slots ADD COLUMN hook_intro_item INTEGER REFERENCES items(id) ON DELETE SET NULL",
            "ALTER TABLE clock_slots ADD COLUMN hook_intro_category_id INTEGER REFERENCES categories(id) ON DELETE SET NULL",
            "ALTER TABLE clock_slots ADD COLUMN hook_sfx_item INTEGER REFERENCES items(id) ON DELETE SET NULL",
            "ALTER TABLE clock_slots ADD COLUMN hook_sfx_category_id INTEGER REFERENCES categories(id) ON DELETE SET NULL",
            "ALTER TABLE clock_slots ADD COLUMN hook_outro_item INTEGER REFERENCES items(id) ON DELETE SET NULL",
            "ALTER TABLE clock_slots ADD COLUMN hook_outro_category_id INTEGER REFERENCES categories(id) ON DELETE SET NULL",
            "CREATE TABLE hook_promos (item_id INTEGER PRIMARY KEY REFERENCES items(id) ON DELETE CASCADE, hook_count INTEGER NOT NULL DEFAULT 3, "
            "len_s INTEGER NOT NULL DEFAULT 8, marked INTEGER NOT NULL DEFAULT 0, intro_item INTEGER REFERENCES items(id) ON DELETE SET NULL, "
            "sfx_item INTEGER REFERENCES items(id) ON DELETE SET NULL, outro_item INTEGER REFERENCES items(id) ON DELETE SET NULL, "
            "sig TEXT NOT NULL DEFAULT '') STRICT",
            "PRAGMA user_version = 45",
        };
        for (const char *s : ddl)
            if (!q.exec(QString::fromUtf8(s))) {
                if (err) *err = TR("Az adatbázis frissítése nem sikerült: %1").arg(q.lastError().text());
                return false;
            }
        v = 45;
    }
    if (v == 45) {
        notifyMigrationVersion(v);
        // 46. séma: blokkcsoportok a Reklámban, a kérések száma az elemeknél.
        static const char *ddl[] = {
            "CREATE TABLE ad_groups (id INTEGER PRIMARY KEY, name TEXT NOT NULL, color TEXT NOT NULL DEFAULT '#5cb0ff', max_s INTEGER NOT NULL DEFAULT 180, "
            "max_n INTEGER NOT NULL DEFAULT 6, ad_intro_item INTEGER REFERENCES items(id) ON DELETE SET NULL, ad_outro_item INTEGER REFERENCES items(id) ON DELETE SET NULL, "
            "hard INTEGER NOT NULL DEFAULT 0) STRICT",
            "ALTER TABLE ad_campaigns ADD COLUMN ad_group_id INTEGER REFERENCES ad_groups(id) ON DELETE RESTRICT",
            "ALTER TABLE ad_places ADD COLUMN ad_group_id INTEGER REFERENCES ad_groups(id) ON DELETE CASCADE",
            "ALTER TABLE clock_slots ADD COLUMN ad_group_id INTEGER REFERENCES ad_groups(id) ON DELETE CASCADE",
            "ALTER TABLE items ADD COLUMN request_count INTEGER NOT NULL DEFAULT 0",
            "UPDATE items SET request_count = (SELECT COUNT(*) FROM web_requests r WHERE r.item_id = items.id AND r.status <> 'invalid')",
            "PRAGMA user_version = 46",
        };
        for (const char *s : ddl)
            if (!q.exec(QString::fromUtf8(s))) {
                if (err) *err = TR("Az adatbázis frissítése nem sikerült: %1").arg(q.lastError().text());
                return false;
            }
        v = 46;
    }
    if (v == 46) {
        notifyMigrationVersion(v);
        // 47. séma: felhasználónkénti cartwall (a meglévő falak közösek maradnak).
        static const char *ddl[] = {"ALTER TABLE cartwalls ADD COLUMN owner TEXT NOT NULL DEFAULT ''", "PRAGMA user_version = 47"};
        for (const char *s : ddl)
            if (!q.exec(QString::fromUtf8(s))) {
                if (err) *err = TR("Az adatbázis frissítése nem sikerült: %1").arg(q.lastError().text());
                return false;
            }
        v = 47;
    }
    if (v == 47) {
        notifyMigrationVersion(v);
        // 48. séma: reklámblokk célhossz, tűrés és automatikus feltöltés a blokkcsoportoknál.
        static const char *ddl[] = {"ALTER TABLE ad_groups ADD COLUMN target_s INTEGER NOT NULL DEFAULT 0",
                                    "ALTER TABLE ad_groups ADD COLUMN tol_s INTEGER NOT NULL DEFAULT 5",
                                    "ALTER TABLE ad_groups ADD COLUMN fill INTEGER NOT NULL DEFAULT 0",
                                    "ALTER TABLE ad_groups ADD COLUMN fill_pos INTEGER NOT NULL DEFAULT 0",
                                    "ALTER TABLE ad_groups ADD COLUMN fill_src TEXT NOT NULL DEFAULT ''", "PRAGMA user_version = 48"};
        for (const char *s : ddl)
            if (!q.exec(QString::fromUtf8(s))) {
                if (err) *err = TR("Az adatbázis frissítése nem sikerült: %1").arg(q.lastError().text());
                return false;
            }
        v = 48;
    }
    if (v == 48) {
        notifyMigrationVersion(v);
        // 49. séma: a hook-ajánló számainak kiválasztása (mód, időablak, kihagyás, ismétlés tiltása).
        static const char *ddl[] = {"ALTER TABLE clock_slots ADD COLUMN hook_pick INTEGER NOT NULL DEFAULT 0",
                                    "ALTER TABLE clock_slots ADD COLUMN hook_window INTEGER NOT NULL DEFAULT 60",
                                    "ALTER TABLE clock_slots ADD COLUMN hook_skip INTEGER NOT NULL DEFAULT 0",
                                    "ALTER TABLE clock_slots ADD COLUMN hook_uniq INTEGER NOT NULL DEFAULT 0",
                                    "ALTER TABLE hook_promos ADD COLUMN pick INTEGER NOT NULL DEFAULT 0",
                                    "ALTER TABLE hook_promos ADD COLUMN window_min INTEGER NOT NULL DEFAULT 60",
                                    "ALTER TABLE hook_promos ADD COLUMN skip_n INTEGER NOT NULL DEFAULT 0",
                                    "ALTER TABLE hook_promos ADD COLUMN uniq INTEGER NOT NULL DEFAULT 0",
                                    "ALTER TABLE hook_promos ADD COLUMN picked TEXT NOT NULL DEFAULT ''", "PRAGMA user_version = 49"};
        for (const char *s : ddl)
            if (!q.exec(QString::fromUtf8(s))) {
                if (err) *err = TR("Az adatbázis frissítése nem sikerült: %1").arg(q.lastError().text());
                return false;
            }
        v = 49;
    }
    if (migration_.from) finishMigration(before, migStart);
    housekeeping();
    return true;
}

// ---- A séma frissítésének kísérői

static const char *kCountedTables[] = {"items", "categories", "playlists", "playlist_entries", "saved_playlists", "clocks", "clock_slots",
                                       "transitions", "cartwalls", "carts", "timed_events", "play_log", "ad_campaigns", "settings"};

void Database::notifyMigration(MigrationProgress::Stage stage, int percent) const
{
    if (migrationObserver_ && migration_.from) migrationObserver_({migration_.from, migration_.to, stage, percent, migrateNoBackup_});
}

void Database::notifyMigrationVersion(int version) const
{
    const int all = migration_.to - migration_.from;
    notifyMigration(MigrationProgress::Update, all > 0 ? (version - migration_.from) * 100 / all : -1);
}

void Database::runMigrationJob(MigrationProgress::Stage stage, const std::function<void(QSqlDatabase &)> &job,
                               const std::function<int()> &percent) const
{
    std::atomic_bool done{false};
    std::thread t([&] {
        const QString name = QStringLiteral("eter-sema");
        {
            QSqlDatabase d = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), name);
            d.setDatabaseName(path_);
            d.open();                                  // ha nem sikerül, a művelet maga ad hibát
            job(d);
            d.close();
        }
        QSqlDatabase::removeDatabase(name);
        done = true;
    });
    for (int i = 0; !done; ++i) {
        if (i % 5 == 0) notifyMigration(stage, percent ? percent() : -1);
        std::this_thread::sleep_for(std::chrono::milliseconds(20));
    }
    t.join();
}

QHash<QString, qint64> Database::tableCounts()
{
    QHash<QString, qint64> out;
    for (const char *t : kCountedTables) {
        QSqlQuery q;                            // régi sémában hiányozhat a tábla: az nem hiba
        if (q.exec(QStringLiteral("SELECT COUNT(*) FROM %1").arg(QLatin1String(t))) && q.next()) out.insert(QLatin1String(t), q.value(0).toLongLong());
    }
    return out;
}

bool Database::backupBeforeMigration(int from, QString *err)
{
    migration_.from = from;
    migration_.to = kSchemaVersion;
    if (migrateNoBackup_) {
        migration_.lines << TR("Mentés: kihagyva, a felhasználó kérésére.");
        return true;
    }
    const QString stamp = eter::wallNow().toString(QStringLiteral("yyyyMMdd-HHmmss"));
    const QString dir = (server_ ? station::dataDir()
                                 : QFileInfo(path_).absolutePath()) + QStringLiteral("/frissites-elott");
    const QString base = server_ ? QStringLiteral("szerver") : QFileInfo(path_).completeBaseName();
    const QString target = QStringLiteral("%1/%2-sema%3-%4.sqlite").arg(dir, base).arg(from).arg(stamp);
    QString why;
    bool ok = QDir().mkpath(dir);
    if (!ok) why = TR("a mappa nem hozható létre: %1").arg(dir);
    if (ok && !server_) {
        const qint64 need = QFileInfo(path_).size() + 20 * 1024 * 1024, have = QStorageInfo(dir).bytesAvailable();
        if (have >= 0 && have < need) {
            ok = false;
            why = TR("kevés a szabad hely a lemezen");
        }
    }
    if (ok) {
        notifyMigration(MigrationProgress::Backup);
        if (server_) {
            ok = dbmig::fromServer(serverCfg_, target, [this](int pct, const QString &) {
                notifyMigration(MigrationProgress::Backup, pct);
                return true;
            }, &why);
        } else {
            const qint64 size = std::max<qint64>(1, QFileInfo(path_).size());
            runMigrationJob(MigrationProgress::Backup, [&](QSqlDatabase &d) {
                QSqlQuery q(d);
                ok = q.exec(QStringLiteral("VACUUM INTO '%1'").arg(QString(target).replace(QLatin1Char('\''), QStringLiteral("''"))));
                if (!ok) why = q.lastError().text();
            }, [&] { return int(std::min<qint64>(99, QFileInfo(target).size() * 100 / size)); });
        }
    }
    if (!ok) {
        QFile::remove(target);
        migration_.backupFailed = true;
        if (err) *err = TR("Az adatbázis frissítése (%1. → %2. séma) előtt a mentés nem sikerült, ezért semmi nem változott: %3").arg(from).arg(kSchemaVersion).arg(why);
        return false;
    }
    migration_.backup = target;
    migration_.lines << TR("Mentés a frissítés előtt: %1").arg(QDir::toNativeSeparators(target));
    // A három legutóbbi marad meg.
    QStringList old = QDir(dir).entryList({base + QStringLiteral("-sema*.sqlite")}, QDir::Files, QDir::Time);
    while (old.size() > 3) QFile::remove(QDir(dir).filePath(old.takeLast()));
    return true;
}

void Database::finishMigration(const QHash<QString, qint64> &before, qint64 startedMs)
{
    notifyMigration(MigrationProgress::Check);
    const QHash<QString, qint64> after = tableCounts();
    QStringList names = before.keys();
    std::sort(names.begin(), names.end());
    QStringList lost;
    for (const QString &t : names)
        if (after.value(t, -1) != before.value(t)) lost << QStringLiteral("%1: %2 → %3").arg(t).arg(before.value(t)).arg(after.value(t, -1));
    if (lost.isEmpty()) migration_.lines << TR("Adatok: mind a %1 tábla sorainak száma változatlan (%2 elem a hangtárban).").arg(names.size()).arg(after.value(QStringLiteral("items")));
    else migration_.lines << TR("Adatok: eltérés a sorok számában: %1").arg(lost.join(QStringLiteral(", ")));
    migration_.ok = lost.isEmpty();
    if (!server_) {
        QString res;
        int fk = 0;
        runMigrationJob(MigrationProgress::Check, [&](QSqlDatabase &d) {
            QSqlQuery q(d);
            if (q.exec(QStringLiteral("PRAGMA quick_check(1)")) && q.next()) res = q.value(0).toString();
            q.finish();
            if (q.exec(QStringLiteral("PRAGMA foreign_key_check")))
                while (q.next()) ++fk;
        });
        migration_.lines << (res == QLatin1String("ok") ? TR("Az adatbázisfájl ellenőrzése: rendben.") : TR("Az adatbázisfájl ellenőrzése: hiba: %1").arg(res));
        if (fk) migration_.lines << TR("%1 sor hiányzó elemre hivatkozik.").arg(fk);
        migration_.ok = migration_.ok && res == QLatin1String("ok") && !fk;
    }
    migration_.ms = QDateTime::currentMSecsSinceEpoch() - startedMs;
    migration_.lines.prepend(TR("Adatbázis-frissítés: %1. → %2. séma, %3, %4 mp").arg(migration_.from).arg(migration_.to)
                                 .arg(eter::wallNow().toString(QStringLiteral("yyyy-MM-dd HH:mm:ss"))).arg(migration_.ms / 1000.0, 0, 'f', 1));
    migration_.lines << (migration_.ok ? TR("Eredmény: rendben.") : TR("Eredmény: az ellenőrzés eltérést talált. A frissítés előtti mentés megvan, abból visszaállítható."));
    setSetting(QStringLiteral("migration_report"), migration_.lines.join(QLatin1Char('\n')));
    if (migration_.ok) elog::info(QStringLiteral("Adatbázis"), migration_.lines.join(QStringLiteral(" | ")));
    else elog::error(QStringLiteral("Adatbázis"), migration_.lines.join(QStringLiteral(" | ")));
    notifyMigration(MigrationProgress::Done);
}

QString Database::lastMigrationReport() { return setting(QStringLiteral("migration_report")); }

bool Database::openServer(const sqlsrv::Config &cfg, QString *err)
{
    clearSettingsCache();
    dropItemsCache();
    const QString e = sqlsrv::openServer(cfg, QSqlDatabase::defaultConnection, true, 10);
    if (!e.isEmpty()) {
        if (err) *err = e;
        return false;
    }
    dialect::setBackend(dialect::Backend::MySql);
    server_ = true;
    path_.clear();
    serverCfg_ = cfg;
    tagServerConnection();
    DbQuery q;
    // Túl régi szerveren a séma félúton elakadna (pl. MariaDB 10.1: generált oszlop, hosszú utf8mb4 indexek).
    if (q.exec("SELECT VERSION()") && q.next()) {
        const QString vp = sqlsrv::versionProblem(q.value(0).toString());
        q.finish();
        if (!vp.isEmpty()) {
            if (err) *err = vp;
            return false;
        }
    }
    q.finish();
    // Az Éter-séma verziója a schema_info táblában van (SQLite-nál: PRAGMA user_version).
    int version = 0;
    if (q.exec("SELECT 1 FROM information_schema.tables WHERE table_schema = DATABASE() AND table_name = 'schema_info'") && q.next()) {
        q.finish();
        if (q.exec("SELECT v FROM schema_info WHERE `k` = 'version'") && q.next()) version = q.value(0).toInt();
    } else {
        q.finish();
        // Üres szerver-adatbázis kell: ha vannak benne más táblák (nem Éter-séma), nem írunk bele. Kivétel egy korábbi,
        // félbeszakadt sémalétrehozás maradéka: csak az Éter sémájának táblái, mind üresen – ezeket eltakarítjuk.
        QStringList others;
        if (q.exec("SELECT table_name FROM information_schema.tables WHERE table_schema = DATABASE() AND table_name NOT LIKE 'eter\\_%'"))
            while (q.next()) others << q.value(0).toString();
        q.finish();
        if (!others.isEmpty()) {
            const QStringList ours = serverSchemaTables();
            bool leftover = true;
            for (const QString &t : std::as_const(others)) {
                if (!ours.contains(t)) { leftover = false; break; }
                if (!q.exec(QStringLiteral("SELECT COUNT(*) FROM `%1`").arg(t)) || !q.next() || q.value(0).toLongLong() > 0) leftover = false;
                q.finish();
                if (!leftover) break;
            }
            if (!leftover) {
                if (err) *err = TR("A szerver adatbázisa nem üres, és nem Éter-séma: nem írok bele. Adj meg egy üres adatbázist.");
                return false;
            }
            dropServerTables(others);
        }
    }
    q.finish();
    if (version == 0) {
        if (!createSchemaServer(err)) return false;
        version = kSchemaVersion;
    }
    if (version > kSchemaVersion) {
        if (err) *err = TR("A szerveren újabb Éter-séma van (%1), mint amit ez a program ismer (%2). Frissítsd az Étert.").arg(version).arg(kSchemaVersion);
        return false;
    }
    // A szerver sémájának frissítése (az SQLite-os migrációk megfelelői).
    migration_ = {};
    QHash<QString, qint64> before;
    const qint64 migStart = QDateTime::currentMSecsSinceEpoch();
    if (version < kSchemaVersion) {
        if (!backupBeforeMigration(version, err)) return false;
        before = tableCounts();
    }
    if (version == 32) {
        notifyMigrationVersion(version);
        QSqlQuery m;
        if (m.exec(QStringLiteral("ALTER TABLE ad_entries ADD COLUMN due_at BIGINT NULL"))
            && m.exec(QStringLiteral("ALTER TABLE ad_entries ADD COLUMN expired BIGINT NOT NULL DEFAULT 0"))
            && m.exec(QStringLiteral("UPDATE schema_info SET v = '33' WHERE k = 'version'")))
            version = 33;
    }
    if (version == 33) {
        notifyMigrationVersion(version);
        // A MariaDB séma-utasításai nem vonhatók vissza: ami egy megszakadt frissítésből már megvan, azt nem adja hozzá újra.
        QSqlQuery m;
        QSet<QString> have;
        if (m.exec(QStringLiteral("SELECT column_name FROM information_schema.columns WHERE table_schema = DATABASE() AND table_name = 'items'")))
            while (m.next()) have.insert(m.value(0).toString().toLower());
        bool ok = !have.isEmpty();
        const std::pair<const char *, const char *> add[] = {{"comment", "TEXT NOT NULL DEFAULT ('')"}, {"ending", "BIGINT NOT NULL DEFAULT 0"},
                                                             {"rest_h", "BIGINT NOT NULL DEFAULT 0"}, {"modified_at", "BIGINT NULL"}};
        for (const auto &[col, type] : add)
            if (ok && !have.contains(QLatin1String(col)))
                ok = m.exec(QStringLiteral("ALTER TABLE items ADD COLUMN `%1` %2").arg(QLatin1String(col), QLatin1String(type)));
        if (ok && m.exec(QStringLiteral("UPDATE schema_info SET v = '34' WHERE k = 'version'"))) version = 34;
    }
    if (version == 34) {
        notifyMigrationVersion(version);
        QSqlQuery m;
        QSet<QString> have;
        if (m.exec(QStringLiteral("SELECT column_name FROM information_schema.columns WHERE table_schema = DATABASE() AND table_name = 'items'")))
            while (m.next()) have.insert(m.value(0).toString().toLower());
        bool ok = !have.isEmpty();
        const std::pair<const char *, const char *> add[] = {{"cart_no", "BIGINT NOT NULL DEFAULT 0"},
                                                             {"version", "BIGINT NOT NULL DEFAULT 0"},
                                                             {"client", "TEXT NOT NULL DEFAULT ('')"},
                                                             {"talent", "TEXT NOT NULL DEFAULT ('')"},
                                                             {"out_cue", "TEXT NOT NULL DEFAULT ('')"},
                                                             {"coop_name", "TEXT NOT NULL DEFAULT ('')"},
                                                             {"coop_pct", "BIGINT NOT NULL DEFAULT 0"},
                                                             {"valid_days", "BIGINT NOT NULL DEFAULT 0"},
                                                             {"lufs", "DOUBLE NULL"},
                                                             {"peak_db", "DOUBLE NULL"},
                                                             {"gain_manual", "BIGINT NOT NULL DEFAULT 0"}};
        for (const auto &[col, type] : add)
            if (ok && !have.contains(QLatin1String(col)))
                ok = m.exec(QStringLiteral("ALTER TABLE items ADD COLUMN `%1` %2").arg(QLatin1String(col), QLatin1String(type)));
        if (ok) {
            // Egy megszakadt frissítés után az index már megvan: a hiba itt nem számít.
            if (!m.exec(QStringLiteral("SHOW INDEX FROM items WHERE Key_name = 'idx_items_cart'")) || !m.next())
                m.exec(QStringLiteral("CREATE INDEX idx_items_cart ON items(cart_no, version)"));
        }
        if (ok && m.exec(QStringLiteral("UPDATE schema_info SET v = '35' WHERE k = 'version'"))) version = 35;
    }
    if (version == 35) {
        notifyMigrationVersion(version);
        // Az oszlop CHECK feltétele a MODIFY-jal együtt cserélődik.
        QSqlQuery m;
        if (m.exec(QStringLiteral("ALTER TABLE playlists MODIFY hour BIGINT NOT NULL CHECK (hour BETWEEN 0 AND 24)"))
            && m.exec(QStringLiteral("UPDATE schema_info SET v = '36' WHERE k = 'version'")))
            version = 36;
    }
    if (version == 36) {
        notifyMigrationVersion(version);
        QSqlQuery m;
        auto addColumn = [&m](const char *table, const char *col, const char *type) {
            // Egy megszakadt frissítés után az oszlop már megvan.
            if (m.exec(QStringLiteral("SHOW COLUMNS FROM %1 LIKE '%2'").arg(QLatin1String(table), QLatin1String(col))) && m.next()) return true;
            return m.exec(QStringLiteral("ALTER TABLE %1 ADD COLUMN %2 %3").arg(QLatin1String(table), QLatin1String(col), QLatin1String(type)));
        };
        if (addColumn("playlists", "reserved", "BIGINT NOT NULL DEFAULT 0") && addColumn("playlist_entries", "aside", "BIGINT NOT NULL DEFAULT 0")
            && addColumn("timed_events", "program", "TEXT NOT NULL DEFAULT ('')")
            && m.exec(QStringLiteral("CREATE TABLE IF NOT EXISTS programs (id BIGINT NOT NULL AUTO_INCREMENT PRIMARY KEY, group_id BIGINT NOT NULL, "
                                     "name TEXT NOT NULL, start_at BIGINT NOT NULL, end_at BIGINT NOT NULL, "
                                     "status VARCHAR(32) NOT NULL DEFAULT 'planned' CHECK (status IN ('planned','running','done','cancelled')), "
                                     "settings TEXT NOT NULL DEFAULT (''), progress TEXT NOT NULL DEFAULT (''), missed TEXT NOT NULL DEFAULT (''), "
                                     "moved TEXT NOT NULL DEFAULT ('')) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4 COLLATE=utf8mb4_bin"))
            && m.exec(QStringLiteral("UPDATE schema_info SET v = '37' WHERE k = 'version'")))
            version = 37;
    }
    if (version == 37) {
        notifyMigrationVersion(version);
        QSqlQuery m;
        auto addColumn = [&m](const char *table, const char *col, const char *type) {
            if (m.exec(QStringLiteral("SHOW COLUMNS FROM %1 LIKE '%2'").arg(QLatin1String(table), QLatin1String(col))) && m.next()) return true;
            return m.exec(QStringLiteral("ALTER TABLE %1 ADD COLUMN %2 %3").arg(QLatin1String(table), QLatin1String(col), QLatin1String(type)));
        };
        bool ok = true;
        for (const char *t : {"playlists", "playlist_entries"})
            ok = ok && addColumn(t, "locked", "BIGINT NOT NULL DEFAULT 0") && addColumn(t, "lock_info", "TEXT NOT NULL DEFAULT ('')");
        if (ok
            && m.exec(QStringLiteral("CREATE TABLE IF NOT EXISTS log_versions (id BIGINT NOT NULL AUTO_INCREMENT PRIMARY KEY, air_date VARCHAR(10) NOT NULL, "
                                     "made_at BIGINT NOT NULL, kind TEXT NOT NULL, label TEXT NOT NULL DEFAULT (''), who TEXT NOT NULL DEFAULT (''), "
                                     "data LONGBLOB NOT NULL) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4 COLLATE=utf8mb4_bin"))
            && m.exec(QStringLiteral("UPDATE schema_info SET v = '38' WHERE k = 'version'")))
            version = 38;
    }
    if (version == 38) {
        notifyMigrationVersion(version);
        QSqlQuery m;
        const bool have = m.exec(QStringLiteral("SHOW COLUMNS FROM carts LIKE 'loop_play'")) && m.next();
        if ((have || m.exec(QStringLiteral("ALTER TABLE carts ADD COLUMN loop_play BIGINT NOT NULL DEFAULT 0")))
            && m.exec(QStringLiteral("UPDATE schema_info SET v = '39' WHERE k = 'version'")))
            version = 39;
    }
    if (version == 39) {
        notifyMigrationVersion(version);
        QSqlQuery m;
        const QString tail = QStringLiteral(" ENGINE=InnoDB DEFAULT CHARSET=utf8mb4 COLLATE=utf8mb4_bin");
        if (m.exec(QStringLiteral("CREATE TABLE IF NOT EXISTS cart_numbers (cart_no BIGINT NOT NULL, version BIGINT NOT NULL DEFAULT 0, item_id BIGINT NULL, "
                                  "title TEXT NOT NULL DEFAULT (''), note TEXT NOT NULL DEFAULT (''), who TEXT NOT NULL DEFAULT (''), "
                                  "released_at BIGINT NOT NULL DEFAULT 0, PRIMARY KEY (cart_no, version), KEY idx_cart_numbers_item (item_id), "
                                  "FOREIGN KEY (item_id) REFERENCES items(id) ON DELETE SET NULL)") + tail)
            && m.exec(QStringLiteral("CREATE TABLE IF NOT EXISTS cart_history (id BIGINT NOT NULL AUTO_INCREMENT PRIMARY KEY, made_at BIGINT NOT NULL, "
                                     "who TEXT NOT NULL DEFAULT (''), label TEXT NOT NULL DEFAULT (''), data LONGBLOB NOT NULL, undone BIGINT NOT NULL DEFAULT 0)") + tail)
            && m.exec(QStringLiteral("UPDATE schema_info SET v = '40' WHERE k = 'version'")))
            version = 40;
    }
    if (version == 40) {
        notifyMigrationVersion(version);
        QSqlQuery m;
        auto addColumn = [&m](const char *table, const char *col, const char *type) {
            if (m.exec(QStringLiteral("SHOW COLUMNS FROM %1 LIKE '%2'").arg(QLatin1String(table), QLatin1String(col))) && m.next()) return true;
            return m.exec(QStringLiteral("ALTER TABLE %1 ADD COLUMN %2 %3").arg(QLatin1String(table), QLatin1String(col), QLatin1String(type)));
        };
        if (addColumn("items", "rot_weight", "BIGINT NOT NULL DEFAULT 1") && addColumn("playlist_entries", "rot", "BIGINT NOT NULL DEFAULT 0")
            && m.exec(QStringLiteral("CREATE TABLE IF NOT EXISTS cart_rotation (cart_no BIGINT NOT NULL PRIMARY KEY, mode VARCHAR(16) NOT NULL DEFAULT 'off', "
                                     "no_repeat BIGINT NOT NULL DEFAULT 0, fallback VARCHAR(16) NOT NULL DEFAULT 'skip', other_no BIGINT NOT NULL DEFAULT 0, "
                                     "state TEXT NOT NULL DEFAULT ('')) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4 COLLATE=utf8mb4_bin"))
            && m.exec(QStringLiteral("UPDATE schema_info SET v = '41' WHERE k = 'version'")))
            version = 41;
    }
    if (version == 41) {
        notifyMigrationVersion(version);
        QSqlQuery m;
        const bool have = m.exec(QStringLiteral("SHOW COLUMNS FROM items LIKE 'auto_intro_conf'")) && m.next();
        if ((have || m.exec(QStringLiteral("ALTER TABLE items ADD COLUMN auto_intro_conf BIGINT")))
            && m.exec(QStringLiteral("UPDATE schema_info SET v = '42' WHERE k = 'version'")))
            version = 42;
    }
    if (version == 42) {
        notifyMigrationVersion(version);
        // A régi feltétel (elem vagy playlist) neve szerverenként más: a tábla leírásából derül ki.
        QSqlQuery m;
        bool ok = (m.exec(QStringLiteral("SHOW COLUMNS FROM timed_events LIKE 'category_id'")) && m.next())
                  || m.exec(QStringLiteral("ALTER TABLE timed_events ADD COLUMN category_id BIGINT NULL, "
                                           "ADD FOREIGN KEY (category_id) REFERENCES categories(id) ON DELETE CASCADE"));
        QString create;
        if (ok && m.exec(QStringLiteral("SHOW CREATE TABLE timed_events")) && m.next()) create = m.value(1).toString();
        ok = ok && !create.isEmpty();
        bool have = false;
        static const QRegularExpression named(QStringLiteral("CONSTRAINT `([^`]+)` CHECK"));
        for (const QString &line : create.split(QLatin1Char('\n'))) {
            if (!line.contains(QLatin1String("CHECK")) || !line.contains(QLatin1String("saved_playlist_id"))) continue;
            if (line.contains(QLatin1String("category_id"))) {
                have = true;
                continue;
            }
            const QString name = named.match(line).captured(1);
            ok = ok && !name.isEmpty()
                 && (m.exec(QStringLiteral("ALTER TABLE timed_events DROP CONSTRAINT `%1`").arg(name))
                     || m.exec(QStringLiteral("ALTER TABLE timed_events DROP CHECK `%1`").arg(name)));
        }
        if (ok && !have)
            ok = m.exec(QStringLiteral("ALTER TABLE timed_events ADD CHECK ((item_id IS NOT NULL) + (saved_playlist_id IS NOT NULL) + (category_id IS NOT NULL) = 1)"));
        if (ok && m.exec(QStringLiteral("UPDATE schema_info SET v = '43' WHERE k = 'version'"))) version = 43;
        else elog::error(QStringLiteral("Adatbázis"), QStringLiteral("43. séma: %1").arg(m.lastError().text()));
    }
    if (version == 43) {
        notifyMigrationVersion(version);
        QSqlQuery m;
        const bool ok = (m.exec(QStringLiteral("SHOW COLUMNS FROM ad_campaigns LIKE 'category_id'")) && m.next())
                        || m.exec(QStringLiteral("ALTER TABLE ad_campaigns ADD COLUMN category_id BIGINT NULL, "
                                                 "ADD FOREIGN KEY (category_id) REFERENCES categories(id) ON DELETE SET NULL"));
        if (ok && m.exec(QStringLiteral("UPDATE schema_info SET v = '44' WHERE k = 'version'"))) version = 44;
        else elog::error(QStringLiteral("Adatbázis"), QStringLiteral("44. séma: %1").arg(m.lastError().text()));
    }
    if (version == 44) {
        notifyMigrationVersion(version);
        QSqlQuery m;
        auto has = [&m](const QString &table, const QString &col) {
            return m.exec(QStringLiteral("SHOW COLUMNS FROM %1 LIKE '%2'").arg(table, col)) && m.next();
        };
        // Lépésenként, a már meglévőt kihagyva: egy félbeszakadt frissítés folytatható.
        bool ok = true;
        for (const char *c : {"hook_in_ms", "hook_out_ms"})
            if (ok && !has(QStringLiteral("items"), QLatin1String(c))) ok = m.exec(QStringLiteral("ALTER TABLE items ADD COLUMN %1 BIGINT NULL").arg(QLatin1String(c)));
        static const char *plain[][2] = {{"hook_count", "0"}, {"hook_len_s", "8"}, {"hook_marked", "0"}};
        for (const auto &c : plain)
            if (ok && !has(QStringLiteral("clock_slots"), QLatin1String(c[0])))
                ok = m.exec(QStringLiteral("ALTER TABLE clock_slots ADD COLUMN %1 BIGINT NOT NULL DEFAULT %2").arg(QLatin1String(c[0]), QLatin1String(c[1])));
        static const char *refs[][2] = {{"hook_intro_item", "items"}, {"hook_intro_category_id", "categories"}, {"hook_sfx_item", "items"},
                                        {"hook_sfx_category_id", "categories"}, {"hook_outro_item", "items"}, {"hook_outro_category_id", "categories"}};
        for (const auto &c : refs)
            if (ok && !has(QStringLiteral("clock_slots"), QLatin1String(c[0])))
                ok = m.exec(QStringLiteral("ALTER TABLE clock_slots ADD COLUMN %1 BIGINT NULL, ADD FOREIGN KEY (%1) REFERENCES %2(id) ON DELETE SET NULL")
                                .arg(QLatin1String(c[0]), QLatin1String(c[1])));
        ok = ok && m.exec(QStringLiteral("CREATE TABLE IF NOT EXISTS hook_promos (item_id BIGINT NOT NULL PRIMARY KEY, hook_count BIGINT NOT NULL DEFAULT 3, "
                                         "len_s BIGINT NOT NULL DEFAULT 8, marked BIGINT NOT NULL DEFAULT 0, intro_item BIGINT NULL, sfx_item BIGINT NULL, "
                                         "outro_item BIGINT NULL, sig TEXT NOT NULL DEFAULT (''), "
                                         "FOREIGN KEY (item_id) REFERENCES items(id) ON DELETE CASCADE, FOREIGN KEY (intro_item) REFERENCES items(id) ON DELETE SET NULL, "
                                         "FOREIGN KEY (sfx_item) REFERENCES items(id) ON DELETE SET NULL, FOREIGN KEY (outro_item) REFERENCES items(id) ON DELETE SET NULL"
                                         ") ENGINE=InnoDB DEFAULT CHARSET=utf8mb4 COLLATE=utf8mb4_bin"));
        if (ok && m.exec(QStringLiteral("UPDATE schema_info SET v = '45' WHERE k = 'version'"))) version = 45;
        else elog::error(QStringLiteral("Adatbázis"), QStringLiteral("45. séma: %1").arg(m.lastError().text()));
    }
    if (version == 45) {
        notifyMigrationVersion(version);
        QSqlQuery m;
        auto has = [&m](const QString &table, const QString &col) {
            return m.exec(QStringLiteral("SHOW COLUMNS FROM %1 LIKE '%2'").arg(table, col)) && m.next();
        };
        // Lépésenként, a már meglévőt kihagyva: egy félbeszakadt frissítés folytatható.
        bool ok = m.exec(QStringLiteral("CREATE TABLE IF NOT EXISTS ad_groups (id BIGINT NOT NULL AUTO_INCREMENT PRIMARY KEY, name TEXT NOT NULL, color TEXT NOT NULL DEFAULT ('#5cb0ff'), "
                                        "max_s BIGINT NOT NULL DEFAULT 180, max_n BIGINT NOT NULL DEFAULT 6, ad_intro_item BIGINT NULL, ad_outro_item BIGINT NULL, "
                                        "hard BIGINT NOT NULL DEFAULT 0, FOREIGN KEY (ad_intro_item) REFERENCES items(id) ON DELETE SET NULL, "
                                        "FOREIGN KEY (ad_outro_item) REFERENCES items(id) ON DELETE SET NULL) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4 COLLATE=utf8mb4_bin"));
        static const char *refs[][2] = {{"ad_campaigns", "RESTRICT"}, {"ad_places", "CASCADE"}, {"clock_slots", "CASCADE"}};
        for (const auto &c : refs)
            if (ok && !has(QLatin1String(c[0]), QStringLiteral("ad_group_id")))
                ok = m.exec(QStringLiteral("ALTER TABLE %1 ADD COLUMN ad_group_id BIGINT NULL, ADD FOREIGN KEY (ad_group_id) REFERENCES ad_groups(id) ON DELETE %2")
                                .arg(QLatin1String(c[0]), QLatin1String(c[1])));
        if (ok && !has(QStringLiteral("items"), QStringLiteral("request_count")))
            ok = m.exec(QStringLiteral("ALTER TABLE items ADD COLUMN request_count BIGINT NOT NULL DEFAULT 0"))
                 && m.exec(QStringLiteral("UPDATE items i JOIN (SELECT item_id, COUNT(*) AS n FROM web_requests WHERE status <> 'invalid' GROUP BY item_id) r ON r.item_id = i.id "
                                          "SET i.request_count = r.n"));
        if (ok && m.exec(QStringLiteral("UPDATE schema_info SET v = '46' WHERE k = 'version'"))) version = 46;
        else elog::error(QStringLiteral("Adatbázis"), QStringLiteral("46. séma: %1").arg(m.lastError().text()));
    }
    if (version == 46) {
        notifyMigrationVersion(version);
        QSqlQuery m;
        const bool has = m.exec(QStringLiteral("SHOW COLUMNS FROM cartwalls LIKE 'owner'")) && m.next();
        if ((has || m.exec(QStringLiteral("ALTER TABLE cartwalls ADD COLUMN owner VARCHAR(64) NOT NULL DEFAULT ''")))
            && m.exec(QStringLiteral("UPDATE schema_info SET v = '47' WHERE k = 'version'")))
            version = 47;
        else elog::error(QStringLiteral("Adatbázis"), QStringLiteral("47. séma: %1").arg(m.lastError().text()));
    }
    if (version == 47) {
        notifyMigrationVersion(version);
        QSqlQuery m;
        static const char *cols[][2] = {{"target_s", "BIGINT NOT NULL DEFAULT 0"}, {"tol_s", "BIGINT NOT NULL DEFAULT 5"},
                                        {"fill", "BIGINT NOT NULL DEFAULT 0"}, {"fill_pos", "BIGINT NOT NULL DEFAULT 0"},
                                        {"fill_src", "TEXT NOT NULL DEFAULT ('')"}};
        bool ok = true;
        for (const auto &c : cols) {
            const bool has = m.exec(QStringLiteral("SHOW COLUMNS FROM ad_groups LIKE '%1'").arg(QLatin1String(c[0]))) && m.next();
            if (ok && !has) ok = m.exec(QStringLiteral("ALTER TABLE ad_groups ADD COLUMN %1 %2").arg(QLatin1String(c[0]), QLatin1String(c[1])));
        }
        if (ok && m.exec(QStringLiteral("UPDATE schema_info SET v = '48' WHERE k = 'version'"))) version = 48;
        else elog::error(QStringLiteral("Adatbázis"), QStringLiteral("48. séma: %1").arg(m.lastError().text()));
    }
    if (version == 48) {
        notifyMigrationVersion(version);
        QSqlQuery m;
        static const char *cols[][3] = {{"clock_slots", "hook_pick", "BIGINT NOT NULL DEFAULT 0"}, {"clock_slots", "hook_window", "BIGINT NOT NULL DEFAULT 60"},
                                        {"clock_slots", "hook_skip", "BIGINT NOT NULL DEFAULT 0"}, {"clock_slots", "hook_uniq", "BIGINT NOT NULL DEFAULT 0"},
                                        {"hook_promos", "pick", "BIGINT NOT NULL DEFAULT 0"}, {"hook_promos", "window_min", "BIGINT NOT NULL DEFAULT 60"},
                                        {"hook_promos", "skip_n", "BIGINT NOT NULL DEFAULT 0"}, {"hook_promos", "uniq", "BIGINT NOT NULL DEFAULT 0"},
                                        {"hook_promos", "picked", "TEXT NOT NULL DEFAULT ('')"}};
        bool ok = true;
        for (const auto &c : cols) {
            const bool has = m.exec(QStringLiteral("SHOW COLUMNS FROM %1 LIKE '%2'").arg(QLatin1String(c[0]), QLatin1String(c[1]))) && m.next();
            if (ok && !has) ok = m.exec(QStringLiteral("ALTER TABLE %1 ADD COLUMN %2 %3").arg(QLatin1String(c[0]), QLatin1String(c[1]), QLatin1String(c[2])));
        }
        if (ok && m.exec(QStringLiteral("UPDATE schema_info SET v = '49' WHERE k = 'version'"))) version = 49;
        else elog::error(QStringLiteral("Adatbázis"), QStringLiteral("49. séma: %1").arg(m.lastError().text()));
    }
    if (migration_.from && version == kSchemaVersion) finishMigration(before, migStart);
    if (version < kSchemaVersion) {
        if (err) *err = TR("A szerver Éter-sémája (%1) régebbi, mint amit ez a program ismer (%2), és nincs hozzá frissítés.").arg(version).arg(kSchemaVersion);
        return false;
    }
    ensureServerExtras();
    // A takarítás (housekeeping) az író gép eldöntése után jön: Database::serverHousekeeping().
    return true;
}

// A kapcsolat megjelölése: a változásnapló triggerei így tudják, melyik változás az Éteré (ezé a gépé).
void Database::tagServerConnection()
{
    QSqlQuery t;
    t.prepare(QStringLiteral("SET @eter_client = ?"));
    t.addBindValue(sqlsrv::clientId());
    t.exec();
}

// Újrakapcsolódás kiesés után (a fő kapcsolat újranyitása, megjelölése).
bool Database::reconnectServer(QString *err)
{
    {
        QSqlDatabase d = QSqlDatabase::database(QSqlDatabase::defaultConnection, false);
        if (d.isOpen()) d.close();
    }
    const QString e = sqlsrv::openServer(serverCfg_, QSqlDatabase::defaultConnection, true, 10);
    if (!e.isEmpty()) {
        if (err) *err = e;
        return false;
    }
    tagServerConnection();
    return true;
}

// A külső változások követése és az író gép zárja (csak a szerveren; a helyi SQLite-ban nincs rájuk szükség).
// Változásnapló: a hangtár és az ütemezés tábláinak minden módosításáról egy sor (melyik tábla, ki írta). Ha a szerver
// nem engedi a triggereket (jogosultság, bináris napló), a figyelő a táblák ellenőrzőösszegét nézi.
const QStringList &Database::watchedTables()
{
    static const QStringList l{QStringLiteral("categories"), QStringLiteral("items"), QStringLiteral("item_categories"),
                               QStringLiteral("clocks"), QStringLiteral("clock_slots"), QStringLiteral("clock_slot_weights"),
                               QStringLiteral("clock_injects"), QStringLiteral("week_grids"), QStringLiteral("week_grid_periods"),
                               QStringLiteral("week_grid"), QStringLiteral("grid_overrides"), QStringLiteral("transitions"),
                               QStringLiteral("saved_playlists"), QStringLiteral("saved_playlist_items"), QStringLiteral("cartwalls"),
                               QStringLiteral("carts"), QStringLiteral("timed_events"), QStringLiteral("ad_campaigns"),
                               QStringLiteral("ad_campaign_spots"), QStringLiteral("ad_groups"), QStringLiteral("ad_places")};
    return l;
}

void Database::ensureServerExtras()
{
    QSqlQuery q;
    q.exec(QStringLiteral("CREATE TABLE IF NOT EXISTS change_log (id BIGINT NOT NULL AUTO_INCREMENT PRIMARY KEY, tbl VARCHAR(64) NOT NULL, "
                          "row_id BIGINT NULL, origin VARCHAR(64) NOT NULL DEFAULT '', at TIMESTAMP NOT NULL DEFAULT CURRENT_TIMESTAMP, "
                          "KEY ix_change_log_at (at)) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4 COLLATE=utf8mb4_bin"));
    // 0.105–0.107: a táblák utf8mb4_unicode_ci rendezéssel készültek (a kis- és nagybetű, az ékezet nem számított, így
    // például a „Pop” és a „Póp” kategória ütközött). Az SQLite-tal egyezően: bináris összevetés.
    {
        QStringList conv;
        if (q.exec(QStringLiteral("SELECT table_name FROM information_schema.tables WHERE table_schema = DATABASE() AND table_type = 'BASE TABLE' "
                                  "AND table_collation <> 'utf8mb4_bin' AND table_name NOT LIKE 'eter\\_%'")))
            while (q.next()) conv << q.value(0).toString();
        for (const QString &t : conv)
            if (!q.exec(QStringLiteral("ALTER TABLE `%1` CONVERT TO CHARACTER SET utf8mb4 COLLATE utf8mb4_bin").arg(t)))
                qWarning("A(z) %s tábla rendezése nem módosítható: %s", qPrintable(t), qPrintable(q.lastError().text()));
    }
    // 0.106.0-ás szerver: még nincs row_id oszlop.
    if (q.exec(QStringLiteral("SELECT COUNT(*) FROM information_schema.columns WHERE table_schema = DATABASE() AND table_name = 'change_log' "
                              "AND column_name = 'row_id'")) && q.next() && q.value(0).toInt() == 0)
        q.exec(QStringLiteral("ALTER TABLE change_log ADD COLUMN row_id BIGINT NULL AFTER tbl"));
    q.exec(QStringLiteral("CREATE TABLE IF NOT EXISTS writer_lock (id INT NOT NULL PRIMARY KEY, client_id VARCHAR(64) NOT NULL DEFAULT '', "
                          "client_name VARCHAR(255) NOT NULL DEFAULT '', heartbeat BIGINT NOT NULL DEFAULT 0) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4 COLLATE=utf8mb4_bin"));
    q.exec(QStringLiteral("INSERT IGNORE INTO writer_lock (id) VALUES (1)"));
    QSet<QString> have;
    QStringList old;
    if (q.exec(QStringLiteral("SELECT trigger_name FROM information_schema.triggers WHERE trigger_schema = DATABASE()")))
        while (q.next()) {
            const QString n = q.value(0).toString();
            have.insert(n);
            if (n.startsWith(QLatin1String("eter_chg_"))) old << n;     // 0.106.0: sorazonosító nélküli triggerek
        }
    for (const QString &n : old) q.exec(QStringLiteral("DROP TRIGGER IF EXISTS %1").arg(n));
    bool ok = true;
    for (const QString &t : watchedTables()) {
        // A hangtárnál az elem azonosítója is: így csak a változott elemeket kell újraolvasni (nagy hangtárnál ez számít).
        const char *rowCol = t == QLatin1String("items") ? "id" : t == QLatin1String("item_categories") ? "item_id" : nullptr;
        for (const char *ev : {"INSERT", "UPDATE", "DELETE"}) {
            const QString name = QStringLiteral("eter_chg2_%1_%2").arg(t, QString::fromLatin1(ev).left(3).toLower());
            if (have.contains(name)) continue;
            const QString rec = QLatin1String(qstrcmp(ev, "DELETE") == 0 ? "OLD" : "NEW");
            const QString rowExpr = rowCol ? rec + QLatin1Char('.') + QLatin1String(rowCol) : QStringLiteral("NULL");
            if (!q.exec(QStringLiteral("CREATE TRIGGER %1 AFTER %2 ON %3 FOR EACH ROW INSERT INTO change_log (tbl, row_id, origin) "
                                       "VALUES ('%3', %4, COALESCE(@eter_client, ''))").arg(name, QString::fromLatin1(ev), t, rowExpr))) {
                ok = false;
                qWarning("A változásnapló triggerei nem hozhatók létre (%s); a külső változásokat az ellenőrzőösszeg jelzi.",
                         qPrintable(q.lastError().text()));
                break;
            }
        }
        if (!ok) break;
    }
    if (!ok) {
        // Trigger nélkül: a hangtár két nagy táblájára egy, a szerver által magától frissített időbélyeg-oszlop (ehhez nem kell
        // trigger-jog); a figyelő így a nagy táblákon is csak a változott sorokat olvassa. A kis táblákat ellenőrzőösszeg figyeli.
        for (const char *t : {"items", "item_categories"}) {
            if (q.exec(QStringLiteral("SELECT COUNT(*) FROM information_schema.columns WHERE table_schema = DATABASE() AND table_name = '%1' "
                                      "AND column_name = 'eter_mod'").arg(QLatin1String(t))) && q.next() && q.value(0).toInt() == 0
                && !q.exec(QStringLiteral("ALTER TABLE %1 ADD COLUMN eter_mod TIMESTAMP(6) NOT NULL DEFAULT CURRENT_TIMESTAMP(6) "
                                          "ON UPDATE CURRENT_TIMESTAMP(6), ADD KEY ix_%1_eter_mod (eter_mod)").arg(QLatin1String(t))))
                qWarning("Az időbélyeg-oszlop nem hozható létre (%s): a hangtár változásait az ellenőrzőösszeg jelzi.", qPrintable(q.lastError().text()));
        }
    }
    changeTracking_ = ok ? QStringLiteral("triggers") : QStringLiteral("checksum");
}

Database::WriterInfo Database::writerInfo()
{
    WriterInfo w;
    QSqlQuery q;
    if (q.exec(QStringLiteral("SELECT client_id, client_name, heartbeat, UNIX_TIMESTAMP() FROM writer_lock WHERE id = 1")) && q.next()) {
        w.id = q.value(0).toString();
        w.name = q.value(1).toString();
        w.heartbeat = q.value(2).toLongLong();
        w.age = q.value(3).toLongLong() - w.heartbeat;
    }
    return w;
}

bool Database::claimWriter()
{
    QSqlQuery q;
    q.prepare(QStringLiteral("UPDATE writer_lock SET client_id = ?, client_name = ?, heartbeat = UNIX_TIMESTAMP() WHERE id = 1"));
    q.addBindValue(sqlsrv::clientId());
    q.addBindValue(sqlsrv::clientName());
    return q.exec();
}

bool Database::createSchemaServer(QString *err)
{
    QFile f(":/schema_mysql.sql");
    if (!f.open(QIODevice::ReadOnly)) {
        if (err) *err = TR("A séma nem olvasható");
        return false;
    }
    QString sql;
    for (const QString &line : QString::fromUtf8(f.readAll()).split('\n')) {
        const int c = line.indexOf("-- ");
        sql += (c >= 0 ? line.left(c) : line) + '\n';
    }
    DbQuery q;
    QStringList created;
    static const QRegularExpression createRe(QStringLiteral("^CREATE TABLE (?:IF NOT EXISTS )?`?(\\w+)`?"));
    for (const QString &stmt : sql.split(';', Qt::SkipEmptyParts)) {
        const QString s = stmt.trimmed();
        if (s.isEmpty()) continue;
        if (!q.exec(s)) {
            if (err) *err = q.lastError().text() + "\n" + s.left(80);
            q.finish();
            dropServerTables(created);   // ne maradjon félkész séma: a következő próba üres adatbázist találjon
            return false;
        }
        if (const auto m = createRe.match(s); m.hasMatch()) created << m.captured(1);
    }
    return true;
}

// Az Éter szerver-sémájának táblái (a schema_mysql.sql-ből).
QStringList Database::serverSchemaTables()
{
    QStringList out;
    QFile f(":/schema_mysql.sql");
    if (!f.open(QIODevice::ReadOnly)) return out;
    static const QRegularExpression re(QStringLiteral("^CREATE TABLE (?:IF NOT EXISTS )?`?(\\w+)`?"), QRegularExpression::MultilineOption);
    auto it = re.globalMatch(QString::fromUtf8(f.readAll()));
    while (it.hasNext()) out << it.next().captured(1);
    return out;
}

void Database::dropServerTables(const QStringList &tables)
{
    if (tables.isEmpty()) return;
    QSqlQuery q;
    q.exec(QStringLiteral("SET FOREIGN_KEY_CHECKS = 0"));
    for (int i = tables.size() - 1; i >= 0; --i) q.exec(QStringLiteral("DROP TABLE IF EXISTS `%1`").arg(tables.at(i)));
    q.exec(QStringLiteral("SET FOREIGN_KEY_CHECKS = 1"));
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
    DbQuery q;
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
    // Előző futásból megmaradt, már nem várakozó sorok törlése; ami szólt, azt a napló őrzi.
    DbQuery q;
    q.exec("INSERT INTO ad_schedule_hist (campaign_id, item_id, air_date, hour, block, status) "
           "SELECT a.campaign_id, pe.item_id, p.air_date, p.hour, COALESCE(pe.group_name, ''), "
           "CASE WHEN a.expired = 1 THEN 'expired' ELSE pe.status END FROM playlist_entries pe "
           "JOIN playlists p ON p.id = pe.playlist_id JOIN ad_entries a ON a.entry_id = pe.id WHERE pe.status <> 'pending'");
    q.exec("DELETE FROM playlist_entries WHERE status <> 'pending'");
    q.exec("DELETE FROM playlists WHERE id NOT IN (SELECT DISTINCT playlist_id FROM playlist_entries) "
           "AND generated_at IS NULL AND reserved = 0 AND locked = 0");
    q.exec(QStringLiteral("DELETE FROM log_versions WHERE made_at < %1").arg(QDateTime::currentSecsSinceEpoch() - 30 * 86400));
    q.exec(QStringLiteral("DELETE FROM programs WHERE status IN ('done','cancelled') AND end_at < %1").arg(QDateTime::currentSecsSinceEpoch() - 30 * 86400));
    q.exec("UPDATE play_log SET ended_at = started_at, end_reason = 'error' WHERE ended_at IS NULL");
    // Lezárt számkérések egy hét után; a playlistből közben kikerült sorokra mutató kérés „kivéve” lesz.
    q.exec(QStringLiteral("DELETE FROM web_requests WHERE status NOT IN ('pending','queued') AND updated_at < %1")
               .arg(QDateTime::currentSecsSinceEpoch() - 7 * 86400));
    cartno::reconcile(this);
}

// ---- Számkérések a weboldalról ----

static WebRequest readWebRequest(const DbQuery &q)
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
    DbQuery q;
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
    const int id = q.lastInsertId().toInt();
    // A lezárt kérések egy hét után törlődnek, ezért a számuk az elemnél marad meg.
    if (r.itemId > 0 && r.status != QLatin1String("invalid")) {
        DbQuery n;
        n.prepare("UPDATE items SET request_count = request_count + 1 WHERE id = ?");
        n.addBindValue(r.itemId);
        run(n);
    }
    return id;
}

WebRequest Database::webRequestByRemote(int remoteId)
{
    DbQuery q;
    q.prepare(QStringLiteral("SELECT %1 FROM web_requests WHERE remote_id = ?").arg(kWebRequestColumns));
    q.addBindValue(remoteId);
    if (q.exec() && q.next()) return readWebRequest(q);
    return {};
}

QVector<WebRequest> Database::webRequests(const QStringList &statuses)
{
    QVector<WebRequest> out;
    DbQuery q;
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
    DbQuery q;
    q.prepare(entryId >= 0 ? "UPDATE web_requests SET status = ?, updated_at = ?, entry_id = ? WHERE id = ?"
                           : "UPDATE web_requests SET status = ?, updated_at = ? WHERE id = ?");
    q.addBindValue(status);
    q.addBindValue(QDateTime::currentSecsSinceEpoch());
    if (entryId >= 0) q.addBindValue(entryId);
    q.addBindValue(id);
    q.exec();
}

void Database::setSetting(const QString &key, const QString &value)
{
    const bool tell = settingHook && setting(key, QStringLiteral("\x01")) != value;      // a változatlan érték nem módosítás
    DbQuery q;
    q.prepare("INSERT INTO settings (key, value) VALUES (?, ?) ON CONFLICT(key) DO UPDATE SET value = excluded.value");
    q.addBindValue(key);
    // A null QString NULL-ként kötődik, a value oszlop pedig NOT NULL: üres szövegként mentjük.
    q.addBindValue(value.isNull() ? QStringLiteral("") : value);
    run(q);
    QMutexLocker lock(&settingsMx_);
    settingsCache_.insert(key, {true, value.isNull() ? QStringLiteral("") : value, QDateTime::currentMSecsSinceEpoch()});
    lock.unlock();
    if (tell) settingHook(key, value);
}

// A beállítások rövid ideig a memóriából jönnek. Sok számítás (például a fix pontok igazítása, amely több ezer
// lehetőséget próbál végig, vagy a playlist minden sora másodpercenként) ugyanazt a beállítást olvassa; külső szerveren
// minden olvasás egy hálózati oda-vissza út volt, így egy igazítás percekig megállíthatta a felületet. Más gépek és
// külső programok változtatásai legfeljebb 5 mp múlva látszanak. Ha a szerver nem érhető el, a legutóbbi érték marad.
QString Database::setting(const QString &key, const QString &fallback)
{
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    {
        QMutexLocker lock(&settingsMx_);
        const auto it = settingsCache_.constFind(key);
        if (it != settingsCache_.constEnd() && now - it->at < 5000) return it->found ? it->value : fallback;
    }
    DbQuery q;
    q.prepare("SELECT value FROM settings WHERE key = ?");
    q.addBindValue(key);
    if (!run(q)) {
        QMutexLocker lock(&settingsMx_);
        const auto it = settingsCache_.constFind(key);
        return it != settingsCache_.constEnd() && it->found ? it->value : fallback;
    }
    const bool found = q.next();
    const QString value = found ? q.value(0).toString() : QString();
    QMutexLocker lock(&settingsMx_);
    settingsCache_.insert(key, {found, value, now});
    return found ? value : fallback;
}

QString Database::sharedSetting(const QString &key, bool *ok)
{
    if (ok) *ok = false;
    if (server_ && dialect::offline()) return {};
    QSqlQuery q;
    q.prepare(server_ ? QStringLiteral("SELECT value FROM settings WHERE `key` = ?") : QStringLiteral("SELECT value FROM settings WHERE key = ?"));
    q.addBindValue(key);
    if (!q.exec()) return {};
    if (ok) *ok = true;
    const bool found = q.next();
    const QString v = found ? q.value(0).toString() : QString();
    QMutexLocker lock(&settingsMx_);
    settingsCache_.insert(key, {found, v, QDateTime::currentMSecsSinceEpoch()});
    return v;
}

bool Database::setSharedSetting(const QString &key, const QString &value, QString *err)
{
    if (server_ && dialect::offline()) {
        if (err) *err = TR("Az adatbázis most nem érhető el.");
        return false;
    }
    QSqlQuery q;            // nem DbQuery: a csak olvasó mód ezekre nem vonatkozik
    q.prepare(server_ ? QStringLiteral("INSERT INTO settings (`key`, value) VALUES (?, ?) ON DUPLICATE KEY UPDATE value = VALUES(value)")
                      : QStringLiteral("INSERT INTO settings (key, value) VALUES (?, ?) ON CONFLICT(key) DO UPDATE SET value = excluded.value"));
    q.addBindValue(key);
    q.addBindValue(value.isNull() ? QStringLiteral("") : value);
    if (!q.exec()) {
        if (err) *err = q.lastError().text();
        return false;
    }
    QMutexLocker lock(&settingsMx_);
    settingsCache_.insert(key, {true, value, QDateTime::currentMSecsSinceEpoch()});
    return true;
}

bool Database::removeSharedSetting(const QString &key)
{
    if (server_ && dialect::offline()) return false;
    QSqlQuery q;
    q.prepare(server_ ? QStringLiteral("DELETE FROM settings WHERE `key` = ?") : QStringLiteral("DELETE FROM settings WHERE key = ?"));
    q.addBindValue(key);
    QMutexLocker lock(&settingsMx_);
    settingsCache_.remove(key);
    return q.exec();
}

QHash<QString, QString> Database::sharedSettings(const QString &prefix)
{
    QHash<QString, QString> out;
    if (server_ && dialect::offline()) return out;
    QSqlQuery q;
    if (q.exec(server_ ? QStringLiteral("SELECT `key`, value FROM settings WHERE LEFT(`key`, %1) = '%2'").arg(prefix.size()).arg(prefix)
                       : QStringLiteral("SELECT key, value FROM settings WHERE substr(key, 1, %1) = '%2'").arg(prefix.size()).arg(prefix)))
        while (q.next()) out.insert(q.value(0).toString(), q.value(1).toString());
    return out;
}

void Database::clearSettingsCache()
{
    {
        QMutexLocker lock(&albumYearsMx_);
        albumYearsCache_.clear();
        albumYearsAt_ = 0;
    }
    QMutexLocker lock(&settingsMx_);
    settingsCache_.clear();
}

// ------------------------------------------------------------- kategóriák

QVector<Category> Database::categories()
{
    QVector<Category> out;
    QVector<Category> flat;
    DbQuery q("SELECT c.id, c.kind, c.name, COALESCE(c.color, ''), "
                "(SELECT COUNT(*) FROM items i WHERE i.category_id = c.id) + "
                "(SELECT COUNT(*) FROM saved_playlists s WHERE s.category_id = c.id), COALESCE(c.parent_id, 0) FROM categories c");
    while (q.next()) {
        Category c;
        c.id = q.value(0).toInt();
        c.kind = q.value(1).toString();
        c.name = q.value(2).toString();
        c.color = q.value(3).toString();
        c.itemCount = q.value(4).toInt();
        c.parentId = q.value(5).toInt();
        flat.push_back(c);
    }
    std::sort(flat.begin(), flat.end(), [](const Category &a, const Category &b) {
        return QString::localeAwareCompare(a.name, b.name) < 0;
    });
    // Fa sorrend (mélységi bejárás, testvérek név szerint), mélység, útvonal és az ág elemszáma.
    QHash<int, int> index;
    for (int i = 0; i < flat.size(); ++i) index.insert(flat[i].id, i);
    QHash<int, QVector<int>> kids;
    QVector<int> roots;
    for (int i = 0; i < flat.size(); ++i) {
        const int p = flat[i].parentId;
        if (p && index.contains(p) && p != flat[i].id) kids[p] << i;
        else roots << i;
    }
    QSet<int> seen;
    std::function<int(int, int, const QString &)> walk = [&](int i, int depth, const QString &prefix) {
        if (seen.contains(i)) return 0;
        seen.insert(i);
        Category c = flat[i];
        c.depth = depth;
        c.path = prefix.isEmpty() ? c.name : prefix + QStringLiteral(" › ") + c.name;
        const int at = int(out.size());
        out.push_back(c);
        int total = c.itemCount;
        for (int k : kids.value(c.id)) total += walk(k, depth + 1, c.path);
        out[at].branchCount = total;
        return total;
    };
    for (int r : roots) walk(r, 0, QString());
    for (int i = 0; i < flat.size(); ++i)            // körbe hivatkozó (hibás) sorok is látszódjanak
        if (!seen.contains(i)) walk(i, 0, QString());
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

int Database::addCategory(const QString &name, const QString &kind, const QString &color, QString *err, int parentId)
{
    QString k = kind;
    if (parentId > 0) {                               // az alkategória típusa a szülőé
        DbQuery p;
        p.prepare("SELECT kind FROM categories WHERE id = ?");
        p.addBindValue(parentId);
        if (run(p) && p.next()) k = p.value(0).toString();
        else parentId = 0;
    }
    DbQuery q;
    q.prepare("INSERT INTO categories (kind, name, color, parent_id) VALUES (?, ?, ?, ?)");
    q.addBindValue(k);
    q.addBindValue(name.trimmed());
    q.addBindValue(color);
    q.addBindValue(parentId > 0 ? QVariant(parentId) : QVariant());
    if (!q.exec()) {
        if (err) *err = writeError(q, TR("Ilyen nevű kategória már van itt (ugyanabban a típusban, ugyanazon szülő alatt)."));
        return 0;
    }
    const int id = q.lastInsertId().toInt();
    emit categoriesChanged();
    return id;
}

bool Database::updateCategory(int id, const QString &name, const QString &kind, const QString &color, QString *err)
{
    DbQuery q;
    // Alkategória típusa a szülőé; gyökér típusváltása az egész ágra érvényes.
    QString k = kind;
    const int parent = categoryParents().value(id);
    if (parent) {
        DbQuery p;
        p.prepare("SELECT kind FROM categories WHERE id = ?");
        p.addBindValue(parent);
        if (run(p) && p.next()) k = p.value(0).toString();
    }
    q.prepare("UPDATE categories SET kind = ?, name = ?, color = ? WHERE id = ?");
    q.addBindValue(k);
    q.addBindValue(name.trimmed());
    q.addBindValue(color);
    q.addBindValue(id);
    if (!q.exec()) {
        if (err) *err = writeError(q, TR("Ilyen nevű kategória már van itt (ugyanabban a típusban, ugyanazon szülő alatt)."));
        return false;
    }
    for (int c : categoryBranch(id)) {
        if (c == id) continue;
        DbQuery u;
        u.prepare("UPDATE categories SET kind = ? WHERE id = ?");
        u.addBindValue(k);
        u.addBindValue(c);
        u.exec();
    }
    catParentsValid_ = false;
    catPathsValid_ = false;
    emit categoriesChanged();
    emit itemsChanged();
    return true;
}

bool Database::deleteCategory(int id, QString *err, bool toParent)
{
    const int parent = categoryParents().value(id);
    beginBatch();
    if (toParent && parent) {
        for (const char *sql : {"UPDATE items SET category_id = :p WHERE category_id = :c",
                                "UPDATE saved_playlists SET category_id = :p WHERE category_id = :c",
                                "UPDATE timed_events SET category_id = :p WHERE category_id = :c",
                                "UPDATE ad_campaigns SET category_id = :p WHERE category_id = :c",
                                "UPDATE clock_slots SET hook_intro_category_id = :p WHERE hook_intro_category_id = :c",
                                "UPDATE clock_slots SET hook_sfx_category_id = :p WHERE hook_sfx_category_id = :c",
                                "UPDATE clock_slots SET hook_outro_category_id = :p WHERE hook_outro_category_id = :c",
                                "INSERT OR IGNORE INTO item_categories (item_id, category_id) SELECT item_id, :p FROM item_categories WHERE category_id = :c",
                                "DELETE FROM item_categories WHERE item_id IN (SELECT id FROM items WHERE category_id = :p) AND category_id = :p"}) {
            DbQuery m;
            m.prepare(QString::fromLatin1(sql));
            m.bindValue(":p", parent);
            m.bindValue(":c", id);
            run(m);
        }
    }
    {
        // Az alkategóriák a törölt kategória szülője alá kerülnek (gyökér esetén gyökérré válnak).
        DbQuery m;
        m.prepare("UPDATE categories SET parent_id = ? WHERE parent_id = ?");
        m.addBindValue(parent ? QVariant(parent) : QVariant());
        m.addBindValue(id);
        if (!m.exec()) {
            const QString why = writeError(m, TR("Az alkategóriák nem tehetők a szülő alá: ott már van ugyanilyen nevű kategória."));
            QSqlDatabase::database().rollback();
            if (err) *err = why;
            return false;
        }
    }
    {
        // A kategóriából válogató kampány megmarad, forrás nélkül (a szerver kaszkádja nem naplózná a változást).
        for (const char *sql : {"UPDATE ad_campaigns SET category_id = NULL WHERE category_id = ?",
                                "UPDATE clock_slots SET hook_intro_category_id = NULL WHERE hook_intro_category_id = ?",
                                "UPDATE clock_slots SET hook_sfx_category_id = NULL WHERE hook_sfx_category_id = ?",
                                "UPDATE clock_slots SET hook_outro_category_id = NULL WHERE hook_outro_category_id = ?"}) {
            DbQuery m;
            m.prepare(QLatin1String(sql));
            m.addBindValue(id);
            run(m);
        }
    }
    // Ha elemek további kategóriája volt, azok is változnak (a kapcsolat kaszkádolva törlődik): a hangtár újratöltődik.
    bool hadExtras = false;
    {
        DbQuery c;
        c.prepare("SELECT 1 FROM item_categories WHERE category_id = ? LIMIT 1");
        c.addBindValue(id);
        hadExtras = run(c) && c.next();
    }
    DbQuery q;
    q.prepare("DELETE FROM categories WHERE id = ?");
    q.addBindValue(id);
    if (!q.exec()) {
        const QString why = writeError(q, TR("A kategória nem törölhető, amíg vannak benne elemek vagy playlistek."));
        QSqlDatabase::database().rollback();
        if (err) *err = why;
        emit categoriesChanged();
        return false;
    }
    endBatch();
    emit categoriesChanged();
    if (toParent && parent) emit itemsChanged();
    if (hadExtras) emit itemsChanged();
    emit timedEventsChanged();                             // a kategória véletlen elemű időzítései vele törlődnek
    return true;
}

void Database::ensureCatPaths()
{
    if (!catPathsValid_) {
        catPath_.clear();
        for (const Category &c : categories())
            if (c.depth > 0) catPath_.insert(c.id, c.path);
        catPathsValid_ = true;
    }
    s_catPath = &catPath_;
}

QHash<int, int> Database::categoryParents()
{
    if (!catParentsValid_) {
        catParents_.clear();
        DbQuery q("SELECT id, parent_id FROM categories WHERE parent_id IS NOT NULL");
        while (q.next()) catParents_.insert(q.value(0).toInt(), q.value(1).toInt());
        catParentsValid_ = true;
    }
    return catParents_;
}

QSet<int> Database::categoryBranch(int id)
{
    QSet<int> out;
    if (id <= 0) return out;
    out.insert(id);
    const QHash<int, int> parents = categoryParents();
    bool grew = true;
    while (grew) {
        grew = false;
        for (auto it = parents.cbegin(); it != parents.cend(); ++it)
            if (out.contains(it.value()) && !out.contains(it.key())) {
                out.insert(it.key());
                grew = true;
            }
    }
    return out;
}

QString Database::categoryPath(int id)
{
    for (const Category &c : categories())
        if (c.id == id) return c.label();
    return {};
}

int Database::categoryByPath(const QString &path, bool create, int *created)
{
    static const QRegularExpression sep(QStringLiteral("\\s*(?:/|\\\\|›|>)\\s*"));
    QStringList want;
    for (const QString &s : path.split(sep, Qt::SkipEmptyParts))
        if (!s.trimmed().isEmpty()) want << s.trimmed();
    if (want.isEmpty()) return 0;
    const QVector<Category> cats = itemCategories();
    // A kategória útvonalának utolsó n szakasza egyezik-e a keresett n szakasszal.
    auto endsWith = [](const Category &c, const QStringList &segs) {
        const QStringList have = c.label().split(QStringLiteral(" › "));
        if (have.size() < segs.size()) return false;
        for (int i = 0; i < segs.size(); ++i)
            if (have[have.size() - segs.size() + i].compare(segs[i], Qt::CaseInsensitive) != 0) return false;
        return true;
    };
    auto best = [&](const QStringList &segs) {
        int id = 0, depth = 1 << 20;
        for (const Category &c : cats)
            if (endsWith(c, segs) && c.depth < depth) {
                id = c.id;
                depth = c.depth;
            }
        return id;
    };
    if (const int id = best(want)) return id;
    if (!create) return 0;
    // A leghosszabb meglévő eleje, alatta a hiányzó szintek létrehozása.
    for (int k = want.size() - 1; k >= 1; --k) {
        int parent = best(want.mid(0, k));
        if (!parent) continue;
        QString color;
        for (const Category &c : cats)
            if (c.id == parent) color = c.color;
        for (int i = k; i < want.size() && parent; ++i) {
            parent = addCategory(want[i], QStringLiteral("music"), color, nullptr, parent);
            if (parent && created) ++*created;
        }
        return parent;
    }
    return 0;
}

bool Database::setCategoryParent(int id, int parentId, QString *err)
{
    if (parentId == id || (parentId > 0 && categoryBranch(id).contains(parentId))) {
        if (err) *err = TR("Egy kategória nem tehető a saját alkategóriája alá.");
        return false;
    }
    QString kind;
    if (parentId > 0) {
        DbQuery p;
        p.prepare("SELECT kind FROM categories WHERE id = ?");
        p.addBindValue(parentId);
        if (!run(p) || !p.next()) return false;
        kind = p.value(0).toString();
        DbQuery s;
        s.prepare("SELECT kind FROM categories WHERE id = ?");
        s.addBindValue(id);
        if (run(s) && s.next() && s.value(0).toString() != kind) {
            if (err) *err = TR("Más típusú kategória alá nem tehető (a típust a gyökér adja).");
            return false;
        }
    }
    DbQuery q;
    q.prepare("UPDATE categories SET parent_id = ? WHERE id = ?");
    q.addBindValue(parentId > 0 ? QVariant(parentId) : QVariant());
    q.addBindValue(id);
    if (!q.exec()) {
        if (err) *err = writeError(q, TR("Ott már van ugyanilyen nevű kategória."));
        return false;
    }
    catParentsValid_ = false;
    emit categoriesChanged();
    emit itemsChanged();
    return true;
}

// ---------------------------------------------------------------- hangtár

int Database::itemIdByPath(const QString &path)
{
    DbQuery q;
    q.prepare("SELECT id FROM items WHERE file_path = ?");
    q.addBindValue(path);
    return run(q) && q.next() ? q.value(0).toInt() : 0;
}

QHash<QString, int> Database::itemPathIds()
{
    QHash<QString, int> out;
    DbQuery q;
    q.setForwardOnly(true);
    if (!q.exec("SELECT id, file_path FROM items")) return out;
    while (q.next()) out.insert(q.value(1).toString(), q.value(0).toInt());
    return out;
}

int Database::addItem(const Item &item, QString *err)
{
    const QFileInfo fi(item.path);
    DbQuery q;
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
    const int made = q.lastInsertId().toInt();
    autoNumber(made);
    return made;
}

QVector<Item> Database::items()
{
    ensureCatPaths();
    qint64 changes = -2, version = -2;
    if (server_) {
        changes = dialect::itemWriteCount();    // szerver módban a saját hangtár-írások száma (a külső változásokat a figyelő hozza)
        version = externalVersion_;
        // Nagy hangtár: a saját írások után sem olvassuk újra mindet, csak a változásnapló szerint érintett elemeket.
        if (qEnvironmentVariableIsSet("ETER_ITEMS_TRACE"))
            std::fprintf(stderr, "items(): changes %lld/%lld version %lld/%lld ownSeen %lld\n", (long long)changes, (long long)itemsCacheChanges_,
                         (long long)version, (long long)itemsCacheVersion_, (long long)ownSeen_);
        if (changes != itemsCacheChanges_ && itemsCacheChanges_ >= 0 && version == itemsCacheVersion_ && !dialect::offline()
            && catchUpOwnItemWrites()) {
            itemsCacheChanges_ = changes;
            return itemsCache_;
        }
    } else {
        // Helyi adatbázis: a saját írásokból csak a hangtárat érintők számítanak (a napló, a beállítások, a playlist
        // írása nem tölti újra a hangtárat), a más kapcsolat (másik program) írásait a data_version jelzi.
        changes = dialect::itemWriteCount();
        DbQuery s;
        if (s.exec(QStringLiteral("PRAGMA data_version")) && s.next()) version = s.value(0).toLongLong();
        QSet<int> ids;
        if (ownItemWrites && changes != itemsCacheChanges_ && itemsCacheChanges_ >= 0 && version == itemsCacheVersion_ && ownItemWrites(&ids)
            && ids.size() < 5000 && !applyExternalItems(ids).full) {
            itemsCacheChanges_ = changes;
            return itemsCache_;
        }
    }
    if (changes >= 0 && version >= 0 && changes == itemsCacheChanges_ && version == itemsCacheVersion_) return itemsCache_;
    // Szerver kapcsolat nélkül: a legutóbb betöltött hangtár marad (nem ürül ki a lista).
    if (server_ && dialect::offline()) return itemsCache_;
    if (server_) {
        ownSeen_ = changeLogMax();
        ownModSeen_ = serverModStamp();
    }
    QVector<Item> out;
    DbQuery q(kItemSelect);
    if (server_ && !q.isActive()) return itemsCache_;
    while (q.next()) {
        out.push_back(readItem(q));
        if ((out.size() & 4095) == 0) elog::startupKeepAlive();   // nagy hangtárnál az indítóképernyő életben marad
    }
    out.squeeze();
    {
        // További kategóriák (egy lekérdezéssel, nagy hangtárnál is gyors)
        QHash<int, QVector<int>> extra;
        DbQuery x(QStringLiteral("SELECT item_id, category_id FROM item_categories ORDER BY item_id, category_id"));
        while (x.next()) extra[x.value(0).toInt()] << x.value(1).toInt();
        if (!extra.isEmpty())
            for (Item &it : out)
                if (auto e = extra.constFind(it.id); e != extra.constEnd()) it.extraCategories = *e;
    }
    itemsCache_ = out;
    itemsCacheChanges_ = changes;
    itemsCacheVersion_ = version;
    if (qEnvironmentVariableIsSet("ETER_ITEMS_TRACE")) std::fprintf(stderr, "TELJES ÚJRATÖLTÉS a fő szálon: %lld elem\n", (long long)out.size());
    return out;
}

// ---- Szerver mód, nagy hangtár (több százezer elem): külső változások részleges átvétele ----

// A gyorsítótár azon elemeinek frissítése, amelyeket kívülről módosítottak (a változásnapló sorai szerint). Nem tölti
// újra a hangtárat: az érintett elemeket 500-asával kérdezi le. Ami nincs meg, törölték; ami új, a végére kerül.
Database::ItemDelta Database::applyExternalItems(const QSet<int> &ids)
{
    ItemDelta d;
    if (ids.isEmpty()) return d;
    if (itemsCacheChanges_ < 0 || itemsCache_.isEmpty()) {
        d.full = true;
        return d;
    }
    ensureCatPaths();
    QHash<int, Item> fresh;
    const QList<int> list(ids.begin(), ids.end());
    for (int k = 0; k < list.size(); k += 500) {
        QStringList part;
        for (int j = k; j < qMin<int>(k + 500, list.size()); ++j) part << QString::number(list[j]);
        const QString in = part.join(QLatin1Char(','));
        DbQuery q;
        if (!q.exec(QString::fromLatin1(kItemSelect) + QStringLiteral("WHERE i.id IN (%1)").arg(in))) {
            d.full = true;
            return d;
        }
        while (q.next()) {
            const Item it = readItem(q);
            fresh.insert(it.id, it);
        }
        DbQuery x;
        if (x.exec(QStringLiteral("SELECT item_id, category_id FROM item_categories WHERE item_id IN (%1) ORDER BY item_id, category_id").arg(in)))
            while (x.next())
                if (auto f = fresh.find(x.value(0).toInt()); f != fresh.end()) f->extraCategories << x.value(1).toInt();
    }
    QSet<int> seen;
    for (Item &it : itemsCache_) {
        if (!ids.contains(it.id)) continue;
        seen.insert(it.id);
        if (auto f = fresh.constFind(it.id); f != fresh.constEnd()) {
            it = *f;
            d.updated << it.id;
            d.updatedItems << it;
        } else {
            d.removed << it.id;
        }
    }
    if (!d.removed.isEmpty()) {
        const QSet<int> gone(d.removed.begin(), d.removed.end());
        itemsCache_.erase(std::remove_if(itemsCache_.begin(), itemsCache_.end(), [&](const Item &it) { return gone.contains(it.id); }),
                          itemsCache_.end());
    }
    for (auto f = fresh.constBegin(); f != fresh.constEnd(); ++f)
        if (!seen.contains(f.key())) {
            itemsCache_.push_back(*f);
            d.inserted << f.key();
        }
    return d;
}

// A teljes hangtár beolvasása egy saját kapcsolaton (háttérszálon hívható); a kategóriautakat a hívó adja.
QVector<Item> Database::loadAllItems(QSqlDatabase db, const QHash<int, QString> &paths, bool *ok)
{
    QVector<Item> out;
    // Az elemek és a további kategóriák ugyanabból a pillanatképből.
    QSqlQuery tx(db);
    tx.exec(QStringLiteral("SET SESSION TRANSACTION ISOLATION LEVEL REPEATABLE READ"));
    tx.exec(QStringLiteral("START TRANSACTION WITH CONSISTENT SNAPSHOT"));
    DbQuery q(db);
    q.setForwardOnly(true);
    if (!q.exec(QString::fromLatin1(kItemSelect))) {
        tx.exec(QStringLiteral("COMMIT"));
        if (ok) *ok = false;
        return out;
    }
    while (q.next()) out.push_back(readItem(q, 0, &paths));
    QHash<int, QVector<int>> extra;
    DbQuery x(db);
    x.setForwardOnly(true);
    if (x.exec(QStringLiteral("SELECT item_id, category_id FROM item_categories ORDER BY item_id, category_id")))
        while (x.next()) extra[x.value(0).toInt()] << x.value(1).toInt();
    if (!extra.isEmpty())
        for (Item &it : out)
            if (auto e = extra.constFind(it.id); e != extra.constEnd()) it.extraCategories = *e;
    tx.exec(QStringLiteral("COMMIT"));
    out.squeeze();
    if (ok) *ok = true;
    return out;
}

// Kategória átnevezése, áthelyezése (kívülről): a gyorsítótár elemeinek kategórianeve, típusa, színe helyben frissül.
QVector<Item> Database::refreshCachedCategoryNames()
{
    QVector<Item> changed;
    catParentsValid_ = false;
    catPathsValid_ = false;
    if (itemsCacheChanges_ < 0) return changed;
    struct C { QString name, kind, color; };
    QHash<int, C> cats;
    for (const Category &c : categories()) cats.insert(c.id, {c.label(), c.kind, c.color});
    for (Item &it : itemsCache_) {
        auto c = cats.constFind(it.categoryId);
        if (c == cats.constEnd()) continue;
        if (it.categoryName != c->name || it.kind != c->kind || it.color != c->color) {
            it.categoryName = c->name;
            it.kind = c->kind;
            it.color = c->color;
            changed << it;
        }
    }
    return changed;
}

qint64 Database::changeLogMax()
{
    if (changeTracking_ != QLatin1String("triggers")) return 0;
    QSqlQuery m;
    return m.exec(QStringLiteral("SELECT COALESCE(MAX(id), 0) FROM change_log")) && m.next() ? m.value(0).toLongLong() : 0;
}

// A saját (ezen a gépen végzett) hangtár-írások behúzása a gyorsítótárba a változásnaplóból: csak az érintett elemek.
bool Database::catchUpOwnItemWrites()
{
    if (changeTracking_ != QLatin1String("triggers")) return catchUpByModStamp();
    if (ownSeen_ <= 0) return false;
    const qint64 maxId = changeLogMax();
    if (maxId <= 0) return false;
    QSqlQuery q;
    q.setForwardOnly(true);
    q.prepare(QStringLiteral("SELECT DISTINCT tbl, row_id FROM change_log WHERE id > ? AND id <= ? AND origin = ? "
                             "AND tbl IN ('items', 'item_categories', 'categories') LIMIT 20001"));
    q.addBindValue(ownSeen_);
    q.addBindValue(maxId);
    q.addBindValue(sqlsrv::clientId());
    if (!q.exec()) return false;
    QSet<int> ids;
    bool cats = false;
    int n = 0;
    while (q.next()) {
        ++n;
        if (q.value(0).toString() == QLatin1String("categories")) cats = true;
        else if (!q.value(1).isNull()) ids.insert(q.value(1).toInt());
    }
    if (n > 20000) return false;
    if (cats) refreshCachedCategoryNames();
    if (!ids.isEmpty() && applyExternalItems(ids).full) return false;
    ownSeen_ = maxId;
    return true;
}

// Trigger nélküli mód (nincs TRIGGER jog): a saját hangtár-írások az eter_mod időbélyeg szerint, a teljes újratöltés
// helyett. A törlés a sorok számából látszik; ha az nem egyezik, marad a teljes újratöltés.
QString Database::serverModStamp()
{
    if (!server_ || changeTracking_ == QLatin1String("triggers")) return QString();
    if (modColumns_ < 0) {
        QSqlQuery c;
        modColumns_ = c.exec(QStringLiteral("SELECT COUNT(*) FROM information_schema.columns WHERE table_schema = DATABASE() "
                                            "AND table_name IN ('items', 'item_categories') AND column_name = 'eter_mod'"))
                              && c.next() && c.value(0).toInt() == 2
                          ? 1
                          : 0;
    }
    if (modColumns_ != 1) return QString();
    QSqlQuery q;
    return q.exec(QStringLiteral("SELECT CAST(NOW(6) AS CHAR)")) && q.next() ? q.value(0).toString() : QString();
}

bool Database::catchUpByModStamp()
{
    if (ownModSeen_.isEmpty() || itemsCache_.isEmpty()) return false;
    const QString stamp = serverModStamp();
    if (stamp.isEmpty()) return false;
    QSqlQuery q;
    q.setForwardOnly(true);
    // Két másodperc ráhagyás: a később lezáruló tranzakciók sorai is meglegyenek.
    q.prepare(QStringLiteral("SELECT id FROM items WHERE eter_mod >= ? - INTERVAL 2 SECOND "
                             "UNION SELECT item_id FROM item_categories WHERE eter_mod >= ? - INTERVAL 2 SECOND LIMIT 20001"));
    q.addBindValue(ownModSeen_);
    q.addBindValue(ownModSeen_);
    if (!q.exec()) return false;
    QSet<int> ids;
    while (q.next()) ids.insert(q.value(0).toInt());
    if (ids.size() > 20000) return false;
    if (!ids.isEmpty() && applyExternalItems(ids).full) return false;
    QSqlQuery n;
    if (!n.exec(QStringLiteral("SELECT COUNT(*) FROM items")) || !n.next() || n.value(0).toLongLong() != itemsCache_.size()) return false;
    ownModSeen_ = stamp;
    return true;
}

QHash<int, QString> Database::categoryPathsCopy()
{
    ensureCatPaths();
    return catPath_;
}

void Database::setItemsCache(const QVector<Item> &items, qint64 writeStamp, qint64 logMax, const QString &modStamp)
{
    ownSeen_ = logMax;
    ownModSeen_ = modStamp;
    itemsCache_ = items;
    itemsCacheChanges_ = writeStamp;
    itemsCacheVersion_ = externalVersion_;
}

// Egy elem friss adatai a gyorsítótárba (a hangtár sorának helybeni frissítésekor; nem kell újratölteni mindet).
void Database::updateCachedItem(const Item &fresh)
{
    if (itemsCacheChanges_ < 0) return;
    for (Item &it : itemsCache_)
        if (it.id == fresh.id) {
            it = fresh;
            return;
        }
}

void Database::dropItemsCache()
{
    itemsCache_ = QVector<Item>();
    itemsCacheChanges_ = -1;
    itemsCacheVersion_ = -1;
}

Item Database::item(int id)
{
    ensureCatPaths();
    DbQuery q;
    q.prepare(QString::fromLatin1(kItemSelect) + "WHERE i.id = ?");
    q.addBindValue(id);
    Item it = run(q) && q.next() ? readItem(q) : Item{};
    if (it.id) {
        DbQuery x;
        x.prepare(QStringLiteral("SELECT category_id FROM item_categories WHERE item_id = ? ORDER BY category_id"));
        x.addBindValue(id);
        if (run(x))
            while (x.next()) it.extraCategories << x.value(0).toInt();
    }
    return it;
}

int Database::itemCount()
{
    DbQuery q("SELECT COUNT(*) FROM items");
    return q.next() ? q.value(0).toInt() : 0;
}

void Database::setItemsCategory(const QVector<int> &ids, int categoryId)
{
    beginBatch();
    DbQuery q, d;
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
    touchItems(ids);
    emit categoriesChanged();
    emit itemsChanged();
}

void Database::addItemsToCategory(const QVector<int> &ids, int categoryId)
{
    if (categoryId <= 0) return;
    beginBatch();
    DbQuery q;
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
    DbQuery q;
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
    DbQuery d;
    d.prepare("DELETE FROM item_categories WHERE item_id = ?");
    d.addBindValue(id);
    run(d);
    DbQuery q;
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
    DbQuery q(QStringLiteral("SELECT category_id, COUNT(*) FROM item_categories GROUP BY category_id"));
    while (q.next()) out.insert(q.value(0).toInt(), q.value(1).toInt());
    return out;
}

bool Database::itemInPlaylist(int itemId)
{
    DbQuery q;
    q.prepare("SELECT 1 FROM playlist_entries WHERE item_id = ? LIMIT 1");
    q.addBindValue(itemId);
    return run(q) && q.next();
}

void Database::itemExtra(int id, QString *album, int *year)
{
    DbQuery q;
    q.prepare("SELECT album, COALESCE(year, 0) FROM items WHERE id = ?");
    q.addBindValue(id);
    if (run(q) && q.next()) {
        if (album) *album = q.value(0).toString();
        if (year) *year = q.value(1).toInt();
    }
}

Database::ItemStats Database::itemStats(int id)
{
    ItemStats s;
    const qint64 now = QDateTime::currentSecsSinceEpoch();
    DbQuery q;
    q.prepare("SELECT COALESCE(SUM(CASE WHEN started_at >= ? THEN 1 ELSE 0 END), 0), COUNT(*) FROM play_log WHERE item_id = ? AND started_at >= ?");
    q.addBindValue(now - 7 * 86400);
    q.addBindValue(id);
    q.addBindValue(now - 30 * 86400);
    if (run(q) && q.next()) {
        s.plays7 = q.value(0).toInt();
        s.plays30 = q.value(1).toInt();
    }
    DbQuery r;
    r.prepare("SELECT request_count, (SELECT MAX(requested_at) FROM web_requests WHERE item_id = items.id AND status <> 'invalid') FROM items WHERE id = ?");
    r.addBindValue(id);
    if (run(r) && r.next()) {
        s.requests = r.value(0).toInt();
        s.lastRequestAt = r.value(1).toLongLong();
    }
    return s;
}

void Database::updateItemDetails(int id, int categoryId, const QString &title, const QString &artist, const QString &album, int year)
{
    DbQuery q;
    q.prepare("UPDATE items SET category_id = ?, title = ?, artist = ?, album = ?, year = ? WHERE id = ?");
    q.addBindValue(categoryId);
    q.addBindValue(title.trimmed());
    q.addBindValue(artist.trimmed().isEmpty() ? QStringLiteral("") : artist.trimmed());
    q.addBindValue(album.trimmed().isEmpty() ? QStringLiteral("") : album.trimmed());
    q.addBindValue(year > 0 ? QVariant(year) : QVariant());
    q.addBindValue(id);
    run(q);
    noteAlbumYear(id, album, year, false);
}

QVector<WatchedFile> Database::filesUnder(const QStringList &folders)
{
    QVector<WatchedFile> out;
    QStringList where, prefixes;
    QVariantList binds;
    // Windowson a kis- és nagybetű nem számít. Az adatbázis lower() függvénye csak az angol betűket ismeri (a „Á” marad),
    // ezért ott csak az útvonal ékezet nélküli eleje szűr, a pontos összevetés itt történik.
#ifdef Q_OS_WIN
    const bool fold = true;
#else
    const bool fold = qEnvironmentVariableIsSet("ETER_PATH_FOLD");        // fejlesztéshez
#endif
    for (QString f : folders) {
        f = QDir::fromNativeSeparators(QDir::cleanPath(f));
        if (f.isEmpty()) continue;
        if (!f.endsWith(QLatin1Char('/'))) f += QLatin1Char('/');
        if (fold) {
            prefixes << f.toLower();
            int n = 0;
            while (n < f.size() && f[n].unicode() < 128) ++n;
            where << QStringLiteral("lower(substr(file_path, 1, ?)) = ?");
            binds << n << f.left(n).toLower();
        } else {
            where << QStringLiteral("substr(file_path, 1, ?) = ?");
            binds << int(f.toUcs4().size()) << f;            // az adatbázis valódi karaktereket számol (egy emoji kettő a QStringben)
        }
    }
    if (where.isEmpty()) return out;
    DbQuery q;
    q.prepare(QStringLiteral("SELECT id, file_path, COALESCE(file_size, 0), COALESCE(file_mtime, 0), duration_ms FROM items WHERE ")
              + where.join(QStringLiteral(" OR ")));
    for (const QVariant &v : binds) q.addBindValue(v);
    if (!q.exec()) return out;
    while (q.next()) {
        if (fold) {
            const QString p = q.value(1).toString().toLower();
            if (std::none_of(prefixes.cbegin(), prefixes.cend(), [&p](const QString &x) { return p.startsWith(x); })) continue;
        }
        out.push_back(WatchedFile{q.value(0).toInt(), q.value(1).toString(), q.value(2).toLongLong(), q.value(3).toLongLong(),
                                  q.value(4).toLongLong()});
    }
    return out;
}

bool Database::refreshItemFile(int id, const QString &path, qint64 size, qint64 mtime, qint64 durationMs, qint64 oldDurationMs,
                               QString *err)
{
    const qint64 delta = durationMs - oldDurationMs;
    // A jelölők az új hosszhoz: a végétől számoltak (kilépés, mix pont) a végével mozognak, az elejétől számoltak maradnak.
    // Ami így az új fájlon kívülre (vagy a kezdőpont elé) esne, az törlődik: különben az elem nem szólna.
    qint64 cueIn = 0;
    QVariant intro, mixIn, cueOut, mixOut;
    {
        DbQuery m;
        m.prepare("SELECT cue_in_ms, COALESCE(intro_ms, 0), COALESCE(mix_in_ms, 0), COALESCE(cue_out_ms, 0), COALESCE(mix_out_ms, 0) FROM items WHERE id = ?");
        m.addBindValue(id);
        if (!m.exec() || !m.next()) {
            if (err) *err = m.lastError().text();
            return false;
        }
        constexpr qint64 kMin = 500;                  // ennyi hang mindenképp maradjon
        const auto fromStart = [&](int col) { const qint64 v = m.value(col).toLongLong(); return v > cueIn && v < durationMs ? QVariant(v) : QVariant(); };
        const auto fromEnd = [&](int col) {
            const qint64 v = m.value(col).toLongLong(), n = std::min(durationMs, v + delta);
            return v > 0 && n >= cueIn + kMin ? QVariant(n) : QVariant();
        };
        cueIn = m.value(0).toLongLong();
        if (cueIn + kMin > durationMs) cueIn = 0;
        intro = fromStart(1);
        mixIn = fromStart(2);
        cueOut = fromEnd(3);
        mixOut = fromEnd(4);
    }
    DbQuery q;
    q.prepare("UPDATE items SET file_path = ?, file_size = ?, file_mtime = ?, duration_ms = ?, "
              "cue_in_ms = ?, intro_ms = ?, mix_in_ms = ?, cue_out_ms = ?, mix_out_ms = ?, "
              "hook_in_ms = CASE WHEN hook_out_ms <= ? THEN hook_in_ms ELSE NULL END, hook_out_ms = CASE WHEN hook_out_ms <= ? THEN hook_out_ms ELSE NULL END, "
              "auto_mix_out_ms = NULL, auto_intro_ms = NULL, auto_intro_conf = NULL, analysis_ver = 0, lufs = NULL, peak_db = NULL, "
              "gain_db = CASE WHEN gain_manual = 1 THEN gain_db ELSE 0 END WHERE id = ?");
    q.addBindValue(path);
    q.addBindValue(size);
    q.addBindValue(mtime);
    q.addBindValue(std::max<qint64>(0, durationMs));
    q.addBindValue(cueIn);
    q.addBindValue(intro);
    q.addBindValue(mixIn);
    q.addBindValue(cueOut);
    q.addBindValue(mixOut);
    q.addBindValue(durationMs);                 // a hook marad, ha az új fájlba belefér
    q.addBindValue(durationMs);
    q.addBindValue(id);
    if (!q.exec()) {
        if (err) *err = q.lastError().text();
        return false;
    }
    DbQuery w;
    w.prepare("DELETE FROM waveforms WHERE item_id = ?");
    w.addBindValue(id);
    w.exec();
    return true;
}

bool Database::updateStream(int id, const QString &url, qint64 durationMs, QString *err)
{
    DbQuery q;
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
        DbQuery q;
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

// A kézi módosítás ideje („Módosítva”); az automatikus elemzés és a lejátszás nem számít.
void Database::touchItems(const QVector<int> &ids)
{
    beginBatch();
    for (int id : ids) {
        DbQuery q;
        q.prepare("UPDATE items SET modified_at = ? WHERE id = ?");
        q.addBindValue(QDateTime::currentSecsSinceEpoch());
        q.addBindValue(id);
        run(q);
    }
    endBatch();
}

void Database::setItemNotes(int id, const QString &comment, int ending, int restHours)
{
    DbQuery q;
    q.prepare("UPDATE items SET comment = ?, ending = ?, rest_h = ? WHERE id = ?");
    q.addBindValue(comment.trimmed().isEmpty() ? QStringLiteral("") : comment.trimmed().left(1000));
    q.addBindValue(std::clamp(ending, 0, 2));
    q.addBindValue(std::clamp(restHours, 0, 8760));
    q.addBindValue(id);
    run(q);
}

void Database::setItemValidity(int id, int validFrom, int validUntil, int fromMin, int untilMin)
{
    DbQuery q;
    q.prepare("UPDATE items SET valid_from = ?, valid_until = ? WHERE id = ?");
    q.addBindValue(validityText(validFrom, fromMin, 0));
    q.addBindValue(validityText(validUntil, untilMin, 1439));
    q.addBindValue(id);
    run(q);
}

QString Item::number() const { return cartno::format(cartNo, version); }

bool Database::claimNumber(int cartNo, int version, int id, const QString &title)
{
    DbQuery q;
    q.prepare("SELECT item_id FROM cart_numbers WHERE cart_no = ? AND version = ?");
    q.addBindValue(cartNo);
    q.addBindValue(version);
    if (run(q) && q.next()) {
        const int owner = q.value(0).toInt();
        if (owner == id) return true;
        if (owner) return false;
    }
    // A lefoglalt vagy törölt elemtől maradt sor helyére: a szám egész foglalása megszűnik.
    q.prepare("DELETE FROM cart_numbers WHERE cart_no = ? AND item_id IS NULL AND (version = ? OR note <> '')");
    q.addBindValue(cartNo);
    q.addBindValue(version);
    run(q);
    q.prepare("INSERT OR IGNORE INTO cart_numbers (cart_no, version, item_id, title) VALUES (?, ?, ?, ?)");
    q.addBindValue(cartNo);
    q.addBindValue(version);
    q.addBindValue(id);
    q.addBindValue(title.isNull() ? QStringLiteral("") : title);
    if (!run(q)) return false;
    q.prepare("SELECT item_id FROM cart_numbers WHERE cart_no = ? AND version = ?");   // másik gép megelőzhette
    q.addBindValue(cartNo);
    q.addBindValue(version);
    return run(q) && q.next() && q.value(0).toInt() == id;
}

bool Database::setItemNumber(int id, int cartNo, int version)
{
    cartNo = std::clamp(cartNo, 0, cartno::kMaxNumber);
    version = cartNo > 0 ? std::clamp(version, 0, cartno::kMaxVersion) : 0;
    DbQuery q;
    q.prepare("SELECT cart_no, version, title FROM items WHERE id = ?");
    q.addBindValue(id);
    if (!run(q) || !q.next()) return false;
    const int oldNo = q.value(0).toInt(), oldVer = q.value(1).toInt();
    const QString title = q.value(2).toString();
    if (oldNo == cartNo && oldVer == version) return true;
    if (cartNo > 0 && (cartOwner(cartNo, version, id) || !claimNumber(cartNo, version, id, title))) return false;
    q.prepare("UPDATE items SET cart_no = ?, version = ? WHERE id = ?");
    q.addBindValue(cartNo);
    q.addBindValue(version);
    q.addBindValue(id);
    if (!run(q)) return false;
    q.prepare("DELETE FROM cart_numbers WHERE cart_no = ? AND version = ? AND item_id = ?");
    q.addBindValue(oldNo);
    q.addBindValue(oldVer);
    q.addBindValue(id);
    run(q);
    return true;
}

void Database::autoNumber(int id)
{
    if (!setting(QStringLiteral("numbering"), QString()).contains(QLatin1String("\"auto\":true"))) return;
    DbQuery q;
    q.prepare("SELECT c.kind, i.category_id FROM items i JOIN categories c ON c.id = i.category_id WHERE i.id = ?");
    q.addBindValue(id);
    if (!run(q) || !q.next()) return;
    const QString kind = q.value(0).toString();
    const int category = q.value(1).toInt();
    for (int i = 0; i < 5; ++i) {                                  // közben másik gép is kiadhatta
        const int no = cartno::nextFree(this, kind, category, true);
        if (!no || setItemNumber(id, no, 1)) return;
    }
}

bool Database::setItemSpot(const Item &it)
{
    const bool numbered = setItemNumber(it.id, it.cartNo, it.version);
    DbQuery q;
    q.prepare("UPDATE items SET client = ?, talent = ?, out_cue = ?, coop_name = ?, coop_pct = ?, valid_days = ? WHERE id = ?");
    for (const QString &t : {it.client, it.talent, it.outCue, it.coopName}) q.addBindValue(t.trimmed().isEmpty() ? QStringLiteral("") : t.trimmed());
    q.addBindValue(std::clamp(it.coopPct, 0, 100));
    q.addBindValue(it.validDays == 127 ? 0 : it.validDays & 127);
    q.addBindValue(it.id);
    run(q);
    return numbered;
}

bool Database::cacheCurrent() const { return itemsCacheChanges_ >= 0 && itemsCacheChanges_ == dialect::itemWriteCount(); }

void Database::patchCache(const QHash<int, std::function<void(Item &)>> &changes)
{
    if (changes.isEmpty()) return;
    int left = int(changes.size());
    for (qsizetype i = 0; i < itemsCache_.size() && left > 0; ++i) {
        const auto c = changes.constFind(std::as_const(itemsCache_)[i].id);
        if (c == changes.constEnd()) continue;
        (*c)(itemsCache_[i]);
        --left;
    }
    itemsCacheChanges_ = dialect::itemWriteCount();
    // A tükör módban gyűjtött érintett azonosítók és a szerver változásnaplója: ezek a sorok már benne vannak.
    if (!server_ && ownItemWrites) {
        QSet<int> done;
        ownItemWrites(&done);
    }
    if (server_) {
        ownSeen_ = changeLogMax();
        ownModSeen_ = serverModStamp();
    }
}

void Database::setItemLoudness(int id, double lufs, double peakDb)
{
    const bool current = cacheCurrent();
    DbQuery q;
    q.prepare("UPDATE items SET lufs = ?, peak_db = ? WHERE id = ?");
    q.addBindValue(lufs);
    q.addBindValue(peakDb);
    q.addBindValue(id);
    if (run(q) && current) patchCache({{id, [lufs, peakDb](Item &it) { it.lufs = lufs; it.peakDb = peakDb; }}});
}

void Database::setItemGain(int id, double gainDb, bool manual)
{
    const bool current = cacheCurrent();
    const double g = std::clamp(gainDb, -30.0, 20.0);
    DbQuery q;
    q.prepare("UPDATE items SET gain_db = ?, gain_manual = ? WHERE id = ?");
    q.addBindValue(g);
    q.addBindValue(manual ? 1 : 0);
    q.addBindValue(id);
    if (run(q) && current) patchCache({{id, [g, manual](Item &it) { it.gainDb = g; it.gainManual = manual; }}});
}

void Database::setItemGains(const QVector<QPair<int, double>> &gains)
{
    const bool current = cacheCurrent();
    QHash<int, std::function<void(Item &)>> done;
    beginBatch();
    DbQuery q;
    q.prepare("UPDATE items SET gain_db = ? WHERE id = ? AND gain_manual = 0");
    for (const auto &[id, gainDb] : gains) {
        const double g = std::clamp(gainDb, -30.0, 20.0);
        q.addBindValue(g);
        q.addBindValue(id);
        if (run(q)) done.insert(id, [g](Item &it) { if (!it.gainManual) it.gainDb = g; });
    }
    endBatch();
    if (current) patchCache(done);
}

QVector<Item> Database::itemVersions(int cartNo)
{
    QVector<Item> out;
    if (cartNo <= 0) return out;
    for (const Item &it : items())
        if (it.cartNo == cartNo) out << it;
    std::sort(out.begin(), out.end(), [](const Item &a, const Item &b) { return a.version != b.version ? a.version < b.version : a.id < b.id; });
    return out;
}

int Database::nextCartNo(const QString &kind, int categoryId) { return cartno::nextFree(this, kind, categoryId); }

int Database::cartOwner(int cartNo, int version, int exceptId)
{
    if (cartNo <= 0) return 0;
    DbQuery q;
    q.prepare("SELECT id FROM items WHERE cart_no = ? AND version = ? AND id <> ? LIMIT 1");
    q.addBindValue(cartNo);
    q.addBindValue(version);
    q.addBindValue(exceptId);
    return q.exec() && q.next() ? q.value(0).toInt() : 0;
}

// Elem hang nélkül: a fájl helyén egyedi jelölő áll, és kikapcsolva marad, amíg hangot nem kap (felvétel vagy fájl).
int Database::addEmptyItem(const QString &title, int categoryId, QString *err)
{
    Item it;
    it.categoryId = categoryId;
    it.title = title.trimmed();
    it.path = QLatin1String(Item::kNoAudio) + QUuid::createUuid().toString(QUuid::WithoutBraces);
    const int id = addItem(it, err);
    if (id) setItemsEnabled({id}, false, TR("nincs hang"));
    return id;
}

// Az elem másolata egy másik fájllal (az útvonal egyedi), minden adatával és jelölőjével; a lejátszási adatai nullázva.
int Database::duplicateItem(int id, const QString &newPath, int categoryId, QString *err)
{
    const QFileInfo fi(newPath);
    const QString cols = QStringLiteral("title, artist, album, year, duration_ms, cue_in_ms, intro_ms, mix_out_ms, cue_out_ms, mix_in_ms, fade_out_ms, "
                                        "fade_curve, auto_mix_out_ms, auto_intro_ms, auto_intro_conf, volume_env, energy, bpm, music_key, analysis_ver, vocal, dayparts, "
                                        "gain_db, trans, genre, comment, ending, rest_h, valid_from, valid_until, client, talent, hook_in_ms, hook_out_ms, "
                                        "out_cue, coop_name, coop_pct, valid_days, lufs, peak_db, gain_manual");
    DbQuery q;
    q.prepare(QStringLiteral("INSERT INTO items (category_id, file_path, file_size, file_mtime, modified_at, %1) SELECT ?, ?, ?, ?, ?, %1 FROM items WHERE id = ?").arg(cols));
    q.addBindValue(categoryId);
    q.addBindValue(newPath);
    q.addBindValue(fi.size());
    q.addBindValue(fi.lastModified().toSecsSinceEpoch());
    q.addBindValue(QDateTime::currentSecsSinceEpoch());
    q.addBindValue(id);
    if (!q.exec()) {
        if (err) *err = q.lastError().text();
        return 0;
    }
    const int made = q.lastInsertId().toInt();
    autoNumber(made);
    return made;
}

void Database::setItemMarkers(int id, qint64 cueInMs, qint64 introMs, qint64 outroMs)
{
    DbQuery q;
    q.prepare("UPDATE items SET cue_in_ms = ?, intro_ms = ?, mix_out_ms = ? WHERE id = ?");
    q.addBindValue(std::max<qint64>(0, cueInMs));
    q.addBindValue(introMs > 0 ? QVariant(introMs) : QVariant());
    q.addBindValue(outroMs > 0 ? QVariant(outroMs) : QVariant());
    q.addBindValue(id);
    run(q);
}

void Database::setItemHook(int id, qint64 inMs, qint64 outMs)
{
    DbQuery q;
    q.prepare("UPDATE items SET hook_in_ms = ?, hook_out_ms = ? WHERE id = ?");
    const bool on = outMs > 0 && outMs > inMs;
    q.addBindValue(on ? QVariant(std::max<qint64>(0, inMs)) : QVariant());
    q.addBindValue(on ? QVariant(outMs) : QVariant());
    q.addBindValue(id);
    run(q);
}

int Database::hookCategory(bool create)
{
    const int id = setting("hook_category", "0").toInt();
    if (id > 0)
        for (const Category &c : itemCategories())
            if (c.id == id) return id;
    if (!create) return 0;
    QString name = TR("Hook-ajánlók");
    int made = 0;
    for (int k = 2; !made && k < 20; ++k) {                // a név foglalt lehet
        made = addCategory(name, QStringLiteral("jingle"), QStringLiteral("#f472b6"));
        name = TR("Hook-ajánlók") + QStringLiteral(" %1").arg(k);
    }
    if (made) setSetting("hook_category", QString::number(made));
    return made;
}

int Database::newHookPromo(const HookPromo &h, qint64 estimateMs)
{
    const int cat = hookCategory(true);
    if (!cat) return 0;
    // Újra felhasználható, amelyik tegnap óta egy playlistben sem szerepel.
    int id = 0;
    {
        DbQuery q;
        q.prepare("SELECT p.item_id FROM hook_promos p WHERE NOT EXISTS (SELECT 1 FROM playlist_entries e JOIN playlists l ON l.id = e.playlist_id "
                  "WHERE e.item_id = p.item_id AND l.air_date >= ?) ORDER BY p.item_id LIMIT 1");
        q.addBindValue(eter::today().addDays(-1).toString(Qt::ISODate));
        if (run(q) && q.next()) id = q.value(0).toInt();
    }
    const QString title = TR("a hangja az adás előtt készül el");
    if (!id) {
        // Helyőrző hang: a fájl létezzen, amíg a keverés el nem készül (MainWindow::hookTick). Magában nem szólhat, mert a sig üres.
        const QString dir = paths::dir(paths::Hooks);
        QDir().mkpath(dir);
        const QString path = dir + QStringLiteral("/hook-new-%1.wav").arg(QUuid::createUuid().toString(QUuid::Id128));
        QFile f(path);
        if (!f.open(QIODevice::WriteOnly)) return 0;
        QDataStream d(&f);
        d.setByteOrder(QDataStream::LittleEndian);
        const quint32 bytes = 48000 * 4;
        d.writeRawData("RIFF", 4);
        d << quint32(36 + bytes);
        d.writeRawData("WAVEfmt ", 8);
        d << quint32(16) << quint16(1) << quint16(2) << quint32(48000) << quint32(192000) << quint16(4) << quint16(16);
        d.writeRawData("data", 4);
        d << bytes;
        f.write(QByteArray(int(bytes), '\0'));
        f.close();
        DbQuery q;
        q.prepare("INSERT INTO items (category_id, title, artist, file_path, file_size, file_mtime, duration_ms, gain_manual, analysis_ver) VALUES (?, ?, ?, ?, ?, ?, ?, 1, 999)");
        q.addBindValue(cat);
        q.addBindValue(title);
        q.addBindValue(TR("Hook-ajánló"));
        q.addBindValue(path);
        q.addBindValue(QFileInfo(path).size());
        q.addBindValue(QFileInfo(path).lastModified().toSecsSinceEpoch());
        q.addBindValue(std::max<qint64>(1000, estimateMs));
        if (!run(q)) return 0;
        id = q.lastInsertId().toInt();
        DbQuery p;
        p.prepare("INSERT INTO hook_promos (item_id) VALUES (?)");
        p.addBindValue(id);
        if (!run(p)) return 0;
    } else {
        DbQuery q;
        q.prepare("UPDATE items SET title = ?, duration_ms = ?, category_id = ?, enabled = 1, cue_in_ms = 0, cue_out_ms = NULL, mix_out_ms = NULL, auto_mix_out_ms = NULL WHERE id = ?");
        q.addBindValue(title);
        q.addBindValue(std::max<qint64>(1000, estimateMs));
        q.addBindValue(cat);
        q.addBindValue(id);
        run(q);
    }
    DbQuery q;
    q.prepare("UPDATE hook_promos SET hook_count = ?, len_s = ?, marked = ?, intro_item = ?, sfx_item = ?, outro_item = ?, pick = ?, window_min = ?, skip_n = ?, uniq = ?, picked = '', sig = '' WHERE item_id = ?");
    q.addBindValue(std::clamp(h.count, 1, 5));
    q.addBindValue(std::clamp(h.lenS, 3, 30));
    q.addBindValue(h.markedOnly ? 1 : 0);
    for (int x : {h.introItem, h.sfxItem, h.outroItem}) q.addBindValue(x > 0 ? QVariant(x) : QVariant());
    q.addBindValue(std::clamp(h.pick, 0, 2));
    q.addBindValue(std::clamp(h.windowMin, 5, 240));
    q.addBindValue(std::clamp(h.skip, 0, 10));
    q.addBindValue(h.unique ? 1 : 0);
    q.addBindValue(id);
    run(q);
    // A teljes hangtár nem töltődik újra: az items() a saját írásokat elemenként veszi át (nagy hangtárnál, szerveren másodpercekig tartana).
    QTimer::singleShot(0, this, [this] { emit itemsChanged(); });
    return id;
}

QHash<int, HookPromo> Database::hookPromos()
{
    QHash<int, HookPromo> out;
    DbQuery q;
    if (!q.exec("SELECT item_id, hook_count, len_s, marked, COALESCE(intro_item, 0), COALESCE(sfx_item, 0), COALESCE(outro_item, 0), sig, pick, window_min, skip_n, uniq, picked FROM hook_promos")) return out;
    while (q.next()) {
        HookPromo h;
        h.itemId = q.value(0).toInt();
        h.count = q.value(1).toInt();
        h.lenS = q.value(2).toInt();
        h.markedOnly = q.value(3).toInt() != 0;
        h.introItem = q.value(4).toInt();
        h.sfxItem = q.value(5).toInt();
        h.outroItem = q.value(6).toInt();
        h.sig = q.value(7).toString();
        h.pick = q.value(8).toInt();
        h.windowMin = q.value(9).toInt();
        h.skip = q.value(10).toInt();
        h.unique = q.value(11).toInt() != 0;
        h.picked = q.value(12).toString();
        out.insert(h.itemId, h);
    }
    return out;
}

void Database::setHookPicked(int itemId, const QString &picked)
{
    DbQuery q;
    q.prepare("UPDATE hook_promos SET picked = ? WHERE item_id = ?");
    q.addBindValue(picked.isNull() ? QStringLiteral("") : picked);
    q.addBindValue(itemId);
    run(q);
}

bool Database::setHookRender(int itemId, const QString &path, qint64 durationMs, const QString &title, const QString &artist, const QString &sig)
{
    DbQuery q;
    q.prepare("UPDATE items SET file_path = ?, file_size = ?, file_mtime = ?, duration_ms = ?, title = ?, artist = ?, auto_mix_out_ms = NULL, lufs = NULL, peak_db = NULL WHERE id = ?");
    const QFileInfo fi(path);
    q.addBindValue(path);
    q.addBindValue(fi.size());
    q.addBindValue(fi.lastModified().toSecsSinceEpoch());
    q.addBindValue(durationMs);
    q.addBindValue(title);
    q.addBindValue(artist);
    q.addBindValue(itemId);
    if (!run(q)) return false;
    DbQuery w;
    w.prepare("DELETE FROM waveforms WHERE item_id = ?");
    w.addBindValue(itemId);
    run(w);
    DbQuery p;
    p.prepare("UPDATE hook_promos SET sig = ? WHERE item_id = ?");
    p.addBindValue(sig);
    p.addBindValue(itemId);
    run(p);
    // A teljes hangtár nem töltődik újra: az items() a saját írásokat elemenként veszi át (nagy hangtárnál, szerveren másodpercekig tartana).
    emit itemsChanged();
    return true;
}

void Database::setItemEnds(int id, qint64 cueOutMs, qint64 mixInMs)
{
    DbQuery q;
    q.prepare("UPDATE items SET cue_out_ms = ?, mix_in_ms = ? WHERE id = ?");
    q.addBindValue(cueOutMs > 0 ? QVariant(cueOutMs) : QVariant());
    q.addBindValue(mixInMs > 0 ? QVariant(mixInMs) : QVariant());
    q.addBindValue(id);
    run(q);
}

void Database::setItemLastPlayed(int id, qint64 unixSecs)
{
    if (unixSecs <= 0) return;
    DbQuery q;
    q.prepare("UPDATE items SET last_played_at = MAX(COALESCE(last_played_at, 0), ?) WHERE id = ?");
    q.addBindValue(unixSecs);
    q.addBindValue(id);
    run(q);
}

QHash<int, QString> Database::eraseBlockers(const QVector<int> &ids)
{
    const QSet<int> want(ids.begin(), ids.end());
    QHash<int, QString> out;
    DbQuery q;
    // Az első még várakozó helye; ha már csak lejátszott sora van, a lista előzményei tartják.
    if (q.exec("SELECT e.item_id, p.air_date, p.hour, e.status FROM playlist_entries e JOIN playlists p ON p.id = e.playlist_id ORDER BY p.air_date, p.hour, e.position"))
        while (q.next()) {
            const int id = q.value(0).toInt();
            if (!want.contains(id)) continue;
            const bool waiting = q.value(3).toString() == QLatin1String("pending") || q.value(3).toString() == QLatin1String("playing");
            const QDate d = QDate::fromString(q.value(1).toString().left(10), Qt::ISODate);
            if (!waiting) {
                if (!out.contains(id)) out.insert(id, TR("a playlistben van (már lement, a lista ürítése után törölhető)"));
            } else if (!out.value(id).startsWith(QChar(0x200B))) {
                const QString day = d == eter::now().date() ? TR("ma") : datetext::shortDate(d);
                out.insert(id, QChar(0x200B) + TR("a playlistben van: %1, %2 óra").arg(day).arg(q.value(2).toInt()));
            }
        }
    for (QString &t : out) t.remove(QChar(0x200B));
    const QDate today = eter::now().date();
    for (const AdCampaign &c : adCampaigns()) {
        if (!c.enabled || c.endDate < today) continue;
        for (int id : c.spots)
            if (want.contains(id)) {
                const QString t = TR("kampány része: %1").arg(c.name);
                out.insert(id, out.contains(id) ? out.value(id) + QStringLiteral(", ") + t : t);
            }
    }
    return out;
}

bool Database::deleteItem(int id, QString *err)
{
    DbQuery q;
    q.prepare("DELETE FROM items WHERE id = ?");
    q.addBindValue(id);
    if (!q.exec()) {
        if (err) *err = writeError(q, TR("Az elem a playlistben szerepel, előbb onnan vedd ki."));
        return false;
    }
    setItemCover(id, {});                      // az azonosítót később új elem kaphatja
    return true;
}

void Database::setItemTitleArtist(int id, const QString &title, const QString &artist)
{
    DbQuery q;
    q.prepare("UPDATE items SET title = CASE WHEN ? <> '' THEN ? ELSE title END, artist = ? WHERE id = ?");
    q.addBindValue(title.isNull() ? QStringLiteral("") : title);
    q.addBindValue(title.isNull() ? QStringLiteral("") : title);
    q.addBindValue(artist.isNull() ? QStringLiteral("") : artist);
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
    DbQuery q;
    int done = 0;
    QHash<int, int> merged;
    static const char *refs[][2] = {
        {"playlist_entries", "item_id"}, {"saved_playlist_items", "item_id"}, {"clock_slots", "item_id"},
        {"carts", "item_id"}, {"timed_events", "item_id"}, {"play_log", "item_id"}, {"web_requests", "item_id"},
        {"transitions", "vt_item_id"}, {"ad_plays", "item_id"}, {"ad_schedule_hist", "item_id"},
        {"clock_slots", "hook_intro_item"}, {"clock_slots", "hook_sfx_item"}, {"clock_slots", "hook_outro_item"},
        {"ad_groups", "ad_intro_item"}, {"ad_groups", "ad_outro_item"}, {"hook_promos", "intro_item"}, {"hook_promos", "sfx_item"}, {"hook_promos", "outro_item"}};
    for (int id : removeIds) {
        if (id == keepId || id <= 0) continue;
        bool ok = true;
        for (const auto &r : refs) {
            q.prepare(QStringLiteral("UPDATE %1 SET %2 = ? WHERE %2 = ?").arg(QLatin1String(r[0]), QLatin1String(r[1])));
            q.addBindValue(keepId);
            q.addBindValue(id);
            ok = ok && run(q);
        }
        // Kampányok és további kategóriák: ha a megtartott elem már szerepel ugyanott, egyszer marad (a régi sor az elemmel törlődik).
        q.prepare("INSERT OR IGNORE INTO ad_campaign_spots (campaign_id, item_id, position) "
                  "SELECT campaign_id, ?, position FROM ad_campaign_spots WHERE item_id = ?");
        q.addBindValue(keepId);
        q.addBindValue(id);
        ok = ok && run(q);
        q.prepare("INSERT OR IGNORE INTO item_categories (item_id, category_id) SELECT k.id, c.category_id FROM item_categories c "
                  "JOIN items k ON k.id = ? WHERE c.item_id = ? AND c.category_id <> k.category_id");
        q.addBindValue(keepId);
        q.addBindValue(id);
        ok = ok && run(q);
        q.prepare("UPDATE items SET play_count = play_count + COALESCE((SELECT n FROM (SELECT MAX(play_count) AS n FROM items WHERE id = ?) x), 0), "
                  "last_played_at = MAX(COALESCE(last_played_at, 0), COALESCE((SELECT n FROM (SELECT MAX(last_played_at) AS n FROM items WHERE id = ?) y), 0)) "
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
        if (const QByteArray c = itemCover(id); !c.isEmpty()) {
            if (itemCover(keepId).isEmpty()) setItemCover(keepId, c);
            setItemCover(id, {});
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
    beginBatch();
    DbQuery q;
    q.prepare("UPDATE items SET enabled = ?, disabled_reason = ?, disabled_at = ? WHERE id = ?");
    for (int id : ids) {
        q.addBindValue(enabled ? 1 : 0);
        q.addBindValue(enabled ? QVariant() : QVariant(reason));
        q.addBindValue(enabled ? QVariant() : QVariant(QDateTime::currentSecsSinceEpoch()));
        q.addBindValue(id);
        run(q);
    }
    endBatch();
    emit itemsChanged();
}

void Database::setItemDuration(int id, qint64 ms)
{
    DbQuery q;
    q.prepare("UPDATE items SET duration_ms = ? WHERE id = ? AND duration_ms <> ?");
    q.addBindValue(ms);
    q.addBindValue(id);
    q.addBindValue(ms);
    run(q);
}

void Database::setItemAutoMix(int id, qint64 mixOutMs)
{
    DbQuery q;
    q.prepare("UPDATE items SET auto_mix_out_ms = ? WHERE id = ?");
    q.addBindValue(mixOutMs);
    q.addBindValue(id);
    run(q);
}

void Database::beginRaw() { QSqlDatabase::database().transaction(); }
void Database::commitRaw() { QSqlDatabase::database().commit(); }
void Database::beginBatch() { if (!batchHold_) beginRaw(); }
void Database::endBatch() { if (!batchHold_) commitRaw(); }

// --------------------------------------------------------------- playlist

int Database::playlistFor(const QDate &date, int hour, int *key)
{
    if (key) *key = date.toString("yyyyMMdd").toInt() * 100 + hour;
    const QString d = date.toString(Qt::ISODate);
    DbQuery q;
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

// A „következő hely” belső lekérdezése külön (származtatott) táblából jön: a MySQL 8 nem engedi, hogy az írt táblából
// közvetlenül olvasson (1093-as hiba). A MariaDB-n és az SQLite-on ugyanaz az eredmény.
Entry Database::addEntry(int playlistId, int itemId, const QString &source, int fixedStartS, int groupId, const QString &groupName, bool rotate)
{
    Entry e;
    DbQuery q;
    // Rotáló szám eleme: a sor is rotál (a változat betöltéskor dől el).
    if (rotate && cartrot::any(this)) {
        q.prepare("SELECT 1 FROM cart_rotation r JOIN items i ON i.cart_no = r.cart_no WHERE i.id = ? AND i.cart_no > 0 AND r.mode <> 'off'");
        q.addBindValue(itemId);
        if (run(q) && q.next()) e.rot = 1;
    }
    q.prepare("INSERT INTO playlist_entries (playlist_id, position, item_id, source, fixed_start_s, group_id, group_name, rot) VALUES "
              "(?, (SELECT p FROM (SELECT COALESCE(MAX(position), 0) + 1 AS p FROM playlist_entries WHERE playlist_id = ? AND aside = 0) x), ?, ?, ?, ?, ?, ?)");
    q.addBindValue(playlistId);
    q.addBindValue(playlistId);
    q.addBindValue(itemId);
    q.addBindValue(source);
    q.addBindValue(fixedStartS >= 0 ? QVariant(fixedStartS) : QVariant());
    q.addBindValue(groupId > 0 ? QVariant(groupId) : QVariant());
    q.addBindValue(groupId > 0 ? QVariant(groupName) : QVariant());
    q.addBindValue(e.rot);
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

void Database::setEntryItem(int entryId, int itemId, int rot)
{
    DbQuery q;
    q.prepare("UPDATE playlist_entries SET item_id = ?, rot = ? WHERE id = ?");
    q.addBindValue(itemId);
    q.addBindValue(rot);
    q.addBindValue(entryId);
    run(q);
}

void Database::setEntryRot(int entryId, int rot)
{
    DbQuery q;
    q.prepare("UPDATE playlist_entries SET rot = ? WHERE id = ?");
    q.addBindValue(rot);
    q.addBindValue(entryId);
    run(q);
}

void Database::setItemRotWeight(int itemId, int weight)
{
    DbQuery q;
    q.prepare("UPDATE items SET rot_weight = ? WHERE id = ?");
    q.addBindValue(std::clamp(weight, 1, 99));
    q.addBindValue(itemId);
    run(q);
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
    DbQuery q;
    q.prepare("UPDATE playlist_entries SET overlay_offset_ms = ?, overlay_duck_db = ? WHERE id = ?");
    q.addBindValue(on ? QVariant(offsetMs) : QVariant());
    q.addBindValue(on ? duckDb : 0.0);
    q.addBindValue(entryId);
    run(q);
}

void Database::setEntryTrans(int entryId, const ClockTrans &t)
{
    DbQuery q;
    q.prepare("UPDATE playlist_entries SET trans = ? WHERE id = ?");
    q.addBindValue(t.toString());
    q.addBindValue(entryId);
    run(q);
}

void Database::setEntryNote(int entryId, const QString &note)
{
    DbQuery q;
    q.prepare("UPDATE playlist_entries SET note = ? WHERE id = ?");
    q.addBindValue(note.isNull() ? QStringLiteral("") : note);
    q.addBindValue(entryId);
    run(q);
}

void Database::setEntryGroup(int entryId, int groupId, const QString &groupName)
{
    DbQuery q;
    q.prepare("UPDATE playlist_entries SET group_id = ?, group_name = ? WHERE id = ?");
    q.addBindValue(groupId > 0 ? QVariant(groupId) : QVariant());
    q.addBindValue(groupId > 0 ? QVariant(groupName) : QVariant());
    q.addBindValue(entryId);
    run(q);
}

// -------------------------------------------------------- időzített események

// ---- Védett műsorok

QString GuardSettings::toJson() const
{
    return QString::fromUtf8(QJsonDocument(QJsonObject{{"protect", protect}, {"natural", natural}, {"nostretch", noStretch}, {"ads", ads},
                                                       {"after", after}, {"after_playlist", afterPlaylist}, {"resume", resume}, {"ask_next", askNext}})
                                 .toJson(QJsonDocument::Compact));
}

GuardSettings GuardSettings::fromJson(const QString &s)
{
    GuardSettings p;
    const QJsonObject o = QJsonDocument::fromJson(s.toUtf8()).object();
    p.protect = o.value("protect").toBool(true);
    p.natural = o.value("natural").toBool(true);
    p.noStretch = o.value("nostretch").toBool(true);
    p.ads = std::clamp(o.value("ads").toInt(), 0, 2);
    const auto pick = [&o](const char *key, const QStringList &ok) {
        const QString v = o.value(QLatin1String(key)).toString();
        return ok.contains(v) ? v : ok.first();
    };
    p.after = pick("after", {"time", "next", "fix", "playlist", "stop"});
    p.afterPlaylist = o.value("after_playlist").toInt();
    p.resume = pick("resume", {"clock", "pos", "start", "next", "normal", "ask"});
    p.askNext = o.value("ask_next").toBool(true);
    return p;
}

static const char *kKeyExpr = "(CAST(REPLACE(air_date, '-', '') AS INTEGER) * 100 + hour)";

// ---- Zárolás és változatok

void Database::setEntriesLocked(const QVector<int> &entryIds, int level, const QString &info)
{
    beginBatch();
    DbQuery q;
    q.prepare("UPDATE playlist_entries SET locked = ?, lock_info = ? WHERE id = ?");
    for (int id : entryIds) {
        q.bindValue(0, level);
        q.bindValue(1, level && !info.isEmpty() ? info : QStringLiteral(""));
        q.bindValue(2, id);
        run(q);
    }
    endBatch();
}

void Database::setHourLocked(int playlistId, bool on, const QString &info)
{
    DbQuery q;
    q.prepare("UPDATE playlists SET locked = ?, lock_info = ? WHERE id = ?");
    q.addBindValue(on ? 1 : 0);
    q.addBindValue(on && !info.isEmpty() ? info : QStringLiteral(""));
    q.addBindValue(playlistId);
    run(q);
}

QHash<int, QString> Database::lockedPlaylists()
{
    QHash<int, QString> out;
    DbQuery q("SELECT id, lock_info FROM playlists WHERE locked <> 0");
    while (q.next()) out.insert(q.value(0).toInt(), q.value(1).toString());
    return out;
}

QHash<int, QString> Database::lockedHours(const QDate &date)
{
    QHash<int, QString> out;
    DbQuery q;
    q.prepare("SELECT hour, lock_info FROM playlists WHERE air_date = ? AND locked <> 0");
    q.addBindValue(date.toString(Qt::ISODate));
    if (run(q))
        while (q.next()) out.insert(q.value(0).toInt(), q.value(1).toString());
    return out;
}

bool Database::hourHeld(int key)
{
    DbQuery q;
    q.prepare(QStringLiteral("SELECT p.id FROM playlists p WHERE %1 = ? AND (p.reserved <> 0 OR p.locked <> 0 OR EXISTS "
                             "(SELECT 1 FROM playlist_entries e WHERE e.playlist_id = p.id AND e.status = 'pending' AND e.locked <> 0))").arg(kKeyExpr));
    q.addBindValue(key);
    return run(q) && q.next();
}

int Database::addLogVersion(const LogVersion &v, const QByteArray &data)
{
    DbQuery q;
    q.prepare("INSERT INTO log_versions (air_date, made_at, kind, label, who, data) VALUES (?, ?, ?, ?, ?, ?)");
    q.addBindValue(v.date.toString(Qt::ISODate));
    q.addBindValue(v.madeAt > 0 ? v.madeAt : QDateTime::currentSecsSinceEpoch());
    q.addBindValue(v.kind);
    q.addBindValue(v.label.isEmpty() ? QStringLiteral("") : v.label);
    q.addBindValue(v.who.isEmpty() ? QStringLiteral("") : v.who);
    q.addBindValue(data);
    if (!run(q)) return 0;
    const int id = q.lastInsertId().toInt();
    // Naponként legfeljebb 60 változat: a legrégebbi automatikusak törlődnek.
    q.finish();
    q.prepare("SELECT id FROM log_versions WHERE air_date = ? AND kind <> 'manual' AND kind <> 'first' ORDER BY made_at DESC, id DESC");
    q.addBindValue(v.date.toString(Qt::ISODate));
    QStringList old;
    if (run(q))
        for (int n = 0; q.next(); ++n)
            if (n >= 60) old << q.value(0).toString();
    q.finish();
    if (!old.isEmpty()) q.exec(QStringLiteral("DELETE FROM log_versions WHERE id IN (%1)").arg(old.join(QLatin1Char(','))));
    return id;
}

QVector<LogVersion> Database::logVersions(const QDate &date)
{
    QVector<LogVersion> out;
    DbQuery q;
    q.prepare("SELECT id, made_at, kind, label, who FROM log_versions WHERE air_date = ? ORDER BY made_at DESC, id DESC");
    q.addBindValue(date.toString(Qt::ISODate));
    if (run(q))
        while (q.next()) out.push_back({q.value(0).toInt(), date, q.value(1).toLongLong(), q.value(2).toString(), q.value(3).toString(), q.value(4).toString()});
    return out;
}

QByteArray Database::logVersionData(int id)
{
    DbQuery q;
    q.prepare("SELECT data FROM log_versions WHERE id = ?");
    q.addBindValue(id);
    return run(q) && q.next() ? q.value(0).toByteArray() : QByteArray();
}

static constexpr qint64 kAsideStep = 1000000;      // a félretett sor pozíciója: ennyiszer a műsor azonosítója + az eredeti

QVector<Program> Database::openPrograms()
{
    QVector<Program> out;
    DbQuery q("SELECT id, group_id, name, start_at, end_at, status, settings, progress, missed, moved FROM programs "
              "WHERE status IN ('planned','running') ORDER BY start_at, id");
    while (q.next()) {
        Program p;
        p.id = q.value(0).toInt();
        p.groupId = q.value(1).toInt();
        p.name = q.value(2).toString();
        p.startAt = q.value(3).toLongLong();
        p.endAt = q.value(4).toLongLong();
        p.status = q.value(5).toString();
        p.set = GuardSettings::fromJson(q.value(6).toString());
        p.progress = q.value(7).toString();
        p.missed = q.value(8).toString();
        p.moved = q.value(9).toString();
        out.push_back(p);
    }
    return out;
}

bool Database::saveProgram(Program &p)
{
    DbQuery q;
    if (p.id > 0)
        q.prepare("UPDATE programs SET group_id = ?, name = ?, start_at = ?, end_at = ?, status = ?, settings = ?, progress = ?, missed = ?, moved = ? WHERE id = ?");
    else
        q.prepare("INSERT INTO programs (group_id, name, start_at, end_at, status, settings, progress, missed, moved) VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?)");
    // Az üres QString NULL-ként kerülne be, az oszlopok viszont nem lehetnek üresek.
    auto text = [](const QString &s) { return s.isNull() ? QStringLiteral("") : s; };
    q.addBindValue(p.groupId);
    q.addBindValue(text(p.name));
    q.addBindValue(p.startAt);
    q.addBindValue(p.endAt);
    q.addBindValue(p.status);
    q.addBindValue(p.set.toJson());
    q.addBindValue(text(p.progress));
    q.addBindValue(text(p.missed));
    q.addBindValue(text(p.moved));
    if (p.id > 0) q.addBindValue(p.id);
    if (!run(q)) return false;
    if (p.id <= 0) p.id = q.lastInsertId().toInt();
    return p.id > 0;
}

void Database::setProgramProgress(int id, const QString &json)
{
    DbQuery q;
    q.prepare("UPDATE programs SET progress = ? WHERE id = ?");
    q.addBindValue(json);
    q.addBindValue(id);
    run(q);
}

void Database::setEntriesAside(const QVector<int> &entryIds, int programId)
{
    if (entryIds.isEmpty() || programId <= 0) return;
    beginBatch();
    DbQuery q;
    q.prepare("UPDATE playlist_entries SET aside = ?, position = position + ? WHERE id = ? AND aside = 0");
    for (int id : entryIds) {
        q.bindValue(0, programId);
        q.bindValue(1, kAsideStep * programId);
        q.bindValue(2, id);
        run(q);
    }
    endBatch();
}

void Database::returnAside(int entryId, int programId, int playlistId, int position)
{
    DbQuery q;
    q.prepare("UPDATE playlist_entries SET aside = ?, playlist_id = ?, position = ? WHERE id = ? AND status = 'pending'");
    q.addBindValue(programId);
    q.addBindValue(playlistId);
    q.addBindValue(kAsideStep * programId + position);
    q.addBindValue(entryId);
    run(q);
}

QHash<int, int> Database::entryPositions(const QVector<int> &entryIds)
{
    QHash<int, int> out;
    if (entryIds.isEmpty()) return out;
    QStringList ids;
    for (int id : entryIds) ids << QString::number(id);
    DbQuery q;
    if (q.exec(QStringLiteral("SELECT id, position FROM playlist_entries WHERE id IN (%1)").arg(ids.join(QLatin1Char(',')))))
        while (q.next()) out.insert(q.value(0).toInt(), q.value(1).toInt());
    return out;
}

// Az óránkénti sorrend: ami az órában maradt, utána a félretett sorok az eredeti sorrendjükben.
void Database::restoreAside(int programId, int fromKey)
{
    QMap<int, QVector<int>> back;
    DbQuery q;
    q.prepare("SELECT e.id, e.playlist_id FROM playlist_entries e JOIN playlists p ON p.id = e.playlist_id WHERE e.aside = ? AND e.status = 'pending' "
              "AND (CAST(REPLACE(p.air_date, '-', '') AS INTEGER) * 100 + p.hour) >= ? ORDER BY e.playlist_id, e.position");
    q.addBindValue(programId);
    q.addBindValue(fromKey);
    if (run(q))
        while (q.next()) back[q.value(1).toInt()] << q.value(0).toInt();
    q.finish();
    beginBatch();
    for (auto it = back.cbegin(); it != back.cend(); ++it) {
        q.prepare("SELECT COALESCE(MAX(position), 0) FROM playlist_entries WHERE playlist_id = ? AND aside = 0");
        q.addBindValue(it.key());
        int pos = run(q) && q.next() ? q.value(0).toInt() : 0;
        q.finish();
        q.prepare("UPDATE playlist_entries SET aside = 0, position = ? WHERE id = ?");
        for (int id : it.value()) {
            q.bindValue(0, ++pos);
            q.bindValue(1, id);
            run(q);
        }
        q.finish();
    }
    endBatch();
}

void Database::finishAside(int programId)
{
    DbQuery q;
    q.prepare("UPDATE playlist_entries SET status = 'skipped' WHERE aside = ? AND status = 'pending'");
    q.addBindValue(programId);
    run(q);
}

int Database::asideCount(int programId)
{
    DbQuery q;
    q.prepare("SELECT COUNT(*) FROM playlist_entries WHERE aside = ? AND status = 'pending'");
    q.addBindValue(programId);
    return run(q) && q.next() ? q.value(0).toInt() : 0;
}

void Database::setAdDue(int entryId, qint64 dueAt)
{
    DbQuery q;
    q.prepare("UPDATE ad_entries SET due_at = ? WHERE entry_id = ? AND due_at IS NOT NULL");
    q.addBindValue(dueAt);
    q.addBindValue(entryId);
    run(q);
}

void Database::setEntryFixedStart(int entryId, int fixedStartS)
{
    DbQuery q;
    q.prepare("UPDATE playlist_entries SET fixed_start_s = ? WHERE id = ?");
    q.addBindValue(fixedStartS >= 0 ? QVariant(fixedStartS) : QVariant());
    q.addBindValue(entryId);
    run(q);
}

void Database::setHourReserved(int playlistId, int value)
{
    DbQuery q;
    q.prepare("UPDATE playlists SET reserved = ? WHERE id = ?");
    q.addBindValue(value);
    q.addBindValue(playlistId);
    run(q);
}

int Database::hourReserved(int playlistId)
{
    DbQuery q;
    q.prepare("SELECT reserved FROM playlists WHERE id = ?");
    q.addBindValue(playlistId);
    return run(q) && q.next() ? q.value(0).toInt() : 0;
}

QHash<int, int> Database::reservedHours(const QDate &date)
{
    QHash<int, int> out;
    DbQuery q;
    q.prepare("SELECT hour, reserved FROM playlists WHERE air_date = ? AND reserved <> 0");
    q.addBindValue(date.toString(Qt::ISODate));
    if (run(q))
        while (q.next()) out.insert(q.value(0).toInt(), q.value(1).toInt());
    return out;
}

void Database::clearReservations(int programId)
{
    DbQuery q;
    q.prepare("UPDATE playlists SET reserved = 0 WHERE reserved = ?");
    q.addBindValue(programId);
    run(q);
}

QVector<TimedEvent> Database::timedEvents()
{
    QVector<TimedEvent> out;
    DbQuery q("SELECT e.id, e.enabled, COALESCE(e.item_id, 0), COALESCE(e.saved_playlist_id, 0), e.action, e.time_s, "
                "COALESCE(e.on_date, ''), e.weekdays, COALESCE(e.last_fired_at, 0), COALESCE(i.title, p.name, c.name, ''), e.program, COALESCE(e.category_id, 0) "
                "FROM timed_events e LEFT JOIN items i ON i.id = e.item_id "
                "LEFT JOIN saved_playlists p ON p.id = e.saved_playlist_id LEFT JOIN categories c ON c.id = e.category_id ORDER BY e.time_s, e.id");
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
        e.program = q.value(10).toString();
        e.categoryId = q.value(11).toInt();
        if (!e.program.isEmpty()) e.action = QStringLiteral("program");   // a táblában „start”: egy régebbi program azonnal indítja
        out.push_back(e);
    }
    return out;
}

int Database::saveTimedEvent(const TimedEvent &e)
{
    DbQuery q;
    if (e.id > 0)
        q.prepare("UPDATE timed_events SET enabled = ?, item_id = ?, saved_playlist_id = ?, action = ?, time_s = ?, "
                  "on_date = ?, weekdays = ?, last_fired_at = ?, program = ?, category_id = ? WHERE id = ?");
    else
        q.prepare("INSERT INTO timed_events (enabled, item_id, saved_playlist_id, action, time_s, on_date, weekdays, last_fired_at, program, category_id) "
                  "VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?)");
    q.addBindValue(e.enabled ? 1 : 0);
    q.addBindValue(e.itemId > 0 ? QVariant(e.itemId) : QVariant());
    q.addBindValue(e.itemId > 0 || e.playlistId <= 0 ? QVariant() : QVariant(e.playlistId));
    const bool program = e.action == QLatin1String("program");
    q.addBindValue(program ? QStringLiteral("start") : e.action);
    q.addBindValue(std::clamp(e.timeS, 0, 86399));
    q.addBindValue(e.date.isValid() ? QVariant(e.date.toString(Qt::ISODate)) : QVariant());
    q.addBindValue(e.weekdays);
    q.addBindValue(e.lastFiredAt > 0 ? QVariant(e.lastFiredAt) : QVariant());
    q.addBindValue(program ? (e.program.isEmpty() ? GuardSettings().toJson() : e.program) : QStringLiteral(""));
    q.addBindValue(e.itemId > 0 || e.playlistId > 0 || e.categoryId <= 0 ? QVariant() : QVariant(e.categoryId));
    if (e.id > 0) q.addBindValue(e.id);
    if (!run(q)) return 0;
    const int id = e.id > 0 ? e.id : q.lastInsertId().toInt();
    emit timedEventsChanged();
    return id;
}

void Database::deleteTimedEvent(int id)
{
    DbQuery q;
    q.prepare("DELETE FROM timed_events WHERE id = ?");
    q.addBindValue(id);
    run(q);
    emit timedEventsChanged();
}

void Database::markEventFired(int id, qint64 occurrence, bool disable)
{
    DbQuery q;
    q.prepare(disable ? "UPDATE timed_events SET last_fired_at = ?, enabled = 0 WHERE id = ?"
                      : "UPDATE timed_events SET last_fired_at = ? WHERE id = ?");
    q.addBindValue(occurrence);
    q.addBindValue(id);
    run(q);
    emit timedEventsChanged();
}

// ---------------------------------------------------------------- cartwall

QVector<Cartwall> Database::cartwalls()
{
    QVector<Cartwall> out;
    DbQuery q("SELECT id, name, COALESCE(color, ''), cols, rows, owner FROM cartwalls ORDER BY position, id");
    while (q.next())
        out.push_back({q.value(0).toInt(), q.value(1).toString(), q.value(2).toString(), std::clamp(q.value(3).toInt(), 1, 8),
                       std::clamp(q.value(4).toInt(), 1, 8), q.value(5).toString()});
    return out;
}

void Database::setCartwallOwner(int id, const QString &owner)
{
    DbQuery q;
    q.prepare("UPDATE cartwalls SET owner = ? WHERE id = ?");
    q.addBindValue(owner.isEmpty() ? QStringLiteral("") : owner);
    q.addBindValue(id);
    run(q);
}

int Database::addCartwall(const QString &name, const QString &color, const QString &owner)
{
    DbQuery q;
    q.prepare("INSERT INTO cartwalls (name, color, owner, position) VALUES (?, ?, ?, (SELECT p FROM (SELECT COALESCE(MAX(position), 0) + 1 AS p FROM cartwalls) x))");
    q.addBindValue(name.trimmed());
    q.addBindValue(color);
    q.addBindValue(owner.isEmpty() ? QStringLiteral("") : owner);
    return run(q) ? q.lastInsertId().toInt() : 0;
}

void Database::updateCartwall(int id, const QString &name, const QString &color)
{
    DbQuery q;
    q.prepare("UPDATE cartwalls SET name = ?, color = ? WHERE id = ?");
    q.addBindValue(name.trimmed());
    q.addBindValue(color);
    q.addBindValue(id);
    run(q);
}

void Database::setCartwallGrid(int id, int cols, int rows)
{
    DbQuery q;
    q.prepare("UPDATE cartwalls SET cols = ?, rows = ? WHERE id = ?");
    q.addBindValue(std::clamp(cols, 1, 8));
    q.addBindValue(std::clamp(rows, 1, 8));
    q.addBindValue(id);
    run(q);
}

void Database::deleteCartwall(int id)
{
    DbQuery q;
    q.prepare("DELETE FROM cartwalls WHERE id = ?");
    q.addBindValue(id);
    run(q);
}

QVector<Cart> Database::carts(int wallId)
{
    QVector<Cart> out;
    DbQuery q;
    // Hangtárelemnél az útvonal és a hossz mindig a hangtárból jön; a felirat felülírható.
    q.prepare("SELECT c.slot, COALESCE(c.item_id, 0), COALESCE(i.file_path, c.file_path, ''), "
              "CASE WHEN c.label <> '' THEN c.label ELSE COALESCE(i.title, '') END, "
              "COALESCE(i.duration_ms, c.duration_ms), c.color, c.span_w, c.span_h, COALESCE(i.cue_in_ms, 0), COALESCE(i.cue_out_ms, 0), c.loop_play, COALESCE(i.cart_no, 0), COALESCE(i.version, 0) "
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
            // Ami a gombon szól: a hangtárelem Cue In és Cue Out pontja között.
            c.cueInMs = q.value(8).toLongLong();
            c.cueOutMs = q.value(9).toLongLong();
            c.loop = q.value(10).toInt() != 0;
            const qint64 end = c.cueOutMs > 0 && (c.durationMs <= 0 || c.cueOutMs < c.durationMs) ? c.cueOutMs : c.durationMs;
            c.durationMs = std::max<qint64>(0, end - c.cueInMs);
            c.cartNo = q.value(11).toInt();
            c.version = q.value(12).toInt();
            out.push_back(c);
        }
    if (cartrot::any(this))
        for (Cart &c : out)
            if (c.itemId && c.cartNo > 0 && cartrot::settings(this, c.cartNo).on()) c.rotating = int(itemVersions(c.cartNo).size());
    return out;
}

void Database::setCart(int wallId, const Cart &cart)
{
    DbQuery q;
    q.prepare("INSERT INTO carts (wall_id, slot, item_id, file_path, label, duration_ms, color, span_w, span_h, loop_play) "
              "VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?) "
              "ON CONFLICT(wall_id, slot) DO UPDATE SET item_id = excluded.item_id, file_path = excluded.file_path, "
              "label = excluded.label, duration_ms = excluded.duration_ms, color = excluded.color, "
              "span_w = excluded.span_w, span_h = excluded.span_h, loop_play = excluded.loop_play");
    q.addBindValue(wallId);
    q.addBindValue(cart.slot);
    q.addBindValue(cart.itemId > 0 ? QVariant(cart.itemId) : QVariant());
    q.addBindValue(cart.itemId > 0 ? QVariant() : QVariant(cart.path));
    q.addBindValue(cart.label.isEmpty() ? QStringLiteral("") : cart.label);   // üres, de nem NULL
    q.addBindValue(cart.durationMs);
    q.addBindValue(cart.color.isEmpty() ? QStringLiteral("") : cart.color);
    q.addBindValue(std::clamp(cart.spanW, 1, 2));
    q.addBindValue(std::clamp(cart.spanH, 1, 2));
    q.addBindValue(cart.loop ? 1 : 0);
    run(q);
}

void Database::clearCart(int wallId, int slot)
{
    DbQuery q;
    q.prepare("DELETE FROM carts WHERE wall_id = ? AND slot = ?");
    q.addBindValue(wallId);
    q.addBindValue(slot);
    run(q);
}

// ------------------------------------------------------ mentett playlistek

QVector<SavedPlaylist> Database::savedPlaylists()
{
    QVector<SavedPlaylist> out;
    DbQuery q("SELECT s.id, s.category_id, s.name, c.name, COALESCE(c.color, ''), "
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
    ensureCatPaths();
    QVector<Item> out;
    DbQuery q;
    q.prepare(QStringLiteral("SELECT " ETER_ITEM_COLS " FROM saved_playlist_items x JOIN items i ON i.id = x.item_id "
                             "JOIN categories c ON c.id = i.category_id WHERE x.playlist_id = ? ORDER BY x.position"));
    q.addBindValue(playlistId);
    if (run(q))
        while (q.next()) out.push_back(readItem(q, 0));
    return out;
}

int Database::saveSavedPlaylist(int id, int categoryId, const QString &name, const QVector<int> &itemIds, QString *err)
{
    DbQuery q;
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
        const QString why = writeError(q, TR("Ilyen nevű playlist már van ebben a kategóriában."));
        q.exec("ROLLBACK");
        if (err) *err = why;
        return 0;
    }
    if (id <= 0) id = q.lastInsertId().toInt();
    q.prepare("DELETE FROM saved_playlist_items WHERE playlist_id = ?");
    q.addBindValue(id);
    bool ok = run(q);
    QString why = ok ? QString() : writeError(q, QString());
    int pos = 0;
    for (int itemId : itemIds) {
        if (!ok) break;
        // A hangtárból közben törölt elem kimarad (a SELECT nem ad sort); minden más hiba az egész mentést visszavonja.
        q.prepare("INSERT INTO saved_playlist_items (playlist_id, position, item_id) SELECT ?, ?, id FROM items WHERE id = ?");
        q.addBindValue(id);
        q.addBindValue(pos + 1);
        q.addBindValue(itemId);
        ok = run(q);
        if (!ok) why = writeError(q, QString());
        else if (q.numRowsAffected() > 0) ++pos;
    }
    if (ok && !q.exec("COMMIT")) {
        ok = false;
        why = writeError(q, QString());
    }
    if (!ok) {
        q.exec("ROLLBACK");
        if (err) *err = why;
        return 0;
    }
    emit savedPlaylistsChanged();
    emit categoriesChanged();
    return id;
}

void Database::deleteSavedPlaylist(int id)
{
    DbQuery q;
    q.prepare("DELETE FROM saved_playlists WHERE id = ?");
    q.addBindValue(id);
    run(q);
    emit savedPlaylistsChanged();
    emit categoriesChanged();
}

void Database::applyStationTime()
{
    const QByteArray id = setting(QStringLiteral("station_tz"), QString()).toLatin1();
    if (id != eter::stationZone() && !eter::setStationZone(id)) {
        static QByteArray told;
        if (told != id) elog::warning(QStringLiteral("Óra"), QStringLiteral("ismeretlen időzóna: %1, a gép időzónája marad").arg(QString::fromLatin1(id)));
        told = id;
    }
    eter::setShiftRules(eter::ShiftRules::fromString(setting(QStringLiteral("dst_rules"), QString())));
}

int Database::playlistKeyOf(int playlistId)
{
    DbQuery q;
    q.prepare("SELECT air_date, hour FROM playlists WHERE id = ?");
    q.addBindValue(playlistId);
    if (!run(q) || !q.next()) return 0;
    return QDate::fromString(q.value(0).toString(), Qt::ISODate).toString("yyyyMMdd").toInt() * 100 + q.value(1).toInt();
}

QSet<int> Database::generatedHours(const QDate &date)
{
    QSet<int> out;
    DbQuery q;
    q.prepare("SELECT hour FROM playlists WHERE air_date = ? AND generated_at IS NOT NULL");
    q.addBindValue(date.toString(Qt::ISODate));
    if (run(q))
        while (q.next()) out.insert(q.value(0).toInt());
    return out;
}

bool Database::playlistGenerated(int playlistId)
{
    DbQuery q;
    q.prepare("SELECT generated_at IS NOT NULL FROM playlists WHERE id = ?");
    q.addBindValue(playlistId);
    return run(q) && q.next() && q.value(0).toBool();
}

int Database::playlistEntryCount(int playlistId)
{
    DbQuery q;
    q.prepare("SELECT COUNT(*) FROM playlist_entries WHERE playlist_id = ?");
    q.addBindValue(playlistId);
    return run(q) && q.next() ? q.value(0).toInt() : 0;
}

void Database::markGenerated(int playlistId, int clockId)
{
    DbQuery q;
    q.prepare("UPDATE playlists SET generated_at = unixepoch(), clock_id = ? WHERE id = ?");
    q.addBindValue(clockId > 0 ? QVariant(clockId) : QVariant());
    q.addBindValue(playlistId);
    run(q);
}


void Database::deleteSchedulerEntriesFrom(int fromKey)
{
    DbQuery q;
    // A foglalt órák (védett műsor) érintetlenek.
    q.prepare(QStringLiteral("DELETE FROM playlist_entries WHERE source = 'scheduler' AND status = 'pending' AND aside = 0 AND locked = 0 "
                             "AND playlist_id IN (SELECT id FROM playlists WHERE reserved = 0 AND locked = 0 AND %1 >= ?)").arg(kKeyExpr));
    q.addBindValue(fromKey);
    run(q);
    q.prepare(QStringLiteral("UPDATE playlists SET generated_at = NULL WHERE reserved = 0 AND locked = 0 AND %1 >= ?").arg(kKeyExpr));
    q.addBindValue(fromKey);
    run(q);
}

void Database::deleteSchedulerEntriesAt(int key)
{
    DbQuery q;
    q.prepare(QStringLiteral("DELETE FROM playlist_entries WHERE source = 'scheduler' AND status = 'pending' AND aside = 0 AND locked = 0 "
                             "AND playlist_id IN (SELECT id FROM playlists WHERE reserved = 0 AND locked = 0 AND %1 = ?)").arg(kKeyExpr));
    q.addBindValue(key);
    run(q);
    q.prepare(QStringLiteral("UPDATE playlists SET generated_at = NULL WHERE reserved = 0 AND locked = 0 AND %1 = ?").arg(kKeyExpr));
    q.addBindValue(key);
    run(q);
}

void Database::purgeSchedulerEntriesBefore(int beforeKey)
{
    DbQuery q;
    // Az elmúlt, adásba nem ment reklámsorok az ütemezett riporthoz megmaradnak („missed”).
    q.prepare(QStringLiteral("INSERT INTO ad_schedule_hist (campaign_id, item_id, air_date, hour, block, status) "
                             "SELECT a.campaign_id, pe.item_id, p.air_date, p.hour, COALESCE(pe.group_name, ''), 'missed' FROM playlist_entries pe "
                             "JOIN playlists p ON p.id = pe.playlist_id JOIN ad_entries a ON a.entry_id = pe.id "
                             "WHERE pe.source = 'scheduler' AND pe.status = 'pending' AND pe.aside = 0 AND p.reserved <= 0 AND (CAST(REPLACE(p.air_date, '-', '') AS INTEGER) * 100 + p.hour) < ?"));
    q.addBindValue(beforeKey);
    run(q);
    q.prepare(QStringLiteral("DELETE FROM playlist_entries WHERE source = 'scheduler' AND status = 'pending' AND aside = 0 "
                             "AND playlist_id IN (SELECT id FROM playlists WHERE reserved <= 0 AND %1 < ?)").arg(kKeyExpr));   // a műsor óráit a műsor zárja le
    q.addBindValue(beforeKey);
    run(q);
}

void Database::setEntryStatus(int entryId, const QString &status)
{
    DbQuery q;
    q.prepare("UPDATE playlist_entries SET status = ? WHERE id = ?");
    q.addBindValue(status);
    q.addBindValue(entryId);
    run(q);
}

void Database::setEntryParked(int entryId, bool parked)
{
    DbQuery q;
    q.prepare("UPDATE playlist_entries SET parked = ? WHERE id = ?");
    q.addBindValue(parked ? 1 : 0);
    q.addBindValue(entryId);
    run(q);
}

void Database::deleteEntry(int entryId)
{
    DbQuery q;
    q.prepare("DELETE FROM playlist_entries WHERE id = ?");
    q.addBindValue(entryId);
    run(q);
}

int Database::openEntriesForItem(int itemId)
{
    DbQuery q;
    q.prepare("SELECT COUNT(*) FROM playlist_entries WHERE item_id = ? AND status IN ('pending','playing')");
    q.addBindValue(itemId);
    return q.exec() && q.next() ? q.value(0).toInt() : 0;
}

void Database::deleteDoneEntriesForItem(int itemId)
{
    DbQuery q;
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
        DbQuery s;
        if (!in.isEmpty()
            && s.exec(QStringLiteral("SELECT id, playlist_id, position FROM playlist_entries WHERE playlist_id IN (%1)").arg(in.join(QLatin1Char(',')))))
            while (s.next()) cur.insert(s.value(0).toInt(), {s.value(1).toInt(), s.value(2).toInt()});
    }
    QVector<std::array<int, 3>> moved;         // azonosító, óra, új pozíció
    // Ami nincs a listában (újraindítás előtt lejátszott vagy a memóriából már kikerült sor), annak a helye foglalt: azt átugorja.
    QSet<int> listed;
    for (const auto &r : rows) listed.insert(r.first);
    QSet<QPair<int, int>> taken;
    for (auto it = cur.cbegin(); it != cur.cend(); ++it)
        if (!listed.contains(it.key())) taken.insert(*it);
    QHash<int, int> counter;
    for (const auto &r : rows) {
        int pos = ++counter[r.second];
        while (taken.contains({r.second, pos})) pos = ++counter[r.second];
        const auto it = cur.constFind(r.first);
        if (it == cur.constEnd() || it->first != r.second || it->second != pos) moved.push_back({r.first, r.second, pos});
    }
    if (moved.isEmpty()) return;
    beginBatch();
    DbQuery q;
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

bool Database::fixAutoFollows()
{
    const QString v = setting(QStringLiteral("fix_auto_follow"));
    if (!v.isEmpty()) return v == QLatin1String("1");
    return setting(QStringLiteral("fix_auto_enabled"), QStringLiteral("1")) != QLatin1String("0");
}

QVector<Entry> Database::pendingEntries()
{
    return readEntries(QStringLiteral("e.status = 'pending' AND e.aside = 0"));
}

QVector<Entry> Database::asideEntries(int programId)
{
    return readEntries(QStringLiteral("e.status = 'pending' AND e.aside = %1").arg(programId));
}

QVector<Entry> Database::readEntries(const QString &where)
{
    ensureCatPaths();
    QVector<Entry> out;
    DbQuery q(QStringLiteral(
        "SELECT e.id, e.playlist_id, CAST(REPLACE(p.air_date, '-', '') AS INTEGER) * 100 + p.hour, "
        ETER_ITEM_COLS ", e.source, COALESCE(e.fixed_start_s, -1), COALESCE(e.group_id, 0), COALESCE(e.group_name, ''), "
        "e.overlay_offset_ms, e.overlay_duck_db, e.note, e.trans, e.parked, e.locked, e.lock_info, e.rot "
        "FROM playlist_entries e JOIN playlists p ON p.id = e.playlist_id "
        "JOIN items i ON i.id = e.item_id JOIN categories c ON c.id = i.category_id "
        "WHERE %1 ORDER BY p.air_date, p.hour, e.position").arg(where));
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
        e.locked = q.value(12 + kItemColumns).toInt();
        e.lockInfo = q.value(13 + kItemColumns).toString();
        e.rot = q.value(14 + kItemColumns).toInt();
        out.push_back(e);
    }
    return out;
}

// ------------------------------------------------------------- adásnapló

int Database::logStart(const Item &item, int entryId, int player, const QString &mode)
{
    const qint64 now = QDateTime::currentSecsSinceEpoch();
    DbQuery q;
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
    const int id = logIdOf(q, {now, player, item.kind, item.title});
    if (entryId > 0) {
        // Reklámsor: az adásigazoláshoz és a kampány teljesüléséhez.
        DbQuery a;
        a.prepare("INSERT INTO ad_plays (campaign_id, item_id, aired_at) SELECT campaign_id, ?, ? FROM ad_entries WHERE entry_id = ?");
        a.addBindValue(item.id);
        a.addBindValue(now);
        a.addBindValue(entryId);
        run(a);
    }
    // A hangtár-gyorsítótárban is átírjuk (ha az addig naprakész volt): így a saját írás miatt a
    // következő items() hívás nem olvassa újra a hangtárat (nagy hangtárnál, trigger nélkül ez minden szám után a
    // teljes, több százezer elemes újratöltés volt a fő szálon).
    const bool cacheCurrent = itemsCacheChanges_ >= 0 && itemsCacheChanges_ == dialect::itemWriteCount();
    q.prepare("UPDATE items SET last_played_at = ?, play_count = play_count + 1 WHERE id = ?");
    q.addBindValue(now);
    q.addBindValue(item.id);
    if (run(q) && cacheCurrent) {
        for (Item &it : itemsCache_)
            if (it.id == item.id) {
                it.lastPlayedAt = now;
                ++it.playCount;
                break;
            }
        itemsCacheChanges_ = dialect::itemWriteCount();
    }
    // Nem itemsChanged: az a teljes hangtárat újratöltetné (nagy hangtárnál minden elem indulásakor másodpercekre
    // megállítva a felületet, és vele a mix pontokat). A lejátszás csak a „Legutóbb adásban” adatot érinti.
    emit itemPlayed(item.id, now);
    return id;
}

// A Mikrofon (ON AIR) gomb bekapcsolása az adásnaplóban (elem nélkül; a kikapcsolás a logEnd).
int Database::logMic(const QString &title, const QString &mode)
{
    DbQuery q;
    q.prepare("INSERT INTO play_log (started_at, item_id, entry_id, kind, title, artist, player, mode) "
              "VALUES (?, NULL, NULL, 'mic', ?, '', 1, ?)");
    const qint64 now = QDateTime::currentSecsSinceEpoch();
    q.addBindValue(now);
    q.addBindValue(title);
    q.addBindValue(mode);
    if (!run(q)) return 0;
    return logIdOf(q, {now, 1, QStringLiteral("mic"), title});
}

// A naplósor azonosítója. Kapcsolat nélkül a sor csak később kerül a szerverre, az azonosítója még nincs meg: addig egy
// ideiglenes, negatív szám jelöli, és a lezárás a sor adataiból találja meg.
int Database::logIdOf(const DbQuery &q, const PendingLog &p)
{
    if (const int id = q.lastInsertId().toInt(); id > 0) return id;
    if (!server_) return 0;
    if (pendingLogs_.size() > 1000) pendingLogs_.clear();
    pendingLogs_.insert(--lastPendingLog_, p);
    return lastPendingLog_;
}

void Database::logEnd(int logId, const QString &reason)
{
    if (logId < 0) {
        const auto it = pendingLogs_.constFind(logId);
        if (it == pendingLogs_.constEnd()) return;
        const PendingLog p = *it;
        pendingLogs_.erase(it);
        DbQuery q;
        q.prepare("UPDATE play_log SET ended_at = ?, end_reason = ? WHERE started_at = ? AND player = ? AND kind = ? AND title = ? AND ended_at IS NULL");
        q.addBindValue(QDateTime::currentSecsSinceEpoch());
        q.addBindValue(reason);
        q.addBindValue(p.startedAt);
        q.addBindValue(p.player);
        q.addBindValue(p.kind);
        q.addBindValue(p.title);
        run(q);
        return;
    }
    if (!logId) return;
    DbQuery q;
    q.prepare("UPDATE play_log SET ended_at = ?, end_reason = ? WHERE id = ?");
    q.addBindValue(QDateTime::currentSecsSinceEpoch());
    q.addBindValue(reason);
    q.addBindValue(logId);
    run(q);
}

static QVector<LogRow> readLog(DbQuery &q);

qint64 Database::lastAiredEnd(int hourKey)
{
    DbQuery q;
    q.prepare(QStringLiteral("SELECT l.started_at, COALESCE(l.ended_at, 0), e.item_id FROM play_log l "
                             "JOIN playlist_entries e ON e.id = l.entry_id JOIN playlists p ON p.id = e.playlist_id "
                             "WHERE l.started_at >= ? AND e.status <> 'pending' AND (CAST(REPLACE(p.air_date, '-', '') AS INTEGER) * 100 + p.hour) = ? "
                             "ORDER BY l.started_at DESC, l.id DESC LIMIT 1"));
    q.addBindValue(QDateTime::currentSecsSinceEpoch() - 3 * 3600);
    q.addBindValue(hourKey);
    if (!run(q) || !q.next()) return 0;
    const qint64 start = q.value(0).toLongLong(), end = q.value(1).toLongLong();
    // Összeomlás vagy áramszünet után a vége nem ismert (a megnyitás a kezdéssel zárta le): az elem hossza számít.
    return end > start ? end : start + item(q.value(2).toInt()).airMs() / 1000;
}

QVector<LogRow> Database::log(int limit)
{
    DbQuery q;
    q.prepare("SELECT started_at, COALESCE(ended_at, 0), kind, title, artist, mode, COALESCE(end_reason, ''), player, "
              "COALESCE(item_id, 0) FROM play_log ORDER BY started_at DESC, id DESC LIMIT ?");
    q.addBindValue(limit);
    return run(q) ? readLog(q) : QVector<LogRow>();
}

QVector<LogRow> Database::logBetween(qint64 fromSecs, qint64 toSecs)
{
    DbQuery q;
    q.prepare("SELECT started_at, COALESCE(ended_at, 0), kind, title, artist, mode, COALESCE(end_reason, ''), player, "
              "COALESCE(item_id, 0) FROM play_log WHERE started_at >= ? AND started_at < ? ORDER BY started_at, id");
    q.addBindValue(fromSecs);
    q.addBindValue(toSecs);
    return run(q) ? readLog(q) : QVector<LogRow>();
}

static QVector<LogRow> readLog(DbQuery &q)
{
    QVector<LogRow> out;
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
    DbQuery q;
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

QVector<Clock> Database::clocks()
{
    QVector<Clock> out;
    DbQuery q("SELECT id, name, COALESCE(color, '') FROM clocks");
    while (q.next()) out.push_back({q.value(0).toInt(), q.value(1).toString(), q.value(2).toString()});
    std::sort(out.begin(), out.end(), [](const Clock &a, const Clock &b) {
        return QString::localeAwareCompare(a.name, b.name) < 0;
    });
    return out;
}

int Database::addClock(const QString &name, const QString &color, QString *err)
{
    DbQuery q;
    q.prepare("INSERT INTO clocks (name, color) VALUES (?, ?)");
    q.addBindValue(name.trimmed());
    q.addBindValue(color);
    if (!q.exec()) {
        if (err) *err = writeError(q, TR("Ilyen nevű óraséma már van."));
        return 0;
    }
    const int id = q.lastInsertId().toInt();
    emit clocksChanged();
    return id;
}

bool Database::updateClock(int id, const QString &name, const QString &color, QString *err)
{
    DbQuery q;
    q.prepare("UPDATE clocks SET name = ?, color = ? WHERE id = ?");
    q.addBindValue(name.trimmed());
    q.addBindValue(color);
    q.addBindValue(id);
    if (!q.exec()) {
        if (err) *err = writeError(q, TR("Ilyen nevű óraséma már van."));
        return false;
    }
    emit clocksChanged();
    return true;
}

void Database::deleteClock(int id)
{
    DbQuery q;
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
    ensureCatPaths();
    QVector<ClockSlot> out;
    DbQuery q;
    q.prepare("SELECT s.id, s.position, s.slot_type, COALESCE(s.category_id, 0), COALESCE(s.item_id, 0), s.item_count, "
              "COALESCE(s.fixed_offset_s, -1), c.name, c.kind, c.color, i.title, i.artist, ic.kind, ic.color, s.energy_min, s.energy_max, s.up_to_fit, "
              "s.note_text, COALESCE(s.sweeper_category_id, 0), s.sweeper_duck_db, s.trans, s.backtime, s.own_only, s.hook_count, s.hook_len_s, s.hook_marked, "
              "COALESCE(s.hook_intro_item, -s.hook_intro_category_id, 0), COALESCE(s.hook_sfx_item, -s.hook_sfx_category_id, 0), "
              "COALESCE(s.hook_outro_item, -s.hook_outro_category_id, 0), COALESCE(s.ad_group_id, 0), s.hook_pick, s.hook_window, s.hook_skip, s.hook_uniq "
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
        s.ownOnly = q.value(22).toInt() != 0;
        s.weights = slotWeights(s.id);
        if (s.type == "note" && q.value(23).toInt() > 0) {
            s.type = QStringLiteral("hooks");
            s.hookCount = std::clamp(q.value(23).toInt(), 1, 5);
            s.hookLenS = std::clamp(q.value(24).toInt(), 3, 30);
            s.hookMarkedOnly = q.value(25).toInt() != 0;
            s.hookIntro = q.value(26).toInt();
            s.hookSfx = q.value(27).toInt();
            s.hookOutro = q.value(28).toInt();
            s.hookPick = std::clamp(q.value(30).toInt(), 0, 2);
            s.hookWindowMin = std::clamp(q.value(31).toInt(), 5, 240);
            s.hookSkip = std::clamp(q.value(32).toInt(), 0, 10);
            s.hookUnique = q.value(33).toInt() != 0;
            s.label = TR("Hook-ajánló");
            s.kind = QStringLiteral("jingle");
            s.color = QStringLiteral("#f472b6");
        } else if (s.type == "note") {
            s.label = s.note;
            s.kind = QStringLiteral("note");
        } else if (s.type == "ads") {
            s.adGroupId = q.value(29).toInt();
            s.label = TR("Reklámblokk");
            s.kind = QStringLiteral("ad");
            s.color = QStringLiteral("#f5a524");
            if (s.adGroupId) {
                const AdGroup g = adGroup(s.adGroupId);
                s.label = g.name;
                s.color = g.color;
            }
        } else if (s.type == "item") {
            const QString artist = q.value(11).toString();
            s.label = q.value(10).toString() + (artist.isEmpty() ? QString() : QStringLiteral(" – ") + artist);
            s.kind = q.value(12).toString();
            s.color = q.value(13).toString();
        } else {
            s.label = q.value(7).toString();
            const QString path = catPath_.value(s.categoryId);
            if (!path.isEmpty()) s.label = path;
            if (s.ownOnly) s.label += TR(" (csak a saját elemei)");
            s.kind = q.value(8).toString();
            s.color = q.value(9).toString();
        }
        out.push_back(s);
    }
    return out;
}

// A hook-ajánló oszlopai (a többi típusnál üresek). Az elem és a kategória külön oszlop, hogy a kulcsok és a távoli szerkesztő kövesse őket.
static void bindHooks(DbQuery &q, const ClockSlot &s)
{
    const bool on = s.type == "hooks";
    q.addBindValue(on ? std::clamp(s.hookCount, 1, 5) : 0);
    q.addBindValue(std::clamp(s.hookLenS, 3, 30));
    q.addBindValue(on && s.hookMarkedOnly ? 1 : 0);
    for (int src : {s.hookIntro, s.hookSfx, s.hookOutro}) {
        q.addBindValue(on && src > 0 ? QVariant(src) : QVariant());
        q.addBindValue(on && src < 0 ? QVariant(-src) : QVariant());
    }
    q.addBindValue(s.type == "ads" && s.adGroupId > 0 ? QVariant(s.adGroupId) : QVariant());      // a reklámblokk csoportja
}
// Az adatbázisban a hook-ajánló „note” típusú sor: a slot_type ellenőrzése így nem változik, a régebbi szerkesztő jegyzetnek látja.
static void bindHookPick(DbQuery &q, const ClockSlot &s)
{
    const bool on = s.type == "hooks";
    q.addBindValue(on ? std::clamp(s.hookPick, 0, 2) : 0);
    q.addBindValue(std::clamp(s.hookWindowMin, 5, 240));
    q.addBindValue(on ? std::clamp(s.hookSkip, 0, 10) : 0);
    q.addBindValue(on && s.hookUnique ? 1 : 0);
}
static QString slotDbType(const ClockSlot &s) { return s.type == "hooks" ? QStringLiteral("note") : s.type; }

int Database::addSlot(const ClockSlot &slot)
{
    DbQuery q;
    q.prepare("INSERT INTO clock_slots (clock_id, position, slot_type, category_id, item_id, item_count, fixed_offset_s, energy_min, energy_max, up_to_fit, "
              "note_text, sweeper_category_id, sweeper_duck_db, trans, backtime, own_only, hook_count, hook_len_s, hook_marked, hook_intro_item, hook_intro_category_id, "
              "hook_sfx_item, hook_sfx_category_id, hook_outro_item, hook_outro_category_id, ad_group_id, hook_pick, hook_window, hook_skip, hook_uniq) "
              "VALUES (?, (SELECT p FROM (SELECT COALESCE(MAX(position), 0) + 1 AS p FROM clock_slots WHERE clock_id = ?) x), ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?)");
    q.addBindValue(slot.clockId);
    q.addBindValue(slot.clockId);
    q.addBindValue(slotDbType(slot));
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
    q.addBindValue((slot.type == "category" || slot.type == "fill") && slot.ownOnly ? 1 : 0);
    bindHooks(q, slot);
    bindHookPick(q, slot);
    if (!run(q)) return 0;
    const int id = q.lastInsertId().toInt();
    if (id && !slot.weights.isEmpty()) setSlotWeights(id, slot.weights);
    return id;
}

QVector<QPair<int, int>> Database::slotWeights(int slotId)
{
    QVector<QPair<int, int>> out;
    DbQuery q;
    q.prepare("SELECT category_id, percent FROM clock_slot_weights WHERE slot_id = ? ORDER BY position, category_id");
    q.addBindValue(slotId);
    if (run(q))
        while (q.next()) out.push_back({q.value(0).toInt(), q.value(1).toInt()});
    return out;
}

void Database::setSlotWeights(int slotId, const QVector<QPair<int, int>> &weights)
{
    DbQuery q;
    q.prepare("DELETE FROM clock_slot_weights WHERE slot_id = ?");
    q.addBindValue(slotId);
    run(q);
    int pos = 0;
    QSet<int> seen;
    for (const auto &w : weights) {
        if (w.first <= 0 || seen.contains(w.first)) continue;
        seen.insert(w.first);
        DbQuery i;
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
    DbQuery q;
    if (!q.exec("SELECT id, name, client, color, start_date, end_date, min_gap_min, position, enabled, grid, rot, sector, category_id, COALESCE(ad_group_id, 0) FROM ad_campaigns "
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
        c.categoryId = q.value(12).toInt();
        c.groupId = q.value(13).toInt();
        out.push_back(c);
    }
    DbQuery s;
    for (AdCampaign &c : out) {
        s.prepare("SELECT item_id FROM ad_campaign_spots WHERE campaign_id = ? ORDER BY position, item_id");
        s.addBindValue(c.id);
        if (run(s))
            while (s.next()) c.spots << s.value(0).toInt();
    }
    return out;
}

QVector<Item> Database::branchItems(int categoryId)
{
    QVector<Item> out;
    if (categoryId <= 0) return out;
    const QSet<int> branch = categoryBranch(categoryId);
    auto under = [&](int c) { return branch.contains(c); };
    for (const Item &it : items())
        if (under(it.categoryId) || std::any_of(it.extraCategories.cbegin(), it.extraCategories.cend(), under)) out << it;
    return out;
}

int Database::saveAdCampaign(const AdCampaign &c)
{
    DbQuery q;
    if (c.id)
        q.prepare("UPDATE ad_campaigns SET name = ?, client = ?, color = ?, start_date = ?, end_date = ?, min_gap_min = ?, "
                  "position = ?, enabled = ?, grid = ?, sector = ?, category_id = ?, ad_group_id = ? WHERE id = ?");
    else
        q.prepare("INSERT INTO ad_campaigns (name, client, color, start_date, end_date, min_gap_min, position, enabled, grid, sector, category_id, ad_group_id) "
                  "VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?)");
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
    q.addBindValue(c.categoryId > 0 ? QVariant(c.categoryId) : QVariant());
    q.addBindValue(c.groupId > 0 ? QVariant(c.groupId) : QVariant());
    if (c.id) q.addBindValue(c.id);
    if (!run(q)) return 0;
    const int id = c.id ? c.id : q.lastInsertId().toInt();
    DbQuery d;
    d.prepare("DELETE FROM ad_campaign_spots WHERE campaign_id = ?");
    d.addBindValue(id);
    run(d);
    int pos = 0;
    for (int item : c.spots) {
        DbQuery i;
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
    DbQuery q;
    q.prepare("DELETE FROM ad_campaigns WHERE id = ?");
    q.addBindValue(id);
    run(q);
}

void Database::setAdCampaignRot(int id, int rot)
{
    DbQuery q;
    q.prepare("UPDATE ad_campaigns SET rot = ? WHERE id = ?");
    q.addBindValue(rot);
    q.addBindValue(id);
    run(q);
}

QHash<int, QVector<int>> Database::adPlaces(int weekday)
{
    QHash<int, QVector<int>> out;
    DbQuery q;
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

QHash<int, int> Database::adPlaceGroups(int weekday)
{
    QHash<int, int> out;
    DbQuery q;
    q.prepare("SELECT hour, minute, ad_group_id FROM ad_places WHERE weekday = ? AND ad_group_id IS NOT NULL");
    q.addBindValue(weekday);
    if (run(q))
        while (q.next()) out.insert(q.value(0).toInt() * 60 + q.value(1).toInt(), q.value(2).toInt());
    return out;
}

QVector<AdPlace> Database::adPlaceListAt(const QDate &day, int hour)
{
    const int wd = day.dayOfWeek(), from = adPlacesOwn(wd) ? wd : 0;
    const QHash<int, int> groups = adPlaceGroups(from);
    QVector<AdPlace> out;
    for (int m : adPlacesAt(day, hour)) out << AdPlace{m, groups.value(hour * 60 + m)};
    return out;
}

QString AdGroup::blockTitle(int hour, int minute) const
{
    if (!id && !named) return TR("REKLÁMBLOKK %1:%2").arg(hour).arg(minute, 2, 10, QLatin1Char('0'));
    return QStringLiteral("%1 %2:%3").arg(i18n::locale().toUpper(name)).arg(hour).arg(minute, 2, 10, QLatin1Char('0'));
}

QVector<AdGroup> Database::adGroups()
{
    AdGroup d;
    const QString own = setting("ad_group0_name", "").trimmed();
    d.named = !own.isEmpty();
    d.name = d.named ? own : TR("Reklám");
    d.maxBlockS = std::max(15, setting("ad_block_max_s", "180").toInt());
    d.maxSpots = std::max(1, setting("ad_block_max_n", "6").toInt());
    d.introItem = setting("ad_block_intro", "0").toInt();
    d.outroItem = setting("ad_block_outro", "0").toInt();
    d.hardFixed = setting("ad_block_hard", "0") == QLatin1String("1");
    d.targetS = std::max(0, setting("ad_block_target_s", "0").toInt());
    d.toleranceS = std::max(0, setting("ad_block_tol_s", "5").toInt());
    d.fill = setting("ad_block_fill", "0") == QLatin1String("1");
    d.fillPos = setting("ad_block_fill_pos", "0").toInt();
    d.fillSources = setting("ad_block_fill_src", "");
    QVector<AdGroup> out{d};
    DbQuery q;
    if (q.exec("SELECT id, name, color, max_s, max_n, COALESCE(ad_intro_item, 0), COALESCE(ad_outro_item, 0), hard, target_s, tol_s, fill, fill_pos, fill_src FROM ad_groups ORDER BY id"))
        while (q.next()) {
            AdGroup g;
            g.id = q.value(0).toInt();
            g.name = q.value(1).toString();
            g.color = q.value(2).toString();
            g.maxBlockS = std::max(15, q.value(3).toInt());
            g.maxSpots = std::max(1, q.value(4).toInt());
            g.introItem = q.value(5).toInt();
            g.outroItem = q.value(6).toInt();
            g.hardFixed = q.value(7).toInt() != 0;
            g.targetS = q.value(8).toInt();
            g.toleranceS = q.value(9).toInt();
            g.fill = q.value(10).toInt() != 0;
            g.fillPos = q.value(11).toInt();
            g.fillSources = q.value(12).toString();
            out << g;
        }
    return out;
}

AdGroup Database::adGroup(int id)
{
    const QVector<AdGroup> all = adGroups();
    for (const AdGroup &g : all)
        if (g.id == id) return g;
    return all.first();
}

static void bindAdGroup(DbQuery &q, const AdGroup &g)
{
    q.addBindValue(g.name.trimmed().isEmpty() ? TR("Új csoport") : g.name.trimmed());
    q.addBindValue(g.color.isEmpty() ? QStringLiteral("#5cb0ff") : g.color);
    q.addBindValue(std::max(15, g.maxBlockS));
    q.addBindValue(std::max(1, g.maxSpots));
    q.addBindValue(g.introItem > 0 ? QVariant(g.introItem) : QVariant());
    q.addBindValue(g.outroItem > 0 ? QVariant(g.outroItem) : QVariant());
    q.addBindValue(g.hardFixed ? 1 : 0);
    q.addBindValue(std::max(0, g.targetS));
    q.addBindValue(std::max(0, g.toleranceS));
    q.addBindValue(g.fill ? 1 : 0);
    q.addBindValue(std::clamp(g.fillPos, 0, 2));
    q.addBindValue(g.fillSources.isNull() ? QStringLiteral("") : g.fillSources);
}

int Database::addAdGroup(const AdGroup &g)
{
    DbQuery q;
    q.prepare("INSERT INTO ad_groups (name, color, max_s, max_n, ad_intro_item, ad_outro_item, hard, target_s, tol_s, fill, fill_pos, fill_src) VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?)");
    bindAdGroup(q, g);
    return run(q) ? q.lastInsertId().toInt() : 0;
}

void Database::updateAdGroup(const AdGroup &g)
{
    if (!g.id) {
        const QString name = g.name.trimmed();
        setSetting("ad_group0_name", name == TR("Reklám") ? QString() : name);
        setSetting("ad_block_max_s", QString::number(g.maxBlockS));
        setSetting("ad_block_max_n", QString::number(g.maxSpots));
        setSetting("ad_block_intro", QString::number(g.introItem));
        setSetting("ad_block_outro", QString::number(g.outroItem));
        setSetting("ad_block_hard", g.hardFixed ? "1" : "0");
        setSetting("ad_block_target_s", QString::number(std::max(0, g.targetS)));
        setSetting("ad_block_tol_s", QString::number(std::max(0, g.toleranceS)));
        setSetting("ad_block_fill", g.fill ? "1" : "0");
        setSetting("ad_block_fill_pos", QString::number(g.fillPos));
        setSetting("ad_block_fill_src", g.fillSources);
        return;
    }
    DbQuery q;
    q.prepare("UPDATE ad_groups SET name = ?, color = ?, max_s = ?, max_n = ?, ad_intro_item = ?, ad_outro_item = ?, hard = ?, target_s = ?, tol_s = ?, fill = ?, fill_pos = ?, fill_src = ? WHERE id = ?");
    bindAdGroup(q, g);
    q.addBindValue(g.id);
    run(q);
}

bool Database::deleteAdGroup(int id, QString *err)
{
    if (id <= 0) return false;
    QStringList used;
    for (const AdCampaign &c : adCampaigns())
        if (c.groupId == id) used << c.name;
    if (!used.isEmpty()) {
        if (err) *err = TR("A csoportot még használja: %1. Előbb tedd át ezeket a kampányokat másik csoportba.").arg(used.join(QStringLiteral(", ")));
        return false;
    }
    beginBatch();
    for (const char *sql : {"DELETE FROM ad_places WHERE ad_group_id = ?", "DELETE FROM clock_slots WHERE ad_group_id = ?", "DELETE FROM ad_groups WHERE id = ?"}) {
        DbQuery q;
        q.prepare(QLatin1String(sql));
        q.addBindValue(id);
        run(q);
    }
    endBatch();
    emit clocksChanged();
    return true;
}

void Database::setAdPlaces(int weekday, const QHash<int, QVector<int>> &places, bool own, const QHash<int, int> &groups)
{
    beginBatch();
    DbQuery d;
    d.prepare("DELETE FROM ad_places WHERE weekday = ?");
    d.addBindValue(weekday);
    run(d);
    for (auto it = places.begin(); it != places.end(); ++it)
        for (int m : it.value()) {
            DbQuery i;
            i.prepare("INSERT OR IGNORE INTO ad_places (weekday, hour, minute, ad_group_id) VALUES (?, ?, ?, ?)");
            const int group = groups.value(it.key() * 60 + m);
            i.addBindValue(weekday);
            i.addBindValue(it.key());
            i.addBindValue(m);
            i.addBindValue(group > 0 ? QVariant(group) : QVariant());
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

void Database::markAdEntry(int entryId, int campaignId, qint64 dueAt)
{
    DbQuery q;
    q.prepare("INSERT OR REPLACE INTO ad_entries (entry_id, campaign_id, due_at) VALUES (?, ?, ?)");
    q.addBindValue(entryId);
    q.addBindValue(campaignId);
    q.addBindValue(dueAt > 0 ? QVariant(dueAt) : QVariant());
    run(q);
}

void Database::markAdExpired(int entryId)
{
    DbQuery q;
    q.prepare("UPDATE ad_entries SET expired = 1 WHERE entry_id = ?");
    q.addBindValue(entryId);
    run(q);
}

QHash<int, qint64> Database::adEntryDue(const QVector<int> &entryIds)
{
    QHash<int, qint64> out;
    if (entryIds.isEmpty()) return out;
    QStringList ids;
    for (int id : entryIds) ids << QString::number(id);
    DbQuery q;
    if (q.exec(QStringLiteral("SELECT entry_id, due_at FROM ad_entries WHERE due_at IS NOT NULL AND entry_id IN (%1)").arg(ids.join(QLatin1Char(',')))))
        while (q.next()) out.insert(q.value(0).toInt(), q.value(1).toLongLong());
    return out;
}

QHash<int, int> Database::adEntryCampaigns(const QVector<int> &entryIds)
{
    QHash<int, int> out;
    if (entryIds.isEmpty()) return out;
    QStringList ids;
    for (int id : entryIds) ids << QString::number(id);
    DbQuery q;
    if (q.exec(QStringLiteral("SELECT entry_id, campaign_id FROM ad_entries WHERE entry_id IN (%1)").arg(ids.join(QLatin1Char(',')))))
        while (q.next()) out.insert(q.value(0).toInt(), q.value(1).toInt());
    return out;
}

QHash<int, int> Database::adEntryGroups(const QVector<int> &entryIds)
{
    QHash<int, int> out;
    if (entryIds.isEmpty()) return out;
    QStringList ids;
    for (int id : entryIds) ids << QString::number(id);
    DbQuery q;
    if (q.exec(QStringLiteral("SELECT a.entry_id, COALESCE(c.ad_group_id, 0) FROM ad_entries a JOIN ad_campaigns c ON c.id = a.campaign_id "
                              "WHERE a.entry_id IN (%1)").arg(ids.join(QLatin1Char(',')))))
        while (q.next()) out.insert(q.value(0).toInt(), q.value(1).toInt());
    return out;
}

QHash<int, int> Database::adPlayedCounts(qint64 from, qint64 to)
{
    if (adSource.counts) return adSource.counts(from, to);
    QHash<int, int> out;
    DbQuery q;
    q.prepare("SELECT campaign_id, COUNT(*) FROM ad_plays WHERE aired_at >= ? AND aired_at < ? GROUP BY campaign_id");
    q.addBindValue(from);
    q.addBindValue(to);
    if (run(q))
        while (q.next()) out.insert(q.value(0).toInt(), q.value(1).toInt());
    return out;
}

QVector<Database::AdPlay> Database::adPlays(qint64 from, qint64 to)
{
    if (adSource.plays) return adSource.plays(from, to);
    QVector<AdPlay> out;
    DbQuery q;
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
    if (adSource.scheduled) return adSource.scheduled(from, to);
    QVector<AdScheduled> out;
    DbQuery q;
    q.prepare("SELECT d, h, blk, cid, c.name, c.client, COALESCE(i.title, ''), st FROM ("
              " SELECT p.air_date AS d, p.hour AS h, COALESCE(pe.group_name, '') AS blk, a.campaign_id AS cid, pe.item_id AS iid, "
              "        CASE WHEN a.expired = 1 THEN 'expired' ELSE pe.status END AS st, pe.position AS pos "
              "  FROM playlist_entries pe JOIN playlists p ON p.id = pe.playlist_id JOIN ad_entries a ON a.entry_id = pe.id "
              " UNION ALL "
              " SELECT air_date, hour, block, campaign_id, item_id, status, 0 FROM ad_schedule_hist) u "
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
    if (adSource.blocks) return adSource.blocks(day);
    QVector<AdBlockInfo> out;
    DbQuery q;
    q.prepare("SELECT p.hour, COALESCE(pe.group_name, ''), COUNT(*), SUM(i.duration_ms), MIN(COALESCE(c.ad_group_id, 0)), COALESCE(pe.group_id, 0) "
              "FROM playlist_entries pe JOIN playlists p ON p.id = pe.playlist_id JOIN ad_entries a ON a.entry_id = pe.id JOIN items i ON i.id = pe.item_id "
              "JOIN ad_campaigns c ON c.id = a.campaign_id "
              "WHERE p.air_date = ? AND pe.aside = 0 GROUP BY p.hour, COALESCE(pe.group_id, -pe.id), COALESCE(pe.group_id, 0), COALESCE(pe.group_name, '') "
              "ORDER BY p.hour, MIN(pe.position)");
    q.addBindValue(day.toString(Qt::ISODate));
    if (!run(q)) return out;
    QVector<int> blockIds;
    while (q.next()) {
        out.push_back(AdBlockInfo{q.value(0).toInt(), q.value(1).toString(), q.value(2).toInt(), q.value(3).toLongLong(),
                                  q.value(4).toInt(), q.value(3).toLongLong()});
        blockIds << q.value(5).toInt();
        out.last().blockId = blockIds.last();
    }
    // A blokk teljes hossza: a csoport minden sora, a nyitó és a záró elem nélkül.
    const QVector<AdGroup> groups = adGroups();
    for (int k = 0; k < out.size(); ++k) {
        if (!blockIds[k]) continue;
        const AdGroup *g = &groups.first();
        for (const AdGroup &x : groups)
            if (x.id == out[k].group) g = &x;
        DbQuery s;
        s.prepare("SELECT COALESCE(SUM(i.duration_ms), 0) FROM playlist_entries pe JOIN items i ON i.id = pe.item_id "
                  "WHERE pe.group_id = ? AND pe.aside = 0 AND pe.item_id <> ? AND pe.item_id <> ?");
        s.addBindValue(blockIds[k]);
        s.addBindValue(g->introItem);
        s.addBindValue(g->outroItem);
        if (run(s) && s.next()) out[k].lengthMs = s.value(0).toLongLong();
    }
    return out;
}

QVector<ClockInject> Database::clockInjects(int clockId)
{
    QVector<ClockInject> out;
    DbQuery q;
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
    DbQuery q;
    q.prepare("DELETE FROM clock_injects WHERE clock_id = ?");
    q.addBindValue(clockId);
    run(q);
    int pos = 0;
    for (const ClockInject &r : rules) {
        if (r.categoryId <= 0) continue;
        DbQuery i;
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
    DbQuery q;
    q.prepare("UPDATE clock_slots SET slot_type = ?, category_id = ?, item_id = ?, item_count = ?, fixed_offset_s = ?, "
              "energy_min = ?, energy_max = ?, up_to_fit = ?, note_text = ?, sweeper_category_id = ?, sweeper_duck_db = ?, trans = ?, backtime = ?, own_only = ?, "
              "hook_count = ?, hook_len_s = ?, hook_marked = ?, hook_intro_item = ?, hook_intro_category_id = ?, "
              "hook_sfx_item = ?, hook_sfx_category_id = ?, hook_outro_item = ?, hook_outro_category_id = ?, ad_group_id = ?, "
              "hook_pick = ?, hook_window = ?, hook_skip = ?, hook_uniq = ? WHERE id = ?");
    q.addBindValue(slotDbType(slot));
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
    q.addBindValue((slot.type == "category" || slot.type == "fill") && slot.ownOnly ? 1 : 0);
    bindHooks(q, slot);
    bindHookPick(q, slot);
    q.addBindValue(slot.id);
    run(q);
    setSlotWeights(slot.id, slot.type == "category" ? slot.weights : QVector<QPair<int, int>>());
}

void Database::deleteSlot(int slotId)
{
    DbQuery q;
    q.prepare("DELETE FROM clock_slots WHERE id = ?");
    q.addBindValue(slotId);
    run(q);
}

void Database::reorderSlots(int clockId, const QVector<int> &slotIds)
{
    Q_UNUSED(clockId);
    beginBatch();
    DbQuery q;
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

QHash<int, int> Database::weekGrid() { return weekGrid(gridFor(eter::today())); }

QHash<int, int> Database::weekGrid(int gridId)
{
    QHash<int, int> out;
    DbQuery q;
    q.prepare("SELECT weekday, hour, clock_id FROM week_grid WHERE grid_id = ?");
    q.addBindValue(gridId);
    if (!run(q)) return out;
    while (q.next()) out.insert(q.value(0).toInt() * 100 + q.value(1).toInt(), q.value(2).toInt());
    return out;
}

int Database::clockAt(const QDate &date, int hour)
{
    DbQuery q;
    q.prepare("SELECT clock_id FROM week_grid WHERE grid_id = ? AND weekday = ? AND hour = ?");
    q.addBindValue(gridFor(date));
    q.addBindValue(date.dayOfWeek() - 1);
    q.addBindValue(hour);
    return run(q) && q.next() ? q.value(0).toInt() : 0;
}

bool Database::hasWeekGrid()
{
    DbQuery q("SELECT 1 FROM week_grid LIMIT 1");
    return q.next();
}

void Database::setGrid(int weekday, int hour, int clockId) { setGrid(activeWeekGrid(), weekday, hour, clockId); }

void Database::setGrid(int gridId, int weekday, int hour, int clockId)
{
    DbQuery q;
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
    DbQuery q("SELECT id, name, position FROM week_grids ORDER BY position, id");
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
    DbQuery q;
    q.prepare("INSERT INTO week_grids (name, position) VALUES (?, (SELECT p FROM (SELECT COALESCE(MAX(position), 0) + 1 AS p FROM week_grids) x))");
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
    DbQuery q;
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
    DbQuery q;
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
    DbQuery q("SELECT p.id, p.grid_id, p.from_date, p.to_date, p.yearly FROM week_grid_periods p "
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
    DbQuery q;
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
    DbQuery q;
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
    DbQuery q;
    q.prepare("DELETE FROM week_grid_periods WHERE id = ?");
    q.addBindValue(id);
    run(q);
    emit weekGridsChanged();
}

// -------------------------------------------------------------------- mix

Transition Database::transition(int toEntryId)
{
    Transition t;
    DbQuery q;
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
    if (remoteHook)
        remoteHook("saveTransition", QJsonObject{{"to", t.toEntryId}, {"from", t.fromEntryId}, {"mix", t.mixOutMs}, {"outEnd", t.outEndMs},
                                                 {"fadeOut", t.fadeOutMs}, {"curve", t.fadeOutCurve}, {"cueIn", t.cueInMs},
                                                 {"fadeIn", t.fadeInMs}, {"startLevel", t.startLevelDb}, {"vt", t.vtItemId},
                                                 {"vtOffset", t.vtOffsetMs}, {"vtDuck", t.vtDuckDb}});
    DbQuery q;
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
    if (remoteHook) remoteHook("deleteTransition", QJsonObject{{"to", toEntryId}});
    DbQuery q;
    q.prepare("DELETE FROM transitions WHERE to_entry_id = ?");
    q.addBindValue(toEntryId);
    run(q);
}

QHash<int, int> Database::transitionPairs()
{
    QHash<int, int> out;
    DbQuery q("SELECT to_entry_id, from_entry_id FROM transitions");
    while (q.next()) out.insert(q.value(0).toInt(), q.value(1).toInt());
    return out;
}

void Database::setItemMixDefaults(int itemId, qint64 mixOutMs, qint64 fadeOutMs, const QString &curve, qint64 cueOutMs)
{
    DbQuery q;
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
    DbQuery q;
    q.prepare("UPDATE items SET mix_out_ms = NULL, fade_out_ms = NULL, fade_curve = NULL, cue_out_ms = NULL WHERE id = ?");
    q.addBindValue(itemId);
    run(q);
}

void Database::setItemCueIn(int itemId, qint64 cueInMs)
{
    DbQuery q;
    q.prepare("UPDATE items SET cue_in_ms = ? WHERE id = ?");
    q.addBindValue(std::max<qint64>(0, cueInMs));
    q.addBindValue(itemId);
    run(q);
}

void Database::setItemVolumeEnvelope(int itemId, const QString &envelope)
{
    DbQuery q;
    q.prepare("UPDATE items SET volume_env = ? WHERE id = ?");
    q.addBindValue(envelope.isEmpty() ? QStringLiteral("") : envelope);   // üres, nem NULL
    q.addBindValue(itemId);
    run(q);
}

void Database::setItemVocal(const QVector<int> &ids, int vocal)
{
    if (vocal < 0 || vocal > 5) return;
    beginBatch();
    for (int id : ids) {
        DbQuery q;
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
    beginBatch();
    for (int id : ids) {
        DbQuery q;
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
    DbQuery q("SELECT genre, COUNT(*) FROM items WHERE genre <> '' GROUP BY genre");
    QHash<QString, QPair<QString, int>> best;
    while (q.next()) {
        for (const QString &g : genres::split(q.value(0).toString())) {      // „Pop, Rock”: két műfaj
            auto &b = best[g.toLower()];
            if (q.value(1).toInt() > b.second) b = {g, q.value(1).toInt()};
        }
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
    beginBatch();
    for (int id : ids) {
        DbQuery q;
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
    beginBatch();
    for (int id : ids) {
        DbQuery q;
        q.prepare("UPDATE items SET music_key = ? WHERE id = ?");
        q.addBindValue(key);
        q.addBindValue(id);
        run(q);
    }
    endBatch();
}

// A teendő feltétele: a tempó vagy a hangnem hiányzik, és ez a verzió még nem nézte meg; vagy (ha be van kapcsolva)
// az intró nincs megjelölve, és még nem kereste
// (vagy csak a régi módszerrel). A kézi intróhoz nem nyúl, a régi automatikushoz is csak külön kérésre (−1).
static const char *kIntroNeed = "((i.auto_intro_conf IS NULL AND COALESCE(i.intro_ms, 0) = 0) OR COALESCE(i.auto_intro_conf, 0) = -1)";
static QString analysisNeed(int version, bool intro)
{
    QString s = QStringLiteral("(i.analysis_ver < %1 AND (i.bpm <= 0 OR i.music_key = 0))").arg(version);
    if (intro) s = QStringLiteral("(%1 OR %2)").arg(s, QLatin1String(kIntroNeed));
    return s;
}

QVector<AnalysisJob> Database::analysisJobs(int version, int limit, bool intro, int afterId)
{
    // A legrégebben felvettek előbb (az azonosító szerint), hogy az elemzés kiszámíthatóan haladjon. afterId: innen
    // folytatja (az elsődleges kulcson), így egy-egy adag nem olvassa végig újra a hangtár már elemzett elejét.
    QVector<AnalysisJob> out;
    DbQuery q;
    q.prepare(QStringLiteral("SELECT i.id, i.file_path, i.analysis_ver < ? AND i.bpm <= 0, i.analysis_ver < ? AND i.music_key = 0, "
                             "%2, i.bpm "
                             "FROM items i JOIN categories c ON c.id = i.category_id "
                             "WHERE i.id > ? AND c.kind = 'music' AND %1 ORDER BY i.id LIMIT ?").arg(analysisNeed(version, intro), QLatin1String(kIntroNeed)));
    q.addBindValue(version);
    q.addBindValue(version);
    q.addBindValue(afterId);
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
    DbQuery q;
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
    DbQuery q;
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

// A meglévő intró automatikus értéke megmarad (abból látszik, hogy nem kézi jelölés), a többi javaslatot újra keresi.
#define ETER_FORGET_INTRO "auto_intro_conf = CASE WHEN COALESCE(intro_ms, 0) = 0 THEN NULL ELSE auto_intro_conf END, " \
                          "auto_intro_ms = CASE WHEN COALESCE(intro_ms, 0) = 0 THEN NULL ELSE auto_intro_ms END"
void Database::resetAnalysis()
{
    DbQuery q;
    if (!q.exec("UPDATE items SET analysis_ver = 0, " ETER_FORGET_INTRO)) qWarning("SQL hiba: %s", qPrintable(q.lastError().text()));
}

void Database::resetAnalysis(const QVector<int> &ids)
{
    beginBatch();
    DbQuery q;
    q.prepare("UPDATE items SET analysis_ver = 0, " ETER_FORGET_INTRO " WHERE id = ?");
    for (int id : ids) {
        q.addBindValue(id);
        run(q);
    }
    endBatch();
}

int Database::oldAutoIntroCount()
{
    DbQuery q;
    q.prepare("SELECT COUNT(*) FROM items WHERE auto_intro_conf IS NULL AND auto_intro_ms > 0 AND intro_ms = auto_intro_ms");
    return run(q) && q.next() ? q.value(0).toInt() : 0;
}

int Database::redoOldAutoIntros()
{
    DbQuery q;
    q.prepare("UPDATE items SET auto_intro_conf = -1 WHERE auto_intro_conf IS NULL AND auto_intro_ms > 0 AND intro_ms = auto_intro_ms");
    return run(q) ? q.numRowsAffected() : 0;
}

void Database::setItemAutoIntro(int itemId, qint64 ms, bool apply, int confidence)
{
    // A javaslat mindig eltárolódik; apply: az intró helyére is beírja, de csak ha ott még nincs semmi.
    DbQuery q;
    // Újraszámolásra váró régi automatikus jelölő: csak akkor cseréli, ha azóta kézzel nem állították át.
    q.prepare("UPDATE items SET intro_ms = ? WHERE id = ? AND auto_intro_conf = -1 AND intro_ms = auto_intro_ms");
    q.addBindValue(ms > 0 && confidence >= 60 ? QVariant(ms) : QVariant(QMetaType(QMetaType::LongLong)));
    q.addBindValue(itemId);
    run(q);
    q.prepare("UPDATE items SET auto_intro_ms = ?, auto_intro_conf = ? WHERE id = ?");
    q.addBindValue(std::max<qint64>(0, ms));
    q.addBindValue(std::clamp(confidence, 0, 100));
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
    DbQuery q;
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
    DbQuery q;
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
void Database::mirrorHours(const QVector<MirrorHour> &hours)
{
    DbQuery q;
    q.exec("BEGIN");
    q.prepare("INSERT OR REPLACE INTO playlists (id, air_date, hour, generated_at, clock_id) VALUES (?, ?, ?, ?, ?)");
    for (const MirrorHour &h : hours) {
        q.addBindValue(h.id);
        q.addBindValue(eter::keyDate(h.key).toString(Qt::ISODate));
        q.addBindValue(h.key % 100);
        q.addBindValue(h.generated ? QVariant(1) : QVariant());
        q.addBindValue(h.clockId > 0 ? QVariant(h.clockId) : QVariant());
        run(q);
    }
    q.exec("COMMIT");
}

QVector<Database::MirrorHour> Database::hoursFrom(int key)
{
    QVector<MirrorHour> out;
    DbQuery q;
    q.prepare("SELECT id, air_date, hour, generated_at IS NOT NULL, COALESCE(clock_id, 0) FROM playlists WHERE air_date >= ? ORDER BY air_date, hour");
    q.addBindValue(eter::keyDate(key).toString(Qt::ISODate));
    if (run(q))
        while (q.next()) {
            const int k = QDate::fromString(q.value(1).toString(), Qt::ISODate).toString(QStringLiteral("yyyyMMdd")).toInt() * 100 + q.value(2).toInt();
            if (k >= key) out.push_back({q.value(0).toInt(), k, q.value(4).toInt(), q.value(3).toBool()});
        }
    return out;
}

bool Database::mirrorState(const QVector<MirrorRow> &rows, const QVector<Transition> &transitions)
{
    DbQuery q;
    bool ok = q.exec("BEGIN");
    ok = ok && q.exec("DELETE FROM transitions") && q.exec("DELETE FROM playlist_entries") && q.exec("DELETE FROM playlists");
    DbQuery pl, en;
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
            const QDate d = eter::keyDate(e.playlistKey);
            pl.addBindValue(e.playlistId);
            pl.addBindValue(d.isValid() ? d.toString(Qt::ISODate) : QStringLiteral("2000-01-01"));
            pl.addBindValue(std::clamp(e.playlistKey % 100, 0, 24));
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
    for (const Transition &t : transitions) saveTransition(t);
    remoteHook = std::move(hook);
    return true;
}

// ---- Online adatok (TheAudioDB) ----

Database::OnlineMeta Database::onlineMeta(const QString &key)
{
    OnlineMeta m;
    DbQuery q;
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
    DbQuery q;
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
    DbQuery q;
    q.prepare("SELECT key, fetched_at FROM online_meta WHERE substr(key, 1, ?) = ? AND found = ?");
    q.addBindValue(int(prefix.size()));
    q.addBindValue(prefix);
    q.addBindValue(found ? 1 : 0);
    if (run(q))
        while (q.next()) out.insert(q.value(0).toString(), q.value(1).toLongLong());
    return out;
}

QStringList Database::referencedFiles()
{
    QStringList out;
    DbQuery q;
    q.exec("SELECT file_path FROM items WHERE file_path IS NOT NULL AND file_path <> '' "
           "UNION SELECT file_path FROM carts WHERE file_path IS NOT NULL AND file_path <> ''");
    while (q.next()) out << q.value(0).toString();
    return out;
}

int Database::relocateFiles(const QHash<QString, QString> &map)
{
    if (map.isEmpty()) return 0;
    int n = 0;
    {
        Batch batch(this);
        for (const QString &old : referencedFiles()) {
            const auto it = map.constFind(QDir::cleanPath(QDir::fromNativeSeparators(old)));
            if (it == map.constEnd()) continue;
            for (const char *table : {"items", "carts"}) {
                DbQuery q;
                q.prepare(QStringLiteral("UPDATE %1 SET file_path = ? WHERE file_path = ?").arg(QLatin1String(table)));
                q.addBindValue(it.value());
                q.addBindValue(old);
                if (run(q)) n += std::max(0, q.numRowsAffected());
            }
        }
    }
    emit itemsChanged();
    return n;
}

void Database::clearOnlineMeta()
{
    DbQuery q;
    q.exec("DELETE FROM online_meta WHERE substr(key, 1, 6) <> 'cover:'");      // a borítót a felhasználó választotta: az marad
}

QByteArray Database::itemCover(int itemId)
{
    return QByteArray::fromBase64(onlineMeta(QStringLiteral("cover:%1").arg(itemId)).data.toLatin1());
}

void Database::setItemCover(int itemId, const QByteArray &jpeg)
{
    const QString key = QStringLiteral("cover:%1").arg(itemId);
    if (!jpeg.isEmpty()) {
        setOnlineMeta(key, true, QString::fromLatin1(jpeg.toBase64()));
        return;
    }
    DbQuery q;
    q.prepare("DELETE FROM online_meta WHERE key = ?");
    q.addBindValue(key);
    run(q);
}

void Database::fillAlbumYear(int itemId, const QString &album, int year)
{
    DbQuery q;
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
    noteAlbumYear(itemId, album, year > 1800 && year < 3000 ? year : 0, true);
}

// Az összes elem albuma és éve. A teljes hangtárat olvassa (nagy, hálózati adatbázison fél másodperc is lehet, a
// főszálon), ezért 10 percig megjegyzi; a saját írások (fillAlbumYear, updateItemDetails) a megjegyzett listát is frissítik.
QHash<int, QPair<QString, int>> Database::albumYears()
{
    const qint64 nowMs = QDateTime::currentMSecsSinceEpoch();
    {
        QMutexLocker lock(&albumYearsMx_);
        if (albumYearsAt_ > 0 && nowMs - albumYearsAt_ < 10 * 60 * 1000) return albumYearsCache_;
    }
    QHash<int, QPair<QString, int>> out;
    DbQuery q("SELECT id, album, COALESCE(year, 0) FROM items");
    while (q.next()) out.insert(q.value(0).toInt(), {q.value(1).toString(), q.value(2).toInt()});
    QMutexLocker lock(&albumYearsMx_);
    albumYearsCache_ = out;
    albumYearsAt_ = nowMs;
    return out;
}

void Database::noteAlbumYear(int itemId, const QString &album, int year, bool onlyEmpty)
{
    QMutexLocker lock(&albumYearsMx_);
    if (albumYearsAt_ <= 0) return;
    auto it = albumYearsCache_.find(itemId);
    if (it == albumYearsCache_.end()) it = albumYearsCache_.insert(itemId, {QString(), 0});
    if (!onlyEmpty || it->first.isEmpty()) it->first = album.trimmed();
    if (!onlyEmpty || it->second == 0) it->second = year > 0 ? year : (onlyEmpty ? it->second : 0);
}

QVector<Database::PresetCategory> Database::nexgenCategories()
{
    return {{QStringLiteral("Songs"), QStringLiteral("music"), QStringLiteral("#5cb0ff")},
            {QStringLiteral("Spots"), QStringLiteral("ad"), QStringLiteral("#ff8f85")},
            {QStringLiteral("Promo"), QStringLiteral("jingle"), QStringLiteral("#f5a524")},
            {QStringLiteral("Liners"), QStringLiteral("jingle"), QStringLiteral("#f7d154")},
            {QStringLiteral("Jingles"), QStringLiteral("jingle"), QStringLiteral("#c07cff")},
            {QStringLiteral("Sweepers"), QStringLiteral("jingle"), QStringLiteral("#8f7cff")},
            {QStringLiteral("News"), QStringLiteral("news"), QStringLiteral("#45d483")},
            {QStringLiteral("Programs"), QStringLiteral("other"), QStringLiteral("#3ecfb8")},
            {QStringLiteral("Voice Tracks"), QStringLiteral("voicetrack"), QStringLiteral("#f472b6")},
            {QStringLiteral("Temp"), QStringLiteral("other"), QStringLiteral("#9aa3af")}};
}

int Database::addNexgenCategories()
{
    int n = 0;
    const QVector<Category> have = categories();
    for (const PresetCategory &p : nexgenCategories()) {
        if (std::any_of(have.begin(), have.end(), [&](const Category &c) { return c.name.compare(p.name, Qt::CaseInsensitive) == 0; })) continue;
        if (addCategory(p.name, p.kind, p.color)) ++n;
    }
    if (n) emit categoriesChanged();
    return n;
}
