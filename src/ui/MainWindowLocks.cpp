// Zárolás (elem, sorrend, óra, nap), a napok mentett változatai és a log beolvasásának telepítése.
#include "ui/Access.h"
#include "ui/MainWindow.h"

#include "core/ErrorLog.h"
#include "core/StationTime.h"
#include "i18n.h"
#include "ui/DayLogDialogs.h"
#include "ui/LogImportDialog.h"
#include "ui/PlayerWidget.h"
#include "ui/PlaylistEditorPage.h"
#include "ui/Workspaces.h"

#include <QCheckBox>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLabel>
#include <QMessageBox>
#include <QPushButton>
#include <QSysInfo>
#include <QVBoxLayout>

QString MainWindow::lockWho()
{
    if (Access::instance().required()) {
        const QString who = Access::instance().userName();
        return who.isEmpty() ? QSysInfo::machineHostName() : who;
    }
    Workspaces &ws = Workspaces::instance();
    const Workspaces::Index ix = ws.index();
    if (const Workspaces::User *u = ix.user(ws.userId())) return u->name;
    return QSysInfo::machineHostName();
}

QString MainWindow::lockInfoJson(const QString &note)
{
    return QString::fromUtf8(QJsonDocument(QJsonObject{{"by", lockWho()}, {"at", double(eter::now().toSecsSinceEpoch())}, {"note", note.trimmed()}}).toJson(QJsonDocument::Compact));
}

int MainWindow::rowLock(const Row &r) const
{
    if (r.programId) return 0;                                   // a védett műsornak saját szabályai vannak
    if (r.lock) return r.lock;
    return !r.trans.filler && hourLocks_.contains(r.playlistId) ? 3 : 0;      // a program által tett töltelék nem zárolt
}

void MainWindow::loadHourLocks()
{
    hourLocks_ = db_->lockedPlaylists();
}

// ---------------------------------------------------------------- zárolás és feloldás

void MainWindow::lockRows(const QVector<int> &rowIds, int level, const QString &note)
{
    if (!level && !Access::allow(Access::Unlock, TR("Zárolás feloldása"), true)) return;
    QVector<int> ids;
    int ads = 0;
    const QHash<int, int> camps = db_->adEntryCampaigns(rowIds);
    QSet<int> adGroups;
    for (const Row &r : std::as_const(rows_))
        if (r.groupId && camps.contains(r.id)) adGroups.insert(r.groupId);
    for (Row &r : rows_) {
        if (!rowIds.contains(r.id) || r.programId || (r.state != Row::Pending && r.state != Row::Cued)) continue;
        if (level && (camps.contains(r.id) || adGroups.contains(r.groupId))) {      // a reklám helyét és tartalmát a kampány adja
            ++ads;
            continue;
        }
        ids << r.id;
    }
    const QString info = level ? lockInfoJson(note) : QString();
    db_->setEntriesLocked(ids, level, info);
    for (Row &r : rows_)
        if (ids.contains(r.id)) {
            r.lock = level;
            r.lockInfo = info;
        }
    if (level) dropUndo();
    lockChanged();
    if (ids.isEmpty()) {
        say(ads ? TR("A reklámblokk nem zárolható külön: a kampány szerint változik. Az egész óra zárolható.") : TR("Csak a még várakozó sorok zárolhatók."), 8000);
        return;
    }
    say(level ? TR("%1 elem zárolva.").arg(ids.size()) + (ads ? QLatin1Char(' ') + TR("A reklámblokk nem zárolható külön: a kampány szerint változik. Az egész óra zárolható.") : QString())
              : TR("%1 elem feloldva.").arg(ids.size()), 8000);
    elog::info(QStringLiteral("Zárolás"), (level ? QStringLiteral("%1: %2 elem zárolva") : QStringLiteral("%1: %2 elem feloldva")).arg(lockWho()).arg(ids.size()));
}

void MainWindow::lockHours(const QVector<int> &playlistIds, bool on, const QString &note)
{
    if (!on && !Access::allow(Access::Unlock, TR("Zárolás feloldása"), true)) return;
    const QString info = on ? lockInfoJson(note) : QString();
    {
        Database::Batch batch(db_);
        for (int id : playlistIds) db_->setHourLocked(id, on, info);
    }
    loadHourLocks();
    if (on) dropUndo();
    lockChanged();
    QStringList names;
    for (int id : playlistIds) {
        const int key = db_->playlistKeyOf(id);
        if (key) names << eter::keyDate(key).toString(QStringLiteral("MM. dd. ")) + eter::keyHourName(key);
    }
    const QString what = names.size() > 3 ? QStringLiteral("%1 – %2 (%3)").arg(names.first(), names.last()).arg(names.size()) : names.join(QStringLiteral(", "));
    say(on ? TR("Zárolva: %1").arg(what) : TR("Feloldva: %1").arg(what), 8000);
    elog::info(QStringLiteral("Zárolás"), (on ? QStringLiteral("%1 zárolta: %2") : QStringLiteral("%1 feloldotta: %2")).arg(lockWho(), what));
}

