#include "ui/Access.h"
#include "core/StationTime.h"
#include "ProductionPage.h"
#include "DateText.h"
#include "Library.h"
#include "SpotEditor.h"
#include "Theme.h"
#include "Widgets.h"
#include "audio/Engine.h"
#include "core/VolumeEnvelope.h"
#include "core/CartNumbers.h"
#include "i18n.h"

#include <QHeaderView>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QTreeWidget>
#include <QTreeWidgetItemIterator>
#include <QMenu>
#include <QProgressBar>
#include <QPushButton>
#include <QScrollBar>
#include <QSettings>
#include <QSplitter>
#include <QTableView>
#include <QTimer>
#include <QVBoxLayout>
#include <algorithm>

using eter::Engine;

// ------------------------------------------------------------- modell

QString ProductionModel::stateText(StateKind k)
{
    switch (k) {
    case Valid: return TR("érvényes");
    case LastDay: return TR("ma lejár");
    case NotYet: return TR("még nem érvényes");
    case Expired: return TR("lejárt");
    case Missing: return TR("hiányzó fájl");
    case NoAudio: return TR("nincs hang");
    case Disabled: return TR("letiltva");
    }
    return {};
}

ProductionModel::StateKind ProductionModel::stateOf(const Item &it) const
{
    if (it.noAudio()) return NoAudio;
    if (missing_.contains(it.id)) return Missing;
    if (!it.enabled) return Disabled;
    const QDateTime now = eter::wallNow();
    const int today = Item::dayKey(now.date()), minute = now.time().hour() * 60 + now.time().minute();
    if (it.validUntil && (today > it.validUntil || (today == it.validUntil && minute > it.validUntilMin))) return Expired;
    if (it.validFrom && (today < it.validFrom || (today == it.validFrom && minute < it.validFromMin))) return NotYet;
    if (it.validUntil == today) return LastDay;
    return Valid;
}

void ProductionModel::setItems(const QVector<Item> &all, const QSet<int> &missing)
{
    beginResetModel();
    all_ = all;
    missing_ = missing;
    apply();
    endResetModel();
}

void ProductionModel::setFilter(const QSet<int> &categories, const QString &text)
{
    beginResetModel();
    cats_ = categories;
    text_ = text.simplified();
    apply();
    endResetModel();
}

void ProductionModel::apply()
{
    rows_.clear();
    const QStringList words = text_.split(QLatin1Char(' '), Qt::SkipEmptyParts);
    for (int i = 0; i < all_.size(); ++i) {
        const Item &it = all_[i];
        if (!cats_.isEmpty() && !it.inAnyCategory(cats_)) continue;
        const bool hit = std::all_of(words.begin(), words.end(), [&](const QString &w) {
            return it.title.contains(w, Qt::CaseInsensitive) || it.artist.contains(w, Qt::CaseInsensitive) || it.client.contains(w, Qt::CaseInsensitive)
                   || it.talent.contains(w, Qt::CaseInsensitive) || cartno::matches(it.cartNo, it.version, w);
        });
        if (hit) rows_ << i;
    }
    // A nap és perc egy számban (a rendezéshez); a hiányzó dátum a végére kerül.
    auto when = [](int day, int minute) { return day ? qint64(day) * 1440 + minute : std::numeric_limits<qint64>::max(); };
    auto byNumber = [&](const Item &a, const Item &b) {
        const bool na = a.cartNo > 0, nb = b.cartNo > 0;                    // szám nélküliek a végén, cím szerint
        if (na != nb) return na ? -1 : 1;
        if (na && a.cartNo != b.cartNo) return a.cartNo < b.cartNo ? -1 : 1;
        if (na && a.version != b.version) return a.version < b.version ? -1 : 1;
        return 0;
    };
    auto cmp = [&](const Item &a, const Item &b) -> int {
        auto c3 = [](auto x, auto y) { return x < y ? -1 : y < x ? 1 : 0; };
        switch (sortColumn_) {
        case Number: return byNumber(a, b);
        case Title: return collator_.compare(a.title, b.title);
        case Type: return collator_.compare(a.categoryName, b.categoryName);
        case Length: return c3(a.durationMs, b.durationMs);
        case From: return c3(when(a.validFrom, a.validFromMin), when(b.validFrom, b.validFromMin));
        case Until: return c3(when(a.validUntil, a.validUntilMin), when(b.validUntil, b.validUntilMin));
        case State: return c3(int(stateOf(a)), int(stateOf(b)));
        default: return 0;
        }
    };
    std::stable_sort(rows_.begin(), rows_.end(), [&](int x, int y) {
        const int c = cmp(all_[x], all_[y]);
        if (c) return order_ == Qt::AscendingOrder ? c < 0 : c > 0;
        return collator_.compare(all_[x].title, all_[y].title) < 0;
    });
}

