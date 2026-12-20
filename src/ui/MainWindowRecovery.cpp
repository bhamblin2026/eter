#include "MainWindow.h"

#include "PlayerWidget.h"
#include "core/BadFiles.h"
#include "i18n.h"
#include "sched/PlayoutRecovery.h"

#include <QAction>
#include <QActionGroup>
#include <QFileInfo>
#include <QInputDialog>
#include <QJsonDocument>
#include <QMessageBox>
#include "sched/ScheduleClock.h"
#include <QMenu>
#include <QTimer>
#include <algorithm>

namespace {
bool previouslyFailed(const QFileInfo &media)
{
    const auto failures = badfiles::list();
    return std::any_of(failures.cbegin(), failures.cend(), [&](const badfiles::Entry &entry) {
        return entry.path == media.filePath() && entry.size == media.size()
            && entry.mtime == media.lastModified().toMSecsSinceEpoch();
    });
}
} // namespace

eter::QueueIdentity MainWindow::queueIdentity(const Row &row)
{
    return {row.id, row.item.id, row.playlistId, row.fixedAt.isValid() ? row.fixedAt.toMSecsSinceEpoch() : 0};
}

void MainWindow::addRecoveryMenu(QMenu *play)
{
    if (checkpointPath_.isEmpty()) return;
    auto *menu = play->addMenu(TR("Helyreállítás váratlan leállás után"));
    menu->addAction(TR("Helyreállítási vizsgálat és napló"), this, &MainWindow::showRecoveryAssessment);
    menu->addAction(TR("Lejátszások egyeztetése…"), this, [this] { showRecoveryReconciliation(Scheduler::keyOf(eter::now())); });
    menu->addAction(TR("Vészhelyzeti lista jóváhagyása…"), this, [this] {
        if (presenterMode()) return;
        const auto lists = db_->savedPlaylists();
        QStringList labels{TR("Nincs jóváhagyott lista")};
        for (const auto &list : lists) labels << QStringLiteral("%1 · %2").arg(list.id).arg(list.name);
        bool accepted = false;
        const auto choice = QInputDialog::getItem(this, TR("Vészhelyzeti lista jóváhagyása…"),
            TR("Mentett lejátszási lista"), labels, 0, false, &accepted);
        const auto index = labels.indexOf(choice);
        if (accepted && index >= 0)
            db_->setSetting("recovery_emergency_playlist", QString::number(index ? lists[index - 1].id : 0));
    });
    menu->addSeparator();
    auto *group = new QActionGroup(menu);
    const QString current = db_->setting("playout_recovery_policy", "hold");
    const QList<QPair<QString, QString>> options{
        {TR("Kézi indításra vár"), QStringLiteral("hold")},
        {TR("Folytatás ellenőrzött pozícióról"), QStringLiteral("resume")},
        {TR("Folytatás vagy az ellenőrzött következő elem"), QStringLiteral("next")},
        {TR("Tartalék: lejátszás és enkóderek várakoznak"), QStringLiteral("standby")},
        {TR("Feltételes automatikus helyreállítás: tulajdonosi ellenőrzés szükséges"), QStringLiteral("conditional")},
        {TR("Jóváhagyott vészhelyzeti lista: kezelői ellenőrzés szükséges"), QStringLiteral("emergency")},
    };
    for (const auto &[label, key] : options) {
        auto *action = menu->addAction(label);
        group->addAction(action);
        action->setCheckable(true);
        action->setChecked(key == current);
        connect(action, &QAction::triggered, this, [this, key] { db_->setSetting("playout_recovery_policy", key); });
    }
}