void MainWindow::lockChanged()
{
    refreshTable();
    if (plPage_) plPage_->dayDataChanged();
}

// A zárolás előtti lépések visszavonása a zárolt részt írná át.
void MainWindow::dropUndo()
{
    undo_.clear();
    redo_.clear();
    updateUndoActions();
}

void MainWindow::openLockDialog(const QVector<int> &rowIds, int playlistId, const QDate &date)
{
    if (playoutHeld_) {
        say(TR("Ez a gép most csak olvassa az adatbázist."), 8000);
        return;
    }
    LockDialog::Scope sc;
    sc.items = int(rowIds.size());
    const Row *first = rowIds.isEmpty() ? nullptr : rowById(rowIds.first());
    if (!playlistId && first) playlistId = first->playlistId;
    int group = first ? first->groupId : 0;
    if (group && !first->programId) sc.block = first->groupName.isEmpty() ? TR("blokk") : first->groupName;
    const int key = playlistId ? db_->playlistKeyOf(playlistId) : 0;
    if (key) {
        sc.hour = eter::keyHourName(key);
        sc.date = eter::keyDate(key);
    } else {
        sc.date = date;
    }
    if (rowIds.size() == 1) sc.title = first ? first->item.title : QString();
    LockDialog dlg(sc, this);
    if (dlg.exec() != QDialog::Accepted) return;
    const QString note = dlg.note();
    switch (dlg.what()) {
    case LockDialog::Items: lockRows(rowIds, 1, note); break;
    case LockDialog::Order: lockRows(rowIds, 2, note); break;
    case LockDialog::Block: {
        QVector<int> ids;
        for (const Row &r : std::as_const(rows_))
            if (r.groupId == group) ids << r.id;
        lockRows(ids, 2, note);
        break;
    }
    case LockDialog::Hour: lockHours({playlistId}, true, note); break;
    case LockDialog::Day: lockHours(dayPlaylists(sc.date), true, note); break;
    }
}

// A nap még hátralévő órái.
QVector<int> MainWindow::dayPlaylists(const QDate &date)
{
    QVector<int> out;
    const int nowKey = eter::keyOf(eter::now());
    for (int s = 0; s < eter::daySlots(date); ++s)
        if (eter::slotExists(date, s) && date.toString("yyyyMMdd").toInt() * 100 + s >= nowKey) out << db_->playlistFor(date, s);
    return out;
}

void MainWindow::askUnlock(const QVector<int> &playlistIds)
{
    if (playoutHeld_ || playlistIds.isEmpty()) return;
    QString who;
    for (int id : playlistIds)
        if (hourLocks_.contains(id)) {
            who = LockDialog::infoText(hourLocks_.value(id));
            break;
        }
    if (who.isEmpty()) return;
    if (lockAnswer_ == 0
        && QMessageBox::question(this, TR("Zárolás feloldása"), playlistIds.size() > 1 ? TR("Feloldod a nap minden zárolt óráját?\n\n%1").arg(who) : TR("Feloldod a zárolást?\n\n%1").arg(who))
               != QMessageBox::Yes)
        return;
    QVector<int> locked;
    for (int id : playlistIds)
        if (hourLocks_.contains(id)) locked << id;
    lockHours(locked, false, {});
}

// ---------------------------------------------------------------- zárolt rész módosítása

QString MainWindow::lockProblem(const QVector<int> &rowIds, int at, int playlistId, bool moving) const
{
    for (const Row &r : rows_) {
        if (!rowIds.contains(r.id) || (r.state != Row::Pending && r.state != Row::Cued)) continue;
        const int l = rowLock(r);
        if (l && !(moving && l == 1)) return l == 3 ? TR("A(z) %1 óra zárolt").arg(eter::keyHourName(r.playlistKey)) : TR("„%1” zárolt").arg(r.item.title);
    }
    if (at < 0 && !playlistId) return {};
    if (!playlistId && !rows_.isEmpty()) playlistId = (at > 0 ? rows_[std::min<int>(at, int(rows_.size())) - 1] : rows_[0]).playlistId;
    if (hourLocks_.contains(playlistId)) return TR("A(z) %1 óra zárolt").arg(eter::keyHourName(db_->playlistKeyOf(playlistId)));
    if (at > 0 && at < rows_.size() && rows_[at - 1].lock == 2 && rows_[at].lock == 2 && rows_[at].live() && rows_[at - 1].state != Row::Skipped)
        return TR("„%1” és „%2” sorrendje zárolt").arg(rows_[at - 1].item.title, rows_[at].item.title);
    return {};
}