void ProductionModel::sort(int column, Qt::SortOrder order)
{
    emit layoutAboutToBeChanged();
    const QModelIndexList old = persistentIndexList();
    QVector<int> ids;
    for (const QModelIndex &i : old) ids << (at(i.row()) ? at(i.row())->id : 0);
    sortColumn_ = column;
    order_ = order;
    apply();
    QModelIndexList now;
    for (int i = 0; i < old.size(); ++i) now << index(rowOf(ids[i]), old[i].column());
    changePersistentIndexList(old, now);
    emit layoutChanged();
}

int ProductionModel::rowOf(int itemId) const
{
    for (int r = 0; r < rows_.size(); ++r)
        if (all_[rows_[r]].id == itemId) return r;
    return -1;
}

QVariant ProductionModel::headerData(int section, Qt::Orientation o, int role) const
{
    if (o != Qt::Horizontal || role != Qt::DisplayRole) return {};
    const QString names[] = {TR("Szám"), TR("Cím"), TR("Típus"), TR("Hossz"), TR("Kezdet"), TR("Vége"), TR("Állapot"), TR("A hang")};
    return section >= 0 && section <= ColumnCount ? names[section] : QString();
}

QVariant ProductionModel::data(const QModelIndex &index, int role) const
{
    const Item *it = at(index.row());
    if (!it) return {};
    if (role == Qt::DisplayRole) {
        switch (index.column()) {
        case Number: return it->number();
        case Title: return it->artist.isEmpty() ? it->title : it->title + QStringLiteral(" – ") + it->artist;
        case Type: return it->categoryName;
        case Length: return it->noAudio() ? QStringLiteral("–") : formatMs(it->durationMs);
        case From: return spots::timeText(it->validFrom, it->validFromMin);
        case Until: return spots::timeText(it->validUntil, it->validUntilMin);
        case State: return stateText(stateOf(*it));
        case Place: return place ? place(*it) : QString();
        }
    }
    if (role == Qt::ForegroundRole && index.column() == State) {
        switch (stateOf(*it)) {
        case Valid: return theme::green;
        case LastDay: return theme::amber;
        case NotYet: return theme::blue;
        case Disabled: return theme::muted;
        default: return theme::red;
        }
    }
    if (role == Qt::DecorationRole && index.column() == Type) return swatchIcon(QColor(it->color));
    if (role == Qt::TextAlignmentRole && index.column() == Length) return int(Qt::AlignRight | Qt::AlignVCenter);
    if (role == Qt::ToolTipRole) {
        QStringList t{it->title};
        if (!it->client.isEmpty()) t << TR("Ügyfél: %1").arg(it->client);
        if (!it->talent.isEmpty()) t << TR("Bemondó: %1").arg(it->talent);
        if (!it->outCue.isEmpty()) t << TR("Kimenő szöveg: %1").arg(it->outCue);
        if (!it->coopName.isEmpty()) t << TR("Közös reklám: %1, %2%").arg(it->coopName).arg(it->coopPct);
        if (!it->comment.isEmpty()) t << it->comment;
        return t.join(QLatin1Char('\n'));
    }
    return {};
}

