#include "ui/NumbersDialog.h"

#include "core/ErrorLog.h"
#include "core/StationTime.h"
#include "i18n.h"
#include "ui/Access.h"
#include "ui/DateText.h"
#include "ui/MainWindow.h"
#include "ui/Theme.h"

#include <QCheckBox>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QFormLayout>
#include <QHeaderView>
#include <QHelpEvent>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMessageBox>
#include <QMouseEvent>
#include <QPainter>
#include <QPushButton>
#include <QSaveFile>
#include <QSpinBox>
#include <QTableView>
#include <QTableWidget>
#include <QTabWidget>
#include <QToolTip>
#include <QVBoxLayout>

using cartno::format;

namespace {
constexpr int kCell = 16, kGap = 4;

QLabel *small(const QString &t)
{
    auto *l = new QLabel(t);
    l->setObjectName("small");
    l->setWordWrap(true);
    return l;
}
QSpinBox *numberSpin(int value, int min = 1)
{
    auto *s = new QSpinBox;
    s->setRange(min, cartno::kMaxNumber);
    s->setValue(value);
    s->setMinimumWidth(110);
    return s;
}
QString spanText(int a, int b) { return a == b ? format(a, 0) : format(a, 0) + QStringLiteral(" – ") + format(b, 0); }
} // namespace

// ---------------------------------------------------------------- térkép

NumberMap::NumberMap(QWidget *parent) : QWidget(parent)
{
    QSizePolicy p(QSizePolicy::Expanding, QSizePolicy::Fixed);
    p.setHeightForWidth(false);
    setSizePolicy(p);
}

void NumberMap::setData(int from, int to, const QSet<int> &used, const QSet<int> &clash)
{
    from_ = from;
    to_ = to;
    unit_ = 1;
    while ((to - from + unit_) / unit_ > 200) unit_ *= 10;
    const int n = to < from ? 0 : (to - from) / unit_ + 1;
    cells_.fill(0, n);
    counts_.fill(0, n);
    for (int u : used)
        if (u >= from && u <= to) {
            const int c = (u - from) / unit_;
            ++counts_[c];
            if (!cells_[c]) cells_[c] = 1;
        }
    for (int u : clash)
        if (u >= from && u <= to) cells_[(u - from) / unit_] = 2;
    updateGeometry();
    setFixedHeight(sizeHint().height());
    update();
}

int NumberMap::columns() const { return std::max(1, (width() - 2 * 10 + kGap) / (kCell + kGap)); }

QSize NumberMap::sizeHint() const
{
    const int c = columns(), rows = cells_.isEmpty() ? 1 : int((cells_.size() + c - 1) / c);
    return {600, rows * (kCell + kGap) - kGap + 20};
}

int NumberMap::cellAt(const QPoint &p) const
{
    const int c = (p.x() - 10) / (kCell + kGap), r = (p.y() - 10) / (kCell + kGap);
    if (p.x() < 10 || p.y() < 10 || c >= columns()) return -1;
    const int i = r * columns() + c;
    return i < cells_.size() ? i : -1;
}

void NumberMap::paintEvent(QPaintEvent *)
{
    if (height() != sizeHint().height()) QMetaObject::invokeMethod(this, [this] { setFixedHeight(sizeHint().height()); }, Qt::QueuedConnection);
    QPainter p(this);
    p.fillRect(rect(), theme::bg);
    p.setPen(theme::border);
    p.drawRect(rect().adjusted(0, 0, -1, -1));
    const int cols = columns();
    for (int i = 0; i < cells_.size(); ++i) {
        const QRect r(10 + (i % cols) * (kCell + kGap), 10 + (i / cols) * (kCell + kGap), kCell, kCell);
        QColor c = cells_[i] == 2 ? theme::red : cells_[i] == 1 ? theme::amber : theme::c("#3a4048");
        const int here = std::min(unit_, to_ - from_ + 1 - i * unit_);
        if (cells_[i] == 1 && counts_[i] < here) c.setAlphaF(0.45 + 0.4 * counts_[i] / std::max(1, here));   // halványabb: van még benne szabad
        p.fillRect(r, c);
        if (cells_[i] == 2) {                                         // nem csak a színe más
            p.setPen(theme::onColor(theme::red));
            p.drawText(r, Qt::AlignCenter, QStringLiteral("!"));
        }
    }
}

void NumberMap::mousePressEvent(QMouseEvent *e)
{
    if (const int i = cellAt(e->pos()); i >= 0) emit picked(from_ + i * unit_);
}

bool NumberMap::event(QEvent *e)
{
    if (e->type() == QEvent::ToolTip) {
        const auto *h = static_cast<QHelpEvent *>(e);
        if (const int i = cellAt(h->pos()); i >= 0) {
            const int a = from_ + i * unit_, b = std::min(to_, a + unit_ - 1);
            QToolTip::showText(h->globalPos(), TR("%1: %2 foglalt, %3 szabad").arg(spanText(a, b)).arg(counts_[i]).arg(b - a + 1 - counts_[i]), this);
        } else QToolTip::hideText();
        return true;
    }
    return QWidget::event(e);
}

// ---------------------------------------------------------------- lista

void NumbersModel::setLines(const QVector<Line> &l)
{
    beginResetModel();
    lines_ = l;
    endResetModel();
}

int NumbersModel::rowOf(int number) const
{
    for (int i = 0; i < lines_.size(); ++i)
        if (std::max(lines_[i].no, lines_[i].to) >= number) return i;
    return int(lines_.size()) - 1;
}

QVariant NumbersModel::headerData(int s, Qt::Orientation o, int role) const
{
    if (o != Qt::Horizontal || role != Qt::DisplayRole) return {};
    return QStringList{TR("Szám"), TR("Cím"), TR("Típus"), TR("Változat"), TR("Utoljára szólt"), TR("Állapot")}.value(s);
}

QVariant NumbersModel::data(const QModelIndex &i, int role) const
{
    const Line *l = line(i.row());
    if (!l) return {};
    if (role == Qt::DisplayRole || role == Qt::ToolTipRole) {
        switch (i.column()) {
        case 0: return l->no <= 0 ? QStringLiteral("–") : l->to > l->no ? spanText(l->no, l->to) : format(l->no, l->version);
        case 1: return l->artist.isEmpty() ? l->title : l->artist + QStringLiteral(" – ") + l->title;
        case 2: return l->kind;
        case 3: return l->versions > 0 ? QString::number(l->versions) : QString();
        case 4: return l->item ? (l->last > 0 ? datetext::dateTime(eter::local(l->last)) : TR("még nem szólt")) : QString();
        default: return l->text;
        }
    }
    if (role == Qt::ForegroundRole) {
        if (i.column() == 5) return l->state == Fine ? theme::green : l->state == Clash || l->state == Missing ? theme::red : l->state == Free || l->state == Reserved ? theme::amberSoft : theme::muted;
        if (!l->item) return theme::muted;
    }
    return {};
}