QSet<int> MainWindow::preparePlayoutRecovery()
{
    QSet<int> retained;
    if (checkpointPath_.isEmpty()) return retained;
    const auto saved = eter::PlayoutCheckpoint::read(checkpointPath_);
    interruptedStartup_ = saved.interrupted || (!saved.valid && db_->hasInterruptedPlayout());
    recoveryHold_ = interruptedStartup_;
    if (interruptedStartup_) {
        recoveryIncident_ = {{"timestamp", QDateTime::currentSecsSinceEpoch()}, {"reason", QStringLiteral("unexpected-stop")},
            {"previousMode", saved.mode}, {"checkpoint", saved.valid ? QStringLiteral("parsed")
                : QFileInfo::exists(checkpointPath_) ? QStringLiteral("unreadable") : QStringLiteral("missing")},
            {"policy", db_->setting("playout_recovery_policy", "hold")}, {"ownership", QStringLiteral("unverified")},
            {"encoder", QStringLiteral("autostart suppressed")}, {"entry", saved.active.entry},
            {"positionMs", saved.active.entry ? saved.position : -1},
            {"revision", QString::fromLatin1(saved.revision.toHex())}};
    }
    if (!saved.valid) {
        if (interruptedStartup_) {
            const auto history = db_->assessInterruptedQueue();
            // Keep unresolved pending markers visible to the operator. Completed rows are excluded by pendingEntries().
            if (history.playlist > 0)
                for (const Entry &entry : db_->pendingEntries())
                    if (entry.playlistId == history.playlist && entry.fixedStartS >= 0 && !entry.parked)
                        retained.insert(entry.id);
            assessInterruptedPlayout(false, false);
        }
        return retained;
    }

    const auto pending = db_->pendingEntries();
    QHash<int, eter::QueueIdentity> markers;
    bool exactNext = false;
    for (const Entry &entry : pending) {
        if (entry.parked || !entry.item.enabled) continue;
        const Row row = makeRow(entry);
        if (row.fixedAt.isValid()) markers.insert(row.id, queueIdentity(row));
        if (saved.next.entry > 0 && queueIdentity(row) == saved.next && !row.fixedAt.isValid()
            && !row.overlay && !saved.nextRevision.isEmpty()
            && saved.nextRevision == db_->playlistRevision(row.playlistId)) exactNext = true;
    }
    const auto retain = [&](const eter::QueueIdentity &marker) {
        if (markers.value(marker.entry) == marker) {
            deferredFixedRows_.insert(marker.entry);
            retained.insert(marker.entry);
        }
    };
    for (const auto &marker : saved.deferred) retain(marker);
    const qint64 age = QDateTime::currentMSecsSinceEpoch() - saved.writtenAt;
    if (saved.interrupted && saved.protectedRecording && age >= 0 && age <= 6 * eter::timing::hourMs) {
        const auto now = eter::now().toMSecsSinceEpoch();
        for (const auto &marker : saved.pendingFixed)
            if (marker.fixedAt <= now) retain(marker);
    }
    if (!saved.interrupted) return retained;

    using namespace eter::timing;
    const QString key = db_->setting("playout_recovery_policy", "hold");
    const auto policy = key == QLatin1String("resume") ? RecoveryPolicy::Resume
        : key == QLatin1String("next") ? RecoveryPolicy::ResumeOrNext : RecoveryPolicy::Hold;
    const Item item = db_->item(saved.active.item);
    const QFileInfo media(item.path);
    const bool sameMedia = item.id && item.enabled && item.path == saved.mediaPath
        && !item.path.contains(QLatin1String("://")) && !previouslyFailed(media)
        && media.isFile() && media.isReadable() && media.size() == saved.mediaBytes
        && media.lastModified().toMSecsSinceEpoch() == saved.mediaModified
        && saved.protectedRecording == scheduleProtectedItems_.contains(item.id);
    const bool exactQueue = saved.active.entry > 0 && !saved.revision.isEmpty()
        && saved.revision == db_->playlistRevision(saved.active.playlist);
    const RecoveryEvidence evidence{true, true, saved.mode == 1 || saved.mode == 2,
        exactQueue, sameMedia, exactNext, age,
        saved.position, item.durationMs};
    const auto potential = recoveryAction(evidence, RecoveryPolicy::ResumeOrNext);
    if (!saved.active.entry) recoveryIncident_.insert("checkpoint", QStringLiteral("incomplete"));
    else if (!exactQueue) recoveryIncident_.insert("checkpoint", QStringLiteral("stale revision"));
    else if (!sameMedia) recoveryIncident_.insert("checkpoint", QStringLiteral("media unavailable or changed"));
    assessInterruptedPlayout(potential == RecoveryAction::Resume, potential == RecoveryAction::Next);
    const auto action = recoveryAction(evidence, policy);
    if (action == RecoveryAction::Hold || (action == RecoveryAction::Next
        && recoveryIncident_.value("classification").toString() != QLatin1String("SAFE QUEUE RESUME AVAILABLE")))
        return retained;

    // Consume the automatic attempt before touching the transport or reopening a playing row.
    eter::PlayoutCheckpoint claimed;
    claimed.interrupted = true;
    claimed.writtenAt = QDateTime::currentMSecsSinceEpoch();
    for (const int id : deferredFixedRows_) claimed.deferred.push_back(markers.value(id));
    claimed.pendingFixed = saved.pendingFixed;
    if (!claimed.write(checkpointPath_)) return retained;

    if (action == RecoveryAction::Resume) {
        if (!db_->reopenInterruptedEntry(saved.active.entry, saved.active.item, saved.active.playlist, saved.revision, saved.writtenAt))
            return retained;
        recoveryEntry_ = saved.active.entry;
        recoveryPosition_ = saved.position;
    } else {
        recoveryEntry_ = saved.next.entry;
        recoveryPosition_ = -1;
    }
    recoveryMode_ = saved.mode;
    retained.insert(recoveryEntry_);
    return retained;
}

