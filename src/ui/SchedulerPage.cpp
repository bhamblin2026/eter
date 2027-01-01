#include "ui/Access.h"
#include "core/StationTime.h"
#include "i18n.h"
#include "Widgets.h"
#include "SchedulerPage.h"

#include <QMessageBox>
#include "Library.h"
#include "core/ArtistSplit.h"
#include "ArtistGroupsDialog.h"
#include "SchedulerWeights.h"
#include "Theme.h"

#include <QApplication>
#include <QButtonGroup>
#include <QCheckBox>
#include <QDateEdit>
#include <QDoubleSpinBox>
#include <QDialog>
#include <QScreen>
#include <QDialogButtonBox>
#include <QInputDialog>
#include <functional>
#include <QDropEvent>
#include <QMimeData>
#include <QTimer>
#include <algorithm>
#include <QComboBox>
#include <QFormLayout>
#include <QGridLayout>
#include <QFrame>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QMenu>
#include <QShortcut>
#include <QPushButton>
#include <QSpinBox>
#include <QToolButton>
#include "sched/Scheduler.h"
#include "sched/ExternalPlaylist.h"
#include <QSettings>
#include <QSplitter>
#include <QScrollArea>
#include <QTableView>
#include <QTableWidget>
#include <QTimeEdit>
#include <QVBoxLayout>

static const char *kDays[] = {"Hétfő", "Kedd", "Szerda", "Csütörtök", "Péntek", "Szombat", "Vasárnap"};

static QFrame *panel()
{
    auto *f = new QFrame;
    f->setObjectName("panel");
    return f;
}

static QLabel *caption(const QString &text)
{
    auto *l = new QLabel(text);
    l->setObjectName("caption");
    return l;
}

static QWidget *segmentBox(QButtonGroup *g, const QStringList &labels)
{
    auto *w = new QWidget;
    w->setObjectName("segment");
    w->setAttribute(Qt::WA_StyledBackground);
    auto *l = new QHBoxLayout(w);
    l->setContentsMargins(2, 2, 2, 2);
    l->setSpacing(2);
    for (int i = 0; i < labels.size(); ++i) {
        auto *b = new QToolButton;
        Access::free(b);
        b->setText(labels[i]);
        b->setCheckable(true);
        b->setFocusPolicy(Qt::TabFocus);
        g->addButton(b, i);
        l->addWidget(b);
    }
    g->setExclusive(true);
    w->setSizePolicy(QSizePolicy::Maximum, QSizePolicy::Fixed);
    return w;
}

static const char *kTransIn[] = {"auto", "after", "outro", "cut"};
static const char *kTransOut[] = {"auto", "after", "intro"};

// Az óraséma táblázatának „Átmenet” oszlopa: rövid leírás (üres = automatikus).
static QString transSummary(const ClockTrans &t)
{
    QStringList parts;
    if (t.in == QLatin1String("after")) parts << TR("be: egymás után");
    else if (t.in == QLatin1String("outro")) parts << TR("be: az előző végére");
    else if (t.in == QLatin1String("cut")) parts << TR("be: kiúsztatja az előzőt");
    if (t.out == QLatin1String("after")) parts << TR("ki: egymás után");
    else if (t.out == QLatin1String("intro"))
        parts << TR("ki: intróra · %1 dB").arg(QString::number(t.duckDb, 'f', 0).replace(QLatin1Char('-'), QChar(0x2212)));
    return parts.join(QStringLiteral(" · "));
}

// A séma színéből sötét cellaháttér, hogy a világos szöveg olvasható maradjon rajta.
static QColor cellColor(const QString &hex)
{
    const QColor c(hex.isEmpty() ? QStringLiteral("#3a4150") : hex);
    const QColor base = theme::c("#1b1e24");
    auto mix = [](int a, int b) { return (a * 38 + b * 62) / 100; };
    return QColor(mix(c.red(), base.red()), mix(c.green(), base.green()), mix(c.blue(), base.blue()));
}


// A tördelődő sorok csoportjai (felirat + mező): ha egyik eleme sem látszik, a csoport sem foglal helyet.
static constexpr int kPickHookItem = 1 << 30;      // a hook-ajánló forrásánál: „Konkrét elem…”
static void syncSlotGroups(std::initializer_list<QWidget *> members)
{
    for (QWidget *m : members) {
        QWidget *g = m ? m->parentWidget() : nullptr;
        if (!g) continue;
        bool any = false;
        for (QWidget *c : g->findChildren<QWidget *>(Qt::FindDirectChildrenOnly)) any = any || !c->isHidden();
        g->setVisible(any);
    }
}

SchedulerPage::SchedulerPage(Database *db, Scheduler *scheduler, QWidget *parent)
    : QWidget(parent), db_(db), scheduler_(scheduler)
{
    auto *root = new QHBoxLayout(this);
    root->setContentsMargins(0, 0, 0, 0);
    auto *split = new QSplitter(Qt::Horizontal);
    split->setHandleWidth(8);
    split->setChildrenCollapsible(false);
    split->addWidget(buildGridPanel());
    split->addWidget(buildClockPanel());
    split->setStretchFactor(0, 12);
    split->setStretchFactor(1, 10);
    split->setSizes({760, 660});
    root->addWidget(split);

    connect(db_, &Database::clocksChanged, this, [this] {
        reloadClocks(currentClockId());
        reloadGrid();
    });
    connect(db_, &Database::categoriesChanged, this, [this] { reloadSlots(slots_.value(currentSlotRow()).id); });
    connect(db_, &Database::itemsChanged, this, [this] { avgReady_ = false; });
    connect(db_, &Database::weekGridsChanged, this, [this] {
        if (gridSel_) reloadGridList();
    });
    editGrid_ = db_->gridFor(eter::now().date());
    reloadGridList();
    reloadClocks();
    reloadGrid();
}

// ------------------------------------------------------------ heti rács

QWidget *SchedulerPage::buildGridPanel()
{
    auto *p = panel();
    auto *v = new QVBoxLayout(p);
    v->setContentsMargins(1, 1, 1, 1);
    v->setSpacing(0);

    auto *head = new QFrame;
    head->setObjectName("panelHeader");
    auto *h = new QHBoxLayout(head);
    h->setContentsMargins(10, 8, 10, 8);
    h->setSpacing(6);
    auto *title = new QLabel(TR("Heti rács"));
    title->setObjectName("panelTitle");
    auto *hint = new QLabel(TR("Jelölj ki órákat, majd rendelj hozzájuk sémát"));
    hint->setObjectName("small");
    assign_ = new QPushButton(TR("Séma hozzárendelése"));
    assign_->setMenu(new QMenu(assign_));
    auto *clear = new QPushButton(TR("Kiürítés"));
    clear->setToolTip(TR("A kijelölt órákból kiveszi a sémát"));
    h->addWidget(title);
    h->addSpacing(8);
    h->addWidget(hint);
    h->addStretch(1);
    h->addWidget(assign_);
    h->addWidget(clear);
    v->addWidget(head);

    // Heti rácsok (előbeállítások): kézzel választott aktív rács, és időszakok, amikor egy másik érvényes.
    auto *gridBar = new QFrame;
    gridBar->setObjectName("panelFooter");
    auto *gb = new QHBoxLayout(gridBar);
    gb->setContentsMargins(10, 6, 10, 6);
    gb->setSpacing(6);
    auto *gridLabel = new QLabel(TR("Rács"));
    gridSel_ = new QComboBox;
    Access::free(gridSel_);
    gridSel_->setObjectName("weekGridSelect");
    gridSel_->setMinimumWidth(100);                 // hosszabb feliratú nyelveknél a gombok elől húzódik össze, nem alájuk csúszik
    gridSel_->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    gridSel_->setSizeAdjustPolicy(QComboBox::AdjustToContents);
    gridLabel->setBuddy(gridSel_);
    auto *gridNew = new QToolButton;
    gridNew->setText(TR("Új"));
    gridNew->setToolTip(TR("Új, üres heti rács"));
    auto *gridCopy = new QToolButton;
    gridCopy->setText(TR("Másolat"));
    gridCopy->setToolTip(TR("Új heti rács ennek a másolataként"));
    auto *gridRename = new QToolButton;
    gridRename->setText(TR("Átnevezés"));
    gridDelete_ = new QPushButton(TR("Törlés"));
    gridDelete_->setProperty("danger", true);
    gridActive_ = new QPushButton(TR("Legyen ez az aktív"));
    gridActive_->setToolTip(TR("Kézi váltás: ez a rács érvényes, amikor egyik időszak sem tart"));
    auto *periods = new QPushButton(TR("Időszakok…"));
    periods->setObjectName("weekGridPeriods");
    periods->setToolTip(TR("Automatikus váltás: dátumtól dátumig (akár minden évben) egy másik rács érvényes"));
    gridState_ = new QLabel;
    gridState_->setObjectName("small");
    gb->addWidget(gridLabel);
    gb->addWidget(gridSel_);
    gb->addWidget(gridNew);
    gb->addWidget(gridCopy);
    gb->addWidget(gridRename);
    gb->addWidget(gridDelete_);
    gb->addStretch(1);
    gb->addWidget(gridState_);
    gb->addWidget(gridActive_);
    gb->addWidget(periods);
    v->addWidget(gridBar);
    connect(gridSel_, &QComboBox::activated, this, [this] {
        editGrid_ = gridSel_->currentData().toInt();
        reloadGridList();
        reloadGrid();
    });
    auto askName = [this](const QString &title, const QString &def) {
        bool ok = false;
        const QString name = QInputDialog::getText(this, title, TR("A rács neve:"), QLineEdit::Normal, def, &ok).trimmed();
        return ok ? (name.isEmpty() ? QStringLiteral(" ") : name) : QString();
    };
    connect(gridNew, &QToolButton::clicked, this, [this, askName] {
        const QString name = askName(TR("Új heti rács"), QString());
        if (name.isEmpty()) return;
        editGrid_ = db_->addWeekGrid(name.trimmed());
        reloadGridList();
        reloadGrid();
    });
    connect(gridCopy, &QToolButton::clicked, this, [this, askName] {
        const QString name = askName(TR("Rács másolása"), TR("%1 (másolat)").arg(gridSel_->currentData(Qt::UserRole + 1).toString()));
        if (name.isEmpty()) return;
        editGrid_ = db_->addWeekGrid(name.trimmed(), editGrid_);
        reloadGridList();
        reloadGrid();
    });
    connect(gridRename, &QToolButton::clicked, this, [this, askName] {
        const QString name = askName(TR("Rács átnevezése"), gridSel_->currentData(Qt::UserRole + 1).toString());
        if (name.isEmpty()) return;
        db_->renameWeekGrid(editGrid_, name.trimmed());
        reloadGridList();
    });
    connect(gridDelete_, &QPushButton::clicked, this, [this] {
        if (QMessageBox::question(this, TR("Rács törlése"),
                                  TR("Törlöd a(z) „%1” heti rácsot és az időszakait?").arg(gridSel_->currentData(Qt::UserRole + 1).toString()))
            != QMessageBox::Yes)
            return;
        if (db_->deleteWeekGrid(editGrid_)) editGrid_ = db_->activeWeekGrid();
        reloadGridList();
        reloadGrid();
    });
    connect(gridActive_, &QPushButton::clicked, this, [this] {
        db_->setActiveWeekGrid(editGrid_);
        reloadGridList();
        emit message(TR("Aktív heti rács: %1. A már elkészült playlistekhez generálj újra.").arg(gridSel_->currentData(Qt::UserRole + 1).toString()));
    });
    connect(periods, &QPushButton::clicked, this, &SchedulerPage::editPeriods);

    grid_ = new QTableWidget(24, 7);
    QStringList days, hours;
    for (const char *d : kDays) days << i18n::text(d);
    for (int i = 0; i < 24; ++i) hours << QStringLiteral("%1:00").arg(i, 2, 10, QLatin1Char('0'));
    grid_->setHorizontalHeaderLabels(days);
    grid_->setVerticalHeaderLabels(hours);
    grid_->horizontalHeader()->setSectionResizeMode(QHeaderView::Stretch);
    grid_->horizontalHeader()->setDefaultAlignment(Qt::AlignCenter);
    grid_->horizontalHeader()->setHighlightSections(false);
    grid_->verticalHeader()->setDefaultSectionSize(22);
    grid_->verticalHeader()->setMinimumSectionSize(18);
    grid_->verticalHeader()->setSectionResizeMode(QHeaderView::Stretch);
    grid_->verticalHeader()->setHighlightSections(false);
    grid_->verticalHeader()->setDefaultAlignment(Qt::AlignRight | Qt::AlignVCenter);
    grid_->setEditTriggers(QAbstractItemView::NoEditTriggers);
    grid_->setSelectionMode(QAbstractItemView::ExtendedSelection);
    grid_->setFrameShape(QFrame::NoFrame);
    grid_->setObjectName("weekGrid");
    grid_->setContextMenuPolicy(Qt::CustomContextMenu);
    v->addWidget(grid_, 1);

    auto *foot = new QFrame;
    foot->setObjectName("panelFooter");
    auto *f = new QHBoxLayout(foot);
    f->setContentsMargins(10, 7, 10, 7);
    f->setSpacing(10);
    genInfo_ = new QLabel(TR("A sémák és a rács módosítása a már elkészült playlisteket nem írja át; ahhoz generálj újra."));
    genInfo_->setObjectName("small");
    genInfo_->setWordWrap(true);
    auto *gen = new QPushButton(TR("Playlistek generálása"));
    gen->setProperty("accent", true);
    gen->setToolTip(TR("Megadhatod, mely napok mely óráira készüljön (újra) playlist. "
                       "A kézzel betett és az éppen szóló elemek megmaradnak."));
    f->addWidget(genInfo_, 1);
    f->addWidget(gen);
    v->addWidget(foot);

    connect(gen, &QPushButton::clicked, this, &SchedulerPage::generateDialog);
    connect(clear, &QPushButton::clicked, this, [this] { assignSelection(0); });
    connect(grid_, &QTableWidget::cellClicked, this, [this](int row, int col) {
        // Egy cellára kattintva a hozzá tartozó séma jelenik meg a szerkesztőben.
        const int id = db_->weekGrid(editGrid_).value(col * 100 + row, 0);
        if (id && id != currentClockId() && id != ExternalPlaylists::clockId(db_)) reloadClocks(id);
    });
    connect(grid_, &QTableWidget::customContextMenuRequested, this, [this](const QPoint &pos) {
        QMenu menu(this);
        fillAssignMenu(&menu);
        menu.exec(grid_->viewport()->mapToGlobal(pos));
    });
    return p;
}

void SchedulerPage::reloadGridList()
{
    const QVector<WeekGrid> grids = db_->weekGrids();
    const int active = db_->activeWeekGrid();
    const int today = db_->gridFor(eter::now().date());
    bool found = false;
    for (const WeekGrid &g : grids) found = found || g.id == editGrid_;
    if (!found) editGrid_ = today;
    QSignalBlocker block(gridSel_);
    gridSel_->clear();
    QString todayName;
    for (const WeekGrid &g : grids) {
        const QString name = Database::gridDisplayName(g);
        QStringList marks;
        if (g.id == active) marks << TR("aktív");
        if (g.id == today) marks << TR("ma érvényes");
        gridSel_->addItem(marks.isEmpty() ? name : QStringLiteral("%1  ·  %2").arg(name, marks.join(QStringLiteral(", "))), g.id);
        gridSel_->setItemData(gridSel_->count() - 1, name, Qt::UserRole + 1);
        if (g.id == today) todayName = name;
    }
    gridSel_->setCurrentIndex(std::max(0, gridSel_->findData(editGrid_)));
    gridDelete_->setEnabled(grids.size() > 1);
    gridActive_->setEnabled(editGrid_ != active);
    gridState_->setText(today == active ? QString() : TR("Most időszak szerint: %1").arg(todayName));
}

void SchedulerPage::editPeriods()
{
    QDialog dlg(this);
    dlg.setWindowTitle(TR("Heti rácsok időszakai"));
    dlg.resize(720, 380);
    auto *v = new QVBoxLayout(&dlg);
    auto *about = new QLabel(TR("Az időszak alatt a megadott rács érvényes; ha egyik időszak sem tart, az aktív rács. Ha két "
                                "időszak fedi egymást, a lista lejjebb lévő tagja számít. „Minden évben”: csak a hónap és a "
                                "nap számít, és átnyúlhat az év végén (például dec. 20 – jan. 6)."));
    about->setWordWrap(true);
    about->setObjectName("small");
    v->addWidget(about);
    auto *table = new QTableWidget(0, 4);
    table->setObjectName("weekGridPeriodTable");
    table->setHorizontalHeaderLabels({TR("Rács"), TR("Kezdete"), TR("Vége"), TR("Minden évben")});
    table->verticalHeader()->hide();
    table->setSelectionBehavior(QAbstractItemView::SelectRows);
    table->setSelectionMode(QAbstractItemView::SingleSelection);
    table->horizontalHeader()->setSectionResizeMode(0, QHeaderView::Stretch);
    table->setColumnWidth(1, 160);
    table->setColumnWidth(2, 160);
    table->setColumnWidth(3, 110);
    table->verticalHeader()->setDefaultSectionSize(34);
    makeColumnsResizable(table, QStringLiteral("weekGridPeriods"));
    v->addWidget(table, 1);
    auto *row = new QHBoxLayout;
    auto *add = new QPushButton(TR("+ Időszak"));
    auto *del = new QPushButton(TR("Törlés"));
    auto *close = new QPushButton(TR("Bezárás"));
    close->setProperty("accent", true);
    row->addWidget(add);
    row->addWidget(del);
    row->addStretch(1);
    row->addWidget(close);
    v->addLayout(row);
    connect(close, &QPushButton::clicked, &dlg, &QDialog::accept);

    std::function<void()> fill;
    fill = [this, table, &fill] {
        table->setRowCount(0);
        const QVector<WeekGrid> grids = db_->weekGrids();
        for (const WeekGridPeriod &p : db_->weekGridPeriods()) {
            const int r = table->rowCount();
            table->insertRow(r);
            auto *g = new QComboBox;
            for (const WeekGrid &w : grids) g->addItem(Database::gridDisplayName(w), w.id);
            g->setCurrentIndex(std::max(0, g->findData(p.gridId)));
            auto *from = new QDateEdit(p.from);
            auto *to = new QDateEdit(p.to);
            for (QDateEdit *e : {from, to}) {
                e->setCalendarPopup(true);
                e->setDisplayFormat(p.yearly ? QStringLiteral("MM.dd.") : QStringLiteral("yyyy.MM.dd."));
            }
            auto *yearly = new QCheckBox;
            yearly->setChecked(p.yearly);
            auto *yw = new QWidget;
            auto *yl = new QHBoxLayout(yw);
            yl->setContentsMargins(8, 0, 0, 0);
            yl->addWidget(yearly);
            table->setCellWidget(r, 0, g);
            table->setCellWidget(r, 1, from);
            table->setCellWidget(r, 2, to);
            table->setCellWidget(r, 3, yw);
            auto *idItem = new QTableWidgetItem;
            idItem->setData(Qt::UserRole, p.id);
            table->setItem(r, 0, idItem);
            const int id = p.id;
            auto save = [this, id, g, from, to, yearly] {
                WeekGridPeriod np;
                np.id = id;
                np.gridId = g->currentData().toInt();
                np.from = from->date();
                np.to = to->date();
                np.yearly = yearly->isChecked();
                db_->updateWeekGridPeriod(np);
            };
            connect(g, &QComboBox::activated, table, save);
            connect(from, &QDateEdit::dateChanged, table, save);
            connect(to, &QDateEdit::dateChanged, table, save);
            connect(yearly, &QCheckBox::toggled, table, [save, from, to](bool on) {
                for (QDateEdit *e : {from, to}) e->setDisplayFormat(on ? QStringLiteral("MM.dd.") : QStringLiteral("yyyy.MM.dd."));
                save();
            });
        }
    };
    fill();
    connect(add, &QPushButton::clicked, &dlg, [this, table, &fill] {
        WeekGridPeriod p;
        const QVector<WeekGrid> grids = db_->weekGrids();
        p.gridId = grids.size() > 1 && grids[0].id == db_->activeWeekGrid() ? grids[1].id : grids[0].id;
        p.from = eter::now().date();
        p.to = p.from.addDays(6);
        db_->addWeekGridPeriod(p);
        fill();
        table->selectRow(table->rowCount() - 1);
    });
    connect(del, &QPushButton::clicked, &dlg, [this, table, &fill] {
        const int r = table->currentRow();
        if (r < 0 || !table->item(r, 0)) return;
        db_->deleteWeekGridPeriod(table->item(r, 0)->data(Qt::UserRole).toInt());
        fill();
    });
    if (qEnvironmentVariableIsSet("ETER_PERIODS_SHOT")) {
        // Fejlesztéshez: a párbeszéd képe.
        QTimer::singleShot(400, &dlg, [&dlg] {
            dlg.grab().save(qEnvironmentVariable("ETER_PERIODS_SHOT"));
            dlg.accept();
        });
    }
    dlg.exec();
    reloadGridList();
    reloadGrid();
}