// ---------------------------------------------------------------- az ablak

NumbersDialog::NumbersDialog(MainWindow *main) : QDialog(main), main_(main), db_(main->database())
{
    setObjectName("numbersDialog");
    setWindowTitle(TR("Számok kezelése"));
    setAttribute(Qt::WA_DeleteOnClose);
    resize(1000, 680);
    Access::tag(this, Access::LibEdit);
    auto *v = new QVBoxLayout(this);
    auto *top = new QHBoxLayout;
    search_ = new QLineEdit;
    search_->setObjectName("numbersSearch");
    search_->setPlaceholderText(TR("szám, cím vagy fájl"));
    search_->setClearButtonEnabled(true);
    search_->setMaximumWidth(260);
    Access::free(search_);
    tabs_ = new QTabWidget;
    tabs_->setObjectName("numbersTabs");
    Access::free(tabs_);
    v->addWidget(tabs_, 1);
    auto makeView = [this](int k) {
        views_[k] = new QTableView;
        theme::stripeTable(views_[k]);
        views_[k]->setObjectName(QStringLiteral("numbersView%1").arg(k));
        models_[k] = new NumbersModel(this);
        views_[k]->setModel(models_[k]);
        views_[k]->setSelectionBehavior(QAbstractItemView::SelectRows);
        views_[k]->setSelectionMode(QAbstractItemView::ExtendedSelection);
        views_[k]->verticalHeader()->hide();
        views_[k]->verticalHeader()->setDefaultSectionSize(28);
        views_[k]->setShowGrid(false);
        views_[k]->horizontalHeader()->setDefaultAlignment(Qt::AlignLeft | Qt::AlignVCenter);
        views_[k]->horizontalHeader()->setStretchLastSection(true);
        const int w[] = {150, 330, 110, 70, 130};
        for (int c = 0; c < 5; ++c) views_[k]->setColumnWidth(c, w[c]);
        Access::free(views_[k]);
        connect(views_[k]->selectionModel(), &QItemSelectionModel::selectionChanged, this, &NumbersDialog::updateButtons);
        connect(models_[k], &QAbstractItemModel::modelReset, this, &NumbersDialog::updateButtons);
        connect(views_[k], &QTableView::doubleClicked, this, [this, k](const QModelIndex &i) {
            if (const auto *l = models_[k]->line(i.row()); l && l->item) main_->openItemEditor(l->item);
        });
        Access::tagDouble(views_[k], Access::LibEdit);
        return views_[k];
    };
    auto *occ = new QWidget;
    auto *ov = new QVBoxLayout(occ);
    ov->setContentsMargins(8, 10, 8, 8);
    range_ = new QComboBox;
    range_->setObjectName("numbersRange");
    range_->setSizeAdjustPolicy(QComboBox::AdjustToContents);
    Access::free(range_);
    info_ = new QLabel;
    info_->setObjectName("numbersInfo");
    top->addWidget(range_);
    top->addSpacing(8);
    top->addWidget(info_);
    top->addStretch(1);
    top->addWidget(search_);
    ov->addLayout(top);
    map_ = new NumberMap;
    Access::free(map_);
    ov->addWidget(map_);
    unit_ = small(QString());
    ov->addWidget(unit_);
    ov->addWidget(makeView(Occupancy), 1);
    tabs_->addTab(occ, TR("Foglaltság"));
    auto page = [this](QWidget *w, const QString &hint) {
        auto *p = new QWidget;
        auto *l = new QVBoxLayout(p);
        l->setContentsMargins(8, 10, 8, 8);
        l->addWidget(small(hint));
        l->addWidget(w, 1);
        tabs_->addTab(p, QString());
        return l;
    };
    QVBoxLayout *cl = page(makeView(Clashes), TR("Ugyanaz a szám és változat több elemé. Új számot nem lehet így kiadni; ezek korábbról maradtak. Jelöld ki, amelyiknek más szám kell."));
    auto *fix = new QHBoxLayout;
    newVer_ = new QPushButton(TR("Következő szabad változat"));
    newVer_->setObjectName("numbersNewVersion");
    newNo_ = new QPushButton(TR("Következő szabad szám"));
    newNo_->setObjectName("numbersNewNumber");
    fix->addWidget(newVer_);
    fix->addWidget(newNo_);
    fix->addStretch(1);
    cl->addLayout(fix);
    page(makeView(Unnumbered), TR("Elemek szám nélkül. A kijelölteknek, vagy kijelölés nélkül mindnek oszthatsz számot."));
    history_ = new QTableWidget(0, 5);
    history_->setObjectName("numbersHistory");
    history_->setHorizontalHeaderLabels({TR("Időpont"), TR("Művelet"), TR("Elem"), TR("Felhasználó"), TR("Állapot")});
    history_->verticalHeader()->hide();
    history_->setEditTriggers(QAbstractItemView::NoEditTriggers);
    history_->setSelectionBehavior(QAbstractItemView::SelectRows);
    history_->setSelectionMode(QAbstractItemView::SingleSelection);
    history_->horizontalHeader()->setStretchLastSection(true);
    history_->horizontalHeader()->setDefaultAlignment(Qt::AlignLeft | Qt::AlignVCenter);
    history_->setColumnWidth(0, 150);
    history_->setColumnWidth(1, 380);
    history_->setColumnWidth(2, 60);
    history_->setColumnWidth(3, 130);
    Access::free(history_);
    QVBoxLayout *hl = page(history_, TR("A tömeges műveletek egy évig vonhatók vissza. Ami azóta más számot kapott, az nem változik."));
    undo_ = new QPushButton(TR("Visszavonás"));
    undo_->setObjectName("numbersUndo");
    auto *ur = new QHBoxLayout;
    ur->addWidget(undo_);
    ur->addStretch(1);
    hl->addLayout(ur);

    status_ = small(QString());
    status_->setObjectName("numbersStatus");
    v->addWidget(status_);
    auto *h = new QHBoxLayout;
    assign_ = new QPushButton(TR("Kiosztás…"));
    assign_->setObjectName("numbersAssign");
    renumber_ = new QPushButton(TR("Átszámozás…"));
    renumber_->setObjectName("numbersRenumber");
    versions_ = new QPushButton(TR("Változatok…"));
    versions_->setObjectName("numbersVersions");
    reserve_ = new QPushButton(TR("Szám foglalása…"));
    reserve_->setObjectName("numbersReserve");
    release_ = new QPushButton(TR("Elengedés"));
    release_->setObjectName("numbersRelease");
    release_->setToolTip(TR("A kijelölt foglalás vagy törölt elem száma újra kiadható lesz"));
    auto *imp = new QPushButton(TR("Import…"));
    auto *exp = new QPushButton(TR("Export…"));
    Access::free(exp);
    auto *close = new QPushButton(TR("Bezárás"));
    Access::free(close);
    for (QPushButton *b : {versions_, assign_, renumber_, reserve_, release_}) h->addWidget(b);
    h->addStretch(1);
    for (QPushButton *b : {imp, exp, close}) h->addWidget(b);
    v->addLayout(h);

    connect(close, &QPushButton::clicked, this, &QDialog::close);
    connect(tabs_, &QTabWidget::currentChanged, this, &NumbersDialog::updateButtons);
    connect(range_, &QComboBox::currentIndexChanged, this, [this] { if (!filling_) fillOccupancy(); });
    connect(search_, &QLineEdit::textChanged, this, [this] { fillOccupancy(); });
    connect(map_, &NumberMap::picked, this, [this](int no) {
        const int r = models_[Occupancy]->rowOf(no);
        if (r < 0) return;
        views_[Occupancy]->scrollTo(models_[Occupancy]->index(r, 0), QAbstractItemView::PositionAtTop);
        views_[Occupancy]->selectRow(r);
    });
    connect(assign_, &QPushButton::clicked, this, [this] { if (assign(main_, this, tabs_->currentIndex() == Unnumbered ? selectedItems() : QVector<int>{})) refresh(); });
    connect(renumber_, &QPushButton::clicked, this, [this] { if (renumber(main_, this, selectedItems())) refresh(); });
    connect(versions_, &QPushButton::clicked, this, [this] { main_->openCart(db_->item(selectedItems().value(0)).cartNo); });
    connect(reserve_, &QPushButton::clicked, this, &NumbersDialog::reserveDialog);
    connect(release_, &QPushButton::clicked, this, [this] {
        for (const QModelIndex &i : views_[Occupancy]->selectionModel()->selectedRows())
            if (const auto *l = models_[Occupancy]->line(i.row()); l && !l->item && l->state != NumbersModel::Free) cartno::release(db_, l->no, std::max(l->no, l->to));
        refresh();
    });
    connect(newNo_, &QPushButton::clicked, this, [this] { giveNew(false); });
    connect(newVer_, &QPushButton::clicked, this, [this] { giveNew(true); });
    connect(undo_, &QPushButton::clicked, this, [this] {
        const int r = history_->currentRow();
        if (r < 0) return;
        int skipped = 0;
        const int n = cartno::undo(db_, history_->item(r, 0)->data(Qt::UserRole).toInt(), &skipped);
        status_->setText(skipped ? TR("%1 elem visszakapta a régi számát, %2 azóta más számot kapott, és nem változott.").arg(n).arg(skipped) : TR("%1 elem visszakapta a régi számát.").arg(n));
        refresh();
    });
    connect(exp, &QPushButton::clicked, this, [this] {
        const QString p = QFileDialog::getSaveFileName(this, TR("Számok mentése"), QDir::homePath() + QStringLiteral("/eter-szamok.csv"), TR("CSV (*.csv)"));
        if (p.isEmpty()) return;
        QSaveFile f(p);
        if (!f.open(QIODevice::WriteOnly) || f.write("\xEF\xBB\xBF" + csv(db_).toUtf8()) < 0 || !f.commit()) QMessageBox::warning(this, windowTitle(), TR("Nem sikerült menteni: %1").arg(f.errorString()));
    });
    connect(imp, &QPushButton::clicked, this, [this] {
        const QString p = QFileDialog::getOpenFileName(this, TR("Számok beolvasása"), QDir::homePath(), TR("CSV (*.csv *.txt);;Minden fájl (*)"));
        if (p.isEmpty()) return;
        QFile f(p);
        if (!f.open(QIODevice::ReadOnly)) return;
        const CsvResult r = readCsv(db_, QString::fromUtf8(f.readAll()));
        QString text = TR("%1 sorból %2 elem kap új számot, %3 már ezt viseli, %4 nincs a hangtárban.").arg(r.lines).arg(r.changes.size()).arg(r.same).arg(r.unknown);
        if (!r.problems.isEmpty()) text += QStringLiteral("\n\n") + r.problems.mid(0, 8).join(QLatin1Char('\n')) + (r.problems.size() > 8 ? QStringLiteral("\n…") : QString());
        if (r.changes.isEmpty()) {
            QMessageBox::information(this, TR("Számok beolvasása"), text);
            return;
        }
        if (QMessageBox::question(this, TR("Számok beolvasása"), text + QStringLiteral("\n\n") + TR("Mehet?")) != QMessageBox::Yes) return;
        const int n = cartno::apply(db_, r.changes, TR("Beolvasás: %1").arg(QFileInfo(p).fileName()), MainWindow::who());
        status_->setText(TR("%1 elem kapott számot.").arg(n));
        refresh();
    });
    cartno::reconcile(db_);
    refresh();
}

