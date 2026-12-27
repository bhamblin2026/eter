// Playlist szerkesztő – „Generált napok”: az ütemező által generált napok (például a holnapi) szerkesztése.
// A szerkesztő nem tart saját másolatot: minden lépés a főablak műveletein át (DayBackend) azonnal az adás-playlistbe
// kerül, és az adás-playlist minden változása után a nézet újraolvassa a napot. A lejátszott sorok nem látszanak;
// a szóló és a betöltött (készenléti) sor zárolt.
#include "core/CartNumbers.h"
#include "ui/Access.h"
#include "core/StationTime.h"
#include "i18n.h"
#include "Widgets.h"
#include "PlaylistEditorPage.h"
#include "Library.h"
#include "ProgramDialog.h"
#include "DayLogDialogs.h"
#include "PlaylistTable.h"
#include "Theme.h"

#include <QDateEdit>
#include <QFrame>
#include <QMenu>
#include <QSignalBlocker>
#include <QGuiApplication>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QListWidget>
#include <QMessageBox>
#include <QPushButton>
#include <QScrollBar>
#include <QSplitter>
#include <QTimer>
#include <QToolButton>
#include <QVBoxLayout>

namespace {
QFrame *dayPanel()
{
    auto *f = new QFrame;
    f->setObjectName("panel");
    return f;
}

QFrame *dayBar(const char *name)
{
    auto *f = new QFrame;
    f->setObjectName(name);
    return f;
}

QString signedMs(qint64 ms)
{
    const QString t = formatMs(std::abs(ms));
    return (ms < 0 ? QStringLiteral("−") : QStringLiteral("+")) + t;
}

enum { ColStart, ColTitle, ColArtist, ColCat, ColLen, ColState, ColCount };
}

