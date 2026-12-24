#include "core/Diag.h"
#include <QElapsedTimer>
#include "Dialect.h"

#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMutex>
#include <QRegularExpression>
#include <QSqlDatabase>
#include <QSqlError>

#include <atomic>

namespace dialect {

static std::atomic<int> g_backend{0};
static std::atomic<qint64> g_writes{0};

Backend backend() { return g_backend.load() == 1 ? Backend::MySql : Backend::Sqlite; }
void setBackend(Backend b) { g_backend = b == Backend::MySql ? 1 : 0; }
qint64 writeCount() { return g_writes.load(); }
static std::atomic<qint64> g_itemWrites{0};
qint64 itemWriteCount() { return g_itemWrites.load(); }
// Melyik táblába írt az utasítás: a hangtár gyorsítótárát csak a hangtár (és a kategóriák) írása érinti.
void noteWrite(const QString &sql)
{
    ++g_writes;
    static const QRegularExpression re(QStringLiteral("^\\s*(?:INSERT(?:\\s+OR\\s+\\w+)?(?:\\s+IGNORE)?\\s+INTO|REPLACE\\s+INTO|UPDATE|DELETE\\s+FROM)\\s+[`\"]?(\\w+)"),
                                       QRegularExpression::CaseInsensitiveOption);
    const QRegularExpressionMatch m = re.match(sql);
    const QString t = m.hasMatch() ? m.captured(1).toLower() : QString();
    if (t.isEmpty() || t == QLatin1String("items") || t == QLatin1String("item_categories") || t == QLatin1String("categories")) ++g_itemWrites;
}

static std::atomic<bool> g_offline{false}, g_lost{false}, g_readOnly{false};
bool offline() { return g_offline.load(); }
void setOffline(bool on) { g_offline = on; }
bool takeConnectionLost() { return g_lost.exchange(false); }
bool readOnly() { return g_readOnly.load(); }
void setReadOnly(bool on) { g_readOnly = on; }

// ---- Az írások sora kapcsolat nélkül ----
static QMutex g_qMutex;
static QString g_qFile;
static QList<QPair<QString, QVariantList>> g_queue;

static QJsonValue toJson(const QVariant &v)
{
    if (v.isNull() || !v.isValid()) return QJsonValue(QJsonValue::Null);
    switch (v.metaType().id()) {
    case QMetaType::Int: case QMetaType::UInt: case QMetaType::LongLong: case QMetaType::ULongLong: case QMetaType::Bool:
        return QJsonObject{{QStringLiteral("i"), QString::number(v.toLongLong())}};
    case QMetaType::Double: case QMetaType::Float:
        return v.toDouble();
    default:
        return v.toString();
    }
}
static QVariant fromJson(const QJsonValue &j)
{
    if (j.isNull()) return QVariant();
    if (j.isObject()) return j.toObject().value(QStringLiteral("i")).toString().toLongLong();
    if (j.isDouble()) return j.toDouble();
    return j.toString();
}

static void saveQueueLocked()
{
    if (g_qFile.isEmpty()) return;
    if (g_queue.isEmpty()) {
        QFile::remove(g_qFile);
        return;
    }
    QJsonArray arr;
    for (const auto &e : g_queue) {
        QJsonArray b;
        for (const QVariant &v : e.second) b.append(toJson(v));
        arr.append(QJsonObject{{QStringLiteral("sql"), e.first}, {QStringLiteral("binds"), b}});
    }
    QFile f(g_qFile + QStringLiteral(".part"));
    if (f.open(QIODevice::WriteOnly)) {
        f.write(QJsonDocument(arr).toJson(QJsonDocument::Compact));
        f.close();
        QFile::remove(g_qFile);
        f.rename(g_qFile);
    }
}

void setQueueFile(const QString &path)
{
    QMutexLocker l(&g_qMutex);
    g_qFile = path;
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) return;
    for (const QJsonValue &e : QJsonDocument::fromJson(f.readAll()).array()) {
        QVariantList b;
        for (const QJsonValue &v : e.toObject().value(QStringLiteral("binds")).toArray()) b << fromJson(v);
        g_queue.append({e.toObject().value(QStringLiteral("sql")).toString(), b});
    }
}

int queuedWrites()
{
    QMutexLocker l(&g_qMutex);
    return g_queue.size();
}

