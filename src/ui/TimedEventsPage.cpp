#include "ui/Access.h"
#include "TimedEventsPage.h"
#include "Widgets.h"
#include "i18n.h"
#include "Library.h"
#include "MainWindow.h"
#include "ProgramDialog.h"
#include "SchedulerPage.h"
#include "Theme.h"

#include <QButtonGroup>
#include <QCheckBox>
#include <QComboBox>
#include <QDateEdit>
#include <QFormLayout>
#include <QFrame>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QMessageBox>
#include <QPushButton>
#include <QRadioButton>
#include <QScrollArea>
#include <QSplitter>
#include <QSettings>
#include <QTableWidget>
#include <QTimeEdit>
#include <QVBoxLayout>

static const char *kDayShort[7] = {"H", "K", "Sze", "Cs", "P", "Szo", "V"};

static QFrame *panel()
{
    auto *f = new QFrame;
    f->setObjectName("panel");
    return f;
}

QString TimedEventsPage::actionText(const QString &action)
{
    if (action == QLatin1String("start")) return TR("Azonnal indul");
    if (action == QLatin1String("end")) return TR("A playlist végére");
    if (action == QLatin1String("program")) return TR("Védett műsorként indul");
    return TR("Következőként");
}

QString TimedEventsPage::daysText(const TimedEvent &e)
{
    if (e.date.isValid()) return i18n::locale().toString(e.date, TR("yyyy. MMM d."));
    if ((e.weekdays & 0x7f) == 0x7f) return TR("minden nap");
    if ((e.weekdays & 0x7f) == 0x1f) return TR("hétköznap");
    if ((e.weekdays & 0x7f) == 0x60) return TR("hétvégén");
    QStringList parts;
    for (int d = 0; d < 7; ++d)
        if (e.weekdays & (1 << d)) parts << i18n::text(kDayShort[d]);
    return parts.isEmpty() ? TR("(nincs nap kijelölve)") : parts.join(QStringLiteral(", "));
}

// Óraátállítás: ősszel az ismétlődő órában alapból csak az első alkalom számít; tavasszal a kimaradó órába eső esemény az
// átállítás pillanatában indul (vagy kimarad), lásd eter::ShiftRules.
QDateTime TimedEventsPage::nextOccurrence(const TimedEvent &e, const QDateTime &after)
{
    const QTime t = QTime(0, 0).addSecs(e.timeS);
    const eter::ShiftRules rules = eter::shiftRules();
    auto onDay = [&](const QDate &d) -> QDateTime {
        if (eter::inGap(d, t)) {
            const QDateTime at = eter::hourStart(eter::at(d, t));
            return rules.springEvents && at > after ? at : QDateTime();
        }
        const QDateTime at = eter::at(d, t);
        if (at > after) return at;
        const QDateTime second = eter::at(d, t, true);
        return rules.fallEvents && !e.date.isValid() && second > after ? second : QDateTime();
    };
    if (e.date.isValid()) return onDay(e.date);
    for (int i = 0; i < 8; ++i) {
        const QDate d = after.date().addDays(i);
        if (!(e.weekdays & (1 << (d.dayOfWeek() - 1)))) continue;
        if (const QDateTime at = onDay(d); at.isValid()) return at;
    }
    return {};
}

// Az alkalom szövege; az óraátállítás miatt eltolt eseménynél az eredeti idő is.
QString TimedEventsPage::occurrenceText(const TimedEvent &e, const QDateTime &at, const QString &format)
{
    const QTime t = QTime(0, 0).addSecs(e.timeS);
    QString s = i18n::locale().toString(at, format) + eter::foldMark(at);
    if (eter::inGap(at.date(), t)) s += TR(" (%1 helyett)").arg(t.toString(QStringLiteral("H:mm")));
    return s;
}

