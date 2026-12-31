// Védett műsorok: egy playlist-blokk, amelyet fix pont, időzítés és az automatikus igazítás nem bont meg, több órán át
// is. Beillesztéskor a lefedett órák eredeti műsora félre kerül (playlist_entries.aside), és visszaállítható; a lefedett
// órák foglaltak (playlists.reserved), az ütemező nem készíti el őket. A műsor állása folyamatosan mentődik, így
// újraindítás után onnan folytatható, ahol a pontos idő szerint tartana.
#include "Theme.h"
#include "core/ErrorLog.h"
#include "core/StationTime.h"
#include "i18n.h"
#include "ui/Library.h"
#include "ui/MainWindow.h"
#include "ui/PlayerWidget.h"
#include "ui/PlaylistEditorPage.h"
#include "ui/PlaylistTable.h"
#include "ui/ProgramDialog.h"
#include "ui/ProgramProgress.h"
#include "ui/TimedEventsPage.h"

#include <QCheckBox>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLabel>
#include <QMenu>
#include <QMessageBox>
#include <QPainter>
#include <QPushButton>
#include <QTableWidget>
#include <QTimer>
#include <QVBoxLayout>

namespace {
const QString kRunning = QStringLiteral("running"), kPlanned = QStringLiteral("planned");
constexpr qint64 kEdgeS = 30;                       // ennyi eltérésig számít az óra teljesen lefedettnek

QString json(const QJsonObject &o) { return QString::fromUtf8(QJsonDocument(o).toJson(QJsonDocument::Compact)); }
QString json(const QJsonArray &a) { return QString::fromUtf8(QJsonDocument(a).toJson(QJsonDocument::Compact)); }

struct SavedItem { int entry = 0, item = 0; qint64 ms = 0; QString title; };
struct Progress {
    qint64 basis = 0;                               // a műsor eleje: ehhez képest tart ott, ahol a pontos idő szerint kell (ms)
    QVector<SavedItem> items;
    int cur = 0;                                    // a szóló elem sora, és hol tart
    qint64 pos = 0, at = 0;
};
Progress readProgress(const QString &s)
{
    Progress p;
    const QJsonObject o = QJsonDocument::fromJson(s.toUtf8()).object();
    p.basis = qint64(o.value("basis").toDouble());
    p.cur = o.value("cur").toInt();
    p.pos = qint64(o.value("pos").toDouble());
    p.at = qint64(o.value("at").toDouble());
    for (const QJsonValue &v : o.value("items").toArray()) {
        const QJsonArray a = v.toArray();
        p.items.push_back({a.at(0).toInt(), a.at(1).toInt(), qint64(a.at(2).toDouble()), a.at(3).toString()});
    }
    return p;
}
QString writeProgress(const Progress &p)
{
    QJsonArray items;
    for (const SavedItem &i : p.items) items.push_back(QJsonArray{i.entry, i.item, double(i.ms), i.title});
    return json(QJsonObject{{"basis", double(p.basis)}, {"cur", p.cur}, {"pos", double(p.pos)}, {"at", double(p.at)}, {"items", items}});
}
// Az utolsó percekbe eső fix pont és időzítés nem marad ki: megvárja a műsor végét (például hírek 1-2 perccel a vége előtt).
qint64 waitFrom(const Program &p) { return p.endAt - std::min<qint64>(300, (p.endAt - p.startAt) / 4); }
QString clockText(const QDateTime &t) { return t.toString(QStringLiteral("HH:mm:ss")); }
}

// ---------------------------------------------------------------- haladási sáv

ProgramProgress::ProgramProgress(QWidget *parent) : QWidget(parent) { setFixedHeight(8); }

void ProgramProgress::set(const QVector<double> &marks, double done)
{
    if (marks == marks_ && std::abs(done - done_) < 0.0004) return;
    marks_ = marks;
    done_ = done;
    update();
}

void ProgramProgress::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    const QRectF r = QRectF(rect()).adjusted(0, 1, 0, -1);
    p.setPen(Qt::NoPen);
    p.setBrush(theme::c("#2a3440"));
    p.drawRoundedRect(r, 3, 3);
    p.setBrush(theme::c("#5cb0ff"));
    if (done_ > 0) p.drawRoundedRect(QRectF(r.left(), r.top(), std::max(6.0, r.width() * std::clamp(done_, 0.0, 1.0)), r.height()), 3, 3);
    p.setBrush(theme::c("#0f1114"));
    for (double m : marks_)
        if (m > 0 && m < 1) p.drawRect(QRectF(r.left() + r.width() * m - 1, 0, 2, height()));
}

// ---------------------------------------------------------------- adatok

qint64 MainWindow::programItemMs(const Item &it, bool natural)
{
    return natural && it.durationMs > 0 ? it.durationMs : it.airMs();
}

void MainWindow::loadPrograms() { programs_ = db_->openPrograms(); }

const Program *MainWindow::programById(int id) const
{
    if (id <= 0) return nullptr;
    for (const Program &p : programs_)
        if (p.id == id) return &p;
    return nullptr;
}

// A műsor sora: a csoportja (blokkja) szerint. Természetes lejátszásnál a sor saját elemmásolatán a pontok a teljes
// fájlra állnak, így a hossz, a kezdési idők és az átmenet számítása is ezt követi (a hangtár eleme nem változik).
void MainWindow::protectRow(Row &r) const
{
    r.programId = 0;
    r.guarded = r.natural = false;
    if (!r.groupId || programs_.isEmpty()) return;
    for (const Program &p : programs_) {
        if (p.groupId != r.groupId) continue;
        r.programId = p.id;
        r.guarded = p.set.protect;
        r.natural = p.set.natural && r.item.durationMs > 0 && !r.item.path.contains(QLatin1String("://"));
        if (p.set.noStretch) r.trans.noStretch = true;
        if (r.natural) {
            Item &it = r.item;
            it.cueInMs = it.cueOutMs = it.mixOutMs = it.userMixOutMs = it.mixInMs = 0;
            it.trans.out = QStringLiteral("after");
        }
        return;
    }
}

void MainWindow::applyReservations()
{
    for (const Program &p : std::as_const(programs_)) {
        const QDateTime from = eter::local(p.startAt), to = eter::local(p.endAt);
        for (QDateTime h = eter::hourStart(from); h < to; h = h.addSecs(3600)) {
            if (h > from && h.addSecs(3600 - kEdgeS) > to) break;        // az utolsó, részben lefedett óra a normál műsoré is
            const int pl = db_->playlistFor(h);
            if (db_->hourReserved(pl) == 0) db_->setHourReserved(pl, p.id);
        }
    }
}

const Program *MainWindow::programAt(const QDateTime &t) const
{
    const qint64 s = t.toSecsSinceEpoch();
    for (const Program &p : programs_)
        if (p.set.protect && s >= p.startAt && s < waitFrom(p) && !(p.status == kPlanned && eter::now().toSecsSinceEpoch() > p.startAt + 120)) return &p;
    return nullptr;
}

bool MainWindow::programHold() const
{
    if (programResume_) return true;
    for (const Program &p : programs_) {
        if (p.status != kRunning || !p.set.protect) continue;
        for (const Row &r : rows_)
            if (r.programId == p.id && (r.live() || (r.state == Row::Playing && r.player >= 0 && !leaving(r.player)))) return true;
    }
    return false;
}

// ---------------------------------------------------------------- beillesztés, visszaállítás

