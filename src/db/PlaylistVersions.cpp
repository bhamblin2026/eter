#include "Database.h"
#include "sched/ScheduleClock.h"
#include "i18n.h"

#include <QCryptographicHash>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QSqlDatabase>
#include <QSqlError>
#include <QSqlQuery>
#include <QUuid>

namespace {
constexpr int maxRows = 2048;
constexpr int maxPayload = 1024 * 1024;

QByteArray encodeRows(const QVector<PlaylistVersionRow> &rows)
{
    QJsonArray payload;
    for (const auto &row : rows)
        payload.append(QJsonArray{row.entry, row.item, row.fixed, row.group, row.overlay, row.duck,
            row.scheduled, row.parked, row.overlaid, row.linked, row.pending, row.groupName, row.note, row.transition, row.segue});
    return QJsonDocument(payload).toJson(QJsonDocument::Compact);
}

bool decodeRows(const QByteArray &bytes, QVector<PlaylistVersionRow> &rows)
{
    if (bytes.size() > maxPayload) return false;
    const auto json = QJsonDocument::fromJson(bytes);
    if (!json.isArray() || json.array().size() > maxRows) return false;
    QSet<int> ids;
    for (const auto &value : json.array()) {
        const auto a = value.toArray();
        if (a.size() != 14 && a.size() != 15) return false;
        PlaylistVersionRow row{a[0].toInt(), a[1].toInt(), a[2].toInt(-1), a[3].toInt(), a[4].toInteger(),
            a[5].toDouble(), a[6].toBool(), a[7].toBool(), a[8].toBool(), a[9].toBool(), a[10].toBool(),
            a[11].toString(), a[12].toString(), a[13].toString(), a.size() == 15 ? a[14].toString() : QString()};
        if (row.entry <= 0 || row.item <= 0 || row.fixed < -1 || row.fixed >= 3600 || ids.contains(row.entry)) return false;
        ids.insert(row.entry);
        rows << row;
    }
    return true;
}

QByteArray versionIntegrity(int playlist, const PlaylistVersion &v, const QByteArray &payload)
{
    const auto metadata = QJsonDocument(QJsonArray{playlist, v.id, v.parent, v.timestamp,
                                                  v.source, v.description, v.author}).toJson(QJsonDocument::Compact);
    QCryptographicHash hash(QCryptographicHash::Sha256);
    hash.addData(metadata);
    hash.addData(payload);
    return hash.result();
}

PlaylistVersion versionHeader(const QSqlQuery &q)
{
    PlaylistVersion row;
    row.id = q.value(0).toString();
    row.parent = q.value(1).toString();
    row.timestamp = q.value(2).toLongLong();
    row.source = q.value(3).toString();
    row.description = q.value(4).toString();
    row.author = q.value(5).toString();
    row.pinned = q.value(6).toBool();
    return row;
}
} // namespace

