#include "MicServer.h"
#include "audio/Engine.h"
#include "core/ErrorLog.h"
#include "i18n.h"

#include <QDateTime>
#include <QSslSocket>
#include <QTcpServer>
#include <QTimer>
#include <algorithm>

using remotectl::HttpRequest;
using remotectl::HttpResponse;

namespace {
constexpr int kMaxConns = 64, kMaxPerPeer = 16, kMaxAudio = 64 * 1024, kMaxVt = 256 * 1024;
constexpr int kBlockFrames = 960;                    // 20 ms
qint64 nowMs() { return QDateTime::currentMSecsSinceEpoch(); }
const QString kArea = QStringLiteral("Távoli mikrofon");
} // namespace

class MicListener : public QTcpServer {
public:
    MicListener(MicServer *s) : QTcpServer(s), s_(s) {}
protected:
    void incomingConnection(qintptr fd) override { s_->incoming(fd); }
private:
    MicServer *s_;
};

void MicServer::start(const Config &c)
{
    stop();
    cfg_ = c;
    if (!c.on) return;
    server_ = new MicListener(this);
    if (!server_->listen(c.address, c.port)) {
        const QString e = server_->errorString();
        delete server_;
        server_ = nullptr;
        emit started(false, TR("A távoli mikrofon szervere nem indult el (%1. port): %2").arg(c.port).arg(e));
        return;
    }
    tick_ = new QTimer(this);
    tick_->setTimerType(Qt::PreciseTimer);
    connect(tick_, &QTimer::timeout, this, &MicServer::tick);
    tick_->start(20);
    sweep_ = new QTimer(this);
    connect(sweep_, &QTimer::timeout, this, &MicServer::sweep);
    sweep_->start(1000);
    emit started(true, QString());
}

void MicServer::stop()
{
    delete tick_;
    delete sweep_;
    tick_ = sweep_ = nullptr;
    delete server_;
    server_ = nullptr;
    for (QSslSocket *s : conns_.keys()) drop(s);
    conns_.clear();
    perPeer_.clear();
    sessions_.clear();
    engine_->setMicReturn(false);
}

void MicServer::incoming(qintptr fd)
{
    auto *s = new QSslSocket(this);
    if (!s->setSocketDescriptor(fd)) {
        delete s;
        return;
    }
    const QString peer = s->peerAddress().toString();
    bool allowed = !cfg_.tls && s->peerAddress().isLoopback();
    for (const QString &n : cfg_.networks) allowed = allowed || remotectl::addressIn(s->peerAddress(), n);
    if (!allowed || conns_.size() >= kMaxConns || (cfg_.tls && perPeer_.value(peer) >= kMaxPerPeer)) {
        elog::writeKeyed(elog::Warning, kArea, TR("Kapcsolat elutasítva: %1 (nem engedélyezett hálózat vagy túl sok kapcsolat)").arg(peer),
                         QStringLiteral("remotemic-peer-") + peer, 10 * 60 * 1000);
        s->abort();
        s->deleteLater();
        return;
    }
    s->setSocketOption(QAbstractSocket::LowDelayOption, 1);
    Conn c;
    c.id = ++nextId_;
    c.last = nowMs();
    c.peer = peer;
    conns_.insert(s, c);
    ++perPeer_[peer];
    connect(s, &QIODevice::readyRead, this, [this, s] { readable(s); });
    connect(s, &QAbstractSocket::disconnected, this, [this, s] { drop(s); });
    connect(s, &QAbstractSocket::errorOccurred, this, [this, s] { drop(s); });
    if (cfg_.tls) {
        s->setSslConfiguration(cfg_.ssl);
        s->startServerEncryption();
    }
}

void MicServer::drop(QSslSocket *s)
{
    const auto it = conns_.find(s);
    if (it == conns_.end()) return;
    if (--perPeer_[it->peer] <= 0) perPeer_.remove(it->peer);
    conns_.erase(it);
    for (Session &ss : sessions_)
        if (ss.down == s) {
            ss.down = nullptr;
            link[ss.slot].down.store(false);
        }
    s->disconnect(this);
    s->abort();
    s->deleteLater();
}

void MicServer::sweep()
{
    const qint64 now = nowMs();
    for (QSslSocket *s : conns_.keys()) {
        const Conn &c = conns_[s];
        const bool shaking = cfg_.tls && !s->isEncrypted();
        if (!c.down && now - c.last > (shaking || !c.buf.isEmpty() ? 10000 : 30000)) drop(s);
    }
}