void PlaylistEditorPage::buildDayView()
{
    // ---- bal: napválasztó és a nap órái
    auto *left = dayPanel();
    auto *lv = new QVBoxLayout(left);
    lv->setContentsMargins(1, 1, 1, 1);
    lv->setSpacing(0);
    auto *lhead = dayBar("panelHeader");
    auto *lh = new QHBoxLayout(lhead);
    lh->setContentsMargins(10, 8, 10, 8);
    auto *ltitle = new QLabel(TR("Generált napok"));
    ltitle->setObjectName("panelTitle");
    lh->addWidget(ltitle);
    lv->addWidget(lhead);
    auto *lbody = new QVBoxLayout;
    lbody->setContentsMargins(10, 10, 10, 10);
    lbody->setSpacing(8);
    auto *nav = new QHBoxLayout;
    auto *prev = new QToolButton;
    Access::free(prev);
    prev->setText(QStringLiteral("‹"));
    prev->setAccessibleName(TR("Előző nap"));
    prev->setToolTip(TR("Előző nap"));
    auto *next = new QToolButton;
    Access::free(next);
    next->setText(QStringLiteral("›"));
    next->setAccessibleName(TR("Következő nap"));
    next->setToolTip(TR("Következő nap"));
    dayDate2_ = new QLabel;
    dayDate2_->setAlignment(Qt::AlignCenter);
    dayDate2_->setObjectName("panelTitle");
    nav->addWidget(prev);
    nav->addWidget(dayDate2_, 1);
    nav->addWidget(next);
    lbody->addLayout(nav);
    auto *quick = new QHBoxLayout;
    auto *today = new QPushButton(TR("Ma"));
    Access::free(today);
    auto *tomorrow = new QPushButton(TR("Holnap"));
    Access::free(tomorrow);
    quick->addWidget(today);
    quick->addWidget(tomorrow);
    lbody->addLayout(quick);
    dayPick_ = new QDateEdit(eter::now().date());
    Access::free(dayPick_);
    dayPick_->setCalendarPopup(true);
    dayPick_->setDisplayFormat(TR("yyyy. MM. dd."));
    dayPick_->setAccessibleName(TR("Ugrás egy napra"));
    dayPick_->setToolTip(TR("Bármelyik nap: a jövőbeli generált napok szerkeszthetők, a múltbeliek az adásnaplóból látszanak"));
    lbody->addWidget(dayPick_);
    auto *hl = new QLabel(TR("A nap órái"));
    hl->setObjectName("small");
    lbody->addWidget(hl);
    hourList_ = new QListWidget;
    hourList_->setAccessibleName(TR("A nap órái"));
    hourList_->setIconSize(QSize(13, 13));
    hourList_->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    lbody->addWidget(hourList_, 1);
    genMissing_ = new QPushButton;
    genMissing_->setToolTip(TR("A nap még nem generált óráinak elkészítése az órasémák szerint"));
    lbody->addWidget(genMissing_);
    programBtn_ = new QPushButton(TR("Védett műsor…"));
    programBtn_->setObjectName("dayProgram");
    programBtn_->setToolTip(TR("Több órás műsor beillesztése, amelyet fix pont, időzítés és igazítás nem bont meg"));
    connect(programBtn_, &QPushButton::clicked, this, [this] { if (day_.programEdit) day_.programEdit(0, dayDate_); });
    lbody->addWidget(programBtn_);
    importBtn_ = new QPushButton(TR("Log beolvasása…"));
    importBtn_->setObjectName("dayImport");
    importBtn_->setToolTip(TR("Egy nap vagy néhány óra playlistje fájlból (CSV, TSV, JSON, M3U), összevetve a mostanival"));
    connect(importBtn_, &QPushButton::clicked, this, [this] { if (day_.importLog) day_.importLog(dayDate_); });
    lbody->addWidget(importBtn_);
    versionsBtn_ = new QPushButton(TR("Változatok…"));
    Access::free(versionsBtn_);
    versionsBtn_->setObjectName("dayVersions");
    versionsBtn_->setToolTip(TR("A nap korábbi állapotai: beolvasás, újragenerálás és zárolt rész módosítása előtt, vagy kézzel mentve"));
    connect(versionsBtn_, &QPushButton::clicked, this, [this] { if (day_.versions) day_.versions(dayDate_); });
    lbody->addWidget(versionsBtn_);
    lv->addLayout(lbody, 1);

    // ---- közép: a nap egy listában, órafejlécekkel
    auto *mid = dayPanel();
    auto *mv = new QVBoxLayout(mid);
    mv->setContentsMargins(1, 1, 1, 1);
    mv->setSpacing(0);
    auto *mhead = dayBar("panelHeader");
    auto *mh = new QHBoxLayout(mhead);
    mh->setContentsMargins(10, 8, 10, 8);
    mh->setSpacing(8);
    dayTitle_ = new QLabel;
    dayTitle_->setObjectName("panelTitle");
    auto *live = new QLabel(TR("● Élő: azonnal az adásban"));
    dayLive_ = live;
    live->setObjectName("small");
    live->setStyleSheet(QStringLiteral("color: #7fe0a0;"));
    live->setToolTip(TR("Nincs Mentés gomb: minden hozzáadás, törlés és áthúzás rögtön az adás-playlistbe kerül, "
                        "és az adás-playlist változásai itt is azonnal látszanak."));
    dupBtn_ = new QPushButton;
    dupBtn_->setObjectName("dayDuplicates");
    dupBtn_->setToolTip(TR("Ugyanaz a szám a szám-ismétlési időn belül, ugyanaz az elem kétszer egymás után, vagy két fix pont ugyanarra az időre. Kattintás: a következőre ugrik."));
    dupBtn_->hide();
    showPast_ = new QPushButton(TR("Lement órák"));
    Access::free(showPast_);
    showPast_->setCheckable(true);
    showPast_->setObjectName("dayShowPast");
    showPast_->setToolTip(TR("A mai nap már lement elemei is, az adásnaplóból (nem szerkeszthetők)"));
    mh->addWidget(dupBtn_);
    dayLockBtn_ = new QPushButton;
    dayLockBtn_->setObjectName("dayLock");
    connect(dayLockBtn_, &QPushButton::clicked, this, [this] {
        if (day_.lockDay) day_.lockDay(dayDate_, !dayLockBtn_->property("locked").toBool());
        refreshDay();
    });
    auto *openAll = new QPushButton(TR("Mind kinyit"));
    Access::free(openAll);
    auto *jump = new QPushButton(TR("Ugrás most"));
    Access::free(jump);
    jump->setToolTip(TR("A mostani órához görget (ma)"));
    auto *del = new QPushButton(TR("Kijelölt törlése"));
    del->setToolTip(TR("A kijelölt sor törlése az adás-playlistből (Delete); a szóló és a betöltött sor nem törölhető"));
    mh->addWidget(dayTitle_);
    mh->addWidget(live);
    mh->addStretch(1);
    mh->addWidget(dayLockBtn_);
    mh->addWidget(showPast_);
    mh->addWidget(openAll);
    mh->addWidget(jump);
    mh->addWidget(del);
    mv->addWidget(mhead);
    shiftBar_ = new QLabel;
    shiftBar_->setObjectName("shiftBar");
    shiftBar_->setWordWrap(true);
    shiftBar_->setStyleSheet(QStringLiteral("QLabel#shiftBar { background: %1; color: %2; padding: 7px 12px; }").arg(theme::c("#17263a").name(), theme::text.name()));
    shiftBar_->hide();
    mv->addWidget(shiftBar_);
    dayTable_ = new PlaylistTable;
    dayTable_->setObjectName("dayTable");
    dayTable_->setColumnCount(ColCount);
    dayTable_->setHorizontalHeaderLabels({TR("Kezdés"), TR("Cím"), TR("Előadó"), TR("Kategória"), TR("Hossz"), TR("Állapot")});
    dayTable_->verticalHeader()->hide();
    dayTable_->verticalHeader()->setDefaultSectionSize(28);
    dayTable_->setShowGrid(false);
    dayTable_->setSelectionBehavior(QAbstractItemView::SelectRows);
    dayTable_->setSelectionMode(QAbstractItemView::ExtendedSelection);
    dayTable_->setContextMenuPolicy(Qt::CustomContextMenu);
    connect(dayTable_, &QWidget::customContextMenuRequested, this, &PlaylistEditorPage::dayContextMenu);
    dayTable_->setEditTriggers(QAbstractItemView::NoEditTriggers);
    dayTable_->setFrameShape(QFrame::NoFrame);
    dayTable_->setIconSize(QSize(12, 12));
    auto *hh = dayTable_->horizontalHeader();
    hh->setDefaultAlignment(Qt::AlignLeft | Qt::AlignVCenter);
    hh->setHighlightSections(false);
    hh->setSectionResizeMode(ColTitle, QHeaderView::Stretch);
    hh->setSectionResizeMode(ColArtist, QHeaderView::Stretch);
    dayTable_->setColumnWidth(ColStart, 80);
    dayTable_->setColumnWidth(ColCat, 140);
    dayTable_->setColumnWidth(ColLen, 64);
    dayTable_->setColumnWidth(ColState, 200);
    makeColumnsResizable(dayTable_, QStringLiteral("playlistEditorDay2"));
    mv->addWidget(dayTable_, 1);
    auto *mfoot = dayBar("panelFooter");
    auto *mf = new QHBoxLayout(mfoot);
    mf->setContentsMargins(10, 7, 10, 7);
    dayInfo_ = new QLabel;
    dayInfo_->setObjectName("small");
    dayInfo_->setWordWrap(true);
    mf->addWidget(dayInfo_, 1);
    mv->addWidget(mfoot);

    split_->insertWidget(1, left);
    split_->insertWidget(3, mid);
    dayLeft_ = left;
    dayMid_ = mid;
    left->hide();
    mid->hide();

    dayDate_ = eter::now().date();
    dayTimer_ = new QTimer(this);
    dayTimer_->setSingleShot(true);
    dayTimer_->setInterval(200);
    connect(dayTimer_, &QTimer::timeout, this, [this] {
        // Húzás közben nem épül újra (a ledobás helye ne csússzon el); csak ha a nap tényleg változott.
        if (QGuiApplication::mouseButtons() != Qt::NoButton) {
            dayTimer_->start();
            return;
        }
        if (daySignature() != daySig_) refreshDay();
    });

    auto go = [this](const QDate &d) { goToDay(d); };
    connect(dayPick_, &QDateEdit::dateChanged, this, [this](const QDate &d) { if (d != dayDate_) goToDay(d); });
    connect(showPast_, &QPushButton::toggled, this, [this] { refreshDay(); });
    connect(dupBtn_, &QPushButton::clicked, this, &PlaylistEditorPage::nextDuplicate);
    connect(prev, &QToolButton::clicked, this, [this, go] { go(dayDate_.addDays(-1)); });
    connect(next, &QToolButton::clicked, this, [this, go] { go(dayDate_.addDays(1)); });
    connect(today, &QPushButton::clicked, this, [go] { go(eter::now().date()); });
    connect(tomorrow, &QPushButton::clicked, this, [go] { go(eter::now().date().addDays(1)); });
    connect(hourList_, &QListWidget::itemClicked, this, [this](QListWidgetItem *it) {
        const int h = it->data(Qt::UserRole).toInt();
        collapsed_.remove(h);
        refreshDay();
        for (int r = 0; r < dayView_.size(); ++r)
            if ((dayView_[r].kind == DayCell::Header || dayView_[r].kind == DayCell::Program) && dayView_[r].hour <= h
                && (r + 1 >= dayView_.size() || std::none_of(dayView_.cbegin() + r + 1, dayView_.cend(), [h](const DayCell &c) { return c.kind == DayCell::Header && c.hour <= h; }))) {
                dayTable_->scrollToItem(dayTable_->item(r, 0), QAbstractItemView::PositionAtTop);
                break;
            }
    });
    connect(genMissing_, &QPushButton::clicked, this, [this] { dayGenerateMissingForTest(); });
    connect(openAll, &QPushButton::clicked, this, [this] {
        collapsed_.clear();
        refreshDay();
    });
    connect(jump, &QPushButton::clicked, this, [this] {
        if (dayDate_ != eter::now().date()) {
            dayDate_ = eter::now().date();
            refreshDay();
        }
        const int h = eter::slotOf(eter::now());
        for (int r = 0; r < dayView_.size(); ++r)
            if (dayView_[r].kind == DayCell::Header && dayView_[r].hour == h) dayTable_->scrollToItem(dayTable_->item(r, 0), QAbstractItemView::PositionAtTop);
    });
    connect(del, &QPushButton::clicked, this, &PlaylistEditorPage::dayRemoveSelected);
    connect(dayTable_, &PlaylistTable::deletePressed, this, &PlaylistEditorPage::dayRemoveSelected);
    connect(dayTable_, &PlaylistTable::rowMoved, this, &PlaylistEditorPage::dayMove);
    connect(dayTable_, &PlaylistTable::itemsDropped, this, &PlaylistEditorPage::dayInsert);
    connect(dayTable_, &PlaylistTable::pathsDropped, this, [this](const QStringList &paths, int at) {
        addPaths(paths, [this, at](const QVector<int> &ids) { dayInsert(ids, at); });
    });
    connect(dayTable_, &QTableWidget::cellClicked, this, [this](int row, int col) {
        if (row < 0 || row >= dayView_.size() || col == ColState || (dayView_[row].kind != DayCell::Header && dayView_[row].kind != DayCell::Program)) return;
        const int h = dayView_[row].kind == DayCell::Program ? -dayView_[row].entryId : dayView_[row].hour;   // a műsor saját kulccsal
        if (collapsed_.contains(h)) collapsed_.remove(h);
        else collapsed_.insert(h);
        refreshDay();
    });
    connect(dayTable_, &QTableWidget::cellDoubleClicked, this, [this](int row, int) {
        if (row >= 0 && row < dayView_.size() && dayView_[row].kind == DayCell::Row) {
            for (const DayRow &r : day_.rows ? day_.rows(dayDate_) : QVector<DayRow>())
                if (r.entryId == dayView_[row].entryId) {
                    emit editRequested(r.item.id);
                    break;
                }
        }
    });
}

