// Távoli szerkesztés: a playout egy kis TCP-szolgáltatást futtat, a szerkesztő mód ehhez csatlakozik.
// A kapcsolat titkosított (3-as protokoll): az első három üzenet nyílt, soronkénti JSON, utána minden keret
// XChaCha20-Poly1305 (libsodium secretstream) védelemmel megy. Az állomás állandó Ed25519 kulcsa aláírja a kapcsolat
// egyszer használatos kulcsát; a nyilvános kulcs lenyomata az állomás ujjlenyomata. Belépés: a kliens a jelszóból képzett
// kulccsal HMAC-SHA256 választ ad a kihívásra és a kézfogás lenyomatára, a szerver ugyanígy igazolja magát – a jelszó nem
// megy át a hálózaton, és egy közbeékelődő gép a választ nem tudja továbbadni.
//
//   szerver → kliens  {"t":"hello", "app":"Éter", "version":…, "proto":3, "nonce":…, "id":…, "eph":…, "sig":…}
//   kliens → szerver  {"t":"key", "eph":…, "head":…}
//   szerver → kliens  {"t":"go", "head":…}            innen minden titkosítva
//   keret: 4 bájt hossz (LE) + titkosított rész; benne 1 bájt jelző (1: tömörített), a JSON és – '\n' után – bináris adat
//   kliens → szerver  {"t":"login", "user":…}         (üres név: az alap jelszó, teljes joggal)
//   szerver → kliens  {"t":"challenge", "salt":…}     a felhasználó kulcsának sója
//   kliens → szerver  {"t":"auth", "mac":…}
//   szerver → kliens  {"t":"auth", "ok":true, "user":…, "perms":[…], "proof":…, "info":{…}} | {"t":"auth", "ok":false, "error":…}
//   szerver → kliens  {"t":"table", …}, {"t":"copied", …}   a táblák másolata (kérésre, lásd net/RemoteSync.h)
//   szerver → kliens  {"t":"db", …}        a playouton változott sorok
//   szerver → kliens  {"t":"state", …}     a playlist élő állapota és az átmenetek
//   kliens → szerver  {"t":"op", "id":n, "op":…, …}   módosítás
//   szerver → kliens  {"t":"ack", "id":n, "ok":…, "error":…}
#pragma once
#include "db/Database.h"

#include <QByteArray>
#include <QElapsedTimer>
#include <QJsonObject>
#include <QObject>
#include <QPointer>
#include <QStringList>
#include <QVector>
#include <functional>
#include <memory>

class QTcpServer;
class QTcpSocket;
class QTimer;

namespace remote {

constexpr int kProtocol = 3;

// Jogosultságok: sorrend, törlés, beszúrás a hangtárból, mix és ráfektetés, feltöltés (fájl és voice track), tartalék,
// a hangtár és a Produkció szerkesztése (0.126.0), a Napló: órasémák, heti rács, időzítések, generálás (0.127.0), a Reklám lap és a kérések (0.128.0), az élő vezérlés és a műsor beállításai (0.129.0). Az új jogok senkinél nincsenek maguktól bekapcsolva.
inline const QStringList &allPerms()
{
    static const QStringList p{QStringLiteral("order"), QStringLiteral("delete"), QStringLiteral("insert"), QStringLiteral("mix"),
                               QStringLiteral("upload"), QStringLiteral("backup"), QStringLiteral("library"), QStringLiteral("schedule"),
                               QStringLiteral("ads"), QStringLiteral("requests"), QStringLiteral("live"), QStringLiteral("settings")};
    return p;
}
QString permName(const QString &perm);

// Egy belépésre jogosult felhasználó a playout gépen.
struct User {
    QString name;                      // üres: az alap jelszó
    QByteArray salt, key;
    QStringList perms;
};
QVector<User> loadUsers();                              // a beállításokból (az alap jelszóval együtt)
void saveUsers(const QVector<User> &users);              // a névvel rendelkezőket (az alap jelszó külön marad)
constexpr quint16 kDefaultPort = 7341;

QJsonObject itemToJson(const Item &it);
Item itemFromJson(const QJsonObject &o);
QJsonObject categoryToJson(const Category &c);
Category categoryFromJson(const QJsonObject &o);
QJsonObject transitionToJson(const Transition &t);
Transition transitionFromJson(const QJsonObject &o);

// Az állomás állandó azonosító kulcsa (első használatkor készül), és az ujjlenyomata: „4F2A · 91CE · 07BD”.
QString stationFingerprint();
QString fingerprintOf(const QByteArray &publicKey);

QByteArray newSalt();
QByteArray deriveKey(const QByteArray &salt, const QString &password);
QByteArray answer(const QByteArray &key, const QByteArray &nonce);

struct Crypto;                         // a kapcsolat kulcsai (Remote.cpp)

// Egy kapcsolat: JSON üzenetek (és melléjük bináris adat) küldése és fogadása.
class Connection : public QObject {
    Q_OBJECT
public:
    explicit Connection(QTcpSocket *socket, QObject *parent = nullptr);
    ~Connection() override;
    void send(const QJsonObject &msg, const QByteArray &blob = {});
    qint64 waiting() const;            // a még el nem küldött bájtok
    void close();
    void flushNow(int ms);             // a kimenő adat elküldése most (kilépés előtt)
    QString peer() const;
    bool authenticated = false;
    QByteArray nonce;
    std::unique_ptr<Crypto> crypto;
    QByteArray transcript;             // a kézfogás lenyomata: a belépés ehhez kötött
    QString user;                      // belépés után: a felhasználó neve
    QStringList perms;                 // és a jogai
    QString role;                      // "editor" (szerkesztő), "backup" (tartalék, készenlétben), "onair" (tartalék, adásban), "sender" (elemet küld)
    QByteArray pendingKey;             // a bejelentkezés alatt: a választott felhasználó kulcsa

signals:
    void message(const QJsonObject &msg, const QByteArray &blob);
    void closed();

private:
    void readSome();
    bool readFrame();
    QTcpSocket *socket_;
    QByteArray buffer_;
    bool closedSent_ = false;
};

// A playout oldala.
class Server : public QObject {
    Q_OBJECT
public:
    explicit Server(QObject *parent = nullptr);
    ~Server() override;
    bool start(quint16 port, const QVector<User> &users, QString *err);
    void setUsers(const QVector<User> &users) { users_ = users; }
        void stop();
    bool running() const;
    quint16 port() const;
    int clientCount() const;
    enum Audience { Everyone, Editors, Backups, Schedulers, Requesters };     // Schedulers: a „Napló” joggal belépett szerkesztők
    void broadcast(const QJsonObject &msg, Audience to = Everyone, const QByteArray &blob = {});   // a belépett klienseknek
    int count(Audience to) const;
    QStringList connectedUsers(Audience to = Everyone) const;   // „név (cím)” a belépett kliensekről
    QStringList onAirBackups() const;                  // az adásban lévő tartalékok címe
    void setInfo(std::function<QJsonObject()> f) { info_ = std::move(f); }   // a belépéskor küldött adatok (állomás, séma)
    void goodbye();                                    // szabályos leállás: a tartalékok ne vegyék át az adást

signals:
    void authenticated(remote::Connection *c);
    void request(remote::Connection *c, const QJsonObject &msg, const QByteArray &blob);
    void clientsChanged(int count);

private:
    void accept();
    void onMessage(Connection *c, const QJsonObject &msg, const QByteArray &blob);
    std::function<QJsonObject()> info_;

