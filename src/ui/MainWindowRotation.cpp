// Cart-rotáció a playlistben: a rotáló sor várható változata, a döntés betöltéskor, a változat rögzítése.
#include "ui/MainWindow.h"

#include "core/CartNumbers.h"
#include "core/CartRotation.h"
#include "core/ErrorLog.h"
#include "i18n.h"
#include "ui/Access.h"
#include "ui/CartDialog.h"

#include <QLabel>
#include <QMenu>

// A sor eleme másik változatra vált. A kézzel mentett átmenete a régi hanghoz készült, ezért megszűnik.
void MainWindow::setRowItem(Row &row, const Item &it, int rot)
{
    const bool other = row.item.id != it.id;
    if (!other && row.rot == rot) return;
    db_->setEntryItem(row.id, it.id, rot);
    row.rot = rot;
    if (!other) return;
    row.item = it;
    row.frames = it.durationMs * eter::kRate / 1000;
    const QHash<int, int> pairs = db_->transitionPairs();
    for (auto p = pairs.cbegin(); p != pairs.cend(); ++p)
        if (p.key() == row.id || p.value() == row.id) db_->deleteTransition(p.key());
    ++mixVersion_;
}

// A még el nem dőlt sorok várható változata, a playlist sorrendjében. Minden változás után fut; rotáló sor nélkül nem tesz semmit.
void MainWindow::expectVersions()
{
    noVersion_.clear();
    if (playoutHeld_ || std::none_of(rows_.cbegin(), rows_.cend(), [](const Row &r) { return r.rot == 1 && r.live(); })) return;
    cartrot::Rotations rot(db_, missingItems_);
    bool changed = false;
    std::optional<Database::Batch> batch;
    for (Row &r : rows_) {
        if (r.rot != 1 || r.parked || r.state != Row::Pending) continue;
        // A tartalék számé lehet a sor: a saját száma az, amellyel a playlistbe került.
        const int no = r.cartNo();
        if (const cartrot::Cart *c = rot.cart(no); !c || !c->set.on()) {      // közben kikapcsolták a rotációt: a sor eleme marad
            const Item own = r.rotOwn ? db_->item(r.rotOwn) : r.item;
            r.rotCart = r.rotOwn = 0;
            setRowItem(r, own.id ? own : r.item, 0);
            changed = true;
            continue;
        }
        // A későbbi órák sorai az óra napja és napszaka szerint, akkor is, ha a becsült kezdés a hézagok miatt korábbi.
        QDateTime at = std::max(plannedStart_.value(r.id), eter::now());
        if (r.playlistKey > 0) at = std::max(at, eter::keyStart(r.playlistKey));
        const Item it = rot.next(no, at);
        if (!it.id) {
            if (!rot.anyUsable(no, at, true)) noVersion_.insert(r.id);   // csak a fájl hiányzik: az a hiányzó fájl jelzése
            continue;
        }
        if (it.id == r.item.id) continue;
        if (it.cartNo != no) {
            // A tartalék szám eleme csak a képernyőn áll a sorban: az adatbázisban a sor a saját számáé marad.
            if (!r.rotCart) r.rotOwn = r.item.id;
            r.rotCart = no;
            r.item = it;
            r.frames = it.durationMs * eter::kRate / 1000;
            ++mixVersion_;
            changed = true;
            continue;
        }
        r.rotCart = r.rotOwn = 0;
        if (!batch) batch.emplace(db_);
        setRowItem(r, it, 1);
        changed = true;
    }
    batch.reset();
    if (changed) updateStartTimes();
}

// Betöltés előtt: melyik változat szóljon. Hamis: egyik sem szólhat, a sor kimarad.
bool MainWindow::decideVersion(Row &row)
{
    if (!row.rot) return true;
    cartrot::Rotations rot(db_, missingItems_);
    const int no = row.cartNo();
    if (const cartrot::Cart *c = rot.cart(no); !c || !c->set.on()) return true;   // a szám már nem rotál: a sor eleme szól
    const QDateTime at = std::max(plannedStart_.value(row.id), eter::now());
    if (row.rot == 2 && rot.usable(row.item, at)) return true;    // már eldőlt (visszatették és újra betöltik)
    bool spare = false;
    const Item it = rot.next(no, at, &spare);
    if (!it.id) {
        if (rot.anyUsable(no, at, true)) return true;             // volna érvényes, csak a fájl nem érhető el: a szokásos hibaút
        row.state = Row::Skipped;
        row.player = -1;
        db_->setEntryStatus(row.id, "skipped");
        noVersion_.remove(row.id);
        const QString text = TR("A(z) %1 számnak most nincs érvényes változata, a sor kimaradt: „%2”.").arg(cartno::format(no, 0), row.item.title);
        elog::warning(QStringLiteral("Lejátszás"), text);
        sayWarning(QStringLiteral("Lejátszás"), text, 15000);
        return false;
    }
    rot.commit(db_, no);
    if (it.cartNo != no) {
        rot.commit(db_, it.cartNo);
        row.rotCart = no;
        db_->setEntryItem(row.id, it.id, 2);                      // a sorban már a várható tartalék állhatott, az adatbázisban nem
    }
    setRowItem(row, it, 2);
    if (spare) elog::warning(QStringLiteral("Lejátszás"), TR("A(z) %1 számnak most nincs érvényes változata, helyette szól: %2 „%3”.").arg(cartno::format(no, 0), it.number(), it.title));
    return true;
}

