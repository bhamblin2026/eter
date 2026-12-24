// A módosítások naplója: ki, mikor, honnan, mit módosított távolról (távoli szerkesztő, böngészős távvezérlő). A playout gépen,
// havonta egy szövegfájlban (soronként egy JSON), a program adatmappájában; a két évnél régebbiek törlődnek.
#pragma once
#include <QDate>
#include <QString>
#include <QVector>

namespace rmtlog {

struct Entry {
    qint64 at = 0;              // unix mp
    QString who, from;          // felhasználó, cím
    QString area, what;         // hol (Napló, Reklám, …) és mit
};

// Ugyanaz a bejegyzés egy percen belül csak egyszer kerül be.
void add(const QString &who, const QString &from, const QString &area, const QString &what);
QVector<Entry> read(const QDate &from, const QDate &to);     // a legújabb elöl
QString directory();

}