// Csak az adásnapló jellegű írások: ezek nem függnek a felület állapotától, és nem adnak vissza azonosítót, amire a hívó építene.
static bool queueable(const QString &sql)
{
    const QString s = sql.simplified();
    return s.startsWith(QLatin1String("INSERT INTO play_log "), Qt::CaseInsensitive) || s.startsWith(QLatin1String("INSERT INTO ad_plays "), Qt::CaseInsensitive)
           || s.startsWith(QLatin1String("UPDATE play_log SET ended_at"), Qt::CaseInsensitive)
           || s.startsWith(QLatin1String("UPDATE items SET last_played_at"), Qt::CaseInsensitive)
           || s.startsWith(QLatin1String("UPDATE playlist_entries SET status = ? WHERE id = ?"), Qt::CaseInsensitive);
}

static void enqueue(const QString &sql, const QVariantList &binds)
{
    QMutexLocker l(&g_qMutex);
    g_queue.append({sql, binds});
    saveQueueLocked();
}

static bool connectionLost(const QSqlError &e);

int replayQueue(QSqlDatabase db, QString *err)
{
    QMutexLocker l(&g_qMutex);
    int done = 0;
    while (!g_queue.isEmpty()) {
        const auto e = g_queue.first();
        QSqlQuery q(db);
        bool ok = q.prepare(translate(e.first));
        for (const QVariant &v : e.second) q.addBindValue(v);
        ok = ok && q.exec();
        if (!ok) {
            const QString code = q.lastError().nativeErrorCode();
            // Kapcsolati hiba: később újra. Más hiba (például törölt sor): az írás elmarad, a sor megy tovább.
            const bool lost = connectionLost(q.lastError());
            // Átmeneti ok (foglalt sor, holtpont, épp leálló vagy túlterhelt szerver): szintén később.
            if (lost || code == QLatin1String("1205") || code == QLatin1String("1213") || code == QLatin1String("1053") || code == QLatin1String("1040")) {
                if (err) *err = q.lastError().text();
                if (lost) {
                    g_offline = true;
                    g_lost = true;
                }
                saveQueueLocked();
                return done;
            }
            qWarning("Elmaradt írás (sor): %s\n  %s", qPrintable(q.lastError().text()), qPrintable(e.first));
        } else {
            ++done;
        }
        g_queue.removeFirst();
    }
    saveQueueLocked();
    return done;
}

static bool connectionLost(const QSqlError &e)
{
    const QString c = e.nativeErrorCode();
    return c == QLatin1String("2006") || c == QLatin1String("2013") || c == QLatin1String("2003") || c == QLatin1String("2002")
           || c == QLatin1String("2055") || c == QLatin1String("4031");
}

// A szóközöket és a sztring-literálokat átlépve idézi a MySQL-ben fenntartott azonosítókat (key, rows).
static QString quoteReserved(const QString &sql)
{
    QString out;
    out.reserve(sql.size() + 8);
    QString prevWord;
    int i = 0;
    const int n = sql.size();
    while (i < n) {
        const QChar c = sql[i];
        if (c == QLatin1Char('\'') || c == QLatin1Char('"') || c == QLatin1Char('`')) {
            const QChar q = c;
            int j = i + 1;
            while (j < n) {
                if (sql[j] == q) {
                    if (j + 1 < n && sql[j + 1] == q) { j += 2; continue; }    // ''
                    break;
                }
                ++j;
            }
            out += sql.mid(i, j - i + 1);
            i = j + 1;
            continue;
        }
        if (c.isLetter() || c == QLatin1Char('_')) {
            int j = i;
            while (j < n && (sql[j].isLetterOrNumber() || sql[j] == QLatin1Char('_'))) ++j;
            const QString w = sql.mid(i, j - i);
            const QString lw = w.toLower();
            const bool dotted = i > 0 && sql[i - 1] == QLatin1Char('.');     // p.key
            if ((lw == QLatin1String("key") || lw == QLatin1String("rows")) &&
                !(lw == QLatin1String("key") && (prevWord == QLatin1String("primary") || prevWord == QLatin1String("foreign") ||
                                                  prevWord == QLatin1String("duplicate") || prevWord == QLatin1String("unique")))) {
                out += QLatin1Char('`') + w + QLatin1Char('`');
            } else {
                out += w;
            }
            (void)dotted;
            prevWord = lw;
            i = j;
            continue;
        }
        if (!c.isSpace()) prevWord.clear();
        out += c;
        ++i;
    }
    return out;
}

