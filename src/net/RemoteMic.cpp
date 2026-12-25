#include "RemoteMic.h"
#include "audio/Engine.h"
#include "core/ErrorLog.h"
#include "i18n.h"
#include "net/SelfCert.h"

#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QHostInfo>
#include <QJsonDocument>
#include <QNetworkInterface>
#include <QProcess>
#include <QSaveFile>
#include <QSettings>
#include <QSslCertificate>
#include <QSslKey>
#include <QSslSocket>
#include <QStandardPaths>
#include <QTimer>
#include <QUrl>
#include <algorithm>
#include <cmath>

#include <sodium.h>

using namespace remotectl;
using eter::Engine;

namespace {

const QString kArea = QStringLiteral("Távoli mikrofon");
qint64 nowMs() { return QDateTime::currentMSecsSinceEpoch(); }

QString configFile(const char *name)
{
    return QDir(QStandardPaths::writableLocation(QStandardPaths::AppConfigLocation)).filePath(QString::fromLatin1(name));
}

QStringList localAddresses()
{
    QStringList out;
    for (const QHostAddress &a : QNetworkInterface::allAddresses())
        if (!a.isLoopback() && !a.isLinkLocal() && a.protocol() == QAbstractSocket::IPv4Protocol) out << a.toString();
    return out;
}

QByteArray readAll(const QString &path)
{
    QFile f(path);
    return f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray();
}

QString tailscaleProgram()
{
    QString p = QStandardPaths::findExecutable(QStringLiteral("tailscale"));
    if (p.isEmpty())
        p = QStandardPaths::findExecutable(QStringLiteral("tailscale"), {QStringLiteral("C:/Program Files/Tailscale"), QStringLiteral("/usr/local/bin"),
                                                                         QStringLiteral("/opt/homebrew/bin"), QStringLiteral("/Applications/Tailscale.app/Contents/MacOS")});
#ifdef Q_OS_MACOS
    if (p.isEmpty() && QFile::exists(QStringLiteral("/Applications/Tailscale.app/Contents/MacOS/Tailscale")))
        p = QStringLiteral("/Applications/Tailscale.app/Contents/MacOS/Tailscale");
#endif
    return p;
}

} // namespace

RemoteMic::Config RemoteMic::loadConfig()
{
    const QSettings s;
    Config c;
    c.enabled = s.value("remotemic/enabled", false).toBool();
    c.port = std::clamp(s.value("remotemic/port", 8771).toInt(), 1024, 65535);
    c.cert = std::clamp(s.value("remotemic/cert", 0).toInt(), 0, 2);
    c.certFile = s.value("remotemic/certFile").toString();
    c.keyFile = s.value("remotemic/keyFile").toString();
    c.openOnAllow = s.value("remotemic/openOnAllow", false).toBool();
    c.duck = s.value("remotemic/duck", true).toBool();
    c.latency = std::clamp(s.value("remotemic/latency", 1).toInt(), 0, 2);
    c.dropSecs = std::clamp(s.value("remotemic/dropSecs", 2).toInt(), 1, 30);
    c.process = s.value("remotemic/process", true).toBool();
    c.sendProgram = s.value("remotemic/sendProgram", true).toBool();
    return c;
}

void RemoteMic::saveConfig(const Config &c)
{
    QSettings s;
    s.setValue("remotemic/enabled", c.enabled);
    s.setValue("remotemic/port", c.port);
    s.setValue("remotemic/cert", c.cert);
    s.setValue("remotemic/certFile", c.certFile);
    s.setValue("remotemic/keyFile", c.keyFile);
    s.setValue("remotemic/openOnAllow", c.openOnAllow);
    s.setValue("remotemic/duck", c.duck);
    s.setValue("remotemic/latency", c.latency);
    s.setValue("remotemic/dropSecs", c.dropSecs);
    s.setValue("remotemic/process", c.process);
    s.setValue("remotemic/sendProgram", c.sendProgram);
}