void SchedulerPage::reloadGrid()
{
    const QHash<int, int> grid = db_->weekGrid(editGrid_);
    const bool validToday = editGrid_ == db_->gridFor(eter::now().date());
    QHash<int, Clock> clocks;
    for (const Clock &c : db_->clocks()) clocks.insert(c.id, c);
    const int extClock = ExternalPlaylists::clockId(db_);
    const QDateTime now = eter::now();
    const int today = now.date().dayOfWeek() - 1;
    for (int d = 0; d < 7; ++d) {
        auto *header = grid_->horizontalHeaderItem(d);
        header->setText(i18n::text(kDays[d]) + (d == today ? TR(" · ma") : QString()));
        for (int h = 0; h < 24; ++h) {
            auto *item = grid_->item(h, d);
            if (!item) {
                item = new QTableWidgetItem;
                item->setTextAlignment(Qt::AlignCenter);
                grid_->setItem(h, d, item);
            }
            const int id = grid.value(d * 100 + h, 0);
            if (id && clocks.contains(id)) {
                item->setText(id == extClock ? TR("Külső") : clocks[id].name);
                item->setBackground(cellColor(clocks[id].color));
                item->setForeground(theme::c("#e8eaed"));
            } else {
                item->setText({});
                item->setBackground(theme::c("#16181d"));
            }
            QFont f = item->font();
            f.setBold(validToday && d == today && h == now.time().hour());
            item->setFont(f);
        }
    }
    QMenu *menu = assign_->menu();
    menu->clear();
    fillAssignMenu(menu);
    assign_->setEnabled(!clocks.isEmpty());
}

void SchedulerPage::assignSelection(int clockId)
{
    const auto selected = grid_->selectedItems();
    if (selected.isEmpty()) {
        emit message(TR("Előbb jelölj ki órákat a rácsban."));
        return;
    }
    db_->beginBatch();
    for (const QTableWidgetItem *item : selected) db_->setGrid(editGrid_, item->column(), item->row(), clockId);
    db_->endBatch();
    reloadGrid();
    emit message(clockId ? TR("%1 óra beállítva.").arg(selected.size())
                         : TR("%1 óra kiürítve.").arg(selected.size()));
}

QString SchedulerPage::generateInfo() const { return genInfo_->text(); }

QString SchedulerPage::generateForWeb(const QVector<QDateTime> &hours, bool replace)
{
    avgReady_ = false;
    const GenerateResult r = scheduler_->generateHours(hours, eter::now(), replace);
    reportGenerated(r, Scheduler::keyOf(hours.first()));
    return genInfo_->text();
}

void SchedulerPage::externalChange()
{
    const int clock = currentClockId();
    const int slot = slots_.value(currentSlotRow()).id;
    reloadGrid();
    reloadClocks(clock);
    if (slot) reloadSlots(slot);
}

void SchedulerPage::generateNow()
{
    if (!db_->hasWeekGrid() && !ExternalPlaylists(db_).enabled()) {
        emit message(TR("A heti rács üres: előbb rendelj sémát legalább egy órához."));
        return;
    }
    const QDateTime from = eter::now();
    const int hours = Scheduler::aheadHours(db_, from);
    if (generator_) {
        GenerateResult g;
        FlowStats flow;
        if (generator_({}, true, &g, &flow)) reportGenerated(g, 0, &flow);
        return;
    }
    const GenerateResult r = scheduler_->generate(from, hours, true);
    reportGenerated(r, Scheduler::keyOf(eter::hourStart(from)));
}

void SchedulerPage::generateDialog()
{
    if (!db_->hasWeekGrid() && !ExternalPlaylists(db_).enabled()) {
        emit message(TR("A heti rács üres: előbb rendelj sémát legalább egy órához."));
        return;
    }
    const QDateTime now = eter::now();
    QDialog dlg(this);
    dlg.setObjectName("generateDialog");
    dlg.setWindowTitle(TR("Playlistek generálása"));
    dlg.setMinimumWidth(640);
    auto *v = new QVBoxLayout(&dlg);
    v->setSpacing(10);
    auto *about = new QLabel(TR("Válaszd ki, mely napok mely óráira készüljön playlist. A már elmúlt órák kimaradnak; a "
                                "kézzel betett és az éppen szóló elemek megmaradnak."));
    about->setObjectName("small");
    about->setWordWrap(true);
    v->addWidget(about);

    auto *form = new QFormLayout;
    form->setFieldGrowthPolicy(QFormLayout::FieldsStayAtSizeHint);
    auto *fromDay = new QDateEdit(now.date());
    auto *toDay = new QDateEdit(now.date());
    for (QDateEdit *e : {fromDay, toDay}) {
        e->setCalendarPopup(true);
        e->setDisplayFormat(QStringLiteral("yyyy.MM.dd., dddd"));
        e->setMinimumDate(now.date());
        e->setMaximumDate(now.date().addDays(90));
        e->setMinimumWidth(240);
    }
    fromDay->setObjectName("genFrom");
    toDay->setObjectName("genTo");
    auto *dayRow = new QHBoxLayout;
    dayRow->setSpacing(8);
    dayRow->addWidget(fromDay);
    dayRow->addWidget(new QLabel(QStringLiteral("–")));
    dayRow->addWidget(toDay);
    form->addRow(TR("Napok"), dayRow);

    auto *wdRow = new QHBoxLayout;
    wdRow->setSpacing(10);
    static const char *kShort[] = {"H", "K", "Sze", "Cs", "P", "Szo", "V"};
    QVector<QCheckBox *> weekdays;
    for (int d = 0; d < 7; ++d) {
        auto *c = new QCheckBox(i18n::text(kShort[d]));
        c->setToolTip(i18n::text(kDays[d]));
        c->setChecked(true);
        weekdays << c;
        wdRow->addWidget(c);
    }
    form->addRow(TR("A hét napjai"), wdRow);

    auto *fromHour = new QSpinBox;
    auto *toHour = new QSpinBox;
    fromHour->setObjectName("genFromHour");
    toHour->setObjectName("genToHour");
    for (QSpinBox *sp : {fromHour, toHour}) {
        sp->setRange(0, 23);
        sp->setMinimumWidth(190);
    }
    fromHour->setValue(0);
    toHour->setValue(23);
    fromHour->setSuffix(TR(":00 órától"));
    toHour->setSuffix(TR(":00 órával bezárólag"));
    auto *hourRow = new QHBoxLayout;
    hourRow->addWidget(fromHour);
    hourRow->addWidget(toHour);
    form->addRow(TR("Órák"), hourRow);
    v->addLayout(form);

    auto *presets = new QHBoxLayout;
    presets->setSpacing(6);
    auto preset = [&](const QString &label, const QDate &a, const QDate &b) {
        auto *t = new QPushButton(label);
        presets->addWidget(t);
        connect(t, &QPushButton::clicked, &dlg, [=] {
            fromDay->setDate(a);
            toDay->setDate(b);
            fromHour->setValue(0);
            toHour->setValue(23);
            for (QCheckBox *c : weekdays) c->setChecked(true);
        });
    };
    const QDate today = now.date();
    preset(TR("Ma"), today, today);
    preset(TR("Holnap"), today.addDays(1), today.addDays(1));
    preset(TR("A hét hátralévő része"), today, today.addDays(7 - today.dayOfWeek()));
    preset(TR("Jövő hét"), today.addDays(8 - today.dayOfWeek()), today.addDays(14 - today.dayOfWeek()));
    presets->addStretch(1);
    v->addLayout(presets);

    auto *replace = new QCheckBox(TR("A már elkészült órák újragenerálása"));
    replace->setObjectName("genReplace");
    replace->setChecked(true);
    replace->setToolTip(TR("Kikapcsolva csak a még üres órák készülnek el, a meglévők maradnak."));
    v->addWidget(replace);
    auto *summary = new QLabel;
    summary->setObjectName("genSummary");
    summary->setWordWrap(true);
    v->addWidget(summary);

    auto *buttons = new QHBoxLayout;
    buttons->addStretch(1);
    auto *cancel = new QPushButton(TR("Mégse"));
    auto *ok = new QPushButton(TR("Generálás"));
    ok->setProperty("accent", true);
    ok->setDefault(true);
    buttons->addWidget(cancel);
    buttons->addWidget(ok);
    v->addLayout(buttons);
    connect(cancel, &QPushButton::clicked, &dlg, &QDialog::reject);
    connect(ok, &QPushButton::clicked, &dlg, &QDialog::accept);

    // A kiválasztott órák (a már elmúltak nélkül).
    auto selected = [=] {
        QVector<QDateTime> out;
        const QDateTime thisHour = eter::hourStart(now);
        int a = fromHour->value(), b = toHour->value();
        for (QDate d = fromDay->date(); d <= toDay->date(); d = d.addDays(1)) {
            if (!weekdays[d.dayOfWeek() - 1]->isChecked()) continue;
            // Ha a „-tól” nagyobb, mint a „-ig”, éjfélen átnyúló sáv (például 22–02).
            for (int slot = 0; slot < eter::daySlots(d); ++slot) {       // ősszel az ismétlődő óra mindkét alkalma
                if (!eter::slotExists(d, slot)) continue;
                const int k = eter::slotHour(d, slot);
                const bool in = a <= b ? (k >= a && k <= b) : (k >= a || k <= b);
                const QDateTime t = eter::slotStart(d, slot);
                if (in && t >= thisHour) out << t;
            }
        }
        return out;
    };
    auto update = [=] {
        if (toDay->date() < fromDay->date()) toDay->setDate(fromDay->date());
        const QVector<QDateTime> hrs = selected();
        int done = 0, noClock = 0;
        for (const QDateTime &t : hrs) {
            if (!db_->clockAt(t)) ++noClock;
            else if (db_->playlistGenerated(db_->playlistFor(t))) ++done;
        }
        QStringList parts{TR("%1 óra").arg(hrs.size())};
        if (done) parts << (replace->isChecked() ? TR("ebből %1 újragenerálva").arg(done) : TR("ebből %1 már kész, marad").arg(done));
        if (noClock) parts << TR("%1 órához nincs séma a heti rácsban").arg(noClock);
        summary->setText(parts.join(QStringLiteral(" · ")));
        ok->setEnabled(!hrs.isEmpty());
    };
    for (QDateEdit *e : {fromDay, toDay}) connect(e, &QDateEdit::dateChanged, &dlg, update);
    for (QSpinBox *sp : {fromHour, toHour}) connect(sp, &QSpinBox::valueChanged, &dlg, update);
    for (QCheckBox *c : weekdays) connect(c, &QCheckBox::toggled, &dlg, update);
    connect(replace, &QCheckBox::toggled, &dlg, update);
    update();

    if (qEnvironmentVariableIsSet("ETER_GENDLG_SHOT")) {
        // Fejlesztéshez: holnap 6–9 óra, kép a párbeszédről, majd generálás.
        QTimer::singleShot(300, &dlg, [&dlg, fromDay, toDay, fromHour, toHour, today] {
            fromDay->setDate(today.addDays(1));
            toDay->setDate(today.addDays(1));
            fromHour->setValue(6);
            toHour->setValue(9);
            QApplication::processEvents();
            dlg.grab().save(qEnvironmentVariable("ETER_GENDLG_SHOT"));
            dlg.accept();
        });
    }
    if (dlg.exec() != QDialog::Accepted) return;
    const QVector<QDateTime> hrs = selected();
    if (hrs.isEmpty()) return;
    if (generator_) {
        const bool again = replace->isChecked();
        GenerateResult g;
        FlowStats flow;
        if (generator_(hrs, again, &g, &flow)) reportGenerated(g, 0, &flow);
        return;
    }
    const GenerateResult r = scheduler_->generateHours(hrs, eter::now(), replace->isChecked());
    reportGenerated(r, Scheduler::keyOf(hrs.first()));
}

void SchedulerPage::reportGenerated(const GenerateResult &r, int firstKey, const FlowStats *flow)
{
    QStringList parts{TR("%1 órára %2 elem készült").arg(r.hours).arg(r.entries)};
    if (r.adBlocks) parts << TR("%1 reklámblokk").arg(r.adBlocks);
    if (r.adUnplaced) parts << TR("%1 kért reklámadás nem fért el (Reklám → Blokkhelyek és teljesülés)").arg(r.adUnplaced);
    // A szabályok ellenőrzése a most generált órákon: az egymást követő zenék közti átmenetek.
    QVector<Entry> made;
    if (!flow)
        for (const Entry &e : db_->pendingEntries())
            if (e.playlistKey >= firstKey) made << e;
    const int bpmPct = db_->setting("rule_bpm_jump_pct", "0").toInt();
    const int keyRule = db_->setting("rule_key", "0").toInt();
    const int vocalMax = db_->setting("rule_vocal_max", "0").toInt();
    const int genreMax = db_->setting("rule_genre_max", "0").toInt();
    const FlowStats st = flow ? *flow : Scheduler::flowStats(made, bpmPct, keyRule, vocalMax, genreMax);
    if (bpmPct > 0)
        parts << (st.tempoKnown ? TR("tempó: %1 / %2 átmenet a szabályon belül").arg(st.tempoOk).arg(st.tempoKnown)
                                : TR("tempó: nincs ismert tempójú számpár"));
    if (keyRule > 0)
        parts << (st.keyKnown ? TR("hangnem: %1 / %2 átmenet illik").arg(st.keyOk).arg(st.keyKnown)
                              : TR("hangnem: nincs ismert hangnemű számpár"));
    if (vocalMax > 0)
        parts << (st.vocalKnown ? TR("ének: %1 / %2 szám a szabályon belül").arg(st.vocalOk).arg(st.vocalKnown)
                                : TR("ének: nincs megadott énekű szám"));
    if (genreMax > 0)
        parts << (st.genreKnown ? TR("műfaj: %1 / %2 szám a szabályon belül").arg(st.genreOk).arg(st.genreKnown)
                                : TR("műfaj: nincs megadott műfajú szám"));
    if (r.relaxed) {
        QStringList why;
        if (r.relaxedBy[1]) why << TR("zenei folyam (tempó, hangnem, energia, ének) %1×").arg(r.relaxedBy[1]);
        if (r.relaxedBy[2]) why << TR("energiasáv %1×").arg(r.relaxedBy[2]);
        if (r.relaxedBy[3]) why << TR("ismétlés %1×").arg(r.relaxedBy[3]);
        if (r.relaxedBy[4]) why << TR("napszak %1×").arg(r.relaxedBy[4]);
        parts << TR("lazítás %1 helyen: %2").arg(r.relaxed).arg(why.join(QStringLiteral(", ")));
    } else {
        parts << TR("lazítás nem kellett");
    }
    if (r.empty) parts << TR("%1 hely üresen maradt (üres kategória)").arg(r.empty);
    genInfo_->setText(parts.join(QStringLiteral(" · ")));
    genInfo_->setToolTip(TR("Lazítás: ha egy helyre nem volt minden szabálynak megfelelő elem, az ütemező sorban enged: "
                            "előbb a zenei folyam szabályaiból, aztán az energiasávból, az ismétlésből, végül a napszakból. "
                            "A playlistben a szabályt sértő átmenet sora figyelmeztető jelet kap."));
    emit generated(r);
}

// ---------------------------------------------------------- órasémák

