#include "ui/ConsoleDialogs.h"

#include "i18n.h"
#include "ui/Theme.h"

#include <QButtonGroup>
#include <QCheckBox>
#include <QComboBox>
#include <QDoubleSpinBox>
#include <QElapsedTimer>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QJsonDocument>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPointer>
#include <QPushButton>
#include <QRadioButton>
#include <QSaveFile>
#include <QStackedWidget>
#include <QTableWidget>
#include <QTimer>
#include <QTreeWidget>
#include <QVBoxLayout>
#include <cmath>

namespace {

QLabel *small(const QString &t)
{
    auto *l = new QLabel(t);
    l->setObjectName("small");
    l->setWordWrap(true);
    return l;
}

QTableWidget *table(const QStringList &heads)
{
    auto *t = new QTableWidget(0, int(heads.size()));
    t->setHorizontalHeaderLabels(heads);
    t->verticalHeader()->hide();
    t->verticalHeader()->setDefaultSectionSize(32);
    t->setShowGrid(false);
    t->setEditTriggers(QAbstractItemView::NoEditTriggers);
    t->setSelectionBehavior(QAbstractItemView::SelectRows);
    t->horizontalHeader()->setDefaultAlignment(Qt::AlignLeft | Qt::AlignVCenter);
    t->horizontalHeader()->setStretchLastSection(true);
    return t;
}

constexpr int kKey = Qt::UserRole, kFits = Qt::UserRole + 1;

} // namespace

// ---------------------------------------------------------------- Hozzárendelés

