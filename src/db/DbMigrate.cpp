#include "db/DbMigrate.h"

#include "db/ServerSync.h"
#include "i18n.h"

#include <QFile>
#include <QSqlDatabase>
#include <QSqlError>
#include <QSqlField>
#include <QSqlQuery>
#include <QSet>
#include <QSqlRecord>
#include <QUuid>
#include <QVariant>

namespace dbmig {
namespace {


// A kapcsolat nevét a destruktor eltávolítja (előbb a lekérdezések felszabadulnak).
struct Conn {
    QString name;
    QSqlDatabase db;
    ~Conn()
    {
        if (db.isOpen()) db.close();
        db = QSqlDatabase();
        if (!name.isEmpty()) QSqlDatabase::removeDatabase(name);
    }
};

QStringList schemaStatements(const QString &resource)
{
    QFile f(resource);
    if (!f.open(QIODevice::ReadOnly)) return {};
    QString sql;
    for (const QString &line : QString::fromUtf8(f.readAll()).split('\n')) {
        const int c = line.indexOf(QLatin1String("-- "));
        sql += (c >= 0 ? line.left(c) : line) + '\n';
    }
    QStringList out;
    for (const QString &s : sql.split(';', Qt::SkipEmptyParts))
        if (!s.trimmed().isEmpty()) out << s.trimmed();
    return out;
}

bool runSchema(QSqlDatabase &db, const QString &resource, QString *err)
{
    QSqlQuery q(db);
    const QStringList st = schemaStatements(resource);
    if (st.isEmpty()) {
        if (err) *err = TR("A séma nem olvasható");
        return false;
    }
    for (const QString &s : st)
        if (!q.exec(s)) {
            if (err) *err = q.lastError().text() + QStringLiteral("\n") + s.left(80);
            return false;
        }
    return true;
}

QStringList tableNames(QSqlDatabase &db, bool mysql)
{
    QStringList out;
    QSqlQuery q(db);
    if (mysql)
        q.exec(QStringLiteral("SELECT table_name FROM information_schema.tables WHERE table_schema = DATABASE() AND table_type = 'BASE TABLE'"));
    else
        q.exec(QStringLiteral("SELECT name FROM sqlite_master WHERE type = 'table' AND name NOT LIKE 'sqlite_%'"));
    while (q.next()) out << q.value(0).toString();
    return out;
}

QStringList columnsOf(QSqlDatabase &db, const QString &table, bool mysql)
{
    QStringList cols;
    QSqlQuery q(db);
    if (mysql) {
        // A generált oszlopokat (parent_key) nem lehet írni.
        q.prepare(QStringLiteral("SELECT column_name FROM information_schema.columns WHERE table_schema = DATABASE() AND table_name = ? "
                                 "AND (generation_expression IS NULL OR generation_expression = '') ORDER BY ordinal_position"));
        q.addBindValue(table);
        q.exec();
    } else {
        q.exec(QStringLiteral("SELECT name FROM pragma_table_xinfo('%1') WHERE hidden = 0").arg(table));
    }
    while (q.next()) cols << q.value(0).toString();
    return cols;
}

// A bináris (BLOB) oszlopok a szerveren; a többi szöveges oszlopot a bin kollációjú (utf8mb4_bin) oszlopok miatt
// QByteArray-ként kaphatjuk meg, és szövegként kell tovább adni.
QSet<QString> blobCols(QSqlDatabase &db, const QString &table)
{
    QSet<QString> out;
    QSqlQuery q(db);
    q.prepare(QStringLiteral("SELECT column_name FROM information_schema.columns WHERE table_schema = DATABASE() AND table_name = ? "
                             "AND data_type IN ('blob','tinyblob','mediumblob','longblob','binary','varbinary')"));
    q.addBindValue(table);
    q.exec();
    while (q.next()) out.insert(q.value(0).toString());
    return out;
}

QString quoteCol(const QString &c, bool mysql)
{
    return mysql ? QStringLiteral("`%1`").arg(c) : QStringLiteral("\"%1\"").arg(c);
}

// A séma szerinti sorrend: a külső kulcsok ellenőrzését a másolás idejére kikapcsoljuk, így a sorrend közömbös.
bool copyTables(QSqlDatabase &src, bool srcMysql, QSqlDatabase &dst, bool dstMysql, const Progress &progress, QString *err, bool outerTx = false)
{
    const QStringList srcTables = tableNames(src, srcMysql);
    const QStringList dstTables = tableNames(dst, dstMysql);
    QStringList tables;
    for (const QString &t : dstTables)
        if (srcTables.contains(t, Qt::CaseInsensitive) && t != QLatin1String("schema_info") && !t.startsWith(QLatin1String("_sync"))
            && !t.startsWith(QLatin1String("eter_")))
            tables << t;
    QSqlQuery d(dst);
    d.exec(dstMysql ? QStringLiteral("SET FOREIGN_KEY_CHECKS = 0") : QStringLiteral("PRAGMA foreign_keys = OFF"));
    int n = 0;
    for (const QString &t : tables) {
        if (progress && !progress(n * 100 / qMax<int>(1, tables.size()), t)) {
            if (err) *err = TR("Megszakítva.");
            return false;
        }
        ++n;
        // A séma alapsorait (kezdő beállítások, rácsok) a forrás sorai váltják.
        QSqlQuery clr(dst);
        clr.exec(QStringLiteral("DELETE FROM %1").arg(quoteCol(t, dstMysql)));
        const QStringList sc = columnsOf(src, t, srcMysql), dc = columnsOf(dst, t, dstMysql);
        QStringList cols;
        for (const QString &c : sc)
            if (dc.contains(c)) cols << c;
        if (cols.isEmpty()) continue;
        QStringList qc, ph;
        for (const QString &c : cols) {
            qc << quoteCol(c, dstMysql);
            ph << QStringLiteral("?");
        }
        QStringList sel;
        for (const QString &c : cols) sel << quoteCol(c, srcMysql);
        const QSet<QString> blobs = srcMysql ? blobCols(src, t) : QSet<QString>();
        QSqlQuery r(src);
        r.setForwardOnly(true);
        if (!r.exec(QStringLiteral("SELECT %1 FROM %2").arg(sel.join(','), quoteCol(t, srcMysql)))) {
            if (err) *err = t + QStringLiteral(": ") + r.lastError().text();
            return false;
        }
        QSqlQuery w(dst);
        const QString ins = QStringLiteral("INSERT INTO %1 (%2) VALUES (%3)").arg(quoteCol(t, dstMysql), qc.join(','), ph.join(','));
        if (!outerTx && !dst.transaction()) {
            if (err) *err = dst.lastError().text();
            return false;
        }
        w.prepare(ins);
        int rows = 0;
        while (r.next()) {
            for (int i = 0; i < cols.size(); ++i) {
                QVariant v = r.value(i);
                if (srcMysql && v.metaType().id() == QMetaType::QByteArray && !blobs.contains(cols[i])) v = QString::fromUtf8(v.toByteArray());
                w.addBindValue(v);
            }
            if (!w.exec()) {
                if (err) *err = t + QStringLiteral(": ") + w.lastError().text();
                if (!outerTx) dst.rollback();
                return false;
            }
            if ((++rows % 2000) == 0 && progress && !progress(n * 100 / qMax<int>(1, tables.size()), t)) {
                if (!outerTx) dst.rollback();
                if (err) *err = TR("Megszakítva.");
                return false;
            }
        }
        if (!outerTx && !dst.commit()) {
            if (err) *err = t + QStringLiteral(": ") + dst.lastError().text();
            return false;
        }
    }
    d.exec(dstMysql ? QStringLiteral("SET FOREIGN_KEY_CHECKS = 1") : QStringLiteral("PRAGMA foreign_keys = ON"));
    if (progress) progress(100, QString());
    return true;
}

bool openSqlite(Conn &c, const QString &path, bool readOnly, QString *err)
{
    c.name = QStringLiteral("eter_mig_") + QUuid::createUuid().toString(QUuid::Id128);
    c.db = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), c.name);
    c.db.setDatabaseName(path);
    if (readOnly) c.db.setConnectOptions(QStringLiteral("QSQLITE_OPEN_READONLY"));
    if (!c.db.open()) {
        if (err) *err = c.db.lastError().text();
        return false;
    }
    return true;
}

