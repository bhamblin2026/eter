// Külső szerver mód: háttérfigyelő a saját kapcsolatán (a felület és az adás sosem vár rá).
//
// Két másodpercenként:
//   - elérhető-e a szerver (és mennyi idő alatt válaszol);
//   - történt-e külső változás a hangtárban vagy az ütemezésben (más gép, saját szkript): a változásnapló új sorai, amelyeket
//     nem ez a gép írt; ha a szerver nem engedi a triggereket, a táblák ellenőrzőösszege (10 mp-enként);
//   - az író gép zárja: íróként a jelzés frissítése (ha közben egy másik gép átvette, jelzi); olvasóként az író adatai.
#pragma once

#include "db/ServerSync.h"

#include <QObject>
#include <QStringList>
#include <QThread>

class ServerMonitorWorker;

class ServerMonitor : public QObject {
    Q_OBJECT
public:
    struct Status {
        bool ok = false;
        qint64 ms = 0;
        QString error;
    };
    ServerMonitor(const sqlsrv::Config &cfg, const QString &tracking, bool writer, QObject *parent = nullptr);
    ~ServerMonitor() override;
    void setWriter(bool writer);           // a szál következő körében érvényes
    void pokeNow();                        // azonnali kör (például újrakapcsolódás után)
    int intervalMs() const;

signals:
    void status(bool ok, qint64 ms, const QString &error);
    // A hangtárnál a változott elemek is (allItems: túl sok, vagy nem ismert: teljes újratöltés kell).
    void externalChanges(const QStringList &tables, const QList<int> &itemIds, bool allItems);
    void writerLost(const QString &byName);
    void writerSeen(const QString &id, const QString &name, qint64 ageSec);

private:
    QThread thread_;
    ServerMonitorWorker *worker_ = nullptr;
};
