#include "MainWindow.h"

#include "i18n.h"
#include "sched/RecoveryReconciliation.h"
#include "sched/PlaylistRevisionDiff.h"
#include "sched/ScheduleClock.h"

#include <QDateEdit>
#include <QDialogButtonBox>
#include <QFileInfo>
#include <QFileDialog>
#include <QSaveFile>
#include <QTextStream>
#include <QFormLayout>
#include <QInputDialog>
#include <QMessageBox>
#include <QPushButton>
#include <QSpinBox>
#include <algorithm>

namespace {

QString repairError(RepairResult result)
{
    switch (result) {
    case RepairResult::Stale: return TR("A lista megváltozott; készíts új előnézetet.");
    case RepairResult::Ineligible: return TR("A felvétel, a sor vagy a fix időpont már nem módosítható.");
    case RepairResult::ActiveRepair: return TR("Ebben az órában már van visszaállítható javítás.");
    case RepairResult::AlreadyApplied: return TR("A lejátszási lista már ebben az állapotban van.");
    case RepairResult::InvalidProposal: return TR("A javítási javaslat érvénytelen.");
    default: return TR("Az adatbázis nem mentette a javítást.");
    }
}

QString reconciliationLabel(eter::timing::ReconciliationFinding finding)
{
    using F = eter::timing::ReconciliationFinding;
    switch (finding) {
    case F::Completed: return TR("Befejezett helyi lejátszás");
    case F::Interrupted: return TR("Megszakított vagy nyitott lejátszás");
    case F::Missed: return TR("Lejárt fix esemény, nincs igazolt lejátszás");
    case F::Deferred: return TR("Halasztott fix esemény");
    case F::Uncertain: return TR("Többszörös vagy ellentmondó lejátszási adat");
    case F::Eligible: return TR("Lejátszható, várakozó felvétel");
    case F::ApprovalRequired: return TR("Kezelői ellenőrzés szükséges");
    }
    return {};
}

} // namespace

int MainWindow::choosePlaylistHour(const QString &title)
{
    QDialog prompt(this);
    prompt.setWindowTitle(title);
    auto *form = new QFormLayout(&prompt);
    const auto now = eter::now();
    auto *date = new QDateEdit(now.date(), &prompt);
    date->setCalendarPopup(true);
    auto *hour = new QSpinBox(&prompt);
    hour->setRange(0, 23);
    hour->setValue(now.time().hour());
    form->addRow(TR("Dátum"), date);
    form->addRow(TR("Óra"), hour);
    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &prompt);
    form->addRow(buttons);
    connect(buttons, &QDialogButtonBox::accepted, &prompt, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, &prompt, &QDialog::reject);
    return prompt.exec() == QDialog::Accepted ? date->date().toString("yyyyMMdd").toInt() * 100 + hour->value() : 0;
}

void MainWindow::configurePlaylistVersionRetention()
{
    if (presenterMode()) return;
    QDialog dialog(this);
    dialog.setWindowTitle(TR("Playlist-verziók megőrzése…"));
    auto *form = new QFormLayout(&dialog);
    auto *count = new QSpinBox(&dialog);
    count->setRange(2, 64);
    count->setValue(db_->setting("playlist_version_retention", "12").toInt());
    auto *days = new QSpinBox(&dialog);
    days->setRange(1, 365);
    days->setValue(db_->setting("playlist_version_retention_days", "30").toInt());
    form->addRow(TR("Nem védett verziók óránként"), count);
    form->addRow(TR("Nem védett verziók megőrzése (nap)"), days);
    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dialog);
    form->addRow(buttons);
    connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    if (dialog.exec() != QDialog::Accepted || presenterMode()) return;
    db_->setSetting("playlist_version_retention", QString::number(count->value()));
    db_->setSetting("playlist_version_retention_days", QString::number(days->value()));
}

bool MainWindow::playlistHourUncommitted(int hourKey) const
{
    int first = int(rows_.size()), committed = -1;
    for (int i = 0; i < rows_.size(); ++i) {
        if (rows_[i].playlistKey >= hourKey) first = std::min(first, i);
        if (rows_[i].state == Row::Playing || rows_[i].state == Row::Cued || rows_[i].player >= 0) committed = i;
    }
    return first > committed;
}