// ------------------------------------------------------------- oldal

ProductionPage::ProductionPage(Database *db, Engine *engine, std::function<QSet<int>()> missing, QWidget *parent)
    : QWidget(parent), db_(db), engine_(engine), missing_(std::move(missing))
{
    auto *root = new QVBoxLayout(this);
    root->setContentsMargins(0, 0, 0, 0);
    auto *split = new QSplitter;
    split->setChildrenCollapsible(false);
    root->addWidget(split);
    auto *left = new QFrame;
    left->setObjectName("panel");
    auto *lv = new QVBoxLayout(left);
    lv->setContentsMargins(10, 12, 10, 10);
    auto *cap = new QLabel(TR("KATEGÓRIÁK"));
    cap->setObjectName("caption");
    lv->addWidget(cap);
    // Mint a Hangtár fája: típusok, alattuk a kategóriák és alkategóriák, az elemszám a jobb szélen.
    cats_ = new QTreeWidget;
    cats_->setObjectName("productionTree");
    cats_->setAccessibleName(TR("Kategóriák"));
    cats_->setColumnCount(2);
    cats_->setHeaderHidden(true);
    cats_->header()->setStretchLastSection(false);
    cats_->header()->setMinimumSectionSize(20);
    cats_->header()->setSectionResizeMode(0, QHeaderView::Stretch);
    cats_->header()->setSectionResizeMode(1, QHeaderView::ResizeToContents);
    cats_->setIndentation(13);
    cats_->setIconSize(QSize(12, 12));
    cats_->setUniformRowHeights(true);
    cats_->setFrameShape(QFrame::NoFrame);
    cats_->setStyleSheet(QStringLiteral("QTreeWidget::item { padding: 5px 4px; }"));
    cats_->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    lv->addWidget(cats_, 1);
    split->addWidget(left);

    auto *right = new QFrame;
    right->setObjectName("panel");
    auto *rv = new QVBoxLayout(right);
    rv->setContentsMargins(12, 10, 12, 10);
    rv->setSpacing(8);
    split->addWidget(right);
    split->setStretchFactor(1, 1);
    split->setSizes({250, 950});
    if (const QByteArray st = QSettings().value(QStringLiteral("production/split")).toByteArray(); !st.isEmpty()) split->restoreState(st);
    connect(split, &QSplitter::splitterMoved, this, [split] { QSettings().setValue(QStringLiteral("production/split"), split->saveState()); });

    auto *tools = new QWidget;
    auto *flow = new FlowLayout(tools);
    flow->setContentsMargins(0, 0, 0, 0);
    flow->setSpacing(6);
    auto btn = [flow](const QString &t, const QString &tip = {}) {
        auto *b = new QPushButton(t);
        b->setToolTip(tip);
        b->setFocusPolicy(Qt::TabFocus);
        flow->addWidget(b);
        return b;
    };
    auto *add = btn(TR("+ Új"));
    add->setProperty("accent", true);
    auto *menu = new QMenu(add);
    menu->addAction(TR("Reklám hangfájlból…"), this, [this] { emit newSpotRequested(true); });
    menu->addAction(TR("Reklám hang nélkül (a felvétel később készül)"), this, [this] { emit newSpotRequested(false); });
    menu->addSeparator();
    menu->addAction(TR("Más elem hangfájlból…"), this, &ProductionPage::importRequested);
    menu->addAction(TR("Felvétel…"), this, [this] { emit recordRequested(currentCategory()); });
    add->setMenu(menu);
    version_ = btn(TR("Új változat"), TR("Ugyanaz a szám, a következő sorszámmal és új hanggal; az adatai és a kampánya az eredetié."));
    auto *vm = new QMenu(version_);
    vm->addAction(TR("Hangfájlból…"), this, [this] { emit newVersionRequested(currentItem(), 0); });
    vm->addAction(TR("Felvétellel…"), this, [this] { emit newVersionRequested(currentItem(), 1); });
    vm->addAction(TR("Hang nélkül (a felvétel később készül)"), this, [this] { emit newVersionRequested(currentItem(), 2); });
    version_->setMenu(vm);
    edit_ = btn(TR("Szerkesztés"));
    auto *rec = btn(TR("●  Felvétel…"), TR("Hangfelvétel a hangtárba bármelyik bemenetről, adás közben is"));
    auto *imp = btn(TR("Importálás"));
    auto *im = new QMenu(imp);
    im->addAction(TR("Hangfájlok…"), this, &ProductionPage::importRequested);
    readPackage_ = im->addAction(TR("Éter-csomag…"), this, &ProductionPage::readPackageRequested);
    imp->setMenu(im);
    send_ = btn(TR("Küldés…"), TR("A kijelölt elemek küldése egy másik Éternek, minden adatukkal"));
    pack_ = btn(TR("Mentés…"), TR("A kijelölt elemek mentése egy csomagba: a hangfájlok és minden adatuk"));
    delete_ = btn(TR("Törlés…"), TR("A kijelölt elemek törlése, és a lejárt elemek törlésének szabálya"));
    delete_->setProperty("danger", true);
    auto *toolRow = new QHBoxLayout;
    toolRow->addWidget(tools, 1);
    search_ = new QLineEdit;
    Access::free(search_);
    search_->setPlaceholderText(TR("Szám, cím, ügyfél"));
    search_->setClearButtonEnabled(true);
    search_->setFixedWidth(210);
    toolRow->addWidget(search_, 0, Qt::AlignTop);
    rv->addLayout(toolRow);

    model_ = new ProductionModel(this);
    view_ = new QTableView;
    view_->setModel(model_);
    view_->setSelectionBehavior(QAbstractItemView::SelectRows);
    view_->setSelectionMode(QAbstractItemView::ExtendedSelection);
    view_->setEditTriggers(QAbstractItemView::NoEditTriggers);
    view_->setShowGrid(false);
    view_->setAlternatingRowColors(false);
    view_->setWordWrap(false);
    view_->verticalHeader()->hide();
    view_->verticalHeader()->setDefaultSectionSize(30);
    view_->setContextMenuPolicy(Qt::CustomContextMenu);
    view_->setAccessibleName(TR("Produkció: a hangtár elemei"));
    const int widths[] = {84, 330, 120, 66, 140, 140, 130};
    for (int c = 0; c < ProductionModel::ColumnCount; ++c) view_->setColumnWidth(c, widths[c]);
    view_->horizontalHeader()->setHighlightSections(false);
    view_->horizontalHeader()->setStretchLastSection(true);
    view_->horizontalHeader()->setDefaultAlignment(Qt::AlignLeft | Qt::AlignVCenter);
    view_->setSortingEnabled(true);
    view_->sortByColumn(ProductionModel::Number, Qt::AscendingOrder);
    makeColumnsResizable(view_, QStringLiteral("production"));
    view_->installEventFilter(this);
    rv->addWidget(view_, 1);
    empty_ = new QLabel(TR("Nincs ilyen elem."), view_);
    empty_->setObjectName("small");
    empty_->move(16, 44);
    empty_->hide();

    auto *bar = new QHBoxLayout;
    bar->setSpacing(12);
    play_ = new QPushButton(TR("▶  Meghallgatás"));
    Access::free(play_);
    play_->setProperty("accent", true);
    play_->setToolTip(TR("Az előhallgatás kimenetén szól, nem megy adásba · Szóköz"));
    auto *mid = new QVBoxLayout;
    mid->setSpacing(6);
    auto *midTop = new QHBoxLayout;
    title_ = new QLabel;
    title_->setTextFormat(Qt::PlainText);
    title_->setMinimumWidth(80);
    time_ = new QLabel;
    midTop->addWidget(title_, 1);
    midTop->addWidget(time_);
    progress_ = new QProgressBar;
    progress_->setTextVisible(false);
    progress_->setRange(0, 1000);
    progress_->setFixedHeight(6);
    mid->addLayout(midTop);
    mid->addWidget(progress_);
    output_ = new QLabel;
    output_->setObjectName("small");
    bar->addWidget(play_);
    bar->addLayout(mid, 1);
    bar->addWidget(output_);
    rv->addLayout(bar);

    timer_ = new QTimer(this);
    timer_->setInterval(50);
    connect(timer_, &QTimer::timeout, this, [this] {
        auto &src = engine_->source(Engine::Pfl);
        if (playing_.empty()) return;
        if (src.path() != playing_) {                                    // más kapta meg az előhallgatást
            releasePreview();
            return;
        }
        if (src.takeFinished() || !src.playing()) {
            stopPreview();
            return;
        }
        const qint64 pos = src.position() * 1000 / eter::kRate, dur = std::max<qint64>(1, src.duration() * 1000 / eter::kRate);
        progress_->setValue(int(pos * 1000 / dur));
        time_->setText(QStringLiteral("%1 / %2").arg(formatMs(pos), formatMs(dur)));
    });
    delay_ = new QTimer(this);
    delay_->setSingleShot(true);
    delay_->setInterval(150);
    connect(delay_, &QTimer::timeout, this, [this] { if (isVisible()) reloadNow(); else stale_ = true; });
    auto later = [this] { stale_ = true; if (isVisible()) delay_->start(); };
    connect(db_, &Database::itemsChanged, this, later);
    connect(db_, &Database::itemsUpdated, this, later);
    connect(db_, &Database::itemAnalyzed, this, later);
    connect(db_, &Database::categoriesChanged, this, later);
    auto *minute = new QTimer(this);                                     // az állapotok (lejárt, ma lejár) az idővel változnak
    connect(minute, &QTimer::timeout, view_->viewport(), qOverload<>(&QWidget::update));
    minute->start(30000);

    connect(cats_, &QTreeWidget::currentItemChanged, this, [this] { if (!filling_) applyFilter(); });
    auto fold = [this](QTreeWidgetItem *n, bool open) {
        if (filling_) return;
        QStringList closed = QSettings().value(QStringLiteral("production/closed")).toStringList();
        const QString key = nodeKey(n);
        closed.removeAll(key);
        if (!open) closed << key;
        QSettings().setValue(QStringLiteral("production/closed"), closed);
    };
    connect(cats_, &QTreeWidget::itemExpanded, this, [fold](QTreeWidgetItem *n) { fold(n, true); });
    connect(cats_, &QTreeWidget::itemCollapsed, this, [fold](QTreeWidgetItem *n) { fold(n, false); });
    connect(search_, &QLineEdit::textChanged, this, &ProductionPage::applyFilter);
    connect(view_->selectionModel(), &QItemSelectionModel::selectionChanged, this, &ProductionPage::updateButtons);
    connect(view_, &QTableView::doubleClicked, this, [this](const QModelIndex &i) { if (const Item *it = model_->at(i.row())) emit editRequested(it->id); });
    connect(view_, &QWidget::customContextMenuRequested, this, &ProductionPage::contextMenu);
    connect(edit_, &QPushButton::clicked, this, [this] { if (const int id = currentItem()) emit editRequested(id); });
    connect(rec, &QPushButton::clicked, this, [this] { emit recordRequested(currentCategory()); });
    connect(send_, &QPushButton::clicked, this, [this] { emit sendRequested(selectedItems()); });
    connect(pack_, &QPushButton::clicked, this, [this] { emit packageRequested(selectedItems()); });
    connect(delete_, &QPushButton::clicked, this, [this] { emit deleteRequested(selectedItems()); });
    connect(play_, &QPushButton::clicked, this, &ProductionPage::togglePreview);
    updateButtons();
}