bool Database::initPlaylistHistory(QString *err)
{
    QSqlDatabase connection = QSqlDatabase::database();
    QSqlQuery q(connection);
    if (!connection.transaction()) {
        if (err) *err = connection.lastError().text();
        return false;
    }
    const bool ok =
        q.exec("CREATE TABLE IF NOT EXISTS playlist_versions_v1 ("
               "id TEXT PRIMARY KEY, playlist_id INTEGER NOT NULL REFERENCES playlists(id) ON DELETE CASCADE,"
               "parent_id TEXT, created_at INTEGER NOT NULL, source TEXT NOT NULL, description TEXT NOT NULL,"
               "operator TEXT NOT NULL, pinned INTEGER NOT NULL DEFAULT 0 CHECK(pinned IN (0,1)),"
               "snapshot BLOB NOT NULL, integrity BLOB NOT NULL) STRICT") &&
        q.exec("CREATE INDEX IF NOT EXISTS idx_playlist_versions_v1 ON playlist_versions_v1(playlist_id,created_at)") &&
        q.exec("CREATE TABLE IF NOT EXISTS as_played_context_v1 ("
               "log_id INTEGER PRIMARY KEY REFERENCES play_log(id) ON DELETE CASCADE,"
               "entry_id INTEGER NOT NULL,item_id INTEGER NOT NULL,playlist_id INTEGER NOT NULL,"
               "civil_date TEXT NOT NULL,civil_hour INTEGER NOT NULL,fixed_offset INTEGER,"
               "version_id TEXT,recovery_action TEXT) STRICT") &&
        q.exec("CREATE INDEX IF NOT EXISTS idx_as_played_context_v1 ON as_played_context_v1(playlist_id,entry_id,item_id)") &&
        q.exec("CREATE INDEX IF NOT EXISTS idx_as_played_entry_v1 ON as_played_context_v1(entry_id)") &&
        q.exec("CREATE TRIGGER IF NOT EXISTS as_played_context_insert_v1 AFTER INSERT ON play_log "
               "WHEN NEW.entry_id IS NOT NULL AND NEW.item_id IS NOT NULL BEGIN "
               "INSERT INTO as_played_context_v1(log_id,entry_id,item_id,playlist_id,civil_date,civil_hour,fixed_offset,version_id) "
               "SELECT NEW.id,e.id,NEW.item_id,e.playlist_id,p.air_date,p.hour,e.fixed_start_s,"
               "(SELECT id FROM playlist_versions_v1 WHERE playlist_id=p.id ORDER BY rowid DESC LIMIT 1) "
               "FROM playlist_entries e JOIN playlists p ON p.id=e.playlist_id WHERE e.id=NEW.entry_id; END") &&
        q.exec("CREATE TABLE IF NOT EXISTS playout_event_metrics_v1 ("
               "log_id INTEGER PRIMARY KEY REFERENCES play_log(id) ON DELETE CASCADE,"
               "scheduled_ms INTEGER,schedule_basis TEXT NOT NULL,source TEXT NOT NULL,"
               "rendered_ms INTEGER,encoder_enabled INTEGER,encoder_connected INTEGER) STRICT") &&
        q.exec("CREATE TABLE IF NOT EXISTS playlist_outcomes_v1 ("
               "playlist_id INTEGER NOT NULL,entry_id INTEGER NOT NULL,item_id INTEGER NOT NULL,"
               "civil_date TEXT NOT NULL,civil_hour INTEGER NOT NULL,fixed_offset INTEGER,"
               "kind TEXT NOT NULL CHECK(kind IN ('skipped','missed','replaced')),title TEXT NOT NULL,"
               "observed_at INTEGER NOT NULL,relationship TEXT NOT NULL DEFAULT '',"
               "PRIMARY KEY(playlist_id,entry_id,kind)) STRICT") &&
        q.exec("CREATE INDEX IF NOT EXISTS idx_as_played_civil_v1 ON as_played_context_v1(civil_date,civil_hour)") &&
        q.exec("CREATE INDEX IF NOT EXISTS idx_playlist_outcomes_civil_v1 ON playlist_outcomes_v1(civil_date,civil_hour)") &&
        q.exec("CREATE INDEX IF NOT EXISTS idx_playlist_outcomes_entry_v1 ON playlist_outcomes_v1(entry_id)") &&
        q.exec("CREATE TRIGGER IF NOT EXISTS queue_skipped_outcome_v1 AFTER UPDATE OF status ON playlist_entries "
               "WHEN NEW.status='skipped' AND OLD.status<>'skipped' BEGIN "
               "INSERT OR IGNORE INTO playlist_outcomes_v1(playlist_id,entry_id,item_id,civil_date,civil_hour,"
               "fixed_offset,kind,title,observed_at) "
               "SELECT p.id,NEW.id,NEW.item_id,p.air_date,p.hour,NEW.fixed_start_s,'skipped',i.title,unixepoch() "
               "FROM playlists p JOIN items i ON i.id=NEW.item_id WHERE p.id=NEW.playlist_id; END") &&
        q.exec("PRAGMA user_version = 33");
    if (ok && connection.commit()) return true;
    if (err) *err = q.lastError().text().isEmpty() ? connection.lastError().text() : q.lastError().text();
    connection.rollback();
    return false;
}

int Database::existingPlaylistForHour(int key)
{
    QSqlQuery q;
    q.prepare("SELECT id FROM playlists WHERE air_date=? AND hour=?");
    q.addBindValue(QDate::fromString(QString::number(key / 100), "yyyyMMdd").toString(Qt::ISODate));
    q.addBindValue(key % 100);
    return q.exec() && q.next() ? q.value(0).toInt() : 0;
}