ConsoleAssignDialog::ConsoleAssignDialog(ConsoleControl *cc, Kind kind, QWidget *parent) : QDialog(parent), cc_(cc), kind_(kind)
{
    const bool control = kind == Control || kind == PickControl, pick = kind == PickControl || kind == PickLamp;
    setObjectName("consoleAssign");
    setWindowTitle(pick ? TR("Jel kiválasztása") : control ? TR("Hozzárendelés: a pult vezérli az Étert") : TR("Visszajelzés: az Éter jelez a pultnak"));
    resize(920, 640);
    auto *root = new QVBoxLayout(this);
    root->setSpacing(10);

    auto *top = new QHBoxLayout;
    browseBtn_ = new QPushButton(TR("Tallózás"));
    browseBtn_->setCheckable(true);
    browseBtn_->setChecked(true);
    browseBtn_->setProperty("active", true);
    top->addWidget(browseBtn_);
    if (control) {
        learnBtn_ = new QPushButton(TR("Tanulás a pultról"));
        learnBtn_->setObjectName("consoleLearn");
        learnBtn_->setCheckable(true);
        top->addWidget(learnBtn_);
        connect(learnBtn_, &QPushButton::clicked, this, [this] { setLearning(true); });
    } else {
        browseBtn_->hide();
    }
    connect(browseBtn_, &QPushButton::clicked, this, [this] { setLearning(false); });
    search_ = new QLineEdit;
    search_->setObjectName("consoleSearch");
    search_->setPlaceholderText(TR("Keresés a jelek között"));
    search_->setClearButtonEnabled(true);
    QSizePolicy keep = search_->sizePolicy();                    // tanuláskor rejtett, de a helye marad: a gombok ne nyúljanak meg
    keep.setRetainSizeWhenHidden(true);
    search_->setSizePolicy(keep);
    top->addWidget(search_, 1);
    root->addLayout(top);

    auto *body = new QHBoxLayout;
    body->setSpacing(16);
    root->addLayout(body, 1);
    stack_ = new QStackedWidget;
    body->addWidget(stack_, 3);
    tree_ = new QTreeWidget;
    tree_->setObjectName("consoleTree");
    tree_->setColumnCount(2);
    tree_->setHeaderLabels({TR("Jel a pulton"), TR("Most")});
    tree_->header()->setStretchLastSection(false);
    tree_->header()->setSectionResizeMode(0, QHeaderView::Stretch);
    tree_->header()->setSectionResizeMode(1, QHeaderView::Interactive);
    tree_->header()->resizeSection(1, 130);
    tree_->setUniformRowHeights(true);
    stack_->addWidget(tree_);
    auto *learnPage = new QWidget;
    auto *ll = new QVBoxLayout(learnPage);
    ll->setContentsMargins(0, 0, 0, 0);
    auto *hint = new QLabel(QStringLiteral("<b>%1</b><br>%2").arg(TR("Nyomd meg a gombot, vagy mozdítsd meg a fadert a pulton"),
                                                                 TR("Amíg ez az ablak figyel, a pult jelei semmit nem indítanak el.")));
    hint->setWordWrap(true);
    hint->setObjectName("notice");
    hint->setStyleSheet(QStringLiteral("QLabel#notice { background: %1; color: %2; border-radius: 6px; padding: 10px; }").arg(theme::c("#2a2416").name(), theme::c("#ffd58a").name()));
    ll->addWidget(hint);
    moved_ = table({TR("Jel a pulton"), TR("Változás"), TR("Mikor")});
    moved_->setObjectName("consoleMoved");
    moved_->setSelectionMode(QAbstractItemView::SingleSelection);
    moved_->horizontalHeader()->setSectionResizeMode(0, QHeaderView::Stretch);
    ll->addWidget(moved_, 1);
    auto *lr = new QHBoxLayout;
    learnCount_ = small(QString());
    auto *clr = new QPushButton(TR("Lista törlése"));
    lr->addWidget(learnCount_, 1);
    lr->addWidget(clr);
    ll->addLayout(lr);
    stack_->addWidget(learnPage);
    connect(clr, &QPushButton::clicked, this, [this] {
        moved_->setRowCount(0);
        learnCount_->clear();
    });

    auto *right = new QVBoxLayout;
    right->setSpacing(6);
    body->addLayout(right, 2);
    right->addWidget(small(TR("Kiválasztott jel")));
    signal_ = new QLabel;
    signal_->setObjectName("consoleSignal");
    signal_->setWordWrap(true);
    signal_->setTextFormat(Qt::PlainText);
    right->addWidget(signal_);
    now_ = small(QString());
    right->addWidget(now_);
    right->addSpacing(8);
    what_ = new QComboBox;
    what_->setObjectName("consoleWhat");
    what_->setMaxVisibleItems(18);
    how_ = new QComboBox;
    how_->setObjectName("consoleHow");
    note_ = small(QString());
    if (!pick) {
        right->addWidget(small(control ? TR("Művelet az Éterben") : TR("Állapot az Éterben")));
        for (const ConsoleControl::Choice &c : control ? ConsoleControl::actions() : ConsoleControl::states()) what_->addItem(c.label, c.id);
        right->addWidget(what_);
        right->addWidget(small(control ? TR("Mikor") : TR("Hogyan")));
        right->addWidget(how_);
    }
    if (kind == Control) {
        limitRow_ = new QWidget;
        auto *row = new QHBoxLayout(limitRow_);
        row->setContentsMargins(0, 0, 0, 0);
        limitOn_ = new QCheckBox(TR("Nyitottnak számít efölött:"));
        limit_ = new QDoubleSpinBox;
        limit_->setRange(-1e6, 1e6);
        limit_->setDecimals(1);
        limit_->setEnabled(false);
        row->addWidget(limitOn_);
        row->addWidget(limit_, 1);
        right->addWidget(limitRow_);
        connect(limitOn_, &QCheckBox::toggled, limit_, &QWidget::setEnabled);
        limitOn_->setToolTip(TR("Kikapcsolva a program dönt: szintnél a tartomány alsó 5 százaléka fölött, kapcsolónál a bekapcsolt állásban."));
        invert_ = new QCheckBox(TR("Fordított jel (a „nem” jelenti a nyitottat)"));
        right->addWidget(invert_);
    }
    right->addWidget(note_);
    problem_ = new QLabel;
    problem_->setObjectName("consoleProblem");
    problem_->setWordWrap(true);
    problem_->setStyleSheet(QStringLiteral("color: %1;").arg(theme::c("#ff8f85").name()));
    right->addWidget(problem_);
    right->addStretch(1);

    auto *bottom = new QHBoxLayout;
    bottom->addWidget(small(control ? TR("Egy mozdulat több jelet is adhat: válaszd ki, amelyik kell.") : TR("Csak azok a jelek látszanak, amelyeket a pult írni enged.")), 1);
    auto *no = new QPushButton(TR("Mégse"));
    ok_ = new QPushButton(pick ? TR("Kiválasztás") : TR("Hozzáadás"));
    ok_->setObjectName("consoleOk");
    ok_->setProperty("accent", true);
    ok_->setDefault(true);
    bottom->addWidget(no);
    bottom->addWidget(ok_);
    root->addLayout(bottom);
    connect(no, &QPushButton::clicked, this, &QDialog::reject);
    connect(ok_, &QPushButton::clicked, this, &QDialog::accept);

    auto howItems = [this, control] {
        const QString was = how_->currentData().toString();
        how_->clear();
        bool other = false;
        for (const ConsoleControl::Choice &c : control ? ConsoleControl::actions() : ConsoleControl::states())
            if (c.id == what_->currentData().toString()) other = c.other;
        if (control && other) how_->addItem(TR("nyit és zár (nyitásra indul, zárásra megáll)"), QStringLiteral("hold"));
        else if (control)
            for (const QString w : {QStringLiteral("on"), QStringLiteral("off")}) how_->addItem(w == QLatin1String("on") ? TR("amikor bekapcsolódik (lenyomás)") : TR("amikor kikapcsolódik (felengedés)"), w);
        else if (other) how_->addItem(ConsoleControl::howLabel(QStringLiteral("text")), QStringLiteral("text"));
        else
            for (const QString w : {QStringLiteral("steady"), QStringLiteral("blink")}) how_->addItem(ConsoleControl::howLabel(w), w);
        if (const int i = how_->findData(was); i >= 0) how_->setCurrentIndex(i);
        note_->setText(control && other ? TR("Egy már nyitott fader nem indít semmit, amikor az Éter kapcsolódik: előbb le kell húzni, aztán fel.") : QString());
        filter();
        refresh();
    };
    connect(what_, &QComboBox::currentIndexChanged, this, howItems);
    howItems();
    connect(search_, &QLineEdit::textChanged, this, [this] { filter(); });
    connect(tree_, &QTreeWidget::currentItemChanged, this, [this](QTreeWidgetItem *it) {
        if (it && it->data(0, kFits).toBool()) choose(it->data(0, kKey).toString());
    });
    connect(moved_, &QTableWidget::itemSelectionChanged, this, [this] {
        const auto sel = moved_->selectedItems();
        if (!sel.isEmpty()) choose(moved_->item(sel.first()->row(), 0)->data(kKey).toString());
    });
    connect(cc_->client(), &EmberClient::valueChanged, this, &ConsoleAssignDialog::onValue);
    connect(cc_->client(), &EmberClient::triggered, this, [this](const ember::Item *i) { onValue(i, i->value); });
    connect(cc_->client(), &EmberClient::treeChanged, this, &ConsoleAssignDialog::fillTree);
    connect(cc_->client(), &EmberClient::stateChanged, this, &ConsoleAssignDialog::refresh);
    auto *ago = new QTimer(this);
    connect(ago, &QTimer::timeout, this, [this] {
        for (int r = 0; r < moved_->rowCount(); ++r)
            moved_->item(r, 2)->setText(TR("%1 mp").arg(moved_->item(r, 2)->data(kKey).toDateTime().secsTo(QDateTime::currentDateTimeUtc())));
    });
    ago->start(1000);
    fillTree();
}

