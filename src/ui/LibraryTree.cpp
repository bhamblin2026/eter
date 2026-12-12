// A hangtár kategóriafája (a régi kategória-legördülő helyett) és a panel hozzá tartozó részei.
#include "LibraryTree.h"
#include "i18n.h"
#include "Library.h"
#include "Theme.h"

#include <QApplication>
#include <QComboBox>
#include <QDragEnterEvent>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QInputDialog>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLabel>
#include <QLineEdit>
#include <QMenu>
#include <QMessageBox>
#include <QMimeData>
#include <QPainter>
#include <QPushButton>
#include <QScrollBar>
#include <QSettings>
#include <QSplitter>
#include <QTableView>
#include <QTimer>
#include <QToolButton>
#include <QToolTip>
#include <QVBoxLayout>

#include <algorithm>

// ---------------------------------------------------------------------------------------------------------------
// A fa

LibraryTree::LibraryTree(QWidget *parent) : QTreeWidget(parent)
{
    setObjectName("libraryTree");
    setColumnCount(2);
    setHeaderHidden(true);
    header()->setStretchLastSection(false);
    header()->setSectionResizeMode(0, QHeaderView::Stretch);
    header()->setSectionResizeMode(1, QHeaderView::ResizeToContents);
    setIndentation(16);
    setStyleSheet(QStringLiteral("QTreeWidget::item { padding: 5px 4px; }"));   // levegősebb sorok a kategóriák között
    setUniformRowHeights(true);
    setFrameShape(QFrame::NoFrame);
    setIconSize(QSize(12, 12));
    setSelectionMode(QAbstractItemView::SingleSelection);
    setContextMenuPolicy(Qt::CustomContextMenu);
    setAcceptDrops(true);
    setDragDropMode(QAbstractItemView::DropOnly);
    setDropIndicatorShown(false);
    setExpandsOnDoubleClick(true);
    setAccessibleName(TR("Kategóriafa"));
}

QTreeWidgetItem *LibraryTree::categoryAt(const QPoint &pos) const
{
    QTreeWidgetItem *n = itemAt(pos);
    return n && n->data(0, TypeRole).toInt() == NodeCategory ? n : nullptr;
}

void LibraryTree::setHover(QTreeWidgetItem *node)
{
    const QPersistentModelIndex idx = node ? QPersistentModelIndex(indexFromItem(node, 0)) : QPersistentModelIndex();
    if (idx == hover_) return;
    hover_ = idx;
    viewport()->update();
}

void LibraryTree::dragEnterEvent(QDragEnterEvent *e)
{
    if (acceptItems_ && e->mimeData()->hasFormat(QString::fromLatin1(kItemsMime))) {
        e->setDropAction(Qt::CopyAction);
        e->accept();
        return;
    }
    e->ignore();
}

void LibraryTree::dragMoveEvent(QDragMoveEvent *e)
{
    const QPoint pos = e->position().toPoint();
    QTreeWidgetItem *n = acceptItems_ && e->mimeData()->hasFormat(QString::fromLatin1(kItemsMime)) ? categoryAt(pos) : nullptr;
    setHover(n);
    // A típus-csomópont kinyílik, ha fölötte időzik a húzás (QAbstractItemView autoExpand nélkül is elérhető legyen).
    if (QTreeWidgetItem *k = itemAt(pos); k && k->data(0, TypeRole).toInt() == NodeKind && !k->isExpanded()) k->setExpanded(true);
    if (!n) {
        QToolTip::hideText();
        e->ignore();
        return;
    }
    const int count = int(decodeIds(e->mimeData()->data(QString::fromLatin1(kItemsMime))).size());
    const bool move = e->modifiers() & Qt::ShiftModifier;
    const QString name = n->text(0);
    QToolTip::showText(viewport()->mapToGlobal(pos + QPoint(16, 12)),
                       move ? TR("%1 elem áthelyezése: %2 lesz a fő kategória").arg(count).arg(name)
                            : TR("%1 elem → %2 (további kategóriaként; Shift: áthelyezés)").arg(count).arg(name),
                       viewport());
    e->setDropAction(Qt::CopyAction);
    e->accept();
}