// SQLite: MAX(a,b) / MIN(a,b) többargumentumú skalárfüggvény -> MySQL GREATEST / LEAST (az aggregát MAX(x) marad).
static QString fixMinMax(QString s)
{
    for (int i = 0; i < s.size(); ++i) {
        const bool isMax = s.mid(i, 4).compare(QLatin1String("MAX("), Qt::CaseInsensitive) == 0;
        const bool isMin = s.mid(i, 4).compare(QLatin1String("MIN("), Qt::CaseInsensitive) == 0;
        if (!isMax && !isMin) continue;
        if (i > 0 && (s[i - 1].isLetterOrNumber() || s[i - 1] == QLatin1Char('_'))) continue;
        int depth = 0;
        bool comma = false;
        for (int j = i + 3; j < s.size(); ++j) {
            const QChar c = s[j];
            if (c == QLatin1Char('\'')) { while (++j < s.size() && s[j] != QLatin1Char('\'')) {} continue; }
            if (c == QLatin1Char('(')) ++depth;
            else if (c == QLatin1Char(')')) { if (--depth == 0) break; }
            else if (c == QLatin1Char(',') && depth == 1) comma = true;
        }
        if (comma) s.replace(i, 3, isMax ? QLatin1String("GREATEST") : QLatin1String("LEAST"));
    }
    return s;
}

QString translate(const QString &sql)
{
    if (backend() != Backend::MySql) return sql;
    static const QRegularExpression orIgnore(QStringLiteral("\\bINSERT\\s+OR\\s+IGNORE\\s+INTO\\b"), QRegularExpression::CaseInsensitiveOption);
    static const QRegularExpression orReplace(QStringLiteral("\\bINSERT\\s+OR\\s+REPLACE\\s+INTO\\b"), QRegularExpression::CaseInsensitiveOption);
    static const QRegularExpression onConflict(QStringLiteral("\\s+ON\\s+CONFLICT\\s*\\([^)]*\\)\\s+DO\\s+UPDATE\\s+SET\\s+"), QRegularExpression::CaseInsensitiveOption);
    static const QRegularExpression doNothing(QStringLiteral("\\s+ON\\s+CONFLICT\\s*(?:\\([^)]*\\))?\\s+DO\\s+NOTHING"), QRegularExpression::CaseInsensitiveOption);
    static const QRegularExpression excluded(QStringLiteral("\\bexcluded\\.(\\w+)"), QRegularExpression::CaseInsensitiveOption);
    static const QRegularExpression castInt(QStringLiteral("\\bAS\\s+INTEGER\\s*\\)"), QRegularExpression::CaseInsensitiveOption);
    static const QRegularExpression pragma(QStringLiteral("^\\s*(PRAGMA|VACUUM)\\b"), QRegularExpression::CaseInsensitiveOption);

    if (pragma.match(sql).hasMatch()) return QStringLiteral("SELECT 0");
    QString s = quoteReserved(sql);
    s.replace(orIgnore, QStringLiteral("INSERT IGNORE INTO"));
    s.replace(orReplace, QStringLiteral("REPLACE INTO"));
    if (doNothing.match(s).hasMatch()) {
        s.replace(doNothing, QString());
        s.replace(QRegularExpression(QStringLiteral("\\bINSERT\\s+INTO\\b"), QRegularExpression::CaseInsensitiveOption), QStringLiteral("INSERT IGNORE INTO"));
    }
    if (onConflict.match(s).hasMatch()) {
        s.replace(onConflict, QStringLiteral(" ON DUPLICATE KEY UPDATE "));
        s.replace(excluded, QStringLiteral("VALUES(\\1)"));
    }
    s.replace(castInt, QStringLiteral("AS SIGNED)"));
    static const QRegularExpression unixEpoch(QStringLiteral("\\bunixepoch\\s*\\(\\s*\\)"), QRegularExpression::CaseInsensitiveOption);
    s.replace(unixEpoch, QStringLiteral("UNIX_TIMESTAMP()"));
    s = fixMinMax(s);
    return s;
}

} // namespace dialect

static bool isWrite(const QString &sql)
{
    const QString s = sql.trimmed().left(8).toUpper();
    return s.startsWith(QLatin1String("INSERT")) || s.startsWith(QLatin1String("UPDATE")) || s.startsWith(QLatin1String("DELETE")) ||
           s.startsWith(QLatin1String("REPLACE"));
}