ConsoleAssignDialog::~ConsoleAssignDialog()
{
    if (learning_) cc_->hold(false);
}

void ConsoleAssignDialog::setLearning(bool on)
{
    if (on != learning_) cc_->hold(on);
    learning_ = on;
    stack_->setCurrentIndex(on ? 1 : 0);
    search_->setVisible(!on);
    for (QPushButton *b : {browseBtn_, learnBtn_}) {
        if (!b) continue;
        const bool me = (b == learnBtn_) == on;
        b->setChecked(me);
        b->setProperty("active", me);
        b->style()->unpolish(b);
        b->style()->polish(b);
    }
}

bool ConsoleAssignDialog::suits(const ember::Item *i) const
{
    if (!i->param) return false;
    if (kind_ == Control || kind_ == PickControl) return i->readable() && i->type != ember::TOctets;
    if (!i->writable() || i->type == ember::TOctets || i->type == ember::TTrigger) return false;
    return kind_ == PickLamp || (how_->currentData().toString() == QLatin1String("text")) == (i->type == ember::TString);
}

void ConsoleAssignDialog::fillTree()
{
    // A fa egyszerre épül újra; a nyitott mappák és a kijelölés megmarad.
    QSet<QString> open;
    for (auto it = items_.cbegin(); it != items_.cend(); ++it)
        if (it.value()->isExpanded()) open.insert(it.key());
    const bool first = items_.isEmpty();
    const QSignalBlocker block(tree_);
    tree_->setUpdatesEnabled(false);
    tree_->clear();
    items_.clear();
    std::function<void(const ember::Item *, QTreeWidgetItem *, int)> add = [&](const ember::Item *parent, QTreeWidgetItem *at, int depth) {
        for (const auto &c : parent->children) {
            const ember::Item *i = c.second.get();
            if (i->identifier.isEmpty() || !i->online) continue;
            const QString key = EmberClient::keyOf(i);
            auto *w = at ? new QTreeWidgetItem(at) : new QTreeWidgetItem(tree_);
            w->setText(0, i->name());
            w->setToolTip(0, key);
            w->setData(0, kKey, key);
            w->setTextAlignment(1, Qt::AlignRight | Qt::AlignVCenter);
            if (i->param) w->setText(1, ember::valueText(i));
            items_.insert(key, w);
            add(i, w, depth + 1);
            if (!i->param && ((first && depth == 0) || open.contains(key))) w->setExpanded(true);
        }
    };
    add(cc_->client()->root(), nullptr, 0);
    if (QTreeWidgetItem *it = items_.value(key_)) {
        tree_->setCurrentItem(it);
        tree_->scrollToItem(it);
    }
    tree_->setUpdatesEnabled(true);
    filter();
    refresh();
}

