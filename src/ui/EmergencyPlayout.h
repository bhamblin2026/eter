// Vészhelyzeti műsor: egy mentett playlist, amely a normál műsortól függetlenül, saját csatornákon szól, ha a normál
// műsor nem tud. Az elemek adatai (és kérésre a hangfájljaik is) ezen a gépen tárolva vannak, így az adatbázis-szerver és
// a hálózati meghajtó kiesésekor is játszható. A döntést (mikor induljon, mikor érjen véget) a főablak hozza.
#pragma once
#include "audio/Engine.h"
#include "db/Database.h"

#include <QObject>
#include <QVector>
#include <atomic>
#include <memory>

class EmergencyPlayout : public QObject {
    Q_OBJECT
public:
    enum Cause { Silence = 0, Empty, Network, Streams, Manual, CauseCount };
    struct Rule {
        int delayS = 0;
        int playlist = 0;               // mentett playlist; 0: nincs
        bool automatic = false;         // magától indul (különben jelez, és gombbal indítható)
    };
    struct Track {
        int id = 0;
        QString title, artist, kind, category, path, copy, env;
        qint64 cueInMs = 0, cueOutMs = 0, mixMs = 0, durationMs = 0;
        double gain = 1.0;
        qint64 airMs() const;
    };
    struct List {
        int id = 0;
        QString name;
        QVector<Track> tracks;
        qint64 airMs() const;
    };
    struct Event {                      // előzmény
        qint64 from = 0, to = 0;
        QString cause, list, who;       // who: ki indította, ha kézzel
    };

    EmergencyPlayout(Database *db, eter::Engine *engine, QObject *parent);
    ~EmergencyPlayout() override;

    // Beállítások (gépenként)
    static bool enabled();
    static Rule rule(Cause c);
    static void setRule(Cause c, const Rule &r);
    static QString causeName(Cause c);           // „csend az adásban”
    static int readySeconds();                   // ennyi ideig legyen újra játszható a normál műsor
    static bool toItemEnd();                     // a visszatérés megvárja a szóló elem végét
    static bool copyFiles();

    // Az elemek listájának és a helyi másolatoknak a frissítése (a másolás háttérszálon)
    void sync();
    bool syncing() const { return running_; }
    QString syncText() const;                    // „24 elem, 1:31:20, naprakész”
    bool syncOk() const { return syncOk_; }
    const QVector<List> &lists() const { return lists_; }
    const List *list(int id) const;
    int playable(int id) const;                  // az elemekből ennyinek van most elérhető fájlja

    // Lejátszás
    bool start(int listId, int fadeInMs = 0);    // hamis: egyik eleme sem játszható
    void stop(int fadeMs);
    void endAfterTrack(bool on) { endAfter_ = on; }
    bool endingAfterTrack() const { return endAfter_; }
    bool playing() const { return cur_ >= 0; }
    void tick(float *l, float *r);               // a főablak 30 ms-os üteme
    void setGain(float g, float master);
    const Track *current() const;
    const Track *next() const;
    QString listName() const { return play_.name; }
    int listId() const { return play_.id; }
    int index() const { return at_; }            // a szóló elem sorszáma (0-tól)
    int count() const { return int(play_.tracks.size()); }
    qint64 leftMs() const;                       // a szóló elem mix pontjáig

    static QVector<Event> history();
    static void addHistory(const Event &e);
    static QString folder();

signals:
    void trackStarted();                         // current() az új elem
    void trackEnded(const QString &reason);      // finished, mixed, stopped, error
    void atEnd();                                // endAfterTrack: a szóló elem a végéhez ért, jöhet a normál műsor
    void failed();                               // egyik elem sem játszható tovább
    void synced();

private:
    struct Job;
    eter::Source &src(int v) const { return engine_->source(static_cast<eter::Engine::Channel>(eter::Engine::Emg1 + v)); }
    bool prepare(int voice, int from);           // a `from`-tól az első játszható elem a megadott hangra
    static QString fileFor(const Track &t);
    void loadManifest();
    void saveManifest() const;
    void begin(int voice);

    Database *db_;
    eter::Engine *engine_;
    QVector<List> lists_;
    bool running_ = false, again_ = false, syncOk_ = true;
    int missing_ = 0;
    std::shared_ptr<std::atomic<bool>> quit_;

    List play_;
    int cur_ = -1, at_ = 0;                      // a szóló hang (0 vagy 1), és az elem sorszáma
    int ready_ = -1;                             // az előkészített következő elem sorszáma a másik hangon
    bool endAfter_ = false, ended_ = false;
};