RemoteMic::RemoteMic(Engine *engine, RemoteControl *rc, QObject *parent) : QObject(parent), engine_(engine), rc_(rc), server_(new MicServer(engine))
{
    static_assert(MicServer::kSlots == Engine::kMics);
    qRegisterMetaType<MicServer::Config>();
    qRegisterMetaType<remotectl::HttpRequest>("remotectl::HttpRequest");
    qRegisterMetaType<remotectl::HttpResponse>("remotectl::HttpResponse");
    server_->moveToThread(&thread_);
    connect(this, &RemoteMic::doStart, server_, &MicServer::start);
    connect(this, &RemoteMic::doStop, server_, &MicServer::stop);
    connect(this, &RemoteMic::doReply, server_, &MicServer::reply);
    connect(this, &RemoteMic::doStatus, server_, &MicServer::sendStatus);
    connect(server_, &MicServer::forward, this, [this](quint64 id, const HttpRequest &rq) {
        if (!vt || !rq.path.startsWith(QLatin1String("/api/vt/")) || rc_->refused(rq)) emit doReply(id, rc_->handleSecure(rq));
        else vt(rq, [self = QPointer<RemoteMic>(this), id](const HttpResponse &r) { if (self) emit self->doReply(id, r); });
    });
    connect(server_, &MicServer::control, this, &RemoteMic::control);
    connect(server_, &MicServer::started, this, [this](bool ok, const QString &err) {
        starting_ = false;
        running_ = ok;
        error_ = err;
        QStringList hosts;
        for (const QString &u : urls()) hosts << QUrl(u).host();
        rc_->setMicHosts(hosts);
        if (ok) elog::info(kArea, TR("Bekapcsolva: %1").arg(urls().join(QStringLiteral(", "))));
        else elog::warning(kArea, err);
        emit statusChanged();
    });
    thread_.setObjectName(QStringLiteral("eter-mic"));
    thread_.start(QThread::HighPriority);
    rc_->micOpen = [this](const HttpRequest &rq) { return open(rq); };
    rc_->micKill = [this] {
        if (!cfg_.enabled) return;
        Config c = loadConfig();
        c.enabled = false;
        saveConfig(c);
        configure();
    };
    connect(rc_, &RemoteControl::devicesChanged, this, &RemoteMic::refreshRights);
    poll_ = new QTimer(this);
    poll_->setInterval(125);
    connect(poll_, &QTimer::timeout, this, &RemoteMic::poll);
    configure();
}

RemoteMic::~RemoteMic()
{
    if (rc_) {
        rc_->micOpen = {};
        rc_->micKill = {};
    }
    QMetaObject::invokeMethod(server_, &MicServer::stop, Qt::BlockingQueuedConnection);
    stopTailscale();
    thread_.quit();
    thread_.wait();
    delete server_;
}

// ---- Indítás ------------------------------------------------------------------------------------------------------

void RemoteMic::configure(bool restart)
{
    if (const Config n = loadConfig(); !restart && (running_ || starting_) && n.enabled && n.port == cfg_.port && n.cert == cfg_.cert
                                       && n.certFile == cfg_.certFile && n.keyFile == cfg_.keyFile) {
        cfg_ = n;                       // a késés és a hangfeldolgozás a következő csatlakozástól él
        emit airChanged();              // a halkítás azonnal
        emit statusChanged();
        return;
    }
    ++generation_;
    const bool wasOn = running_ || starting_;
    const bool hadAir = onAirCount() > 0;
    for (Mic &m : mics_) dropSession(m);
    mics_.clear();
    if (hadAir) emit airChanged();
    emit doStop();
    stopTailscale();
    running_ = starting_ = false;
    error_.clear();
    fingerprint_.clear();
    cfg_ = loadConfig();
    QString err;
    if (!cfg_.enabled) {
        rc_->setMicService(false, nullptr);
        poll_->stop();
        if (wasOn) elog::info(kArea, TR("Kikapcsolva."));
    } else if (!rc_->setMicService(true, &err)) {
        failStart(err);
    } else {
        poll_->start();
        starting_ = true;
        if (cfg_.cert == Tailscale) startTailscale();
        else if (!QSslSocket::supportsSsl()) failStart(TR("Ezen a gépen nincs TLS (HTTPS) támogatás. Linuxon az OpenSSL 3 kell hozzá."));
        else if (cfg_.cert == CertFile) {
            const QSslConfiguration ssl = sslFrom(readAll(cfg_.certFile), readAll(cfg_.keyFile), &err);
            if (!err.isEmpty()) failStart(err);
            else startServer(ssl, true);
        } else {
            makeCert();
        }
    }
    emit statusChanged();
    emit micsChanged();
}