QWidget *SchedulerPage::buildClockPanel()
{
    auto *p = panel();
    auto *v = new QVBoxLayout(p);
    v->setContentsMargins(1, 1, 1, 1);
    v->setSpacing(0);

    auto *head = new QFrame;
    head->setObjectName("panelHeader");
    auto *h = new QHBoxLayout(head);
    h->setContentsMargins(10, 8, 10, 8);
    h->setSpacing(6);
    auto *title = new QLabel(TR("Óraséma"));
    title->setObjectName("panelTitle");
    clock_ = new QComboBox;
    Access::free(clock_);
    clock_->setMinimumWidth(110);
    clock_->setAccessibleName(TR("Óraséma kiválasztása"));
    clockName_ = new QLineEdit;
    clockName_->setMinimumWidth(100);   // a név ne csak néhány betűnyi darabja látszódjon
    clockName_->setPlaceholderText(TR("A séma neve"));
    clockName_->setMaxLength(40);
    clockName_->setAccessibleName(TR("A séma neve"));
    clockColor_ = new QComboBox;
    clockColor_->setAccessibleName(TR("A séma színe"));
    fillColorCombo(clockColor_);
    auto *add = new QPushButton(TR("Új"));
    auto *copy = new QPushButton(TR("Másolat"));
    auto *del = new QPushButton(TR("Törlés"));
    del->setProperty("danger", true);
    h->addWidget(title);
    h->addWidget(clock_);
    h->addWidget(clockName_, 1);
    h->addWidget(clockColor_);
    h->addWidget(add);
    h->addWidget(copy);
    h->addWidget(del);
    v->addWidget(head);
    {
        // A séma saját kitöltési kategóriája az élő igazításhoz (a fix pont előtti hiány kitöltése, csere).
        auto *fillRow = new QFrame;
        fillRow->setObjectName("panelHeader");
        auto *fr = new QHBoxLayout(fillRow);
        fr->setContentsMargins(10, 5, 10, 5);
        fr->setSpacing(6);
        auto *l = new QLabel(TR("Kitöltés a fix pontok előtt ebből"));
        l->setObjectName("small");
        clockFill_ = new QComboBox;
        clockFill_->setObjectName("clockFill");
        l->setBuddy(clockFill_);
        clockFill_->setToolTip(TR("Ebben az órasémában a fix idejű elem előtti automatikus kitöltés és csere ebből a "
                                  "kategóriából választ. „Az általános beállítás szerint”: a Szabályok → „Kitöltés ebből” "
                                  "érvényes. A séma az az óra, amelyben a fix pont előtti zene szól (a 13:00-s hírek előtt "
                                  "a 12 órás séma)."));
        fr->addWidget(l);
        fr->addWidget(clockFill_);
        fr->addStretch(1);
        v->addWidget(fillRow);
        connect(clockFill_, &QComboBox::activated, this, [this] {
            const int id = currentClockId();
            if (!id) return;
            const QString key = QStringLiteral("fix_fill_category_clock_%1").arg(id);
            const QString val = clockFill_->currentData().toString();
            db_->setSetting(key, val);
        });
    }

    slotTable_ = new QTableWidget(0, 7);
    slotTable_->setObjectName("slotTable");
    slotTable_->setHorizontalHeaderLabels({QStringLiteral("#"), TR("Időzítés"), TR("Típus"),
                                           TR("Forrás"), TR("Becsült"), TR("Átmenet"), TR("Kezdés ≈")});
    slotTable_->verticalHeader()->hide();
    slotTable_->verticalHeader()->setDefaultSectionSize(28);
    slotTable_->setShowGrid(false);
    slotTable_->setSelectionBehavior(QAbstractItemView::SelectRows);
    slotTable_->setSelectionMode(QAbstractItemView::ExtendedSelection);   // több sor: Ctrl / Shift + kattintás
    slotTable_->setEditTriggers(QAbstractItemView::NoEditTriggers);
    slotTable_->setFrameShape(QFrame::NoFrame);
    slotTable_->setIconSize(QSize(14, 14));
    auto *hh = slotTable_->horizontalHeader();
    hh->setDefaultAlignment(Qt::AlignLeft | Qt::AlignVCenter);
    hh->setHighlightSections(false);
    hh->setSectionResizeMode(3, QHeaderView::Stretch);
    slotTable_->setColumnWidth(0, 36);
    slotTable_->setColumnWidth(1, 110);
    slotTable_->setColumnWidth(2, 100);
    slotTable_->setColumnWidth(4, 76);
    slotTable_->setColumnWidth(5, 190);
    slotTable_->setColumnWidth(6, 80);
    slotTable_->setMinimumHeight(110);
    makeColumnsResizable(slotTable_, QStringLiteral("clockSlots"));
    slotTable_->setContextMenuPolicy(Qt::CustomContextMenu);
    connect(slotTable_, &QTableWidget::customContextMenuRequested, this,
            [this](const QPoint &pos) { slotMenu(slotTable_->viewport()->mapToGlobal(pos)); });
    {
        // Csak akkor élnek, ha a lista van fókuszban (különben a mezőkben másolna, törölne).
        auto key = [this](const QKeySequence &k, void (SchedulerPage::*fn)()) {
            auto *s = new QShortcut(k, slotTable_);
            s->setContext(Qt::WidgetShortcut);
            connect(s, &QShortcut::activated, this, fn);
        };
        key(QKeySequence::Copy, &SchedulerPage::copySlots);
        key(QKeySequence::Paste, &SchedulerPage::pasteSlots);
        key(QKeySequence(Qt::CTRL | Qt::Key_D), &SchedulerPage::duplicateSlots);
        key(QKeySequence::Delete, &SchedulerPage::deleteSlots);
    }
    // A sorok húzással is átrendezhetők; az ejtést az eventFilter kezeli (a sorrend az adatbázisba kerül).
    slotTable_->setDragEnabled(true);
    slotTable_->setAcceptDrops(true);
    slotTable_->viewport()->setAcceptDrops(true);
    slotTable_->setDragDropMode(QAbstractItemView::DragDrop);
    slotTable_->setDefaultDropAction(Qt::MoveAction);
    slotTable_->setDropIndicatorShown(true);
    slotTable_->setDragDropOverwriteMode(false);
    slotTable_->viewport()->installEventFilter(this);
    // Az elemek listája és a kijelölt elem beállításai között húzható elválasztó (a lista magasabbra húzható).
    auto *slotsTop = new QWidget;
    auto *tv = new QVBoxLayout(slotsTop);
    tv->setContentsMargins(0, 0, 0, 0);
    tv->setSpacing(0);
    tv->addWidget(slotTable_, 1);

    auto *bar = new QFrame;
    bar->setObjectName("panelFooter");
    auto *b = new QHBoxLayout(bar);
    b->setContentsMargins(10, 7, 10, 7);
    b->setSpacing(6);
    auto *addSlot = new QPushButton(TR("+ Elem"));
    auto *delSlot = new QPushButton(TR("Törlés"));
    auto *up = new QPushButton(QStringLiteral("↑"));
    up->setAccessibleName(TR("Feljebb"));
    auto *down = new QPushButton(QStringLiteral("↓"));
    down->setAccessibleName(TR("Lejjebb"));
    up->setToolTip(TR("Feljebb (a sorok húzással is átrendezhetők)"));
    down->setToolTip(TR("Lejjebb (a sorok húzással is átrendezhetők)"));
    total_ = new QLabel;
    total_->setObjectName("small");
    b->addWidget(addSlot);
    auto *moreSlot = new QToolButton;
    moreSlot->setObjectName("slotMore");
    moreSlot->setText(QStringLiteral("⋯"));
    moreSlot->setAccessibleName(TR("Sorok műveletei"));
    moreSlot->setToolTip(TR("Másolás, beillesztés, kettőzés, törlés (a sorokon jobb klikkel is; több sor: Ctrl vagy Shift + kattintás)"));
    connect(moreSlot, &QToolButton::clicked, this, [this, moreSlot] { slotMenu(moreSlot->mapToGlobal(QPoint(0, moreSlot->height()))); });
    b->addWidget(delSlot);
    b->addWidget(moreSlot);
    b->addWidget(up);
    b->addWidget(down);
    injectBtn_ = new QPushButton(TR("Beszórás…"));
    injectBtn_->setToolTip(TR("Egy másodlagos kategóriából (például karácsonyi) valószínűséggel kerüljön be szám a rendes órába"));
    b->addWidget(injectBtn_);
    b->addStretch(1);
    b->addWidget(total_);
    tv->addWidget(bar);
    // Túlcsordulás: a darabszámos elemek becsült hossza nem fér el két fix pont között.
    auto *warn = new QFrame;
    warn->setObjectName("panelFooter");
    auto *wl = new QHBoxLayout(warn);
    wl->setContentsMargins(10, 6, 10, 6);
    wl->setSpacing(8);
    overflow_ = new QLabel;
    overflow_->setWordWrap(true);
    overflow_->setStyleSheet(QStringLiteral("color: #ff8f85;"));
    overflowFix_ = new QPushButton(TR("Javítás: kitöltés a fix pontig"));
    overflowFix_->setToolTip(TR("A túlcsorduló zenei sorok „Kitöltés a következő fix pontig” típusúak lesznek, a többi "
                                "darabszámos sor pedig „legfeljebb ennyi, amennyi elfér”"));
    wl->addWidget(overflow_, 1);
    wl->addWidget(overflowFix_);
    warn->hide();
    tv->addWidget(warn);
    connect(overflowFix_, &QPushButton::clicked, this, &SchedulerPage::fixOverflow);
    overflow_->setProperty("frame", QVariant::fromValue<QObject *>(warn));

    // A kijelölt elem beállításai
    slotForm_ = new QFrame;
    slotForm_->setObjectName("panelFooter");
    auto *fl = new QVBoxLayout(slotForm_);
    fl->setContentsMargins(10, 10, 10, 10);
    fl->setSpacing(8);
    fl->addWidget(caption(TR("A KIJELÖLT ELEM")));
    // Sortörő sor: keskeny panelen (vagy hosszabb feliratú nyelven) a mezők a következő sorba kerülnek, nem vágódnak le.
    // Keskeny ablakban tördelődik; az összetartozó elemek (felirat + mező) együtt maradnak.
    auto group = [](std::initializer_list<QWidget *> ws) {
        auto *w = new QWidget;
        auto *h = new QHBoxLayout(w);
        h->setContentsMargins(0, 0, 0, 0);
        h->setSpacing(8);
        for (QWidget *x : ws) h->addWidget(x);
        return w;
    };
    auto *row1 = new FlowLayout;
    row1->setSpacing(8);
    slotType_ = new QComboBox;
    slotType_->addItem(TR("Kategóriából, véletlenszerűen"), "category");
    slotType_->addItem(TR("Konkrét elem"), "item");
    slotType_->addItem(TR("Kitöltés a következő fix pontig"), "fill");
    slotType_->addItem(TR("Jegyzet (csak felirat)"), "note");
    slotType_->addItem(TR("Reklámblokk (a Reklám oldalról)"), "ads");
    slotType_->addItem(TR("Hook-ajánló (számok részletei)"), "hooks");
    slotType_->setAccessibleName(TR("Az elem típusa"));
    slotCategoryLabel_ = new QLabel(TR("Kategória"));
    slotCategory_ = new QComboBox;
    slotCategory_->setMinimumWidth(150);
    slotCategoryLabel_->setBuddy(slotCategory_);
    slotCountLabel_ = new QLabel(TR("Darab"));
    slotCount_ = new QSpinBox;
    slotCount_->setRange(1, 20);
    slotCountLabel_->setBuddy(slotCount_);
    slotItemLabel_ = new ElideLabel;
    slotItemLabel_->setTextFormat(Qt::PlainText);
    slotPick_ = new QPushButton(TR("Választás…"));
    row1->addWidget(slotType_);
    row1->addWidget(group({slotCategoryLabel_, slotCategory_}));
    slotWeights_ = new QPushButton(TR("Arányok…"));
    slotWeights_->setToolTip(TR("Több kategóriából húzzon megadott arányban, például 40% holland, 20% polka, 20% country, 20% oldies"));
    row1->addWidget(slotWeights_);
    row1->addWidget(group({slotCountLabel_, slotCount_}));
    slotUpToFit_ = new QCheckBox(TR("legfeljebb, amennyi elfér"));
    slotUpToFit_->setToolTip(TR("A darabszám csak felső határ: ha a következő fix pontig (vagy az óra végéig) nem fér el "
                                "ennyi, kevesebb kerül be, és az utolsó hossza a hátralévő időhöz igazodik."));
    row1->addWidget(slotUpToFit_);
    slotOwnOnly_ = new QCheckBox(TR("csak a saját elemei"));
    slotOwnOnly_->setToolTip(TR("Be: csak a kategóriába közvetlenül tett elemekből válogat. Ki (alap): az egész ágból, az alkategóriák elemeivel együtt."));
    row1->addWidget(slotOwnOnly_);
    slotItemLabel_->setMinimumWidth(160);
    row1->addWidget(slotItemLabel_);
    row1->addWidget(slotPick_);
    slotAdLabel_ = new QLabel(TR("Blokkhely sorszáma az órában"));
    slotAdBlock_ = new QSpinBox;
    slotAdBlock_->setRange(1, 12);
    slotAdBlock_->setAccessibleName(TR("Blokkhely sorszáma"));
    slotAdBlock_->setToolTip(TR("A Reklám oldal blokkhelyei közül az óra hányadik helye (perc szerint növekvő sorrendben). A blokk "
                                "kampányai a Reklám oldalról töltődnek az órák generálásakor."));
    slotAdLabel_->setBuddy(slotAdBlock_);
    slotBack_ = new QCheckBox(TR("Visszaidőzítés: a blokk a következő fix pontnál (vagy az óra végén) érjen véget"));
    slotBack_->setToolTip(TR("A blokk a hosszától függően korábban indul, hogy pontosan a következő fix időpontban (vagy az óra "
                             "végén) érjen véget; az előtte lévő zene ehhez igazodik. Például a :58-as blokk így ér véget az óra elején."));
    slotAdGroup_ = new QComboBox;
    slotAdGroup_->setObjectName("slotAdGroup");
    slotAdGroup_->setAccessibleName(TR("Blokkcsoport"));
    slotAdGroup_->setToolTip(TR("A Reklám oldal melyik blokkcsoportjának a helye. A sorszám a csoporton belül számít, ezért egy új csoport nem csúsztatja el a többit."));
    row1->addWidget(slotAdGroup_);
    row1->addWidget(group({slotAdLabel_, slotAdBlock_}));
    row1->addWidget(slotBack_);
    slotNote_ = new QLineEdit;
    slotNote_->setObjectName("slotNote");
    slotNote_->setPlaceholderText(TR("A playlistben megjelenő felirat, például: Időjárás élőben a stúdióból"));
    slotNote_->setAccessibleName(TR("Jegyzet"));
    slotNote_->setMaxLength(200);
    slotNote_->setMinimumWidth(260);
    row1->addWidget(slotNote_);
    fl->addLayout(row1);
    // Hook-ajánló: nyitó jingle, a következő számok részletei effekttel elválasztva, záró jingle.
    slotHookBox_ = new QWidget;
    slotHookBox_->setObjectName("slotHookBox");
    {
        auto *hl = new FlowLayout(slotHookBox_);
        hl->setSpacing(8);
        hl->setContentsMargins(0, 0, 0, 0);
        slotHookCount_ = new QSpinBox;
        slotHookCount_->setObjectName("slotHookCount");
        slotHookCount_->setRange(1, 5);
        slotHookCount_->setToolTip(TR("Ennyi szám részlete szól benne"));
        slotHookLen_ = new QSpinBox;
        slotHookLen_->setObjectName("slotHookLen");
        slotHookLen_->setRange(3, 30);
        slotHookLen_->setSuffix(TR(" mp"));
        slotHookLen_->setToolTip(TR("Ilyen hosszú részletet keres a program abból a számból, amelynek nincs megjelölt hookja"));
        slotHookMarked_ = new QCheckBox(TR("csak a megjelölt hookú számok"));
        slotHookMarked_->setObjectName("slotHookMarked");
        slotHookMarked_->setToolTip(TR("Be: amelyik számnak nincs hook jelölője az elemszerkesztőben, azt kihagyja, és a következő megjelöltet veszi. "
                                       "Ki (alap): a program keres részletet, a szám leghangosabb részéből."));
        auto pair = [&](const QString &text, QWidget *field) {
            auto *l = new QLabel(text);
            l->setBuddy(field);
            return group({l, field});
        };
        const QString names[3] = {TR("Nyitó jingle"), TR("Effekt a hookok között"), TR("Záró jingle")};
        const char *keys[3] = {"slotHookIntro", "slotHookSfx", "slotHookOutro"};
        for (int k = 0; k < 3; ++k) {
            slotHookSrc_[k] = new QComboBox;
            slotHookSrc_[k]->setObjectName(QLatin1String(keys[k]));
            slotHookSrc_[k]->setAccessibleName(names[k]);
            slotHookSrc_[k]->setMinimumWidth(150);
            slotHookSrc_[k]->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
            slotHookSrc_[k]->setMinimumContentsLength(16);
        }
        hl->addWidget(pair(TR("Hookok száma"), slotHookCount_));
        slotHookPick_ = new QComboBox;
        slotHookPick_->setObjectName("slotHookPick");
        slotHookPick_->addItems({TR("A következő számok"), TR("Véletlenszerűen az órából"), TR("Véletlenszerűen időablakból")});
        slotHookPick_->setToolTip(TR("A következő számok: az ajánló után sorban. Véletlenszerűen: az ajánló órájának hátralévő számaiból, illetve a megadott időn "
                                     "belül következőkből sorsol; a kiválasztottak a playlist sorrendjében szólnak."));
        slotHookWindow_ = new QSpinBox;
        slotHookWindow_->setObjectName("slotHookWindow");
        slotHookWindow_->setRange(5, 240);
        slotHookWindow_->setSingleStep(5);
        slotHookWindow_->setValue(60);
        slotHookWindow_->setSuffix(TR(" perc"));
        slotHookSkip_ = new QSpinBox;
        slotHookSkip_->setObjectName("slotHookSkip");
        slotHookSkip_->setRange(0, 10);
        slotHookSkip_->setToolTip(TR("Az ajánló után rögtön következő ennyi számot nem ajánlja"));
        slotHookUnique_ = new QCheckBox(TR("egy szám csak egy ajánlóban az órán belül"));
        slotHookUnique_->setObjectName("slotHookUnique");
        hl->addWidget(pair(TR("Számok kiválasztása"), slotHookPick_));
        slotHookWindowBox_ = pair(TR("Időablak"), slotHookWindow_);
        hl->addWidget(slotHookWindowBox_);
        hl->addWidget(pair(TR("Kihagyott számok"), slotHookSkip_));
        hl->addWidget(pair(names[0], slotHookSrc_[0]));
        hl->addWidget(pair(names[1], slotHookSrc_[1]));
        hl->addWidget(pair(names[2], slotHookSrc_[2]));
        hl->addWidget(pair(TR("Részlet hossza"), slotHookLen_));
        slotHookFade_ = new QDoubleSpinBox;
        slotHookFade_->setObjectName("slotHookFade");
        slotHookFade_->setRange(0.05, 2.0);
        slotHookFade_->setSingleStep(0.05);
        slotHookFade_->setDecimals(2);
        slotHookFade_->setSuffix(TR(" mp"));
        slotHookFade_->setToolTip(TR("Ennyi idő alatt úszik ki minden hook a vége előtt; az effekt vagy a záró jingle a kiúszás kezdetén indul. Minden hook-ajánlóra érvényes, "
                                     "a már elkészült ajánlók is újrakeverődnek."));
        slotHookFade_->setValue(std::clamp(db_->setting("hook_fade_ms", "250").toInt(), 50, 2000) / 1000.0);
        connect(slotHookFade_, &QDoubleSpinBox::editingFinished, this, [this] { db_->setSetting("hook_fade_ms", QString::number(qRound(slotHookFade_->value() * 1000))); });
        hl->addWidget(pair(TR("Hook kiúszása"), slotHookFade_));
        hl->addWidget(slotHookMarked_);
        hl->addWidget(slotHookUnique_);
    }
    fl->addWidget(slotHookBox_);
    auto *row2 = new FlowLayout;
    row2->setSpacing(8);
    slotFixed_ = new QCheckBox(TR("Fix időpont az órán belül (perc:másodperc)"));
    slotTime_ = new QTimeEdit;
    slotTime_->setDisplayFormat("mm:ss");
    slotTime_->setAccessibleName(TR("Fix időpont"));
    slotFixMode_ = new QComboBox;
    slotFixMode_->setObjectName("slotFixMode");
    slotFixMode_->setAccessibleName(TR("Fix időpont típusa"));
    slotFixMode_->addItem(TR("Mint az általános szabály"), QString());
    slotFixMode_->addItem(TR("HARD: az időben kiúsztat"), QStringLiteral("hard"));
    slotFixMode_->addItem(TR("SOFT: megvárja a szólót"), QStringLiteral("soft"));
    slotFixMode_->setToolTip(TR("HARD fix idő (például az óra eleje): pontosan az időben indul, a szóló elem kiúszik. SOFT fix idő (például "
                                "a félóra): megvárja, amíg a szóló elem véget ér, és csak utána indul."));
    // SOFT szlotnál a saját ablak: korábban (bármennyivel is) és később.
    slotSoftEarly_ = new QComboBox;
    slotSoftEarly_->setObjectName("slotSoftEarly");
    slotSoftEarly_->setAccessibleName(TR("Korábban indulhat"));
    slotSoftEarly_->addItem(TR("korábban: mint az általános"), -1);
    slotSoftEarly_->addItem(TR("korábban: bármennyivel"), ClockTrans::kSoftAny);
    for (int m = 0; m <= 10; ++m) slotSoftEarly_->addItem(TR("korábban: %1 perc").arg(m), m);
    slotSoftEarly_->setToolTip(TR("SOFT fix pontnál: ennyivel korábban indulhat, ha a lista hamarabb elfogy („bármennyivel”: soha nem vár). "
                                  "„Mint az általános”: Ütemező → Szabályok → Soft fix pontok."));
    slotSoftWin_ = new QComboBox;
    slotSoftWin_->setObjectName("slotSoftWindow");
    slotSoftWin_->setAccessibleName(TR("Később indulhat"));
    slotSoftWin_->addItem(TR("később: mint az általános"), -1);
    for (int m = 0; m <= 10; ++m) slotSoftWin_->addItem(TR("később: %1 perc").arg(m), m);
    slotSoftWin_->setToolTip(TR("SOFT fix pontnál: ennyivel érkezhet később a lista; ezen belül a program nem vesz ki semmit. "
                                "„Mint az általános”: Ütemező → Szabályok → Soft fix pontok."));
    row2->addWidget(group({slotFixed_, slotTime_, slotFixMode_, slotSoftEarly_, slotSoftWin_}));
    // Energiasáv: csak ilyen energiájú elem kerülhet ide (az ismeretlen energiájú is).
    slotEnergyLabel_ = new QLabel(TR("Energia"));
    slotEnergyMin_ = new QComboBox;
    slotEnergyMax_ = new QComboBox;
    slotEnergyMin_->addItem(TR("bármi"), 0);
    slotEnergyMax_->addItem(TR("bármi"), 0);
    for (int e = 1; e <= 5; ++e) {
        slotEnergyMin_->addItem(QString::number(e), e);
        slotEnergyMax_->addItem(QString::number(e), e);
    }
    slotEnergyMin_->setToolTip(TR("A legkisebb energia, ami ide kerülhet (1 nagyon nyugodt … 5 nagyon pörgős)"));
    slotEnergyMax_->setToolTip(TR("A legnagyobb energia, ami ide kerülhet"));
    slotEnergyLabel_->setBuddy(slotEnergyMin_);
    slotEnergyDash_ = new QLabel(QStringLiteral("–"));
    row2->addWidget(group({slotEnergyLabel_, slotEnergyMin_, slotEnergyDash_, slotEnergyMax_}));
    // Kihagyható-e, amikor a program a fix pontokhoz igazít.
    slotDropLabel_ = new QLabel(TR("Kihagyható"));
    slotDrop_ = new QComboBox;
    slotDrop_->setObjectName("slotDrop");
    slotDrop_->addItem(TR("automatikus (az általános szabály)"), 0);
    slotDrop_->addItem(TR("soha nem marad ki"), 1);
    slotDrop_->addItem(TR("elsőként marad ki"), 2);
    slotDrop_->setToolTip(TR("Amikor a program a fix pontokhoz igazítja a listát. Automatikus: az ütemezett zene kimaradhat, a reklám nem. "
                             "Soha nem marad ki: ha a HARD fix pont előtt már nem szólna végig, utána kerül adásba. Elsőként marad ki: "
                             "túllógásnál ezt veszi ki először, bármilyen fajtájú. A már elkészült órákra újrageneráláskor érvényes."));
    slotDropLabel_->setBuddy(slotDrop_);
    row2->addWidget(group({slotDropLabel_, slotDrop_}));
    fl->addLayout(row2);
    // Sweeper: a hely első eleme előtti átmenetre egy elem ebből a kategóriából, ráfektetve (a mix pontnál indul).
    auto *row3 = new FlowLayout;
    row3->setSpacing(8);
    slotSweeperLabel_ = new QLabel(TR("Sweeper az átmenetre"));
    slotSweeper_ = new QComboBox;
    slotSweeper_->setObjectName("slotSweeper");
    slotSweeper_->setMinimumWidth(150);
    slotSweeper_->setToolTip(TR("Az ide vezető átmenetre (az előző elem és ennek a helynek az első eleme közé) egy elem ebből "
                                "a kategóriából kerül, ráfektetve: a mix pontnál indul, és nem foglal időt."));
    slotSweeperLabel_->setBuddy(slotSweeper_);
    slotSweeperDuckLabel_ = new QLabel(TR("alatta a zene"));
    slotSweeperDuck_ = new QDoubleSpinBox;
    slotSweeperDuck_->setRange(-30, 0);
    slotSweeperDuck_->setDecimals(0);
    slotSweeperDuck_->setSuffix(TR(" dB"));
    slotSweeperDuck_->setToolTip(TR("Ennyivel halkul a zene a sweeper alatt (0: nem halkul)"));
    slotSweeperDuckLabel_->setBuddy(slotSweeperDuck_);
    row3->addWidget(group({slotSweeperLabel_, slotSweeper_}));
    row3->addWidget(group({slotSweeperDuckLabel_, slotSweeperDuck_}));
    fl->addLayout(row3);
    // Átmenet: hogyan jön az elem az előző után (belépés), és hogyan jön utána a következő (kilépés).
    slotTransBox_ = new QWidget;
    {
        auto *tg = new QGridLayout(slotTransBox_);
        tg->setContentsMargins(0, 6, 0, 0);
        tg->setHorizontalSpacing(8);
        tg->setVerticalSpacing(6);
        tg->addWidget(caption(TR("ÁTMENET")), 0, 0, 1, 3);
        slotTransIn_ = new QButtonGroup(this);
        QWidget *inSeg = segmentBox(slotTransIn_, {TR("Automatikus"), TR("Egymás után"), TR("Az előző végére"), TR("Kiúsztatja az előzőt")});
        inSeg->setObjectName("segment");
        slotTransIn_->button(0)->setToolTip(TR("Az automatikus mix keveri, mint eddig."));
        slotTransIn_->button(1)->setToolTip(TR("Megvárja az előző elem hallható végét: nincs átfedés."));
        slotTransIn_->button(2)->setToolTip(TR("Úgy indul, hogy az előző elemmel együtt érjen véget; alatta az előző kiúszik."));
        slotTransIn_->button(3)->setToolTip(TR("A mix pontnál indul, az előző elemet ½ mp alatt kiúsztatja (például óra eleji station ID)."));
        auto *inLabel = new QLabel(TR("Belépés:"));
        tg->addWidget(inLabel, 1, 0);
        tg->addWidget(inSeg, 1, 1, 1, 2, Qt::AlignLeft);
        slotTransOut_ = new QButtonGroup(this);
        QWidget *outSeg = segmentBox(slotTransOut_, {TR("Automatikus"), TR("Egymás után"), TR("A következő intrójára")});
        slotTransOut_->button(0)->setToolTip(TR("A következő elem az automatikus mix szerint jön."));
        slotTransOut_->button(1)->setToolTip(TR("A következő elem ennek a hallható vége után indul, átfedés nélkül."));
        slotTransOut_->button(2)->setToolTip(TR("A következő szám ez alatt indul: az elem a szám intrójára fekszik. Csak megjelölt "
                                                "intrónál, és ha belefér; különben egymás után."));
        auto *outLabel = new QLabel(TR("Kilépés:"));
        tg->addWidget(outLabel, 2, 0);
        tg->addWidget(outSeg, 2, 1, 1, 2, Qt::AlignLeft);
        auto *row = new QHBoxLayout;
        row->setSpacing(8);
        slotTransAlignLabel_ = new QLabel(TR("Igazítás az intróhoz"));
        slotTransAlign_ = new QComboBox;
        slotTransAlign_->addItem(TR("a vége az intró végére esik"), 0);
        slotTransAlign_->addItem(TR("a számmal együtt indul"), 1);
        slotTransAlignLabel_->setBuddy(slotTransAlign_);
        slotTransDuckLabel_ = new QLabel(TR("alatta a zene"));
        slotTransDuck_ = new QDoubleSpinBox;
        slotTransDuck_->setRange(-30, 0);
        slotTransDuck_->setDecimals(0);
        slotTransDuck_->setSuffix(TR(" dB"));
        slotTransDuck_->setToolTip(TR("Ennyivel halkabban indul a szám az elem alatt (0: nem halkul)"));
        slotTransDuckLabel_->setBuddy(slotTransDuck_);
        row->addWidget(slotTransAlignLabel_);
        row->addWidget(slotTransAlign_);
        row->addWidget(slotTransDuckLabel_);
        row->addWidget(slotTransDuck_);
        row->addStretch(1);
        tg->addLayout(row, 3, 1, 1, 2);
        slotTransHint_ = new QLabel;
        slotTransHint_->setObjectName("small");
        slotTransHint_->setWordWrap(true);
        tg->addWidget(slotTransHint_, 4, 1, 1, 2);
        tg->setColumnStretch(2, 1);
    }
    fl->addWidget(slotTransBox_);
    slotHint_ = new QLabel;
    slotHint_->setObjectName("small");
    slotHint_->setWordWrap(true);
    fl->addWidget(slotHint_);
    {
        // Kis ablakban görgethető (az átmenet beállításaival együtt magas).
        auto *scroll = new QScrollArea;
        scroll->setObjectName("slotFormScroll");
        scroll->setFrameShape(QFrame::NoFrame);
        scroll->setWidgetResizable(true);
        scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAsNeeded);   // végső esetben görgethető, nem vágódik le
        scroll->setWidget(slotForm_);
        scroll->setMinimumHeight(110);
        auto *vs = new QSplitter(Qt::Vertical);
        vs->setObjectName("clockSlotSplit");
        vs->setChildrenCollapsible(false);
        vs->setHandleWidth(7);
        vs->addWidget(slotsTop);
        vs->addWidget(scroll);
        vs->setStretchFactor(0, 1);
        vs->setStretchFactor(1, 1);
        const QByteArray saved = QSettings().value(QStringLiteral("scheduler/clockSlotSplit")).toByteArray();
        if (saved.isEmpty() || !vs->restoreState(saved)) vs->setSizes({1, 1});   // alapból fele-fele
        connect(vs, &QSplitter::splitterMoved, this, [vs] { QSettings().setValue(QStringLiteral("scheduler/clockSlotSplit"), vs->saveState()); });
        v->addWidget(vs, 1);
    }

    // Szabályok
    // A szabályok külön ablakban nyílnak (az Ütemező lapján nem férnek el); a beállítások azonnal érvényesek.
    auto *rulesToggle = new QPushButton;
    Access::free(rulesToggle);
    rulesToggle->setObjectName("rulesToggle");
    rulesToggle->setText(TR("Szabályok…"));
    rulesToggle->setToolTip(TR("Az ütemező szabályai (elválasztás, fix időpontok, folyam, sweeper, automatikus generálás) "
                               "külön ablakban"));
    // A gomb a sorok alatti gombsorba kerül (a „↓” után), így nem foglal külön sort.
    b->insertWidget(5, rulesToggle);
    auto *rulesDlg = new QDialog(this);
    rulesDlg->setObjectName("rulesDialog");
    rulesDlg->setWindowTitle(TR("Ütemező – szabályok"));
    rulesDlg->setModal(false);
    rulesDlg->setMinimumWidth(820);
    auto *dl = new QVBoxLayout(rulesDlg);
    dl->setContentsMargins(14, 12, 14, 12);
    dl->setSpacing(10);
    auto *rulesScroll = new QScrollArea;
    rulesScroll->setFrameShape(QFrame::NoFrame);
    rulesScroll->setWidgetResizable(true);
    rulesScroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    auto *rulesBody = new QWidget;
    rulesBody->setObjectName("rulesBody");
    rulesScroll->setWidget(rulesBody);
    dl->addWidget(rulesScroll, 1);
    auto *rulesClose = new QDialogButtonBox(QDialogButtonBox::Close);
    rulesClose->button(QDialogButtonBox::Close)->setText(TR("Bezárás"));
    connect(rulesClose, &QDialogButtonBox::rejected, rulesDlg, &QDialog::hide);
    dl->addWidget(rulesClose);
    connect(rulesToggle, &QPushButton::clicked, this, [rulesDlg, rulesBody] {
        if (!rulesDlg->isVisible()) {
            const QSize want(std::max(900, rulesBody->sizeHint().width() + 60), rulesBody->sizeHint().height() + 90);
            const QRect avail = rulesDlg->screen() ? rulesDlg->screen()->availableGeometry() : QRect(0, 0, 1280, 800);
            rulesDlg->resize(std::min(want.width(), avail.width() - 80), std::min(want.height(), avail.height() - 80));
        }
        rulesDlg->show();
        rulesDlg->raise();
        rulesDlg->activateWindow();
    });
    // A szabályok témák szerint, kártyákon: minden sor egy címke, a vezérlő és egy rövid magyarázat (a részletek a tippben).
    auto *rl = new QVBoxLayout(rulesBody);
    rl->setContentsMargins(0, 4, 10, 4);
    rl->setSpacing(12);
    auto section = [&](const QString &title, const QString &desc) {
        auto *card = new QFrame;
        card->setObjectName("rulesCard");
        auto *cv = new QVBoxLayout(card);
        cv->setContentsMargins(14, 10, 14, 12);
        cv->setSpacing(4);
        auto *t = new QLabel(title);
        t->setObjectName("rulesTitle");
        cv->addWidget(t);
        if (!desc.isEmpty()) {
            auto *d = new QLabel(desc);
            d->setObjectName("small");
            d->setWordWrap(true);
            d->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
            cv->addWidget(d);
        }
        cv->addSpacing(4);
        auto *g = new QGridLayout;
        g->setHorizontalSpacing(12);
        g->setVerticalSpacing(8);
        g->setColumnMinimumWidth(0, 170);
        g->setColumnStretch(2, 1);
        g->setProperty("rows", 0);
        cv->addLayout(g);
        rl->addWidget(card);
        return g;
    };
    auto row = [&](QGridLayout *g, const QString &label, QWidget *control, const QString &hint = QString()) {
        const int r = g->property("rows").toInt();
        g->setProperty("rows", r + 1);
        auto *l = new QLabel(label);
        l->setBuddy(control);
        g->addWidget(l, r, 0);
        g->addWidget(control, r, 1, Qt::AlignLeft);
        if (!hint.isEmpty()) {
            auto *h = new QLabel(hint);
            h->setObjectName("small");
            h->setWordWrap(true);
            h->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
            h->setMinimumWidth(180);
            g->addWidget(h, r, 2);
        }
        if (!control->toolTip().isEmpty()) l->setToolTip(control->toolTip());
    };
    auto hbox = [](std::initializer_list<QWidget *> ws) {
        auto *w = new QWidget;
        auto *h = new QHBoxLayout(w);
        h->setContentsMargins(0, 0, 0, 0);
        h->setSpacing(6);
        for (QWidget *x : ws) h->addWidget(x);
        h->addStretch(1);
        return w;
    };
    auto spinBox = [&](const QString &suffix, int max, const QString &key, const QString &def) {
        auto *s = new QSpinBox;
        s->setRange(0, max);
        s->setSuffix(suffix);
        s->setMinimumWidth(110);
        s->setValue(db_->setting(key, def).toInt());
        connect(s, &QSpinBox::valueChanged, this, [this, key](int v) { db_->setSetting(key, QString::number(v)); });
        return s;
    };

    // --- Ismétlés
    QGridLayout *gRep = section(TR("Ismétlés"), TR("Mennyi időnek kell eltelnie, mielőtt ugyanaz az előadó vagy ugyanaz a szám újra szólhat."));
    artistGap_ = spinBox(TR(" perc"), 1440, "artist_separation_min", "90");
    titleGap_ = spinBox(TR(" perc"), 10080, "title_separation_min", "240");
    row(gRep, TR("Előadó újra"), artistGap_, TR("legalább ennyi perc múlva"));
    row(gRep, TR("Szám újra"), titleGap_, TR("legalább ennyi perc múlva"));
    {
        // Előadók szétválasztása: „A and B” két előadó, mindkettőre külön számít az elválasztás; „&” egy előadó marad.
        auto *e = new QLineEdit(db_->setting("artist_separators", artists::defaultSeparators()));
        e->setObjectName("artistSeparators");
        e->setPlaceholderText(TR("nincs: az előadó mező egy előadó"));
        e->setToolTip(TR("Szóközzel elválasztva. „A and B” vagy „A feat. B” két előadó, és az „Előadó újra” mindkettőre külön "
                         "érvényes. Ami egy előadó marad, azt írd „&”-tel (például Simon & Garfunkel); a „&” csak akkor "
                         "választ el, ha ide felveszed."));
        e->setMinimumWidth(280);
        auto *reset = new QToolButton;
        reset->setText(TR("Alapérték"));
        auto *groupsBtn = new QToolButton;
        groupsBtn->setText(TR("Előadócsoportok…"));
        groupsBtn->setObjectName("artistGroupsButton");
        groupsBtn->setToolTip(TR("Zenekar és tagjai szólóban: egy csoport minden neve egy előadónak számít az „Előadó újra” időnél."));
        connect(groupsBtn, &QToolButton::clicked, this, [this] { ArtistGroupsDialog(db_, this).exec(); });
        auto *w = new QWidget;
        auto *h = new QHBoxLayout(w);
        h->setContentsMargins(0, 0, 0, 0);
        h->setSpacing(6);
        h->addWidget(e, 1);
        h->addWidget(reset);
        h->addWidget(groupsBtn);
        const int r = gRep->property("rows").toInt();
        gRep->setProperty("rows", r + 1);
        auto *l = new QLabel(TR("Előadók elválasztói"));
        l->setBuddy(e);
        l->setToolTip(e->toolTip());
        gRep->addWidget(l, r, 0);
        gRep->addWidget(w, r, 1, 1, 2);
        auto *hint = new QLabel(TR("ezek a szavak választanak szét egy előadó mezőt több előadóra (például „feat.”)"));
        hint->setObjectName("small");
        hint->setWordWrap(true);
        hint->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
        gRep->addWidget(hint, r + 1, 1, 1, 2);
        gRep->setProperty("rows", r + 2);
        connect(e, &QLineEdit::editingFinished, this, [this, e] { db_->setSetting("artist_separators", e->text().simplified()); });
        connect(reset, &QToolButton::clicked, this, [this, e] {
            e->setText(artists::defaultSeparators());
            db_->setSetting("artist_separators", e->text());
        });
    }

    // --- Zenei folyam
    QGridLayout *gFlow = section(TR("Zenei folyam"), TR("Hogyan kövessék egymást a számok. Ha nincs a szabálynak megfelelő jelölt, "
                                                        "az ütemező lazít rajta, nem marad üres hely."));
    auto *slowMax = spinBox(QString(), 5, "rule_slow_max", "0");
    slowMax->setSpecialValueText(TR("nincs szabály"));
    slowMax->setToolTip(TR("Legfeljebb ennyi lassú (1-es vagy 2-es energiájú) szám jöhet egymás után. 1: két lassú szám nem jöhet egymás után."));
    row(gFlow, TR("Lassú egymás után"), slowMax, TR("legfeljebb ennyi lassú (1–2-es energiájú) szám egymás után"));
    auto *jingleMax = spinBox(QString(), 10, "rule_jingle_max", "0");
    jingleMax->setObjectName("ruleJingleMax");
    jingleMax->setSpecialValueText(TR("nincs szabály"));
    jingleMax->setToolTip(TR("Jingle típusú elemek (promó, liner, sweeper): a kategóriából választottakból legfeljebb ennyi kerül egymás után, a többi kimarad.\n"
                             "A fix idejű elem, az óraséma konkrét eleme és a reklámblokk nem marad ki."));
    row(gFlow, TR("Jingle egymás után"), jingleMax, TR("legfeljebb ennyi jingle, promó vagy liner egymás után"));
    auto *jump = spinBox(QString(), 4, "rule_energy_jump", "0");
    jump->setSpecialValueText(TR("nincs szabály"));
    jump->setToolTip(TR("Két egymást követő szám energiája legfeljebb ennyivel térhet el (1: csak fokozatosan változik)"));
    row(gFlow, TR("Energiaugrás"), jump, TR("két szám energiája legfeljebb ennyit térhet el"));
    auto *bpmJump = spinBox(TR(" %"), 60, "rule_bpm_jump_pct", "0");
    bpmJump->setSpecialValueText(TR("nincs szabály"));
    bpmJump->setToolTip(TR("Két egymást követő szám tempója legfeljebb ennyi százalékkal térhet el (a fél- és dupla tempó egyezőnek számít)"));
    row(gFlow, TR("Tempóváltás"), bpmJump, TR("két szám tempója legfeljebb ennyi százalékkal térhet el"));
    {
        auto *keyRule = new QComboBox;
        keyRule->setObjectName("keyRule");
        keyRule->addItem(TR("nincs szabály"), 0);
        keyRule->addItem(TR("előnyben az illő"), 1);
        keyRule->addItem(TR("csak illő"), 2);
        keyRule->setCurrentIndex(std::clamp(db_->setting("rule_key", "0").toInt(), 0, 2));
        keyRule->setToolTip(TR("Harmonikus keverés a Camelot-kerék szerint: a következő szám hangneme az előzővel azonos, "
                               "szomszédos (8A → 7A, 9A) vagy a párhuzamos dúr/moll (8A → 8B) legyen.\n"
                               "Előnyben az illő: ha a soron következő számok között van illő, abból választ.\n"
                               "Csak illő: kötelező, és csak akkor lazít, ha egyáltalán nincs illő jelölt.\n"
                               "Az ismeretlen hangnemű szám mindenhez illik (Beállítások → Elemzés)."));
        row(gFlow, TR("Hangnem"), keyRule, TR("harmonikus keverés a Camelot-kerék szerint"));
        connect(keyRule, &QComboBox::activated, this, [this, keyRule] { db_->setSetting("rule_key", keyRule->currentData().toString()); });
    }
    {
        auto *vocalMax = new QComboBox;
        vocalMax->setObjectName("vocalRule");
        vocalMax->addItem(TR("nincs szabály"), 0);
        for (int n = 1; n <= 6; ++n) vocalMax->addItem(TR("legfeljebb %1").arg(n), n);
        vocalMax->setCurrentIndex(std::max(0, vocalMax->findData(db_->setting("rule_vocal_max", "0").toInt())));
        vocalMax->setToolTip(TR("Férfi, női, együttes és vegyes ének egyaránt: legfeljebb ennyi azonos jön egymás után. A nem "
                                "ismert és az instrumentális szám nem számít bele, és nem is szakítja meg a sorozatot. Az ének "
                                "az elemszerkesztőben vagy a hangtár jobb klikkes menüjében állítható."));
        row(gFlow, TR("Azonos ének egymás után"), vocalMax, TR("férfi, női, együttes vagy vegyes ének"));
        connect(vocalMax, &QComboBox::activated, this, [this, vocalMax] { db_->setSetting("rule_vocal_max", vocalMax->currentData().toString()); });
    }
    {
        auto *genreMax = new QComboBox;
        genreMax->setObjectName("genreRule");
        genreMax->addItem(TR("nincs szabály"), 0);
        for (int n = 1; n <= 6; ++n) genreMax->addItem(TR("legfeljebb %1").arg(n), n);
        genreMax->setCurrentIndex(std::max(0, genreMax->findData(db_->setting("rule_genre_max", "0").toInt())));
        genreMax->setToolTip(TR("Legfeljebb ennyi azonos műfajú zene jön egymás után. A műfaj nélküli szám nem számít bele, és nem is "
                                "szakítja meg a sorozatot. A műfaj a fájl címkéjéből jön az importáláskor, és az elemszerkesztőben vagy a "
                                "hangtár jobb klikkes menüjében (Műfaj beállítása…) állítható."));
        row(gFlow, TR("Azonos műfaj egymás után"), genreMax, TR("a fájl címkéjéből vagy az elemszerkesztőből"));
        connect(genreMax, &QComboBox::activated, this, [this, genreMax] { db_->setSetting("rule_genre_max", genreMax->currentData().toString()); });
    }

    // --- Fix időpontok
    QGridLayout *gFix = section(TR("Fix időpontok"), TR("Mi történjen a fix idejű elemeknél (például hírek az óra elején), ha a playlist "
                                                        "nem érne oda pontosan."));
    policy_ = new QComboBox;
    policy_->addItem(TR("a szóló elemet kiúsztatja"), "fade");
    policy_->addItem(TR("megvárja a szóló elem végét"), "wait");
    policy_->setCurrentIndex(std::max(0, policy_->findData(db_->setting("fixed_time_policy", "fade"))));
    row(gFix, TR("Fix időpontkor"), policy_, TR("pontos kezdés (kiúsztatás) vagy a szóló elem kivárása"));
    fixAdjust_ = new QComboBox;
    fixAdjust_->addItem(TR("kézzel (csak jelzi)"), "manual");
    fixAdjust_->addItem(TR("automatikus kitöltés"), "fill");
    fixAdjust_->addItem(TR("automatikus kitöltés, rövidítés és csere"), "both");
    fixAdjust_->setToolTip(TR("Automata üzemmódban, a fix idejű elem előtt legfeljebb 30 perccel, ha a playlist nem érne oda pontosan (a „Kitöltés pontossága” tűrésén belül). Automatikus kitöltés: hiánynál elemet tesz be, a listából semmit nem vesz ki; ha nincs pontosan illő, a betett elem a fix pontnál kiúszik. Kitöltés, rövidítés és csere: hiánynál és túllógásnál is lecserélhet egy-két, az ütemező által betett zenét úgy, hogy a fix pont előtti szám végigszóljon; ez adja a legpontosabb érkezést. Kézzel betett elemhez nem nyúl."));
    fixAdjust_->setCurrentIndex(std::max(0, fixAdjust_->findData(db_->setting("fix_adjust", "manual"))));
    row(gFix, TR("Fix pontok igazítása"), fixAdjust_, TR("automata módban a fix pont előtt legfeljebb 30 perccel"));
    {
        // Időnyújtás: a fix pont előtti zenék tempója
        auto *on = new QCheckBox(TR("Bekapcsolva"));
        on->setObjectName("stretchOn");
        on->setToolTip(TR("A fix pont előtti zenéket egy kicsit gyorsabban vagy lassabban játssza le, változatlan hangmagassággal, hogy a fix pont pontosan jöjjön. "
                          "A mérték a szám indulásáig frissül, a már szóló számon nem változtat. Soft pontnál csak az ablakon kívüli eltérésre nyújt. "
                          "Az Auto igazítás főkapcsolója ezt is kikapcsolja."));
        auto *pct = new QSpinBox;
        pct->setObjectName("stretchPct");
        pct->setRange(1, 6);
        pct->setPrefix(QStringLiteral("± "));
        pct->setSuffix(TR(" %"));
        auto *songs = new QSpinBox;
        songs->setObjectName("stretchSongs");
        songs->setRange(1, 6);
        songs->setSuffix(TR(" zenén"));
        auto *use = new QComboBox;
        use->setObjectName("stretchUse");
        use->addItem(TR("csak a maradék eltérésre"), QStringLiteral("rest"));
        use->addItem(TR("előbb nyújt, csere csak ha kell"), QStringLiteral("first"));
        use->setToolTip(TR("Csak a maradékra: előbb a kitöltés és a csere dolgozik, a nyújtás a végén simít. Előbb nyújt: amíg a megengedett mérték elég, "
                           "nem cserél és nem hagy ki semmit."));
        for (QWidget *w : {static_cast<QWidget *>(pct), static_cast<QWidget *>(songs)}) w->setMinimumWidth(110);
        row(gFix, TR("Időnyújtás"), on, TR("tempó, a hangmagasság nem változik; jingle, reklám, beszéd nem nyúlik"));
        row(gFix, TR("Nyújtás legfeljebb"), pct, TR("zenénként; 3 % egy 4 perces számon kb. 7 mp, 3 % fölött már hallható lehet"));
        row(gFix, TR("Nyújtás elosztása"), songs, TR("a fix pont előtti utolsó ennyi zenén"));
        row(gFix, TR("Mire használja"), use, TR("a „Fix pontok igazítása” mellett"));
        connect(on, &QCheckBox::toggled, this, [=, this](bool v) {
            for (QWidget *w : {static_cast<QWidget *>(pct), static_cast<QWidget *>(songs), static_cast<QWidget *>(use)}) w->setEnabled(v);
        });
        refreshStretch_ = [=, this] {
            const QSignalBlocker b1(on), b2(pct), b3(songs);
            on->setChecked(db_->setting("stretch_on", "0") == QLatin1String("1"));
            pct->setValue(db_->setting("stretch_pct", "3").toInt());
            songs->setValue(db_->setting("stretch_songs", "3").toInt());
            use->setCurrentIndex(std::max(0, use->findData(db_->setting("stretch_use", "rest"))));
            for (QWidget *w : {static_cast<QWidget *>(pct), static_cast<QWidget *>(songs), static_cast<QWidget *>(use)}) w->setEnabled(on->isChecked());
        };
        refreshStretch_();
        connect(on, &QCheckBox::toggled, this, [this](bool v) { db_->setSetting("stretch_on", v ? "1" : "0"); });
        connect(pct, &QSpinBox::valueChanged, this, [this](int v) { db_->setSetting("stretch_pct", QString::number(v)); });
        connect(songs, &QSpinBox::valueChanged, this, [this](int v) { db_->setSetting("stretch_songs", QString::number(v)); });
        connect(use, &QComboBox::activated, this, [this, use] { db_->setSetting("stretch_use", use->currentData().toString()); });
    }
    fixCategory_ = new QComboBox;
    reloadFixCategories();
    row(gFix, TR("Kitöltés ebből"), fixCategory_, TR("ebből a kategóriából tesz be számot, ha hiány van"));
    auto *tol = new QSpinBox;
    tol->setRange(0, 120);
    tol->setPrefix(QStringLiteral("± "));
    tol->setSuffix(TR(" mp"));
    tol->setMinimumWidth(110);
    tol->setValue(db_->setting("fill_tolerance_s", "15").toInt());
    tol->setToolTip(TR("Az ütemező a kitöltés utolsó 1–3 elemét együtt választja ki úgy, hogy a fix pontig hátralévő időtől "
                       "legfeljebb ennyivel térjenek el (ha van ilyen összeállítás)."));
    row(gFix, TR("Kitöltés pontossága"), tol, TR("ennyi eltérés még pontosnak számít"));
    connect(tol, &QSpinBox::valueChanged, this, [this](int v) { db_->setSetting("fill_tolerance_s", QString::number(v)); });
    {
        // Hiány a fix pont előtt: egy dallal kitölti, kis túllógással.
        auto *gap = new QCheckBox(TR("Hiány esetén egy dallal kitölti"));
        gap->setObjectName("gapFill");
        gap->setChecked(db_->setting("fix_gap_fill", "0") == QLatin1String("1"));
        gap->setToolTip(TR("Automata üzemmódban: ha a fix idejű elem előtt csend lenne, a „Kitöltés ebből” kategóriából "
                           "betesz egy számot, amely kitölti a hiányt. Csak a hiányt tölti ki: a fix időpontban kiúszik (a soft "
                           "pontnál is), és a listából semmit nem szorít ki, akármilyen hosszú. Előbb a beállított értéken "
                           "belül túllógók közül választ; ha nincs ilyen, a legkisebb túllógásút teszi be. Az „igazítás” "
                           "beállítástól függetlenül is működik."));
        auto *overLabel = new QLabel(TR("lehetőleg legfeljebb ennyivel hosszabb"));
        auto *over = new QSpinBox;
        over->setRange(0, 300);
        over->setSuffix(TR(" mp"));
        over->setValue(db_->setting("fix_gap_over_s", "20").toInt());
        overLabel->setBuddy(over);
        over->setEnabled(gap->isChecked());
        const int r = gFix->property("rows").toInt();
        gFix->setProperty("rows", r + 1);
        gFix->addWidget(hbox({gap, overLabel, over}), r, 0, 1, 3);
        connect(gap, &QCheckBox::toggled, this, [this, over](bool on) {
            db_->setSetting("fix_gap_fill", on ? "1" : "0");
            over->setEnabled(on);
        });
        connect(over, &QSpinBox::valueChanged, this, [this](int v) { db_->setSetting("fix_gap_over_s", QString::number(v)); });
    }

    {
        // Főkapcsoló: kikapcsolva semmit nem szúr be és nem vesz ki (a hard és a soft pontoknál sem), csak jelez.
        auto *fixAuto = new QCheckBox(TR("bekapcsolva"));
        fixAuto->setObjectName("fixAutoSetting");
        fixAuto->setChecked(db_->setting("fix_auto_enabled", "1") != QLatin1String("0"));
        fixAuto->setToolTip(TR("A fix pontok automatikus igazításának főkapcsolója (kitöltés, rövidítés, csere; a hard és a soft "
                               "pontoknál is). Kikapcsolva a program semmit nem szúr be és nem vesz ki, csak jelzi az eltérést. "
                               "Tartós: kikapcsolva marad, amíg vissza nem kapcsolják. Ugyanez a playlist fejlécében, a "
                               "Lejátszás menüben, MIDI-ről és a böngészős távvezérlőből."));
        row(gFix, TR("Automatikus igazítás"), fixAuto, TR("főkapcsoló; kikapcsolva csak jelzi az eltérést"));
        connect(fixAuto, &QCheckBox::toggled, this, [this](bool on) { emit fixAutoToggled(on); });
        auto *follow = new QComboBox;
        follow->setObjectName("fixAutoFollow");
        follow->addItem(TR("kézi kapcsoló"), QStringLiteral("0"));
        follow->addItem(TR("az üzemmódot követi"), QStringLiteral("1"));
        follow->setCurrentIndex(db_->fixAutoFollows() ? 1 : 0);
        follow->setToolTip(TR("„Az üzemmódot követi”: Automata módban mindig be van kapcsolva, Live Assist és Manuális módban ki, mert ott "
                              "a műsorvezető irányít. A playlist gombjával ilyenkor is átkapcsolható, de csak a következő módváltásig. "
                              "„Kézi kapcsoló”: a fenti kapcsoló dönt, módváltáskor nem változik."));
        row(gFix, TR("Az igazítás kapcsolása"), follow, TR("Automata módban be, Live Assist és Manuális módban ki"));
        fixAuto->setEnabled(follow->currentIndex() == 0);
        connect(follow, &QComboBox::activated, this, [this, follow, fixAuto] {
            db_->setSetting("fix_auto_follow", follow->currentData().toString());
            fixAuto->setEnabled(follow->currentIndex() == 0);
            emit fixAutoFollowChanged();
        });
    }

    // --- Túllógás a HARD pont előtt
    QGridLayout *gOver = section(TR("Túllógás a HARD pont előtt"),
                                 TR("A lejátszás pillanatában dönt: ami a HARD fix pontig (például hírek :00-kor) már el sem indulna, "
                                    "azt kihagyja; az utolsó, belelógó zenét csak akkor hagyja meg, ha elég nagy része elszól. Így a "
                                    "hard pont nem vág el egy épp elkezdett számot. A SOFT pontokra nem vonatkozik."));
    {
        auto *on = new QCheckBox(TR("bekapcsolva"));
        on->setObjectName("hardOverrun");
        on->setChecked(db_->setting("hard_overrun", "1") != QLatin1String("0"));
        on->setToolTip(TR("A hard pontig el nem induló sorok áthúzva látszanak a playlistben (élőben frissül). Kihagyni csak "
                          "automata módban hagyja ki őket, amikor sorra kerülnének, és csak ha az Automatikus igazítás be van "
                          "kapcsolva; különben csak jelzi."));
        row(gOver, TR("Előre jelzi és kihagyja"), on, TR("áthúzva jelzi; automata módban ki is hagyja"));
        auto *keep = new QSpinBox;
        keep->setObjectName("hardKeepPct");
        keep->setRange(50, 100);
        keep->setPrefix(TR("legalább "));
        keep->setSuffix(TR(" %-a elszól"));
        keep->setMinimumWidth(170);
        keep->setValue(std::clamp(db_->setting("hard_keep_pct", "70").toInt(), 50, 100));
        keep->setToolTip(TR("Az utolsó, a hard pontba belelógó zene akkor marad, ha legalább ennyi része elszól (a hard pont "
                            "kiúsztatja). Különben kimarad, és a helyére töltelék kerül. Csak a zenékre vonatkozik: jingle, "
                            "reklám és kézzel betett elem nem marad ki emiatt."));
        row(gOver, TR("Az utolsó zene marad, ha"), keep, TR("különben kimarad, és töltelék kerül a helyére"));
        auto *filler = new QComboBox;
        filler->setObjectName("hardFiller");
        filler->addItem(TR("mint a „Kitöltés ebből”"), QStringLiteral("0"));
        for (const Category &c : db_->itemCategories()) filler->addItem(c.label(), QString::number(c.id));
        filler->setCurrentIndex(std::max(0, filler->findData(db_->setting("hard_filler_category", "0"))));
        filler->setToolTip(TR("Ha az utolsó zene kimarad, ebből a kategóriából tesz be olyan elemet (például instrumentális "
                              "alapot), amely a hard pontig hátralévő időt a legjobban kitölti; a hard pont kiúsztathatja."));
        row(gOver, TR("Töltelék ebből"), filler, TR("a hátralévő időt legjobban kitöltő elem; a hard pont kiúsztathatja"));
        auto *early = new QSpinBox;
        early->setObjectName("hardEarlyS");
        early->setRange(0, 60);
        early->setPrefix(TR("legfeljebb "));
        early->setSuffix(TR(" mp-cel"));
        early->setMinimumWidth(150);
        early->setValue(std::clamp(db_->setting("hard_early_s", "20").toInt(), 0, 60));
        early->setToolTip(TR("Ha a hard pontig már csak ennyi idő van, és nem indul semmi, a hard pont ennyivel korábban "
                             "indul (csend helyett). Ha több idő van hátra, és nincs töltelék, az utolsó zene marad, és a hard "
                             "pont kiúsztatja."));
        row(gOver, TR("A hard pont korábban indulhat"), early, TR("ha ennyinél kevesebb idő maradna"));
        auto *ads = new QCheckBox(TR("reklám nem marad ki"));
        ads->setObjectName("adsNeverDrop");
        ads->setChecked(db_->setting("ads_never_drop", "1") != QLatin1String("0"));
        ads->setToolTip(TR("A fix pontok igazítása, a túllógás szabálya és a „Kihagyás a fix pontig” reklámot (és a reklámblokk "
                           "jingléit) soha nem hagy ki és nem vág el: ami a HARD pont előtt már nem szólna végig, az a hard pont "
                           "utánra kerül, és ott szól le. A Reklám oldal „késve már nem kerül adásba” beállítása ettől "
                           "függetlenül érvényes."));
        row(gOver, TR("Reklám"), ads, TR("a HARD pont utánra kerül, nem marad ki"));
        connect(ads, &QCheckBox::toggled, this, [this](bool v) { db_->setSetting("ads_never_drop", v ? "1" : "0"); });
        connect(on, &QCheckBox::toggled, this, [this](bool v) { db_->setSetting("hard_overrun", v ? "1" : "0"); });
        connect(keep, &QSpinBox::valueChanged, this, [this](int v) { db_->setSetting("hard_keep_pct", QString::number(v)); });
        connect(filler, &QComboBox::activated, this, [this, filler] { db_->setSetting("hard_filler_category", filler->currentData().toString()); });
        connect(early, &QSpinBox::valueChanged, this, [this](int v) { db_->setSetting("hard_early_s", QString::number(v)); });
    }

    // --- Soft fix pontok
    QGridLayout *gSoft = section(TR("Soft fix pontok"),
                                 TR("Az óra SOFT-ra állított fix pontjai (például reklámblokk :20-kor és :40-kor) nem vágják el a szóló "
                                    "számot, és nem kell pontosan érkezniük. Az ablakon belül a program nem nyúl a listához: a blokk "
                                    "az előtte szóló elem végén indul, akár korábban is."));
    {
        // Két oldal: korábban (bármennyivel is lehet: a pont soha nem vár) és később. A régi „soft_window_min” mindkettő alapja.
        const QString both = db_->setting("soft_window_min", "2");
        auto *early = new QComboBox;
        early->setObjectName("softEarly");
        early->addItem(TR("bármennyivel (soha nem vár)"), ClockTrans::kSoftAny);
        for (int m = 0; m <= 10; ++m) early->addItem(TR("legfeljebb %1 perccel").arg(m), m);
        early->setCurrentIndex(std::max(0, early->findData(std::min(db_->setting("soft_early_min", both).toInt(), int(ClockTrans::kSoftAny)))));
        early->setToolTip(TR("Ha a lista hamarabb ér a soft fix ponthoz, a pont ennyivel korábban már indulhat (az előtte szóló elem "
                             "végén), kitöltés nélkül. „Bármennyivel”: a soft pont soha nem vár, nem lesz előtte csend. Ezen túl a "
                             "pont vár, vagy a „Hiány esetén egy dallal kitölti” tölt ki. Az óra szlotja felülírhatja."));
        row(gSoft, TR("Korábban indulhat"), early, TR("ha a lista hamarabb elfogy; az óra szlotja felülírhatja"));
        connect(early, &QComboBox::activated, this, [this, early] { db_->setSetting("soft_early_min", early->currentData().toString()); });
        auto *win = new QSpinBox;
        win->setObjectName("softWindow");
        win->setRange(0, 10);
        win->setPrefix(TR("legfeljebb "));
        win->setSuffix(TR(" perccel"));
        win->setMinimumWidth(150);
        win->setValue(std::clamp(db_->setting("soft_late_min", both).toInt(), 0, 10));
        win->setToolTip(TR("Ennyivel érkezhet később a lista a soft fix ponthoz: ezen belül nincs rövidítés vagy csere, a pont a szóló "
                           "elem végén indul. Ezen túl az „Ablakon kívül” beállítás dönt. Az óra szlotja felülírhatja."));
        row(gSoft, TR("Később indulhat"), win, TR("ezen belül nem igazít; az óra szlotja felülírhatja"));
        connect(win, &QSpinBox::valueChanged, this, [this](int v) { db_->setSetting("soft_late_min", QString::number(v)); });
        auto *how = new QComboBox;
        how->setObjectName("softAdjust");
        how->addItem(TR("nincs igazítás"), "none");
        how->addItem(TR("csak rövidítés"), "shorten");
        how->addItem(TR("mint a hard pontok"), "hard");
        how->setCurrentIndex(std::max(0, how->findData(db_->setting("soft_adjust", "shorten"))));
        how->setToolTip(TR("Ha a lista az ablakon túl késne: „csak rövidítés” – azt az egy ütemezett zenét veszi ki, amely nélkül a "
                           "legközelebb ér a célhoz (kézzel betett elemhez nem nyúl, számot nem tesz be); „mint a hard pontok” – a "
                           "„Fix pontok igazítása” beállítás szerint; „nincs igazítás” – csak jelzi. Ha az ablakon túl korán érne "
                           "oda (csend lenne), a „Hiány esetén egy dallal kitölti” dönt."));
        row(gSoft, TR("Ablakon kívül"), how, TR("ha az ablakon túl késne"));
        connect(how, &QComboBox::activated, this, [this, how] { db_->setSetting("soft_adjust", how->currentData().toString()); });
    }

    // --- Generálás és sweeper
    QGridLayout *gGen = section(TR("Generálás és sweeper"), QString());
    autoGen_ = new QCheckBox(TR("bekapcsolva"));
    autoGen_->setToolTip(TR("Percenként ellenőrzi, és előre elkészíti a hiányzó órák playlistjét"));
    autoGen_->setChecked(db_->setting("auto_generate", "1") == "1");
    row(gGen, TR("Automatikus generálás"), autoGen_, TR("elkészíti a hiányzó órák playlistjét; a kész órákhoz nem nyúl"));
    auto *genMode = new QComboBox;
    genMode->setObjectName("generateMode");
    genMode->addItem(TR("folyamatosan"), "ahead");
    genMode->addItem(TR("naponta, megadott időben"), "daily");
    genMode->setToolTip(TR("Folyamatosan: percenként ellenőrzi, és mindig legalább a beállított óraszámot tartja előre.\n"
                           "Naponta: a megadott időben a következő teljes nap (vagy napok) minden óráját elkészíti. Ha a gép akkor nem "
                           "ment, a következő induláskor pótolja. Ha a lista közben elfogyna, a következő óra magától elkészül."));
    row(gGen, TR("Mikor generáljon"), genMode);
    ahead_ = spinBox(TR(" óra"), 168, "generate_ahead_hours", "24");
    ahead_->setMinimum(1);
    ahead_->setToolTip(TR("Az automatikus generálás legalább ennyi órányi műsort tart a playlistben: az óra szerint a "
                          "következő órákat, és ha a lista rövidebb (például a lejátszás az óra elé szaladt), a lista "
                          "utolsó órája utániakat is."));
    row(gGen, TR("Előre"), ahead_, TR("legalább ennyi órányi műsor legyen a playlistben"));
    auto *genAt = new QTimeEdit;
    genAt->setObjectName("generateAt");
    genAt->setDisplayFormat("HH:mm");
    genAt->setMinimumWidth(110);
    row(gGen, TR("Generálás ideje"), genAt, TR("minden nap ekkor készül el a következő napok műsora"));
    auto *genDays = new QSpinBox;
    genDays->setObjectName("generateDays");
    genDays->setRange(1, 7);
    genDays->setSuffix(TR(" nap"));
    genDays->setMinimumWidth(110);
    row(gGen, TR("Napok száma"), genDays, TR("ennyi teljes napra, holnaptól számítva"));
    refreshGen_ = [=, this] {
        const QSignalBlocker b1(genMode), b2(genAt), b3(genDays), b4(autoGen_), b5(ahead_);
        const bool daily = Scheduler::dailyMode(db_);
        genMode->setCurrentIndex(daily ? 1 : 0);
        genAt->setTime(Scheduler::dailyAt(db_));
        genDays->setValue(Scheduler::dailyDays(db_));
        autoGen_->setChecked(db_->setting("auto_generate", "1") == "1");
        ahead_->setValue(db_->setting("generate_ahead_hours", "24").toInt());
        // Csak a választott mód sorai látszanak.
        for (int i = 0; i < gGen->count(); ++i) {
            int r, c, rs, cs;
            gGen->getItemPosition(i, &r, &c, &rs, &cs);
            QWidget *w = gGen->itemAt(i)->widget(), *key = nullptr;
            if (auto *k = gGen->itemAtPosition(r, 1)) key = k->widget();
            if (w && key == ahead_) w->setVisible(!daily);
            else if (w && (key == genAt || key == genDays)) w->setVisible(daily);
        }
    };
    refreshGen_();
    connect(genMode, &QComboBox::activated, this, [this, genMode] {
        db_->setSetting("generate_mode", genMode->currentData().toString());
        refreshGen_();
    });
    connect(genAt, &QTimeEdit::editingFinished, this, [this, genAt] {
        const QString v = genAt->time().toString("HH:mm");
        if (v != Scheduler::dailyAt(db_).toString("HH:mm")) db_->setSetting("generate_at", v);
    });
    connect(genDays, &QSpinBox::valueChanged, this, [this](int v) { db_->setSetting("generate_days", QString::number(v)); });
    {
        auto *sweepIntro = new QComboBox;
        sweepIntro->setObjectName("sweeperIntroOnly");
        sweepIntro->addItem(TR("csak intróra fekszik rá"), "1");
        sweepIntro->addItem(TR("kimarad, ha nem fér az intróra"), "2");
        sweepIntro->addItem(TR("mindig ráfekszik a szám elejére"), "0");
        sweepIntro->setToolTip(TR("Csak intróra: a sweeper csak akkor fekszik rá a szám elejére, ha a számnak van intrója (az "
                                  "elemszerkesztőben vagy a mix editorban megjelölve), és a sweeper belefér; különben önállóan, a szám "
                                  "előtt szól, így nem beszél bele az énekbe. A saját outro jelölővel rendelkező rövid elemre (legfeljebb 30 mp) is ez "
                                  "érvényes: intró nélküli szám csak a végén indul. Mindig: intró nélküli számra is ráfekszik.")
                               + QLatin1Char('\n')
                               + TR("Kimarad: csak zene elé kerül, és csak akkor, ha teljes hosszában elfér a szám intrója alatt; a kategóriából "
                                    "olyat választ, amelyik belefér. Ha nincs ilyen, vagy jingle, reklám jön, a sweeper kimarad, önállóan sem szól."));
        sweepIntro->setCurrentIndex(std::max(0, sweepIntro->findData(db_->setting("sweeper_intro_only", "1"))));
        row(gGen, TR("Sweeper"), sweepIntro, TR("ne beszéljen bele az énekbe"));
        connect(sweepIntro, &QComboBox::activated, this, [this, sweepIntro] { db_->setSetting("sweeper_intro_only", sweepIntro->currentData().toString()); });
        auto *align = new QComboBox;
        align->setObjectName("sweeperAlign");
        align->addItem(TR("a szám elején indul"), "start");
        align->addItem(TR("az intró végén ér véget"), "intro_end");
        align->setToolTip(TR("Az intró végén: a sweeper annyival később indul, hogy pontosan az ének kezdetén érjen véget (például 15 mp-es intró és 4 mp-es "
                             "sweeper: a szám kezdete után 11 mp-cel). Számonként és sweeperenként magától számolja, az elemszerkesztő intró jelölőjéből. "
                             "Ha a sweeper hosszabb az intrónál, a fenti beállítás dönt (önállóan szól, kimarad, vagy a szám elején indul). "
                             "A Mix editorban kézzel elhúzott sweeper ott marad, ahová húzták."));
        align->setCurrentIndex(std::max(0, align->findData(db_->setting("sweeper_align", "start"))));
        row(gGen, TR("Sweeper helye"), align, TR("az intrón belül"));
        connect(align, &QComboBox::activated, this, [this, align] { db_->setSetting("sweeper_align", align->currentData().toString()); });
    }

    // --- Napszakok
    QGridLayout *gDay = section(TR("Napszakok"), TR("Az elemek napszakai a hangtárban (jobb gomb → Napszakok…) vagy az elemszerkesztőben "
                                                    "állíthatók. Az Éjjel 0 órakor kezdődik."));
    {
        const QVector<int> starts = Scheduler::daypartStarts(db_);
        QVector<QSpinBox *> hours;
        for (int p = 1; p < Scheduler::kDayparts; ++p) {
            auto *h = new QSpinBox;
            h->setRange(0, 24);
            h->setSuffix(TR(" óra"));
            h->setMinimumWidth(110);
            h->setValue(starts[p]);
            h->setToolTip(TR("Az Éjjel 0 órakor kezdődik. Az elemek napszakai a hangtárban (jobb gomb → Napszakok…) "
                             "vagy az elemszerkesztőben állíthatók."));
            row(gDay, Scheduler::daypartName(p), h, TR("ekkor kezdődik"));
            hours << h;
        }
        for (QSpinBox *h : hours)
            connect(h, &QSpinBox::valueChanged, this, [this, hours] {
                QStringList parts{QStringLiteral("0")};
                for (QSpinBox *x : hours) parts << QString::number(x->value());
                db_->setSetting("daypart_starts", parts.join(QLatin1Char(',')));
            });
    }
    rl->addStretch(1);
    connect(fixAdjust_, &QComboBox::activated, this, [this] { db_->setSetting("fix_adjust", fixAdjust_->currentData().toString()); });
    connect(fixCategory_, &QComboBox::activated, this, [this] { db_->setSetting("fix_fill_category", fixCategory_->currentData().toString()); });
    connect(db_, &Database::categoriesChanged, this, &SchedulerPage::reloadFixCategories);
    connect(policy_, &QComboBox::activated, this, [this] { db_->setSetting("fixed_time_policy", policy_->currentData().toString()); });
    connect(autoGen_, &QCheckBox::toggled, this, [this](bool on) { db_->setSetting("auto_generate", on ? "1" : "0"); });

    connect(clock_, &QComboBox::activated, this, [this] { reloadClocks(clock_->currentData().toInt()); });
    connect(add, &QPushButton::clicked, this, [this] {
        QString name = TR("Új séma");
        for (int n = 2; !db_->addClock(name, "#5cb0ff"); ++n) {
            name = TR("Új séma %1").arg(n);
            if (n > 50) return;
        }
        for (const Clock &c : db_->clocks())
            if (c.name == name) reloadClocks(c.id);
        clockName_->setFocus();
        clockName_->selectAll();
    });
    connect(copy, &QPushButton::clicked, this, [this] {
        const int id = currentClockId();
        if (!id) return;
        const int made = db_->duplicateClock(id, clockName_->text() + TR(" másolata"));
        if (made) reloadClocks(made);
        else emit message(TR("Már van ilyen nevű másolat; nevezd át előbb."));
    });
    connect(del, &QPushButton::clicked, this, [this] {
        const int id = currentClockId();
        if (!id) return;
        if (QMessageBox::question(this, TR("Óraséma törlése"),
                                  TR("Törlöd a(z) „%1” órasémát? A heti rácsból is kikerül.").arg(clockName_->text()),
                                  QMessageBox::Yes | QMessageBox::No, QMessageBox::No) != QMessageBox::Yes)
            return;
        db_->deleteClock(id);        // a rácsból is kikerül
        emit message(TR("A séma törölve, a heti rácsból is kikerült."));
    });
    auto saveClock = [this] {
        const int id = currentClockId();
        if (!id || loading_) return;
        const QString name = clockName_->text().trimmed();
        if (name.isEmpty()) return;
        QString err;
        if (!db_->updateClock(id, name, clockColor_->currentData().toString(), &err)) emit message(err);
    };
    connect(clockName_, &QLineEdit::editingFinished, this, saveClock);
    connect(clockColor_, &QComboBox::activated, this, saveClock);

    connect(slotTable_, &QTableWidget::currentCellChanged, this, [this] { showSlot(); });
    connect(addSlot, &QPushButton::clicked, this, [this] {
        const int id = currentClockId();
        if (!id) {
            emit message(TR("Előbb hozz létre egy órasémát az „Új” gombbal."));
            return;
        }
        const QVector<Category> cats = db_->itemCategories();
        if (cats.isEmpty()) {
            emit message(TR("Előbb hozz létre kategóriát a hangtárban."));
            return;
        }
        ClockSlot s;
        s.clockId = id;
        s.type = "category";
        // Az új elem alapból az előző elem kategóriáját kapja.
        s.categoryId = slots_.isEmpty() || !slots_.last().categoryId ? cats.first().id : slots_.last().categoryId;
        reloadSlots(db_->addSlot(s));
    });
    connect(delSlot, &QPushButton::clicked, this, &SchedulerPage::deleteSlots);
    connect(up, &QPushButton::clicked, this, [this] { moveSlot(-1); });
    connect(down, &QPushButton::clicked, this, [this] { moveSlot(1); });

    connect(slotWeights_, &QPushButton::clicked, this, &SchedulerPage::editWeights);
    connect(injectBtn_, &QPushButton::clicked, this, &SchedulerPage::editInjects);
    connect(slotType_, &QComboBox::activated, this, &SchedulerPage::applySlot);
    connect(slotCategory_, &QComboBox::activated, this, &SchedulerPage::applySlot);
    connect(slotCount_, &QSpinBox::valueChanged, this, &SchedulerPage::applySlot);
    connect(slotFixed_, &QCheckBox::toggled, this, &SchedulerPage::applySlot);
    connect(slotFixMode_, &QComboBox::activated, this, &SchedulerPage::applySlot);
    connect(slotSoftWin_, &QComboBox::activated, this, &SchedulerPage::applySlot);
    connect(slotSoftEarly_, &QComboBox::activated, this, &SchedulerPage::applySlot);
    connect(slotUpToFit_, &QCheckBox::toggled, this, &SchedulerPage::applySlot);
    connect(slotOwnOnly_, &QCheckBox::toggled, this, &SchedulerPage::applySlot);
    connect(slotDrop_, &QComboBox::activated, this, &SchedulerPage::applySlot);
    connect(slotAdBlock_, &QSpinBox::valueChanged, this, &SchedulerPage::applySlot);
    connect(slotAdGroup_, &QComboBox::activated, this, &SchedulerPage::applySlot);
    connect(slotBack_, &QCheckBox::toggled, this, &SchedulerPage::applySlot);
    connect(slotEnergyMin_, &QComboBox::activated, this, &SchedulerPage::applySlot);
    connect(slotEnergyMax_, &QComboBox::activated, this, &SchedulerPage::applySlot);
    connect(slotTime_, &QTimeEdit::timeChanged, this, &SchedulerPage::applySlot);
    connect(slotPick_, &QPushButton::clicked, this, &SchedulerPage::pickItem);
    connect(slotNote_, &QLineEdit::editingFinished, this, &SchedulerPage::applySlot);
    connect(slotHookCount_, &QSpinBox::valueChanged, this, &SchedulerPage::applySlot);
    connect(slotHookLen_, &QSpinBox::valueChanged, this, &SchedulerPage::applySlot);
    connect(slotHookMarked_, &QCheckBox::toggled, this, &SchedulerPage::applySlot);
    connect(slotHookUnique_, &QCheckBox::toggled, this, &SchedulerPage::applySlot);
    connect(slotHookPick_, &QComboBox::currentIndexChanged, this, &SchedulerPage::applySlot);
    connect(slotHookWindow_, &QSpinBox::valueChanged, this, &SchedulerPage::applySlot);
    connect(slotHookSkip_, &QSpinBox::valueChanged, this, &SchedulerPage::applySlot);
    for (int k = 0; k < 3; ++k)
        connect(slotHookSrc_[k], &QComboBox::activated, this, [this, k] {
            if (slotHookSrc_[k]->currentData().toInt() == kPickHookItem) pickHookItem(k);
            else applySlot();
        });
    connect(slotSweeper_, &QComboBox::activated, this, &SchedulerPage::applySlot);
    connect(slotSweeperDuck_, &QDoubleSpinBox::valueChanged, this, &SchedulerPage::applySlot);
    connect(slotTransIn_, &QButtonGroup::idClicked, this, &SchedulerPage::applySlot);
    connect(slotTransOut_, &QButtonGroup::idClicked, this, &SchedulerPage::applySlot);
    connect(slotTransAlign_, &QComboBox::activated, this, &SchedulerPage::applySlot);
    connect(slotTransDuck_, &QDoubleSpinBox::valueChanged, this, &SchedulerPage::applySlot);
    return p;
}

