// Napi log (playlist) beolvasása fájlból: CSV, TSV, tagolt szöveg, bővített M3U és JSON. Ez a rész a táblázatot, az
// oszlopok jelentését és a mezők értelmezését adja (felület és adatbázis nélkül).
#pragma once

#include "core/ListImport.h"

#include <QDate>
#include <QJsonObject>

namespace logimp {

enum Field { None = 0, Start, Fix, File, Artist, Title, Category, Length, Trans, Never, Stretch, Lock, Note, Program, FieldCount };
QString fieldName(int f);

using listimp::Table;
Table parse(const QByteArray &data, const QString &fileName, QString *err = nullptr);
QVector<int> autoMap(const Table &t);

struct Rec {
    int line = 0;                       // a sor száma (az elsőtől, fejléc nélkül)
    QDate date;                         // ha a kezdés oszlopában dátum is van
    int startS = -1;                    // a nap elejétől (falióra); −1: nincs megadva
    bool fix = false;
    int fixS = -1;                      // a fix pont oszlopában megadott külön időpont
    QString fixMode;                    // "" általános, hard, soft
    QString file, artist, title, category;
    qint64 lenMs = -1;
    QString in = QStringLiteral("auto"), out = QStringLiteral("auto");
    bool never = false, noStretch = false;
    int lock = 0;
    QString note, program;
    bool ad = false;                    // a reklámblokk helye
};
QVector<Rec> records(const Table &t, const QVector<int> &map);
int parseClock(const QString &s, QDate *date = nullptr);      // „18:02[:30[.5]]”, „6:02 PM”, dátummal is; −1: nem idő

// Mentett formátum: név, és melyik nevű (vagy hányadik) oszlop mit jelent.
QJsonObject formatOf(const QString &name, const Table &t, const QVector<int> &map);
QVector<int> applyFormat(const QJsonObject &f, const Table &t);

} // namespace logimp