void ConsoleAssignDialog::filter()
{
    const QStringList words = search_->text().toLower().split(QLatin1Char(' '), Qt::SkipEmptyParts);
    // Egy mappa addig látszik, amíg van benne megfelelő jel.
    std::function<bool(QTreeWidgetItem *, const QString &)> walk = [&](QTreeWidgetItem *w, const QString &path) {
        const QString full = path + QLatin1Char(' ') + w->text(0).toLower() + QLatin1Char(' ') + w->data(0, kKey).toString().section(QLatin1Char('/'), -1).toLower();
        bool any = false;
        if (const ember::Item *i = w->childCount() ? nullptr : cc_->client()->find(w->data(0, kKey).toString())) {
            const bool fits = suits(i);
            w->setData(0, kFits, fits);
            any = fits && std::all_of(words.begin(), words.end(), [&](const QString &s) { return full.contains(s); });
        }
        for (int n = 0; n < w->childCount(); ++n) any |= walk(w->child(n), full);
        w->setHidden(!any);
        if (any && !words.isEmpty() && w->childCount()) w->setExpanded(true);
        return any;
    };
    for (int n = 0; n < tree_->topLevelItemCount(); ++n) walk(tree_->topLevelItem(n), QString());
}

void ConsoleAssignDialog::choose(const QString &key)
{
    key_ = key;
    if (const ember::Item *i = cc_->client()->find(key)) label_ = EmberClient::labelOf(i);
    refresh();
}