QTableView *NumbersDialog::view() const { return tabs_->currentIndex() < 3 ? views_[tabs_->currentIndex()] : nullptr; }

QVector<int> NumbersDialog::selectedItems() const
{
    QVector<int> out;
    if (const QTableView *v = view())
        for (const QModelIndex &i : v->selectionModel()->selectedRows())
            if (const auto *l = static_cast<NumbersModel *>(v->model())->line(i.row()); l && l->item) out << l->item;
    return out;
}

void NumbersDialog::showTab(Tab t) { tabs_->setCurrentIndex(t); }

void NumbersDialog::updateButtons()
{
    if (!undo_) return;
    const int t = tabs_->currentIndex();
    const QVector<int> sel = selectedItems();
    renumber_->setEnabled(!sel.isEmpty() && t != Unnumbered);
    versions_->setEnabled(!sel.isEmpty() && t != Unnumbered);
    bool can = false;
    if (t == Occupancy)
        for (const QModelIndex &i : views_[0]->selectionModel()->selectedRows())
            if (const auto *l = models_[0]->line(i.row()); l && !l->item && l->state != NumbersModel::Free) can = true;
    release_->setEnabled(can);
    newNo_->setEnabled(t == Clashes && !sel.isEmpty());
    newVer_->setEnabled(newNo_->isEnabled());
    const int r = history_->currentRow();
    undo_->setEnabled(r >= 0 && !history_->item(r, 0)->data(Qt::UserRole + 1).toBool());
}

