// Tartalék playout: az adatbázison kívüli dolgok átvétele a fő géptől.
//   - Programbeállítások: a fő gépen tárolt, a viselkedést és a kinézetet érintő beállítások (hangeszköz, monitor és
//     jelszó nélkül). Az adatbázisban tárolt beállítások a másolattal amúgy is átjönnek.
//   - Hangfájlok: a hangtár fájljainak másolata egy mappában, a szükségesek (a playlist elemei) elöl; átvételkor a
//     másolat útvonalai ezekre mutatnak, így közös mappa sem kell hozzájuk. A fő gépről csak olvas.
#pragma once
#include <QHash>
#include <QJsonObject>
#include <QObject>
#include <QStringList>
#include <QVector>

class AudioFetcher;
namespace remote { class Client; }

namespace backupsync {

bool portableKey(const QString &key);                 // átmehet-e a tartalékra
QJsonObject collectPrefs();                           // a fő gépen: kulcs → érték
int applyPrefs(const QJsonObject &values);            // a tartalékon: a hordozható kulcsok a fő gépével egyezők lesznek; a változások száma

class AudioCopy : public QObject {
    Q_OBJECT
public:
    AudioCopy(remote::Client *client, QObject *parent = nullptr);
    void setFolder(const QString &folder);            // a megadott mappán belül saját almappába dolgozik
    // A másolat (replica) elemei és a playlist sorrendjében előre veendők; a hiányzókat és a változottakat tölti le.
    void sync(const QString &replica, const QVector<int> &first);
    void stop();
    bool onMessage(const QJsonObject &m, const QByteArray &blob);
    int total() const { return total_; }
    int done() const { return done_; }                 // ennyi elemnek van itt friss példánya
    int failed() const { return failed_; }
    bool running() const { return current_ || !queue_.isEmpty(); }
    QString lastError() const { return error_; }
    // Átvételkor: a másolat elemei a helyi példányokra mutatnak. Hány elem.
    static int relocate(const QString &replica, const QString &folder);
    static QString rootOf(const QString &folder);

signals:
    void changed();

private:
    struct Job { int id = 0; QString path, sig; };
    void next();
    void load();
    void save() const;
    AudioFetcher *fetcher_;
    QString root_, error_;
    QVector<Job> queue_;
    QHash<int, QPair<QString, QString>> have_;        // elem → (a fő gépi fájl jele, helyi útvonal)
    int current_ = 0, total_ = 0, done_ = 0, failed_ = 0, row_ = 0, generation_ = 0;
};

} // namespace backupsync
