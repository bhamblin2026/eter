#include "core/StationTime.h"
#include "net/Webhooks.h"

#include "i18n.h"

#include "core/Secrets.h"
#include <QCoreApplication>
#include <QElapsedTimer>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QRegularExpression>
#include <QSettings>
#include <QUrl>
#include <QUuid>
#include <algorithm>
#include <memory>

namespace {

const char *kKeys[] = {"track", "cart", "mic_on", "mic_off", "stop", "stream_down", "stream_up"};

QString jsonEscape(const QString &s)
{
    // Egyelemű tömbként kódolva, a „["” és „"]” levágásával: pontosan a JSON szöveg belseje.
    const QByteArray a = QJsonDocument(QJsonArray{s}).toJson(QJsonDocument::Compact);
    return QString::fromUtf8(a.mid(2, a.size() - 4));
}

} // namespace

Webhooks::Webhooks(QObject *parent) : QObject(parent), net_(new QNetworkAccessManager(this))
{
    load();
}

void Webhooks::load()
{
    hooks_.clear();
    const QJsonArray arr = QJsonDocument::fromJson(QSettings().value(QStringLiteral("webhooks/list")).toByteArray()).array();
    for (const QJsonValue &v : arr) {
        const QJsonObject o = v.toObject();
        Hook h;
        h.id = o.value("id").toString();
        if (h.id.isEmpty()) h.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
        h.name = o.value("name").toString();
        h.event = Event(std::clamp(o.value("event").toInt(), 0, kEvents - 1));
        h.method = o.value("method").toString(QStringLiteral("POST")).toUpper();
        h.url = secrets::reveal(o.value("url").toString());
        h.headers = secrets::reveal(o.value("headers").toString());
        h.bodyType = BodyType(std::clamp(o.value("bodyType").toInt(), 0, 2));
        h.body = o.value("body").toString();
        h.enabled = o.value("enabled").toBool(true);
        h.music = o.value("music").toBool(true);
        h.other = o.value("other").toBool(false);
        h.vt = o.value("vt").toBool(false);
        h.timeoutS = std::clamp(o.value("timeout").toInt(5), 1, 60);
        hooks_ << h;
    }
}

void Webhooks::setHooks(const QVector<Hook> &hooks)
{
    hooks_ = hooks;
    QJsonArray arr;
    for (const Hook &h : hooks_) {
        arr << QJsonObject{{"id", h.id},           {"name", h.name},       {"event", int(h.event)},     {"method", h.method},
                           {"url", secrets::protect(h.url)}, {"headers", secrets::protect(h.headers)}, {"bodyType", int(h.bodyType)}, {"body", h.body},
                           {"enabled", h.enabled}, {"music", h.music},     {"other", h.other},          {"vt", h.vt},
                           {"timeout", h.timeoutS}};
    }
    QSettings().setValue(QStringLiteral("webhooks/list"), QJsonDocument(arr).toJson(QJsonDocument::Compact));
}

Webhooks::Hook Webhooks::newHook(Event e)
{
    Hook h;
    h.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
    h.event = e;
    h.name = eventLabel(e);
    if (e == Track) {
        h.body = QStringLiteral("{\n  \"event\": \"%event%\",\n  \"artist\": \"%artist%\",\n  \"title\": \"%title%\",\n"
                                "  \"duration\": %duration_s%\n}");
    } else if (e == Cart) {
        h.body = QStringLiteral("{\n  \"event\": \"%event%\",\n  \"slot\": %cart_slot%,\n  \"title\": \"%cart_title%\"\n}");
    } else {
        h.method = QStringLiteral("GET");
    }
    return h;
}

QString Webhooks::eventLabel(Event e)
{
    switch (e) {
    case Track: return TR("Új elem adásban");
    case Cart: return TR("Cartwall indul");
    case MicOn: return TR("Mikrofon be");
    case MicOff: return TR("Mikrofon ki");
    case Stop: return TR("Adás leáll");
    case StreamDown: return TR("Stream kiesett");
    case StreamUp: return TR("Stream helyreállt");
    }
    return {};
}

QString Webhooks::eventKey(Event e) { return QString::fromLatin1(kKeys[std::clamp(int(e), 0, kEvents - 1)]); }

