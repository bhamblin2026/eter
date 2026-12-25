#include "ember/EmberClient.h"

#include "i18n.h"

#include <QLocale>
#include <QTcpSocket>
#include <QtEndian>
#include <algorithm>
#include <cmath>
#include <cstring>
#include <limits>

using ember::Item;

namespace {

constexpr int kMaxItems = 30000, kMaxDepth = 24;                // ennél több jelet nem olvasunk be
constexpr qsizetype kMaxFrame = 1 << 20, kMaxMessage = 8 << 20;
constexpr int kInFlight = 12;                                   // egyszerre ennyi mappa kérdezhető
constexpr qint64 kAnswerMs = 2500;                              // az üres mappára sok pult nem felel
constexpr qint64 kPingAfterMs = 4000, kDeadAfterMs = 12000;

QByteArray lenBytes(qsizetype n)
{
    if (n < 128) return QByteArray(1, char(n));
    QByteArray b;
    for (quint64 v = quint64(n); v; v >>= 8) b.prepend(char(v & 0xff));
    b.prepend(char(0x80 | b.size()));
    return b;
}
QByteArray tlv(int tag, const QByteArray &v) { return QByteArray(1, char(tag)) + lenBytes(v.size()) + v; }
QByteArray intBytes(qint64 v)
{
    QByteArray b;
    for (int i = 7; i >= 0; --i) b.append(char((v >> (8 * i)) & 0xff));
    while (b.size() > 1 && ((b[0] == 0 && !(b[1] & 0x80)) || (uchar(b[0]) == 0xff && (b[1] & 0x80)))) b.remove(0, 1);
    return b;
}
QByteArray berInt(qint64 v) { return tlv(0x02, intBytes(v)); }
constexpr int kCtx = 0xA0, kApp = 0x60;                         // [n] és [APPLICATION n], összetett

qint64 toInt(const uchar *p, qsizetype n)
{
    if (n <= 0 || n > 8) return 0;
    qint64 v = (p[0] & 0x80) ? -1 : 0;
    for (qsizetype i = 0; i < n; ++i) v = qint64((quint64(v) << 8) | p[i]);
    return v;
}

} // namespace

// ---------------------------------------------------------------- S101

quint16 ember::crc(const QByteArray &data)
{
    quint16 c = 0xffff;
    for (const char ch : data) {
        c ^= uchar(ch);
        for (int i = 0; i < 8; ++i) c = (c & 1) ? quint16((c >> 1) ^ 0x8408) : quint16(c >> 1);
    }
    return c;
}

QByteArray ember::frame(const QByteArray &payload)
{
    const quint16 c = quint16(~crc(payload));
    QByteArray out(1, char(0xfe));
    auto put = [&out](uchar b) {
        if (b >= 0xf8) {
            out.append(char(0xfd));
            b ^= 0x20;
        }
        out.append(char(b));
    };
    for (const char ch : payload) put(uchar(ch));
    put(uchar(c & 0xff));
    put(uchar(c >> 8));
    out.append(char(0xff));
    return out;
}

// A Lawo könyvtárai (és így a pultok) a kitevőt az 1,xxx alakú mantisszához adják meg, nem az egész mantisszához, ahogy az
// X.690 írja. A leírás erről nem beszél; a kód a gyakorlatot követi.
QByteArray ember::encodeReal(double v)
{
    if (std::isinf(v)) return QByteArray(1, char(v > 0 ? 0x40 : 0x41));
    if (std::isnan(v)) return QByteArray(1, char(0x42));
    if (v == 0.0) return {};
    int e = 0;
    const double m = std::frexp(std::fabs(v), &e);              // m ∈ [0,5; 1)
    quint64 mant = quint64(std::ldexp(m, 53));
    while (!(mant & 1)) mant >>= 1;
    const QByteArray eb = intBytes(e - 1);
    QByteArray mb;
    for (; mant; mant >>= 8) mb.prepend(char(mant & 0xff));
    return QByteArray(1, char(0x80 | (v < 0 ? 0x40 : 0) | (eb.size() - 1))) + eb + mb;
}