int MainWindow::insertProgram(ProgramSpec spec, QString *err)
{
    auto fail = [err](const QString &t) {
        if (err) *err = t;
        return 0;
    };
    if (playoutHeld_) return fail(TR("Ez a gép most csak olvassa az adatbázist."));
    QVector<Item> items;
    qint64 len = 0;
    for (int id : std::as_const(spec.items)) {
        const Item it = db_->item(id);
        if (!it.id) continue;
        if (it.durationMs <= 0) return fail(TR("„%1” hossza nem ismert, ezért a műsor vége nem számolható.").arg(it.title));
        items << it;
        len += programItemMs(it, spec.set.natural);
    }
    if (items.isEmpty()) return fail(TR("A műsorban nincs elem."));
    const QDateTime now = eter::now(), start = eter::local(spec.start.toSecsSinceEpoch());
    if (start <= now) return fail(TR("A műsor kezdete már elmúlt; adj meg egy későbbi időpontot."));
    QDateTime end = start.addMSecs(len);
    for (const Program &p : std::as_const(programs_))
        if (start.toSecsSinceEpoch() < p.endAt && end.toSecsSinceEpoch() > p.startAt)
            return fail(TR("Ütközik ezzel: „%1” (%2 – %3).").arg(p.name, eter::local(p.startAt).toString(QStringLiteral("MM. dd. HH:mm")), clockText(eter::local(p.endAt))));

    if (!lockPass_) {                                        // zárolt óra: előbb fel kell oldani
        for (QDateTime h = eter::hourStart(start); h < end; h = h.addSecs(3600))
            if (db_->lockedHours(h.date()).contains(eter::slotOf(h)))
                return fail(TR("A(z) %1 óra zárolt: előbb oldd fel (Napló → Generált napok).").arg(eter::keyHourName(eter::keyOf(h))));
    }

    // A lefedett, még el nem készült órák előbb elkészülnek: így az eredetijük is visszaállítható, és a reklámjaik megvannak.
    {
        QVector<QDateTime> hours;
        for (QDateTime h = eter::hourStart(start); h < end; h = h.addSecs(3600)) hours << h;
        if (scheduler_.generateHours(hours, now, false).entries > 0) syncRowsFromDb();
    }

    Database::Batch batch(db_);
    const int startKey = eter::keyOf(start);
    const int startPl = db_->playlistFor(start);
    Program p;
    p.groupId = db_->nextGroupId();
    p.name = spec.name.trimmed().isEmpty() ? items.first().title : spec.name.trimmed();
    p.startAt = start.toSecsSinceEpoch();
    p.endAt = end.toSecsSinceEpoch();
    p.set = spec.set;
    if (!db_->saveProgram(p)) return fail(TR("A műsor nem menthető: az adatbázis most nem írható."));

    // Mi kerül félre: a kezdő órából, ami a kezdésre vagy utána jönne, és a teljesen lefedett órák minden sora.
    QVector<int> aside;
    QHash<int, QDateTime> nominal;                  // sor → mikor szólna eredetileg
    int index = -1, key = 0;
    QDateTime t;
    for (int i = firstMovable(); i < rows_.size(); ++i) {
        const Row &r = rows_[i];
        if (r.playlistKey < startKey) continue;
        const QDateTime hour = eter::keyStart(r.playlistKey);
        if (r.playlistKey > startKey && hour.addSecs(3600 - kEdgeS) > end) {
            if (index < 0) index = i;
            break;
        }
        if (key != r.playlistKey) {
            key = r.playlistKey;
            t = hour;
        }
        if (r.fixedRaw.isValid() && r.fixedRaw > t) t = r.fixedRaw;
        QDateTime at = t;
        if (r.playlistKey == eter::keyOf(now)) at = plannedStart_.value(r.id, t);
        nominal.insert(r.id, at);
        if (!r.overlay) t = t.addMSecs(rowAirMs(r));
        // Az órán belül véget érő műsor: ami utána szól, a helyén marad.
        if (r.playlistKey == startKey && eter::keyOf(end) == startKey && at.addMSecs(rowAirMs(r) / 2) >= end) {
            if (index < 0) index = i;
            break;
        }
        // A sor, amely már csak pár másodpercig szólna a műsor előtt, szintén félre kerül; onnantól az óra többi része is.
        if (index < 0 && at.addSecs(20) < start && r.playlistKey == startKey) continue;
        if (index < 0) index = i;
        aside << r.id;
    }
    if (index < 0) {
        index = int(rows_.size());
        while (index > firstMovable() && rows_[index - 1].playlistKey > startKey) --index;
    }

    // A reklámblokkok sorsa: a műsor elé és mögé, két elem közé, vagy a többivel együtt félre.
    struct Ad { QVector<Row> rows; QDateTime due; qint64 ms = 0; };
    QVector<Ad> ads;
    if (p.set.ads != GuardSettings::Skip) {
        const QSet<int> asideSet(aside.cbegin(), aside.cend());
        QSet<int> groups;
        for (const Row &r : std::as_const(rows_))
            if (asideSet.contains(r.id) && r.groupId && r.item.kind == QLatin1String("ad")) groups.insert(r.groupId);
        QHash<int, int> at;                          // csoport → hányadik blokk
        for (const Row &r : std::as_const(rows_)) {
            if (!asideSet.contains(r.id) || !(groups.contains(r.groupId) || r.item.kind == QLatin1String("ad"))) continue;
            if (r.groupId && at.contains(r.groupId)) {
                ads[at.value(r.groupId)].rows << r;
            } else {
                if (r.groupId) at.insert(r.groupId, int(ads.size()));
                ads.push_back({{r}, nominal.value(r.id), 0});
            }
            ads.last().ms += rowAirMs(r);
        }
    }
    QVector<int> adIds;
    for (const Ad &a : std::as_const(ads))
        for (const Row &r : a.rows) adIds << r.id;
    const QHash<int, int> positions = db_->entryPositions(adIds);
    const QHash<int, qint64> dues = db_->adEntryDue(adIds);
    QJsonArray moved;
    for (const Ad &a : std::as_const(ads))
        for (const Row &r : a.rows)
            moved.push_back(QJsonArray{r.id, r.playlistId, positions.value(r.id), r.groupId, r.groupName,
                                       r.fixedRaw.isValid() ? int(eter::keyStart(r.playlistKey).secsTo(r.fixedRaw)) : -1, double(dues.value(r.id))});

    // A félretett sorok ki a playlistből (a betöltött a lejátszóból is).
    {
        QSet<int> out(aside.cbegin(), aside.cend());
        QVector<int> park;
        for (int id : std::as_const(aside))
            if (!adIds.contains(id)) park << id;
        db_->setEntriesAside(park, p.id);
        QVector<Row> keep;
        int before = 0;
        for (int i = 0; i < rows_.size(); ++i) {
            const Row &r = rows_[i];
            if (!out.contains(r.id)) {
                keep << r;
                continue;
            }
            if (i < index) ++before;
            if (r.state == Row::Cued && r.player >= 0) players_[r.player]->eject();
        }
        rows_ = keep;
        index -= before;
    }

    // A műsor sorai és a reklámok az új helyükön.
    programs_ << p;
    std::sort(programs_.begin(), programs_.end(), [](const Program &a, const Program &b) { return a.startAt < b.startAt; });
    QVector<Row> block;
    QVector<QDateTime> joints;                       // a műsor elemei utáni pillanatok
    QDateTime at = start;
    const int offset = int(eter::keyStart(startKey).secsTo(start));
    for (int i = 0; i < items.size(); ++i) {
        Entry e = db_->addEntry(startPl, items[i].id, QStringLiteral("manual"), i == 0 ? offset : -1, p.groupId, p.name, false);
        if (!e.id) continue;
        if (i == 0) {
            e.trans.fixedMode = QStringLiteral("hard");
            db_->setEntryTrans(e.id, e.trans);
        }
        block << makeRow(e);
        at = at.addMSecs(programItemMs(items[i], p.set.natural));
        joints << at;
    }
    int endKey = 0;
    auto place = [&](Row r, int playlistId, int playlistKey, qint64 due) {
        if (r.fixedRaw.isValid()) db_->setEntryFixedStart(r.id, -1);
        r.fixedRaw = r.fixedAt = {};
        r.state = Row::Pending;
        r.player = -1;
        r.playlistId = playlistId;
        r.playlistKey = playlistKey;
        if (dues.value(r.id) > 0) db_->setAdDue(r.id, due);
        adDue_.remove(r.id);
        return r;
    };
    QVector<Row> first, last;
    if (p.set.ads == GuardSettings::Around) {
        const QDateTime middle = start.addMSecs(start.msecsTo(end) / 2);
        const int endPl = db_->playlistFor(end.addSecs(kEdgeS), &endKey);
        qint64 beforeMs = 0;
        // Óra elején kezdődő műsornál az előtte szóló reklám az előző órához tartozik (ha annak van még anyaga).
        int prePl = startPl, preKey = startKey;
        if (offset == 0 && index > 0 && index <= rows_.size() && rows_[index - 1].live() && rows_[index - 1].playlistKey == eter::keyOf(start.addSecs(-1)))
            prePl = rows_[index - 1].playlistId, preKey = rows_[index - 1].playlistKey;
        for (const Ad &a : std::as_const(ads))
            if (a.due < middle) beforeMs += a.ms;
        for (const Ad &a : std::as_const(ads))
            for (const Row &r : a.rows) {
                if (a.due < middle) first << place(r, prePl, preKey, start.addMSecs(-beforeMs).toSecsSinceEpoch());
                else last << place(r, endPl, endKey, end.toSecsSinceEpoch());
            }
    } else if (p.set.ads == GuardSettings::Between) {
        // Az esedékességéhez legközelebbi elemhatárra; a műsor sorai közé tartoznak, így együtt maradnak vele.
        QMap<int, QVector<Row>> after;
        for (const Ad &a : std::as_const(ads)) {
            int best = 0;
            for (int k = 1; k < joints.size(); ++k)
                if (std::llabs(joints[k].msecsTo(a.due)) < std::llabs(joints[best].msecsTo(a.due))) best = k;
            for (const Row &r : a.rows) {
                Row x = place(r, startPl, startKey, joints[best].toSecsSinceEpoch());
                x.groupId = p.groupId;
                x.groupName = p.name;
                db_->setEntryGroup(x.id, p.groupId, p.name);
                x.item = db_->item(x.item.id);
                protectRow(x);
                len += programItemMs(x.item, p.set.natural);
                after[best] << x;
            }
        }
        const QList<int> keys = after.keys();
        for (int k = int(keys.size()) - 1; k >= 0; --k) {      // hátulról, hogy a helyek ne csússzanak el
            int to = keys[k] + 1;
            for (const Row &r : after.value(keys[k])) block.insert(to++, r);
        }
        end = start.addMSecs(len);
    }
    for (Program &x : programs_)
        if (x.id == p.id) {
            x.endAt = end.toSecsSinceEpoch();
            x.moved = moved.isEmpty() ? QString() : json(moved);
            db_->saveProgram(x);
        }
    int to = index;
    for (const QVector<Row> *part : {&first, &block, &last})
        for (const Row &r : *part) rows_.insert(to++, r);
    applyReservations();
    persistOrder();
    undo_.clear();                                   // a korábbi lépések már nem illeszthetők a félretett sorokra
    redo_.clear();
    updateUndoActions();
    autoFixed_.clear();
    reconcile();
    refreshTable();
    elog::info(QStringLiteral("Védett műsor"), QStringLiteral("„%1” beillesztve: %2 – %3, %4 elem; félretéve %5 sor, áthelyezett reklám: %6")
                                                    .arg(p.name, start.toString(QStringLiteral("yyyy-MM-dd HH:mm:ss")), clockText(end)).arg(items.size())
                                                    .arg(aside.size() - adIds.size()).arg(adIds.size()));
    say(TR("„%1” bekerült védett műsorként: %2 – %3.").arg(p.name, start.toString(QStringLiteral("MM. dd. HH:mm:ss")), clockText(end)), 10000);
    return p.id;
}

