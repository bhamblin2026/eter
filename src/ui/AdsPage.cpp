#include "ui/Access.h"
#include "AdsPage.h"
#include "DateText.h"

#include "i18n.h"
#include "sched/AdPlanner.h"
#include "ui/AdFillEditor.h"
#include "ui/AdReportDialog.h"
#include "ui/Widgets.h"
#include "ui/Theme.h"

#include <QCheckBox>
#include <QColorDialog>
#include <QComboBox>
#include <QDateEdit>
#include <QDialog>
#include <QDialogButtonBox>
#include <QFile>
#include <QApplication>
#include <QFileDialog>
#include <QFormLayout>
#include <QFrame>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QInputDialog>
#include <QLabel>
#include <QFileInfo>
#include <QLineEdit>
#include <QListWidget>
#include <QMenu>
#include <QMessageBox>
#include <QMouseEvent>
#include <QPainter>
#include <QPushButton>
#include <QRegularExpression>
#include <QScrollArea>
#include <QSignalBlocker>
#include <QSpinBox>
#include <QSplitter>
#include <QStackedWidget>
#include <QTableWidget>
#include <QTextStream>
#include <QTimer>
#include <QToolButton>
#include <QVBoxLayout>

namespace {

QString dayName(int d)      // 0 hétfő
{
    static const char *n[] = {"H", "K", "Sze", "Cs", "P", "Szo", "V"};
    return TR(n[d]);
}

QString longDay(int d)      // 1 hétfő … 7 vasárnap
{
    static const char *n[] = {"Hétfő", "Kedd", "Szerda", "Csütörtök", "Péntek", "Szombat", "Vasárnap"};
    return TR(n[std::clamp(d, 1, 7) - 1]);
}

QString mmss(qint64 ms)
{
    const qint64 s = (ms + 500) / 1000;
    return QStringLiteral("%1:%2").arg(s / 60).arg(s % 60, 2, 10, QLatin1Char('0'));
}

QLabel *caption(const QString &t)
{
    auto *l = new QLabel(t);
    l->setObjectName("caption");
    return l;
}

QLabel *small(const QString &t)
{
    auto *l = new QLabel(t);
    l->setObjectName("small");
    l->setWordWrap(true);
    return l;
}

QIcon dot(const QColor &c)
{
    QPixmap pm(12, 12);
    pm.fill(Qt::transparent);
    QPainter p(&pm);
    p.setRenderHint(QPainter::Antialiasing);
    p.setPen(Qt::NoPen);
    p.setBrush(c);
    p.drawEllipse(1, 1, 10, 10);
    return QIcon(pm);
}

// A csoport színe a blokkhelyek gombjain: halvány háttér, erősebb keret és szöveg.
QString chipStyle(const QColor &c)
{
    auto rgba = [&](double a) { return QStringLiteral("rgba(%1,%2,%3,%4)").arg(c.red()).arg(c.green()).arg(c.blue()).arg(a); };
    return QStringLiteral("QToolButton { background: %1; border: 1px solid %2; color: %3; border-radius: 3px; padding: 2px 8px; }"
                          "QToolButton:hover { border-color: %4; }").arg(rgba(0.16), rgba(0.45), c.lighter(130).name(), c.name());
}

} // namespace

// ---- heti rács -------------------------------------------------------------------------------------------------------

AdGrid::AdGrid(QWidget *parent) : QWidget(parent)
{
    setMouseTracking(false);
    setFocusPolicy(Qt::StrongFocus);
    setToolTip(TR("Kattintás: +1 (3 után 0) · jobb gomb: −1 · húzás: a többi cella is ezt kapja"));
}

void AdGrid::setGrid(const QByteArray &g)
{
    grid_ = g.size() == 168 ? g : QByteArray(168, '0');
    update();
}

QRect AdGrid::cellRect(int d, int h) const
{
    const int left = 44, right = 54, top = 20;
    const double cw = double(width() - left - right) / 24.0;
    const double ch = double(height() - top) / 7.0;
    return QRect(int(left + h * cw) + 1, int(top + d * ch) + 1, int(cw) - 2, int(ch) - 2);
}

bool AdGrid::cellAt(const QPoint &p, int *d, int *h) const
{
    for (int dd = 0; dd < 7; ++dd)
        for (int hh = 0; hh < 24; ++hh)
            if (cellRect(dd, hh).adjusted(-1, -1, 1, 1).contains(p)) {
                *d = dd;
                *h = hh;
                return true;
            }
    return false;
}

void AdGrid::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    QFont f = font();
    f.setPixelSize(11);
    p.setFont(f);
    p.setPen(theme::c("#9aa3af"));
    for (int h = 0; h < 24; ++h) {
        const QRect r = cellRect(0, h);
        p.drawText(QRect(r.left(), 0, r.width(), 18), Qt::AlignCenter, QString::number(h));
    }
    p.drawText(QRect(width() - 52, 0, 50, 18), Qt::AlignRight | Qt::AlignVCenter, TR("nap"));
    const QColor zero = theme::c("#2a2e35");
    for (int d = 0; d < 7; ++d) {
        const QRect r0 = cellRect(d, 0);
        QFont b = f;
        b.setBold(true);
        p.setFont(b);
        p.setPen(theme::c("#c9ced6"));
        p.drawText(QRect(0, r0.top(), 40, r0.height()), Qt::AlignVCenter | Qt::AlignLeft, dayName(d));
        int total = 0;
        for (int h = 0; h < 24; ++h) {
            const int v = std::clamp(grid_[d * 24 + h] - '0', 0, 9);
            total += v;
            const QRect r = cellRect(d, h);
            QColor c = zero;
            if (v > 0) {
                c = accent_;
                c.setAlphaF(std::min(1.0, 0.3 + 0.23 * v));
            }
            p.setPen(Qt::NoPen);
            p.setBrush(c);
            p.drawRoundedRect(r, 3, 3);
            if (v > 0) {
                p.setPen(v >= 3 ? QColor("#111111") : theme::c("#e8eaed"));
                p.drawText(r, Qt::AlignCenter, QString::number(v));
            }
        }
        p.setFont(f);
        p.setPen(theme::c("#c9ced6"));
        p.drawText(QRect(width() - 52, r0.top(), 50, r0.height()), Qt::AlignRight | Qt::AlignVCenter, QStringLiteral("%1×").arg(total));
    }
}

void AdGrid::mousePressEvent(QMouseEvent *e)
{
    int d, h;
    if (!cellAt(e->position().toPoint(), &d, &h)) return;
    const int i = d * 24 + h;
    const int v = std::clamp(grid_[i] - '0', 0, 9);
    const int nv = e->button() == Qt::RightButton ? std::max(0, v - 1) : (v >= 3 ? 0 : v + 1);
    grid_[i] = char('0' + nv);
    paintValue_ = nv;
    update();
    emit changed();
}

void AdGrid::mouseMoveEvent(QMouseEvent *e)
{
    if (paintValue_ < 0) return;
    int d, h;
    if (!cellAt(e->position().toPoint(), &d, &h)) return;
    const int i = d * 24 + h;
    if (grid_[i] == char('0' + paintValue_)) return;
    grid_[i] = char('0' + paintValue_);
    update();
    emit changed();
}

void AdGrid::mouseReleaseEvent(QMouseEvent *) { paintValue_ = -1; }

// ---- oldal ----------------------------------------------------------------------------------------------------------

AdsPage::AdsPage(Database *db, QWidget *parent) : QWidget(parent), db_(db)
{
    auto *v = new QVBoxLayout(this);
    v->setContentsMargins(16, 12, 16, 12);
    v->setSpacing(10);
    auto *top = new QHBoxLayout;
    auto *seg = new QFrame;
    seg->setObjectName("viewSwitch");
    auto *segL = new QHBoxLayout(seg);
    segL->setContentsMargins(2, 2, 2, 2);
    segL->setSpacing(2);
    const QString names[2] = {TR("Kampányok"), TR("Blokkhelyek és teljesülés")};
    views_ = new QStackedWidget;
    for (int i = 0; i < 2; ++i) {
        viewBtn_[i] = new QToolButton;
        Access::free(viewBtn_[i]);
        viewBtn_[i]->setText(names[i]);
        viewBtn_[i]->setCheckable(true);
        viewBtn_[i]->setObjectName(i ? "adsViewPlaces" : "adsViewCampaigns");
        segL->addWidget(viewBtn_[i]);
        connect(viewBtn_[i], &QToolButton::clicked, this, [this, i] { showViewForTest(i); });
    }
    top->addWidget(seg);
    top->addStretch(1);
    auto *regen = new QPushButton(TR("Jövőbeli órák újragenerálása…"));
    regen->setObjectName("adsRegenerate");
    regen->setToolTip(TR("A már elkészült jövőbeli órák a mostani kampányokkal és blokkhelyekkel készülnek el újra."));
    connect(regen, &QPushButton::clicked, this, &AdsPage::regenerateRequested);
    top->addWidget(regen);
    v->addLayout(top);
    // Kis ablakban (például ha a lejátszók is látszanak) görgethető, a rács és a listák nem nyomódnak össze.
    for (QWidget *w : {buildCampaigns(), buildPlaces()}) {
        auto *sc = new QScrollArea;
        sc->setWidgetResizable(true);
        sc->setFrameShape(QFrame::NoFrame);
        sc->setWidget(w);
        views_->addWidget(sc);
    }
    v->addWidget(views_, 1);
    saveTimer_ = new QTimer(this);
    saveTimer_->setSingleShot(true);
    saveTimer_->setInterval(400);
    connect(saveTimer_, &QTimer::timeout, this, &AdsPage::saveCurrent);
    showViewForTest(0);
    reload();
}

