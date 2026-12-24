// A távoli mikrofonok kiszolgálója: HTTPS (vagy a Tailscale mögött sima HTTP a saját gépen), külön szálon, hogy a felület
// akadása ne hallatsszon. A hangot (mono, 48 kHz, 16 bit) kis POST kérésekben kapja, és közvetlenül a hangmotornak adja; az
// adást és az állapotot egy nyitva tartott válaszban küldi. Minden más kérést (oldal, párosítás, parancs) a felület
// szálának ad tovább. A protokoll: docs/remote-control.md.
#pragma once
#include "net/RemoteControl.h"

#include <QHash>
#include <QMap>
#include <QObject>
#include <QSslConfiguration>
#include <atomic>

class QTcpServer;
class QSslSocket;
class QTimer;
namespace eter { class Engine; }

class MicServer : public QObject {
    Q_OBJECT
public:
    static constexpr int kSlots = 4;
    struct Config {
        bool on = false, tls = true;
        QHostAddress address;
        quint16 port = 8771;
        QStringList networks;
        QSslConfiguration ssl;
    };
    // Kapcsolatonkénti mért értékek; a felület szála olvassa.
    struct Link {
        std::atomic<qint64> lastUp{0};              // unix ms
        std::atomic<int> rttMs{0}, lost{0};
        std::atomic<bool> muted{false}, down{false};
    } link[kSlots];

    explicit MicServer(eter::Engine *engine) : engine_(engine) {}

public slots:
    void start(const MicServer::Config &c);
    void stop();
    void addSession(const QByteArray &sid, int slot);
    void removeSession(const QByteArray &sid, bool byStudio);   // byStudio: az eszköz ne csatlakozzon magától újra
    void sendStatus(const QByteArray &sid, const QByteArray &json);
    void reply(quint64 id, const remotectl::HttpResponse &r);

signals:
    void started(bool ok, const QString &error);
    void forward(quint64 id, const remotectl::HttpRequest &rq);
    void control(const QByteArray &sid, const QString &op);

private:
    struct Conn {
        quint64 id = 0;
        QByteArray buf;
        qint64 last = 0;
        QString peer;
        bool busy = false;                          // a felület válaszára vár
        bool down = false;                          // a lefelé menő folyam
    };
    struct Session {
        int slot = 0;
        QSslSocket *down = nullptr;
        bool started = false, wantReturn = false;
        quint32 next = 0;
        QMap<quint32, QVector<float>> pending;
    };
    void incoming(qintptr fd);
    void readable(QSslSocket *s);
    void handle(QSslSocket *s, remotectl::HttpRequest &rq);
    void upload(Session &ss, const QByteArray &body);
    void sendTo(QSslSocket *s, const remotectl::HttpResponse &r);
    void chunk(QSslSocket *s, char type, const QByteArray &payload);
    void tick();
    void sweep();
    void drop(QSslSocket *s);
    friend class MicListener;

    eter::Engine *engine_;
    Config cfg_;
    QTcpServer *server_ = nullptr;
    QTimer *tick_ = nullptr, *sweep_ = nullptr;
    QHash<QSslSocket *, Conn> conns_;
    QHash<QString, int> perPeer_;
    QHash<QByteArray, Session> sessions_;
    quint64 nextId_ = 0;
};
Q_DECLARE_METATYPE(MicServer::Config)
