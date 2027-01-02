#include "core/Paths.h"
#include "net/RemoteVt.h"

#include "audio/Decoder.h"
#include "core/ErrorLog.h"
#include "core/Station.h"
#include "core/StationTime.h"
#include "i18n.h"
#include "ui/MixEditorPage.h"

#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QRandomGenerator>
#include <QRegularExpression>
#include <QSaveFile>
#include <QSettings>
#include <QThreadPool>
#include <QUrlQuery>
#include <lame/lame.h>
#include <sodium.h>

using remotectl::HttpRequest;
using remotectl::HttpResponse;

namespace {
const QString kArea = QStringLiteral("Böngészős voice track");
qint64 nowMs() { return QDateTime::currentMSecsSinceEpoch(); }

HttpResponse json(int status, const QJsonObject &o)
{
    HttpResponse r;
    r.status = status;
    r.body = QJsonDocument(o).toJson(QJsonDocument::Compact);
    return r;
}
HttpResponse fail(int status, const char *error, const QString &msg) { return json(status, {{"error", QLatin1String(error)}, {"message", msg}}); }

bool validId(const QString &id)
{
    static const QRegularExpression re(QStringLiteral("^[a-f0-9]{16,32}$"));
    return re.match(id).hasMatch();
}

// A részlet MP3-ban (minden böngésző lejátssza); üres, ha a fájl nem olvasható.
QByteArray encodeClip(const RemoteVt::Clip &c)
{
    eter::Decoder dec;
    if (!dec.open(c.path.toStdString())) return {};
    if (c.fromMs > 0 && !dec.seek(c.fromMs * eter::kRate / 1000)) return {};
    lame_t lame = lame_init();
    lame_set_in_samplerate(lame, eter::kRate);
    lame_set_out_samplerate(lame, eter::kRate);
    lame_set_num_channels(lame, 2);
    lame_set_mode(lame, JOINT_STEREO);
    lame_set_brate(lame, 96);
    lame_set_quality(lame, 7);
    lame_set_bWriteVbrTag(lame, 0);
    QByteArray out;
    if (lame_init_params(lame) >= 0) {
        std::vector<float> pcm(4800 * 2);
        std::vector<unsigned char> mp3(4800 * 5 / 4 + 7200);
        int64_t left = c.ms * eter::kRate / 1000;
        while (left > 0) {
            const int n = dec.read(pcm.data(), int(std::min<int64_t>(left, 4800)));
            if (n <= 0) break;
            for (int i = 0; i < n * 2; ++i) pcm[size_t(i)] = std::clamp(pcm[size_t(i)] * float(c.gain), -1.f, 1.f);
            const int b = lame_encode_buffer_interleaved_ieee_float(lame, pcm.data(), n, mp3.data(), int(mp3.size()));
            if (b > 0) out.append(reinterpret_cast<const char *>(mp3.data()), b);
            left -= n;
        }
        const int b = lame_encode_flush(lame, mp3.data(), int(mp3.size()));
        if (b > 0) out.append(reinterpret_cast<const char *>(mp3.data()), b);
    }
    lame_close(lame);
    return out;
}
} // namespace

RemoteVt::RemoteVt(RemoteControl *rc, QObject *parent) : QObject(parent), rc_(rc), cache_(48 * 1024 * 1024)
{
    load();
    // Félbemaradt feltöltések: egy nap után törlődnek.
    for (const QFileInfo &f : QDir(dir()).entryInfoList({QStringLiteral("*.part")}, QDir::Files))
        if (f.lastModified().secsTo(QDateTime::currentDateTime()) > 86400) QFile::remove(f.filePath());
}

bool RemoteVt::enabled() { return QSettings().value(QStringLiteral("remotemic/vt"), false).toBool(); }
void RemoteVt::setEnabled(bool on) { QSettings().setValue(QStringLiteral("remotemic/vt"), on); }
QString RemoteVt::dir() { return paths::dir(paths::VoiceTracks); }