// A még el nem indult műsor kivétele: a félretett sorok és az áthelyezett reklámok az eredeti helyükre kerülnek.
bool MainWindow::restoreProgram(int id)
{
    const Program *found = programById(id);
    if (!found || found->status != kPlanned) return false;
    Program p = *found;
    Database::Batch batch(db_);
    persistOrder();
    // Egy órán belüli műsor: a félretett sorok a műsor helyére, az utána következő (a helyén maradt) sor elé jönnek vissza.
    const int startKey = eter::keyOf(eter::local(p.startAt));
    int anchor = 0;
    {
        int last = -1;
        for (int i = 0; i < rows_.size(); ++i)
            if (rows_[i].programId == id) last = i;
        QSet<int> ads;                               // a műsor mögé tett reklám nem számít
        for (const QJsonValue &v : QJsonDocument::fromJson(p.moved.toUtf8()).array()) ads.insert(v.toArray().at(0).toInt());
        for (int i = last + 1; last >= 0 && i < rows_.size() && rows_[i].playlistKey == startKey && !anchor; ++i)
            if (!ads.contains(rows_[i].id)) anchor = rows_[i].id;
    }
    QSet<int> movedIds;
    for (const QJsonValue &v : QJsonDocument::fromJson(p.moved.toUtf8()).array()) {
        const QJsonArray a = v.toArray();
        const int entry = a.at(0).toInt();
        const Row *r = rowById(entry);
        if (!r || !(r->state == Row::Pending || r->state == Row::Cued)) continue;      // már szólt, vagy a kezelő kivette
        movedIds.insert(entry);
        db_->setEntryGroup(entry, a.at(3).toInt(), a.at(4).toString());
        db_->setEntryFixedStart(entry, a.at(5).toInt());
        if (a.at(6).toDouble() > 0) db_->setAdDue(entry, qint64(a.at(6).toDouble()));
        adDue_.remove(entry);
        db_->returnAside(entry, p.id, a.at(1).toInt(), a.at(2).toInt());
    }
    QVector<Row> keep;
    for (const Row &r : std::as_const(rows_)) {
        const bool out = movedIds.contains(r.id) || (r.programId == id && r.state != Row::Playing);
        if (!out) {
            keep << r;
            continue;
        }
        if (r.state == Row::Cued && r.player >= 0) players_[r.player]->eject();
        if (!movedIds.contains(r.id)) db_->deleteEntry(r.id);
    }
    rows_ = keep;
    QSet<int> back;
    for (const Entry &e : db_->asideEntries(id))
        if (e.playlistKey == startKey) back.insert(e.id);
    db_->restoreAside(id);
    db_->clearReservations(id);
    p.status = QStringLiteral("cancelled");
    db_->saveProgram(p);
    programs_.removeIf([id](const Program &x) { return x.id == id; });
    applyReservations();
    programEnding_.remove(id);
    syncRowsFromDb();
    if (anchor && !back.isEmpty()) {
        QVector<Row> restored, rest;
        for (const Row &r : std::as_const(rows_)) (back.contains(r.id) ? restored : rest) << r;
        int to = 0;
        while (to < rest.size() && rest[to].id != anchor) ++to;
        rows_ = rest.mid(0, to) + restored + rest.mid(to);
    }
    persistOrder();
    undo_.clear();
    redo_.clear();
    updateUndoActions();
    autoFixed_.clear();
    reconcile();
    refreshTable();
    elog::info(QStringLiteral("Védett műsor"), QStringLiteral("„%1” kivéve, az eredeti műsor visszaállítva").arg(p.name));
    say(TR("„%1” kikerült a playlistből, az eredeti műsor visszaállt.").arg(p.name), 10000);
    return true;
}

// ---------------------------------------------------------------- a műsor közben és után

// Ami a műsor után, a megadott pillanatban már elmúlt a normál műsorból (`from`-tól kezdve a sorok között). A tervezett
// vég utáni fix pont megvárja a műsort: attól folytatódik. Reklám nem marad ki, kivéve, ha a műsor így van beállítva.
QVector<int> MainWindow::missAfterProgram(int from, const QDateTime &end, const Program &p) const
{
    QVector<int> out;
    const QString &how = p.set.after;
    const QDateTime planned = std::min(eter::local(waitFrom(p)), end);
    const int endKey = eter::keyOf(end);
    int stop = int(rows_.size()), waiting = -1, nextFix = -1;
    for (int i = from; i < rows_.size(); ++i) {
        const Row &r = rows_[i];
        if (r.programId) {
            stop = i;                                // a következő műsor
            break;
        }
        if (!r.live()) continue;
        if (r.fixedAt.isValid() && !r.overlay && r.fixedAt >= planned.addSecs(-1)) {
            if (r.fixedAt <= end) waiting = i;
            else if (nextFix < 0) nextFix = i;
            if (how == QLatin1String("fix") && waiting >= 0) break;
        }
        if (r.playlistKey > endKey && nextFix >= 0) break;
    }
    int target = stop;                               // innen folytatódik a normál műsor
    if (how == QLatin1String("next")) {
        target = from;
    } else if (how == QLatin1String("fix")) {
        target = waiting >= 0 ? waiting : nextFix >= 0 ? nextFix : from;
    } else if (waiting >= 0) {
        target = waiting;
    } else {
        // A műsor órájának a műsor utáni sorai a tervezett végétől szólnának, a későbbi óráké az óra elejétől.
        // (Ha a műsor túlnyúlt volna az órán, a hamarabbi befejezéskor az óra félretett része jött vissza: az a kezdésétől.)
        const int startKey = eter::keyOf(eter::local(p.startAt)), planKey = eter::keyOf(eter::local(p.endAt));
        QDateTime t = endKey != startKey ? eter::keyStart(endKey) : planKey == startKey ? std::min(eter::local(p.endAt), end) : eter::local(p.startAt);
        for (int i = from; i < stop; ++i) {
            const Row &r = rows_[i];
            if (!r.live() || r.overlay || r.playlistKey < endKey) continue;
            if (r.playlistKey > endKey) {
                target = i;
                break;
            }
            if (r.fixedAt.isValid() && r.fixedAt > t) t = r.fixedAt;
            const qint64 ms = rowAirMs(r);
            // Az elem, amelynek még legalább a fele hátravan, elölről szól.
            if (t.addMSecs(ms / 2) >= end) {
                target = i;
                break;
            }
            t = t.addMSecs(ms);
        }
    }
    const QSet<int> adGroups = adGroupIds();
    for (int i = from; i < stop; ++i) {
        const Row &r = rows_[i];
        if (!r.live()) continue;
        const bool fixedInside = r.fixedAt.isValid() && r.fixedAt < planned && r.fixedAt.toSecsSinceEpoch() >= p.startAt;
        const bool ad = p.set.ads != GuardSettings::Skip && (r.item.kind == QLatin1String("ad") || (r.groupId && adGroups.contains(r.groupId)));
        if (i < target ? ((r.scheduled || r.fixedAt.isValid()) && !ad) : (fixedInside && !ad)) out << r.id;
    }
    return out;
}