void AdsPage::showViewForTest(int view)
{
    views_->setCurrentIndex(view);
    for (int i = 0; i < 2; ++i) viewBtn_[i]->setChecked(i == view);
    if (view == 1) {
        // A beállítások kívülről (például SQL-átvétel) is változhattak.
        const AdSettings s = AdSettings::load(db_);
        loading_ = true;
        const QSignalBlocker b5(onePerClient_), b6(carry_), b8(onePerSector_);
        reloadGroups();
        loadGroupFields();
        onePerClient_->setChecked(s.onePerClient);
        onePerSector_->setChecked(s.onePerSector);
        carry_->setChecked(s.carry);
        {
            const QSignalBlocker bd(maxDelay_);
            maxDelay_->setValue(s.maxDelayMin);
        }
        loading_ = false;
        loadPlaces();
        refreshReport();
    }
}

QWidget *AdsPage::buildCampaigns()
{
    auto *split = new QSplitter;
    split->setChildrenCollapsible(false);
    // bal: lista
    auto *left = new QWidget;
    auto *lv = new QVBoxLayout(left);
    lv->setContentsMargins(0, 0, 8, 0);
    auto *lh = new QHBoxLayout;
    lh->addWidget(caption(TR("KAMPÁNYOK")), 1);
    auto *add = new QPushButton(TR("+ Új kampány"));
    add->setObjectName("adsNew");
    lh->addWidget(add);
    lv->addLayout(lh);
    search_ = new QLineEdit;
    Access::free(search_);
    search_->setPlaceholderText(TR("Keresés…"));
    search_->setClearButtonEnabled(true);
    lv->addWidget(search_);
    filter_ = new QComboBox;
    Access::free(filter_);
    filter_->addItems({TR("Futó"), TR("Jövőbeli"), TR("Lejárt"), TR("Mind")});
    filter_->setCurrentIndex(3);
    lv->addWidget(filter_);
    groupFilter_ = new QComboBox;
    Access::free(groupFilter_);
    groupFilter_->setObjectName("adsGroupFilter");
    groupFilter_->setAccessibleName(TR("Blokkcsoport"));
    lv->addWidget(groupFilter_);
    connect(groupFilter_, &QComboBox::currentIndexChanged, this, &AdsPage::fillList);
    list_ = new QListWidget;
    list_->setObjectName("adsList");
    list_->setSpacing(2);
    lv->addWidget(list_, 1);
    split->addWidget(left);
    connect(search_, &QLineEdit::textChanged, this, &AdsPage::fillList);
    connect(filter_, &QComboBox::currentIndexChanged, this, &AdsPage::fillList);
    connect(list_, &QListWidget::currentRowChanged, this, [this](int row) {
        if (loading_ || keepEditor_) return;
        if (saveTimer_->isActive()) {
            saveTimer_->stop();
            saveCurrent();
        }
        showCampaign(row >= 0 ? list_->item(row)->data(Qt::UserRole).toInt() : 0);
    });
    connect(add, &QPushButton::clicked, this, [this] {
        AdCampaign c;
        c.name = TR("Új kampány");
        c.startDate = eter::now().date();
        c.endDate = eter::now().date().addDays(30);
        c.grid = QByteArray(168, '0');
        c.groupId = std::max(0, groupFilter_->currentData().toInt());
        const int id = db_->saveAdCampaign(c);
        reload();
        showCampaign(id);
        for (int i = 0; i < list_->count(); ++i)
            if (list_->item(i)->data(Qt::UserRole).toInt() == id) list_->setCurrentRow(i);
        name_->setFocus();
        name_->selectAll();
    });

    // jobb: szerkesztő
    auto *right = new QWidget;
    auto *rs = new QStackedWidget;
    auto *rv0 = new QVBoxLayout(right);
    rv0->setContentsMargins(8, 0, 0, 0);
    rv0->addWidget(rs);
    empty_ = new QWidget;
    auto *ev = new QVBoxLayout(empty_);
    ev->addStretch(1);
    auto *el = small(TR("Nincs kiválasztott kampány. Az „+ Új kampány” gombbal kezdheted: add meg az érvényességét, a spotjait "
                        "(a hangtár „Reklám” típusú elemei), és a heti rácsban, hogy a hét melyik napján, melyik órában hányszor "
                        "menjen adásba. A blokkhelyeket a „Blokkhelyek és teljesülés” lapon állíthatod be."));
    el->setAlignment(Qt::AlignCenter);
    ev->addWidget(el);
    ev->addStretch(2);
    rs->addWidget(empty_);
    editor_ = new QWidget;
    auto *rv = new QVBoxLayout(editor_);
    rv->setContentsMargins(0, 0, 0, 0);
    rv->setSpacing(10);
    auto *head = new QHBoxLayout;
    color_ = new QPushButton;
    color_->setObjectName("adsColor");
    color_->setFixedSize(28, 28);
    color_->setToolTip(TR("A kampány színe"));
    head->addWidget(color_);
    name_ = new QLineEdit;
    name_->setObjectName("adsName");
    name_->setPlaceholderText(TR("A kampány neve"));
    QFont nf = name_->font();
    if (nf.pointSizeF() > 0) nf.setPointSizeF(nf.pointSizeF() * 1.3);
    else nf.setPixelSize(std::max(14, nf.pixelSize() * 13 / 10));
    nf.setBold(true);
    name_->setFont(nf);
    head->addWidget(name_, 1);
    state_ = new QLabel;
    head->addWidget(state_);
    copy_ = new QPushButton(TR("Másolás"));
    pause_ = new QPushButton(TR("Szüneteltetés"));
    pause_->setCheckable(true);
    del_ = new QPushButton(TR("Törlés"));
    head->addWidget(copy_);
    head->addWidget(pause_);
    head->addWidget(del_);
    rv->addLayout(head);
    auto *form = new QGridLayout;
    form->setHorizontalSpacing(12);
    form->setVerticalSpacing(4);
    client_ = new QLineEdit;
    client_->setPlaceholderText(TR("Megrendelő"));
    from_ = new QDateEdit;
    to_ = new QDateEdit;
    for (QDateEdit *d : {from_, to_}) {
        d->setCalendarPopup(true);
        d->setDisplayFormat(QStringLiteral("yyyy-MM-dd"));
    }
    pos_ = new QComboBox;
    pos_->addItems({TR("Bárhol"), TR("Első"), TR("Utolsó")});
    sector_ = new QComboBox;
    sector_->setEditable(true);
    sector_->setInsertPolicy(QComboBox::NoInsert);
    sector_->lineEdit()->setPlaceholderText(TR("Ágazat (pl. bank)"));
    sector_->setToolTip(TR("Az azonos ágazatú kampányok nem kerülnek ugyanabba a blokkba. A lista a Beállításokban szerkeszthető."));
    campGroup_ = new QComboBox;
    campGroup_->setObjectName("adsCampaignGroup");
    campGroup_->setIconSize(QSize(12, 12));
    campGroup_->setToolTip(TR("A kampány csak ennek a csoportnak a blokkjaiba kerül, akkor is, ha azok megteltek, a többi pedig üres. "
                              "A csoportok a „Blokkhelyek és teljesülés” lapon vehetők fel."));
    const QString labels[6] = {TR("Megrendelő"), TR("Ágazat"), TR("Kampány kezdete"), TR("Kampány vége"), TR("Blokkcsoport"), TR("Helye a blokkban")};
    QWidget *fields[6] = {client_, sector_, from_, to_, campGroup_, pos_};
    for (int i = 0; i < 6; ++i) {
        auto *l = new QLabel(labels[i]);
        l->setObjectName("small");
        l->setBuddy(fields[i]);
        form->addWidget(l, 0, i);
        form->addWidget(fields[i], 1, i);
    }
    rv->addLayout(form);
    auto *sh = new QHBoxLayout;
    sourceCaption_ = caption(TR("SPOTOK (FORGATVA)"));
    sh->addWidget(sourceCaption_, 1);
    source_ = new QComboBox;
    source_->setObjectName("adsSource");
    source_->addItem(TR("Kiválasztott spotok, sorban"));
    source_->addItem(TR("Véletlen elem kategóriából"));
    source_->setToolTip(TR("Véletlen elem: minden adáshoz egy elem a kategóriából, például egy több epizódos rövid műsorhoz"));
    source_->setAccessibleName(TR("Mit adjon a kampány"));
    sh->addWidget(source_);
    auto *addSpot = addSpot_ = new QPushButton(TR("+ Spot a hangtárból"));
    addSpot->setObjectName("adsAddSpot");
    sh->addWidget(addSpot);
    rv->addLayout(sh);
    spots_ = new QListWidget;
    spots_->setObjectName("adsSpots");
    spots_->setFlow(QListView::LeftToRight);
    spots_->setWrapping(true);
    spots_->setSpacing(4);
    spots_->setFixedHeight(72);
    spots_->setContextMenuPolicy(Qt::CustomContextMenu);
    spots_->setDragDropMode(QAbstractItemView::InternalMove);
    spots_->setToolTip(TR("A spotok sorban váltják egymást. Húzással rendezhetők; jobb gomb vagy Delete: eltávolítás."));
    sourceStack_ = new QStackedWidget;
    sourceStack_->setFixedHeight(72);
    sourceStack_->addWidget(spots_);
    {
        auto *page = new QWidget;
        auto *pv = new QVBoxLayout(page);
        pv->setContentsMargins(0, 2, 0, 0);
        pv->setSpacing(6);
        category_ = new QComboBox;
        category_->setObjectName("adsCategory");
        category_->setIconSize(QSize(12, 12));
        category_->setMinimumWidth(280);
        category_->setAccessibleName(TR("Kategória"));
        pv->addWidget(category_, 0, Qt::AlignLeft);
        categoryNote_ = new QLabel;
        categoryNote_->setObjectName("small");
        categoryNote_->setWordWrap(true);
        pv->addWidget(categoryNote_);
        pv->addStretch(1);
        sourceStack_->addWidget(page);
    }
    rv->addWidget(sourceStack_);
    auto *gh = new QHBoxLayout;
    gh->addWidget(caption(TR("HETI RÁCS – ADÁSOK SZÁMA ÓRÁNKÉNT")), 1);
    gh->addWidget(new QLabel(TR("Kattintás: +1 · jobb gomb: −1 · húzás: több cella")));
    auto *work = new QPushButton(TR("Hétköznap 7–19: 2"));
    auto *clear = new QPushButton(TR("Törlés"));
    clear->setObjectName("adsGridClear");
    gh->addWidget(work);
    gh->addWidget(clear);
    rv->addLayout(gh);
    grid_ = new AdGrid;
    grid_->setObjectName("adsGrid");
    grid_->setMaximumHeight(320);
    rv->addWidget(grid_, 100);
    summary_ = new QLabel;
    summary_->setObjectName("adsSummary");
    summary_->setWordWrap(true);
    summary_->setStyleSheet(QStringLiteral("QLabel#adsSummary { background: #1b1e24; border: 1px solid #30353e; border-radius: 6px; padding: 8px 12px; }"));
    theme::rawCss(summary_);
    rv->addWidget(summary_);
    rv->addStretch(1);                    // magas ablakban a felesleg alul marad, nem a mezők között
    rs->addWidget(editor_);
    split->addWidget(right);
    split->setStretchFactor(1, 1);
    split->setSizes({300, 900});
    split->setMinimumHeight(600);

    auto changed = [this] {
        if (!loading_) scheduleSave();
    };
    connect(name_, &QLineEdit::textEdited, this, changed);
    connect(client_, &QLineEdit::textEdited, this, changed);
    connect(sector_, &QComboBox::editTextChanged, this, changed);
    connect(sector_, &QComboBox::activated, this, changed);
    connect(from_, &QDateEdit::dateChanged, this, changed);
    connect(to_, &QDateEdit::dateChanged, this, changed);
    connect(pos_, &QComboBox::currentIndexChanged, this, changed);
    connect(campGroup_, &QComboBox::activated, this, [this, changed] {
        updateSummary();
        changed();
    });
    connect(grid_, &AdGrid::changed, this, [this, changed] {
        updateSummary();
        changed();
    });
    connect(spots_->model(), &QAbstractItemModel::rowsMoved, this, changed);
    for (QComboBox *b : {source_, category_})
        connect(b, &QComboBox::activated, this, [this, changed] {
            showSource();
            updateSummary();
            changed();
        });
    connect(db_, &Database::categoriesChanged, this, &AdsPage::reloadCategories);
    connect(db_, &Database::itemsChanged, this, [this] {
        if (formCategory()) updateSummary();
    });
    reloadCategories();
    connect(pause_, &QPushButton::toggled, this, [this, changed](bool on) {
        pause_->setText(on ? TR("Folytatás") : TR("Szüneteltetés"));
        changed();
    });
    connect(color_, &QPushButton::clicked, this, [this, changed] {
        const QColor c = QColorDialog::getColor(QColor(cur_.color), this, TR("A kampány színe"));
        if (!c.isValid()) return;
        cur_.color = c.name();
        color_->setStyleSheet(QStringLiteral("background: %1; border-radius: 14px; border: 1px solid #30353e;").arg(cur_.color));
        grid_->setAccent(c);
        changed();
    });
    connect(addSpot, &QPushButton::clicked, this, &AdsPage::addSpots);
    auto removeSpot = [this, changed] {
        delete spots_->currentItem();
        changed();
    };
    connect(spots_, &QListWidget::customContextMenuRequested, this, [this, removeSpot](const QPoint &p) {
        if (!spots_->itemAt(p)) return;
        spots_->setCurrentItem(spots_->itemAt(p));
        QMenu m(this);
        m.addAction(TR("Eltávolítás a kampányból"), this, removeSpot);
        m.exec(spots_->viewport()->mapToGlobal(p));
    });
    auto *delKey = new QAction(spots_);
    delKey->setShortcut(QKeySequence::Delete);
    delKey->setShortcutContext(Qt::WidgetShortcut);
    connect(delKey, &QAction::triggered, this, removeSpot);
    spots_->addAction(delKey);
    connect(work, &QPushButton::clicked, this, [this, changed] {
        QByteArray g = grid_->grid();
        for (int d = 0; d < 5; ++d)
            for (int h = 7; h <= 19; ++h) g[d * 24 + h] = '2';
        grid_->setGrid(g);
        updateSummary();
        changed();
    });
    connect(clear, &QPushButton::clicked, this, [this, changed] {
        grid_->setGrid(QByteArray(168, '0'));
        updateSummary();
        changed();
    });
    connect(copy_, &QPushButton::clicked, this, [this] {
        saveCurrent();
        AdCampaign c = cur_;
        c.id = 0;
        c.name = TR("%1 (másolat)").arg(cur_.name);
        const int id = db_->saveAdCampaign(c);
        reload();
        for (int i = 0; i < list_->count(); ++i)
            if (list_->item(i)->data(Qt::UserRole).toInt() == id) list_->setCurrentRow(i);
    });
    connect(del_, &QPushButton::clicked, this, [this] {
        if (!cur_.id) return;
        QMessageBox::StandardButton b = QMessageBox::question(this, TR("Kampány törlése"),
            TR("Törlöd a(z) „%1” kampányt? A már ütemezett spotjai a playlistben maradnak, de a teljesülése és az "
               "adásigazolása elvész.").arg(cur_.name));
        if (b != QMessageBox::Yes) return;
        saveTimer_->stop();
        db_->deleteAdCampaign(cur_.id);
        cur_ = AdCampaign();
        reload();
    });
    return split;
}