// ---------------------------------------------------------------- a beérkezett felvételek listája

void RemoteVt::load()
{
    QFile f(dir() + QStringLiteral("/inbox.json"));
    if (!f.open(QIODevice::ReadOnly)) return;
    for (const QJsonValue &v : QJsonDocument::fromJson(f.readAll()).array()) {
        const QJsonObject o = v.toObject();
        Take t;
        t.id = o.value("id").toString();
        t.dev = o.value("dev").toString();
        t.name = o.value("name").toString();
        t.at = o.value("at").toInteger();
        t.from = o.value("from").toInt();
        t.to = o.value("to").toInt();
        t.fromTitle = o.value("fromTitle").toString();
        t.toTitle = o.value("toTitle").toString();
        t.when = o.value("when").toString();
        t.startMs = o.value("start").toInteger();
        t.nextMs = o.value("next").toInteger(-1);
        t.ms = o.value("ms").toInteger();
        t.path = o.value("path").toString();
        t.itemId = o.value("item").toInt();
        t.state = State(std::clamp(o.value("state").toInt(), 0, 3));
        t.note = o.value("note").toString();
        if (validId(t.id)) takes_.push_back(t);
    }
}

void RemoteVt::save() const
{
    QJsonArray a;
    for (const Take &t : takes_)
        a.append(QJsonObject{{"id", t.id}, {"dev", t.dev}, {"name", t.name}, {"at", t.at}, {"from", t.from}, {"to", t.to}, {"fromTitle", t.fromTitle},
                             {"toTitle", t.toTitle}, {"when", t.when}, {"start", t.startMs}, {"next", t.nextMs}, {"ms", t.ms}, {"path", t.path},
                             {"item", t.itemId}, {"state", int(t.state)}, {"note", t.note}});
    QDir().mkpath(dir());
    QSaveFile f(dir() + QStringLiteral("/inbox.json"));
    if (f.open(QIODevice::WriteOnly)) {
        f.write(QJsonDocument(a).toJson(QJsonDocument::Compact));
        f.commit();
    }
}

RemoteVt::Take *RemoteVt::take(const QString &id)
{
    for (Take &t : takes_)
        if (t.id == id) return &t;
    return nullptr;
}

bool RemoteVt::recorded(int itemId) const
{
    return itemId && std::any_of(takes_.cbegin(), takes_.cend(), [itemId](const Take &t) { return t.itemId == itemId && t.state == Placed; });
}

int RemoteVt::waiting() const
{
    return int(std::count_if(takes_.cbegin(), takes_.cend(), [](const Take &t) { return t.state == Waiting; }));
}

void RemoteVt::setState(const QString &id, State s, const QString &note, int itemId)
{
    Take *t = take(id);
    if (!t) return;
    t->state = s;
    t->note = note;
    if (itemId) t->itemId = itemId;
    if (s == Rejected) {
        QFile::remove(t->path);
        t->path.clear();
    }
    if (rc_) rc_->note(t->name, s == Rejected ? TR("voice track elutasítva: %1 után").arg(t->fromTitle) : s == Waiting ? TR("voice track jóváhagyásra vár: %1 után").arg(t->fromTitle) : TR("voice track elfogadva: %1 után").arg(t->fromTitle), true);
    save();
    emit takesChanged();
}

// ---------------------------------------------------------------- kérések

const remotectl::Device *RemoteVt::deviceOf(const HttpRequest &rq)
{
    const auto it = sessions_.find(rq.headers.value("x-eter-vt"));
    if (it == sessions_.end() || nowMs() - it->at > 24 * 3600 * 1000LL || !rc_) return nullptr;
    for (const remotectl::Device &d : rc_->devices())
        if (d.id == it->dev) {
            static remotectl::Device found;                     // a lista másolat: a kérés idejére megmarad
            found = d;
            return !d.blocked && (d.rights & (remotectl::Vt | remotectl::VtDirect)) ? &found : nullptr;
        }
    return nullptr;
}