int SchedulerPage::currentClockId() const { return clock_->currentData().toInt(); }

int SchedulerPage::currentSlotRow() const
{
    const int r = slotTable_->currentRow();
    return r >= 0 && r < slots_.size() ? r : -1;
}

// A heti rács „Séma hozzárendelése” menüje: elöl a „Külső playlist” (ha a figyelt mappa be van kapcsolva), utána a
// sémák, végül a kiürítés.
void SchedulerPage::fillAssignMenu(QMenu *menu)
{
    const int extClock = ExternalPlaylists::clockId(db_);
    if (extClock && ExternalPlaylists(db_).enabled()) {
        menu->addAction(swatchIcon(QColor("#5cb0ff")), TR("Külső playlist"), this, [this, extClock] { assignSelection(extClock); });
        menu->addSeparator();
    }
    for (const Clock &c : db_->clocks())
        if (c.id != extClock)
            menu->addAction(swatchIcon(QColor(c.color)), c.name, this, [this, c] { assignSelection(c.id); });
    if (!menu->isEmpty()) menu->addSeparator();
    menu->addAction(TR("Kiürítés"), this, [this] { assignSelection(0); });
}

void SchedulerPage::reloadClocks(int selectId)
{
    loading_ = true;
    QVector<Clock> clocks = db_->clocks();
    // A „Külső playlist” séma nem szerkeszthető (elemei a figyelt mappából jönnek).
    const int extClock = ExternalPlaylists::clockId(db_);
    clocks.erase(std::remove_if(clocks.begin(), clocks.end(), [extClock](const Clock &c) { return c.id == extClock; }), clocks.end());
    clock_->clear();
    for (const Clock &c : clocks) clock_->addItem(swatchIcon(QColor(c.color)), c.name, c.id);
    int idx = clock_->findData(selectId);
    if (idx < 0 && !clocks.isEmpty()) idx = 0;
    clock_->setCurrentIndex(idx);
    const bool has = idx >= 0;
    clockName_->setEnabled(has);
    clockColor_->setEnabled(has);
    if (has) {
        clockName_->setText(clocks[idx].name);
        setComboColor(clockColor_, clocks[idx].color);
    } else {
        clockName_->clear();
    }
    loading_ = false;
    reloadClockFill();
    reloadSlots();
}