TimedEventsPage::TimedEventsPage(Database *db, QWidget *parent) : QWidget(parent), db_(db)
{
    auto *root = new QHBoxLayout(this);
    root->setContentsMargins(0, 0, 0, 0);
    auto *split = new QSplitter(Qt::Horizontal);
    split->setHandleWidth(8);
    split->setChildrenCollapsible(false);
    root->addWidget(split);

    // ---- bal oldal: az események listája
    auto *left = panel();
    auto *lv = new QVBoxLayout(left);
    lv->setContentsMargins(1, 1, 1, 1);
    lv->setSpacing(0);
    auto *head = new QFrame;
    head->setObjectName("panelHeader");
    auto *hh = new QHBoxLayout(head);
    hh->setContentsMargins(10, 8, 10, 8);
    auto *title = new QLabel(TR("Időzítések"));
    title->setObjectName("panelTitle");
    auto *sub = new QLabel(TR("Elem, playlist vagy egy kategória véletlen eleme a megadott időben"));
    sub->setObjectName("small");
    new_ = new QPushButton(TR("Új időzítés"));
    hh->addWidget(title);
    hh->addSpacing(10);
    hh->addWidget(sub);
    hh->addStretch(1);
    hh->addWidget(new_);
    lv->addWidget(head);
    auto *autoStart = new QCheckBox(TR("Manuális módban az „azonnal indul” elem magától elindul"));
    autoStart->setObjectName("timedAutoStart");
    autoStart->setToolTip(TR("Kikapcsolva az időzített elem manuális módban is csak a jobb Ctrl-lal (vagy kézzel) indul; a helyére kerül és betöltve vár."));
    autoStart->setObjectName("timedAutoStart");
    autoStart->setChecked(QSettings().value(QStringLiteral("timed/autoStartManual"), true).toBool());
    connect(autoStart, &QCheckBox::toggled, this, [](bool on) { QSettings().setValue(QStringLiteral("timed/autoStartManual"), on); });
    auto *ac = new QHBoxLayout;
    ac->setContentsMargins(10, 6, 10, 6);
    ac->addWidget(autoStart);
    lv->addLayout(ac);

    table_ = new QTableWidget;
    table_->setColumnCount(6);
    table_->setHorizontalHeaderLabels({TR("Aktív"), TR("Időpont"), TR("Mikor"), TR("Mit"), TR("Művelet"), TR("Következő")});
    table_->verticalHeader()->hide();
    table_->verticalHeader()->setDefaultSectionSize(30);
    table_->setShowGrid(false);
    table_->setSelectionBehavior(QAbstractItemView::SelectRows);
    table_->setSelectionMode(QAbstractItemView::SingleSelection);
    table_->setEditTriggers(QAbstractItemView::NoEditTriggers);
    table_->setFrameShape(QFrame::NoFrame);
    auto *h = table_->horizontalHeader();
    h->setDefaultAlignment(Qt::AlignLeft | Qt::AlignVCenter);
    h->setHighlightSections(false);
    for (int c : {0, 1, 4, 5}) h->setSectionResizeMode(c, QHeaderView::ResizeToContents);
    h->setSectionResizeMode(2, QHeaderView::Interactive);
    h->setSectionResizeMode(3, QHeaderView::Stretch);
    table_->setColumnWidth(2, 150);
    makeColumnsResizable(table_, QStringLiteral("timedEvents"));
    lv->addWidget(table_, 1);
    hint_ = new QLabel(TR("Még nincs időzítés. Az „Új időzítés” gombbal hozz létre egyet, vagy a hangtárban "
                          "egy elemen jobb gombbal válaszd az „Időzítés…” pontot."));
    hint_->setObjectName("small");
    hint_->setWordWrap(true);
    hint_->setAlignment(Qt::AlignCenter);
    hint_->setContentsMargins(30, 30, 30, 30);
    lv->addWidget(hint_, 1);
    split->addWidget(left);

    // ---- jobb oldal: a kijelölt esemény
    auto *right = panel();
    right->setMinimumWidth(380);
    right->setMaximumWidth(460);
    // Alacsony ablakban a mezők görgethetők, a gombok alul mindig látszanak.
    auto *rightOuter = new QVBoxLayout(right);
    rightOuter->setContentsMargins(1, 1, 1, 1);
    rightOuter->setSpacing(0);
    auto *scroll = new QScrollArea;
    scroll->setFrameShape(QFrame::NoFrame);
    scroll->setWidgetResizable(true);
    scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    auto *form0 = new QWidget;
    form0->setObjectName(QStringLiteral("timedForm"));
    scroll->setStyleSheet(QStringLiteral("QScrollArea, #timedForm { background: transparent; }"));
    scroll->setWidget(form0);
    rightOuter->addWidget(scroll, 1);
    auto *rv = new QVBoxLayout(form0);
    rv->setContentsMargins(15, 13, 15, 8);
    rv->setSpacing(10);
    formTitle_ = new QLabel;
    formTitle_->setObjectName("caption");
    rv->addWidget(formTitle_);

    auto *what = new QLabel(TR("MIT"));
    what->setObjectName("caption");
    rv->addWidget(what);
    srcItem_ = new QRadioButton(TR("Elem a hangtárból"));
    srcPlaylist_ = new QRadioButton(TR("Mentett playlist"));
    auto *srcGroup = new QButtonGroup(this);
    srcGroup->addButton(srcItem_);
    srcGroup->addButton(srcPlaylist_);
    srcCategory_ = new QRadioButton(TR("Véletlen elem kategóriából"));
    srcCategory_->setObjectName("timedCategorySource");
    srcGroup->addButton(srcCategory_);
    auto *itemRow = new QHBoxLayout;
    sourceLabel_ = new QLabel;
    sourceLabel_->setWordWrap(true);
    chooseItem_ = new QPushButton(TR("Választás…"));
    itemRow->addWidget(srcItem_);
    itemRow->addWidget(sourceLabel_, 1);
    itemRow->addWidget(chooseItem_);
    rv->addLayout(itemRow);
    auto *plRow = new QHBoxLayout;
    playlist_ = new QComboBox;
    playlist_->setIconSize(QSize(12, 12));
    playlist_->setAccessibleName(TR("Mentett playlist"));
    plRow->addWidget(srcPlaylist_);
    plRow->addWidget(playlist_, 1);
    rv->addLayout(plRow);
    rv->addWidget(srcCategory_);
    category_ = new QComboBox;
    category_->setObjectName("timedCategory");
    category_->setIconSize(QSize(12, 12));
    category_->setAccessibleName(TR("Kategória"));
    auto *catRow = new QHBoxLayout;
    catRow->setContentsMargins(22, 0, 0, 0);
    catRow->addWidget(category_, 1);
    rv->addLayout(catRow);
    categoryNote_ = new QLabel;
    categoryNote_->setObjectName("small");
    categoryNote_->setWordWrap(true);
    categoryNote_->setContentsMargins(22, 0, 0, 0);
    rv->addWidget(categoryNote_);

    auto *when = new QLabel(TR("MIKOR"));
    when->setObjectName("caption");
    rv->addSpacing(6);
    rv->addWidget(when);
    auto *form = new QFormLayout;
    form->setHorizontalSpacing(10);
    form->setVerticalSpacing(8);
    time_ = new QTimeEdit;
    time_->setDisplayFormat("HH:mm:ss");
    time_->setAccessibleName(TR("Időpont"));
    form->addRow(TR("Időpont"), time_);
    rv->addLayout(form);
    once_ = new QRadioButton(TR("Egyszer, ezen a napon:"));
    weekly_ = new QRadioButton(TR("Hetente, ezeken a napokon:"));
    auto *repGroup = new QButtonGroup(this);
    repGroup->addButton(once_);
    repGroup->addButton(weekly_);
    date_ = new QDateEdit;
    date_->setCalendarPopup(true);
    date_->setDisplayFormat(TR("yyyy. MM. dd."));
    auto *onceRow = new QHBoxLayout;
    onceRow->addWidget(once_);
    onceRow->addWidget(date_, 1);
    rv->addLayout(onceRow);
    rv->addWidget(weekly_);
    auto *dayRow = new QHBoxLayout;
    dayRow->setContentsMargins(22, 0, 0, 0);
    for (int d = 0; d < 7; ++d) {
        days_[d] = new QCheckBox(i18n::text(kDayShort[d]));
        dayRow->addWidget(days_[d]);
    }
    dayRow->addStretch(1);
    rv->addLayout(dayRow);

    auto *how = new QLabel(TR("MŰVELET"));
    how->setObjectName("caption");
    rv->addSpacing(6);
    rv->addWidget(how);
    action_ = new QComboBox;
    action_->addItem(actionText("next"), QStringLiteral("next"));
    action_->addItem(actionText("end"), QStringLiteral("end"));
    action_->addItem(actionText("start"), QStringLiteral("start"));
    action_->addItem(actionText("program"), QStringLiteral("program"));
    action_->setItemData(3, TR("Öt perccel előbb bekerül a playlistbe; az időpontban elindul, és a végéig fix pont, időzítés és igazítás nem bontja meg, több órán át sem. A lefedett órák eredeti műsorát félreteszi."), Qt::ToolTipRole);
    action_->setItemData(0, TR("Öt perccel előbb bekerül a playlistbe, fix időponttal; az időpontban a „Fix időpontkor” szabály szerint indul (kiúsztatja vagy megvárja a szóló elemet). Az óraséma ugyanerre az időre eső fix eleme utána szól."), Qt::ToolTipRole);
    action_->setItemData(1, TR("A kézzel betett elemek után, a playlist végére kerül"), Qt::ToolTipRole);
    action_->setItemData(2, TR("Öt perccel előbb bekerül a playlistbe, fix időponttal; az időpontban elindul, a szóló elemet kiúsztatja – manuális módban is. Az óraséma ugyanerre az időre eső fix eleme utána szól."), Qt::ToolTipRole);
    rv->addWidget(action_);
    auto *pr = new QHBoxLayout;
    programNote_ = new QLabel;
    programNote_->setObjectName("small");
    programNote_->setWordWrap(true);
    programBtn_ = new QPushButton(TR("Beállítások…"));
    programBtn_->setObjectName("timedProgram");
    pr->addWidget(programNote_, 1);
    pr->addWidget(programBtn_, 0, Qt::AlignTop);
    rv->addLayout(pr);
    connect(programBtn_, &QPushButton::clicked, this, &TimedEventsPage::editProgram);
    clash_ = new QLabel;
    clash_->setObjectName("timedClash");
    clash_->setWordWrap(true);
    clash_->setStyleSheet(QStringLiteral("color: %1;").arg(theme::c("#f5a524").name()));
    rv->addWidget(clash_);
    enabled_ = new QCheckBox(TR("Aktív"));
    rv->addWidget(enabled_);
    nextRun_ = new QLabel;
    nextRun_->setObjectName("small");
    nextRun_->setWordWrap(true);
    rv->addWidget(nextRun_);
    auto *note = new QLabel(TR("Az időzítés csak akkor fut le, ha a program az adott időpontban fut. "
                               "Ha a program akkor nem futott, az alkalom kimarad."));
    note->setObjectName("small");
    note->setWordWrap(true);
    rv->addWidget(note);
    rv->addStretch(1);
    auto *buttons = new QHBoxLayout;
    buttons->setContentsMargins(15, 8, 15, 13);
    delete_ = new QPushButton(TR("Törlés"));
    save_ = new QPushButton(TR("Mentés"));
    save_->setProperty("accent", true);
    buttons->addWidget(delete_);
    buttons->addStretch(1);
    buttons->addWidget(save_);
    rightOuter->addLayout(buttons);
    split->addWidget(right);
    split->setStretchFactor(0, 1);
    split->setStretchFactor(1, 0);

    connect(new_, &QPushButton::clicked, this, [this] {
        if (!confirmDiscard()) return;
        save_->setEnabled(false);
        table_->clearSelection();
        clearForm();
    });
    connect(table_, &QTableWidget::itemSelectionChanged, this, &TimedEventsPage::showCurrent);
    Access::tagClick(table_);
    connect(table_, &QTableWidget::cellClicked, this, [this](int r, int c) {
        // Az „Aktív” oszlopra kattintva be- és kikapcsol.
        if (c != 0 || r < 0 || r >= events_.size()) return;
        TimedEvent e = events_[r];
        e.enabled = !e.enabled;
        db_->saveTimedEvent(e);
    });
    connect(chooseItem_, &QPushButton::clicked, this, [this] {
        if (picker_) picker_->close();
        auto *dlg = new ItemPickerDialog(db_, window(), QStringLiteral("picker_category_event"));
        dlg->setAttribute(Qt::WA_DeleteOnClose);
        picker_ = dlg;
        connect(dlg, &ItemPickerDialog::picked, this, [this](int id) {
            const Item it = db_->item(id);
            itemId_ = it.id;
            itemTitle_ = it.artist.isEmpty() ? it.title : QStringLiteral("%1 – %2").arg(it.artist, it.title);
            srcItem_->setChecked(true);
            updateSource();
            markDirty();
        });
        dlg->setModal(false);
        dlg->show();
    });
    for (QRadioButton *b : {srcItem_, srcPlaylist_, srcCategory_, once_, weekly_})
        connect(b, &QRadioButton::toggled, this, [this] { updateSource(); markDirty(); });
    connect(playlist_, &QComboBox::activated, this, [this] { srcPlaylist_->setChecked(true); markDirty(); });
    connect(category_, &QComboBox::activated, this, [this] { srcCategory_->setChecked(true); updateSource(); markDirty(); });
    connect(time_, &QTimeEdit::timeChanged, this, &TimedEventsPage::markDirty);
    connect(date_, &QDateEdit::dateChanged, this, [this] { once_->setChecked(true); markDirty(); });
    for (QCheckBox *c : days_)
        connect(c, &QCheckBox::toggled, this, [this](bool on) { if (on) weekly_->setChecked(true); markDirty(); });
    connect(action_, &QComboBox::activated, this, &TimedEventsPage::markDirty);
    connect(action_, &QComboBox::currentIndexChanged, this, &TimedEventsPage::updateProgram);
    connect(time_, &QTimeEdit::timeChanged, this, &TimedEventsPage::updateProgram);
    connect(playlist_, &QComboBox::currentIndexChanged, this, &TimedEventsPage::updateProgram);
    connect(enabled_, &QCheckBox::toggled, this, &TimedEventsPage::markDirty);
    connect(save_, &QPushButton::clicked, this, &TimedEventsPage::save);
    connect(delete_, &QPushButton::clicked, this, &TimedEventsPage::remove);
    connect(db_, &Database::timedEventsChanged, this, [this] { reload(editingId_); });
    connect(db_, &Database::savedPlaylistsChanged, this, [this] { reloadPlaylists(); reload(editingId_); });
    connect(db_, &Database::itemsChanged, this, [this] { reloadCategories(); reload(editingId_); });
    connect(db_, &Database::categoriesChanged, this, [this] { reloadCategories(); reload(editingId_); });

    reloadPlaylists();
    reloadCategories();
    reload();
    clearForm();
}

