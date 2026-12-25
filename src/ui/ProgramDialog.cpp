#include "ui/ProgramDialog.h"

#include "core/StationTime.h"
#include "i18n.h"
#include "ui/MainWindow.h"
#include "ui/SchedulerPage.h"
#include "ui/Theme.h"

#include <QButtonGroup>
#include <QCheckBox>
#include <QComboBox>
#include <QDateEdit>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QMenu>
#include <QPushButton>
#include <QRadioButton>
#include <QScrollArea>
#include <QTableWidget>
#include <QTimeEdit>
#include <QVBoxLayout>

namespace {
QLabel *caption(const QString &t)
{
    auto *l = new QLabel(t);
    l->setObjectName("caption");
    return l;
}
QLabel *small(const QString &t = {})
{
    auto *l = new QLabel(t);
    l->setObjectName("small");
    l->setWordWrap(true);
    return l;
}
}

QString ProgramDialog::span(qint64 ms)
{
    const qint64 s = (std::abs(ms) + 500) / 1000;
    return QStringLiteral("%1:%2:%3").arg(s / 3600).arg(s / 60 % 60, 2, 10, QLatin1Char('0')).arg(s % 60, 2, 10, QLatin1Char('0'));
}

ProgramDialog::ProgramDialog(Database *db, Mode mode, QWidget *parent) : QDialog(parent), db_(db), mode_(mode)
{
    setObjectName("programDialog");
    setWindowTitle(mode == Settings ? TR("Védett műsor beállításai") : TR("Védett műsor"));
    auto *root = new QVBoxLayout(this);
    root->setSpacing(10);
    const bool content = mode != Settings, editable = mode == Create || mode == Edit;
    auto *cols = new QHBoxLayout;
    cols->setSpacing(18);

    if (content) {
        auto *top = new QHBoxLayout;
        top->setSpacing(8);
        name_ = new QLineEdit;
        name_->setObjectName("programName");
        name_->setPlaceholderText(TR("A műsor neve"));
        date_ = new QDateEdit(eter::now().date());
        date_->setCalendarPopup(true);
        date_->setDisplayFormat(TR("yyyy. MM. dd."));
        date_->setAccessibleName(TR("Nap"));
        anchor_ = new QComboBox;
        anchor_->setObjectName("programAnchor");
        anchor_->addItem(TR("ekkor kezdődik"));
        anchor_->addItem(TR("ekkorra érjen véget"));
        time_ = new QTimeEdit;
        time_->setDisplayFormat(QStringLiteral("HH:mm:ss"));
        time_->setAccessibleName(TR("Időpont"));
        const QDateTime soon = eter::hourStart(eter::now()).addSecs(3600);
        date_->setDate(soon.date());
        time_->setTime(soon.time());
        top->addWidget(new QLabel(TR("Név")));
        top->addWidget(name_, 1);
        top->addSpacing(8);
        top->addWidget(date_);
        top->addWidget(anchor_);
        top->addWidget(time_);
        root->addLayout(top);
        for (QWidget *w : {static_cast<QWidget *>(date_), static_cast<QWidget *>(anchor_), static_cast<QWidget *>(time_)}) w->setEnabled(editable);
        connect(date_, &QDateEdit::dateChanged, this, &ProgramDialog::refresh);
        connect(time_, &QTimeEdit::timeChanged, this, &ProgramDialog::refresh);
        connect(anchor_, &QComboBox::currentIndexChanged, this, &ProgramDialog::refresh);
        connect(name_, &QLineEdit::textChanged, this, &ProgramDialog::refresh);

        auto *left = new QVBoxLayout;
        left->setSpacing(8);
        left->addWidget(caption(TR("A MŰSOR ELEMEI")));
        table_ = new QTableWidget(0, 3);
        table_->setObjectName("programItems");
        table_->setHorizontalHeaderLabels({TR("Kezdés"), TR("Cím"), TR("Hossz")});
        table_->verticalHeader()->hide();
        table_->verticalHeader()->setDefaultSectionSize(28);
        table_->setShowGrid(false);
        table_->setEditTriggers(QAbstractItemView::NoEditTriggers);
        table_->setSelectionBehavior(QAbstractItemView::SelectRows);
        table_->setSelectionMode(QAbstractItemView::SingleSelection);
        table_->horizontalHeader()->setDefaultAlignment(Qt::AlignLeft | Qt::AlignVCenter);
        table_->horizontalHeader()->setSectionResizeMode(0, QHeaderView::ResizeToContents);
        table_->horizontalHeader()->setSectionResizeMode(1, QHeaderView::Stretch);
        table_->horizontalHeader()->setSectionResizeMode(2, QHeaderView::ResizeToContents);
        left->addWidget(table_, 1);
        if (editable) {
            auto *br = new QHBoxLayout;
            auto *saved = new QPushButton(TR("Mentett playlist…"));
            saved->setObjectName("programSaved");
            auto *menu = new QMenu(saved);
            connect(menu, &QMenu::aboutToShow, this, [this, menu] {
                menu->clear();
                for (const SavedPlaylist &p : db_->savedPlaylists())
                    menu->addAction(QStringLiteral("%1  (%2)").arg(p.name, span(p.durationMs)), this, [this, id = p.id, n = p.name] {
                        if (name_->text().trimmed().isEmpty()) name_->setText(n);
                        addItems(db_->savedPlaylistItems(id));
                    });
                if (menu->isEmpty()) menu->addAction(TR("Még nincs mentett playlist"))->setEnabled(false);
            });
            saved->setMenu(menu);
            auto *item = new QPushButton(TR("+ Elem…"));
            connect(item, &QPushButton::clicked, this, [this] {
                auto *pick = new ItemPickerDialog(db_, this, QStringLiteral("picker_category_program"));
                pick->setAttribute(Qt::WA_DeleteOnClose);
                connect(pick, &ItemPickerDialog::picked, this, [this](int id) { addItems({db_->item(id)}); });
                pick->open();
            });
            auto *up = new QPushButton(QStringLiteral("↑")), *down = new QPushButton(QStringLiteral("↓")), *del = new QPushButton(TR("Kivétel"));
            up->setAccessibleName(TR("Feljebb"));
            up->setToolTip(TR("Feljebb"));
            down->setAccessibleName(TR("Lejjebb"));
            down->setToolTip(TR("Lejjebb"));
            connect(up, &QPushButton::clicked, this, [this] { moveSelected(-1); });
            connect(down, &QPushButton::clicked, this, [this] { moveSelected(1); });
            connect(del, &QPushButton::clicked, this, [this] {
                const int r = table_->currentRow();
                if (r < 0 || r >= items_.size()) return;
                items_.removeAt(r);
                refresh();
                table_->selectRow(std::min(r, int(items_.size()) - 1));
            });
            br->addWidget(saved);
            br->addWidget(item);
            br->addStretch(1);
            br->addWidget(up);
            br->addWidget(down);
            br->addWidget(del);
            left->addLayout(br);
        }
        auto *sums = new QFormLayout;
        sums->setHorizontalSpacing(16);
        sums->setVerticalSpacing(3);
        avail_ = new QLabel;
        length_ = new QLabel;
        end_ = new QLabel;
        diff_ = new QLabel;
        diff_->setObjectName("programDiff");
        sums->addRow(TR("Rendelkezésre áll"), avail_);
        sums->addRow(TR("Ennyi ideig szól"), length_);
        sums->addRow(TR("Szól"), end_);
        sums->addRow(TR("Eltérés"), diff_);
        left->addLayout(sums);
        cols->addLayout(left, 3);
    }

    // ---- viselkedés (alacsony képernyőn görgethető)
    auto *right = new QWidget;
    auto *rv = new QVBoxLayout(right);
    rv->setContentsMargins(0, 0, 6, 0);
    rv->setSpacing(6);
    auto check = [rv](const QString &text, const char *name) {
        auto *c = new QCheckBox(text);
        c->setObjectName(name);
        rv->addWidget(c);
        return c;
    };
    auto hint = [rv](const QString &t) {
        auto *l = small(t);
        l->setContentsMargins(24, 0, 0, 4);
        rv->addWidget(l);
    };
    rv->addWidget(caption(TR("AMÍG A MŰSOR SZÓL")));
    protect_ = check(TR("Védett: fix pont és időzítés nem szakítja meg"), "programProtect");
    hint(TR("A sorrend marad, semmi nem kerül be és nem marad ki. A következő fix pont megvárja a műsor végét."));
    natural_ = check(TR("Természetes lejátszás"), "programNatural");
    hint(TR("A teljes felvétel szól, a csendjével együtt, áttűnés nélkül; a Cue In, a Cue Out és a mix pont nem számít."));
    noStretch_ = check(TR("Időnyújtás nélkül"), "programNoStretch");
    rv->addSpacing(6);
    rv->addWidget(caption(TR("REKLÁMBLOKKOK, AMELYEK A MŰSORBA ESNEK")));
    ads_ = new QButtonGroup(this);
    const QString adText[3] = {TR("a műsor előtt és után szólnak"), TR("két elem között szólnak"), TR("kimaradnak")};
    for (int i = 0; i < 3; ++i) {
        auto *b = new QRadioButton(adText[i]);
        ads_->addButton(b, i);
        rv->addWidget(b);
    }
    rv->addSpacing(6);
    rv->addWidget(caption(TR("UTÁNA")));
    after_ = new QComboBox;
    after_->setObjectName("programAfter");
    after_->addItem(TR("a normál műsor, a pontos idő szerint"), QStringLiteral("time"));
    after_->addItem(TR("a playlist következő eleme"), QStringLiteral("next"));
    after_->addItem(TR("a következő fix pont"), QStringLiteral("fix"));
    after_->addItem(TR("egy másik playlist"), QStringLiteral("playlist"));
    after_->addItem(TR("megáll, és a kezelőre vár"), QStringLiteral("stop"));
    rv->addWidget(after_);
    afterPlaylist_ = new QComboBox;
    afterPlaylist_->setAccessibleName(TR("Másik playlist"));
    for (const SavedPlaylist &p : db_->savedPlaylists()) afterPlaylist_->addItem(p.name, p.id);
    rv->addWidget(afterPlaylist_);
    connect(after_, &QComboBox::currentIndexChanged, this, [this] {
        afterPlaylist_->setVisible(after_->currentData().toString() == QLatin1String("playlist"));
        refresh();
    });
    rv->addWidget(small(TR("Ami a műsor alatt elmaradt, az utána nem szól pótlólag.")));
    rv->addSpacing(6);
    rv->addWidget(caption(TR("HA A PROGRAM KÖZBEN ÚJRAINDUL")));
    resume_ = new QComboBox;
    resume_->setObjectName("programResume");
    resume_->addItem(TR("ott folytatja, ahol most tartana"), QStringLiteral("clock"));
    resume_->addItem(TR("ott folytatja, ahol abbamaradt"), QStringLiteral("pos"));
    resume_->addItem(TR("a félbemaradt elemet elölről"), QStringLiteral("start"));
    resume_->addItem(TR("a következő elemmel"), QStringLiteral("next"));
    resume_->addItem(TR("a normál műsorral"), QStringLiteral("normal"));
    resume_->addItem(TR("megkérdezi a kezelőt"), QStringLiteral("ask"));
    rv->addWidget(resume_);
    rv->addSpacing(6);
    hours_ = small();
    rv->addWidget(hours_);
    rv->addWidget(small(TR("A vészhelyzet és a kezelő mindig közbeléphet.")));
    rv->addStretch(1);
    auto *scroll = new QScrollArea;
    scroll->setFrameShape(QFrame::NoFrame);
    scroll->setWidgetResizable(true);
    scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    right->setObjectName("programOptions");
    scroll->setStyleSheet(QStringLiteral("QScrollArea, #programOptions { background: transparent; }"));
    scroll->setWidget(right);
    scroll->setMinimumWidth(380);
    cols->addWidget(scroll, 2);
    root->addLayout(cols, 1);

    error_ = new QLabel;
    error_->setObjectName("programError");
    error_->setWordWrap(true);
    error_->setStyleSheet(QStringLiteral("color: %1;").arg(theme::c("#ffb4ae").name()));
    error_->hide();
    root->addWidget(error_);
    auto *buttons = new QHBoxLayout;
    auto *cancel = new QPushButton(TR("Mégse"));
    ok_ = new QPushButton(mode == Create ? TR("Beillesztés a playlistbe") : TR("Mentés"));
    ok_->setObjectName("programOk");
    ok_->setProperty("accent", true);
    ok_->setDefault(true);
    buttons->addStretch(1);
    buttons->addWidget(cancel);
    buttons->addWidget(ok_);
    root->addLayout(buttons);
    connect(cancel, &QPushButton::clicked, this, &QDialog::reject);
    connect(ok_, &QPushButton::clicked, this, [this] {
        const QString err = commit ? commit() : QString();
        error_->setText(err);
        error_->setVisible(!err.isEmpty());
        if (err.isEmpty()) accept();
    });
    connect(natural_, &QCheckBox::toggled, this, &ProgramDialog::refresh);
    setSettings({});
    resize(content ? QSize(1040, 640) : QSize(470, 620));
    refresh();
}