void ConsoleAssignDialog::onValue(const ember::Item *i, const QVariant &before)
{
    const QString key = EmberClient::keyOf(i);
    if (QTreeWidgetItem *w = items_.value(key)) w->setText(1, ember::valueText(i));
    if (key == key_) refresh();
    if (!learning_ || !before.isValid() || !suits(i)) return;
    for (const auto &f : cc_->profile().feedbacks)
        if (f.key == key) return;                               // a saját lámpánk visszhangja
    ember::Item old;
    old.value = before;
    old.enums = i->enums;
    old.factor = i->factor;
    const QString change = i->type == ember::TTrigger ? TR("lenyomva") : QStringLiteral("%1 → %2").arg(ember::valueText(&old), ember::valueText(i));
    const QDateTime now = QDateTime::currentDateTimeUtc();
    const QSignalBlocker block(moved_);
    // A legutóbb mozgatott felül; ami már a listában van, ott marad a helyén, hogy a kijelölés ne ugráljon.
    int row = -1;
    for (int r = 0; r < moved_->rowCount(); ++r)
        if (moved_->item(r, 0)->data(kKey).toString() == key) row = r;
    if (row < 0) {
        if (moved_->rowCount() >= 40) moved_->removeRow(moved_->rowCount() - 1);
        row = 0;
        moved_->insertRow(0);
        for (int c = 0; c < 3; ++c) moved_->setItem(0, c, new QTableWidgetItem);
        moved_->item(0, 0)->setText(EmberClient::labelOf(i));
        moved_->item(0, 0)->setToolTip(key);
        moved_->item(0, 0)->setData(kKey, key);
    }
    moved_->item(row, 1)->setText(change);
    moved_->item(row, 2)->setData(kKey, now);
    moved_->item(row, 2)->setText(TR("%1 mp").arg(0));
    learnCount_->setText(TR("%1 jel változott").arg(moved_->rowCount()));
    if (key_.isEmpty()) {                                       // az első megmozdult jel az ajánlat
        moved_->selectRow(row);
        choose(key);
    }
}

QString ConsoleAssignDialog::problem() const
{
    if (key_.isEmpty()) return {};
    const ember::Item *i = cc_->client()->find(key_);
    if (!i) return cc_->client()->connected() ? TR("Ez a jel most nincs meg a pulton.") : TR("A pult nincs kapcsolódva: a jelek nem látszanak.");
    if (!suits(i)) return kind_ == Control || kind_ == PickControl ? TR("Ez a jel nem olvasható.")
                          : how_->currentData().toString() == QLatin1String("text") ? TR("Szöveg csak szöveges jelre küldhető.")
                                                                                    : TR("Szöveges jelre csak szöveges állapot küldhető.");
    if (i->type == ember::TTrigger && how_->currentData().toString() == QLatin1String("hold")) return TR("Ez a gomb csak a lenyomást jelzi, a fader-indításhoz nyitott és zárt állapot kell.");
    const auto &p = cc_->profile();
    if (kind_ == Control || kind_ == PickControl) {
        for (const auto &f : p.feedbacks)
            if (f.key == key_) return TR("Ez a jel már visszajelzés, vezérlésre másikat válassz.");
    } else {
        for (const auto &b : p.bindings)
            if (b.key == key_) return TR("Ez a jel már vezérlés, visszajelzésre másikat válassz.");
    }
    return {};
}

void ConsoleAssignDialog::refresh()
{
    const ember::Item *i = cc_->client()->find(key_);
    signal_->setText(key_.isEmpty() ? TR("még nincs kiválasztva") : label_);
    signal_->setToolTip(key_);
    static const char *types[] = {"", QT_TRANSLATE_NOOP("", "egész szám"), QT_TRANSLATE_NOOP("", "szám"), QT_TRANSLATE_NOOP("", "szöveg"), QT_TRANSLATE_NOOP("", "igen / nem"),
                                  QT_TRANSLATE_NOOP("", "nyomógomb"), QT_TRANSLATE_NOOP("", "választék"), ""};
    now_->setText(i ? TR("%1 · most: %2").arg(i->type > 0 && i->type < 7 ? i18n::text(types[i->type]) : QStringLiteral("–"), ember::valueText(i)) : QString());
    if (limitRow_) limitRow_->setVisible(i && (i->type == ember::TReal || i->type == ember::TInteger));
    if (invert_) invert_->setVisible(!i || i->type != ember::TTrigger);
    const QString why = problem();
    problem_->setText(why);
    problem_->setVisible(!why.isEmpty());
    ok_->setEnabled(!key_.isEmpty() && why.isEmpty());
}

