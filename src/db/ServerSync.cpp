#include "core/Paths.h"
#include "core/StationTime.h"
#include "core/ErrorLog.h"
#include "ServerSync.h"
#include "i18n.h"

#include "core/Secrets.h"
#include <QCoreApplication>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QHostInfo>
#include <QAbstractButton>
#include <QMessageBox>
#include <QPushButton>
#include <QSet>
#include <QSettings>
#include <QSqlDatabase>
#include <QSqlError>
#include <QSqlQuery>
#include <QSqlRecord>
#include <QThread>
#include <QTimer>
#include <QUuid>
#include <QVariant>
#include <algorithm>
#include <atomic>
#include <utility>
#include <cstdio>

namespace sqlsrv {

// ---- Beállítások ---------------------------------------------------------------------------------------------------

Config Config::load()
{
    QSettings s;
    Config c;
    c.enabled = s.value(QStringLiteral("sql/enabled"), false).toBool();
    c.host = s.value(QStringLiteral("sql/host")).toString();
    c.port = s.value(QStringLiteral("sql/port"), 3306).toInt();
    c.user = s.value(QStringLiteral("sql/user")).toString();
    c.password = secrets::reveal(s.value(QStringLiteral("sql/password")).toString());
    c.database = s.value(QStringLiteral("sql/database")).toString();
    c.verifyCert = s.value(QStringLiteral("sql/verifyCert"), true).toBool();
    c.pull = s.value(QStringLiteral("sql/pull"), true).toBool();
    return c;
}

void Config::save() const
{
    QSettings s;
    s.setValue(QStringLiteral("sql/enabled"), enabled);
    s.setValue(QStringLiteral("sql/host"), host.trimmed());
    s.setValue(QStringLiteral("sql/port"), port);
    s.setValue(QStringLiteral("sql/user"), user);
    s.setValue(QStringLiteral("sql/password"), secrets::protect(password));
    s.setValue(QStringLiteral("sql/database"), database.trimmed());
    s.setValue(QStringLiteral("sql/verifyCert"), verifyCert);
    s.setValue(QStringLiteral("sql/pull"), pull);
}

QString clientId()
{
    // Egyszer olvassa (a figyelő szál kétmásodpercenként kérdezi; a QSettings-et ne nyissa minden alkalommal).
    static const QString id = [] {
        QSettings s;
        QString v = s.value(QStringLiteral("sql/clientId")).toString();
        if (v.isEmpty()) {
            v = QUuid::createUuid().toString(QUuid::WithoutBraces);
            s.setValue(QStringLiteral("sql/clientId"), v);
        }
        return v;
    }();
    return id;
}

QString clientName()
{
    const QString h = QHostInfo::localHostName();
    return h.isEmpty() ? QStringLiteral("?") : h;
}

static std::atomic<bool> gForceUpload{false};
bool forceUploadRequested() { return gForceUpload.load(); }

// ---- Segédek -------------------------------------------------------------------------------------------------------

static QString bq(const QString &name) { return QLatin1Char('`') + QString(name).remove(QLatin1Char('`')) + QLatin1Char('`'); }
static QString srvTable(const QString &t) { return bq(QStringLiteral("eter_") + t); }
static QString sqlErr(const QSqlQuery &q) { return q.lastError().text().trimmed(); }

struct Col {
    QString name, type;
    int pk = 0;
    bool notNull = false;
};

struct Table {
    QString name;
    QVector<Col> cols;
    QStringList pk;                 // a kulcs oszlopai sorrendben (legfeljebb 3)
};

// A szinkronizált helyi táblák: minden, kivéve az SQLite belső tábláit, a szinkron saját tábláit és a hullámforma-
// gyorsítótárat (az a hangfájlokból újra elkészül).
static QVector<Table> localTables(QSqlDatabase &db)
{
    QVector<Table> out;
    QSqlQuery q(db);
    q.exec(QStringLiteral("SELECT name FROM sqlite_master WHERE type = 'table' AND name NOT LIKE 'sqlite_%' "
                          "AND substr(name, 1, 1) <> '_' AND name <> 'waveforms' ORDER BY name"));
    QStringList names;
    while (q.next()) names << q.value(0).toString();
    for (const QString &n : names) {
        Table t;
        t.name = n;
        QSqlQuery c(db);
        c.exec(QStringLiteral("PRAGMA table_info(%1)").arg(n));
        QVector<QPair<int, QString>> pk;
        while (c.next()) {
            Col col;
            col.name = c.value(1).toString();
            col.type = c.value(2).toString().toUpper();
            col.pk = c.value(5).toInt();
            col.notNull = c.value(3).toInt() != 0;
            if (col.pk > 0) pk.push_back({col.pk, col.name});
            t.cols.push_back(col);
        }
        std::sort(pk.begin(), pk.end());
        for (const auto &p : pk) t.pk << p.second;
        if (t.pk.isEmpty() || t.pk.size() > 3 || t.cols.isEmpty()) continue;   // ilyen nincs; biztonság kedvéért
        out.push_back(t);
    }
    return out;
}

static QString mysqlType(const Col &c)
{
    const QString &t = c.type;
    if (t.contains(QLatin1String("INT"))) return QStringLiteral("BIGINT");
    if (t.contains(QLatin1String("REAL")) || t.contains(QLatin1String("FLOA")) || t.contains(QLatin1String("DOUB")))
        return QStringLiteral("DOUBLE");
    if (t.contains(QLatin1String("BLOB"))) return QStringLiteral("LONGBLOB");
    return c.pk > 0 ? QStringLiteral("VARCHAR(191) COLLATE utf8mb4_bin") : QStringLiteral("LONGTEXT");
}

static QSqlDatabase openLocal(const QString &path, const QString &name, QString *err)
{
    if (QSqlDatabase::contains(name)) QSqlDatabase::removeDatabase(name);
    QSqlDatabase db = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), name);
    db.setDatabaseName(path);
    db.setConnectOptions(QStringLiteral("QSQLITE_BUSY_TIMEOUT=8000"));
    if (!db.open() && err) *err = db.lastError().text();
    return db;
}

static void closeConnection(const QString &name)
{
    {
        QSqlDatabase db = QSqlDatabase::database(name, false);
        if (db.isValid()) db.close();
    }
    QSqlDatabase::removeDatabase(name);
}

void prepareTls(const Config &cfg)
{
    const bool off = qEnvironmentVariableIsSet("MARIADB_TLS_DISABLE_PEER_VERIFICATION");
    if (cfg.verifyCert && off) qunsetenv("MARIADB_TLS_DISABLE_PEER_VERIFICATION");
    else if (!cfg.verifyCert && !off) qputenv("MARIADB_TLS_DISABLE_PEER_VERIFICATION", "1");
}

QString openServer(const Config &cfg, const QString &name, bool foundRows, int ioTimeoutSec)
{
    if (!QSqlDatabase::isDriverAvailable(QStringLiteral("QMYSQL")))
        return TR("A MySQL/MariaDB illesztő (Qt QMYSQL) nincs telepítve ezen a gépen.");
    if (QSqlDatabase::contains(name)) QSqlDatabase::removeDatabase(name);
    QSqlDatabase db = QSqlDatabase::addDatabase(QStringLiteral("QMYSQL"), name);
    db.setHostName(cfg.host.trimmed());
    db.setPort(cfg.port);
    db.setUserName(cfg.user);
    db.setPassword(cfg.password);
    db.setDatabaseName(cfg.database.trimmed());
    QString options = QStringLiteral("MYSQL_OPT_CONNECT_TIMEOUT=5;MYSQL_OPT_READ_TIMEOUT=%1;MYSQL_OPT_WRITE_TIMEOUT=%1").arg(ioTimeoutSec);
    if (foundRows) options += QStringLiteral(";CLIENT_FOUND_ROWS=1");    // az UPDATE a talált sorokat számolja (mint az SQLite)
    // Tanúsítvány-ellenőrzés nélkül: a MariaDB-ügyfélkönyvtár környezeti változója (minden Qt-verzióval működik), és a
    // Qt 6.10-től elfogadott kapcsolódási beállítás is.
    // A környezeti változót csak a fő szál állítja (más szálból a getenv-vel versenyezne); a háttérszálak indítása előtt a
    // fő szál már beállította (prepareTls).
    if (QCoreApplication::instance() && QThread::currentThread() == QCoreApplication::instance()->thread()) prepareTls(cfg);
#if QT_VERSION >= QT_VERSION_CHECK(6, 10, 0)
    if (!cfg.verifyCert) options += QStringLiteral(";MYSQL_OPT_SSL_VERIFY_SERVER_CERT=0");
#endif
    db.setConnectOptions(options);
    if (!db.open()) {
        QString e = db.lastError().text().trimmed();
        if (e.isEmpty()) return TR("A kapcsolat nem jött létre.");
        if (cfg.verifyCert && (e.contains(QStringLiteral("certificate"), Qt::CaseInsensitive) || e.contains(QStringLiteral("SSL is required"), Qt::CaseInsensitive)
                               || e.contains(QStringLiteral("TLS/SSL"), Qt::CaseInsensitive)))
            e += QStringLiteral("\n") + TR("Ha a szerver a helyi hálózaton saját aláírású tanúsítványt használ (vagy TLS nélkül fut), "
                                           "kapcsold be „A szerver tanúsítványát nem ellenőrzi” beállítást.");
        return e;
    }
    QSqlQuery q(db);
    q.exec(QStringLiteral("SET NAMES utf8mb4"));
    q.exec(QStringLiteral("SET SESSION sql_mode = 'STRICT_ALL_TABLES,NO_ENGINE_SUBSTITUTION'"));
    return {};
}

