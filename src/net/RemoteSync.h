// A távoli szerkesztő adatbázisa: a playout kijelölt tábláinak másolata, amely mindkét irányban követi a változásokat.
//
// Egység: egy tábla egy kulcsához tartozó sorok (az elemeknél egy sor, a többi kategóriánál és a kampány reklámjainál a csoport
// minden sora). A változás mindig a sorok pillanatnyi tartalma, nem a művelet: kétszer átvenni ártalmatlan.
//
//   szerkesztő → playout  op "copy"                          a teljes másolat kérése
//   playout → szerkesztő  {"t":"table", "name", "cols", "rows"} … {"t":"copied", "settings", "missing"}
//   playout → szerkesztő  {"t":"db", "changes":[{"tbl","k","cols","rows"}], "settings", "missing"}
//   szerkesztő → playout  op "db" {"uid", "changes":[{"tbl","k","new"|"set"+"base"|"cols"+"rows"+"baseRows", "force"}]}
//   playout → szerkesztő  ack {"results":[{"tbl","k","st":"ok|conflict|error","id","error","cols","rows"}]}
#pragma once
#include <utility>
#include <QHash>
#include <QJsonArray>
#include <QJsonObject>
#include <QObject>
#include <QPointer>
#include <QSet>
#include <QSqlDatabase>
#include <QStringList>
#include <QVariant>
#include <QVector>
#include <functional>

class Database;
class QTimer;
namespace remote { class Client; class Connection; }

namespace remsync {

struct Table {
    QString name, key;                 // a csoportosító kulcs oszlopa
    bool single;                       // a kulcs egy sort jelöl (azonosító)
    QString perm;                      // ez a jog kell a módosításhoz; üres: a szerkesztőből nem módosítható
    bool deletable = false;            // a sor a szerkesztőből törölhető (különben a törlés külön kérés)
    bool ownIds = false;               // csoport, amelynek a soraiban saját azonosító van
    QStringList merge = {};            // csoport: ezek az oszlopok jelölnek egy sort, és a módosítás soronként olvad össze
};
// A tábla módosításához elég jog(ok): a kampány reklámjait a Produkcióból és a Reklám lapról is össze lehet állítani.
bool tableAllowed(const Table &t, const QStringList &perms);
// Az ütközése a sávban vár (nem külön kérdésben): a Napló és a Reklám táblái.
bool barConflict(const QString &table);
// Miről szól egy sor vagy csoport, emberi nyelven („Óraséma: Reggel”); a rows a sor tartalma, ha már nincs meg.
QString titleFor(Database *db, const QString &table, qint64 key, const QJsonArray &rows, const QStringList &cols);
QString fieldLabel(const QString &column);          // az oszlop neve a felületen (üres: nincs rá szó)
const QVector<Table> &tables();        // hivatkozási sorrendben
QString reference(const QString &column);   // melyik táblára mutat az oszlop (üres: egyikre sem)
// A szerkesztőben felvett ütemezési sorok ettől kapnak ideiglenes azonosítót; a playout mindig sajátot ad helyette.
constexpr qint64 kLocalIds = 1000000000;
const Table *table(const QString &name);
const QSet<QString> &mixColumns();     // az elem oszlopai, amelyekhez a „mix” jog is elég
QStringList settingKeys(Database *db); // a szerkesztőnek átadott beállítások (jelszó, kulcs nincs köztük)
QString settingRight(const QString &key);   // ez a jog kell az átállításához a szerkesztőből (üres: onnan nem állítható)

// ---- A playout oldala
class Source : public QObject {
    Q_OBJECT
public:
    explicit Source(Database *db, QObject *parent = nullptr);
    ~Source() override;
    void setActive(bool on);                                     // van-e szerkesztő: csak ekkor figyeli a változásokat
    void setMissing(std::function<QSet<int>()> f) { missing_ = std::move(f); }
    void setUploadFolder(std::function<QString()> f) { uploadFolder_ = std::move(f); }
    void copyTo(remote::Connection *c);
    void noteExternal(const QStringList &tables, const QList<int> &itemIds, bool allItems);   // más írta az adatbázist
    void pollSoon();
    // A szerkesztő módosításai. A results a válasz; items: a módosított elemek; newAudio: amelyek új hangot kaptak.
    // Nem üres visszatérés: most egyáltalán nem írható az adatbázis (a szerkesztő később újra küldi).
    // Mit módosított egy köteg (a módosítások naplójához).
    struct Note { QString right, title, what; bool fresh = false; };
    QVector<Note> takeNotes() { return std::exchange(notes_, {}); }
    QString apply(const QJsonObject &m, const QStringList &perms, QJsonArray *results, QVector<int> *items, QVector<int> *newAudio);
    QJsonObject change(const QString &table, qint64 key);        // egy kulcs mostani sorai

signals:
    void changed(const QJsonObject &msg);                        // ezt minden szerkesztőnek

private:
    void poll();
    void copyStep();
    bool installTriggers();
    void removeTriggers();
    QJsonObject applyOne(const QJsonObject &c, const QStringList &perms, QHash<QString, QHash<qint64, qint64>> &map,
                         QVector<int> *items, QVector<int> *newAudio, QSet<QString> *touched);
    QJsonArray rowsOf(const Table &t, qint64 key, bool *ok = nullptr);
    void sendKeys(const QHash<QString, QSet<qint64>> &keys);
    QJsonObject settings() const;
    QJsonArray missingNow() const;

