#include "ui/CartDialog.h"

#include "core/CartNumbers.h"
#include "core/ErrorLog.h"
#include "core/LoudnessScanner.h"
#include "core/StationTime.h"
#include "i18n.h"
#include "sched/Scheduler.h"
#include "ui/Access.h"
#include "ui/Library.h"
#include "ui/MainWindow.h"
#include "ui/SpotEditor.h"
#include "ui/Theme.h"

#include <QCheckBox>
#include <QCloseEvent>
#include <QComboBox>
#include <QFileDialog>
#include <QHeaderView>
#include <QLabel>
#include <QMenu>
#include <QMessageBox>
#include <QPushButton>
#include <QRadioButton>
#include <QSpinBox>
#include <QTableWidget>
#include <QTimer>
#include <QVBoxLayout>

namespace {
enum Col { On, Version, Title, Length, Valid, Dayparts, Weight, Plays, State, ColCount };

QString validText(const Item &it)
{
    if (!it.validFrom && !it.validUntil) return TR("nincs korlát");
    const QString a = it.validFrom ? spots::timeText(it.validFrom, it.validFromMin) : QStringLiteral("…"), b = it.validUntil ? spots::timeText(it.validUntil, it.validUntilMin) : QStringLiteral("…");
    return a + QStringLiteral(" – ") + b;
}
QString daypartText(Database *db, const Item &it)
{
    if (!it.dayparts) return TR("bármikor");
    const QVector<int> s = Scheduler::daypartStarts(db);
    QStringList out;
    for (int i = 0; i < s.size(); ++i)
        if (it.dayparts & (1 << i)) out << QStringLiteral("%1–%2").arg(s[i]).arg(i + 1 < s.size() ? s[i + 1] : 24);
    return out.join(QStringLiteral(", "));
}
QLabel *caption(const QString &t)
{
    auto *l = new QLabel(t);
    l->setObjectName("caption");
    return l;
}
} // namespace