const AdGroup &AdsPage::groupOf(int id) const
{
    for (const AdGroup &g : groups_)
        if (g.id == id) return g;
    return groups_.first();
}

// A csoportok listája a három helyen: a kampány mezője, a lista szűrője, a blokkhelyek fölötti sor.
void AdsPage::reloadGroups()
{
    groups_ = db_->adGroups();
    curGroup_ = groupOf(curGroup_).id;
    const QSignalBlocker b1(campGroup_), b2(groupFilter_);
    const int keep = campGroup_->count() ? campGroup_->currentData().toInt() : 0;
    const int f = groupFilter_->count() ? groupFilter_->currentData().toInt() : -1;
    campGroup_->clear();
    groupFilter_->clear();
    groupFilter_->addItem(TR("Minden blokkcsoport"), -1);
    for (const AdGroup &g : std::as_const(groups_)) {
        campGroup_->addItem(dot(QColor(g.color)), g.name, g.id);
        groupFilter_->addItem(dot(QColor(g.color)), g.name, g.id);
    }
    campGroup_->setCurrentIndex(std::max(0, campGroup_->findData(keep)));
    groupFilter_->setCurrentIndex(std::max(0, groupFilter_->findData(f)));
    groupFilter_->setVisible(groups_.size() > 1);
    if (!groupBar_) return;
    auto *fl = groupBar_->layout();
    while (QLayoutItem *it = fl->takeAt(0)) {
        if (it->widget()) it->widget()->hide(), it->widget()->deleteLater();
        delete it;
    }
    for (const AdGroup &g : std::as_const(groups_)) {
        auto *b = new QToolButton;
        b->setObjectName("adGroupTab");
        b->setProperty("group", g.id);
        b->setText(g.name);
        b->setIcon(dot(QColor(g.color)));
        b->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
        b->setCheckable(true);
        b->setChecked(g.id == curGroup_);
        const QColor gc(g.color);
        b->setStyleSheet(QStringLiteral("QToolButton { background: transparent; border: 1px solid #30353e; border-radius: 4px; padding: 4px 10px; color: #c9ced6; }"
                                        "QToolButton:checked { background: rgba(%1,%2,%3,0.2); border: 1px solid %4; color: #ffffff; font-weight: 600; }")
                             .arg(gc.red()).arg(gc.green()).arg(gc.blue()).arg(gc.name()));
        theme::rawCss(b);
        b->setToolTip(TR("Az új blokkhelyek ebbe a csoportba kerülnek, és jobbra ennek a beállításai látszanak"));
        connect(b, &QToolButton::clicked, this, [this, id = g.id] { selectGroup(id); });
        fl->addWidget(b);
    }
    auto *add = new QPushButton(TR("+ Új csoport…"));
    add->setObjectName("adGroupNew");
    connect(add, &QPushButton::clicked, this, &AdsPage::newGroup);
    fl->addWidget(add);
    auto *more = groupMenu_ = new QToolButton;
    more->setObjectName("adGroupMenu");
    more->setText(QStringLiteral("⋯"));
    more->setToolTip(TR("A kiválasztott csoport neve, színe, törlése"));
    more->setAccessibleName(more->toolTip());
    more->setPopupMode(QToolButton::InstantPopup);
    auto *menu = new QMenu(more);
    menu->addAction(TR("Átnevezés…"), this, [this] { editGroup(0); });
    if (curGroup_) {
        menu->addAction(TR("Szín…"), this, [this] { editGroup(1); });
        menu->addAction(TR("Csoport törlése…"), this, [this] { editGroup(2); });
    }
    more->setMenu(menu);
    fl->addWidget(more);
}

void AdsPage::selectGroup(int id)
{
    curGroup_ = id;
    QTimer::singleShot(0, this, [this] {            // a gomb a saját kattintása közben ne cserélődjön le
        reloadGroups();
        loadGroupFields();
    });
}

void AdsPage::loadGroupFields()
{
    const AdGroup g = groupOf(curGroup_);
    const QSignalBlocker b1(maxLen_), b2(maxN_), b3(intro_), b4(outro_), b5(hard_);
    limitsCaption_->setText(groups_.size() > 1 ? TR("BLOKKBEÁLLÍTÁSOK – %1").arg(i18n::locale().toUpper(g.name)) : TR("BLOKKBEÁLLÍTÁSOK"));
    maxLen_->setValue(g.maxBlockS);
    maxN_->setValue(g.maxSpots);
    hard_->setChecked(g.hardFixed);
    fillEditor_->load(g);
    for (QComboBox *c : {intro_, outro_}) {
        const int keep = c == intro_ ? g.introItem : g.outroItem;
        c->clear();
        c->addItem(TR("nincs"), 0);
        for (const Item &it : db_->items())
            if (it.kind == QLatin1String("jingle") || it.kind == QLatin1String("ad")) c->addItem(it.title, it.id);
        c->setCurrentIndex(std::max(0, c->findData(keep)));
    }
}