double ember::decodeReal(const uchar *p, qsizetype n)
{
    if (n <= 0) return 0.0;
    if (n == 1) return p[0] == 0x40 ? std::numeric_limits<double>::infinity() : p[0] == 0x41 ? -std::numeric_limits<double>::infinity()
                     : p[0] == 0x42 ? std::numeric_limits<double>::quiet_NaN() : 0.0;
    const int el = 1 + (p[0] & 3);
    if (!(p[0] & 0x80) || n < 1 + el + 1 || n - 1 - el > 8) return std::numeric_limits<double>::quiet_NaN();
    const qint64 e = toInt(p + 1, el);
    quint64 mant = 0;
    for (qsizetype i = 1 + el; i < n; ++i) mant = (mant << 8) | p[i];
    if (!mant) return 0.0;
    int top = 0;
    const double f = std::frexp(double(mant), &top);            // f ∈ [0,5; 1)
    const double v = std::ldexp(f, int(std::clamp<qint64>(e, -5000, 5000)) + 1);
    return (p[0] & 0x40) ? -v : v;
}

QString ember::valueText(const Item *i)
{
    if (!i || !i->value.isValid()) return QStringLiteral("–");
    const QLocale loc;
    switch (i->value.typeId()) {
    case QMetaType::Bool: return i->value.toBool() ? TR("igen") : TR("nem");
    case QMetaType::Double: {
        const double d = i->value.toDouble();
        return std::isinf(d) ? (d < 0 ? QStringLiteral("−∞") : QStringLiteral("∞")) : loc.toString(d, 'f', 1);
    }
    case QMetaType::LongLong: {
        const qint64 v = i->value.toLongLong();
        if (v >= 0 && v < i->enums.size() && !i->enums[int(v)].isEmpty()) return i->enums[int(v)];
        return i->factor > 1 ? loc.toString(double(v) / i->factor, 'f', 1) : loc.toString(v);
    }
    case QMetaType::QByteArray: return QStringLiteral("0x") + QString::fromLatin1(i->value.toByteArray().left(8).toHex());
    default: return i->value.toString().left(60);
    }
}

// ---------------------------------------------------------------- BER

struct EmberClient::Tlv {
    int cls = 0;                        // 0 általános, 1 alkalmazás, 2 környezet
    bool constructed = false;
    int tag = 0;
    const uchar *data = nullptr;
    qsizetype size = 0;
    const uchar *end() const { return data + size; }
    bool is(int c, int t) const { return cls == c && tag == t; }
};

// A következő elem p-től; p utána a rá következőre mutat. Hamis: vége, lezáró (00 00) vagy hibás adat (p = end).
bool EmberClient::next(const uchar *&p, const uchar *end, Tlv *t, int depth)
{
    auto bad = [&] { p = end; return false; };
    if (end - p < 2 || depth > 3 * kMaxDepth + 16) return bad();
    const uchar id = *p++;
    t->cls = id >> 6;
    t->constructed = id & 0x20;
    t->tag = id & 0x1f;
    if (t->tag == 0x1f) {
        quint32 v = 0;
        for (int i = 0;; ++i) {
            if (p >= end || i > 3) return bad();
            const uchar b = *p++;
            v = (v << 7) | (b & 0x7f);
            if (!(b & 0x80)) break;
        }
        t->tag = int(v);
    }
    if (p >= end) return bad();
    const uchar l = *p++;
    if (l == 0x80) {                                            // határozatlan hossz: a lezáróig
        if (!t->constructed) return bad();
        t->data = p;
        const uchar *q = p;
        for (;;) {
            if (end - q < 2) return bad();
            if (q[0] == 0 && q[1] == 0) break;
            Tlv in;
            const uchar *before = q;
            if (!next(q, end, &in, depth + 1) || q <= before) return bad();
        }
        t->size = q - t->data;
        p = q + 2;
        return true;
    }
    quint64 n = l;
    if (l & 0x80) {
        const int k = l & 0x7f;
        if (k > 8 || end - p < k) return bad();
        n = 0;
        for (int i = 0; i < k; ++i) n = (n << 8) | *p++;
    }
    if (n > quint64(end - p)) return bad();
    if (id == 0 && n == 0) return bad();
    t->data = p;
    t->size = qsizetype(n);
    p += n;
    return true;
}