// A számláló növelése a függvényen belül érhető el (a névtér tagja), ezért a QSqlQuery-től függetlenül itt.
namespace dialect {
void noteWrite(const QString &sql);
}

bool DbQuery::prepare(const QString &sql)
{
    sql_ = sql;
    binds_.clear();
    named_ = false;
    prepared_ = false;
    deferred_ = false;
    // Kapcsolat nélkül (vagy csak olvasó módban egy írás): a meghajtót nem hívjuk (a hálózatra várna). Az előkészítés a
    // futtatáskor történik, ha addigra visszajött a kapcsolat.
    if (dialect::isServer() && (dialect::offline() || (dialect::readOnly() && isWrite(sql)))) {
        clear();
        deferred_ = true;
        return true;
    }
    prepared_ = QSqlQuery::prepare(dialect::translate(sql));
    return prepared_;
}

// A diagnosztika méri a lekérdezések idejét (a lassúakat naplózza), és osztályozza a zárolási hibákat.
bool DbQuery::exec(const QString &sql)
{
    QElapsedTimer t;
    t.start();
    const bool ok = execText(sql);
    timed(t.elapsed(), ok, sql);
    return ok;
}

bool DbQuery::exec()
{
    QElapsedTimer t;
    t.start();
    const bool ok = execPrepared();
    timed(t.elapsed(), ok, sql_.isEmpty() ? lastQuery() : sql_);
    return ok;
}

void DbQuery::timed(qint64 ms, bool ok, const QString &sql)
{
    diag::sqlTimed(sql, ms);
    if (!ok) {
        const QSqlError e = lastError();
        if (e.isValid()) diag::sqlFailed(sql, e.nativeErrorCode(), e.databaseText());
    }
}

bool DbQuery::execText(const QString &sql)
{
    if (!dialect::isServer()) {
        // Helyi adatbázis: a hangtár-gyorsítótárhoz itt is számoljuk a hangtárat érintő írásokat.
        const bool ok = QSqlQuery::exec(sql);
        if (ok && isWrite(sql)) dialect::noteWrite(sql);
        return ok;
    }
    const bool w = isWrite(sql);
    if (w && dialect::readOnly()) return false;
    if (dialect::offline()) {
        if (w && dialect::queueable(sql)) {
            dialect::enqueue(sql, {});
            return true;
        }
        return false;
    }
    const bool ok = QSqlQuery::exec(dialect::translate(sql));
    if (!ok && dialect::connectionLost(lastError())) {
        dialect::g_lost = true;
        dialect::setOffline(true);
        if (w && dialect::queueable(sql)) {
            dialect::enqueue(sql, {});
            return true;
        }
    }
    if (ok && w) dialect::noteWrite(sql);
    return ok;
}

bool DbQuery::execPrepared()
{
    if (!dialect::isServer()) {
        binds_.clear();
        const bool ok = QSqlQuery::exec();
        if (ok) {
            const QString q = sql_.isEmpty() ? lastQuery() : sql_;
            if (isWrite(q)) dialect::noteWrite(q);
        }
        return ok;
    }
    const bool w = isWrite(sql_.isEmpty() ? lastQuery() : sql_);
    if (w && dialect::readOnly()) return false;
    if (dialect::offline()) {
        if (w && !named_ && (prepared_ || deferred_) && dialect::queueable(sql_)) {
            dialect::enqueue(sql_, binds_);
            binds_.clear();
            return true;
        }
        return false;
    }
    if (deferred_) {
        // Kapcsolat nélkül előkészítve, de azóta visszajött: most készül elő, a megadott értékekkel.
        if (named_) return false;
        deferred_ = false;
        prepared_ = QSqlQuery::prepare(dialect::translate(sql_));
        if (!prepared_) return false;
        for (const QVariant &v : std::as_const(binds_)) QSqlQuery::addBindValue(v);
    }
    if (!prepared_) return false;     // valódi SQL-hiba az előkészítésnél: nem kerül sorba (a hívó látja a hibát)
    const bool ok = QSqlQuery::exec();
    if (!ok && dialect::connectionLost(lastError())) {
        dialect::g_lost = true;
        dialect::setOffline(true);
        if (w && !named_ && dialect::queueable(sql_)) {
            dialect::enqueue(sql_, binds_);
            binds_.clear();
            return true;
        }
    }
    binds_.clear();
    if (ok && w) dialect::noteWrite(sql_.isEmpty() ? lastQuery() : sql_);
    return ok;
}
