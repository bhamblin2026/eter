#include "db/ServerMonitor.h"

#include "db/Database.h"

#include <QDateTime>
#include <QElapsedTimer>
#include <QHash>
#include <QSet>
#include <QSqlDatabase>
#include <QSqlError>
#include <QSqlQuery>
#include <QTimer>
#include <QUuid>
#include <QVariant>

#include <atomic>

class ServerMonitorWorker : public QObject {
    Q_OBJECT
public:
    sqlsrv::Config cfg;
    QString tracking;
    std::atomic<bool> writer{true};
    QString conn = QStringLiteral("eter_monitor_") + QUuid::createUuid().toString(QUuid::Id128);
    bool open = false;
    qint64 lastId = -1;
    int round = 0;
    QHash<QString, qint64> sums;
    bool lostReported = false;
    QTimer *timer = nullptr;
    // A változásnapló „lyukai”: azok a sorszámok, amelyek a beolvasáskor még nem látszottak (egy másik kapcsolat tranzakciója
    // még nem zárult le, például egy Python-szkripté). A tranzakció lezárultával ezek a sorok kisebb sorszámmal jelennek meg,
    // mint amit a figyelő már látott, ezért külön figyeli őket (legfeljebb holeSec másodpercig; a visszagörgetett tranzakció
    // lyuka sosem telik be).
    struct Hole {
        qint64 a, b;
        qint64 since;
    };
    QVector<Hole> holes;
    qint64 holeSec = qEnvironmentVariableIsSet("ETER_HOLE_SEC") ? qEnvironmentVariableIntValue("ETER_HOLE_SEC") : 900;
    static constexpr int kMaxIds = 20000;
    static constexpr int kMaxHoles = 200;

    struct Found {
        QStringList tables;
        QSet<int> ids;
        bool all = false;
        void add(const QString &tbl, const QVariant &rowId)
        {
            if (!tables.contains(tbl)) tables << tbl;
            if (!all && !rowId.isNull()) {
                ids.insert(rowId.toInt());
                if (ids.size() > kMaxIds) {
                    all = true;
                    ids.clear();
                }
            }
        }
    };

    // A (from, to] tartomány hiányzó sorszámai lyukként.
    void addHoles(QSqlDatabase &db, qint64 from, qint64 to)
    {
        QSqlQuery c(db);
        c.prepare(QStringLiteral("SELECT COUNT(*) FROM change_log WHERE id > ? AND id <= ?"));
        c.addBindValue(from);
        c.addBindValue(to);
        if (!c.exec() || !c.next() || c.value(0).toLongLong() >= to - from) return;
        QSqlQuery ids(db);
        ids.setForwardOnly(true);
        ids.prepare(QStringLiteral("SELECT id FROM change_log WHERE id > ? AND id <= ? ORDER BY id"));
        ids.addBindValue(from);
        ids.addBindValue(to);
        if (!ids.exec()) return;
        const qint64 now = QDateTime::currentSecsSinceEpoch();
        qint64 expect = from + 1;
        while (ids.next()) {
            const qint64 id = ids.value(0).toLongLong();
            if (id > expect) holes.push_back({expect, id - 1, now});
            expect = id + 1;
        }
        if (expect <= to) holes.push_back({expect, to, now});
        // Sok kis lyuk: a szomszédosak összevonva (a közöttük lévő, már feldolgozott sorok legfeljebb még egyszer jönnek).
        while (holes.size() > kMaxHoles) {
            int best = 0;
            for (int i = 1; i + 1 < holes.size(); ++i)
                if (holes[i + 1].a - holes[i].b < holes[best + 1].a - holes[best].b) best = i;
            holes[best].b = holes[best + 1].b;
            holes[best].since = qMin(holes[best].since, holes[best + 1].since);
            holes.remove(best + 1);
        }
    }

