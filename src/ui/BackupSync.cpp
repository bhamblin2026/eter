#include "BackupSync.h"
#include "SettingsTransfer.h"
#include "net/AudioFetcher.h"
#include "net/Remote.h"
#include "i18n.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QSaveFile>
#include <QSet>
#include <QSettings>
#include <QSqlDatabase>
#include <QSqlQuery>
#include <QTimer>

namespace backupsync {

bool portableKey(const QString &key)
{
    static const QStringList groups{QStringLiteral("ui"), QStringLiteral("uiCustom"), QStringLiteral("shortcuts"), QStringLiteral("mix"),
                                    QStringLiteral("playlist"), QStringLiteral("library"), QStringLiteral("editor"), QStringLiteral("palette"),
                                    QStringLiteral("clock"), QStringLiteral("follow"), QStringLiteral("timed"), QStringLiteral("players"),
                                    QStringLiteral("numbers"), QStringLiteral("presenter")};
    if (!groups.contains(key.section(QLatin1Char('/'), 0, 0)) || settingsx::isSecret(key)) return false;
    // A gép saját ablakai, monitorai és mappái maradnak.
    for (const char *x : {"ui/windowGeometry", "ui/fullscreen", "ui/dock/state", "ui/dock/size", "ui/dock/visible", "ui/lastDir", "ui/info/"})
        if (key.startsWith(QLatin1String(x))) return false;
    return !key.contains(QLatin1String("geometry"), Qt::CaseInsensitive) && !key.contains(QLatin1String("screen"), Qt::CaseInsensitive)
           && !key.endsWith(QLatin1String("Dir"));
}

QJsonObject collectPrefs()
{
    QSettings s;
    QJsonObject out;
    for (const QString &key : s.allKeys())
        if (portableKey(key)) out.insert(key, settingsx::valueToJson(s.value(key)));
    return out;
}

int applyPrefs(const QJsonObject &values)
{
    if (values.isEmpty()) return 0;
    QSettings s;
    int n = 0;
    for (auto it = values.begin(); it != values.end(); ++it) {
        if (!portableKey(it.key())) continue;
        if (s.contains(it.key()) && settingsx::valueToJson(s.value(it.key())) == it.value()) continue;
        s.setValue(it.key(), settingsx::valueFromJson(it.value()));
        ++n;
    }
    for (const QString &key : s.allKeys())            // amit a fő gépen visszaállítottak az alapra
        if (portableKey(key) && !values.contains(key)) {
            s.remove(key);
            ++n;
        }
    return n;
}

// ---------------------------------------------------------------- hangfájlok

QString AudioCopy::rootOf(const QString &folder) { return QDir(folder).absoluteFilePath(QStringLiteral("eter-hang")); }

AudioCopy::AudioCopy(remote::Client *client, QObject *parent) : QObject(parent), fetcher_(new AudioFetcher(nullptr, client, this))
{
    fetcher_->setLimitMb(1 << 30);                    // itt nincs korlát: a teljes hangtár másolata
}

void AudioCopy::setFolder(const QString &folder)
{
    const QString root = rootOf(folder);
    if (root == root_) return;
    stop();
    root_ = root;
    QDir().mkpath(root_);
    fetcher_->setRoot(root_);
    load();
}

void AudioCopy::load()
{
    have_.clear();
    QFile f(root_ + QStringLiteral("/masolat.json"));
    if (!f.open(QIODevice::ReadOnly)) return;
    const QJsonObject o = QJsonDocument::fromJson(f.readAll()).object();
    for (auto it = o.begin(); it != o.end(); ++it) {
        const QJsonObject e = it.value().toObject();
        have_.insert(it.key().toInt(), {e.value("sig").toString(), e.value("path").toString()});
    }
}

void AudioCopy::save() const
{
    if (root_.isEmpty()) return;
    QJsonObject o;
    for (auto it = have_.constBegin(); it != have_.constEnd(); ++it)
        o.insert(QString::number(it.key()), QJsonObject{{"sig", it->first}, {"path", it->second}});
    QSaveFile f(root_ + QStringLiteral("/masolat.json"));
    if (f.open(QIODevice::WriteOnly) && f.write(QJsonDocument(o).toJson(QJsonDocument::Compact)) >= 0) f.commit();
}

void AudioCopy::sync(const QString &replica, const QVector<int> &first)
{
    if (root_.isEmpty()) return;
    QVector<Job> all;
    QHash<int, int> at;
    const QString conn = QStringLiteral("eter-backup-audio");
    {
        QSqlDatabase db = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), conn);
        db.setDatabaseName(replica);
        db.setConnectOptions(QStringLiteral("QSQLITE_OPEN_READONLY"));
        if (db.open()) {
            QSqlQuery q(db);
            q.exec(QStringLiteral("SELECT id, file_path, file_size, file_mtime FROM items WHERE file_path <> ''"));
            while (q.next()) {
                const QString path = q.value(1).toString();
                if (path.contains(QLatin1String("://"))) continue;
                at.insert(q.value(0).toInt(), int(all.size()));
                all.push_back({q.value(0).toInt(), path, path + QLatin1Char('|') + q.value(2).toString() + QLatin1Char('|') + q.value(3).toString()});
            }
            db.close();
        }
    }
    QSqlDatabase::removeDatabase(conn);
    QSet<int> taken;
    QVector<Job> queue;
    total_ = int(all.size());
    failed_ = 0;
    done_ = 0;
    row_ = 0;
    error_.clear();
    auto add = [&](const Job &j) {
        if (taken.contains(j.id)) return;
        taken.insert(j.id);
        const auto h = have_.constFind(j.id);
        if (h != have_.constEnd() && h->first == j.sig && QFileInfo::exists(h->second)) {
            ++done_;
            return;
        }
        if (j.id != current_) queue.push_back(j);
    };
    for (int id : first)
        if (at.contains(id)) add(all[at.value(id)]);
    for (const Job &j : std::as_const(all)) add(j);
    queue_ = queue;
    emit changed();
    next();
}

