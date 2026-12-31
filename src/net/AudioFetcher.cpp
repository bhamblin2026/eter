#include "AudioFetcher.h"
#include "Remote.h"
#include "core/ItemPackage.h"
#include "db/Database.h"
#include "i18n.h"

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QStandardPaths>
#include <QTimer>
#include <algorithm>

static constexpr qint64 kPiece = 512 * 1024;
static constexpr int kAhead = 4;                          // ennyi darab lehet egyszerre úton

AudioFetcher::AudioFetcher(Database *db, remote::Client *client, QObject *parent) : QObject(parent), db_(db), client_(client), saveTimer_(new QTimer(this))
{
    saveTimer_->setSingleShot(true);
    saveTimer_->setInterval(2000);
    connect(saveTimer_, &QTimer::timeout, this, &AudioFetcher::save);
}
AudioFetcher::~AudioFetcher()
{
    if (saveTimer_->isActive()) save();
    if (file_) file_->remove();
}

QString AudioFetcher::defaultRoot() { return QStandardPaths::writableLocation(QStandardPaths::GenericCacheLocation) + QStringLiteral("/eter/remote-audio"); }

void AudioFetcher::setStation(const QString &fp)
{
    QString name;
    for (QChar c : fp)
        if (c.isLetterOrNumber()) name += c;
    const QString root = defaultRoot() + QLatin1Char('/') + (name.isEmpty() ? QStringLiteral("station") : name);
    if (root == root_) return;
    if (saveTimer_->isActive()) save();
    root_ = root;
    QDir().mkpath(root_);
    load();
}

void AudioFetcher::setRoot(const QString &root)
{
    if (root == root_) return;
    if (saveTimer_->isActive()) save();
    root_ = root;
    QDir().mkpath(root_);
    load();
}

void AudioFetcher::fetchRemote(int id, const QString &remotePath, Done done)
{
    if (!client_ || !client_->ready()) {
        done(false, TR("nincs kapcsolat a playouttal"));
        return;
    }
    Job j;
    j.id = id;
    j.path = pathFor(id, remotePath);
    index_.remove(id);                                    // a hívó tudja, hogy kell: ne a korábbi példányt fogadja el
    j.done << std::move(done);
    jobs_ << j;
    if (jobs_.size() == 1) next();
}

QString AudioFetcher::pathFor(int id, const QString &remotePath) const
{
    const qsizetype cut = std::max(remotePath.lastIndexOf(QLatin1Char('/')), remotePath.lastIndexOf(QLatin1Char('\\')));
    return QStringLiteral("%1/%2/%3").arg(root_).arg(id).arg(itempack::safeFileName(remotePath.mid(cut + 1)));
}

void AudioFetcher::load()
{
    index_.clear();
    QFile f(root_ + QStringLiteral("/index.json"));
    if (!f.open(QIODevice::ReadOnly)) return;
    const QJsonObject o = QJsonDocument::fromJson(f.readAll()).object();
    for (auto it = o.begin(); it != o.end(); ++it) {
        const QJsonObject e = it.value().toObject();
        index_.insert(it.key().toInt(), {e.value("s").toInteger(), e.value("m").toInteger(), e.value("u").toInteger()});
    }
}

void AudioFetcher::save()
{
    saveTimer_->stop();
    if (root_.isEmpty()) return;
    QJsonObject o;
    for (auto it = index_.constBegin(); it != index_.constEnd(); ++it)
        o.insert(QString::number(it.key()), QJsonObject{{"s", it->size}, {"m", it->mtime}, {"u", it->used}});
    QFile f(root_ + QStringLiteral("/index.json"));
    if (f.open(QIODevice::WriteOnly)) f.write(QJsonDocument(o).toJson(QJsonDocument::Compact));
}

