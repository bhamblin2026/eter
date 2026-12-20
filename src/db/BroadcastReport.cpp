#include "Database.h"

#include <QSqlDatabase>
#include <QSqlQuery>

void Database::setLocalPlayMetrics(int log, qint64 scheduled, const QString &basis, const QString &source,
                                   int encoderEnabled, int encoderConnected)
{
    if (log <= 0) return;
    QSqlQuery q;
    q.prepare("INSERT OR IGNORE INTO playout_event_metrics_v1 "
              "(log_id,scheduled_ms,schedule_basis,source,encoder_enabled,encoder_connected) VALUES (?,?,?,?,?,?)");
    q.addBindValue(log);
    q.addBindValue(scheduled > 0 ? QVariant(scheduled) : QVariant());
    q.addBindValue(basis);
    q.addBindValue(source);
    q.addBindValue(encoderEnabled >= 0 ? QVariant(encoderEnabled) : QVariant());
    q.addBindValue(encoderConnected >= 0 ? QVariant(encoderConnected) : QVariant());
    if (!q.exec() && playlistMutation_) playlistMutation_->failed_ = true;
}

void Database::finishLocalPlay(int log, const QString &reason, qint64 localDurationMs)
{
    if (log <= 0) return;
    QSqlDatabase connection = QSqlDatabase::database();
    const bool nested = hasPlaylistMutation();
    if (!nested && !connection.transaction()) return;
    QSqlQuery q(connection);
    q.prepare("UPDATE play_log SET ended_at=unixepoch(),end_reason=? WHERE id=? AND ended_at IS NULL");
    q.addBindValue(reason);
    q.addBindValue(log);
    bool ok = q.exec();
    if (ok && q.numRowsAffected() == 1 && localDurationMs >= 0) {
        q.prepare("UPDATE playout_event_metrics_v1 SET rendered_ms=? WHERE log_id=?");
        q.addBindValue(localDurationMs);
        q.addBindValue(log);
        ok = q.exec();
    }
    if (nested) {
        if (!ok) playlistMutation_->failed_ = true;
    } else if (!ok || !connection.commit()) {
        connection.rollback();
    }
}

bool Database::recordBroadcastOutcome(int entry, const QString &kind, const QString &relationship)
{
    QSqlQuery q;
    q.prepare("INSERT OR IGNORE INTO playlist_outcomes_v1(playlist_id,entry_id,item_id,civil_date,civil_hour,"
              "fixed_offset,kind,title,observed_at,relationship) "
              "SELECT p.id,e.id,e.item_id,p.air_date,p.hour,e.fixed_start_s,?,i.title,unixepoch(),? "
              "FROM playlist_entries e JOIN playlists p ON p.id=e.playlist_id JOIN items i ON i.id=e.item_id WHERE e.id=?");
    q.addBindValue(kind);
    q.addBindValue(relationship.isNull() ? QStringLiteral("") : relationship);
    q.addBindValue(entry);
    const bool ok = q.exec();
    if (!ok && playlistMutation_) playlistMutation_->failed_ = true;
    return ok;
}