CartDialog::CartDialog(MainWindow *main, int cartNo) : QDialog(main), main_(main), db_(main->database()), no_(cartNo)
{
    setObjectName("cartDialog");
    setAttribute(Qt::WA_DeleteOnClose);
    resize(1080, 600);
    Access::tag(this, Access::LibEdit);
    auto *v = new QVBoxLayout(this);
    v->setSpacing(10);
    auto *top = new QHBoxLayout;
    mode_ = new QComboBox;
    mode_->setObjectName("cartMode");
    for (cartrot::Mode m : {cartrot::Off, cartrot::Order, cartrot::Random, cartrot::Weighted}) mode_->addItem(cartrot::modeName(m), int(m));
    noRepeat_ = new QCheckBox(TR("ugyanaz ne szóljon kétszer egymás után"));
    noRepeat_->setObjectName("cartNoRepeat");
    top->addWidget(new QLabel(TR("Választás")));
    top->addWidget(mode_);
    top->addSpacing(12);
    top->addWidget(noRepeat_);
    top->addStretch(1);
    v->addLayout(top);
    table_ = new QTableWidget(0, ColCount);
    table_->setObjectName("cartTable");
    table_->setHorizontalHeaderLabels({QString(), TR("Változat"), TR("Cím"), TR("Hossz"), TR("Érvényes"), TR("Napszak"), TR("Súly"), TR("Szólt"), TR("Állapot")});
    table_->verticalHeader()->hide();
    table_->verticalHeader()->setDefaultSectionSize(34);
    table_->setEditTriggers(QAbstractItemView::NoEditTriggers);
    table_->setSelectionBehavior(QAbstractItemView::SelectRows);
    table_->setSelectionMode(QAbstractItemView::SingleSelection);
    table_->horizontalHeader()->setDefaultAlignment(Qt::AlignLeft | Qt::AlignVCenter);
    table_->horizontalHeader()->setSectionResizeMode(Title, QHeaderView::Stretch);
    const int w[] = {36, 80, 0, 60, 200, 90, 130, 60, 150};
    for (int c = 0; c < ColCount; ++c)
        if (w[c]) table_->setColumnWidth(c, w[c]);
    v->addWidget(table_, 1);
    auto *b = new QHBoxLayout;
    auto *add = new QPushButton(TR("Új változat fájlból…"));
    add->setObjectName("cartAdd");
    auto *rec = new QPushButton(TR("Felvétel…"));
    edit_ = new QPushButton(TR("Szerkesztés…"));
    listen_ = new QPushButton(TR("Meghallgatás"));
    listen_->setObjectName("cartListen");
    Access::free(listen_);
    split_ = new QPushButton(TR("Leválasztás külön számra"));
    split_->setObjectName("cartSplit");
    for (QPushButton *x : {add, rec, edit_, listen_}) b->addWidget(x);
    b->addStretch(1);
    b->addWidget(split_);
    v->addLayout(b);
    auto *low = new QHBoxLayout;
    low->setSpacing(24);
    auto *left = new QVBoxLayout;
    left->addWidget(caption(TR("HA EGYIK SEM SZÓLHAT")));
    skip_ = new QRadioButton(TR("a sor kimarad, figyelmeztetéssel"));
    other_ = new QRadioButton(TR("másik szám szól helyette:"));
    other_->setObjectName("cartOther");
    last_ = new QRadioButton(TR("a legutóbb érvényes változat szól (reklámnál nem)"));
    last_->setObjectName("cartLast");
    otherNo_ = new QSpinBox;
    otherNo_->setObjectName("cartOtherNo");
    otherNo_->setRange(0, cartno::kMaxNumber);
    otherNo_->setSpecialValueText(QStringLiteral("–"));
    otherName_ = new QLabel;
    otherName_->setObjectName("small");
    left->addWidget(skip_);
    auto *or_ = new QHBoxLayout;
    or_->addWidget(other_);
    or_->addWidget(otherNo_);
    or_->addWidget(otherName_, 1);
    left->addLayout(or_);
    left->addWidget(last_);
    left->addStretch(1);
    auto *right = new QVBoxLayout;
    right->addWidget(caption(TR("A KÖVETKEZŐ TÍZ LEJÁTSZÁS")));
    next_ = new QLabel;
    next_->setObjectName("cartNext");
    next_->setTextFormat(Qt::RichText);
    right->addWidget(next_);
    auto *hint = new QLabel(TR("Óránként egy lejátszással számolva. A változat akkor dől el, amikor a sor a lejátszóba töltődik; a playlist addig a várhatót mutatja. A lejárt, kikapcsolt vagy hiányzó változat nem kerül sorra."));
    hint->setObjectName("small");
    hint->setWordWrap(true);
    right->addWidget(hint);
    right->addStretch(1);
    low->addLayout(left, 1);
    low->addLayout(right, 1);
    v->addLayout(low);
    auto *foot = new QHBoxLayout;
    status_ = new QLabel;
    status_->setObjectName("cartStatus");
    save_ = new QPushButton(TR("Mentés"));
    save_->setObjectName("cartSave");
    save_->setProperty("accent", true);
    auto *close = new QPushButton(TR("Bezárás"));
    Access::free(close);
    foot->addWidget(status_, 1);
    foot->addWidget(close);
    foot->addWidget(save_);
    v->addLayout(foot);

    const cartrot::Settings s = cartrot::settings(db_, no_);
    mode_->setCurrentIndex(int(s.mode));
    noRepeat_->setChecked(s.noRepeat);
    (s.fallback == cartrot::OtherCart ? other_ : s.fallback == cartrot::LastValid ? last_ : skip_)->setChecked(true);
    otherNo_->setValue(s.other);
    connect(mode_, &QComboBox::currentIndexChanged, this, &CartDialog::changed);
    connect(noRepeat_, &QCheckBox::toggled, this, &CartDialog::changed);
    for (QRadioButton *r : {skip_, other_, last_}) connect(r, &QRadioButton::toggled, this, &CartDialog::changed);
    connect(otherNo_, &QSpinBox::valueChanged, this, &CartDialog::changed);
    connect(table_, &QTableWidget::itemSelectionChanged, this, &CartDialog::updateButtons);
    connect(table_, &QTableWidget::cellDoubleClicked, this, [this] { edit_->click(); });
    connect(close, &QPushButton::clicked, this, &QDialog::close);
    connect(save_, &QPushButton::clicked, this, [this] { save(); });
    connect(add, &QPushButton::clicked, this, [this] {
        if (versions_.isEmpty()) return;
        const QString p = QFileDialog::getOpenFileName(this, TR("Új változat hangja: %1").arg(versions_.first().title), QFileInfo(versions_.first().path).absolutePath(),
                                                       TR("Hangfájlok") + QStringLiteral(" (*.mp3 *.wav *.flac *.ogg *.oga *.opus *.m4a *.aac *.mp2 *.aif *.aiff *.wma)"));
        if (p.isEmpty()) return;
        QString err;
        const int id = spots::newVersion(db_, versions_.last().id, p, &err);
        if (!id) QMessageBox::warning(this, windowTitle(), err);
        else if (main_->loudness()->config().measureNew) main_->loudness()->measure({id});
    });
    connect(rec, &QPushButton::clicked, this, [this] { if (!versions_.isEmpty()) main_->newSpotVersion(versions_.last().id, 1); });
    connect(edit_, &QPushButton::clicked, this, [this] {
        const Item it = db_->item(current());
        if (it.kind == QLatin1String("ad") || it.noAudio()) main_->openSpotEditor(it.id);
        else if (it.id) main_->openItemEditor(it.id);
    });
    connect(listen_, &QPushButton::clicked, this, [this] {
        main_->previewItem(current());
        updateButtons();
    });
    connect(split_, &QPushButton::clicked, this, [this] {
        const Item it = db_->item(current());
        if (!it.id) return;
        const int no = db_->nextCartNo(it.kind, it.categoryId);
        if (!no) {
            QMessageBox::information(this, windowTitle(), TR("A tartomány betelt."));
            return;
        }
        if (QMessageBox::question(this, windowTitle(), TR("A(z) %1 változat új számot kap: %2. Mehet?").arg(it.number(), cartno::format(no, 1))) != QMessageBox::Yes) return;
        cartno::apply(db_, {{it.id, 0, 0, no, 1}}, TR("Leválasztás: %1 → %2").arg(it.number(), cartno::format(no, 1)), MainWindow::who());
    });
    connect(db_, &Database::itemsChanged, this, &CartDialog::load);
    connect(db_, &Database::itemsUpdated, this, &CartDialog::load);
    auto *t = new QTimer(this);
    connect(t, &QTimer::timeout, this, &CartDialog::updateButtons);
    t->start(600);
    load();
}

