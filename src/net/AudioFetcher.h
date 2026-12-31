// A távoli szerkesztő hangfájljai: a playoutról a kapcsolaton át letöltve, egy korlátozott méretű helyi tárban.
// Ami egyszer lejött, itt marad; használat előtt a playout megmondja, változott-e azóta a fájl.
#pragma once
#include <QElapsedTimer>
#include <QHash>
#include <QJsonObject>
#include <QObject>
#include <QString>
#include <QVector>
#include <functional>
#include <memory>

class Database;
class QFile;
class QTimer;
namespace remote { class Client; }

class AudioFetcher : public QObject {
    Q_OBJECT
public:
    using Done = std::function<void(bool ok, const QString &err)>;
    AudioFetcher(Database *db, remote::Client *client, QObject *parent = nullptr);
    ~AudioFetcher() override;
    static QString defaultRoot();
    void setStation(const QString &fingerprint);          // állomásonként külön mappa
    void setLimitMb(int mb) { limitMb_ = mb; }
    void setRoot(const QString &root);                    // saját mappa (a tartalék gép másolata)
    // Fájl a playoutról a mappába, adatbázis nélkül (a tartalék gép hangtármásolata).
    void fetchRemote(int id, const QString &remotePath, Done done);
    // Az elem fájljának helye ezen a gépen (akkor is, ha még nincs letöltve).
    QString pathFor(int id, const QString &remotePath) const;
    bool inCache(const QString &path) const { return !root_.isEmpty() && path.startsWith(root_ + QLatin1Char('/')); }
    bool has(int id) const { return index_.contains(id); }
    bool ready(int id, const QString &path) const;        // azonnal játszható
    void fetch(int id, Done done, bool urgent = true);    // ha már itt van és friss, a done azonnal hívódik
    void adopt(int id, const QString &local, qint64 size, qint64 mtime);   // az innen feltöltött fájl a tárba
    bool onMessage(const QJsonObject &m, const QByteArray &blob);          // igaz: ez a válasz ide tartozott
    void dropped();                                       // megszakadt a kapcsolat
    // Ha a közös mappában nincs meg a fájl, az elem a tárból szól: ez írja át az útvonalát a másolatban.
    void setRelocate(std::function<void(int id, const QString &path)> f) { relocate_ = std::move(f); }
    void setRemotePath(std::function<QString(int id)> f) { remotePath_ = std::move(f); }

signals:
    void progress(int itemId, int percent);               // -1: kész vagy nem sikerült
    void arrived(int itemId);                             // új fájl van a tárban

private:
    struct Entry { qint64 size = 0, mtime = 0, used = 0; };
    struct Job { int id = 0; QString path; QVector<Done> done; };
    void next();
    void request();
    void finish(bool ok, const QString &err);
    void load();
    void save();
    void trim();
    Database *db_;
    remote::Client *client_;
    QString root_;
    int limitMb_ = 5120;
    QHash<int, Entry> index_;
    QHash<int, qint64> checked_;                          // mikor igazolta utoljára a playout (ebben a kapcsolatban)
    QVector<Job> jobs_;                                   // az első fut
    std::unique_ptr<QFile> file_;
    QHash<int, qint64> asked_;                            // kérés → eltolás
    int beginOp_ = 0;
    qint64 size_ = 0, mtime_ = 0, nextOffset_ = 0, got_ = 0;
    QTimer *saveTimer_;
    std::function<void(int, const QString &)> relocate_;
    std::function<QString(int)> remotePath_;
};