bool openMysql(Conn &c, const sqlsrv::Config &cfg, QString *err)
{
    c.name = QStringLiteral("eter_mig_") + QUuid::createUuid().toString(QUuid::Id128);
    const QString e = sqlsrv::openServer(cfg, c.name, true);
    c.db = QSqlDatabase::database(c.name, false);
    if (!e.isEmpty()) {
        if (err) *err = e;
        return false;
    }
    return true;
}

} // namespace

bool toServer(const QString &sqlitePath, const sqlsrv::Config &cfg, const Progress &progress, QString *err)
{
    Conn src, dst;
    if (!openSqlite(src, sqlitePath, true, err) || !openMysql(dst, cfg, err)) return false;
    // A forrás sémaverziója egyezzen a programéval (különben előbb a programnak kell frissítenie).
    QSqlQuery v(src.db);
    v.exec(QStringLiteral("PRAGMA user_version"));
    const int srcVer = v.next() ? v.value(0).toInt() : 0;
    int want = 0;
    {
        const QStringList st = schemaStatements(QStringLiteral(":/schema.sql"));
        for (const QString &s : st)
            if (s.startsWith(QLatin1String("PRAGMA user_version"), Qt::CaseInsensitive)) want = s.section('=', 1).trimmed().toInt();
    }
    if (want > 0 && srcVer != want) {
        if (err) *err = TR("A helyi adatbázis sémaverziója (%1) nem az aktuális (%2). Indítsd újra az Étert.").arg(srcVer).arg(want);
        return false;
    }
    QSqlQuery q(dst.db);
    const bool hasInfo = q.exec(QStringLiteral("SELECT v FROM schema_info WHERE k = 'version'")) && q.next();
    if (!hasInfo) {
        if (!tableNames(dst.db, true).isEmpty()) {
            if (err) *err = TR("A szerver adatbázisában más adatok vannak, nem Éter-adatbázis. Adj meg egy üres adatbázist.");
            return false;
        }
        // A tábla-létrehozás (DDL) nem lehet tranzakcióban: előbb a séma, utána egyben az adatok.
        if (!runSchema(dst.db, QStringLiteral(":/schema_mysql.sql"), err)) return false;
    }
    // Egyetlen tranzakció: a régi sorok törlése és az új adatok együtt kerülnek a szerverre; hiba vagy megszakítás esetén
    // a szerveren minden marad a régiben (nem marad félig üres adatbázis).
    if (!dst.db.transaction()) {
        if (err) *err = dst.db.lastError().text();
        return false;
    }
    q.exec(QStringLiteral("SET FOREIGN_KEY_CHECKS = 0"));
    for (const QString &t : tableNames(dst.db, true))
        if (t != QLatin1String("schema_info") && t != QLatin1String("writer_lock") && !q.exec(QStringLiteral("DELETE FROM `%1`").arg(t))) {
            if (err) *err = t + QStringLiteral(": ") + q.lastError().text();
            dst.db.rollback();
            q.exec(QStringLiteral("SET FOREIGN_KEY_CHECKS = 1"));
            return false;
        }
    if (!copyTables(src.db, false, dst.db, true, progress, err, true)) {
        dst.db.rollback();
        q.exec(QStringLiteral("SET FOREIGN_KEY_CHECKS = 1"));
        return false;
    }
    if (!dst.db.commit()) {
        if (err) *err = dst.db.lastError().text();
        dst.db.rollback();
        return false;
    }
    return true;
}

