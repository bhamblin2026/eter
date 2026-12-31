// Egy szám adatainak keresése kézi kérésre (elemszerkesztő → Adatok keresése…): MusicBrainz (kulcs nélkül) és Discogs (saját kulccsal).
//   - A Discogs válaszából csak a feltételei szerint szabad (CC0) adatot olvassa ki: cím, előadó, dátum, hordozó, számlista, kiadó. Képet,
//     piactéri és felhasználói adatot nem; a műfajt sem, mert azt a feltételek nem sorolják a szabad adatok közé.
//   - A MusicBrainz magadatai (cím, előadó, kiadvány, dátum, kiadó) CC0; a címkéi (műfaj) nem, ezért azt sem veszi át.
//   - A találatokat nem tárolja, csak az ablak mutatja őket.
#pragma once
#include <QHash>
#include <QNetworkAccessManager>
#include <QObject>
#include <QPointer>
#include <QString>
#include <QVector>

class QNetworkReply;
class QNetworkRequest;

struct SongHit {
    enum Source { MusicBrainz, Discogs } source = MusicBrainz;
    QString title, artist, album, label, format;
    int year = 0;
    qint64 lengthMs = 0;
    QString release;          // a kiadvány azonosítója a forrásnál
    QString url;              // a kiadvány lapja (a Discogs adatai mellett kötelező)
    int rank = 0;             // 0 stúdióalbum, 1 kislemez vagy EP, 2 más (válogatás, koncert)
    bool detailed = false;    // Discogs: a számlista is megjött
};

class SongSearch : public QObject {
    Q_OBJECT
public:
    explicit SongSearch(QObject *parent = nullptr);
    ~SongSearch() override;

    void search(const QString &artist, const QString &title, qint64 durationMs);
    void details(const SongHit &hit);                    // Discogs: a kiadvány számlistája (cím, hossz)
    void cover(const QString &releaseId);                // MusicBrainz-kiadvány előlapja a Cover Art Archive-ból
    void cancel();

    static QString token();                              // a Discogs-kulcs (a gépen, titkosítva)
    static void setToken(const QString &t);

    static QVector<SongHit> parseMusicBrainz(const QByteArray &json, qint64 durationMs);
    static QVector<SongHit> parseDiscogs(const QByteArray &json, const QString &title);
    static bool parseDiscogsRelease(const QByteArray &json, const QString &title, SongHit *hit);
    static QString cleanName(QString name);              // Discogs: „Queen (2)”, „Queen*” → „Queen”

signals:
    void found(int source, const QVector<SongHit> &hits, const QString &error);
    void detailed(const SongHit &hit);
    void coverReady(const QString &releaseId, const QByteArray &image, const QString &error);

private:
    void searchMb(bool strict);
    QNetworkReply *get(QNetworkRequest &req);
    QNetworkAccessManager nam_;
    QVector<QPointer<QNetworkReply>> running_;
    QString artist_, title_;
    qint64 durationMs_ = 0;
    int round_ = 0;                                      // a régi keresés késő válasza ne számítson
};
