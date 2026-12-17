// Melyik adatbázist használja az Éter: a helyi SQLite-fájlt (alapértelmezett) vagy a külső MariaDB/MySQL szervert.
// A választás a Beállítások → Adatbázis lapon van (újraindítás után érvényes); a szerver adatai az sql/* beállítások.
#pragma once
#include <QString>

#include "db/ServerSync.h"

namespace dbmode {

bool serverSelected();                       // QSettings db/mode == "server"; az ETER_DB_SERVER környezeti változó is bekapcsolja
void setServerSelected(bool on);
sqlsrv::Config serverConfig();               // a mentett szerver-adatok (az ETER_DB_SERVER „host;port;user;jelszó;adatbázis” felülírja)
QString serverLabel(const sqlsrv::Config &cfg);   // „host:port/adatbázis” a hibaüzenetekhez

} // namespace dbmode