int CartDialog::current() const
{
    const int r = table_->currentRow();
    return r >= 0 && r < versions_.size() ? versions_[r].id : 0;
}

cartrot::Settings CartDialog::form() const
{
    cartrot::Settings s;
    s.mode = cartrot::Mode(mode_->currentData().toInt());
    s.noRepeat = noRepeat_->isChecked();
    s.fallback = other_->isChecked() ? cartrot::OtherCart : last_->isChecked() ? cartrot::LastValid : cartrot::Skip;
    s.other = otherNo_->value();
    return s;
}

void CartDialog::load()
{
    loading_ = true;
    const int keep = current();
    versions_ = db_->itemVersions(no_);
    setWindowTitle(versions_.isEmpty() ? cartno::format(no_, 0) : cartno::format(no_, 0) + QStringLiteral(" · ") + versions_.first().title);
    shares_.clear();
    spins_.clear();
    table_->setRowCount(0);
    const QSet<int> missing = main_->missingItems();
    const QDateTime now = eter::now();
    for (const Item &it : std::as_const(versions_)) {
        const int r = table_->rowCount();
        table_->insertRow(r);
        const bool on = enabled_.value(it.id, it.enabled);
        auto *box = new QCheckBox;
        box->setObjectName(QStringLiteral("cartOn%1").arg(it.version));
        box->setChecked(on);
        box->setEnabled(!it.noAudio());
        box->setAccessibleName(TR("%1 bekapcsolva").arg(it.number()));
        auto *cell = new QWidget;
        auto *cl = new QHBoxLayout(cell);
        cl->setContentsMargins(8, 0, 0, 0);
        cl->addWidget(box);
        table_->setCellWidget(r, On, cell);
        connect(box, &QCheckBox::toggled, this, [this, id = it.id](bool v) {
            enabled_.insert(id, v);
            changed();
        });
        auto *weight = new QSpinBox;
        weight->setObjectName(QStringLiteral("cartWeight%1").arg(it.version));
        weight->setRange(1, 99);
        weight->setValue(weights_.value(it.id, it.rotWeight));
        weight->setAccessibleName(TR("%1 súlya").arg(it.number()));
        auto *share = new QLabel;
        share->setObjectName(QStringLiteral("cartShare%1").arg(it.version));
        shares_.insert(it.id, share);
        spins_.insert(it.id, weight);
        auto *wc = new QWidget;
        auto *wl = new QHBoxLayout(wc);
        wl->setContentsMargins(4, 2, 4, 2);
        wl->addWidget(weight);
        wl->addWidget(share, 1);
        table_->setCellWidget(r, Weight, wc);
        connect(weight, &QSpinBox::valueChanged, this, [this, id = it.id](int v) {
            weights_.insert(id, v);
            changed();
        });
        const int day = Item::dayKey(now.date());
        const bool past = it.validUntil && !it.validAt(now) && (day > it.validUntil || (day == it.validUntil && now.time().hour() * 60 + now.time().minute() > it.validUntilMin));
        const QString state = it.noAudio() ? TR("nincs hang") : missing.contains(it.id) ? TR("hiányzó fájl") : !on ? TR("kikapcsolva") : past ? TR("lejárt")
                              : it.validFrom && !it.validAt(now) && day <= it.validFrom ? TR("még nem érvényes") : !it.validAt(now) ? TR("most nem szólhat") : TR("szólhat");
        const QString cells[ColCount] = {{}, cartno::format(no_, it.version).section(QLatin1Char('-'), 1), it.title, it.noAudio() ? QStringLiteral("–") : formatMs(it.airMs()), validText(it),
                                         daypartText(db_, it), {}, QString::number(it.playCount), state};
        for (int c = 0; c < ColCount; ++c) {
            if (c == On || c == Weight) continue;
            auto *i = new QTableWidgetItem(c == Version && cells[c].isEmpty() ? QStringLiteral("–") : cells[c]);
            i->setToolTip(cells[c]);
            if (c == State) i->setForeground(state == TR("szólhat") ? theme::green : state == TR("hiányzó fájl") ? theme::red : theme::muted);
            table_->setItem(r, c, i);
        }
        if (it.id == keep) table_->selectRow(r);
    }
    if (table_->currentRow() < 0 && table_->rowCount()) table_->selectRow(0);
    loading_ = false;
    preview();
    updateButtons();
}