void MainWindow::finishPlayoutRecovery()
{
    if (!interruptedStartup_) return;
    const auto hold = [this] {
        journalRecovery(QStringLiteral("operator hold"), false);
        sayWarning(QStringLiteral("Lejátszás"), TR("Váratlan leállás után kézi indítás szükséges."), 15000);
    };
    Row *row = rowById(recoveryEntry_);
    if (!row || !row->live()) {
        hold();
        return;
    }
    const QFileInfo media(row->item.path);
    if (!row->item.enabled || row->item.path.contains(QLatin1String("://")) || previouslyFailed(media)
        || !media.isFile() || !media.isReadable()) {
        if (recoveryPosition_ >= 0) {
            row->state = Row::Skipped;
            db_->setEntryStatus(row->id, "skipped");
            reconcile();
            refreshTable();
        }
        hold();
        return;
    }
    if (row->state != Row::Cued) loadRowInto(recoveryEntry_, 0);
    row = rowById(recoveryEntry_);
    if (!row || row->state != Row::Cued || row->player < 0) {
        hold();
        return;
    }

    PlayerWidget *player = players_[row->player];
    if (recoveryPosition_ >= 0) {
        const qint64 frames = recoveryPosition_ * eter::kRate / 1000;
        if (player->isStream() || frames >= player->duration() - 1500 * eter::kRate / 1000) {
            const int id = row->id;
            row->state = Row::Skipped;
            row->player = -1;
            db_->setEntryStatus(id, "skipped");
            player->eject();
            reconcile();
            refreshTable();
            hold();
            return;
        }
        player->cueTo(frames);
        confirmPlayoutRecovery(row->player, frames, 20);
    } else {
        startRecoveredPlayout(row->player);
    }
}

void MainWindow::confirmPlayoutRecovery(int index, qint64 frame, int attempts)
{
    Row *row = rowById(recoveryEntry_);
    PlayerWidget *player = players_[index];
    if (!recoveryHold_ || !row || row->state != Row::Cued || row->player != index
        || player->rowId != row->id || player->cueFrame() != frame) return;
    if (player->seekConfirmed(frame)) {
        startRecoveredPlayout(index);
        return;
    }
    if (attempts > 0) {
        QTimer::singleShot(50, this, [this, index, frame, attempts] { confirmPlayoutRecovery(index, frame, attempts - 1); });
        return;
    }
    player->cueTo(startFrameFor(*row, index));
    journalRecovery(QStringLiteral("seek verification failed"), false);
    sayWarning(QStringLiteral("Lejátszás"), TR("A mentett pozíció nem érhető el; kézi indítás szükséges."), 15000);
}