void MainWindow::addProgramMissed(Program &p, const QDateTime &at, const QString &title, bool event)
{
    QJsonArray a = QJsonDocument::fromJson(p.missed.toUtf8()).array();
    a.push_back(QJsonArray{double(at.toSecsSinceEpoch()), title, event ? 1 : 0});
    p.missed = json(a);
    db_->saveProgram(p);
}

QStringList MainWindow::programMissedLines(const Program &p) const
{
    QMap<qint64, QStringList> all;
    for (const QJsonValue &v : QJsonDocument::fromJson(p.missed.toUtf8()).array()) {
        const QJsonArray a = v.toArray();
        const qint64 at = qint64(a.at(0).toDouble());
        all[at] << QStringLiteral("%1  %2 (%3)").arg(eter::local(at).toString(QStringLiteral("HH:mm")), a.at(1).toString(), a.at(2).toInt() ? TR("időzítés") : TR("fix pont"));
    }
    const QDateTime now = eter::now();
    for (const Entry &e : db_->asideEntries(p.id)) {
        if (e.fixedStartS < 0) continue;
        const QDateTime at = eter::keyStart(e.playlistKey).addSecs(e.fixedStartS);
        if (at <= now) all[at.toSecsSinceEpoch()] << QStringLiteral("%1  %2 (%3)").arg(at.toString(QStringLiteral("HH:mm")), e.item.title, TR("fix pont"));
    }
    QStringList out;
    for (const QStringList &l : std::as_const(all)) out += l;
    return out;
}

// A műsor vége közeledik (vagy a kezelő befejezte): mi jön utána. normal: mindenképp a normál műsor.
void MainWindow::prepareProgramEnd(int id, const QDateTime &end, bool normal)
{
    const Program *found = programById(id);
    if (!found || programEnding_.contains(id)) return;
    programEnding_.insert(id);
    Program p = *found;
    if (normal) p.set.after = QStringLiteral("time");
    const QString how = p.set.after;
    Database::Batch batch(db_);
    // „Egy másik playlist”: a műsor folytatásaként szól (ugyanúgy védett), utána jön a normál műsor.
    if (how == QLatin1String("playlist")) {
        const QVector<Item> items = db_->savedPlaylistItems(p.set.afterPlaylist);
        int to = -1;
        for (int i = 0; i < rows_.size(); ++i)
            if (rows_[i].programId == id) to = i + 1;
        if (to > 0 && !items.isEmpty()) {
            const Row before = rows_[to - 1];
            for (const Item &it : items) {
                const Entry e = db_->addEntry(before.playlistId, it.id, QStringLiteral("manual"), -1, p.groupId, p.name, false);
                if (!e.id) continue;
                Row r = makeRow(e);
                r.playlistKey = before.playlistKey;
                rows_.insert(to++, r);
                p.endAt += programItemMs(it, p.set.natural) / 1000;
            }
            p.set.after = QStringLiteral("time");
            for (Program &x : programs_)
                if (x.id == id) x = p;
            db_->saveProgram(p);
            applyReservations();
            programEnding_.remove(id);
            persistOrder();
            reconcile();
            refreshTable();
            return;
        }
    }
    int last = -1;
    auto findLast = [&] {
        last = -1;
        for (int i = 0; i < rows_.size(); ++i)
            if (rows_[i].programId == id) last = i;
        if (last < 0) last = firstMovable() - 1;
    };
    // A tervezettnél korábban ér véget: a hátralévő órák eredeti műsora visszajön.
    const int endKey = eter::keyOf(end);
    const bool more = eter::keyStart(endKey).addSecs(3600 - kEdgeS) > end;
    persistOrder();
    // A kezdő óra félretett sorai csak akkor, ha a műsor tovább tartott volna (különben az óra vége a helyén maradt).
    const int startKey = eter::keyOf(eter::local(p.startAt));
    db_->restoreAside(id, std::max(more ? endKey : endKey + 1, eter::keyOf(eter::local(p.endAt)) == startKey ? startKey + 1 : startKey));
    syncRowsFromDb();
    findLast();
    int lastId = last >= 0 && last < rows_.size() ? rows_[last].id : 0;
    const QVector<int> list = missAfterProgram(last + 1, end, p);
    const QSet<int> miss(list.cbegin(), list.cend());
    const int endPl = db_->playlistFor(end);
    QVector<Row> skipped, kept;
    for (int i = last + 1; i < rows_.size(); ++i) {
        Row &r = rows_[i];
        if (!miss.contains(r.id)) {
            // A megmaradt reklám a mostani órához tartozik: az óraváltás ne hagyja ki.
            if (r.live() && r.playlistKey < endKey) {
                if (r.fixedRaw.isValid()) db_->setEntryFixedStart(r.id, -1);      // a fix perc a másik órában mást jelentene
                r.fixedRaw = r.fixedAt = {};
                r.playlistKey = endKey;
                r.playlistId = endPl;
            }
            kept << r;
            continue;
        }
        if (r.fixedAt.isValid() && !r.overlay) addProgramMissed(p, r.fixedAt, r.item.title, r.timed != 0);
        if (r.state == Row::Cued && r.player >= 0) players_[r.player]->eject();
        r.state = Row::Skipped;
        r.player = -1;
        db_->setEntryStatus(r.id, QStringLiteral("skipped"));
        skipped << r;
    }
    // Ha egy fix pont megvárta a műsort, az szól elsőként, a megmaradt reklám utána (mint minden fix pontnál).
    if (how != QLatin1String("next"))
        for (int f = 0; f < kept.size() && kept[f].playlistKey <= endKey; ++f) {
            if (!kept[f].live() || kept[f].overlay || !kept[f].fixedAt.isValid()) continue;
            if (kept[f].fixedAt > end.addSecs(5)) break;
            int stop = f + 1;
            while (stop < kept.size() && (kept[stop].overlay || (kept[f].groupId && kept[stop].groupId == kept[f].groupId))) ++stop;
            const bool ads = std::all_of(kept.cbegin(), kept.cbegin() + f, [](const Row &r) { return r.groupId || r.item.kind == QLatin1String("ad"); });
            if (f > 0 && ads) std::rotate(kept.begin(), kept.begin() + f, kept.begin() + stop);
            break;
        }
    rows_ = rows_.mid(0, last + 1) + skipped + kept;
    for (Program &x : programs_)
        if (x.id == id) x.missed = p.missed;
    if (how == QLatin1String("stop") && !normal) programHoldRow_ = lastId;
    trimHistory();
    persistOrder();
    reconcile();
    refreshTable();
}

void MainWindow::closeProgram(int id)
{
    const Program *found = programById(id);
    if (!found) return;
    Program p = *found;
    const QStringList missed = programMissedLines(p);
    p.status = QStringLiteral("done");
    p.progress.clear();
    db_->saveProgram(p);
    db_->finishAside(id);
    db_->clearReservations(id);
    programs_.removeIf([id](const Program &x) { return x.id == id; });
    applyReservations();
    programEnding_.remove(id);
    programCur_.remove(id);
    programSaved_.remove(id);
    for (Row &r : rows_)
        if (r.programId == id) r.programId = 0, r.guarded = false;
    elog::info(QStringLiteral("Védett műsor"), QStringLiteral("„%1” véget ért%2").arg(p.name, missed.isEmpty() ? QString()
                                                    : QStringLiteral("; kimaradt miatta: ") + missed.join(QStringLiteral(", "))));
    if (programHoldRow_ < 0 && !stoppedByUser_)
        say(missed.isEmpty() ? TR("„%1” véget ért.").arg(p.name) : TR("„%1” véget ért; %2 fix pont vagy időzítés kimaradt miatta.").arg(p.name).arg(missed.size()), 15000);
    refreshTable();
}