void TimedEventsPage::rowRenumbered(const QString &table, int before, int now)
{
    if (table == QLatin1String("saved_playlists")) {
        const bool chosen = playlist_->currentData().toInt() == before;
        reloadPlaylists();
        if (chosen) playlist_->setCurrentIndex(std::max(0, playlist_->findData(now)));
    } else if (table != QLatin1String("timed_events")) {
        return;
    }
    if (editingId_ == before && table == QLatin1String("timed_events")) editingId_ = now;
    for (TimedEvent &e : events_) {
        if (table == QLatin1String("timed_events") && e.id == before) e.id = now;
        if (table == QLatin1String("saved_playlists") && e.playlistId == before) e.playlistId = now;
    }
}

void TimedEventsPage::reloadPlaylists()
{
    const int keep = playlist_->currentData().toInt();
    playlist_->clear();
    for (const SavedPlaylist &p : db_->savedPlaylists())
        playlist_->addItem(swatchIcon(QColor(p.color)), QStringLiteral("%1  (%2 · %3)").arg(p.name, p.categoryName).arg(formatMs(p.durationMs)), p.id);
    if (playlist_->count() == 0) playlist_->addItem(TR("Még nincs mentett playlist"), 0);
    playlist_->setCurrentIndex(std::max(0, playlist_->findData(keep)));
}

