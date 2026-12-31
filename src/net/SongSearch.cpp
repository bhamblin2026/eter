#include "SongSearch.h"

#include "ArtistInfo.h"
#include "core/Secrets.h"
#include "i18n.h"

#include <QCoreApplication>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QRegularExpression>
#include <QSet>
#include <QSettings>
#include <QTimer>
#include <QUrl>
#include <QUrlQuery>

#include <algorithm>
#include <functional>

// Fejlesztéshez helyi utánzat is megadható.
static QString mbUrl() { return qEnvironmentVariable("ETER_MB_URL", QStringLiteral("https://musicbrainz.org/ws/2/")); }
static QString dgUrl() { return qEnvironmentVariable("ETER_DISCOGS_URL", QStringLiteral("https://api.discogs.com/")); }
static QString caaUrl() { return qEnvironmentVariable("ETER_CAA_URL", QStringLiteral("https://coverartarchive.org/")); }

static constexpr int kMaxHits = 40;

static QString fold(const QString &s)
{
    QString out;
    for (const QChar c : s.normalized(QString::NormalizationForm_KD).toLower())
        if (c.isLetterOrNumber()) out += c;
    return out;
}

static QString phrase(QString s) { return QLatin1Char('"') + s.replace(QLatin1Char('\\'), QLatin1Char(' ')).replace(QLatin1Char('"'), QLatin1Char(' ')).simplified() + QLatin1Char('"'); }

// Szabad kereséshez: a Lucene műveleti jelei nélkül.
static QString words(QString s)
{
    static const QRegularExpression ops(QStringLiteral("[+\\-&|!(){}\\[\\]^\"~*?:\\\\/]"));
    return QLatin1Char('(') + s.replace(ops, QStringLiteral(" ")).simplified().toLower() + QLatin1Char(')');
}

static int yearOf(const QString &date)
{
    const int y = date.left(4).toInt();
    return y >= 1860 && y <= 2100 ? y : 0;
}

static void sortHits(QVector<SongHit> &v)
{
    std::stable_sort(v.begin(), v.end(), [](const SongHit &a, const SongHit &b) {
        if (a.rank != b.rank) return a.rank < b.rank;
        return (a.year ? a.year : 9999) < (b.year ? b.year : 9999);
    });
    if (v.size() > kMaxHits) v.resize(kMaxHits);
}

SongSearch::SongSearch(QObject *parent) : QObject(parent) {}
SongSearch::~SongSearch() { cancel(); }

QString SongSearch::token() { return secrets::reveal(QSettings().value(QStringLiteral("discogs/token")).toString()); }
void SongSearch::setToken(const QString &t)
{
    if (t.trimmed().isEmpty()) QSettings().remove(QStringLiteral("discogs/token"));
    else QSettings().setValue(QStringLiteral("discogs/token"), secrets::protect(t.trimmed()));
}

void SongSearch::cancel()
{
    ++round_;
    const auto old = running_;
    running_.clear();
    for (const QPointer<QNetworkReply> &r : old)
        if (r) r->abort();
}

QNetworkReply *SongSearch::get(QNetworkRequest &req)
{
    req.setHeader(QNetworkRequest::UserAgentHeader, QStringLiteral("Eter/%1 ( https://eter.co.hu )").arg(QCoreApplication::applicationVersion()));
    req.setTransferTimeout(20000);
    QNetworkReply *r = nam_.get(req);
    running_.removeAll(nullptr);
    running_ << r;
    connect(r, &QNetworkReply::finished, r, &QObject::deleteLater);
    return r;
}

static QString errorText(QNetworkReply *r, bool discogs)
{
    const int status = r->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    if (discogs && (status == 401 || status == 403)) return TR("a Discogs nem fogadta el a kulcsot");
    if (status == 429 || status == 503) return TR("most túl sok a kérés, próbáld újra egy perc múlva");
    if (r->error() != QNetworkReply::NoError) return status ? QStringLiteral("HTTP %1").arg(status) : r->errorString();
    return {};
}

