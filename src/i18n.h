// Nyelvkezelés. A felület szövegei magyarul vannak a forrásban; más nyelvnél a TR() a fordítótáblából
// (i18n_en.cpp, i18n_de.cpp, i18n_nl.cpp, az i18n/*.json alapján generálva) adja vissza a megfelelőjüket.
// A német és a holland táblából hiányzó szövegek angolul jelennek meg.
// A nyelv a program indulásakor dől el; váltás után újra kell indítani.
// Külső fordítófájlok: translations/<kód>.json (a program mellett, a ../share/eter-ben vagy a felhasználó adatmappájában).
#pragma once
#include <QLocale>
#include <QString>
#include <QStringList>
#include <string>

namespace i18n {
void setLanguage(const QString &code);      // "en", "de", "nl", "pt", "fr" vagy "hu" (ismeretlen kód: angol)
QStringList languages();                    // a választható nyelvek kódjai
QString languageName(const QString &code);  // a nyelv neve a saját nyelvén (English, Deutsch, …)
QString language();
QString userTranslationsDir();             // ide tehető translations/<kód>.json (új nyelv vagy a beépített felülírása)
QString text(const char *hungarian);        // a szöveg a beállított nyelven
std::string textStd(const char *hungarian); // ugyanaz, a Qt nélküli hangmotor hibaüzeneteihez
QLocale locale();                           // számok és dátumok formátuma
}

#define TR(s) i18n::text(s)