// A sor saját eleme mentéshez és visszavonáshoz: a tartalék szám eleme helyett a sajátja.
int MainWindow::ownItem(const Row &row) const
{
    return row.rot == 1 && row.rotOwn ? row.rotOwn : row.item.id;
}

// Betöltés szám szerint: a kiírt változat („1204-2”) marad, változat nélkül a szám rotál, ha be van kapcsolva.
void MainWindow::pinTyped(const QString &text, int rowId)
{
    int no = 0, ver = -1;
    Row *r = rowById(rowId);
    if (r && r->rot && cartno::parse(text, &no, &ver) && ver >= 0)
        for (const Item &it : db_->itemVersions(no))
            if (it.version == ver) {
                r->rotCart = r->rotOwn = 0;
                setRowItem(*r, it, 0);
                break;
            }
}

QString MainWindow::rotTip(const Row &row) const
{
    if (!row.rot || !row.item.cartNo) return {};
    const QString no = cartno::format(row.cartNo(), 0);
    if (noVersion_.contains(row.id)) return TR("A(z) %1 számnak a sor kezdésekor nem lesz érvényes változata.").arg(no);
    return row.rot == 1 ? TR("Rotáló szám (%1): betöltéskor dől el, melyik változat szól. Most várható: %2").arg(no, row.item.number())
                        : TR("Rotáló szám (%1): eldőlt, ez a változat szól: %2").arg(no, row.item.number());
}

QString MainWindow::rotChip(const Row &row) const
{
    if (!row.rot || !row.item.cartNo) return {};
    return row.rot == 1 ? QStringLiteral("⟳ ") + QString::number(row.item.version) : QStringLiteral("⟳ ") + QString::number(row.item.version) + QStringLiteral(" ✓");
}

void MainWindow::fixVersion(int rowId, int itemId)
{
    Row *r = rowById(rowId);
    const Item it = db_->item(itemId);
    if (!r || r->state != Row::Pending || !it.id) return;
    LockGate gate(this, {rowId}, -1, 0, TR("„%1” változatának rögzítése").arg(r->item.title));
    if (!gate || !(r = rowById(rowId)) || r->state != Row::Pending) return;
    r->rotCart = r->rotOwn = 0;
    noVersion_.remove(rowId);
    setRowItem(*r, it, 0);
    reconcile();
    refreshTable();
}

void MainWindow::rotateRow(int rowId)
{
    Row *r = rowById(rowId);
    if (!r || r->state != Row::Pending) return;
    LockGate gate(this, {rowId}, -1, 0, TR("„%1” rotálása").arg(r->item.title));
    if (!gate || !(r = rowById(rowId)) || r->state != Row::Pending) return;
    setRowItem(*r, r->item, 1);
    reconcile();
    refreshTable();
}

void MainWindow::addVersionMenu(QMenu &menu, const Row &row)
{
    const int no = row.cartNo(), id = row.id;
    if (no <= 0) return;
    const QVector<Item> all = db_->itemVersions(no);
    const bool on = cartrot::settings(db_, no).on();
    if (row.state == Row::Pending && all.size() > 1) {
        QMenu *m = menu.addMenu(TR("Változat rögzítése"));
        for (const Item &it : all) {
            QAction *a = m->addAction(it.number() + QStringLiteral("  ") + it.title, this, [this, id, item = it.id] { fixVersion(id, item); });
            a->setEnabled(!it.noAudio());
            a->setCheckable(true);
            a->setChecked(!row.rot && it.id == row.item.id);
        }
        if (on && row.rot != 1) menu.addAction(TR("Vissza a rotációra"), this, [this, id] { rotateRow(id); });
    }
    Access::tag(menu.addAction(TR("Változatok és rotáció…"), this, [this, no] { openCart(no); }), Access::LibEdit);
}

void MainWindow::openCart(int cartNo)
{
    if (cartNo <= 0) return;
    if (cartDlg_ && cartDlg_->cartNo() != cartNo) {
        cartDlg_->close();
        if (cartDlg_ && cartDlg_->isVisible()) return;            // mentetlen módosítás: a kezelő maradt
        cartDlg_ = nullptr;
    }
    if (!cartDlg_) cartDlg_ = new CartDialog(this, cartNo);
    cartDlg_->show();
    cartDlg_->raise();
    cartDlg_->activateWindow();
}

// A számból váró, még nem rotáló sorok (a rotáció bekapcsolásakor felajánlja).
int MainWindow::fixedRowsOf(int cartNo, bool rotate)
{
    int n = 0;
    for (Row &r : rows_) {
        if (r.item.cartNo != cartNo || r.rot || r.state != Row::Pending || r.programId || r.trans.filler || rowLock(r)) continue;
        ++n;
        if (rotate) setRowItem(r, r.item, 1);
    }
    if (n && rotate) {
        reconcile();
        refreshTable();
    }
    return n;
}

void MainWindow::previewItem(int itemId)
{
    if (pflActive_) {
        stopPfl();
        return;
    }
    const Item it = db_->item(itemId);
    stopOtherPreviews(nullptr);
    auto &pfl = engine_.source(eter::Engine::Pfl);
    std::string err;
    if (!it.id || !pfl.load(it.path.toStdString(), &err)) {
        sayError(QStringLiteral("Előhallgatás"), QString::fromStdString(err), 8000);
        return;
    }
    pflActive_ = true;
    pfl.play();
    pflTitle_->setText(it.title);
}
