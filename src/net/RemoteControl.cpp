#include "i18n.h"
#include "RemoteControl.h"
#include "core/ErrorLog.h"

#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QHostInfo>
#include <QJsonDocument>
#include <QLocale>
#include <QMessageAuthenticationCode>
#include <QNetworkInterface>
#include <QRegularExpression>
#include <QSaveFile>
#include <QSet>
#include <QSettings>
#include <QStandardPaths>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTimer>
#include <QUrlQuery>
#include <QUuid>
#include <climits>
#include <utility>

#include <sodium.h>

using namespace remotectl;

namespace {

const QString kArea = QStringLiteral("Távoli vezérlés");
constexpr int kMaxHeader = 8192, kMaxBody = 8192, kMaxConnections = 64, kMaxPerPeer = 16;
const char kAlphabet[] = "23456789ABCDEFGHJKMNPQRSTUVWXYZ";   // 31 jel: nincs 0/O, 1/I/L
constexpr int kAlphabetSize = 31;

QByteArray b64u(const QByteArray &raw) { return raw.toBase64(QByteArray::Base64UrlEncoding | QByteArray::OmitTrailingEquals); }

QByteArray unb64u(const QString &s, int bytes)
{
    static const QRegularExpression re(QStringLiteral("^[A-Za-z0-9_-]+$"));
    if (!re.match(s).hasMatch()) return {};
    const auto r = QByteArray::fromBase64Encoding(s.toLatin1(), QByteArray::Base64UrlEncoding | QByteArray::AbortOnBase64DecodingErrors);
    return r && r.decoded.size() == bytes ? r.decoded : QByteArray();
}

QByteArray hmac(const QString &secret, const QString &text)
{
    return QMessageAuthenticationCode::hash(text.toUtf8(), secret.toUtf8(), QCryptographicHash::Sha256);
}

qint64 nowMs() { return QDateTime::currentMSecsSinceEpoch(); }

QString keyPath()
{
    return QDir(QStandardPaths::writableLocation(QStandardPaths::AppConfigLocation)).filePath(QStringLiteral("remote-control.key"));
}

bool workspaceRead(const QString &cmd)
{
    return cmd == QLatin1String("version-list") || cmd == QLatin1String("version-compare") ||
           cmd == QLatin1String("correction-preview") || cmd == QLatin1String("schedule-hour") ||
           cmd == QLatin1String("report-hour");
}

int rightFor(const QString &cmd)
{
    if (cmd == QLatin1String("search") || cmd == QLatin1String("logout")) return View;
    if (workspaceRead(cmd) || cmd == QLatin1String("version-restore") || cmd == QLatin1String("correction-apply") ||
        cmd == QLatin1String("add") || cmd == QLatin1String("move") || cmd == QLatin1String("remove") || cmd == QLatin1String("undo") ||
        cmd == QLatin1String("park") || cmd == QLatin1String("restore"))
        return Playlist;
    if (cmd == QLatin1String("next") || cmd == QLatin1String("auto") || cmd == QLatin1String("mode") || cmd == QLatin1String("cart")) return Live;
    if (cmd == QLatin1String("stop")) return Stop;
    return 0;
}

bool isInt(const QJsonValue &v, qint64 min, qint64 max)
{
    if (!v.isDouble()) return false;
    const double d = v.toDouble();
    return d >= double(min) && d <= double(max) && d == double(qint64(d));
}

// Csak a parancs saját, előre rögzített argumentumai, a megengedett típussal és tartománnyal.
bool validArgs(const QString &cmd, const QJsonObject &a, QString *why)
{
    auto keys = [&](std::initializer_list<const char *> allowed) {
        QSet<QString> want;
        for (const char *k : allowed) want.insert(QLatin1String(k));
        for (const QString &k : a.keys())
            if (!want.contains(k)) return false;
        return a.size() == want.size();
    };
    auto rows = [&](const QJsonValue &v) {
        if (!v.isArray()) return false;
        const QJsonArray arr = v.toArray();
        if (arr.isEmpty() || arr.size() > 50) return false;
        QSet<int> ids;
        for (const QJsonValue &x : arr) {
            if (!isInt(x, 1, INT_MAX) || ids.contains(x.toInt())) return false;
            ids.insert(x.toInt());
        }
        return true;
    };
    const bool hour = isInt(a.value("hour"), 1900010100, 2147123123);
    const auto identifier = [](const QJsonValue &v) {
        static const QRegularExpression uuid(QStringLiteral("^[0-9a-f]{8}(-[0-9a-f]{4}){3}-[0-9a-f]{12}$"));
        return v.isString() && uuid.match(v.toString()).hasMatch();
    };
    bool ok = false;
    if (cmd == QLatin1String("version-list") || cmd == QLatin1String("correction-preview") ||
        cmd == QLatin1String("schedule-hour") || cmd == QLatin1String("report-hour")) {
        ok = keys({"hour"}) && hour;
    } else if (cmd == QLatin1String("version-compare")) {
        const auto base = a.value("base");
        ok = keys({"hour", "target", "base"}) && hour && identifier(a.value("target")) &&
             (identifier(base) || (base.isString() && base.toString().isEmpty()));
    } else if (cmd == QLatin1String("version-restore")) {
        static const QRegularExpression revision(QStringLiteral("^[0-9a-f]{64}$"));
        ok = keys({"hour", "target", "expected"}) && hour && identifier(a.value("target")) &&
             a.value("expected").isString() && revision.match(a.value("expected").toString()).hasMatch();
    } else if (cmd == QLatin1String("correction-apply")) {
        ok = keys({"hour", "proposal"}) && hour && identifier(a.value("proposal"));
    } else if (cmd == QLatin1String("search")) {
        static const QRegularExpression id(QStringLiteral("^[A-Za-z0-9]{1,32}$"));
        const QString q = a.value("q").toString().trimmed();
        ok = keys({"q", "id"}) && a.value("q").isString() && !q.isEmpty() && a.value("q").toString().size() <= 100
             && id.match(a.value("id").toString()).hasMatch();
    } else if (cmd == QLatin1String("add")) {
        ok = keys({"item", "where"}) && isInt(a.value("item"), 1, INT_MAX)
             && (a.value("where") == QLatin1String("end") || a.value("where") == QLatin1String("next"));
    } else if (cmd == QLatin1String("move")) {
        const QJsonValue w = a.value("where");
        ok = keys({"rows", "where"}) && rows(a.value("rows"))
             && (w == QLatin1String("end") || w == QLatin1String("next") || isInt(w, 1, INT_MAX));
    } else if (cmd == QLatin1String("remove") || cmd == QLatin1String("park") || cmd == QLatin1String("restore")) {
        ok = keys({"rows"}) && rows(a.value("rows"));
    } else if (cmd == QLatin1String("undo") || cmd == QLatin1String("next") || cmd == QLatin1String("stop") || cmd == QLatin1String("logout")) {
        ok = a.isEmpty();
    } else if (cmd == QLatin1String("auto")) {
        ok = keys({"on"}) && a.value("on").isBool();
    } else if (cmd == QLatin1String("mode")) {
        ok = keys({"kind"}) && isInt(a.value("kind"), 0, 2);
    } else if (cmd == QLatin1String("cart")) {
        ok = keys({"wall", "slot"}) && isInt(a.value("wall"), 1, INT_MAX) && isInt(a.value("slot"), 0, 255);
    }
    if (!ok && why) *why = TR("hibás argumentumok");
    return ok;
}

} // namespace