void TimedEventsPage::reloadCategories()
{
    const int keep = category_->currentData().toInt();
    category_->clear();
    for (const Category &c : db_->itemCategories())
        category_->addItem(swatchIcon(QColor(c.color)), QStringLiteral("%1  (%2)").arg(c.label(), i18n::locale().toString(c.branchCount)), c.id);
    if (category_->count() == 0) category_->addItem(TR("Még nincs kategória"), 0);
    category_->setCurrentIndex(std::max(0, category_->findData(keep)));
}

void TimedEventsPage::reload(int selectId)
{
    events_ = db_->timedEvents();
    const QDateTime now = eter::now();
    table_->blockSignals(true);
    table_->setRowCount(events_.size());
    QFont mono(theme::baseFamily());
    mono.setPixelSize(12);
    int select = -1;
    for (int r = 0; r < events_.size(); ++r) {
        const TimedEvent &e = events_[r];
        const QDateTime next = e.enabled ? nextOccurrence(e, now) : QDateTime();
        const QString what = e.categoryId ? TR("Véletlen: %1").arg(e.label) : (e.playlistId ? TR("Playlist: ") : QString()) + e.label;
        const QString cells[6] = {e.enabled ? QStringLiteral("●") : QStringLiteral("○"),
                                  QTime(0, 0).addSecs(e.timeS).toString("HH:mm:ss"), daysText(e), what, actionText(e.action),
                                  next.isValid() ? occurrenceText(e, next, TR("MMM d. HH:mm")) : QStringLiteral("–")};
        for (int c = 0; c < 6; ++c) {
            auto *item = table_->item(r, c);
            if (!item) {
                item = new QTableWidgetItem;
                table_->setItem(r, c, item);
            }
            item->setText(cells[c]);
            item->setForeground(e.enabled ? (c == 0 ? theme::green : theme::text) : theme::c("#6b7380"));
            if (c == 1 || c == 5) item->setFont(mono);
            if (c == 0) {
                item->setTextAlignment(Qt::AlignCenter);
                item->setToolTip(e.enabled ? TR("Aktív – kattints a kikapcsoláshoz") : TR("Kikapcsolva – kattints a bekapcsoláshoz"));
            }
        }
        if (e.id == selectId) select = r;
    }
    table_->blockSignals(false);
    table_->setVisible(!events_.isEmpty());
    hint_->setVisible(events_.isEmpty());
    if (save_->isEnabled() && (select >= 0 || !selectId)) {
        // Szerkesztés közben frissült a lista (például lefutott egy időzítés): a félbehagyott módosítás marad.
        const QSignalBlocker b(table_);
        if (select >= 0) table_->selectRow(select);
        else table_->clearSelection();
    } else if (select >= 0) {
        table_->selectRow(select);
    } else if (selectId) {
        clearForm();
    }
}

