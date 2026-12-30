// Voice track a böngészőből, a főablak oldala: mit lát a telefon egy órából, és hogyan kerül a felvétel a két elem közé.
//
// Ha a következő elem még az előző vége előtt indul, a felvétel az átmenet voice trackje (a Mix editoré is ilyen): a beszéd
// és a következő elem egymáshoz képest pontosan úgy szól, ahogy felvették. Ha a beszéd hosszabb az előző elem végénél, külön
// sorként kerül a playlistbe, mentett átmenettel mindkét oldalán.
#include "ui/MainWindow.h"
#include "ui/PlaylistBar.h"

#include "core/ErrorLog.h"
#include "core/LoudnessScanner.h"
#include "core/StationTime.h"
#include "i18n.h"
#include "net/RemoteMic.h"
#include "net/RemoteVt.h"
#include "ui/Access.h"
#include "ui/VtInboxDialog.h"

#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QLabel>
#include <QPushButton>
#include <QSettings>
#include <optional>

using eter::Engine;

static bool musicKind(const QString &k) { return k.isEmpty() || k == QLatin1String("music"); }

// Az elem hallható vége: a kijelölt vég, különben ahol a hullámforma szerint elhalkul (a fájl végén lévő csend nem kell).
static qint64 audibleEnd(const Item &it)
{
    qint64 end = it.cueOutMs > 0 ? it.cueOutMs : it.durationMs;
    if (it.cueOutMs <= 0 && it.mixOutMs > 0) end = std::min(end, it.mixOutMs + 5000);
    return end;
}

void MainWindow::setupRemoteVt()
{
    remoteVt_ = new RemoteVt(remoteCtl_, this);
    remoteVt_->hours = [this] { return vtHours(); };
    remoteVt_->hour = [this](int key) { return vtHour(key); };
    remoteVt_->clip = [this](int entry, bool tail) {
        RemoteVt::Clip c;
        const Row *r = rowById(entry);
        if (!r || r->item.path.contains(QLatin1String("://")) || r->item.path.startsWith(QLatin1String("line:"))) return c;
        c.path = r->item.path;
        c.gain = eter::Source::gainFor(c.path.toStdString());
        const qint64 end = audibleEnd(r->item);
        c.fromMs = tail ? std::max(r->item.cueInMs, end - 15000) : r->item.cueInMs;
        c.ms = tail ? end - c.fromMs : std::min<qint64>(end - c.fromMs, std::max<qint64>(25000, r->item.introMs - r->item.cueInMs + 5000));
        c.ms = std::min<qint64>(c.ms, 60000);
        return c;
    };
    remoteVt_->received = [this](RemoteVt::Take &t, bool direct) {
        QString why;
        if (!direct) {
            t.note = vtAdjacent(t, &why) ? QString() : why;
        } else if (placeTake(t, false, &why)) {
            say(TR("Voice track érkezett és bekerült a playlistbe: %1, %2 után").arg(t.name, t.fromTitle), 12000);
            return;
        } else {
            t.note = why;
        }
        say(TR("Voice track érkezett, jóváhagyásra vár: %1, %2 után").arg(t.name, t.fromTitle), 0);
    };
    remoteMic_->vt = [this](const remotectl::HttpRequest &rq, const std::function<void(const remotectl::HttpResponse &)> &reply) { remoteVt_->handle(rq, reply); };
    connect(remoteVt_, &RemoteVt::takesChanged, this, &MainWindow::updateVtButton);
    updateVtButton();
}

void MainWindow::updateVtButton()
{
    if (!vtInboxBtn_ || !remoteVt_) return;
    const int n = remoteVt_->waiting();
    plbar::makeTool(vtInboxBtn_, plbar::toolIcon(plbar::Tool::Inbox, "#ffc34d", 0, n), TR("Voice trackek (%1)").arg(n),
                    TR("Beérkezett voice trackek, amelyek jóváhagyásra várnak"));
    vtInboxBtn_->setVisible(n > 0);
}

void MainWindow::openVtInbox()
{
    if (!vtInbox_) vtInbox_ = new VtInboxDialog(this, remoteVt_);
    vtInbox_->show();
    vtInbox_->raise();
    vtInbox_->activateWindow();
}