QString remotectl::rightsText(int rights)
{
    QStringList out;
    if (rights & View) out << TR("Nézés");
    if (rights & Playlist) out << TR("Playlist");
    if (rights & Live) out << TR("Élő vezérlés");
    if (rights & Stop) out << TR("Megállítás");
    return out.join(QStringLiteral(", "));
}

QString remotectl::formatCode(const QString &code)
{
    QStringList parts;
    for (int i = 0; i < code.size(); i += 4) parts << code.mid(i, 4);
    return parts.join(QLatin1Char('-'));
}

bool remotectl::addressIn(const QHostAddress &a, const QString &cidr)
{
    const QPair<QHostAddress, int> net = QHostAddress::parseSubnet(cidr.trimmed());
    if (net.first.isNull()) return false;
    QHostAddress addr = a;
    bool ok = false;
    const quint32 v4 = a.toIPv4Address(&ok);   // ::ffff:10.0.0.5 → 10.0.0.5
    if (ok) addr = QHostAddress(v4);
    return addr.isInSubnet(net);
}

RemoteControl::RemoteControl(QObject *parent) : QObject(parent)
{
    if (sodium_init() < 0) elog::error(kArea, TR("A titkosító könyvtár (libsodium) nem indult el."));
    uptime_.start();
    loadDevices();
    configure();
}

RemoteControl::~RemoteControl()
{
    if (!sk_.isEmpty()) sodium_memzero(sk_.data(), size_t(sk_.size()));
}

QStringList RemoteControl::defaultNetworks()
{
    return {QStringLiteral("127.0.0.0/8"),   QStringLiteral("::1/128"),       QStringLiteral("10.0.0.0/8"),
            QStringLiteral("172.16.0.0/12"), QStringLiteral("192.168.0.0/16"), QStringLiteral("100.64.0.0/10"),
            QStringLiteral("fc00::/7")};
}

RemoteControl::Config RemoteControl::loadConfig()
{
    QSettings s;
    Config c;
    c.enabled = s.value("remotectl/enabled", false).toBool();
    c.port = std::clamp(s.value("remotectl/port", 8770).toInt(), 1024, 65535);
    c.listen = s.value("remotectl/listen").toString();
    c.networks = s.value("remotectl/networks", defaultNetworks()).toStringList();
    c.hostNames = s.value("remotectl/hostNames").toStringList();
    c.windowSec = std::clamp(s.value("remotectl/windowSec", 15).toInt(), 5, 60);
    c.perMinute = std::clamp(s.value("remotectl/perMinute", 30).toInt(), 1, 300);
    c.killKey = s.value("remotectl/killKey", c.killKey).toString();
    return c;
}

void RemoteControl::saveConfig(const Config &c)
{
    QSettings s;
    s.setValue("remotectl/enabled", c.enabled);
    s.setValue("remotectl/port", c.port);
    s.setValue("remotectl/listen", c.listen.trimmed());
    s.setValue("remotectl/networks", c.networks);
    s.setValue("remotectl/hostNames", c.hostNames);
    s.setValue("remotectl/windowSec", c.windowSec);
    s.setValue("remotectl/perMinute", c.perMinute);
    s.setValue("remotectl/killKey", c.killKey);
}

void RemoteControl::configure()
{
    const bool was = server_ && server_->isListening();
    cfg_ = loadConfig();
    stateEpoch_ = QUuid::createUuid().toString(QUuid::WithoutBraces);
    sessionClock_.start();
    stateSeq_ = 0;
    workspace_.clear();
    dirty_ = true;
    for (Device &d : devices_) d.snapshots = {};
    if (server_) {
        server_->close();
        server_->deleteLater();
        server_ = nullptr;
    }
    for (QTcpSocket *s : buffers_.keys()) s->abort();
    buffers_.clear();
    perPeer_.clear();
    open_ = 0;
    serverError_.clear();
    if (cfg_.enabled) {
        QString err;
        if (!loadKey(&err)) {
            serverError_ = err;
        } else {
            server_ = new QTcpServer(this);
            server_->setMaxPendingConnections(32);
            const QHostAddress addr = cfg_.listen.isEmpty() ? QHostAddress(QHostAddress::Any) : QHostAddress(cfg_.listen);
            if (addr.isNull() || !server_->listen(addr, quint16(cfg_.port))) {
                serverError_ = TR("A szerver nem indult el (%1:%2): %3")
                                   .arg(cfg_.listen.isEmpty() ? QStringLiteral("*") : cfg_.listen)
                                   .arg(cfg_.port)
                                   .arg(addr.isNull() ? TR("hibás cím") : server_->errorString());
                server_->deleteLater();
                server_ = nullptr;
            } else {
                connect(server_, &QTcpServer::newConnection, this, &RemoteControl::onConnection);
                elog::info(kArea, TR("Bekapcsolva: %1").arg(urls().join(QStringLiteral(", "))));
            }
        }
        if (!serverError_.isEmpty()) elog::warning(kArea, serverError_);
    } else {
        if (was) elog::info(kArea, TR("Kikapcsolva."));
        if (live_) setLive(false);
        if (pairing_.state == Pairing::Open || pairing_.state == Pairing::Requested) cancelPairing();
    }
    emit statusChanged();
}

