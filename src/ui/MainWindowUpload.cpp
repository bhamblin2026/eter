// A főablak: hangfájlok feltöltése a távoli szerkesztőkből (új hangtárelem vagy voice track). A fájl darabokban érkezik,
// minden darabot nyugtázunk; a végén a playout ellenőrzi, hogy hangfájl-e, és felveszi a hangtárba.
#include "core/Paths.h"
#include "MainWindow.h"
#include "core/ItemPackage.h"
#include "core/LoudnessScanner.h"
#include "core/MusicKey.h"
#include "audio/Decoder.h"
#include "i18n.h"
#include "Library.h"
#include "net/Remote.h"
#include "net/RemoteSync.h"

#include <QDateTime>
#include <QJsonArray>

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QSettings>
#include <QStandardPaths>

namespace {
constexpr qint64 kMaxUpload = qint64(1024) * 1024 * 1024;     // 1 GB

QString safeName(const QString &name) { return itempack::safeFileName(name); }
}

QString MainWindow::uploadFolder()
{
    QString dir = QSettings().value("remote/uploadDir").toString();
    if (dir.isEmpty()) {
        QString music = QStandardPaths::writableLocation(QStandardPaths::MusicLocation);
        if (music.isEmpty()) music = QDir::homePath();
        dir = QDir(music).filePath(QStringLiteral("Eter-feltoltesek"));
    }
    return dir;
}

