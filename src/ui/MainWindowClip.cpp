// A playlist sorainak másolása, kivágása és beillesztése (Ctrl+C, Ctrl+X, Ctrl+V és a helyi menü). A jegyzetsoré külön van
// (copyNote, pasteNote): mindig az van a vágólapon, amit utoljára másoltak.
#include "core/StationTime.h"
#include "i18n.h"
#include "ui/Access.h"
#include "ui/MainWindow.h"
#include "ui/PlayerWidget.h"
#include "ui/PlaylistTable.h"

#include <QApplication>
#include <QClipboard>
#include <QItemSelectionModel>
#include <QMenu>
#include <QTableWidget>

void MainWindow::copyRows(bool cut)
{
    if (selectedNoteRowId() >= 0) {
        copyNote(cut);
        return;
    }
    QVector<int> ids = selectedRowIds();
    if (const int v = table_->currentRow(); ids.size() <= 1 && v >= 0 && v < view_.size() && view_[v].kind == ViewRow::Header) {
        ids.clear();
        for (int i = view_[v].first; i < view_[v].first + view_[v].count && i < rows_.size(); ++i) ids << rows_[i].id;
    }
    if (ids.isEmpty()) {
        say(TR("Jelöld ki a másolni kívánt sorokat."));
        return;
    }
    // A kampány reklámját a reklámtervező teszi be, és a teljesítését is számolja; a védett műsor és az időzített esemény sora
    // a saját ablakához tartozik. Ami szól vagy már lement, az másolható, de nem vágható ki.
    QSet<int> campaign;
    {
        const QHash<int, qint64> due = db_->adEntryDue(ids);
        for (auto it = due.cbegin(); it != due.cend(); ++it)
            if (it.value() > 0) campaign.insert(it.key());
    }
    QVector<int> take;
    int left = 0;
    for (int i = 0; i < rows_.size(); ++i) {                        // a lista sorrendjében
        const Row &r = rows_[i];
        if (!ids.contains(r.id)) continue;
        const bool fixedPlace = r.state != Row::Pending && r.state != Row::Cued;
        if (campaign.contains(r.id) || (cut && (fixedPlace || r.programId || r.timed))) ++left;
        else take << r.id;
    }
    if (take.isEmpty()) {
        say(cut ? TR("Ezek a sorok nem vághatók ki (szólnak, lementek, kampány reklámjai, vagy védett műsorhoz, időzítéshez tartoznak).")
                : TR("Kampány reklámja nem másolható: a reklámtervező teszi be."), 8000);
        return;
    }
    LockGate gate(this, cut ? take : QVector<int>{}, -1, 0, TR("%1 sor kivágása").arg(take.size()));
    if (cut && !gate) return;

    rowClip_.clear();
    noteClip_.clear();
    rowClipCut_ = cut;
    QStringList text;
    QHash<int, int> groupTotal, groupTaken;
    for (const Row &r : std::as_const(rows_))
        if (r.groupId) {
            ++groupTotal[r.groupId];
            if (take.contains(r.id)) ++groupTaken[r.groupId];
        }
    int prev = -1;                                                  // az utolsó önálló (nem ráfektetett) sor a vágólapon
    for (int id : std::as_const(take)) {
        const Row &r = *rowById(id);
        ClipRow c;
        c.row.entryId = r.id;
        c.row.itemId = ownItem(r);
        c.row.playlistKey = r.playlistKey;
        c.row.groupId = r.groupId;
        c.row.groupName = r.groupName;
        if (r.fixedRaw.isValid()) c.row.fixedStartS = int(eter::keyStart(r.playlistKey).secsTo(r.fixedRaw));
        c.row.overlay = r.overlay;
        c.row.overlayOffsetMs = r.overlayOffsetMs;
        c.row.overlayDuckDb = r.overlayDuckDb;
        c.row.note = r.note;
        c.row.trans = r.trans;
        c.row.trans.adjust = ClockTrans::NoAdjust;
        c.row.trans.filler = false;                                 // kézzel beillesztve rendes elem
        c.row.scheduled = r.scheduled;
        c.row.parked = r.parked && r.trans.adjust != ClockTrans::Out;
        c.row.rot = r.rot;
        c.block = r.groupId && groupTotal.value(r.groupId) == groupTaken.value(r.groupId);
        if (!r.overlay) {
            if (prev >= 0)
                if (const Transition t = db_->transition(r.id); t.toEntryId && t.fromEntryId == rowClip_[prev].row.entryId) {
                    c.mix = t;
                    c.mixFrom = prev;
                }
            prev = int(rowClip_.size());
        }
        rowClip_.push_back(c);
        text << (r.item.artist.isEmpty() ? r.item.title : r.item.artist + QStringLiteral(" – ") + r.item.title);
    }
    QApplication::clipboard()->setText(text.join(QLatin1Char('\n')));   // más programba szövegként illeszthető
    if (cut) {
        PlaylistUndo undo(this, TR("kivágás"));
        Database::Batch batch(db_);
        for (int id : std::as_const(take)) {
            const int i = indexOfRow(id);
            if (i < 0) continue;
            if (rows_[i].state == Row::Cued && rows_[i].player >= 0) players_[rows_[i].player]->eject();
            dropTimedEntry(id);
            db_->deleteEntry(id);
            rows_.remove(i);
        }
        table_->clearSelection();
        reconcile();
        refreshTable();
    }
    QString msg = cut ? TR("%1 sor kivágva. Beillesztés: Ctrl+V vagy jobb klikk.").arg(take.size())
                      : TR("%1 sor másolva. Beillesztés: Ctrl+V vagy jobb klikk.").arg(take.size());
    if (left) msg += QLatin1Char(' ') + TR("%1 sor kimaradt (szól, lement, kampány reklámja, vagy védett műsorhoz, időzítéshez tartozik).").arg(left);
    say(msg, 8000);
}