QStringList RemoteControl::urls() const
{
    QStringList out;
    if (!cfg_.listen.isEmpty()) return {QStringLiteral("http://%1:%2/").arg(cfg_.listen).arg(cfg_.port)};
    for (const QHostAddress &a : QNetworkInterface::allAddresses()) {
        if (a.isLoopback() || a.isLinkLocal() || a.protocol() != QAbstractSocket::IPv4Protocol) continue;
        out << QStringLiteral("http://%1:%2/").arg(a.toString()).arg(cfg_.port);
    }
    return out;
}

bool RemoteControl::running() const { return server_ && server_->isListening(); }

QString RemoteControl::statusText() const
{
    if (!cfg_.enabled) return TR("Kikapcsolva");
    if (!serverError_.isEmpty()) return serverError_;
    if (!running()) return TR("Nem fut");
    const QStringList u = urls();
    return TR("Fut · a böngészőben: %1").arg(u.isEmpty() ? TR("(nincs hálózati cím)") : u.join(QStringLiteral("  ")));
}

void RemoteControl::disableAll()
{
    Config c = loadConfig();
    c.enabled = false;
    saveConfig(c);
    configure();
    elog::warning(kArea, TR("Minden távoli vezérlés letiltva (a stúdióból)."));
    addLog(QString(), TR("minden távoli vezérlés letiltva"), true);
}

void RemoteControl::setLive(bool on)
{
    if (live_ == on) return;
    live_ = on;
    for (Device &d : devices_) d.snapshots = {};
    dirty_ = true;
    addLog(QString(), on ? TR("Távoli élő: bekapcsolva") : TR("Távoli élő: kikapcsolva"), true);
    emit liveChanged(on);
    emit statusChanged();
}

// ---- Kulcs --------------------------------------------------------------------------------------------------------

bool RemoteControl::loadKey(QString *error)
{
    if (!sk_.isEmpty()) return true;
    QFile f(keyPath());
    if (f.open(QIODevice::ReadOnly)) {
        const QByteArray raw = QByteArray::fromBase64(f.readAll().trimmed());
        if (raw.size() == crypto_sign_SECRETKEYBYTES) {
            sk_ = raw;
            pk_ = raw.right(crypto_sign_PUBLICKEYBYTES);   // a libsodium titkos kulcsa a nyilvánosat is tartalmazza
            return true;
        }
        if (error) *error = TR("Az Éter kulcsfájlja sérült: %1").arg(QDir::toNativeSeparators(keyPath()));
        return false;
    }
    // Első bekapcsolás: új kulcspár, csak a tulajdonos olvashatja.
    QByteArray pk(crypto_sign_PUBLICKEYBYTES, 0), sk(crypto_sign_SECRETKEYBYTES, 0);
    crypto_sign_keypair(reinterpret_cast<unsigned char *>(pk.data()), reinterpret_cast<unsigned char *>(sk.data()));
    QDir().mkpath(QFileInfo(keyPath()).absolutePath());
    QSaveFile out(keyPath());
    if (!out.open(QIODevice::WriteOnly) || out.write(sk.toBase64()) < 0 || !out.commit()) {
        if (error) *error = TR("Az Éter kulcsa nem menthető: %1").arg(QDir::toNativeSeparators(keyPath()));
        return false;
    }
    QFile::setPermissions(keyPath(), QFileDevice::ReadOwner | QFileDevice::WriteOwner);
    sk_ = sk;
    pk_ = pk;
    elog::info(kArea, TR("Új Éter kulcs készült."));
    return true;
}

bool RemoteControl::renewKey(QString *error)
{
    if (!sk_.isEmpty()) sodium_memzero(sk_.data(), size_t(sk_.size()));
    sk_.clear();
    pk_.clear();
    QFile::remove(keyPath());
    if (!loadKey(error)) return false;
    devices_.clear();
    saveDevices();
    dirty_ = true;
    addLog(QString(), TR("új Éter kulcs: minden eszközt újra kell párosítani"), true);
    emit devicesChanged();
    return true;
}

QString RemoteControl::publicKey() const { return QString::fromLatin1(b64u(pk_)); }

QByteArray RemoteControl::sign(const QByteArray &message) const
{
    QByteArray sig(crypto_sign_BYTES, 0);
    crypto_sign_detached(reinterpret_cast<unsigned char *>(sig.data()), nullptr, reinterpret_cast<const unsigned char *>(message.constData()),
                         quint64(message.size()), reinterpret_cast<const unsigned char *>(sk_.constData()));
    return sig;
}

// ---- Eszközök -----------------------------------------------------------------------------------------------------

void RemoteControl::loadDevices()
{
    devices_.clear();
    const QJsonArray arr = QJsonDocument::fromJson(QSettings().value("remotectl/devices").toByteArray()).array();
    for (const QJsonValue &v : arr) {
        const QJsonObject o = v.toObject();
        Device d;
        d.id = o.value("id").toString();
        d.name = o.value("name").toString();
        d.pub = o.value("pub").toString();
        d.rights = o.value("rights").toInt(View) & (View | Playlist | Live | Stop);
        d.seq = qint64(o.value("seq").toDouble());
        d.added = qint64(o.value("added").toDouble());
        d.lastSeen = qint64(o.value("seen").toDouble());
        d.blocked = o.value("blocked").toBool();
        if (unb64u(d.pub, crypto_sign_PUBLICKEYBYTES).isEmpty() || d.id.size() != 12) continue;
        devices_.push_back(d);
    }
}

bool RemoteControl::saveDevices(bool verify)
{
    QJsonArray arr;
    for (const Device &d : devices_)
        arr.append(QJsonObject{{"id", d.id}, {"name", d.name}, {"pub", d.pub}, {"rights", d.rights}, {"seq", double(d.seq)},
                               {"added", double(d.added)}, {"seen", double(d.lastSeen)}, {"blocked", d.blocked}});
    QSettings settings;
    settings.setValue("remotectl/devices", QJsonDocument(arr).toJson(QJsonDocument::Compact));
    if (verify) settings.sync();
    return settings.status() == QSettings::NoError;
}

Device *RemoteControl::device(const QString &id)
{
    for (Device &d : devices_)
        if (d.id == id) return &d;
    return nullptr;
}

