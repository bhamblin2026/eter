// Diagnosztika: a hibanapló (core/ErrorLog) kiegészítése mérésekkel. Kategóriák (a napló „terület” oszlopa):
//   Felület   – őrszem a fő szálon: ha a felület nem válaszol, mióta és min áll (hívási lánc); hosszú fagyásnál Windowson
//               memóriakép (.dmp) a naplók „dumps” mappájába;
//   SQL       – lassú lekérdezés (a fő szálon kisebb küszöbbel), zárolásra várás, holtpont;
//   Lejátszás – a hangkimenet akadása (a lejátszó nem kapott elég adatot, késő kimeneti ciklus), eszköz leállása,
//               átirányítása, késve induló elem, a fix ponttól nagyon eltérő indulás;
//   Memória   – percenként memória, szálak, processzor; figyelmeztetés nagy vagy folyamatosan növő memóriánál, kevés
//               lemezhelynél;
//   Hálózat   – lassú válasz (weboldal).
// Két szint: Alap (csak a küszöb fölötti események) és Részletes (a mérések is, hibakereséshez). A beállítások a
// QSettings „diag/” kulcsai alatt.
#pragma once
#include <QString>
#include <QStringList>

namespace diag {

struct Config {
    bool detailed = false;          // Részletes szint
    bool ui = true, sql = true, playback = true, memory = true, network = true;
    int uiWarnMs = 1000;            // ennél hosszabb fagyás bekerül
    int uiDumpMs = 15000;           // ennél hosszabbnál memóriakép (Windows) és azonnali bejegyzés
    int sqlSlowMs = 300;            // lassú lekérdezés (háttérszálon)
    int sqlSlowMainMs = 100;        // lassú lekérdezés a fő szálon
    int lateStartMs = 1000;         // késve induló elem
    int fixDevMs = 10000;           // fix pont eltérése
    int memWarnMB = 1536;           // memória figyelmeztetés
    int memGrowMBh = 100;           // óránkénti növekedés figyelmeztetés
    int netSlowMs = 3000;           // lassú hálózati válasz
    int keepDays = 30;              // naplók megőrzése
    int maxMB = 200;                // a naplómappa legnagyobb mérete
    static Config load();
    void save() const;
};

Config config();                    // másolat (bármely szálról)
void reload();                      // a beállítások újraolvasása (a beállítások ablak mentése után)

// Indítás az indulás végén (a főablak megjelenése után), a fő szálról; leállítás kilépéskor.
void start();
void stop();

// Mérőpontok (bármely szálról hívhatók; a hangszálból hívottak zár és foglalás nélküliek).
void sqlTimed(const QString &sql, qint64 ms);               // lefutott lekérdezés ideje
void sqlFailed(const QString &sql, const QString &code, const QString &text);   // hibakód szerint: zárolás, holtpont
void audioUnderrun();                                       // hangszál: a lejátszó nem kapott elég adatot
void audioLateCycle();                                      // hangszál: a kimeneti ciklus késett
void audioDeviceEvent(int kind);                            // hangszál: 0 leállt, 1 átirányítva, 2 megszakítás, 3 folytatás
void itemStarted(const QString &title, qint64 lateMs, qint64 fixDevMs);   // fő szál: késés a tervhez, eltérés a fix ponttól
void netTimed(const QString &what, qint64 ms, bool ok);

QString dumpsDir();                 // a memóriaképek mappája (a naplók mellett)
QString systemSummary();            // a hibajelentés összegzése: verzió, rendszer, memória, kijelzők

// Hibajelentés: .zip a megadott napok naplóival és a kért részekkel.
struct ReportOptions {
    int days = 3;
    bool logs = true, summary = true, settings = true, crashes = true, dumps = false;
    QString extraSummary;           // a program állapota (a főablak adja: hang, adatbázis, playlist)
};
struct ReportPart { QString name; qint64 bytes = 0; };
QList<ReportPart> reportParts(const ReportOptions &o);      // a csomag tartalma (megtekintéshez)
bool writeReport(const QString &zipPath, const ReportOptions &o, QString *err);

// Fejlesztéshez: a fő szál szándékos blokkolása (ETER_DIAG_TEST).
QString selfTest();

QByteArray settingsTextForTest();

} // namespace diag