void NumbersDialog::refresh()
{
    const cartno::Config c = cartno::config(db_);
    {
        filling_ = true;
        const int keep = range_->currentIndex();
        range_->clear();
        for (const cartno::Range &r : c.ranges) range_->addItem((r.blocked ? TR("%1 (tiltott)").arg(r.name) : r.name) + QStringLiteral(" · ") + spanText(r.from, r.to), QPoint(r.from, r.to));
        range_->addItem(TR("Minden szám"), QPoint(0, 0));
        range_->setCurrentIndex(std::clamp(keep, 0, range_->count() - 1));
        filling_ = false;
    }
    QHash<QPair<int, int>, int> count;
    const QVector<Item> all = db_->items();
    for (const Item &it : all)
        if (it.cartNo > 0) ++count[{it.cartNo, it.version}];
    QVector<NumbersModel::Line> clash, none;
    for (const Item &it : all) {
        const bool c2 = it.cartNo > 0 && count.value({it.cartNo, it.version}) > 1;
        if (it.cartNo > 0 && !c2) continue;
        NumbersModel::Line l;
        l.no = it.cartNo;
        l.version = it.version;
        l.item = it.id;
        l.title = it.title;
        l.artist = it.artist;
        l.kind = it.categoryName;
        l.last = it.lastPlayedAt;
        l.state = c2 ? NumbersModel::Clash : NumbersModel::NoNumber;
        l.text = c2 ? TR("több elemé") : c.rangeFor(it.kind, it.categoryId) ? TR("kaphat számot") : TR("nincs hozzá tartomány");
        (c2 ? clash : none) << l;
    }
    std::stable_sort(clash.begin(), clash.end(), [](const auto &a, const auto &b) { return std::pair(a.no, a.version) < std::pair(b.no, b.version); });
    models_[Clashes]->setLines(clash);
    models_[Unnumbered]->setLines(none);
    tabs_->setTabText(Clashes, TR("Ütközések (%1)").arg(clash.size()));
    tabs_->setTabText(Unnumbered, TR("Szám nélkül (%1)").arg(none.size()));
    tabs_->setTabText(History, TR("Előzmények"));
    fillOccupancy();
    fillHistory();
    updateButtons();
}

void NumbersDialog::fillOccupancy()
{
    const QPoint span = range_->currentData().toPoint();
    const bool all = span.x() <= 0;
    const int from = all ? 1 : span.x(), to = all ? cartno::kMaxNumber : span.y();
    const QString needle = search_->text().trimmed();
    const cartno::Config cfg = cartno::config(db_);
    QMap<int, QVector<Item>> byNo;
    for (const Item &it : db_->items())
        if (it.cartNo >= from && it.cartNo <= to) byNo[it.cartNo] << it;
    QMap<int, cartno::Claim> other;                                   // foglalás, törölt elem
    const qint64 since = QDateTime::currentSecsSinceEpoch() - cfg.holdDays * 86400LL;
    for (const cartno::Claim &c : cartno::claims(db_, from, to))
        if (!c.itemId && !byNo.contains(c.no) && (!c.note.isEmpty() || (cfg.holdDeleted && c.releasedAt > since))) other.insert(c.no, c);
    QSet<int> used, clash;
    for (auto it = byNo.cbegin(); it != byNo.cend(); ++it) {
        used.insert(it.key());
        QSet<int> v;
        for (const Item &x : it.value())
            if (v.contains(x.version)) clash.insert(it.key());
            else v.insert(x.version);
    }
    for (auto it = other.cbegin(); it != other.cend(); ++it) used.insert(it.key());

    QVector<NumbersModel::Line> lines;
    auto wanted = [&needle](const NumbersModel::Line &l, const QString &file) {
        return needle.isEmpty() || cartno::matches(l.no, l.version, needle) || l.title.contains(needle, Qt::CaseInsensitive) || l.artist.contains(needle, Qt::CaseInsensitive) || file.contains(needle, Qt::CaseInsensitive);
    };
    const QSet<int> missing = main_->missingItems();
    int next = from;
    auto gap = [&](int until) {
        if (all || !needle.isEmpty() || until < next) return;
        NumbersModel::Line l;
        l.no = next;
        l.to = until;
        l.title = TR("szabad");
        l.state = NumbersModel::Free;
        l.text = cfg.rangeOf(next) && cfg.rangeOf(next)->blocked ? TR("tiltott") : TR("kiadható");
        lines << l;
    };
    QList<int> nos = used.values();
    std::sort(nos.begin(), nos.end());
    for (int k = 0; k < nos.size(); ++k) {
        const int no = nos[k];
        gap(no - 1);
        next = no + 1;
        if (byNo.contains(no)) {
            QVector<Item> v = byNo.value(no);
            std::sort(v.begin(), v.end(), [](const Item &a, const Item &b) { return std::pair(a.version, a.id) < std::pair(b.version, b.id); });
            for (const Item &it : std::as_const(v)) {
                NumbersModel::Line l;
                l.no = no;
                l.version = it.version;
                l.item = it.id;
                l.versions = int(v.size());
                l.title = it.title;
                l.artist = it.artist;
                l.kind = it.categoryName;
                l.last = it.lastPlayedAt;
                const bool twice = std::count_if(v.cbegin(), v.cend(), [&it](const Item &x) { return x.version == it.version; }) > 1;
                l.state = twice ? NumbersModel::Clash : missing.contains(it.id) ? NumbersModel::Missing : it.enabled ? NumbersModel::Fine : NumbersModel::Off;
                l.text = twice ? TR("több elemé") : l.state == NumbersModel::Missing ? TR("hiányzó fájl") : it.enabled ? TR("rendben") : TR("kikapcsolva");
                if (wanted(l, it.path)) lines << l;
            }
        } else {
            // Az egymás utáni, azonos jegyzetű foglalás egy sor.
            const cartno::Claim c = other.value(no);
            NumbersModel::Line l;
            l.no = l.to = no;
            if (!c.note.isEmpty())
                while (k + 1 < nos.size() && nos[k + 1] == l.to + 1 && other.value(nos[k + 1]).note == c.note && other.value(nos[k + 1]).who == c.who) l.to = nos[++k];
            next = l.to + 1;
            l.title = c.note.isEmpty() ? TR("%1 (törölve)").arg(c.title) : c.who.isEmpty() ? c.note : c.note + QStringLiteral(", ") + c.who;
            l.state = c.note.isEmpty() ? NumbersModel::Held : NumbersModel::Reserved;
            l.text = c.note.isEmpty() ? TR("%1-ig zárolt").arg(datetext::date(eter::local(c.releasedAt + cfg.holdDays * 86400LL).date())) : TR("foglalva");
            if (wanted(l, QString())) lines << l;
        }
    }
    gap(to);
    models_[Occupancy]->setLines(lines);
    map_->setVisible(!all);
    unit_->setVisible(!all);
    if (!all) {
        map_->setData(from, to, used, clash);
        unit_->setText((map_->unit() == 1 ? TR("Egy kocka egy szám.") : TR("Egy kocka %1 szám; a halványabban van még szabad.").arg(map_->unit())) + QLatin1Char(' ') + TR("Rákattintva a lista odaugrik. A felkiáltójel ütközést jelez."));
        info_->setText(TR("%1 foglalt, %2 szabad").arg(used.size()).arg(to - from + 1 - used.size()));
    } else info_->setText(TR("%1 foglalt").arg(used.size()));
}