void SongSearch::search(const QString &artist, const QString &title, qint64 durationMs)
{
    cancel();
    artist_ = artist.trimmed();
    title_ = title.trimmed();
    durationMs_ = durationMs;
    searchMb(true);
    const QString key = token();
    if (key.isEmpty()) return;
    QUrl url(dgUrl() + QStringLiteral("database/search"));
    QUrlQuery q;
    q.addQueryItem(QStringLiteral("type"), QStringLiteral("release"));
    if (!artist_.isEmpty()) q.addQueryItem(QStringLiteral("artist"), artist_);
    q.addQueryItem(QStringLiteral("track"), title_);
    q.addQueryItem(QStringLiteral("per_page"), QStringLiteral("100"));
    url.setQuery(q.query(QUrl::FullyEncoded).replace(QLatin1Char('+'), QStringLiteral("%2B")));
    QNetworkRequest req(url);
    req.setRawHeader("Authorization", "Discogs token=" + key.toUtf8());
    req.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::SameOriginRedirectPolicy);      // a kulcs máshová ne menjen
    QNetworkReply *r = get(req);
    connect(r, &QNetworkReply::finished, this, [this, r, round = round_] {
        if (round != round_) return;
        const QString err = errorText(r, true);
        emit found(SongHit::Discogs, err.isEmpty() ? parseDiscogs(r->readAll(), title_) : QVector<SongHit>(), err);
    });
}

void SongSearch::searchMb(bool strict)
{
    if (auto *info = ArtistInfoService::instance()) info->holdMusicBrainz(4000);      // másodpercenként egy kérés mehet: a háttérsor vár
    QString query = strict ? QStringLiteral("recording:") + phrase(title_) : QStringLiteral("recording:") + words(title_);
    if (!artist_.isEmpty()) query += QStringLiteral(" AND artist:") + (strict ? phrase(artist_) : words(artist_));
    QUrl url(mbUrl() + QStringLiteral("recording/"));
    QUrlQuery q;
    q.addQueryItem(QStringLiteral("query"), query);
    q.addQueryItem(QStringLiteral("limit"), QStringLiteral("50"));
    q.addQueryItem(QStringLiteral("fmt"), QStringLiteral("json"));
    url.setQuery(q.query(QUrl::FullyEncoded).replace(QLatin1Char('+'), QStringLiteral("%2B")));
    QNetworkRequest req(url);
    req.setRawHeader("Accept", "application/json");
    QNetworkReply *r = get(req);
    connect(r, &QNetworkReply::finished, this, [this, r, strict, round = round_] {
        if (round != round_) return;
        const QString err = errorText(r, false);
        const QVector<SongHit> hits = err.isEmpty() ? parseMusicBrainz(r->readAll(), durationMs_) : QVector<SongHit>();
        if (strict && err.isEmpty() && hits.isEmpty()) {           // pontos egyezés nincs: szavanként is megnézi
            QTimer::singleShot(1100, this, [this, round] {
                if (round == round_) searchMb(false);
            });
            return;
        }
        emit found(SongHit::MusicBrainz, hits, err);
    });
}