void MicServer::readable(QSslSocket *s)
{
    for (;;) {
        const auto it = conns_.find(s);
        if (it == conns_.end()) return;
        Conn &c = *it;
        c.buf += s->readAll();
        c.last = nowMs();
        if (c.busy || c.down) {                      // válasz előtt újabb kérés: a böngésző ilyet nem küld
            if (c.buf.size() > remotectl::kMaxHttpHeader + kMaxVt) drop(s);
            return;
        }
        if (c.buf.isEmpty()) return;
        HttpRequest rq;
        qsizetype used = 0;
        const int bad = remotectl::parseHttp(c.buf, &rq, &used, [](const QString &path) {
            return path == QLatin1String("/api/mic/up") ? kMaxAudio : path == QLatin1String("/api/vt/up") ? kMaxVt : remotectl::kMaxHttpBody;
        });
        if (bad < 0) return;                         // még jön
        if (bad > 0) {
            HttpResponse r;
            r.status = bad;
            r.body = "{}";
            sendTo(s, r);
            s->disconnectFromHost();
            return;
        }
        c.buf.remove(0, used);
        rq.peer = s->peerAddress();
        rq.secure = true;
        handle(s, rq);
    }
}

void MicServer::handle(QSslSocket *s, HttpRequest &rq)
{
    const bool mine = rq.path == QLatin1String("/api/mic/up") || rq.path == QLatin1String("/api/mic/down") || rq.path == QLatin1String("/api/mic/ctl");
    if (!mine) {
        conns_[s].busy = true;
        emit forward(conns_[s].id, rq);
        return;
    }
    HttpResponse r;
    r.body = "{}";
    const QByteArray host = rq.headers.value("host").toLower(), origin = rq.headers.value("origin").toLower();
    const auto it = sessions_.find(rq.headers.value("x-eter-mic"));
    if (!origin.isEmpty() && origin != "https://" + host) r.status = 403;
    else if (it == sessions_.end()) r.status = 403;
    else if (rq.path == QLatin1String("/api/mic/up") && rq.method == QLatin1String("POST")) {
        upload(*it, rq.body);
    } else if (rq.path == QLatin1String("/api/mic/ctl") && rq.method == QLatin1String("POST")) {
        const QString op = QString::fromLatin1(rq.body.left(16));
        static const QStringList ops{QStringLiteral("request"), QStringLiteral("withdraw"), QStringLiteral("finish"), QStringLiteral("bye")};
        if (ops.contains(op)) emit control(it.key(), op);
        else r.status = 400;
    } else if (rq.path == QLatin1String("/api/mic/down") && rq.method == QLatin1String("GET")) {
        if (it->down) drop(it->down);
        const auto again = sessions_.find(rq.headers.value("x-eter-mic"));
        again->down = s;
        conns_[s].down = true;
        link[again->slot].down.store(true);
        s->write("HTTP/1.1 200 OK\r\nContent-Type: application/octet-stream\r\nTransfer-Encoding: chunked\r\nCache-Control: no-store\r\n"
                 "X-Content-Type-Options: nosniff\r\nX-Accel-Buffering: no\r\nCross-Origin-Resource-Policy: same-origin\r\n\r\n");
        return;
    } else {
        r.status = 405;
    }
    sendTo(s, r);
}

void MicServer::sendTo(QSslSocket *s, const HttpResponse &r) { s->write(remotectl::httpBytes(r, true)); }

void MicServer::reply(quint64 id, const HttpResponse &r)
{
    for (auto it = conns_.begin(); it != conns_.end(); ++it)
        if (it->id == id) {
            QSslSocket *s = it.key();
            it->busy = false;
            sendTo(s, r);
            if (!it->buf.isEmpty()) readable(s);
            return;
        }
}