void NumbersDialog::fillHistory()
{
    history_->setRowCount(0);
    for (const cartno::History &h : cartno::history(db_)) {
        const int r = history_->rowCount();
        history_->insertRow(r);
        const QString c[] = {datetext::dateTime(eter::local(h.at)), h.label, QString::number(h.count), h.who, h.undone ? TR("visszavonva") : QString()};
        for (int k = 0; k < 5; ++k) history_->setItem(r, k, new QTableWidgetItem(c[k]));
        history_->item(r, 0)->setData(Qt::UserRole, h.id);
        history_->item(r, 0)->setData(Qt::UserRole + 1, h.undone);
    }
    connect(history_, &QTableWidget::itemSelectionChanged, this, &NumbersDialog::updateButtons, Qt::UniqueConnection);
}

void NumbersDialog::giveNew(bool asVersion)
{
    const QVector<int> ids = selectedItems();
    QHash<int, int> top;
    for (const Item &it : db_->items()) top[it.cartNo] = std::max(top.value(it.cartNo), it.version);
    int done = 0;
    for (int id : ids) {
        const Item it = db_->item(id);
        cartno::Change c{id, it.cartNo, it.version, it.cartNo, ++top[it.cartNo]};
        if (!asVersion) {
            c.no1 = db_->nextCartNo(it.kind, it.categoryId);
            c.v1 = it.version > 0 ? 1 : 0;
        }
        if (c.no1 > 0 && c.v1 <= cartno::kMaxVersion) done += cartno::apply(db_, {c}, TR("Ütközés rendezése: %1 → %2").arg(it.number(), format(c.no1, c.v1)), MainWindow::who());
    }
    status_->setText(done == ids.size() ? TR("%1 elem kapott számot.").arg(done) : TR("%1 elem kapott számot, %2 nem: a tartomány betelt.").arg(done).arg(ids.size() - done));
    refresh();
}

void NumbersDialog::reserveDialog()
{
    QDialog d(this);
    d.setWindowTitle(TR("Szám foglalása"));
    auto *f = new QFormLayout(&d);
    int start = 1001;
    if (const QPoint s = range_->currentData().toPoint(); s.x() > 0) start = s.x();
    for (const QModelIndex &i : views_[0]->selectionModel()->selectedRows())
        if (const auto *l = models_[0]->line(i.row()); l && l->state == NumbersModel::Free) { start = l->no; break; }
    auto *a = numberSpin(start), *n = numberSpin(1);
    n->setRange(1, 1000);
    auto *note = new QLineEdit;
    note->setPlaceholderText(TR("például tavaszi kampány"));
    f->addRow(TR("Első szám"), a);
    f->addRow(TR("Hány szám"), n);
    f->addRow(TR("Mire"), note);
    f->addRow(small(TR("A lefoglalt számot a program nem adja ki; kézzel, rákérdezés után megkaphatja egy elem.")));
    auto *bb = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    f->addRow(bb);
    connect(bb, &QDialogButtonBox::rejected, &d, &QDialog::reject);
    connect(bb, &QDialogButtonBox::accepted, &d, [&] {
        QString err;
        if (cartno::reserve(db_, a->value(), a->value() + n->value() - 1, note->text(), MainWindow::who(), &err)) d.accept();
        else QMessageBox::information(&d, d.windowTitle(), err);
    });
    if (d.exec() == QDialog::Accepted) refresh();
}

// ---------------------------------------------------------------- tartomány, kiosztás, átszámozás