void ConsoleAssignDialog::setBinding(const ConsoleControl::Binding &b)
{
    ok_->setText(TR("Mentés"));
    what_->setCurrentIndex(std::max(0, what_->findData(b.action)));
    how_->setCurrentIndex(std::max(0, how_->findData(b.when)));
    invert_->setChecked(b.invert);
    limitOn_->setChecked(!std::isnan(b.above));
    if (!std::isnan(b.above)) limit_->setValue(b.above);
    key_ = b.key;
    label_ = b.label;
    fillTree();
}

void ConsoleAssignDialog::setFeedback(const ConsoleControl::Feedback &f)
{
    ok_->setText(TR("Mentés"));
    what_->setCurrentIndex(std::max(0, what_->findData(f.state)));
    how_->setCurrentIndex(std::max(0, how_->findData(f.how)));
    key_ = f.key;
    label_ = f.label;
    fillTree();
}

ConsoleControl::Binding ConsoleAssignDialog::binding() const
{
    ConsoleControl::Binding b;
    b.key = key_;
    b.label = label_;
    b.action = what_->currentData().toString();
    b.when = how_->currentData().toString();
    b.invert = invert_ && invert_->isChecked();
    const ember::Item *i = cc_->client()->find(key_);
    if (limitOn_ && limitOn_->isChecked() && i && (i->type == ember::TReal || i->type == ember::TInteger)) b.above = limit_->value();
    return b;
}

ConsoleControl::Feedback ConsoleAssignDialog::feedback() const
{
    return {what_->currentData().toString(), how_->currentData().toString(), key_, label_};
}

// ---------------------------------------------------------------- Napló

void showConsoleLog(QWidget *parent, ConsoleControl *cc)
{
    static QPointer<QDialog> open;
    if (open) {
        open->raise();
        open->activateWindow();
        return;
    }
    auto *d = new QDialog(parent);
    open = d;
    d->setObjectName("consoleLog");
    d->setAttribute(Qt::WA_DeleteOnClose);
    d->setWindowTitle(TR("Keverőpult naplója"));
    d->resize(860, 480);
    auto *root = new QVBoxLayout(d);
    auto *status = new QLabel;
    root->addWidget(status);
    auto *t = table({TR("Idő"), TR("Mi történt"), TR("Mit tett az Éter")});
    t->setObjectName("consoleLogTable");
    t->setSelectionMode(QAbstractItemView::ExtendedSelection);
    t->setColumnWidth(0, 90);
    t->setColumnWidth(1, 330);
    root->addWidget(t, 1);
    auto *row = new QHBoxLayout;
    auto *save = new QPushButton(TR("Napló mentése fájlba…"));
    auto *clear = new QPushButton(TR("Törlés"));
    auto *close = new QPushButton(TR("Bezárás"));
    close->setProperty("accent", true);
    row->addWidget(save);
    row->addWidget(clear);
    row->addWidget(small(TR("Hibajelentéshez ezt a fájlt küldd el.")), 1);
    row->addWidget(close);
    root->addLayout(row);

    auto *later = new QTimer(d);                                // a sűrűn jövő bejegyzések egyszerre kerülnek ki
    later->setSingleShot(true);
    later->setInterval(150);
    auto fill = [t, cc] {
        const auto &log = cc->log();
        t->setRowCount(int(log.size()));
        for (int n = 0; n < log.size(); ++n) {
            const auto &e = log[log.size() - 1 - n];            // a legfrissebb felül
            const QStringList cells{e.at.time().toString(QStringLiteral("HH:mm:ss.zzz")).left(10), e.what, e.did};
            for (int c = 0; c < 3; ++c) {
                QTableWidgetItem *it = t->item(n, c);
                if (!it) t->setItem(n, c, it = new QTableWidgetItem);
                it->setText(cells[c]);
                it->setToolTip(c ? cells[c] : e.at.toString(QStringLiteral("yyyy-MM-dd HH:mm:ss.zzz")));
                it->setForeground(e.level == 2 ? theme::c("#ff8f85") : e.level < 0 || c == 0 ? QColor(theme::muted) : QColor(theme::text));
            }
        }
    };
    QObject::connect(later, &QTimer::timeout, d, fill);
    QObject::connect(cc, &ConsoleControl::logged, later, [later] { if (!later->isActive()) later->start(); });
    auto st = [status, cc] { status->setText(cc->statusText()); };
    QObject::connect(cc, &ConsoleControl::statusChanged, d, st);
    st();
    fill();
    QObject::connect(clear, &QPushButton::clicked, cc, &ConsoleControl::clearLog);
    QObject::connect(close, &QPushButton::clicked, d, &QDialog::close);
    QObject::connect(save, &QPushButton::clicked, d, [d, cc] {
        const QString path = QFileDialog::getSaveFileName(d, TR("Napló mentése"), QStringLiteral("eter-keveropult-naplo.txt"), TR("Szövegfájl (*.txt)"));
        if (path.isEmpty()) return;
        QStringList lines{QStringLiteral("Éter %1 · Ember+").arg(QStringLiteral(ETER_VERSION)), cc->statusText(), QString()};
        for (const auto &e : cc->log()) lines << QStringLiteral("%1\t%2\t%3").arg(e.at.toString(QStringLiteral("yyyy-MM-dd HH:mm:ss.zzz")), e.what, e.did);
        // A beolvasott jelek listája is: ebből látszik, hogyan nevezi el a pult a sajátjait.
        lines << QString() << TR("A pult jelei:");
        std::function<void(const ember::Item *)> walk = [&](const ember::Item *p) {
            for (const auto &c : p->children) {
                const ember::Item *i = c.second.get();
                if (i->param)
                    lines << QStringLiteral("%1\t%2\ttype=%3 access=%4 stream=%5\t%6").arg(EmberClient::keyOf(i), i->description).arg(i->type).arg(i->access).arg(i->stream).arg(ember::valueText(i));
                walk(i);
            }
        };
        walk(cc->client()->root());
        QSaveFile f(path);
        if (!f.open(QIODevice::WriteOnly) || f.write(lines.join(QLatin1Char('\n')).toUtf8()) < 0 || !f.commit())
            QMessageBox::warning(d, TR("Napló mentése"), TR("A fájl nem írható: %1").arg(f.errorString()));
    });
    d->show();
}