// ---------------------------------------------------------------- Kapcsolat

EmberClient::EmberClient(QObject *parent) : QObject(parent), root_(std::make_unique<Item>())
{
    clock_.start();
    retry_.setSingleShot(true);
    connect(&retry_, &QTimer::timeout, this, [this] {
        if (state_ == Off) return;
        setState(Connecting, error_);
        lastRx_ = clock_.elapsed();
        sock_->connectToHost(host_, quint16(port_));
    });
    tree_.setSingleShot(true);
    tree_.setInterval(250);
    connect(&tree_, &QTimer::timeout, this, &EmberClient::treeChanged);
    newSocket();
    connect(&tick_, &QTimer::timeout, this, [this] {
        const qint64 now = clock_.elapsed();
        if (state_ == Connecting && now - lastRx_ > 5000) {
            dropped(TR("a pult nem válaszol"));
            return;
        }
        if (!connected()) return;
        if (now - lastRx_ > kDeadAfterMs) {
            dropped(TR("a pult nem válaszol"));
            return;
        }
        if (now - lastRx_ > kPingAfterMs && now - lastPing_ > kPingAfterMs) {
            lastPing_ = now;
            sock_->write(ember::frame(QByteArray::fromHex("000e0101")));
        }
        bool late = false;
        for (auto it = flying_.begin(); it != flying_.end();)
            if (now - it.value() > kAnswerMs) {
                it = flying_.erase(it);
                late = true;
            } else {
                ++it;
            }
        if (late) pump();
        // Kész, ha nincs több kérdés, és egy ideje új jel sem jött (egy mappa tartalma több csomagban is érkezhet).
        if (state_ == Reading && queue_.isEmpty() && flying_.isEmpty() && now - lastNew_ > 400) {
            subscribeWanted();
            setState(Ready);
            emit treeChanged();
        }
    });
    tick_.setInterval(250);
}

void EmberClient::newSocket()
{
    sock_ = new QTcpSocket(this);
    connect(sock_, &QTcpSocket::connected, this, [this] {
        sock_->setSocketOption(QAbstractSocket::LowDelayOption, 1);
        root_ = std::make_unique<Item>();
        params_ = items_ = 0;
        truncated_ = false;
        in_.clear();
        multi_.clear();
        inFrame_ = escape_ = false;
        rawLeft_ = -1;
        queue_.clear();
        flying_.clear();
        byStream_.clear();
        lastRx_ = lastPing_ = lastNew_ = clock_.elapsed();
        setState(Reading);
        ask(root_.get());
        pump();
    });
    connect(sock_, &QTcpSocket::readyRead, this, &EmberClient::onData);
    connect(sock_, &QTcpSocket::errorOccurred, this, [this](QAbstractSocket::SocketError e) {
        dropped(e == QAbstractSocket::RemoteHostClosedError      ? TR("a pult lezárta a kapcsolatot")
                : e == QAbstractSocket::ConnectionRefusedError   ? TR("ezen a címen és porton nem fut Ember+")
                : e == QAbstractSocket::HostNotFoundError        ? TR("nincs ilyen című gép")
                : e == QAbstractSocket::SocketTimeoutError       ? TR("a pult nem válaszol")
                                                                 : sock_->errorString());
    });
    connect(sock_, &QTcpSocket::disconnected, this, [this] { dropped(TR("a pult lezárta a kapcsolatot")); });
}

EmberClient::~EmberClient()
{
    sock_->disconnect(this);
    if (sock_->state() == QAbstractSocket::ConnectedState) goodbye(sock_, true);
    sock_->abort();
}