void AudioCopy::stop()
{
    queue_.clear();
    current_ = 0;
    ++generation_;
    fetcher_->dropped();
    emit changed();
}

void AudioCopy::next()
{
    if (current_ || queue_.isEmpty()) return;
    const Job j = queue_.takeFirst();
    current_ = j.id;
    const int generation = generation_;
    have_.remove(j.id);
    fetcher_->fetchRemote(j.id, j.path, [this, j, generation](bool ok, const QString &err) {
        if (generation != generation_) return;
        current_ = 0;
        if (ok) {
            ++done_;
            have_.insert(j.id, {j.sig, fetcher_->pathFor(j.id, j.path)});
            row_ = 0;
        } else {
            ++failed_;
            error_ = err;
            if (++row_ >= 5) {                         // betelt a lemez, megszakadt a kapcsolat: a következő szinkron újrapróbálja
                failed_ += int(queue_.size());
                queue_.clear();
            }
        }
        if (queue_.isEmpty() || done() % 20 == 0) save();
        emit changed();
        QTimer::singleShot(0, this, &AudioCopy::next);
    });
}

bool AudioCopy::onMessage(const QJsonObject &m, const QByteArray &blob) { return fetcher_->onMessage(m, blob); }

int AudioCopy::relocate(const QString &replica, const QString &folder)
{
    AudioCopy copy(nullptr);
    copy.root_ = rootOf(folder);
    copy.load();
    int n = 0;
    const QString conn = QStringLiteral("eter-backup-relocate");
    {
        QSqlDatabase db = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), conn);
        db.setDatabaseName(replica);
        if (db.open()) {
            QSqlQuery upd(db);
            db.transaction();
            upd.prepare(QStringLiteral("UPDATE items SET file_path = ? WHERE id = ?"));
            for (auto it = copy.have_.constBegin(); it != copy.have_.constEnd(); ++it) {
                if (!QFileInfo::exists(it->second)) continue;
                upd.addBindValue(it->second);
                upd.addBindValue(it.key());
                if (upd.exec()) n += upd.numRowsAffected();
            }
            db.commit();
            db.close();
        }
    }
    QSqlDatabase::removeDatabase(conn);
    return n;
}

} // namespace backupsync
