// Távoli mikrofonok: egy telefon vagy laptop böngészője a hálózaton az Éter mikrofonbemenete (Beállítások → Távoli
// mikrofon). Itt van a beállítás, a tanúsítvány, a Tailscale-cím és az eszközök állapota (próba → kérés → engedélyezve →
// adásban); a hangot a MicServer adja a hangmotornak. A párosítás és a jogok a böngészős távvezérlővel közösek.
#pragma once
#include "net/MicServer.h"

#include <QPointer>
#include <QThread>

class QProcess;

class RemoteMic : public QObject {
    Q_OBJECT
public:
    static constexpr int kMaxOnAir = 2;
    enum CertMode { OwnCert = 0, Tailscale = 1, CertFile = 2 };
    enum Latency { Fast = 0, Balanced = 1, Safe = 2 };
    struct Config {
        bool enabled = false;
        int port = 8771;
        int cert = OwnCert;
        QString certFile, keyFile;
        bool openOnAllow = false;           // az engedélyezés egyben adásba is kapcsol
        bool duck = true;                   // a zene lehalkul, mint a stúdió mikrofonjánál
        int latency = Balanced;
        int dropSecs = 2;                   // ennyi kiesés után zárja a mikrofont
        bool process = true, sendProgram = true;
    };
    static Config loadConfig();
    static void saveConfig(const Config &c);
    static int latencyMs(int latency) { return latency == Fast ? 40 : latency == Safe ? 300 : 100; }

    enum State { Testing, Requested, Allowed, OnAir, Lost };
    struct Mic {
        int key = 0;                        // a felületnek: egy bejegyzés azonosítója
        QString dev, name, address;
        int rights = 0, slot = -1;
        State state = Testing;
        bool wasAllowed = false, rejected = false, muted = false;
        QByteArray sid;
        qint64 airSince = 0, lostSince = 0, requestedAt = 0;
        float gainDb = 0, peak = 0;
        bool pfl = false;
        int delayMs = 0, dropouts = 0;
    };

    RemoteMic(eter::Engine *engine, RemoteControl *rc, QObject *parent = nullptr);
    ~RemoteMic() override;

    // A beállítások újraolvasása; a szerver csak akkor indul újra (a mikrofonok bontásával), ha kell, vagy restart.
    void configure(bool restart = true);
    const Config &config() const { return cfg_; }
    bool running() const { return running_; }
    QString statusText() const;
    QString url() const;                    // a telefonnak: https://…/mic
    QStringList urls() const;
    QString fingerprint() const { return fingerprint_; }     // a tanúsítvány SHA-256 ujjlenyomata

    const QVector<Mic> &mics() const { return mics_; }
    int onAirCount() const;
    QString onAirNames() const;

    void allow(int key);
    void reject(int key);
    bool openAir(int key, QString *why = nullptr, bool bySelf = false);   // a stúdió csak engedélyezettet nyithat
    void closeAir(int key, const QString &reason = QString());
    void closeAllAir(const QString &reason);
    void disconnectMic(int key);
    void setGain(int key, float db);
    void setPfl(int key, bool on);
    remotectl::Result selfAir(const remotectl::Device &d, bool on);     // az eszköz maga kapcsol (aláírt parancs)

    // Voice track a böngészőből: a /api/vt/ kérések (a válasz később is jöhet).
    std::function<void(const remotectl::HttpRequest &, const std::function<void(const remotectl::HttpResponse &)> &)> vt;
    std::function<QJsonObject()> buildInfo;  // ami a telefonon látszik: most szól, vége, következő, fix pont

signals:
    void statusChanged();
    void micsChanged();                      // új, megszűnt vagy más állapotú mikrofon
    void meters();                           // szint, késés (negyed másodpercenként)
    void requested(const QString &name);
    void airChanged();
    void notice(const QString &text, bool warning);
    // A kiszolgáló szálának:
    void doStart(const MicServer::Config &c);
    void doStop();
    void doReply(quint64 id, const remotectl::HttpResponse &r);
    void doStatus(const QByteArray &sid, const QByteArray &json);

private:
    void startServer(const QSslConfiguration &ssl, bool tls);
    void failStart(const QString &why);
    void makeCert();
    QSslConfiguration sslFrom(const QByteArray &cert, const QByteArray &key, QString *err);
    void startTailscale();
    void stopTailscale();
    remotectl::HttpResponse open(const remotectl::HttpRequest &rq);
    void control(const QByteArray &sid, const QString &op);
    void poll();
    void sendStatus(const Mic &m);
    void dropSession(Mic &m, bool byStudio = false);
    void forgetMic(int key, bool byStudio = false);
    void refreshRights();
    Mic *byKey(int key);
    Mic *bySid(const QByteArray &sid);

    eter::Engine *engine_;
    QPointer<RemoteControl> rc_;
    Config cfg_;
    QThread thread_;
    MicServer *server_;
    QTimer *poll_;
    QVector<Mic> mics_;
    QHash<QString, qint64> lastOpen_;        // eszközönként az utolsó elfogadott időbélyeg (visszajátszás ellen)
    int nextKey_ = 0, generation_ = 0, ticks_ = 0;
    bool running_ = false, starting_ = false, tsOn_ = false;
    int tsPort_ = 0;
    QString error_, tsHost_, fingerprint_;
};