QVector<PlaylistVersionRow> Database::playlistVersionRows(int playlist, bool *ok)
{
    if (ok) *ok = false;
    QSqlQuery q;
    q.prepare("SELECT e.id,e.item_id,COALESCE(e.fixed_start_s,-1),COALESCE(e.group_id,0),"
              "e.overlay_offset_ms,e.overlay_duck_db,e.source,e.parked,e.status,e.group_name,e.note,e.trans,"
              "(EXISTS(SELECT 1 FROM transitions t WHERE t.from_entry_id=e.id OR t.to_entry_id=e.id) "
              "OR EXISTS(SELECT 1 FROM ad_entries a WHERE a.entry_id=e.id)),"
              "COALESCE((SELECT json_array(t.from_entry_id,t.mix_out_ms,t.cue_in_ms,t.fade_out_ms,t.fade_in_ms,"
              "t.out_end_ms,t.vt_item_id,t.vt_offset_ms,t.vt_duck_db,t.fade_out_curve,t.start_level_db,t.out_gain_db,t.in_gain_db) "
              "FROM transitions t WHERE t.to_entry_id=e.id),'') "
              "FROM playlist_entries e WHERE e.playlist_id=? ORDER BY e.position,e.id LIMIT 2049");
    q.addBindValue(playlist);
    if (!q.exec()) return {};
    QVector<PlaylistVersionRow> rows;
    while (q.next()) {
        if (rows.size() == maxRows) return {};
        rows << PlaylistVersionRow{q.value(0).toInt(), q.value(1).toInt(), q.value(2).toInt(), q.value(3).toInt(),
            q.value(4).toLongLong(), q.value(5).toDouble(), q.value(6).toString() == QLatin1String("scheduler"),
            q.value(7).toBool(), !q.value(4).isNull(), q.value(12).toBool(), q.value(8).toString() == QLatin1String("pending"),
            q.value(9).toString(), q.value(10).toString(), q.value(11).toString(), q.value(13).toString()};
    }
    if (ok) *ok = !q.lastError().isValid();
    return rows;
}

QVector<PlaylistVersion> Database::playlistVersions(int playlist)
{
    QSqlQuery q;
    q.prepare("SELECT id,parent_id,created_at,source,description,operator,pinned FROM playlist_versions_v1 "
              "WHERE playlist_id=? ORDER BY rowid DESC LIMIT 70");
    q.addBindValue(playlist);
    QVector<PlaylistVersion> versions;
    if (q.exec())
        while (q.next()) versions << versionHeader(q);
    return versions;
}

PlaylistVersion Database::playlistVersion(int playlist, const QString &id)
{
    QSqlQuery q;
    q.prepare("SELECT id,parent_id,created_at,source,description,operator,pinned,snapshot,integrity "
              "FROM playlist_versions_v1 WHERE playlist_id=? AND id=?");
    q.addBindValue(playlist);
    q.addBindValue(id);
    if (!q.exec() || !q.next()) return {};
    auto result = versionHeader(q);
    const QByteArray payload = q.value(7).toByteArray();
    result.valid = versionIntegrity(playlist, result, payload) == q.value(8).toByteArray()
        && decodeRows(payload, result.rows);
    return result;
}