void MainWindow::startRecoveredPlayout(int index)
{
    setModeKind(recoveryMode_);
    recoveryHold_ = false;
    players_[index]->play();
    if (const Row *row = rowById(players_[index]->rowId); row && row->logId)
        db_->linkAsPlayedRecovery(row->logId, QStringLiteral("resume:%1").arg(recoveryIncident_.value("timestamp").toInteger()));
    writePlayoutCheckpoint(false);
    journalRecovery(recoveryPosition_ >= 0 ? QStringLiteral("confirmed seek") : QStringLiteral("verified next entry"),
                    players_[index]->isPlaying());
    say(TR("A lejátszás helyreállt. Az enkóderek kézzel indíthatók."), 15000);
}

void MainWindow::assessInterruptedPlayout(bool exactPosition, bool verifiedNext)
{
    using namespace eter::timing;
    const auto history = db_->assessInterruptedQueue();
    const auto pending = db_->pendingEntries();
    bool unresolved = history.ambiguous || !deferredFixedRows_.isEmpty()
        || scheduleProtectedItems_.contains(history.activeItem);
    const int hour = Scheduler::keyOf(eter::now());
    bool historyNext = false;
    for (const Entry &entry : pending) {
        if (entry.parked) continue;
        if (entry.fixedStartS >= 0 && entry.playlistKey <= hour) unresolved = true;
        if (entry.id != history.nextEntry) continue;
        const QFileInfo file(entry.item.path);
        historyNext = entry.playlistKey == hour && entry.item.enabled && entry.item.airMs() > 0
            && !entry.item.path.contains(QLatin1String("://")) && file.isReadable() && file.isFile()
            && !previouslyFailed(file);
    }
    const int emergency = db_->setting("recovery_emergency_playlist").toInt();
    const auto items = emergency > 0 ? db_->savedPlaylistItems(emergency) : QVector<Item>{};
    const bool emergencyReady = !items.isEmpty() && std::all_of(items.cbegin(), items.cend(), [](const Item &item) {
        const QFileInfo file(item.path);
        return item.enabled && item.airMs() > 0 && !item.path.contains(QLatin1String("://"))
            && file.isFile() && file.isReadable() && !previouslyFailed(file);
    });
    const auto classification = classifyRecovery({exactPosition, verifiedNext || historyNext, unresolved, emergencyReady});
    QString name;
    switch (classification) {
    case RecoveryClass::ExactResume: name = QStringLiteral("EXACT RESUME AVAILABLE"); break;
    case RecoveryClass::SafeQueue: name = QStringLiteral("SAFE QUEUE RESUME AVAILABLE"); break;
    case RecoveryClass::Reconcile: name = QStringLiteral("RECONCILIATION REQUIRED"); break;
    case RecoveryClass::EmergencyAvailable: name = QStringLiteral("EMERGENCY PLAYLIST AVAILABLE"); break;
    case RecoveryClass::Manual: name = QStringLiteral("MANUAL INTERVENTION REQUIRED"); break;
    }
    recoveryIncident_.insert("classification", name);
    recoveryIncident_.insert("suggestedEntry", historyNext && !unresolved ? history.nextEntry : 0);
    recoveryIncident_.insert("deferredMarkers", qint64(deferredFixedRows_.size()));
    recoveryIncident_.insert("emergencyApprovedAndReadable", emergencyReady);
    if (recoveryIncident_.value("revision").toString().isEmpty() && history.playlist)
        recoveryIncident_.insert("revision", QString::fromLatin1(db_->playlistRevision(history.playlist).toHex()));
}