// ---------------------------------------------------------------- mit lát a telefon

// Kerülhet-e beszéd e két egymás utáni sor közé.
bool MainWindow::vtGap(const Row &a, const Row &b) const
{
    if (a.programId || b.programId || (a.groupId && a.groupId == b.groupId)) return false;
    if (a.lock == 2 && b.lock == 2) return false;
    if (a.item.path.contains(QLatin1String("://")) || b.item.path.contains(QLatin1String("://"))) return false;
    return musicKind(a.item.kind) || musicKind(b.item.kind);
}

QVector<int> MainWindow::vtRows(int key) const
{
    QVector<int> out;
    for (int i = 0; i < rows_.size(); ++i) {
        const Row &r = rows_[i];
        if ((key && r.playlistKey != key) || r.parked || r.overlay || (r.state != Row::Pending && r.state != Row::Cued)) continue;
        out << i;
    }
    return out;
}

QJsonArray MainWindow::vtHours()
{
    QJsonArray out;
    int key = 0, songs = 0;
    auto flush = [&] {
        if (key && songs) out.append(QJsonObject{{"key", key}, {"day", eter::keyDate(key).toString(QStringLiteral("yyyy-MM-dd"))}, {"hour", eter::keyHourName(key)}, {"songs", songs}});
        songs = 0;
    };
    for (int i : vtRows(0)) {
        if (rows_[i].playlistKey != key) {
            flush();
            key = rows_[i].playlistKey;
        }
        songs += musicKind(rows_[i].item.kind);
    }
    flush();
    return out;
}

QJsonObject MainWindow::vtHour(int key)
{
    QVector<int> idx = vtRows(key);
    if (idx.isEmpty()) return {};
    const int own = int(idx.size());
    // A következő óra első eleme is kell: az óra utolsó helye elé is lehet beszélni.
    for (int i = idx.last() + 1; i < rows_.size(); ++i) {
        const Row &r = rows_[i];
        if (r.parked || r.overlay || (r.state != Row::Pending && r.state != Row::Cued)) continue;
        idx << i;
        break;
    }
    QVector<int> ids;
    for (int i : std::as_const(idx)) ids << rows_[i].id;
    QHash<int, Transition> trans;
    for (const Transition &t : db_->transitionsFor(ids)) trans.insert(t.toEntryId, t);
    const QDateTime soon = eter::now().addSecs(90);
    QJsonArray rows;
    for (int k = 0; k < idx.size(); ++k) {
        const Row &r = rows_[idx[k]];
        const QDateTime at = plannedStart_.value(r.id);
        const qint64 end = audibleEnd(r.item);
        QJsonObject o{{"id", r.id}, {"title", r.item.title}, {"artist", r.item.artist}, {"color", r.item.color}, {"music", musicKind(r.item.kind)}, {"at", at.isValid() ? at.toString(QStringLiteral("HH:mm")) : QString()},
                      {"intro", std::max<qint64>(0, r.item.introMs - (r.item.introMs > 0 ? r.item.cueInMs : 0))}, {"end", end}, {"tail", std::max(r.item.cueInMs, end - 15000)}, {"ms", r.item.airMs()}};
        if (!r.note.isEmpty()) o.insert("note", r.note);
        if (k >= own) o.insert("nextHour", true);
        if (r.item.kind == QLatin1String("voicetrack")) o.insert("vt", true);
        if (k > 0) {
            const Row &a = rows_[idx[k - 1]];
            const bool adjacent = idx[k] == idx[k - 1] + 1 || vtRows(0).indexOf(idx[k]) == vtRows(0).indexOf(idx[k - 1]) + 1;
            const bool late = a.state == Row::Cued || r.state == Row::Cued || (at.isValid() && at < soon);
            if (adjacent && !late && vtGap(a, r)) o.insert("gap", true);
            const auto t = trans.constFind(r.id);
            if (t != trans.constEnd() && t->fromEntryId == a.id && t->vtItemId) o.insert("over", true);          // már van beszéd az átmeneten
        }
        rows.append(o);
    }
    // Mennyi fér még az órába.
    const Row &last = rows_[idx[own - 1]];
    const QDateTime lastAt = plannedStart_.value(last.id);
    QJsonObject out{{"key", key}, {"day", eter::keyDate(key).toString(QStringLiteral("yyyy-MM-dd"))}, {"hour", eter::keyHourName(key)}, {"rows", rows}};
    qint64 sum = 0;                                             // ha az előző óra rövid, a várt kezdések a sajátja elé esnek
    for (int k = 0; k < own; ++k) sum += rows_[idx[k]].item.airMs();
    if (lastAt.isValid()) out.insert("left", std::min(lastAt.addMSecs(last.item.airMs()).msecsTo(eter::keyStart(key).addSecs(3600)), 3600000 - sum));
    return out;
}