bool NumbersDialog::editRange(QWidget *parent, Database *db, cartno::Range *r, const QVector<cartno::Range> &others)
{
    QDialog d(parent);
    d.setObjectName("rangeDialog");
    d.setWindowTitle(r->name.isEmpty() ? TR("Új tartomány") : TR("Tartomány szerkesztése"));
    d.setMinimumWidth(460);
    auto *f = new QFormLayout(&d);
    auto *name = new QLineEdit(r->name);
    name->setObjectName("rangeName");
    auto *a = numberSpin(std::max(1, r->from)), *b = numberSpin(std::max(1, r->to));
    a->setObjectName("rangeFrom");
    b->setObjectName("rangeTo");
    auto *row = new QHBoxLayout;
    row->addWidget(a);
    row->addWidget(new QLabel(QStringLiteral("–")));
    row->addWidget(b);
    row->addStretch(1);
    auto *how = new QComboBox;
    how->setObjectName("rangeHow");
    how->addItems({TR("az új elem magától kap számot"), TR("kézzel vagy kiosztással"), TR("tiltott: nem adható ki")});
    how->setCurrentIndex(r->blocked ? 2 : r->automatic ? 0 : 1);
    auto *what = new QListWidget;
    what->setObjectName("rangeWhat");
    auto add = [what](const QString &t, const QVariant &v, bool on) {
        auto *i = new QListWidgetItem(t, what);
        i->setFlags(Qt::ItemIsEnabled | Qt::ItemIsUserCheckable);
        i->setCheckState(on ? Qt::Checked : Qt::Unchecked);
        i->setData(Qt::UserRole, v);
    };
    for (const QString &k : kindKeys())
        if (k != QLatin1String("playlist")) add(TR("Minden %1").arg(kindLabel(k)), k, r->kinds.contains(k));
    for (const Category &c : db->itemCategories()) add(c.label(), c.id, r->categories.contains(c.id));
    f->addRow(TR("Név"), name);
    f->addRow(TR("Számok"), row);
    f->addRow(TR("Kiosztás"), how);
    f->addRow(TR("Mire"), what);
    f->addRow(small(TR("Egy kategória saját tartománya erősebb, mint a típusáé.")));
    auto *bb = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    f->addRow(bb);
    auto sync = [=] { what->setEnabled(how->currentIndex() != 2); };
    connect(how, &QComboBox::currentIndexChanged, &d, sync);
    sync();
    connect(bb, &QDialogButtonBox::rejected, &d, &QDialog::reject);
    connect(bb, &QDialogButtonBox::accepted, &d, [&] {
        cartno::Range n;
        n.name = name->text().trimmed();
        n.from = a->value();
        n.to = b->value();
        n.blocked = how->currentIndex() == 2;
        n.automatic = how->currentIndex() == 0;
        if (!n.blocked)
            for (int i = 0; i < what->count(); ++i)
                if (what->item(i)->checkState() == Qt::Checked) {
                    const QVariant v = what->item(i)->data(Qt::UserRole);
                    if (v.typeId() == QMetaType::Int) n.categories << v.toInt();
                    else n.kinds << v.toString();
                }
        QString err;
        if (n.name.isEmpty()) err = TR("Adj nevet a tartománynak.");
        else if (n.to < n.from) err = TR("A tartomány vége az eleje után legyen.");
        else if (!n.blocked && n.kinds.isEmpty() && n.categories.isEmpty()) err = TR("Jelöld ki, mire való a tartomány.");
        else
            for (const cartno::Range &o : others) {
                if (n.from <= o.to && o.from <= n.to) err = TR("Átfedi ezt: %1 (%2).").arg(o.name, spanText(o.from, o.to));
                for (const QString &k : std::as_const(n.kinds))
                    if (o.kinds.contains(k)) err = TR("Ennek már van tartománya: %1 (%2).").arg(kindLabel(k), o.name);
                for (int c : std::as_const(n.categories))
                    if (o.categories.contains(c)) err = TR("Ennek már van tartománya: %1 (%2).").arg(db->categoryPath(c), o.name);
            }
        if (!err.isEmpty()) {
            QMessageBox::information(&d, d.windowTitle(), err);
            return;
        }
        *r = n;
        d.accept();
    });
    return d.exec() == QDialog::Accepted;
}

bool NumbersDialog::assign(MainWindow *main, QWidget *parent, const QVector<int> &itemIds)
{
    Database *db = main->database();
    QVector<Item> items;
    if (itemIds.isEmpty()) {
        for (const Item &it : db->items())
            if (it.cartNo <= 0) items << it;
    } else
        for (int id : itemIds)
            if (const Item it = db->item(id); it.id && it.cartNo <= 0) items << it;
    if (items.isEmpty()) {
        QMessageBox::information(parent, TR("Számok kiosztása"), TR("Minden elemnek van száma."));
        return false;
    }
    QDialog d(parent);
    d.setObjectName("assignDialog");
    d.setWindowTitle(TR("Számok kiosztása"));
    d.resize(820, 560);
    auto *v = new QVBoxLayout(&d);
    auto *h = new QHBoxLayout;
    h->addWidget(new QLabel(itemIds.isEmpty() ? TR("Az összes szám nélküli elem: %1").arg(items.size()) : TR("A kijelölt szám nélküli elemek: %1").arg(items.size())));
    h->addStretch(1);
    auto *order = new QComboBox;
    order->addItems({TR("felvétel ideje szerint"), TR("előadó és cím szerint"), TR("cím szerint")});
    h->addWidget(new QLabel(TR("Sorrend")));
    h->addWidget(order);
    v->addLayout(h);
    auto *file = new QCheckBox(TR("A szám a fájlnévből, ha az elején szám áll („1310 Virágbolt.wav”)"));
    file->setObjectName("assignFile");
    auto *same = new QCheckBox(TR("Azonos előadó és cím: ugyanannak a számnak a változatai"));
    same->setObjectName("assignSame");
    v->addWidget(file);
    v->addWidget(same);
    auto *t = new QTableWidget(0, 4);
    t->setObjectName("assignTable");
    t->setHorizontalHeaderLabels({TR("Elem"), TR("Tartomány"), TR("Új szám"), TR("Honnan")});
    t->verticalHeader()->hide();
    t->setEditTriggers(QAbstractItemView::NoEditTriggers);
    t->setSelectionMode(QAbstractItemView::NoSelection);
    t->horizontalHeader()->setDefaultAlignment(Qt::AlignLeft | Qt::AlignVCenter);
    t->horizontalHeader()->setStretchLastSection(true);
    t->setColumnWidth(0, 330);
    t->setColumnWidth(1, 140);
    t->setColumnWidth(2, 130);
    v->addWidget(t, 1);
    v->addWidget(small(TR("A fájlok, a hang és a playlistek nem változnak. Az Előzményekből egy lépésben visszavonható.")));
    auto *b = new QHBoxLayout;
    auto *sum = new QLabel;
    sum->setObjectName("assignSum");
    auto *cancel = new QPushButton(TR("Mégse"));
    auto *go = new QPushButton(TR("Kiosztás"));
    go->setObjectName("assignGo");
    go->setProperty("accent", true);
    b->addWidget(sum, 1);
    b->addWidget(cancel);
    b->addWidget(go);
    v->addLayout(b);
    cartno::Plan plan;
    auto fill = [&] {
        QVector<Item> sorted = items;
        if (order->currentIndex() == 0) std::stable_sort(sorted.begin(), sorted.end(), [](const Item &x, const Item &y) { return std::pair(x.addedAt, x.id) < std::pair(y.addedAt, y.id); });
        else
            std::stable_sort(sorted.begin(), sorted.end(), [o = order->currentIndex()](const Item &x, const Item &y) {
                const int a = o == 1 ? x.artist.localeAwareCompare(y.artist) : 0;
                return a ? a < 0 : x.title.localeAwareCompare(y.title) < 0;
            });
        plan = cartno::plan(db, sorted, file->isChecked(), same->isChecked());
        t->setRowCount(0);
        using R = cartno::Plan::Row;
        QHash<int, const Item *> byId;
        for (const Item &it : std::as_const(sorted)) byId.insert(it.id, &it);
        // Elöl, amivel baj van; a lista az első 500 sort mutatja.
        for (int pass = 0; pass < 2 && t->rowCount() < 500; ++pass)
            for (const R &r : std::as_const(plan.rows)) {
                const bool bad = r.from == R::Taken || r.from == R::NoRange || r.from == R::Full;
                if (bad != (pass == 0) || t->rowCount() >= 500) continue;
                const Item *it = byId.value(r.item);
                const int n = t->rowCount();
                t->insertRow(n);
                const QString cells[] = {it->artist.isEmpty() ? it->title : it->artist + QStringLiteral(" – ") + it->title, r.range.isEmpty() ? QStringLiteral("–") : r.range,
                                         r.from == R::NoRange || r.from == R::Full ? TR("nem kap") : format(r.no, r.version),
                                         r.from == R::Next ? TR("következő szabad") : r.from == R::File ? TR("fájlnév") : r.from == R::Same ? TR("azonos cím") : r.from == R::Taken ? TR("foglalt: kimarad")
                                             : r.from == R::Full ? TR("a tartomány betelt") : TR("nincs hozzá tartomány")};
                for (int k = 0; k < 4; ++k) {
                    auto *c = new QTableWidgetItem(cells[k]);
                    if (k >= 2 && bad) c->setForeground(r.from == R::Taken ? theme::red : theme::muted);
                    t->setItem(n, k, c);
                }
            }
        QString s = TR("%1 elem kap számot").arg(plan.given);
        if (plan.taken) s += QStringLiteral(", ") + TR("%1 ütközik").arg(plan.taken);
        if (plan.left) s += QStringLiteral(", ") + TR("%1 kimarad").arg(plan.left);
        if (plan.rows.size() > 500) s += QStringLiteral(" · ") + TR("az első 500 látszik");
        sum->setText(s);
        go->setEnabled(plan.given > 0);
    };
    connect(order, &QComboBox::activated, &d, fill);
    connect(file, &QCheckBox::toggled, &d, fill);
    connect(same, &QCheckBox::toggled, &d, fill);
    connect(cancel, &QPushButton::clicked, &d, &QDialog::reject);
    connect(go, &QPushButton::clicked, &d, &QDialog::accept);
    fill();
    if (d.exec() != QDialog::Accepted) return false;
    if (!Access::allow(Access::LibEdit, TR("Számok kiosztása"), true)) return false;
    QVector<cartno::Change> ch;
    for (const auto &r : std::as_const(plan.rows))
        if (r.from == cartno::Plan::Row::Next || r.from == cartno::Plan::Row::File || r.from == cartno::Plan::Row::Same) ch.push_back({r.item, 0, 0, r.no, r.version});
    const int n = cartno::apply(db, ch, TR("Kiosztás"), MainWindow::who());
    elog::info(QStringLiteral("Hangtár"), QStringLiteral("Számok kiosztása: %1 elem").arg(n));
    return n > 0;
}