void RemoteControl::setRights(const QString &id, int rights)
{
    if (Device *d = device(id)) {
        d->rights = rights & (View | Playlist | Live | Stop);
        d->snapshots = {};
        workspace_.remove(id);
        saveDevices();
        dirty_ = true;
        addLog(d->name, TR("jogok: %1").arg(rightsText(d->rights)), true);
        emit devicesChanged();
    }
}

void RemoteControl::setBlocked(const QString &id, bool blocked)
{
    if (Device *d = device(id)) {
        d->blocked = blocked;
        d->snapshots = {};
        workspace_.remove(id);
        saveDevices();
        dirty_ = true;
        addLog(d->name, blocked ? TR("letiltva") : TR("újra engedélyezve"), true);
        emit devicesChanged();
    }
}

bool RemoteControl::removeDevice(const QString &id)
{
    for (int i = 0; i < devices_.size(); ++i) {
        if (devices_[i].id != id) continue;
        const auto name = devices_[i].name;
        devices_.remove(i);
        search_.remove(id);
        workspace_.remove(id);
        const bool saved = saveDevices(true);
        const auto message = saved ? TR("Eszköz visszavonva") : TR("Az eszköz visszavonását nem sikerült menteni.");
        addLog(name, message, saved);
        if (!saved) elog::warning(kArea, message);
        dirty_ = true;
        emit devicesChanged();
        return saved;
    }
    return false;
}

int RemoteControl::activeDevices() const
{
    int n = 0;
    for (const Device &d : devices_)
        if (!d.blocked && d.lastSeen > nowMs() - 5 * 60 * 1000) ++n;
    return n;
}
// ---- Párosítás ----------------------------------------------------------------------------------------------------

QString RemoteControl::openPairing(const QString &name, int rights, QString *error)
{
    if (!running()) {
        if (error) *error = TR("Előbb kapcsold be a távoli vezérlést (és nyomd meg az Alkalmazást).");
        return {};
    }
    QString code;
    for (int i = 0; i < 16; ++i) code += QLatin1Char(kAlphabet[randombytes_uniform(kAlphabetSize)]);
    pairing_ = Pairing();
    pairing_.state = Pairing::Open;
    pairing_.code = code;
    pairing_.slot = code.left(4);
    pairing_.secret = code.mid(4);
    pairing_.name = name.trimmed();
    pairing_.rights = rights;
    pairing_.expires = QDateTime::currentSecsSinceEpoch() + 600;
    emit pairingChanged();
    return formatCode(code);
}

void RemoteControl::cancelPairing()
{
    pairing_ = Pairing();
    emit pairingChanged();
}

void RemoteControl::approvePairing(bool approve)
{
    if (pairing_.state != Pairing::Requested) return;
    if (approve) {
        const QByteArray raw = unb64u(pairing_.devicePub, crypto_sign_PUBLICKEYBYTES);
        Device d;
        d.id = QString::fromLatin1(QCryptographicHash::hash(raw, QCryptographicHash::Sha256).toHex().left(12));
        d.name = pairing_.name.isEmpty() ? pairing_.deviceName : pairing_.name;
        d.pub = pairing_.devicePub;
        d.rights = pairing_.rights;
        d.added = nowMs();
        removeDevice(d.id);
        devices_.push_back(d);
        saveDevices();
        dirty_ = true;
        addLog(d.name, TR("párosítva (%1)").arg(rightsText(d.rights)), true);
        elog::info(kArea, TR("Új eszköz párosítva: %1 (%2)").arg(d.name, rightsText(d.rights)));
        emit devicesChanged();
    }
    pairing_.state = approve ? Pairing::Done : Pairing::Failed;
    if (!approve) pairing_.error = TR("Elutasítva.");
    emit pairingChanged();
}
// ---- A beépített szerver -------------------------------------------------------------------------------------------
// Szándékosan kicsi és szigorú: egy kérés kapcsolatonként, legfeljebb 8 KB fejléc és 8 KB törzs, 10 mp alatt;
// csak GET és POST; nincs chunked átvitel, nincs fájlkiszolgálás útvonal alapján (az oldal négy rögzített erőforrás).

bool RemoteControl::allowedPeer(const QHostAddress &a) const
{
    for (const QString &n : cfg_.networks)
        if (addressIn(a, n)) return true;
    return false;
}

// A DNS-átkötés ellen: csak IP-cím, localhost, a gép neve vagy a beállított név lehet a Host fejlécben.
bool RemoteControl::allowedHost(const QByteArray &hostHeader) const
{
    QString host = QString::fromLatin1(hostHeader).trimmed().toLower();
    if (host.startsWith(QLatin1Char('['))) host = host.mid(1, host.indexOf(QLatin1Char(']')) - 1);
    else if (host.count(QLatin1Char(':')) == 1) host = host.section(QLatin1Char(':'), 0, 0);
    if (host.isEmpty()) return false;
    if (!QHostAddress(host).isNull() || host == QLatin1String("localhost")) return true;
    const QString me = QHostInfo::localHostName().toLower();
    if (host == me || host == me.section(QLatin1Char('.'), 0, 0) || host.section(QLatin1Char('.'), 0, 0) == me) return true;
    for (const QString &n : cfg_.hostNames)
        if (host == n.trimmed().toLower()) return true;
    return false;
}

bool RemoteControl::rateOk(const QString &key, int perMinute)
{
    const qint64 now = nowMs();
    QVector<qint64> &times = rate_[key];
    while (!times.isEmpty() && times.first() < now - 60000) times.removeFirst();
    if (times.size() >= perMinute) return false;
    times.push_back(now);
    return true;
}

void RemoteControl::onConnection()
{
    while (server_ && server_->hasPendingConnections()) {
        QTcpSocket *s = server_->nextPendingConnection();
        const QString peer = s->peerAddress().toString();
        if (!allowedPeer(s->peerAddress()) || open_ >= kMaxConnections || perPeer_.value(peer) >= kMaxPerPeer) {
            elog::writeKeyed(elog::Warning, kArea, TR("Kapcsolat elutasítva: %1 (nem engedélyezett hálózat vagy túl sok kapcsolat)").arg(peer),
                             QStringLiteral("remotectl-peer-") + peer, 10 * 60 * 1000);
            s->abort();
            s->deleteLater();
            continue;
        }
        buffers_.insert(s, QByteArray());
        ++perPeer_[peer];
        ++open_;
        s->setProperty("counted", true);
        auto *deadline = new QTimer(s);
        deadline->setSingleShot(true);
        connect(deadline, &QTimer::timeout, s, [s] { s->abort(); });
        deadline->start(10000);
        connect(s, &QTcpSocket::readyRead, this, [this, s] { onReadable(s); });
        connect(s, &QTcpSocket::disconnected, this, [this, s, peer] {
            buffers_.remove(s);
            if (!s->property("counted").toBool()) return;
            s->setProperty("counted", false);   // egyszer
            if (--perPeer_[peer] <= 0) perPeer_.remove(peer);
            --open_;
            s->deleteLater();
        });
        connect(s, &QAbstractSocket::errorOccurred, this, [s](QAbstractSocket::SocketError) { s->abort(); });
    }
}