LockGate::LockGate(MainWindow *win, const QVector<int> &rowIds, int at, int playlistId, const QString &what, bool moving) : w(win)
{
    ok = w->passLock(rowIds, at, playlistId, what, moving, &between, &betweenInfo);
    if (ok) ++w->lockPass_;
}

LockGate::~LockGate()
{
    if (!ok) return;
    --w->lockPass_;
    if (!between.first) return;
    // A zárolt sorrendbe tett sor is a sorrend része lesz.
    const int a = w->indexOfRow(between.first), b = w->indexOfRow(between.second);
    if (a < 0 || b <= a + 1) return;
    QVector<int> ids;
    for (int i = a + 1; i < b; ++i)
        if (!w->rows_[i].lock) {
            w->rows_[i].lock = 2;
            w->rows_[i].lockInfo = betweenInfo;
            ids << w->rows_[i].id;
        }
    w->db_->setEntriesLocked(ids, 2, betweenInfo);
}

bool MainWindow::passLock(const QVector<int> &rowIds, int at, int playlistId, const QString &what, bool moving, QPair<int, int> *between, QString *betweenInfo)
{
    if (lockPass_ > 0) return true;
    const QString problem = lockProblem(rowIds, at, playlistId, moving);
    if (problem.isEmpty()) return true;
    if (!undoWho_.isEmpty()) {                               // távoli szerkesztő: a feloldás a stúdióban történik
        say(TR("%1: a távoli módosítás nem történt meg.").arg(problem), 8000);
        return false;
    }
    // Mi az, ami zárolt: a sorok, az óráik, és a cél óra.
    QVector<int> rowsLocked;
    QSet<int> hours;
    QString info;
    int firstKey = 0;
    for (int i = 0; i < rows_.size(); ++i) {
        const Row &r = rows_[i];
        if (!rowIds.contains(r.id) || !rowLock(r)) continue;
        if (!firstKey) firstKey = r.playlistKey;
        if (rowLock(r) == 3) {
            hours.insert(r.playlistId);
            if (info.isEmpty()) info = hourLocks_.value(r.playlistId);
            continue;
        }
        if (info.isEmpty()) info = r.lockInfo;
        rowsLocked << r.id;
        if (r.lock == 2) {                                   // az egész sorrend egyben oldódik fel
            for (int k = i - 1; k >= 0 && rows_[k].lock == 2; --k) rowsLocked << rows_[k].id;
            for (int k = i + 1; k < rows_.size() && rows_[k].lock == 2; ++k) rowsLocked << rows_[k].id;
        }
    }
    int target = playlistId;
    if (!target && at >= 0 && !rows_.isEmpty()) target = (at > 0 ? rows_[std::min<int>(at, int(rows_.size())) - 1] : rows_[0]).playlistId;
    if (hourLocks_.contains(target)) {
        hours.insert(target);
        if (info.isEmpty()) info = hourLocks_.value(target);
        if (!firstKey) firstKey = db_->playlistKeyOf(target);
    }
    if (at > 0 && at < rows_.size() && rows_[at - 1].lock == 2 && rows_[at].lock == 2) {
        for (int k = at - 1; k >= 0 && rows_[k].lock == 2; --k) rowsLocked << rows_[k].id;
        for (int k = at; k < rows_.size() && rows_[k].lock == 2; ++k) rowsLocked << rows_[k].id;
        *between = {rows_[at - 1].id, rows_[at].id};
        *betweenInfo = rows_[at].lockInfo;
        if (info.isEmpty()) info = *betweenInfo;
        if (!firstKey) firstKey = rows_[at].playlistKey;
    }
    QVector<int> before;
    for (const Row &r : std::as_const(rows_)) before << r.id;
    int answer = lockAnswer_;
    bool keep = true;
    if (!answer) {
        UnlockDialog dlg(problem, info, what, !hours.isEmpty(), this);
        dlg.exec();
        answer = dlg.answer();
        keep = dlg.keepLocked();
        QVector<int> after;
        for (const Row &r : std::as_const(rows_)) after << r.id;
        if (answer > 0 && before != after) {
            say(TR("A playlist közben változott, a módosítás nem történt meg. Próbáld újra."), 10000);
            return false;
        }
    }
    if (answer <= 0) return false;
    if (!Access::allow(Access::Unlock, what, true)) return false;
    QSet<QDate> days;
    if (firstKey) days.insert(eter::keyDate(firstKey));
    for (int h : std::as_const(hours)) days.insert(eter::keyDate(db_->playlistKeyOf(h)));
    for (const QDate &d : std::as_const(days)) saveDayVersion(d, QStringLiteral("locked"), what);
    elog::info(QStringLiteral("Zárolás"), QStringLiteral("%1 zárolt részt módosított (%2): %3").arg(lockWho(), problem, what));
    if (answer == 2 || !keep) {
        *between = {0, 0};
        db_->setEntriesLocked(rowsLocked, 0, {});
        for (Row &r : rows_)
            if (rowsLocked.contains(r.id)) {
                r.lock = 0;
                r.lockInfo.clear();
            }
        for (int h : std::as_const(hours)) db_->setHourLocked(h, false, {});
        loadHourLocks();
    }
    return true;
}