void TimedEventsPage::clearForm()
{
    loading_ = true;
    editingId_ = 0;
    itemId_ = 0;
    itemTitle_.clear();
    formTitle_->setText(TR("ÚJ IDŐZÍTÉS"));
    srcItem_->setChecked(true);
    const QDateTime soon = eter::now().addSecs(3600);
    time_->setTime(QTime(soon.time().hour(), 0));
    date_->setDate(soon.date());
    once_->setChecked(true);
    for (QCheckBox *c : days_) c->setChecked(false);
    action_->setCurrentIndex(0);
    program_.clear();
    enabled_->setChecked(true);
    delete_->setEnabled(false);
    loading_ = false;
    updateSource();
    save_->setEnabled(false);
    nextRun_->clear();
}

void TimedEventsPage::newForItem(int itemId)
{
    table_->clearSelection();
    clearForm();
    const Item it = db_->item(itemId);
    if (!it.id) return;
    itemId_ = it.id;
    itemTitle_ = it.artist.isEmpty() ? it.title : QStringLiteral("%1 – %2").arg(it.artist, it.title);
    updateSource();
    markDirty();
    time_->setFocus();
}

bool TimedEventsPage::confirmDiscard()
{
    if (!save_->isEnabled()) return true;
    return QMessageBox::question(this, TR("Nem mentett módosítások"), TR("A szerkesztett időzítés módosításai nincsenek elmentve. Elveted őket?"),
                                 QMessageBox::Yes | QMessageBox::No, QMessageBox::No) == QMessageBox::Yes;
}