void MainWindow::pasteRows(int rowId, bool after)
{
    if (rowClip_.isEmpty()) {
        if (!noteClip_.isEmpty()) pasteNote();
        else say(TR("A vágólapon nincs playlist-sor. Jelölj ki sorokat, és másold vagy vágd ki őket."));
        return;
    }
    if (rowId < 0) {
        const QVector<int> sel = selectedRowIds();
        const int v = table_->currentRow();
        if (!sel.isEmpty()) rowId = sel.last();
        else if (v >= 0 && v < view_.size() && view_[v].kind == ViewRow::Header) rowId = rows_[view_[v].first + view_[v].count - 1].id;
    }
    const int ref = rowId >= 0 ? indexOfRow(rowId) : -1;
    int at = ref < 0 ? int(rows_.size()) : ref + (after ? 1 : 0);
    if (after)
        while (at > 0 && at < rows_.size() && rows_[at].overlay && !rowClip_.first().row.overlay) ++at;   // a ráfektetett elem az előtte állóval marad
    at = std::clamp(at, firstMovable(), int(rows_.size()));
    if (at > 0 && at < rows_.size() && rows_[at].programId && rows_[at - 1].programId == rows_[at].programId) {
        say(TR("Védett műsor közé nem illeszthető be; a tartalmát a „Védett műsor…” ablakban módosíthatod."), 8000);
        return;
    }
    LockGate gate(this, {}, at, 0, TR("%1 sor beillesztése").arg(rowClip_.size()));
    if (!gate) return;

    int key = 0, playlist = db_->playlistFor(eter::now(), &key);
    // Az óra: a megadott soré; ha az már lement, a beszúrási hely mögött álló soré.
    if (ref >= 0 && ref >= firstMovable()) {
        playlist = rows_[ref].playlistId;
        key = rows_[ref].playlistKey;
    } else if (at < rows_.size()) {
        playlist = rows_[at].playlistId;
        key = rows_[at].playlistKey;
    } else if (at > 0 && rows_[at - 1].playlistKey > key) {
        playlist = rows_[at - 1].playlistId;
        key = rows_[at - 1].playlistKey;
    }
    // Blokk belsejébe illesztve a blokk tagja lesz, hogy a blokk ne szakadjon ketté.
    const bool inside = at > 0 && at < rows_.size() && rows_[at - 1].groupId && rows_[at - 1].groupId == rows_[at].groupId;
    const int hostGroup = inside ? rows_[at].groupId : 0;
    const QString hostName = inside ? rows_[at].groupName : QString();

    PlaylistUndo undo(this, TR("beillesztés"));
    QVector<int> newIds(rowClip_.size(), 0);
    int added = 0, unfixed = 0, gone = 0;
    {
        Database::Batch batch(db_);
        QHash<int, int> groups;
        for (int k = 0; k < rowClip_.size(); ++k) {
            const ClipRow &c = rowClip_[k];
            const UndoRow &u = c.row;
            if (!db_->item(u.itemId).id) {
                ++gone;
                continue;
            }
            int gid = hostGroup;
            QString gname = hostName;
            if (!gid && c.block) {
                if (!groups.contains(u.groupId)) groups.insert(u.groupId, db_->nextGroupId());
                gid = groups.value(u.groupId);
                gname = u.groupName;
            }
            // Fix idő csak áthelyezéskor marad, és csak ugyanabban az órában: két elem ne várjon ugyanarra az időpontra.
            const bool keepFix = rowClipCut_ && u.fixedStartS >= 0 && u.playlistKey == key;
            if (u.fixedStartS >= 0 && !keepFix) ++unfixed;
            const Entry e = db_->addEntry(playlist, u.itemId, rowClipCut_ && u.scheduled ? QStringLiteral("scheduler") : QStringLiteral("manual"),
                                          keepFix ? u.fixedStartS : -1, gid, gname);
            if (!e.id) continue;
            // Ráfektetett marad, ha a vágólapon is két elem között állt; egyedül másolva önálló.
            const bool overlay = u.overlay && (rowClipCut_ || (k > 0 && k + 1 < rowClip_.size()));
            if (overlay) db_->setEntryOverlay(e.id, true, u.overlayOffsetMs, u.overlayDuckDb);
            if (!u.trans.isPlain()) db_->setEntryTrans(e.id, u.trans);
            if (!u.note.isEmpty() && !gid) db_->setEntryNote(e.id, u.note);
            if (u.parked) db_->setEntryParked(e.id, true);
            Row row = makeRow(e);
            if (!u.rot && row.rot) setRowItem(row, row.item, 0);
            row.overlay = overlay;
            row.overlayOffsetMs = overlay ? u.overlayOffsetMs : 0;
            row.overlayDuckDb = overlay ? u.overlayDuckDb : 0;
            row.trans = u.trans;
            row.parked = u.parked;
            if (!gid) row.note = u.note;
            applyHardTime(row);
            rows_.insert(at++, row);
            newIds[k] = e.id;
            ++added;
            if (c.mixFrom >= 0 && newIds[c.mixFrom]) {
                Transition t = c.mix;
                t.toEntryId = e.id;
                t.fromEntryId = newIds[c.mixFrom];
                db_->saveTransition(t);
            }
        }
        if (added) persistOrder();
    }
    if (!added) {
        say(TR("A vágólapon lévő elemek már nincsenek a hangtárban."));
        return;
    }
    rowClipCut_ = false;                                            // a következő beillesztés már másolat
    ++mixVersion_;
    reconcile();
    refreshTable();
    // A beillesztett sorok kijelölve.
    table_->clearSelection();
    int first = -1;
    for (int v = 0; v < view_.size(); ++v)
        if (view_[v].kind == ViewRow::Item && newIds.contains(rows_[view_[v].row].id)) {
            if (first < 0) table_->setCurrentCell(first = v, 0);
            table_->selectionModel()->select(table_->model()->index(v, 0), QItemSelectionModel::Select | QItemSelectionModel::Rows);
        }
    QString msg = TR("%1 sor beillesztve.").arg(added);
    if (unfixed) msg += QLatin1Char(' ') + TR("%1 sor fix időpontja nem került át.").arg(unfixed);
    if (gone) msg += QLatin1Char(' ') + TR("%1 elem már nincs a hangtárban.").arg(gone);
    say(msg, 8000);
}

// A helyi menü közös része: másolás, kivágás, beillesztés a sor elé és mögé.
void MainWindow::addClipMenu(QMenu &menu, int firstRowId, int lastRowId)
{
    const int n = int(selectedRowIds().size());
    Access::free(menu.addAction(n > 1 ? TR("Másolás (%1 sor)").arg(n) : TR("Másolás"), QKeySequence::Copy, this, [this] { copyRows(false); }));
    menu.addAction(n > 1 ? TR("Kivágás (%1 sor)").arg(n) : TR("Kivágás"), QKeySequence::Cut, this, [this] { copyRows(true); });
    if (rowClip_.isEmpty()) return;
    const int c = int(rowClip_.size());
    menu.addAction(TR("Beillesztés elé (%1 sor)").arg(c), this, [this, firstRowId] { pasteRows(firstRowId, false); });
    menu.addAction(TR("Beillesztés mögé (%1 sor)").arg(c), QKeySequence::Paste, this,
                   [this, id = lastRowId >= 0 ? lastRowId : firstRowId, n] { pasteRows(n > 1 ? -1 : id, true); });
}