// ---------------------------------------------------------------- a nap adatként, változatok

DayPlan MainWindow::captureDay(const QDate &date)
{
    DayPlan plan;
    plan.date = date;
    const int base = date.toString("yyyyMMdd").toInt() * 100, nowKey = eter::keyOf(eter::now());
    const QSet<int> generated = db_->generatedHours(date);
    const QHash<int, QString> locked = db_->lockedHours(date);
    const QHash<int, int> reserved = db_->reservedHours(date);
    for (int s = 0; s < eter::daySlots(date); ++s) {
        if (!eter::slotExists(date, s) || base + s < nowKey) continue;
        PlanHour h;
        h.generated = generated.contains(s);
        h.locked = locked.contains(s);
        h.lockInfo = locked.value(s);
        h.empty = reserved.value(s) == -1;
        if (const Program *p = programById(reserved.value(s))) h.program = p->name;
        plan.hours.insert(s, h);
    }
    QVector<int> ids;
    for (const Row &r : std::as_const(rows_))
        if (r.playlistKey >= base && r.playlistKey <= base + 24) ids << r.id;
    QHash<int, QVector<Entry>> aside;                        // műsor → a félretett eredeti
    for (const Program &p : std::as_const(programs_))
        if (p.status == QLatin1String("planned"))
            for (const Entry &e : db_->asideEntries(p.id))
                if (e.playlistKey >= base && e.playlistKey <= base + 24) {
                    aside[p.id].push_back(e);
                    ids << e.id;
                }
    const QHash<int, int> camps = db_->adEntryCampaigns(ids);
    const QHash<int, qint64> dues = db_->adEntryDue(ids);
    QSet<int> adGroups;
    for (const Row &r : std::as_const(rows_))
        if (r.groupId && camps.contains(r.id)) adGroups.insert(r.groupId);
    for (const auto &list : std::as_const(aside))
        for (const Entry &e : list)
            if (e.groupId && camps.contains(e.id)) adGroups.insert(e.groupId);
    auto add = [&](const Row &r) {
        auto it = plan.hours.find(r.playlistKey - base);
        if (it == plan.hours.end()) return;
        PlanRow x;
        x.itemId = ownItem(r);
        x.path = r.item.path;
        x.title = r.item.title;
        x.artist = r.item.artist;
        x.airMs = r.item.airMs();                            // mint a beolvasott soroké és az ütemezőé
        if (r.fixedRaw.isValid()) x.fixS = int(eter::keyStart(r.playlistKey).secsTo(r.fixedRaw));
        x.trans = r.trans.withoutAdjust().toString();
        x.group = r.groupId;
        x.groupName = r.groupName;
        x.overlay = r.overlay;
        x.overlayMs = r.overlayOffsetMs;
        x.overlayDb = r.overlayDuckDb;
        x.note = r.note;
        x.parked = r.parked && r.trans.adjust != ClockTrans::Out;
        x.lock = r.lock;
        x.lockInfo = r.lockInfo;
        x.rot = r.rot;
        x.scheduled = r.scheduled;
        x.ad = camps.contains(r.id) || (r.groupId && adGroups.contains(r.groupId));
        x.campaign = camps.value(r.id);
        x.due = dues.value(r.id);
        it->rows.push_back(x);
    };
    auto addAside = [&](int program) {
        for (const Entry &e : aside.take(program)) add(makeRow(e));
    };
    QHash<int, PlanProgram> progs;
    for (const Row &r : std::as_const(rows_)) {
        if (r.playlistKey < base || r.playlistKey > base + 24) continue;
        if (r.programId) {
            addAside(r.programId);
            const Program *p = programById(r.programId);
            if (p && p->status == QLatin1String("planned")) {
                PlanProgram &x = progs[p->id];
                if (x.items.isEmpty()) x = {p->name, p->startAt, {}, p->set.toJson()};
                x.items << r.item.id;
            }
            continue;
        }
        if (r.state != Row::Pending && r.state != Row::Cued && r.state != Row::Playing) continue;
        if (r.trans.filler || r.trans.adjust == ClockTrans::In) continue;   // a program töltelékei nem részei a tervnek
        add(r);
    }
    for (int p : aside.keys()) addAside(p);
    for (auto it = progs.cbegin(); it != progs.cend(); ++it)
        if (eter::local(it->start).date() == date) plan.programs.push_back(*it);
    std::sort(plan.programs.begin(), plan.programs.end(), [](const PlanProgram &a, const PlanProgram &b) { return a.start < b.start; });
    return plan;
}