void PlaylistEditorPage::setDayMode(bool on)
{
    dayMode_ = on;
    segDays_->setChecked(on);
    segSaved_->setChecked(!on);
    left_->setVisible(!on);
    mid_->setVisible(!on);
    dayLeft_->setVisible(on);
    dayMid_->setVisible(on);
    if (on) refreshDay();
}

void PlaylistEditorPage::showDay(const QDate &date)
{
    dayDate_ = date;
    setDayMode(true);
    scrollToFirstContent();
}

void PlaylistEditorPage::scrollToFirstContent()
{
    for (int r = 0; r < dayView_.size(); ++r)
        if (dayView_[r].kind == DayCell::Row) {
            dayTable_->scrollToItem(dayTable_->item(std::max(0, r - 1), 0), QAbstractItemView::PositionAtTop);
            return;
        }
    dayTable_->scrollToTop();
}

void PlaylistEditorPage::showEvent(QShowEvent *e)
{
    QWidget::showEvent(e);
    if (dayMode_) refreshDay();
}

void PlaylistEditorPage::dayDataChanged()
{
    if (dayMode_ && isVisible() && dayTimer_) dayTimer_->start();
}

int PlaylistEditorPage::firstDayHour() const
{
    const QDateTime now = eter::now();
    if (dayDate_ < now.date()) return eter::daySlots(dayDate_);
    return dayDate_ == now.date() ? eter::slotOf(now) : 0;
}

int PlaylistEditorPage::playlistOf(int hour)
{
    return db_->playlistFor(dayDate_, hour);
}

QString PlaylistEditorPage::daySignature() const
{
    QStringList parts{dayDate_.toString(Qt::ISODate), QString::number(firstDayHour())};
    for (const DayRow &r : day_.rows ? day_.rows(dayDate_) : QVector<DayRow>())
        parts << QStringLiteral("%1:%2:%3:%4:%5:%6").arg(r.entryId).arg(r.playlistId).arg(r.lock).arg(r.start.toSecsSinceEpoch() / 10).arg(r.item.title).arg(r.held);
    QList<int> g = db_->generatedHours(dayDate_).values();
    std::sort(g.begin(), g.end());
    for (int h : g) parts << QString::number(h);
    const QHash<int, int> res = db_->reservedHours(dayDate_);
    const QHash<int, QString> locks = db_->lockedHours(dayDate_);
    for (int h = 0; h < 25; ++h)
        if (locks.contains(h)) parts << QStringLiteral("z%1:%2").arg(h).arg(locks.value(h));
    for (int h = 0; h < 25; ++h)
        if (res.contains(h)) parts << QStringLiteral("f%1:%2").arg(h).arg(res.value(h));
    for (const DayProgram &p : day_.programs ? day_.programs(dayDate_) : QVector<DayProgram>())
        parts << QStringLiteral("m%1:%2:%3:%4:%5").arg(p.id).arg(p.name).arg(p.start.toSecsSinceEpoch()).arg(p.end.toSecsSinceEpoch()).arg(p.aside);
    if (showPast_ && showPast_->isChecked()) parts << QStringLiteral("lement");
    return parts.join(QLatin1Char('|'));
}

// Óraátállítás napján a nap fölött egy sor mondja el, melyik óra van kétszer, vagy melyik marad ki.
void PlaylistEditorPage::updateShiftBar()
{
    if (!shiftBar_) return;
    const int hours = eter::dayHours(dayDate_);
    shiftBar_->setVisible(hours != 24);
    if (hours == 24) return;
    const eter::Shift s = eter::nextShift(eter::dayStart(dayDate_));
    if (!s.at.isValid()) return;
    const QString from = s.from.toString(QStringLiteral("H:mm")), to = s.to.toString(QStringLiteral("H:mm"));
    shiftBar_->setText(hours > 24 ? TR("Óraátállítás, 25 órás nap: %1-kor az óra visszaáll %2-ra. Az ismétlődő óra kétszer van: A (nyári idő), majd B (téli idő).").arg(from, to)
                                  : TR("Óraátállítás, 23 órás nap: %1-kor az óra %2-ra ugrik, a közte lévő óra kimarad.").arg(from, to));
}