// Súlyozott sornál a kategóriák átlaga a súlyok arányában (az üres kategória kimarad, mint a generáláskor).
qint64 SchedulerPage::slotAvgMs(const ClockSlot &s) const
{
    if (s.type == "hooks") {
        auto part = [this](int src) {
            Item it;
            if (src > 0) return db_->item(src);
            it.id = src < 0 ? 1 : 0;                       // kategória: az átlaga
            it.durationMs = src < 0 ? categoryAvgMs_.value(-src, 0) : 0;
            return it;
        };
        return Scheduler::hookEstimateMs(s.hookCount, s.hookLenS, part(s.hookIntro), part(s.hookSfx), part(s.hookOutro), db_->setting("hook_fade_ms", "250").toInt());
    }
    if (s.type == "category" && !s.weights.isEmpty()) {
        qint64 sum = 0;
        int total = 0;
        for (const auto &w : s.weights)
            if (const qint64 ms = categoryAvgMs_.value(w.first, 0); ms > 0) {
                sum += ms * w.second;
                total += w.second;
            }
        if (total > 0) return sum / total;
    }
    // Saját elem nélkül az ütemező az egész ágból válogat (Scheduler::generateHours).
    const bool own = s.ownOnly && categoryCount_.value(-s.categoryId) > 0;
    return categoryAvgMs_.value(own ? -s.categoryId : s.categoryId, 0);
}

