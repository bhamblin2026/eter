// Költözés a helyi SQLite adatbázis és a külső SQL szerver között (mindkét irányban).
//
// A forrás érintetlen marad; a cél teljes tartalma lecserélődik. A táblákat általános másoló viszi át
// (azonos nevű oszlopok, séma szerinti sorrendben, a külső kulcsok ellenőrzése nélkül), ezért új tábla felvételekor
// itt nincs mit módosítani.
#pragma once

#include <QString>
#include <functional>

namespace sqlsrv {
struct Config;
}

namespace dbmig {

using Progress = std::function<bool(int percent, const QString &what)>;   // false: megszakítás

// Helyi SQLite fájl → szerver (a szerver Éter-tábláinak sorai törlődnek, vagy üres adatbázisban létrejön a séma).
bool toServer(const QString &sqlitePath, const sqlsrv::Config &cfg, const Progress &progress, QString *err);
// Szerver → új SQLite fájl (a target létrehozása teljes sémával; a hívó teszi a helyére).
bool fromServer(const sqlsrv::Config &cfg, const QString &targetPath, const Progress &progress, QString *err);

} // namespace dbmig