void LibraryTree::dragLeaveEvent(QDragLeaveEvent *e)
{
    setHover(nullptr);
    QToolTip::hideText();
    QTreeWidget::dragLeaveEvent(e);
}

void LibraryTree::dropEvent(QDropEvent *e)
{
    QTreeWidgetItem *n = categoryAt(e->position().toPoint());
    setHover(nullptr);
    QToolTip::hideText();
    const QVector<int> ids = decodeIds(e->mimeData()->data(QString::fromLatin1(kItemsMime)));
    if (!acceptItems_ || !n || ids.isEmpty()) {
        e->ignore();
        return;
    }
    e->setDropAction(Qt::CopyAction);
    e->accept();
    const int cat = n->data(0, ValueRole).toInt();
    const bool move = e->modifiers() & Qt::ShiftModifier;
    // A jelzés után a fa újratöltődik: a hívó ne a most bezáruló eseményben építse át.
    QTimer::singleShot(0, this, [this, ids, cat, move] { emit itemsDropped(ids, cat, move); });
}

void LibraryTree::drawRow(QPainter *p, const QStyleOptionViewItem &opt, const QModelIndex &index) const
{
    if (hover_.isValid() && index.siblingAtColumn(0) == QModelIndex(hover_)) {
        p->save();
        QColor fill = theme::c(theme::amber);
        fill.setAlpha(50);
        p->setPen(QPen(theme::c(theme::amber), 1, Qt::DashLine));
        p->setBrush(fill);
        p->drawRoundedRect(QRectF(opt.rect).adjusted(1.5, 0.5, -1.5, -0.5), 4, 4);
        p->restore();
    }
    QTreeWidget::drawRow(p, opt, index);
}

// ---------------------------------------------------------------------------------------------------------------
// A panel része

static QColor kindColor(const QString &kind)
{
    if (kind == QLatin1String("music")) return theme::c(theme::blue);
    if (kind == QLatin1String("jingle")) return theme::c(theme::amber);
    if (kind == QLatin1String("ad")) return theme::c(theme::red);
    if (kind == QLatin1String("news")) return theme::c(theme::green);
    if (kind == QLatin1String("voicetrack")) return theme::c("#3fd0b5");
    return theme::c(theme::muted);
}

// A fa elrejtése/megjelenítése gomb ikonja: egy ablak, a bal sávja kitöltve.
static QIcon sidebarIcon()
{
    QPixmap pm(32, 32);
    pm.fill(Qt::transparent);
    QPainter p(&pm);
    p.setRenderHint(QPainter::Antialiasing);
    const QColor c = theme::c(theme::text);
    p.setPen(QPen(c, 2.4));
    p.setBrush(Qt::NoBrush);
    p.drawRoundedRect(QRectF(4, 6, 24, 20), 3, 3);
    p.setPen(Qt::NoPen);
    p.setBrush(c);
    p.drawRect(QRectF(5.2, 7.2, 7.5, 17.6));
    return QIcon(pm);
}

static QJsonArray savedFilters()
{
    return QJsonDocument::fromJson(QSettings().value("library/savedFilters").toByteArray()).array();
}

QTreeWidget *LibraryPanel::treeWidget() const { return tree_; }

