// Figyelt mappák: a bennük lévő hangtárelemek fájljának változása (méret, módosítási idő, és így a hossz) automatikusan
// bekerül az adatbázisba. Ha a fájl eltűnik, és a mappában megjelenik egy ugyanolyan nevű, csak más számokat (dátumot)
// tartalmazó fájl, az elem arra mutat át (például „VozDoBrasil_2026-12-13.mp3” → „VozDoBrasil_2026-12-14.mp3”).
// A fájlok vizsgálata és a hossz mérése háttérszálon fut; a hálózati meghajtó sem tartja fel a felületet.
#pragma once
#include <QObject>
#include <QSet>
#include <QString>
#include <QVector>
#include <memory>

struct WatchedFile {
    int id = 0;
    QString path;
    qint64 size = 0, mtime = 0, durationMs = 0;
};

struct WatchChange {
    int id = 0;
    QString oldPath, newPath;          // a kettő egyezik, ha csak a tartalom változott
    qint64 size = 0, mtime = 0, oldDurationMs = 0, durationMs = 0;
};

class FolderWatch : public QObject {
    Q_OBJECT
public:
    explicit FolderWatch(QObject *parent = nullptr);
    ~FolderWatch() override;
    // A figyelt mappákban lévő elemek vizsgálata (a köztes kérések összevonódnak). known: a hangtár összes útvonala a
    // figyelt mappákban (ezekre nem mutathat át más elem).
    void scan(const QVector<WatchedFile> &files, const QSet<QString> &known);
    // „VozDoBrasil_2026-12-13.MP3” → „vozdobrasil_#-#-#.mp3”: a számok nélküli, kisbetűs név (a párosításhoz).
    static QString stem(const QString &fileName);
    static bool isAudio(const QString &fileName);

    // A még íródó fájlhoz nem nyúl: ennyi másodperce nem változhatott.
    static constexpr int kSettleSecs = 10;

signals:
    void changed(const QVector<WatchChange> &changes);
    void failed(const QString &path, const QString &reason);

private:
    struct Shared;
    std::shared_ptr<Shared> s_;
};