QVector<SongHit> SongSearch::parseMusicBrainz(const QByteArray &json, qint64 durationMs)
{
    QVector<SongHit> out;
    QSet<QString> seen;
    for (const QJsonValue &v : QJsonDocument::fromJson(json).object().value(QStringLiteral("recordings")).toArray()) {
        const QJsonObject rec = v.toObject();
        if (rec.value(QStringLiteral("score")).toVariant().toInt() < 60) continue;
        SongHit base;
        base.title = rec.value(QStringLiteral("title")).toString();
        for (const QJsonValue &c : rec.value(QStringLiteral("artist-credit")).toArray()) {
            const QJsonObject ac = c.toObject();
            const QString name = ac.value(QStringLiteral("name")).toString();
            base.artist += (name.isEmpty() ? ac.value(QStringLiteral("artist")).toObject().value(QStringLiteral("name")).toString() : name)
                           + ac.value(QStringLiteral("joinphrase")).toString();
        }
        base.lengthMs = rec.value(QStringLiteral("length")).toVariant().toLongLong();
        const bool other = durationMs > 0 && base.lengthMs > 0 && std::llabs(base.lengthMs - durationMs) > 15000;     // más változat: hátrébb
        for (const QJsonValue &rv : rec.value(QStringLiteral("releases")).toArray()) {
            const QJsonObject rel = rv.toObject();
            const QString status = rel.value(QStringLiteral("status")).toString();
            if (!status.isEmpty() && status != QLatin1String("Official") && status != QLatin1String("Promotion")) continue;
            const QJsonObject rg = rel.value(QStringLiteral("release-group")).toObject();
            const QString type = rg.value(QStringLiteral("primary-type")).toString();
            const bool secondary = !rg.value(QStringLiteral("secondary-types")).toArray().isEmpty();
            SongHit h = base;
            h.album = rel.value(QStringLiteral("title")).toString();
            h.year = yearOf(rel.value(QStringLiteral("date")).toString());
            h.format = type;
            h.rank = (secondary ? 2 : type == QLatin1String("Album") ? 0 : type == QLatin1String("Single") || type == QLatin1String("EP") ? 1 : 2) + (other ? 3 : 0);
            h.release = rel.value(QStringLiteral("id")).toString();
            h.url = QStringLiteral("https://musicbrainz.org/release/") + h.release;
            h.detailed = true;
            // Ugyanannak a lemeznek a kiadásai: évenként egy sor.
            const QString key = fold(h.title) + QLatin1Char('|') + fold(h.artist) + QLatin1Char('|') + fold(h.album) + QLatin1Char('|') + QString::number(h.year);
            if (seen.contains(key)) continue;
            seen.insert(key);
            out << h;
        }
    }
    sortHits(out);
    return out;
}

QString SongSearch::cleanName(QString name)
{
    static const QRegularExpression num(QStringLiteral("\\s\\(\\d+\\)(?=$|\\s|,|&|/)"));
    name.replace(num, QString());
    static const QRegularExpression star(QStringLiteral("\\*(?=$|\\s|,)"));
    name.replace(star, QString());
    return name.simplified();
}

QVector<SongHit> SongSearch::parseDiscogs(const QByteArray &json, const QString &title)
{
    QVector<SongHit> out;
    QSet<QString> seen;
    for (const QJsonValue &v : QJsonDocument::fromJson(json).object().value(QStringLiteral("results")).toArray()) {
        const QJsonObject o = v.toObject();
        if (o.value(QStringLiteral("type")).toString(QStringLiteral("release")) != QLatin1String("release")) continue;
        SongHit h;
        h.source = SongHit::Discogs;
        const QString full = o.value(QStringLiteral("title")).toString();      // „Előadó - Album”
        const int at = int(full.indexOf(QStringLiteral(" - ")));
        h.artist = cleanName(at > 0 ? full.left(at) : QString());
        h.album = (at > 0 ? full.mid(at + 3) : full).trimmed();
        h.title = title;
        h.year = yearOf(o.value(QStringLiteral("year")).toVariant().toString());
        h.label = cleanName(o.value(QStringLiteral("label")).toArray().at(0).toString());
        QStringList formats;
        for (const QJsonValue &f : o.value(QStringLiteral("format")).toArray()) formats << f.toString();
        h.format = formats.mid(0, 3).join(QStringLiteral(", "));
        h.rank = formats.contains(QStringLiteral("Compilation")) || h.artist.compare(QLatin1String("Various"), Qt::CaseInsensitive) == 0 ? 2
                 : formats.contains(QStringLiteral("Single")) || formats.contains(QStringLiteral("EP")) || formats.contains(QStringLiteral("Maxi-Single")) ? 1 : 0;
        h.release = QString::number(o.value(QStringLiteral("id")).toVariant().toLongLong());
        if (h.release == QLatin1String("0")) continue;
        h.url = QStringLiteral("https://www.discogs.com/release/") + h.release;
        const QString key = fold(h.artist) + QLatin1Char('|') + fold(h.album) + QLatin1Char('|') + QString::number(h.year);
        if (seen.contains(key)) continue;
        seen.insert(key);
        out << h;
    }
    sortHits(out);
    return out;
}