QWidget *LibraryPanel::buildTree(QWidget *right)
{
    tree_ = new LibraryTree;
    tree_->setMinimumWidth(150);
    split_ = new QSplitter(Qt::Horizontal);
    split_->setObjectName("librarySplit");
    split_->setChildrenCollapsible(false);
    split_->addWidget(tree_);
    split_->addWidget(right);
    split_->setStretchFactor(0, 0);
    split_->setStretchFactor(1, 1);
    QSettings st;
    if (!split_->restoreState(st.value("library/treeSplit").toByteArray())) split_->setSizes({220, 800});
    treeWanted_ = st.value("library/treeVisible", true).toBool();
    connect(split_, &QSplitter::splitterMoved, this, [this] { QSettings().setValue("library/treeSplit", split_->saveState()); });

    treeBtn_ = new QToolButton;
    treeBtn_->setObjectName("libraryTreeBtn");
    treeBtn_->setIcon(sidebarIcon());
    treeBtn_->setIconSize(QSize(16, 16));
    treeBtn_->setCheckable(true);
    treeBtn_->setChecked(treeWanted_);
    treeBtn_->setAutoRaise(true);
    treeBtn_->setFocusPolicy(Qt::NoFocus);
    treeBtn_->setToolTip(TR("A kategóriafa megjelenítése vagy elrejtése"));
    treeBtn_->setAccessibleName(TR("Kategóriafa"));
    connect(treeBtn_, &QToolButton::toggled, this, [this](bool on) {
        treeWanted_ = on;
        QSettings().setValue("library/treeVisible", on);
        updateTreeVisibility();
    });
    crumbBtn_ = new QToolButton;
    crumbBtn_->setObjectName("libraryCrumb");
    crumbBtn_->setFocusPolicy(Qt::NoFocus);
    crumbBtn_->setToolButtonStyle(Qt::ToolButtonTextOnly);
    crumbBtn_->setAccessibleName(TR("Kategória szűrő"));
    connect(crumbBtn_, &QToolButton::clicked, this, &LibraryPanel::showTreePopup);

    treeTimer_ = new QTimer(this);
    treeTimer_->setSingleShot(true);
    treeTimer_->setInterval(150);
    connect(treeTimer_, &QTimer::timeout, this, &LibraryPanel::reloadTree);

    connect(tree_, &QTreeWidget::currentItemChanged, this, [this](QTreeWidgetItem *cur) {
        if (!treeRebuilding_ && cur) treeNodeActivated(cur);
    });
    connect(tree_, &QTreeWidget::itemClicked, this, [this](QTreeWidgetItem *n) {
        if (n->data(0, LibraryTree::TypeRole).toInt() == LibraryTree::NodeSection) n->setExpanded(!n->isExpanded());
        else if (treePopup_ && treePopup_->isVisible()) treePopup_->hide();
    });
    auto opened = [this](QTreeWidgetItem *n) {
        if (treeRebuilding_) return;
        saveTreeOpen();
        // A karbantartó szűrők számai csak nyitott ágnál számolódnak (nagy hangtáron nem olcsók).
        if (n->data(0, LibraryTree::ValueRole).toString() == QLatin1String("maint") && n->isExpanded()) scheduleTreeReload();
    };
    connect(tree_, &QTreeWidget::itemExpanded, this, opened);
    connect(tree_, &QTreeWidget::itemCollapsed, this, opened);
    connect(tree_, &QWidget::customContextMenuRequested, this, &LibraryPanel::treeContextMenu);
    connect(tree_, &LibraryTree::itemsDropped, this, &LibraryPanel::dropOnCategory);
    return split_;
}

void LibraryPanel::saveTreeOpen()
{
    // A becsukott ágak kerülnek mentésre: egy új típus (az első kategóriájával) így nyitva jelenik meg.
    QStringList closed;
    for (int i = 0; i < tree_->topLevelItemCount(); ++i) {
        QTreeWidgetItem *n = tree_->topLevelItem(i);
        if (n->childCount() && !n->isExpanded()) closed << n->data(0, LibraryTree::ValueRole).toString();
    }
    QSettings().setValue("library/treeClosed", closed);
}

void LibraryPanel::scheduleTreeReload()
{
    if (treeTimer_) treeTimer_->start();
}

QSet<int> LibraryPanel::filterCategories() const
{
    if (selCat_) return {selCat_};
    if (selKind_.isEmpty()) return {};
    QSet<int> out{-1};   // egy kategória nélküli típus semmit se mutasson (az üres halmaz minden elemet jelentene)
    for (const Category &c : cats_)
        if (c.kind == selKind_) out.insert(c.id);
    return out;
}

