// A főablak: a távoli szerkesztők adatbázis-másolata, a hangfájlok kiszolgálása, és a hangtár távoli műveletei
// (mérés, törlés). Az élő playlist műveletei: MainWindow::applyRemoteOp.
#include "MainWindow.h"
#include "ItemTransferDialogs.h"
#include "SpotEditor.h"
#include "core/ErrorLog.h"
#include "core/LoudnessScanner.h"
#include "db/Database.h"
#include "i18n.h"
#include "net/Remote.h"
#include "net/RemoteSync.h"

#include <QApplication>
#include <QDateTime>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonObject>
#include <QPointer>
#include <QSysInfo>
#include <QThreadPool>

void MainWindow::setupRemoteSync()
{
    remoteSync_ = new remsync::Source(db_, this);
    remoteSync_->setMissing([this] { return missingItems_; });
    remoteSync_->setUploadFolder([] { return uploadFolder(); });
    connect(remoteSync_, &remsync::Source::changed, this, [this](const QJsonObject &m) { remote_->broadcast(m, remote::Server::Editors); });
    remote_->setInfo([this] {
        const LoudnessScanner::Config l = loudness_ ? loudness_->config() : LoudnessScanner::loadConfig();
        const QString name = db_->setting(QStringLiteral("station_name")).trimmed();
        return QJsonObject{{"station", name.isEmpty() ? QSysInfo::machineHostName() : name}, {"schema", Database::kSchemaVersion},
                           {"loudness", QJsonObject{{"target", l.target}, {"peak", l.maxPeak}, {"new", l.measureNew}}}};
    });
}

// A hangfájl olvasása külön szálon: egy lassú (hálózati) meghajtó sem állíthatja meg a felületet.
static void answerAudio(const QJsonObject &m, remote::Connection *c, const Item &it)
{
    const int id = m.value("id").toInt();
    const bool begin = m.value("op").toString() == QLatin1String("audioBegin");
    const qint64 offset = std::max<qint64>(0, m.value("offset").toInteger()), haveSize = m.value("size").toInteger(-1), haveTime = m.value("mtime").toInteger(-1);
    const QString path = it.path;
    QPointer<remote::Connection> conn(c);
    QThreadPool::globalInstance()->start([=] {
        QJsonObject r{{"t", "ack"}, {"id", id}, {"ok", true}, {"error", QString()}};
        QByteArray blob;
        QFile f(path);
        const QFileInfo fi(path);
        if (begin) {
            if (!fi.isFile()) {
                r["ok"] = false;
                r["error"] = TR("A hangfájl a playouton sem érhető el.");
            } else {
                r["size"] = fi.size();
                r["mtime"] = fi.lastModified().toSecsSinceEpoch();
                r["same"] = fi.size() == haveSize && fi.lastModified().toSecsSinceEpoch() == haveTime;
            }
        } else if (!f.open(QIODevice::ReadOnly) || !f.seek(offset)) {
            r["ok"] = false;
            r["error"] = TR("A hangfájl a playouton sem érhető el.");
        } else {
            blob = f.read(512 * 1024);
            r["offset"] = offset;
        }
        QMetaObject::invokeMethod(qApp, [conn, r, blob] { if (conn) conn->send(r, blob); }, Qt::QueuedConnection);
    });
}

bool MainWindow::remoteSyncOp(const QJsonObject &m, remote::Connection *c)
{
    const QString op = m.value("op").toString();
    auto ack = [&](const QString &err, QJsonObject extra = {}) {
        extra.insert("t", "ack");
        extra.insert("id", m.value("id").toInt());
        extra.insert("ok", err.isEmpty());
        extra.insert("error", err);
        c->send(extra);
        return true;
    };
    // A tartalék gép: hangfájlok másolása és „Szinkron most”. Csak olvas.
    const bool backup = c->role == QLatin1String("backup") && c->perms.contains(QStringLiteral("backup"));
    if (backup && op == QLatin1String("backupSync")) {
        sendPrefs(c);
        QByteArray blob;
        const QJsonObject snap = remoteSnapshot(&blob);
        if (!snap.isEmpty()) c->send(snap, blob);
        return true;
    }
    if (c->role != QLatin1String("editor") && !(backup && (op == QLatin1String("audioBegin") || op == QLatin1String("audioChunk")))) return false;
    if (remoteScheduleOp(m, c) || remoteAdsOp(m, c) || remoteLiveOp(m, c)) return true;
    if (op == QLatin1String("settings")) return ack(applyRemoteSettings(m, c));
    if (op == QLatin1String("copy")) {
        remoteSync_->copyTo(c);
        return ack({});
    }
    if (op == QLatin1String("audioBegin") || op == QLatin1String("audioChunk")) {
        const Item it = db_->item(m.value("item").toInt());
        if (!it.id || !it.hasAudioFile()) return ack(TR("Az elemnek nincs hangfájlja a playouton."));
        answerAudio(m, c, it);
        return true;
    }
    if (op == QLatin1String("db")) {
        QJsonArray results;
        QVector<int> items, audio;
        const QString err = remoteSync_->apply(m, c->perms, &results, &items, &audio);
        if (!err.isEmpty()) return ack(err);
        if (!items.isEmpty()) {
            onMixSaved(items);
        }
        for (const remsync::Source::Note &n : remoteSync_->takeNotes())
            noteRemote(c, remote::permName(n.right), n.title.isEmpty() ? n.what : QStringLiteral("%1 – %2").arg(n.title, n.what));
        if (!audio.isEmpty() && loudness_ && loudness_->config().measureNew) loudness_->measure(audio);
        return ack({}, QJsonObject{{"results", results}});
    }
    if (op == QLatin1String("measure") || op == QLatin1String("erase")) {
        if (!c->perms.contains(QStringLiteral("library"))) return ack(TR("Ehhez nincs jogod (%1).").arg(remote::permName(QStringLiteral("library"))));
        QVector<int> ids;
        for (const QJsonValue &v : m.value("items").toArray())
            if (db_->item(v.toInt()).id) ids << v.toInt();
        if (op == QLatin1String("measure")) {
            for (int id : std::as_const(ids))
                if (const Item it = db_->item(id); it.gainManual) db_->setItemGain(id, it.gainDb, false);
            if (loudness_) loudness_->measure(ids);
            return ack({});
        }
        if (spotEditor_) {                                       // amit itt épp szerkesztenek, az marad
            const int open = spotEditor_->itemId();
            if (ids.removeAll(open)) return ack(TR("Az elemet a stúdióban éppen szerkesztik: %1").arg(db_->item(open).title));
        }
        QVector<Item> before;
        for (int id : std::as_const(ids)) before << db_->item(id);
        const libtrash::Result r = libtrash::run(db_, ids, m.value("trash").toBool());
        remoteSync_->pollSoon();
        if (r.removed) {
            QStringList gone;
            for (const Item &it : std::as_const(before))
                if (!db_->item(it.id).id && gone.size() < 20) gone << it.title;
            noteRemote(c, remote::permName(QStringLiteral("library")), TR("törölve a hangtárból (%1): %2").arg(r.removed).arg(gone.join(QStringLiteral(", "))));
        }
        return ack({}, QJsonObject{{"removed", r.removed}, {"trashed", r.trashed}, {"kept", r.kept}, {"problems", QJsonArray::fromStringList(r.fileProblems)}});
    }
    return false;
}