bool NumbersDialog::renumber(MainWindow *main, QWidget *parent, const QVector<int> &itemIds)
{
    Database *db = main->database();
    QMap<int, QVector<Item>> groups;                                   // egy szám minden változata együtt mozog
    for (int id : itemIds)
        if (const int no = db->item(id).cartNo; no > 0 && !groups.contains(no)) groups.insert(no, db->itemVersions(no));
    if (groups.isEmpty()) return false;
    QDialog d(parent);
    d.setObjectName("renumberDialog");
    d.setWindowTitle(TR("Átszámozás"));
    d.setMinimumWidth(460);
    auto *f = new QFormLayout(&d);
    const cartno::Range *r = nullptr;
    const cartno::Config cfg = cartno::config(db);
    const Item first = groups.first().value(0);
    r = cfg.rangeFor(first.kind, first.categoryId);
    auto *start = numberSpin(std::max(1, cartno::nextFree(db, first.kind, first.categoryId)));
    start->setObjectName("renumberStart");
    f->addRow(TR("Kijelölt számok"), new QLabel(groups.size() == 1 ? format(groups.firstKey(), 0) : TR("%1 szám, %2 – %3").arg(groups.size()).arg(format(groups.firstKey(), 0), format(groups.lastKey(), 0))));
    f->addRow(TR("Az első új száma"), start);
    auto *info = small(QString());
    info->setObjectName("renumberInfo");
    f->addRow(info);
    auto *bb = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    f->addRow(bb);
    QVector<cartno::Change> ch;
    auto fill = [&] {
        ch.clear();
        QString bad;
        int n = start->value();
        for (auto it = groups.cbegin(); it != groups.cend(); ++it, ++n) {
            const cartno::Range *x = cfg.rangeOf(n);
            if (n > cartno::kMaxNumber) bad = TR("Nincs ennyi szám.");
            else if (x && x->blocked) bad = TR("A(z) %1 szám tiltott tartományban van (%2).").arg(format(n, 0), x->name);
            else if (!groups.contains(n))
                for (const cartno::Claim &c : cartno::claims(db, n, n))
                    if (c.itemId || !c.note.isEmpty()) bad = TR("Van közte foglalt: %1.").arg(format(n, 0));
            for (const Item &i : it.value()) ch.push_back({i.id, i.cartNo, i.version, n, i.version});
        }
        const int last = start->value() + int(groups.size()) - 1;
        info->setText(!bad.isEmpty() ? bad : TR("Új számok: %1. A változatok sorszáma megmarad. Az adásnapló és a playlistek nem változnak.").arg(spanText(start->value(), last))
                          + (r && (!r->has(start->value()) || !r->has(last)) ? QLatin1Char(' ') + TR("Ez kívül esik a(z) „%1” tartományon.").arg(r->name) : QString()));
        bb->button(QDialogButtonBox::Ok)->setEnabled(bad.isEmpty());
    };
    connect(start, &QSpinBox::valueChanged, &d, fill);
    connect(bb, &QDialogButtonBox::accepted, &d, &QDialog::accept);
    connect(bb, &QDialogButtonBox::rejected, &d, &QDialog::reject);
    fill();
    if (d.exec() != QDialog::Accepted) return false;
    return cartno::apply(db, ch, TR("Átszámozás: %1 → %2").arg(spanText(groups.firstKey(), groups.lastKey()), spanText(start->value(), start->value() + int(groups.size()) - 1)), MainWindow::who()) > 0;
}

// ---------------------------------------------------------------- CSV

static QString quoted(QString s)
{
    if (s.contains(QLatin1Char('"')) || s.contains(QLatin1Char(';')) || s.contains(QLatin1Char('\n'))) s = QLatin1Char('"') + s.replace(QLatin1Char('"'), QStringLiteral("\"\"")) + QLatin1Char('"');
    return s;
}