QString LibraryPanel::filterName() const
{
    if (model_->disabledView()) return TR("Kikapcsolt elemek");
    if (selCat_)
        for (const Category &c : cats_)
            if (c.id == selCat_) return QStringLiteral("%1 › %2").arg(kindLabel(c.kind), c.name);
    if (!selKind_.isEmpty()) return kindLabel(selKind_);
    if (!model_->smart().isEmpty()) return LibraryModel::smartName(model_->smart());
    return TR("Minden elem");
}

void LibraryPanel::reloadTree()
{
    if (!tree_) return;
    // Az elemszámok a betöltött hangtárból (a bekapcsolt elemek): fő kategória, további kategória, típus.
    QHash<int, QString> catKind;
    for (const Category &c : cats_) catKind.insert(c.id, c.kind);
    QHash<int, int> mainCount, extraCount;
    QHash<QString, int> kindCount;
    int total = 0, disabled = 0;
    for (const Item &it : model_->allItems()) {
        if (!it.enabled) {
            ++disabled;
            continue;
        }
        ++total;
        ++mainCount[it.categoryId];
        const QString k = catKind.value(it.categoryId);
        if (!k.isEmpty()) ++kindCount[k];
        for (int c : it.extraCategories) {
            ++extraCount[c];
            const QString xk = catKind.value(c);
            if (xk.isEmpty() || xk == k) continue;
            bool seen = false;   // ugyanabba a típusba több további kategóriával is: egyszer számít
            for (int d : it.extraCategories) {
                if (d == c) break;
                if (catKind.value(d) == xk) { seen = true; break; }
            }
            if (!seen) ++kindCount[xk];
        }
    }

    // Becsukott ágak: az eddigi fából, induláskor a mentettből. A karbantartó szűrők ága alapból csukva (a számai
    // nagy hangtáron nem olcsók), minden más nyitva.
    QStringList closed;
    if (tree_->topLevelItemCount()) {
        for (int i = 0; i < tree_->topLevelItemCount(); ++i) {
            QTreeWidgetItem *n = tree_->topLevelItem(i);
            if (n->childCount() && !n->isExpanded()) closed << n->data(0, LibraryTree::ValueRole).toString();
        }
    } else {
        closed = QSettings().value("library/treeClosed", QStringList{QStringLiteral("maint")}).toStringList();
    }
    auto isOpen = [&closed](const QString &key) { return !closed.contains(key); };
    const int scroll = tree_->verticalScrollBar()->value();

    treeRebuilding_ = true;
    tree_->clear();
    const QColor muted = theme::c(theme::muted);
    QFont sectionFont = tree_->font();
    sectionFont.setPointSizeF(std::max(7.0, sectionFont.pointSizeF() * 0.85));
    sectionFont.setBold(true);
    auto add = [&](QTreeWidgetItem *parent, int type, const QVariant &value, const QString &text, const QString &count,
                   const QIcon &icon = {}) {
        auto *n = parent ? new QTreeWidgetItem(parent) : new QTreeWidgetItem(tree_);
        n->setText(0, text);
        n->setText(1, count);
        n->setToolTip(0, text);
        n->setTextAlignment(1, Qt::AlignRight | Qt::AlignVCenter);
        n->setForeground(1, muted);
        n->setData(0, LibraryTree::TypeRole, type);
        n->setData(0, LibraryTree::ValueRole, value);
        if (!icon.isNull()) n->setIcon(0, icon);
        if (type == LibraryTree::NodeSection) {
            n->setFlags(Qt::ItemIsEnabled);
            n->setFont(0, sectionFont);
            n->setForeground(0, muted);
            n->setText(0, text.toUpper());
        }
        return n;
    };
    const QLocale loc;
    add(nullptr, LibraryTree::NodeAll, QString(), TR("Minden elem"), loc.toString(total));
    for (const QString &kind : kindKeys()) {
        QVector<Category> list;
        for (const Category &c : cats_)
            if (c.kind == kind) list << c;
        if (list.isEmpty()) continue;
        QTreeWidgetItem *k = add(nullptr, LibraryTree::NodeKind, kind, kindLabel(kind), loc.toString(kindCount.value(kind)),
                                 swatchIcon(kindColor(kind)));
        for (const Category &c : list) {
            const int x = extraCount.value(c.id);
            QTreeWidgetItem *n = add(k, LibraryTree::NodeCategory, c.id, c.name,
                                     x ? QStringLiteral("%1 +%2").arg(loc.toString(mainCount.value(c.id))).arg(loc.toString(x))
                                       : loc.toString(mainCount.value(c.id)),
                                     swatchIcon(QColor(c.color)));
            if (x) n->setToolTip(1, TR("%1 elem fő kategóriaként, további %2 elem további kategóriaként")
                                        .arg(mainCount.value(c.id)).arg(x));
        }
        k->setExpanded(isOpen(kind));
    }

    // Karbantartás: a beépített szűrők (a számok csak nyitott ágnál).
    QTreeWidgetItem *maint = add(nullptr, LibraryTree::NodeSection, QStringLiteral("maint"), TR("Karbantartás"), QString());
    const bool maintOpen = isOpen(QStringLiteral("maint"));
    const QString cur = model_->smart();
    const QHash<QString, int> counts = maintOpen ? model_->smartCounts() : QHash<QString, int>();
    for (const QString &key : LibraryModel::smartKeys()) {
        if (key.isEmpty()) continue;
        const int n = counts.value(key, -1);
        if (key == QLatin1String("introsuggest") && n <= 0 && cur != key) continue;
        add(maint, LibraryTree::NodeSmart, key, LibraryModel::smartName(key), n < 0 ? QString() : loc.toString(n));
    }
    maint->setExpanded(maintOpen);

    const QJsonArray saved = savedFilters();
    if (!saved.isEmpty()) {
        QTreeWidgetItem *s = add(nullptr, LibraryTree::NodeSection, QStringLiteral("saved"), TR("Mentett keresések"), QString());
        for (int i = 0; i < saved.size(); ++i) add(s, LibraryTree::NodeSaved, i, saved[i].toObject().value("name").toString(), QString());
        s->setExpanded(isOpen(QStringLiteral("saved")));
    }
    if (disabled || model_->disabledView())
        add(nullptr, LibraryTree::NodeDisabled, QString(), TR("Kikapcsolt elemek"), loc.toString(disabled));

    selectTreeNode();
    treeRebuilding_ = false;
    tree_->verticalScrollBar()->setValue(scroll);
}