void ProductionPage::showEvent(QShowEvent *e)
{
    QWidget::showEvent(e);
    if (stale_) reloadNow();
}

void ProductionPage::reload()
{
    stale_ = true;
    if (isVisible()) reloadNow();
}

void ProductionPage::reloadNow()
{
    stale_ = false;
    delay_->stop();
    const int keep = currentItem();
    const QString sel = nodeKey(cats_->currentItem());
    const int treeScroll = cats_->verticalScrollBar()->value();
    const int scroll = view_->verticalScrollBar() ? view_->verticalScrollBar()->value() : 0;
    const QVector<Item> all = db_->items();
    filling_ = true;
    cats_->clear();
    const QVector<Category> list = db_->itemCategories();
    const QStringList closed = QSettings().value(QStringLiteral("production/closed")).toStringList();
    QTreeWidgetItem *current = nullptr;
    auto add = [&](QTreeWidgetItem *parent, const QString &name, int count, int id, const QString &kind) {
        auto *n = parent ? new QTreeWidgetItem(parent) : new QTreeWidgetItem(cats_);
        n->setText(0, name);
        n->setToolTip(0, name);
        n->setText(1, i18n::locale().toString(count));
        n->setTextAlignment(1, Qt::AlignRight | Qt::AlignVCenter);
        n->setForeground(1, theme::c("#9aa3b0"));
        n->setData(0, Qt::UserRole, id);
        n->setData(0, Qt::UserRole + 1, kind);
        if (nodeKey(n) == sel) current = n;
        return n;
    };
    QTreeWidgetItem *allNode = add(nullptr, TR("Minden elem"), int(all.size()), 0, QString());
    for (const QString &kind : kindKeys()) {
        QSet<int> ids;
        for (const Category &c : list)
            if (c.kind == kind) ids.insert(c.id);
        if (ids.isEmpty()) continue;
        const int count = int(std::count_if(all.cbegin(), all.cend(), [&](const Item &it) { return it.inAnyCategory(ids); }));
        QTreeWidgetItem *k = add(nullptr, kindLabel(kind), count, 0, kind);
        QFont bold = cats_->font();
        bold.setWeight(QFont::DemiBold);
        k->setFont(0, bold);
        QHash<int, QTreeWidgetItem *> nodes;
        for (const Category &c : list) {                                 // a lista fa szerint rendezett: a szülő előbb jön
            if (c.kind != kind) continue;
            QTreeWidgetItem *n = add(nodes.value(c.parentId, k), c.name, c.branchCount, c.id, QString());
            n->setToolTip(0, c.label());
            n->setIcon(0, swatchIcon(QColor(c.color)));
            nodes.insert(c.id, n);
        }
        k->setExpanded(!closed.contains(nodeKey(k)));
        for (QTreeWidgetItem *n : std::as_const(nodes)) n->setExpanded(!closed.contains(nodeKey(n)));
    }
    cats_->setCurrentItem(current ? current : allNode);
    cats_->verticalScrollBar()->setValue(treeScroll);
    filling_ = false;
    model_->setItems(all, missing_ ? missing_() : QSet<int>());
    applyFilter();
    if (keep) selectItem(keep);
    if (view_->verticalScrollBar()) view_->verticalScrollBar()->setValue(scroll);
}

