// Indítóképernyő: a program indulása közben mutatja, melyik lépés tart, és mennyi ideig tartottak az eddigiek.
// A lépések végét az elog::startupMark() jelzi (ugyanazok a lépések, amelyek a hibanaplóba is bekerülnek).
#pragma once
#include "db/Database.h"

#include <QElapsedTimer>
#include <QWidget>

class Splash : public QWidget {
public:
    // Megjeleníti, vagy ha már látszik, nem tesz semmit (a főablak elkészültéig, utána magától bezárul). dbName: az adatbázis fájlneve a láblécben.
    static void start(const QString &dbName);
    static void finish();           // bezárás előbb (például hibaüzenet előtt)
    static void skipTo(const char *step);   // újbóli megjelenítés után: eddig a lépésig már kész
    static void pump();             // frissítés és életjel a blokkoló indulási lépések alatt

protected:
    void paintEvent(QPaintEvent *) override;

private:
    explicit Splash(const QString &dbName);
    static void onMark(const char *step);
    static void onMigration(const Database::MigrationProgress &m);
    void paintMigration(QPainter &p, const QRect &r);
    void mark(const char *step);

    QString dbName_;
    QElapsedTimer clock_;
    qint64 stepStart_ = 0;
    int current_ = 0;                 // a folyamatban lévő lépés
    qint64 took_[8] = {};             // a kész lépések ideje (ms)
    // Adatbázis-séma frissítése (az új verzió első indulásakor): amíg tart, a lépések helyén ez látszik.
    Database::MigrationProgress mig_;
    bool migrating_ = false;
    qint64 migStart_ = 0, migTook_ = 0, stageStart_ = 0, stageTook_[3] = {};
};