void CartDialog::changed()
{
    if (loading_) return;
    dirty_ = true;
    status_->setText(TR("Nem mentett módosítások."));
    preview();
    updateButtons();
}

// Próba a képernyőn látható beállítással, a mentett állapotból folytatva.
void CartDialog::preview()
{
    const cartrot::Settings s = form();
    QVector<Item> now = versions_;
    for (Item &it : now) {
        it.enabled = enabled_.value(it.id, it.enabled);
        it.rotWeight = weights_.value(it.id, it.rotWeight);
    }
    cartrot::Rotations rot = cartrot::Rotations::trial(db_, no_, s, now, main_->missingItems());
    int total = 0;
    QHash<int, bool> can;
    for (const Item &it : std::as_const(now)) {
        can.insert(it.id, rot.usable(it, eter::now()));
        if (can.value(it.id)) total += it.rotWeight;
    }
    for (const Item &it : std::as_const(now))
        if (QLabel *l = shares_.value(it.id))
            l->setText(s.mode == cartrot::Weighted && can.value(it.id) && total ? QStringLiteral("%1%").arg(qRound(100.0 * it.rotWeight / total)) : QString());
    for (const Item &it : std::as_const(now))
        if (QSpinBox *w = spins_.value(it.id)) w->setEnabled(s.mode == cartrot::Weighted);
    noRepeat_->setEnabled(s.mode == cartrot::Random || s.mode == cartrot::Weighted);
    for (QWidget *w : std::initializer_list<QWidget *>{skip_, other_, last_}) w->setEnabled(s.on());
    otherNo_->setEnabled(s.on() && other_->isChecked());
    const QVector<Item> spare = other_->isChecked() && s.other > 0 ? db_->itemVersions(s.other) : QVector<Item>();
    otherName_->setText(!other_->isChecked() || !s.other ? QString() : s.other == no_ ? TR("ez ugyanaz a szám") : spare.isEmpty() ? TR("nincs ilyen szám") : spare.first().title);
    if (!s.on()) {
        next_->setText(TR("Rotáció nélkül minden sor azt a változatot játssza, amelyik a playlistbe került."));
        next_->setWordWrap(true);
        return;
    }
    next_->setWordWrap(false);
    QString html;
    for (int i = 0; i < 10; ++i) {
        const Item it = rot.next(no_, eter::now().addSecs(3600 * i));
        const QString t = !it.id ? QStringLiteral("✕") : it.cartNo == no_ ? cartno::format(no_, it.version).section(QLatin1Char('-'), 1) : it.number();
        html += QStringLiteral("<span style=\"background:%1\">&nbsp;%2&nbsp;</span> ").arg((it.id ? theme::panel2 : theme::c("#4a1f1c")).name(), t.isEmpty() ? QStringLiteral("–") : t);
    }
    next_->setText(html);
}

