// Cart-számok a főablakban: hol látszik a szám, a számok kezelése, és betöltés szám szerint.
#include "ui/MainWindow.h"

#include "core/CartNumbers.h"
#include "core/CartRotation.h"
#include "db/Dialect.h"
#include "i18n.h"
#include "ui/Access.h"
#include "ui/CartwallPanel.h"
#include "ui/Library.h"
#include "ui/NumbersDialog.h"
#include "ui/PlayerWidget.h"
#include "ui/PlaylistTable.h"
#include "ui/Theme.h"

#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QSettings>
#include <QVBoxLayout>

// A playlist soraiban az elem másolata van: a közben kiosztott szám oda is eljut.
void MainWindow::refreshRowNumbers()
{
    if (!numbersInList_ && !numbersOnPlayers_) return;
    QStringList ids;
    for (const Row &r : std::as_const(rows_)) ids << QString::number(r.item.id);
    ids.removeDuplicates();
    if (ids.isEmpty()) return;
    QHash<int, QPair<int, int>> now;
    DbQuery q;
    if (!q.exec(QStringLiteral("SELECT id, cart_no, version FROM items WHERE id IN (%1)").arg(ids.join(QLatin1Char(','))))) return;
    while (q.next()) now.insert(q.value(0).toInt(), {q.value(1).toInt(), q.value(2).toInt()});
    for (Row &r : rows_) {
        const auto it = now.constFind(r.item.id);
        if (it == now.constEnd() || (r.item.cartNo == it->first && r.item.version == it->second)) continue;
        r.item.cartNo = it->first;
        r.item.version = it->second;
        if (r.player >= 0 && players_[r.player]->rowId == r.id) players_[r.player]->setMeta(playerTitle(r.item), r.item.artist);
    }
    table_->viewport()->update();
}

void MainWindow::applyNumberFormat()
{
    cartno::applyFormat(cartno::config(db_));
    QSettings s;
    numbersInList_ = s.value(QStringLiteral("numbers/playlist"), false).toBool();
    numbersOnPlayers_ = s.value(QStringLiteral("numbers/player"), false).toBool();
    refreshRowNumbers();
    for (int p = 0; p < kPlayers; ++p)
        if (const Row *r = players_[p] && players_[p]->rowId > 0 ? rowById(players_[p]->rowId) : nullptr) players_[p]->setMeta(playerTitle(r->item), r->item.artist);
    if (table_) table_->viewport()->update();
    if (library_) library_->reloadView();
    if (cartPanel_)
        for (CartButton *b : cartPanel_->findChildren<CartButton *>()) b->update();
}

QString MainWindow::listTitle(const Item &it) const { return numbersInList_ && it.cartNo > 0 ? it.number() + QStringLiteral("  ") + it.title : it.title; }
QString MainWindow::playerTitle(const Item &it) const { return numbersOnPlayers_ && it.cartNo > 0 ? it.number() + QStringLiteral("  ") + it.title : it.title; }

void MainWindow::openNumbers()
{
    if (!numbers_) numbers_ = new NumbersDialog(this);
    numbers_->show();
    numbers_->raise();
    numbers_->activateWindow();
}