static bool ensureMeta(QSqlDatabase &srv, QString *err)
{
    QSqlQuery q(srv);
    if (!q.exec(QStringLiteral("CREATE TABLE IF NOT EXISTS `eter_meta` (`k` VARCHAR(64) NOT NULL PRIMARY KEY, `v` LONGTEXT) "
                               "ENGINE=InnoDB DEFAULT CHARSET=utf8mb4 COLLATE=utf8mb4_unicode_ci"))) {
        if (err) *err = sqlErr(q);
        return false;
    }
    return true;
}

static QHash<QString, QString> readMeta(QSqlDatabase &srv)
{
    QHash<QString, QString> m;
    QSqlQuery q(srv);
    if (q.exec(QStringLiteral("SELECT `k`, `v` FROM `eter_meta`")))
        while (q.next()) m.insert(q.value(0).toString(), q.value(1).toString());
    return m;
}

static bool setMeta(QSqlDatabase &srv, const QString &k, const QString &v)
{
    QSqlQuery q(srv);
    q.prepare(QStringLiteral("INSERT INTO `eter_meta` (`k`, `v`) VALUES (?, ?) ON DUPLICATE KEY UPDATE `v` = VALUES(`v`)"));
    q.addBindValue(k);
    q.addBindValue(v);
    return q.exec();
}

// A szerver táblája a helyi tábla oszlopaival (hiányzó oszlop: hozzáadja). Idegen kulcs és egyediség nincs rajta:
// a szerver a helyi adatbázis tükre, a kulcs szerint.
// A kívülről írható (átvett) táblák: a hangtár és az ütemezés. A lejátszási lista, a napló, a kérések és a beállítások az
// Éter élő állapota, azokat külső eszköz nem írhatja.
static const QStringList &pullTables()
{
    static const QStringList l{QStringLiteral("categories"), QStringLiteral("items"), QStringLiteral("clocks"),
                               QStringLiteral("item_categories"), QStringLiteral("clock_slots"),
                               QStringLiteral("clock_slot_weights"), QStringLiteral("clock_injects"),
                               QStringLiteral("week_grids"), QStringLiteral("week_grid_periods"), QStringLiteral("week_grid"),
                               QStringLiteral("grid_overrides"), QStringLiteral("transitions"),
                               QStringLiteral("saved_playlists"), QStringLiteral("saved_playlist_items"),
                               QStringLiteral("cartwalls"), QStringLiteral("carts"), QStringLiteral("timed_events"),
                               QStringLiteral("ad_campaigns"), QStringLiteral("ad_campaign_spots"), QStringLiteral("ad_groups"), QStringLiteral("ad_places")};
    return l;
}
static const QString kModCol = QStringLiteral("eter_modified");

// A kívülről írható táblákon: egy időbélyeg-oszlop (a szerver maga tölti, beszúráskor és módosításkor is, trigger nélkül), és
// az egyetlen „id” kulcsú táblákon automatikus azonosító (az 1 000 000 000-tól, hogy ne ütközzön a helyi azonosítókkal).
static bool ensureExternalColumns(QSqlDatabase &srv, const Table &t, QString *err)
{
    QSqlQuery q(srv);
    bool hasMod = false, auto_ = false;
    if (q.exec(QStringLiteral("SHOW COLUMNS FROM %1").arg(srvTable(t.name))))
        while (q.next()) {
            if (q.value(0).toString() == kModCol) hasMod = true;
            if (q.value(0).toString() == QLatin1String("id") && q.value(5).toString().contains(QLatin1String("auto_increment"), Qt::CaseInsensitive))
                auto_ = true;
        }
    if (!hasMod
        && !q.exec(QStringLiteral("ALTER TABLE %1 ADD COLUMN %2 TIMESTAMP(6) NOT NULL DEFAULT CURRENT_TIMESTAMP(6) "
                                  "ON UPDATE CURRENT_TIMESTAMP(6), ADD INDEX `idx_eter_modified` (%2)")
                       .arg(srvTable(t.name), bq(kModCol)))
        && !sqlErr(q).contains(QLatin1String("Duplicate"), Qt::CaseInsensitive)) {
        if (err) *err = QStringLiteral("%1: %2").arg(t.name, sqlErr(q));
        return false;
    }
    if (t.pk == QStringList{QStringLiteral("id")} && !auto_) {
        // Nem végzetes, ha nem sikerül (a külső eszköz ilyenkor maga ad azonosítót).
        q.exec(QStringLiteral("ALTER TABLE %1 MODIFY `id` BIGINT NOT NULL AUTO_INCREMENT, AUTO_INCREMENT = 1000000000").arg(srvTable(t.name)));
    }
    return true;
}

static bool ensureServerTable(QSqlDatabase &srv, const Table &t, QString *err, bool external = false)
{
    QSqlQuery q(srv);
    QStringList defs;
    for (const Col &c : t.cols) defs << bq(c.name) + QLatin1Char(' ') + mysqlType(c) + (c.pk > 0 ? QStringLiteral(" NOT NULL") : QString());
    QStringList pk;
    for (const QString &p : t.pk) pk << bq(p);
    defs << QStringLiteral("PRIMARY KEY (%1)").arg(pk.join(QStringLiteral(", ")));
    if (!q.exec(QStringLiteral("CREATE TABLE IF NOT EXISTS %1 (%2) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4 COLLATE=utf8mb4_unicode_ci")
                    .arg(srvTable(t.name), defs.join(QStringLiteral(", "))))) {
        if (err) *err = QStringLiteral("%1: %2").arg(t.name, sqlErr(q));
        return false;
    }
    QSet<QString> have;
    if (q.exec(QStringLiteral("SHOW COLUMNS FROM %1").arg(srvTable(t.name))))
        while (q.next()) have.insert(q.value(0).toString());
    for (const Col &c : t.cols) {
        if (have.contains(c.name)) continue;
        if (!q.exec(QStringLiteral("ALTER TABLE %1 ADD COLUMN %2 %3").arg(srvTable(t.name), bq(c.name), mysqlType(c)))) {
            // Nagy táblán az oszlop hozzáadása tovább tarthat, mint a kapcsolat várakozási ideje: a szerver ilyenkor
            // befejezi, és a következő próba már „Duplicate column”-t kap. Ez nem hiba: az oszlop megvan.
            if (q.lastError().nativeErrorCode() == QLatin1String("1060") || sqlErr(q).contains(QLatin1String("Duplicate column"), Qt::CaseInsensitive))
                continue;
            if (err) *err = QStringLiteral("%1.%2: %3").arg(t.name, c.name, sqlErr(q));
            return false;
        }
    }
    if (external && pullTables().contains(t.name)) return ensureExternalColumns(srv, t, err);
    return true;
}

static int userVersion(QSqlDatabase &db)
{
    QSqlQuery q(db);
    return q.exec(QStringLiteral("PRAGMA user_version")) && q.next() ? q.value(0).toInt() : 0;
}

static void setLocalState(QSqlDatabase &db, const QString &k, const QVariant &v)
{
    QSqlQuery q(db);
    q.prepare(QStringLiteral("INSERT INTO _sync_state (k, v) VALUES (?, ?) ON CONFLICT(k) DO UPDATE SET v = excluded.v"));
    q.addBindValue(k);
    q.addBindValue(v);
    q.exec();
}

static QString serverKey(const Config &cfg)
{
    return QStringLiteral("%1:%2/%3").arg(cfg.host.trimmed().toLower()).arg(cfg.port).arg(cfg.database.trimmed());
}

// ---- Triggerek ------------------------------------------------------------------------------------------------------

static bool ensureLocalTables(QSqlDatabase &db, QString *err)
{
    QSqlQuery q(db);
    if (!q.exec(QStringLiteral("CREATE TABLE IF NOT EXISTS _sync_log (id INTEGER PRIMARY KEY, tbl TEXT NOT NULL, k1, k2, k3)"))
        || !q.exec(QStringLiteral("CREATE TABLE IF NOT EXISTS _sync_state (k TEXT PRIMARY KEY, v)"))) {
        if (err) *err = sqlErr(q);
        return false;
    }
    return true;
}

bool installTriggers(QSqlDatabase &db, QString *err)
{
    if (!ensureLocalTables(db, err)) return false;
    QSqlQuery q(db);
    const QString notPulling = QStringLiteral("NOT EXISTS (SELECT 1 FROM _sync_state WHERE k = 'pulling')");
    for (const Table &t : localTables(db)) {
        auto keys = [&](const char *row) {
            QStringList k;
            for (int i = 0; i < 3; ++i) k << (i < t.pk.size() ? QStringLiteral("%1.\"%2\"").arg(QLatin1String(row), t.pk[i]) : QStringLiteral("NULL"));
            return k.join(QStringLiteral(", "));
        };
        QStringList same;
        for (const QString &p : t.pk) same << QStringLiteral("OLD.\"%1\" IS NEW.\"%1\"").arg(p);
        const QString ins = QStringLiteral("INSERT INTO _sync_log (tbl, k1, k2, k3) VALUES ('%1', %2);").arg(t.name);
        const QStringList sql{
            QStringLiteral("DROP TRIGGER IF EXISTS _sync_%1_ai").arg(t.name),
            QStringLiteral("DROP TRIGGER IF EXISTS _sync_%1_au").arg(t.name),
            QStringLiteral("DROP TRIGGER IF EXISTS _sync_%1_ad").arg(t.name),
            // A szerverről átvett változások (pulling jelző, ugyanabban a tranzakcióban) nem kerülnek vissza a naplóba.
            QStringLiteral("CREATE TRIGGER _sync_%1_ai AFTER INSERT ON \"%1\" WHEN %3 BEGIN %2 END").arg(t.name, ins.arg(keys("NEW")), notPulling),
            // Módosításkor az új kulcs; ha a kulcs is változott, a régi is (az onnan törlődik a szerveren).
            QStringLiteral("CREATE TRIGGER _sync_%1_au AFTER UPDATE ON \"%1\" WHEN %5 BEGIN %2 "
                           "INSERT INTO _sync_log (tbl, k1, k2, k3) SELECT '%1', %3 WHERE NOT (%4); END")
                .arg(t.name, ins.arg(keys("NEW")), keys("OLD"), same.join(QStringLiteral(" AND ")), notPulling),
            QStringLiteral("CREATE TRIGGER _sync_%1_ad AFTER DELETE ON \"%1\" WHEN %3 BEGIN %2 END").arg(t.name, ins.arg(keys("OLD")), notPulling),
        };
        for (const QString &s : sql)
            if (!q.exec(s)) {
                if (err) *err = QStringLiteral("%1: %2").arg(t.name, sqlErr(q));
                return false;
            }
    }
    return true;
}