void RemoteControl::onReadable(QTcpSocket *s)
{
    if (!buffers_.contains(s)) return;
    QByteArray &buf = buffers_[s];
    buf += s->readAll();
    auto fail = [&](int status) {
        Response r;
        r.status = status;
        r.body = QJsonDocument(QJsonObject{{"error", status}}).toJson(QJsonDocument::Compact);
        send(s, r);
    };
    const qsizetype end = buf.indexOf("\r\n\r\n");
    if (end < 0) {
        if (buf.size() > kMaxHeader) fail(431);
        return;
    }
    if (end > kMaxHeader) return fail(431);
    Request rq;
    rq.peer = s->peerAddress();
    const QList<QByteArray> lines = buf.left(end).split('\n');
    const QList<QByteArray> first = lines.value(0).trimmed().split(' ');
    if (first.size() != 3 || !first[2].startsWith("HTTP/1.")) return fail(400);
    rq.method = QString::fromLatin1(first[0]);
    const QByteArray target = first[1];
    if (rq.method != QLatin1String("GET") && rq.method != QLatin1String("POST")) return fail(405);
    if (!target.startsWith('/') || target.size() > 1024) return fail(400);
    const qsizetype q = target.indexOf('?');
    rq.path = QString::fromLatin1(q < 0 ? target : target.left(q));
    rq.query = QString::fromLatin1(q < 0 ? QByteArray() : target.mid(q + 1));
    for (int i = 1; i < lines.size(); ++i) {
        const QByteArray line = lines[i].trimmed();
        const qsizetype c = line.indexOf(':');
        if (c <= 0) return fail(400);
        const QByteArray name = line.left(c).trimmed().toLower();
        if (rq.headers.contains(name)) return fail(400);   // kétszer ugyanaz a fejléc: gyanús
        rq.headers.insert(name, line.mid(c + 1).trimmed());
    }
    if (rq.headers.contains("transfer-encoding")) return fail(501);
    bool okLen = true;
    const qint64 len = rq.headers.contains("content-length") ? rq.headers.value("content-length").toLongLong(&okLen) : 0;
    if (!okLen || len < 0 || len > kMaxBody) return fail(413);
    if (buf.size() < end + 4 + len) return;   // a törzs még jön
    rq.body = buf.mid(end + 4, len);
    if (!allowedHost(rq.headers.value("host"))) return fail(421);
    // Másik oldalról indított kérés (a böngésző az Origin fejlécben jelzi): elutasítva.
    const QByteArray origin = rq.headers.value("origin");
    if (!origin.isEmpty() && origin.toLower() != "http://" + rq.headers.value("host").toLower()) return fail(403);
    if (!rateOk(QStringLiteral("ip:") + rq.peer.toString(), 600)) return fail(429);
    send(s, route(rq));
}

void RemoteControl::send(QTcpSocket *s, const Response &r)
{
    static const QHash<int, QByteArray> reasons{{200, "OK"},          {400, "Bad Request"},     {403, "Forbidden"},
                                                {404, "Not Found"},   {405, "Method Not Allowed"}, {409, "Conflict"},
                                                {413, "Payload Too Large"}, {421, "Misdirected Request"},
                                                {429, "Too Many Requests"}, {431, "Request Header Fields Too Large"},
                                                {501, "Not Implemented"}, {503, "Service Unavailable"}};
    QByteArray out = "HTTP/1.1 " + QByteArray::number(r.status) + ' ' + reasons.value(r.status, "Error") + "\r\n";
    out += "Content-Type: " + r.type + "\r\n";
    out += "Content-Length: " + QByteArray::number(r.body.size()) + "\r\n";
    out += "Cache-Control: no-store\r\nConnection: close\r\nX-Content-Type-Options: nosniff\r\n"
           "Referrer-Policy: no-referrer\r\nX-Frame-Options: DENY\r\nCross-Origin-Resource-Policy: same-origin\r\n";
    if (r.html)
        out += "Content-Security-Policy: default-src 'none'; script-src 'self'; style-src 'self'; connect-src 'self'; "
               "img-src 'self'; manifest-src 'self'; frame-ancestors 'none'; base-uri 'none'; form-action 'none'\r\n";
    out += "\r\n" + r.body;
    buffers_.remove(s);   // a további bájtok nem számítanak
    s->write(out);
    s->disconnectFromHost();
}