void RemoteMic::failStart(const QString &why)
{
    starting_ = running_ = false;
    error_ = why;
    elog::warning(kArea, why);
    emit statusChanged();
}

void RemoteMic::startServer(const QSslConfiguration &ssl, bool tls)
{
    MicServer::Config c;
    c.on = true;
    c.tls = tls;
    c.address = tls ? QHostAddress(QHostAddress::Any) : QHostAddress(QHostAddress::LocalHost);
    c.port = quint16(cfg_.port);
    c.networks = RemoteControl::loadConfig().networks;
    c.ssl = ssl;
    emit doStart(c);
}

QSslConfiguration RemoteMic::sslFrom(const QByteArray &cert, const QByteArray &key, QString *err)
{
    QSslConfiguration ssl = QSslConfiguration::defaultConfiguration();
    const QList<QSslCertificate> chain = QSslCertificate::fromData(cert, QSsl::Pem);
    QSslKey k(key, QSsl::Rsa, QSsl::Pem);
    if (k.isNull()) k = QSslKey(key, QSsl::Ec, QSsl::Pem);
    if (chain.isEmpty() || k.isNull()) {
        *err = TR("A tanúsítvány vagy a kulcs fájlja nem olvasható (PEM formátum kell, jelszó nélküli kulccsal).");
        return ssl;
    }
    if (k.algorithm() == QSsl::Ec && QSslSocket::activeBackend() != QLatin1String("openssl")) {
        *err = TR("Ezen a rendszeren csak RSA kulcsú tanúsítvány használható; ez EC kulcsú.");
        return ssl;
    }
    if (chain.first().expiryDate() < QDateTime::currentDateTimeUtc()) {
        *err = TR("A tanúsítvány lejárt: %1").arg(chain.first().expiryDate().toString(QStringLiteral("yyyy-MM-dd")));
        return ssl;
    }
    ssl.setLocalCertificateChain(chain);
    ssl.setPrivateKey(k);
    ssl.setPeerVerifyMode(QSslSocket::VerifyNone);
    ssl.setProtocol(QSsl::TlsV1_2OrLater);
    fingerprint_ = QString::fromLatin1(chain.first().digest(QCryptographicHash::Sha256).toHex(':').toUpper());
    return ssl;
}

// Az Éter saját tanúsítványa: egyszer készül el, és addig marad, amíg a gép címe benne van és nem jár le (a telefon minden
// új tanúsítványnál újra figyelmeztet).
void RemoteMic::makeCert()
{
    const QStringList now = localAddresses();
    const QByteArray cert = readAll(configFile("mic-cert.pem")), key = readAll(configFile("mic-key.pem"));
    if (const QList<QSslCertificate> have = QSslCertificate::fromData(cert, QSsl::Pem); !have.isEmpty() && !key.isEmpty()) {
        const QString names = QSettings().value("remotemic/certNames").toString();
        bool covered = true;
        for (const QString &a : now) covered = covered && names.split(QLatin1Char(' ')).contains(a);
        if (covered && have.first().expiryDate() > QDateTime::currentDateTimeUtc().addDays(30)) {
            QString err;
            const QSslConfiguration ssl = sslFrom(cert, key, &err);
            if (err.isEmpty()) return startServer(ssl, true);
        }
    }
    const QString host = QHostInfo::localHostName();
    QStringList names{host, host.section(QLatin1Char('.'), 0, 0) + QStringLiteral(".local"), QStringLiteral("localhost"), QStringLiteral("127.0.0.1")};
    names += now;
    // A korábbi címek is benne maradnak (a DHCP visszaadhat egy régit), legfeljebb húsz név.
    for (const QString &n : QSettings().value("remotemic/certNames").toString().split(QLatin1Char(' '), Qt::SkipEmptyParts)) names << n;
    names.removeDuplicates();
    names = names.mid(0, 20);
    const int gen = generation_;
    const QPointer<RemoteMic> self(this);
    auto *worker = QThread::create([self, names, host, gen] {
        const selfcert::Pair p = selfcert::create(QStringLiteral("Éter – %1").arg(host), names, QDateTime::currentDateTimeUtc().addDays(-1), 800);
        QMetaObject::invokeMethod(qApp, [self, p, names, gen] {
            if (!self || self->generation_ != gen) return;
            QString err;
            auto write = [&](const QString &path, const QByteArray &data) {
                QDir().mkpath(QFileInfo(path).absolutePath());
                QSaveFile f(path);
                return f.open(QIODevice::WriteOnly) && f.setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner) && f.write(data) == data.size() && f.commit();
            };
            if (!p.ok() || !write(configFile("mic-key.pem"), p.keyPem) || !write(configFile("mic-cert.pem"), p.certPem))
                return self->failStart(TR("A tanúsítvány nem készült el."));
            QSettings().setValue("remotemic/certNames", names.join(QLatin1Char(' ')));
            const QSslConfiguration ssl = self->sslFrom(p.certPem, p.keyPem, &err);
            if (!err.isEmpty()) return self->failStart(err);
            elog::info(kArea, TR("Új tanúsítvány készült a távoli mikrofonhoz."));
            self->startServer(ssl, true);
            emit self->statusChanged();
        });
    });
    connect(worker, &QThread::finished, worker, &QObject::deleteLater);
    worker->start();
}