void MainWindow::saveProgramProgress(Program &p, bool items)
{
    Progress g = readProgress(p.progress);
    const qint64 now = eter::now().toMSecsSinceEpoch();
    if (items) {
        // A már lejátszott (a playlistből esetleg kitörölt) elemek megmaradnak, a többi a mostani sorrend.
        QVector<SavedItem> list;
        QSet<int> present;
        for (const Row &r : std::as_const(rows_))
            if (r.programId == p.id) present.insert(r.id);
        for (const SavedItem &i : std::as_const(g.items)) {
            if (present.contains(i.entry)) break;
            list << i;
        }
        for (const Row &r : std::as_const(rows_))
            if (r.programId == p.id && r.state != Row::Skipped && r.state != Row::Failed && !r.overlay && !r.parked) list << SavedItem{r.id, r.item.id, rowAirMs(r), r.item.title};
        g.items = list;
    }
    for (const Row &r : std::as_const(rows_)) {
        if (r.programId != p.id || r.state != Row::Playing || r.player < 0 || leaving(r.player)) continue;
        g.cur = r.id;
        g.pos = players_[r.player]->position() * 1000 / eter::kRate - r.item.cueInMs;
        g.at = now;
        if (!g.basis) {
            g.basis = now - g.pos;
            for (const SavedItem &i : std::as_const(g.items)) {
                if (i.entry == r.id) break;
                g.basis -= i.ms;
            }
        }
    }
    p.progress = writeProgress(g);
    db_->setProgramProgress(p.id, p.progress);
}

void MainWindow::programTick()
{
    if (playoutHeld_ || !db_) return;
    const QVector<int> ids = [this] {
        QVector<int> v;
        for (const Program &p : std::as_const(programs_)) v << p.id;
        return v;
    }();
    const qint64 nowMs = QDateTime::currentMSecsSinceEpoch();
    for (int id : ids) {
        if (id == programResume_) continue;
        Program *p = nullptr;
        for (Program &x : programs_)
            if (x.id == id) p = &x;
        if (!p) continue;
        int playing = -1, live = 0, liveAfter = 0, any = 0;
        for (int i = 0; i < rows_.size(); ++i) {
            const Row &r = rows_[i];
            if (r.programId != id) continue;
            ++any;
            if (r.state == Row::Playing && r.player >= 0) {
                if (!leaving(r.player)) playing = i, liveAfter = 0;
            } else if (r.live()) {
                ++live;
                ++liveAfter;
            }
        }
        if (p->status == kPlanned) {
            if (playing >= 0) {
                p->status = kRunning;
                p->progress.clear();
                // A tervezett vég a mostani hosszak szerint (a fájl hossza vagy a sorok a beillesztés óta változhattak).
                qint64 ms = 0;
                for (const Row &r : std::as_const(rows_))
                    if (r.programId == id && !r.overlay && !r.parked) ms += rowAirMs(r);
                p->endAt = p->startAt + ms / 1000;
                db_->saveProgram(*p);
                elog::info(QStringLiteral("Védett műsor"), QStringLiteral("„%1” elindult").arg(p->name));
            } else if (!any) {
                restoreProgram(id);                  // a kezelő minden sorát kivette
                continue;
            } else {
                continue;
            }
        }
        if (playing >= 0) {
            const int row = rows_[playing].id;
            const bool changed = programCur_.value(id, -1) != row;
            if (changed || nowMs - programSaved_.value(id) >= 5000) {
                programCur_[id] = row;
                programSaved_[id] = nowMs;
                saveProgramProgress(*p, true);
            }
            const PlayerWidget *pl = players_[rows_[playing].player];
            const qint64 left = std::max<qint64>(0, pl->playEnd() - pl->position()) * 1000 / eter::kRate;
            if (!liveAfter && left < 15000 && !programEnding_.contains(id)) prepareProgramEnd(id, eter::now().addMSecs(left));
        } else if (!live) {
            const bool sounding = std::any_of(rows_.cbegin(), rows_.cend(), [id](const Row &r) { return r.programId == id && r.state == Row::Playing; });
            if (sounding) continue;                  // az utolsó elem még kiúszik
            prepareProgramEnd(id, eter::now());
            closeProgram(id);
        }
    }
    updateProgramBar();
}

void MainWindow::endProgramNow(int id)
{
    const Program *p = programById(id);
    if (!p) return;
    if (p->status == kPlanned) {
        restoreProgram(id);
        return;
    }
    elog::info(QStringLiteral("Védett műsor"), QStringLiteral("„%1”: a kezelő befejezte").arg(p->name));
    const int air = onAirPlayer();
    const Row *a = air >= 0 ? rowById(players_[air]->rowId) : nullptr;
    const bool cut = a && a->programId == id;
    {
        Database::Batch batch(db_);
        for (Row &r : rows_) {
            if (r.programId != id || !(r.state == Row::Pending || r.state == Row::Cued)) continue;
            if (r.state == Row::Cued && r.player >= 0) players_[r.player]->eject();
            r.state = Row::Skipped;
            r.player = -1;
            db_->setEntryStatus(r.id, QStringLiteral("skipped"));
        }
    }
    programEnding_.remove(id);
    programHoldRow_ = -1;
    prepareProgramEnd(id, eter::now(), true);
    if (cut && standbyPlayer() >= 0) startStandby(onAirPlayer(), fadeMs_);
}

void MainWindow::fireProgramEvent(const TimedEvent &e, const QDateTime &at)
{
    ProgramSpec s;
    s.name = e.label;
    s.start = at;
    s.set = GuardSettings::fromJson(e.program);
    if (e.itemId) s.items << e.itemId;
    else if (e.categoryId) {
        const Item it = pickTimedItem(e, at);
        if (!it.id) return;
        s.items << it.id;
        s.name += QStringLiteral(": ") + it.title;
    } else
        for (const Item &it : db_->savedPlaylistItems(e.playlistId)) s.items << it.id;
    QString err;
    ++lockPass_;                                             // a beállított időzítés a zárolt órában is indul
    const int made = insertProgram(s, &err);
    --lockPass_;
    if (!made) sayWarning(QStringLiteral("Időzítés"), TR("Időzítés: „%1” védett műsorként nem indulhat: %2").arg(e.label, err), 0);
}

// ---------------------------------------------------------------- folytatás újraindítás után

MainWindow::ProgramPoint MainWindow::programPoint(const Program &p, const QString &how, const QDateTime &at) const
{
    const Progress g = readProgress(p.progress);
    ProgramPoint out;
    int cur = -1;
    for (int i = 0; i < g.items.size(); ++i)
        if (g.items[i].entry == g.cur) cur = i;
    if (how == QLatin1String("clock") || cur < 0) {
        qint64 x = at.toMSecsSinceEpoch() - (g.basis ? g.basis : p.startAt * 1000);
        for (int i = 0; i < g.items.size(); ++i) {
            if (x < g.items[i].ms - 1000) return {i, std::max<qint64>(0, x), g.items[i].title};
            x -= g.items[i].ms;
        }
        return out;
    }
    if (how == QLatin1String("pos")) return {cur, g.pos, g.items[cur].title};
    if (how == QLatin1String("start")) return {cur, 0, g.items[cur].title};
    if (how == QLatin1String("next") && cur + 1 < g.items.size()) return {cur + 1, 0, g.items[cur + 1].title};
    return out;
}

