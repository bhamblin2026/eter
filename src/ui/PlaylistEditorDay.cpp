// Playlist szerkesztő – „Generált napok”: az ütemező által generált napok (például a holnapi) szerkesztése.
// A szerkesztő nem tart saját másolatot: minden lépés a főablak műveletein át (DayBackend) azonnal az adás-playlistbe
// kerül, és az adás-playlist minden változása után a nézet újraolvassa a napot. A lejátszott sorok nem látszanak;
// a szóló és a betöltött (készenléti) sor zárolt.
#include "i18n.h"
#include "Widgets.h"
#include "PlaylistEditorPage.h"
#include "Library.h"
#include "PlaylistTable.h"
#include "Theme.h"

#include <QFrame>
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
    prev->setText(QStringLiteral("‹"));
    prev->setAccessibleName(TR("Előző nap"));
    prev->setToolTip(TR("Előző nap"));
    auto *next = new QToolButton;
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
    auto *tomorrow = new QPushButton(TR("Holnap"));
    quick->addWidget(today);
    quick->addWidget(tomorrow);
    lbody->addLayout(quick);
    auto *hl = new QLabel(TR("A nap órái"));
    hl->setObjectName("small");
    lbody->addWidget(hl);
    hourList_ = new QListWidget;
    hourList_->setAccessibleName(TR("A nap órái"));
    lbody->addWidget(hourList_, 1);
    genMissing_ = new QPushButton;
    genMissing_->setToolTip(TR("A nap még nem generált óráinak elkészítése az órasémák szerint"));
    lbody->addWidget(genMissing_);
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
    live->setObjectName("small");
    live->setStyleSheet(QStringLiteral("color: #7fe0a0;"));
    live->setToolTip(TR("Nincs Mentés gomb: minden hozzáadás, törlés és áthúzás rögtön az adás-playlistbe kerül, "
                        "és az adás-playlist változásai itt is azonnal látszanak."));
    auto *openAll = new QPushButton(TR("Mind kinyit"));
    auto *jump = new QPushButton(TR("Ugrás most"));
    jump->setToolTip(TR("A mostani órához görget (ma)"));
    auto *del = new QPushButton(TR("Kijelölt törlése"));
    del->setToolTip(TR("A kijelölt sor törlése az adás-playlistből (Delete); a szóló és a betöltött sor nem törölhető"));
    mh->addWidget(dayTitle_);
    mh->addWidget(live);
    mh->addStretch(1);
    mh->addWidget(openAll);
    mh->addWidget(jump);
    mh->addWidget(del);
    mv->addWidget(mhead);
    dayTable_ = new PlaylistTable;
    dayTable_->setObjectName("dayTable");
    dayTable_->setColumnCount(ColCount);
    dayTable_->setHorizontalHeaderLabels({TR("Kezdés"), TR("Cím"), TR("Előadó"), TR("Kategória"), TR("Hossz"), TR("Állapot")});
    dayTable_->verticalHeader()->hide();
    dayTable_->verticalHeader()->setDefaultSectionSize(28);
    dayTable_->setShowGrid(false);
    dayTable_->setSelectionBehavior(QAbstractItemView::SelectRows);
    dayTable_->setSelectionMode(QAbstractItemView::SingleSelection);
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
    dayTable_->setColumnWidth(ColState, 150);
    makeColumnsResizable(dayTable_, QStringLiteral("playlistEditorDay"));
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

    auto go = [this](const QDate &d) {
        dayDate_ = std::max(d, eter::now().date());
        refreshDay();
        scrollToFirstContent();
    };
    connect(prev, &QToolButton::clicked, this, [this, go] { go(dayDate_.addDays(-1)); });
    connect(next, &QToolButton::clicked, this, [this, go] { go(dayDate_.addDays(1)); });
    connect(today, &QPushButton::clicked, this, [go] { go(eter::now().date()); });
    connect(tomorrow, &QPushButton::clicked, this, [go] { go(eter::now().date().addDays(1)); });
    connect(hourList_, &QListWidget::itemClicked, this, [this](QListWidgetItem *it) {
        const int h = it->data(Qt::UserRole).toInt();
        collapsed_.remove(h);
        refreshDay();
        for (int r = 0; r < dayView_.size(); ++r)
            if (dayView_[r].kind == DayCell::Header && dayView_[r].hour == h) {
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
        dayTable_->scrollToTop();
    });
    connect(del, &QPushButton::clicked, this, &PlaylistEditorPage::dayRemoveSelected);
    connect(dayTable_, &PlaylistTable::deletePressed, this, &PlaylistEditorPage::dayRemoveSelected);
    connect(dayTable_, &PlaylistTable::rowMoved, this, &PlaylistEditorPage::dayMove);
    connect(dayTable_, &PlaylistTable::itemsDropped, this, &PlaylistEditorPage::dayInsert);
    connect(dayTable_, &PlaylistTable::pathsDropped, this, [this](const QStringList &paths, int at) {
        library_->importPaths(paths, [this, at](const QVector<int> &ids) { dayInsert(ids, at); });
    });
    connect(dayTable_, &QTableWidget::cellClicked, this, [this](int row, int col) {
        if (row < 0 || row >= dayView_.size() || dayView_[row].kind != DayCell::Header || col == ColState) return;
        const int h = dayView_[row].hour;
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
    dayDate_ = std::max(date, eter::now().date());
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
    if (dayDate_ < now.date()) return 24;
    return dayDate_ == now.date() ? now.time().hour() : 0;
}

int PlaylistEditorPage::playlistOf(int hour)
{
    return db_->playlistFor(dayDate_, hour);
}

QString PlaylistEditorPage::daySignature() const
{
    QStringList parts{dayDate_.toString(Qt::ISODate), QString::number(firstDayHour())};
    for (const DayRow &r : day_.rows ? day_.rows(dayDate_) : QVector<DayRow>())
        parts << QStringLiteral("%1:%2:%3:%4:%5").arg(r.entryId).arg(r.playlistId).arg(r.lock).arg(r.start.toSecsSinceEpoch() / 10).arg(r.item.title);
    QList<int> g = db_->generatedHours(dayDate_).values();
    std::sort(g.begin(), g.end());
    for (int h : g) parts << QString::number(h);
    return parts.join(QLatin1Char('|'));
}

void PlaylistEditorPage::refreshDay()
{
    if (!dayTable_) return;
    if (dayDate_ < eter::now().date()) dayDate_ = eter::now().date();
    daySig_ = daySignature();
    const QVector<DayRow> rows = day_.rows ? day_.rows(dayDate_) : QVector<DayRow>();
    const QSet<int> generated = db_->generatedHours(dayDate_);
    const int first = firstDayHour();
    QHash<int, QVector<const DayRow *>> byHour;
    for (const DayRow &r : rows) byHour[r.hour].push_back(&r);
    QHash<int, Category> cats;
    for (const Category &c : db_->itemCategories()) cats.insert(c.id, c);
    QHash<int, QString> clockNames;
    for (const Clock &c : db_->clocks()) clockNames.insert(c.id, c.name);

    const QLocale loc = QLocale();
    const QString dateText = loc.toString(dayDate_, QStringLiteral("yyyy. MMMM d., dddd"));
    const bool isToday = dayDate_ == eter::now().date();
    dayDate2_->setText(isToday ? TR("Ma") + QStringLiteral(" · ") + loc.toString(dayDate_, QStringLiteral("MMM d."))
                               : dayDate_ == eter::now().date().addDays(1) ? TR("Holnap") + QStringLiteral(" · ") + loc.toString(dayDate_, QStringLiteral("MMM d."))
                                                                            : loc.toString(dayDate_, QStringLiteral("MMM d., ddd")));
    dayTitle_->setText(TR("%1 – adás-playlist").arg(dateText));

    // A bal oldali óralista és az állapotok
    const int keepHour = hourList_->currentItem() ? hourList_->currentItem()->data(Qt::UserRole).toInt() : -1;
    hourList_->clear();
    QVector<int> missing;
    int total = 0;
    qint64 totalMs = 0;
    for (int h = first; h < 24; ++h) {
        const auto &list = byHour.value(h);
        qint64 ms = 0;
        for (const DayRow *r : list) ms += r->lenMs;
        total += list.size();
        totalMs += ms;
        const bool gen = generated.contains(h);
        const bool hasClock = db_->clockAt(dayDate_, h) > 0;
        QString info;
        if (isToday && h == first) info = TR("most szól · %1 elem").arg(list.size());
        else if (!gen && list.isEmpty()) {
            info = hasClock ? TR("nincs generálva") : TR("nincs óraséma");
            if (hasClock) missing << h;
        } else if (list.isEmpty()) info = TR("üres");
        else info = TR("%1 elem · %2").arg(list.size()).arg(formatMs(ms));
        auto *it = new QListWidgetItem(QStringLiteral("%1:00   %2").arg(h, 2, 10, QLatin1Char('0')).arg(info));
        it->setData(Qt::UserRole, h);
        if (!gen && list.isEmpty()) it->setForeground(QColor(hasClock ? "#f5a524" : "#6b7380"));
        hourList_->addItem(it);
        if (h == keepHour) hourList_->setCurrentItem(it);
    }
    genMissing_->setText(TR("Hiányzó órák generálása (%1)").arg(missing.size()));
    genMissing_->setEnabled(!missing.isEmpty() && bool(day_.generate));
    genMissing_->setProperty("missing", QVariant::fromValue(missing));
    dayInfo_->setText(first >= 24 ? TR("Ez a nap már elmúlt.")
                                  : TR("%1 óra · %2 elem · %3 · %4 óra nincs generálva · ⊘ zárolt: a szóló és a betöltött sor nem mozgatható, nem törölhető")
                                        .arg(24 - first).arg(total).arg(formatMs(totalMs)).arg(missing.size()));

    // A középső lista
    const int keepEntry = [this] {
        const int r = dayTable_->currentRow();
        return r >= 0 && r < dayView_.size() ? dayView_[r].entryId : 0;
    }();
    const int scroll = dayTable_->verticalScrollBar()->value();
    dayView_.clear();
    for (int h = first; h < 24; ++h) {
        const auto &list = byHour.value(h);
        dayView_.push_back({DayCell::Header, h, 0, 0});
        if (list.isEmpty()) {
            dayView_.push_back({DayCell::Empty, h, 0, 0});
            continue;
        }
        if (collapsed_.contains(h)) continue;
        for (const DayRow *r : list) dayView_.push_back({DayCell::Row, h, r->entryId, r->lock});
    }
    QHash<int, const DayRow *> byId;
    for (const DayRow &r : rows) byId.insert(r.entryId, &r);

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
        if (c.kind == DayCell::Header) {
            const auto &list = byHour.value(c.hour);
            qint64 ms = 0;
            for (const DayRow *r : list) ms += r->lenMs;
            const bool gen = generated.contains(c.hour);
            const int clock = db_->clockAt(dayDate_, c.hour);
            QStringList parts;
            parts << QStringLiteral("%1 %2:00 – %2:59").arg(list.isEmpty() ? QStringLiteral("·") : collapsed_.contains(c.hour) ? QStringLiteral("▸") : QStringLiteral("▾"))
                         .arg(c.hour, 2, 10, QLatin1Char('0'));
            parts << (clock ? clockNames.value(clock) : TR("nincs óraséma"));
            if (!list.isEmpty()) parts << TR("%1 elem · %2 · %3").arg(list.size()).arg(formatMs(ms)).arg(signedMs(ms - 3600000));
            else parts << (gen ? TR("üres") : TR("nincs generálva"));
            auto *it = put(ColStart, parts.join(QStringLiteral("   ")));
            it->setFont(bold);
            it->setFlags(Qt::ItemIsEnabled);
            if (!clock && list.isEmpty()) it->setForeground(QColor("#6b7380"));
            it->setBackground(QColor("#1b1e24"));
            it->setToolTip(TR("Kattintás: az óra kinyitása vagy becsukása"));
            dayTable_->setSpan(v, 0, 1, ColState);
            auto *st = put(ColState, QString());
            st->setFlags(Qt::ItemIsEnabled);
            st->setBackground(QColor("#1b1e24"));
            const bool started = isToday && c.hour <= eter::now().time().hour();
            if (day_.generate && clock && !started) {
                auto *btn = new QPushButton(!gen && list.isEmpty() ? TR("Generálás") : TR("Újragenerálás…"));
                if (!gen && list.isEmpty()) btn->setProperty("accent", true);
                btn->setToolTip(!gen && list.isEmpty() ? TR("Az óra elkészítése az óraséma szerint")
                                                       : TR("Az óra újra elkészül az óraséma szerint; az ütemező sorai kicserélődnek, a kézzel betett sorok maradnak"));
                const int hour = c.hour;
                const bool regen = gen || !list.isEmpty();
                connect(btn, &QPushButton::clicked, this, [this, hour, regen] {
                    if (regen && QMessageBox::question(this, TR("Újragenerálás"),
                                                       TR("A(z) %1:00 óra újra elkészül az óraséma szerint. Az ütemező által betett sorai (a kézi "
                                                          "módosításaikkal együtt) kicserélődnek, a kézzel betett sorok maradnak. Folytatod?")
                                                           .arg(hour, 2, 10, QLatin1Char('0'))) != QMessageBox::Yes)
                        return;
                    dayGenerate({hour}, regen);
                });
                dayTable_->setCellWidget(v, ColState, btn);
            }
            continue;
        }
        if (c.kind == DayCell::Empty) {
            const bool gen = generated.contains(c.hour);
            const bool hasClock = db_->clockAt(dayDate_, c.hour) > 0;
            auto *it = put(ColStart, gen || !hasClock ? TR("Üres óra – húzz ide elemeket a hangtárból.")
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
        put(ColStart, r->start.isValid() ? r->start.toString(QStringLiteral("HH:mm:ss")) : QStringLiteral("–"))->setFont(mono);
        put(ColTitle, (r->lock ? QStringLiteral("⊘  ") : QString()) + r->item.title)->setToolTip(r->item.path);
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
        put(ColState, state)->setForeground(stateColor);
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
    if (t.before == c.entryId) return;
    day_.move({c.entryId}, t.before, playlistOf(t.hour));
    refreshDay();
}

void PlaylistEditorPage::dayInsert(const QVector<int> &itemIds, int toTableRow)
{
    if (!day_.insert || itemIds.isEmpty() || dayView_.isEmpty()) return;
    const Target t = targetFor(toTableRow);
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
    if (!day_.remove || r < 0 || r >= dayView_.size() || dayView_[r].kind != DayCell::Row) return;
    if (dayView_[r].lock) {
        emit message(TR("A szóló és a betöltött sor nem törölhető."));
        return;
    }
    day_.remove({dayView_[r].entryId});
    refreshDay();
}

void PlaylistEditorPage::dayGenerate(const QVector<int> &hours, bool replace)
{
    if (!day_.generate || hours.isEmpty()) return;
    QVector<QDateTime> list;
    for (int h : hours) list << QDateTime(dayDate_, QTime(h, 0));
    const QString msg = day_.generate(list, replace);
    if (!msg.isEmpty()) emit message(msg);
    refreshDay();
}

// ---- fejlesztéshez

QStringList PlaylistEditorPage::dayLinesForTest() const
{
    QStringList out;
    for (int r = 0; r < dayTable_->rowCount(); ++r) {
        QStringList cells;
        for (int c = 0; c < ColCount; ++c)
            if (auto *it = dayTable_->item(r, c); it && !it->text().isEmpty()) cells << it->text();
        if (auto *w = qobject_cast<QPushButton *>(dayTable_->cellWidget(r, ColState))) cells << QStringLiteral("[%1]").arg(w->text());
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