// ---------------------------------------------------------------- Profil

bool loadConsoleProfile(QWidget *parent, ConsoleControl *cc, const QString &path)
{
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly) || f.size() > (2 << 20)) {
        QMessageBox::warning(parent, TR("Pultprofil betöltése"), TR("A fájl nem olvasható."));
        return false;
    }
    ConsoleControl::Profile p;
    QString why;
    if (!ConsoleControl::fromJson(QJsonDocument::fromJson(f.readAll()).object(), &p, &why)) {
        QMessageBox::warning(parent, TR("Pultprofil betöltése"), why);
        return false;
    }
    if (p.name.isEmpty()) p.name = QFileInfo(path).completeBaseName();

    QDialog d(parent);
    d.setObjectName("consoleProfile");
    d.setWindowTitle(TR("Pultprofil betöltése"));
    d.resize(820, 560);
    auto *root = new QVBoxLayout(&d);
    root->setSpacing(10);
    auto *head = new QLabel(QStringLiteral("<b>%1</b> · %2").arg(p.name.toHtmlEscaped(), TR("%1 hozzárendelés, %2 visszajelzés").arg(p.bindings.size()).arg(p.feedbacks.size())));
    root->addWidget(head);
    root->addWidget(small(cc->client()->connected() ? TR("Az Éter összeveti a profilt a most kapcsolódó pult jeleivel. Ami nincs meg a pulton, azt ki kell választani, addig nem működik.")
                                                    : TR("A pult most nincs kapcsolódva, ezért nem látszik, hogy a profil jelei megvannak-e rajta.")));
    auto *t = table({TR("Jel a profilban"), TR("Mihez tartozik"), TR("Ezen a pulton"), QString()});
    t->setObjectName("consoleProfileTable");
    t->setSelectionMode(QAbstractItemView::NoSelection);
    t->setColumnWidth(0, 220);
    t->setColumnWidth(1, 260);
    t->setColumnWidth(2, 150);
    root->addWidget(t, 1);
    std::function<void()> fill = [&] {
        const int nb = int(p.bindings.size());
        t->setRowCount(0);
        t->setRowCount(nb + int(p.feedbacks.size()));
        for (int n = 0; n < t->rowCount(); ++n) {
            const bool lamp = n >= nb;
            const QString key = lamp ? p.feedbacks[n - nb].key : p.bindings[n].key, label = lamp ? p.feedbacks[n - nb].label : p.bindings[n].label;
            const QString what = lamp ? QStringLiteral("%1: %2").arg(ConsoleControl::stateLabel(p.feedbacks[n - nb].state), ConsoleControl::howLabel(p.feedbacks[n - nb].how))
                                      : ConsoleControl::actionLabel(p.bindings[n].action);
            const bool known = cc->client()->connected(), there = cc->client()->find(key);
            t->setItem(n, 0, new QTableWidgetItem(label.isEmpty() ? key : label));
            t->item(n, 0)->setToolTip(key);
            t->setItem(n, 1, new QTableWidgetItem(what));
            auto *s = new QTableWidgetItem(!known ? QStringLiteral("–") : there ? TR("megvan") : TR("nincs ilyen jel"));
            if (known) s->setForeground(there ? QColor(theme::c("#45d483")) : QColor(theme::c("#ff8f85")));
            t->setItem(n, 2, s);
            if (known && !there) {
                auto *b = new QPushButton(TR("Kiválasztás…"));
                t->setCellWidget(n, 3, b);
                QObject::connect(b, &QPushButton::clicked, &d, [&, n, lamp, nb] {
                    ConsoleAssignDialog a(cc, lamp ? ConsoleAssignDialog::PickLamp : ConsoleAssignDialog::PickControl, &d);
                    if (a.exec() != QDialog::Accepted) return;
                    if (lamp) {
                        p.feedbacks[n - nb].key = a.key();
                        p.feedbacks[n - nb].label = a.label();
                    } else {
                        p.bindings[n].key = a.key();
                        p.bindings[n].label = a.label();
                    }
                    QTimer::singleShot(0, &d, fill);            // a gomb a saját kattintása közben nem törlődhet
                });
            }
        }
    };
    fill();
    auto *replace = new QRadioButton(TR("A mostani hozzárendelések lecserélése")), *append = new QRadioButton(TR("Hozzáadás a meglévőkhöz"));
    replace->setChecked(true);
    root->addWidget(replace);
    root->addWidget(append);
    auto *dry = new QCheckBox(TR("Betöltés után próbaüzemben induljon"));
    dry->setChecked(true);
    root->addWidget(dry);
    auto *row = new QHBoxLayout;
    row->addWidget(small(TR("A profilban nincs IP-cím.")), 1);
    auto *no = new QPushButton(TR("Mégse")), *yes = new QPushButton(TR("Betöltés"));
    yes->setProperty("accent", true);
    yes->setDefault(true);
    row->addWidget(no);
    row->addWidget(yes);
    root->addLayout(row);
    QObject::connect(no, &QPushButton::clicked, &d, &QDialog::reject);
    QObject::connect(yes, &QPushButton::clicked, &d, [&] {
        ConsoleControl::Profile out = p;
        if (append->isChecked()) {
            out = cc->profile();
            for (const auto &b : std::as_const(p.bindings))
                if (std::none_of(out.bindings.begin(), out.bindings.end(), [&](const auto &o) { return o.key == b.key && o.action == b.action; })) out.bindings << b;
            for (const auto &x : std::as_const(p.feedbacks))
                if (std::none_of(out.feedbacks.begin(), out.feedbacks.end(), [&](const auto &o) { return o.key == x.key; })) out.feedbacks << x;
        }
        if (const QString bad = ConsoleControl::checked(out); !bad.isEmpty()) {
            QMessageBox::warning(&d, TR("Pultprofil betöltése"), bad);
            return;
        }
        if (dry->isChecked()) cc->setDryRun(true);              // előbb: a betöltött jelek már ne indítsanak semmit
        cc->setProfile(out);
        d.accept();
    });
    return d.exec() == QDialog::Accepted;
}