int MainWindow::saveDayVersion(const QDate &date, const QString &kind, const QString &label)
{
    if (!date.isValid() || date < eter::now().date() || playoutHeld_) return 0;
    const DayPlan plan = captureDay(date);
    if (kind != QLatin1String("manual")
        && std::none_of(plan.hours.cbegin(), plan.hours.cend(), [](const PlanHour &h) { return !h.rows.isEmpty() || !h.program.isEmpty(); })) return 0;
    LogVersion v;
    v.date = date;
    v.kind = kind;
    v.label = label.left(200);
    v.who = kind == QLatin1String("first") ? QString() : undoWho_.isEmpty() ? lockWho() : undoWho_.section(QLatin1Char('|'), 0, 0);
    return db_->addLogVersion(v, plan.toData());
}

// Az ütemező újragenerálása előtt: az érintett napok mostani állapota változatként marad meg.
void MainWindow::beforeRegenerate(const QVector<int> &keys, int fromKey)
{
    QSet<QDate> days;
    int only = keys.size() == 1 ? keys.first() : 0;
    for (int k : keys) days.insert(eter::keyDate(k));
    if (keys.isEmpty())
        for (const Row &r : std::as_const(rows_))
            if (r.playlistKey >= fromKey) days.insert(eter::keyDate(r.playlistKey));
    for (const QDate &d : std::as_const(days)) saveDayVersion(d, QStringLiteral("regen"), only ? eter::keyHourName(only) : QString());
}

// A nap első teljes generálása is megmarad (amint minden sémával rendelkező órája kész).
void MainWindow::noteFirstVersions()
{
    QSet<QDate> days;
    for (const Row &r : std::as_const(rows_))
        if (r.state == Row::Pending && r.playlistKey > 0) days.insert(eter::keyDate(r.playlistKey));
    for (const QDate &d : std::as_const(days)) {
        if (d <= eter::now().date() || firstSaved_.contains(d)) continue;
        const QSet<int> done = db_->generatedHours(d);
        const QHash<int, int> held = db_->reservedHours(d);
        const QHash<int, QString> locked = db_->lockedHours(d);
        bool all = true;
        for (int s = 0; s < eter::daySlots(d) && all; ++s)
            if (eter::slotExists(d, s) && !done.contains(s) && !held.contains(s) && !locked.contains(s) && db_->clockAt(d, eter::slotHour(d, s)) > 0) all = false;
        if (!all) continue;
        firstSaved_.insert(d);
        const QVector<LogVersion> have = db_->logVersions(d);
        if (std::any_of(have.cbegin(), have.cend(), [](const LogVersion &v) { return v.kind == QLatin1String("first"); })) continue;
        saveDayVersion(d, QStringLiteral("first"), {});
    }
}