bool Database::recordPlaylistChange(int playlist, const QVector<PlaylistVersionRow> &before,
                                    const QVector<PlaylistVersionRow> &after, const QString &source,
                                    const QString &description, const QString &author, bool inTransaction)
{
    if (playlist <= 0 || before.size() > maxRows || after.size() > maxRows) return false;
    const auto oldPayload = encodeRows(before), newPayload = encodeRows(after);
    if (oldPayload == newPayload) return true;
    if (oldPayload.size() > maxPayload || newPayload.size() > maxPayload) return false;
    const int retain = std::clamp(setting("playlist_version_retention", "12").toInt(), 2, 64);
    QSqlDatabase connection = QSqlDatabase::database();
    if (!inTransaction && !connection.transaction()) return false;
    const auto fail = [&] { if (!inTransaction) connection.rollback(); return false; };
    QSqlQuery q(connection);
    q.prepare("SELECT id,snapshot FROM playlist_versions_v1 WHERE playlist_id=? ORDER BY rowid DESC LIMIT 1");
    q.addBindValue(playlist);
    if (!q.exec()) return fail();
    QString parent;
    bool hasBefore = false;
    if (q.next()) {
        parent = q.value(0).toString();
        hasBefore = q.value(1).toByteArray() == oldPayload && playlistVersion(playlist, parent).valid;
    }
    q.finish();
    const auto save = [&](const QByteArray &payload, const QString &kind, const QString &label) {
        PlaylistVersion v;
        v.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
        v.parent = parent;
        v.timestamp = QDateTime::currentSecsSinceEpoch();
        v.source = kind;
        v.description = label.left(200);
        v.author = author.isEmpty() ? QStringLiteral("") : author.left(100);
        q.prepare("INSERT INTO playlist_versions_v1 "
                  "(id,playlist_id,parent_id,created_at,source,description,operator,snapshot,integrity) VALUES (?,?,?,?,?,?,?,?,?)");
        q.addBindValue(v.id);
        q.addBindValue(playlist);
        q.addBindValue(parent.isEmpty() ? QVariant() : QVariant(parent));
        q.addBindValue(v.timestamp);
        q.addBindValue(v.source);
        q.addBindValue(v.description);
        q.addBindValue(v.author);
        q.addBindValue(payload);
        q.addBindValue(versionIntegrity(playlist, v, payload));
        parent = v.id;
        return q.exec();
    };
    if ((!hasBefore && !save(oldPayload, QStringLiteral("baseline"), TR("Módosítás előtti állapot")))
        || !save(newPayload, source, description)) return fail();
    q.prepare("DELETE FROM playlist_versions_v1 WHERE rowid IN "
              "(SELECT rowid FROM playlist_versions_v1 WHERE playlist_id=? AND pinned=0 ORDER BY rowid DESC LIMIT -1 OFFSET ?)");
    q.addBindValue(playlist);
    q.addBindValue(retain);
    if (!q.exec()) return fail();
    return inTransaction || connection.commit() || fail();
}

bool Database::pinPlaylistVersion(int playlist, const QString &id, bool pin)
{
    if (!playlistVersion(playlist, id).valid) return false;
    QSqlQuery q;
    q.prepare("UPDATE playlist_versions_v1 SET pinned=? WHERE playlist_id=? AND id=? "
              "AND (?=0 OR pinned=1 OR (SELECT COUNT(*) FROM playlist_versions_v1 WHERE playlist_id=? AND pinned=1)<6)");
    q.addBindValue(pin ? 1 : 0);
    q.addBindValue(playlist);
    q.addBindValue(id);
    q.addBindValue(pin ? 1 : 0);
    q.addBindValue(playlist);
    return q.exec() && q.numRowsAffected() == 1;
}