remotectl::Result MainWindow::remotePlaylistVersion(const remotectl::Device &device, const QString &command,
                                                   const QJsonObject &args)
{
    const auto fail = [](QString message) { return remotectl::Result{false, message, {}}; };
    const int hour = args.value("hour").toInt();
    const auto slot = eter::timing::storedHour(hour, eter::now().timeZone());
    const int playlist = slot.isValid() ? db_->existingPlaylistForHour(hour) : 0;
    if (!playlist) return fail(TR("Ehhez az órához nincs mentett verzió."));
    const auto versionSummary = [](const PlaylistVersion &v) {
        return QJsonObject{{"id", v.id}, {"parent", v.parent}, {"created", v.timestamp},
                          {"source", v.source}, {"author", v.author}, {"description", v.description}, {"pinned", v.pinned}};
    };
    if (command == QLatin1String("version-list")) {
        QJsonArray entries;
        for (const auto &v : db_->playlistVersions(playlist)) {
            if (entries.size() >= 72) break;
            entries.append(versionSummary(v));
        }
        return {true, {}, QJsonArray{QJsonObject{{"hour", hour}, {"versions", entries}}}};
    }

    const auto target = db_->playlistVersion(playlist, args.value("target").toString());
    if (!target.valid) return fail(TR("A verzió vagy az aktuális lista nem ellenőrizhető."));
    const auto revision = db_->playlistRevision(playlist);
    if (command == QLatin1String("version-restore")) {
        if (presenterMode() || slot <= eter::now() || !playlistHourUncommitted(hour))
            return fail(repairError(RepairResult::Ineligible));
        if (revision.size() != 32 || revision.toHex() != args.value("expected").toString().toLatin1())
            return fail(repairError(RepairResult::Stale));
        const auto result = db_->restorePlaylistVersion(playlist, target.id, revision, device.name);
        if (result != RepairResult::Applied) return fail(repairError(result));
        refreshPlaylistFromDb();
        return {true, TR("Lejátszási lista visszaállítása: %1").arg(target.id), {}};
    }

    const auto baselineId = args.value("base").toString();
    QVector<PlaylistVersionRow> before;
    bool valid = false;
    if (baselineId.isEmpty()) {
        before = db_->playlistVersionRows(playlist, &valid);
        valid = valid && revision.size() == 32 && db_->playlistRevision(playlist) == revision;
    } else {
        const auto saved = db_->playlistVersion(playlist, baselineId);
        before = saved.rows;
        valid = saved.valid;
    }
    if (!valid) return fail(TR("A verzió vagy az aktuális lista nem ellenőrizhető."));

    QHash<int, Item> items;
    const auto lookup = [&](int id) -> const Item & {
        if (!items.contains(id)) items.insert(id, db_->item(id));
        return *items.constFind(id);
    };
    const auto total = [&](const auto &rows) {
        qint64 duration = 0;
        for (const auto &row : rows)
            if (!row.parked && !row.overlaid) duration += lookup(row.item).airMs();
        return duration;
    };
    const auto changes = eter::comparePlaylistRows(before, target.rows);
    QJsonArray details;
    for (const auto &d : changes) {
        if (details.size() >= 100) break;
        const auto &row = d.after >= 0 ? target.rows[d.after] : before[d.before];
        details.append(QJsonObject{{"title", lookup(row.item).title.left(140)}, {"before", d.before + 1},
            {"after", d.after + 1}, {"reordered", d.reordered}, {"modified", d.modified}, {"parked", row.parked}});
    }
    const bool canRestore = baselineId.isEmpty() && !changes.empty() && !presenterMode() &&
        slot > eter::now() && playlistHourUncommitted(hour) &&
        std::all_of(before.cbegin(), before.cend(), [](const auto &r) { return r.pending; }) &&
        std::all_of(target.rows.cbegin(), target.rows.cend(), [](const auto &r) { return r.pending; });
    return {true, {}, QJsonArray{QJsonObject{{"hour", hour}, {"target", versionSummary(target)}, {"base", baselineId},
        {"beforeMs", total(before)}, {"afterMs", total(target.rows)}, {"changes", details},
        {"changeCount", int(changes.size())}, {"canRestore", canRestore},
        {"expected", canRestore ? QString::fromLatin1(revision.toHex()) : QString()}}}};
}

