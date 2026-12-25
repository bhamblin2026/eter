// Felhasználónkénti és állomásonkénti munkaterek.
//
// A felület beállításai (lapok, panelek, színek, oszlopok, betűk, gyorsbillentyűk) a gépen, a QSettings-ben élnek; a
// munkatér ezek egy részének pillanatképe az adatbázisban. Betöltéskor a pillanatkép a QSettings-be kerül, és a főablak
// újraindítás nélkül átveszi (MainWindow::applyWorkspaceLive). Az adást nem érinti.
//
// Az adatbázis settings táblájában (sémaváltozás nélkül):
//   ws_index         be van-e kapcsolva, beállításcsoportonként ki dönt (felhasználó vagy állomás), a felhasználók és munkatereik
//   ws_data_<azon.>  egy munkatér értékei (tömörítve); az állomásé: ws_data_station
//   ws_machine_<gép> ki használja a gépet
// Külső szerveren a csak olvasó gépek is írhatják ezeket (az adás adatait nem érintik), minden kulcs külön sor.
//
// Amíg egy gépen senki nem választott felhasználót vagy az állomás munkaterét, a gép felülete nem változik. Az első
// betöltés előtti felület a gépen megmarad, és visszaállítható.
#pragma once

#include <functional>
#include <QJsonObject>
#include <QObject>
#include <QStringList>
#include <QVector>

class Database;

class Workspaces : public QObject {
    Q_OBJECT
public:
    struct Space {
        QString id, name;
    };
    struct User {
        QString id, name, initials, color, pin, start;    // pin: a kivonata; start: a kezdő munkatér
        QVector<Space> spaces;
        const Space *space(const QString &sid) const;
    };
    struct Index {
        bool enabled = false;
        QStringList stationGroups;       // amelyeket az állomás dönt el
        QVector<User> users;
        User *user(const QString &uid);
        const User *user(const QString &uid) const { return const_cast<Index *>(this)->user(uid); }
    };
    struct Machine {
        QString id, name, user, start;
        qint64 at = 0;
    };

    static Workspaces &instance();
    void init(Database *db) { db_ = db; }

    // Beállításcsoportok (az állomás lapján ebben a sorrendben).
    static QStringList groups();
    static QString groupName(const QString &group);
    static QString groupOfKey(const QString &key);
    static QString initialsOf(const QString &name);
    static QStringList palette();

    Index index(bool fresh = false);
    // Friss index beolvasása, módosítása, mentése (a másik gép közbeni változtatása megmarad).
    bool change(const std::function<void(Index &)> &fn, QString *err);

    // Ezen a gépen: a betöltött felhasználó (üres: nincs) és munkatér; stationActive: az állomás munkatere van betöltve.
    bool enabled() { return index().enabled; }
    QString userId() const;
    QString spaceId() const;
    bool stationActive() const;
    bool adopted() const { return stationActive() || !userId().isEmpty(); }
    QString startMode() const;                            // last | ask | station (gépenként)
    void setStartMode(const QString &m);

    QJsonObject capture(const QStringList &groups) const;                // a gép mostani beállításaiból
    bool save(const QString &sid, const QJsonObject &values, QString *err);   // munkatér mentése (sid: „station” is lehet)
    QJsonObject load(const QString &sid, bool *ok = nullptr, QString *err = nullptr);
    bool mergeStation(const QStringList &groups, QString *err);           // az állomáséba ezek a csoportok a mostani felületből
    void removeSpace(const QString &sid);
    // Betöltés a QSettings-be. uid üres: az állomás munkatere. A főablaknak utána applyWorkspaceLive() kell.
    bool activate(const QString &uid, const QString &sid, QString *err);
    void setActive(const QString &uid, const QString &sid);              // csak a jelölés (a felület már az övé)
    bool applyGroups(const QString &sid, const QStringList &groups, QString *err);
    // Induláskor, a főablak előtt: ha a munkatér egy másik gépen közben megváltozott (és itt nincs mentetlen módosítás),
    // vagy ez a gép mindig az állomás munkaterével indul, a betöltés. Igaz, ha a beállítások változtak.
    bool prepareStartup();

    // Módosult-e a betöltés óta (a panelek pontos méretét a főablak figyeli, setDockModified).
    void rebaseGroups(const QStringList &groups);         // csak ezeknél (az állomás közös beállításai)
    void rebase();                                        // mostantól ez a mentett állapot
    QStringList modifiedGroups() const;
    bool modified(bool withStation = false);
    void setDockModified(bool on);

    bool hasLocalBackup() const;
    bool restoreLocal();                                  // a gép felülete az első betöltés előttről

    QVector<Machine> machines();
    void announce(bool leaving = false);

    // Fájlba és fájlból (a beolvasott értékek közül csak a munkatérhez tartozók maradnak meg).
    bool exportSpace(const QString &sid, const QString &name, const QString &path, QString *err);
    QJsonObject importFile(const QString &path, QString *name, QString *err);

    static QString newId();

signals:
    void changed();                                       // az index vagy a betöltött munkatér

private:
    Workspaces() = default;
    void write(const QJsonObject &values, const QStringList &groups);
    QStringList userGroups();
    Database *db_ = nullptr;
};