// Tailscale: a TLS-t (érvényes tanúsítvánnyal) a Tailscale végzi („tailscale serve”), és a kéréseket a saját gépen, a 127.0.0.1
// címen adja tovább; más innen nem éri el a szervert.
void RemoteMic::startTailscale()
{
    const QString prog = tailscaleProgram();
    if (prog.isEmpty()) return failStart(TR("A Tailscale program nem található ezen a gépen."));
    const int gen = generation_, port = cfg_.port;
    auto *p = new QProcess(this);
    connect(p, &QProcess::errorOccurred, this, [this, p, gen](QProcess::ProcessError e) {
        if (e != QProcess::FailedToStart) return;
        p->deleteLater();
        if (gen == generation_) failStart(TR("A Tailscale nem indítható: %1").arg(p->errorString()));
    });
    connect(p, &QProcess::finished, this, [this, p, prog, gen, port](int, QProcess::ExitStatus) {
        const QJsonObject self = QJsonDocument::fromJson(p->readAllStandardOutput()).object().value("Self").toObject();
        p->deleteLater();
        if (gen != generation_) return;
        QString host = self.value("DNSName").toString();
        while (host.endsWith(QLatin1Char('.'))) host.chop(1);
        if (host.isEmpty()) return failStart(TR("A Tailscale nem fut, vagy nincs bejelentkezve."));
        auto *sv = new QProcess(this);
        sv->setProcessChannelMode(QProcess::MergedChannels);
        QTimer::singleShot(20000, sv, [sv] { sv->kill(); });       // első alkalommal kérdezhet: ne várjon örökké
        connect(sv, &QProcess::finished, this, [this, sv, gen, port, host](int code, QProcess::ExitStatus st) {
            const QString out = QString::fromUtf8(sv->readAll()).trimmed();
            sv->deleteLater();
            if (gen != generation_) return;
            if (code != 0 || st != QProcess::NormalExit)
                return failStart(TR("A Tailscale nem adott HTTPS-címet (a Tailscale felületén engedélyezni kell a HTTPS-t): %1").arg(out.left(300)));
            tsOn_ = true;
            tsPort_ = port;
            tsHost_ = host;
            startServer(QSslConfiguration(), false);
            emit statusChanged();
        });
        sv->start(prog, {QStringLiteral("serve"), QStringLiteral("--bg"), QStringLiteral("--https=%1").arg(port), QStringLiteral("http://127.0.0.1:%1").arg(port)});
    });
    p->start(prog, {QStringLiteral("status"), QStringLiteral("--json")});
}