    QTcpServer *tcp_;
    QVector<QPointer<Connection>> clients_;
    QVector<User> users_;
};

// A szerkesztő oldala.
class Client : public QObject {
    Q_OBJECT
public:
    explicit Client(QObject *parent = nullptr);
    void connectTo(const QString &host, quint16 port, const QString &user, const QString &password);
    // A tartalék szerepe a belépéskor ("backup" vagy "onair"); üres: szerkesztő.
    void setRole(const QString &role) { role_ = role; }
    // A jelszó helyett a korábban kapott só és kulcs is használható (a tartalék így nem tárolja a jelszót).
    void setKeyCache(const QByteArray &salt, const QByteArray &key) { cacheSalt_ = salt; cacheKey_ = key; }
    QByteArray lastSalt() const { return lastSalt_; }
    QByteArray lastKey() const { return lastKey_; }
    const QStringList &perms() const { return perms_; }
    bool can(const QString &perm) const { return perms_.contains(perm); }
    void disconnectFromHost();
    bool ready() const { return conn_ && conn_->authenticated; }
    // Az állomás ujjlenyomata. Szigorú módban (szerkesztő) a megváltozott ujjlenyomat megállítja a belépést; máskor
    // (tartalék, küldés) elég, hogy a túloldal ismeri a jelszó kulcsát.
    void setStrictIdentity(bool on) { strict_ = on; }
    void acceptIdentity(const QString &host, quint16 port, const QString &fingerprint);
    QString fingerprint() const { return fingerprint_; }
    QJsonObject info() const { return info_; }
    void setKeepAlive(bool on) { keepAlive_ = on; }     // 4 mp-enként életjel; 16 mp csend: megszakadt
    int roundTripMs() const { return rtt_; }
    int sendOp(const QString &op, QJsonObject args, const QByteArray &blob = {});    // a kérés azonosítója; 0, ha nincs kapcsolat
    QString serverVersion() const { return version_; }

signals:
    void loggedIn(const QString &version);              // sikeres belépés
    void failed(const QString &reason);                 // nem sikerült csatlakozni vagy belépni
    void message(const QJsonObject &msg, const QByteArray &blob);   // table, db, state, ack
    void identityChanged(const QString &before, const QString &now);   // szigorú módban, a failed előtt
    void pinged(int ms);
    void lost(const QString &reason);                   // a belépés után megszakadt

private:
    QPointer<Connection> conn_;
    QString user_, password_, version_, role_;
    QByteArray cacheSalt_, cacheKey_, lastSalt_, lastKey_;
    QStringList perms_;
    QString fingerprint_, pinKey_;
    QJsonObject info_;
    bool strict_ = false, keepAlive_ = false;
    QElapsedTimer heard_, pingSent_;
    int rtt_ = -1;
    int nextId_ = 1;
    bool wasReady_ = false;
};

} // namespace remote