QString MainWindow::applyUpload(const QJsonObject &m, remote::Connection *c, QJsonObject *reply, const QByteArray &blob)
{
    const QString op = m.value("op").toString();
    // A megszakadt kapcsolatok félkész feltöltései törlődnek.
    for (auto it = uploads_.begin(); it != uploads_.end();) {
        if (!it->conn) {
            if (it->file) it->file->remove();
            it = uploads_.erase(it);
        } else {
            ++it;
        }
    }
    if (op == QLatin1String("uploadBegin")) {
        const QString name = safeName(m.value("name").toString());
        const qint64 size = m.value("size").toInteger();
        const bool vt = m.value("vt").toBool();
        if (name.isEmpty()) return TR("Hiányzik a fájlnév.");
        if (!audioExtensions().contains(QFileInfo(name).suffix().toLower())) return TR("Ez nem hangfájl: %1").arg(name);
        if (size <= 0 || size > kMaxUpload) return TR("A fájl túl nagy (legfeljebb 1 GB).");
        int categoryId = m.value("category").toInt();
        if (vt) categoryId = db_->voiceTrackCategory();
        bool okCategory = false;
        for (const Category &cat : db_->itemCategories())
            if (cat.id == categoryId) okCategory = true;
        // Másik Éter küldi, minden adatával: a kategória név szerint is megkereshető, és ami már megvan, az kihagyható.
        const QJsonObject pack = m.value("pack").toObject();
        const int conflict = std::clamp(m.value("conflict").toInt(), 0, 2);
        if (!pack.isEmpty() && categoryId == 0) okCategory = true;
        // Csak a fájl: az elem adatai (új elem vagy hangcsere) a „db” kérésben jönnek utána.
        const bool fileOnly = m.value("file").toBool();
        if (fileOnly) okCategory = true;
        if (!okCategory) return TR("Nincs ilyen kategória a playouton.");
        if (!pack.isEmpty() && conflict == itempack::Skip && itempack::findSame(db_, pack)) {
            if (reply) reply->insert("outcome", int(itempack::Skipped));
            return {};
        }
        QDir dir(uploadFolder());
        if (vt) dir.setPath(paths::customized(paths::VoiceTracks) ? paths::dir(paths::VoiceTracks) : dir.filePath(QStringLiteral("voicetracks")));
        if (!dir.mkpath(QStringLiteral("."))) return TR("A feltöltési mappa nem hozható létre: %1").arg(dir.path());
        // Ha már van ilyen nevű fájl, sorszámot kap.
        QString path = dir.filePath(name);
        for (int n = 2; QFileInfo::exists(path) && n < 1000; ++n)
            path = dir.filePath(QStringLiteral("%1 (%2).%3").arg(QFileInfo(name).completeBaseName()).arg(n).arg(QFileInfo(name).suffix()));
        auto file = std::make_shared<QFile>(path);
        if (!file->open(QIODevice::WriteOnly)) return TR("A fájl nem írható a playouton: %1").arg(path);
        Upload u;
        u.conn = c;
        u.file = file;
        u.path = path;
        u.name = name;
        u.title = m.value("title").toString().trimmed().left(200);
        u.size = size;
        u.categoryId = categoryId;
        u.voiceTrack = vt;
        u.fileOnly = fileOnly;
        u.pack = pack;
        u.conflict = conflict;
        const int token = nextUpload_++;
        uploads_.insert(token, u);
        if (reply) reply->insert("upload", token);
        return {};
    }
    const int token = m.value("upload").toInt();
    auto it = uploads_.find(token);
    if (it == uploads_.end() || it->conn != c) return TR("Ismeretlen feltöltés.");
    if (op == QLatin1String("uploadCancel")) {
        it->file->remove();
        uploads_.erase(it);
        return {};
    }
    if (op == QLatin1String("uploadChunk")) {
        const QByteArray &data = blob;
        if (m.value("offset").toInteger() != it->received) return TR("A feltöltés darabjai összekeveredtek.");
        if (it->received + data.size() > it->size || it->file->write(data) != data.size()) {
            it->file->remove();
            uploads_.erase(it);
            return TR("A fájl írása nem sikerült a playouton (megtelt a lemez?).");
        }
        it->received += data.size();
        if (reply) reply->insert("received", it->received);
        return {};
    }
    if (op == QLatin1String("uploadEnd")) {
        Upload u = *it;
        uploads_.erase(it);
        u.file->close();
        if (u.received != u.size) {
            u.file->remove();
            return TR("A feltöltés nem teljes.");
        }
        eter::Decoder dec;
        if (!dec.open(u.path.toStdString()) || dec.durationFrames() <= 0) {
            u.file->remove();
            return TR("A feltöltött fájl nem olvasható hangként.");
        }
        if (u.fileOnly) {
            if (reply) reply->insert("path", u.path);
            return {};
        }
        if (!u.pack.isEmpty()) {
            QString err;
            int made = 0;
            const itempack::Outcome r = itempack::receive(db_, u.pack, u.path, u.categoryId, itempack::Conflict(u.conflict), &made, &err);
            if (r == itempack::Failed || r == itempack::Skipped) u.file->remove();
            if (r == itempack::Failed) return TR("Az elem nem vehető fel a hangtárba: %1").arg(err);
            db_->notifyItemsChanged();
            emit db_->categoriesChanged();
            if (loudness_ && loudness_->config().measureNew && !db_->item(made).measured()) loudness_->measure({made});
            if (reply) {
                reply->insert("outcome", int(r));
                reply->insert("item", made);
            }
            say(TR("Másik Éterről érkezett%1: %2").arg(c && !c->user.isEmpty() ? QStringLiteral(" (%1)").arg(c->user) : QString(), db_->item(made).title), 8000);
            return {};
        }
        int id = db_->itemIdByPath(u.path);
        if (!id) {
            Item item;
            item.categoryId = u.categoryId;
            item.path = u.path;
            item.title = !u.title.isEmpty() ? u.title : QString::fromStdString(dec.title()).trimmed();
            if (item.title.isEmpty()) item.title = QFileInfo(u.name).completeBaseName();
            item.artist = QString::fromStdString(dec.artist()).trimmed();
            item.genre = QString::fromStdString(dec.genre()).simplified().left(80);
            item.durationMs = dec.durationFrames() * 1000 / eter::kRate;
            item.musicKey = mkey::parse(QString::fromStdString(dec.keyTag()));
            item.bpm = mkey::parseBpm(QString::fromStdString(dec.bpmTag()));
            QString err;
            id = db_->addItem(item, &err);
            if (!id) {
                u.file->remove();
                return TR("Az elem nem vehető fel a hangtárba: %1").arg(err);
            }
        }
        emit db_->categoriesChanged();
        db_->notifyItemsChanged();
        if (reply) {
            // A szerkesztő azonnal használja: az elem (és a kategóriája) sorai is mennek, a rendes frissítés előtt.
            const Item made = db_->item(id);
            reply->insert("item", id);
            reply->insert("path", u.path);
            const QFileInfo fi(u.path);
            reply->insert("size", fi.size());
            reply->insert("mtime", fi.lastModified().toSecsSinceEpoch());
            if (remoteSync_) reply->insert("db", QJsonArray{remoteSync_->change(QStringLiteral("categories"), made.categoryId), remoteSync_->change(QStringLiteral("items"), id)});
        }
        noteRemote(c, remote::permName(QStringLiteral("upload")), TR("feltöltve: %1").arg(u.name));
        say(TR("Távoli feltöltés%1: %2").arg(c && !c->user.isEmpty() ? QStringLiteral(" (%1)").arg(c->user) : QString(), u.name), 8000);
        return {};
    }
    return TR("Ismeretlen művelet: %1").arg(op);
}