void AdsPage::newGroup()
{
    bool ok = false;
    const QString name = QInputDialog::getText(this, TR("Új blokkcsoport"), TR("A csoport neve, például: Rövid műsorok"), QLineEdit::Normal, QString(), &ok).trimmed();
    if (!ok || name.isEmpty()) return;
    static const char *colors[] = {"#5cb0ff", "#c084fc", "#45d483", "#f472b6", "#2dd4bf", "#f87171"};
    AdGroup g;
    g.name = name;
    g.color = QLatin1String(colors[(groups_.size() - 1) % 6]);
    g.maxBlockS = groups_.first().maxBlockS;
    g.maxSpots = groups_.first().maxSpots;          // a blokk-intró és -zárás nem öröklődik: az a reklámé
    if (const int id = db_->addAdGroup(g)) selectGroup(id);
}

void AdsPage::editGroup(int what)
{
    AdGroup g = groupOf(curGroup_);
    if (what == 0) {
        bool ok = false;
        const QString name = QInputDialog::getText(this, TR("Csoport átnevezése"), TR("A csoport neve"), QLineEdit::Normal, g.name, &ok).trimmed();
        if (!ok || name.isEmpty()) return;
        g.name = name;
        db_->updateAdGroup(g);
    } else if (what == 1) {
        const QColor c = QColorDialog::getColor(QColor(g.color), this, TR("A csoport színe"));
        if (!c.isValid()) return;
        g.color = c.name();
        db_->updateAdGroup(g);
    } else {
        const auto b = QMessageBox::question(this, TR("Csoport törlése"),
                                             TR("Törlöd a(z) „%1” csoportot? A blokkhelyei és az órasémákban rá mutató reklámblokk elemek is törlődnek.").arg(g.name));
        if (b != QMessageBox::Yes) return;
        QString err;
        if (!db_->deleteAdGroup(g.id, &err)) {
            QMessageBox::information(this, TR("Csoport törlése"), err);
            return;
        }
        curGroup_ = 0;
    }
    shownDay_ = -1;                                  // a gombok színe, felirata is változhatott
    showViewForTest(1);
    fillList();
}

void AdsPage::movePlace(int hour, int minute, int group)
{
    if (group) placeGroups_.insert(hour * 60 + minute, group);
    else placeGroups_.remove(hour * 60 + minute);
    savePlaces();
}

void AdsPage::reload()
{
    reloadGroups();
    camps_ = db_->adCampaigns();
    fillList();
}

void AdsPage::countsChanged()
{
    keepEditor_ = true;
    fillList();
    keepEditor_ = false;
    if (cur_.id) updateSummary();
    if (views_->currentIndex() == 1) refreshReport();
}

void AdsPage::changedElsewhere()
{
    if (QApplication::activePopupWidget()) {               // egy lenyitott lista ne csukódjon be
        QTimer::singleShot(1000, this, &AdsPage::changedElsewhere);
        return;
    }
    if (saveTimer_->isActive()) saveTimer_->stop(), saveCurrent();      // az itteni módosítás előbb
    const AdCampaign was = cur_;
    reloadGroups();
    camps_ = db_->adCampaigns();
    bool same = false;
    for (const AdCampaign &c : std::as_const(camps_))
        if (c.id == was.id)
            same = c.name == was.name && c.client == was.client && c.color == was.color && c.sector == was.sector && c.startDate == was.startDate && c.endDate == was.endDate
                   && c.position == was.position && c.enabled == was.enabled && c.grid == was.grid && c.spots == was.spots && c.groupId == was.groupId && c.categoryId == was.categoryId && c.minGapMin == was.minGapMin;
    keepEditor_ = same;
    fillList();
    keepEditor_ = false;
    if (same) updateSummary();
    if (views_->currentIndex() == 1) showViewForTest(1);
}

// A playout végleges azonosítót adott egy itt felvett kampánynak, illetve elemnek.
void AdsPage::rowRenumbered(const QString &table, int before, int now)
{
    if (table == QLatin1String("ad_groups")) {
        if (cur_.groupId == before) cur_.groupId = now;
        if (curGroup_ == before) curGroup_ = now;
        for (AdCampaign &c : camps_)
            if (c.groupId == before) c.groupId = now;
        for (int &g : placeGroups_)
            if (g == before) g = now;
        for (QComboBox *b : {campGroup_, groupFilter_})
            if (const int k = b->findData(before); k >= 0) b->setItemData(k, now);
        reloadGroups();
        return;
    }
    if (table != QLatin1String("ad_campaigns")) return;
    if (cur_.id == before) cur_.id = now;
    for (AdCampaign &c : camps_)
        if (c.id == before) c.id = now;
    for (int i = 0; i < list_->count(); ++i)
        if (list_->item(i)->data(Qt::UserRole).toInt() == before) list_->item(i)->setData(Qt::UserRole, now);
}

void AdsPage::itemRenumbered(int before, int now)
{
    for (AdCampaign &c : camps_) std::replace(c.spots.begin(), c.spots.end(), before, now);
    std::replace(cur_.spots.begin(), cur_.spots.end(), before, now);
    for (int i = 0; i < spots_->count(); ++i)
        if (spots_->item(i)->data(Qt::UserRole).toInt() == before) spots_->item(i)->setData(Qt::UserRole, now);
}

void AdsPage::fillList()
{
    loading_ = true;
    const int keep = cur_.id;
    list_->clear();
    const QDate today = eter::now().date();
    const QString q = search_->text().trimmed();
    const QHash<int, int> aired = db_->adPlayedCounts(0, std::numeric_limits<qint64>::max());
    int sel = -1;
    for (const AdCampaign &c : std::as_const(camps_)) {
        const int f = filter_->currentIndex();
        const bool running = c.startDate <= today && c.endDate >= today, future = c.startDate > today, past = c.endDate < today;
        if ((f == 0 && !running) || (f == 1 && !future) || (f == 2 && !past)) continue;
        if (!q.isEmpty() && !c.name.contains(q, Qt::CaseInsensitive) && !c.client.contains(q, Qt::CaseInsensitive)) continue;
        if (const int g = groupFilter_->currentData().toInt(); groups_.size() > 1 && g >= 0 && c.groupId != g) continue;
        const QString range = QStringLiteral("%1 – %2").arg(datetext::shortDate(c.startDate), datetext::shortDate(c.endDate));
        QString line2 = c.client.isEmpty() ? range : QStringLiteral("%1 · %2").arg(c.client, range);
        line2 += QStringLiteral("\n") + TR("%1 / %2 adás").arg(aired.value(c.id)).arg(c.totalOrdered());
        if (groups_.size() > 1) line2 += QStringLiteral(" · ") + groupOf(c.groupId).name;
        if (!c.enabled) line2 += QStringLiteral(" · ") + TR("szünetel");
        int bad = 0;
        if ((running || future) && c.categoryId) {
            if (!poolInfo(c.categoryId, std::max(today, c.startDate)).usable) line2 += QStringLiteral(" · ⚠ ") + TR("nincs választható elem");
        } else if (running || future)
            for (int sid : c.spots) bad += !spotProblem(sid, std::max(today, c.startDate)).isEmpty();
        if (bad) line2 += QStringLiteral(" · ⚠ ") + TR("%1 hiányzó hang").arg(bad);
        auto *it = new QListWidgetItem(dot(QColor(c.color)), c.name + QStringLiteral("\n") + line2);
        it->setData(Qt::UserRole, c.id);
        if (!c.enabled || past) it->setForeground(theme::c("#8a93a0"));
        list_->addItem(it);
        if (c.id == keep) sel = list_->count() - 1;
    }
    loading_ = false;
    if (sel >= 0) list_->setCurrentRow(sel);
    else if (list_->count() > 0) list_->setCurrentRow(0);
    else showCampaign(0);
}

// Miért nem kerülhet adásba a spot; üres = rendben. A fájl megléte fél percig a gyorsítótárból (hálózati mappa).
QString AdsPage::spotProblem(int itemId, const QDate &day) const
{
    const Item it = db_->item(itemId);
    if (!it.id) return TR("törölve a hangtárból");
    if (!it.enabled) return TR("letiltva");
    if (!it.validOn(Item::dayKey(day))) return TR("lejárt vagy még nem érvényes");
    if (it.path.contains(QLatin1String("://"))) return {};
    if (audioOk_) return audioOk_(itemId) ? QString() : TR("hiányzó fájl");
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    auto &c = fileSeen_[it.path];
    if (now - c.first > 30000) c = {now, QFileInfo::exists(it.path)};
    return c.second ? QString() : TR("hiányzó fájl");
}

