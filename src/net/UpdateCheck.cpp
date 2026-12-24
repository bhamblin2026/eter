#include "core/StationTime.h"
#include "net/UpdateCheck.h"

#include "core/ErrorLog.h"
#include "i18n.h"

#include <QCoreApplication>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QSettings>
#include <QTimer>
#include <QUrl>

namespace {

// A lekérdezés forrásai sorban: az eter.co.hu kiadás-fájlja (a weboldal „Releases” része ugyanezt a kiadást mutatja), majd tartalékként
// a GitHub. ETER_UPDATE_URL: fejlesztéshez (helyi tesztszerver); a kiadások listája, mint a GitHub /releases válasza.
QStringList sourceUrls()
{
    if (qEnvironmentVariableIsSet("ETER_UPDATE_URL")) return {qEnvironmentVariable("ETER_UPDATE_URL")};
    return {QStringLiteral("https://eter.co.hu/latest.json"), QStringLiteral("https://api.github.com/repos/laczfy001/eter/releases?per_page=15")};
}

QString stripV(QString tag)
{
    tag = tag.trimmed();
    if (tag.startsWith(QLatin1Char('v')) || tag.startsWith(QLatin1Char('V'))) tag.remove(0, 1);
    return tag;
}

} // namespace

UpdateCheck::UpdateCheck(QObject *parent) : QObject(parent), net_(new QNetworkAccessManager(this)), timer_(new QTimer(this))
{
    timer_->setInterval(60 * 60 * 1000);
    connect(timer_, &QTimer::timeout, this, [this] {
        if (enabled() && (!lastCheck().isValid() || lastCheck().secsTo(eter::wallNow()) >= intervalSecs())) checkNow(false);
    });
}

bool UpdateCheck::enabled() { return QSettings().value("update/enabled", true).toBool(); }
void UpdateCheck::setEnabled(bool on) { QSettings().setValue("update/enabled", on); }
bool UpdateCheck::includePrereleases() { return QSettings().value("update/prerelease", false).toBool(); }
void UpdateCheck::setIncludePrereleases(bool on) { QSettings().setValue("update/prerelease", on); }
QString UpdateCheck::skippedVersion() { return QSettings().value("update/skip").toString(); }
void UpdateCheck::setSkippedVersion(const QString &v) { QSettings().setValue("update/skip", v); }
QDateTime UpdateCheck::lastCheck() { return QSettings().value("update/lastCheck").toDateTime(); }
QString UpdateCheck::interval()
{
    const QString v = QSettings().value("update/interval", "daily").toString();
    return v == QLatin1String("hourly") || v == QLatin1String("weekly") ? v : QStringLiteral("daily");
}
void UpdateCheck::setInterval(const QString &v) { QSettings().setValue("update/interval", v); }
qint64 UpdateCheck::intervalSecs()
{
    // Kis tartalék, hogy az óránkénti időzítő ne csússzon át egy teljes órával.
    const QString v = interval();
    return v == QLatin1String("hourly") ? 55 * 60 : v == QLatin1String("weekly") ? 7 * 24 * 3600 - 3600 : 23 * 3600;
}

bool UpdateCheck::newer(const QString &a, const QString &b)
{
    const QStringList pa = stripV(a).split(QLatin1Char('.')), pb = stripV(b).split(QLatin1Char('.'));
    for (int i = 0; i < std::max(pa.size(), pb.size()); ++i) {
        const int x = i < pa.size() ? pa[i].toInt() : 0, y = i < pb.size() ? pb[i].toInt() : 0;
        if (x != y) return x > y;
    }
    return false;
}

void UpdateCheck::start()
{
    QTimer::singleShot(qEnvironmentVariableIntValue("ETER_UPDATE_DELAY_MS") > 0 ? qEnvironmentVariableIntValue("ETER_UPDATE_DELAY_MS")
                                                                               : 30000,
                       this, [this] {
                           if (enabled()) checkNow(false);
                           timer_->start();
                       });
}

void UpdateCheck::checkNow(bool manual)
{
    if (busy_) return;
    busy_ = true;
    fetch(sourceUrls(), 0, manual);
}

void UpdateCheck::fetch(const QStringList &urls, int index, bool manual)
{
    QNetworkRequest rq{QUrl(urls.value(index))};
    rq.setHeader(QNetworkRequest::UserAgentHeader,
                 QStringLiteral("Eter/%1 ( https://eter.co.hu )").arg(QCoreApplication::applicationVersion()));
    rq.setRawHeader("Accept", "application/json");
    rq.setTransferTimeout(15000);
    QNetworkReply *reply = net_->get(rq);
    connect(reply, &QNetworkReply::finished, this, [this, reply, manual, urls, index] {
        reply->deleteLater();
        const int code = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        const QByteArray body = reply->readAll();
        const QJsonDocument parsed = QJsonDocument::fromJson(body);
        const bool good = reply->error() == QNetworkReply::NoError && code == 200 && (parsed.isArray() || parsed.isObject());
        if (!good && index + 1 < urls.size()) {                 // a weboldal nem elérhető: következő forrás (GitHub)
            fetch(urls, index + 1, manual);
            return;
        }
        busy_ = false;
        if (!good) {
            const QString why = code > 0 ? QStringLiteral("HTTP %1").arg(code) : reply->errorString();
            if (!manual) elog::info(QStringLiteral("Frissítés"), TR("A frissítés keresése most nem sikerült (%1).").arg(why));
            emit checked(false, TR("A keresés nem sikerült: %1").arg(why));
            return;
        }
        QSettings().setValue("update/lastCheck", eter::wallNow());
        const QJsonDocument doc = parsed;
        QJsonArray list = doc.array();
        if (doc.isObject()) list = QJsonArray{doc.object()};       // a /releases/latest válasza is jó
        const bool pre = includePrereleases();
        Release best;
        for (const QJsonValue &v : list) {
            const QJsonObject o = v.toObject();
            if (o.value("draft").toBool()) continue;
            const bool isPre = o.value("prerelease").toBool();
            if (isPre && !pre) continue;
            const QString ver = stripV(o.value("tag_name").toString());
            if (ver.isEmpty() || !ver.front().isDigit()) continue;
            if (!best.version.isEmpty() && !newer(ver, best.version)) continue;
            best.version = ver;
            best.name = o.value("name").toString();
            best.notes = o.value("body").toString();
            best.url = o.value("html_url").toString();
            best.published = QDateTime::fromString(o.value("published_at").toString(), Qt::ISODate).toLocalTime();
            best.prerelease = isPre;
            best.assets.clear();
            for (const QJsonValue &a : o.value("assets").toArray()) best.assets << a.toObject().value("name").toString();
        }
        const QString current = QCoreApplication::applicationVersion();
        if (best.version.isEmpty() || !newer(best.version, current)) {
            has_ = false;
            emit checked(true, TR("Ez a legfrissebb verzió (%1) · ellenőrizve: %2")
                                   .arg(current, eter::wallNow().toString("HH:mm")));
            return;
        }
        // Csak a GitHub kiadási oldalai nyithatók meg (a letöltés gomb ezt nyitja meg a böngészőben).
        if (!best.url.startsWith(QLatin1String("https://github.com/"))) best.url = QStringLiteral("https://github.com/laczfy001/eter/releases");
        latest_ = best;
        has_ = true;
        emit checked(true, TR("Új verzió érhető el: %1 (most ez fut: %2)").arg(best.version, current));
        if (manual || best.version != skippedVersion()) emit updateAvailable(best);
    });
}