bool AudioFetcher::ready(int id, const QString &path) const
{
    if (!inCache(path)) return QFileInfo::exists(path);
    if (!index_.contains(id) || !QFileInfo::exists(path)) return false;
    return !client_->ready() || QDateTime::currentSecsSinceEpoch() - checked_.value(id, 0) < 120;
}

void AudioFetcher::fetch(int id, Done done, bool urgent)
{
    const Item it = db_->item(id);
    if (!it.id || !it.hasAudioFile()) {
        if (done) done(false, TR("Az elemnek nincs hangfájlja."));
        return;
    }
    if (ready(id, it.path)) {
        if (auto e = index_.find(id); e != index_.end()) e->used = QDateTime::currentSecsSinceEpoch();
        if (done) done(true, {});
        return;
    }
    for (int i = 0; i < jobs_.size(); ++i)
        if (jobs_[i].id == id) {
            if (done) jobs_[i].done << std::move(done);
            if (urgent && i > 1) jobs_.move(i, 1);
            return;
        }
    if (!client_->ready()) {
        if (done) done(false, TR("nincs kapcsolat a playouttal"));
        return;
    }
    Job j;
    j.id = id;
    j.path = it.path;
    if (!inCache(it.path)) {
        j.path = pathFor(id, remotePath_ ? remotePath_(id) : it.path);
        if (relocate_) relocate_(id, j.path);
    }
    if (done) j.done << std::move(done);
    if (urgent && jobs_.size() > 1) jobs_.insert(1, j);
    else jobs_ << j;
    if (jobs_.size() == 1) next();
}

void AudioFetcher::next()
{
    if (jobs_.isEmpty() || beginOp_ || file_) return;
    const Job &j = jobs_.first();
    QJsonObject a{{"item", j.id}};
    if (const auto e = index_.constFind(j.id); e != index_.constEnd() && QFileInfo::exists(j.path)) {
        a.insert("size", e->size);
        a.insert("mtime", e->mtime);
    }
    beginOp_ = client_->sendOp(QStringLiteral("audioBegin"), a);
    if (!beginOp_) finish(false, TR("nincs kapcsolat a playouttal"));
}

bool AudioFetcher::onMessage(const QJsonObject &m, const QByteArray &blob)
{
    if (m.value("t").toString() != QLatin1String("ack")) return false;
    const int op = m.value("id").toInt();
    const bool ok = m.value("ok").toBool();
    if (beginOp_ && op == beginOp_) {
        beginOp_ = 0;
        if (jobs_.isEmpty()) return true;
        if (!ok) {
            finish(false, m.value("error").toString());
            return true;
        }
        if (m.value("same").toBool()) {
            finish(true, {});
            return true;
        }
        size_ = m.value("size").toInteger();
        mtime_ = m.value("mtime").toInteger();
        nextOffset_ = got_ = 0;
        const QString path = jobs_.first().path;
        QDir().mkpath(QFileInfo(path).absolutePath());
        file_ = std::make_unique<QFile>(path + QStringLiteral(".part"));
        if (size_ <= 0 || !file_->open(QIODevice::WriteOnly | QIODevice::Truncate)) {
            finish(false, TR("a helyi tár nem írható: %1").arg(QDir::toNativeSeparators(root_)));
            return true;
        }
        emit progress(jobs_.first().id, 0);
        request();
        return true;
    }
    if (!asked_.contains(op)) return false;
    const qint64 offset = asked_.take(op);
    if (!file_ || jobs_.isEmpty()) return true;                // egy félbehagyott letöltés késő darabja
    if (!ok || blob.isEmpty() || blob.size() != std::min(kPiece, size_ - offset)) {
        finish(false, ok ? TR("a fájl letöltés közben megváltozott a playouton") : m.value("error").toString());
        return true;
    }
    if (!file_->seek(offset) || file_->write(blob) != blob.size()) {
        finish(false, TR("a helyi tár nem írható: %1").arg(QDir::toNativeSeparators(root_)));
        return true;
    }
    got_ += blob.size();
    emit progress(jobs_.first().id, int(100 * got_ / size_));
    if (got_ >= size_) {
        const QString path = jobs_.first().path;
        file_->close();
        QFile::remove(path);
        if (!file_->rename(path)) {
            finish(false, TR("a helyi tár nem írható: %1").arg(QDir::toNativeSeparators(root_)));
            return true;
        }
        file_.reset();
        const int id = jobs_.first().id;
        // Más nevű, régebbi változat ugyanabban a mappában: már nem kell.
        QDir d(QFileInfo(path).absolutePath());
        for (const QString &f : d.entryList(QDir::Files))
            if (f != QFileInfo(path).fileName()) d.remove(f);
        index_.insert(id, {size_, mtime_, QDateTime::currentSecsSinceEpoch()});
        saveTimer_->start();
        emit arrived(id);
        finish(true, {});
        trim();
        return true;
    }
    request();
    return true;
}