void AdsPage::showCampaign(int id)
{
    auto *rs = qobject_cast<QStackedWidget *>(editor_->parentWidget());
    cur_ = AdCampaign();
    for (const AdCampaign &c : std::as_const(camps_))
        if (c.id == id) cur_ = c;
    if (rs) rs->setCurrentWidget(cur_.id ? editor_ : empty_);
    editor_->setMinimumHeight(560);
    if (!cur_.id) return;
    loading_ = true;
    name_->setText(cur_.name);
    client_->setText(cur_.client);
    refreshSectors();
    sector_->setEditText(cur_.sector);
    from_->setDate(cur_.startDate);
    to_->setDate(cur_.endDate);
    pos_->setCurrentIndex(cur_.position);
    campGroup_->setCurrentIndex(std::max(0, campGroup_->findData(cur_.groupId)));
    pause_->setChecked(!cur_.enabled);
    pause_->setText(cur_.enabled ? TR("Szüneteltetés") : TR("Folytatás"));
    color_->setStyleSheet(QStringLiteral("background: %1; border-radius: 14px; border: 1px solid #30353e;").arg(cur_.color));
    grid_->setAccent(QColor(cur_.color));
    grid_->setGrid(cur_.grid);
    spots_->clear();
    for (int sid : std::as_const(cur_.spots)) {
        const Item it = db_->item(sid);
        if (!it.id) continue;
        auto *li = new QListWidgetItem(QStringLiteral("▶ %1   %2").arg(it.title, mmss(it.durationMs)));
        li->setData(Qt::UserRole, sid);
        li->setToolTip(it.path);
        if (const QString why = spotProblem(sid, std::max(eter::now().date(), cur_.startDate)); !why.isEmpty()) {
            li->setText(QStringLiteral("⚠ %1   %2").arg(it.title, why));
            li->setForeground(theme::c("#ff8f85"));
            li->setToolTip(TR("Nem kerül a reklámblokkokba: %1").arg(why) + QLatin1Char('\n') + it.path);
        }
        spots_->addItem(li);
    }
    source_->setCurrentIndex(cur_.categoryId ? 1 : 0);
    if (cur_.categoryId) category_->setCurrentIndex(std::max(0, category_->findData(cur_.categoryId)));
    showSource();
    loading_ = false;
    updateSummary();
}

int AdsPage::formCategory() const { return source_->currentIndex() == 1 ? category_->currentData().toInt() : 0; }

void AdsPage::showSource()
{
    const bool cat = source_->currentIndex() == 1;
    sourceStack_->setCurrentIndex(cat ? 1 : 0);
    addSpot_->setVisible(!cat);
    sourceCaption_->setText(cat ? TR("VÉLETLEN ELEM KATEGÓRIÁBÓL") : TR("SPOTOK (FORGATVA)"));
}

void AdsPage::reloadCategories()
{
    const int keep = category_->currentData().toInt();
    const QSignalBlocker b(category_);
    category_->clear();
    for (const Category &c : db_->itemCategories())
        category_->addItem(dot(QColor(c.color)), QStringLiteral("%1  (%2)").arg(c.label(), i18n::locale().toString(c.branchCount)), c.id);
    if (category_->count() == 0) category_->addItem(TR("Még nincs kategória"), 0);
    category_->setCurrentIndex(std::max(0, category_->findData(keep)));
}

AdsPage::PoolInfo AdsPage::poolInfo(int categoryId, const QDate &day) const
{
    PoolInfo p;
    const int key = Item::dayKey(day);
    for (const Item &it : db_->branchItems(categoryId)) {
        ++p.all;
        if (!it.enabled || !it.validOn(key) || it.airMs() <= 0) continue;
        const qint64 ms = it.airMs();
        p.minMs = p.usable ? std::min(p.minMs, ms) : ms;
        p.maxMs = std::max(p.maxMs, ms);
        ++p.usable;
    }
    return p;
}

QStringList AdsPage::sectorList() const
{
    const QStringList defaults = {TR("Pénzügy"), TR("Bank"), TR("Biztosítás"), TR("Távközlés"), TR("Oktatás"), TR("Alkohol"),
                                         TR("Üdítő"), TR("Élelmiszer"), TR("Autó"), TR("Kereskedelem"), TR("Ingatlan"), TR("Egészségügy")};
    const QString raw = db_->setting("ad_sectors", "");
    QStringList out = raw.isEmpty() ? defaults : raw.split(QLatin1Char('\n'), Qt::SkipEmptyParts);
    for (QString &s : out) s = s.trimmed();
    for (const AdCampaign &c : camps_) {
        const QString s = c.sector.trimmed();
        if (!s.isEmpty() && out.indexOf(QRegularExpression(QStringLiteral("^%1$").arg(QRegularExpression::escape(s)),
                                                           QRegularExpression::CaseInsensitiveOption)) < 0)
            out << s;
    }
    out.removeAll(QString());
    return out;
}

void AdsPage::refreshSectors()
{
    const QString keep = sector_->currentText();
    const QSignalBlocker b(sector_);
    sector_->clear();
    sector_->addItems(sectorList());
    sector_->setEditText(keep);
}

void AdsPage::editSectors()
{
    bool ok = false;
    const QString txt = QInputDialog::getMultiLineText(this, TR("Ágazatok"), TR("Egy ágazat soronként. Az azonos ágazatú kampányok nem kerülnek ugyanabba a blokkba."),
                                                       sectorList().join(QLatin1Char('\n')), &ok);
    if (!ok) return;
    QStringList l;
    for (const QString &s : txt.split(QLatin1Char('\n'), Qt::SkipEmptyParts))
        if (!s.trimmed().isEmpty()) l << s.trimmed();
    db_->setSetting("ad_sectors", l.isEmpty() ? QStringLiteral("\n") : l.join(QLatin1Char('\n')));
    refreshSectors();
}

void AdsPage::scheduleSave() { saveTimer_->start(); }

void AdsPage::saveCurrent()
{
    if (!cur_.id) return;
    cur_.name = name_->text().trimmed();
    cur_.client = client_->text().trimmed();
    cur_.sector = sector_->currentText().trimmed();
    cur_.startDate = from_->date();
    cur_.endDate = std::max(from_->date(), to_->date());
    cur_.position = pos_->currentIndex();
    const int groupBefore = cur_.groupId;
    cur_.groupId = campGroup_->currentData().toInt();
    cur_.enabled = !pause_->isChecked();
    cur_.grid = grid_->grid();
    cur_.spots.clear();
    for (int i = 0; i < spots_->count(); ++i) cur_.spots << spots_->item(i)->data(Qt::UserRole).toInt();
    cur_.categoryId = formCategory();
    db_->saveAdCampaign(cur_);
    for (AdCampaign &c : camps_)
        if (c.id == cur_.id) {
            const int rot = c.rot;
            c = cur_;
            c.rot = rot;
        }
    // A lista felirata is frissül (név, megrendelő, dátum), a kijelölés marad.
    if (auto *it = list_->currentItem(); it && it->data(Qt::UserRole).toInt() == cur_.id) {
        const QString range = QStringLiteral("%1 – %2").arg(datetext::shortDate(cur_.startDate), datetext::shortDate(cur_.endDate));
        const QStringList lines = it->text().split(QLatin1Char('\n'));
        it->setText(cur_.name + QStringLiteral("\n") + (cur_.client.isEmpty() ? range : QStringLiteral("%1 · %2").arg(cur_.client, range))
                    + (lines.size() > 2 ? QStringLiteral("\n") + lines[2] : QString()));
        it->setIcon(dot(QColor(cur_.color)));
    }
    if (groupBefore != cur_.groupId) {
        keepEditor_ = true;
        fillList();
        keepEditor_ = false;
    }
    updateSummary();
}

void AdsPage::updateSummary()
{
    AdCampaign c = cur_;
    c.grid = grid_->grid();
    c.startDate = from_->date();
    c.endDate = to_->date();
    const QDate today = eter::now().date();
    const bool running = c.startDate <= today && c.endDate >= today;
    state_->setText(!c.enabled ? TR("SZÜNETEL") : running ? TR("FUT") : c.startDate > today ? TR("JÖVŐBELI") : TR("LEJÁRT"));
    state_->setStyleSheet(QStringLiteral("QLabel { border-radius: 3px; padding: 2px 6px; font-size: 11px; font-weight: 600; %1 }")
                              .arg(running && c.enabled ? QStringLiteral("background: #1f3a2a; color: #7be3a1;")
                                                        : QStringLiteral("background: #2e333c; color: #c9ced6;")));
    theme::rawCss(state_);
    const QDateTime d0(today, QTime(0, 0));
    const int airedToday = db_->adPlayedCounts(d0.toSecsSinceEpoch(), d0.addDays(1).toSecsSinceEpoch()).value(c.id);
    const int airedAll = db_->adPlayedCounts(0, std::numeric_limits<qint64>::max()).value(c.id);
    int todayPlan = 0;
    if (c.startDate <= today && c.endDate >= today)
        for (int h = 0; h < 24; ++h) todayPlan += c.at(today.dayOfWeek() - 1, h);
    QString text = TR("Hetente <b>%1</b> adás · a kampány alatt összesen <b>%2</b> · eddig lement <b>%3</b> · ma: <b>%4</b> / %5")
                       .arg(c.weekTotal()).arg(c.totalOrdered()).arg(airedAll).arg(airedToday).arg(todayPlan);
    if (const int cat = formCategory()) {
        const PoolInfo p = poolInfo(cat, std::max(today, c.startDate));
        const qint64 maxMs = groupOf(campGroup_->currentData().toInt()).maxBlockS * 1000LL;
        categoryNote_->setText(p.usable ? TR("Választható: %1 elem a(z) %2 közül · hossz: %3 – %4. Minden adáshoz egy, a legrégebben szóltak közül; az új elem magától sorra kerül.")
                                              .arg(p.usable).arg(p.all).arg(mmss(p.minMs), mmss(p.maxMs))
                                        : QString());
        if (!p.usable)
            text += QStringLiteral("<br><span style=\"color:#ff8f85\">") + TR("A kategóriában nincs választható elem, a kampány nem kerül adásba.") + QStringLiteral("</span>");
        else if (p.maxMs > maxMs)
            text += QStringLiteral("<br><span style=\"color:#ffd58a\">")
                    + TR("Van a blokk leghosszabb idejénél (%1) hosszabb elem: az csak olyan blokkba kerül, amelyben még nincs más.").arg(mmss(maxMs)) + QStringLiteral("</span>");
    } else if (spots_->count() == 0) text += QStringLiteral("<br><span style=\"color:#ff8f85\">") + TR("Még nincs spot: adj hozzá egyet a hangtárból.") + QStringLiteral("</span>");
    if (!formCategory()) {
        QStringList bad;
        for (int i = 0; i < spots_->count(); ++i) {
            const int sid = spots_->item(i)->data(Qt::UserRole).toInt();
            if (!spotProblem(sid, std::max(today, c.startDate)).isEmpty()) bad << db_->item(sid).title.toHtmlEscaped();
        }
        if (!bad.isEmpty())
            text += QStringLiteral("<br><span style=\"color:#ff8f85\">")
                    + (bad.size() == spots_->count() ? TR("Egyik spot hangja sem játszható le, a kampány nem kerül adásba: %1").arg(bad.join(QStringLiteral(", ")))
                                                     : TR("Hiányzó hang, helyette a többi spot szól: %1").arg(bad.join(QStringLiteral(", ")))) + QStringLiteral("</span>");
    }
    // Ahol a rács adást kér, de az órában nincs blokkhely: figyelmeztetés.
    int noPlace = 0;
    const int group = campGroup_->currentData().toInt();
    for (int d = 0; d < 7; ++d) {
        const int from = db_->adPlacesOwn(d + 1) ? d + 1 : 0;
        const auto places = db_->adPlaces(from);
        const auto of = db_->adPlaceGroups(from);
        for (int h = 0; h < 24; ++h) {
            const QVector<int> ms = places.value(h);
            if (c.at(d, h) > 0 && std::none_of(ms.cbegin(), ms.cend(), [&](int m) { return of.value(h * 60 + m) == group; })) noPlace += c.at(d, h);
        }
    }
    if (noPlace)
        text += QStringLiteral("<br><span style=\"color:#ffd58a\">") + (groups_.size() > 1 ? TR("%1 heti adás olyan órára esik, ahol a(z) „%2” csoportnak nincs blokkhelye (Blokkhelyek és teljesülés).").arg(noPlace).arg(groupOf(group).name.toHtmlEscaped())
                                        : TR("%1 heti adás olyan órára esik, ahol nincs blokkhely (Blokkhelyek és teljesülés).").arg(noPlace))
                + QStringLiteral("</span>");
    summary_->setText(text);
}