// Az utolsó írás (a lámpák kioltása) még célba ér: a kapcsolat a pult válaszait megvárva zárul, különben az olvasatlan adat
// miatt a rendszer eldobná az elküldöttet is.
void EmberClient::goodbye(QTcpSocket *s, bool wait)
{
    if (wait) {
        s->waitForBytesWritten(200);
        while (s->waitForReadyRead(100) && s->bytesAvailable() < (1 << 20)) {}
        return;
    }
    s->disconnect();
    s->setParent(nullptr);
    connect(s, &QTcpSocket::readyRead, s, [s] { s->readAll(); });
    s->flush();
    QTimer::singleShot(400, s, [s] {
        s->abort();
        s->deleteLater();
    });
}

void EmberClient::setState(State s, const QString &error)
{
    if (s == Reading || s == Ready || s == Off) down_.invalidate();
    else if (!down_.isValid()) down_.start();
    if (s == state_ && error == error_) return;
    state_ = s;
    error_ = error;
    emit stateChanged();
}

void EmberClient::open(const QString &host, int port)
{
    close();
    host_ = host.trimmed();
    port_ = port;
    if (host_.isEmpty()) return;
    lastRx_ = clock_.elapsed();
    tick_.start();
    setState(Connecting);
    sock_->connectToHost(host_, quint16(port_));
}

void EmberClient::close()
{
    retry_.stop();
    tick_.stop();
    state_ = Off;                                               // a leszakadás jelzése innen már nem indít újrapróbálkozást
    error_.clear();
    down_.invalidate();
    if (sock_->state() == QAbstractSocket::ConnectedState) {
        goodbye(sock_, false);
        newSocket();
    } else {
        sock_->abort();
    }
    emit stateChanged();
}

void EmberClient::dropped(const QString &why)
{
    if (state_ == Off || state_ == Waiting) return;
    setState(Waiting, why);
    sock_->abort();
    retry_.start(retryMs_);
}

void EmberClient::onData()
{
    lastRx_ = clock_.elapsed();
    const QByteArray d = sock_->readAll();
    for (const char ch : d) {
        const uchar b = uchar(ch);
        if (rawLeft_ >= 0) {                                    // védelem nélküli keret (2. változat): F8, hosszbájtok száma, hossz, adat
            in_.append(ch);
            if (rawLeft_ == 0) {
                const int k = uchar(in_[0]) & 7;
                if (in_.size() < 1 + k) continue;
                quint64 n = 0;
                for (int i = 0; i < k; ++i) n = (n << 8) | uchar(in_[1 + i]);
                in_.clear();
                rawLeft_ = n > quint64(kMaxFrame) || n == 0 ? -1 : qint64(n);
            } else if (--rawLeft_ == 0) {
                const QByteArray f = in_;
                in_.clear();
                rawLeft_ = -1;
                onFrame(f);
                if (!connected()) return;
            }
            continue;
        }
        if (b == 0xfe) {
            in_.clear();
            inFrame_ = true;
            escape_ = false;
        } else if (!inFrame_) {
            if (b == 0xf8) {
                in_.clear();
                rawLeft_ = 0;
            }
        } else if (b == 0xff) {
            inFrame_ = false;
            const QByteArray f = in_;
            in_.clear();
            if (f.size() > 2 && ember::crc(f) == 0xf0b8) onFrame(f.left(f.size() - 2));
            if (!connected()) return;
        } else if (b == 0xfd) {
            escape_ = true;
        } else {
            in_.append(char(escape_ ? b ^ 0x20 : b));
            escape_ = false;
            if (in_.size() > kMaxFrame) inFrame_ = false;
        }
    }
}

void EmberClient::onFrame(const QByteArray &f)
{
    if (f.size() < 4 || uchar(f[1]) != 0x0e) return;
    const int cmd = uchar(f[2]);
    if (cmd == 1) {                                             // élsz-e még: felelni kötelező
        QByteArray r = QByteArray::fromHex("000e0201");
        r[0] = f[0];
        sock_->write(ember::frame(r));
        return;
    }
    if (cmd != 0 || f.size() < 7) return;
    const int flags = uchar(f[4]), dtd = uchar(f[5]), app = uchar(f[6]);
    if (dtd != 1 || f.size() < 7 + app) return;
    const QByteArray body = f.mid(7 + app);
    if (flags & 0x80) multi_.clear();
    if (!(flags & 0x20)) multi_ += body;
    if (multi_.size() > kMaxMessage) {
        multi_.clear();
        return;
    }
    if (flags & 0x40) {
        const QByteArray whole = multi_;
        multi_.clear();
        if (!whole.isEmpty()) message(whole);
    }
}