QString Webhooks::eventHelp(Event e)
{
    switch (e) {
    case Track: return TR("Amikor új elem indul adásba (automata és kézi indításnál is), ugyanakkor, amikor a „Most szól” frissül.");
    case Cart: return TR("Amikor a cartwall egy gombja elindul (kattintás, billentyű, MIDI).");
    case MicOn: return TR("Amikor a Mikrofon (ON AIR) gombot bekapcsolják.");
    case MicOff: return TR("Amikor a Mikrofon (ON AIR) gombot kikapcsolják.");
    case Stop: return TR("Amikor 3 mp óta semmi sem szól (az adás leállt vagy kiürült a playlist).");
    case StreamDown: return TR("Amikor egy bekapcsolt stream a Stream fülön beállított ideje nem ad, vagy végleg hibára váltott (%stream%, %reason%).");
    case StreamUp: return TR("Amikor egy kiesettnek jelzett stream újra ad (%stream%).");
    }
    return {};
}

QStringList Webhooks::tokens()
{
    return {"%artist%", "%title%", "%category%", "%kind%", "%duration%", "%duration_s%", "%next_artist%", "%next_title%",
            "%player%", "%time%", "%event%", "%cart_slot%", "%cart_title%", "%mic%", "%stream%", "%reason%"};
}

QHash<QString, QString> Webhooks::sampleVars(Event e)
{
    QHash<QString, QString> v{{"artist", QStringLiteral("Calvin Harris")}, {"title", QStringLiteral("Feel So Close")},
                              {"category", TR("Zene")},                    {"kind", QStringLiteral("music")},
                              {"duration", QStringLiteral("3:26")},        {"duration_s", QStringLiteral("206")},
                              {"next_artist", QStringLiteral("Dua Lipa")}, {"next_title", QStringLiteral("Houdini")},
                              {"player", QStringLiteral("A")},             {"cart_slot", QStringLiteral("3")},
                              {"cart_title", QStringLiteral("Taps")},      {"mic", e == MicOn ? "on" : "off"},
                              {"stream", QStringLiteral("Fő stream")},     {"reason", QStringLiteral("connection lost")}};
    v.insert("time", eter::isoWall(eter::wallNow()));
    v.insert("event", eventKey(e));
    return v;
}

QString Webhooks::render(const QString &tpl, const QHash<QString, QString> &vars, int escape)
{
    static const QRegularExpression re(QStringLiteral("%([a-z_]+)%"));
    QString out;
    qsizetype last = 0;
    auto it = re.globalMatch(tpl);
    while (it.hasNext()) {
        const QRegularExpressionMatch m = it.next();
        const QString key = m.captured(1);
        if (!vars.contains(key)) continue;              // ismeretlen: marad, ahogy van
        out += tpl.mid(last, m.capturedStart() - last);
        const QString val = vars.value(key);
        out += escape == 1 ? jsonEscape(val) : escape == 2 ? QString::fromLatin1(QUrl::toPercentEncoding(val)) : val;
        last = m.capturedEnd();
    }
    out += tpl.mid(last);
    return out;
}

Webhooks::Prepared Webhooks::prepare(const Hook &h, const QHash<QString, QString> &vars)
{
    Prepared p;
    p.method = h.method.isEmpty() ? QStringLiteral("GET") : h.method.toUpper();
    p.url = render(h.url.trimmed(), vars, 2);
    const QUrl url(p.url, QUrl::StrictMode);
    if (h.url.trimmed().isEmpty()) p.error = TR("nincs megadva URL");
    else if (!url.isValid() || (url.scheme() != QLatin1String("http") && url.scheme() != QLatin1String("https")) || url.host().isEmpty())
        p.error = TR("hibás URL (http:// vagy https:// kell)");
    if (p.method != QLatin1String("GET") && p.method != QLatin1String("DELETE")) {
        p.body = render(h.body, vars, h.bodyType == Json ? 1 : h.bodyType == Form ? 2 : 0);
        p.contentType = h.bodyType == Json ? QStringLiteral("application/json")
                      : h.bodyType == Form ? QStringLiteral("application/x-www-form-urlencoded")
                                           : QStringLiteral("text/plain; charset=utf-8");
    }
    for (const QString &line : h.headers.split(QLatin1Char('\n'))) {
        const qsizetype c = line.indexOf(QLatin1Char(':'));
        if (c <= 0) continue;
        const QString name = line.left(c).trimmed();
        const QString value = render(line.mid(c + 1).trimmed(), vars, 0);
        if (name.isEmpty() || name.contains(QRegularExpression(QStringLiteral("[^A-Za-z0-9!#$%&'*+.^_`|~-]")))) continue;
        if (name.compare(QLatin1String("Content-Type"), Qt::CaseInsensitive) == 0) p.contentType = value;
        else p.headers << qMakePair(name.toLatin1(), value.toUtf8());
    }
    return p;
}

