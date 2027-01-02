// A program fájljainak helye (Beállítások → Tárhely és mappák): közös adatmappa, és típusonként saját mappa.
// Sorrend: saját mappa > közös mappa/<almappa> > beépített hely. Az adatbázis és a vészhelyzeti gyorsítótár mindig helyben marad.
// Ha a beállított mappa nem érhető el (pl. kiesett hálózati meghajtó), a dir() a beépített helyet adja, amíg vissza nem jön.
#pragma once
#include <QString>
#include <QStringList>

namespace paths {

enum Kind { ArtistImages, VoiceTracks, Recordings, Hooks, MixdownProjects, MixdownExport, Logger, Talk, AudioBackup, DbBackups, Logs, KindCount };

QString common();                              // üres: nincs közös mappa
void setCommon(const QString &dir);
QString own(Kind k);                           // üres: nincs saját mappa
void setOwn(Kind k, const QString &dir);
bool customized(Kind k);                       // saját vagy közös mappa érvényes rá
QString builtIn(Kind k);
QString configured(Kind k);                    // a beállítás szerinti hely (akkor is, ha most nem érhető el)
QString dir(Kind k);                           // ahová most írni lehet
bool fallingBack(Kind k);                      // a beállított hely most nem érhető el
bool usable(const QString &dir);               // létrehozható és írható
bool probe(const QString &dir);                // mint a usable(), de a gyorsítótár nélkül (háttérszálról is hívható)
void forget();                                 // az elérhetőség újraellenőrzése
// A korábban használt helyek (a legújabb elöl): ami ott maradt, az is a programé.
QStringList history(Kind k);
void remember(Kind k, const QString &dir);
bool contains(Kind k, const QString &file);    // a fájl a mostani vagy egy korábbi mappájában van
QString find(Kind k, const QString &name);     // a fájl a mostani, különben egy korábbi mappából; ha sehol: a mostaniban

} // namespace paths