RepairResult Database::restorePlaylistVersion(int playlist, const QString &id, const QByteArray &revision,
                                             const QString &author)
{
    if (playlist <= 0 || revision.size() != 32 || QUuid(id).isNull()) return RepairResult::InvalidProposal;
    QSqlDatabase connection = QSqlDatabase::database();
    if (!connection.transaction()) return RepairResult::StorageFailure;
    const auto fail = [&](RepairResult error) { connection.rollback(); return error; };
    if (playlistRevision(playlist) != revision) return fail(RepairResult::Stale);
    if (!setting(QStringLiteral("playlist_repair_parking_v1/%1").arg(playlist)).isEmpty())
        return fail(RepairResult::ActiveRepair);
    QSqlQuery q(connection);
    q.prepare("SELECT air_date,hour FROM playlists WHERE id=?");
    q.addBindValue(playlist);
    if (!q.exec() || !q.next()) return fail(RepairResult::InvalidProposal);
    const auto now = eter::now();
    const auto slot = eter::timing::civilInstant(QDate::fromString(q.value(0).toString(), Qt::ISODate),
                                                QTime(q.value(1).toInt(), 0), now.timeZone());
    q.finish();
    if (!slot.isValid() || slot <= now) return fail(RepairResult::Ineligible);
    const auto target = playlistVersion(playlist, id);
    if (!target.valid) return fail(RepairResult::InvalidProposal);
    bool ok = false;
    const auto before = playlistVersionRows(playlist, &ok);
    if (!ok) return fail(RepairResult::StorageFailure);
    if (before == target.rows) return fail(RepairResult::AlreadyApplied);

    const QString protectedIds = QLatin1Char(',') + setting("schedule_protected_items") + QLatin1Char(',');
    const auto locked = [&](const PlaylistVersionRow &row) {
        return row.fixed >= 0 || row.group || row.overlaid || row.linked
            || protectedIds.contains(QStringLiteral(",%1,").arg(row.item));
    };
    QHash<int, PlaylistVersionRow> current, desired;
    QHash<int, int> originalSection;
    QVector<int> originalAnchors, desiredAnchors;
    for (const auto &row : before) {
        if (!row.pending) return fail(RepairResult::Ineligible);
        current.insert(row.entry, row);
        if (locked(row)) originalAnchors << row.entry;
        originalSection.insert(row.entry, originalAnchors.size());
    }
    for (const auto &row : target.rows) {
        if (!row.pending) return fail(RepairResult::Ineligible);
        desired.insert(row.entry, row);
        if (locked(row)) desiredAnchors << row.entry;
        if (current.contains(row.entry)) {
            const auto existing = current.value(row.entry);
            if (existing.item != row.item || originalSection.value(row.entry) != desiredAnchors.size()
                || ((locked(row) || locked(existing)) && row != existing)) return fail(RepairResult::Ineligible);
        } else if (locked(row)) {
            return fail(RepairResult::Ineligible);
        }
    }
    if (originalAnchors != desiredAnchors) return fail(RepairResult::Ineligible);
    for (int n = 0; n < before.size(); ++n) {
        if (!before[n].linked && !before[n].overlaid && !before[n].group) continue;
        const auto row = before[n];
        const auto found = std::find_if(target.rows.cbegin(), target.rows.cend(),
            [id = row.entry](const PlaylistVersionRow &candidate) { return candidate.entry == id; });
        if (found == target.rows.cend()) return fail(RepairResult::Ineligible);
        const auto offset = found - target.rows.cbegin();
        const int previous = n > 0 ? before[n - 1].entry : 0;
        const int next = n + 1 < before.size() ? before[n + 1].entry : 0;
        if (previous != (offset ? target.rows[offset - 1].entry : 0)
            || next != (offset + 1 < target.rows.size() ? target.rows[offset + 1].entry : 0))
            return fail(RepairResult::Ineligible);
    }

    QSqlQuery played(connection);
    played.prepare("SELECT 1 FROM as_played_context_v1 WHERE playlist_id=? AND entry_id=? AND item_id=? "
                   "UNION ALL SELECT 1 FROM play_log WHERE entry_id=? AND item_id=? LIMIT 1");
    const auto hasAired = [&](const PlaylistVersionRow &row) {
        played.bindValue(0, playlist);
        played.bindValue(1, row.entry);
        played.bindValue(2, row.item);
        played.bindValue(3, row.entry);
        played.bindValue(4, row.item);
        const bool found = !played.exec() || played.next();
        played.finish();
        return found;
    };
    q.prepare("DELETE FROM playlist_entries WHERE playlist_id=? AND id=? AND status='pending'");
    for (const auto &row : before) {
        if (desired.contains(row.entry)) continue;
        if (locked(row) || hasAired(row)) return fail(RepairResult::Ineligible);
        q.bindValue(0, playlist);
        q.bindValue(1, row.entry);
        if (!q.exec() || q.numRowsAffected() != 1) return fail(RepairResult::StorageFailure);
    }
    q.prepare("UPDATE playlist_entries SET position=-id WHERE playlist_id=? AND status='pending' AND position>0");
    q.addBindValue(playlist);
    if (!q.exec()) return fail(RepairResult::StorageFailure);
    q.prepare("UPDATE playlist_entries SET position=?,parked=?,note=?,trans=?,source=? "
              "WHERE playlist_id=? AND id=? AND status='pending'");
    int position = 0;
    for (const auto &row : target.rows) {
        if (hasAired(row)) return fail(RepairResult::Ineligible);
        int entry = row.entry;
        if (!current.contains(entry) || row != current.value(entry)) {
            const auto recording = item(row.item);
            const QFileInfo media(recording.path);
            if (!recording.id || !recording.enabled || recording.durationMs <= 0
                || recording.path.contains(QLatin1String("://")) || !media.isReadable() || !media.isFile())
                return fail(RepairResult::Ineligible);
        }
        const QString source = row.scheduled ? QStringLiteral("scheduler") : QStringLiteral("manual");
        if (!current.contains(entry)) {
            // Insert at the final ordinal. Existing rows occupy negative temporary positions.
            QSqlQuery added(connection);
            added.prepare("INSERT INTO playlist_entries(id,playlist_id,position,item_id,source,parked,note,trans) "
                          "VALUES (MAX(COALESCE((SELECT MAX(id) FROM playlist_entries),0),"
                          "COALESCE((SELECT MAX(entry_id) FROM as_played_context_v1),0),"
                          "COALESCE((SELECT MAX(entry_id) FROM playlist_outcomes_v1),0))+1,?,?,?,?,?,?,?)");
            added.addBindValue(playlist);
            added.addBindValue(++position);
            added.addBindValue(row.item);
            added.addBindValue(source);
            added.addBindValue(row.parked ? 1 : 0);
            added.addBindValue(row.note.isNull() ? QStringLiteral("") : row.note);
            added.addBindValue(row.transition.isNull() ? QStringLiteral("") : row.transition);
            if (!added.exec()) return fail(RepairResult::StorageFailure);
            continue;
        }
        q.bindValue(0, ++position);
        q.bindValue(1, row.parked ? 1 : 0);
        q.bindValue(2, row.note.isNull() ? QStringLiteral("") : row.note);
        q.bindValue(3, row.transition.isNull() ? QStringLiteral("") : row.transition);
        q.bindValue(4, source);
        q.bindValue(5, playlist);
        q.bindValue(6, entry);
        if (!q.exec() || q.numRowsAffected() != 1) return fail(RepairResult::StorageFailure);
    }
    const auto after = playlistVersionRows(playlist, &ok);
    if (!ok || after.size() != target.rows.size()) return fail(RepairResult::StorageFailure);
    for (int i = 0; i < after.size(); ++i) {
        auto actual = after[i];
        if (!current.contains(target.rows[i].entry)) actual.entry = target.rows[i].entry;
        if (actual != target.rows[i]) return fail(RepairResult::StorageFailure);
    }
    if (!recordPlaylistChange(playlist, before, after, QStringLiteral("version-restore"),
                                  TR("Lejátszási lista visszaállítása: %1").arg(id), author, true)
        || !connection.commit()) return fail(RepairResult::StorageFailure);
    ++playlistMutationSequence_;
    return RepairResult::Applied;
}