void PlaylistEditorPage::refreshDay()
{
    if (!dayTable_) return;
    const bool pastDay = dayDate_ < eter::now().date();
    {
        const QSignalBlocker b(dayPick_);
        dayPick_->setDate(dayDate_);
    }
    dayLive_->setVisible(!pastDay && online_);
    programBtn_->setVisible(!pastDay && online_ && bool(day_.programEdit));
    importBtn_->setVisible(!pastDay && online_ && bool(day_.importLog));
    versionsBtn_->setVisible(!pastDay && online_ && bool(day_.versions));
    const QHash<int, QString> locks = db_->lockedHours(dayDate_);
    const QHash<int, int> reserved = db_->reservedHours(dayDate_);
    const QVector<DayProgram> programs = day_.programs && !pastDay ? day_.programs(dayDate_) : QVector<DayProgram>();
    auto programOf = [&programs](int id) -> const DayProgram * {
        for (const DayProgram &p : programs)
            if (p.id == id) return &p;
        return nullptr;
    };
    showPast_->setVisible(dayDate_ == eter::now().date());
    daySig_ = daySignature();
    const QVector<DayRow> rows = day_.rows ? day_.rows(dayDate_) : QVector<DayRow>();
    const QSet<int> generated = db_->generatedHours(dayDate_);
    const int first = firstDayHour();
    const int slots_ = eter::daySlots(dayDate_);     // 24, óraátállításkor 23 vagy 25 óra
    auto hourText = [this](int h) { return eter::slotName(dayDate_, h); };
    auto hourSpan = [this](int h) { return QStringLiteral("%1 – %2:59").arg(eter::slotName(dayDate_, h)).arg(eter::slotHour(dayDate_, h), 2, 10, QLatin1Char('0')); };
    updateShiftBar();
    QVector<int> gapHours;
    for (int h = 0; h < slots_; ++h)
        if (!eter::slotExists(dayDate_, h)) gapHours << h;
    QHash<int, QVector<const DayRow *>> byHour;
    for (const DayRow &r : rows) byHour[r.hour].push_back(&r);
    // A lement órák az adásnaplóból: múltbeli napnál az egész nap, ma csak kérésre.
    QHash<int, QVector<LogRow>> logs;
    if (pastDay || (dayDate_ == eter::now().date() && showPast_->isChecked()))
        for (const LogRow &l : day_.log ? day_.log(dayDate_) : db_->logBetween(eter::dayStart(dayDate_).toSecsSinceEpoch(), eter::dayStart(dayDate_.addDays(1)).toSecsSinceEpoch()))
            if (l.endedAt > 0 || pastDay) logs[eter::slotOf(eter::local(l.startedAt))].push_back(l);
    auto logMs = [](const LogRow &l) { return l.endedAt > l.startedAt ? (l.endedAt - l.startedAt) * 1000 : 0; };
    QHash<int, Category> cats;
    for (const Category &c : db_->itemCategories()) cats.insert(c.id, c);
    QHash<int, QString> clockNames;
    for (const Clock &c : db_->clocks()) clockNames.insert(c.id, c.name);

    const QLocale loc = QLocale();
    const QString dateText = loc.toString(dayDate_, QStringLiteral("yyyy. MMMM d., dddd"));
    const bool isToday = dayDate_ == eter::now().date();
    dayDate2_->setText(isToday ? TR("Ma") + QStringLiteral(" · ") + loc.toString(dayDate_, QStringLiteral("MMM d."))
                               : dayDate_ == eter::now().date().addDays(-1) ? TR("Tegnap") + QStringLiteral(" · ") + loc.toString(dayDate_, QStringLiteral("MMM d."))
                               : dayDate_ == eter::now().date().addDays(1) ? TR("Holnap") + QStringLiteral(" · ") + loc.toString(dayDate_, QStringLiteral("MMM d."))
                                                                            : loc.toString(dayDate_, QStringLiteral("MMM d., ddd")));
    dayTitle_->setText(pastDay ? TR("%1 – adásnapló (nem szerkeszthető)").arg(dateText) : dateText);

    // A bal oldali óralista és az állapotok
    const int keepHour = hourList_->currentItem() ? hourList_->currentItem()->data(Qt::UserRole).toInt() : -1;
    hourList_->clear();
    QVector<int> missing;
    int total = 0;
    qint64 totalMs = 0;
    auto addHour = [&](int h, const QString &info) {
        auto *it = new QListWidgetItem(hourText(h) + QStringLiteral("   ") + info);
        it->setData(Qt::UserRole, h);
        it->setForeground(QColor("#8a93a0"));
        hourList_->addItem(it);
        if (h == keepHour) hourList_->setCurrentItem(it);
    };
    int logTotal = 0;
    for (int h = 0; h < std::min(first, slots_); ++h) {
        const auto l = logs.value(h);
        if (l.isEmpty() && !pastDay) continue;
        qint64 ms = 0;
        for (const LogRow &r : l) ms += logMs(r);
        logTotal += l.size();
        totalMs += pastDay ? ms : 0;
        addHour(h, l.isEmpty() ? TR("üres") : TR("lement · %1 elem · %2").arg(l.size()).arg(formatMs(ms)));
    }
    for (int h = first; h < slots_; ++h) {
        if (!eter::slotExists(dayDate_, h)) {              // tavasszal kimaradó óra
            addHour(h, TR("nincs ilyen óra"));
            hourList_->item(hourList_->count() - 1)->setFlags(Qt::NoItemFlags);
            continue;
        }
        const auto &list = byHour.value(h);
        qint64 ms = 0;
        for (const DayRow *r : list) ms += r->lenMs;
        total += list.size();
        totalMs += ms;
        const bool gen = generated.contains(h);
        const bool hasClock = db_->clockAt(dayDate_, eter::slotHour(dayDate_, h)) > 0;
        QString info;
        const DayProgram *prog = programOf(reserved.value(h));
        const int heldRows = int(std::count_if(list.cbegin(), list.cend(), [](const DayRow *r) { return r->held != 0; }));
        if (prog && prog->start < eter::slotStart(dayDate_, h)) info = TR("folytatás: %1").arg(prog->name);
        else if (prog) info = TR("védett műsor: %1").arg(prog->name);
        else if (reserved.value(h) && list.isEmpty()) info = TR("foglalt, üres");
        else if (isToday && h == first) info = TR("most szól · %1 elem").arg(list.size());
        else if (!gen && list.isEmpty()) {
            info = hasClock ? TR("nincs generálva") : TR("nincs óraséma");
            if (hasClock) missing << h;
        } else if (list.isEmpty()) info = TR("üres");
        else info = TR("%1 elem · %2").arg(list.size()).arg(formatMs(ms));
        if (locks.contains(h)) info = list.isEmpty() ? TR("zárolt, üres") : TR("zárolt · %1 elem").arg(list.size());
        else if (heldRows) info = TR("%1 zárolt elem").arg(heldRows);
        if (locks.contains(h)) missing.removeAll(h);
        auto *it = new QListWidgetItem(hourText(h) + QStringLiteral("   ") + info);
        it->setData(Qt::UserRole, h);
        if (locks.contains(h) || heldRows) {
            it->setIcon(theme::icon(theme::Icon::Lock, theme::blueSoft, true));
            it->setForeground(theme::blueSoft);
        } else if (reserved.value(h)) it->setForeground(QColor(prog ? "#8fc7ff" : "#9aa3af"));
        else if (!gen && list.isEmpty()) it->setForeground(QColor(hasClock ? "#f5a524" : "#6b7380"));
        hourList_->addItem(it);
        if (h == keepHour) hourList_->setCurrentItem(it);
    }
    {
        const int left = slots_ - first - int(std::count_if(gapHours.cbegin(), gapHours.cend(), [&](int g) { return g >= first; }));
        int lockedHours = 0;
        for (auto it = locks.cbegin(); it != locks.cend(); ++it) lockedHours += it.key() >= first;
        const bool all = left > 0 && lockedHours >= left;
        dayLockBtn_->setText(all ? TR("Nap feloldása…") : TR("Nap zárolása…"));
        dayLockBtn_->setProperty("locked", all);
        dayLockBtn_->setVisible(!pastDay && online_ && bool(day_.lockDay));
    }
    genMissing_->setText(TR("Hiányzó órák generálása (%1)").arg(missing.size()));
    genMissing_->setEnabled(!missing.isEmpty() && bool(day_.generate) && online_);
    genMissing_->setProperty("missing", QVariant::fromValue(missing));
    dayInfo_->setText(pastDay ? (logTotal ? TR("%1 lejátszott elem · %2 · a múltbeli nap nem szerkeszthető").arg(logTotal).arg(formatMs(totalMs))
                                          : TR("Erre a napra nincs adásnapló."))
                      : first >= slots_ ? TR("Ez a nap már elmúlt.")
                                  : TR("%1 óra · %2 elem · %3 · %4 óra nincs generálva · ⊘ zárolt: a szóló és a betöltött sor nem mozgatható, nem törölhető")
                                        .arg(slots_ - first - (int(std::count_if(gapHours.cbegin(), gapHours.cend(), [&](int g) { return g >= first; })))).arg(total).arg(formatMs(totalMs)).arg(missing.size()));

    // A középső lista
    const int keepEntry = [this] {
        const int r = dayTable_->currentRow();
        return r >= 0 && r < dayView_.size() ? dayView_[r].entryId : 0;
    }();
    const int scroll = dayTable_->verticalScrollBar()->value();
    dayView_.clear();
    for (int h = 0; h < std::min(first, slots_); ++h) {
        const int n = int(logs.value(h).size());
        if (!n) continue;
        dayView_.push_back({DayCell::Header, h, 0, 0});
        if (!collapsed_.contains(h))
            for (int k = 0; k < n; ++k) dayView_.push_back({DayCell::Log, h, k, 1});
    }
    for (int h = first; h < slots_; ++h) {
        if (!eter::slotExists(dayDate_, h)) continue;
        const auto &list = byHour.value(h);
        const DayProgram *prog = programOf(reserved.value(h));
        // A műsor egy blokk az óráin át: a lefedett órának nincs külön fejléce (az előző napról átnyúlónál az elsőnek van).
        if (prog && list.isEmpty()) {
            if (h == first && prog->start < eter::slotStart(dayDate_, h)) dayView_.push_back({DayCell::Program, h, prog->id, 0});
            continue;
        }
        const bool plain = std::any_of(list.cbegin(), list.cend(), [](const DayRow *r) { return !r->programId; });
        if (plain || list.isEmpty()) {
            dayView_.push_back({DayCell::Header, h, 0, 0});
            if (!LockDialog::noteText(locks.value(h)).isEmpty()) dayView_.push_back({DayCell::LockNote, h, 0, 0});
        }
        if (list.isEmpty()) {
            dayView_.push_back({reserved.value(h) ? DayCell::Reserved : DayCell::Empty, h, 0, 0});
            continue;
        }
        int inside = 0;
        auto closeProgram = [&] {
            if (const DayProgram *p = programOf(inside); p && p->aside > 0) dayView_.push_back({DayCell::Aside, h, inside, 0});
            inside = 0;
        };
        for (const DayRow *r : list) {
            if (r->programId != inside) {
                closeProgram();
                inside = r->programId;
                if (inside) dayView_.push_back({DayCell::Program, h, inside, 0});
            }
            if (!collapsed_.contains(inside ? -inside : h)) dayView_.push_back({DayCell::Row, h, r->entryId, r->lock});
        }
        closeProgram();
    }
    QHash<int, const DayRow *> byId;
    for (const DayRow &r : rows) byId.insert(r.entryId, &r);
    // Ismétlődő és ütköző események.
    QHash<int, QString> dups;                 // sor → miért
    {
        const qint64 gap = db_->setting("title_separation_min", "240").toLongLong() * 60;
        QHash<int, QDateTime> last;
        QHash<qint64, int> fixAt;
        const DayRow *prev = nullptr;
        for (const DayRow &r : rows) {
            if (r.fixedAt.isValid()) {
                if (fixAt.contains(r.fixedAt.toSecsSinceEpoch())) dups.insert(r.entryId, TR("ütköző fix pont: %1").arg(r.fixedAt.toString(QStringLiteral("HH:mm:ss"))));
                fixAt.insert(r.fixedAt.toSecsSinceEpoch(), r.entryId);
            }
            if (prev && prev->item.id == r.item.id) dups.insert(r.entryId, TR("kétszer egymás után"));
            else if (r.item.kind == QLatin1String("music") && r.start.isValid()) {
                const QDateTime before = last.value(r.item.id);
                if (before.isValid() && before.secsTo(r.start) < gap) dups.insert(r.entryId, TR("ismétlés: %1-kor is").arg(before.toString(QStringLiteral("HH:mm"))));
            }
            if (r.start.isValid()) last.insert(r.item.id, r.start);
            prev = &r;
        }
    }
    dupRows_.clear();
    for (int v = 0; v < dayView_.size(); ++v)
        if (dayView_[v].kind == DayCell::Row && dups.contains(dayView_[v].entryId)) dupRows_ << v;
    dupBtn_->setVisible(!dups.isEmpty());
    dupBtn_->setText(TR("⚠ %1 ismétlődés").arg(dups.size()));

    dayTable_->setUpdatesEnabled(false);
    dayTable_->clearSpans();
    dayTable_->setRowCount(0);
    dayTable_->setRowCount(dayView_.size());
    QFont mono = dayTable_->font();
    QFont bold = dayTable_->font();
    bold.setBold(true);
    int selectRow = -1;
    for (int v = 0; v < dayView_.size(); ++v) {
        const DayCell &c = dayView_[v];
        auto put = [this, v](int col, const QString &text) {
            auto *it = new QTableWidgetItem(text);
            dayTable_->setItem(v, col, it);
            return it;
        };
        if (c.kind == DayCell::Header && c.hour < first) {
            const auto l = logs.value(c.hour);
            qint64 ms = 0;
            for (const LogRow &r : l) ms += logMs(r);
            auto *it = put(ColStart, (collapsed_.contains(c.hour) ? QStringLiteral("▸ ") : QStringLiteral("▾ ")) + hourSpan(c.hour) + QStringLiteral("   ")
                                         + TR("lement · %1 elem · %2").arg(l.size()).arg(formatMs(ms)));
            it->setFont(bold);
            it->setFlags(Qt::ItemIsEnabled);
            it->setForeground(QColor("#8a93a0"));
            it->setBackground(QColor("#1b1e24"));
            dayTable_->setSpan(v, 0, 1, ColCount);
            continue;
        }
        if (c.kind == DayCell::Log) {
            const LogRow l = logs.value(c.hour).value(c.entryId);
            put(ColStart, eter::local(l.startedAt).toString(QStringLiteral("HH:mm:ss")) + eter::foldMark(eter::local(l.startedAt)))->setFont(mono);
            put(ColTitle, l.title);
            put(ColArtist, l.artist);
            put(ColCat, kindLabel(l.kind));
            auto *li = put(ColLen, l.endedAt > 0 ? formatMs(logMs(l)) : QStringLiteral("–"));
            li->setFont(mono);
            li->setTextAlignment(Qt::AlignRight | Qt::AlignVCenter);
            put(ColState, l.endReason == QLatin1String("error") ? TR("hiba") : l.endReason == QLatin1String("stopped") ? TR("leállítva") : TR("lejátszva"));
            for (int col = 0; col < ColCount; ++col)
                if (auto *x = dayTable_->item(v, col)) {
                    x->setForeground(QColor("#8a93a0"));
                    x->setFlags(Qt::ItemIsEnabled | Qt::ItemIsSelectable);
                }
            continue;
        }
        if (c.kind == DayCell::LockNote) {
            auto *it = put(ColStart, TR("„%1”").arg(LockDialog::noteText(locks.value(c.hour))));
            it->setFlags(Qt::ItemIsEnabled);
            it->setForeground(QColor("#9aa3af"));
            it->setBackground(QColor("#1d2833"));
            it->setToolTip(it->text());
            dayTable_->setSpan(v, 0, 1, ColCount);
            continue;
        }
        if (c.kind == DayCell::Program || c.kind == DayCell::Aside || c.kind == DayCell::Reserved) {
            const DayProgram *p = programOf(c.entryId);
            const bool head = c.kind == DayCell::Program;
            const QColor bg(head ? "#16283a" : "#1b1e24");
            QString text;
            if (c.kind == DayCell::Reserved) {
                text = TR("Foglalt óra, szándékosan üres: az ütemező nem készíti el. Az előző óra tart addig, vagy a kezelő tölti ki.");
            } else if (p && head) {
                qint64 ms = 0;
                int n = 0;
                for (const DayRow &r : rows)
                    if (r.programId == p->id) ++n, ms += r.lenMs;
                const qint64 room = p->start.msecsTo(eter::hourStart(p->end.addSecs(300))), diff = room - p->start.msecsTo(p->end);
                QStringList parts{(collapsed_.contains(-p->id) ? QStringLiteral("▸ ") : QStringLiteral("▾ ")) + QStringLiteral("%1 – %2").arg(p->start.toString(QStringLiteral("HH:mm:ss")), p->end.toString(QStringLiteral("HH:mm:ss"))), p->name};
                if (n) parts << TR("%1 elem · %2").arg(n).arg(ProgramDialog::span(ms));
                if (std::llabs(diff) >= 1000 && std::llabs(diff) <= 300000) parts << (diff > 0 ? TR("%1 marad").arg(formatMs(diff)) : TR("%1 túllóg").arg(formatMs(-diff)));
                if (p->start.date() < dayDate_) parts << TR("az előző napról");
                text = parts.join(QStringLiteral("   "));
            } else if (p) {
                text = TR("Félretéve: %1 sor az eredeti műsorból").arg(p->aside);
            }
            auto *it = put(ColStart, text);
            it->setFlags(Qt::ItemIsEnabled);
            it->setBackground(bg);
            if (head) {
                it->setFont(bold);
                it->setIcon(theme::icon(theme::Icon::Shield, theme::blueSoft, true));
                it->setToolTip(text + QLatin1Char('\n') + TR("Kattintás: a műsor kinyitása vagy becsukása"));
            } else {
                it->setForeground(QColor("#9aa3af"));
            }
            auto *cell = new QWidget;
            auto *cl = new QHBoxLayout(cell);
            cl->setContentsMargins(0, 0, 0, 0);
            cl->setSpacing(4);
            cl->addStretch(1);
            auto add = [&](const QString &t, std::function<void()> f) {
                auto *b = new QPushButton(t);
                b->setFocusPolicy(Qt::NoFocus);
                // Az újrarajzolás törli a gombot: a művelet az eseménykezelés után fut.
                connect(b, &QPushButton::clicked, this, [this, f] { QTimer::singleShot(0, this, f); });
                cl->addWidget(b);
            };
            const int id = c.entryId;
            if (c.kind == DayCell::Reserved) {
                if (day_.reserve && online_) add(TR("Foglalás törlése"), [this, h = c.hour] {
                    day_.reserve(playlistOf(h), false);
                    refreshDay();
                });
            } else if (p && head && day_.programEdit) {
                add(TR("Módosítás…"), [this, id] { day_.programEdit(id, dayDate_); refreshDay(); });
                if (p->running && day_.programEnd) add(TR("Befejezés…"), [this, id] { day_.programEnd(id); refreshDay(); });
            } else if (p && day_.programAside) {
                add(TR("Megnézem"), [this, id] { day_.programAside(id); refreshDay(); });
                if (!p->running) add(TR("Eredeti visszaállítása"), [this, id, name = p->name] {
                    if (QMessageBox::question(this, TR("Eredeti visszaállítása"), TR("Kiveszed a(z) „%1” műsort, és visszaállítod az eredetit?").arg(name)) != QMessageBox::Yes) return;
                    day_.programRestore(id);
                    refreshDay();
                });
            }
            // A két gomb több helyet kér, mint az Állapot oszlop: a Hossz oszlopot is elfoglalja.
            const int split = head ? ColLen : ColCat;
            dayTable_->setSpan(v, 0, 1, split);
            dayTable_->setSpan(v, split, 1, ColCount - split);
            auto *st = put(split, QString());
            st->setFlags(Qt::ItemIsEnabled);
            st->setBackground(bg);
            dayTable_->setCellWidget(v, split, cell);
            continue;
        }
        if (c.kind == DayCell::Header) {
            const auto &list = byHour.value(c.hour);
            qint64 ms = 0;
            int count = 0;
            for (const DayRow *r : list)
                if (!r->programId) ++count, ms += r->lenMs;
            const bool gen = generated.contains(c.hour);
            const int held = reserved.value(c.hour);
            const bool locked = locks.contains(c.hour);
            const QColor headBg(locked ? "#1d2833" : "#1b1e24");
            const int clock = db_->clockAt(dayDate_, eter::slotHour(dayDate_, c.hour));
            QStringList parts;
            parts << (list.isEmpty() ? QStringLiteral("· ") : collapsed_.contains(c.hour) ? QStringLiteral("▸ ") : QStringLiteral("▾ ")) + hourSpan(c.hour);
            parts << (clock ? clockNames.value(clock) : TR("nincs óraséma"));
            const DayProgram *heldBy = programOf(held);
            if (heldBy && heldBy->end > eter::slotStart(dayDate_, c.hour).addSecs(3570)) parts << TR("%1 elem · %2").arg(count).arg(formatMs(ms)) << TR("a műsor kezdetéig");
            else if (!list.isEmpty()) parts << TR("%1 elem · %2 · %3").arg(list.size()).arg(formatMs(ms)).arg(signedMs(ms - 3600000));
            else if (held) parts << TR("foglalt");
            else parts << (gen ? TR("üres") : TR("nincs generálva"));
            if (locked) parts << TR("Zárolta: %1").arg(LockDialog::shortText(locks.value(c.hour)));
            auto *it = put(ColStart, parts.join(QStringLiteral("   ")));
            it->setFont(bold);
            it->setFlags(Qt::ItemIsEnabled);
            if (!clock && list.isEmpty()) it->setForeground(QColor("#6b7380"));
            it->setBackground(headBg);
            if (locked) it->setIcon(theme::icon(theme::Icon::Lock, theme::blueSoft, true));
            it->setToolTip((locked ? LockDialog::infoText(locks.value(c.hour)) + QLatin1Char('\n') : QString()) + TR("Kattintás: az óra kinyitása vagy becsukása"));
            dayTable_->setSpan(v, 0, 1, ColState);
            auto *st = put(ColState, QString());
            st->setFlags(Qt::ItemIsEnabled);
            st->setBackground(headBg);
            const bool started = isToday && c.hour <= eter::slotOf(eter::now());
            auto *cell = new QWidget;
            auto *cl = new QHBoxLayout(cell);
            cl->setContentsMargins(0, 0, 0, 0);
            cl->setSpacing(2);
            cl->addStretch(1);
            if (day_.copyHour && online_ && held <= 0) {
                auto *more = new QToolButton;
                more->setText(QStringLiteral("⋯"));
                more->setObjectName("hourMenu");
                more->setAccessibleName(TR("Az óra műveletei"));
                more->setToolTip(TR("Óra másolása, beillesztése, törlése"));
                connect(more, &QToolButton::clicked, this, [this, more, hour = c.hour, n = list.size(), locked] {
                    QMenu m;
                    if (day_.lockHours) {
                        m.addAction(locked ? TR("Óra feloldása…") : TR("Óra zárolása…"), this, [this, hour, locked] {
                            QTimer::singleShot(0, this, [this, hour, locked] {
                                day_.lockHours({playlistOf(hour)}, !locked);
                                refreshDay();
                            });
                        });
                        m.addSeparator();
                    }
                    m.addAction(TR("Óra másolása"), this, [this, hour] { dayCopyHour(hour); })->setEnabled(n > 0);
                    m.addAction(hourClipText_.isEmpty() ? TR("Óra beillesztése") : TR("Beillesztés a meglévők mögé: %1").arg(hourClipText_), this,
                                [this, hour] { dayPasteHour(hour, false); })->setEnabled(!hourClipText_.isEmpty());
                    m.addAction(TR("Beillesztés a meglévők helyére"), this, [this, hour] { dayPasteHour(hour, true); })->setEnabled(!hourClipText_.isEmpty() && n > 0);
                    m.addSeparator();
                    m.addAction(TR("Óra törlése…"), this, [this, hour, n] {
                        if (QMessageBox::question(this, TR("Óra törlése"), TR("Kiveszed a playlistből a(z) %1 óra elemeit (%2)? A szóló és a betöltött sor marad. "
                                                                              "A lépés visszavonható.").arg(eter::slotName(dayDate_, hour)).arg(n)) == QMessageBox::Yes)
                            dayClearHour(hour);
                    })->setEnabled(n > 0);
                    if (day_.reserve && !n) {
                        const int pl = playlistOf(hour);
                        const bool on = db_->hourReserved(pl) == 0;
                        m.addSeparator();
                        m.addAction(on ? TR("Óra lefoglalása (szándékosan üres)") : TR("Foglalás törlése"), this, [this, pl, on] {
                            QTimer::singleShot(0, this, [this, pl, on] {
                                day_.reserve(pl, on);
                                refreshDay();
                            });
                        });
                    }
                    m.exec(more->mapToGlobal(QPoint(0, more->height())));
                });
                cl->addWidget(more);
            }
            dayTable_->setCellWidget(v, ColState, cell);
            if (locked && day_.lockHours && online_) {
                auto *open = new QPushButton(TR("Feloldás"));
                open->setToolTip(LockDialog::infoText(locks.value(c.hour)));
                connect(open, &QPushButton::clicked, this, [this, hour = c.hour] {
                    QTimer::singleShot(0, this, [this, hour] {
                        day_.lockHours({playlistOf(hour)}, false);
                        refreshDay();
                    });
                });
                cl->insertWidget(0, open, 1);
            }
            if (day_.generate && online_ && clock && !started && !held && !locked) {
                auto *btn = new QPushButton(!gen && list.isEmpty() ? TR("Generálás") : TR("Újragenerálás…"));
                if (!gen && list.isEmpty()) btn->setProperty("accent", true);
                btn->setToolTip(!gen && list.isEmpty() ? TR("Az óra elkészítése az óraséma szerint")
                                                       : TR("Az óra újra elkészül az óraséma szerint; az ütemező sorai kicserélődnek, a kézzel betett sorok maradnak"));
                const int hour = c.hour;
                const bool regen = gen || !list.isEmpty();
                connect(btn, &QPushButton::clicked, this, [this, hour, regen] {
                    if (regen && QMessageBox::question(this, TR("Újragenerálás"),
                                                       TR("A(z) %1 óra újra elkészül az óraséma szerint. Az ütemező által betett sorai (a kézi "
                                                          "módosításaikkal együtt) kicserélődnek, a kézzel betett sorok maradnak. Folytatod?")
                                                           .arg(eter::slotName(dayDate_, hour))) != QMessageBox::Yes)
                        return;
                    dayGenerate({hour}, regen);
                });
                cl->insertWidget(0, btn, 1);
            }
            continue;
        }
        if (c.kind == DayCell::Empty) {
            const bool gen = generated.contains(c.hour);
            const bool hasClock = db_->clockAt(dayDate_, eter::slotHour(dayDate_, c.hour)) > 0;
            auto *it = put(ColStart, locks.contains(c.hour) ? TR("Zárolt, üres óra: az ütemező nem készíti el.") : gen || !hasClock ? TR("Üres óra – húzz ide elemeket a hangtárból.")
                                                      : TR("Még nincs legenerálva: Generálás az óraséma szerint, vagy húzz ide elemeket a hangtárból."));
            QFont f = dayTable_->font();
            f.setItalic(true);
            it->setFont(f);
            it->setForeground(QColor("#9aa3af"));
            it->setFlags(Qt::ItemIsEnabled);
            dayTable_->setSpan(v, 0, 1, ColCount);
            continue;
        }
        const DayRow *r = byId.value(c.entryId);
        if (!r) continue;
        put(ColStart, r->start.isValid() ? r->start.toString(QStringLiteral("HH:mm:ss")) + eter::foldMark(r->start) : QStringLiteral("–"))->setFont(mono);
        auto *titleItem = put(ColTitle, (r->lock ? QStringLiteral("⊘  ") : QString()) + cartno::listed(r->item));
        titleItem->setToolTip(r->item.path);
        const bool rowHeld = r->held || (locks.contains(r->hour) && !r->programId);
        if (rowHeld && !r->lock) titleItem->setIcon(theme::icon(theme::Icon::Lock, theme::blueSoft, true));
        put(ColArtist, r->item.artist);
        const Category cat = cats.value(r->item.categoryId);
        auto *ci = put(ColCat, cat.name);
        if (cat.id) ci->setIcon(swatchIcon(QColor(cat.color)));
        auto *li = put(ColLen, formatMs(r->lenMs));
        li->setFont(mono);
        li->setTextAlignment(Qt::AlignRight | Qt::AlignVCenter);
        QString state;
        QColor stateColor("#9aa3af");
        if (r->lock == 1) {
            state = TR("SZÓL · %1").arg(r->player);
            stateColor = QColor("#ffb0b0");
        } else if (r->lock == 2) {
            state = TR("KÉSZENLÉT · %1").arg(r->player);
            stateColor = QColor("#7fe0a0");
        } else if (r->fixedAt.isValid()) {
            state = TR("fix %1").arg(r->fixedAt.toString(QStringLiteral("HH:mm")));
        } else if (r->manual) {
            state = TR("kézzel hozzáadva");
            stateColor = QColor("#5cb0ff");
        }
        if (r->held && !r->lock) {
            const QString t = r->held == 2 ? TR("zárolt sorrend") : TR("zárolt elem");
            state = state.isEmpty() ? t : t + QStringLiteral(" · ") + state;
            stateColor = theme::blueSoft;
        }
        if (const QString why = dups.value(r->entryId); !why.isEmpty()) {
            state = state.isEmpty() ? why : state + QStringLiteral(" · ") + why;
            stateColor = QColor("#f5a524");
        }
        auto *stateItem = put(ColState, state);
        stateItem->setForeground(stateColor);
        stateItem->setToolTip(r->held ? state + QLatin1Char('\n') + LockDialog::infoText(r->heldInfo) : state);
        if (r->held && !r->lock)
            for (int col = 0; col < ColCount; ++col)
                if (auto *x = dayTable_->item(v, col)) x->setBackground(QColor("#1d2833"));
        if (r->lock) {
            const QColor bg(r->lock == 1 ? "#5a1f1f" : "#173a26");
            for (int col = 0; col < ColCount; ++col)
                if (auto *x = dayTable_->item(v, col)) x->setBackground(bg);
        }
        if (r->entryId == keepEntry) selectRow = v;
    }
    dayTable_->setUpdatesEnabled(true);
    dayTable_->verticalScrollBar()->setValue(scroll);
    if (selectRow >= 0) dayTable_->selectRow(selectRow);
}