void MainWindow::showPlaylistVersions(int hourKey)
{
    const QString title = TR("Lejátszási lista verziói…");
    if (!hourKey) hourKey = choosePlaylistHour(title);
    if (!hourKey) return;
    const int playlist = db_->existingPlaylistForHour(hourKey);
    const auto versions = playlist ? db_->playlistVersions(playlist) : QVector<PlaylistVersion>{};
    if (versions.isEmpty()) {
        say(TR("Ehhez az órához nincs mentett verzió."), 6000);
        return;
    }
    QStringList choices;
    for (const auto &v : versions)
        choices << QStringLiteral("%1%2 · %3 · %4").arg(v.pinned ? QStringLiteral("★ ") : QString(),
            QDateTime::fromSecsSinceEpoch(v.timestamp).toString("yyyy-MM-dd HH:mm:ss"), v.description, v.id);
    bool accepted = false;
    const auto choice = QInputDialog::getItem(this, title, TR("Mentett verzió"), choices, 0, false, &accepted);
    const auto index = choices.indexOf(choice);
    if (!accepted || index < 0) return;
    const auto wanted = db_->playlistVersion(playlist, versions[index].id);
    const auto priorRevision = db_->playlistRevision(playlist);
    bool ok = false;
    const auto current = db_->playlistVersionRows(playlist, &ok);
    const auto revision = db_->playlistRevision(playlist);
    if (!wanted.valid || !ok || revision != priorRevision) {
        sayWarning(QStringLiteral("Playlist"), TR("A verzió vagy az aktuális lista nem ellenőrizhető."), 9000);
        return;
    }

    const auto compare = [this](const QVector<PlaylistVersionRow> &from, const QVector<PlaylistVersionRow> &to) {
        QHash<int, int> beforeIndex, afterIndex;
        for (int i = 0; i < from.size(); ++i) beforeIndex.insert(from[i].entry, i);
        for (int i = 0; i < to.size(); ++i) afterIndex.insert(to[i].entry, i);
        QStringList details;
        for (const auto &row : from)
            if (!afterIndex.contains(row.entry))
                details << TR("Eltávolítás a sorból: %1").arg(db_->item(row.item).title);
        for (int i = 0; i < to.size(); ++i) {
            const auto &row = to[i];
            const int before = beforeIndex.value(row.entry, -1);
            if (before < 0) details << TR("Visszahelyezés: %1").arg(db_->item(row.item).title);
            else if (before != i || row != from[before])
                details << TR("Sorrend vagy beállítás változik: %1 (%2 → %3)").arg(db_->item(row.item).title).arg(before + 1).arg(i + 1);
        }
        return details;
    };
    const auto details = compare(current, wanted.rows);
    const auto slot = eter::timing::storedHour(hourKey, eter::now().timeZone());


    QMessageBox dialog(QMessageBox::Information, title,
        TR("%1 · szülő: %2 · forrás: %3 · kezelő: %4\nAktuális lista → mentett verzió: %5 → %6 sor")
            .arg(wanted.id, wanted.parent, wanted.source, wanted.author).arg(current.size()).arg(wanted.rows.size()),
        QMessageBox::Close, this);
    dialog.setTextFormat(Qt::PlainText);
    if (!details.isEmpty()) dialog.setDetailedText(details.join(QLatin1Char('\n')));
    QPushButton *pin = nullptr, *restore = nullptr;
    auto *compareButton = versions.size() > 1
        ? dialog.addButton(TR("Összevetés mentett verzióval…"), QMessageBox::ActionRole) : nullptr;
    if (!presenterMode()) {
        pin = dialog.addButton(wanted.pinned ? TR("Verzióvédelem feloldása") : TR("Verzió megőrzése"), QMessageBox::ActionRole);
        if (!details.isEmpty() && revision.size() == 32 && slot > eter::now() && playlistHourUncommitted(hourKey))
            restore = dialog.addButton(TR("Mentett verzió visszaállítása"), QMessageBox::ActionRole);
    }
    dialog.setDefaultButton(QMessageBox::Close);
    dialog.exec();
    if (compareButton && dialog.clickedButton() == compareButton) {
        bool comparisonApproved = false;
        const auto selected = QInputDialog::getItem(this, title, TR("Viszonyítási verzió"), choices,
            index == 0 ? 1 : 0, false, &comparisonApproved);
        const auto baselineIndex = choices.indexOf(selected);
        if (comparisonApproved && baselineIndex >= 0) {
            const auto baseline = db_->playlistVersion(playlist, versions[baselineIndex].id);
            if (!baseline.valid) {
                sayWarning(QStringLiteral("Playlist"), TR("A verzió vagy az aktuális lista nem ellenőrizhető."), 9000);
                return;
            }
            const auto changes = compare(baseline.rows, wanted.rows);
            QMessageBox difference(QMessageBox::Information, title,
                QStringLiteral("%1 → %2").arg(baseline.id, wanted.id), QMessageBox::Close, this);
            difference.setDetailedText(changes.isEmpty() ? TR("A két lista azonos.") : changes.join(QLatin1Char('\n')));
            difference.exec();
        }
        return;
    }
    if (presenterMode()) return;
    if (pin && dialog.clickedButton() == pin) {
        if (!db_->pinPlaylistVersion(playlist, wanted.id, !wanted.pinned))
            sayWarning(QStringLiteral("Playlist"), TR("A verzió nem jelölhető ki megőrzésre (óránként legfeljebb hat)."), 7000);
    } else if (restore && dialog.clickedButton() == restore && slot > eter::now() && playlistHourUncommitted(hourKey)) {
        const auto result = db_->restorePlaylistVersion(playlist, wanted.id, revision, property("wmrnOperator").toString());
        if (result == RepairResult::Applied) refreshPlaylistFromDb();
        else sayWarning(QStringLiteral("Playlist"), repairError(result), 9000);
    }
}