// Szám beírása, Enter: a legkisebb ütemezhető változat a playlistbe (a szóló és a betöltött elemek után).
void MainWindow::openLoadByNumber()
{
    if (loadNumber_) {
        loadNumber_->raise();
        loadNumber_->activateWindow();
        return;
    }
    auto *d = new QDialog(this);
    loadNumber_ = d;
    d->setObjectName("loadNumber");
    d->setAttribute(Qt::WA_DeleteOnClose);
    d->setWindowTitle(TR("Betöltés szám szerint"));
    d->setMinimumWidth(580);
    Access::tag(d, Access::Playlist);
    auto *v = new QVBoxLayout(d);
    auto *edit = new QLineEdit;
    edit->setObjectName("loadNumberEdit");
    QFont f = edit->font();
    f.setPixelSize(22);
    edit->setFont(f);
    edit->setPlaceholderText(cartno::format(1204, 0));
    edit->setAccessibleName(TR("Cart-szám"));
    Access::free(edit);
    auto *info = new QLabel;
    info->setObjectName("loadNumberInfo");
    info->setWordWrap(true);
    info->setMinimumHeight(40);
    auto *h = new QHBoxLayout;
    auto *list = new QPushButton(TR("Playlistbe"));
    list->setObjectName("loadNumberList");
    list->setProperty("accent", true);
    list->setDefault(true);
    h->addWidget(list);
    QVector<QPushButton *> buttons{list};
    for (int p = 0; p < activePlayers_; ++p) {
        auto *b = new QPushButton(QStringLiteral("→ ") + playerLetter(p));
        b->setToolTip(TR("%1 lejátszóba").arg(playerLetter(p)));
        b->setAccessibleName(b->toolTip());
        b->setAutoDefault(false);
        h->addWidget(b);
        buttons << b;
        connect(b, &QPushButton::clicked, d, [this, d, edit, p] {
            const Item it = itemByNumber(edit->text());
            if (!it.id) return;
            if (!onProgramBus(p)) loadTrial(it, p);
            else {
                const int before = int(rows_.size()), at = firstMovable();
                appendItems({it.id}, at);
                if (rows_.size() > before) {
                    const int id = rows_[at].id;
                    pinTyped(edit->text(), id);
                    loadRowInto(id, p);
                }
            }
            d->close();
        });
    }
    auto *cart = new QPushButton(TR("Cartwallra"));
    cart->setObjectName("loadNumberCart");
    cart->setAutoDefault(false);
    h->addWidget(cart);
    buttons << cart;
    h->addStretch(1);
    v->addWidget(edit);
    v->addWidget(info);
    v->addLayout(h);
    auto look = [this, edit, info, buttons] {
        const Item it = itemByNumber(edit->text());
        const QVector<Item> all = it.cartNo > 0 ? db_->itemVersions(it.cartNo) : QVector<Item>();
        QString t;
        if (it.id) {
            t = it.number() + QStringLiteral("  ") + (it.artist.isEmpty() ? it.title : it.artist + QStringLiteral(" – ") + it.title) + QStringLiteral("  ·  ") + formatMs(it.airMs());
            if (all.size() > 1) t += QStringLiteral("  ·  ") + TR("%1 változat").arg(all.size());
            int no = 0, ver = -1;
            if (const cartrot::Settings r = cartrot::settings(db_, it.cartNo); r.on() && cartno::parse(edit->text(), &no, &ver) && ver < 0)
                t += QStringLiteral("  ·  ⟳ ") + cartrot::modeName(r.mode);
            if (missingItems_.contains(it.id)) t += QStringLiteral("  ·  ") + TR("hiányzó fájl");
            else if (!it.enabled) t += QStringLiteral("  ·  ") + TR("kikapcsolva");
        } else if (!edit->text().trimmed().isEmpty()) t = TR("Nincs ilyen szám.");
        info->setText(t);
        for (QPushButton *b : buttons) b->setEnabled(it.id && !it.noAudio());
    };
    connect(edit, &QLineEdit::textChanged, d, look);
    connect(list, &QPushButton::clicked, d, [this, d, edit] {
        const Item it = itemByNumber(edit->text());
        if (!it.id) return;
        int at = firstMovable();
        while (at < rows_.size() && rows_[at].state == Row::Cued) ++at;
        const int before = int(rows_.size());
        appendItems({it.id}, at);
        if (rows_.size() > before && at < rows_.size()) {
            pinTyped(edit->text(), rows_[at].id);
            reconcile();
            refreshTable();
        }
        say(TR("„%1” beillesztve a playlistbe.").arg(it.title));
        d->close();
    });
    connect(cart, &QPushButton::clicked, d, [this, d, edit] {
        const Item it = itemByNumber(edit->text());
        if (!it.id || !cartPanel_) return;
        int slot = 0;
        while (slot < CartwallPanel::kSlots && cartPanel_->hasCart(slot)) ++slot;
        if (slot >= CartwallPanel::kSlots) return;
        cartPanel_->assignItems(slot, {it.id});
        say(TR("„%1” a cartwall %2. gombján van.").arg(it.title).arg(slot + 1));
        d->close();
    });
    look();
    d->show();
    edit->setFocus();
}

// A beírt szám eleme; változat nélkül az első, amelyik szólhat.
Item MainWindow::itemByNumber(const QString &text) const
{
    int no = 0, ver = -1;
    if (!cartno::parse(text, &no, &ver)) return {};
    const QVector<Item> all = db_->itemVersions(no);
    if (ver >= 0) {
        for (const Item &it : all)
            if (it.version == ver) return it;
        return {};
    }
    for (const Item &it : all)
        if (it.enabled && !it.noAudio() && !missingItems_.contains(it.id) && it.validAt(eter::now())) return it;
    return all.value(0);
}