    // Időközben lezárult tranzakciók sorai a lyukakban.
    void scanHoles(QSqlDatabase &db, const QString &me, Found &f)
    {
        const qint64 now = QDateTime::currentSecsSinceEpoch();
        holes.erase(std::remove_if(holes.begin(), holes.end(), [&](const Hole &h) { return now - h.since > holeSec; }), holes.end());
        if (holes.isEmpty()) return;
        QStringList cond;
        for (const Hole &h : std::as_const(holes)) cond << QStringLiteral("(id BETWEEN %1 AND %2)").arg(h.a).arg(h.b);
        QSqlQuery q(db);
        q.setForwardOnly(true);
        if (!q.exec(QStringLiteral("SELECT id, tbl, row_id, origin FROM change_log WHERE ") + cond.join(QStringLiteral(" OR "))
                    + QStringLiteral(" ORDER BY id")))
            return;
        QVector<qint64> filled;
        while (q.next()) {
            filled << q.value(0).toLongLong();
            if (q.value(3).toString() != me) f.add(q.value(1).toString(), q.value(2));
        }
        if (filled.isEmpty()) return;
        // A betelt sorszámok kikerülnek a lyukakból (a lyuk szétválik).
        QVector<Hole> next;
        int k = 0;
        for (const Hole &h : std::as_const(holes)) {
            qint64 start = h.a;
            while (k < filled.size() && filled[k] < h.a) ++k;
            while (k < filled.size() && filled[k] <= h.b) {
                if (filled[k] > start) next.push_back({start, filled[k] - 1, h.since});
                start = filled[k] + 1;
                ++k;
            }
            if (start <= h.b) next.push_back({start, h.b, h.since});
        }
        holes = next;
    }

    // ---- Trigger nélküli mód ----
    // A kis táblák: ellenőrzőösszeg. A két nagy tábla (items, item_categories): a szerver által frissített eter_mod időbélyeg
    // szerint a változott sorok (visszatekintéssel, így a később lezáruló tranzakciók sorai is meglesznek), a törlés a
    // sorok számából látszik. Ha az oszlop nincs meg, ezekre is ellenőrzőösszeg (és teljes újratöltés).
    int modCols = -1;                       // -1: még nem néztük; 0: nincs; 1: van
    QHash<QString, qint64> counts;
    QHash<QString, QHash<int, QString>> modSeen;   // tábla → elem → eter_mod (a visszatekintési ablakban)
    qint64 lookbackSec = qEnvironmentVariableIsSet("ETER_MOD_LOOKBACK") ? qEnvironmentVariableIntValue("ETER_MOD_LOOKBACK") : 300;

    void scanWithoutTriggers(QSqlDatabase &db)
    {
        QSqlQuery q(db);
        if (modCols < 0) {
            modCols = q.exec(QStringLiteral("SELECT COUNT(*) FROM information_schema.columns WHERE table_schema = DATABASE() "
                                            "AND table_name IN ('items', 'item_categories') AND column_name = 'eter_mod'"))
                              && q.next() && q.value(0).toInt() == 2
                          ? 1
                          : 0;
        }
        QStringList small;
        for (const QString &t : Database::watchedTables())
            if (modCols == 0 || (t != QLatin1String("items") && t != QLatin1String("item_categories"))) small << t;
        Found f;
        const bool first = sums.isEmpty();
        if (q.exec(QStringLiteral("CHECKSUM TABLE ") + small.join(QStringLiteral(", ")))) {
            while (q.next()) {
                const QString name = q.value(0).toString().section(QLatin1Char('.'), -1);
                const qint64 v = q.value(1).toLongLong();
                if (!first && sums.value(name, -1) != v) {
                    f.tables << name;
                    if (name == QLatin1String("items") || name == QLatin1String("item_categories")) f.all = true;
                }
                sums.insert(name, v);
            }
        }
        if (modCols == 1) {
            for (const QString &t : {QStringLiteral("items"), QStringLiteral("item_categories")}) {
                const QString idCol = t == QLatin1String("items") ? QStringLiteral("id") : QStringLiteral("item_id");
                QSqlQuery m(db);
                m.setForwardOnly(true);
                if (!m.exec(QStringLiteral("SELECT %1, CAST(eter_mod AS CHAR) FROM %2 WHERE eter_mod > NOW(6) - INTERVAL %3 SECOND")
                                .arg(idCol, t)
                                .arg(lookbackSec)))
                    continue;
                QHash<int, QString> &seen = modSeen[t];
                QHash<int, QString> now;
                bool changed = false;
                while (m.next()) {
                    const int id = m.value(0).toInt();
                    const QString mod = m.value(1).toString();
                    // item_categories: egy elemnek több sora van; a legnagyobb időbélyeg számít.
                    if (now.value(id) >= mod) continue;
                    now.insert(id, mod);
                }
                if (!first)
                    for (auto it = now.constBegin(); it != now.constEnd(); ++it)
                        if (seen.value(it.key()) != it.value()) {
                            f.add(t, it.key());
                            changed = true;
                        }
                seen = now;
                // Törlés: kevesebb sor, mint legutóbb.
                if (q.exec(QStringLiteral("SELECT COUNT(*) FROM %1").arg(t)) && q.next()) {
                    const qint64 c = q.value(0).toLongLong();
                    if (!first && counts.contains(t) && c < counts.value(t)) {
                        if (!f.tables.contains(t)) f.tables << t;
                        f.all = true;
                        f.ids.clear();
                    }
                    counts.insert(t, c);
                }
                (void)changed;
            }
        }
        if (!f.tables.isEmpty()) emit externalChanges(f.tables, f.all ? QList<int>() : QList<int>(f.ids.begin(), f.ids.end()), f.all);
    }

