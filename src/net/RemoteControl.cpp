#include "core/StationTime.h"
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
#include <climits>

#include <sodium.h>

using namespace remotectl;

namespace {

const QString kArea = QStringLiteral("Távoli vezérlés");
constexpr int kMaxConnections = 64, kMaxPerPeer = 16;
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

int rightFor(const QString &cmd)
{
    if (cmd == QLatin1String("search")) return View;
    if (cmd == QLatin1String("add") || cmd == QLatin1String("move") || cmd == QLatin1String("remove") || cmd == QLatin1String("undo")
        || cmd == QLatin1String("dins") || cmd == QLatin1String("dmove") || cmd == QLatin1String("ddel") || cmd == QLatin1String("dswap") || cmd == QLatin1String("dundo"))
        return Playlist;
    if (cmd == QLatin1String("next") || cmd == QLatin1String("end") || cmd == QLatin1String("fadego") || cmd == QLatin1String("auto") || cmd == QLatin1String("mode") || cmd == QLatin1String("cart") || cmd == QLatin1String("fixauto")
        || cmd == QLatin1String("play") || cmd == QLatin1String("cue") || cmd == QLatin1String("cartstop") || cmd == QLatin1String("emergency"))
        return Live;
    if (cmd == QLatin1String("sgrid") || cmd == QLatin1String("sactive") || cmd == QLatin1String("sundo") || cmd == QLatin1String("sgen")
        || cmd == QLatin1String("snew") || cmd == QLatin1String("scopy") || cmd == QLatin1String("sdel") || cmd == QLatin1String("sclock")
        || cmd == QLatin1String("sadd") || cmd == QLatin1String("sslot") || cmd == QLatin1String("sdelslot") || cmd == QLatin1String("sdup")
        || cmd == QLatin1String("smove"))
        return Schedule;
    if (cmd == QLatin1String("micair")) return MicSelf;
    if (cmd == QLatin1String("stop") || cmd == QLatin1String("fade")) return Stop;      // a kiúsztatás után csend lehet
    return 0;
}

bool isInt(const QJsonValue &v, qint64 min, qint64 max)
{
    if (!v.isDouble()) return false;
    const double d = v.toDouble();
    return d == double(qint64(d)) && d >= double(min) && d <= double(max);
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
        for (const QJsonValue &x : arr)
            if (!isInt(x, 1, INT_MAX)) return false;
        return true;
    };
    bool ok = false;
    if (cmd == QLatin1String("search")) {
        static const QRegularExpression id(QStringLiteral("^[A-Za-z0-9]{1,32}$"));
        const QString q = a.value("q").toString().trimmed();
        ok = keys({"q", "id"}) && a.value("q").isString() && !q.isEmpty() && a.value("q").toString().size() <= 100
             && id.match(a.value("id").toString()).hasMatch();
    } else if (cmd == QLatin1String("add")) {
        ok = keys({"item", "where"}) && isInt(a.value("item"), 1, INT_MAX)
             && (a.value("where") == QLatin1String("end") || a.value("where") == QLatin1String("next") || isInt(a.value("where"), 1, INT_MAX));
    } else if (cmd == QLatin1String("move")) {
        const QJsonValue w = a.value("where");
        ok = keys({"rows", "where"}) && rows(a.value("rows"))
             && (w == QLatin1String("end") || w == QLatin1String("next") || isInt(w, 1, INT_MAX));
    } else if (cmd == QLatin1String("remove")) {
        ok = keys({"rows"}) && rows(a.value("rows"));
    } else if (cmd == QLatin1String("undo") || cmd == QLatin1String("next") || cmd == QLatin1String("end") || cmd == QLatin1String("fadego") || cmd == QLatin1String("stop") || cmd == QLatin1String("cartstop")) {
        ok = a.isEmpty();
    } else if (cmd == QLatin1String("play") || cmd == QLatin1String("fade") || cmd == QLatin1String("cue")) {
        const QJsonValue p = a.value("player");
        ok = keys({"player"}) && (p == QLatin1String("A") || p == QLatin1String("B") || p == QLatin1String("C"));
    } else if (cmd == QLatin1String("auto") || cmd == QLatin1String("fixauto") || cmd == QLatin1String("micair") || cmd == QLatin1String("emergency")) {
        ok = keys({"on"}) && a.value("on").isBool();
    } else if (cmd == QLatin1String("mode")) {
        const QJsonValue k = a.value("kind");
        ok = keys({"kind", "confirm"}) && a.value("confirm").isBool()
             && (k == QLatin1String("manual") || k == QLatin1String("assist") || k == QLatin1String("auto"));
    } else if (cmd == QLatin1String("dins") || cmd == QLatin1String("dmove") || cmd == QLatin1String("ddel") || cmd == QLatin1String("dswap")) {
        // A Napló oldal: key = ÉÉÉÉHHNNÓÓ; before: a sor, amely elé kerül (0: az óra végére).
        ok = isInt(a.value("key"), 2000010100, 2100010100);
        if (cmd == QLatin1String("dins"))
            ok = ok && keys({"key", "items", "before"}) && rows(a.value("items")) && isInt(a.value("before"), 0, INT_MAX);
        else if (cmd == QLatin1String("dmove"))
            ok = ok && keys({"key", "ids", "before"}) && rows(a.value("ids")) && isInt(a.value("before"), 0, INT_MAX);
        else if (cmd == QLatin1String("ddel"))
            ok = ok && keys({"key", "ids"}) && rows(a.value("ids"));
        else
            ok = ok && keys({"key", "id", "item"}) && isInt(a.value("id"), 1, INT_MAX) && isInt(a.value("item"), 1, INT_MAX);
    } else if (cmd == QLatin1String("dundo") || cmd == QLatin1String("sundo")) {
        ok = a.isEmpty();
    } else if (cmd == QLatin1String("sactive")) {
        ok = keys({"grid"}) && isInt(a.value("grid"), 1, INT_MAX);
    } else if (cmd == QLatin1String("sgrid")) {
        // cells: nap × 100 + óra (0 = hétfő), a kijelölt órák.
        const QJsonArray cells = a.value("cells").toArray();
        ok = keys({"grid", "cells", "clock"}) && isInt(a.value("grid"), 1, INT_MAX) && isInt(a.value("clock"), 0, INT_MAX)
             && !cells.isEmpty() && cells.size() <= 168
             && std::all_of(cells.begin(), cells.end(), [](const QJsonValue &v) { return isInt(v, 0, 623) && v.toInt() % 100 < 24; });
    } else if (cmd == QLatin1String("sgen")) {
        ok = keys({"from", "to", "h1", "h2", "replace"}) && isInt(a.value("from"), 20000101, 21000101) && isInt(a.value("to"), 20000101, 21000101)
             && isInt(a.value("h1"), 0, 23) && isInt(a.value("h2"), 0, 23) && a.value("replace").isBool();
    } else if (cmd == QLatin1String("snew") || cmd == QLatin1String("scopy") || cmd == QLatin1String("sclock")) {
        static const QRegularExpression color(QStringLiteral("^#[0-9a-fA-F]{6}$"));
        const QString name = a.value("name").toString().trimmed();
        ok = a.value("name").isString() && !name.isEmpty() && name.size() <= 80;
        if (cmd == QLatin1String("scopy")) ok = ok && keys({"id", "name"}) && isInt(a.value("id"), 1, INT_MAX);
        else ok = ok && color.match(a.value("color").toString()).hasMatch();
        if (cmd == QLatin1String("snew")) ok = ok && keys({"name", "color"});
        if (cmd == QLatin1String("sclock"))
            ok = ok && keys({"id", "name", "color", "fill"}) && isInt(a.value("id"), 1, INT_MAX) && a.value("fill").isString()
                 && a.value("fill").toString().size() <= 10;
    } else if (cmd == QLatin1String("sdel")) {
        ok = keys({"id"}) && isInt(a.value("id"), 1, INT_MAX);
    } else if (cmd == QLatin1String("sadd")) {
        ok = keys({"clock", "after"}) && isInt(a.value("clock"), 1, INT_MAX) && isInt(a.value("after"), 0, INT_MAX);
    } else if (cmd == QLatin1String("sslot")) {
        ok = keys({"clock", "rev", "id", "slot"}) && isInt(a.value("clock"), 1, INT_MAX) && isInt(a.value("id"), 1, INT_MAX)
             && a.value("rev").isString() && a.value("slot").isObject();
    } else if (cmd == QLatin1String("sdelslot") || cmd == QLatin1String("sdup")) {
        ok = keys({"clock", "ids"}) && isInt(a.value("clock"), 1, INT_MAX) && rows(a.value("ids"));
    } else if (cmd == QLatin1String("smove")) {
        ok = keys({"clock", "ids", "before"}) && isInt(a.value("clock"), 1, INT_MAX) && rows(a.value("ids")) && isInt(a.value("before"), 0, INT_MAX);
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
    if (rights & Reports) out << TR("Riportok");
    if (rights & Schedule) out << TR("Ütemezés");
    if (rights & Live) out << TR("Élő vezérlés");
    if (rights & Stop) out << TR("Megállítás");
    if (rights & Mic) out << TR("Távoli mikrofon");
    if (rights & MicSelf) out << TR("Megnyitás a stúdió nélkül");
    if (rights & VtDirect) out << TR("Voice track jóváhagyás nélkül");
    else if (rights & Vt) out << TR("Voice track");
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
        if (live_ && !micService_) setLive(false);
        if (!micService_ && (pairing_.state == Pairing::Open || pairing_.state == Pairing::Requested)) cancelPairing();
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
    if (micKill) micKill();
}

void RemoteControl::setLive(bool on)
{
    if (live_ == on) return;
    live_ = on;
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
        d.rights = o.value("rights").toInt(View) & AllRights;
        d.seq = qint64(o.value("seq").toDouble());
        d.added = qint64(o.value("added").toDouble());
        d.lastSeen = qint64(o.value("seen").toDouble());
        d.blocked = o.value("blocked").toBool();
        if (unb64u(d.pub, crypto_sign_PUBLICKEYBYTES).isEmpty() || d.id.size() != 12) continue;
        devices_.push_back(d);
    }
}