// A fa csomópontjának állandó neve: „k:típus”, „c:azonosító”, vagy üres (Minden elem).
QString ProductionPage::nodeKey(const QTreeWidgetItem *n)
{
    if (!n) return {};
    const QString kind = n->data(0, Qt::UserRole + 1).toString();
    const int id = n->data(0, Qt::UserRole).toInt();
    return !kind.isEmpty() ? QStringLiteral("k:") + kind : id ? QStringLiteral("c:%1").arg(id) : QString();
}

int ProductionPage::currentCategory() const { return cats_->currentItem() ? cats_->currentItem()->data(0, Qt::UserRole).toInt() : 0; }

// A kijelölt csomópont kategóriái: egy kategória az egész ágával, egy típus minden kategóriája; üres: minden elem.
QSet<int> ProductionPage::currentBranch() const
{
    if (const int cat = currentCategory()) return db_->categoryBranch(cat);
    const QString kind = cats_->currentItem() ? cats_->currentItem()->data(0, Qt::UserRole + 1).toString() : QString();
    QSet<int> out;
    if (kind.isEmpty()) return out;
    out.insert(-1);
    for (const Category &c : db_->itemCategories())
        if (c.kind == kind) out.insert(c.id);
    return out;
}

void ProductionPage::applyFilter()
{
    const int keep = currentItem();
    model_->setFilter(currentBranch(), search_->text());
    empty_->setVisible(model_->rowCount() == 0);
    if (const int r = model_->rowOf(keep); keep && r >= 0) view_->selectRow(r);
    updateButtons();
}