void RemoteMic::stopTailscale()
{
    if (!tsOn_) return;
    tsOn_ = false;
    QProcess::startDetached(tailscaleProgram(), {QStringLiteral("serve"), QStringLiteral("--https=%1").arg(tsPort_), QStringLiteral("off")});
}

QStringList RemoteMic::urls() const
{
    if (cfg_.cert == Tailscale) return tsHost_.isEmpty() ? QStringList() : QStringList{QStringLiteral("https://%1:%2/mic").arg(tsHost_).arg(cfg_.port)};
    QStringList out;
    if (cfg_.cert == CertFile) {
        // A saját tanúsítvány a benne lévő névre szól.
        const QList<QSslCertificate> chain = QSslCertificate::fromData(readAll(cfg_.certFile), QSsl::Pem);
        if (!chain.isEmpty())
            for (const QString &n : chain.first().subjectAlternativeNames().values(QSsl::DnsEntry))
                if (!n.startsWith(QLatin1Char('*'))) out << QStringLiteral("https://%1:%2/mic").arg(n).arg(cfg_.port);
    }
    for (const QString &a : localAddresses()) out << QStringLiteral("https://%1:%2/mic").arg(a).arg(cfg_.port);
    return out;
}

QString RemoteMic::url() const { return urls().value(0); }

QString RemoteMic::statusText() const
{
    if (!cfg_.enabled) return TR("Kikapcsolva");
    if (!error_.isEmpty()) return error_;
    if (starting_) return TR("Indul…");
    if (!running_) return TR("Nem fut");
    const QStringList u = urls();
    return TR("Fut · a telefonon: %1").arg(u.isEmpty() ? TR("(nincs hálózati cím)") : u.join(QStringLiteral("  ")));
}

// ---- Eszközök -----------------------------------------------------------------------------------------------------

RemoteMic::Mic *RemoteMic::byKey(int key)
{
    for (Mic &m : mics_)
        if (m.key == key) return &m;
    return nullptr;
}

RemoteMic::Mic *RemoteMic::bySid(const QByteArray &sid)
{
    for (Mic &m : mics_)
        if (!m.sid.isEmpty() && m.sid == sid) return &m;
    return nullptr;
}

int RemoteMic::onAirCount() const
{
    return int(std::count_if(mics_.cbegin(), mics_.cend(), [](const Mic &m) { return m.state == OnAir; }));
}

QString RemoteMic::onAirNames() const
{
    QStringList l;
    for (const Mic &m : mics_)
        if (m.state == OnAir) l << m.name;
    return l.join(QStringLiteral(", "));
}