void removeTriggers(QSqlDatabase &db)
{
    QSqlQuery q(db);
    QStringList names;
    if (q.exec(QStringLiteral("SELECT name FROM sqlite_master WHERE type = 'trigger' AND name LIKE '\\_sync\\_%' ESCAPE '\\'")))
        while (q.next()) names << q.value(0).toString();
    for (const QString &n : names) q.exec(QStringLiteral("DROP TRIGGER IF EXISTS \"%1\"").arg(n));
    q.exec(QStringLiteral("DROP TABLE IF EXISTS _sync_log"));
}

// ---- Állapot --------------------------------------------------------------------------------------------------------

bool versionAtLeast(const QString &version, int major, int minor, int patch)
{
    QString v = version.trimmed();
    if (v.startsWith(QLatin1String("5.5.5-"))) v = v.mid(6);   // a régi MariaDB-k a MySQL-kliensek kedvéért így jelentkeznek
    const QStringList p = v.section('-', 0, 0).split('.');
    const int a = p.value(0).toInt(), b = p.value(1).toInt(), c = p.value(2).toInt();
    if (a != major) return a > major;
    if (b != minor) return b > minor;
    return c >= patch;
}

QString versionProblem(const QString &version)
{
    if (version.trimmed().isEmpty()) return {};   // nem kérdezhető le: nem állítjuk meg miatta
    const bool maria = version.contains(QLatin1String("mariadb"), Qt::CaseInsensitive);
    const bool ok = maria ? versionAtLeast(version, 10, 5, 0) : versionAtLeast(version, 8, 0, 13);
    if (ok) return {};
    QString shown = version.trimmed();
    if (shown.startsWith(QLatin1String("5.5.5-"))) shown = shown.mid(6);
    shown = shown.section('-', 0, 0);
    return TR("A szerver túl régi: %1 %2. Az Éter külső szerver módjához MariaDB 10.5 vagy újabb, illetve MySQL 8.0.13 "
              "vagy újabb kell. Frissítsd a szervert, vagy futtass mellette egy újabbat (például Dockerben); addig a helyi "
              "adatbázissal dolgozhatsz.")
        .arg(maria ? QStringLiteral("MariaDB") : QStringLiteral("MySQL"), shown);
}

ServerInfo probe(const Config &cfg)
{
    ServerInfo info;
    const QString name = QStringLiteral("eter_sql_probe");
    QElapsedTimer clock;
    clock.start();
    {
        const QString e = openServer(cfg, name);
        info.connectMs = clock.restart();
        if (!e.isEmpty()) {
            info.error = e;
            closeConnection(name);
            return info;
        }
        QSqlDatabase srv = QSqlDatabase::database(name);
        info.ok = true;
        QSqlQuery q(srv);
        if (q.exec(QStringLiteral("SELECT VERSION()")) && q.next()) info.version = q.value(0).toString();
        if (const QString vp = versionProblem(info.version); !vp.isEmpty()) {
            info.ok = false;
            info.error = vp;
        }
        if (q.exec(QStringLiteral("SHOW TABLES LIKE 'eter\\_meta'")) && q.next()) {
            const QHash<QString, QString> m = readMeta(srv);
            info.hasData = m.contains(QStringLiteral("generation"));
            info.schema = m.value(QStringLiteral("schema")).toInt();
            info.generation = m.value(QStringLiteral("generation")).toLongLong();
            info.writerId = m.value(QStringLiteral("writer_id"));
            info.writerName = m.value(QStringLiteral("writer_name"));
            info.heartbeat = m.value(QStringLiteral("heartbeat")).toLongLong();
            if (q.exec(QStringLiteral("SELECT COUNT(*) FROM `eter_items`")) && q.next()) info.items = q.value(0).toLongLong();
        }
        info.queryMs = clock.elapsed();
    }
    closeConnection(name);
    return info;
}

LocalState localState(const QString &dbPath)
{
    LocalState st;
    if (!QFile::exists(dbPath)) return st;
    const QString name = QStringLiteral("eter_sql_state");
    {
        QSqlDatabase db = openLocal(dbPath, name, nullptr);
        if (db.isOpen()) {
            st.schema = userVersion(db);
            QSqlQuery q(db);
            if (q.exec(QStringLiteral("SELECT v FROM _sync_state WHERE k = 'generation'")) && q.next()) st.generation = q.value(0).toLongLong();
            if (q.exec(QStringLiteral("SELECT COUNT(*) FROM _sync_log")) && q.next()) st.pending = q.value(0).toLongLong();
            // Ha ez az adatbázis egy másik szerverhez tartozott, a generáció nem összevethető.
            if (q.exec(QStringLiteral("SELECT v FROM _sync_state WHERE k = 'server'")) && q.next()
                && q.value(0).toString() != serverKey(Config::load()))
                st.generation = -1;
        }
    }
    closeConnection(name);
    return st;
}

// ---- Teljes feltöltés -----------------------------------------------------------------------------------------------

bool upload(const Config &cfg, const QString &dbPath, const Progress &progress, QString *err)
{
    const QString sName = QStringLiteral("eter_sql_up_srv"), lName = QStringLiteral("eter_sql_up_loc");
    bool ok = false;
    {
        QString e = openServer(cfg, sName);
        QSqlDatabase local = openLocal(dbPath, lName, &e);
        QSqlDatabase srv = QSqlDatabase::database(sName, false);
        auto fail = [&](const QString &m) {
            if (err) *err = m;
            return false;
        };
        ok = [&]() -> bool {
            if (!e.isEmpty()) return fail(e);
            if (!installTriggers(local, &e)) return fail(e);
            QSqlQuery lq(local);
            qint64 maxLog = 0;
            if (lq.exec(QStringLiteral("SELECT COALESCE(MAX(id), 0) FROM _sync_log")) && lq.next()) maxLog = lq.value(0).toLongLong();
            const QVector<Table> tables = localTables(local);
            if (!ensureMeta(srv, &e)) return fail(e);
            for (const Table &t : tables)
                if (!ensureServerTable(srv, t, &e, cfg.pull)) return fail(e);
            // Egységes pillanatkép a helyi adatbázisról, egy tranzakció a szerveren.
            lq.exec(QStringLiteral("BEGIN"));
            qint64 total = 0, done = 0;
            QHash<QString, qint64> counts;
            for (const Table &t : tables)
                if (lq.exec(QStringLiteral("SELECT COUNT(*) FROM \"%1\"").arg(t.name)) && lq.next()) {
                    counts[t.name] = lq.value(0).toLongLong();
                    total += counts[t.name];
                }
            if (!srv.transaction()) {
                lq.exec(QStringLiteral("ROLLBACK"));
                return fail(srv.lastError().text());
            }
            QSqlQuery sq(srv);
            auto abort = [&](const QString &m) {
                srv.rollback();
                lq.exec(QStringLiteral("ROLLBACK"));
                return fail(m);
            };
            for (const Table &t : tables) {
                if (!sq.exec(QStringLiteral("DELETE FROM %1").arg(srvTable(t.name)))) return abort(sqlErr(sq));
                QStringList cols, ph;
                for (const Col &c : t.cols) {
                    cols << bq(c.name);
                    ph << QStringLiteral("?");
                }
                const QString rowPh = QStringLiteral("(%1)").arg(ph.join(QLatin1Char(',')));
                const int per = std::clamp(20000 / int(t.cols.size()), 1, 300);
                QStringList sel;
                for (const Col &c : t.cols) sel << QStringLiteral("\"%1\"").arg(c.name);
                QSqlQuery rq(local);
                rq.setForwardOnly(true);
                if (!rq.exec(QStringLiteral("SELECT %1 FROM \"%2\"").arg(sel.join(QLatin1Char(',')), t.name))) return abort(sqlErr(rq));
                QVector<QVariantList> batch;
                auto flush = [&]() -> bool {
                    if (batch.isEmpty()) return true;
                    QStringList rows;
                    for (int i = 0; i < batch.size(); ++i) rows << rowPh;
                    QSqlQuery ins(srv);
                    ins.prepare(QStringLiteral("INSERT INTO %1 (%2) VALUES %3").arg(srvTable(t.name), cols.join(QLatin1Char(',')), rows.join(QLatin1Char(','))));
                    for (const QVariantList &r : std::as_const(batch))
                        for (const QVariant &v : r) ins.addBindValue(v);
                    if (!ins.exec()) {
                        e = QStringLiteral("%1: %2").arg(t.name, sqlErr(ins));
                        return false;
                    }
                    done += batch.size();
                    batch.clear();
                    return !progress || progress(total ? int(done * 100 / total) : 100, t.name);
                };
                while (rq.next()) {
                    QVariantList r;
                    r.reserve(t.cols.size());
                    for (int i = 0; i < t.cols.size(); ++i) r << rq.value(i);
                    batch << r;
                    if (batch.size() >= per && !flush()) return abort(e.isEmpty() ? TR("Megszakítva.") : e);
                }
                if (!flush()) return abort(e.isEmpty() ? TR("Megszakítva.") : e);
            }
            const QHash<QString, QString> m = readMeta(srv);
            const qint64 gen = m.value(QStringLiteral("generation")).toLongLong() + 1;
            const qint64 now = QDateTime::currentSecsSinceEpoch();
            bool mok = setMeta(srv, QStringLiteral("schema"), QString::number(userVersion(local)))
                       && setMeta(srv, QStringLiteral("generation"), QString::number(gen))
                       && setMeta(srv, QStringLiteral("writer_id"), clientId())
                       && setMeta(srv, QStringLiteral("writer_name"), clientName())
                       && setMeta(srv, QStringLiteral("heartbeat"), QString::number(now))
                       && setMeta(srv, QStringLiteral("updated_at"), QString::number(now));
            if (!mok || !srv.commit()) return abort(srv.lastError().text());
            lq.exec(QStringLiteral("COMMIT"));
            lq.prepare(QStringLiteral("DELETE FROM _sync_log WHERE id <= ?"));
            lq.addBindValue(maxLog);
            lq.exec();
            setLocalState(local, QStringLiteral("generation"), gen);
            setLocalState(local, QStringLiteral("server"), serverKey(cfg));
            if (progress) progress(100, QString());
            return true;
        }();
    }
    closeConnection(sName);
    closeConnection(lName);
    return ok;
}

