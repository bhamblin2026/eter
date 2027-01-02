#include "core/Station.h"
#include "ui/EmergencyPlayout.h"

#include "core/ErrorLog.h"
#include "core/VolumeEnvelope.h"
#include "i18n.h"
#include "ui/ProgramDialog.h"

#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QPointer>
#include <QSaveFile>
#include <QSet>
#include <QSettings>
#include <QStandardPaths>
#include <QStorageInfo>
#include <thread>

using eter::Engine;

static const char *kCauseKeys[] = {"silence", "empty", "network", "streams", "manual"};
static bool isUrl(const QString &p) { return p.contains(QLatin1String("://")) || p.startsWith(QLatin1String("line:")); }

qint64 EmergencyPlayout::Track::airMs() const
{
    const qint64 end = mixMs > 0 ? mixMs : cueOutMs > 0 ? cueOutMs : durationMs;
    return std::max<qint64>(0, end - cueInMs);
}

qint64 EmergencyPlayout::List::airMs() const
{
    qint64 ms = 0;
    for (const Track &t : tracks) ms += t.airMs();
    return ms;
}

EmergencyPlayout::EmergencyPlayout(Database *db, Engine *engine, QObject *parent)
    : QObject(parent), db_(db), engine_(engine), quit_(std::make_shared<std::atomic<bool>>(false))
{
    loadManifest();
}

EmergencyPlayout::~EmergencyPlayout() { quit_->store(true); }

// ---------------------------------------------------------------- beállítások

bool EmergencyPlayout::enabled() { return QSettings().value(QStringLiteral("emergency/play"), false).toBool(); }
int EmergencyPlayout::readySeconds() { return std::clamp(QSettings().value(QStringLiteral("emergency/readyS"), 15).toInt(), 3, 600); }
bool EmergencyPlayout::toItemEnd() { return QSettings().value(QStringLiteral("emergency/toEnd"), true).toBool(); }
bool EmergencyPlayout::copyFiles() { return QSettings().value(QStringLiteral("emergency/copy"), true).toBool(); }

EmergencyPlayout::Rule EmergencyPlayout::rule(Cause c)
{
    static const int delay[] = {10, 0, 20, 30, 0};
    const QSettings s;
    const QString k = QStringLiteral("emergency/%1/").arg(QLatin1String(kCauseKeys[c]));
    Rule r;
    r.delayS = std::clamp(s.value(k + "delay", delay[c]).toInt(), 0, 3600);
    r.playlist = s.value(k + "playlist", 0).toInt();
    r.automatic = s.value(k + "auto", c != Streams && c != Manual).toBool();
    return r;
}

void EmergencyPlayout::setRule(Cause c, const Rule &r)
{
    QSettings s;
    const QString k = QStringLiteral("emergency/%1/").arg(QLatin1String(kCauseKeys[c]));
    s.setValue(k + "delay", r.delayS);
    s.setValue(k + "playlist", r.playlist);
    s.setValue(k + "auto", r.automatic);
}

QString EmergencyPlayout::causeName(Cause c)
{
    switch (c) {
    case Silence: return TR("csend az adásban");
    case Empty: return TR("elfogyott a műsor");
    case Network: return TR("a hálózati meghajtó vagy az SQL szerver kiesett");
    case Streams: return TR("minden stream kiesett");
    default: return TR("kézzel indítva");
    }
}

// ---------------------------------------------------------------- helyi adatok és másolatok

QString EmergencyPlayout::folder()
{
    return station::dataDir() + QStringLiteral("/emergency");
}

void EmergencyPlayout::loadManifest()
{
    QFile f(folder() + QStringLiteral("/lists.json"));
    if (!f.open(QIODevice::ReadOnly)) return;
    lists_.clear();
    for (const QJsonValue &v : QJsonDocument::fromJson(f.readAll()).object().value("lists").toArray()) {
        const QJsonObject o = v.toObject();
        List l;
        l.id = o.value("id").toInt();
        l.name = o.value("name").toString();
        for (const QJsonValue &w : o.value("tracks").toArray()) {
            const QJsonObject x = w.toObject();
            Track t;
            t.id = x.value("id").toInt();
            t.title = x.value("title").toString();
            t.artist = x.value("artist").toString();
            t.kind = x.value("kind").toString();
            t.category = x.value("cat").toString();
            t.path = x.value("path").toString();
            t.copy = x.value("copy").toString();
            t.env = x.value("env").toString();
            t.cueInMs = qint64(x.value("in").toDouble());
            t.cueOutMs = qint64(x.value("out").toDouble());
            t.mixMs = qint64(x.value("mix").toDouble());
            t.durationMs = qint64(x.value("ms").toDouble());
            t.gain = x.value("gain").toDouble(1.0);
            l.tracks.push_back(t);
        }
        lists_.push_back(l);
    }
}

