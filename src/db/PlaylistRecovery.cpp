#include "Database.h"
#include "i18n.h"

#include <QCryptographicHash>
#include <QDataStream>
#include <QFileInfo>
#include <QIODevice>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSqlDatabase>
#include <QSqlQuery>
#include <QUuid>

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
              "p.air_date, p.hour, i.title, i.artist, i.fade_out_ms, i.intro_ms, i.mix_in_ms, i.volume_env, "
              "t.from_entry_id,t.mix_out_ms,t.cue_in_ms,t.fade_out_ms,t.fade_in_ms,t.vt_item_id,"
              "t.vt_offset_ms,t.vt_duck_db,t.out_end_ms,t.fade_out_curve,t.start_level_db,t.out_gain_db,t.in_gain_db "
              "FROM playlist_entries e JOIN playlists p ON p.id = e.playlist_id "
              "JOIN items i ON i.id = e.item_id LEFT JOIN transitions t ON t.to_entry_id=e.id "
              "WHERE e.playlist_id = ? ORDER BY e.position, e.id LIMIT 2049");
    q.addBindValue(playlist);
    if (!q.exec()) return {};
    QCryptographicHash digest(QCryptographicHash::Sha256);
    int count = 0;
    while (q.next()) {
        if (++count > 2048) return {};
        QByteArray bytes;
        QDataStream stream(&bytes, QIODevice::WriteOnly);
        stream.setVersion(QDataStream::Qt_6_0);
        for (int col = 0; col < 36; ++col) stream << q.value(col);
        // Retain the existing revision for rows without custom transitions.
        if (!q.value(30).isNull())
            for (int col = 36; col < 43; ++col) stream << q.value(col);
        digest.addData(bytes);
    }
    if (count) return digest.result();
    q.finish();
    q.prepare("SELECT 1 FROM playlists WHERE id=?");
    q.addBindValue(playlist);
    if (!q.exec() || !q.next()) return {};
    digest.addData(QByteArrayLiteral("empty-playlist"));
    return digest.result();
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
    bool versionOk = false;
    const auto versionBefore = playlistVersionRows(playlist, &versionOk);
    if (!versionOk) return rollback();

    const QJsonArray originalPositions = current.value("positions").toArray();
    if (restore) {
        if (current.value("version").toInt() == 2 || parkingRepairEntries(playlist) != entries || originalPositions.size() != entries.size()) return rollback();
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
    const auto versionAfter = playlistVersionRows(playlist, &versionOk);
    if (!versionOk || !recordPlaylistChange(playlist, versionBefore, versionAfter,
            restore ? QStringLiteral("parking-restore") : QStringLiteral("parking"),
            restore ? TR("Parkolt elemek visszaállítása") : TR("Felvételek parkolása"), {}, true)) return rollback();
    if (!q.exec() || !connection.commit()) return rollback();
    ++playlistMutationSequence_;
    return true;
}