// ---- Letöltés -------------------------------------------------------------------------------------------------------

bool download(const Config &cfg, const QString &dbPath, const QString &target, const Progress &progress, QString *err)
{
    const QString sName = QStringLiteral("eter_sql_down_srv"), lName = QStringLiteral("eter_sql_down_loc"),
                  tName = QStringLiteral("eter_sql_down_tgt");
    bool ok = false;
    QFile::remove(target);
    {
        QString e = openServer(cfg, sName);
        QSqlDatabase srv = QSqlDatabase::database(sName, false);
        auto fail = [&](const QString &m) {
            if (err) *err = m;
            return false;
        };
        ok = [&]() -> bool {
            if (!e.isEmpty()) return fail(e);
            QSqlQuery sq(srv);
            if (!sq.exec(QStringLiteral("SHOW TABLES LIKE 'eter\\_meta'")) || !sq.next()) return fail(TR("A szerveren még nincs Éter-adatbázis."));
            const QHash<QString, QString> m = readMeta(srv);
            if (!m.contains(QStringLiteral("generation"))) return fail(TR("A szerveren még nincs Éter-adatbázis."));
            // A helyi adatbázis szerkezete (a séma) a minta: róla készül másolat, és abba kerülnek a szerver sorai.
            {
                QSqlDatabase local = openLocal(dbPath, lName, &e);
                if (!e.isEmpty()) return fail(e);
                const int localSchema = userVersion(local);
                if (m.value(QStringLiteral("schema")).toInt() > localSchema)
                    return fail(TR("A szerveren lévő adatbázist az Éter újabb változata töltötte fel (séma: %1, ez a program: %2). "
                                   "Frissítsd az Étert.").arg(m.value(QStringLiteral("schema")).toInt()).arg(localSchema));
                QSqlQuery lq(local);
                QString quoted = target;
                quoted.replace(QLatin1Char('\''), QStringLiteral("''"));
                if (!lq.exec(QStringLiteral("VACUUM INTO '%1'").arg(quoted))) return fail(sqlErr(lq));
            }
            closeConnection(lName);
            QSqlDatabase tgt = openLocal(target, tName, &e);
            if (!e.isEmpty()) return fail(e);
            removeTriggers(tgt);
            QSqlQuery tq(tgt);
            tq.exec(QStringLiteral("PRAGMA foreign_keys = OFF"));
            const QVector<Table> tables = localTables(tgt);
            qint64 total = 0, done = 0;
            QSet<QString> serverTables;
            if (sq.exec(QStringLiteral("SHOW TABLES LIKE 'eter\\_%'")))
                while (sq.next()) serverTables.insert(sq.value(0).toString());
            for (const Table &t : tables)
                if (serverTables.contains(QStringLiteral("eter_") + t.name) && sq.exec(QStringLiteral("SELECT COUNT(*) FROM %1").arg(srvTable(t.name))) && sq.next())
                    total += sq.value(0).toLongLong();
            if (!tgt.transaction()) return fail(tgt.lastError().text());
            for (const Table &t : tables) {
                if (!serverTables.contains(QStringLiteral("eter_") + t.name)) continue;   // régebbi szerverséma: a helyi marad
                QSet<QString> srvCols;
                if (sq.exec(QStringLiteral("SHOW COLUMNS FROM %1").arg(srvTable(t.name))))
                    while (sq.next()) srvCols.insert(sq.value(0).toString());
                QStringList cols, sel, ph;
                QVector<bool> textCol;      // a bináris illesztésű szövegoszlop QByteArray-ként jön: szöveggé alakítjuk
                for (const Col &c : t.cols)
                    if (srvCols.contains(c.name)) {
                        textCol << !(c.type.contains(QLatin1String("INT")) || c.type.contains(QLatin1String("REAL"))
                                     || c.type.contains(QLatin1String("FLOA")) || c.type.contains(QLatin1String("DOUB"))
                                     || c.type.contains(QLatin1String("BLOB")));
                        cols << QStringLiteral("\"%1\"").arg(c.name);
                        sel << bq(c.name);
                        ph << QStringLiteral("?");
                    }
                if (!tq.exec(QStringLiteral("DELETE FROM \"%1\"").arg(t.name))) {
                    tgt.rollback();
                    return fail(QStringLiteral("%1: %2").arg(t.name, sqlErr(tq)));
                }
                QSqlQuery rows(srv);
                rows.setForwardOnly(true);
                if (!rows.exec(QStringLiteral("SELECT %1 FROM %2").arg(sel.join(QLatin1Char(',')), srvTable(t.name)))) {
                    tgt.rollback();
                    return fail(QStringLiteral("%1: %2").arg(t.name, sqlErr(rows)));
                }
                QSqlQuery ins(tgt);
                ins.prepare(QStringLiteral("INSERT INTO \"%1\" (%2) VALUES (%3)").arg(t.name, cols.join(QLatin1Char(',')), ph.join(QLatin1Char(','))));
                while (rows.next()) {
                    for (int i = 0; i < cols.size(); ++i) {
                        const QVariant v = rows.value(i);
                        ins.bindValue(i, textCol[i] && !v.isNull() && v.metaType().id() == QMetaType::QByteArray
                                             ? QVariant(QString::fromUtf8(v.toByteArray())) : v);
                    }
                    if (!ins.exec()) {
                        const QString m2 = QStringLiteral("%1: %2").arg(t.name, sqlErr(ins));
                        tgt.rollback();
                        return fail(m2);
                    }
                    if (++done % 2000 == 0 && progress && !progress(total ? int(done * 100 / total) : 100, t.name)) {
                        tgt.rollback();
                        return fail(TR("Megszakítva."));
                    }
                }
            }
            tq.exec(QStringLiteral("DELETE FROM waveforms"));   // az elemazonosítók mások lehetnek: újra elkészül
            if (!ensureLocalTables(tgt, &e)) {
                tgt.rollback();
                return fail(e);
            }
            tq.exec(QStringLiteral("DELETE FROM _sync_log"));
            setLocalState(tgt, QStringLiteral("generation"), m.value(QStringLiteral("generation")).toLongLong());
            setLocalState(tgt, QStringLiteral("server"), serverKey(cfg));
            if (!tgt.commit()) return fail(tgt.lastError().text());
            if (!installTriggers(tgt, &e)) return fail(e);
            if (progress) progress(100, QString());
            return true;
        }();
    }
    closeConnection(sName);
    closeConnection(lName);
    closeConnection(tName);
    if (!ok) QFile::remove(target);
    return ok;
}

// ---- Indulás --------------------------------------------------------------------------------------------------------

// Üres, friss adatbázis a program sémájával (új gépen, a letöltés mintájának).
static bool createFresh(const QString &path, QString *err)
{
    QFile f(QStringLiteral(":/schema.sql"));
    if (!f.open(QIODevice::ReadOnly)) {
        if (err) *err = TR("A séma nem olvasható");
        return false;
    }
    QString sql;
    for (const QString &line : QString::fromUtf8(f.readAll()).split(QLatin1Char('\n'))) {
        const int c = line.indexOf(QLatin1String("--"));
        sql += (c >= 0 ? line.left(c) : line) + QLatin1Char('\n');
    }
    QDir().mkpath(QFileInfo(path).absolutePath());
    const QString name = QStringLiteral("eter_sql_fresh");
    bool ok = true;
    {
        QSqlDatabase db = openLocal(path, name, err);
        QSqlQuery q(db);
        for (const QString &stmt : sql.split(QLatin1Char(';'), Qt::SkipEmptyParts)) {
            const QString st = stmt.trimmed();
            if (st.isEmpty()) continue;
            if (!q.exec(st)) {
                if (err) *err = sqlErr(q);
                ok = false;
                break;
            }
        }
    }
    closeConnection(name);
    return ok;
}