void LibraryPanel::selectTreeNode()
{
    if (!tree_) return;
    int type = LibraryTree::NodeAll;
    QVariant value;
    if (model_->disabledView()) type = LibraryTree::NodeDisabled;
    else if (selCat_) type = LibraryTree::NodeCategory, value = selCat_;
    else if (!selKind_.isEmpty()) type = LibraryTree::NodeKind, value = selKind_;
    else if (!model_->smart().isEmpty()) type = LibraryTree::NodeSmart, value = model_->smart();
    QTreeWidgetItem *found = nullptr;
    for (QTreeWidgetItemIterator it(tree_); *it && !found; ++it) {
        QTreeWidgetItem *n = *it;
        if (n->data(0, LibraryTree::TypeRole).toInt() != type) continue;
        if (type == LibraryTree::NodeAll || type == LibraryTree::NodeDisabled || n->data(0, LibraryTree::ValueRole) == value) found = n;
    }
    const bool was = treeRebuilding_;
    treeRebuilding_ = true;
    if (found) {
        if (found->parent() && !found->parent()->isExpanded() && type == LibraryTree::NodeCategory) found->parent()->setExpanded(true);
        tree_->setCurrentItem(found);
    } else {
        tree_->setCurrentItem(nullptr);
    }
    treeRebuilding_ = was;
    updateCrumb();
}

void LibraryPanel::updateCrumb()
{
    if (!crumbBtn_) return;
    const QString full = filterName();
    const QString shortName = full.section(QStringLiteral(" › "), -1);
    crumbBtn_->setText(shortName + QStringLiteral("  ▾"));
    crumbBtn_->setToolTip(TR("Kategória választása a fából") + QStringLiteral("\n") + full);
}