// ---------------------------------------------------------------- Beérkező fa

void EmberClient::message(const QByteArray &ber)
{
    const uchar *p = reinterpret_cast<const uchar *>(ber.constData());
    Tlv t, in;
    if (!next(p, p + ber.size(), &t) || !t.is(1, 0)) return;
    const uchar *q = t.data;
    if (!next(q, t.end(), &in)) return;
    if (in.is(1, 11)) collection(root_.get(), in, 0);
    else if (in.is(1, 6)) streams(in);
    pump();
}

void EmberClient::collection(Item *parent, const Tlv &t, int depth)
{
    const uchar *p = t.data;
    Tlv entry, el;
    while (next(p, t.end(), &entry)) {
        if (!entry.is(2, 0)) continue;
        const uchar *q = entry.data;
        if (next(q, entry.end(), &el)) element(parent, el, depth);
    }
}

Item *EmberClient::child(Item *parent, int number, bool param, bool create)
{
    if (const auto it = parent->children.find(number); it != parent->children.end()) return it->second.get();
    if (!create) return nullptr;
    if (items_ >= kMaxItems) {
        truncated_ = true;
        return nullptr;
    }
    auto i = std::make_unique<Item>();
    i->number = number;
    i->param = param;
    i->parent = parent;
    ++items_;
    if (param) ++params_;
    lastNew_ = clock_.elapsed();
    Item *raw = i.get();
    parent->children.emplace(number, std::move(i));
    if (!tree_.isActive()) tree_.start();
    return raw;
}

void EmberClient::element(Item *parent, const Tlv &t, int depth)
{
    if (t.cls != 1 || depth > kMaxDepth) return;
    const bool param = t.tag == 1 || t.tag == 9, node = t.tag == 3 || t.tag == 10;
    if (!param && !node) return;                                // mátrix, függvény, sablon: a vezérléshez nem kell
    const bool qualified = t.tag == 9 || t.tag == 10;
    Item *item = nullptr;
    Tlv f, in, cont, kids;
    bool hasCont = false, hasKids = false;
    const uchar *p = t.data;
    while (next(p, t.end(), &f)) {
        const uchar *q = f.data;
        if (f.cls != 2 || !next(q, f.end(), &in)) continue;
        if (f.tag == 0 && !item) {
            if (qualified) {
                Item *at = root_.get();
                QVector<int> path;
                quint32 v = 0;
                for (qsizetype i = 0; i < in.size; ++i) {
                    v = (v << 7) | (in.data[i] & 0x7f);
                    if (!(in.data[i] & 0x80)) {
                        path << int(v & 0x7fffffff);
                        v = 0;
                    }
                }
                if (path.isEmpty() || path.size() > kMaxDepth) return;
                for (int i = 0; i < path.size() && at; ++i) at = child(at, path[i], param && i == path.size() - 1, true);
                item = at;
            } else {
                item = child(parent, int(toInt(in.data, in.size)), param, true);
            }
            if (!item) return;
        } else if (f.tag == 1) {
            cont = in;
            hasCont = true;
        } else if (f.tag == 2) {
            kids = in;
            hasKids = true;
        }
    }
    if (!item || item->param != param) return;
    // Ha a jel vagy mappa a tulajdonságaival jött, a szülője kérdésére megvan a válasz (a puszta út csak keretezi a mélyebbet).
    // A szülő az elemé, nem a csomagé: az útvonalas alak mindig a gyökér alatt érkezik.
    if (hasCont) {
        flying_.remove(item->parent);
        contents(item, cont);
    }
    if (hasKids && node && kids.is(1, 4)) {
        item->asked = true;                                     // a tartalmát kérés nélkül is elküldte
        collection(item, kids, depth + 1);
    }
    if (node && !hasCont && !hasKids) flying_.remove(item);     // üres mappa: csak magát küldi vissza
    if (node && !item->asked && item->online) ask(item);
}