// A kapcsolat megnyitása: az eszköz aláírja a nevét, az időt és egy véletlen számot, az Éter pedig a választ, így a két oldal
// a tanúsítványtól függetlenül is felismeri egymást.
HttpResponse RemoteMic::open(const HttpRequest &rq)
{
    auto reply = [](int status, const QJsonObject &o) {
        HttpResponse r;
        r.status = status;
        r.body = QJsonDocument(o).toJson(QJsonDocument::Compact);
        return r;
    };
    const QJsonObject b = QJsonDocument::fromJson(rq.body).object();
    const QString dev = b.value("dev").toString().left(12), nonce = b.value("nonce").toString().left(64);
    const qint64 ts = qint64(b.value("ts").toDouble());
    const Device *d = rc_->verified(dev, QStringLiteral("ETR1 mic\n%1\n%2\n%3").arg(dev).arg(ts).arg(nonce).toUtf8(), b.value("sig").toString());
    if (!running_ || !d) return reply(403, {{"error", "device"}, {"message", TR("Ez az eszköz nincs párosítva (vagy letiltották).")}});
    if (std::llabs(ts - nowMs()) > 60000)
        return reply(403, {{"error", "clock"}, {"now", double(nowMs())}, {"message", TR("A telefon órája eltér az Éterétől.")}});
    if (ts <= lastOpen_.value(dev)) return reply(403, {{"error", "replay"}, {"message", TR("ismételt vagy régi parancs")}});
    if (!(d->rights & (remotectl::Mic | remotectl::MicSelf))) return reply(403, {{"error", "right"}, {"message", TR("Ennek az eszköznek nincs „Távoli mikrofon” joga.")}});
    lastOpen_.insert(dev, ts);

    RemoteMic::Mic *m = nullptr;
    for (RemoteMic::Mic &x : mics_)
        if (x.dev == dev) m = &x;
    if (m) {
        // Ugyanaz az eszköz jött vissza: az engedélye megmarad, de a mikrofonja zárva.
        const bool air = m->state == OnAir;
        dropSession(*m);
        if (air) {
            m->state = Allowed;
            emit airChanged();
        }
        m->state = m->wasAllowed ? Allowed : m->state == Requested ? Requested : Testing;
    } else {
        QVector<bool> used(Engine::kMics, false);
        for (const RemoteMic::Mic &x : std::as_const(mics_))
            if (x.slot >= 0) used[x.slot] = true;
        if (!used.contains(false)) {
            // Egy régen megszakadt bejegyzés helye felszabadítható.
            int oldest = -1;
            for (int i = 0; i < mics_.size(); ++i)
                if (mics_[i].state == Lost && (oldest < 0 || mics_[i].lostSince < mics_[oldest].lostSince)) oldest = i;
            if (oldest < 0) return reply(409, {{"error", "full"}, {"message", TR("Már %1 távoli mikrofon csatlakozik.").arg(int(Engine::kMics))}});
            used[mics_[oldest].slot] = false;
            mics_.remove(oldest);
        }
        RemoteMic::Mic x;
        x.key = ++nextKey_;
        x.dev = dev;
        x.slot = int(used.indexOf(false));
        mics_.push_back(x);
        m = &mics_.last();
    }
    m->name = d->name;
    m->rights = d->rights;
    m->address = cfg_.cert == Tailscale ? QStringLiteral("Tailscale") : QHostAddress(rq.peer.toIPv4Address() ? QHostAddress(rq.peer.toIPv4Address()) : rq.peer).toString();
    m->rejected = false;
    m->lostSince = 0;
    QByteArray sid(24, 0);
    randombytes_buf(sid.data(), size_t(sid.size()));
    m->sid = sid.toHex();
    engine_->micChannel(m->slot).gain.store(float(std::pow(10.0, m->gainDb / 20.0)));
    engine_->micChannel(m->slot).open(latencyMs(cfg_.latency), cfg_.process);
    const QByteArray id = m->sid;
    const int slot = m->slot;
    QMetaObject::invokeMethod(server_, [this, id, slot] { server_->addSession(id, slot); }, Qt::BlockingQueuedConnection);
    elog::info(kArea, TR("Csatlakozott: %1 (%2)").arg(m->name, m->address));
    emit micsChanged();
    return reply(200, {{"sid", QString::fromLatin1(m->sid)}, {"sig", rc_->signText(QStringLiteral("ETR1 micopen\n%1\n%2").arg(nonce, QString::fromLatin1(m->sid)).toUtf8())},
                       {"program", cfg_.sendProgram}});
}

// A kiszolgáló előbb felejti el a kapcsolatot, csak utána szabadul fel a csatorna (más hangja ne kerüljön bele).
void RemoteMic::dropSession(Mic &m, bool byStudio)
{
    if (!m.sid.isEmpty()) {
        const QByteArray sid = m.sid;
        QMetaObject::invokeMethod(server_, [this, sid, byStudio] { server_->removeSession(sid, byStudio); }, Qt::BlockingQueuedConnection);
        m.sid.clear();
    }
    if (m.slot >= 0) engine_->micChannel(m.slot).close();
    m.pfl = false;
    m.peak = 0;
}

void RemoteMic::forgetMic(int key, bool byStudio)
{
    for (int i = 0; i < mics_.size(); ++i)
        if (mics_[i].key == key) {
            const bool air = mics_[i].state == OnAir;
            dropSession(mics_[i], byStudio);
            mics_.remove(i);
            if (air) emit airChanged();
            emit micsChanged();
            return;
        }
}

void RemoteMic::disconnectMic(int key)
{
    if (const Mic *m = byKey(key)) rc_->note(m->name, TR("távoli mikrofon: bontva"), true);
    forgetMic(key, true);
}