void LibraryPanel::selectCategoryNode(int categoryId, const QString &kind)
{
    selCat_ = categoryId;
    selKind_ = categoryId ? QString() : kind;
    if (model_->disabledView()) setDisabledView(false);
    refilterNow();
    selectTreeNode();
}

void LibraryPanel::treeNodeActivated(QTreeWidgetItem *node)
{
    const int type = node->data(0, LibraryTree::TypeRole).toInt();
    const QVariant value = node->data(0, LibraryTree::ValueRole);
    if (type == LibraryTree::NodeSection) return;
    if (type == LibraryTree::NodeDisabled) {
        setView(0);
        setDisabledView(true);
        return;
    }
    if (logMode_) setView(0);
    if (model_->disabledView()) {
        model_->setDisabledView(false);
        disabledHint_->hide();
        if (viewMode_->currentIndex() == 3) viewMode_->setCurrentIndex(0);
        if (importBtn_) importBtn_->setVisible(!remote_);
        if (catBtn_) catBtn_->setVisible(!remote_);
        search_->setPlaceholderText(TR("Keresés cím, előadó szerint…"));
    }
    switch (type) {
    case LibraryTree::NodeAll:
        selCat_ = 0;
        selKind_.clear();
        model_->setSmart(QString());
        break;
    case LibraryTree::NodeKind:
        selCat_ = 0;
        selKind_ = value.toString();
        break;
    case LibraryTree::NodeCategory:
        selCat_ = value.toInt();
        selKind_.clear();
        break;
    case LibraryTree::NodeSmart:
        selCat_ = 0;
        selKind_.clear();
        applySmart(value.toString());
        updateCrumb();
        return;
    case LibraryTree::NodeSaved: {
        const QJsonArray saved = savedFilters();
        const int i = value.toInt();
        if (i >= 0 && i < saved.size()) applySaved(saved[i].toObject());
        return;
    }
    default:
        return;
    }
    refilterNow();
    updateCrumb();
}

void LibraryPanel::applySaved(const QJsonObject &o)
{
    const int cat = o.value("cat").toInt();
    selCat_ = std::any_of(cats_.begin(), cats_.end(), [cat](const Category &c) { return c.id == cat; }) ? cat : 0;
    selKind_ = selCat_ ? QString() : o.value("kind").toString();
    setView(0);
    if (model_->disabledView()) setDisabledView(false);
    model_->setSmart(o.value("smart").toString());
    if (model_->smart() == QLatin1String("missing") && !model_->missingKnown()) checkMissing();
    search_->setText(o.value("text").toString());
    refilterNow();
    updateCrumb();
}

void LibraryPanel::updateTreeVisibility()
{
    if (!tree_) return;
    const bool inPopup = treePopup_ && treePopup_->isVisible();
    const bool show = treeWanted_ && !narrow_ && !logMode_;
    if (!inPopup) tree_->setVisible(show);
    treeBtn_->setVisible(!logMode_ && !narrow_);
    crumbBtn_->setVisible(!logMode_ && !show);
    // Keskeny panelen a „Kategóriák…” gomb nem fér el: a kezelés a fa jobb gombos menüjéből is elérhető.
    if (catBtn_) catBtn_->setVisible(!remote_ && !logMode_ && !model_->disabledView() && !narrow_);
    search_->setMinimumWidth(narrow_ ? 80 : 140);
}

void LibraryPanel::resizeEvent(QResizeEvent *e)
{
    QFrame::resizeEvent(e);
    const bool narrow = width() < 520;
    if (narrow != narrow_) {
        narrow_ = narrow;
        updateTreeVisibility();
    }
}