void EmergencyPlayout::saveManifest() const
{
    QJsonArray ls;
    for (const List &l : lists_) {
        QJsonArray ts;
        for (const Track &t : l.tracks)
            ts.push_back(QJsonObject{{"id", t.id}, {"title", t.title}, {"artist", t.artist}, {"kind", t.kind}, {"cat", t.category}, {"path", t.path}, {"copy", t.copy},
                                     {"env", t.env}, {"in", double(t.cueInMs)}, {"out", double(t.cueOutMs)}, {"mix", double(t.mixMs)}, {"ms", double(t.durationMs)}, {"gain", t.gain}});
        ls.push_back(QJsonObject{{"id", l.id}, {"name", l.name}, {"tracks", ts}});
    }
    QDir().mkpath(folder());
    QSaveFile f(folder() + QStringLiteral("/lists.json"));
    if (f.open(QIODevice::WriteOnly)) {
        f.write(QJsonDocument(QJsonObject{{"v", 1}, {"lists", ls}}).toJson(QJsonDocument::Compact));
        f.commit();
    }
}

const EmergencyPlayout::List *EmergencyPlayout::list(int id) const
{
    for (const List &l : lists_)
        if (l.id == id) return &l;
    return nullptr;
}

QString EmergencyPlayout::fileFor(const Track &t)
{
    if (!t.copy.isEmpty()) {
        const QString local = folder() + QLatin1Char('/') + t.copy;
        if (QFileInfo::exists(local)) return local;
    }
    return isUrl(t.path) || QFileInfo::exists(t.path) ? t.path : QString();
}

int EmergencyPlayout::playable(int id) const
{
    int n = 0;
    if (const List *l = list(id))
        for (const Track &t : l->tracks) n += !fileFor(t).isEmpty();
    return n;
}

// Mit kell tennie a háttérszálnak; a fájlműveletek csak ott futnak, mert egy kiesett meghajtó percekig is feltarthatja.
struct EmergencyPlayout::Job {
    QStringList paths;
    QHash<QString, QString> old;                 // útvonal → a meglévő másolat neve
    QString dir;
    bool copy = true;
    QHash<QString, QString> out;
    int missing = 0;
    QString error;
};