int ProductionPage::currentItem() const
{
    const QModelIndexList sel = view_->selectionModel()->selectedRows();
    if (sel.isEmpty()) return 0;
    const QModelIndex cur = view_->currentIndex();
    const Item *it = model_->at(cur.isValid() && view_->selectionModel()->isRowSelected(cur.row()) ? cur.row() : sel.first().row());
    return it ? it->id : 0;
}

QVector<int> ProductionPage::selectedItems() const
{
    QVector<int> out;
    for (const QModelIndex &i : view_->selectionModel()->selectedRows())
        if (const Item *it = model_->at(i.row())) out << it->id;
    return out;
}

void ProductionPage::selectItem(int id)
{
    if (stale_ && isVisible()) reloadNow();
    int r = model_->rowOf(id);
    if (r < 0 && db_->item(id).id) {                                     // a szűrő elrejti: mutassa
        search_->clear();
        cats_->setCurrentItem(cats_->topLevelItem(0));
        r = model_->rowOf(id);
    }
    if (r < 0) return;
    view_->selectRow(r);
    view_->scrollTo(model_->index(r, 0));
}

void ProductionPage::updateButtons()
{
    const Item *it = nullptr;
    if (const int id = currentItem()) it = model_->at(model_->rowOf(id));
    const int n = int(view_->selectionModel()->selectedRows().size());
    version_->setEnabled(it && n == 1 && !it->path.contains(QLatin1String("://")));
    edit_->setEnabled(it && n == 1);
    send_->setEnabled(n > 0);
    pack_->setEnabled(n > 0);
    play_->setEnabled(!playing_.empty() || (it && !it->noAudio()));
    if (playing_.empty()) {
        title_->setText(it ? (it->number().isEmpty() ? it->title : it->number() + QStringLiteral("  ") + it->title) : TR("Jelölj ki egy elemet."));
        time_->setText(it && !it->noAudio() ? formatMs(it->durationMs) : QString());
        progress_->setValue(0);
    }
}