QVector<int> PlaylistEditorPage::daySelectedRows(int current) const
{
    QVector<int> out;
    for (const QModelIndex &i : dayTable_->selectionModel()->selectedRows())
        if (i.row() < dayView_.size() && dayView_[i.row()].kind == DayCell::Row) out << i.row();
    std::sort(out.begin(), out.end());
    if (!out.contains(current)) out = {current};
    return out;
}

void PlaylistEditorPage::dayContextMenu(const QPoint &pos)
{
    const int at = dayTable_->rowAt(pos.y());
    if (at < 0 || at >= dayView_.size() || dayView_[at].kind != DayCell::Row || !online_) return;
    QVector<int> ids;
    for (int r : daySelectedRows(at)) ids << dayView_[r].entryId;
    bool held = false, program = false;
    for (const DayRow &r : day_.rows ? day_.rows(dayDate_) : QVector<DayRow>())
        if (ids.contains(r.entryId)) held = held || r.held, program = program || r.programId;
    QMenu m(this);
    if (day_.lockRows && !program) {
        // Az ablak és az újrarajzolás a menü bezárása után jön.
        auto run = [this, ids](bool on) {
            QTimer::singleShot(0, this, [this, ids, on] {
                day_.lockRows(ids, on);
                refreshDay();
            });
        };
        m.addAction(TR("Zárolás…"), this, [run] { run(true); });
        if (held) m.addAction(ids.size() == 1 ? TR("Az elem feloldása") : TR("%1 elem feloldása").arg(ids.size()), this, [run] { run(false); });
        m.addSeparator();
    }
    QAction *del = m.addAction(ids.size() == 1 ? TR("Törlés a playlistből") : TR("Törlés a playlistből (%1 sor)").arg(ids.size()), this, [this, at] {
        QTimer::singleShot(0, this, [this, at] {
            if (!dayTable_->selectionModel()->isRowSelected(at)) dayTable_->selectRow(at);
            dayRemoveSelected();
        });
    });
    del->setProperty("danger", true);
    m.exec(dayTable_->viewport()->mapToGlobal(pos));
}