static QVariant readValue(int tag, const uchar *data, qsizetype size)
{
    switch (tag) {
    case 1: return size > 0 && data[0] != 0;
    case 2: return qlonglong(toInt(data, size));
    case 9: return ember::decodeReal(data, size);
    case 12: return QString::fromUtf8(reinterpret_cast<const char *>(data), size);
    case 4: return QByteArray(reinterpret_cast<const char *>(data), size);
    default: return {};
    }
}

void EmberClient::contents(Item *i, const Tlv &set)
{
    const uchar *p = set.data;
    Tlv f, v;
    QVariant value;
    bool names = false, hasValue = false, wentOnline = false;
    while (next(p, set.end(), &f)) {
        const uchar *q = f.data;
        if (f.cls != 2 || !next(q, f.end(), &v)) continue;
        const QVariant x = v.cls == 0 ? readValue(v.tag, v.data, v.size) : QVariant();
        auto text = [&](QString &to) {
            const QString s = x.toString().left(200);
            if (to != s) {
                to = s;
                names = true;
            }
        };
        if (f.tag == 0) text(i->identifier);
        else if (f.tag == 1) text(i->description);
        else if (!i->param) {
            if (f.tag == 3 && x.toBool() != i->online) {
                i->online = x.toBool();
                names = true;
                wentOnline = i->online;
            }
        } else {
            switch (f.tag) {
            case 2: value = x; hasValue = true; break;
            case 3: i->minimum = x; break;
            case 4: i->maximum = x; break;
            case 5: i->access = int(x.toLongLong()); break;
            case 7: i->enums = x.toString().split(QLatin1Char('\n')); break;
            case 8: i->factor = int(x.toLongLong()); break;
            case 9: i->online = x.toBool(); break;
            case 13: i->type = int(x.toLongLong()); break;
            case 14: i->stream = int(x.toLongLong()); break;
            case 15: {                                          // felsorolás név–érték párokkal
                const uchar *e = v.data;
                Tlv entry, pair, part, val;
                while (next(e, v.end(), &entry)) {
                    const uchar *g = entry.data;
                    if (!next(g, entry.end(), &pair) || !pair.is(1, 7)) continue;
                    QString name;
                    qint64 num = -1;
                    const uchar *h = pair.data;
                    while (next(h, pair.end(), &part)) {
                        const uchar *k = part.data;
                        if (!next(k, part.end(), &val)) continue;
                        if (part.tag == 0) name = readValue(val.tag, val.data, val.size).toString();
                        else num = toInt(val.data, val.size);
                    }
                    if (num >= 0 && num < 1000) {
                        while (i->enums.size() <= num) i->enums << QString();
                        i->enums[int(num)] = name;
                    }
                }
                break;
            }
            case 16: {
                const uchar *e = v.data;
                Tlv part, val;
                while (next(e, v.end(), &part)) {
                    const uchar *k = part.data;
                    if (!next(k, part.end(), &val)) continue;
                    if (part.tag == 0) i->streamFormat = int(toInt(val.data, val.size));
                    else i->streamOffset = int(toInt(val.data, val.size));
                }
                break;
            }
            default: break;
            }
        }
    }
    if (i->param && i->stream >= 0 && !byStream_[i->stream].contains(i)) byStream_[i->stream] << i;
    if (names) {
        if (!tree_.isActive()) tree_.start();
        // Az azonosító most derült ki: ami e jel (vagy mappa) felé vezet, előbbre kerül; a folyamra fel kell iratkozni.
        if (i->param && i->stream >= 0) subscribeWanted();
    }
    if (wentOnline) i->asked = false;                           // újra bekapcsolt modul: a tartalma frissen kell
    if (hasValue) {
        if (i->type == ember::TNone) {
            switch (value.typeId()) {
            case QMetaType::Bool: i->type = ember::TBoolean; break;
            case QMetaType::Double: i->type = ember::TReal; break;
            case QMetaType::QString: i->type = ember::TString; break;
            case QMetaType::LongLong: i->type = i->enums.isEmpty() ? ember::TInteger : ember::TEnum; break;
            case QMetaType::QByteArray: i->type = ember::TOctets; break;
            default: break;
            }
        }
        // Az érték azt is jelenti, hogy a jel él.
        for (Item *a = i; a; a = a->parent) a->online = true;
        setValue(i, value);
    }
}