bool startupCheck(const QString &dbPath, bool interactive)
{
    const Config cfg = Config::load();
    if (!cfg.enabled || !cfg.complete()) return false;
    const QString area = QStringLiteral("SQL szerver");
    QElapsedTimer total;
    total.start();
    // A kapcsolódás háttérszálon (a kapcsolatot a szál nyitja és zárja): közben az indítóképernyő él és frissül.
    ServerInfo info;
    elog::startupRun([&] { info = probe(cfg); });
    auto secs = [](qint64 ms) { return QString::number(ms / 1000.0, 'f', 1); };
    if (!info.ok) {
        std::fprintf(stderr, "SQL szerver nem érhető el (%s): a változások helyben gyűlnek.\n", qPrintable(info.error));
        elog::warning(area, TR("Indításkor nem érhető el (%1 mp alatt): %2. A változások helyben gyűlnek, a kapcsolat "
                               "visszatértével felkerülnek.").arg(secs(info.connectMs), info.error));
        return true;
    }
    // Az indulási ellenőrzés részletei a naplóba: mi mennyi ideig tartott (a lassú indulás okának kereséséhez).
    elog::info(area, TR("Indítási ellenőrzés: kapcsolódás %1 mp (az illesztő betöltésével), lekérdezés %2 mp; %3 %4, "
                        "%5 elem a szerveren, %6. adatváltozat").arg(secs(info.connectMs), secs(info.queryMs), cfg.host.trimmed(), info.version)
                         .arg(info.items).arg(info.generation));
    struct Done {
        QElapsedTimer *t;
        QString area;
        ~Done()
        {
            if (t->elapsed() >= 1000)
                elog::info(area, TR("Az indítási ellenőrzés összesen %1 mp").arg(QString::number(t->elapsed() / 1000.0, 'f', 1)));
        }
    } done{&total, area};
    if (!info.hasData) return true;              // üres szerver: a háttérszál feltölti
    if (!QFile::exists(dbPath) || localState(dbPath).schema == 0) {
        // Új gép: előbb egy üres adatbázis, az lesz a letöltés mintája.
        QFile::remove(dbPath);
        QString e;
        if (!createFresh(dbPath, &e)) std::fprintf(stderr, "SQL szerver: üres adatbázis nem készíthető: %s\n", qPrintable(e));
    }
    const LocalState ls = localState(dbPath);
    const qint64 now = QDateTime::currentSecsSinceEpoch();
    if (info.writerId != clientId() && info.writerId.size() && now - info.heartbeat < 90 && interactive) {
        if (QMessageBox::question(nullptr, QStringLiteral("Éter"),
                                  TR("Az SQL szervert most is a(z) „%1” gép használja (%2 másodperce jelentkezett).\n\n"
                                     "Ha ez a gép veszi át, a másik gép változásai onnantól csak nála maradnak.\n\nÁtveszed?")
                                      .arg(info.writerName).arg(now - info.heartbeat),
                                  QMessageBox::Yes | QMessageBox::No, QMessageBox::No) != QMessageBox::Yes) {
            std::fprintf(stderr, "SQL szerver: ebben a futásban csak a helyi adatbázis.\n");
            return false;
        }
    }
    if (info.generation == ls.generation) return true;
    if (ls.generation >= 0 && ls.pending > 0) {
        bool useServer = true;
        if (interactive) {
            QMessageBox box(QMessageBox::Question, QStringLiteral("Éter"),
                            TR("A szerveren újabb adat van (feltöltötte: %1), és ezen a gépen is vannak még fel nem töltött "
                               "változások (%2).\n\nMelyik maradjon meg?").arg(info.writerName).arg(ls.pending));
            auto *srvBtn = box.addButton(TR("A szerver adatai"), QMessageBox::AcceptRole);
            box.addButton(TR("Ennek a gépnek az adatai"), QMessageBox::RejectRole);
            box.setDefaultButton(srvBtn);
            box.exec();
            useServer = box.clickedButton() == static_cast<QAbstractButton *>(srvBtn);
        }
        if (!useServer) {
            gForceUpload = true;
            return true;
        }
    }
    // A szerver adatai töltődnek le; a mostani adatbázisról biztonsági mentés készül.
    const QString backupDir = paths::customized(paths::DbBackups) ? paths::dir(paths::DbBackups)
                                                                   : QFileInfo(dbPath).absolutePath() + QStringLiteral("/biztonsagi-mentesek");
    QDir().mkpath(backupDir);
    if (QFile::exists(dbPath)) {
        const QString backup = QDir(backupDir).filePath(QStringLiteral("library-szerver-letoltes-elott-%1.sqlite")
                                                            .arg(eter::wallNow().toString(QStringLiteral("yyyy-MM-dd-HHmmss"))));
        const QString name = QStringLiteral("eter_sql_backup");
        elog::startupRun([&] {
            {
                QSqlDatabase db = openLocal(dbPath, name, nullptr);
                QString quoted = backup;
                quoted.replace(QLatin1Char('\''), QStringLiteral("''"));
                QSqlQuery(db).exec(QStringLiteral("VACUUM INTO '%1'").arg(quoted));
            }
            closeConnection(name);
        });
    }
    QString err;
    const QString tmp = dbPath + QStringLiteral(".sqlsrv");
    bool downloaded = false;
    elog::startupRun([&] { downloaded = download(cfg, dbPath, tmp, nullptr, &err); });
    if (!downloaded) {
        std::fprintf(stderr, "SQL szerver: a letöltés nem sikerült: %s\n", qPrintable(err));
        elog::error(area, TR("A szerver adatainak letöltése nem sikerült: %1").arg(err));
        if (interactive)
            QMessageBox::warning(nullptr, QStringLiteral("Éter"),
                                 TR("A szerver adatainak letöltése nem sikerült:\n%1\n\nA program a helyi adatbázissal indul, "
                                    "és ebben a futásban nem ír a szerverre.").arg(err));
        return false;
    }
    const QString pending = dbPath + QStringLiteral(".import");
    QFile::remove(pending);
    if (!QFile::rename(tmp, pending)) {
        QFile::remove(tmp);
        return false;
    }
    std::fprintf(stderr, "SQL szerver: a szerver adatai letöltve (%lld. változat, %s).\n",
                 static_cast<long long>(info.generation), qPrintable(info.writerName));
    elog::info(area, TR("A szerveren újabb adat volt (%1. változat, %2): letöltve, ezzel indul a program").arg(info.generation).arg(info.writerName));
    return true;
}

} // namespace sqlsrv

// ---- Háttérszál -------------------------------------------------------------------------------------------------------

using namespace sqlsrv;

class SyncWorker : public QObject {
public:
    SyncWorker(ServerSync *owner, const QString &dbPath) : owner_(owner), dbPath_(dbPath) {}
    ~SyncWorker() override { shutdown(); }

    void begin()
    {
        cfg_ = Config::load();
        timer_ = new QTimer(this);
        timer_->setInterval(3000);
        QObject::connect(timer_, &QTimer::timeout, this, [this] { tick(); });
        QString e;
        local_ = openLocal(dbPath_, QStringLiteral("eter_sync_local"), &e);
        if (!e.isEmpty() || !installTriggers(local_, &e)) {
            report(ServerSync::Failed, TR("A helyi adatbázis nem készíthető elő: %1").arg(e));
            return;
        }
        QSqlQuery(local_).exec(QStringLiteral("PRAGMA foreign_keys = ON"));    // mint a fő kapcsolaton: törléskor lépcsőzés, rossz hivatkozás nem megy át
        tables_.clear();
        for (const Table &t : localTables(local_)) tables_.insert(t.name, t);
        timer_->start();
        tick();
    }

    void shutdown()
    {
        if (timer_) timer_->stop();
        if (online_ && !lost_) push();         // ami még összegyűlt
        online_ = false;
        local_ = QSqlDatabase();
        srv_ = QSqlDatabase();
        closeConnection(QStringLiteral("eter_sync_local"));
        closeConnection(QStringLiteral("eter_sync_srv"));
    }

private:
    void report(ServerSync::State s, const QString &detail = {})
    {
        qint64 pending = 0;
        if (local_.isOpen()) {
            QSqlQuery q(local_);
            if (q.exec(QStringLiteral("SELECT COUNT(*) FROM _sync_log")) && q.next()) pending = q.value(0).toLongLong();
        }
        const QDateTime last = lastSync_;
        QMetaObject::invokeMethod(owner_, [o = owner_, s, pending, last, detail] { o->setStatus(s, pending, last, detail); },
                                  Qt::QueuedConnection);
    }

    bool connectServer()
    {
        const QString e = openServer(cfg_, QStringLiteral("eter_sync_srv"));
        if (!e.isEmpty()) {
            detail_ = e;
            report(ServerSync::Offline, e);
            return false;
        }
        srv_ = QSqlDatabase::database(QStringLiteral("eter_sync_srv"));
        QString err;
        if (!ensureMeta(srv_, &err)) {
            report(ServerSync::Offline, err);
            return false;
        }
        for (const Table &t : std::as_const(tables_))
            if (!ensureServerTable(srv_, t, &err, cfg_.pull)) {
                report(ServerSync::Failed, err);
                return false;
            }
        const QHash<QString, QString> m = readMeta(srv_);
        const int localSchema = userVersion(local_);
        QSqlQuery q(local_);
        qint64 localGen = -1;
        if (q.exec(QStringLiteral("SELECT v FROM _sync_state WHERE k = 'generation'")) && q.next()) localGen = q.value(0).toLongLong();
        if (q.exec(QStringLiteral("SELECT v FROM _sync_state WHERE k = 'server'")) && q.next() && q.value(0).toString() != serverKey(cfg_)) localGen = -1;
        const bool empty = !m.contains(QStringLiteral("generation"));
        // Teljes feltöltés: üres szerver, más szerver, régebbi séma a szerveren (programfrissítés után), vagy induláskor
        // a helyi adatok mellett döntött a felhasználó.
        const bool full = empty || localGen < 0 || m.value(QStringLiteral("schema")).toInt() < localSchema
                          || std::exchange(forceUpload_, false);
        if (full) {
            report(ServerSync::Connecting, TR("teljes feltöltés…"));
            srv_ = QSqlDatabase();
            closeConnection(QStringLiteral("eter_sync_srv"));
            QString uerr;
            if (!upload(cfg_, dbPath_, nullptr, &uerr)) {
                report(ServerSync::Failed, uerr);
                return false;
            }
            openServer(cfg_, QStringLiteral("eter_sync_srv"));
            srv_ = QSqlDatabase::database(QStringLiteral("eter_sync_srv"));
        } else {
            setMeta(srv_, QStringLiteral("writer_id"), clientId());
            setMeta(srv_, QStringLiteral("writer_name"), clientName());
            setMeta(srv_, QStringLiteral("heartbeat"), QString::number(QDateTime::currentSecsSinceEpoch()));
        }
        online_ = true;
        lastBeat_ = QDateTime::currentSecsSinceEpoch();
        lastSync_ = eter::wallNow();
        return true;
    }