void TimedEventsPage::showCurrent()
{
    const int r = table_->currentRow();
    if (r < 0 || r >= events_.size() || table_->selectedItems().isEmpty()) return;
    if (save_->isEnabled() && events_[r].id != editingId_ && !confirmDiscard()) {
        const QSignalBlocker b(table_);                 // marad a szerkesztett időzítés
        table_->clearSelection();
        for (int k = 0; k < events_.size(); ++k)
            if (editingId_ && events_[k].id == editingId_) table_->selectRow(k);
        return;
    }
    const TimedEvent e = events_[r];
    loading_ = true;
    editingId_ = e.id;
    formTitle_->setText(TR("A KIJELÖLT IDŐZÍTÉS"));
    itemId_ = e.itemId;
    itemTitle_.clear();
    if (e.itemId) {
        const Item it = db_->item(e.itemId);
        itemTitle_ = it.artist.isEmpty() ? it.title : QStringLiteral("%1 – %2").arg(it.artist, it.title);
        srcItem_->setChecked(true);
    } else if (e.categoryId) {
        srcCategory_->setChecked(true);
        category_->setCurrentIndex(std::max(0, category_->findData(e.categoryId)));
    } else {
        srcPlaylist_->setChecked(true);
        playlist_->setCurrentIndex(std::max(0, playlist_->findData(e.playlistId)));
    }
    time_->setTime(QTime(0, 0).addSecs(e.timeS));
    if (e.date.isValid()) {
        once_->setChecked(true);
        date_->setDate(e.date);
    } else {
        weekly_->setChecked(true);
    }
    for (int d = 0; d < 7; ++d) days_[d]->setChecked(e.weekdays & (1 << d));
    program_ = e.program;
    action_->setCurrentIndex(std::max(0, action_->findData(e.action)));
    enabled_->setChecked(e.enabled);
    delete_->setEnabled(true);
    loading_ = false;
    updateSource();
    save_->setEnabled(false);
    const QDateTime next = e.enabled ? nextOccurrence(e, eter::now()) : QDateTime();
    nextRun_->setText(next.isValid() ? TR("Legközelebb: %1").arg(occurrenceText(e, next, TR("yyyy. MMM d., dddd HH:mm:ss")))
                                     : (e.enabled ? TR("Nincs több alkalom.") : TR("Kikapcsolva.")));
}