// Törzs: u32 sorszám (20 ms-os egységben), u8 jelzők (1: némítva, 2: kéri az adást), u8 0, u16 mért oda-vissza idő, majd a
// hang (960 minta egységenként, előjeles 16 bit). A kérések sorrendje felcserélődhet: a sorszám szerint áll össze.
void MicServer::upload(Session &ss, const QByteArray &body)
{
    const auto *b = reinterpret_cast<const uchar *>(body.constData());
    if (body.size() < 8 || (body.size() - 8) % (kBlockFrames * 2) != 0) return;
    Link &l = link[ss.slot];
    const quint32 seq = quint32(b[0]) | (quint32(b[1]) << 8) | (quint32(b[2]) << 16) | (quint32(b[3]) << 24);
    const bool muted = b[4] & 1;
    ss.wantReturn = b[4] & 2;
    l.muted.store(muted);
    l.rttMs.store(int(b[6]) | (int(b[7]) << 8));
    l.lastUp.store(nowMs());
    const int n = int((body.size() - 8) / 2);
    if (n <= 0) return;
    if (!ss.started) {
        ss.started = true;
        ss.next = seq;
    }
    if (qint32(seq - ss.next) < 0 || seq - ss.next > 500) {
        if (seq - ss.next <= 500 || qint32(seq - ss.next) > 0) {      // nagy ugrás (a telefon sokáig nem küldött)
            ss.pending.clear();
            ss.next = seq;
        } else {
            return;                                                   // elkésett: a helyét már csend tölti ki
        }
    }
    QVector<float> x(n, 0.f);
    if (!muted)
        for (int i = 0; i < n; ++i) x[i] = float(qint16(quint16(b[8 + i * 2]) | (quint16(b[9 + i * 2]) << 8))) / 32768.f;
    ss.pending.insert(seq, x);
    eter::MicChannel &ch = engine_->micChannel(ss.slot);
    for (;;) {
        const auto it = ss.pending.find(ss.next);
        if (it != ss.pending.end()) {
            ch.push(it->constData(), int(it->size()));
            ss.next += quint32(it->size() / kBlockFrames);
            ss.pending.erase(it);
            continue;
        }
        if (ss.pending.isEmpty() || ss.pending.lastKey() - ss.next < 10) break;
        // Kétszáz ms óta hiányzik egy darab: csend kerül a helyére.
        const quint32 gap = ss.pending.firstKey() - ss.next;
        const std::vector<float> quiet(size_t(gap) * kBlockFrames, 0.f);
        ch.push(quiet.data(), int(quiet.size()));
        l.lost.fetch_add(1);
        ss.next = ss.pending.firstKey();
    }
}

void MicServer::chunk(QSslSocket *s, char type, const QByteArray &payload)
{
    // A keret: típus, hossz (u32), tartalom; a HTTP darabolásában egy darab.
    const quint32 n = quint32(payload.size());
    QByteArray f;
    f.reserve(payload.size() + 24);
    f += QByteArray::number(payload.size() + 5, 16) + "\r\n";
    f += type;
    for (int k = 0; k < 32; k += 8) f += char((n >> k) & 255);
    f += payload + "\r\n";
    s->write(f);
}

void MicServer::sendStatus(const QByteArray &sid, const QByteArray &json)
{
    const auto it = sessions_.constFind(sid);
    if (it == sessions_.cend() || !it->down || it->down->bytesToWrite() + it->down->encryptedBytesToWrite() > 256 * 1024) return;
    chunk(it->down, 2, json);
}

void MicServer::tick()
{
    bool want = false;
    for (const Session &ss : std::as_const(sessions_)) want = want || (ss.down && ss.wantReturn);
    engine_->setMicReturn(want);
    if (!want) return;
    constexpr int kMax = 4800;
    static thread_local std::vector<float> base(kMax), m[eter::Engine::kMics];
    float *mics[eter::Engine::kMics];
    for (int k = 0; k < eter::Engine::kMics; ++k) {
        m[k].resize(kMax);
        mics[k] = m[k].data();
    }
    const int n = engine_->readMicReturn(base.data(), mics, kMax);
    if (n <= 0) return;
    for (const Session &ss : std::as_const(sessions_)) {
        if (!ss.down || !ss.wantReturn) continue;
        if (ss.down->bytesToWrite() + ss.down->encryptedBytesToWrite() > 64 * 1024) continue;     // a telefon nem győzi: kimarad
        QByteArray pcm(n * 2, Qt::Uninitialized);
        for (int i = 0; i < n; ++i) {
            float v = base[size_t(i)];
            for (int k = 0; k < eter::Engine::kMics; ++k)
                if (k != ss.slot) v += m[k][size_t(i)];
            const auto q = quint16(qint16(std::clamp(v, -1.f, 1.f) * 32767.f));
            pcm[i * 2] = char(q & 255);
            pcm[i * 2 + 1] = char(q >> 8);
        }
        chunk(ss.down, 1, pcm);
    }
}

void MicServer::addSession(const QByteArray &sid, int slot)
{
    Session ss;
    ss.slot = slot;
    Link &l = link[slot];
    l.lastUp.store(nowMs());
    l.rttMs.store(0);
    l.lost.store(0);
    l.muted.store(false);
    l.down.store(false);
    sessions_.insert(sid, ss);
}

void MicServer::removeSession(const QByteArray &sid, bool byStudio)
{
    const auto it = sessions_.find(sid);
    if (it == sessions_.end()) return;
    QSslSocket *d = it->down;
    if (d) {
        if (byStudio) chunk(d, 3, {});
        d->write("0\r\n\r\n");                       // a folyam szabályos vége
        d->flush();
    }
    sessions_.erase(it);
    if (d) drop(d);
}