void RemoteVt::handle(const HttpRequest &rq, const Reply &reply)
{
    if (!enabled()) return reply(fail(403, "off", TR("A voice track felvétele a stúdióban ki van kapcsolva.")));
    const bool post = rq.method == QLatin1String("POST");
    if (post && rq.path == QLatin1String("/api/vt/open")) return reply(open(rq));
    const remotectl::Device *d = deviceOf(rq);
    if (!d) return reply(fail(403, "session", TR("A kapcsolat lejárt, vagy az eszköznek nincs „Voice track” joga.")));
    if (post && rq.path == QLatin1String("/api/vt/up")) return reply(upload(*d, rq));
    if (post && rq.path == QLatin1String("/api/vt/finish")) return reply(finish(*d, rq));
    if (post) return reply(fail(405, "method", {}));
    if (rq.path == QLatin1String("/api/vt/hours")) return reply(json(200, {{"hours", hours ? hours() : QJsonArray()}, {"direct", bool(d->rights & remotectl::VtDirect)}}));
    if (rq.path == QLatin1String("/api/vt/hour")) {
        const QJsonObject o = hour ? hour(QUrlQuery(rq.query).queryItemValue(QStringLiteral("key")).toInt()) : QJsonObject();
        return reply(o.isEmpty() ? fail(404, "hour", TR("Ennek az órának nincs playlistje.")) : json(200, o));
    }
    if (rq.path == QLatin1String("/api/vt/mine")) return reply(mine(*d));
    if (rq.path == QLatin1String("/api/vt/audio")) return audio(rq, reply);
    reply(fail(404, "path", {}));
}

HttpResponse RemoteVt::open(const HttpRequest &rq)
{
    const QJsonObject b = QJsonDocument::fromJson(rq.body).object();
    const QString dev = b.value("dev").toString().left(12), nonce = b.value("nonce").toString().left(64);
    const qint64 ts = qint64(b.value("ts").toDouble());
    const remotectl::Device *d = rc_ ? rc_->verified(dev, QStringLiteral("ETR1 vt\n%1\n%2\n%3").arg(dev).arg(ts).arg(nonce).toUtf8(), b.value("sig").toString()) : nullptr;
    if (!d) return fail(403, "device", TR("Ez az eszköz nincs párosítva (vagy letiltották)."));
    if (std::llabs(ts - nowMs()) > 60000) return json(403, {{"error", "clock"}, {"now", double(nowMs())}, {"message", TR("A telefon órája eltér az Éterétől.")}});
    if (ts <= lastOpen_.value(dev)) return fail(403, "replay", TR("ismételt vagy régi parancs"));
    if (!(d->rights & (remotectl::Vt | remotectl::VtDirect))) return fail(403, "right", TR("Ennek az eszköznek nincs „Voice track” joga."));
    lastOpen_.insert(dev, ts);
    for (auto it = sessions_.begin(); it != sessions_.end();) it = it->dev == dev || nowMs() - it->at > 24 * 3600 * 1000LL ? sessions_.erase(it) : std::next(it);
    QByteArray raw(24, 0);
    randombytes_buf(raw.data(), size_t(raw.size()));
    const QByteArray sid = raw.toHex();
    sessions_.insert(sid, {dev, nowMs()});
    return json(200, {{"sid", QString::fromLatin1(sid)}, {"name", d->name}, {"sig", rc_->signText("ETR1 vtopen\n" + nonce.toUtf8() + "\n" + sid)}});
}