// ---------------------------------------------------------------- elhelyezés

// A két sor még megvan, egymás után áll, és vár.
bool MainWindow::vtAdjacent(const RemoteVt::Take &t, QString *why) const
{
    const QVector<int> live = vtRows(0);
    for (int k = 0; k + 1 < live.size(); ++k) {
        const Row &a = rows_[live[k]], &b = rows_[live[k + 1]];
        if (a.id != t.from || b.id != t.to) continue;
        if (a.state != Row::Cued && b.state != Row::Cued) return true;
        *why = TR("a helye már készenlétben áll, jóváhagyás kell");
        return false;
    }
    *why = TR("közben megváltozott a playlist, jóváhagyás kell");
    return false;
}

// A böngészőből küldött voice track két oldala: az automatikus mix ezt az átmenetet nem számolja újra.
bool MainWindow::vtAsRecorded(int fromItem, int toItem, int vtItem) const
{
    return remoteVt_ && (remoteVt_->recorded(vtItem) || remoteVt_->recorded(fromItem) || remoteVt_->recorded(toItem));
}

bool MainWindow::placeTake(RemoteVt::Take &t, bool byHand, QString *why)
{
    if (playoutHeld_) {
        if (why) *why = TR("Ez a gép most csak olvassa az adatbázist.");
        return false;
    }
    if (!QFileInfo::exists(t.path)) {
        if (why) *why = TR("A felvétel fájlja nincs meg.");
        return false;
    }
    QString problem;
    const bool pair = vtAdjacent(t, &problem);
    if (!byHand) {
        if (pair)
            if (const QString l = lockProblem({t.from, t.to}, indexOfRow(t.to), 0, false); !l.isEmpty()) problem = TR("%1, jóváhagyás kell").arg(l);
        if (!problem.isEmpty()) {
            if (why) *why = problem;
            return false;
        }
    }
    // Kézi jóváhagyás megváltozott playlistnél: az előző elem után, ennek híján a következő elé, külön sorként.
    const Row *a = rowById(t.from), *b = rowById(t.to);
    auto waits = [](const Row *r) { return r && !r->parked && (r->state == Row::Pending || r->state == Row::Cued || r->state == Row::Playing); };
    int index = -1;
    if (waits(a) && !a->programId) index = indexOfRow(t.from) + 1;
    else if (waits(b) && b->state != Row::Playing && !b->programId) index = indexOfRow(t.to);
    index = index < 0 ? -1 : std::max(index, firstMovable());
    // Zárolt résznél kézi jóváhagyáskor kérdez; a kapu a művelet végéig nyitva marad.
    std::optional<LockGate> gate;
    if (index >= 0) {
        gate.emplace(this, pair ? QVector<int>{t.to} : QVector<int>{}, index, 0, TR("voice track elhelyezése"));
        if (!*gate) return false;
    }

    Item it;
    it.categoryId = db_->voiceTrackCategory();
    it.path = t.path;
    it.title = TR("%1: %2 után").arg(t.name, t.fromTitle).left(200);
    it.durationMs = t.ms;
    const int item = db_->addItem(it);
    if (!item) {
        if (why) *why = TR("A voice track nem került be a hangtárba.");
        return false;
    }
    t.itemId = item;
    db_->notifyItemsChanged();
    if (loudness_ && loudness_->config().measureNew) loudness_->measure({item});
    if (QSettings().value(QStringLiteral("remotemic/vtOnce"), false).toBool() && index >= 0) {
        QStringList temp = QSettings().value(QStringLiteral("quickvt/temp")).toStringList();
        temp << QString::number(item);
        QSettings().setValue(QStringLiteral("quickvt/temp"), temp);
    }
    if (index < 0) {
        t.state = RemoteVt::InLibrary;
        t.note = TR("a hangtárba került: egyik szomszédja sincs már a playlistben");
        return true;
    }

    const Row ra = a ? *a : Row(), rb = b ? *b : Row();         // az appendItems után a mutatók nem érvényesek
    const qint64 endA = pair ? audibleEnd(ra.item) : 0, voice = t.nextMs == -1 ? t.ms : t.nextMs;
    const qint64 start = std::clamp<qint64>(t.startMs, ra.item.cueInMs, std::max(ra.item.cueInMs, endA - 100)), nextAt = start + voice;
    ++mixVersion_;
    if (pair && nextAt <= endA - 100) {
        Transition x;
        x.fromEntryId = ra.id;
        x.toEntryId = rb.id;
        x.mixOutMs = std::max(nextAt, ra.item.cueInMs + 100);
        x.outEndMs = endA;
        x.fadeOutMs = std::min<qint64>(3000, endA - x.mixOutMs);
        x.cueInMs = rb.item.cueInMs;
        x.vtItemId = item;
        x.vtOffsetMs = start - x.mixOutMs;
        db_->saveTransition(x);
        t.note = TR("bekerült a playlistbe, az átmenet fölé");
    } else {
        const int before = int(rows_.size());
        appendItems({item}, index, 0, QString(), QStringLiteral("manual"));
        if (rows_.size() == before) {
            db_->deleteItem(item);
            t.itemId = 0;
            if (why) *why = TR("A voice track nem került be a playlistbe.");
            return false;
        }
        const int row = rows_[std::min<int>(index, int(rows_.size()) - 1)].id;
        if (pair) {
            Transition x;
            x.fromEntryId = ra.id;
            x.toEntryId = row;
            x.mixOutMs = start;
            x.outEndMs = endA;
            x.fadeOutMs = std::max<qint64>(50, endA - start);   // az előző elem a beszéd alatt halkul el
            db_->saveTransition(x);
            Transition y;
            y.fromEntryId = row;
            y.toEntryId = rb.id;
            y.mixOutMs = std::clamp<qint64>(voice, 50, std::max<qint64>(50, t.ms - 50));
            y.outEndMs = t.ms;
            y.fadeOutMs = 0;
            y.cueInMs = rb.item.cueInMs;
            if (t.ms - y.mixOutMs > 400) {                      // a beszéd az intróra ér: a zene halkan indul, és a végére felúszik
                y.startLevelDb = -12;
                y.fadeInMs = t.ms - y.mixOutMs + 400;
            }
            db_->saveTransition(y);
            t.note = TR("bekerült a playlistbe, külön sorként");
        } else {
            t.note = TR("bekerült a playlistbe (a szomszédjai közben változtak)");
        }
    }
    t.state = RemoteVt::Placed;
    ++mixVersion_;
    reconcile();
    refreshTable();
    elog::info(QStringLiteral("Voice track"), QStringLiteral("%1 felvétele „%2” után: %3").arg(t.name, t.fromTitle, t.note));
    return true;
}

bool MainWindow::approveTake(const QString &id, QString *why)
{
    const RemoteVt::Take *found = remoteVt_->take(id);
    if (!found || found->state != RemoteVt::Waiting) return false;
    RemoteVt::Take t = *found;
    if (!placeTake(t, true, why)) return false;
    remoteVt_->setState(id, t.state, t.note, t.itemId);
    return true;
}

void MainWindow::previewTake(const QString &id)
{
    if (pflActive_) {
        stopPfl();
        return;
    }
    const RemoteVt::Take *t = remoteVt_->take(id);
    if (!t) return;
    const QString path = t->itemId ? db_->item(t->itemId).path : t->path;
    stopOtherPreviews(nullptr);
    auto &pfl = engine_.source(Engine::Pfl);
    std::string err;
    if (path.isEmpty() || !pfl.load(path.toStdString(), &err)) {
        say(TR("A felvétel nem játszható le."), 8000);
        return;
    }
    pflActive_ = true;
    pfl.play();
    pflTitle_->setText(TR("%1: %2 után").arg(t->name, t->fromTitle));
}