void MainWindow::journalRecovery(const QString &action, bool verified)
{
    if (!interruptedStartup_ || recoveryJournaled_) return;
    recoveryJournaled_ = true;
    recoveryIncident_.insert("action", action);
    recoveryIncident_.insert("verification", verified ? QStringLiteral("local playback started") : QStringLiteral("playback unverified"));
    recoveryIncident_.insert("operatorIntervention", !verified);
    db_->appendRecoveryIncident(recoveryIncident_);
}

void MainWindow::showRecoveryAssessment()
{
    if (presenterMode()) return;
    const auto timeline = QJsonDocument::fromJson(db_->setting("playout_recovery_journal_v1").toUtf8());
    QMessageBox dialog(QMessageBox::Information, TR("Helyreállítási vizsgálat és napló"),
        interruptedStartup_ ? recoveryIncident_.value("classification").toString()
                            : TR("Ebben a munkamenetben nincs helyreállítási esemény."), QMessageBox::Close, this);
    dialog.setTextFormat(Qt::PlainText);
    if (const Row *candidate = rowById(recoveryIncident_.value("suggestedEntry").toInt()); candidate && candidate->live())
        dialog.setInformativeText(TR("Ellenőrzött következő elem: %1").arg(candidate->item.title));
    if (timeline.isArray()) dialog.setDetailedText(QString::fromUtf8(timeline.toJson(QJsonDocument::Indented)));
    dialog.exec();
}

void MainWindow::writePlayoutCheckpoint(bool clean)
{
    if (checkpointPath_.isEmpty()) return;
    eter::PlayoutCheckpoint snapshot;
    snapshot.interrupted = !clean;
    snapshot.writtenAt = QDateTime::currentMSecsSinceEpoch();
    snapshot.mode = mode_ != Auto || recoveryHold_ || stoppedByUser_ ? 0 : semi_ ? 1 : 2;
    const auto horizon = eter::now().toMSecsSinceEpoch() + 6 * eter::timing::hourMs;
    for (const Row &row : rows_) {
        if (!row.live() || !row.fixedAt.isValid()) continue;
        if (deferredFixedRows_.contains(row.id)) {
            snapshot.deferred.push_back(queueIdentity(row));
        } else if (!clean && row.fixedAt.toMSecsSinceEpoch() <= horizon
                   && snapshot.pendingFixed.size() < eter::PlayoutCheckpoint::maxDeferred) {
            snapshot.pendingFixed.push_back(queueIdentity(row));
        }
    }

    if (!clean) {
        const int onAir = onAirPlayer();
        const Row *active = onAir >= 0 ? rowById(players_[onAir]->rowId) : nullptr;
        if (active && !players_[onAir]->isStream() && active->state == Row::Playing) {
            const QFileInfo media(active->item.path);
            snapshot.active = queueIdentity(*active);
            snapshot.revision = db_->playlistRevision(active->playlistId);
            snapshot.position = players_[onAir]->position() * 1000 / eter::kRate;
            snapshot.mediaPath = active->item.path;
            snapshot.mediaBytes = media.size();
            snapshot.mediaModified = media.lastModified().toMSecsSinceEpoch();
            snapshot.protectedRecording = scheduleProtectedItems_.contains(active->item.id);
        }
        const int standby = standbyPlayer();
        if (const Row *next = standby >= 0 ? rowById(players_[standby]->rowId) : nullptr;
            next && next->live() && !holdAfter(onAir)) {
            snapshot.next = queueIdentity(*next);
            snapshot.nextRevision = db_->playlistRevision(next->playlistId);
        }
    }
    const qint64 writtenAt = snapshot.writtenAt;
    snapshot.writtenAt = lastCheckpoint_.writtenAt;
    if (snapshot != lastCheckpoint_) {
        snapshot.writtenAt = writtenAt;
        if (snapshot.write(checkpointPath_)) {
            lastCheckpoint_ = std::move(snapshot);
        } else if (!checkpointErrorReported_) {
            checkpointErrorReported_ = true;
            sayWarning(QStringLiteral("Lejátszás"), TR("A helyreállítási állapot mentése sikertelen."), 12000);
        }
    }
    checkpointClock_.restart();
}