void EmergencyPlayout::sync()
{
    if (!enabled()) return;
    if (running_) {
        again_ = true;
        return;
    }
    QSet<int> want;
    for (int c = 0; c < CauseCount; ++c)
        if (const int id = rule(Cause(c)).playlist) want.insert(id);
    auto job = std::make_shared<Job>();
    job->dir = folder();
    job->copy = copyFiles();
    for (const List &l : std::as_const(lists_))
        for (const Track &t : l.tracks)
            if (!t.copy.isEmpty()) job->old.insert(t.path, t.copy);
    // Az adatbázisból: ha a szerver épp nem érhető el, a meglévő adatok maradnak.
    const QVector<SavedPlaylist> all = db_->savedPlaylists();
    if (all.isEmpty() && !lists_.isEmpty() && !want.isEmpty()) return;
    QVector<List> fresh;
    for (const SavedPlaylist &p : all) {
        if (!want.contains(p.id)) continue;
        List l;
        l.id = p.id;
        l.name = p.name;
        for (const Item &it : db_->savedPlaylistItems(p.id)) {
            Track t;
            t.id = it.id;
            t.title = it.title;
            t.artist = it.artist;
            t.kind = it.kind;
            t.category = it.categoryName;
            t.path = it.path;
            t.copy = job->old.value(it.path);
            t.env = it.volumeEnv;
            t.cueInMs = it.cueInMs;
            t.cueOutMs = it.cueOutMs;
            t.durationMs = it.durationMs;
            t.mixMs = it.cueInMs + it.airMs();
            t.gain = eter::Source::gainFor(it.path.toStdString());
            l.tracks.push_back(t);
            if (!isUrl(it.path) && !job->paths.contains(it.path)) job->paths << it.path;
        }
        fresh.push_back(l);
    }
    lists_ = fresh;
    saveManifest();
    running_ = true;
    QPointer<EmergencyPlayout> self(this);
    std::thread([self, job, quit = quit_] {
        if (job->copy) QDir().mkpath(job->dir);
        QSet<QString> keep;
        for (const QString &path : std::as_const(job->paths)) {
            if (quit->load()) return;
            const QFileInfo fi(path);
            QString name = job->old.value(path);
            if (!fi.exists()) {                   // most nem elérhető: a korábbi másolat marad
                if (name.isEmpty() || !QFileInfo::exists(job->dir + QLatin1Char('/') + name)) ++job->missing;
                else {
                    job->out.insert(path, name);
                    keep.insert(name);
                }
                continue;
            }
            if (!job->copy) continue;
            const QByteArray key = path.toUtf8() + '|' + QByteArray::number(fi.size()) + '|' + QByteArray::number(fi.lastModified().toMSecsSinceEpoch());
            name = QString::fromLatin1(QCryptographicHash::hash(key, QCryptographicHash::Sha1).toHex().left(24)) + QLatin1Char('.') + fi.suffix().toLower();
            const QString to = job->dir + QLatin1Char('/') + name;
            if (QFileInfo(to).size() != fi.size() || !QFileInfo::exists(to)) {
                const QStorageInfo disk(job->dir);
                if (disk.isValid() && disk.bytesAvailable() < fi.size() + 1024LL * 1024 * 1024) {
                    job->error = TR("kevés a szabad hely a másolatokhoz");
                    ++job->missing;
                    continue;
                }
                const QString part = to + QStringLiteral(".part");
                QFile::remove(part);
                if (!QFile::copy(path, part) || QFileInfo(part).size() != fi.size() || (QFile::exists(to) && !QFile::remove(to)) || !QFile::rename(part, to)) {
                    QFile::remove(part);
                    ++job->missing;
                    continue;
                }
                QFile::setPermissions(to, QFile::permissions(to) | QFile::WriteOwner);       // csak olvasható eredetinél is törölhető legyen
            }
            job->out.insert(path, name);
            keep.insert(name);
        }
        if (quit->load()) return;
        QMetaObject::invokeMethod(QCoreApplication::instance(), [self, job, keep] {
            if (!self) return;
            for (List &l : self->lists_)
                for (Track &t : l.tracks) t.copy = job->out.value(t.path);
            self->saveManifest();
            // Ami már nem kell, törlődik (a most szóló elemé nem).
            QSet<QString> used = keep;
            for (const Track &t : std::as_const(self->play_.tracks)) used.insert(t.copy);
            for (const QFileInfo &f : QDir(job->dir).entryInfoList(QDir::Files))
                if (f.fileName() != QLatin1String("lists.json") && !used.contains(f.fileName())) QFile::remove(f.filePath());
            self->running_ = false;
            self->missing_ = job->missing;
            self->syncOk_ = !job->missing;
            if (!job->error.isEmpty()) elog::warning(QStringLiteral("Vészhelyzeti műsor"), job->error);
            emit self->synced();
            if (self->again_) {
                self->again_ = false;
                self->sync();
            }
        }, Qt::QueuedConnection);
    }).detach();
}

QString EmergencyPlayout::syncText() const
{
    int n = 0;
    qint64 ms = 0;
    for (const List &l : lists_) {
        n += int(l.tracks.size());
        ms += l.airMs();
    }
    if (!n) return TR("nincs kiválasztott playlist, vagy üres");
    const QString base = TR("%1 elem, %2").arg(n).arg(ProgramDialog::span(ms));
    if (running_) return base + QStringLiteral(", ") + TR("másolás…");
    if (missing_) return base + QStringLiteral(", ") + TR("%1 fájl nem érhető el").arg(missing_);
    return base + QStringLiteral(", ") + (copyFiles() ? TR("naprakész") : TR("másolat nélkül"));
}

// ---------------------------------------------------------------- lejátszás

bool EmergencyPlayout::prepare(int voice, int from)
{
    const int n = int(play_.tracks.size());
    for (int k = 0; k < n; ++k) {
        const int i = (from + k) % n;
        const Track &t = play_.tracks[i];
        const QString file = fileFor(t);
        std::string err;
        if (file.isEmpty() || !src(voice).load(file.toStdString(), &err)) continue;
        eter::Source &s = src(voice);
        s.takeFinished();
        s.setItemGain(float(t.gain));
        s.setEnvelope(env::toSource(env::fromString(t.env), eter::kRate));
        s.setEnd(t.cueOutMs * eter::kRate / 1000);
        if (s.isStream()) s.setDuration(t.durationMs * eter::kRate / 1000);
        else if (t.cueInMs > 0) s.seek(t.cueInMs * eter::kRate / 1000);
        ready_ = i;
        return true;
    }
    return false;
}

void EmergencyPlayout::begin(int voice)
{
    cur_ = voice;
    at_ = ready_;
    ready_ = -1;
    ended_ = false;
    QSettings().setValue(QStringLiteral("emergency/next/%1").arg(play_.id), play_.tracks[at_].id);
}

