// Távoli vezérlés böngészőből. Az Éter maga szolgálja ki a vezérlőoldalt egy kicsi, beépített HTTP szerverrel, csak
// a beállított (belső és VPN-) hálózatokról. Minden parancsot a böngésző a saját kulcsával ír alá (Ed25519), és az
// Éter ellenőrzi; az állapotot az Éter írja alá, és a böngésző ellenőrzi. A protokoll: docs/remote-control.md.
#pragma once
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

enum Right { View = 1, Playlist = 2, Live = 4, Stop = 8, Mic = 16, MicSelf = 32, Vt = 64, VtDirect = 128, Reports = 256, Schedule = 512, AllRights = 1023 };
// Reports: játszási napló és reklám igazolás a böngészőben; Schedule: heti rács, generálás és órasémák a böngészőben; MicSelf: a stúdió nélkül is adásba kapcsolhat; Vt: voice tracket küldhet; VtDirect: a voice trackje jóváhagyás nélkül a playlistbe kerül

struct Device {
    QString id, name, pub;          // id: a kulcs SHA-256-jának első 12 hexa jegye; pub: base64url
    int rights = View;
    qint64 seq = 0;                 // az utolsó elfogadott parancs sorszáma (visszajátszás ellen)
    qint64 added = 0, lastSeen = 0; // unix ms
    bool blocked = false;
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

// Egy HTTP-kérés és -válasz (a böngészős távvezérlő és a távoli mikrofon szervere közösen használja).
struct HttpRequest {
    QString method, path, query;
    QHash<QByteArray, QByteArray> headers;   // kisbetűs nevek
    QByteArray body;
    QHostAddress peer;
    bool secure = false;                     // HTTPS-címen érkezett
};
struct HttpResponse {
    int status = 200;
    QByteArray type = "application/json; charset=utf-8";
    QByteArray body;
    bool html = false;
};
inline constexpr int kMaxHttpHeader = 8192, kMaxHttpBody = 8192;
// Egy kérés kiolvasása a pufferből: 0 = kész (used: ennyi bájt volt), −1 = még nem jött meg, egyébként a hibakód.
int parseHttp(const QByteArray &buf, HttpRequest *rq, qsizetype *used, const std::function<int(const QString &path)> &maxBody);
QByteArray httpBytes(const HttpResponse &r, bool keepAlive);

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
    // Csak olvasó lekérdezés (a playlist egy szakasza, a hangtár egy oldala): azonnal, aláírva felel, az állapotot nem növeli.
    std::function<QJsonObject(const QString &what, const QJsonObject &args)> query;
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
    void removeDevice(const QString &id);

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

    // A távoli mikrofon szervere (net/RemoteMic): a HTTPS-címen jövő kérések ide futnak be; a párosítás, az eszközök és a
    // jogok közösek. micService: amíg fut, a párosítás a böngészős távvezérlő nélkül is működik.
    bool setMicService(bool on, QString *error);
    void setMicHosts(const QStringList &names) { micHosts_ = names; }     // a tanúsítvány és a Tailscale nevei
    remotectl::HttpResponse handleSecure(const remotectl::HttpRequest &rq);
    std::function<remotectl::HttpResponse(const remotectl::HttpRequest &)> micOpen;     // POST /api/mic/open
    std::function<void()> micKill;          // „minden távoli vezérlés letiltása”
    // A párosított, nem letiltott eszköz, ha az aláírás jó; különben nullptr.
    int refused(const remotectl::HttpRequest &rq);          // 0: rendben, különben a HTTP-hibakód (idegen cím, másik oldal, túl sok kérés)
    const remotectl::Device *verified(const QString &id, const QByteArray &message, const QString &sig);
    QString signText(const QByteArray &message) const;
    void note(const QString &device, const QString &what, bool ok) { addLog(device, what, ok); }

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
    using Request = remotectl::HttpRequest;
    using Response = remotectl::HttpResponse;
    void onConnection();
    void onReadable(QTcpSocket *s);
    void send(QTcpSocket *s, const Response &r);
    Response route(const Request &rq);
    Response apiPair(const Request &rq);
    Response apiPairStatus(const Request &rq);
    Response apiCmd(const Request &rq);
    Response apiState(const Request &rq);
    Response apiQuery(const Request &rq);
    bool allowedPeer(const QHostAddress &a) const;
    bool allowedHost(const QByteArray &host, bool secure) const;
    bool rateOk(const QString &key, int perMinute);

    bool loadKey(QString *error);
    QByteArray sign(const QByteArray &message) const;
    remotectl::Result handleCommand(const QString &payload, const QString &sig);
    QJsonObject signedState();
    void saveDevices();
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
    QHash<QString, QJsonObject> search_;    // eszközönként az utolsó keresés
    QHash<QString, QVector<qint64>> rate_;  // kulcsonként az utolsó percben
    qint64 stateSeq_ = 0;
    QJsonObject stateCache_;
    QElapsedTimer stateAge_;
    bool live_ = false, dirty_ = true, micService_ = false;
    QStringList micHosts_;
};
