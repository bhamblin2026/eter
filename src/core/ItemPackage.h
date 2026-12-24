// Hangtárelemek egy csomagban: a hangfájlok és minden adatuk egyetlen „.eter.zip” fájlban (tömörítés nélküli ZIP, bármivel
// kibontható; benne eter-package.json és az audio mappa). Bármelyik Éter visszaolvassa. A küldés másik Éternek ugyanezt az
// adatlapot és ugyanazt az átvételt használja.
#pragma once
#include "db/Database.h"

#include <QJsonObject>
#include <QObject>
#include <atomic>
#include <functional>
#include <thread>

namespace itempack {

enum Conflict { NewVersion = 0, ReplaceAudio = 1, Skip = 2 };          // ha már van ilyen elem
enum Outcome { Failed = 0, Added = 1, Versioned = 2, Replaced = 3, Skipped = 4 };

QJsonObject describe(Database *db, const Item &it);                     // az elem adatlapja (a kategóriája nevével)
// Melyik meglévő elem ugyanez: szám és cím, szám nélkül cím, előadó és típus szerint; 0 = nincs ilyen.
int findSame(Database *db, const QJsonObject &data);
// Egy elem átvétele. filePath: a már a helyén lévő hangfájl (üres: hang nélküli elem). categoryId 0: ugyanaz a név szerint
// (ha nincs ilyen kategória, elkészül). Kihagyáskor és hibánál a fájl nem kerül a hangtárba: a hívó törölje.
Outcome receive(Database *db, const QJsonObject &data, const QString &filePath, int categoryId, Conflict conflict, int *itemId, QString *err);
QString safeFileName(const QString &name);                              // csak a név, a tiltott jelek nélkül
QString freePath(const QString &dir, const QString &name);              // még nem létező fájlnév a mappában

// Csomag írása és kibontása külön szálon; a jelzések a felület szálán jönnek.
class Worker : public QObject {
    Q_OBJECT
public:
    explicit Worker(QObject *parent = nullptr) : QObject(parent) {}
    ~Worker() override;
    struct Entry { QString path; QJsonObject data; };
    // 3,9 GB fölött több csomag készül („…-2.eter.zip”); mindegyik önmagában is beolvasható.
    void write(const QString &packagePath, const QVector<Entry> &entries, const QString &version);
    void extract(const QString &packagePath, const QString &audioDir);
    void cancel() { cancel_ = true; }
    bool running() const { return running_; }
    static QJsonObject readIndex(const QString &packagePath, QString *err); // az adatlapok (gyors)

signals:
    void progress(int done, int total, const QString &name, qint64 bytes, qint64 allBytes);
    void written(const QStringList &files, const QStringList &problems);
    void extracted(const QVector<itempack::Worker::Entry> &entries, const QStringList &problems);
    void failed(const QString &why);

private:
    void start(std::function<void()> f);
    std::thread thread_;
    std::atomic<bool> cancel_{false}, running_{false};
};

} // namespace itempack