RemoteControl::Response RemoteControl::route(const Request &rq)
{
    auto file = [](const char *res, const QByteArray &type) {
        Response r;
        QFile f(QString::fromLatin1(res));
        r.body = f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray();
        r.type = type;
        if (r.body.isEmpty()) r.status = 404;
        return r;
    };
    if (rq.method == QLatin1String("GET")) {
        if (rq.path == QLatin1String("/")) {
            Response r;
            r.html = true;
            r.type = "text/html; charset=utf-8";
            // A stíluslap a színséma szerint változik: a címben a tartalom ujjlenyomata, hogy a böngésző ne a régit használja.
            QByteArray cssTag;
            if (styleFilter) {
                QFile f(QStringLiteral(":/remote/app.css"));
                if (f.open(QIODevice::ReadOnly))
                    cssTag = "-" + QCryptographicHash::hash(styleFilter(f.readAll()), QCryptographicHash::Sha1).toHex().left(8);
            }
            r.body = "<!doctype html>\n<html lang=\"hu\">\n<head>\n<meta charset=\"utf-8\">\n"
                     "<meta name=\"viewport\" content=\"width=device-width, initial-scale=1, viewport-fit=cover\">\n"
                     "<meta name=\"referrer\" content=\"no-referrer\">\n<title>\xC3\x89ter t\xC3\xA1vvez\xC3\xA9rl\xC3\xA9s</title>\n"
                     "<link rel=\"manifest\" href=\"/studio.webmanifest\">\n"
                     "<link rel=\"stylesheet\" href=\"/app.css?v=" ETER_VERSION + cssTag + "\">\n"
                     "<script src=\"/eter-crypto.js?v=" ETER_VERSION "\" defer></script>\n"
                     "<script src=\"/connection.js?v=" ETER_VERSION "-studio331\" defer></script>\n"
                     "<script src=\"/app.js?v=" ETER_VERSION "-studio331\" defer></script>\n</head>\n<body>\n"
                     "<div id=\"app\"><p class=\"boot\">Bet\xC3\xB6lt\xC3\xA9s\xE2\x80\xA6</p></div>\n</body>\n</html>\n";
            return r;
        }
        if (rq.path == QLatin1String("/studio.webmanifest")) return file(":/remote/studio.webmanifest", "application/manifest+json");
        if (rq.path == QLatin1String("/studio-icon.png")) return file(":/remote/studio-icon.png", "image/png");
        if (rq.path == QLatin1String("/connection.js")) return file(":/remote/connection.js", "text/javascript; charset=utf-8");
        if (rq.path == QLatin1String("/app.js")) return file(":/remote/app.js", "text/javascript; charset=utf-8");
        if (rq.path == QLatin1String("/eter-crypto.js")) return file(":/remote/eter-crypto.js", "text/javascript; charset=utf-8");
        if (rq.path == QLatin1String("/app.css")) {
            Response r = file(":/remote/app.css", "text/css; charset=utf-8");
            if (styleFilter && r.status != 404) r.body = styleFilter(r.body);
            return r;
        }
        if (rq.path == QLatin1String("/api/pair-status")) return apiPairStatus(rq);
        if (rq.path == QLatin1String("/api/state")) return apiState(rq);
    } else {
        if (rq.path == QLatin1String("/api/pair")) return apiPair(rq);
        if (rq.path == QLatin1String("/api/cmd")) return apiCmd(rq);
    }
    Response r;
    r.status = rq.method == QLatin1String("POST") ? 405 : 404;
    r.body = "{}";
    return r;
}

RemoteControl::Response RemoteControl::apiPair(const Request &rq)
{
    auto reply = [](int status, const QJsonObject &o) {
        Response r;
        r.status = status;
        r.body = QJsonDocument(o).toJson(QJsonDocument::Compact);
        return r;
    };
    if (!rateOk(QStringLiteral("pair:") + rq.peer.toString(), 10)) return reply(429, {{"error", "rate"}});
    const QJsonObject b = QJsonDocument::fromJson(rq.body).object();
    const QString slot = b.value("slot").toString().toUpper(), name = b.value("name").toString().left(60);
    const QString pub = b.value("pub").toString(), macText = b.value("mac").toString();
    static const QRegularExpression ctrl(QStringLiteral("[\\x00-\\x1f\\x7f]"));
    if (pairing_.state != Pairing::Open || slot != pairing_.slot || QDateTime::currentSecsSinceEpoch() > pairing_.expires)
        return reply(404, {{"error", "code"}, {"message", TR("A kód nem érvényes (lejárt, már felhasználták vagy elgépelték).")}});
    const QByteArray mac = unb64u(macText, 32);
    const QByteArray want = hmac(pairing_.secret, QStringLiteral("ETR1 pair-dev\n%1\n%2\n%3").arg(slot, pub, name));
    if (mac.isEmpty() || unb64u(pub, crypto_sign_PUBLICKEYBYTES).isEmpty() || ctrl.match(name).hasMatch()
        || sodium_memcmp(mac.constData(), want.constData(), 32) != 0) {
        // Rossz kód (elgépelés vagy próbálkozás): a kód elhasználódott.
        pairing_.state = Pairing::Failed;
        pairing_.error = TR("A böngésző rossz kódot küldött. Kérj új kódot.");
        elog::warning(kArea, TR("Párosítás: rossz kód érkezett (%1).").arg(rq.peer.toString()));
        addLog(name, TR("párosítás: rossz kód"), false);
        emit pairingChanged();
        return reply(403, {{"error", "code"}, {"message", TR("A kód nem érvényes (lejárt, már felhasználták vagy elgépelték).")}});
    }
    const QString epub = publicKey();
    const QByteArray mac2 = hmac(pairing_.secret, QStringLiteral("ETR1 pair-eter\n%1\n%2\n%3").arg(slot, epub, pub));
    const QByteArray h = QCryptographicHash::hash(QStringLiteral("ETR1 check\n%1\n%2").arg(epub, pub).toUtf8(), QCryptographicHash::Sha256);
    const quint32 n = (quint32(quint8(h[0])) << 24) | (quint32(quint8(h[1])) << 16) | (quint32(quint8(h[2])) << 8) | quint32(quint8(h[3]));
    const QString digits = QStringLiteral("%1").arg(n % 1000000000u, 9, 10, QLatin1Char('0'));
    pairing_.check = digits.left(3) + QLatin1Char(' ') + digits.mid(3, 3) + QLatin1Char(' ') + digits.mid(6);
    pairing_.deviceName = name;
    pairing_.devicePub = pub;
    pairing_.requestMac = macText;
    pairing_.state = Pairing::Requested;
    emit pairingChanged();
    return reply(200, {{"pub", epub}, {"mac", QString::fromLatin1(b64u(mac2))}});
}

RemoteControl::Response RemoteControl::apiPairStatus(const Request &rq)
{
    const QUrlQuery q(rq.query);
    Response r;
    if (pairing_.slot.isEmpty() || q.queryItemValue("slot").toUpper() != pairing_.slot || pairing_.requestMac.isEmpty()
        || q.queryItemValue("mac") != pairing_.requestMac) {
        r.status = 404;
        r.body = "{}";
        return r;
    }
    QString st = QStringLiteral("waiting");
    if (pairing_.state == Pairing::Done) st = QStringLiteral("approved");
    else if (pairing_.state == Pairing::Failed || pairing_.state == Pairing::None) st = QStringLiteral("rejected");
    else if (QDateTime::currentSecsSinceEpoch() > pairing_.expires) st = QStringLiteral("expired");
    r.body = QJsonDocument(QJsonObject{{"state", st}}).toJson(QJsonDocument::Compact);
    return r;
}