QString Webhooks::maskedUrl(const QString &url)
{
    // A hosszú, token jellegű útvonal- és lekérdezésrészek (Discord, Slack webhook) nem kellenek a listába.
    static const QRegularExpression token(QStringLiteral("[A-Za-z0-9_\\-]{20,}"));
    QString s = url;
    s.replace(token, QStringLiteral("••••••"));
    return s;
}

void Webhooks::fire(Event e, const QHash<QString, QString> &vars, const QString &kind, const QString &what)
{
    for (const Hook &h : std::as_const(hooks_)) {
        if (!h.enabled || h.event != e) continue;
        if (e == Track) {
            const bool ok = kind == QLatin1String("vt") ? h.vt : kind == QLatin1String("other") ? h.other : h.music;
            if (!ok) continue;
        }
        send(h, vars, what, nullptr);
    }
}

void Webhooks::test(const Hook &h, std::function<void(bool, const QString &)> done)
{
    send(h, sampleVars(h.event), TR("teszt"), std::move(done));
}

void Webhooks::send(const Hook &h, const QHash<QString, QString> &vars, const QString &what,
                    std::function<void(bool, const QString &)> done)
{
    const Prepared p = prepare(h, vars);
    auto finish = [this, h, what, done](bool ok, const QString &result) {
        LogEntry e{eter::wallNow(), h.id, h.name, what, result, ok};
        log_.prepend(e);
        if (log_.size() > 50) log_.resize(50);
        status_.insert(h.id, (ok ? TR("OK · %1") : TR("hiba: %1")).arg(ok ? e.at.toString("HH:mm") : result));
        statusOk_.insert(h.id, ok);
        emit logChanged();
        if (done) done(ok, result);
    };
    if (!p.error.isEmpty()) {
        finish(false, p.error);
        return;
    }
    QNetworkRequest rq{QUrl(p.url)};
    rq.setHeader(QNetworkRequest::UserAgentHeader,
                 QStringLiteral("Eter/%1 ( https://github.com/laczfy001/eter )").arg(QCoreApplication::applicationVersion()));
    rq.setTransferTimeout(std::clamp(h.timeoutS, 1, 60) * 1000);
    if (!p.contentType.isEmpty()) rq.setHeader(QNetworkRequest::ContentTypeHeader, p.contentType);
    for (const auto &hd : p.headers) rq.setRawHeader(hd.first, hd.second);
    const QByteArray body = p.body.toUtf8();
    QNetworkReply *reply = p.method == QLatin1String("GET") ? net_->get(rq)
                         : p.method == QLatin1String("POST") ? net_->post(rq, body)
                         : p.method == QLatin1String("PUT") ? net_->put(rq, body)
                         : net_->sendCustomRequest(rq, p.method.toLatin1(), body);
    auto timer = std::make_shared<QElapsedTimer>();
    timer->start();
    connect(reply, &QNetworkReply::finished, this, [reply, timer, finish] {
        reply->deleteLater();
        const int code = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        const QString reason = reply->attribute(QNetworkRequest::HttpReasonPhraseAttribute).toString();
        const qint64 ms = timer->elapsed();
        if (reply->error() == QNetworkReply::OperationCanceledError || reply->error() == QNetworkReply::TimeoutError) {
            finish(false, TR("időtúllépés"));
        } else if (code >= 200 && code < 300) {
            finish(true, QStringLiteral("%1 %2 · %3 ms").arg(code).arg(reason).arg(ms).replace(QStringLiteral("  "), QStringLiteral(" ")));
        } else if (code > 0) {
            finish(false, QStringLiteral("%1 %2").arg(code).arg(reason).trimmed());
        } else {
            finish(false, reply->errorString());
        }
    });
}
