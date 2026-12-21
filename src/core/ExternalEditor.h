#pragma once
// Külső hangszerkesztő (Beállítások → Állomás és rendszer): egy elem fájlja megnyitható például Audacityben. Az Éter
// maga soha nem ír a hangfájlba; ha a szerkesztő bezárása után a fájl megváltozott, a hosszát újramérjük.
#include <QString>
#include <functional>

class Database;
class QObject;

namespace exted {
QString program();                    // a szerkesztő programja (üres: nincs beállítva)
QString arguments();                  // az argumentumok, benne %f a fájl helye (alap: "%f")
bool configured();
// Megnyitja az elem fájlját. done: a szerkesztő bezárása után, a változásról szóló szöveggel (üres: nem változott).
bool open(Database *db, int itemId, QObject *owner, const std::function<void(const QString &)> &done, QString *err = nullptr);
}