RemoteControl::Response RemoteControl::apiCmd(const Request &rq)
{
    Response r;
    const QJsonObject b = QJsonDocument::fromJson(rq.body).object();
    const Result res = handleCommand(b.value("payload").toString(), b.value("sig").toString());
    // A végleges eredmény az aláírt állapotban megy vissza; ez itt csak a gyors visszajelzés.
    r.body = QJsonDocument(QJsonObject{{"received", true}}).toJson(QJsonDocument::Compact);
    Q_UNUSED(res);
    return r;
}

RemoteControl::Response RemoteControl::apiState(const Request &rq)
{
    Response r;
    const QString dev = QString::fromLatin1(rq.headers.value("x-eter-dev"));
    const QByteArray ts = rq.headers.value("x-eter-ts");
    const QString sigText = QString::fromLatin1(rq.headers.value("x-eter-sig"));
    Device *d = device(dev);
    const QByteArray challenge = rq.headers.value("x-eter-challenge");
    const QByteArray nonce = unb64u(QString::fromLatin1(challenge), 16);
    const QByteArray pub = d ? unb64u(d->pub, crypto_sign_PUBLICKEYBYTES) : QByteArray();
    bool okTs = false;
    const qint64 t = ts.toLongLong(&okTs);
    const QByteArray sig = unb64u(sigText, crypto_sign_BYTES);
    const QByteArray msg = "ETR1 read\n" + dev.toLatin1() + '\n' + ts + '\n' + challenge;
    const qint64 now = nowMs();
    if (!d || !(d->rights & View) || d->blocked || sk_.size() != crypto_sign_SECRETKEYBYTES || pub.isEmpty() || nonce.isEmpty() || !okTs ||
        t < now - 60000 || t > now + 60000 || sig.isEmpty()
        || crypto_sign_verify_detached(reinterpret_cast<const unsigned char *>(sig.constData()),
                                       reinterpret_cast<const unsigned char *>(msg.constData()), quint64(msg.size()),
                                       reinterpret_cast<const unsigned char *>(pub.constData())) != 0) {
        r.status = 403;
        r.body = QJsonDocument(QJsonObject{{"error", "device"}, {"message", TR("Ez az eszköz nincs párosítva (vagy letiltották).")}}).toJson(QJsonDocument::Compact);
        return r;
    }
    d->lastSeen = now;
    r.body = QJsonDocument(signedState(*d, QString::fromLatin1(challenge))).toJson(QJsonDocument::Compact);
    return r;
}

// ---- Állapot ------------------------------------------------------------------------------------------------------

void RemoteControl::stateChanged() { dirty_ = true; }

QJsonObject RemoteControl::issueSnapshot(Device &d)
{
    const qint64 seq = ++stateSeq_;
    d.snapshots.issue(seq, sessionClock_.elapsed());
    return QJsonObject{{"epoch", stateEpoch_}, {"seq", seq}, {"revision", controlRevision ? controlRevision() : QString()}};
}

QJsonObject RemoteControl::snapshotForTest(const QString &id)
{
    Device *d = device(id);
    return d ? issueSnapshot(*d) : QJsonObject();
}

QJsonObject RemoteControl::signedState(Device &d, const QString &challenge)
{
    const QJsonObject issued = issueSnapshot(d);
    if (dirty_ || !stateAge_.isValid() || stateAge_.elapsed() >= 250 ||
        stateCache_.value("revision") != issued.value("revision")) {
        stateCache_ = buildState ? buildState() : QJsonObject();
        stateCache_.insert("revision", issued.value("revision"));
        stateAge_.restart();
        dirty_ = false;
    }
    QJsonObject st = stateCache_;
    auto engineering = st.value("engineering").toObject();
    engineering.insert("uptimeMs", (uptime_.elapsed() / 1000) * 1000);
    st.insert("engineering", engineering);
    for (auto it = issued.constBegin(); it != issued.constEnd(); ++it) st.insert(it.key(), it.value());
    st.insert("v", 1);
    st.insert("live", live_);
    st.insert("challenge", challenge);
    QJsonArray rights;
    if (d.rights & View) rights.append("view");
    if (d.rights & Playlist) rights.append("playlist");
    if (d.rights & Live) rights.append("live");
    if (d.rights & Stop) rights.append("stop");
    st.insert("devices", QJsonObject{{d.id, QJsonObject{{"name", d.name}, {"rights", rights}}}});
    QJsonArray acks;
    for (const auto &ack : std::as_const(acks_))
        if (ack.toObject().value("dev").toString() == d.id) acks.append(ack);
    st.insert("acks", acks);
    st.insert("search", QJsonObject{{d.id, search_.value(d.id)}});
    if (d.rights & Playlist)
        st.insert("workspace", workspace_.value(d.id));
    st.insert("ts", nowMs());
    const QByteArray payload = QJsonDocument(st).toJson(QJsonDocument::Compact);
    return QJsonObject{{"payload", QString::fromUtf8(payload)}, {"sig", QString::fromLatin1(b64u(sign("ETR1 state\n" + payload)))}};
}

// ---- Parancsok ----------------------------------------------------------------------------------------------------