QVector<SlotText> SchedulerPage::slotTexts(const QVector<ClockSlot> &list, qint64 *totalMs)
{
    if (!avgReady_) {
        // Ugyanaz a készlet, amelyből az ütemező válogat: a fő és a további kategóriák szerint is, az alkategóriákkal együtt.
        const QHash<int, int> parents = db_->categoryParents();
        QHash<int, QPair<qint64, int>> sum;
        for (const Item &it : db_->items()) {
            if (!it.enabled || it.airMs() <= 0) continue;
            QSet<int> keys;
            auto add = [&](int c) {
                keys.insert(-c);
                for (int guard = 0; c > 0 && guard < 64 && !keys.contains(c); ++guard) {
                    keys.insert(c);
                    c = parents.value(c);
                }
            };
            add(it.categoryId);
            for (int c : it.extraCategories) add(c);
            for (int k : std::as_const(keys)) {
                sum[k].first += it.airMs();
                sum[k].second += 1;
            }
        }
        categoryAvgMs_.clear();
        categoryCount_.clear();
        for (auto it = sum.begin(); it != sum.end(); ++it) {
            categoryAvgMs_[it.key()] = it.value().first / it.value().second;
            categoryCount_[it.key()] = it.value().second;
        }
        avgReady_ = true;
    }
    QVector<SlotText> out;
    qint64 total = 0;
    // Becsült kezdési idő soronként (az óra elejétől): fix pontnál a fix idő, különben az előző elem becsült vége.
    // A reklámblokk perce a Reklám oldal alapbeosztásából (az első olyan óra blokkhelyei), hossza becslés.
    QVector<qint64> startEst(list.size(), -1);
    const QVector<AdGroup> adGroups = db_->adGroups();
    auto adLenOf = [&](const ClockSlot &s) {
        int sec = adGroups.first().maxBlockS;
        for (const AdGroup &g : adGroups)
            if (g.id == s.adGroupId) sec = g.maxBlockS;
        return std::min(90, sec) * 1000LL;
    };
    {
        // Csoportonként a sorszámozott percek (az első olyan óráé, amelyben a csoportnak van helye).
        QHash<int, QVector<int>> placesOf;
        const auto allPlaces = db_->adPlaces(0);
        const auto groupOf = db_->adPlaceGroups(0);
        for (int h = 0; h < 24; ++h) {
            QHash<int, QVector<int>> here;
            for (int m : allPlaces.value(h)) here[groupOf.value(h * 60 + m)] << m;
            for (auto it = here.cbegin(); it != here.cend(); ++it)
                if (!placesOf.contains(it.key())) placesOf.insert(it.key(), it.value());
        }
        for (QVector<int> &p : placesOf) std::sort(p.begin(), p.end());
        QVector<qint64> fixedAt(list.size(), -1);
        for (int r = int(list.size()) - 1; r >= 0; --r) {
            const ClockSlot &s = list[r];
            if (s.type == "ads") {
                const int idx = s.count - 1;
                const QVector<int> places = placesOf.value(s.adGroupId);
                if (idx < 0 || idx >= places.size()) continue;
                const qint64 adLen = adLenOf(s);
                qint64 st = qint64(places[idx]) * 60000;
                if (s.backtime) {
                    qint64 end = 3600000;
                    for (int n = r + 1; n < list.size(); ++n)
                        if (fixedAt[n] >= 0) { end = fixedAt[n]; break; }
                    st = std::max<qint64>(0, end - adLen);
                }
                fixedAt[r] = st;
            } else if (s.fixedOffsetS >= 0 && s.type != "note") {
                fixedAt[r] = qint64(s.fixedOffsetS) * 1000;
            }
        }
        qint64 t = 0;
        bool known = true;
        for (int r = 0; r < list.size(); ++r) {
            const ClockSlot &s = list[r];
            if (s.type == "note") continue;
            if (fixedAt[r] >= 0) { t = fixedAt[r]; known = true; }
            if (known) startEst[r] = t;
            if (s.type == "item") t += s.itemId ? db_->item(s.itemId).airMs() : 0;
            else if (s.type == "ads") t += (fixedAt[r] >= 0 ? adLenOf(s) : 0);
            else if (s.type == "fill" || s.upToFit) {
                qint64 next = 3600000;
                for (int n = r + 1; n < list.size(); ++n)
                    if (fixedAt[n] >= 0) { next = fixedAt[n]; break; }
                t = std::max(t, next);
            } else t += slotAvgMs(s) * s.count;
        }
    }
    for (int r = 0; r < list.size(); ++r) {
        const ClockSlot &s = list[r];
        QString timing = TR("folytatólagos");
        if (s.fixedOffsetS >= 0)
            timing = TR("fix :%1:%2").arg(s.fixedOffsetS / 60, 2, 10, QLatin1Char('0')).arg(s.fixedOffsetS % 60, 2, 10, QLatin1Char('0'));
        QString source, estimate;
        qint64 ms = 0;
        if (s.type == "ads") {
            const QString mode = s.trans.fixedMode == QLatin1String("hard") ? QStringLiteral("HARD") : s.trans.fixedMode == QLatin1String("soft") ? QStringLiteral("SOFT") : TR("alap");
            timing = s.backtime ? TR("blokk · vissza · %1").arg(mode) : TR("blokk · %1").arg(mode);
            source = s.adGroupId ? TR("%1 – %2. blokkhely").arg(s.label).arg(s.count) : TR("Reklámblokk – %1. blokkhely").arg(s.count);
            estimate = QStringLiteral("~") + formatMs(adLenOf(s));
        } else if (s.type == "note") {
            timing = QStringLiteral("—");
            source = s.note.isEmpty() ? TR("(üres jegyzet)") : QStringLiteral("„%1”").arg(s.note);
        } else if (s.type == "item") {
            source = s.label.isEmpty() ? TR("(nincs kiválasztva)") : s.label;
            ms = s.itemId ? db_->item(s.itemId).airMs() : 0;
            estimate = formatMs(ms);
        } else if (s.type == "fill") {
            source = TR("Kitöltés: %1").arg(s.label);
            estimate = TR("változó");
        } else if (s.type == "hooks") {
            source = TR("Hook-ajánló: %1 szám").arg(s.hookCount);
            QStringList parts;
            for (int src : {s.hookIntro, s.hookSfx, s.hookOutro})
                if (src) parts << (src > 0 ? db_->item(src).title : db_->categoryPath(-src));
            if (!parts.isEmpty()) source += QStringLiteral(" · ") + parts.join(QStringLiteral(" · "));
            ms = slotAvgMs(s);
        } else {
            const QString what = s.weights.isEmpty() ? s.label : weightsSummary(db_, s.weights);
            source = s.count > 1 ? (s.upToFit ? TR("legfeljebb %1 × %2").arg(s.count).arg(what)
                                              : QStringLiteral("%1 × %2").arg(s.count).arg(what))
                                 : what;
            ms = slotAvgMs(s) * s.count;
        }
        if (s.sweeperCategoryId > 0) {
            QString sw;
            for (const Category &c : db_->itemCategories())
                if (c.id == s.sweeperCategoryId) sw = c.name;
            if (!sw.isEmpty()) source = TR("↝ sweeper: %1 · ").arg(sw) + source;
        }
        if (s.ownOnly && s.categoryId > 0 && (s.type == "category" || s.type == "fill") && categoryCount_.value(-s.categoryId) == 0)
            source += QStringLiteral("  ⚠ ") + TR("nincs saját eleme: az egész ágból válogat");
        if (s.type != "item" && s.type != "note" && (s.energyMin || s.energyMax)) {
            const QString lo = s.energyMin ? QString::number(s.energyMin) : QStringLiteral("1"),
                          hi = s.energyMax ? QString::number(s.energyMax) : QStringLiteral("5");
            source += TR("  · energia %1").arg(lo == hi ? lo : lo + QStringLiteral("–") + hi);
        }
        if (s.type == "category" || s.type == "hooks") {
            estimate = QStringLiteral("~") + formatMs(ms);
        }
        QString trans = s.type == "note" || s.type == "ads" ? QString() : transSummary(s.trans);
        if (s.trans.drop)
            trans = (s.trans.drop == 1 ? TR("soha nem marad ki") : TR("elsőként marad ki")) + (trans.isEmpty() ? QString() : QStringLiteral(" · ") + trans);
        total += ms;
        const QString startText = startEst[r] >= 0 ? QStringLiteral("~") + formatMs(startEst[r]) : QStringLiteral("—");
        out.push_back({timing, kindLabel(s.kind), source, estimate, trans, s.type == "note" ? QString() : startText});
    }
    if (totalMs) *totalMs = total;
    return out;
}