QString NumbersDialog::csv(Database *db)
{
    QVector<Item> all;
    for (const Item &it : db->items())
        if (it.cartNo > 0) all << it;
    std::sort(all.begin(), all.end(), [](const Item &a, const Item &b) { return std::tuple(a.cartNo, a.version, a.id) < std::tuple(b.cartNo, b.version, b.id); });
    QString out = QStringLiteral("number;version;artist;title;category;file\r\n");
    for (const Item &it : std::as_const(all))
        out += QStringLiteral("%1;%2;").arg(it.cartNo).arg(it.version) + QStringList{quoted(it.artist), quoted(it.title), quoted(it.categoryName), quoted(it.path)}.join(QLatin1Char(';')) + QStringLiteral("\r\n");
    return out;
}

NumbersDialog::CsvResult NumbersDialog::readCsv(Database *db, const QString &source)
{
    CsvResult r;
    QString text = source;
    if (text.startsWith(QChar(0xFEFF))) text.remove(0, 1);
    const QString first = text.section(QLatin1Char('\n'), 0, 0);
    const QChar sep = first.count(QLatin1Char('\t')) ? QLatin1Char('\t') : first.count(QLatin1Char(';')) >= first.count(QLatin1Char(',')) ? QLatin1Char(';') : QLatin1Char(',');
    QVector<QStringList> rows;
    QStringList row;
    QString cell;
    bool in = false;
    text += QLatin1Char('\n');
    for (int i = 0; i < text.size(); ++i) {
        const QChar ch = text[i];
        if (in) {
            if (ch == QLatin1Char('"') && i + 1 < text.size() && text[i + 1] == QLatin1Char('"')) { cell += ch; ++i; }
            else if (ch == QLatin1Char('"')) in = false;
            else cell += ch;
        } else if (ch == QLatin1Char('"') && cell.isEmpty()) in = true;
        else if (ch == sep || ch == QLatin1Char('\n')) {
            row << cell.trimmed();
            cell.clear();
            if (ch == QLatin1Char('\n')) {
                if (row.size() > 1 || !row[0].isEmpty()) rows << row;
                row.clear();
            }
        } else cell += ch;
    }
    // Fejléc szerint; fejléc nélkül: szám, változat, előadó, cím, kategória, fájl.
    int col[] = {0, 1, 2, 3, 5};
    if (!rows.isEmpty()) {
        const QStringList names[] = {{QStringLiteral("number"), QStringLiteral("cart"), QStringLiteral("szám"), QStringLiteral("nummer")}, {QStringLiteral("version"), QStringLiteral("cut"), QStringLiteral("változat")},
                                     {QStringLiteral("artist"), QStringLiteral("előadó"), QStringLiteral("interpret")}, {QStringLiteral("title"), QStringLiteral("cím"), QStringLiteral("titel")},
                                     {QStringLiteral("file"), QStringLiteral("path"), QStringLiteral("fájl"), QStringLiteral("datei")}};
        int found[5] = {-1, -1, -1, -1, -1};
        for (int c = 0; c < rows[0].size(); ++c)
            for (int k = 0; k < 5; ++k)
                if (names[k].contains(rows[0][c].toLower())) found[k] = c;
        if (found[0] >= 0) {
            for (int k = 0; k < 5; ++k) col[k] = found[k];
            rows.removeFirst();
        }
    }
    QHash<QString, int> byPath, byFile, byName;
    QHash<int, Item> items;
    auto nameKey = [](const QString &a, const QString &t) { return a.simplified().toCaseFolded() + QLatin1Char('\x1f') + t.simplified().toCaseFolded(); };
    auto once = [](QHash<QString, int> &h, const QString &k, int id) { h.insert(k, h.contains(k) ? -1 : id); };   // ha nem egyértelmű: −1
    for (const Item &it : db->items()) {
        items.insert(it.id, it);
        byPath.insert(it.path, it.id);
        once(byFile, QFileInfo(it.path).fileName().toCaseFolded(), it.id);
        once(byName, nameKey(it.artist, it.title), it.id);
    }
    QSet<QPair<int, int>> given;
    QSet<int> seen;
    for (const QStringList &x : std::as_const(rows)) {
        ++r.lines;
        auto at = [&](int k) { return col[k] >= 0 ? x.value(col[k]) : QString(); };
        int no = 0, ver = -1;
        if (!cartno::parse(at(0), &no, &ver)) {
            r.problems << TR("%1. sor: nem szám („%2”)").arg(r.lines).arg(at(0));
            continue;
        }
        if (ver < 0) ver = std::clamp(at(1).toInt(), 0, cartno::kMaxVersion);
        const QString file = at(4);
        int id = file.isEmpty() ? 0 : byPath.value(file, 0);
        if (!id && !file.isEmpty()) id = byFile.value(QFileInfo(QString(file).replace(QLatin1Char('\\'), QLatin1Char('/'))).fileName().toCaseFolded(), 0);
        if (id <= 0 && !at(3).isEmpty()) id = byName.value(nameKey(at(2), at(3)), id);
        if (id <= 0 || seen.contains(id)) {
            ++r.unknown;
            if (id) r.problems << TR("%1. sor: nem egyértelmű, melyik elem („%2”)").arg(r.lines).arg(at(3).isEmpty() ? file : at(3));
            continue;
        }
        const Item it = items.value(id);
        if (it.cartNo == no && it.version == ver) {
            ++r.same;
            given.insert({no, ver});
            continue;
        }
        if (given.contains({no, ver})) {
            r.problems << TR("%1. sor: a(z) %2 szám kétszer szerepel").arg(r.lines).arg(format(no, ver));
            continue;
        }
        given.insert({no, ver});
        seen.insert(id);
        r.changes.push_back({id, it.cartNo, it.version, no, ver});
    }
    // Aki olyan számot kapna, amelyet egy itt nem szereplő elem visel, kimarad.
    QHash<QPair<int, int>, int> owner;
    for (const Item &it : std::as_const(items))
        if (it.cartNo > 0) owner.insert({it.cartNo, it.version}, it.id);
    r.changes.removeIf([&](const cartno::Change &c) {
        const int o = owner.value({c.no1, c.v1});
        if (!o || seen.contains(o)) return false;
        r.problems << TR("A(z) %1 szám foglalt: „%2”.").arg(format(c.no1, c.v1), items.value(o).title);
        return true;
    });
    return r;
}