void MainWindow::showRecoveryReconciliation(int hourKey)
{
    using namespace eter::timing;
    const QString title = TR("Lejátszások egyeztetése…");
    if (!hourKey) hourKey = choosePlaylistHour(title);
    if (!hourKey) return;
    const int playlist = db_->existingPlaylistForHour(hourKey);
    if (!playlist) {
        say(TR("Nincs lejátszási lista ehhez az órához."), 7000);
        return;
    }
    const auto revision = db_->playlistRevision(playlist);
    bool ok = false;
    const auto scheduled = db_->playlistVersionRows(playlist, &ok);
    const auto history = db_->reconciliationEvidence(playlist);
    const auto versions = db_->playlistVersions(playlist);
    bool completeEvidence = ok && history.size() <= 2048;
    QString lastRepair;
    for (const auto &version : versions)
        if (version.source == QLatin1String("repair") || version.source == QLatin1String("repair-restore")) {
            lastRepair = version.id;
            break;
        }

    QVector<int> completions;
    QSet<int> observed;
    QStringList details;
    const auto current = eter::now();
    const auto hour = storedHour(hourKey, current.timeZone());
    for (const auto &entry : scheduled) {
        const Row *row = rowById(entry.entry);
        const auto item = db_->item(entry.item);
        const QFileInfo file(item.path);
        bool mismatch = false, matched = false;
        ReconciliationEvidence evidence;
        evidence.pending = entry.pending;
        evidence.committed = row && (row->state == Row::Playing || row->state == Row::Cued || row->player >= 0);
        evidence.protectedRecording = scheduleProtectedItems_.contains(entry.item);
        evidence.expiredFixed = entry.fixed >= 0 && hour.isValid() && hour.addSecs(entry.fixed) < current.addSecs(-120);
        evidence.deferred = deferredFixedRows_.contains(entry.entry);
        evidence.available = item.enabled && item.durationMs > 0 && file.isFile() && file.isReadable();
        for (const auto &observation : history) {
            if (observation.entry != entry.entry) continue;
            observed.insert(entry.entry);
            if (matched || observation.item != entry.item || observation.fixedOffset != entry.fixed) {
                mismatch = true;
                continue;
            }
            matched = true;
            evidence.durableIdentity = observation.durable;
            evidence.finished = observation.finished;
            evidence.interrupted = observation.interrupted;
            evidence.open = observation.open;
        }
        const auto finding = mismatch ? ReconciliationFinding::Uncertain : reconcileEvidence(evidence);
        details << QStringLiteral("%1 · %2 · #%3").arg(reconciliationLabel(finding), item.title).arg(entry.entry);
        if (completeEvidence && !mismatch && !entry.parked && row && mayAcceptCompletion(evidence)) completions << entry.entry;
    }
    for (const auto &event : history) {
        if (observed.contains(event.entry)) continue;
        ReconciliationEvidence evidence;
        evidence.finished = event.finished;
        evidence.interrupted = event.interrupted;
        evidence.open = event.open;
        evidence.durableIdentity = event.durable;
        evidence.pending = false;
        details << TR("%1 · #%2 · eltelt helyi idő %3 mp · %4")
            .arg(reconciliationLabel(reconcileEvidence(evidence))).arg(event.entry).arg(event.playedSeconds).arg(event.mode);
    }
    const QString savedRevision = recoveryIncident_.value("revision").toString();
    const QString savedCheckpoint = recoveryIncident_.value("checkpoint").toString();
    QMessageBox dialog(QMessageBox::Information, title,
        TR("Ellenőrzött befejezések: %1\nEllenőrzőpont: %2\nAktuális revízió: %3\nMentett revízió: %4\nUtolsó javítás: %5")
            .arg(completions.size()).arg(savedCheckpoint, QString::fromLatin1(revision.toHex()), savedRevision, lastRepair),
        QMessageBox::Close, this);
    dialog.setTextFormat(Qt::PlainText);
    if (!details.isEmpty()) dialog.setDetailedText(details.join(QLatin1Char('\n')));
    QPushButton *apply = nullptr;
    if (!presenterMode() && !completions.isEmpty() && completions.size() <= 128 && revision.size() == 32)
        apply = dialog.addButton(TR("Igazolt befejezések elfogadása"), QMessageBox::ActionRole);
    dialog.setDefaultButton(QMessageBox::Close);
    dialog.exec();
    if (!apply || dialog.clickedButton() != apply || presenterMode()) return;
    for (int id : completions) {
        const Row *row = rowById(id);
        if (!row || row->state != Row::Pending || row->player >= 0 || row->parked) {
            sayWarning(QStringLiteral("Playlist"), TR("A lista megváltozott; készíts új előnézetet."), 9000);
            return;
        }
    }
    const auto result = db_->reconcileCompletedEntries(playlist, completions, revision, property("wmrnOperator").toString());
    if (result == RepairResult::Applied) refreshPlaylistFromDb();
    else sayWarning(QStringLiteral("Playlist"), repairError(result), 9000);
}