void ProgramDialog::setName(const QString &name) { if (name_) name_->setText(name); }

void ProgramDialog::setStart(const QDateTime &t)
{
    if (!date_) return;
    anchor_->setCurrentIndex(0);
    date_->setDate(t.date());
    time_->setTime(t.time());
}

void ProgramDialog::setItems(const QVector<Item> &items)
{
    items_.clear();
    addItems(items);
}

void ProgramDialog::setSettings(const GuardSettings &s)
{
    base_ = s;
    protect_->setChecked(s.protect);
    natural_->setChecked(s.natural);
    noStretch_->setChecked(s.noStretch);
    if (auto *b = ads_->button(s.ads)) b->setChecked(true);
    after_->setCurrentIndex(std::max(0, after_->findData(s.after)));
    afterPlaylist_->setCurrentIndex(std::max(0, afterPlaylist_->findData(s.afterPlaylist)));
    afterPlaylist_->setVisible(s.after == QLatin1String("playlist"));
    resume_->setCurrentIndex(std::max(0, resume_->findData(s.resume)));
}

QString ProgramDialog::name() const { return name_ ? name_->text().trimmed() : QString(); }

GuardSettings ProgramDialog::settings() const
{
    GuardSettings s = base_;
    s.protect = protect_->isChecked();
    s.natural = natural_->isChecked();
    s.noStretch = noStretch_->isChecked();
    s.ads = std::max(0, ads_->checkedId());
    s.after = after_->currentData().toString();
    s.afterPlaylist = s.after == QLatin1String("playlist") ? afterPlaylist_->currentData().toInt() : 0;
    s.resume = resume_->currentData().toString();
    return s;
}