void ProductionPage::contextMenu(const QPoint &pos)
{
    const QVector<int> ids = selectedItems();
    if (ids.isEmpty()) return;
    QMenu m(this);
    if (ids.size() == 1) {
        m.addAction(TR("Szerkesztés…"), this, [this, ids] { emit editRequested(ids.first()); });
        if (version_->isEnabled()) {
            auto *v = m.addMenu(TR("Új változat"));
            v->addActions(version_->menu()->actions());
        }
        m.addSeparator();
    }
    m.addAction(TR("Hangerő mérése és beállítása"), this, [this, ids] { emit measureRequested(ids); });
    if (!prepare_) m.addAction(TR("Mentés csomagba…"), this, [this, ids] { emit packageRequested(ids); });
    if (!prepare_) m.addAction(TR("Küldés másik Éternek…"), this, [this, ids] { emit sendRequested(ids); });
    m.addSeparator();
    m.addAction(TR("Törlés…"), this, [this, ids] { emit deleteRequested(ids); });
    m.exec(view_->viewport()->mapToGlobal(pos));
}

bool ProductionPage::eventFilter(QObject *o, QEvent *e)
{
    if (o == view_ && e->type() == QEvent::KeyPress) {
        auto *k = static_cast<QKeyEvent *>(e);
        if (k->key() == Qt::Key_Space && !k->isAutoRepeat()) {
            togglePreview();
            return true;
        }
        if (k->key() == Qt::Key_Return || k->key() == Qt::Key_Enter) {
            if (const int id = currentItem()) emit editRequested(id);
            return true;
        }
        if (k->key() == Qt::Key_Delete) {
            if (const QVector<int> ids = selectedItems(); !ids.isEmpty()) emit deleteRequested(ids);
            return true;
        }
    }
    return QWidget::eventFilter(o, e);
}