namespace {

QString repairHistoryKey(const QString &id)
{
    return QStringLiteral("playlist_repair_history_v2/%1").arg(id);
}

QJsonObject jsonRecord(Database &db, const QString &key)
{
    return QJsonDocument::fromJson(db.setting(key).toUtf8()).object();
}

bool writeRepairRecord(QSqlDatabase &connection, const QString &key, const QJsonObject &record)
{
    QSqlQuery q(connection);
    q.prepare("INSERT INTO settings (key,value) VALUES (?,?) ON CONFLICT(key) DO UPDATE SET value=excluded.value");
    q.addBindValue(key);
    q.addBindValue(QString::fromUtf8(QJsonDocument(record).toJson(QJsonDocument::Compact)));
    return q.exec() && q.numRowsAffected() == 1;
}

QJsonArray repairPosition(QSqlDatabase &connection, int playlist, int id)
{
    QSqlQuery q(connection);
    q.prepare("SELECT item_id, position FROM playlist_entries WHERE playlist_id = ? AND id = ?");
    q.addBindValue(playlist);
    q.addBindValue(id);
    if (!q.exec() || !q.next()) return {};
    return {id, q.value(0).toInt(), q.value(1).toInt()};
}

bool shiftRepairPositions(QSqlDatabase &connection, int playlist, int from, int shift, int except = 0)
{
    QSqlQuery q(connection);
    q.prepare("UPDATE playlist_entries SET position = -position "
              "WHERE playlist_id = ? AND position >= ? AND id <> ?");
    q.addBindValue(playlist);
    q.addBindValue(from);
    q.addBindValue(except);
    if (!q.exec()) return false;
    q.prepare("UPDATE playlist_entries SET position = ? - position "
              "WHERE playlist_id = ? AND position <= ? AND id <> ?");
    q.addBindValue(shift);
    q.addBindValue(playlist);
    q.addBindValue(-from);
    q.addBindValue(except);
    return q.exec();
}

bool parkRepairEntry(QSqlDatabase &connection, int playlist, int id, const QString &protectedIds, bool restore)
{
    QSqlQuery q(connection);
    q.prepare("UPDATE playlist_entries SET parked = ? WHERE id = ? AND playlist_id = ? AND parked = ? "
              "AND status = 'pending' AND source = 'scheduler' AND fixed_start_s IS NULL "
              "AND group_id IS NULL AND overlay_offset_ms IS NULL AND COALESCE(note,'') = '' "
              "AND NOT EXISTS (SELECT 1 FROM ad_entries WHERE entry_id = playlist_entries.id) "
              "AND NOT EXISTS (SELECT 1 FROM transitions WHERE from_entry_id = playlist_entries.id "
              "OR to_entry_id = playlist_entries.id) "
              "AND EXISTS (SELECT 1 FROM items WHERE items.id = item_id AND enabled = 1) "
              "AND instr(?, ',' || item_id || ',') = 0");
    q.addBindValue(restore ? 0 : 1);
    q.addBindValue(id);
    q.addBindValue(playlist);
    q.addBindValue(restore ? 1 : 0);
    q.addBindValue(protectedIds);
    return q.exec() && q.numRowsAffected() == 1;
}

} // namespace