    void scanChangeLog(QSqlDatabase &db, const QString &me)
    {
        QSqlQuery q(db);
        if (!q.exec(QStringLiteral("SELECT COALESCE(MAX(id), 0) FROM change_log")) || !q.next()) return;
        const qint64 maxId = q.value(0).toLongLong();
        if (lastId < 0) {
            lastId = maxId;
            return;
        }
        if (maxId < lastId) {       // a naplót kiürítették (költözés)
            lastId = maxId;
            holes.clear();
            return;
        }
        Found f;
        scanHoles(db, me, f);
        if (maxId > lastId) {
            QSqlQuery c(db);
            c.setForwardOnly(true);
            c.prepare(QStringLiteral("SELECT DISTINCT tbl, row_id FROM change_log WHERE id > ? AND id <= ? AND origin <> ? LIMIT %1").arg(kMaxIds + 1));
            c.addBindValue(lastId);
            c.addBindValue(maxId);
            c.addBindValue(me);
            if (!c.exec()) return;
            int n = 0;
            while (c.next()) {
                ++n;
                f.add(c.value(0).toString(), c.value(1));
            }
            if (n > kMaxIds) {
                f.all = true;
                f.ids.clear();
                // A táblák listája hiányos lehet: a többi tábla neve külön.
                QSqlQuery t2(db);
                t2.prepare(QStringLiteral("SELECT DISTINCT tbl FROM change_log WHERE id > ? AND id <= ? AND origin <> ?"));
                t2.addBindValue(lastId);
                t2.addBindValue(maxId);
                t2.addBindValue(me);
                if (t2.exec())
                    while (t2.next())
                        if (!f.tables.contains(t2.value(0).toString())) f.tables << t2.value(0).toString();
            }
            addHoles(db, lastId, maxId);
            lastId = maxId;
        }
        if (!f.tables.isEmpty()) emit externalChanges(f.tables, f.all ? QList<int>() : QList<int>(f.ids.begin(), f.ids.end()), f.all);
    }
    int interval = qEnvironmentVariableIsSet("ETER_MONITOR_MS") ? qEnvironmentVariableIntValue("ETER_MONITOR_MS") : 2000;

    void start()
    {
        timer = new QTimer(this);
        timer->setInterval(interval);
        connect(timer, &QTimer::timeout, this, &ServerMonitorWorker::tick);
        timer->start();
        QTimer::singleShot(0, this, &ServerMonitorWorker::tick);
    }
    void stop()
    {
        if (timer) timer->stop();
        if (QSqlDatabase::contains(conn)) {
            {
                QSqlDatabase d = QSqlDatabase::database(conn, false);
                d.close();
            }
            QSqlDatabase::removeDatabase(conn);
        }
    }
    void closeConn()
    {
        open = false;
        QSqlDatabase d = QSqlDatabase::database(conn, false);
        if (d.isOpen()) d.close();
    }