// Induláskor (a playlist betöltése után): van-e félbemaradt műsor. A döntésig a lejátszás nem indul el magától.
void MainWindow::checkProgramResume()
{
    if (maintenance_) return;
    const qint64 now = eter::now().toSecsSinceEpoch();
    for (Program &p : programs_) {
        const bool late = p.status == kPlanned && now > p.startAt + 120;
        if (p.status != kRunning && !late) continue;
        if (late) {                                  // a kezdésekor nem futott a program: a sorai szerint
            Progress g;
            g.basis = p.startAt * 1000;
            for (const Row &r : std::as_const(rows_))
                if (r.programId == p.id) g.items << SavedItem{r.id, r.item.id, rowAirMs(r), r.item.title};
            p.progress = writeProgress(g);
            p.status = kRunning;
        }
        programResume_ = p.id;
        QTimer::singleShot(1200, this, [this, id = p.id] {
            if (programResume_ != id) return;
            if (playoutHeld_) {
                programResume_ = 0;                  // egy másik gép viszi a műsort
                loadPrograms();
                return;
            }
            const Program *p = programById(id);
            if (!p || onAirPlayer() >= 0) {          // közben már szól valami (a kezelő indította)
                programResume_ = 0;
                return;
            }
            db_->saveProgram(*const_cast<Program *>(p));
            if (programPoint(*p, QStringLiteral("clock"), eter::now()).idx < 0 && p->set.resume != QLatin1String("ask")) resumeProgram(id, QStringLiteral("normal"));
            else askProgramResume(id);
        });
        return;
    }
}

void MainWindow::resumeProgram(int id, const QString &how)
{
    programResume_ = 0;
    if (programAsk_) programAsk_->close();
    Program *p = nullptr;
    for (Program &x : programs_)
        if (x.id == id) p = &x;
    if (!p) return;
    const QDateTime now = eter::now();
    const bool wasPlaying = anythingPlaying();
    const ProgramPoint at = how == QLatin1String("normal") ? ProgramPoint{} : programPoint(*p, how, now);
    if (at.idx < 0) {
        endProgramNow(id);
        if (mode_ == Auto && !wasPlaying && onAirPlayer() < 0 && standbyPlayer() >= 0 && !standbyIsEarlyFixed()) startStandby(-1, 0);
        elog::info(QStringLiteral("Védett műsor"), QStringLiteral("újraindítás után a normál műsor folytatódik"));
        return;
    }
    Progress g = readProgress(p->progress);
    const SavedItem target = g.items[at.idx];
    {
        Database::Batch batch(db_);
        QSet<int> before;
        for (int i = 0; i < at.idx; ++i) before.insert(g.items[i].entry);
        QVector<Row> skipped, kept;
        bool passed = false, have = false;
        const int start = firstMovable();
        for (int i = start; i < rows_.size(); ++i) {
            Row r = rows_[i];
            if (r.programId == id && !before.contains(r.id)) passed = true;
            if (r.id == target.entry) have = true;
            const bool live = r.state == Row::Pending || r.state == Row::Cued;
            if (passed || !live) {
                kept << r;
                continue;
            }
            if (r.state == Row::Cued && r.player >= 0) players_[r.player]->eject();
            r.state = Row::Skipped;
            r.player = -1;
            db_->setEntryStatus(r.id, QStringLiteral("skipped"));
            skipped << r;
        }
        if (!have) {
            // A félbemaradt sor az indulási takarításkor kikerült a playlistből: visszakerül a műsor elejére.
            const int pl = db_->playlistFor(eter::local(p->startAt));
            const Entry e = db_->addEntry(pl, target.item, QStringLiteral("manual"), -1, p->groupId, p->name, false);
            if (e.id) {
                Row r = makeRow(e);
                if (!kept.isEmpty() && r.playlistKey > kept.first().playlistKey) r.playlistId = kept.first().playlistId, r.playlistKey = kept.first().playlistKey;
                kept.prepend(r);
                g.items[at.idx].entry = e.id;
            }
        }
        rows_ = rows_.mid(0, start) + skipped + kept;
        persistOrder();
    }
    // A „pontos idő szerint” az eredeti kezdéshez igazodik, a többi az új helyhez.
    if (how != QLatin1String("clock")) {
        g.basis = now.toMSecsSinceEpoch() - at.posMs;
        for (int i = 0; i < at.idx; ++i) g.basis -= g.items[i].ms;
    }
    g.cur = g.items[at.idx].entry;
    g.pos = at.posMs;
    p->progress = writeProgress(g);
    db_->saveProgram(*p);
    reconcile();
    const int pl = standbyPlayer();
    const Row *r = pl >= 0 ? rowById(players_[pl]->rowId) : nullptr;
    if (r && r->id == g.cur) {
        const qint64 frame = startFrameFor(*r, pl) + at.posMs * eter::kRate / 1000;
        if (at.posMs > 0) players_[pl]->cueTo(frame);
        startStandby(onAirPlayer(), fadeMs_);
        elog::info(QStringLiteral("Védett műsor"), QStringLiteral("„%1” folytatása: %2, %3").arg(p->name, r->item.title, ProgramDialog::span(at.posMs)));
        say(TR("„%1” folytatódik: %2, %3-tól.").arg(p->name, r->item.title, ProgramDialog::span(at.posMs)), 15000);
    }
    refreshTable();
}

void MainWindow::askProgramResume(int id)
{
    const Program *p = programById(id);
    if (!p) return;
    auto *d = new QDialog(this);
    programAsk_ = d;
    d->setObjectName("programResumeAsk");
    d->setAttribute(Qt::WA_DeleteOnClose);
    d->setWindowTitle(TR("Félbemaradt védett műsor"));
    d->setMinimumWidth(620);
    auto *v = new QVBoxLayout(d);
    v->setSpacing(12);
    auto label = [](const QString &t, const char *name = nullptr) {
        auto *l = new QLabel(t);
        l->setTextFormat(Qt::PlainText);
        l->setWordWrap(true);
        if (name) l->setObjectName(name);
        return l;
    };
    v->addWidget(label(TR("%1-kor elindult az Éter, és közben műsornak kellene szólnia").arg(clockText(eter::now())), "panelTitle"));
    v->addWidget(label(TR("„%1”, %2 – %3.").arg(p->name, clockText(eter::local(p->startAt)), clockText(eter::local(p->endAt)))));
    auto pointText = [this, id](const QString &how) {
        const Program *p = programById(id);
        const ProgramPoint at = p ? programPoint(*p, how, eter::now()) : ProgramPoint{};
        return at.idx < 0 ? TR("már véget ért volna") : TR("%1, %2-nál").arg(at.title, ProgramDialog::span(at.posMs));
    };
    const bool stopped = readProgress(p->progress).cur > 0;
    auto *two = new QHBoxLayout;
    auto *clock = label({}), *pos = label(pointText(QStringLiteral("pos")));
    auto box = [&](const QString &cap, QLabel *value) {
        auto *c = new QVBoxLayout;
        c->addWidget(label(cap, "small"));
        c->addWidget(value);
        two->addLayout(c, 1);
    };
    box(TR("A pontos idő szerint itt tartana"), clock);
    if (stopped) box(TR("Itt szakadt meg"), pos);
    v->addLayout(two);
    const QString how = p->set.resume == QLatin1String("ask") ? QStringLiteral("clock") : p->set.resume;
    const bool countdown = p->set.resume != QLatin1String("ask") && mode_ == Auto;
    auto *note = label({}, "small");
    v->addWidget(note);
    auto *row = new QHBoxLayout;
    auto *normal = new QPushButton(TR("Normál műsor"));
    auto *where = new QPushButton(TR("Ahol megszakadt"));
    auto *go = new QPushButton;
    go->setObjectName("programResumeGo");
    go->setProperty("accent", true);
    where->setVisible(stopped && how != QLatin1String("pos"));
    row->addStretch(1);
    if (how != QLatin1String("normal")) row->addWidget(normal);
    row->addWidget(where);
    row->addWidget(go);
    v->addLayout(row);
    go->setDefault(true);
    connect(normal, &QPushButton::clicked, d, [this, id] { resumeProgram(id, QStringLiteral("normal")); });
    connect(where, &QPushButton::clicked, d, [this, id] { resumeProgram(id, QStringLiteral("pos")); });
    connect(go, &QPushButton::clicked, d, [this, id, how] { resumeProgram(id, how); });
    // Bezárás választás nélkül: a beállítás szerint megy tovább.
    connect(d, &QDialog::rejected, this, [this, id, how] { if (programResume_ == id) resumeProgram(id, how); });
    const QDateTime until = QDateTime::currentDateTimeUtc().addSecs(10);
    auto step = [=, this] {
        if (programResume_ != id) return;
        clock->setText(pointText(QStringLiteral("clock")));
        const int left = int(std::max<qint64>(0, (QDateTime::currentDateTimeUtc().msecsTo(until) + 999) / 1000));
        const Program *p = programById(id);
        const ProgramPoint at = p ? programPoint(*p, how, eter::now()) : ProgramPoint{};
        const QString text = at.idx < 0 ? TR("Normál műsor") : TR("Folytatás %1-tól").arg(ProgramDialog::span(at.posMs));
        go->setText(countdown ? QStringLiteral("%1 (%2)").arg(text).arg(left) : text);
        note->setText(countdown ? TR("A műsor beállítása szerint magától folytatódik %1 mp múlva.").arg(left)
                                : TR("Addig nem szól semmi, amíg nem választasz."));
        if (countdown && left <= 0) resumeProgram(id, how);
    };
    auto *timer = new QTimer(d);
    timer->setInterval(250);
    connect(timer, &QTimer::timeout, d, step);
    timer->start();
    step();
    d->show();
    d->raise();
}

