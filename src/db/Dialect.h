// SQL-nyelvjárás: az Éter lekérdezéseit SQLite-ra írtuk; „külső szerver” módban (MariaDB/MySQL) a DbQuery az utasítást
// futtatás előtt átírja. SQLite módban a szöveg változatlanul fut (nincs átírás, nincs költség).
#pragma once
#include <QSqlQuery>
#include <QString>
#include <QVariant>

namespace dialect {

enum class Backend { Sqlite, MySql };
Backend backend();
void setBackend(Backend b);
inline bool isServer() { return backend() == Backend::MySql; }

// Az SQLite-os utasítás MariaDB/MySQL megfelelője (SQLite módban: ugyanaz).
QString translate(const QString &sql);

// A saját írások száma (a hangtár-gyorsítótár érvénytelenítéséhez szerver módban, ahol nincs total_changes()).
qint64 writeCount();
qint64 itemWriteCount();        // ebből csak a hangtár, a kategóriák és az elem–kategória kapcsolatok írásai

// Szerver mód, kapcsolat nélkül: a lekérdezések a hálózat érintése nélkül hibával térnek vissza (a felület nem akad meg),
// az adásnapló írásai (play_log, ad_plays, „legutóbb adásban”, a playlistsor állapota) pedig sorba állnak, és a kapcsolat
// visszatértével sorrendben lefutnak. A sor fájlban is megmarad (összeomlás, újraindítás után is).
bool offline();
void setOffline(bool on);
bool takeConnectionLost();                  // egy lekérdezés megszakadt kapcsolatot jelzett (azóta: offline)
void setQueueFile(const QString &path);
int queuedWrites();
int replayQueue(QSqlDatabase db, QString *err);   // a lefutott írások száma; hibánál a maradék a sorban marad
// Csak olvasó mód (egy másik gép ír az adatbázisba): az írások csendben elmaradnak.
bool readOnly();
void setReadOnly(bool on);
// Az írások hibaüzenetei ilyenkor nem kellenek (a sáv jelzi az állapotot).
inline bool quiet() { return isServer() && (offline() || readOnly()); }

} // namespace dialect

// QSqlQuery, amely az utasítást átírja a használt adatbázis nyelvjárására. Az Éter minden saját lekérdezése ezt használja.
class DbQuery : public QSqlQuery {
public:
    DbQuery() : QSqlQuery() {}
    explicit DbQuery(QSqlDatabase db) : QSqlQuery(db) {}
    explicit DbQuery(const QString &sql) : QSqlQuery()
    {
        if (!sql.isEmpty()) exec(sql);
    }
    DbQuery(const QString &sql, QSqlDatabase db) : QSqlQuery(db)
    {
        if (!sql.isEmpty()) exec(sql);
    }
    bool prepare(const QString &sql);
    void addBindValue(const QVariant &v, QSql::ParamType t = QSql::In)
    {
        binds_.append(v);
        QSqlQuery::addBindValue(v, t);
    }
    void bindValue(const QString &placeholder, const QVariant &v, QSql::ParamType t = QSql::In)
    {
        named_ = true;
        QSqlQuery::bindValue(placeholder, v, t);
    }
    void bindValue(int pos, const QVariant &v, QSql::ParamType t = QSql::In)
    {
        if (binds_.size() <= pos) binds_.resize(pos + 1);
        binds_[pos] = v;
        QSqlQuery::bindValue(pos, v, t);
    }
    bool exec(const QString &sql);
    bool exec();
private:
    bool execText(const QString &sql);
    bool execPrepared();
    void timed(qint64 ms, bool ok, const QString &sql);
public:

private:
    QString sql_;               // az utolsó prepare() szövege (SQLite-alakban)
    QVariantList binds_;
    bool named_ = false;
    bool prepared_ = false;     // a meghajtó előkészítette (kapcsolat nélkül nem)
    bool deferred_ = false;     // kapcsolat nélkül (vagy csak olvasó módban) készült: a futtatáskor készül elő
};