void CartDialog::updateButtons()
{
    const Item *it = table_->currentRow() >= 0 && table_->currentRow() < versions_.size() ? &versions_[table_->currentRow()] : nullptr;
    edit_->setEnabled(it);
    listen_->setText(main_->previewActive() ? TR("■  Stop") : TR("▶  Meghallgatás"));
    listen_->setEnabled(main_->previewActive() || (it && !it->noAudio()));
    split_->setEnabled(it && versions_.size() > 1);
    save_->setEnabled(dirty_);
}

bool CartDialog::save()
{
    const cartrot::Settings s = form(), was = cartrot::settings(db_, no_);
    if (s.on() && s.fallback == cartrot::OtherCart && (s.other <= 0 || s.other == no_ || db_->itemVersions(s.other).isEmpty())) {
        status_->setText(TR("Adj meg egy másik, létező számot, amelyik helyette szól."));
        otherNo_->setFocus();
        return false;
    }
    QVector<int> on, off;
    {
        Database::Batch batch(db_);
        cartrot::save(db_, no_, s);
        for (const Item &it : std::as_const(versions_)) {
            if (weights_.value(it.id, it.rotWeight) != it.rotWeight) db_->setItemRotWeight(it.id, weights_.value(it.id));
            if (enabled_.value(it.id, it.enabled) != it.enabled) (enabled_.value(it.id) ? on : off) << it.id;
        }
    }
    if (!on.isEmpty()) db_->setItemsEnabled(on, true);
    if (!off.isEmpty()) db_->setItemsEnabled(off, false, TR("kézzel, a változatok ablakában"));
    weights_.clear();
    enabled_.clear();
    dirty_ = false;
    db_->notifyItemsChanged();
    status_->setText(TR("Elmentve."));
    elog::info(QStringLiteral("Hangtár"), QStringLiteral("%1 szám rotációja: %2").arg(cartno::format(no_, 0), cartrot::modeName(s.mode)));
    updateButtons();
    if (s.on() && !was.on())
        if (const int n = main_->fixedRowsOf(no_, false);
            n && QMessageBox::question(this, windowTitle(), TR("A playlistben %1 sor vár ebből a számból. Rotáljanak ezek is?").arg(n)) == QMessageBox::Yes)
            main_->fixedRowsOf(no_, true);
    return true;
}

void CartDialog::closeEvent(QCloseEvent *e)
{
    if (dirty_) {
        const auto a = QMessageBox::question(this, TR("Nem mentett módosítások"), TR("A módosítások nincsenek elmentve. Elmented őket?"), QMessageBox::Save | QMessageBox::Discard | QMessageBox::Cancel, QMessageBox::Save);
        if (a == QMessageBox::Cancel || (a == QMessageBox::Save && !save())) {
            e->ignore();
            return;
        }
    }
    if (main_->previewActive()) main_->previewItem(0);
    e->accept();
}