void AdsPage::addSpots()
{
    if (!cur_.id) return;
    QDialog dlg(this);
    dlg.setWindowTitle(TR("Spot a hangtárból"));
    dlg.resize(560, 520);
    auto *v = new QVBoxLayout(&dlg);
    auto *search = new QLineEdit;
    search->setPlaceholderText(TR("Keresés…"));
    search->setClearButtonEnabled(true);
    v->addWidget(search);
    auto *all = new QCheckBox(TR("Minden típus (nem csak a Reklám kategóriák)"));
    v->addWidget(all);
    auto *list = new QListWidget;
    list->setSelectionMode(QAbstractItemView::ExtendedSelection);
    v->addWidget(list, 1);
    const QVector<Item> items = db_->items();
    auto fill = [&] {
        list->clear();
        const QString q = search->text().trimmed();
        for (const Item &it : items) {
            if (!all->isChecked() && it.kind != QLatin1String("ad")) continue;
            if (!q.isEmpty() && !it.title.contains(q, Qt::CaseInsensitive) && !it.artist.contains(q, Qt::CaseInsensitive)) continue;
            auto *li = new QListWidgetItem(QStringLiteral("%1   %2   (%3)").arg(it.title, mmss(it.durationMs), it.categoryName));
            li->setData(Qt::UserRole, it.id);
            list->addItem(li);
        }
    };
    fill();
    connect(search, &QLineEdit::textChanged, &dlg, fill);
    connect(all, &QCheckBox::toggled, &dlg, fill);
    auto *bb = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    bb->button(QDialogButtonBox::Ok)->setText(TR("Hozzáadás"));
    bb->button(QDialogButtonBox::Cancel)->setText(TR("Mégse"));
    v->addWidget(bb);
    connect(bb, &QDialogButtonBox::accepted, &dlg, &QDialog::accept);
    connect(bb, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);
    connect(list, &QListWidget::itemDoubleClicked, &dlg, &QDialog::accept);
    if (dlg.exec() != QDialog::Accepted) return;
    QSet<int> have;
    for (int i = 0; i < spots_->count(); ++i) have.insert(spots_->item(i)->data(Qt::UserRole).toInt());
    for (QListWidgetItem *li : list->selectedItems()) {
        const int id = li->data(Qt::UserRole).toInt();
        if (have.contains(id)) continue;
        const Item it = db_->item(id);
        auto *n = new QListWidgetItem(QStringLiteral("▶ %1   %2").arg(it.title, mmss(it.durationMs)));
        n->setData(Qt::UserRole, id);
        spots_->addItem(n);
    }
    saveCurrent();
}

void AdsPage::selectCampaignForTest(int index)
{
    if (index >= 0 && index < list_->count()) list_->setCurrentRow(index);
}

// ---- blokkhelyek, beállítások, teljesülés ---------------------------------------------------------------------------