void TimedEventsPage::updateSource()
{
    sourceLabel_->setText(itemId_ ? itemTitle_ : TR("(nincs kiválasztva)"));
    sourceLabel_->setEnabled(srcItem_->isChecked());
    playlist_->setEnabled(srcPlaylist_->isChecked());
    category_->setEnabled(srcCategory_->isChecked());
    categoryNote_->setVisible(srcCategory_->isChecked());
    categoryNote_->setText(TR("Minden alkalommal egy elem, az alkategóriákból is: a legrégebben szóltak közül véletlenszerűen, az ismétlési szabályok, az "
                              "érvényesség és a napszak szerint. Ami új elem a kategóriába kerül, magától sorra kerül."));
    date_->setEnabled(once_->isChecked());
    for (QCheckBox *c : days_) c->setEnabled(weekly_->isChecked());
    updateProgram();
}

// A védett műsor hossza a jelenlegi beállításokkal, és hogy melyik másik időzítés esik bele (az aznap kimarad).
void TimedEventsPage::updateProgram()
{
    const bool on = action_->currentData().toString() == QLatin1String("program");
    programNote_->setVisible(on);
    programBtn_->setVisible(on);
    clash_->clear();
    auto lengthOf = [this](const TimedEvent &e, const GuardSettings &s) {
        qint64 ms = 0;
        if (e.itemId) ms = MainWindow::programItemMs(db_->item(e.itemId), s.natural);
        else if (e.categoryId) {                           // előre nem tudni, melyik elem lesz: a leghosszabbal számol
            const QSet<int> branch = db_->categoryBranch(e.categoryId);
            for (const Item &it : db_->items())
                if (it.enabled && it.inAnyCategory(branch)) ms = std::max(ms, MainWindow::programItemMs(it, s.natural));
        } else
            for (const Item &it : db_->savedPlaylistItems(e.playlistId)) ms += MainWindow::programItemMs(it, s.natural);
        return ms;
    };
    const QDateTime now = eter::now();
    QStringList hits;
    if (on) {
        const GuardSettings s = GuardSettings::fromJson(program_);
        TimedEvent e;
        e.itemId = srcItem_->isChecked() ? itemId_ : 0;
        e.playlistId = srcPlaylist_->isChecked() ? playlist_->currentData().toInt() : 0;
        e.categoryId = srcCategory_->isChecked() ? category_->currentData().toInt() : 0;
        const qint64 ms = lengthOf(e, s);
        QStringList t{s.protect ? TR("Védelem a teljes műsorra") : TR("Védelem nélkül")};
        if (s.natural) t << TR("természetes lejátszás");
        const QTime from = time_->time();
        programNote_->setText(t.join(QStringLiteral(", ")) + QLatin1Char('.')
                              + (ms > 0 ? QLatin1Char('\n') + (e.categoryId ? TR("A leghosszabb elemmel: %1 – %2") : TR("Szól: %1 – %2")).arg(from.toString(QStringLiteral("HH:mm:ss")), from.addMSecs(int(ms % 86400000)).toString(QStringLiteral("HH:mm:ss"))) : QString()));
        if (s.protect && ms > 0)
            for (const TimedEvent &x : std::as_const(events_)) {
                if (x.id == editingId_ || !x.enabled) continue;
                const int d = (x.timeS - QTime(0, 0).secsTo(from) + 86400) % 86400;
                if (d * 1000LL >= ms || (d == 0 && x.action == QLatin1String("program"))) continue;
                hits << QStringLiteral("%1 %2").arg(QTime(0, 0).addSecs(x.timeS).toString(QStringLiteral("HH:mm")), x.label);
            }
        if (!hits.isEmpty()) clash_->setText(TR("A műsorba esik, ezért azokon a napokon kimarad: %1.").arg(hits.mid(0, 4).join(QStringLiteral(", ")) + (hits.size() > 4 ? QStringLiteral(" …") : QString())));
    } else if (editingId_) {
        // Ez az időzítés esik-e egy védett műsorba a következő alkalmával.
        for (const TimedEvent &me : std::as_const(events_)) {
            if (me.id != editingId_ || !me.enabled) continue;
            const QDateTime at = nextOccurrence(me, now);
            if (!at.isValid()) break;
            for (const TimedEvent &x : std::as_const(events_)) {
                if (!x.enabled || x.action != QLatin1String("program")) continue;
                const GuardSettings s = GuardSettings::fromJson(x.program);
                const QDateTime p = nextOccurrence(x, at.addSecs(-86400));
                if (!s.protect || !p.isValid() || p > at || p.msecsTo(at) >= lengthOf(x, s)) continue;
                clash_->setText(TR("A következő alkalma (%1) a „%2” védett műsorba esik, ezért aznap kimarad.").arg(i18n::locale().toString(at, TR("MMM d. HH:mm")), x.label));
            }
        }
    }
    clash_->setVisible(!clash_->text().isEmpty());
}

