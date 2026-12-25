// Voice track a böngészőből: a párosított telefon vagy laptop letölti egy óra műsorát (az elemek nevével és a hangjuk
// végével, elejével), és az elemek közé beszédet vesz fel. A kérések a távoli mikrofon HTTPS-kiszolgálóján jönnek
// (/vt, /api/vt/…); a párosítás és a jogok a távvezérlővel közösek. A beérkezett felvételek a gépen, egy listában
// várnak, amíg a stúdió jóváhagyja őket, vagy – ha az eszköznek joga van hozzá – maguktól a helyükre kerülnek
// (MainWindowVt.cpp). A protokoll: docs/remote-control.md.
#pragma once
#include "net/RemoteControl.h"

#include <QCache>
#include <QHash>
#include <QObject>
#include <QPointer>
#include <QRegularExpression>
#include <QVector>
#include <functional>

class RemoteVt : public QObject {
    Q_OBJECT
public:
    enum State { Waiting = 0, Placed = 1, Rejected = 2, InLibrary = 3 };
    struct Take {
        QString id, dev, name;             // name: az eszköz neve
        qint64 at = 0;                     // mikor jött (unix mp)
        int from = 0, to = 0;              // a két playlist-sor, amelyek közé szól
        QString fromTitle, toTitle, when;  // when: „12. 26. 18:05”
        qint64 startMs = 0;                // a beszéd kezdete az előző elemben (annak az idejében)
        qint64 nextMs = -1;                // a beszéd kezdete után ennyivel indul a következő elem; −1: a beszéd után
        qint64 ms = 0;
        QString path;
        int itemId = 0;
        State state = Waiting;
        QString note;                      // miért vár vagy hová került
    };
    struct Clip {                          // egy elem hallható része a böngészőnek
        QString path;
        qint64 fromMs = 0, ms = 0;
        double gain = 1;
    };
    static constexpr int kMaxSeconds = 300;

    explicit RemoteVt(RemoteControl *rc, QObject *parent);

    static bool enabled();
    static void setEnabled(bool on);
    static QString url(QString micUrl) { return micUrl.replace(QRegularExpression(QStringLiteral("/mic$")), QStringLiteral("/vt")); }
    bool recorded(int itemId) const;                         // ez a hangtári elem innen jött, és a helyére került

    // A főablak adja.
    std::function<QJsonArray()> hours;
    std::function<QJsonObject(int key)> hour;
    std::function<Clip(int entry, bool tail)> clip;
    std::function<void(Take &t, bool direct)> received;      // elhelyezheti: t.state és t.note változhat

    // Aszinkron: a hangrészlet kódolása háttérszálon készül.
    void handle(const remotectl::HttpRequest &rq, const std::function<void(const remotectl::HttpResponse &)> &reply);

    const QVector<Take> &takes() const { return takes_; }
    Take *take(const QString &id);
    int waiting() const;
    void setState(const QString &id, State s, const QString &note, int itemId = 0);

signals:
    void takesChanged();

private:
    struct Session { QString dev; qint64 at = 0; };
    using Reply = std::function<void(const remotectl::HttpResponse &)>;
    remotectl::HttpResponse open(const remotectl::HttpRequest &rq);
    remotectl::HttpResponse upload(const remotectl::Device &d, const remotectl::HttpRequest &rq);
    remotectl::HttpResponse finish(const remotectl::Device &d, const remotectl::HttpRequest &rq);
    remotectl::HttpResponse mine(const remotectl::Device &d) const;
    void audio(const remotectl::HttpRequest &rq, const Reply &reply);
    const remotectl::Device *deviceOf(const remotectl::HttpRequest &rq);
    static QString dir();
    void load();
    void save() const;

    QPointer<RemoteControl> rc_;
    QHash<QByteArray, Session> sessions_;
    QHash<QString, qint64> lastOpen_;
    QVector<Take> takes_;
    QCache<QString, QByteArray> cache_;
};