void SchedulerPage::reloadSlots(int selectSlotId)
{
    loading_ = true;
    const int clockId = currentClockId();
    slots_ = clockId ? db_->clockSlots(clockId) : QVector<ClockSlot>();
    slotTable_->setRowCount(slots_.size());
    qint64 total = 0;
    const QVector<SlotText> texts = slotTexts(slots_, &total);
    const bool hasFill = std::any_of(slots_.cbegin(), slots_.cend(), [](const ClockSlot &s) { return s.type == "fill"; });
    int selectRow = -1;
    QFont mono(theme::baseFamily());
    mono.setPixelSize(12);
    for (int r = 0; r < slots_.size(); ++r) {
        const ClockSlot &s = slots_[r];
        const SlotText &x = texts[r];
        const QString cells[7] = {QString::number(r + 1), x.timing, x.kind, x.source, x.estimate, x.trans, x.start};
        for (int c = 0; c < 7; ++c) {
            auto *item = new QTableWidgetItem(cells[c]);
            if (c == 0 || c == 1 || c == 4 || c == 6) item->setFont(mono);
            if (c == 1 && s.fixedOffsetS >= 0) item->setForeground(theme::amberSoft);
            if (c == 3 && !s.color.isEmpty()) item->setIcon(swatchIcon(QColor(s.color)));
            if (s.type == "note" && c >= 2) {
                QFont it = item->font();
                it.setItalic(true);
                item->setFont(it);
                item->setForeground(theme::c("#c9b27a"));
            }
            if (c == 4 || c == 6) item->setTextAlignment(Qt::AlignRight | Qt::AlignVCenter);
            if (c == 5) item->setForeground(theme::c("#ffd88a"));
            slotTable_->setItem(r, c, item);
        }
        if (s.id == selectSlotId) selectRow = r;
    }
    if (selectRow < 0 && !slots_.isEmpty()) selectRow = 0;
    if (selectRow >= 0) slotTable_->setCurrentCell(selectRow, 0);

    // Túlcsordulás: fix pontonként (és az óra végéig) összeadja a darabszámos és konkrét elemek becsült hosszát.
    // Ahol nincs kitöltés vagy „legfeljebb” sor, és a becslés több mint fél perccel hosszabb a rendelkezésre álló
    // időnél, ott a sorok pirosak, és a javítás felajánlható.
    overflowSlots_.clear();
    QStringList problems;
    {
        int segStart = 0;
        int r = 0;
        while (r < slots_.size()) {
            int end = r + 1;
            while (end < slots_.size() && slots_[end].fixedOffsetS < 0) ++end;
            const int fromS = slots_[r].fixedOffsetS >= 0 ? slots_[r].fixedOffsetS : segStart;
            const int toS = end < slots_.size() ? slots_[end].fixedOffsetS : 3600;
            qint64 est = 0;
            bool flexible = false;
            QVector<int> rows;
            for (int k = r; k < end; ++k) {
                const ClockSlot &s = slots_[k];
                if (s.type == "note") continue;
                if (s.type == "ads") { flexible = true; continue; }   // a blokk hossza és helye a generáláskor dől el
                if (s.type == "fill" || s.upToFit) { flexible = true; continue; }
                if (s.type == "item") est += s.itemId ? db_->item(s.itemId).airMs() : 0;
                else if (s.type == "hooks") est += slotAvgMs(s);
                else { est += slotAvgMs(s) * s.count; rows << k; }
            }
            const qint64 room = qint64(std::max(0, toS - fromS)) * 1000;
            if (!flexible && !rows.isEmpty() && est > room + 30000) {
                // A zenei sorok a hibásak (a jingle, a reklám marad); ha nincs zenei sor, mind.
                QVector<int> music;
                for (int k : rows)
                    if (slots_[k].kind == QLatin1String("music")) music << k;
                overflowSlots_ << (music.isEmpty() ? rows : music);
                problems << TR("%1–%2: ~%3 a %4 helyett").arg(QStringLiteral(":%1").arg(fromS / 60, 2, 10, QLatin1Char('0')),
                                                               toS >= 3600 ? TR("óra vége") : QStringLiteral(":%1").arg(toS / 60, 2, 10, QLatin1Char('0')),
                                                               formatMs(est), formatMs(room));
            }
            segStart = toS;
            r = end;
        }
    }
    for (int k : overflowSlots_)
        for (int c = 0; c < 5; ++c)
            if (QTableWidgetItem *it = slotTable_->item(k, c)) {
                it->setForeground(theme::c("#ff8f85"));
                it->setToolTip(TR("Ez a sor a becsült hossza alapján nem fér el a következő fix pontig."));
            }
    if (auto *frame = qobject_cast<QWidget *>(overflow_->property("frame").value<QObject *>())) {
        frame->setVisible(!problems.isEmpty());
        overflow_->setText(TR("Túlcsordul: %1. Állítsd a zenei sorokat „Kitöltés a következő fix pontig” típusúra, vagy jelöld be "
                              "a „legfeljebb, amennyi elfér” opciót.").arg(problems.join(QStringLiteral(" · "))));
    }
    total_->setText(slots_.isEmpty() ? TR("Üres séma")
                    : hasFill ? TR("Fix hosszú rész: ~%1 · a többit a kitöltés adja").arg(formatMs(total))
                              : TR("Becsült hossz: ~%1 / 60:00").arg(formatMs(total)));
    {
        const QVector<ClockInject> inj = currentClockId() ? db_->clockInjects(currentClockId()) : QVector<ClockInject>();
        injectBtn_->setEnabled(currentClockId() != 0);
        injectBtn_->setText(inj.isEmpty() ? TR("Beszórás…") : TR("Beszórás (%1)…").arg(inj.size()));
    }
    loading_ = false;
    showSlot();
}

// A túlcsorduló sorok javítása: a zenei sor kitöltés lesz (fix pontig), a többi darabszámos sor „legfeljebb”.
// Egy szakaszban csak egy zenei sor lesz kitöltés (az utolsó); a többi zenei sor „legfeljebb” marad.
void SchedulerPage::fixOverflow()
{
    if (overflowSlots_.isEmpty()) return;
    QSet<int> filled;                             // szakaszonként már van-e kitöltés: a szakasz első sorának indexe
    int changed = 0;
    for (int i = overflowSlots_.size() - 1; i >= 0; --i) {
        const int k = overflowSlots_[i];
        int segFirst = k;
        while (segFirst > 0 && slots_[segFirst].fixedOffsetS < 0) --segFirst;
        ClockSlot s = slots_[k];
        if (s.kind == QLatin1String("music") && !filled.contains(segFirst) && s.fixedOffsetS < 0) {
            s.type = "fill";
            s.count = 1;
            s.upToFit = false;
            filled.insert(segFirst);
        } else {
            s.upToFit = true;
        }
        db_->updateSlot(s);
        ++changed;
    }
    reloadSlots(slots_.value(currentSlotRow()).id);
    emit message(TR("%1 sor javítva: a zene a következő fix pontig tölt, a többi sor legfeljebb annyi, amennyi elfér.").arg(changed));
}

void SchedulerPage::showSlot()
{
    if (loading_) return;
    const int row = currentSlotRow();
    slotForm_->setEnabled(row >= 0);
    if (row < 0) {
        slotHint_->setText(currentClockId() ? TR("A „+ Elem” gombbal adj elemeket a sémához, felülről lefelé abban a sorrendben, ahogy az órában következnek.")
                                            : TR("Még nincs óraséma. Az „Új” gombbal hozz létre egyet."));
        return;
    }
    loading_ = true;
    const ClockSlot &s = slots_[row];
    slotType_->setCurrentIndex(std::max(0, slotType_->findData(s.type)));
    slotCategory_->clear();
    for (const Category &c : db_->itemCategories())
        slotCategory_->addItem(swatchIcon(QColor(c.color)), QStringLiteral("%1 (%2)").arg(c.label()).arg(c.branchCount), c.id);
    slotCategory_->setCurrentIndex(std::max(0, slotCategory_->findData(s.categoryId)));
    slotCount_->setValue(s.type == "ads" ? 1 : s.count);
    slotAdBlock_->setValue(s.type == "ads" ? std::max(1, s.count) : 1);
    slotBack_->setChecked(s.backtime);
    slotUpToFit_->setChecked(s.upToFit);
    slotOwnOnly_->setChecked(s.ownOnly);
    // Hány elem van közvetlenül a kategóriában: a lista száma az egész ágé, és ha a saját 0, a jelölő mellett látszódjon.
    if ((s.type == "category" || s.type == "fill") && s.categoryId > 0)
        slotOwnOnly_->setText(TR("csak a saját elemei (%1)").arg(categoryCount_.value(-s.categoryId)));
    else
        slotOwnOnly_->setText(TR("csak a saját elemei"));
    slotFixed_->setChecked(s.fixedOffsetS >= 0);
    const int off = std::max(0, s.fixedOffsetS);
    slotTime_->setTime(QTime(0, off / 60, off % 60));
    slotFixMode_->setCurrentIndex(std::max(0, slotFixMode_->findData(s.trans.fixedMode)));
    slotFixMode_->setVisible(s.type == "ads" || (s.type != "fill" && s.type != "note" && s.fixedOffsetS >= 0));
    slotSoftWin_->setCurrentIndex(std::max(0, slotSoftWin_->findData(s.trans.softWindowMin)));
    slotSoftEarly_->setCurrentIndex(std::max(0, slotSoftEarly_->findData(s.trans.softEarlyMin)));
    slotSoftWin_->setVisible(!slotFixMode_->isHidden() && s.trans.fixedMode == QLatin1String("soft"));
    slotSoftEarly_->setVisible(!slotSoftWin_->isHidden());
    slotItemLabel_->setText(s.label.isEmpty() ? TR("(nincs kiválasztva)") : s.label);
    slotEnergyMin_->setCurrentIndex(std::max(0, slotEnergyMin_->findData(s.energyMin)));
    slotEnergyMax_->setCurrentIndex(std::max(0, slotEnergyMax_->findData(s.energyMax)));
    slotNote_->setText(s.note);
    slotSweeper_->clear();
    slotSweeper_->addItem(TR("nincs"), 0);
    for (const Category &c : db_->itemCategories())
        slotSweeper_->addItem(swatchIcon(QColor(c.color)), QStringLiteral("%1 (%2)").arg(c.label()).arg(c.branchCount), c.id);
    slotSweeper_->setCurrentIndex(std::max(0, slotSweeper_->findData(s.sweeperCategoryId)));
    slotSweeperDuck_->setValue(s.sweeperDuckDb);
    slotDrop_->setCurrentIndex(std::clamp(s.trans.drop, 0, 2));
    {
        int in = 0, out = 0;
        for (int i = 0; i < 4; ++i) if (s.trans.in == QLatin1String(kTransIn[i])) in = i;
        for (int i = 0; i < 3; ++i) if (s.trans.out == QLatin1String(kTransOut[i])) out = i;
        slotTransIn_->button(in)->setChecked(true);
        slotTransOut_->button(out)->setChecked(true);
        slotTransAlign_->setCurrentIndex(s.trans.align == 1 ? 1 : 0);
        slotTransDuck_->setValue(s.trans.duckDb);
        const bool intro = out == 2;
        for (QWidget *w : std::initializer_list<QWidget *>{slotTransAlignLabel_, slotTransAlign_, slotTransDuckLabel_, slotTransDuck_})
            w->setVisible(intro);
        slotTransHint_->setText(intro ? TR("Csak megjelölt intrójú számnál, és ha az elem belefér az intróba; különben egymás után jön.")
                                : s.trans.isAuto() ? TR("Automatikus: az automatikus mix keveri. A Mix editorban mentett átmenet mindig erősebb.")
                                                   : QString());
        slotTransHint_->setVisible(!slotTransHint_->text().isEmpty());
    }

    const bool isItem = s.type == "item", isFill = s.type == "fill", isNote = s.type == "note", isAds = s.type == "ads", isHooks = s.type == "hooks";
    slotHookBox_->setVisible(isHooks);
    if (isHooks) {
        slotHookCount_->setValue(s.hookCount);
        slotHookLen_->setValue(s.hookLenS);
        slotHookMarked_->setChecked(s.hookMarkedOnly);
        slotHookUnique_->setChecked(s.hookUnique);
        slotHookPick_->setCurrentIndex(s.hookPick);
        slotHookWindow_->setValue(s.hookWindowMin);
        slotHookSkip_->setValue(s.hookSkip);
        slotHookWindowBox_->setVisible(s.hookPick == 2);
        const int src[3] = {s.hookIntro, s.hookSfx, s.hookOutro};
        for (int k = 0; k < 3; ++k) {
            QComboBox *box = slotHookSrc_[k];
            box->clear();
            box->addItem(TR("nincs"), 0);
            box->addItem(TR("Konkrét elem…"), kPickHookItem);
            if (src[k] > 0) box->addItem(db_->item(src[k]).title, src[k]);
            for (const Category &c : db_->itemCategories())
                box->addItem(swatchIcon(QColor(c.color)), QStringLiteral("%1 (%2)").arg(c.label()).arg(c.branchCount), -c.id);
            box->setCurrentIndex(std::max(0, box->findData(src[k])));
            box->setToolTip(src[k] > 0 ? box->currentText() : TR("Kategóriánál minden alkalommal véletlenszerűen választ, az ismétlési szabályok szerint."));
        }
    }
    {
        const QVector<AdGroup> groups = db_->adGroups();
        slotAdGroup_->clear();
        for (const AdGroup &g : groups) slotAdGroup_->addItem(swatchIcon(QColor(g.color)), g.name, g.id);
        slotAdGroup_->setCurrentIndex(std::max(0, slotAdGroup_->findData(s.adGroupId)));
        slotAdGroup_->setVisible(isAds && groups.size() > 1);
    }
    slotAdLabel_->setVisible(isAds);
    slotAdBlock_->setVisible(isAds);
    slotBack_->setVisible(isAds);
    slotCategoryLabel_->setVisible(!isItem && !isNote && !isAds && !isHooks);
    slotCategory_->setVisible(!isItem && !isNote && !isAds && !isHooks);
    slotWeights_->setVisible(s.type == "category");
    slotWeights_->setText(s.weights.isEmpty() ? TR("Arányok…") : TR("Arányok (%1)…").arg(s.weights.size()));
    slotWeights_->setToolTip(s.weights.isEmpty()
        ? TR("Több kategóriából húzzon megadott arányban, például 40% holland, 20% polka, 20% country, 20% oldies")
        : weightsSummary(db_, s.weights));
    slotCategory_->setEnabled(s.weights.isEmpty());   // súlyozva a kategóriákat az Arányok ablak adja
    slotCountLabel_->setVisible(!isItem && !isFill && !isNote && !isAds && !isHooks);
    slotCount_->setVisible(!isItem && !isFill && !isNote && !isAds && !isHooks);
    slotUpToFit_->setVisible(!isItem && !isFill && !isNote && !isAds && !isHooks);
    slotOwnOnly_->setVisible(!isItem && !isNote && !isAds && !isHooks);
    slotItemLabel_->setVisible(isItem);
    slotPick_->setVisible(isItem);
    slotNote_->setVisible(isNote);
    slotFixed_->setVisible(!isFill && !isNote && !isAds);
    slotTime_->setVisible(!isFill && !isNote && !isAds);
    for (QWidget *w : std::initializer_list<QWidget *>{slotEnergyLabel_, slotEnergyMin_, slotEnergyDash_, slotEnergyMax_})
        w->setVisible(!isItem && !isNote && !isAds && !isHooks);
    for (QWidget *w : std::initializer_list<QWidget *>{slotSweeperLabel_, slotSweeper_}) w->setVisible(!isNote && !isAds);
    slotTransBox_->setVisible(!isNote && !isAds);
    slotDropLabel_->setVisible(!isNote && !isAds);
    slotDrop_->setVisible(!isNote && !isAds);
    for (QWidget *w : std::initializer_list<QWidget *>{slotSweeperDuckLabel_, slotSweeperDuck_})
        w->setVisible(!isNote && !isAds && s.sweeperCategoryId > 0);
    syncSlotGroups({slotCategory_, slotCount_, slotAdBlock_, slotFixed_, slotEnergyLabel_, slotDrop_, slotSweeper_, slotSweeperDuck_});
    slotTime_->setEnabled(s.fixedOffsetS >= 0);
    slotHint_->setText(isHooks ? TR("Egyetlen sorként kerül a playlistbe: nyitó jingle, a playlistben utána álló számok részletei effekttel elválasztva, záró jingle. Ha ezek változnak, "
                                    "a program újrakeveri. A részletek helye az elemszerkesztőben jelölhető meg (Hook eleje, Hook vége).")
                       : isAds ? TR("A Reklám oldal blokkhelyének blokkja: a perce a Reklám oldalról jön (óránként más lehet), a kampányok a generáláskor töltődnek bele. "
                                  "Előtte és utána más elem is tehető (időjárás, beszélgetés). Üres blokk helyőrző feliratot kap, és nem szól; kampánnyal újragenerálva megtelik. "
                                  "Az időzítés (HARD / SOFT) elemenként állítható.")
                       : isNote ? TR("Csak felirat: a playlistben a következő elem fölött jelenik meg. Nem szól, és nem foglal időt.")
                       : isFill ? TR("Annyi elemet tesz be ebből a kategóriából, amennyi a következő fix időpontig (vagy az óra végéig) kell.")
                       : s.fixedOffsetS >= 0 ? TR("Automata üzemmódban pontosan ekkor indul. Ha addig nem telne ki az idő, az ütemező az előző zenei kategóriából pótol.")
                                             : TR("Az előző elem után következik."));
    loading_ = false;
}

void SchedulerPage::applySlot()
{
    if (loading_) return;
    const int row = currentSlotRow();
    if (row < 0) return;
    ClockSlot s = slots_[row];
    s.type = slotType_->currentData().toString();
    s.sweeperCategoryId = s.type == "note" ? 0 : slotSweeper_->currentData().toInt();
    s.sweeperDuckDb = slotSweeperDuck_->value();
    s.trans.in = QLatin1String(kTransIn[std::clamp(slotTransIn_->checkedId(), 0, 3)]);
    s.trans.out = QLatin1String(kTransOut[std::clamp(slotTransOut_->checkedId(), 0, 2)]);
    s.trans.align = slotTransAlign_->currentData().toInt();
    s.trans.duckDb = slotTransDuck_->value();
    s.trans.drop = s.type == "note" || s.type == "ads" ? 0 : slotDrop_->currentData().toInt();
    if (s.type == "note") {
        s.note = slotNote_->text().trimmed();
        s.categoryId = 0;
        s.count = 1;
        s.upToFit = false;
        s.energyMin = s.energyMax = 0;
        s.fixedOffsetS = -1;
        db_->updateSlot(s);
        reloadSlots(s.id);
        if (s.note.isEmpty()) slotNote_->setFocus();
        return;
    }
    if (s.type == "ads") {
        s.categoryId = 0;
        s.itemId = 0;
        s.count = slotAdBlock_->value();
        s.adGroupId = slots_[row].type == "ads" ? slotAdGroup_->currentData().toInt() : 0;
        s.upToFit = false;
        s.energyMin = s.energyMax = 0;
        s.sweeperCategoryId = 0;
        s.fixedOffsetS = -1;
        s.backtime = slotBack_->isChecked();
        s.trans.in = QStringLiteral("auto");
        s.trans.out = QStringLiteral("auto");
        s.trans.fixedMode = slotFixMode_->currentData().toString();
        s.trans.softWindowMin = s.trans.fixedMode == QLatin1String("soft") ? slotSoftWin_->currentData().toInt() : -1;
        s.trans.softEarlyMin = s.trans.fixedMode == QLatin1String("soft") ? slotSoftEarly_->currentData().toInt() : -1;
        db_->updateSlot(s);
        reloadSlots(s.id);
        return;
    }
    if (s.type == "hooks") {
        s.categoryId = s.itemId = 0;
        s.weights.clear();
        // Más típusból átváltva a mezőkben még nem ennek a sornak az értékei vannak.
        if (slots_[row].type == "hooks") {
            s.hookCount = slotHookCount_->value();
            s.hookLenS = slotHookLen_->value();
            s.hookMarkedOnly = slotHookMarked_->isChecked();
            s.hookUnique = slotHookUnique_->isChecked();
            s.hookPick = std::max(0, slotHookPick_->currentIndex());
            s.hookWindowMin = slotHookWindow_->value();
            s.hookSkip = slotHookSkip_->value();
            slotHookWindowBox_->setVisible(s.hookPick == 2);
            int *src[3] = {&s.hookIntro, &s.hookSfx, &s.hookOutro};
            for (int k = 0; k < 3; ++k)
                if (const int v = slotHookSrc_[k]->currentData().toInt(); v != kPickHookItem) *src[k] = v;
        }
    } else if (s.type != "item") {
        s.categoryId = slotCategory_->currentData().toInt();
        if (!s.categoryId) {
            const QVector<Category> cats = db_->itemCategories();
            if (cats.isEmpty()) return;
            s.categoryId = cats.first().id;
        }
    } else if (!s.itemId) {
        // Elem nélkül nem menthető „konkrét elem": előbb választani kell.
        pickItem();
        return;
    }
    s.count = s.type == "category" ? slotCount_->value() : 1;
    s.upToFit = s.type == "category" && slotUpToFit_->isChecked();
    s.ownOnly = (s.type == "category" || s.type == "fill") && slotOwnOnly_->isChecked();
    s.energyMin = s.type != "item" && s.type != "hooks" ? slotEnergyMin_->currentData().toInt() : 0;
    s.energyMax = s.type != "item" && s.type != "hooks" ? slotEnergyMax_->currentData().toInt() : 0;
    if (s.energyMin && s.energyMax && s.energyMin > s.energyMax) std::swap(s.energyMin, s.energyMax);
    const QTime t = slotTime_->time();
    s.fixedOffsetS = s.type != "fill" && slotFixed_->isChecked() ? t.minute() * 60 + t.second() : -1;
    s.trans.fixedMode = s.fixedOffsetS >= 0 ? slotFixMode_->currentData().toString() : QString();
    s.trans.softWindowMin = s.trans.fixedMode == QLatin1String("soft") ? slotSoftWin_->currentData().toInt() : -1;
    s.trans.softEarlyMin = s.trans.fixedMode == QLatin1String("soft") ? slotSoftEarly_->currentData().toInt() : -1;
    slotFixMode_->setVisible(s.fixedOffsetS >= 0 && s.type != "note");
    slotSoftWin_->setVisible(!slotFixMode_->isHidden() && s.trans.fixedMode == QLatin1String("soft"));
    slotSoftEarly_->setVisible(!slotSoftWin_->isHidden());
    syncSlotGroups({slotFixMode_});
    db_->updateSlot(s);
    reloadSlots(s.id);
}