static QString creditOf(const QJsonArray &artists)
{
    QString out;
    for (const QJsonValue &v : artists) {
        const QJsonObject a = v.toObject();
        const QString anv = a.value(QStringLiteral("anv")).toString();
        const QString join = a.value(QStringLiteral("join")).toString().trimmed();
        out += SongSearch::cleanName(anv.isEmpty() ? a.value(QStringLiteral("name")).toString() : anv);
        if (!join.isEmpty()) out += (join == QLatin1String(",") ? QStringLiteral(", ") : QLatin1Char(' ') + join + QLatin1Char(' '));
    }
    return out.simplified();
}

bool SongSearch::parseDiscogsRelease(const QByteArray &json, const QString &title, SongHit *hit)
{
    const QJsonObject o = QJsonDocument::fromJson(json).object();
    if (o.value(QStringLiteral("title")).toString().isEmpty()) return false;
    hit->album = o.value(QStringLiteral("title")).toString().trimmed();
    if (const QString a = creditOf(o.value(QStringLiteral("artists")).toArray()); !a.isEmpty()) hit->artist = a;
    if (const int y = o.value(QStringLiteral("year")).toInt(); y >= 1860) hit->year = y;
    QStringList labels;
    for (const QJsonValue &l : o.value(QStringLiteral("labels")).toArray())
        if (const QString n = cleanName(l.toObject().value(QStringLiteral("name")).toString()); !labels.contains(n)) labels << n;
    if (!labels.isEmpty()) hit->label = labels.mid(0, 2).join(QStringLiteral(", "));
    // A keresett szám a listán: pontosan ez a cím, különben ami így kezdődik („Cím (Radio Edit)”).
    QVector<QJsonObject> tracks;
    std::function<void(const QJsonArray &)> collect = [&](const QJsonArray &arr) {
        for (const QJsonValue &t : arr) {
            const QJsonObject tr = t.toObject();
            if (tr.contains(QStringLiteral("sub_tracks"))) collect(tr.value(QStringLiteral("sub_tracks")).toArray());
            if (tr.value(QStringLiteral("type_")).toString(QStringLiteral("track")) == QLatin1String("track")) tracks << tr;
        }
    };
    collect(o.value(QStringLiteral("tracklist")).toArray());
    const QString want = fold(title);
    const QJsonObject *best = nullptr;
    for (const QJsonObject &t : tracks)
        if (!best && fold(t.value(QStringLiteral("title")).toString()) == want) best = &t;
    for (const QJsonObject &t : tracks)
        if (!best && !want.isEmpty() && fold(t.value(QStringLiteral("title")).toString()).startsWith(want)) best = &t;
    if (best) {
        hit->title = best->value(QStringLiteral("title")).toString().trimmed();
        if (const QString a = creditOf(best->value(QStringLiteral("artists")).toArray()); !a.isEmpty()) hit->artist = a;   // válogatásnál a számé
        qint64 s = 0;
        for (const QString &p : best->value(QStringLiteral("duration")).toString().split(QLatin1Char(':'))) s = s * 60 + p.toInt();
        hit->lengthMs = s * 1000;
    }
    hit->detailed = true;
    return true;
}

void SongSearch::details(const SongHit &hit)
{
    if (hit.source != SongHit::Discogs || hit.detailed) return;
    QNetworkRequest req(QUrl(dgUrl() + QStringLiteral("releases/") + hit.release));
    req.setRawHeader("Authorization", "Discogs token=" + token().toUtf8());
    req.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::SameOriginRedirectPolicy);
    QNetworkReply *r = get(req);
    connect(r, &QNetworkReply::finished, this, [this, r, hit, round = round_] {
        if (round != round_ || r->error() != QNetworkReply::NoError) return;
        SongHit h = hit;
        if (parseDiscogsRelease(r->readAll(), title_, &h)) emit detailed(h);
    });
}

void SongSearch::cover(const QString &releaseId)
{
    QNetworkRequest req(QUrl(caaUrl() + QStringLiteral("release/%1/front-500").arg(releaseId)));
    QNetworkReply *r = get(req);
    connect(r, &QNetworkReply::finished, this, [this, r, releaseId, round = round_] {
        if (round != round_) return;
        const int status = r->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        const QString err = status == 404 ? TR("ehhez a kiadványhoz nincs borító") : errorText(r, false);
        emit coverReady(releaseId, err.isEmpty() ? r->read(8 * 1024 * 1024) : QByteArray(), err);
    });
}