void RemoteMic::refreshRights()
{
    QVector<int> gone;
    for (Mic &m : mics_) {
        const Device *found = nullptr;
        const QVector<Device> all = rc_->devices();
        for (const Device &d : all)
            if (d.id == m.dev && !d.blocked) found = &d;
        if (!found || !(found->rights & (remotectl::Mic | remotectl::MicSelf))) gone << m.key;
        else {
            m.rights = found->rights;
            m.name = found->name;
        }
    }
    for (int k : gone) forgetMic(k);
}

void RemoteMic::control(const QByteArray &sid, const QString &op)
{
    Mic *m = bySid(sid);
    if (!m) return;
    if (op == QLatin1String("request") && m->state == Testing) {
        m->state = Requested;
        m->rejected = false;
        m->requestedAt = nowMs();
        rc_->note(m->name, TR("adásba kér"), true);
        emit requested(m->name);
    } else if (op == QLatin1String("withdraw") || op == QLatin1String("finish")) {
        const int key = m->key;
        if (m->state == OnAir) closeAir(key, TR("befejezte"));
        m = byKey(key);
        m->state = Testing;
        m->wasAllowed = false;
    } else if (op == QLatin1String("bye")) {
        return forgetMic(m->key);
    }
    emit micsChanged();
    if (Mic *x = bySid(sid)) sendStatus(*x);
}

void RemoteMic::allow(int key)
{
    Mic *m = byKey(key);
    if (!m || m->state != Requested) return;
    m->state = Allowed;
    m->wasAllowed = true;
    rc_->note(m->name, TR("távoli mikrofon: engedélyezve"), true);
    if (cfg_.openOnAllow) {
        QString why;
        if (!openAir(key, &why)) emit notice(why, true);
    }
    emit micsChanged();
}

void RemoteMic::reject(int key)
{
    Mic *m = byKey(key);
    if (!m || m->state != Requested) return;
    m->state = Testing;
    m->rejected = true;
    rc_->note(m->name, TR("távoli mikrofon: elutasítva"), true);
    emit micsChanged();
}

bool RemoteMic::openAir(int key, QString *why, bool bySelf)
{
    Mic *m = byKey(key);
    if (!m || m->sid.isEmpty() || m->state == Lost) {
        if (why) *why = TR("Ez a távoli mikrofon nincs kapcsolatban.");
        return false;
    }
    if (m->state == OnAir) return true;
    if (m->state != Allowed && !bySelf) {
        if (why) *why = TR("Ez az eszköz még nem kért adásba lépést.");
        return false;
    }
    if (onAirCount() >= kMaxOnAir) {
        if (why) *why = TR("Egyszerre legfeljebb %1 távoli mikrofon lehet adásban.").arg(kMaxOnAir);
        return false;
    }
    m->state = OnAir;
    m->wasAllowed = true;
    m->airSince = nowMs();
    if (m->pfl) setPfl(key, false);
    engine_->micChannel(m->slot).air.store(true);
    rc_->note(m->name, TR("távoli mikrofon: adásban"), true);
    elog::info(kArea, TR("Adásban: %1").arg(m->name));
    const QByteArray sid = m->sid;
    emit airChanged();
    emit micsChanged();
    if (const Mic *x = bySid(sid)) sendStatus(*x);
    return true;
}

void RemoteMic::closeAir(int key, const QString &reason)
{
    Mic *m = byKey(key);
    if (!m || m->state != OnAir) return;
    m->state = Allowed;
    if (m->slot >= 0) engine_->micChannel(m->slot).air.store(false);
    const QString what = reason.isEmpty() ? TR("távoli mikrofon: zárva") : TR("távoli mikrofon: zárva (%1)").arg(reason);
    rc_->note(m->name, what, true);
    elog::info(kArea, QStringLiteral("%1: %2").arg(m->name, what));
    const QByteArray sid = m->sid;
    emit airChanged();
    emit micsChanged();
    if (const Mic *x = bySid(sid)) sendStatus(*x);
}

void RemoteMic::closeAllAir(const QString &reason)
{
    for (int i = 0; i < mics_.size(); ++i)
        if (mics_[i].state == OnAir) closeAir(mics_[i].key, reason);
}

