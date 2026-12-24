#pragma once
#include <QString>
#include <QStringList>
#include <QVariant>

// A gépen tárolt jelszavak és kulcsok védelme. A beállításokban titkosítva állnak („eter1:…”, XSalsa20-Poly1305); a kulcs
// külön fájlban van (secret.key az adatmappában), amelyet csak a felhasználó olvashat, Windowson a DPAPI is a felhasználóhoz
// köti. Ez a beállításfájl elkerülése (mentés, másolat, hibajelentés) ellen véd, a saját felhasználóval futó program ellen nem.
namespace secrets {

QString protect(const QString &plain);                          // üres marad üres; ha nincs kulcs, a sima szöveg (a jelszó ne vesszen el)
QString reveal(const QString &stored, bool *ok = nullptr);      // a régi, sima szöveget változatlanul adja
inline QByteArray protectBytes(const QByteArray &b) { return protect(QString::fromUtf8(b)).toUtf8(); }
inline QByteArray revealBytes(const QByteArray &b) { return reveal(QString::fromUtf8(b)).toUtf8(); }

// A beállítások ismert titkai: önálló kulcsok, és a listák (JSON) egyes mezői.
QStringList keys();
bool isPlainSecret(const QString &key);                         // az egész érték titok
enum class Mode { Protect, Reveal, Strip };
QVariant convert(const QString &key, const QVariant &value, Mode mode);   // más kulcsnál az érték változatlan
QVariant merge(const QString &key, const QVariant &incoming, const QVariant &current);   // a jelszó nélküli lista az itteniből egészül ki
QStringList plainValues();                                      // az összes titok kibontva (a hibajelentés ezeket takarja ki)

void migrate();                                                 // indításkor: a régi, sima szövegű titkok titkosítása

// A PIN-kód: Argon2id, sóval.
QString hashPin(const QString &pin);
bool checkPin(const QString &pin, const QString &stored);

} // namespace secrets