void EmberClient::setValue(Item *i, const QVariant &v)
{
    if (i->type == ember::TTrigger) {
        const bool first = !i->value.isValid();
        i->value = v;
        if (!first) emit triggered(i);                          // az első érték a felsorolás része, nem lenyomás
        return;
    }
    if (i->value == v && i->value.isValid() == v.isValid()) return;
    const QVariant before = i->value;
    i->value = v;
    emit valueChanged(i, before);
}

void EmberClient::streams(const Tlv &t)
{
    const uchar *p = t.data;
    Tlv entry, se, f, v;
    while (next(p, t.end(), &entry)) {
        const uchar *q = entry.data;
        if (!next(q, entry.end(), &se) || !se.is(1, 5)) continue;
        int id = -1;
        QVariant value;
        const uchar *g = se.data;
        while (next(g, se.end(), &f)) {
            const uchar *k = f.data;
            if (!next(k, f.end(), &v)) continue;
            if (f.tag == 0) id = int(toInt(v.data, v.size));
            else if (f.tag == 1) value = readValue(v.tag, v.data, v.size);
        }
        for (Item *i : byStream_.value(id)) {
            QVariant x = value;
            if (value.typeId() == QMetaType::QByteArray && i->streamFormat >= 0) {
                // Több érték egy tömbben: a jel a saját helyéről olvas.
                const QByteArray b = value.toByteArray();
                const int kind = i->streamFormat >> 3, size = 1 << ((i->streamFormat >> 1) & 3);
                const bool little = i->streamFormat & 1;
                if (i->streamOffset < 0 || i->streamOffset + size > b.size()) continue;
                quint64 raw = 0;
                for (int n = 0; n < size; ++n) raw = (raw << 8) | uchar(b[i->streamOffset + (little ? size - 1 - n : n)]);
                if (kind == 2) {
                    double d = 0;
                    if (size == 4) {
                        const quint32 r = quint32(raw);
                        float fl;
                        std::memcpy(&fl, &r, 4);
                        d = double(fl);
                    } else if (size == 8) {
                        std::memcpy(&d, &raw, 8);
                    } else {
                        continue;
                    }
                    x = d;
                } else {
                    const int sh = 64 - 8 * size;
                    x = kind == 1 ? qlonglong(qint64(raw << sh) >> sh) : qlonglong(raw);
                }
            }
            setValue(i, x);
        }
    }
}

// ---------------------------------------------------------------- Kérdések és írás

QString EmberClient::keyOf(const Item *i)
{
    QStringList p;
    for (; i && i->parent; i = i->parent) p.prepend(i->identifier.isEmpty() ? QStringLiteral("#%1").arg(i->number) : i->identifier);
    return p.join(QLatin1Char('/'));
}

QString EmberClient::labelOf(const Item *i)
{
    QStringList p;
    for (; i && i->parent; i = i->parent) p.prepend(i->name().isEmpty() ? QStringLiteral("#%1").arg(i->number) : i->name());
    // Az utolsó kettő mondja meg, miről van szó: „Fader 3 / On”; a hosszú előtag a buboréksúgóban van.
    while (p.size() > 2) p.removeFirst();
    return p.join(QStringLiteral(" / "));
}

const Item *EmberClient::find(const QString &key) const
{
    if (key.isEmpty()) return nullptr;
    const Item *at = root_.get();
    for (const QString &part : key.split(QLatin1Char('/'))) {
        const Item *hit = nullptr;
        for (const auto &c : at->children) {
            const Item *i = c.second.get();
            if (part.startsWith(QLatin1Char('#')) ? i->number == part.mid(1).toInt() && i->identifier.isEmpty() : i->identifier == part) {
                hit = i;
                break;
            }
        }
        if (!hit) return nullptr;
        at = hit;
    }
    return at->param ? at : nullptr;
}

