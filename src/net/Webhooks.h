#pragma once
#include <QDateTime>
#include <QHash>
#include <QObject>
#include <QString>
#include <QVector>
#include <functional>

class QNetworkAccessManager;
class QNetworkReply;

// Webhookok (Beállítások → Webhookok): egy-egy URL, amit az Éter meghív, amikor valami történik: új elem megy adásba,
// elindul egy cartwall gomb, be- vagy kikapcsolják a Mikrofon (ON AIR) gombot, leáll az adás. A hívás a háttérben
// megy, rövid időkorláttal, így egy lassú vagy elérhetetlen szerver nem akasztja meg az adást. A beállítások gépenként
// (QSettings „webhooks/list”), mert a címek (localhost, a stúdió hálózata) gépenként mások.
class Webhooks : public QObject {
    Q_OBJECT
public:
    enum Event { Track, Cart, MicOn, MicOff, Stop, StreamDown, StreamUp };
    static constexpr int kEvents = 7;
    enum BodyType { Json, Form, Text };

    struct Hook {
        QString id;                      // állandó azonosító (az állapot és a napló ehhez kötődik)
        QString name;
        Event event = Track;
        QString method = QStringLiteral("POST");
        QString url;
        QString headers;                 // soronként „Név: érték”
        BodyType bodyType = Json;
        QString body;
        bool enabled = true;
        bool music = true, other = false, vt = false;   // új elem: milyen elemeknél (zene, egyéb, voice track)
        int timeoutS = 5;
    };
    struct LogEntry {
        QDateTime at;
        QString hookId, name, what, result;
        bool ok = false;
    };
    // A kész kérés (a beállítások előnézetéhez és a küldéshez).
    struct Prepared {
        QString method, url, body, contentType;
        QVector<QPair<QByteArray, QByteArray>> headers;
        QString error;                   // nem küldhető (hiányzó vagy hibás URL)
    };

    explicit Webhooks(QObject *parent = nullptr);

    QVector<Hook> hooks() const { return hooks_; }
    void setHooks(const QVector<Hook> &hooks);       // menti is
    static Hook newHook(Event e);

    static QString eventLabel(Event e);
    static QString eventKey(Event e);                // %event% értéke: track, cart, mic_on, mic_off, stop
    static QString eventHelp(Event e);
    static QStringList tokens();                     // a beszúrható helyettesítők
    static QHash<QString, QString> sampleVars(Event e);

    // %kulcs% helyettesítése; escape: 0 = nincs, 1 = JSON szöveg (idézőjelek nélkül), 2 = URL-kódolás.
    static QString render(const QString &tpl, const QHash<QString, QString> &vars, int escape);
    static Prepared prepare(const Hook &h, const QHash<QString, QString> &vars);
    static QString maskedUrl(const QString &url);    // a listához: a hosszú (token jellegű) részek csillagozva

    // Esemény: minden bekapcsolt, ide tartozó webhook meghívása. kind (új elemnél): music, other vagy vt.
    void fire(Event e, const QHash<QString, QString> &vars, const QString &kind = QString(), const QString &what = QString());
    // Teszt küldése a mintaadatokkal; a válasz szövege a done-nak.
    void test(const Hook &h, std::function<void(bool ok, const QString &result)> done);

    QVector<LogEntry> log() const { return log_; }
    QString status(const QString &hookId) const { return status_.value(hookId); }
    bool statusOk(const QString &hookId) const { return statusOk_.value(hookId, true); }

signals:
    void logChanged();

private:
    void send(const Hook &h, const QHash<QString, QString> &vars, const QString &what,
              std::function<void(bool ok, const QString &result)> done);
    void load();

    QNetworkAccessManager *net_ = nullptr;
    QVector<Hook> hooks_;
    QVector<LogEntry> log_;
    QHash<QString, QString> status_;
    QHash<QString, bool> statusOk_;
};