    void tick()
    {
        QElapsedTimer t;
        t.start();
        if (!open) {
            const QString e = sqlsrv::openServer(cfg, conn, true, 3);
            if (!e.isEmpty()) {
                emit status(false, 0, e);
                return;
            }
            open = true;
        }
        QSqlDatabase db = QSqlDatabase::database(conn, false);
        QSqlQuery q(db);
        if (!q.exec(QStringLiteral("SELECT 1")) || !q.next()) {
            const QString e = q.lastError().text();
            closeConn();
            emit status(false, 0, e);
            return;
        }
        const qint64 ms = t.elapsed();
        emit status(true, ms, QString());
        const QString me = sqlsrv::clientId();

        // Külső változások
        if (tracking == QLatin1String("triggers")) {
            scanChangeLog(db, me);
        } else if (round % 5 == 0) {       // trigger nélkül: 10 mp-enként
            scanWithoutTriggers(db);
        }

        // Az író gép zárja
        if (writer) {
            QSqlQuery w(db);
            w.prepare(QStringLiteral("UPDATE writer_lock SET heartbeat = UNIX_TIMESTAMP() WHERE id = 1 AND client_id = ?"));
            w.addBindValue(me);
            if (w.exec() && w.numRowsAffected() == 0 && !lostReported) {
                QString by;
                if (q.exec(QStringLiteral("SELECT client_name FROM writer_lock WHERE id = 1")) && q.next()) by = q.value(0).toString();
                lostReported = true;
                emit writerLost(by);
            }
            // A változásnapló takarítása (óránként; a napnál régebbi sorok).
            if (round % 1800 == 0) q.exec(QStringLiteral("DELETE FROM change_log WHERE at < NOW() - INTERVAL 1 DAY"));
        } else if (q.exec(QStringLiteral("SELECT client_id, client_name, UNIX_TIMESTAMP() - heartbeat FROM writer_lock WHERE id = 1")) && q.next()) {
            emit writerSeen(q.value(0).toString(), q.value(1).toString(), q.value(2).toLongLong());
        }
        ++round;
    }

signals:
    void status(bool ok, qint64 ms, const QString &error);
    void externalChanges(const QStringList &tables, const QList<int> &itemIds, bool allItems);
    void writerLost(const QString &byName);
    void writerSeen(const QString &id, const QString &name, qint64 ageSec);
};

ServerMonitor::ServerMonitor(const sqlsrv::Config &cfg, const QString &tracking, bool writer, QObject *parent) : QObject(parent)
{
    sqlsrv::prepareTls(cfg);
    worker_ = new ServerMonitorWorker;
    worker_->cfg = cfg;
    worker_->tracking = tracking;
    worker_->writer = writer;
    worker_->moveToThread(&thread_);
    connect(worker_, &ServerMonitorWorker::status, this, &ServerMonitor::status);
    connect(worker_, &ServerMonitorWorker::externalChanges, this, &ServerMonitor::externalChanges);
    connect(worker_, &ServerMonitorWorker::writerLost, this, &ServerMonitor::writerLost);
    connect(worker_, &ServerMonitorWorker::writerSeen, this, &ServerMonitor::writerSeen);
    connect(&thread_, &QThread::finished, worker_, &QObject::deleteLater);
    thread_.setObjectName(QStringLiteral("eter-dbmonitor"));
    thread_.start();
    QMetaObject::invokeMethod(worker_, [w = worker_] { w->start(); }, Qt::QueuedConnection);
}

ServerMonitor::~ServerMonitor()
{
    QMetaObject::invokeMethod(worker_, [w = worker_] { w->stop(); }, Qt::BlockingQueuedConnection);
    thread_.quit();
    thread_.wait(5000);
}

void ServerMonitor::setWriter(bool writer)
{
    worker_->writer = writer;
    QMetaObject::invokeMethod(worker_, [w = worker_] { w->lostReported = false; }, Qt::QueuedConnection);
}

void ServerMonitor::pokeNow()
{
    QMetaObject::invokeMethod(worker_, [w = worker_] { w->tick(); }, Qt::QueuedConnection);
}

int ServerMonitor::intervalMs() const { return worker_->interval; }

#include "ServerMonitor.moc"
