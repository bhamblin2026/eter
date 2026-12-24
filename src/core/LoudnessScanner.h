// Az elemek hangosságának mérése a háttérben (Beállítások → Hang → Elemek hangereje). A fájlokat nem módosítja: a mért
// érték és az abból számolt erősítés az adatbázisba kerül, a lejátszás azzal szól. Kézzel beállított hangerőt nem ír át.
#pragma once
#include "audio/Loudness.h"

#include <QHash>
#include <QObject>
#include <QSet>
#include <QString>
#include <atomic>
#include <condition_variable>
#include <deque>
#include <mutex>
#include <thread>

class Database;
class QTimer;

class LoudnessScanner : public QObject {
    Q_OBJECT
public:
    struct Config {
        bool measureNew = false;      // az új elemek mérése és beállítása magától
        double target = -16;          // LUFS
        double maxPeak = -1;          // dBTP
    };
    static Config loadConfig();
    static void saveConfig(const Config &c);
    static double gainFor(double lufs, double peakDb, const Config &c);

    explicit LoudnessScanner(Database *db, QObject *parent = nullptr);
    ~LoudnessScanner() override;
    void configure(const Config &c);
    const Config &config() const { return cfg_; }
    void setPaused(bool on) { paused_ = on; }          // az adatbázist most nem ez a gép írja
    void measure(const QVector<int> &ids);             // ezeket soron kívül, akkor is, ha már mért
    void measureLibrary();                             // minden még meg nem mért elem
    void stop();                                       // a várólista ürítése
    int pending() const { return int(queue_.size()) + (busy_ ? 1 : 0); }
    int doneCount() const { return done_; }
    int applyTarget();                                 // új cél: a mért, nem kézi elemek erősítésének újraszámolása; hány változott

signals:
    void measured(int itemId);
    void statusChanged();

private:
    void tick();
    void worker();
    void finished(int id, const QString &path, const eter::Loudness &m);
    Database *db_;
    Config cfg_;
    QTimer *timer_;
    bool paused_ = false, busy_ = false;
    int done_ = 0;
    qint64 lastLook_ = 0;
    std::deque<int> queue_;
    QSet<int> failed_;                                 // ebben a futásban nem olvasható
    struct Job { int id = 0; std::string path; };
    std::mutex mx_;
    std::condition_variable cv_;
    Job job_;
    bool quit_ = false;
    std::atomic<bool> cancel_{false};
    std::thread thread_;
};