bool fromServer(const sqlsrv::Config &cfg, const QString &targetPath, const Progress &progress, QString *err)
{
    Conn src, dst;
    QFile::remove(targetPath);
    if (!openMysql(src, cfg, err)) return false;
    QSqlQuery q(src.db);
    if (!q.exec(QStringLiteral("SELECT v FROM schema_info WHERE k = 'version'")) || !q.next()) {
        if (err) *err = TR("A szerveren nincs Éter-adat.");
        return false;
    }
    if (!openSqlite(dst, targetPath, false, err) || !runSchema(dst.db, QStringLiteral(":/schema.sql"), err)) {
        QFile::remove(targetPath);
        return false;
    }
    // Egységes pillanatkép: minden tábla ugyanabból az időpontból (adás közben is ellentmondásmentes mentés).
    q.exec(QStringLiteral("SET SESSION TRANSACTION ISOLATION LEVEL REPEATABLE READ"));
    q.exec(QStringLiteral("START TRANSACTION WITH CONSISTENT SNAPSHOT"));
    const bool ok = copyTables(src.db, true, dst.db, false, progress, err);
    q.exec(QStringLiteral("COMMIT"));
    if (!ok) {
        dst.db.close();
        QFile::remove(targetPath);
        return false;
    }
    return true;
}

} // namespace dbmig
