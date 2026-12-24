// Az állomás ideje: saját időzóna (üres: a gép időzónája) és az óraátállítások.
//
// Minden, ami a műsorhoz, a naplóhoz vagy a kijelzett órához tartozik, innen kéri az időt; QDateTime::currentDateTime() és
// QDateTime(dátum, idő) közvetlenül nem használható, mert azok a gép időzónáját követik.
//
// Óraszám a napon belül („slot”): rendes napon ugyanaz, mint az óra (0–23). Az őszi óraátállítás napján egy óra kétszer van
// (A, majd B), ezért a B-től kezdve eggyel nagyobb: 0, 1, 2 (02:00 A), 3 (02:00 B), 4 (03:00) … 24 (23:00). Így a playlistek
// kulcsa (ÉÉÉÉHHNN·100 + slot) időrendben marad. Tavasszal a kimaradó óra száma egyszerűen hiányzik.
#pragma once
#include <QByteArray>
#include <QDate>
#include <QDateTime>
#include <QString>

namespace eter {
QDateTime now();                                        // a program órája (fejlesztői teszthez eltolható)
QDateTime wallNow();                                    // a gép órája eltolás nélkül, az állomás időzónájában
QDate today();
void setClockOffsetMs(qint64 ms);

bool setStationZone(const QByteArray &id);              // üres: a gép időzónája; hamis: ismeretlen zóna (a gépé marad)
QByteArray stationZone();                               // a beállított zóna (üres: a gépé)
QByteArray effectiveZone();                             // a ténylegesen használt zóna IANA neve
bool differsFromComputer(const QDateTime &t);           // más-e ilyenkor a gép saját órája

QDateTime local(qint64 secs);                           // Unix idő → az állomás ideje
QDateTime local(const QDateTime &t);
QDateTime at(const QDate &d, const QTime &t, bool second = false);   // second: az ismétlődő óra második alkalma
QDateTime dayStart(const QDate &d);
QDateTime hourStart(const QDateTime &t);                // az óra eleje (ugyanabban az alkalomban)

int slotOf(const QDateTime &t);
QDateTime slotStart(const QDate &d, int slot);
int slotHour(const QDate &d, int slot);                 // a faliórán mutatott óra (0–23)
bool slotSecond(const QDate &d, int slot);              // az ismétlődő óra második alkalma (B)
bool slotExists(const QDate &d, int slot);
int daySlots(const QDate &d);                           // 24, ősszel 25 (a legnagyobb slot + 1)
int dayHours(const QDate &d);                           // ahány óra tényleg van: 23, 24 vagy 25
QString slotName(const QDate &d, int slot);             // „13:00”, „02:00 A”, „02:00 B”
QString foldMark(const QDateTime &t);                   // „ A”, „ B” az ismétlődő órában, különben üres
bool inGap(const QDate &d, const QTime &t);             // tavasszal kimaradó időpont

int keyOf(const QDateTime &t);                          // ÉÉÉÉHHNN·100 + slot
QDate keyDate(int key);
QDateTime keyStart(int key);
QString keyHourName(int key);

struct Shift {                                          // óraátállítás
    QDateTime at;                                       // az új idő első pillanata
    int deltaS = 0;                                     // +3600: tavasz, −3600: ősz
    QTime from, to;                                     // „3:00 → 2:00”
};
Shift nextShift(const QDateTime &after);                // érvénytelen at: egy éven belül nincs
bool summerTime(const QDateTime &t);

struct ShiftRules {                                     // mi legyen az óraátállításkor (Beállítások → Óra és időzóna)
    bool fallOwn = true;                                // ősszel az ismétlődő óra: az óraséma szerint (hamis: csak a zenei elemei)
    bool fallEvents = false, fallAds = false;           // az ismétlődő órában újra: Időzítések, reklámok
    bool springEvents = true;                           // a kimaradó órába eső Időzítések az átállítás után indulnak (hamis: kimaradnak)
    bool springAds = true;                              // a kimaradó óra reklámjai a szomszédos órákba kerülnek
    int warnDays = 3;                                   // ennyi nappal előtte jelez; 0 = nem jelez
    QString toString() const;
    static ShiftRules fromString(const QString &s);
    bool operator==(const ShiftRules &) const = default;
};
ShiftRules shiftRules();
void setShiftRules(const ShiftRules &r);

QString iso(const QDateTime &t, bool ms = false);       // UTC-eltolással együtt: hálózatra, ahol az ismétlődő óra is egyértelmű
QString isoWall(const QDateTime &t);                     // eltolás nélkül: fájlokba, exportba
QDateTime fromIso(const QString &s);                    // eltolás nélkül: az állomás ideje
}