QWidget *AdsPage::buildPlaces()
{
    auto *split = new QSplitter;
    split->setChildrenCollapsible(false);
    auto *left = new QWidget;
    auto *lv = new QVBoxLayout(left);
    lv->setContentsMargins(0, 0, 8, 0);
    lv->addWidget(caption(TR("BLOKKHELYEK (PERC AZ ÓRÁBAN)")));
    lv->addWidget(small(TR("Óránként tetszőleges percekre tehető reklámblokk; ahol nincs blokkhely, ott nincs reklám. A blokk a "
                           "percéhez legközelebbi két elem közé kerül. Kattintás egy percre: törlés; „+”: új blokkhely.")));
    groupBar_ = new QWidget;
    groupBar_->setObjectName("adGroupBar");
    auto *gl = new FlowLayout(groupBar_);
    gl->setContentsMargins(0, 0, 0, 0);
    gl->setSpacing(6);
    lv->addWidget(caption(TR("BLOKKCSOPORTOK")));
    lv->addWidget(groupBar_);
    auto *wr = new QHBoxLayout;
    weekday_ = new QComboBox;
    weekday_->setObjectName("adsWeekday");
    weekday_->addItem(TR("Minden nap"), 0);
    for (int d = 1; d <= 7; ++d) weekday_->addItem(longDay(d), d);
    wr->addWidget(weekday_);
    own_ = new QCheckBox(TR("Saját beállítás erre a napra"));
    own_->setObjectName("adsOwnDay");
    wr->addWidget(own_);
    wr->addStretch(1);
    lv->addLayout(wr);
    auto *scroll = new QScrollArea;
    scroll->setWidgetResizable(true);
    scroll->setFrameShape(QFrame::NoFrame);
    placeRows_ = new QWidget;
    placeLayout_ = new QVBoxLayout(placeRows_);
    placeLayout_->setContentsMargins(0, 0, 0, 0);
    placeLayout_->setSpacing(2);
    scroll->setWidget(placeRows_);
    lv->addWidget(scroll, 1);
    connect(weekday_, &QComboBox::currentIndexChanged, this, &AdsPage::loadPlaces);
    connect(own_, &QCheckBox::toggled, this, [this](bool on) {
        if (loading_) return;
        const int wd = weekday_->currentData().toInt();
        if (on && places_.isEmpty()) places_ = db_->adPlaces(0), placeGroups_ = db_->adPlaceGroups(0);      // a mindennapiból indul
        db_->setAdPlaces(wd, places_, on, placeGroups_);
        loadPlaces();
    });
    split->addWidget(left);

    auto *right = new QWidget;
    auto *rv = new QVBoxLayout(right);
    rv->setContentsMargins(8, 0, 0, 0);
    limitsCaption_ = caption(TR("BLOKKBEÁLLÍTÁSOK"));
    rv->addWidget(limitsCaption_);
    const AdSettings s = AdSettings::load(db_);
    auto *form = new QGridLayout;
    maxLen_ = new QSpinBox;
    maxLen_->setRange(15, 1800);
    maxLen_->setSuffix(TR(" mp"));
    maxLen_->setValue(s.maxBlockS);
    maxN_ = new QSpinBox;
    maxN_->setRange(1, 30);
    maxN_->setValue(s.maxSpots);
    intro_ = new QComboBox;
    outro_ = new QComboBox;
    for (QComboBox *c : {intro_, outro_}) c->addItem(TR("nincs"), 0);
    for (const Item &it : db_->items())
        if (it.kind == QLatin1String("jingle") || it.kind == QLatin1String("ad")) {
            intro_->addItem(it.title, it.id);
            outro_->addItem(it.title, it.id);
        }
    intro_->setCurrentIndex(std::max(0, intro_->findData(s.introItem)));
    outro_->setCurrentIndex(std::max(0, outro_->findData(s.outroItem)));
    const QString labels[4] = {TR("Blokk max. hossza"), TR("Max. spot / blokk"), TR("Blokk-intró"), TR("Blokk-zárás")};
    QWidget *w[4] = {maxLen_, maxN_, intro_, outro_};
    for (int i = 0; i < 4; ++i) {
        auto *l = new QLabel(labels[i]);
        l->setObjectName("small");
        l->setBuddy(w[i]);
        form->addWidget(l, (i / 2) * 2, i % 2);
        form->addWidget(w[i], (i / 2) * 2 + 1, i % 2);
    }
    rv->addLayout(form);
    onePerClient_ = new QCheckBox(TR("Egy megrendelő egy blokkban csak egyszer"));
    onePerClient_->setChecked(s.onePerClient);
    onePerSector_ = new QCheckBox(TR("Egy ágazat egy blokkban csak egyszer"));
    onePerSector_->setChecked(s.onePerSector);
    auto *sectorBtn = new QPushButton(TR("Ágazatok szerkesztése…"));
    connect(sectorBtn, &QPushButton::clicked, this, &AdsPage::editSectors);
    carry_ = new QCheckBox(TR("Ami nem fér el, a következő blokkba kerül (az órán belül)"));
    carry_->setChecked(s.carry);
    hard_ = new QCheckBox(TR("A blokk fix időpont (HARD): pontosan a percére indul"));
    hard_->setChecked(s.hardFixed);
    rv->addWidget(hard_);
    rv->addSpacing(6);
    fillEditor_ = new AdFillEditor(db_, [this] {
        if (loading_) return;
        AdGroup g = groupOf(curGroup_);
        fillEditor_->store(g);
        db_->updateAdGroup(g);
        for (AdGroup &x : groups_)
            if (x.id == g.id) x = g;
        refreshReport();
    });
    fillEditor_->load(db_->adGroup(curGroup_));
    rv->addWidget(fillEditor_);
    rv->addSpacing(6);
    rv->addWidget(caption(TR("MINDEN BLOKKRA")));
    for (QCheckBox *c : {onePerClient_, onePerSector_}) rv->addWidget(c);
    rv->addWidget(sectorBtn, 0, Qt::AlignLeft);
    rv->addWidget(carry_);
    // Késve induló reklám: a határidőn túl az adott időpontban kimarad (a kampányban és a blokkhelyen megmarad).
    auto *delayRow = new QHBoxLayout;
    auto *delayLabel = new QLabel(TR("Késve induló spot legfeljebb"));
    maxDelay_ = new QSpinBox;
    maxDelay_->setObjectName("adMaxDelay");
    maxDelay_->setRange(0, 240);
    maxDelay_->setSuffix(TR(" perc késéssel"));
    maxDelay_->setSpecialValueText(TR("bármennyi késéssel (nincs határ)"));
    maxDelay_->setValue(s.maxDelayMin);
    maxDelay_->setToolTip(TR("Ha egy reklámblokk a tervezett időpontja után ennyi idő alatt sem kerül adásba (például mert az adás "
                             "késik), a spotjai abban az időpontban kimaradnak, és a lista nem telik meg lejárt reklámokkal. A "
                             "kampányból és a blokkhelyről nem törlődnek: a következő betervezéskor (például másnap) újra "
                             "adásba mennek. Az elindult blokk végigmegy. A riportban „Késés miatt kimaradt” állapotot kapnak."));
    delayLabel->setBuddy(maxDelay_);
    delayRow->addWidget(delayLabel);
    delayRow->addWidget(maxDelay_);
    delayRow->addStretch(1);
    rv->addLayout(delayRow);
    auto saveSettings = [this] {
        if (loading_) return;
        AdGroup g = groupOf(curGroup_);
        g.maxBlockS = maxLen_->value();
        g.maxSpots = maxN_->value();
        g.introItem = intro_->currentData().toInt();
        g.outroItem = outro_->currentData().toInt();
        g.hardFixed = hard_->isChecked();
        fillEditor_->store(g);
        db_->updateAdGroup(g);
        for (AdGroup &x : groups_)
            if (x.id == g.id) x = g;
        AdSettings n = AdSettings::load(db_);
        n.onePerClient = onePerClient_->isChecked();
        n.onePerSector = onePerSector_->isChecked();
        n.carry = carry_->isChecked();
        n.maxDelayMin = maxDelay_->value();
        n.save(db_);
    };
    connect(maxDelay_, &QSpinBox::valueChanged, this, saveSettings);
    connect(maxLen_, &QSpinBox::valueChanged, this, saveSettings);
    connect(maxN_, &QSpinBox::valueChanged, this, saveSettings);
    connect(intro_, &QComboBox::currentIndexChanged, this, saveSettings);
    connect(outro_, &QComboBox::currentIndexChanged, this, saveSettings);
    for (QCheckBox *c : {onePerClient_, onePerSector_, carry_, hard_}) connect(c, &QCheckBox::toggled, this, saveSettings);

    auto *dh = new QHBoxLayout;
    dh->addWidget(caption(TR("TELJESÜLÉS")), 1);
    auto *prev = new QToolButton;
    Access::free(prev);
    prev->setText(QStringLiteral("◀"));
    prev->setAccessibleName(TR("Előző nap"));
    day_ = new QDateEdit(eter::now().date());
    Access::free(day_);
    day_->setCalendarPopup(true);
    day_->setDisplayFormat(QStringLiteral("yyyy-MM-dd, dddd"));
    auto *next = new QToolButton;
    Access::free(next);
    next->setText(QStringLiteral("▶"));
    next->setAccessibleName(TR("Következő nap"));
    auto *todayBtn = new QPushButton(TR("Ma"));
    Access::free(todayBtn);
    dh->addWidget(prev);
    dh->addWidget(day_);
    dh->addWidget(next);
    dh->addWidget(todayBtn);
    rv->addSpacing(8);
    rv->addLayout(dh);
    connect(prev, &QToolButton::clicked, this, [this] { day_->setDate(day_->date().addDays(-1)); });
    connect(next, &QToolButton::clicked, this, [this] { day_->setDate(day_->date().addDays(1)); });
    connect(todayBtn, &QPushButton::clicked, this, [this] { day_->setDate(eter::now().date()); });
    connect(day_, &QDateEdit::dateChanged, this, &AdsPage::refreshReport);
    report_ = new QTableWidget(0, 5);
    report_->setObjectName("adsReport");
    report_->setHorizontalHeaderLabels({TR("Kampány"), TR("Napi terv"), TR("Lement"), TR("Összesen"), TR("Állapot")});
    report_->verticalHeader()->hide();
    report_->setEditTriggers(QAbstractItemView::NoEditTriggers);
    report_->setSelectionMode(QAbstractItemView::NoSelection);
    report_->horizontalHeader()->setSectionResizeMode(0, QHeaderView::Stretch);
    report_->setShowGrid(false);
    report_->setMinimumHeight(150);
    rv->addWidget(report_, 2);
    rv->addWidget(caption(TR("A NAP REKLÁMBLOKKJAI (A PLAYLISTBEN)")));
    blockSummary_ = new QLabel;
    blockSummary_->setObjectName("adsBlockSummary");
    rv->addWidget(blockSummary_);
    blocks_ = new QTableWidget(0, 5);
    blocks_->setObjectName("adsBlocks");
    blocks_->setHorizontalHeaderLabels({TR("Óra"), TR("Blokk"), TR("Spot"), TR("Hossz"), TR("Állapot")});
    blocks_->verticalHeader()->hide();
    blocks_->setEditTriggers(QAbstractItemView::NoEditTriggers);
    blocks_->setSelectionMode(QAbstractItemView::NoSelection);
    blocks_->horizontalHeader()->setSectionResizeMode(1, QHeaderView::Stretch);
    blocks_->setShowGrid(false);
    blocks_->setMinimumHeight(150);
    rv->addWidget(blocks_, 2);
    blocks_->setToolTip(TR("Kattintásra a playlist a blokkhoz ugrik."));
    connect(blocks_, &QTableWidget::cellClicked, this, [this](int row, int) {
        if (auto *it = blocks_->item(row, 0); it && it->data(Qt::UserRole).toInt()) emit blockActivated(it->data(Qt::UserRole).toInt());
    });
    auto *exp = new QPushButton(TR("Riportok…"));
    Access::free(exp);
    exp->setObjectName("adsReports");
    exp->setToolTip(TR("Ütemezett riport (mely órákra van betervezve egy kampány) és adásigazolás (az adásba ment spotok) egy választott időszakra vagy a kampány idejére, CSV-be menthetően."));
    connect(exp, &QPushButton::clicked, this, &AdsPage::openReports);
    rv->addWidget(exp, 0, Qt::AlignLeft);
    split->addWidget(right);
    split->setStretchFactor(1, 1);
    split->setSizes({520, 680});
    split->setMinimumHeight(1160);
    return split;
}

void AdsPage::loadPlaces()
{
    loading_ = true;
    const int wd = weekday_->currentData().toInt();
    own_->setVisible(wd > 0);
    const bool own = db_->adPlacesOwn(wd);
    const bool same = own_->isChecked() == own && shownDay_ == wd && places_ == db_->adPlaces(own ? wd : 0) && placeGroups_ == db_->adPlaceGroups(own ? wd : 0);
    own_->setChecked(own);
    loading_ = false;
    if (same) return;
    shownDay_ = wd;
    places_ = db_->adPlaces(own ? wd : 0);
    placeGroups_ = db_->adPlaceGroups(own ? wd : 0);
    rebuildPlaceRows();
}

void AdsPage::savePlaces()
{
    for (auto it = placeGroups_.begin(); it != placeGroups_.end();)      // a törölt helyek csoportja ne maradjon meg
        if (places_.value(it.key() / 60).contains(it.key() % 60)) ++it;
        else it = placeGroups_.erase(it);
    const int wd = weekday_->currentData().toInt();
    if (wd > 0 && !own_->isChecked()) {
        // A mindennapit szerkeszti: ehhez a naphoz nincs saját beállítás.
        db_->setAdPlaces(0, places_, true, placeGroups_);
    } else {
        db_->setAdPlaces(wd, places_, true, placeGroups_);
    }
    rebuildPlaceRows();
    if (cur_.id) updateSummary();
}