    void tick()
    {
        if (lost_) return;
        if (!online_) {
            const qint64 now = QDateTime::currentSecsSinceEpoch();
            if (now - lastTry_ < 15 && lastTry_) {
                report(ServerSync::Offline, detail_);
                return;
            }
            lastTry_ = now;
            report(ServerSync::Connecting);
            if (!connectServer()) return;
        }
        if (!push()) return;
        // Az író zár ellenőrzése (ha egy másik gép közben átvette, ez a gép nem ír tovább), félpercenként jelentkezés.
        QSqlQuery q(srv_);
        if (!checkLock(q)) return;
        const qint64 now = QDateTime::currentSecsSinceEpoch();
        if (now - lastBeat_ >= 30) {
            if (!setMeta(srv_, QStringLiteral("heartbeat"), QString::number(now))) {
                goOffline(srv_.lastError().text());
                return;
            }
            lastBeat_ = now;
        }
        pull();
        report(ServerSync::Online);
    }

    // Az író zár: ha közben egy másik gép vette át, ez a gép nem ír tovább.
    bool checkLock(QSqlQuery &q)
    {
        if (!q.exec(QStringLiteral("SELECT `v` FROM `eter_meta` WHERE `k` = 'writer_id'"))) {
            goOffline(sqlErr(q));
            return false;
        }
        if (q.next() && q.value(0).toString() != clientId()) {
            lost_ = true;
            const QHash<QString, QString> m = readMeta(srv_);
            report(ServerSync::LostLock, m.value(QStringLiteral("writer_name")));
            return false;
        }
        return true;
    }

    void goOffline(const QString &why)
    {
        online_ = false;
        detail_ = why;
        srv_ = QSqlDatabase();
        closeConnection(QStringLiteral("eter_sync_srv"));
        lastTry_ = QDateTime::currentSecsSinceEpoch();
        report(ServerSync::Offline, why);
    }

    bool push()
    {
        QSqlQuery lq(local_);
        lq.setForwardOnly(true);
        if (!lq.exec(QStringLiteral("SELECT id, tbl, k1, k2, k3 FROM _sync_log ORDER BY id LIMIT 2000"))) return true;
        struct Key {
            QString tbl;
            QVariantList keys;
        };
        QVector<Key> order;
        QSet<QString> seen;
        qint64 maxId = 0;
        while (lq.next()) {
            maxId = lq.value(0).toLongLong();
            Key k{lq.value(1).toString(), {lq.value(2), lq.value(3), lq.value(4)}};
            const QString sig = k.tbl + QChar(31) + k.keys[0].toString() + QChar(31) + k.keys[1].toString() + QChar(31) + k.keys[2].toString();
            if (seen.contains(sig)) continue;
            seen.insert(sig);
            order.push_back(k);
        }
        lq.finish();
        if (order.isEmpty()) return true;
        if (!srv_.transaction()) {
            goOffline(srv_.lastError().text());
            return false;
        }
        QSqlQuery sq(srv_);
        if (!sq.exec(QStringLiteral("SELECT `v` FROM `eter_meta` WHERE `k` = 'writer_id' FOR UPDATE")) || !sq.next()) {
            srv_.rollback();
            goOffline(sqlErr(sq));
            return false;
        }
        if (sq.value(0).toString() != clientId()) {
            srv_.rollback();
            lost_ = true;
            report(ServerSync::LostLock, readMeta(srv_).value(QStringLiteral("writer_name")));
            return false;
        }
        for (const Key &k : std::as_const(order)) {
            const auto it = tables_.constFind(k.tbl);
            if (it == tables_.constEnd()) continue;     // azóta megszűnt tábla
            const Table &t = *it;
            QStringList where, sel, cols, upd, ph;
            for (int i = 0; i < t.pk.size(); ++i) where << QStringLiteral("\"%1\" IS ?").arg(t.pk[i]);
            for (const Col &c : t.cols) {
                sel << QStringLiteral("\"%1\"").arg(c.name);
                cols << bq(c.name);
                ph << QStringLiteral("?");
                upd << QStringLiteral("%1 = VALUES(%1)").arg(bq(c.name));
            }
            QSqlQuery row(local_);
            row.prepare(QStringLiteral("SELECT %1 FROM \"%2\" WHERE %3").arg(sel.join(QLatin1Char(',')), t.name, where.join(QStringLiteral(" AND "))));
            for (int i = 0; i < t.pk.size(); ++i) row.addBindValue(k.keys[i]);
            if (!row.exec()) continue;
            if (row.next()) {
                sq.prepare(QStringLiteral("INSERT INTO %1 (%2) VALUES (%3) ON DUPLICATE KEY UPDATE %4")
                               .arg(srvTable(t.name), cols.join(QLatin1Char(',')), ph.join(QLatin1Char(',')), upd.join(QLatin1Char(','))));
                for (int i = 0; i < t.cols.size(); ++i) sq.addBindValue(row.value(i));
            } else {
                QStringList sw;
                for (const QString &p : t.pk) sw << QStringLiteral("%1 = ?").arg(bq(p));
                sq.prepare(QStringLiteral("DELETE FROM %1 WHERE %2").arg(srvTable(t.name), sw.join(QStringLiteral(" AND "))));
                for (int i = 0; i < t.pk.size(); ++i) sq.addBindValue(k.keys[i]);
            }
            if (!sq.exec()) {
                const QString e = QStringLiteral("%1: %2").arg(t.name, sqlErr(sq));
                srv_.rollback();
                goOffline(e);
                return false;
            }
        }
        sq.exec(QStringLiteral("UPDATE `eter_meta` SET `v` = CAST(`v` AS SIGNED) + 1 WHERE `k` = 'generation'"));
        const qint64 now = QDateTime::currentSecsSinceEpoch();
        setMeta(srv_, QStringLiteral("updated_at"), QString::number(now));
        setMeta(srv_, QStringLiteral("heartbeat"), QString::number(now));
        qint64 gen = 0;
        if (sq.exec(QStringLiteral("SELECT `v` FROM `eter_meta` WHERE `k` = 'generation'")) && sq.next()) gen = sq.value(0).toLongLong();
        if (!srv_.commit()) {
            goOffline(srv_.lastError().text());
            return false;
        }
        lastBeat_ = now;
        QSqlQuery del(local_);
        del.prepare(QStringLiteral("DELETE FROM _sync_log WHERE id <= ?"));
        del.addBindValue(maxId);
        del.exec();
        setLocalState(local_, QStringLiteral("generation"), gen);
        lastSync_ = eter::wallNow();
        return true;
    }


    // ---- Külső változások átvétele a szerverről ----------------------------------------------------------------------
    // A szerver „eter_” tábláin lévő eter_modified oszlop (a szerver tölti) jelzi, melyik sor változott; a törléseket és az
    // időközben kimaradt sorokat a kulcsok időnkénti összevetése találja meg. A szerveren lévő adat az irányadó: ami eltér,
    // az a helyi adatbázisban felülíródik (a helyi napló nem kapja meg, így nem megy vissza). Csak akkor fut, ha nincs fel
    // nem töltött helyi változás, hogy a saját, még el nem küldött szerkesztés ne vesszen el.

    static bool sameValue(const QVariant &a, const QVariant &b)
    {
        if (a.isNull() || b.isNull()) return a.isNull() && b.isNull();
        if (a.typeId() == QMetaType::QByteArray || b.typeId() == QMetaType::QByteArray) return a.toByteArray() == b.toByteArray();
        bool oa = false, ob = false;
        const double da = a.toDouble(&oa), db = b.toDouble(&ob);
        if (oa && ob && (a.typeId() != QMetaType::QString || b.typeId() != QMetaType::QString)) return da == db;
        return a.toString() == b.toString();
    }

    static QString sigOf(const QVariantList &keys, int n)
    {
        QString s;
        for (int i = 0; i < n; ++i) s += keys[i].toString() + QChar(31);
        return s;
    }