    Database *db_;
    QTimer *timer_, *copyTimer_;
    bool active_ = false, triggers_ = false;
    qint64 logSeen_ = 0;
    QString modSeen_;
    QSet<qint64> knownItems_;                                    // trigger nélküli szerver: a törlés felismeréséhez
    qint64 writesSeen_ = -1;
    QHash<QString, QSet<qint64>> dirty_;
    QJsonObject lastSettings_;
    QVector<Note> notes_;
    bool smallDue_ = false;                                      // a kaszkádolt törlést a szerver változásnaplója nem jelzi
    QHash<QString, QByteArray> lastFull_;                        // kis táblák: a legutóbb egészben elküldött tartalom
    QJsonArray lastMissing_;
    qint64 lastSlow_ = 0;
    std::function<QSet<int>()> missing_;
    std::function<QString()> uploadFolder_;
    struct Copy { QPointer<remote::Connection> c; int table = 0; qint64 last = 0; bool first = true; };
    QVector<Copy> copies_;
    QHash<QString, QJsonArray> recent_;                          // az utolsó kötegek válasza (megszakadt kapcsolat után újra jöhet)
    QStringList recentOrder_;
};

// ---- A szerkesztő oldala
class Mirror : public QObject {
    Q_OBJECT
public:
    struct Field { QString column; QVariant mine, theirs; };
    // also: ugyanannak a dolognak a többi táblája (az óraséma sorai, beszórása): egy kérdés, egy döntés.
    struct Conflict { QString table; qint64 key = 0; QString title; QVector<Field> fields; QVector<QPair<QString, qint64>> also; };

