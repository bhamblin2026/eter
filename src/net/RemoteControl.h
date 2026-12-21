// Távoli vezérlés böngészőből. Az Éter maga szolgálja ki a vezérlőoldalt egy kicsi, beépített HTTP szerverrel, csak
// a beállított (belső és VPN-) hálózatokról. Minden parancsot a böngésző a saját kulcsával ír alá (Ed25519), és az
// Éter ellenőrzi; az állapotot az Éter írja alá, és a böngésző ellenőrzi. A protokoll: docs/remote-control.md.
#pragma once
#include "RemoteSnapshotWindow.h"
#include <QDateTime>
#include <QElapsedTimer>
#include <QHash>
#include <QHostAddress>
#include <QJsonArray>
#include <QJsonObject>
#include <QObject>
#include <QVector>
#include <functional>

class QTcpServer;
class QTcpSocket;

namespace remotectl {

enum Right { View = 1, Playlist = 2, Live = 4, Stop = 8 };

struct Device {
    QString id, name, pub;          // id: a kulcs SHA-256-jának első 12 hexa jegye; pub: base64url
    int rights = View;
    qint64 seq = 0;                 // az utolsó elfogadott parancs sorszáma (visszajátszás ellen)
    qint64 added = 0, lastSeen = 0; // unix ms
    bool blocked = false;
    SnapshotWindow snapshots;
};

struct Result {
    bool ok = false;
    QString msg;                    // amit a böngésző lát (és a napló)
    QJsonArray data;                // a keresés találatai
};

struct LogEntry {
    QDateTime at;
    QString device, what;
    bool ok = true;
};

struct Pairing {
    enum State { None, Open, Requested, Done, Failed };
    State state = None;
    QString code, slot, secret, name, deviceName, devicePub, requestMac, check, error;
    int rights = View;
    qint64 expires = 0;             // unix mp
};

QString rightsText(int rights);
QString formatCode(const QString &code);   // ABCD-EFGH-JKMN-PQRS
bool addressIn(const QHostAddress &a, const QString &cidr);

} // namespace remotectl

class RemoteControl : public QObject {
    Q_OBJECT
public:
    explicit RemoteControl(QObject *parent = nullptr);
    ~RemoteControl() override;

    struct Config {
        bool enabled = false;
        int port = 8770;
        QString listen;             // üres: minden címen; különben egy helyi IP-cím
        QStringList networks;       // honnan fogad kapcsolatot (CIDR)
        QStringList hostNames;      // a gép nevén kívül milyen néven érik el (a DNS-átkötés elleni ellenőrzéshez)
        int windowSec = 15;         // ennél régebbi parancs érvénytelen
        int perMinute = 30;         // eszközönként
        QString killKey = QStringLiteral("Ctrl+Shift+F12");
    };
    static Config loadConfig();
    static void saveConfig(const Config &c);
    static QStringList defaultNetworks();
    void configure();                       // a beállítások újraolvasása, a szerver indítása / leállítása
    const Config &config() const { return cfg_; }
    QStringList urls() const;               // a címek, amelyeken a böngészőből megnyitható

    // A végrehajtó (MainWindow): a parancs ellenőrzés után, és az állapot (mostani elem, playlist, cartwall).
    std::function<remotectl::Result(const remotectl::Device &, const QString &cmd, const QJsonObject &args)> execute;
    std::function<QJsonObject()> buildState;
    std::function<QString()> controlRevision;
    void stateChanged();                    // valami változott: a következő lekérdezés frissen építi

    // A stúdió engedélye az élő parancsokhoz (állapotsor); induláskor mindig ki.
    bool live() const { return live_; }
    void setLive(bool on);
    std::function<QByteArray(const QByteArray &)> styleFilter;   // az app.css a felület színsémájára (nincs: a gyári)
    void disableAll();                      // azonnali letiltás (gomb, billentyű)

    // Eszközök
    QVector<remotectl::Device> devices() const { return devices_; }
    void setRights(const QString &id, int rights);
    void setBlocked(const QString &id, bool blocked);
    bool removeDevice(const QString &id);

    // Párosítás
    QString openPairing(const QString &name, int rights, QString *error);   // a kód, vagy üres (hibával)
    void approvePairing(bool approve);
    void cancelPairing();
    const remotectl::Pairing &pairing() const { return pairing_; }

    // Állapot a felületnek
    bool running() const;
    QString statusText() const;
    int activeDevices() const;              // az utolsó 5 percben jelentkezett eszközök
    QVector<remotectl::LogEntry> log() const { return log_; }
    QString publicKey() const;              // az Éter nyilvános kulcsa (base64url)
    bool renewKey(QString *error);          // új Éter kulcs: minden eszközt újra kell párosítani

    QJsonObject snapshotForTest(const QString &id);

    // Fejlesztői ellenőrzéshez: egy parancs feldolgozása, mintha a böngészőtől jött volna.
    remotectl::Result handleForTest(const QString &payload, const QString &sig) { return handleCommand(payload, sig); }

signals:
    void statusChanged();
    void pairingChanged();
    void devicesChanged();
    void logChanged();
    void commandDone(const QString &device, const QString &what, bool ok);
    void liveChanged(bool on);

private:
    struct Request {
        QString method, path, query;
        QHash<QByteArray, QByteArray> headers;   // kisbetűs nevek
        QByteArray body;
        QHostAddress peer;
    };
    struct Response {
        int status = 200;
        QByteArray type = "application/json; charset=utf-8";
        QByteArray body;
        bool html = false;
    };
    void onConnection();
    void onReadable(QTcpSocket *s);
    void send(QTcpSocket *s, const Response &r);
    Response route(const Request &rq);
    Response apiPair(const Request &rq);
    Response apiPairStatus(const Request &rq);
    Response apiCmd(const Request &rq);
    Response apiState(const Request &rq);
    bool allowedPeer(const QHostAddress &a) const;
    bool allowedHost(const QByteArray &host) const;
    bool rateOk(const QString &key, int perMinute);

    bool loadKey(QString *error);
    QByteArray sign(const QByteArray &message) const;
    remotectl::Result handleCommand(const QString &payload, const QString &sig);
    QJsonObject signedState(remotectl::Device &device, const QString &challenge);
    QJsonObject issueSnapshot(remotectl::Device &device);
    bool saveDevices(bool verify = false);
    void loadDevices();
    void addLog(const QString &device, const QString &what, bool ok);
    remotectl::Device *device(const QString &id);

    Config cfg_;
    QTcpServer *server_ = nullptr;
    QString serverError_;
    QHash<QTcpSocket *, QByteArray> buffers_;
    QHash<QString, int> perPeer_;           // nyitott kapcsolatok címenként
    int open_ = 0;
    QByteArray sk_, pk_;                    // az Éter kulcspárja (libsodium: 64 + 32 bájt)
    QVector<remotectl::Device> devices_;
    remotectl::Pairing pairing_;
    QVector<remotectl::LogEntry> log_;
    QJsonArray acks_;                       // az utolsó parancsok eredménye (az állapotban megy vissza)
    QHash<QString, QJsonObject> workspace_; // Latest signed, device-scoped playlist workspace result.
    QHash<QString, QJsonObject> search_;    // eszközönként az utolsó keresés
    QHash<QString, QVector<qint64>> rate_;  // kulcsonként az utolsó percben
    qint64 stateSeq_ = 0;
    QElapsedTimer sessionClock_, uptime_;
    QString stateEpoch_;
    QJsonObject stateCache_;
    QElapsedTimer stateAge_;
    bool live_ = false, dirty_ = true;
};