Result RemoteControl::handleCommand(const QString &payload, const QString &sigText)
{
    auto refuse = [&](const QString &dev, const QString &why) {
        addLog(dev, TR("elutasítva: %1").arg(why), false);
        return Result{false, why, {}};
    };
    // 1. Alak: legfeljebb 4 KB, pontosan ezek a kulcsok és típusok.
    if (payload.size() > 4096) return refuse(QString(), TR("túl hosszú parancs"));
    QJsonParseError pe;
    const QJsonDocument doc = QJsonDocument::fromJson(payload.toUtf8(), &pe);
    const QJsonObject p = doc.object();
    static const QSet<QString> want{QStringLiteral("v"), QStringLiteral("dev"), QStringLiteral("seq"), QStringLiteral("ts"),
                                    QStringLiteral("cmd"), QStringLiteral("args")};
    const QStringList keys = p.keys();
    if (pe.error != QJsonParseError::NoError || !doc.isObject() || QSet<QString>(keys.begin(), keys.end()) != want
        || p.value("v").toInt() != 1 || !p.value("dev").isString() || !isInt(p.value("seq"), 1, qint64(1) << 52)
        || !isInt(p.value("ts"), 1, qint64(1) << 52) || !p.value("cmd").isString() || !p.value("args").isObject())
        return refuse(QString(), TR("hibás formájú parancs"));
    // 2. Párosított, nem letiltott eszköz. 3. Az aláírás.
    Device *d = device(p.value("dev").toString());
    if (!d || d->blocked) return refuse(QString(), TR("ismeretlen vagy letiltott eszköz"));
    const QByteArray sig = unb64u(sigText, crypto_sign_BYTES), pub = unb64u(d->pub, crypto_sign_PUBLICKEYBYTES);
    const QByteArray msg = "ETR1 cmd\n" + payload.toUtf8();
    if (sig.isEmpty() || pub.isEmpty()
        || crypto_sign_verify_detached(reinterpret_cast<const unsigned char *>(sig.constData()), reinterpret_cast<const unsigned char *>(msg.constData()),
                                       quint64(msg.size()), reinterpret_cast<const unsigned char *>(pub.constData())) != 0)
        return refuse(d->name, TR("hibás aláírás"));
    const QString dev = d->id, name = d->name;
    const QString cmd = p.value("cmd").toString();
    QJsonObject args = p.value("args").toObject();
    const auto snapshot = args.take("_snapshot").toObject();
    const qint64 seq = qint64(p.value("seq").toDouble()), ts = qint64(p.value("ts").toDouble());
    auto ack = [&](const Result &r) {
        acks_.append(QJsonObject{{"dev", dev}, {"seq", double(seq)}, {"ok", r.ok}, {"msg", r.msg}});
        while (acks_.size() > 40) acks_.removeFirst();
        dirty_ = true;
    };
    // 4. Időablak. 5. Sorszám (a visszajátszott vagy régi parancs elutasítva; a sorszám akkor is lép, ha később
    // utasítjuk el, hogy ugyanaz ne próbálkozhasson újra).
    if (std::abs(ts - nowMs()) > qint64(cfg_.windowSec) * 1000) {
        const Result r = refuse(name, TR("lejárt parancs (%1 mp eltérés; ellenőrizd a gépek óráját)").arg((ts - nowMs()) / 1000));
        ack(r);
        return r;
    }
    if (seq <= d->seq) return refuse(name, TR("ismételt vagy régi parancs"));
    d->seq = seq;
    d->lastSeen = nowMs();
    saveDevices();
    // 6. Jog és a stúdió engedélye. 7. Darabszám. 8. Argumentumok.
    const int right = rightFor(cmd);
    const bool browsing = workspaceRead(cmd);
    const auto preview = workspace_.value(dev);
    const auto previewData = preview.value("data").toObject();
    const bool restoration = cmd == QLatin1String("version-restore");
    const bool correction = cmd == QLatin1String("correction-apply");
    const bool matchesHour = previewData.value("hour") == args.value("hour");
    const bool authorizedRestore = matchesHour && preview.value("kind") == QLatin1String("version-compare") &&
        previewData.value("canRestore").toBool() && previewData.value("expected") == args.value("expected") &&
        previewData.value("target").toObject().value("id") == args.value("target");
    const bool authorizedCorrection = matchesHour && preview.value("kind") == QLatin1String("correction-preview") &&
        previewData.value("proposal") == args.value("proposal");
    Result r;
    QString why;
    QVector<qint64> &times = rate_[QStringLiteral("cmd:") + dev];
    while (!times.isEmpty() && times.first() < nowMs() - 60000) times.removeFirst();
    if (!right) r = refuse(name, TR("ismeretlen parancs"));
    else if (!(d->rights & View) || !(d->rights & right)) r = refuse(name, TR("ehhez nincs joga"));
    else if ((right == Live || right == Stop) && !live_) r = refuse(name, TR("a stúdióban a Távoli élő ki van kapcsolva"));
    else if (snapshot.value("epoch").toString() != stateEpoch_ ||
             !isInt(snapshot.value("seq"), 1, qint64(1) << 52) ||
             !d->snapshots.contains(snapshot.value("seq").toInteger(), sessionClock_.elapsed()))
        r = refuse(name, TR("Nincs friss állapot. Frissítsd a távoli nézetet."));
    else if (right != View && !browsing && controlRevision && snapshot.value("revision") != QJsonValue(controlRevision()))
        r = refuse(name, TR("Az állomás állapota megváltozott. Ellenőrizd és próbáld újra."));
    else if (times.size() >= cfg_.perMinute) r = refuse(name, TR("túl sok parancs egy percen belül"));
    else if (!validArgs(cmd, args, &why)) r = refuse(name, why);
    else if ((restoration && !authorizedRestore) || (correction && !authorizedCorrection))
        r = refuse(name, TR("A lista megváltozott; készíts új előnézetet."));
    else if (cmd == QLatin1String("logout")) {
        r = removeDevice(dev) ? Result{true, TR("Eszköz visszavonva"), {}}
            : Result{false, TR("Az eszköz visszavonását nem sikerült menteni."), {}};
    } else if (!execute) r = refuse(name, TR("nem végrehajtható"));
    else if (right != View && !browsing && !d->snapshots.consume(snapshot.value("seq").toInteger(), sessionClock_.elapsed()))
        r = refuse(name, TR("Nincs friss állapot. Frissítsd a távoli nézetet."));
    else {
        times.push_back(nowMs());
        if (restoration || correction || browsing) workspace_.remove(dev);
        r = execute(*device(dev), cmd, args);
        if (browsing) {
            workspace_.insert(dev, QJsonObject{{"kind", cmd}, {"seq", seq}, {"ok", r.ok}, {"message", r.msg},
                {"data", r.data.isEmpty() ? QJsonObject() : r.data.first().toObject()}});
        } else if (cmd == QLatin1String("search")) {
            search_.insert(dev, QJsonObject{{"id", args.value("id").toString()}, {"items", r.data}});
        } else {
            addLog(name, r.msg, r.ok);
            emit commandDone(name, r.msg, r.ok);
            if (r.ok) elog::info(kArea, QStringLiteral("%1: %2").arg(name, r.msg));
            else elog::warning(kArea, QStringLiteral("%1: %2").arg(name, r.msg));
        }
    }
    ack(r);
    return r;
}
void RemoteControl::addLog(const QString &device, const QString &what, bool ok)
{
    log_.prepend({QDateTime::currentDateTime(), device, what, ok});
    while (log_.size() > 50) log_.removeLast();
    emit logChanged();
}