void LibraryPanel::showTreePopup()
{
    if (!tree_) return;
    if (!treePopup_) {
        treePopup_ = new QFrame(this, Qt::Popup);
        treePopup_->setObjectName("libraryTreePopup");
        treePopup_->setFrameShape(QFrame::StyledPanel);
        auto *v = new QVBoxLayout(treePopup_);
        v->setContentsMargins(4, 4, 4, 4);
        treePopup_->installEventFilter(this);
    }
    splitSizes_ = split_->sizes();
    treePopup_->layout()->addWidget(tree_);   // a fa átkerül a lenyíló ablakba, bezáráskor vissza
    tree_->show();
    const QPoint at = crumbBtn_->mapToGlobal(QPoint(0, crumbBtn_->height() + 2));
    treePopup_->resize(std::max(260, crumbBtn_->width()), std::clamp(height() - 60, 240, 560));
    treePopup_->move(at);
    treePopup_->show();
    tree_->setFocus();
    if (tree_->currentItem()) tree_->scrollToItem(tree_->currentItem());
}

void LibraryPanel::newCategory(const QString &kind)
{
    bool ok = false;
    const QString name = QInputDialog::getText(this, TR("Új kategória"), TR("Az új kategória neve (%1):").arg(kindLabel(kind)),
                                               QLineEdit::Normal, QString(), &ok).trimmed();
    if (!ok || name.isEmpty()) return;
    const QVector<QPair<QString, QString>> pal = paletteColors();
    const QString color = pal.isEmpty() ? QStringLiteral("#5cb0ff") : pal[int(cats_.size()) % pal.size()].second;
    QString err;
    const int id = db_->addCategory(name, kind, color, &err);
    if (!id) {
        QMessageBox::warning(this, TR("Új kategória"), err.isEmpty() ? TR("A kategória nem jött létre.") : err);
        return;
    }
    emit message(TR("Új kategória: %1").arg(name));
}