namespace {

QString broadcastEventLabel(eter::EventClass reason)
{
    using eter::EventClass;
    switch (reason) {
    case EventClass::Completed: return TR("Befejezett helyi lejátszás");
    case EventClass::PartiallyPlayed: return TR("Részben lejátszva");
    case EventClass::Skipped: return TR("Kihagyva");
    case EventClass::Missed: return TR("Elmulasztva");
    case EventClass::Interrupted: return TR("Megszakítva");
    case EventClass::ManuallyStopped: return TR("Kézzel leállítva");
    case EventClass::Replaced: return TR("Lecserélve");
    case EventClass::Recovered: return TR("Helyreállítva");
    case EventClass::Unconfirmed: return TR("Nem igazolt");
    }
    return {};
}

QString broadcastTimestamp(qint64 ms)
{
    return ms > 0 ? QDateTime::fromMSecsSinceEpoch(ms).toString(Qt::ISODateWithMs) : QString();
}

void writeBroadcastCsv(QTextStream &csv, const QVector<BroadcastReportRow> &rows)
{
    const auto csvCell = [](QString value) {
        const auto trimmed = value.trimmed();
        bool numeric = false;
        trimmed.toLongLong(&numeric);
        if (!numeric && !trimmed.isEmpty() && QStringLiteral("=+-@").contains(trimmed.front()))
            value.prepend(QLatin1Char('\''));
        return QLatin1Char('"') + value.replace(QLatin1Char('"'), QStringLiteral("\"\"")) + QLatin1Char('"');
    };
    csv << "log_id,entry_id,item_id,title,status,reason,schedule_basis,scheduled,local_started,local_ended,"
           "offset_ms,local_mixed_ms,source,mode,playlist_revision,recovery_relationship,"
           "encoder_active,encoder_connected,duplicate_completion,public_reception\r\n";
    for (const auto &r : rows) {
        const auto optionalNumber = [](qint64 n) { return n < 0 ? QString() : QString::number(n); };
        const QStringList columns{optionalNumber(r.log ? r.log : -1), QString::number(r.entry), QString::number(r.item),
            r.title, broadcastEventLabel(r.classification), r.reason, r.scheduleBasis, broadcastTimestamp(r.scheduled), broadcastTimestamp(r.started),
            broadcastTimestamp(r.ended), r.scheduled && r.started ? QString::number(r.started - r.scheduled) : QString(),
            optionalNumber(r.localDurationMs), r.source, r.mode, r.version, r.recovery, optionalNumber(r.encoderEnabled),
            optionalNumber(r.encoderConnected), r.duplicateCompletion ? QStringLiteral("true") : QStringLiteral("false"),
            QStringLiteral("unverified")};
        QStringList escaped;
        for (const auto &column : columns) escaped << csvCell(column);
        csv << escaped.join(QLatin1Char(',')) << "\r\n";
    }
}

} // namespace