QVector<AsPlayedEvidence> Database::reconciliationEvidence(int playlist)
{
    QSqlQuery q;
    q.prepare("WITH observed AS ("
              "SELECT c.entry_id,c.item_id,c.playlist_id,COALESCE(c.fixed_offset,-1) fixed_offset,"
              "l.end_reason,l.started_at,l.ended_at,c.version_id,l.mode,1 durable,m.rendered_ms "
              "FROM as_played_context_v1 c JOIN play_log l ON l.id=c.log_id JOIN playlists p ON p.id=c.playlist_id "
              "AND p.air_date=c.civil_date AND p.hour=c.civil_hour LEFT JOIN playout_event_metrics_v1 m ON m.log_id=l.id WHERE c.playlist_id=? "
              "UNION ALL SELECT e.id,l.item_id,e.playlist_id,COALESCE(e.fixed_start_s,-1),"
              "l.end_reason,l.started_at,l.ended_at,NULL,l.mode,0,NULL "
              "FROM play_log l JOIN playlist_entries e ON e.id=l.entry_id WHERE e.playlist_id=? "
              "AND NOT EXISTS(SELECT 1 FROM as_played_context_v1 c WHERE c.log_id=l.id)) "
              "SELECT entry_id,item_id,playlist_id,fixed_offset,"
              "SUM(CASE WHEN end_reason='finished' AND ended_at IS NOT NULL AND COALESCE(rendered_ms,1)>0 THEN 1 ELSE 0 END),"
              "SUM(CASE WHEN ended_at IS NOT NULL AND (COALESCE(end_reason,'')<>'finished' OR rendered_ms=0) THEN 1 ELSE 0 END),"
              "SUM(CASE WHEN ended_at IS NULL THEN 1 ELSE 0 END),"
              "MIN(started_at),MAX(COALESCE(ended_at,0)),SUM(MAX(0,COALESCE(ended_at,started_at)-started_at)),"
              "MAX(version_id),GROUP_CONCAT(DISTINCT mode),MIN(durable) FROM observed "
              "GROUP BY entry_id,item_id,playlist_id,fixed_offset ORDER BY MIN(started_at),entry_id LIMIT 2049");
    q.addBindValue(playlist);
    q.addBindValue(playlist);
    QVector<AsPlayedEvidence> result;
    if (q.exec())
        while (q.next())
            result << AsPlayedEvidence{q.value(0).toInt(), q.value(1).toInt(), q.value(2).toInt(), q.value(3).toInt(),
                q.value(4).toInt(), q.value(5).toInt(), q.value(6).toInt(), q.value(7).toLongLong(),
                q.value(8).toLongLong(), q.value(9).toInt(), q.value(10).toString(), q.value(11).toString(), q.value(12).toBool()};
    return result;
}