RepairResult Database::applyPlaylistRepair(const PlaylistRepair &repair)
{
    const QUuid id(repair.id);
    if (id.isNull() || id.toString(QUuid::WithoutBraces) != repair.id || repair.revision.size() != 32
        || repair.playlist <= 0 || repair.windows.isEmpty() || repair.windows.size() > 32
        || repair.daypart < 0 || repair.daypart >= 5) return RepairResult::InvalidProposal;

    QSet<int> proposedItems, proposedParks, anchors;
    for (const auto &window : repair.windows) {
        if (window.beforeEntry < 0 || anchors.contains(window.beforeEntry)
            || (window.add.isEmpty() && window.park.isEmpty())) return RepairResult::InvalidProposal;
        anchors.insert(window.beforeEntry);
        for (const int entry : window.park) {
            if (entry <= 0 || proposedParks.contains(entry)) return RepairResult::InvalidProposal;
            proposedParks.insert(entry);
        }
        for (const auto &item : window.add) {
            if (item.item <= 0 || item.duration <= 0 || proposedItems.contains(item.item))
                return RepairResult::InvalidProposal;
            proposedItems.insert(item.item);
        }
    }
    if (proposedItems.size() + proposedParks.size() > 96) return RepairResult::InvalidProposal;
    for (int anchor : anchors)
        if (proposedParks.contains(anchor)) return RepairResult::InvalidProposal;

    QSqlDatabase connection = QSqlDatabase::database();
    if (!connection.transaction()) return RepairResult::StorageFailure;
    const auto fail = [&](RepairResult result) { connection.rollback(); return result; };
    const QString history = repairHistoryKey(repair.id);
    const QString active = parkingKey(repair.playlist);
    if (!setting(history).isEmpty()) return fail(RepairResult::AlreadyApplied);
    if (!setting(active).isEmpty()) return fail(RepairResult::ActiveRepair);
    if (playlistRevision(repair.playlist) != repair.revision) return fail(RepairResult::Stale);
    bool versionOk = false;
    const auto versionBefore = playlistVersionRows(repair.playlist, &versionOk);
    if (!versionOk) return fail(RepairResult::StorageFailure);

    const QString protectedIds = QLatin1Char(',') + setting("schedule_protected_items") + QLatin1Char(',');
    const auto protectedItem = [&](int itemId) {
        return protectedIds.contains(QStringLiteral(",%1,").arg(itemId));
    };
    QSqlQuery anchor(connection);
    anchor.prepare("SELECT position FROM playlist_entries WHERE id = ? AND playlist_id = ? AND status = 'pending' "
                   "AND parked = 0 AND fixed_start_s IS NOT NULL AND overlay_offset_ms IS NULL");
    QSqlQuery lowerBound(connection);
    lowerBound.prepare("SELECT COALESCE(MAX(position),0) FROM playlist_entries "
                       "WHERE playlist_id = ? AND (status <> 'pending' OR fixed_start_s IS NOT NULL)");
    QSqlQuery boundary(connection);
    boundary.prepare("SELECT COALESCE(MAX(position),0) FROM playlist_entries WHERE playlist_id = ? "
                     "AND position < ? AND (fixed_start_s IS NOT NULL OR status <> 'pending')");
    QSqlQuery committed(connection);
    committed.prepare("SELECT 1 FROM playlist_entries WHERE playlist_id = ? AND position >= ? AND status = 'playing' LIMIT 1");
    QSqlQuery slot(connection);
    slot.prepare("UPDATE playlist_entries SET position = -position WHERE id = ? AND position > 0");
    QSqlQuery place(connection);
    place.prepare("UPDATE playlist_entries SET position = ? WHERE id = ? AND position < 0");

    QJsonArray parkedIds;
    QVector<int> created;
    int previousAnchor = 0;
    for (const auto &window : repair.windows) {
        int at = 0;
        if (window.beforeEntry) {
            anchor.bindValue(0, window.beforeEntry);
            anchor.bindValue(1, repair.playlist);
            if (!anchor.exec() || !anchor.next()) return fail(RepairResult::Ineligible);
            at = anchor.value(0).toInt();
            anchor.finish();
            if (at <= previousAnchor) return fail(RepairResult::InvalidProposal);
            boundary.bindValue(0, repair.playlist);
            boundary.bindValue(1, at);
            if (!boundary.exec() || !boundary.next()) return fail(RepairResult::StorageFailure);
            previousAnchor = boundary.value(0).toInt();
            boundary.finish();
        } else {
            if (&window != &repair.windows.last()) return fail(RepairResult::InvalidProposal);
            lowerBound.bindValue(0, repair.playlist);
            if (!lowerBound.exec() || !lowerBound.next()) return fail(RepairResult::StorageFailure);
            previousAnchor = lowerBound.value(0).toInt();
            lowerBound.finish();
        }
        // A fixed anchor can move numerically as new entries are inserted. Its identity and order are preserved.
        for (int entry : window.park) {
            const auto location = repairPosition(connection, repair.playlist, entry);
            if (location.size() != 3 || location[2].toInt() <= previousAnchor || (at && location[2].toInt() >= at)
                || !parkRepairEntry(connection, repair.playlist, entry, protectedIds, false))
                return fail(RepairResult::Ineligible);
            if (!window.add.isEmpty() && !recordBroadcastOutcome(entry, QStringLiteral("replaced"), repair.id))
                return fail(RepairResult::StorageFailure);
            parkedIds.append(entry);
        }

        if (at && !window.add.isEmpty()) {
            committed.bindValue(0, repair.playlist);
            committed.bindValue(1, at);
            if (!committed.exec()) return fail(RepairResult::StorageFailure);
            if (committed.next()) return fail(RepairResult::Ineligible);
            committed.finish();
        }
        for (const auto &addition : window.add) {
            const Item item = this->item(addition.item);
            const QFileInfo file(item.path);
            if (!item.enabled || !item.trans.isAuto() || !item.inCategory(repair.category) || item.airMs() != addition.duration
                || item.lastPlayedAt != addition.lastPlayed || protectedItem(item.id)
                || (item.dayparts && !(item.dayparts & (1 << repair.daypart))) || item.path != addition.path
                || item.path.contains(QLatin1String("://")) || !file.isFile() || !file.isReadable()
                || file.size() != addition.size || file.lastModified().toMSecsSinceEpoch() != addition.modified)
                return fail(RepairResult::Ineligible);
            const Entry added = addEntry(repair.playlist, addition.item, QStringLiteral("scheduler"));
            if (!added.id) return fail(RepairResult::StorageFailure);
            if (at) {
                slot.bindValue(0, added.id);
                if (!slot.exec() || slot.numRowsAffected() != 1
                    || !shiftRepairPositions(connection, repair.playlist, at, 1, added.id))
                    return fail(RepairResult::StorageFailure);
                place.bindValue(0, at++);
                place.bindValue(1, added.id);
                if (!place.exec() || place.numRowsAffected() != 1) return fail(RepairResult::StorageFailure);
            }
            created << added.id;
        }
        if (at) previousAnchor = at;
    }

    QJsonArray parkedLocations, addedLocations;
    for (const auto &parked : parkedIds) {
        const auto location = repairPosition(connection, repair.playlist, parked.toInt());
        if (location.size() != 3) return fail(RepairResult::StorageFailure);
        parkedLocations.append(location);
    }
    for (int entry : created) {
        const auto location = repairPosition(connection, repair.playlist, entry);
        if (location.size() != 3) return fail(RepairResult::StorageFailure);
        addedLocations.append(location);
    }
    const QByteArray after = playlistRevision(repair.playlist);
    if (after.isEmpty() || after == repair.revision) return fail(RepairResult::StorageFailure);
    const QJsonObject record{{"version", 2}, {"proposal", repair.id}, {"playlist", repair.playlist},
        {"before", QString::fromLatin1(repair.revision.toHex())}, {"after", QString::fromLatin1(after.toHex())},
        {"entries", parkedIds}, {"positions", parkedLocations}, {"created", addedLocations},
        {"category", repair.category}, {"operator", repair.author}, {"appliedAt", QDateTime::currentSecsSinceEpoch()}};
    const auto versionAfter = playlistVersionRows(repair.playlist, &versionOk);
    if (!versionOk || !recordPlaylistChange(repair.playlist, versionBefore, versionAfter, QStringLiteral("repair"),
            TR("Playlist-javítás: %1").arg(repair.id), repair.author, true)
        || !writeRepairRecord(connection, history, record) || !writeRepairRecord(connection, active, record)
        || !connection.commit()) return fail(RepairResult::StorageFailure);
    ++playlistMutationSequence_;
    return RepairResult::Applied;
}