// ---------------------------------------------------------------- kezelőfelület

QString MainWindow::programAfterText(const Program &p) const
{
    const QString &a = p.set.after;
    if (a == QLatin1String("next")) return TR("Utána: a playlist következő eleme.");
    if (a == QLatin1String("fix")) return TR("Utána: a következő fix pont.");
    if (a == QLatin1String("stop")) return TR("Utána: megáll, és a kezelőre vár.");
    if (a == QLatin1String("playlist")) {
        for (const SavedPlaylist &s : db_->savedPlaylists())
            if (s.id == p.set.afterPlaylist) return TR("Utána: „%1”.").arg(s.name);
    }
    return TR("Utána: a normál műsor, a pontos idő szerint.");
}

QWidget *MainWindow::buildProgramBar()
{
    programBar_ = new QFrame;
    programBar_->setObjectName("programBar");
    programBar_->setStyleSheet(QStringLiteral("#programBar { background: %1; border-bottom: 1px solid #0f1114; }").arg(theme::c("#16283a").name()));
    auto *v = new QVBoxLayout(programBar_);
    v->setContentsMargins(12, 7, 8, 7);
    v->setSpacing(5);
    auto *top = new QHBoxLayout;
    top->setSpacing(8);
    auto *shield = new QLabel;
    shield->setPixmap(theme::icon(theme::Icon::Shield, theme::blueSoft).pixmap(16, 16));
    auto text = [](const char *name) {
        auto *l = new QLabel;
        l->setObjectName(name);
        l->setTextFormat(Qt::RichText);
        l->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
        return l;
    };
    programTitle_ = text("programTitle");
    programEndBtn_ = new QPushButton(TR("Befejezés most…"));
    programEndBtn_->setObjectName("programEnd");
    programEndBtn_->setFocusPolicy(Qt::NoFocus);
    programMissBtn_ = new QPushButton;
    programMissBtn_->setObjectName("programMissed");
    programMissBtn_->setFocusPolicy(Qt::NoFocus);
    programMissBtn_->hide();
    top->addWidget(shield);
    top->addWidget(programTitle_, 1);
    top->addWidget(programMissBtn_);
    top->addWidget(programEndBtn_);
    v->addLayout(top);
    programLine_ = new ProgramProgress;
    v->addWidget(programLine_);
    programInfo_ = text("programInfo");
    v->addWidget(programInfo_);
    programNext_ = text("small");
    v->addWidget(programNext_);
    connect(programEndBtn_, &QPushButton::clicked, this, [this] {
        for (const Program &p : std::as_const(programs_))
            if (p.status == kRunning) {
                askEndProgram(p.id);
                return;
            }
    });
    connect(programMissBtn_, &QPushButton::clicked, this, [this] {
        for (const Program &p : std::as_const(programs_)) {
            if (p.status != kRunning) continue;
            QMenu m(this);
            m.addSection(TR("Kimaradt a műsor miatt; nem szólnak pótlólag"));
            for (const QString &l : programMissedLines(p)) m.addAction(l)->setEnabled(false);
            m.exec(programMissBtn_->mapToGlobal(QPoint(0, programMissBtn_->height())));
            return;
        }
    });
    programBar_->hide();
    return programBar_;
}

void MainWindow::updateProgramBar()
{
    if (!programBar_) return;
    const Program *p = nullptr;
    for (const Program &x : std::as_const(programs_))
        if (x.status == kRunning && x.id != programResume_) p = &x;
    if (!p) {
        programBar_->hide();
        return;
    }
    const Progress g = readProgress(p->progress);
    qint64 total = 0, before = 0, pos = 0;
    int cur = -1;
    for (int i = 0; i < g.items.size(); ++i) {
        if (g.items[i].entry == programCur_.value(p->id, -1)) {
            cur = i;
            before = total;
        }
        total += g.items[i].ms;
    }
    for (const Row &r : std::as_const(rows_))
        if (r.id == programCur_.value(p->id, -1) && r.state == Row::Playing && r.player >= 0) pos = players_[r.player]->position() * 1000 / eter::kRate - r.item.cueInMs;
    const qint64 done = std::min(total, before + pos), left = std::max<qint64>(0, total - done);
    QVector<double> marks;
    qint64 at = 0;
    for (const SavedItem &i : g.items) {
        at += i.ms;
        if (total > 0 && at < total) marks << double(at) / double(total);
    }
    programLine_->set(marks, total > 0 ? double(done) / double(total) : 0);
    const QDateTime end = eter::now().addMSecs(left);
    programTitle_->setText(QStringLiteral("<b>%1</b>&nbsp; %2").arg(TR("VÉDETT MŰSOR"), p->name.toHtmlEscaped()));
    programTitle_->setToolTip(p->name);
    programInfo_->setText(QStringLiteral("%1 &nbsp;·&nbsp; %2 <b>%3</b> &nbsp;·&nbsp; %4 <b>%5</b> &nbsp;·&nbsp; %6 <b>%7</b>")
                              .arg(TR("%1. elem a %2-ből").arg(cur + 1).arg(g.items.size()), TR("eltelt"), ProgramDialog::span(done), TR("hátra"), ProgramDialog::span(left),
                                   TR("vége"), clockText(end)));
    static qint64 slowAt = 0;
    static int slowFor = 0;
    const qint64 nowMs = QDateTime::currentMSecsSinceEpoch();
    if (nowMs - slowAt > 5000 || slowFor != p->id || !programBar_->isVisible()) {      // adatbázisból: ötmásodpercenként
        slowAt = nowMs;
        slowFor = p->id;
        programNext_->setText(programAfterText(*p).toHtmlEscaped());
        const int n = int(programMissedLines(*p).size());
        programMissBtn_->setText(TR("Kimaradt a műsor miatt (%1)").arg(n));
        programMissBtn_->setVisible(n > 0);
    }
    programBar_->show();
}

void MainWindow::askEndProgram(int id)
{
    const Program *p = programById(id);
    if (!p) return;
    QMessageBox box(QMessageBox::Question, TR("A műsor befejezése"),
                    TR("Befejezed a(z) „%1” műsort? A most szóló eleme kiúszik, és a normál műsor pontos idő szerinti eleme indul.").arg(p->name), QMessageBox::NoButton, this);
    auto *yes = box.addButton(TR("Befejezés most"), QMessageBox::AcceptRole);
    auto *no = box.addButton(TR("Mégse"), QMessageBox::RejectRole);
    box.setDefaultButton(no);
    box.exec();
    if (box.clickedButton() == yes) endProgramNow(id);
}