void RemoteControl::saveDevices()
{
    QJsonArray arr;
    for (const Device &d : devices_)
        arr.append(QJsonObject{{"id", d.id}, {"name", d.name}, {"pub", d.pub}, {"rights", d.rights}, {"seq", double(d.seq)},
                               {"added", double(d.added)}, {"seen", double(d.lastSeen)}, {"blocked", d.blocked}});
    QSettings().setValue("remotectl/devices", QJsonDocument(arr).toJson(QJsonDocument::Compact));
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
        d->rights = rights & AllRights;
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
        saveDevices();
        dirty_ = true;
        addLog(d->name, blocked ? TR("letiltva") : TR("újra engedélyezve"), true);
        emit devicesChanged();
    }
}

void RemoteControl::removeDevice(const QString &id)
{
    for (int i = 0; i < devices_.size(); ++i)
        if (devices_[i].id == id) {
            addLog(devices_[i].name, TR("törölve"), true);
            devices_.remove(i);
            saveDevices();
            dirty_ = true;
            emit devicesChanged();
            return;
        }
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
    if (!running() && !micService_) {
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
bool RemoteControl::allowedHost(const QByteArray &hostHeader, bool secure) const
{
    QString host = QString::fromLatin1(hostHeader).trimmed().toLower();
    if (host.startsWith(QLatin1Char('['))) host = host.mid(1, host.indexOf(QLatin1Char(']')) - 1);
    else if (host.count(QLatin1Char(':')) == 1) host = host.section(QLatin1Char(':'), 0, 0);
    if (host.isEmpty()) return false;
    if (!QHostAddress(host).isNull() || host == QLatin1String("localhost")) return true;
    const QString me = QHostInfo::localHostName().toLower();
    if (host == me || host == me.section(QLatin1Char('.'), 0, 0) || host.section(QLatin1Char('.'), 0, 0) == me) return true;
    if (secure && micHosts_.contains(host, Qt::CaseInsensitive)) return true;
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

int remotectl::parseHttp(const QByteArray &buf, HttpRequest *rq, qsizetype *used, const std::function<int(const QString &path)> &maxBody)
{
    const qsizetype end = buf.indexOf("\r\n\r\n");
    if (end < 0) return buf.size() > kMaxHttpHeader ? 431 : -1;
    if (end > kMaxHttpHeader) return 431;
    const QList<QByteArray> lines = buf.left(end).split('\n');
    const QList<QByteArray> first = lines.value(0).trimmed().split(' ');
    if (first.size() != 3 || !first[2].startsWith("HTTP/1.")) return 400;
    rq->method = QString::fromLatin1(first[0]);
    const QByteArray target = first[1];
    if (rq->method != QLatin1String("GET") && rq->method != QLatin1String("POST")) return 405;
    if (!target.startsWith('/') || target.size() > 1024) return 400;
    const qsizetype q = target.indexOf('?');
    rq->path = QString::fromLatin1(q < 0 ? target : target.left(q));
    rq->query = QString::fromLatin1(q < 0 ? QByteArray() : target.mid(q + 1));
    rq->headers.clear();
    for (int i = 1; i < lines.size(); ++i) {
        const QByteArray line = lines[i].trimmed();
        const qsizetype c = line.indexOf(':');
        if (c <= 0) return 400;
        const QByteArray name = line.left(c).trimmed().toLower();
        if (rq->headers.contains(name)) return 400;   // kétszer ugyanaz a fejléc: gyanús
        rq->headers.insert(name, line.mid(c + 1).trimmed());
    }
    if (rq->headers.contains("transfer-encoding")) return 501;
    bool okLen = true;
    const qint64 len = rq->headers.contains("content-length") ? rq->headers.value("content-length").toLongLong(&okLen) : 0;
    if (!okLen || len < 0 || len > maxBody(rq->path)) return 413;
    if (buf.size() < end + 4 + len) return -1;        // a törzs még jön
    rq->body = buf.mid(end + 4, len);
    *used = end + 4 + len;
    return 0;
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
    Request rq;
    qsizetype used = 0;
    const int bad = parseHttp(buf, &rq, &used, [](const QString &) { return kMaxHttpBody; });
    if (bad < 0) return;
    if (bad > 0) return fail(bad);
    rq.peer = s->peerAddress();
    if (const int st = refused(rq)) return fail(st);
    send(s, route(rq));
}

// A fejlécek és a darabszám ellenőrzése; 0 = rendben.
int RemoteControl::refused(const Request &rq)
{
    if (!allowedHost(rq.headers.value("host"), rq.secure)) return 421;
    // Másik oldalról indított kérés (a böngésző az Origin fejlécben jelzi): elutasítva.
    const QByteArray origin = rq.headers.value("origin");
    if (!origin.isEmpty() && origin.toLower() != (rq.secure ? "https://" : "http://") + rq.headers.value("host").toLower()) return 403;
    if (!rateOk(QStringLiteral("ip:") + rq.peer.toString(), 600)) return 429;
    return 0;
}

RemoteControl::Response RemoteControl::handleSecure(const Request &rq)
{
    if (const int st = refused(rq)) {
        Response r;
        r.status = st;
        r.body = QJsonDocument(QJsonObject{{"error", st}}).toJson(QJsonDocument::Compact);
        return r;
    }
    return route(rq);
}

bool RemoteControl::setMicService(bool on, QString *error)
{
    if (on && !loadKey(error)) return false;
    micService_ = on;
    if (!on && !cfg_.enabled) {
        if (live_) setLive(false);
        if (pairing_.state == Pairing::Open || pairing_.state == Pairing::Requested) cancelPairing();
    }
    emit statusChanged();
    return true;
}

const Device *RemoteControl::verified(const QString &id, const QByteArray &message, const QString &sigText)
{
    Device *d = device(id);
    const QByteArray sig = unb64u(sigText, crypto_sign_BYTES);
    if (!d || d->blocked || sig.isEmpty()) return nullptr;
    const QByteArray pub = unb64u(d->pub, crypto_sign_PUBLICKEYBYTES);
    if (crypto_sign_verify_detached(reinterpret_cast<const unsigned char *>(sig.constData()), reinterpret_cast<const unsigned char *>(message.constData()),
                                    quint64(message.size()), reinterpret_cast<const unsigned char *>(pub.constData())) != 0)
        return nullptr;
    d->lastSeen = nowMs();
    return d;
}

QString RemoteControl::signText(const QByteArray &message) const { return QString::fromLatin1(b64u(sign(message))); }

QByteArray remotectl::httpBytes(const HttpResponse &r, bool keepAlive)
{
    static const QHash<int, QByteArray> reasons{{200, "OK"},          {400, "Bad Request"},     {403, "Forbidden"},
                                                {404, "Not Found"},   {405, "Method Not Allowed"}, {409, "Conflict"},
                                                {413, "Payload Too Large"}, {421, "Misdirected Request"},
                                                {429, "Too Many Requests"}, {431, "Request Header Fields Too Large"},
                                                {501, "Not Implemented"}, {503, "Service Unavailable"}};
    QByteArray out = "HTTP/1.1 " + QByteArray::number(r.status) + ' ' + reasons.value(r.status, "Error") + "\r\n";
    out += "Content-Type: " + r.type + "\r\n";
    out += "Content-Length: " + QByteArray::number(r.body.size()) + "\r\n";
    out += "Cache-Control: no-store\r\nX-Content-Type-Options: nosniff\r\n"
           "Referrer-Policy: no-referrer\r\nX-Frame-Options: DENY\r\nCross-Origin-Resource-Policy: same-origin\r\n";
    out += keepAlive ? "Connection: keep-alive\r\nPermissions-Policy: microphone=(self), camera=(), geolocation=()\r\n" : "Connection: close\r\n";
    if (r.html)
        out += "Content-Security-Policy: default-src 'none'; script-src 'self'; style-src 'self'; connect-src 'self'; "
               "img-src 'self'; frame-ancestors 'none'; base-uri 'none'; form-action 'none'\r\n";
    return out + "\r\n" + r.body;
}

void RemoteControl::send(QTcpSocket *s, const Response &r)
{
    const QByteArray out = httpBytes(r, false);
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
                     "<meta name=\"viewport\" content=\"width=device-width, initial-scale=1\">\n"
                     "<meta name=\"referrer\" content=\"no-referrer\">\n<title>\xC3\x89ter t\xC3\xA1vvez\xC3\xA9rl\xC3\xA9s</title>\n"
                     "<link rel=\"stylesheet\" href=\"/app.css?v=" ETER_VERSION + cssTag + "\">\n"
                     "<script src=\"/eter-crypto.js?v=" ETER_VERSION "\" defer></script>\n"
                     "<script src=\"/log.js?v=" ETER_VERSION "\" defer></script>\n"
                     "<script src=\"/sched.js?v=" ETER_VERSION "\" defer></script>\n"
                     "<script src=\"/app.js?v=" ETER_VERSION "\" defer></script>\n</head>\n<body>\n"
                     "<div id=\"app\"><p class=\"boot\">Bet\xC3\xB6lt\xC3\xA9s\xE2\x80\xA6</p></div>\n</body>\n</html>\n";
            return r;
        }
        // A távoli mikrofon oldala: csak HTTPS-címen, mert a böngésző máshol nem adja oda a mikrofont.
        if (rq.secure && rq.path == QLatin1String("/mic")) {
            Response r;
            r.html = true;
            r.type = "text/html; charset=utf-8";
            r.body = "<!doctype html>\n<html lang=\"en\">\n<head>\n<meta charset=\"utf-8\">\n"
                     "<meta name=\"viewport\" content=\"width=device-width, initial-scale=1, viewport-fit=cover\">\n"
                     "<meta name=\"referrer\" content=\"no-referrer\">\n<meta name=\"theme-color\" content=\"#121418\">\n<title>\xC3\x89ter</title>\n"
                     "<link rel=\"stylesheet\" href=\"/mic.css?v=" ETER_VERSION "\">\n"
                     "<script src=\"/eter-crypto.js?v=" ETER_VERSION "\" defer></script>\n"
                     "<script src=\"/mic.js?v=" ETER_VERSION "\" defer></script>\n</head>\n<body>\n<div id=\"app\"></div>\n</body>\n</html>\n";
            return r;
        }
        // Voice track a böngészőből (net/RemoteVt.h): ugyanúgy HTTPS kell hozzá, mint a mikrofonhoz.
        if (rq.secure && rq.path == QLatin1String("/vt")) {
            Response r;
            r.html = true;
            r.type = "text/html; charset=utf-8";
            r.body = "<!doctype html>\n<html lang=\"en\">\n<head>\n<meta charset=\"utf-8\">\n"
                     "<meta name=\"viewport\" content=\"width=device-width, initial-scale=1, viewport-fit=cover\">\n"
                     "<meta name=\"referrer\" content=\"no-referrer\">\n<meta name=\"theme-color\" content=\"#121418\">\n<title>\xC3\x89ter</title>\n"
                     "<link rel=\"stylesheet\" href=\"/vt.css?v=" ETER_VERSION "\">\n"
                     "<script src=\"/eter-crypto.js?v=" ETER_VERSION "\" defer></script>\n"
                     "<script src=\"/vt.js?v=" ETER_VERSION "\" defer></script>\n</head>\n<body>\n<div id=\"app\"></div>\n</body>\n</html>\n";
            return r;
        }
        if (rq.secure && rq.path == QLatin1String("/vt.js")) return file(":/remote/vt.js", "text/javascript; charset=utf-8");
        if (rq.secure && rq.path == QLatin1String("/vt-sw.js")) return file(":/remote/vt-sw.js", "text/javascript; charset=utf-8");
        if (rq.secure && rq.path == QLatin1String("/vt.css")) return file(":/remote/vt.css", "text/css; charset=utf-8");
        if (rq.secure && rq.path == QLatin1String("/mic.js")) return file(":/remote/mic.js", "text/javascript; charset=utf-8");
        if (rq.secure && rq.path == QLatin1String("/mic-worklet.js")) return file(":/remote/mic-worklet.js", "text/javascript; charset=utf-8");
        if (rq.secure && rq.path == QLatin1String("/mic.css")) return file(":/remote/mic.css", "text/css; charset=utf-8");
        if (rq.path == QLatin1String("/app.js")) return file(":/remote/app.js", "text/javascript; charset=utf-8");
        if (rq.path == QLatin1String("/log.js")) return file(":/remote/log.js", "text/javascript; charset=utf-8");
        if (rq.path == QLatin1String("/sched.js")) return file(":/remote/sched.js", "text/javascript; charset=utf-8");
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
        if (rq.path == QLatin1String("/api/query")) return apiQuery(rq);
        if (rq.secure && rq.path == QLatin1String("/api/mic/open") && micOpen) return micOpen(rq);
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
    QJsonObject o{{"received", true}};
    if (rq.secure) o = QJsonObject{{"received", true}, {"ok", res.ok}, {"msg", res.msg}};    // a mikrofon oldala az állapotot nem kéri le
    r.body = QJsonDocument(o).toJson(QJsonDocument::Compact);
    return r;
}

RemoteControl::Response RemoteControl::apiState(const Request &rq)
{
    Response r;
    const QString dev = QString::fromLatin1(rq.headers.value("x-eter-dev"));
    const QByteArray ts = rq.headers.value("x-eter-ts");
    const QString sigText = QString::fromLatin1(rq.headers.value("x-eter-sig"));
    const Device *d = device(dev);
    bool okTs = false;
    const qint64 t = ts.toLongLong(&okTs);
    const QByteArray sig = unb64u(sigText, crypto_sign_BYTES);
    const QByteArray msg = "ETR1 read\n" + dev.toLatin1() + '\n' + ts;
    if (!d || d->blocked || !okTs || std::abs(t - nowMs()) > 60000 || sig.isEmpty()
        || crypto_sign_verify_detached(reinterpret_cast<const unsigned char *>(sig.constData()), reinterpret_cast<const unsigned char *>(msg.constData()),
                                       quint64(msg.size()),
                                       reinterpret_cast<const unsigned char *>(unb64u(d->pub, crypto_sign_PUBLICKEYBYTES).constData())) != 0) {
        r.status = 403;
        r.body = QJsonDocument(QJsonObject{{"error", "device"}, {"message", TR("Ez az eszköz nincs párosítva (vagy letiltották).")}}).toJson(QJsonDocument::Compact);
        return r;
    }
    if (!(d->rights & View)) {              // például csak távoli mikrofon: a playlist nem tartozik rá
        r.status = 403;
        r.body = QJsonDocument(QJsonObject{{"error", "view"}, {"message", TR("Ennek az eszköznek nincs „Nézés” joga.")}}).toJson(QJsonDocument::Compact);
        return r;
    }
    if (Device *dd = device(dev)) dd->lastSeen = nowMs();
    r.body = QJsonDocument(signedState()).toJson(QJsonDocument::Compact);
    return r;
}

// Aláírt kérés, aláírt válasz. Nem változtat semmit, ezért a sorszámot nem lépteti (egy párhuzamos parancs nem akad el);
// a válasz a kérő eszközhöz és a kérés azonosítójához kötött.
RemoteControl::Response RemoteControl::apiQuery(const Request &rq)
{
    auto fail = [](int status, const char *error, const QString &msg) {
        Response r;
        r.status = status;
        r.body = QJsonDocument(QJsonObject{{"error", QLatin1String(error)}, {"message", msg}}).toJson(QJsonDocument::Compact);
        return r;
    };
    const QJsonObject b = QJsonDocument::fromJson(rq.body).object();
    const QString payload = b.value("payload").toString();
    const QJsonObject p = QJsonDocument::fromJson(payload.toUtf8()).object();
    static const QRegularExpression idRe(QStringLiteral("^[A-Za-z0-9]{1,32}$"));
    const QString dev = p.value("dev").toString(), id = p.value("id").toString(), what = p.value("what").toString();
    if (payload.size() > 2048 || p.value("v").toInt() != 1 || !idRe.match(id).hasMatch() || !p.value("args").isObject()) return fail(400, "form", TR("hibás formájú parancs"));
    const Device *d = verified(dev, "ETR1 query\n" + payload.toUtf8(), b.value("sig").toString());
    if (!d || std::abs(qint64(p.value("ts").toDouble()) - nowMs()) > 60000) return fail(403, "device", TR("Ez az eszköz nincs párosítva (vagy letiltották)."));
    if (!(d->rights & View)) return fail(403, "view", TR("Ennek az eszköznek nincs „Nézés” joga."));
    if (!rateOk(QStringLiteral("query:") + dev, 120)) return fail(429, "rate", TR("túl sok parancs egy percen belül"));
    const QJsonObject a = p.value("args").toObject();
    const QString q = a.value("q").toString();
    bool ok = false;
    if (what == QLatin1String("rows")) ok = a.size() == 1 && isInt(a.value("from"), 0, 1000000);
    else if (what == QLatin1String("lib"))
        ok = a.size() == 4 && a.value("q").isString() && q.size() <= 100 && isInt(a.value("cat"), 0, INT_MAX) && isInt(a.value("from"), 0, 10000000)
             && (a.value("sort") == QLatin1String("title") || a.value("sort") == QLatin1String("artist") || a.value("sort") == QLatin1String("new"));
    else if (what == QLatin1String("cats")) ok = a.isEmpty();
    else if (what == QLatin1String("hours")) ok = a.size() == 1 && isInt(a.value("day"), 0, 21000101);
    else if (what == QLatin1String("hour")) ok = a.size() == 1 && isInt(a.value("key"), 2000010100, 2100010100);
    else if (what == QLatin1String("grid") || what == QLatin1String("clock")) {
        if (!(d->rights & Schedule)) return fail(403, "schedule", TR("Ennek az eszköznek nincs „Ütemezés” joga."));
        ok = a.size() == 1 && isInt(a.value(what == QLatin1String("grid") ? "grid" : "id"), 0, INT_MAX);
    }
    else if (what == QLatin1String("report") || what == QLatin1String("ads")) {
        if (!(d->rights & Reports)) return fail(403, "reports", TR("Ennek az eszköznek nincs „Riportok” joga."));
        ok = isInt(a.value("from"), 20000101, 21000101) && isInt(a.value("to"), 20000101, 21000101) && isInt(a.value("offset"), 0, 10000000);
        if (what == QLatin1String("ads")) ok = ok && a.size() == 3;
        else ok = ok && a.size() == 5 && a.value("q").isString() && q.size() <= 100 && a.value("kind").isString() && a.value("kind").toString().size() <= 20;
    }
    if (!ok || !query) return fail(400, "args", TR("hibás argumentumok"));
    const QByteArray out = QJsonDocument(QJsonObject{{"v", 1}, {"dev", dev}, {"id", id}, {"what", what}, {"ts", double(nowMs())}, {"data", query(what, a)}}).toJson(QJsonDocument::Compact);
    Response r;
    r.body = QJsonDocument(QJsonObject{{"payload", QString::fromUtf8(out)}, {"sig", signText("ETR1 reply\n" + out)}}).toJson(QJsonDocument::Compact);
    return r;
}

// ---- Állapot ------------------------------------------------------------------------------------------------------

void RemoteControl::stateChanged() { dirty_ = true; }

QJsonObject RemoteControl::signedState()
{
    // Legfeljebb negyed másodpercenként épül újra (több böngésző is kérdezheti másodpercenként).
    if (!dirty_ && stateAge_.isValid() && stateAge_.elapsed() < 250 && !stateCache_.isEmpty()) return stateCache_;
    QJsonObject st = buildState ? buildState() : QJsonObject();
    st.insert("v", 1);
    st.insert("live", live_);
    QJsonObject devs;
    for (const Device &d : devices_)
        if (!d.blocked) {
            QJsonArray rights;
            if (d.rights & View) rights.append("view");
            if (d.rights & Playlist) rights.append("playlist");
            if (d.rights & Reports) rights.append("reports");
            if (d.rights & Schedule) rights.append("schedule");
            if (d.rights & Live) rights.append("live");
            if (d.rights & Stop) rights.append("stop");
            if (d.rights & Mic) rights.append("mic");
            if (d.rights & MicSelf) rights.append("micself");
            if (d.rights & (Vt | VtDirect)) rights.append("vt");
            devs.insert(d.id, QJsonObject{{"name", d.name}, {"rights", rights}});
        }
    st.insert("devices", devs);
    st.insert("acks", acks_);
    QJsonObject search;
    for (auto it = search_.constBegin(); it != search_.constEnd(); ++it) search.insert(it.key(), it.value());
    st.insert("search", search);
    st.insert("ts", double(nowMs()));
    st.insert("seq", double(nowMs() * 1000 + (++stateSeq_ % 1000)));   // újraindítás után is nő
    const QByteArray payload = QJsonDocument(st).toJson(QJsonDocument::Compact);
    stateCache_ = QJsonObject{{"payload", QString::fromUtf8(payload)}, {"sig", QString::fromLatin1(b64u(sign("ETR1 state\n" + payload)))}};
    stateAge_.restart();
    dirty_ = false;
    return stateCache_;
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
    if (sig.isEmpty()
        || crypto_sign_verify_detached(reinterpret_cast<const unsigned char *>(sig.constData()), reinterpret_cast<const unsigned char *>(msg.constData()),
                                       quint64(msg.size()), reinterpret_cast<const unsigned char *>(pub.constData())) != 0)
        return refuse(d->name, TR("hibás aláírás"));
    const QString dev = d->id, name = d->name;
    const QString cmd = p.value("cmd").toString();
    const QJsonObject args = p.value("args").toObject();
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
    Result r;
    QString why;
    QVector<qint64> &times = rate_[QStringLiteral("cmd:") + dev];
    while (!times.isEmpty() && times.first() < nowMs() - 60000) times.removeFirst();
    if (!right) r = refuse(name, TR("ismeretlen parancs"));
    else if (!(d->rights & right)) r = refuse(name, TR("ehhez nincs joga"));
    else if ((right == Live || right == Stop || right == MicSelf) && !live_) r = refuse(name, TR("a stúdióban a Távoli élő ki van kapcsolva"));
    else if (times.size() >= cfg_.perMinute) r = refuse(name, TR("túl sok parancs egy percen belül"));
    else if (!validArgs(cmd, args, &why)) r = refuse(name, why);
    else if (!execute) r = refuse(name, TR("nem végrehajtható"));
    else {
        times.push_back(nowMs());
        r = execute(*device(dev), cmd, args);
        if (cmd == QLatin1String("search")) {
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
    log_.prepend({eter::wallNow(), device, what, ok});
    while (log_.size() > 50) log_.removeLast();
    emit logChanged();
}