QVector<int> Database::repairAddedEntries(int playlist)
{
    QVector<int> ids;
    const auto created = jsonRecord(*this, parkingKey(playlist)).value("created").toArray();
    for (const auto &row : created)
        if (const int id = row.toArray().at(0).toInt(); id > 0) ids << id;
    return ids;
}

RepairResult Database::restorePlaylistRepair(int playlist, const QByteArray &revision, const QString &author)
{
    if (playlist <= 0 || revision.size() != 32) return RepairResult::InvalidProposal;
    QSqlDatabase connection = QSqlDatabase::database();
    if (!connection.transaction()) return RepairResult::StorageFailure;
    const auto fail = [&](RepairResult result) { connection.rollback(); return result; };
    if (playlistRevision(playlist) != revision) return fail(RepairResult::Stale);
    bool versionOk = false;
    const auto versionBefore = playlistVersionRows(playlist, &versionOk);
    if (!versionOk) return fail(RepairResult::StorageFailure);
    const QString active = parkingKey(playlist);
    auto record = jsonRecord(*this, active);
    if (record.value("version").toInt() != 2) return fail(RepairResult::InvalidProposal);

    const QJsonArray created = record.value("created").toArray(), parked = record.value("positions").toArray();
    if (created.size() + parked.size() == 0 || created.size() + parked.size() > 96)
        return fail(RepairResult::InvalidProposal);
    for (const auto &row : parked) {
        const auto location = row.toArray();
        if (location.size() != 3 || repairPosition(connection, playlist, location[0].toInt()) != location)
            return fail(RepairResult::Stale);
    }

    QVector<QPair<int, int>> removals;
    for (const auto &row : created) {
        const auto location = row.toArray();
        if (location.size() != 3 || repairPosition(connection, playlist, location[0].toInt()) != location)
            return fail(RepairResult::Stale);
        removals.append({location[2].toInt(), location[0].toInt()});
    }
    std::sort(removals.begin(), removals.end(), std::greater<>());
    QSqlQuery q(connection);
    q.prepare("DELETE FROM playlist_entries WHERE id = ? AND playlist_id = ? AND status = 'pending' AND parked = 0 "
              "AND fixed_start_s IS NULL AND group_id IS NULL AND overlay_offset_ms IS NULL AND source = 'scheduler' "
              "AND COALESCE(note,'') = '' AND COALESCE(trans,'') = '' "
              "AND NOT EXISTS (SELECT 1 FROM transitions WHERE from_entry_id = playlist_entries.id "
              "OR to_entry_id = playlist_entries.id) "
              "AND NOT EXISTS (SELECT 1 FROM ad_entries WHERE entry_id = playlist_entries.id)");
    for (const auto &[position, id] : removals) {
        q.bindValue(0, id);
        q.bindValue(1, playlist);
        if (!q.exec() || q.numRowsAffected() != 1) return fail(RepairResult::Ineligible);
        if (!shiftRepairPositions(connection, playlist, position + 1, -1)) return fail(RepairResult::StorageFailure);
    }
    const QString protectedIds = QLatin1Char(',') + setting("schedule_protected_items") + QLatin1Char(',');
    for (const auto &row : parked)
        if (!parkRepairEntry(connection, playlist, row.toArray().at(0).toInt(), protectedIds, true))
            return fail(RepairResult::Ineligible);
    const QByteArray after = playlistRevision(playlist);
    if (after.isEmpty() || after == revision) return fail(RepairResult::StorageFailure);
    record.insert("restoredAt", QDateTime::currentSecsSinceEpoch());
    record.insert("restoredRevision", QString::fromLatin1(after.toHex()));
    q.prepare("DELETE FROM settings WHERE key = ?");
    q.addBindValue(active);
    const auto versionAfter = playlistVersionRows(playlist, &versionOk);
    if (!versionOk || !recordPlaylistChange(playlist, versionBefore, versionAfter, QStringLiteral("repair-restore"),
            TR("Javítás visszaállítása: %1").arg(record.value("proposal").toString()), author, true))
        return fail(RepairResult::StorageFailure);
    if (!writeRepairRecord(connection, repairHistoryKey(record.value("proposal").toString()), record)
        || !q.exec() || q.numRowsAffected() != 1 || !connection.commit())
        return fail(RepairResult::StorageFailure);
    ++playlistMutationSequence_;
    return RepairResult::Applied;
}