QString EmberClient::deviceName() const
{
    // A legfelső szinten általában egyetlen mappa van: a készülék.
    return root_->children.size() == 1 ? root_->children.begin()->second->name() : QString();
}

void EmberClient::setWanted(const QSet<QString> &keys)
{
    wanted_ = keys;
    subscribeWanted();
}

void EmberClient::subscribeWanted()
{
    if (!connected()) return;
    for (const QString &k : std::as_const(wanted_)) {
        auto *i = const_cast<Item *>(find(k));
        if (!i || i->stream < 0 || i->subscribed) continue;
        i->subscribed = true;
        sendCommand(i, 30);
    }
}

void EmberClient::ask(Item *i)
{
    i->asked = true;
    int depth = 0;
    for (const Item *a = i; a; a = a->parent) ++depth;
    if (depth > kMaxDepth) return;
    queue_ << i;
}

void EmberClient::pump()
{
    if (!connected()) return;
    const qint64 now = clock_.elapsed();
    while (!queue_.isEmpty() && flying_.size() < kInFlight) {
        // Előbb azok a mappák, amelyekben hozzárendelt jel van: a pult pár pillanat alatt használható.
        int pick = 0;
        if (!wanted_.isEmpty() && queue_.size() > 1)
            for (int n = 0; n < queue_.size(); ++n) {
                const QString k = keyOf(queue_[n]) + QLatin1Char('/');
                if (std::any_of(wanted_.cbegin(), wanted_.cend(), [&](const QString &w) { return w.startsWith(k); })) {
                    pick = n;
                    break;
                }
            }
        Item *i = queue_.takeAt(pick);
        flying_.insert(i, now);
        sendCommand(i, 32);
    }
}

// Az elem útja mappánként, a gyökértől: így a régi pultok is értik (a rövid útvonalas alak csak az újabbakban van).
QByteArray EmberClient::wrapPath(const Item *i, const QByteArray &contents, const QByteArray &childElement) const
{
    QByteArray el = childElement;                               // a legbelső gyerek (parancs), vagy üres
    bool leaf = true;
    for (; i && i->parent; i = i->parent) {
        QByteArray body = tlv(kCtx | 0, berInt(i->number));
        if (leaf && !contents.isEmpty()) body += tlv(kCtx | 1, tlv(0x31, contents));
        if (!el.isEmpty()) body += tlv(kCtx | 2, tlv(kApp | 4, tlv(kCtx | 0, el)));
        el = tlv(kApp | (i->param ? 1 : 3), body);
        leaf = false;
    }
    return tlv(kApp | 0, tlv(kApp | 11, tlv(kCtx | 0, el)));
}

void EmberClient::sendCommand(Item *i, int command)
{
    QByteArray body = tlv(kCtx | 0, berInt(command));
    if (command == 32) body += tlv(kCtx | 1, berInt(-1));       // minden tulajdonság
    sendBer(wrapPath(i, {}, tlv(kApp | 2, body)));
}

void EmberClient::sendBer(const QByteArray &ber)
{
    // Rés, Ember, csomag, változat, egycsomagos üzenet, Glow DTD, 2 alkalmazásbájt: 2.31
    sock_->write(ember::frame(QByteArray::fromHex("000e0001c001021f02") + ber));
}

bool EmberClient::write(const QString &key, const QVariant &v)
{
    const Item *i = connected() ? find(key) : nullptr;
    if (!i || !i->writable()) return false;
    QByteArray val;
    switch (i->type) {
    case ember::TBoolean: val = tlv(0x01, QByteArray(1, char(v.toBool() ? 0xff : 0))); break;
    case ember::TInteger:
    case ember::TEnum:
    case ember::TTrigger: val = berInt(v.toLongLong()); break;
    case ember::TReal: val = tlv(0x09, ember::encodeReal(v.toDouble())); break;
    case ember::TString: val = tlv(0x0c, v.toString().toUtf8()); break;
    default: return false;
    }
    sendBer(wrapPath(i, tlv(kCtx | 2, val), {}));
    return true;
}