    // Egy szerveroldali sor a helyi adatbázisba (beszúrás vagy a különbségek frissítése). A hívó tranzakcióban van.
    // Visszatér: 0 nem változott, 1 változott, −1 hiba (például idegen kulcs).
    int applyRow(const Table &t, const QVariantList &vals)
    {
        QStringList where, sel;
        for (const QString &p : t.pk) where << QStringLiteral("\"%1\" IS ?").arg(p);
        for (const Col &c : t.cols) sel << QStringLiteral("\"%1\"").arg(c.name);
        QSqlQuery cur(local_);
        cur.prepare(QStringLiteral("SELECT %1 FROM \"%2\" WHERE %3").arg(sel.join(QLatin1Char(',')), t.name, where.join(QStringLiteral(" AND "))));
        for (int i = 0; i < t.cols.size(); ++i)
            if (t.cols[i].pk > 0) cur.addBindValue(vals[i]);
        // A kulcsok a pk sorrendben kellenek, nem az oszlopsorrendben.
        cur.finish();
        cur.prepare(QStringLiteral("SELECT %1 FROM \"%2\" WHERE %3").arg(sel.join(QLatin1Char(',')), t.name, where.join(QStringLiteral(" AND "))));
        for (const QString &p : t.pk)
            for (int i = 0; i < t.cols.size(); ++i)
                if (t.cols[i].name == p) cur.addBindValue(vals[i]);
        if (!cur.exec()) return -1;
        QSqlQuery w(local_);
        if (!cur.next()) {
            // A külső eszköz által beszúrt sor üresen hagyott (NULL) mezői helyett a helyi alapértékek lépnek életbe.
            QStringList cols, ph;
            QVariantList binds;
            for (int i = 0; i < t.cols.size(); ++i) {
                if (vals[i].isNull() && t.cols[i].pk == 0) continue;
                cols << QStringLiteral("\"%1\"").arg(t.cols[i].name);
                ph << QStringLiteral("?");
                binds << vals[i];
            }
            w.prepare(QStringLiteral("INSERT INTO \"%1\" (%2) VALUES (%3)").arg(t.name, cols.join(QLatin1Char(',')), ph.join(QLatin1Char(','))));
            for (const QVariant &v : binds) w.addBindValue(v);
            return w.exec() ? 1 : -1;
        }
        QStringList set;
        QVariantList binds;
        for (int i = 0; i < t.cols.size(); ++i) {
            if (t.cols[i].pk > 0 || sameValue(cur.value(i), vals[i])) continue;
            if (vals[i].isNull() && t.cols[i].notNull) continue;      // a helyi kötelező mező nem lehet üres
            set << QStringLiteral("\"%1\" = ?").arg(t.cols[i].name);
            binds << vals[i];
        }
        if (set.isEmpty()) return 0;
        w.prepare(QStringLiteral("UPDATE \"%1\" SET %2 WHERE %3").arg(t.name, set.join(QLatin1Char(',')), where.join(QStringLiteral(" AND "))));
        for (const QVariant &v : binds) w.addBindValue(v);
        for (const QString &p : t.pk)
            for (int i = 0; i < t.cols.size(); ++i)
                if (t.cols[i].name == p) w.addBindValue(vals[i]);
        return w.exec() ? 1 : -1;
    }

    // Sorok átvétele egy tranzakcióban (a szülők előbb; ami hivatkozás miatt elbukik, második próbára kerül). Az eredmény:
    // a ténylegesen változott sorok száma, vagy −1, ha helyi, még fel nem töltött változás miatt nem lehet most.
    int applyBatch(const Table &t, const QVector<QVariantList> &rows)
    {
        if (!beginPull()) return -1;
        int n = 0;
        QVector<QVariantList> retry;
        for (const QVariantList &v : rows) {
            const int r = applyRow(t, v);
            if (r < 0) retry.push_back(v);
            else n += r;
        }
        for (const QVariantList &v : retry) {
            const int r = applyRow(t, v);
            if (r > 0) n += r;
            else if (r < 0) elog::warning(QStringLiteral("sql"), TR("A szerveren külső eszköz által írt sor nem vehető át (%1): hibás hivatkozás vagy érték.").arg(t.name));
        }
        endPull(true);
        return n;
    }

    bool beginPull()
    {
        QSqlQuery q(local_);
        if (!q.exec(QStringLiteral("BEGIN IMMEDIATE"))) return false;
        // Ha közben a felület új helyi változást jegyzett fel, nem nyúlunk semmihez: előbb azt fel kell tölteni.
        if (q.exec(QStringLiteral("SELECT COUNT(*) FROM _sync_log")) && q.next() && q.value(0).toLongLong() > 0) {
            q.exec(QStringLiteral("ROLLBACK"));
            return false;
        }
        q.exec(QStringLiteral("INSERT OR REPLACE INTO _sync_state (k, v) VALUES ('pulling', 1)"));
        return true;
    }

    void endPull(bool commit)
    {
        QSqlQuery q(local_);
        q.exec(QStringLiteral("DELETE FROM _sync_state WHERE k = 'pulling'"));
        q.exec(commit ? QStringLiteral("COMMIT") : QStringLiteral("ROLLBACK"));
    }

    QString loadCursor(const QString &tbl)
    {
        QSqlQuery q(local_);
        q.prepare(QStringLiteral("SELECT v FROM _sync_state WHERE k = ?"));
        q.addBindValue(QStringLiteral("pull_") + tbl);
        return q.exec() && q.next() ? q.value(0).toString() : QString();
    }

    void saveCursor(const QString &tbl, const QString &v) { setLocalState(local_, QStringLiteral("pull_") + tbl, v); }

    // A külső írások átvétele (a tick-ből, a push után). full: a kurzorok nullázása (külső eszköz kérte).
    void pull()
    {
        if (!cfg_.pull) return;
        QSqlQuery sq(srv_);
        QString req;
        if (sq.exec(QStringLiteral("SELECT `v` FROM `eter_meta` WHERE `k` = 'refresh_request'")) && sq.next()) req = sq.value(0).toString();
        bool full = false;
        if (!req.isEmpty() && req != lastRefreshReq_) {
            lastRefreshReq_ = req;
            full = true;
        }
        if (manual_.exchange(false)) full = true;
        if (full) {
            for (const QString &t : pullTables()) saveCursor(t, QString());
            lastKeyScan_ = 0;
        }
        QStringList changedTables;
        int changedRows = 0;
        // 1) A változott sorok (kurzor: az utolsó eter_modified és a kulcs; sorrendben, lapozva).
        for (const QString &name : pullTables()) {
            const auto it = tables_.constFind(name);
            if (it == tables_.constEnd()) continue;
            const Table &t = *it;
            for (int page = 0; page < 3; ++page) {
                QString cur = loadCursor(name);
                const QStringList curParts = cur.isEmpty() ? QStringList() : cur.split(QChar(31));
                QStringList cols, keyCols;
                for (const Col &c : t.cols) cols << bq(c.name);
                for (const QString &p : t.pk) keyCols << bq(p);
                QString sql = QStringLiteral("SELECT %1, CAST(%2 AS CHAR) FROM %3").arg(cols.join(QLatin1Char(',')), bq(kModCol), srvTable(name));
                const bool hasCur = curParts.size() == 1 + t.pk.size();
                if (hasCur) {
                    QStringList ph;
                    for (int i = 0; i < t.pk.size(); ++i) ph << QStringLiteral("?");
                    sql += QStringLiteral(" WHERE (%1, %2) > (?, %3)").arg(bq(kModCol), keyCols.join(QLatin1Char(',')), ph.join(QLatin1Char(',')));
                }
                sql += QStringLiteral(" ORDER BY %1, %2 LIMIT 1000").arg(bq(kModCol), keyCols.join(QLatin1Char(',')));
                QSqlQuery rq(srv_);
                rq.setForwardOnly(true);
                rq.prepare(sql);
                if (hasCur)
                    for (const QString &p : curParts) rq.addBindValue(p);
                if (!rq.exec()) {
                    if (rq.lastError().nativeErrorCode() == QLatin1String("1054")) break;    // még nincs eter_modified oszlop
                    elog::warning(QStringLiteral("sql"), TR("A külső változások lekérdezése nem sikerült (%1): %2").arg(name, sqlErr(rq)));
                    return;
                }
                QVector<QVariantList> rows;
                QStringList lastCursor;
                while (rq.next()) {
                    QVariantList v;
                    for (int i = 0; i < t.cols.size(); ++i) v << rq.value(i);
                    const QString mod = rq.value(t.cols.size()).toString();
                    QStringList cc{mod};
                    for (const QString &p : t.pk)
                        for (int i = 0; i < t.cols.size(); ++i)
                            if (t.cols[i].name == p) cc << v[i].toString();
                    lastCursor = cc;
                    rows.push_back(v);
                }
                rq.finish();
                if (rows.isEmpty()) break;
                const int n = applyBatch(t, rows);
                if (n < 0) return;                      // helyi változás vár: előbb a feltöltés
                saveCursor(name, lastCursor.join(QChar(31)));
                if (n > 0) {
                    changedRows += n;
                    if (!changedTables.contains(name)) changedTables << name;
                }
                if (rows.size() < 1000) break;
            }
            // Az utolsó néhány másodperc módosításai újra: egy hosszabb külső tranzakció régebbi időbélyeggel is kommitálhat,
            // és az a kurzor mögé esne. (Ami már megvan, az változatlanként kimarad.)
            {
                QStringList cols;
                for (const Col &c : t.cols) cols << bq(c.name);
                QSqlQuery rq(srv_);
                rq.setForwardOnly(true);
                if (rq.exec(QStringLiteral("SELECT %1 FROM %2 WHERE %3 >= NOW(6) - INTERVAL 20 SECOND LIMIT 1000")
                                .arg(cols.join(QLatin1Char(',')), srvTable(name), bq(kModCol)))) {
                    QVector<QVariantList> rows;
                    while (rq.next()) {
                        QVariantList v;
                        for (int i = 0; i < t.cols.size(); ++i) v << rq.value(i);
                        rows.push_back(v);
                    }
                    rq.finish();
                    if (!rows.isEmpty()) {
                        const int n = applyBatch(t, rows);
                        if (n > 0) {
                            changedRows += n;
                            if (!changedTables.contains(name)) changedTables << name;
                        }
                    }
                }
            }
        }
        // 2) A kulcsok összevetése: a szerveren törölt sorok törlése, a kimaradt sorok bevétele (30 mp-enként, vagy kérésre).
        const qint64 now = QDateTime::currentSecsSinceEpoch();
        if (now - lastKeyScan_ >= 30) {
            lastKeyScan_ = now;
            keyScan(changedTables, changedRows);
        }
        if (changedRows > 0) {
            pulledTotal_ += changedRows;
            QMetaObject::invokeMethod(owner_, [o = owner_, changedTables, changedRows] { o->noteExternal(changedTables, changedRows); }, Qt::QueuedConnection);
            elog::info(QStringLiteral("sql"), TR("Külső változás átvéve a szerverről: %1 sor (%2).").arg(changedRows).arg(changedTables.join(QStringLiteral(", "))));
        }
    }

