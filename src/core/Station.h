// Állomások ezen a gépen. Minden állomásnak saját adatbázisa és saját beállításfájlja van (stream, hangeszköz, munkatér),
// így a váltás után semmi nem megy a másik állomás címére. Az alapállomás a korábbi beállításokkal és adatbázissal működik.
// A lista külön beállításfájlban van (Eter/Eter-stations); váltáskor a program újraindul.
#pragma once
#include <QString>
#include <QVector>

namespace station {

struct Entry {
    QString id;                 // üres: az alapállomás
    QString name;
};

// A program legelején, az első QSettings előtt: a kiválasztott állomás (--station azonosító, különben a legutóbbi).
void select(int argc, char **argv);
QString current();              // üres: az alapállomás
QVector<Entry> list();          // az alapállomással együtt, az az első
QString name();                 // a mostani állomás neve a listában
void setCurrent(const QString &id);
void rename(const QString &id, const QString &name);
// Új állomás; a mostani gép megjelenését és hangeszközeit átveszi, a streamet és a kapcsolatokat nem.
QString add(const QString &name);
void remove(const QString &id); // csak a listáról: az adatbázis és a beállítások megmaradnak
QString dataDir();              // …/eter, a többi állomásnál …/eter/stations/<azonosító>
QString dataDir(const QString &id);
QString settingsApp(const QString &id);

}