void LibraryPanel::treeContextMenu(const QPoint &pos)
{
    QTreeWidgetItem *node = tree_->itemAt(pos);
    if (!node) return;
    const int type = node->data(0, LibraryTree::TypeRole).toInt();
    const QVariant value = node->data(0, LibraryTree::ValueRole);
    QMenu menu(this);
    if (type == LibraryTree::NodeCategory && !remote_) {
        Category cat;
        for (const Category &c : cats_)
            if (c.id == value.toInt()) cat = c;
        if (!cat.id) return;
        menu.addAction(TR("Új kategória ebben a típusban (%1)…").arg(kindLabel(cat.kind)), this, [this, cat] { newCategory(cat.kind); });
        menu.addAction(TR("Átnevezés…"), this, [this, cat] {
            bool ok = false;
            const QString name = QInputDialog::getText(this, TR("Kategória átnevezése"), TR("A kategória új neve:"),
                                                       QLineEdit::Normal, cat.name, &ok).trimmed();
            if (!ok || name.isEmpty() || name == cat.name) return;
            QString err;
            if (!db_->updateCategory(cat.id, name, cat.kind, cat.color, &err))
                QMessageBox::warning(this, TR("Kategória átnevezése"), err.isEmpty() ? TR("Nem sikerült átnevezni.") : err);
        });
        QMenu *color = menu.addMenu(TR("Szín"));
        for (const auto &[name, hex] : paletteColors()) {
            QAction *a = color->addAction(swatchIcon(QColor(hex)), name, this, [this, cat, hex] {
                db_->updateCategory(cat.id, cat.name, cat.kind, hex);
            });
            a->setCheckable(true);
            a->setChecked(QColor(hex) == QColor(cat.color));
        }
        color->addSeparator();
        color->addAction(TR("Egyéni szín…"), this, [this, cat] {
            const QColor c = pickCustomColor(this, QColor(cat.color), TR("A kategória színe"));
            if (c.isValid()) db_->updateCategory(cat.id, cat.name, cat.kind, c.name());
        });
        menu.addAction(TR("Kategóriák kezelése…"), this, &LibraryPanel::openCategories);
        menu.addSeparator();
        int used = 0;
        for (const Item &it : model_->allItems())
            if (it.inCategory(cat.id)) ++used;
        QAction *del = menu.addAction(used ? TR("Kategória törlése (csak üresen)") : TR("Kategória törlése"), this, [this, cat] {
            if (QMessageBox::question(this, TR("Kategória törlése"), TR("Törlöd a(z) „%1” kategóriát?").arg(cat.name))
                != QMessageBox::Yes)
                return;
            QString err;
            if (!db_->deleteCategory(cat.id, &err))
                QMessageBox::warning(this, TR("Kategória törlése"), err.isEmpty() ? TR("Nem sikerült törölni.") : err);
        });
        del->setEnabled(used == 0);
    } else if (type == LibraryTree::NodeKind) {
        const QString kind = value.toString();
        if (!remote_) menu.addAction(TR("Új kategória ebben a típusban (%1)…").arg(kindLabel(kind)), this, [this, kind] { newCategory(kind); });
        menu.addAction(TR("Minden típus kinyitása"), this, [this] {
            for (int i = 0; i < tree_->topLevelItemCount(); ++i)
                if (tree_->topLevelItem(i)->data(0, LibraryTree::TypeRole).toInt() == LibraryTree::NodeKind) tree_->topLevelItem(i)->setExpanded(true);
        });
        menu.addAction(TR("Minden típus becsukása"), this, [this] {
            for (int i = 0; i < tree_->topLevelItemCount(); ++i)
                if (tree_->topLevelItem(i)->data(0, LibraryTree::TypeRole).toInt() == LibraryTree::NodeKind) tree_->topLevelItem(i)->setExpanded(false);
        });
    } else if (type == LibraryTree::NodeSaved) {
        const int i = value.toInt();
        menu.addAction(TR("Mentett keresés törlése"), this, [this, i] {
            QJsonArray arr = savedFilters();
            if (i < arr.size()) arr.removeAt(i);
            QSettings().setValue("library/savedFilters", QJsonDocument(arr).toJson(QJsonDocument::Compact));
            scheduleTreeReload();
        });
        menu.addAction(TR("A mostani keresés mentése…"), this, &LibraryPanel::saveCurrentFilter);
    } else if (type == LibraryTree::NodeSection && value.toString() == QLatin1String("saved")) {
        menu.addAction(TR("A mostani keresés mentése…"), this, &LibraryPanel::saveCurrentFilter);
    } else if ((type == LibraryTree::NodeSection || type == LibraryTree::NodeSmart) && !remote_) {
        menu.addAction(TR("Duplikátumok keresése…"), this, &LibraryPanel::openDuplicates);
        menu.addAction(TR("Hiányzó fájlok ellenőrzése újra"), this, [this] {
            model_->setMissing({}, false);
            applySmart(QStringLiteral("missing"));
        });
        menu.addAction(TR("A mostani keresés mentése…"), this, &LibraryPanel::saveCurrentFilter);
    } else if (type == LibraryTree::NodeAll && !remote_) {
        menu.addAction(TR("Kategóriák kezelése…"), this, &LibraryPanel::openCategories);
    }
    if (!menu.isEmpty()) menu.exec(tree_->viewport()->mapToGlobal(pos));
}

void LibraryPanel::dropOnCategory(const QVector<int> &ids, int categoryId, bool move)
{
    if (remote_ || ids.isEmpty()) return;
    QString name;
    for (const Category &c : cats_)
        if (c.id == categoryId) name = c.name;
    if (name.isEmpty()) return;
    if (move) {
        db_->setItemsCategory(ids, categoryId);
        emit message(TR("%1 elem áthelyezve ide: %2 (ez a fő kategóriájuk)").arg(ids.size()).arg(name));
    } else {
        // A már ide tartozók (fő kategóriaként) kimaradnak; a többiek további kategóriát kapnak.
        QVector<int> add;
        for (int id : ids)
            if (db_->item(id).categoryId != categoryId) add << id;
        if (add.isEmpty()) {
            emit message(TR("Ez már a fő kategóriájuk: %1").arg(name));
            return;
        }
        db_->addItemsToCategory(add, categoryId);
        emit message(TR("%1 elem ebben a kategóriában is: %2").arg(add.size()).arg(name));
    }
}