    void keyScan(QStringList &changedTables, int &changedRows)
    {
        struct Scan { QString name; QSet<QString> server; QVector<QVariantList> serverOnly; };
        QVector<Scan> scans;
        for (const QString &name : pullTables()) {
            const auto it = tables_.constFind(name);
            if (it == tables_.constEnd()) continue;
            const Table &t = *it;
            Scan s{name, {}, {}};
            QStringList keyCols;
            for (const QString &p : t.pk) keyCols << bq(p);
            QSqlQuery rq(srv_);
            rq.setForwardOnly(true);
            if (!rq.exec(QStringLiteral("SELECT %1 FROM %2").arg(keyCols.join(QLatin1Char(',')), srvTable(name)))) return;
            while (rq.next()) {
                QVariantList k;
                for (int i = 0; i < t.pk.size(); ++i) k << rq.value(i);
                s.server.insert(sigOf(k, t.pk.size()));
            }
            scans.push_back(s);
        }
        if (!beginPull()) return;
        // Helyi kulcsok: ami a szerveren nincs → törlendő (óvatosan); ami a szerveren van és helyben nincs → bevétel.
        struct Plan { const Table *t; QVector<QVariantList> del; QSet<QString> missingLocal; };
        QVector<Plan> plans;
        bool abort = false;
        for (const Scan &s : std::as_const(scans)) {
            const Table &t = tables_[s.name];
            Plan p{&t, {}, s.server};
            QStringList keyCols;
            for (const QString &k : t.pk) keyCols << QStringLiteral("\"%1\"").arg(k);
            QSqlQuery lq(local_);
            lq.setForwardOnly(true);
            if (!lq.exec(QStringLiteral("SELECT %1 FROM \"%2\"").arg(keyCols.join(QLatin1Char(',')), s.name))) continue;
            qint64 localCount = 0;
            while (lq.next()) {
                ++localCount;
                QVariantList k;
                for (int i = 0; i < t.pk.size(); ++i) k << lq.value(i);
                const QString sig = sigOf(k, t.pk.size());
                if (s.server.contains(sig)) p.missingLocal.remove(sig);
                else p.del.push_back(k);
            }
            // Biztonság: üres vagy nagyrészt hiányzó szerveroldali tábla nem törli a helyit (például hibás kapcsolat, más adatbázis).
            if (!p.del.isEmpty() && (s.server.isEmpty() || (p.del.size() > 25 && p.del.size() * 4 > localCount))) {
                elog::warning(QStringLiteral("sql"), TR("A szerveren a(z) %1 tábla %2 sora hiányzik; túl sok ahhoz, hogy törlésnek vegye, ezért a helyi sorok maradnak. "
                                                      "Ha szándékos, töltsd fel újra az adatbázist a szerverre.").arg(s.name).arg(p.del.size()));
                p.del.clear();
            }
            plans.push_back(p);
        }
        if (abort) { endPull(false); return; }
        // Törlés: a gyerektáblák előbb (a lista fordított sorrendjében).
        for (int i = int(plans.size()) - 1; i >= 0; --i) {
            const Table &t = *plans[i].t;
            int n = 0;
            for (const QVariantList &k : plans[i].del) {
                QStringList where;
                for (const QString &p : t.pk) where << QStringLiteral("\"%1\" IS ?").arg(p);
                QSqlQuery d(local_);
                d.prepare(QStringLiteral("DELETE FROM \"%1\" WHERE %2").arg(t.name, where.join(QStringLiteral(" AND "))));
                for (const QVariant &v : k) d.addBindValue(v);
                if (d.exec() && d.numRowsAffected() > 0) ++n;
            }
            if (n > 0) {
                changedRows += n;
                if (!changedTables.contains(t.name)) changedTables << t.name;
            }
        }
        endPull(true);
        // A bevételre váró sorok: lekérés kulcs szerint, majd a szokásos átvétel (legfeljebb 2000 soronként percenként).
        for (const Plan &p : std::as_const(plans)) {
            if (p.missingLocal.isEmpty()) continue;
            const Table &t = *p.t;
            QStringList cols, where;
            for (const Col &c : t.cols) cols << bq(c.name);
            for (const QString &k : t.pk) where << QStringLiteral("%1 = ?").arg(bq(k));
            QVector<QVariantList> rows;
            int budget = 2000;
            for (const QString &sig : p.missingLocal) {
                if (budget-- <= 0) break;
                const QStringList parts = sig.split(QChar(31));
                QSqlQuery rq(srv_);
                rq.prepare(QStringLiteral("SELECT %1 FROM %2 WHERE %3").arg(cols.join(QLatin1Char(',')), srvTable(t.name), where.join(QStringLiteral(" AND "))));
                for (int i = 0; i < t.pk.size(); ++i) rq.addBindValue(parts[i]);
                if (rq.exec() && rq.next()) {
                    QVariantList v;
                    for (int i = 0; i < t.cols.size(); ++i) v << rq.value(i);
                    rows.push_back(v);
                }
            }
            if (rows.isEmpty() || !beginPull()) continue;
            int n = 0;
            QVector<QVariantList> retry;
            for (const QVariantList &v : rows) {
                const int r = applyRow(t, v);
                if (r < 0) retry.push_back(v);
                else n += r;
            }
            for (const QVariantList &v : retry) {
                const int r = applyRow(t, v);
                if (r > 0) n += r;
            }
            endPull(true);
            if (n > 0) {
                changedRows += n;
                if (!changedTables.contains(t.name)) changedTables << t.name;
            }
        }
    }

public:
    bool forceUpload_ = false;
    std::atomic<bool> manual_{false};       // „Frissítés most” a felületről

private:
    ServerSync *owner_;
    QString dbPath_;
    Config cfg_;
    QSqlDatabase local_, srv_;
    QHash<QString, Table> tables_;
    QTimer *timer_ = nullptr;
    bool online_ = false, lost_ = false;
    qint64 lastTry_ = 0, lastBeat_ = 0;
    QDateTime lastSync_;
    QString detail_;
    QString lastRefreshReq_;
    qint64 lastKeyScan_ = 0, pulledTotal_ = 0;
};

ServerSync::ServerSync(const QString &dbPath, QObject *parent) : QObject(parent), dbPath_(dbPath) {}

ServerSync::~ServerSync() { stop(); }

void ServerSync::start()
{
    if (thread_) return;
    const Config cfg = Config::load();
    if (!cfg.enabled || !cfg.complete()) {
        setStatus(Off, 0, {}, {});
        return;
    }
    prepareTls(cfg);
    thread_ = new QThread;
    thread_->setObjectName(QStringLiteral("eter-sql-sync"));
    worker_ = new SyncWorker(this, dbPath_);
    worker_->forceUpload_ = sqlsrv::forceUploadRequested();
    worker_->moveToThread(thread_);
    QObject::connect(thread_, &QThread::started, worker_, [w = worker_] { w->begin(); });
    thread_->start();
    setStatus(Connecting, 0, {}, {});
}

void ServerSync::stop()
{
    if (!thread_) return;
    // A munkás a saját szálában áll le (az utolsó feltöltéssel), majd a szál kilép.
    QMetaObject::invokeMethod(worker_, [w = worker_] { delete w; }, Qt::BlockingQueuedConnection);
    worker_ = nullptr;
    thread_->quit();
    thread_->wait();
    delete thread_;
    thread_ = nullptr;
    setStatus(Off, 0, lastSync_, {});
}

void ServerSync::noteExternal(const QStringList &tables, int rows)
{
    pulled_ += rows;
    emit externalChanges(tables, rows);
}

void ServerSync::requestRefresh()
{
    if (worker_) worker_->manual_ = true;
}

void ServerSync::setStatus(State s, qint64 pending, const QDateTime &last, const QString &detail)
{
    // Állapotváltás a hibanaplóba: kapcsolat elvesztése, az író zár elvesztése, hiba, majd a helyreállás.
    if (s != state_ || (s >= Offline && detail != detail_)) {
        const QString area = QStringLiteral("SQL szerver");
        const QString d = detail.isEmpty() ? QString() : QStringLiteral(": ") + detail;
        if (s == Offline) elog::error(area, TR("a kapcsolat megszakadt, a helyi tartalék dolgozik tovább") + d);
        else if (s == LostLock) elog::error(area, TR("egy másik gép vette át az írást") + d);
        else if (s == Failed) elog::error(area, TR("hiba") + d);
        else if (s == Online && state_ >= Offline) elog::info(area, TR("a kapcsolat helyreállt"));
    }
    state_ = s;
    pending_ = pending;
    if (last.isValid()) lastSync_ = last;
    detail_ = detail;
    emit statusChanged();
}

QString ServerSync::statusText() const
{
    const QString when = lastSync_.isValid() ? TR("utolsó szinkron: %1").arg(lastSync_.toString(QStringLiteral("HH:mm:ss"))) : QString();
    switch (state_) {
    case Off: return TR("kikapcsolva");
    case Connecting: return detail_.isEmpty() ? TR("kapcsolódás…") : TR("kapcsolódás: %1").arg(detail_);
    case Online:
        return pending_ ? TR("kapcsolódva · %1 változás feltöltésre vár").arg(pending_)
                        : TR("kapcsolódva · minden feltöltve") + (when.isEmpty() ? QString() : QStringLiteral(" · ") + when);
    case Offline:
        return TR("nem érhető el (%1) · %2 változás helyben vár").arg(detail_).arg(pending_);
    case LostLock:
        return TR("a szervert közben a(z) „%1” gép vette át: ennek a gépnek a változásai csak helyben maradnak").arg(detail_);
    case Failed: return TR("hiba: %1").arg(detail_);
    }
    return {};
}