qint64 ProgramDialog::lengthMs() const
{
    qint64 ms = 0;
    for (const Item &it : items_) ms += MainWindow::programItemMs(it, natural_->isChecked());
    return ms;
}

QDateTime ProgramDialog::start() const
{
    if (!date_) return {};
    const QDateTime t = eter::at(date_->date(), time_->time());
    return anchor_->currentIndex() == 1 ? t.addSecs(-(lengthMs() + 999) / 1000) : t;
}

QVector<int> ProgramDialog::itemIds() const
{
    QVector<int> out;
    for (const Item &it : items_) out << it.id;
    return out;
}

void ProgramDialog::addItems(const QVector<Item> &items)
{
    for (const Item &it : items)
        if (it.id) items_ << it;
    refresh();
}

void ProgramDialog::moveSelected(int by)
{
    const int r = table_->currentRow(), to = r + by;
    if (r < 0 || r >= items_.size() || to < 0 || to >= items_.size()) return;
    items_.swapItemsAt(r, to);
    refresh();
    table_->selectRow(to);
}

void ProgramDialog::refresh()
{
    if (!ok_) return;
    if (mode_ == Settings) {
        hours_->setText(TR("Az időzítés a megadott időpontban kezdi a műsort; az eredeti műsort félreteszi."));
        return;
    }
    if (!table_ || !hours_) return;
    const bool nat = natural_->isChecked();
    const QDateTime from = start();
    const int keep = table_->currentRow();
    QDateTime t = from;
    table_->setRowCount(int(items_.size()));
    for (int r = 0; r < items_.size(); ++r) {
        const Item &it = items_[r];
        const qint64 ms = MainWindow::programItemMs(it, nat);
        const QString cells[3] = {t.toString(QStringLiteral("HH:mm:ss")), it.artist.isEmpty() ? it.title : it.artist + QStringLiteral(" – ") + it.title, span(ms)};
        for (int c = 0; c < 3; ++c) {
            auto *cell = new QTableWidgetItem(cells[c]);
            if (c == 2) cell->setTextAlignment(Qt::AlignRight | Qt::AlignVCenter);
            cell->setToolTip(it.path);
            table_->setItem(r, c, cell);
        }
        t = t.addMSecs(ms);
    }
    if (keep >= 0 && keep < items_.size()) table_->selectRow(keep);
    const qint64 len = lengthMs();
    // A hely a kezdéstől a műsor vége utáni óraváltásig (vagy addig, amelyiken legfeljebb öt perccel túllóg).
    QDateTime until = eter::hourStart(t);
    if (until.secsTo(t) > 300 || until <= from) until = until.addSecs(3600);
    const qint64 room = from.msecsTo(until), diff = room - len;
    const bool any = !items_.isEmpty();
    avail_->setText(any ? TR("%1 (%2-ig)").arg(span(room), until.toString(QStringLiteral("HH:mm"))) : QStringLiteral("–"));
    length_->setText(any ? span(len) : QStringLiteral("–"));
    end_->setText(any ? QStringLiteral("%1 – %2").arg(from.toString(QStringLiteral("HH:mm:ss")), t.toString(QStringLiteral("HH:mm:ss"))) : QStringLiteral("–"));
    diff_->setText(!any ? QStringLiteral("–") : std::llabs(diff) < 1000 ? TR("pontosan kitölti") : diff > 0 ? TR("%1 marad").arg(span(diff)) : TR("%1 túllóg").arg(span(diff)));
    diff_->setStyleSheet(any && diff <= -1000 ? QStringLiteral("color: %1;").arg(theme::c("#f5a524").name()) : QString());
    if (any) {
        QStringList names;
        for (QDateTime h = eter::hourStart(from); h < t.addSecs(-1) && names.size() < 48; h = h.addSecs(3600)) names << eter::slotName(h.date(), eter::slotOf(h));
        hours_->setText(TR("%1 óra tartalmát érinti (%2). Az eredeti műsor félre lesz téve, és visszaállítható.").arg(names.size()).arg(names.join(QStringLiteral(", "))));
    } else {
        hours_->setText(TR("Az eredeti műsor félre lesz téve, és visszaállítható."));
    }
    const bool past = mode_ != Running && from < eter::now().addSecs(5);
    error_->setText(any && past ? TR("A műsor kezdete már elmúlt; adj meg egy későbbi időpontot.") : QString());
    error_->setVisible(any && past);
    ok_->setEnabled(any && !past && !name().isEmpty());
}