QJsonObject MainWindow::remoteBroadcastReport(int hourKey)
{
    const auto slot = eter::timing::storedHour(hourKey, eter::now().timeZone());
    if (!slot.isValid()) return {};
    auto rows = db_->broadcastReport(db_->existingPlaylistForHour(hourKey), slot);
    const auto count = rows.size();
    if (rows.size() > 120) rows.resize(120);
    QJsonArray events;
    for (const auto &r : rows) {
        events.append(QJsonObject{{"title", r.title.left(160)}, {"status", broadcastEventLabel(r.classification)},
            {"scheduled", broadcastTimestamp(r.scheduled)}, {"started", broadcastTimestamp(r.started)},
            {"encoderConnected", r.encoderConnected}});
    }
    QString csv;
    QTextStream stream(&csv, QIODevice::WriteOnly);
    writeBroadcastCsv(stream, rows);
    stream.flush();
    return QJsonObject{{"hour", hourKey}, {"count", count}, {"events", events}, {"csv", csv}};
}

void MainWindow::showBroadcastReport(int hourKey)
{
    using eter::EventClass;
    const auto title = TR("Adásnapló egyeztetése…");
    if (!hourKey) hourKey = choosePlaylistHour(title);
    if (!hourKey) return;
    const auto slot = eter::timing::storedHour(hourKey, eter::now().timeZone());
    const auto rows = db_->broadcastReport(db_->existingPlaylistForHour(hourKey), slot);
    int missed = 0, interrupted = 0, duplicates = 0;
    QStringList details;
    for (const auto &r : rows) {
        missed += r.classification == EventClass::Missed;
        interrupted += r.classification == EventClass::Interrupted || r.classification == EventClass::PartiallyPlayed;
        duplicates += r.duplicateCompletion;
        details << QStringLiteral("%1 · %2 · %3 → %4%5").arg(r.title, broadcastEventLabel(r.classification),
            broadcastTimestamp(r.scheduled), broadcastTimestamp(r.started),
            r.duplicateCompletion ? QStringLiteral(" · ") + TR("Ismételt befejezés") : QString());
    }
    QMessageBox dialog(QMessageBox::Information, title,
        TR("%1 sor, %2 elmulasztva, %3 megszakítva vagy részben lejátszva, %4 ismételt befejezési jelzéssel.")
            .arg(rows.size()).arg(missed).arg(interrupted).arg(duplicates)
        + QStringLiteral("\n") + TR("A nyilvános vétel nincs igazolva."), QMessageBox::Close, this);
    dialog.setTextFormat(Qt::PlainText);
    if (!details.isEmpty()) dialog.setDetailedText(details.join(QLatin1Char('\n')));
    auto *exportButton = rows.isEmpty() ? nullptr : dialog.addButton(TR("CSV exportálása…"), QMessageBox::ActionRole);
    dialog.exec();
    if (!exportButton || dialog.clickedButton() != exportButton) return;

    const auto path = QFileDialog::getSaveFileName(this, TR("CSV exportálása…"),
        QStringLiteral("as-played-%1.csv").arg(hourKey), QStringLiteral("CSV (*.csv)"));
    if (path.isEmpty()) return;
    QSaveFile file(path);
    if (file.open(QIODevice::WriteOnly)) {
        QTextStream csv(&file);
        writeBroadcastCsv(csv, rows);
        csv.flush();
        if (csv.status() == QTextStream::Ok && file.commit()) return;
    }
    QMessageBox::warning(this, title, TR("A CSV-fájl nem menthető."));
}