Database::InterruptedQueue Database::assessInterruptedQueue()
{
    InterruptedQueue result;
    QSqlQuery q;
    if (!q.exec("SELECT DISTINCT e.id,e.item_id,e.playlist_id,e.position,"
                "CAST(REPLACE(p.air_date,'-','') AS INTEGER)*100+p.hour "
                "FROM play_log l JOIN playlist_entries e ON e.id=l.entry_id "
                "JOIN playlists p ON p.id=e.playlist_id "
                "WHERE l.ended_at IS NULL AND e.status='playing' LIMIT 2")) {
        result.ambiguous = true;
        return result;
    }
    if (!q.next()) return result;
    const int position = q.value(3).toInt();
    result.activeItem = q.value(1).toInt();
    result.playlist = q.value(2).toInt();
    result.hourKey = q.value(4).toInt();
    if (q.next()) { result.ambiguous = true; return result; }
    q.prepare("SELECT id,position,fixed_start_s,overlay_offset_ms,group_id "
              "FROM playlist_entries WHERE playlist_id=? AND status='pending' AND parked=0 "
              "ORDER BY position LIMIT 1");
    q.addBindValue(result.playlist);
    if (!q.exec()) {
        result.ambiguous = true;
    } else if (q.next()) {
        if (q.value(1).toInt() <= position || !q.value(2).isNull() || !q.value(3).isNull() || !q.value(4).isNull())
            result.ambiguous = true;
        else
            result.nextEntry = q.value(0).toInt();
    }
    return result;
}

void Database::appendRecoveryIncident(QJsonObject incident)
{
    const QString key = QStringLiteral("playout_recovery_journal_v1");
    auto journal = QJsonDocument::fromJson(setting(key).toUtf8()).array();
    while (journal.size() >= 48) journal.removeFirst();
    journal.append(std::move(incident));
    setSetting(key, QString::fromUtf8(QJsonDocument(journal).toJson(QJsonDocument::Compact)));
}