void SchedulerPage::moveSlot(int delta)
{
    const int row = currentSlotRow();
    const int to = row + delta;
    if (row < 0 || to < 0 || to >= slots_.size()) return;
    QVector<int> ids;
    for (const ClockSlot &s : slots_) ids << s.id;
    ids.swapItemsAt(row, to);
    db_->reorderSlots(currentClockId(), ids);
    reloadSlots(ids[to]);
}

void SchedulerPage::moveSlotTo(int from, int to)
{
    moveSlotsTo({from}, to);
}

// A sorok együtt, a sorrendjüket megtartva a „to” sor elé kerülnek.
void SchedulerPage::moveSlotsTo(QVector<int> rows, int to)
{
    if (rows.isEmpty()) return;
    to = std::clamp(to, 0, int(slots_.size()));
    QVector<int> before, moved, after;
    for (int i = 0; i < slots_.size(); ++i) {
        if (rows.contains(i)) moved << slots_[i].id;
        else (i < to ? before : after) << slots_[i].id;
    }
    const QVector<int> ids = before + moved + after;
    bool same = true;
    for (int i = 0; i < ids.size(); ++i) same = same && ids[i] == slots_[i].id;
    if (same || moved.isEmpty()) return;
    db_->reorderSlots(currentClockId(), ids);
    reloadSlots(moved.first());
    for (int k = 1; k < moved.size(); ++k)
        slotTable_->selectionModel()->select(slotTable_->model()->index(int(before.size()) + k, 0), QItemSelectionModel::Select | QItemSelectionModel::Rows);
}

QVector<ClockSlot> SchedulerPage::slotClip_;

QVector<int> SchedulerPage::selectedSlotRows() const
{
    QVector<int> out;
    for (const QModelIndex &i : slotTable_->selectionModel()->selectedRows())
        if (i.row() >= 0 && i.row() < slots_.size()) out << i.row();
    if (out.isEmpty() && currentSlotRow() >= 0) out << currentSlotRow();
    std::sort(out.begin(), out.end());
    return out;
}

void SchedulerPage::copySlots()
{
    const QVector<int> rows = selectedSlotRows();
    if (rows.isEmpty()) return;
    slotClip_.clear();
    for (int r : rows) slotClip_ << slots_[r];
    emit message(TR("%1 sor másolva; másik órasémába is beilleszthető.").arg(rows.size()));
}

void SchedulerPage::insertSlots(const QVector<ClockSlot> &list, int at)
{
    const int clock = currentClockId();
    if (!clock || list.isEmpty()) return;
    QVector<int> ids, added;
    for (const ClockSlot &s : slots_) ids << s.id;
    db_->beginBatch();
    for (ClockSlot s : list) {
        s.clockId = clock;
        if (s.categoryId && s.type != "item") {                 // közben törölt kategória
            const auto cats = db_->itemCategories();
            if (std::none_of(cats.begin(), cats.end(), [&](const Category &c) { return c.id == s.categoryId; })) continue;
        }
        if (s.type == "item" && s.itemId && !db_->item(s.itemId).id) continue;
        if (const int id = db_->addSlot(s)) added << id;
    }
    at = std::clamp(at, 0, int(ids.size()));
    const QVector<int> order = ids.mid(0, at) + added + ids.mid(at);
    if (!added.isEmpty()) db_->reorderSlots(clock, order);
    db_->endBatch();
    reloadSlots(added.isEmpty() ? slots_.value(currentSlotRow()).id : added.first());
    for (int k = 1; k < added.size(); ++k)
        slotTable_->selectionModel()->select(slotTable_->model()->index(at + k, 0), QItemSelectionModel::Select | QItemSelectionModel::Rows);
    slotTable_->setFocus();
}

void SchedulerPage::pasteSlots()
{
    if (slotClip_.isEmpty()) {
        emit message(TR("Nincs másolt sor."));
        return;
    }
    const QVector<int> rows = selectedSlotRows();
    insertSlots(slotClip_, rows.isEmpty() ? int(slots_.size()) : rows.last() + 1);
}

void SchedulerPage::duplicateSlots()
{
    const QVector<int> rows = selectedSlotRows();
    if (rows.isEmpty()) return;
    QVector<ClockSlot> list;
    for (int r : rows) list << slots_[r];
    insertSlots(list, rows.last() + 1);
}

void SchedulerPage::deleteSlots()
{
    const QVector<int> rows = selectedSlotRows();
    if (rows.isEmpty()) return;
    if (rows.size() > 1
        && QMessageBox::question(this, TR("Sorok törlése"), TR("Törlöd a kijelölt %1 sort az órasémából?").arg(rows.size())) != QMessageBox::Yes)
        return;
    int nextId = 0;
    for (int i = rows.last() + 1; i < slots_.size() && !nextId; ++i) nextId = slots_[i].id;
    for (int i = rows.first() - 1; i >= 0 && !nextId; --i) nextId = slots_[i].id;
    for (int r : rows) db_->deleteSlot(slots_[r].id);
    reloadSlots(nextId);
}

void SchedulerPage::slotMenu(const QPoint &globalPos)
{
    if (!currentClockId()) return;
    const int n = int(selectedSlotRows().size());
    auto *m = new QMenu(this);
    m->setAttribute(Qt::WA_DeleteOnClose);
    auto add = [&](const QString &text, const QKeySequence &key, bool on, void (SchedulerPage::*fn)()) {
        QAction *a = m->addAction(text, this, fn);
        a->setShortcut(key);
        a->setShortcutContext(Qt::WidgetShortcut);       // csak kiírja: a billentyűt a lista kezeli
        a->setShortcutVisibleInContextMenu(true);
        a->setEnabled(on);
    };
    add(TR("Másolás"), QKeySequence::Copy, n > 0, &SchedulerPage::copySlots);
    add(slotClip_.isEmpty() ? TR("Beillesztés") : TR("Beillesztés (%1 sor)").arg(slotClip_.size()), QKeySequence::Paste, !slotClip_.isEmpty(), &SchedulerPage::pasteSlots);
    add(TR("Kettőzés"), QKeySequence(Qt::CTRL | Qt::Key_D), n > 0, &SchedulerPage::duplicateSlots);
    m->addSeparator();
    add(TR("Törlés"), QKeySequence::Delete, n > 0, &SchedulerPage::deleteSlots);
    m->popup(globalPos);
}

bool SchedulerPage::eventFilter(QObject *o, QEvent *e)
{
    const QEvent::Type t = e->type();
    if (slotTable_ && o == slotTable_->viewport() && (t == QEvent::DragEnter || t == QEvent::DragMove || t == QEvent::Drop)) {
        auto *d = static_cast<QDropEvent *>(e);
        // Csak a saját sorai: más táblából (vagy fájlt) nem fogad.
        const bool ours = d->mimeData() && d->mimeData()->hasFormat(QStringLiteral("application/x-qabstractitemmodeldatalist"))
                          && (d->source() == slotTable_ || !d->source());
        if (!ours) {
            d->ignore();
            return true;
        }
        if (t != QEvent::Drop) return QWidget::eventFilter(o, e);
        const QVector<int> from = selectedSlotRows();
        const QPoint pos = d->position().toPoint();
        const QModelIndex at = slotTable_->indexAt(pos);
        int to = int(slots_.size());
        if (at.isValid()) {
            const QRect r = slotTable_->visualRect(at);
            to = at.row() + (pos.y() > r.center().y() ? 1 : 0);
        }
        // Másolásként nyugtázva, hogy a tábla maga ne töröljön sort; az újratöltés a húzás vége után jön.
        d->setDropAction(Qt::CopyAction);
        d->accept();
        QTimer::singleShot(0, this, [this, from, to] { moveSlotsTo(from, to); });
        return true;
    }
    return QWidget::eventFilter(o, e);
}

// A hook-ajánló nyitó jingle-je, effektje vagy záró jingle-je egy konkrét elem.
void SchedulerPage::pickHookItem(int which)
{
    const int row = currentSlotRow();
    if (row < 0) return;
    const int slotId = slots_[row].id;
    if (picker_) picker_->close();
    auto *dlg = new ItemPickerDialog(db_, window(), QStringLiteral("picker_category_hook"));
    dlg->setAttribute(Qt::WA_DeleteOnClose);
    picker_ = dlg;
    connect(dlg, &ItemPickerDialog::picked, this, [this, slotId, which](int itemId) {
        for (ClockSlot s : slots_) {
            if (s.id != slotId || s.type != "hooks") continue;
            (which == 0 ? s.hookIntro : which == 1 ? s.hookSfx : s.hookOutro) = itemId;
            db_->updateSlot(s);
        }
        reloadSlots(slotId);
    });
    connect(dlg, &QDialog::rejected, this, [this, slotId] { reloadSlots(slotId); });
    dlg->setModal(false);
    dlg->show();
    dlg->raise();
    dlg->activateWindow();
}

void SchedulerPage::pickItem()
{
    const int row = currentSlotRow();
    if (row < 0) return;
    const int slotId = slots_[row].id;
    if (picker_) picker_->close();
    auto *dlg = new ItemPickerDialog(db_, window(), QStringLiteral("picker_category_clock"));
    dlg->setAttribute(Qt::WA_DeleteOnClose);
    picker_ = dlg;
    connect(dlg, &ItemPickerDialog::picked, this, [this, slotId](int itemId) {
        for (ClockSlot s : slots_) {
            if (s.id != slotId) continue;
            s.type = "item";
            s.itemId = itemId;
            s.categoryId = 0;
            s.count = 1;
            db_->updateSlot(s);
        }
        reloadSlots(slotId);
    });
    connect(dlg, &QDialog::rejected, this, [this, slotId] { reloadSlots(slotId); });
    dlg->setModal(false);
    dlg->show();
    dlg->raise();
    dlg->activateWindow();
}

// --------------------------------------------------------- elemválasztó

ItemPickerDialog::ItemPickerDialog(Database *db, QWidget *parent, const QString &rememberKey) : QDialog(parent)
{
    setWindowTitle(TR("Elem kiválasztása a hangtárból"));
    resize(680, 460);
    auto *root = new QVBoxLayout(this);
    root->setContentsMargins(18, 16, 18, 14);
    root->setSpacing(10);
    auto *search = new QLineEdit;
    Access::free(search);
    search->setPlaceholderText(TR("Keresés cím, előadó szerint…"));
    search->setClearButtonEnabled(true);
    search->setAccessibleName(TR("Keresés"));
    // Kategória szűrő; a legutóbbi választást megjegyzi.
    auto *category = new QComboBox;
    category->setObjectName("pickerCategory");
    category->setMinimumWidth(190);
    category->setIconSize(QSize(12, 12));
    category->setAccessibleName(TR("Kategória szűrő"));
    category->addItem(TR("Minden kategória"), 0);
    for (const Category &c : db->itemCategories())
        category->addItem(swatchIcon(QColor(c.color)), QStringLiteral("%1 (%2)").arg(c.label()).arg(c.branchCount), c.id);
    if (!rememberKey.isEmpty())
        category->setCurrentIndex(std::max(0, category->findData(db->setting(rememberKey, "0").toInt())));
    auto *filters = new QHBoxLayout;
    filters->setSpacing(8);
    filters->addWidget(category);
    filters->addWidget(search, 1);
    root->addLayout(filters);
    model_ = new LibraryModel(db, this);
    view_ = new QTableView;
    theme::stripeTable(view_);
    view_->setModel(model_);
    view_->verticalHeader()->hide();
    view_->verticalHeader()->setDefaultSectionSize(28);
    view_->setShowGrid(false);
    view_->setSelectionBehavior(QAbstractItemView::SelectRows);
    view_->setSelectionMode(QAbstractItemView::SingleSelection);
    view_->setSortingEnabled(true);
    view_->sortByColumn(0, Qt::AscendingOrder);
    view_->setIconSize(QSize(14, 14));
    view_->horizontalHeader()->setSectionResizeMode(0, QHeaderView::Stretch);
    view_->horizontalHeader()->setSectionResizeMode(1, QHeaderView::Stretch);
    view_->horizontalHeader()->setDefaultAlignment(Qt::AlignLeft | Qt::AlignVCenter);
    view_->setColumnWidth(2, 140);
    view_->setColumnWidth(3, 60);
    makeColumnsResizable(view_, QStringLiteral("schedulerItems"));
    view_->hideColumn(4);
    root->addWidget(view_, 1);
    auto *buttons = new QHBoxLayout;
    auto *cancel = new QPushButton(TR("Mégse"));
    auto *ok = new QPushButton(TR("Kiválasztás"));
    ok->setProperty("accent", true);
    ok->setDefault(true);
    buttons->addStretch(1);
    buttons->addWidget(cancel);
    buttons->addWidget(ok);
    root->addLayout(buttons);

    auto choose = [this] {
        if (const Item *it = model_->itemAt(view_->currentIndex().row())) {
            emit picked(it->id);
            accept();
        }
    };
    auto applyFilter = [this, category, search] { model_->setFilter(category->currentData().toInt(), search->text()); };
    connect(search, &QLineEdit::textChanged, this, applyFilter);
    connect(category, &QComboBox::currentIndexChanged, this, [applyFilter, category, db, rememberKey] {
        applyFilter();
        if (!rememberKey.isEmpty()) db->setSetting(rememberKey, QString::number(category->currentData().toInt()));
    });
    applyFilter();
    search->setFocus();
    connect(ok, &QPushButton::clicked, this, choose);
    connect(view_, &QTableView::doubleClicked, this, choose);
    connect(cancel, &QPushButton::clicked, this, &QDialog::reject);
}

void SchedulerPage::reloadFixCategories()
{
    const QString current = db_->setting("fix_fill_category", "0");
    fixCategory_->clear();
    fixCategory_->addItem(TR("az előtte szóló zene kategóriája"), QStringLiteral("0"));
    fixCategory_->addItem(TR("az óra sémájának kitöltő kategóriája"), QStringLiteral("-1"));
    for (const Category &c : db_->itemCategories()) fixCategory_->addItem(c.label(), QString::number(c.id));
    fixCategory_->setCurrentIndex(std::max(0, fixCategory_->findData(current)));
    if (auto *f = findChild<QComboBox *>("hardFiller")) {
        f->clear();
        f->addItem(TR("mint a „Kitöltés ebből”"), QStringLiteral("0"));
        for (const Category &c : db_->itemCategories()) f->addItem(c.label(), QString::number(c.id));
        f->setCurrentIndex(std::max(0, f->findData(db_->setting("hard_filler_category", "0"))));
    }
    reloadClockFill();
}

void SchedulerPage::reloadClockFill()
{
    if (!clockFill_) return;
    const int id = currentClockId();
    clockFill_->clear();
    clockFill_->setEnabled(id != 0);
    clockFill_->addItem(TR("az általános beállítás szerint"), QString());
    clockFill_->addItem(TR("az előtte szóló zene kategóriája"), QStringLiteral("0"));
    clockFill_->addItem(TR("a séma kitöltő kategóriája"), QStringLiteral("-1"));
    for (const Category &c : db_->itemCategories()) clockFill_->addItem(c.label(), QString::number(c.id));
    const QString cur = id ? db_->setting(QStringLiteral("fix_fill_category_clock_%1").arg(id), QString()) : QString();
    clockFill_->setCurrentIndex(std::max(0, clockFill_->findData(cur)));
}

// Egy frissen felépített lap mezői a mostani beállításokat mutatják: az értékeiket vesszük át, azonos sorrendben.
void SchedulerPage::reloadRules()
{
    QWidget *mine = findChild<QWidget *>(QStringLiteral("rulesBody"));
    SchedulerPage fresh(db_, scheduler_);
    QWidget *theirs = fresh.findChild<QWidget *>(QStringLiteral("rulesBody"));
    if (!mine || !theirs) return;
    auto each = [&](auto *kind, auto copy) {
        using W = std::remove_pointer_t<decltype(kind)>;
        const auto a = mine->findChildren<W *>(), b = theirs->findChildren<W *>();
        if (a.size() != b.size()) return;
        for (int i = 0; i < a.size(); ++i) {
            if (a[i]->hasFocus() && a[i]->isVisible()) continue;           // amit épp szerkesztenek
            const QSignalBlocker block(a[i]);
            copy(a[i], b[i]);
            a[i]->setEnabled(b[i]->isEnabledTo(theirs));
        }
    };
    each(static_cast<QSpinBox *>(nullptr), [](QSpinBox *a, QSpinBox *b) { a->setValue(b->value()); });
    each(static_cast<QCheckBox *>(nullptr), [](QCheckBox *a, QCheckBox *b) { a->setChecked(b->isChecked()); });
    each(static_cast<QComboBox *>(nullptr), [](QComboBox *a, QComboBox *b) { a->setCurrentIndex(std::max(0, a->findData(b->currentData()))); });
    const auto le = mine->findChildren<QLineEdit *>(QStringLiteral("artistSeparators"));
    const auto lf = theirs->findChildren<QLineEdit *>(QStringLiteral("artistSeparators"));
    if (le.size() == 1 && lf.size() == 1 && !le[0]->hasFocus()) le[0]->setText(lf[0]->text());
    reloadClockFill();
}

// Távoli szerkesztő: a playout végleges azonosítót adott egy itt felvett sornak.
void SchedulerPage::rowRenumbered(const QString &table, int before, int now)
{
    auto swap = [&](QComboBox *c) {
        const int i = c->findData(before);
        const QSignalBlocker block(c);
        if (i >= 0) c->setItemData(i, now);
    };
    if (table == QLatin1String("clocks")) {
        swap(clock_);
        for (ClockSlot &s : slots_)
            if (s.clockId == before) s.clockId = now;
    } else if (table == QLatin1String("clock_slots")) {
        for (ClockSlot &s : slots_)
            if (s.id == before) s.id = now;
    } else if (table == QLatin1String("week_grids")) {
        if (editGrid_ == before) editGrid_ = now;
        swap(gridSel_);
    }
}

void SchedulerPage::refreshFixSettings()
{
    if (refreshStretch_) refreshStretch_();
    if (refreshGen_) refreshGen_();
    fixAdjust_->setCurrentIndex(std::max(0, fixAdjust_->findData(db_->setting("fix_adjust", "manual"))));
    if (auto *gap = findChild<QCheckBox *>("gapFill")) gap->setChecked(db_->setting("fix_gap_fill", "0") == QLatin1String("1"));
    if (auto *fo = findChild<QComboBox *>("fixAutoFollow")) {
        fo->setCurrentIndex(db_->fixAutoFollows() ? 1 : 0);
        if (auto *fa = findChild<QCheckBox *>("fixAutoSetting")) fa->setEnabled(fo->currentIndex() == 0);
    }
    if (auto *fa = findChild<QCheckBox *>("fixAutoSetting")) {
        const QSignalBlocker b(fa);
        fa->setChecked(db_->setting("fix_auto_enabled", "1") != QLatin1String("0"));
    }
    {
        const QString both = db_->setting("soft_window_min", "2");
        if (auto *w = findChild<QSpinBox *>("softWindow")) {
            const QSignalBlocker b(w);
            w->setValue(std::clamp(db_->setting("soft_late_min", both).toInt(), 0, 10));
        }
        if (auto *c = findChild<QComboBox *>("softEarly"))
            c->setCurrentIndex(std::max(0, c->findData(std::min(db_->setting("soft_early_min", both).toInt(), int(ClockTrans::kSoftAny)))));
    }
    if (auto *c = findChild<QComboBox *>("softAdjust")) c->setCurrentIndex(std::max(0, c->findData(db_->setting("soft_adjust", "shorten"))));
    if (auto *c = findChild<QCheckBox *>("hardOverrun")) {
        const QSignalBlocker b(c);
        c->setChecked(db_->setting("hard_overrun", "1") != QLatin1String("0"));
    }
    if (auto *c = findChild<QCheckBox *>("adsNeverDrop")) {
        const QSignalBlocker b(c);
        c->setChecked(db_->setting("ads_never_drop", "1") != QLatin1String("0"));
    }
    if (auto *w = findChild<QSpinBox *>("hardKeepPct")) {
        const QSignalBlocker b(w);
        w->setValue(std::clamp(db_->setting("hard_keep_pct", "70").toInt(), 50, 100));
    }
    if (auto *w = findChild<QSpinBox *>("hardEarlyS")) {
        const QSignalBlocker b(w);
        w->setValue(std::clamp(db_->setting("hard_early_s", "20").toInt(), 0, 60));
    }
    if (auto *f = findChild<QComboBox *>("hardFiller")) f->setCurrentIndex(std::max(0, f->findData(db_->setting("hard_filler_category", "0"))));
}

// A kijelölt nyílás kategóriái százalékokkal.
void SchedulerPage::editWeights()
{
    const int row = currentSlotRow();
    if (row < 0 || slots_[row].type != "category") return;
    ClockSlot s = slots_[row];
    QVector<QPair<int, int>> weights = s.weights;
    int primary = s.categoryId;
    if (!editSlotWeights(this, db_, weights, primary)) return;
    s.weights = weights;
    s.categoryId = primary;
    db_->updateSlot(s);
    reloadSlots(s.id);
}

// Beszórás az aktuális órasémán: másodlagos kategória, esély, évente ismétlődő időablak.
void SchedulerPage::editInjects()
{
    const int clock = currentClockId();
    if (!clock) return;
    if (editClockInjects(this, db_, clock)) reloadSlots(slots_.value(currentSlotRow()).id);
}