// Órák tartalmának cseréje (visszaállítás vagy beolvasás). A folyó órában a szóló és a betöltött elem marad.
MainWindow::PlanResult MainWindow::applyDayPlan(const DayPlan &plan, const QSet<int> &want, bool import)
{
    PlanResult res;
    if (playoutHeld_) {
        res.notes << TR("Ez a gép most csak olvassa az adatbázist.");
        return res;
    }
    const QDate date = plan.date;
    const int base = date.toString("yyyyMMdd").toInt() * 100, nowKey = eter::keyOf(eter::now());
    QVector<int> slots_;
    for (int s : want)
        if (plan.hours.contains(s) && base + s >= nowKey) slots_ << s;
    std::sort(slots_.begin(), slots_.end());
    ++lockPass_;
    struct Pass { int &n; ~Pass() { --n; } } pass{lockPass_};
    // A cserélt órákba eső védett műsor előbb kikerül, az eredeti visszajön (a futó műsor marad).
    const QVector<AdCampaign> campaigns = import ? QVector<AdCampaign>() : db_->adCampaigns();
    const QVector<Program> progs = programs_;
    for (const Program &p : progs) {
        bool hit = false;
        for (int s : std::as_const(slots_)) {
            const qint64 a = eter::slotStart(date, s).toSecsSinceEpoch();
            hit = hit || (p.startAt < a + 3600 && p.endAt > a);
        }
        if (!hit) continue;
        if (p.status == QLatin1String("running")) {
            slots_.removeIf([&](int s) {
                const qint64 a = eter::slotStart(date, s).toSecsSinceEpoch();
                return p.startAt < a + 3600 && p.endAt > a;
            });
            res.notes << TR("A(z) „%1” védett műsor most szól, az órái nem változtak.").arg(p.name);
        } else {
            restoreProgram(p.id);
        }
    }
    {
        Database::Batch batch(db_);
        persistOrder();
        for (int s : std::as_const(slots_)) {
            PlanHour h = plan.hours.value(s);
            const int key = base + s, pl = db_->playlistFor(date, s);
            if (key == nowKey) {
                // A folyó órában a már szóló és betöltött elemekig a terv is lement.
                QSet<int> live;
                for (const Row &r : std::as_const(rows_))
                    if (r.state == Row::Playing || r.state == Row::Cued) live.insert(r.item.id);
                for (int i = int(h.rows.size()) - 1; i >= 0; --i)
                    if (h.rows[i].itemId && live.contains(h.rows[i].itemId)) {
                        h.rows.remove(0, i + 1);
                        break;
                    }
            }
            // A várakozó sorok kikerülnek a listából; ami kell belőlük, visszakerül.
            QVector<Row> pend;
            for (int i = int(rows_.size()) - 1; i >= 0; --i)
                if (rows_[i].playlistId == pl && rows_[i].state == Row::Pending && !rows_[i].programId) {
                    pend.prepend(rows_[i]);
                    rows_.remove(i);
                }
            QVector<int> ids;
            for (const Row &r : std::as_const(pend)) ids << r.id;
            const QHash<int, int> camps = db_->adEntryCampaigns(ids);
            const QHash<int, qint64> dues = db_->adEntryDue(ids);
            QSet<int> adGroups;
            for (const Row &r : std::as_const(pend))
                if (r.groupId && camps.contains(r.id)) adGroups.insert(r.groupId);
            const QList<int> adsHere = camps.values();
            // A kampányok blokkjai és a kérések: mindig a mostaniak maradnak.
            struct Block { QVector<Row> rows; qint64 atMs = 0; bool ad = true; };
            QVector<Block> blocks;
            QVector<Row> pool;
            qint64 t = 0;
            for (const Row &r : std::as_const(pend)) {
                if (r.fixedRaw.isValid()) t = std::max<qint64>(t, eter::keyStart(key).msecsTo(r.fixedRaw));
                const bool ad = camps.contains(r.id) || (r.groupId && adGroups.contains(r.groupId));
                if (ad && r.groupId && !blocks.isEmpty() && blocks.last().ad && blocks.last().rows.last().groupId == r.groupId) blocks.last().rows << r;
                else if (ad || requestEntries_.contains(r.id) || requestJingles_.contains(r.id)) {
                    Block b;
                    b.rows << r;
                    b.ad = ad;
                    b.atMs = dues.value(r.id) > 0 ? std::max<qint64>(0, (dues.value(r.id) - eter::keyStart(key).toSecsSinceEpoch()) * 1000) : t;
                    blocks << b;
                } else pool << r;
                if (!r.overlay && !r.parked) t += rowAirMs(r);
            }
            QVector<Row> out;
            QHash<int, int> groups;
            QSet<int> usedIds;
            int nextAd = 0, planAd = 0;
            for (const PlanRow &p : h.rows) {
                if (p.ad) {
                    if (p.group && p.group == planAd) continue;       // a blokk további szpotjai
                    planAd = p.group;
                    while (nextAd < blocks.size() && !blocks[nextAd].ad) ++nextAd;
                    if (nextAd < blocks.size()) {
                        out += blocks[nextAd].rows;
                        blocks.removeAt(nextAd);
                    } else if (!import) {
                        // A blokk azóta kikerült (például az óra törlésével): visszajön, amelyik kampány még érvényes, és ebben az órában nincs más adása.
                        QVector<PlanRow> spots;
                        bool any = false;
                        for (const PlanRow &x : std::as_const(h.rows)) {
                            if (!x.ad || x.group != p.group || (!p.group && &x != &p)) continue;
                            if (x.campaign) {
                                const auto c = std::find_if(campaigns.cbegin(), campaigns.cend(), [&](const AdCampaign &k) { return k.id == x.campaign; });
                                if (c == campaigns.cend() || !c->activeOn(date) || adsHere.contains(x.campaign) || !db_->item(x.itemId).id) continue;
                                any = true;
                            }
                            spots << x;
                        }
                        const int gid = any && p.group ? db_->nextGroupId() : 0;
                        for (const PlanRow &x : std::as_const(spots)) {
                            if (!any || !db_->item(x.itemId).id) break;
                            const Entry e = db_->addEntry(pl, x.itemId, QStringLiteral("scheduler"), x.fixS, gid, x.groupName);
                            if (!e.id) continue;
                            if (!x.trans.isEmpty()) db_->setEntryTrans(e.id, ClockTrans::fromString(x.trans));
                            if (!x.note.isEmpty()) db_->setEntryNote(e.id, x.note);
                            if (x.campaign) db_->markAdEntry(e.id, x.campaign, x.due);
                            Row row = makeRow(e);
                            row.trans = ClockTrans::fromString(x.trans);
                            row.note = x.note;
                            out << row;
                            ++res.added;
                        }
                    }
                    continue;
                }
                planAd = 0;
                int item = p.itemId && db_->item(p.itemId).id ? p.itemId : p.path.isEmpty() ? 0 : db_->itemIdByPath(p.path);
                if (!item) {
                    ++res.lost;
                    if (res.lost <= 5) res.notes << TR("Már nincs a hangtárban: %1").arg(p.title);
                    continue;
                }
                int gid = 0;
                if (p.group) {
                    if (!groups.contains(p.group)) groups.insert(p.group, db_->nextGroupId());
                    gid = groups.value(p.group);
                }
                const ClockTrans trans = ClockTrans::fromString(p.trans);
                Row row;
                for (const Row &r : std::as_const(pool))
                    if (r.item.id == item && !usedIds.contains(r.id) && (import || r.scheduled == p.scheduled)) {
                        row = r;
                        break;
                    }
                if (row.id) {
                    usedIds.insert(row.id);
                    db_->setEntryGroup(row.id, gid, gid ? p.groupName : QString());
                    if (row.trans.toString() != trans.toString()) db_->setEntryTrans(row.id, trans);
                    if (row.note != p.note) db_->setEntryNote(row.id, p.note);
                    if (row.parked != p.parked) db_->setEntryParked(row.id, p.parked);
                    if (row.overlay != p.overlay || row.overlayOffsetMs != p.overlayMs || row.overlayDuckDb != p.overlayDb)
                        db_->setEntryOverlay(row.id, p.overlay, p.overlayMs, p.overlayDb);
                    db_->setEntryFixedStart(row.id, p.fixS);
                    ++res.kept;
                } else {
                    const Entry e = db_->addEntry(pl, item, p.scheduled ? QStringLiteral("scheduler") : QStringLiteral("manual"), p.fixS, gid, p.groupName);
                    if (!e.id) {
                        ++res.lost;
                        continue;
                    }
                    row = makeRow(e);
                    if (!import && row.rot != p.rot) setRowItem(row, row.item, p.rot ? 1 : 0);
                    if (!trans.isPlain()) db_->setEntryTrans(e.id, trans);
                    if (!p.note.isEmpty()) db_->setEntryNote(e.id, p.note);
                    if (p.parked) db_->setEntryParked(e.id, true);
                    if (p.overlay) db_->setEntryOverlay(e.id, true, p.overlayMs, p.overlayDb);
                    ++res.added;
                }
                if (row.lock != p.lock || row.lockInfo != p.lockInfo) db_->setEntriesLocked({row.id}, p.lock, p.lockInfo);
                row.groupId = gid;
                row.groupName = gid ? p.groupName : QString();
                row.trans = trans;
                row.note = p.note;
                row.parked = p.parked;
                row.overlay = p.overlay;
                row.overlayOffsetMs = p.overlay ? p.overlayMs : 0;
                row.overlayDuckDb = p.overlay ? p.overlayDb : 0;
                row.lock = p.lock;
                row.lockInfo = p.lockInfo;
                row.fixedRaw = p.fixS >= 0 ? eter::keyStart(key).addSecs(p.fixS) : QDateTime();
                row.fixedAt = {};
                if (row.fixedRaw.isValid()) applyHardTime(row);
                out << row;
            }
            // Amelyik reklámblokknak (vagy kérésnek) nincs helye a tervben, az az eredeti időpontja közelébe kerül.
            for (const Block &b : std::as_const(blocks)) {
                qint64 at = 0;
                int i = 0;
                for (; i < out.size(); ++i) {
                    if (out[i].fixedRaw.isValid()) {
                        const qint64 fx = eter::keyStart(key).msecsTo(out[i].fixedRaw);
                        if (fx > b.atMs) break;
                        at = std::max(at, fx);
                    }
                    const qint64 ms = out[i].overlay || out[i].parked ? 0 : rowAirMs(out[i]);
                    if (at + ms / 2 >= b.atMs && !out[i].fixedRaw.isValid()) break;
                    at += ms;
                }
                while (i > 0 && i < out.size()
                       && (out[i].overlay || (out[i].groupId && out[i].groupId == out[i - 1].groupId) || (out[i].lock == 2 && out[i - 1].lock == 2))) ++i;
                for (int k = 0; k < b.rows.size(); ++k) out.insert(i + k, b.rows[k]);
            }
            for (const Row &r : std::as_const(pool))
                if (!usedIds.contains(r.id)) {
                    dropTimedEntry(r.id);
                    db_->deleteEntry(r.id);
                    ++res.removed;
                }
            int at = int(rows_.size());
            while (at > 0 && rows_[at - 1].playlistKey > key) --at;
            at = std::max(at, firstMovable());
            for (int k = 0; k < out.size(); ++k) rows_.insert(at + k, out[k]);
            if (!import) db_->setHourLocked(pl, h.locked, h.lockInfo);
            const int res0 = db_->hourReserved(pl);
            if (res0 <= 0 && (res0 == -1) != (h.empty && out.isEmpty())) db_->setHourReserved(pl, h.empty && out.isEmpty() ? -1 : 0);
            if ((!out.isEmpty() || h.generated) && !db_->playlistGenerated(pl)) db_->markGenerated(pl, db_->clockAt(eter::keyStart(key)));
            else if (!h.generated && out.isEmpty() && key > nowKey) db_->deleteSchedulerEntriesAt(key);       // nem volt generálva: újra annak számít
            ++res.hours;
        }
        loadHourLocks();
        persistOrder();
    }
    reconcile();
    updateStartTimes();
    for (const PlanProgram &p : plan.programs) {
        const QDateTime start = eter::local(p.start);
        if (start.date() != date || !slots_.contains(eter::slotOf(start))) continue;
        ProgramSpec spec;
        spec.name = p.name;
        spec.start = start;
        spec.items = p.items;
        spec.set = GuardSettings::fromJson(p.settings);
        QString err;
        if (insertProgram(spec, &err)) ++res.programs;
        else res.notes << TR("A(z) „%1” védett műsor nem került be: %2").arg(p.name, err);
    }
    dropUndo();
    reconcile();
    refreshTable();
    if (plPage_) plPage_->dayDataChanged();
    return res;
}