PlaylistEditorPage::Target PlaylistEditorPage::targetFor(int tableRow) const
{
    Target t;
    if (dayView_.isEmpty()) return t;
    if (tableRow < 0) tableRow = 0;
    if (tableRow >= dayView_.size()) {
        t.hour = dayView_.last().hour;
        return t;                                   // az utolsó óra végére
    }
    const DayCell &c = dayView_[tableRow];
    if (c.kind == DayCell::Row) {
        t.before = c.entryId;
        t.hour = c.hour;
        return t;
    }
    if (c.kind == DayCell::Empty) {
        t.hour = c.hour;
        return t;
    }
    if (c.kind == DayCell::LockNote) {               // a zárolás megjegyzésére ejtve: az óra elejére
        t.hour = c.hour;
        if (tableRow + 1 < dayView_.size() && dayView_[tableRow + 1].kind == DayCell::Row) t.before = dayView_[tableRow + 1].entryId;
        return t;
    }
    if (c.kind == DayCell::Reserved || c.kind == DayCell::Aside) {
        t.hour = c.hour;
        return t;
    }
    if (c.kind == DayCell::Program) {               // a műsor fejlécére: közvetlenül a műsor elé
        t.hour = c.hour;
        for (const DayRow &r : day_.rows ? day_.rows(dayDate_) : QVector<DayRow>())
            if (r.programId == c.entryId) {
                t.before = r.entryId;
                break;
            }
        return t;
    }
    // Órafejléc fölé ejtve: az előző óra végére; az első óra fejlécénél az első óra elejére.
    for (int r = tableRow - 1; r >= 0; --r) {
        t.hour = dayView_[r].hour;
        return t;
    }
    t.hour = c.hour;
    for (int r = tableRow + 1; r < dayView_.size() && dayView_[r].hour == c.hour; ++r)
        if (dayView_[r].kind == DayCell::Row) {
            t.before = dayView_[r].entryId;
            break;
        }
    return t;
}