bool EmergencyPlayout::start(int listId, int fadeInMs)
{
    const List *l = list(listId);
    if (!l || l->tracks.isEmpty()) return false;
    if (playing()) stop(400);
    play_ = *l;
    endAfter_ = false;
    // Onnan folytatja, ahol a legutóbb abbahagyta: ne mindig ugyanaz a szám szóljon.
    const int last = QSettings().value(QStringLiteral("emergency/next/%1").arg(listId), 0).toInt();
    int from = 0;
    for (int i = 0; i < play_.tracks.size(); ++i)
        if (play_.tracks[i].id == last) {
            from = (i + 1) % int(play_.tracks.size());
            break;
        }
    const int voice = src(0).playing() ? 1 : 0;
    if (!prepare(voice, from)) return false;
    src(voice).play(fadeInMs);
    begin(voice);
    emit trackStarted();
    return true;
}

void EmergencyPlayout::stop(int fadeMs)
{
    if (cur_ < 0) return;
    const int v = cur_;
    cur_ = -1;
    if (ready_ >= 0) src(1 - v).unload();
    ready_ = -1;
    endAfter_ = false;
    if (fadeMs > 0) src(v).fadeOutAndStop(fadeMs);
    else src(v).unload();
    emit trackEnded(QStringLiteral("stopped"));
}

void EmergencyPlayout::setGain(float g, float master)
{
    for (int v = 0; v < 2; ++v) {
        src(v).setGain(g);
        src(v).setMaster(master);
    }
}

qint64 EmergencyPlayout::leftMs() const
{
    if (cur_ < 0) return 0;
    const Track &t = play_.tracks[at_];
    const qint64 pos = src(cur_).position() * 1000 / eter::kRate, end = src(cur_).playEnd() * 1000 / eter::kRate;
    const qint64 mix = t.mixMs > 0 && (end <= 0 || t.mixMs < end) ? t.mixMs : end;
    return std::max<qint64>(0, mix - pos);
}

const EmergencyPlayout::Track *EmergencyPlayout::current() const { return cur_ >= 0 ? &play_.tracks[at_] : nullptr; }
const EmergencyPlayout::Track *EmergencyPlayout::next() const { return cur_ >= 0 && ready_ >= 0 ? &play_.tracks[ready_] : nullptr; }

void EmergencyPlayout::tick(float *l, float *r)
{
    for (int v = 0; v < 2; ++v) {
        float a = 0, b = 0;
        src(v).takePeaks(a, b);
        *l = std::max(*l, a);
        *r = std::max(*r, b);
        if (v != cur_ && ready_ < 0 && src(v).loaded() && src(v).takeFinished()) src(v).unload();        // a kiúszó elem végzett
    }
    if (cur_ < 0) return;
    const bool done = src(cur_).takeFinished() || !src(cur_).playing();
    const qint64 left = done ? 0 : leftMs();
    const int other = 1 - cur_;
    if (!done && !endAfter_ && ready_ < 0 && left < 8000 && !src(other).playing()) prepare(other, at_ + 1);
    if (!done && left > 60) return;
    if (endAfter_) {
        if (!ended_) {
            ended_ = true;
            emit atEnd();                        // a főablak innen indítja a normál műsort, és megállítja ezt
        }
        if (cur_ < 0 || !done) return;           // ha mégsem indult semmi, megy tovább
    }
    if (ready_ < 0) {
        src(other).unload();
        if (!prepare(other, at_ + 1)) {
            if (!done) return;                   // a szóló elem még a végéig szól
            cur_ = -1;
            emit trackEnded(QStringLiteral("finished"));
            emit failed();
            return;
        }
    }
    const int old = cur_;
    const qint64 tail = (src(old).playEnd() - src(old).position()) * 1000 / eter::kRate;
    src(other).play();
    if (!done) src(old).fadeOutAndStop(int(std::clamp<qint64>(tail, 50, 4000)));
    emit trackEnded(done ? QStringLiteral("finished") : QStringLiteral("mixed"));
    begin(other);
    emit trackStarted();
}

// ---------------------------------------------------------------- előzmény

QVector<EmergencyPlayout::Event> EmergencyPlayout::history()
{
    QVector<Event> out;
    for (const QJsonValue &v : QJsonDocument::fromJson(QSettings().value(QStringLiteral("emergency/history")).toByteArray()).array()) {
        const QJsonArray a = v.toArray();
        out.push_back({qint64(a.at(0).toDouble()), qint64(a.at(1).toDouble()), a.at(2).toString(), a.at(3).toString(), a.at(4).toString()});
    }
    return out;
}

void EmergencyPlayout::addHistory(const Event &e)
{
    QJsonArray a;
    a.push_back(QJsonArray{double(e.from), double(e.to), e.cause, e.list, e.who});
    for (const Event &x : history())
        if (a.size() < 200) a.push_back(QJsonArray{double(x.from), double(x.to), x.cause, x.list, x.who});
    QSettings().setValue(QStringLiteral("emergency/history"), QJsonDocument(a).toJson(QJsonDocument::Compact));
}