QString MainWindow::PlanResult::text() const
{
    QStringList out{TR("%1 óra, %2 új elem, %3 maradt, %4 kikerült").arg(hours).arg(added).arg(kept).arg(removed)};
    if (programs) out << TR("%1 védett műsor").arg(programs);
    if (lost) out << TR("%1 elem kimaradt").arg(lost);
    return out.join(QStringLiteral(", ")) + (notes.isEmpty() ? QString() : QStringLiteral(". ") + notes.join(QStringLiteral(" ")));
}

QString MainWindow::restoreVersion(int versionId, const QSet<int> &want)
{
    const DayPlan plan = DayPlan::fromData(db_->logVersionData(versionId));
    if (!plan.date.isValid()) return TR("Ez a változat nem olvasható.");
    saveDayVersion(plan.date, QStringLiteral("restore"), {});
    const PlanResult r = applyDayPlan(plan, want, false);
    elog::info(QStringLiteral("Változatok"), QStringLiteral("%1: %2 visszaállítva: %3").arg(lockWho(), plan.date.toString(Qt::ISODate), r.text()));
    return r.text();
}

QString MainWindow::installImport(const DayPlan &plan, const QSet<int> &want, const QString &fileName)
{
    saveDayVersion(plan.date, QStringLiteral("import"), fileName);
    DayPlan day = plan;
    const QString info = lockInfoJson(fileName);
    for (PlanHour &h : day.hours)
        for (PlanRow &r : h.rows)
            if (r.lock && r.lockInfo.isEmpty()) r.lockInfo = info;
    const PlanResult r = applyDayPlan(day, want, true);
    elog::info(QStringLiteral("Log beolvasása"), QStringLiteral("%1: %2 → %3: %4").arg(lockWho(), fileName, plan.date.toString(Qt::ISODate), r.text()));
    return r.text();
}

void MainWindow::openVersionsDialog(const QDate &date)
{
    VersionsDialog dlg(db_, date, this);
    dlg.current = [this](const QDate &d) { return captureDay(d); };
    dlg.save = [this](const QDate &d, const QString &label) { return saveDayVersion(d, QStringLiteral("manual"), label) > 0; };
    dlg.restore = [this](int id, const QSet<int> &want) { return restoreVersion(id, want); };
    dlg.reload();
    dlg.exec();
}

void MainWindow::openLogImport(const QDate &date, const QString &path)
{
    if (playoutHeld_) {
        say(TR("Ez a gép most csak olvassa az adatbázist."), 8000);
        return;
    }
    LogImportDialog dlg(db_, &ext_, date, this);
    dlg.current = [this](const QDate &d) { return captureDay(d); };
    dlg.install = [this](const DayPlan &p, const QSet<int> &want, const QString &name) { return installImport(p, want, name); };
    if (!path.isEmpty()) dlg.loadFile(path);
    if (dlg.exec() == QDialog::Accepted) say(TR("Log beolvasva: %1").arg(dlg.result()), 12000);
}