void PlaylistEditorPage::goToDay(const QDate &d)
{
    if (!d.isValid()) return;
    dayDate_ = d;
    collapsed_.clear();
    dupAt_ = -1;
    refreshDay();
    scrollToFirstContent();
}

void PlaylistEditorPage::nextDuplicate()
{
    if (dupRows_.isEmpty()) return;
    dupAt_ = (dupAt_ + 1) % int(dupRows_.size());
    const int r = dupRows_[dupAt_];
    dayTable_->setCurrentCell(r, ColTitle);
    dayTable_->scrollToItem(dayTable_->item(r, ColTitle), QAbstractItemView::PositionAtCenter);
}

// A lement órák az adásnaplóból jönnek: oda nem kerülhet elem.
bool PlaylistEditorPage::editableTarget(const Target &t)
{
    if (!online_) {
        emit message(TR("Nincs kapcsolat a playouttal – a generált napok most nem szerkeszthetők."));
        return false;
    }
    if (dayDate_ >= eter::now().date() && t.hour >= firstDayHour()) return true;
    emit message(TR("A lement óra nem szerkeszthető."));
    return false;
}

void PlaylistEditorPage::dayCopyHour(int hour)
{
    const int n = day_.copyHour ? day_.copyHour(playlistOf(hour)) : 0;
    if (n < 0) return;
    hourClipText_ = n ? QStringLiteral("%1 %2 · %3").arg(dayDate_.toString(Qt::ISODate), eter::slotName(dayDate_, hour), TR("%1 elem").arg(n)) : QString();
    emit message(n ? TR("Óra másolva: %1. A reklámblokkok nem másolódnak, azokat a reklámtervező teszi be.").arg(hourClipText_) : TR("Ebben az órában nincs másolható elem."));
}

