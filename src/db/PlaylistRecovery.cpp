#include "Database.h"

#include <QCryptographicHash>
#include <QDataStream>
#include <QIODevice>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSqlDatabase>
#include <QSqlQuery>

namespace {

QString parkingKey(int playlist)
{
    return QStringLiteral("playlist_repair_parking_v1/%1").arg(playlist);
}

} // namespace

QByteArray Database::playlistRevision(int playlist)
{
    QSqlQuery q;
    q.prepare("SELECT e.id, e.position, e.item_id, e.status, e.parked, e.source, e.fixed_start_s, e.group_id, "
              "e.overlay_offset_ms, e.overlay_duck_db, e.trans, e.note, e.group_name, i.file_path, i.duration_ms, "
              "i.cue_in_ms, i.cue_out_ms, i.mix_out_ms, i.auto_mix_out_ms, i.enabled, i.category_id, i.dayparts, "
              "p.air_date, p.hour, i.title, i.artist, i.fade_out_ms, i.intro_ms, i.mix_in_ms, i.volume_env "
              "FROM playlist_entries e JOIN playlists p ON p.id = e.playlist_id "
              "JOIN items i ON i.id = e.item_id WHERE e.playlist_id = ? ORDER BY e.position, e.id LIMIT 2049");
    q.addBindValue(playlist);
    if (!q.exec()) return {};
    QCryptographicHash digest(QCryptographicHash::Sha256);
    int count = 0;
    while (q.next()) {
        if (++count > 2048) return {};
        QByteArray bytes;
        QDataStream stream(&bytes, QIODevice::WriteOnly);
        stream.setVersion(QDataStream::Qt_6_0);
        for (int col = 0; col < 30; ++col) stream << q.value(col);
        digest.addData(bytes);
    }
    return count ? digest.result() : QByteArray{};
}

bool Database::hasInterruptedPlayout()
{
    QSqlQuery q;
    return !q.exec("SELECT 1 FROM play_log l JOIN playlist_entries e ON e.id = l.entry_id "
                   "WHERE l.ended_at IS NULL AND e.status = 'playing' LIMIT 1") || q.next();
}

bool Database::reopenInterruptedEntry(int entry, int item, int playlist, const QByteArray &revision, qint64 lastPositionAt)
{
    QSqlDatabase connection = QSqlDatabase::database();
    if (revision.isEmpty() || !connection.transaction()) return false;
    QSqlQuery q(connection);
    q.prepare("UPDATE playlist_entries SET status = 'pending' "
              "WHERE id = ? AND item_id = ? AND playlist_id = ? AND status = 'playing' AND parked = 0 "
              "AND EXISTS (SELECT 1 FROM items WHERE items.id = playlist_entries.item_id AND enabled = 1)");
    q.addBindValue(entry);
    q.addBindValue(item);
    q.addBindValue(playlist);
    const bool updated = playlistRevision(playlist) == revision && q.exec() && q.numRowsAffected() == 1;
    if (updated) {
        q.prepare("UPDATE play_log SET ended_at = MAX(started_at, ?), end_reason = 'error' "
                  "WHERE entry_id = ? AND ended_at IS NULL");
        q.addBindValue(lastPositionAt / 1000);
        q.addBindValue(entry);
        if (q.exec() && connection.commit()) return true;
    }
    connection.rollback();
    return false;
}

QVector<int> Database::parkingRepairEntries(int playlist)
{
    const auto record = QJsonDocument::fromJson(setting(parkingKey(playlist)).toUtf8()).object();
    QVector<int> result;
    for (const auto &value : record.value("entries").toArray())
        if (const int id = value.toInt(); id > 0) result << id;
    return result;
}

bool Database::applyParkingRepair(int playlist, const QByteArray &revision, const QVector<int> &entries,
                                  const QString &proposal, bool restore)
{
    if (revision.isEmpty() || entries.isEmpty() || entries.size() > 100) return false;
    QSqlDatabase connection = QSqlDatabase::database();
    if (!connection.transaction()) return false;
    const auto rollback = [&] { connection.rollback(); return false; };
    const QString key = parkingKey(playlist);
    const auto current = QJsonDocument::fromJson(setting(key).toUtf8()).object();
    if (playlistRevision(playlist) != revision) return rollback();

    const QJsonArray originalPositions = current.value("positions").toArray();
    if (restore) {
        if (parkingRepairEntries(playlist) != entries || originalPositions.size() != entries.size()) return rollback();
    } else if (!current.isEmpty()) {
        return rollback();
    }

    const QString protectedIds = QLatin1Char(',') + setting("schedule_protected_items") + QLatin1Char(',');
    QSqlQuery q(connection);
    q.prepare("UPDATE playlist_entries SET parked = ? WHERE id = ? AND playlist_id = ? AND parked = ? "
              "AND status = 'pending' AND source = 'scheduler' AND fixed_start_s IS NULL "
              "AND group_id IS NULL AND overlay_offset_ms IS NULL "
              "AND NOT EXISTS (SELECT 1 FROM ad_entries WHERE entry_id = playlist_entries.id) "
              "AND EXISTS (SELECT 1 FROM items WHERE items.id = item_id AND enabled = 1) "
              "AND instr(?, ',' || item_id || ',') = 0");
    QSqlQuery identity(connection);
    identity.prepare("SELECT item_id, position FROM playlist_entries WHERE id = ? AND playlist_id = ?");
    QJsonArray ids, positions;
    for (int id : entries) {
        identity.bindValue(0, id);
        identity.bindValue(1, playlist);
        if (!identity.exec() || !identity.next()) return rollback();
        const QJsonArray location{id, identity.value(0).toInt(), identity.value(1).toInt()};
        identity.finish();
        if (restore && originalPositions[ids.size()].toArray() != location) return rollback();
        positions.append(location);
        q.bindValue(0, restore ? 0 : 1);
        q.bindValue(1, id);
        q.bindValue(2, playlist);
        q.bindValue(3, restore ? 1 : 0);
        q.bindValue(4, protectedIds);
        if (!q.exec() || q.numRowsAffected() != 1) return rollback();
        ids.append(id);
    }
    const QByteArray after = playlistRevision(playlist);
    if (after.isEmpty() || after == revision) return rollback();

    if (restore) {
        q.prepare("DELETE FROM settings WHERE key = ?");
        q.addBindValue(key);
    } else {
        const QJsonObject record{{"proposal", proposal}, {"before", QString::fromLatin1(revision.toHex())},
                                 {"after", QString::fromLatin1(after.toHex())}, {"entries", ids}, {"positions", positions}};
        q.prepare("INSERT INTO settings (key, value) VALUES (?, ?)");
        q.addBindValue(key);
        q.addBindValue(QString::fromUtf8(QJsonDocument(record).toJson(QJsonDocument::Compact)));
    }
    if (!q.exec() || !connection.commit()) return rollback();
    return true;
}