void RemoteMic::setGain(int key, float db)
{
    if (Mic *m = byKey(key)) {
        m->gainDb = std::clamp(db, -30.f, 15.f);
        engine_->micChannel(m->slot).gain.store(float(std::pow(10.0, m->gainDb / 20.0)));
    }
}

void RemoteMic::setPfl(int key, bool on)
{
    if (Mic *m = byKey(key)) {
        m->pfl = on && !m->sid.isEmpty();
        engine_->micChannel(m->slot).pfl.store(m->pfl);
        emit micsChanged();
    }
}

Result RemoteMic::selfAir(const Device &d, bool on)
{
    for (const Mic &m : std::as_const(mics_))
        if (m.dev == d.id) {
            if (!on) {
                closeAir(m.key, TR("az eszközről"));
                return {true, TR("távoli mikrofon ki"), {}};
            }
            QString why;
            if (!openAir(m.key, &why, true)) return {false, why, {}};
            return {true, TR("távoli mikrofon be (a stúdió nélkül)"), {}};
        }
    return {false, TR("Ez a távoli mikrofon nincs kapcsolatban."), {}};
}

// ---- Figyelés -----------------------------------------------------------------------------------------------------

void RemoteMic::poll()
{
    ++ticks_;
    const qint64 now = nowMs();
    bool changed = false;
    QVector<int> forget, closeKeys;
    for (Mic &m : mics_) {
        if (m.sid.isEmpty()) {
            if (m.state == Lost && now - m.lostSince > 10 * 60 * 1000) forget << m.key;
            continue;
        }
        MicServer::Link &l = server_->link[m.slot];
        eter::MicChannel &ch = engine_->micChannel(m.slot);
        m.peak = std::max(ch.peak.exchange(0.f), m.peak * 0.75f);
        const bool muted = l.muted.load();
        changed = changed || muted != m.muted;
        m.muted = muted;
        // Felvétel (20 ms) + a küldés fele + a tartalék + a kimenet kb. 20 ms-a.
        m.delayMs = 40 + l.rttMs.load() / 2 + ch.fillMs.load();
        m.dropouts = l.lost.load() + (m.state == OnAir ? ch.underruns.load() : 0);
        const qint64 quiet = now - l.lastUp.load();
        if (m.state == OnAir && quiet > cfg_.dropSecs * 1000) closeKeys << m.key;
        else if (m.state != OnAir && quiet > 4000) closeKeys << m.key;
    }
    for (int k : closeKeys) {
        Mic *m = byKey(k);
        const bool air = m->state == OnAir;
        if (air) {
            closeAir(k, TR("megszakadt a kapcsolat"));
            m = byKey(k);
            emit notice(TR("%1: megszakadt a kapcsolat, a távoli mikrofon zárva.").arg(m->name), true);
        }
        dropSession(*m);
        if (!m->wasAllowed) {
            forget << k;                    // csak próbálta: nem marad nyoma
        } else {
            m->state = Lost;
            m->lostSince = now;
        }
        changed = true;
    }
    for (int k : forget) forgetMic(k);
    if (changed) emit micsChanged();
    if (ticks_ % 2 == 0)
        for (const Mic &m : std::as_const(mics_))
            if (!m.sid.isEmpty()) sendStatus(m);
    if (!mics_.isEmpty()) emit meters();
}

void RemoteMic::sendStatus(const Mic &m)
{
    static const char *names[] = {"testing", "requested", "allowed", "air", "lost"};
    QJsonObject o = buildInfo ? buildInfo() : QJsonObject();
    o.insert("st", QLatin1String(names[m.state]));
    if (m.rejected) o.insert("rejected", true);
    if (m.state == OnAir) o.insert("airMs", double(nowMs() - m.airSince));
    o.insert("self", bool(m.rights & remotectl::MicSelf) && rc_->live());
    o.insert("selfRight", bool(m.rights & remotectl::MicSelf));
    o.insert("delay", m.delayMs);
    o.insert("program", cfg_.sendProgram);
    o.insert("name", m.name);
    emit doStatus(m.sid, QJsonDocument(o).toJson(QJsonDocument::Compact));
}