    Mirror(Database *db, remote::Client *client, QObject *parent = nullptr);
    bool prepare(QString *err);                                  // a változásokat figyelő triggerek
    void setPathMapper(std::function<QString(int id, const QString &remotePath)> f) { mapPath_ = std::move(f); }
    // Az új helyi hangfájl feltöltése; a done a playouton kapott útvonallal (üres: nem sikerült, és miért).
    void setUploader(std::function<void(const QString &local, const QString &title, std::function<void(const QString &path, const QString &err)> done)> f) { upload_ = std::move(f); }
    void online();                                               // belépés után: a másolat kérése (és ami vár, az elküldése)
    void offline();
    void onMessage(const QJsonObject &m);
    bool ready() const { return copied_; }                       // megvan (legalább egyszer) a másolat
    bool synced() const { return synced_; }                      // a mostani kapcsolaton is
    int pending();                                               // a még el nem küldött módosítások
    bool idle();                                                 // minden módosítás átment, és nincs függőben válasz
    void applyRows(const QJsonArray &changes, bool elsewhere = false);                   // a playout sorai a másolatba
    void setLocalPath(int id, const QString &path);              // az elem hangja ezen a gépen máshol van
    void resolve(const Conflict &c, bool mine);
    // Az ütköző sorok a két oldalon (összehasonlításhoz).
    struct Sides { QStringList mineCols, theirCols; QJsonArray mine, theirs; };
    Sides sides(const QString &table, qint64 key) const;                  // ütközés eldöntése
    void whenSynced(int itemId, std::function<void(int id)> f) { whenRowSynced(QStringLiteral("items"), itemId, std::move(f)); }
    // Ha a sor már a playouton is megvan: a végleges azonosítójával.
    void whenRowSynced(const QString &table, int id, std::function<void(int id)> f);
    QString remotePath(int id) const { return remotePath_.value(id); }
    const QSet<int> &missing() const { return missing_; }
    void flushSoon();

signals:
    void copied();
    void copyProgress(int rows);
    void applied();
    void pendingChanged(int n);
    void conflict(const remsync::Mirror::Conflict &c);
    void itemRenumbered(int before, int now);
    void rowRenumbered(const QString &table, int before, int now);   // az ütemezés táblái
    void programSettingsChanged();                              // köztük olyan, amelyik a Beállítások lapon van
    void settingsChanged();                                     // a playouton változtak a beállítások
    void changedElsewhere(const QSet<int> &itemIds);             // más módosította az elem szerkeszthető adatait
    void audioStored(int itemId, const QString &local, qint64 size, qint64 mtime);   // a feltöltött fájl a playouton ez az elem
    void refused(const QString &why);

private:
    struct Pending { QString tbl; qint64 k = 0; QJsonArray base, rows; };
    void sendCopyRequest();
    void finishCopy(const QJsonObject &m);
    void stage(const QJsonObject &m);
    void flush();
    void onAck(const QJsonObject &m);
    void guard(bool on);
    bool putRows(const Table &t, qint64 key, const QStringList &cols, const QJsonArray &rows, bool map);
    QJsonArray localRows(const Table &t, qint64 key) const;
    QVector<Pending> dirtyRows() const;
    void setDirty(const Table &t, qint64 key, const QJsonArray &base);
    void clearDirty(const QString &tbl, qint64 key);
    bool isDirty(const QString &tbl, qint64 key) const;
    void renumber(const Table &t, qint64 before, qint64 now);
    void clearName(const Table &t, qint64 key, const QStringList &cols, QJsonArray *rows);   // két azonos név: az itt felvett sor kap sorszámot
    void rereference(const QString &table, qint64 before, qint64 now);   // a rá mutató oszlopok, a várakozó módosításokban is
    void resolveOne(const QString &table, qint64 key, bool mine);
    void sendSettings();
    void afterWrite(const QSet<QString> &tables, const QSet<int> &itemIds, bool structural);
    void takeSettings(const QJsonObject &m);
    void countPending();
    const QStringList &cols(const QString &table) const { return const_cast<Mirror *>(this)->cols_[table]; }
    static QString keyText(const QString &tbl, qint64 k) { return tbl + QLatin1Char('/') + QString::number(k); }

    Database *db_;
    remote::Client *client_;
    QTimer *timer_;
    QHash<QString, QStringList> cols_;
    std::function<QString(int, const QString &)> mapPath_;
    std::function<void(const QString &, const QString &, std::function<void(const QString &, const QString &)>)> upload_;
    bool online_ = false, copied_ = false, synced_ = false, copying_ = false;
    int copyRows_ = 0, lastPending_ = 0;
    struct Batch { QString uid; QJsonArray changes; QHash<QString, QJsonArray> base; int op = 0; bool sent = false; } batch_;
    QHash<QString, QJsonObject> deferred_;                       // a playout sorai olyan kulcsra, amelyen itt módosítás vár
    QVector<QJsonObject> buffered_;                              // a másolás közben érkezett változások
    struct Held { QJsonArray base; QStringList cols; QJsonArray theirs; };
    QHash<QString, Held> conflicts_;
    QSet<QString> force_;
    QHash<int, QString> remotePath_;
    QHash<QString, QString> uploaded_;                           // helyi fájl → a playouton
    QHash<int, QString> sentAudio_;                              // elem → a most elküldött helyi fájl
    QString uploading_;
    QHash<QString, QVector<std::function<void(int)>>> waiting_;
    QHash<QString, QString> settings_;                           // itt átállított, még el nem küldött beállítások
    QJsonObject settingsSent_;
    QJsonObject lateAck_;                                        // nyitott párbeszéd alatt nem számozunk át sort
    QSet<QString> parked_;                                       // egy eldöntetlen ütközés soraira mutatnak: a döntésig várnak
    int settingsOp_ = 0;
    bool takingSettings_ = false;
    QSet<int> missing_;
};

} // namespace remsync