// A felvétel darabokban jön (előjeles 16 bit, mono); az `at` a darab helye bájtban, így egy megszakadt küldés folytatható.
HttpResponse RemoteVt::upload(const remotectl::Device &d, const HttpRequest &rq)
{
    const QUrlQuery q(rq.query);
    const QString id = q.queryItemValue(QStringLiteral("id"));
    const qint64 at = q.queryItemValue(QStringLiteral("at")).toLongLong();
    constexpr qint64 kMax = qint64(kMaxSeconds + 10) * 96000 * 2;
    if (!validId(id) || at < 0 || rq.body.isEmpty() || at + rq.body.size() > kMax) return fail(400, "args", TR("hibás argumentumok"));
    if (take(id)) return json(200, {{"have", -1}});             // ez a felvétel már megérkezett
    int open = 0;
    qint64 bytes = 0;
    QDir().mkpath(dir());
    for (const QFileInfo &f : QDir(dir()).entryInfoList({d.id + QStringLiteral("-*.part")}, QDir::Files)) {
        ++open;
        bytes += f.size();
    }
    if (open > 60 || bytes > 400LL * 1024 * 1024 || takes_.size() > 2000) return fail(409, "full", TR("Túl sok feldolgozatlan felvétel."));
    QFile f(dir() + QLatin1Char('/') + d.id + QLatin1Char('-') + id + QStringLiteral(".part"));
    if (!f.open(QIODevice::ReadWrite)) return fail(503, "disk", TR("A felvétel nem menthető a stúdió gépén."));
    if (at > f.size()) return json(200, {{"have", f.size()}});
    if (!f.seek(at) || f.write(rq.body) != rq.body.size()) return fail(503, "disk", TR("A felvétel nem menthető a stúdió gépén."));
    return json(200, {{"have", f.pos()}});
}

HttpResponse RemoteVt::finish(const remotectl::Device &d, const HttpRequest &rq)
{
    const QJsonObject b = QJsonDocument::fromJson(rq.body).object();
    const QString id = b.value("id").toString();
    if (!validId(id)) return fail(400, "args", TR("hibás argumentumok"));
    auto done = [](const Take &t) { return json(200, {{"state", int(t.state)}, {"note", t.note}}); };
    if (const Take *t = take(id)) return t->dev == d.id ? done(*t) : fail(403, "device", {});
    const int rate = b.value("rate").toInt();
    Take t;
    t.id = id;
    t.dev = d.id;
    t.name = d.name;
    t.at = QDateTime::currentSecsSinceEpoch();
    t.from = b.value("from").toInt();
    t.to = b.value("to").toInt();
    t.fromTitle = b.value("fromTitle").toString().left(200);
    t.toTitle = b.value("toTitle").toString().left(200);
    t.when = b.value("when").toString().left(40);
    t.startMs = std::clamp<qint64>(qint64(b.value("start").toDouble()), 0, 24 * 3600 * 1000);
    const double next = b.value("next").toDouble(-1);
    const bool hasNext = b.value("next").isDouble();
    if (rate < 8000 || rate > 96000 || t.from <= 0 || t.to <= 0) return fail(400, "args", TR("hibás argumentumok"));
    QFile part(dir() + QLatin1Char('/') + d.id + QLatin1Char('-') + id + QStringLiteral(".part"));
    if (!part.open(QIODevice::ReadOnly)) return fail(409, "missing", TR("A felvétel nem érkezett meg."));
    const QByteArray pcm = part.readAll();
    part.close();
    if (QString::fromLatin1(QCryptographicHash::hash(pcm, QCryptographicHash::Sha256).toHex()) != b.value("sha").toString()) {
        part.remove();                                          // elölről küldi
        return fail(409, "broken", TR("A felvétel sérülten érkezett, küldd el újra."));
    }
    const size_t n = size_t(pcm.size() / 2);
    if (n < size_t(rate) / 4 || n > size_t(rate) * size_t(kMaxSeconds + 1)) return fail(400, "length", TR("A felvétel túl rövid vagy túl hosszú."));
    std::vector<float> x(n);
    const auto *p = reinterpret_cast<const uchar *>(pcm.constData());
    for (size_t i = 0; i < n; ++i) x[i] = float(qint16(quint16(p[i * 2] | (p[i * 2 + 1] << 8)))) / 32768.f;
    // A telefon mintavétele eltérhet: 48 kHz-re a dekóder alakítja.
    t.path = dir() + QStringLiteral("/vt-%1-%2.wav").arg(eter::wallNow().toString(QStringLiteral("yyyyMMdd-HHmmss")), id.left(6));
    if (rate != eter::kRate) {
        const QString tmp = t.path + QStringLiteral(".tmp.wav");
        eter::Decoder dec;
        std::vector<float> y, buf(4800 * 2);
        if (writeMonoWav(tmp, x, rate) && dec.open(tmp.toStdString()))
            for (int got; (got = dec.read(buf.data(), 4800)) > 0;)
                for (int i = 0; i < got; ++i) y.push_back(buf[size_t(i) * 2]);
        dec.close();
        QFile::remove(tmp);
        x.swap(y);
    }
    if (x.empty() || !writeMonoWav(t.path, x, eter::kRate)) return fail(503, "disk", TR("A felvétel nem menthető a stúdió gépén."));
    t.ms = qint64(x.size()) * 1000 / eter::kRate;
    t.nextMs = hasNext ? qint64(std::clamp(next, -60000.0, double(t.ms))) : -1;
    if (hasNext && t.nextMs == -1) t.nextMs = 0;
    part.remove();
    takes_.prepend(t);
    // A lista fél év után felejt; ami még vár, az marad.
    const qint64 old = QDateTime::currentSecsSinceEpoch() - 180 * 86400LL;
    takes_.removeIf([old](const Take &y) { return y.state != Waiting && y.at < old; });
    elog::info(kArea, TR("Beérkezett: %1, %2 után").arg(t.name, t.fromTitle));
    if (received) received(t, d.rights & remotectl::VtDirect);
    if (Take *mine = take(id)) *mine = t;
    rc_->note(d.name, t.state == Placed ? TR("voice track elfogadva: %1 után").arg(t.fromTitle) : TR("voice track jóváhagyásra vár: %1 után").arg(t.fromTitle), true);
    save();
    emit takesChanged();
    return done(t);
}