void TimedEventsPage::editProgram()
{
    ProgramDialog d(db_, ProgramDialog::Settings, this);
    d.setSettings(GuardSettings::fromJson(program_));
    if (d.exec() != QDialog::Accepted) return;
    program_ = d.settings().toJson();
    updateProgram();
    markDirty();
}

void TimedEventsPage::markDirty()
{
    if (loading_) return;
    save_->setEnabled(true);
    nextRun_->setText(TR("Nem mentett módosítás."));
}

void TimedEventsPage::save()
{
    TimedEvent e;
    for (const TimedEvent &old : events_)
        if (old.id == editingId_) e = old;
    e.id = editingId_;
    if (srcItem_->isChecked()) {
        if (!itemId_) {
            emit message(TR("Válassz elemet a hangtárból a „Választás…” gombbal."));
            return;
        }
        e.itemId = itemId_;
        e.playlistId = e.categoryId = 0;
    } else if (srcCategory_->isChecked()) {
        if (!category_->currentData().toInt()) {
            emit message(TR("Válassz kategóriát."));
            return;
        }
        e.itemId = e.playlistId = 0;
        e.categoryId = category_->currentData().toInt();
    } else {
        if (!playlist_->currentData().toInt()) {
            emit message(TR("Nincs kiválasztható mentett playlist; a Playlist szerkesztőben készíthetsz egyet."));
            return;
        }
        e.itemId = e.categoryId = 0;
        e.playlistId = playlist_->currentData().toInt();
    }
    const QTime t = time_->time();
    e.timeS = t.hour() * 3600 + t.minute() * 60 + t.second();
    if (once_->isChecked()) {
        e.date = date_->date();
        e.weekdays = 0;
    } else {
        e.date = QDate();
        e.weekdays = 0;
        for (int d = 0; d < 7; ++d)
            if (days_[d]->isChecked()) e.weekdays |= 1 << d;
        if (!e.weekdays) {
            emit message(TR("Jelölj ki legalább egy napot."));
            return;
        }
    }
    e.action = action_->currentData().toString();
    e.program = e.action == QLatin1String("program") ? GuardSettings::fromJson(program_).toJson() : QString();
    e.enabled = enabled_->isChecked();
    const QDateTime now = eter::now();
    if (once_->isChecked() && eter::at(e.date, t) <= now) {
        emit message(TR("Ez az időpont már elmúlt; adj meg egy későbbit."));
        return;
    }
    // Ha az időpont módosult, a mostani napon már lefutott alkalom ne akadályozza az újat.
    if (e.lastFiredAt >= now.toSecsSinceEpoch()) e.lastFiredAt = 0;
    const int id = db_->saveTimedEvent(e);
    if (!id) {
        emit message(TR("Az időzítés nem menthető: az adatbázis most nem írható."));
        return;
    }
    editingId_ = id;
    save_->setEnabled(false);
    reload(id);
    const QDateTime next = e.enabled ? nextOccurrence(e, now) : QDateTime();
    emit message(next.isValid() ? TR("Időzítés elmentve. Legközelebb: %1").arg(occurrenceText(e, next, TR("yyyy. MMM d., dddd HH:mm:ss")))
                                : TR("Időzítés elmentve."));
}

void TimedEventsPage::remove()
{
    if (!editingId_) return;
    if (QMessageBox::question(this, TR("Időzítés törlése"), TR("Törlöd a kijelölt időzítést?"),
                              QMessageBox::Yes | QMessageBox::No, QMessageBox::No) != QMessageBox::Yes)
        return;
    save_->setEnabled(false);
    db_->deleteTimedEvent(editingId_);
    editingId_ = 0;
    clearForm();
}