void AdsPage::rebuildPlaceRows()
{
    while (QLayoutItem *it = placeLayout_->takeAt(0)) {
        if (it->widget()) it->widget()->hide(), it->widget()->deleteLater();
        delete it;
    }
    const int wd = weekday_->currentData().toInt();
    const bool readOnlyHint = wd > 0 && !own_->isChecked();
    if (readOnlyHint)
        placeLayout_->addWidget(small(TR("Ez a nap a „Minden nap” blokkhelyeit használja; a változtatás azokat módosítja. Saját "
                                         "beállításhoz kapcsold be a fenti jelölőt.")));
    for (int h = 0; h < 24; ++h) {
        auto *row = new QWidget;
        row->setFixedHeight(30);
        auto *hl = new QHBoxLayout(row);
        hl->setContentsMargins(0, 0, 0, 0);
        hl->setSpacing(4);
        auto *lab = new QLabel(QStringLiteral("%1:00").arg(h, 2, 10, QLatin1Char('0')));
        lab->setFixedWidth(46);
        lab->setStyleSheet(QStringLiteral("QLabel { font-weight: 600; color: #c9ced6; }"));
        theme::rawCss(lab);
        hl->addWidget(lab);
        QVector<int> ms = places_.value(h);
        std::sort(ms.begin(), ms.end());
        for (int m : ms) {
            auto *b = new QToolButton;
            b->setText(QStringLiteral(":%1").arg(m, 2, 10, QLatin1Char('0')));
            b->setObjectName("adPlaceChip");
            b->setToolTip(TR("%1:%2 blokkhely törlése").arg(h).arg(m, 2, 10, QLatin1Char('0')));
            b->setAccessibleName(b->toolTip());
            const int gid = placeGroups_.value(h * 60 + m);
            if (groups_.size() > 1) {
                b->setToolTip(TR("%1 · kattintás: törlés · jobb gomb: áthelyezés másik csoportba").arg(groupOf(gid).name));
                b->setContextMenuPolicy(Qt::CustomContextMenu);
                connect(b, &QToolButton::customContextMenuRequested, this, [this, b, h, m, gid](const QPoint &p) {
                    auto *menu = new QMenu(this);
                    menu->setAttribute(Qt::WA_DeleteOnClose);
                    for (const AdGroup &g : std::as_const(groups_))
                        if (g.id != gid) menu->addAction(dot(QColor(g.color)), TR("Áthelyezés: %1").arg(g.name), this, [this, h, m, id = g.id] { movePlace(h, m, id); });
                    menu->popup(b->mapToGlobal(p));
                });
            }
            b->setStyleSheet(chipStyle(QColor(groupOf(gid).color)));
            theme::rawCss(b);
            connect(b, &QToolButton::clicked, this, [this, h, m] {
                places_[h].removeAll(m);
                if (places_[h].isEmpty()) places_.remove(h);
                savePlaces();
            });
            hl->addWidget(b);
        }
        auto *plus = new QToolButton;
        plus->setText(QStringLiteral("+"));
        plus->setObjectName("adPlaceAdd");
        plus->setToolTip(TR("Új blokkhely %1 órakor").arg(h));
        plus->setAccessibleName(plus->toolTip());
        plus->setStyleSheet(QStringLiteral("QToolButton { background: transparent; border: 1px dashed #4a5160; color: #9aa3af; border-radius: 3px; padding: 2px 8px; }"));
        theme::rawCss(plus);
        connect(plus, &QToolButton::clicked, this, [this, h] {
            bool ok = false;
            const int m = QInputDialog::getInt(this, TR("Új blokkhely"), TR("Perc %1 órakor (0–59):").arg(h), 30, 0, 59, 5, &ok);
            if (!ok) return;
            if (places_.value(h).contains(m)) {
                if (placeGroups_.value(h * 60 + m) != curGroup_)
                    QMessageBox::information(this, TR("Új blokkhely"), TR("Ez a perc már a(z) „%1” csoporté. Egy percen csak egy blokk lehet.").arg(groupOf(placeGroups_.value(h * 60 + m)).name));
                return;
            }
            places_[h] << m;
            if (curGroup_) placeGroups_.insert(h * 60 + m, curGroup_);
            savePlaces();
        });
        hl->addWidget(plus);
        hl->addStretch(1);
        auto *more = new QToolButton;
        more->setText(QStringLiteral("⋯"));
        more->setToolTip(TR("Másolás más órákra"));
        more->setAccessibleName(more->toolTip());
        more->setAutoRaise(true);
        more->setPopupMode(QToolButton::InstantPopup);
        auto *menu = new QMenu(more);
        menu->addAction(TR("Másolás minden órára"), this, [this, h] {
            const QVector<int> src = places_.value(h);
            const QHash<int, int> from = placeGroups_;
            auto copyHour = [&](int k) {
                for (int m : places_.value(k)) placeGroups_.remove(k * 60 + m);
                if (src.isEmpty()) places_.remove(k);
                else places_[k] = src;
                for (int m : src)
                    if (const int g = from.value(h * 60 + m)) placeGroups_.insert(k * 60 + m, g);
            };
            for (int k = 0; k < 24; ++k) copyHour(k);
            savePlaces();
        });
        menu->addAction(TR("Másolás a nappali órákra (6–21)"), this, [this, h] {
            const QVector<int> src = places_.value(h);
            const QHash<int, int> from = placeGroups_;
            auto copyHour = [&](int k) {
                for (int m : places_.value(k)) placeGroups_.remove(k * 60 + m);
                if (src.isEmpty()) places_.remove(k);
                else places_[k] = src;
                for (int m : src)
                    if (const int g = from.value(h * 60 + m)) placeGroups_.insert(k * 60 + m, g);
            };
            for (int k = 6; k <= 21; ++k) copyHour(k);
            savePlaces();
        });
        menu->addAction(TR("Ennek az órának a törlése"), this, [this, h] {
            places_.remove(h);
            savePlaces();
        });
        more->setMenu(menu);
        hl->addWidget(more);
        placeLayout_->addWidget(row);
    }
    placeLayout_->addStretch(1);
}

void AdsPage::refreshReport()
{
    if (!report_) return;
    const QDate day = day_->date();
    const QDateTime d0(day, QTime(0, 0));
    const QHash<int, int> airedDay = db_->adPlayedCounts(d0.toSecsSinceEpoch(), d0.addDays(1).toSecsSinceEpoch());
    const QHash<int, int> airedAll = db_->adPlayedCounts(0, std::numeric_limits<qint64>::max());
    const QHash<int, int> airedTo = db_->adPlayedCounts(0, d0.addDays(1).toSecsSinceEpoch());
    camps_ = db_->adCampaigns();
    report_->setRowCount(0);
    for (const AdCampaign &c : std::as_const(camps_)) {
        if (day < c.startDate.addDays(-7) || day > c.endDate.addDays(7)) continue;
        int plan = 0;
        if (c.activeOn(day))
            for (int h = 0; h < 24; ++h) plan += c.at(day.dayOfWeek() - 1, h);
        // Ami a kampány elejétől a nap végéig várható, és ami addig lement: a lemaradás.
        int expected = 0;
        for (QDate d = c.startDate; d.isValid() && d <= std::min(day, c.endDate); d = d.addDays(1))
            for (int h = 0; h < 24; ++h) expected += c.at(d.dayOfWeek() - 1, h);
        const int behind = expected - airedTo.value(c.id);
        QString state;
        QColor sc("#7be3a1");
        if (!c.enabled) { state = TR("szünetel"); sc = QColor("#9aa3af"); }
        else if (day < c.startDate) { state = TR("%1-tól").arg(datetext::shortDate(c.startDate)); sc = QColor("#9aa3af"); }
        else if (day > c.endDate) { state = TR("lejárt"); sc = QColor("#9aa3af"); }
        else if (day == eter::now().date() && airedDay.value(c.id) >= plan && plan > 0) state = TR("mai kész");
        else if (day <= eter::now().date() && behind > plan) { state = TR("−%1 lemaradás").arg(behind - plan); sc = QColor("#ff8f85"); }
        else state = TR("tervben");
        const int r = report_->rowCount();
        report_->insertRow(r);
        auto *n = new QTableWidgetItem(dot(QColor(c.color)), (c.client.isEmpty() ? c.name : QStringLiteral("%1 · %2").arg(c.name, c.client))
                                                                 + (groups_.size() > 1 ? QStringLiteral("  (%1)").arg(groupOf(c.groupId).name) : QString()));
        report_->setItem(r, 0, n);
        const QString cells[4] = {QString::number(plan), QString::number(airedDay.value(c.id)),
                                  QStringLiteral("%1 / %2").arg(airedAll.value(c.id)).arg(c.totalOrdered()), state};
        for (int k = 0; k < 4; ++k) {
            auto *it = new QTableWidgetItem(cells[k]);
            it->setTextAlignment(Qt::AlignRight | Qt::AlignVCenter);
            if (k == 3) it->setForeground(theme::c(sc));
            report_->setItem(r, k + 1, it);
        }
    }
    blocks_->setRowCount(0);
    const QVector<AdGroup> limits = db_->adGroups();
    int under = 0, over = 0;
    for (const Database::AdBlockInfo &b : db_->adBlocksOn(day)) {
        const int r = blocks_->rowCount();
        blocks_->insertRow(r);
        const AdGroup *g = &limits.first();
        for (const AdGroup &x : limits)
            if (x.id == b.group) g = &x;
        qint64 diff = 0;
        const int state = g->check(b.lengthMs, &diff);
        under += state < 0;
        over += state > 0;
        const QString status = state < 0 ? TR("alultöltött −%1").arg(mmss(diff)) : state > 0 ? TR("túltöltött +%1").arg(mmss(diff)) : TR("rendben");
        const QString cells[5] = {eter::slotName(day, b.hour), b.name, QString::number(b.spots), mmss(b.lengthMs), status};
        for (int k = 0; k < 5; ++k) blocks_->setItem(r, k, new QTableWidgetItem(cells[k]));
        blocks_->item(r, 4)->setBackground(QColor(QLatin1String(state < 0 ? "#4a3a12" : state > 0 ? "#3d1a14" : "#173826")));
        blocks_->item(r, 0)->setData(Qt::UserRole, b.blockId);
        blocks_->item(r, 4)->setForeground(QColor(QLatin1String(state < 0 ? "#ffd98a" : state > 0 ? "#ffb3a5" : "#9ff0c0")));
    }
    blockSummary_->setText(blocks_->rowCount() ? TR("%1 blokk · %2 alultöltött · %3 túltöltött").arg(blocks_->rowCount()).arg(under).arg(over) : QString());
    if (blocks_->rowCount() == 0) {
        blocks_->insertRow(0);
        auto *it = new QTableWidgetItem(TR("Erre a napra még nincs reklámblokk a playlistben (a generáláskor készülnek)."));
        blocks_->setItem(0, 1, it);
    }
}

void AdsPage::openReports()
{
    AdReportDialog dlg(db_, day_->date(), this);
    connect(&dlg, &AdReportDialog::message, this, &AdsPage::message);
    dlg.exec();
}