void AudioFetcher::request()
{
    while (asked_.size() < kAhead && nextOffset_ < size_) {
        const int op = client_->sendOp(QStringLiteral("audioChunk"), QJsonObject{{"item", jobs_.first().id}, {"offset", nextOffset_}});
        if (!op) return;
        asked_.insert(op, nextOffset_);
        nextOffset_ += kPiece;
    }
}

void AudioFetcher::finish(bool ok, const QString &err)
{
    if (file_) {
        file_->remove();
        file_.reset();
    }
    if (jobs_.isEmpty()) return;
    const Job j = jobs_.takeFirst();
    if (ok) {
        checked_.insert(j.id, QDateTime::currentSecsSinceEpoch());
        if (auto e = index_.find(j.id); e != index_.end()) e->used = QDateTime::currentSecsSinceEpoch();
    }
    emit progress(j.id, -1);
    for (const Done &d : j.done) d(ok, err);
    QTimer::singleShot(0, this, &AudioFetcher::next);
}

void AudioFetcher::dropped()
{
    beginOp_ = 0;
    asked_.clear();
    checked_.clear();
    const QVector<Job> all = std::exchange(jobs_, {});
    if (file_) {
        file_->remove();
        file_.reset();
    }
    for (const Job &j : all) {
        emit progress(j.id, -1);
        for (const Done &d : j.done) d(false, TR("nincs kapcsolat a playouttal"));
    }
}

void AudioFetcher::adopt(int id, const QString &local, qint64 size, qint64 mtime)
{
    const QString to = pathFor(id, remotePath_ ? remotePath_(id) : local);
    if (QFileInfo(local) == QFileInfo(to)) return;
    QDir().mkpath(QFileInfo(to).absolutePath());
    QFile::remove(to);
    if (!QFile::copy(local, to)) return;                      // majd letöltődik
    index_.insert(id, {size, mtime, QDateTime::currentSecsSinceEpoch()});
    checked_.insert(id, QDateTime::currentSecsSinceEpoch());
    saveTimer_->start();
    trim();
}

// A tár mérete a korlát alatt marad: a legrégebben használt fájlok törlődnek (az utolsó tíz percben használtak nem).
void AudioFetcher::trim()
{
    qint64 sum = 0;
    for (const Entry &e : std::as_const(index_)) sum += e.size;
    const qint64 limit = qint64(limitMb_) * 1024 * 1024, now = QDateTime::currentSecsSinceEpoch();
    if (sum <= limit) return;
    QList<int> ids = index_.keys();
    std::sort(ids.begin(), ids.end(), [this](int a, int b) { return index_[a].used < index_[b].used; });
    for (int id : std::as_const(ids)) {
        if (sum <= limit || now - index_[id].used < 600) break;
        sum -= index_[id].size;
        QDir(QStringLiteral("%1/%2").arg(root_).arg(id)).removeRecursively();
        index_.remove(id);
        checked_.remove(id);
    }
    saveTimer_->start();
}