void MainWindow::askProgramNext(int id)
{
    if (programAsk_) {
        programAsk_->raise();
        programAsk_->activateWindow();
        return;
    }
    const Program *p = programById(id);
    const int air = onAirPlayer();
    if (!p || air < 0) return;
    const int curRow = players_[air]->rowId;
    const Progress g = readProgress(p->progress);
    qint64 left = std::max<qint64>(0, players_[air]->playEnd() - players_[air]->position()) * 1000 / eter::kRate;
    int cur = -1;
    for (int i = 0; i < g.items.size(); ++i) {
        if (cur >= 0) left += g.items[i].ms;
        if (g.items[i].entry == curRow) cur = i;
    }
    QString nextTitle;
    for (int i = indexOfRow(curRow) + 1; i > 0 && i < rows_.size(); ++i)
        if (rows_[i].programId == id && rows_[i].live()) {
            nextTitle = rows_[i].item.title;
            break;
        }
    auto *d = new QDialog(this);
    programAsk_ = d;
    d->setObjectName("programNextAsk");
    d->setAttribute(Qt::WA_DeleteOnClose);
    d->setWindowTitle(TR("Védett műsor szól"));
    d->setMinimumWidth(560);
    auto *v = new QVBoxLayout(d);
    v->setSpacing(10);
    auto *title = new QLabel(TR("Mit szeretnél a Következő gombbal?"));
    title->setObjectName("panelTitle");
    v->addWidget(title);
    auto *info = new QLabel(TR("A(z) „%1” műsorból még %2 van hátra, a %3 elemből a %4. szól.").arg(p->name, ProgramDialog::span(left)).arg(g.items.size()).arg(cur + 1));
    info->setTextFormat(Qt::PlainText);
    info->setWordWrap(true);
    v->addWidget(info);
    auto choice = [&](const QString &text, const QString &hint, const char *name) {
        auto *b = new QPushButton(text);
        b->setObjectName(name);
        v->addWidget(b);
        auto *h = new QLabel(hint);
        h->setObjectName("small");
        h->setTextFormat(Qt::PlainText);
        h->setWordWrap(true);
        v->addWidget(h);
        return b;
    };
    auto *noAsk = new QCheckBox(TR("Ennél a műsornál ne kérdezze meg többet (a gomb a műsor következő elemét indítja)"));
    auto remember = [this, id, noAsk] {
        if (!noAsk->isChecked()) return;
        for (Program &x : programs_)
            if (x.id == id) {
                x.set.askNext = false;
                db_->saveProgram(x);
            }
    };
    if (!nextTitle.isEmpty()) {
        auto *b = choice(TR("A műsor következő eleme induljon"), TR("%1; a most szóló elem hátralévő része kimarad.").arg(nextTitle), "programNextItem");
        connect(b, &QPushButton::clicked, d, [this, d, curRow, remember] {
            remember();
            d->accept();
            if (const int a = onAirPlayer(); a >= 0 && players_[a]->rowId == curRow) nextNow();      // közben magától nem lépett tovább
        });
    }
    auto *fin = choice(TR("A műsor befejezése, vissza a normál műsorra"), TR("A most szóló elem kiúszik, és a pontos idő szerinti elem indul."), "programFinish");
    connect(fin, &QPushButton::clicked, d, [this, d, id] {
        d->accept();
        endProgramNow(id);
    });
    if (!nextTitle.isEmpty()) v->addWidget(noAsk);
    auto *row = new QHBoxLayout;
    auto *cancel = new QPushButton(TR("Mégse, menjen tovább a műsor"));
    cancel->setProperty("accent", true);
    cancel->setDefault(true);
    cancel->setAutoDefault(true);
    row->addStretch(1);
    row->addWidget(cancel);
    v->addLayout(row);
    connect(cancel, &QPushButton::clicked, d, &QDialog::reject);
    // Ha közben magától továbblép, a kérdés elévül.
    auto *watch = new QTimer(d);
    connect(watch, &QTimer::timeout, d, [this, d, curRow] {
        if (const int a = onAirPlayer(); a < 0 || players_[a]->rowId != curRow) d->reject();
    });
    watch->start(300);
    d->show();
    cancel->setFocus();
}

void MainWindow::openProgramDialog(int id, const QDate &date)
{
    const Program *p = programById(id);
    const bool running = p && p->status == kRunning;
    ProgramDialog dlg(db_, !p ? ProgramDialog::Create : running ? ProgramDialog::Running : ProgramDialog::Edit, this);
    QVector<int> before;
    if (p) {
        QSet<int> moved;                             // a közé tett reklámok nem a műsor saját elemei
        for (const QJsonValue &v : QJsonDocument::fromJson(p->moved.toUtf8()).array()) moved.insert(v.toArray().at(0).toInt());
        QVector<Item> items;
        if (running) {
            for (const SavedItem &i : readProgress(p->progress).items) items << db_->item(i.item);
        } else {
            for (const Row &r : std::as_const(rows_))
                if (r.programId == id && !moved.contains(r.id)) items << db_->item(r.item.id);
        }
        for (const Item &it : std::as_const(items)) before << it.id;
        dlg.setSettings(p->set);
        dlg.setItems(items);
        dlg.setName(p->name);
        dlg.setStart(eter::local(p->startAt));
    } else if (date.isValid() && date > eter::now().date()) {
        dlg.setStart(eter::at(date, QTime(8, 0)));
    }
    dlg.commit = [&]() -> QString {
        QString err;
        ProgramSpec s{dlg.name(), dlg.start(), dlg.itemIds(), dlg.settings()};
        if (p) {
            Program *x = nullptr;
            for (Program &y : programs_)
                if (y.id == id) x = &y;
            if (!x) return TR("A műsor közben véget ért vagy kikerült.");
            // Csak a neve vagy a viselkedése változott: a sorok maradnak.
            const bool same = x->status == kRunning
                              || (s.items == before && s.start.toSecsSinceEpoch() == x->startAt && s.set.ads == x->set.ads && s.set.natural == x->set.natural);
            if (same) {
                if (x->status == kRunning) s.set.ads = x->set.ads, s.set.natural = x->set.natural;
                x->name = s.name;
                x->set = s.set;
                db_->saveProgram(*x);
                for (Row &r : rows_)
                    if (r.programId == id) {
                        r.groupName = s.name;
                        db_->setEntryGroup(r.id, r.groupId, s.name);
                        r.guarded = s.set.protect;
                        r.trans.noStretch = s.set.noStretch;
                    }
                refreshTable();
                return {};
            }
            const ProgramSpec old{x->name, eter::local(x->startAt), before, x->set};
            restoreProgram(id);
            if (insertProgram(s, &err)) return {};
            // Nem sikerült: a régi vissza, hogy a műsor ne vesszen el.
            const int again = insertProgram(old, nullptr);
            id = again;
            p = programById(again);
            return err;
        }
        insertProgram(s, &err);
        return err;
    };
    dlg.exec();
    if (plPage_) plPage_->dayDataChanged();
}

void MainWindow::showProgramAside(int id)
{
    const Program *p = programById(id);
    if (!p) return;
    const QVector<Entry> list = db_->asideEntries(id);
    QDialog d(this);
    d.setObjectName("programAside");
    d.setWindowTitle(TR("Félretett eredeti műsor: %1").arg(p->name));
    d.resize(760, 520);
    auto *v = new QVBoxLayout(&d);
    auto *info = new QLabel(TR("%1 sor. Ezek a műsor miatt nem szólnak. A műsor kivételekor az eredeti helyükre kerülnek; ha a műsor hamarabb ér véget, a hátralévő órákéi szintén.").arg(list.size()));
    info->setWordWrap(true);
    v->addWidget(info);
    auto *t = new QTableWidget(int(list.size()), 5);
    t->setHorizontalHeaderLabels({TR("Óra"), TR("Cím"), TR("Előadó"), TR("Kategória"), TR("Hossz")});
    t->verticalHeader()->hide();
    t->setShowGrid(false);
    t->setEditTriggers(QAbstractItemView::NoEditTriggers);
    t->setSelectionBehavior(QAbstractItemView::SelectRows);
    t->horizontalHeader()->setSectionResizeMode(1, QHeaderView::Stretch);
    t->horizontalHeader()->setSectionResizeMode(2, QHeaderView::Stretch);
    for (int r = 0; r < list.size(); ++r) {
        const Entry &e = list[r];
        const QString hour = e.fixedStartS >= 0 ? TR("fix %1").arg(eter::keyStart(e.playlistKey).addSecs(e.fixedStartS).toString(QStringLiteral("HH:mm"))) : eter::keyHourName(e.playlistKey);
        const QString cells[5] = {hour, e.item.title, e.item.artist, e.item.categoryName, formatMs(e.item.airMs())};
        for (int c = 0; c < 5; ++c) t->setItem(r, c, new QTableWidgetItem(cells[c]));
    }
    v->addWidget(t, 1);
    auto *row = new QHBoxLayout;
    row->addStretch(1);
    if (p->status == kPlanned) {
        auto *back = new QPushButton(TR("Eredeti visszaállítása"));
        row->addWidget(back);
        connect(back, &QPushButton::clicked, &d, [&] {
            if (QMessageBox::question(&d, TR("Eredeti visszaállítása"), TR("Kiveszed a(z) „%1” műsort, és visszaállítod az eredetit?").arg(p->name)) != QMessageBox::Yes) return;
            d.accept();
            restoreProgram(id);
        });
    }
    auto *close = new QPushButton(TR("Bezárás"));
    row->addWidget(close);
    connect(close, &QPushButton::clicked, &d, &QDialog::accept);
    v->addLayout(row);
    d.exec();
}