HttpResponse RemoteVt::mine(const remotectl::Device &d) const
{
    QJsonArray a;
    const qint64 since = QDateTime::currentSecsSinceEpoch() - 14 * 86400LL;
    for (const Take &t : takes_)
        if (t.dev == d.id && t.at > since) a.append(QJsonObject{{"id", t.id}, {"from", t.from}, {"to", t.to}, {"state", int(t.state)}, {"note", t.note}});
    return json(200, {{"takes", a}});
}

void RemoteVt::audio(const HttpRequest &rq, const Reply &reply)
{
    const QUrlQuery q(rq.query);
    const Clip c = clip ? clip(q.queryItemValue(QStringLiteral("entry")).toInt(), q.queryItemValue(QStringLiteral("part")) == QLatin1String("tail")) : Clip();
    if (c.path.isEmpty() || c.ms <= 0) return reply(fail(404, "audio", TR("Az elem hangja most nem érhető el.")));
    const QString key = QStringLiteral("%1|%2|%3|%4").arg(c.path).arg(c.fromMs).arg(c.ms).arg(c.gain);
    auto send = [reply](const QByteArray &mp3) {
        if (mp3.isEmpty()) return reply(fail(404, "audio", TR("Az elem hangja most nem érhető el.")));
        HttpResponse r;
        r.type = "audio/mpeg";
        r.body = mp3;
        reply(r);
    };
    if (const QByteArray *b = cache_.object(key)) return send(*b);
    static QThreadPool *pool = [] {
        auto *p = new QThreadPool(qApp);
        p->setMaxThreadCount(2);                                // az adás gépe: a kódolás ne vigye el a magokat
        p->setThreadPriority(QThread::LowPriority);
        return p;
    }();
    pool->start([self = QPointer<RemoteVt>(this), c, key, send] {
        const QByteArray mp3 = encodeClip(c);
        QMetaObject::invokeMethod(qApp, [self, key, mp3, send] {
            if (!self) return;
            if (!mp3.isEmpty()) self->cache_.insert(key, new QByteArray(mp3), int(mp3.size()));
            send(mp3);
        }, Qt::QueuedConnection);
    });
}
