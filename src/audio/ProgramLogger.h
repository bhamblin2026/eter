// Adásrögzítés (logger): a kimenő adás folyamatos felvétele óránkénti MP3 fájlokba, a régi fájlok törlésével.
// A felület szála adja át a hangot (feed); a kódolás és az írás külön szálon fut, hogy a lemez ne akassza az adást.
#pragma once
#include <QDateTime>
#include <QString>
#include <array>
#include <condition_variable>
#include <deque>
#include <memory>
#include <mutex>
#include <thread>
#include <vector>

class ProgramLogger {
public:
    struct Config {
        bool enabled = false;
        QString folder;
        QString source;                 // "": a fő kimenet; "in:<név>": hangkártya-bemenet ("in:": az alapértelmezett)
        bool fallback = true;           // ha a bemenet kiesik, addig a program kimenetét rögzíti
        int kbps = 128;
        int keepDays = 30;              // 0: örökre megőrzi (soha nem töröl)
        bool weekly = false;            // csak a heti időrend óráiban rögzít
        std::array<bool, 168> hours{};  // hétfő 0:00 = 0 … vasárnap 23:00 = 167
        bool activeAt(const QDateTime &t) const;            // rögzít-e ebben az órában
        QDateTime nextStart(const QDateTime &t) const;      // a következő rögzített óra kezdete (érvénytelen: nincs)
        QDateTime slotEnd(const QDateTime &t) const;        // a mostani (rögzített) sáv vége
        static std::array<bool, 168> parseHours(const QString &s);
        static QString hoursString(const std::array<bool, 168> &h);
    };
    ProgramLogger();
    ~ProgramLogger();
    void configure(const Config &c);
    const Config &config() const { return cfg_; }
    void feed(const float *stereo, int frames);        // 48 kHz sztereó, a felület szálán
    bool running() const;
    bool activeNow() const;                            // engedélyezve és (heti időrendnél) rögzítési órában
    QString currentFile() const;
    QString lastError() const;
    qint64 writtenBytes() const;
    static QString defaultFolder();
    static QString fileNameFor(const QDateTime &hour); // „Eter-2026-10-16-1400.mp3”

private:
    struct Worker;
    std::shared_ptr<Worker> w_;
    Config cfg_;
};