QVector<BroadcastReportRow> Database::broadcastReport(int playlist, const QDateTime &hour)
{
    using namespace eter;
    QVector<BroadcastReportRow> out;
    if (!hour.isValid()) return out;
    const QString date = hour.date().toString(Qt::ISODate);
    const int civilHour = hour.time().hour();
    QSqlQuery q;
    q.prepare("SELECT l.id,c.entry_id,c.item_id,l.title,l.started_at,l.ended_at,l.end_reason,l.mode,"
              "c.fixed_offset,c.version_id,c.recovery_action,m.scheduled_ms,m.schedule_basis,m.source,"
              "m.rendered_ms,m.encoder_enabled,m.encoder_connected,"
              "SUM(CASE WHEN l.end_reason='finished' AND l.ended_at IS NOT NULL AND COALESCE(m.rendered_ms,1)>0 THEN 1 ELSE 0 END) OVER(PARTITION BY c.entry_id,c.item_id,c.fixed_offset) "
              "FROM as_played_context_v1 c JOIN play_log l ON l.id=c.log_id "
              "LEFT JOIN playout_event_metrics_v1 m ON m.log_id=l.id "
              "WHERE c.civil_date=? AND c.civil_hour=? ORDER BY l.started_at,l.id LIMIT 4096");
    q.addBindValue(date);
    q.addBindValue(civilHour);
    QSet<int> played;
    if (!q.exec()) return {};
    while (q.next()) {
        BroadcastReportRow row;
        row.log = q.value(0).toInt();
        row.entry = q.value(1).toInt();
        row.item = q.value(2).toInt();
        row.title = q.value(3).toString();
        row.started = q.value(4).toLongLong() * 1000;
        row.ended = q.value(5).toLongLong() * 1000;
        row.reason = q.value(6).toString();
        row.mode = q.value(7).toString();
        row.version = q.value(9).toString();
        row.recovery = q.value(10).toString();
        row.scheduled = q.value(11).toLongLong();
        row.scheduleBasis = q.value(12).toString();
        if (!row.scheduled && !q.value(8).isNull()) {
            row.scheduled = hour.addSecs(q.value(8).toInt()).toMSecsSinceEpoch();
            row.scheduleBasis = QStringLiteral("fixed");
        }
        row.source = q.value(13).toString();
        row.localDurationMs = q.value(14).isNull() ? -1 : q.value(14).toLongLong();
        row.encoderEnabled = q.value(15).isNull() ? -1 : q.value(15).toInt();
        row.encoderConnected = q.value(16).isNull() ? -1 : q.value(16).toInt();
        const auto end = !row.ended ? LocalEnd::Open
            : row.reason == QLatin1String("finished") ? LocalEnd::Finished
            : row.reason == QLatin1String("stopped") ? LocalEnd::Stopped
            : row.reason == QLatin1String("error") ? LocalEnd::Error : LocalEnd::Mixed;
        row.classification = classifyLocalPlay(end, row.recovery.startsWith(QLatin1String("resume:")),
                                              row.localDurationMs >= 0, row.localDurationMs);
        row.duplicateCompletion = (row.classification == EventClass::Completed || row.classification == EventClass::Recovered)
            && q.value(17).toInt() > 1;
        played.insert(row.entry);
        out << row;
    }

    q.prepare("SELECT entry_id,item_id,title,fixed_offset,kind,relationship FROM playlist_outcomes_v1 "
              "WHERE civil_date=? AND civil_hour=? "
              "ORDER BY entry_id,CASE kind WHEN 'missed' THEN 0 WHEN 'replaced' THEN 1 ELSE 2 END LIMIT 4096");
    q.addBindValue(date);
    q.addBindValue(civilHour);
    QSet<int> outcomes;
    if (!q.exec()) return {};
    while (q.next()) {
        const int id = q.value(0).toInt();
        if (played.contains(id) || outcomes.contains(id)) continue;
        BroadcastReportRow row;
        row.entry = id;
        row.item = q.value(1).toInt();
        row.title = q.value(2).toString();
        if (!q.value(3).isNull()) {
            row.scheduled = hour.addSecs(q.value(3).toInt()).toMSecsSinceEpoch();
            row.scheduleBasis = QStringLiteral("fixed");
        }
        row.reason = q.value(4).toString();
        row.recovery = q.value(5).toString();
        row.classification = row.reason == QLatin1String("missed") ? EventClass::Missed
            : row.reason == QLatin1String("replaced") ? EventClass::Replaced : EventClass::Skipped;
        outcomes.insert(id);
        out << row;
    }
    const auto now = eter::now();
    const auto rows = playlist > 0 ? playlistVersionRows(playlist) : QVector<PlaylistVersionRow>{};
    for (const auto &entry : rows) {
        if (played.contains(entry.entry) || outcomes.contains(entry.entry) || entry.parked) continue;
        BroadcastReportRow row;
        row.entry = entry.entry;
        row.item = entry.item;
        row.title = item(entry.item).title;
        row.source = entry.scheduled ? QStringLiteral("scheduler") : QStringLiteral("manual");
        if (entry.fixed >= 0) {
            const auto scheduled = hour.addSecs(entry.fixed);
            row.scheduled = scheduled.toMSecsSinceEpoch();
            row.scheduleBasis = QStringLiteral("fixed");
            if (entry.pending && scheduled < now.addSecs(-120)) row.classification = EventClass::Missed;
        }
        out << row;
    }
    return out;
}