void PlaylistEditorPage::dayPasteHour(int hour, bool replace)
{
    if (!editableTarget({0, hour})) return;
    const int n = day_.pasteHour ? day_.pasteHour(playlistOf(hour), replace) : 0;
    if (n < 0) return;                      // nem sikerült: a hibát már jelezte, aki végrehajtotta
    emit message(TR("%1 elem beillesztve a(z) %2 órába. A lépés visszavonható.").arg(n).arg(eter::slotName(dayDate_, hour)));
    refreshDay();
}

void PlaylistEditorPage::dayClearHour(int hour)
{
    if (!editableTarget({0, hour})) return;
    const int n = day_.clearHour ? day_.clearHour(playlistOf(hour)) : 0;
    if (n < 0) return;
    emit message(TR("%1 elem törölve a(z) %2 órából. A lépés visszavonható.").arg(n).arg(eter::slotName(dayDate_, hour)));
    refreshDay();
}

void PlaylistEditorPage::dayHourForTest(const QString &op, int hour)
{
    if (op == QLatin1String("copy")) dayCopyHour(hour);
    else if (op == QLatin1String("paste")) dayPasteHour(hour, false);
    else if (op == QLatin1String("replace")) dayPasteHour(hour, true);
    else dayClearHour(hour);
}

void PlaylistEditorPage::dayMove(int from, int to)
{
    if (!day_.move || from < 0 || from >= dayView_.size()) return;
    const DayCell c = dayView_[from];
    if (c.kind != DayCell::Row) return;
    if (c.lock) {
        emit message(TR("A szóló és a betöltött sor nem mozgatható."));
        return;
    }
    const Target t = targetFor(to);
    if (t.before == c.entryId || !editableTarget(t)) return;
    QVector<int> ids;
    for (int r : daySelectedRows(from))
        if (!dayView_[r].lock) ids << dayView_[r].entryId;
    if (ids.contains(t.before)) return;
    day_.move(ids, t.before, playlistOf(t.hour));
    refreshDay();
}

void PlaylistEditorPage::dayInsert(const QVector<int> &itemIds, int toTableRow)
{
    if (!day_.insert || itemIds.isEmpty() || dayView_.isEmpty()) return;
    const Target t = targetFor(toTableRow);
    if (!editableTarget(t)) return;
    day_.insert(itemIds, t.before, playlistOf(t.hour));
    refreshDay();
}

void PlaylistEditorPage::dayInsertAfterSelection(const QVector<int> &itemIds)
{
    if (dayView_.isEmpty()) {
        emit message(TR("Ezen a napon nincs szerkeszthető óra."));
        return;
    }
    const int r = dayTable_->currentRow();
    if (r < 0 || r >= dayView_.size()) {
        // Nincs kijelölés: az első óra végére.
        int row = 0;
        while (row + 1 < dayView_.size() && dayView_[row + 1].hour == dayView_[0].hour) ++row;
        dayInsert(itemIds, row + 1 < dayView_.size() ? row + 1 : dayView_.size());
        return;
    }
    if (dayView_[r].kind == DayCell::Header) {
        dayInsert(itemIds, r + 1);
        return;
    }
    dayInsert(itemIds, r + 1);
}

void PlaylistEditorPage::dayRemoveSelected()
{
    const int r = dayTable_->currentRow();
    if (!day_.remove || !online_ || r < 0 || r >= dayView_.size() || dayView_[r].kind != DayCell::Row) return;
    if (dayView_[r].lock) {
        emit message(TR("A szóló és a betöltött sor nem törölhető."));
        return;
    }
    QVector<int> ids;
    for (int v : daySelectedRows(r))
        if (!dayView_[v].lock) ids << dayView_[v].entryId;
    day_.remove(ids);
    refreshDay();
}

void PlaylistEditorPage::dayGenerate(const QVector<int> &hours, bool replace)
{
    if (!day_.generate || hours.isEmpty()) return;
    QVector<QDateTime> list;
    for (int h : hours) list << eter::slotStart(dayDate_, h);
    const QString msg = day_.generate(list, replace);
    if (!msg.isEmpty()) emit message(msg);
    refreshDay();
}

QString PlaylistEditorPage::generatedText(const GenerateResult &r)
{
    QStringList parts{TR("%1 órára %2 elem készült").arg(r.hours).arg(r.entries)};
    if (r.adBlocks) parts << TR("%1 reklámblokk").arg(r.adBlocks);
    if (r.expired) parts << TR("%1 lejárt elem kimaradt").arg(r.expired);
    if (r.sweepersSkipped) parts << TR("%1 sweeper kimaradt (nem fér az intróra)").arg(r.sweepersSkipped);
    if (r.crowded) parts << TR("%1 jingle kimaradt (halmozódás)").arg(r.crowded);
    if (r.empty) parts << TR("%1 hely üresen maradt (üres kategória)").arg(r.empty);
    return parts.join(QStringLiteral(" · "));
}

// ---- fejlesztéshez

QStringList PlaylistEditorPage::dayLinesForTest() const
{
    QStringList out;
    for (int r = 0; r < dayTable_->rowCount(); ++r) {
        QStringList cells;
        for (int c = 0; c < ColCount; ++c)
            if (auto *it = dayTable_->item(r, c); it && !it->text().isEmpty()) cells << it->text();
        if (auto *w = dayTable_->cellWidget(r, ColState) ? dayTable_->cellWidget(r, ColState)->findChild<QPushButton *>() : nullptr) cells << QStringLiteral("[%1]").arg(w->text());
        out << cells.join(QStringLiteral(" | "));
    }
    return out;
}

void PlaylistEditorPage::dayDropForTest(int fromTableRow, int toTableRow) { dayMove(fromTableRow, toTableRow); }
void PlaylistEditorPage::dayInsertForTest(const QVector<int> &itemIds, int toTableRow) { dayInsert(itemIds, toTableRow); }

void PlaylistEditorPage::dayRemoveForTest(int tableRow)
{
    dayTable_->selectRow(tableRow);
    dayTable_->setCurrentCell(tableRow, ColTitle);
    dayRemoveSelected();
}

void PlaylistEditorPage::dayGenerateMissingForTest()
{
    const QVector<int> missing = genMissing_->property("missing").value<QVector<int>>();
    dayGenerate(missing, false);
}