// ------------------------------------------------------------- előhallgatás

void ProductionPage::togglePreview()
{
    if (!playing_.empty()) {
        stopPreview();
        return;
    }
    const Item it = db_->item(currentItem());
    if (!it.id || it.noAudio()) return;
    if (prepare_) {
        waitingFor_ = it.id;
        if (!prepare_(it.id, [this, id = it.id] {
                if (waitingFor_ == id && currentItem() == id && playing_.empty()) togglePreview();
            }))
            return;
        waitingFor_ = 0;
    }
    emit previewStarting();
    auto &src = engine_->source(Engine::Pfl);
    std::string err;
    src.takeFinished();
    if (!src.load(it.path.toStdString(), &err)) {
        emit message(TR("Nem játszható le: %1").arg(QString::fromStdString(err)));
        return;
    }
    src.setEnvelope(env::toSource(env::fromString(it.volumeEnv), eter::kRate));
    if (it.cueInMs > 0) src.seek(it.cueInMs * eter::kRate / 1000);
    src.play();
    playing_ = it.path.toStdString();
    title_->setText(it.number().isEmpty() ? it.title : it.number() + QStringLiteral("  ") + it.title);
    play_->setText(TR("■  Leállítás"));
    timer_->start();
}

void ProductionPage::stopPreview()
{
    if (playing_.empty()) return;
    auto &src = engine_->source(Engine::Pfl);
    if (src.path() == playing_) src.unload();
    releasePreview();
}

void ProductionPage::releasePreview()
{
    if (playing_.empty()) return;
    playing_.clear();
    timer_->stop();
    play_->setText(TR("▶  Meghallgatás"));
    updateButtons();
}

void ProductionPage::setRemote(std::function<QString(const Item &)> place, std::function<bool(int, std::function<void()>)> prepare)
{
    prepare_ = std::move(prepare);
    model_->setPlace(std::move(place));
    send_->hide();
    pack_->hide();
    readPackage_->setVisible(false);
    view_->setColumnWidth(ProductionModel::State, 130);
    view_->setColumnWidth(ProductionModel::Place, 150);
}

void ProductionPage::setOutputText(const QString &t) { output_->setText(TR("Kimenet: %1").arg(t)); }

QStringList ProductionPage::rowsForTest() const
{
    QStringList out;
    for (int r = 0; r < model_->rowCount(); ++r) {
        QStringList c;
        for (int k = 0; k < ProductionModel::ColumnCount; ++k) c << model_->data(model_->index(r, k), Qt::DisplayRole).toString();
        out << c.join(QStringLiteral(" | "));
    }
    return out;
}
void ProductionPage::setSearchForTest(const QString &t) { search_->setText(t); }
void ProductionPage::selectCategoryForTest(int id)
{
    for (QTreeWidgetItemIterator it(cats_); *it; ++it)
        if ((*it)->data(0, Qt::UserRole).toInt() == id && (*it)->data(0, Qt::UserRole + 1).toString().isEmpty()) cats_->setCurrentItem(*it);
}