void Database::linkAsPlayedRecovery(int log, const QString &relationship)
{
    if (log <= 0 || relationship.isEmpty()) return;
    QSqlQuery q;
    q.prepare("UPDATE as_played_context_v1 SET recovery_action=? WHERE log_id=? AND recovery_action IS NULL");
    q.addBindValue(relationship.left(128));
    q.addBindValue(log);
    q.exec();
}

RepairResult Database::reconcileCompletedEntries(int playlist, const QVector<int> &entries,
                                                 const QByteArray &revision, const QString &author)
{
    if (playlist <= 0 || revision.size() != 32 || entries.isEmpty() || entries.size() > 128)
        return RepairResult::InvalidProposal;
    const QSet<int> wanted(entries.cbegin(), entries.cend());
    if (wanted.size() != entries.size()) return RepairResult::InvalidProposal;
    QSqlDatabase connection = QSqlDatabase::database();
    if (!connection.transaction()) return RepairResult::StorageFailure;
    const auto fail = [&](RepairResult error) { connection.rollback(); return error; };
    if (playlistRevision(playlist) != revision) return fail(RepairResult::Stale);
    bool ok = false;
    const auto before = playlistVersionRows(playlist, &ok);
    if (!ok) return fail(RepairResult::StorageFailure);
    const auto history = reconciliationEvidence(playlist);
    if (history.size() > maxRows) return fail(RepairResult::Ineligible);

    QSqlQuery q(connection);
    q.prepare("UPDATE playlist_entries SET status='played' WHERE playlist_id=? AND id=? AND status='pending' "
              "AND parked=0 AND item_id=? AND COALESCE(fixed_start_s,-1)=?");
    const auto action = QStringLiteral("reconcile:%1").arg(QUuid::createUuid().toString(QUuid::WithoutBraces));
    int updated = 0;
    for (const auto &row : before) {
        if (!wanted.contains(row.entry)) continue;
        const AsPlayedEvidence *observation = nullptr;
        for (const auto &evidence : history) {
            if (evidence.entry != row.entry) continue;
            if (evidence.item != row.item || evidence.fixedOffset != row.fixed || observation)
                return fail(RepairResult::Ineligible);
            observation = &evidence;
        }
        if (!row.pending || row.parked || !observation || !observation->durable || observation->finished != 1
            || observation->interrupted || observation->open) return fail(RepairResult::Ineligible);
        q.bindValue(0, playlist);
        q.bindValue(1, row.entry);
        q.bindValue(2, row.item);
        q.bindValue(3, row.fixed);
        if (!q.exec() || q.numRowsAffected() != 1) return fail(RepairResult::StorageFailure);
        ++updated;
        QSqlQuery journal(connection);
        journal.prepare("UPDATE as_played_context_v1 SET recovery_action=COALESCE(recovery_action,?) "
                        "WHERE playlist_id=? AND entry_id=? AND item_id=? AND COALESCE(fixed_offset,-1)=?");
        journal.addBindValue(action);
        journal.addBindValue(playlist);
        journal.addBindValue(row.entry);
        journal.addBindValue(row.item);
        journal.addBindValue(row.fixed);
        if (!journal.exec() || journal.numRowsAffected() != 1) return fail(RepairResult::StorageFailure);
    }
    if (updated != entries.size()) return fail(RepairResult::Stale);
    const auto after = playlistVersionRows(playlist, &ok);
    if (!ok || !recordPlaylistChange(playlist, before, after, QStringLiteral("reconciliation"),
             TR("Befejezett lejátszások egyeztetése (%1)").arg(updated), author, true)
        || !connection.commit()) return fail(RepairResult::StorageFailure);
    ++playlistMutationSequence_;
    return RepairResult::Applied;
}
