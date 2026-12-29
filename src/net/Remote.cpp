#include "core/ErrorLog.h"
#include "Remote.h"
#include "i18n.h"

#include "core/Secrets.h"
#include <QCryptographicHash>
#include <QJsonDocument>
#include <QSettings>
#include <QJsonArray>
#include <QMessageAuthenticationCode>
#include <QRandomGenerator>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTimer>
#include <QtEndian>

#include <sodium.h>

namespace remote {

static constexpr qsizetype kMaxFrame = 512 * 1024 * 1024;   // egy üzenet legfeljebb ekkora lehet

// --------------------------------------------------------------- JSON

QJsonObject itemToJson(const Item &it)
{
    return QJsonObject{{"id", it.id}, {"cat", it.categoryId}, {"title", it.title}, {"artist", it.artist}, {"path", it.path},
                       {"dur", it.durationMs}, {"last", it.lastPlayedAt}, {"mix", it.mixOutMs}, {"userMix", it.userMixOutMs},
                       {"cueIn", it.cueInMs}, {"fadeOut", it.fadeOutMs}, {"curve", it.fadeCurve}, {"intro", it.introMs},
                       {"cueOut", it.cueOutMs}, {"mixIn", it.mixInMs}, {"energy", it.energy}, {"bpm", it.bpm}, {"parts", it.dayparts}, {"env", it.volumeEnv},
                       {"key", it.musicKey}, {"aver", it.analysisVer},
                       {"vocal", it.vocal}, {"genre", it.genre},
                       {"comment", it.comment}, {"ending", it.ending}, {"restH", it.restHours}, {"modified", it.modifiedAt},
                       {"validFrom", it.validFrom}, {"validUntil", it.validUntil},
                       {"validFromMin", it.validFromMin}, {"validUntilMin", it.validUntilMin}, {"validDays", it.validDays},
                       {"cart", it.cartNo}, {"ver", it.version}, {"client", it.client}, {"talent", it.talent}, {"outCue", it.outCue},
                       {"coop", it.coopName}, {"coopPct", it.coopPct}, {"gain", it.gainDb}, {"lufs", it.lufs}, {"peak", it.peakDb}, {"gainM", it.gainManual},
                       {"hookIn", it.hookInMs}, {"hookOut", it.hookOutMs}};
}

Item itemFromJson(const QJsonObject &o)
{
    Item it;
    it.id = o.value("id").toInt();
    it.categoryId = o.value("cat").toInt();
    it.title = o.value("title").toString();
    it.artist = o.value("artist").toString();
    it.path = o.value("path").toString();
    it.durationMs = o.value("dur").toInteger();
    it.lastPlayedAt = o.value("last").toInteger();
    it.mixOutMs = o.value("mix").toInteger();
    it.userMixOutMs = o.value("userMix").toInteger();
    it.cueInMs = o.value("cueIn").toInteger();
    it.fadeOutMs = o.value("fadeOut").toInteger(-1);
    it.fadeCurve = o.value("curve").toString();
    it.introMs = o.value("intro").toInteger();
    it.cueOutMs = o.value("cueOut").toInteger();
    it.mixInMs = o.value("mixIn").toInteger();
    it.hookInMs = o.value("hookIn").toInteger();
    it.hookOutMs = o.value("hookOut").toInteger();
    it.energy = std::clamp(o.value("energy").toInt(), 0, 5);
    it.bpm = o.value("bpm").toDouble();
    it.dayparts = o.value("parts").toInt();
    it.volumeEnv = o.value("env").toString();
    it.musicKey = std::clamp(o.value("key").toInt(), 0, 24);
    it.analysisVer = o.value("aver").toInt();
    it.vocal = std::clamp(o.value("vocal").toInt(), 0, 5);
    it.genre = o.value("genre").toString();
    it.comment = o.value("comment").toString();
    it.ending = o.value("ending").toInt();
    it.restHours = o.value("restH").toInt();
    it.modifiedAt = o.value("modified").toInteger();
    it.validFrom = o.value("validFrom").toInt();
    it.validUntil = o.value("validUntil").toInt();
    it.validFromMin = o.value("validFromMin").toInt();
    it.validUntilMin = o.value("validUntilMin").toInt(1439);
    it.validDays = o.value("validDays").toInt();
    it.cartNo = o.value("cart").toInt();
    it.version = o.value("ver").toInt();
    it.client = o.value("client").toString();
    it.talent = o.value("talent").toString();
    it.outCue = o.value("outCue").toString();
    it.coopName = o.value("coop").toString();
    it.coopPct = o.value("coopPct").toInt();
    it.gainDb = o.value("gain").toDouble();
    it.lufs = o.value("lufs").toDouble();
    it.peakDb = o.value("peak").toDouble();
    it.gainManual = o.value("gainM").toBool();
    return it;
}

QJsonObject categoryToJson(const Category &c)
{
    return QJsonObject{{"id", c.id}, {"kind", c.kind}, {"name", c.name}, {"color", c.color}, {"parent", c.parentId},
                       {"depth", c.depth}, {"path", c.label()}, {"count", c.itemCount}, {"branchCount", c.branchCount}};
}

Category categoryFromJson(const QJsonObject &o)
{
    Category c;
    c.id = o.value("id").toInt();
    c.kind = o.value("kind").toString();
    c.name = o.value("name").toString();
    c.parentId = o.value("parent").toInt();
    c.depth = o.value("depth").toInt();
    c.path = o.value("path").toString();
    c.itemCount = o.value("count").toInt();
    c.branchCount = o.value("branchCount").toInt();
    c.color = o.value("color").toString();
    return c;
}

QJsonObject transitionToJson(const Transition &t)
{
    return QJsonObject{{"to", t.toEntryId}, {"from", t.fromEntryId}, {"mix", t.mixOutMs}, {"outEnd", t.outEndMs},
                       {"fadeOut", t.fadeOutMs}, {"curve", t.fadeOutCurve}, {"cueIn", t.cueInMs}, {"fadeIn", t.fadeInMs},
                       {"startLevel", t.startLevelDb}, {"vt", t.vtItemId}, {"vtOffset", t.vtOffsetMs}, {"vtDuck", t.vtDuckDb}};
}

Transition transitionFromJson(const QJsonObject &o)
{
    Transition t;
    t.toEntryId = o.value("to").toInt();
    t.fromEntryId = o.value("from").toInt();
    t.mixOutMs = o.value("mix").toInteger();
    t.outEndMs = o.value("outEnd").toInteger();
    t.fadeOutMs = o.value("fadeOut").toInteger();
    t.fadeOutCurve = o.value("curve").toString(QStringLiteral("scurve"));
    if (t.fadeOutCurve != "linear" && t.fadeOutCurve != "log" && t.fadeOutCurve != "scurve") t.fadeOutCurve = QStringLiteral("scurve");
    t.cueInMs = o.value("cueIn").toInteger();
    t.fadeInMs = o.value("fadeIn").toInteger();
    t.startLevelDb = o.value("startLevel").toDouble();
    t.vtItemId = o.value("vt").toInt();
    t.vtOffsetMs = o.value("vtOffset").toInteger();
    t.vtDuckDb = o.value("vtDuck").toDouble(-9);
    return t;
}

// --------------------------------------------------------- titkosítás

struct Crypto {
    QByteArray pk, sk;                 // egyszer használatos kulcspár
    QByteArray rxKey, txKey;
    crypto_secretstream_xchacha20poly1305_state in{}, out{};
    bool inReady = false, outReady = false;
    ~Crypto()
    {
        for (QByteArray *b : {&sk, &rxKey, &txKey})
            if (!b->isEmpty()) sodium_memzero(b->data(), size_t(b->size()));
        sodium_memzero(&in, sizeof in);
        sodium_memzero(&out, sizeof out);
    }
};

static unsigned char *uc(QByteArray &b) { return reinterpret_cast<unsigned char *>(b.data()); }
static const unsigned char *uc(const QByteArray &b) { return reinterpret_cast<const unsigned char *>(b.constData()); }
static QString b64(const QByteArray &b) { return QString::fromLatin1(b.toBase64()); }
static QByteArray unb64(const QJsonValue &v) { return QByteArray::fromBase64(v.toString().toLatin1()); }

static bool sodiumReady()
{
    static const bool ok = sodium_init() >= 0;
    return ok;
}

struct Identity { QByteArray pk, sk; };
static const Identity &identity()
{
    static const Identity id = [] {
        Identity i;
        i.pk.resize(crypto_sign_PUBLICKEYBYTES);
        i.sk.resize(crypto_sign_SECRETKEYBYTES);
        if (!sodiumReady()) return i;
        QSettings s;
        QByteArray seed = QByteArray::fromBase64(s.value("remote/identity").toByteArray());
        if (seed.size() != crypto_sign_SEEDBYTES) {
            seed.resize(crypto_sign_SEEDBYTES);
            randombytes_buf(seed.data(), size_t(seed.size()));
            s.setValue("remote/identity", seed.toBase64());
        }
        crypto_sign_seed_keypair(uc(i.pk), uc(i.sk), uc(seed));
        return i;
    }();
    return id;
}

QString fingerprintOf(const QByteArray &pk)
{
    const QString h = QString::fromLatin1(QCryptographicHash::hash("eter-station" + pk, QCryptographicHash::Sha256).left(6).toHex().toUpper());
    return h.mid(0, 4) + QStringLiteral(" · ") + h.mid(4, 4) + QStringLiteral(" · ") + h.mid(8, 4);
}
QString stationFingerprint() { return fingerprintOf(identity().pk); }

static void ephemeral(Crypto &c)
{
    c.pk.resize(crypto_kx_PUBLICKEYBYTES);
    c.sk.resize(crypto_kx_SECRETKEYBYTES);
    crypto_kx_keypair(uc(c.pk), uc(c.sk));
    c.rxKey.resize(crypto_kx_SESSIONKEYBYTES);
    c.txKey.resize(crypto_kx_SESSIONKEYBYTES);
}
static QByteArray startOut(Crypto &c)
{
    QByteArray head(crypto_secretstream_xchacha20poly1305_HEADERBYTES, Qt::Uninitialized);
    c.outReady = crypto_secretstream_xchacha20poly1305_init_push(&c.out, uc(head), uc(c.txKey)) == 0;
    return head;
}
static bool startIn(Crypto &c, const QByteArray &head)
{
    c.inReady = head.size() == crypto_secretstream_xchacha20poly1305_HEADERBYTES
                && crypto_secretstream_xchacha20poly1305_init_pull(&c.in, uc(head), uc(c.rxKey)) == 0;
    return c.inReady;
}
static QByteArray signedPart(const QByteArray &eph, const QByteArray &nonce) { return "eter-remote-3" + eph + nonce; }
static QByteArray handshakeHash(const QByteArray &id, const QByteArray &server, const QByteArray &client, const QByteArray &nonce)
{
    return QCryptographicHash::hash("eter-remote-3" + id + server + client + nonce, QCryptographicHash::Sha256);
}

// ------------------------------------------------------------ belépés

QString permName(const QString &perm)
{
    if (perm == QLatin1String("order")) return TR("sorrend");
    if (perm == QLatin1String("delete")) return TR("törlés");
    if (perm == QLatin1String("insert")) return TR("beszúrás a hangtárból");
    if (perm == QLatin1String("mix")) return TR("mix és ráfektetés");
    if (perm == QLatin1String("upload")) return TR("feltöltés és voice track");
    if (perm == QLatin1String("backup")) return TR("tartalék playout");
    if (perm == QLatin1String("library")) return TR("hangtár és Produkció");
    if (perm == QLatin1String("schedule")) return TR("Napló");
    if (perm == QLatin1String("ads")) return TR("Reklám");
    if (perm == QLatin1String("requests")) return TR("Kérések");
    if (perm == QLatin1String("live")) return TR("Élő vezérlés");
    if (perm == QLatin1String("settings")) return TR("Beállítások");
    return perm;
}

// Az alap jelszó jogai. Amíg nem állították át, a 0.125.0-ig meglévők: az új jogokat ki kell pipálni.
static QStringList basePerms()
{
    const QSettings s;
    if (!s.contains("remote/basePerms"))
        return {QStringLiteral("order"), QStringLiteral("delete"), QStringLiteral("insert"), QStringLiteral("mix"), QStringLiteral("upload"), QStringLiteral("backup")};
    QStringList out;
    for (const QString &p : s.value("remote/basePerms").toString().split(QLatin1Char(','), Qt::SkipEmptyParts))
        if (allPerms().contains(p)) out << p;
    return out;
}

QVector<User> loadUsers()
{
    QSettings s;
    QVector<User> out;
    const QByteArray key = QByteArray::fromBase64(secrets::revealBytes(s.value("remote/key").toByteArray()));
    if (!key.isEmpty()) out.push_back({QString(), QByteArray::fromBase64(s.value("remote/salt").toByteArray()), key, basePerms()});
    for (const QJsonValue &v : QJsonDocument::fromJson(s.value("remote/users").toByteArray()).array()) {
        const QJsonObject o = v.toObject();
        User u;
        u.name = o.value("name").toString().trimmed();
        u.salt = QByteArray::fromBase64(o.value("salt").toString().toLatin1());
        u.key = QByteArray::fromBase64(secrets::reveal(o.value("key").toString()).toLatin1());
        for (const QJsonValue &p : o.value("perms").toArray())
            if (allPerms().contains(p.toString())) u.perms << p.toString();
        if (!u.name.isEmpty() && !u.key.isEmpty()) out.push_back(u);
    }
    return out;
}

void saveUsers(const QVector<User> &users)
{
    QJsonArray a;
    for (const User &u : users) {
        if (u.name.isEmpty()) {
            QSettings().setValue("remote/basePerms", u.perms.join(QLatin1Char(',')));
            continue;
        }
        a.push_back(QJsonObject{{"name", u.name}, {"salt", QString::fromLatin1(u.salt.toBase64())},
                                {"key", secrets::protect(QString::fromLatin1(u.key.toBase64()))}, {"perms", QJsonArray::fromStringList(u.perms)}});
    }
    QSettings().setValue("remote/users", QJsonDocument(a).toJson(QJsonDocument::Compact));
}

QByteArray newSalt()
{
    QByteArray b(16, Qt::Uninitialized);
    for (char &c : b) c = char(QRandomGenerator::system()->bounded(256));
    return b;
}

QByteArray deriveKey(const QByteArray &salt, const QString &password)
{
    // Lassított származtatás: 20 000 kör SHA-256, hogy a tárolt kulcsból a jelszó ne legyen könnyen kitalálható.
    QByteArray k = salt + password.toUtf8();
    for (int i = 0; i < 20000; ++i) k = QCryptographicHash::hash(k + salt, QCryptographicHash::Sha256);
    return k;
}

QByteArray answer(const QByteArray &key, const QByteArray &nonce)
{
    return QMessageAuthenticationCode::hash(nonce, key, QCryptographicHash::Sha256);
}

static bool sameBytes(const QByteArray &a, const QByteArray &b)
{
    if (a.size() != b.size()) return false;
    unsigned char diff = 0;
    for (qsizetype i = 0; i < a.size(); ++i) diff |= static_cast<unsigned char>(a[i] ^ b[i]);
    return diff == 0;
}

// ----------------------------------------------------------- kapcsolat

Connection::Connection(QTcpSocket *socket, QObject *parent) : QObject(parent), socket_(socket)
{
    socket_->setParent(this);
    socket_->setSocketOption(QAbstractSocket::LowDelayOption, 1);
    connect(socket_, &QTcpSocket::readyRead, this, &Connection::readSome);
    // A bontás egyszer jelez, akár szabályos, akár hiba miatt történt.
    auto once = [this] {
        if (closedSent_) return;
        closedSent_ = true;
        emit closed();
    };
    connect(socket_, &QTcpSocket::disconnected, this, once);
    connect(socket_, &QTcpSocket::errorOccurred, this, once);
}

Connection::~Connection() = default;

QString Connection::peer() const { return socket_->peerAddress().toString(); }

void Connection::send(const QJsonObject &msg, const QByteArray &blob)
{
    if (socket_->state() != QAbstractSocket::ConnectedState) return;
    QByteArray json = QJsonDocument(msg).toJson(QJsonDocument::Compact);
    if (!crypto || !crypto->outReady) {
        socket_->write(json + '\n');               // csak a kézfogás üzenetei
        return;
    }
    // A bináris adat (hangfájl, pillanatkép) már tömör; a JSON jól tömöríthető.
    QByteArray body(1, '\0');
    if (!blob.isEmpty()) body += json + '\n' + blob;
    else if (json.size() > 2048) body = QByteArray(1, '\1') + qCompress(json, 1);
    else body += json;
    QByteArray frame(4 + body.size() + qsizetype(crypto_secretstream_xchacha20poly1305_ABYTES), Qt::Uninitialized);
    qToLittleEndian<quint32>(quint32(frame.size() - 4), frame.data());
    crypto_secretstream_xchacha20poly1305_push(&crypto->out, uc(frame) + 4, nullptr, uc(body), size_t(body.size()), nullptr, 0,
                                               crypto_secretstream_xchacha20poly1305_TAG_MESSAGE);
    socket_->write(frame);
}

qint64 Connection::waiting() const { return socket_->bytesToWrite(); }

void Connection::flushNow(int ms)
{
    if (socket_->state() != QAbstractSocket::ConnectedState) return;
    socket_->flush();
    if (socket_->bytesToWrite() > 0) socket_->waitForBytesWritten(ms);
}

void Connection::close()
{
    socket_->flush();
    socket_->disconnectFromHost();
}

void Connection::readSome()
{
    buffer_ += socket_->readAll();
    const QPointer<Connection> self(this);
    for (;;) {
        if (crypto && crypto->inReady) {
            if (!readFrame() || !self) return;
        } else {
            const qsizetype nl = buffer_.indexOf('\n');
            if (nl < 0) {
                if (buffer_.size() > 64 * 1024) socket_->abort();      // a kézfogás rövid
                return;
            }
            const QByteArray line = buffer_.left(nl);
            buffer_.remove(0, nl + 1);
            const QJsonDocument doc = QJsonDocument::fromJson(line);
            if (doc.isObject()) emit message(doc.object(), {});
            if (!self) return;
        }
        if (socket_->state() != QAbstractSocket::ConnectedState) return;
    }
}

// Egy titkosított keret; hamis, ha még nincs meg az egész (vagy hibás: ekkor bont).
bool Connection::readFrame()
{
    if (buffer_.size() < 4) return false;
    const qsizetype len = qFromLittleEndian<quint32>(buffer_.constData());
    const qsizetype overhead = crypto_secretstream_xchacha20poly1305_ABYTES;
    // Belépés előtt csak rövid üzenet jöhet; utána is van felső határ (hibás vagy rosszindulatú partner).
    if (len <= overhead || len > (authenticated ? kMaxFrame : qsizetype(64 * 1024))) {
        buffer_.clear();
        socket_->abort();
        return false;
    }
    if (buffer_.size() < 4 + len) {
        if (buffer_.capacity() < 4 + len && len < 64 * 1024 * 1024) buffer_.reserve(4 + len);
        return false;
    }
    QByteArray plain(len - overhead, Qt::Uninitialized);
    unsigned char tag = 0;
    const bool ok = crypto_secretstream_xchacha20poly1305_pull(&crypto->in, uc(plain), nullptr, &tag, uc(std::as_const(buffer_)) + 4, size_t(len), nullptr, 0) == 0;
    buffer_.remove(0, 4 + len);
    if (!ok || plain.isEmpty()) {
        elog::warning(QStringLiteral("Távoli kapcsolat"), QStringLiteral("Hibás titkosított üzenet, a kapcsolat bontva: %1").arg(peer()));
        buffer_.clear();
        socket_->abort();
        return false;
    }
    QByteArray json, blob;
    if (plain.at(0) == 1) {
        // A kicsomagolt méret az első négy bájtban van (qCompress).
        if (plain.size() < 5 || qFromBigEndian<quint32>(plain.constData() + 1) > quint32(authenticated ? kMaxFrame : qsizetype(1024 * 1024))) {
            socket_->abort();
            return false;
        }
        json = qUncompress(plain.mid(1));
    } else {
        const qsizetype nl = plain.indexOf('\n');
        json = plain.mid(1, nl < 0 ? -1 : nl - 1);
        if (nl >= 0) blob = plain.mid(nl + 1);
    }
    const QJsonDocument doc = QJsonDocument::fromJson(json);
    if (doc.isObject()) emit message(doc.object(), blob);
    return true;
}

// --------------------------------------------------------------- szerver

Server::Server(QObject *parent) : QObject(parent), tcp_(new QTcpServer(this))
{
    connect(tcp_, &QTcpServer::newConnection, this, &Server::accept);
}

Server::~Server()
{
    blockSignals(true);
    stop();
}

bool Server::start(quint16 port, const QVector<User> &users, QString *err)
{
    stop();
    users_ = users;
    if (!tcp_->listen(QHostAddress::Any, port)) {
        if (err) *err = tcp_->errorString();
        return false;
    }
    return true;
}

void Server::stop()
{
    if (tcp_->isListening()) tcp_->close();
    for (const QPointer<Connection> &c : clients_)
        if (c) c->deleteLater();
    clients_.clear();
    emit clientsChanged(0);
}

bool Server::running() const { return tcp_->isListening(); }
quint16 Server::port() const { return tcp_->serverPort(); }

int Server::clientCount() const
{
    int n = 0;
    for (const QPointer<Connection> &c : clients_)
        if (c && c->authenticated) ++n;
    return n;
}

static bool inAudience(const Connection *c, Server::Audience to)
{
    if (c->role == QLatin1String("sender")) return to == Server::Everyone;     // elemet küld: a playlist állapota nem kell neki
    const bool backup = c->role == QLatin1String("backup") || c->role == QLatin1String("onair");
    if (to == Server::Requesters) return !backup && c->perms.contains(QStringLiteral("requests"));
    if (to == Server::Schedulers) return !backup && c->perms.contains(QStringLiteral("schedule"));
    return to == Server::Everyone || (to == Server::Backups) == backup;
}

void Server::broadcast(const QJsonObject &msg, Audience to, const QByteArray &blob)
{
    for (const QPointer<Connection> &c : clients_)
        if (c && c->authenticated && inAudience(c, to)) c->send(msg, blob);
}

int Server::count(Audience to) const
{
    int n = 0;
    for (const QPointer<Connection> &c : clients_)
        if (c && c->authenticated && inAudience(c, to)) ++n;
    return n;
}

void Server::goodbye()
{
    for (const QPointer<Connection> &c : clients_)
        if (c && c->authenticated) {
            c->send(QJsonObject{{"t", "bye"}});
            c->flushNow(300);
        }
}

QStringList Server::onAirBackups() const
{
    QStringList out;
    for (const QPointer<Connection> &c : clients_)
        if (c && c->authenticated && c->role == QLatin1String("onair")) out << c->peer();
    return out;
}

void Server::accept()
{
    while (QTcpSocket *s = tcp_->nextPendingConnection()) {
        auto *c = new Connection(s, this);
        c->nonce = newSalt() + newSalt();
        c->crypto = std::make_unique<Crypto>();
        ephemeral(*c->crypto);
        QByteArray sig(crypto_sign_BYTES, Qt::Uninitialized);
        {
            const QByteArray part = signedPart(c->crypto->pk, c->nonce);
            crypto_sign_detached(uc(sig), nullptr, uc(part), size_t(part.size()), uc(identity().sk));
        }
        clients_.push_back(c);
        connect(c, &Connection::message, this, [this, c](const QJsonObject &m, const QByteArray &blob) { onMessage(c, m, blob); });
        connect(c, &Connection::closed, this, [this, c] {
            clients_.removeAll(QPointer<Connection>(c));
            c->deleteLater();
            emit clientsChanged(clientCount());
        });
        // Aki 15 másodpercen belül nem lép be, azt bontjuk.
        QTimer::singleShot(15000, c, [c] { if (!c->authenticated) c->close(); });
        c->send(QJsonObject{{"t", "hello"}, {"app", "Éter"}, {"version", QStringLiteral(ETER_VERSION)}, {"proto", kProtocol},
                            {"nonce", b64(c->nonce)}, {"id", b64(identity().pk)}, {"eph", b64(c->crypto->pk)}, {"sig", b64(sig)}});
    }
}

void Server::onMessage(Connection *c, const QJsonObject &m, const QByteArray &blob)
{
    if (!c->authenticated) {
        const QString t = m.value("t").toString();
        if (!c->crypto->inReady) {
            const QByteArray eph = unb64(m.value("eph"));
            if (t != QLatin1String("key") || eph.size() != crypto_kx_PUBLICKEYBYTES
                || crypto_kx_server_session_keys(uc(c->crypto->rxKey), uc(c->crypto->txKey), uc(c->crypto->pk), uc(c->crypto->sk), uc(eph)) != 0
                || !startIn(*c->crypto, unb64(m.value("head")))) {
                c->close();
                return;
            }
            c->transcript = handshakeHash(identity().pk, c->crypto->pk, eph, c->nonce);
            // A „go” még nyíltan megy, a fejlécével együtt indul a titkosítás.
            const QByteArray head = startOut(*c->crypto);
            c->crypto->outReady = false;
            c->send(QJsonObject{{"t", "go"}, {"head", b64(head)}});
            c->crypto->outReady = true;
            return;
        }
        if (t == QLatin1String("login")) {
            // A felhasználó sója; ismeretlen névre is válaszolunk (véletlen sóval), hogy a nevek ne legyenek kitalálhatók.
            const QString name = m.value("user").toString().trimmed();
            c->user = name;
            c->role = m.value("role").toString();
            if (c->role != QLatin1String("backup") && c->role != QLatin1String("onair") && c->role != QLatin1String("sender")) c->role = QStringLiteral("editor");
            c->pendingKey.clear();
            c->perms.clear();
            QByteArray salt = newSalt();
            for (const User &u : users_)
                if (u.name.compare(name, Qt::CaseInsensitive) == 0) {
                    salt = u.salt;
                    c->pendingKey = u.key;
                    c->perms = u.perms;
                    c->user = u.name;
                }
            c->send(QJsonObject{{"t", "challenge"}, {"salt", QString::fromLatin1(salt.toBase64())}});
            return;
        }
        if (t != QLatin1String("auth")) return;
        const QByteArray mac = QByteArray::fromBase64(m.value("mac").toString().toLatin1());
        if (c->pendingKey.isEmpty() || !sameBytes(mac, answer(c->pendingKey, "client" + c->nonce + c->transcript))) {
            c->send(QJsonObject{{"t", "auth"}, {"ok", false}, {"error", TR("Hibás felhasználónév vagy jelszó.")}});
            // Kis várakozás a bontás előtt: a jelszó próbálgatása így lassú.
            QTimer::singleShot(1500, c, [c] { c->close(); });
            return;
        }
        // A tartalék szerephez külön jog kell (a teljes hangtár másolatát kapja).
        if (c->role != QLatin1String("editor") && c->role != QLatin1String("sender") && !c->perms.contains(QStringLiteral("backup"))) {
            c->send(QJsonObject{{"t", "auth"}, {"ok", false}, {"error", TR("Ennek a felhasználónak nincs joga tartalék playoutként csatlakozni.")}});
            QTimer::singleShot(500, c, [c] { c->close(); });
            return;
        }
        c->authenticated = true;
        c->send(QJsonObject{{"t", "auth"}, {"ok", true}, {"user", c->user}, {"perms", QJsonArray::fromStringList(c->perms)},
                            {"proof", b64(answer(c->pendingKey, "server" + c->nonce + c->transcript))}, {"info", info_ ? info_() : QJsonObject()}});
        c->pendingKey.clear();
        emit clientsChanged(clientCount());
        emit authenticated(c);
        return;
    }
    if (m.value("t").toString() == QLatin1String("ping")) {
        c->send(QJsonObject{{"t", "pong"}});
        return;
    }
    emit request(c, m, blob);
}

QStringList Server::connectedUsers(Audience to) const
{
    QStringList out;
    for (const QPointer<Connection> &c : clients_)
        if (c && c->authenticated && inAudience(c, to)) out << QStringLiteral("%1 (%2)").arg(c->user.isEmpty() ? TR("alap jelszó") : c->user, c->peer());
    return out;
}

// ---------------------------------------------------------------- kliens

Client::Client(QObject *parent) : QObject(parent) {}

void Client::connectTo(const QString &host, quint16 port, const QString &user, const QString &password)
{
    disconnectFromHost();
    user_ = user.trimmed();
    password_ = password;
    perms_.clear();
    wasReady_ = false;
    auto *s = new QTcpSocket;
    auto *c = new Connection(s, this);
    conn_ = c;
    fingerprint_.clear();
    pinKey_ = QStringLiteral("remotePins/%1_%2").arg(host.trimmed().toLower()).arg(port);
    c->crypto = std::make_unique<Crypto>();
    auto fail = [this, c](const QString &why) {
        // Előbb leválik, hogy a bontás ne írja felül az okot egy általános üzenettel.
        conn_ = nullptr;
        c->close();
        c->deleteLater();
        emit failed(why);
    };
    connect(c, &Connection::message, this, [this, c, s, fail](const QJsonObject &m, const QByteArray &blob) {
        const QString t = m.value("t").toString();
        heard_.restart();
        if (t == QLatin1String("hello")) {
            if (m.value("proto").toInt() != kProtocol) {
                fail(TR("A playout más verziójú (%1) – frissítsd mindkét gépen az Étert.").arg(m.value("version").toString()));
                return;
            }
            version_ = m.value("version").toString();
            c->nonce = unb64(m.value("nonce"));
            const QByteArray id = unb64(m.value("id")), eph = unb64(m.value("eph")), sig = unb64(m.value("sig"));
            const QByteArray part = signedPart(eph, c->nonce);
            if (!sodiumReady() || id.size() != crypto_sign_PUBLICKEYBYTES || eph.size() != crypto_kx_PUBLICKEYBYTES || sig.size() != crypto_sign_BYTES
                || crypto_sign_verify_detached(uc(sig), uc(part), size_t(part.size()), uc(id)) != 0) {
                fail(TR("A titkosított kapcsolat nem jött létre: a túloldal nem igazolta magát."));
                return;
            }
            fingerprint_ = fingerprintOf(id);
            const QString before = QSettings().value(pinKey_).toString();
            if (strict_ && !before.isEmpty() && before != fingerprint_) {
                const QString now = fingerprint_;
                conn_ = nullptr;
                c->close();
                c->deleteLater();
                emit identityChanged(before, now);
                emit failed(TR("A playout ujjlenyomata megváltozott (%1).").arg(now));
                return;
            }
            ephemeral(*c->crypto);
            if (crypto_kx_client_session_keys(uc(c->crypto->rxKey), uc(c->crypto->txKey), uc(c->crypto->pk), uc(c->crypto->sk), uc(eph)) != 0) {
                fail(TR("A titkosított kapcsolat nem jött létre: a túloldal nem igazolta magát."));
                return;
            }
            c->transcript = handshakeHash(id, eph, c->crypto->pk, c->nonce);
            const QByteArray head = startOut(*c->crypto);
            c->crypto->outReady = false;
            c->send(QJsonObject{{"t", "key"}, {"eph", b64(c->crypto->pk)}, {"head", b64(head)}});
            c->crypto->outReady = true;
            return;
        }
        if (t == QLatin1String("go") && !c->crypto->inReady) {
            if (!startIn(*c->crypto, unb64(m.value("head")))) {
                fail(TR("A titkosított kapcsolat nem jött létre: a túloldal nem igazolta magát."));
                return;
            }
            c->send(QJsonObject{{"t", "login"}, {"user", user_}, {"role", role_}});
            return;
        }
        if (!c->crypto->inReady) return;                // a kézfogás után nyílt üzenet nem számít
        if (t == QLatin1String("challenge")) {
            const QByteArray salt = QByteArray::fromBase64(m.value("salt").toString().toLatin1());
            const QByteArray key = (!cacheKey_.isEmpty() && salt == cacheSalt_ && password_.isEmpty()) ? cacheKey_ : deriveKey(salt, password_);
            lastSalt_ = salt;
            lastKey_ = key;
            c->send(QJsonObject{{"t", "auth"}, {"mac", QString::fromLatin1(answer(key, "client" + c->nonce + c->transcript).toBase64())}});
            return;
        }
        if (t == QLatin1String("auth")) {
            if (!m.value("ok").toBool()) {
                fail(m.value("error").toString(TR("A belépés nem sikerült.")));
                return;
            }
            if (!sameBytes(unb64(m.value("proof")), answer(lastKey_, "server" + c->nonce + c->transcript))) {
                fail(TR("A túloldal nem ismeri a jelszót, ezért nem ez a playout."));
                return;
            }
            {
                QSettings st;
                const QString before = st.value(pinKey_).toString();
                if (!before.isEmpty() && before != fingerprint_)
                    elog::warning(QStringLiteral("Távoli kapcsolat"), QStringLiteral("A playout ujjlenyomata megváltozott: %1 → %2 (a jelszót igazolta)").arg(before, fingerprint_));
                if (before != fingerprint_) st.setValue(pinKey_, fingerprint_);
            }
            info_ = m.value("info").toObject();
            c->authenticated = true;
            wasReady_ = true;
            perms_.clear();
            for (const QJsonValue &v : m.value("perms").toArray()) perms_ << v.toString();
            if (keepAlive_) {
                auto *ping = new QTimer(c);
                ping->setInterval(4000);
                connect(ping, &QTimer::timeout, c, [this, c, s] {
                    if (conn_ != c) return;
                    if (heard_.elapsed() > 16000 && c->waiting() == 0) {
                        s->abort();                      // néma kapcsolat (kihúzott kábel, alvó gép)
                        return;
                    }
                    pingSent_.restart();
                    c->send(QJsonObject{{"t", "ping"}});
                });
                ping->start();
            }
            emit loggedIn(version_);
            return;
        }
        if (t == QLatin1String("pong")) {
            rtt_ = int(pingSent_.elapsed());
            emit pinged(rtt_);
            return;
        }
        if (c->authenticated) emit message(m, blob);
    });
    connect(c, &Connection::closed, this, [this, c, s] {
        if (conn_ != c) return;
        const QString reason = s->errorString();
        conn_ = nullptr;
        c->deleteLater();
        if (wasReady_) {
            elog::error(QStringLiteral("Távoli kapcsolat"), TR("A kapcsolat megszakadt: %1").arg(reason));
            emit lost(reason);
        } else {
            elog::warning(QStringLiteral("Távoli kapcsolat"), TR("Nem sikerült csatlakozni: %1").arg(reason));
            emit failed(TR("Nem sikerült csatlakozni: %1").arg(reason));
        }
    });
    s->connectToHost(host, port);
    // Ha 8 másodperc alatt nincs belépés, feladjuk.
    QTimer::singleShot(8000, c, [this, c, s] {
        if (conn_ == c && !c->authenticated) {
            conn_ = nullptr;
            s->abort();
            c->deleteLater();
            emit failed(TR("Nem sikerült csatlakozni: nem válaszol (rossz cím vagy port, tűzfal, vagy nincs bekapcsolva a távoli szerkesztés)."));
        }
    });
}

void Client::disconnectFromHost()
{
    if (!conn_) return;
    Connection *c = conn_;
    conn_ = nullptr;
    c->close();
    c->deleteLater();
}

void Client::acceptIdentity(const QString &host, quint16 port, const QString &fingerprint)
{
    QSettings().setValue(QStringLiteral("remotePins/%1_%2").arg(host.trimmed().toLower()).arg(port), fingerprint);
}

int Client::sendOp(const QString &op, QJsonObject args, const QByteArray &blob)
{
    if (!ready()) return 0;
    const int id = nextId_++;
    args.insert("t", "op");
    args.insert("op", op);
    args.insert("id", id);
    conn_->send(args, blob);
    return id;
}

} // namespace remote
