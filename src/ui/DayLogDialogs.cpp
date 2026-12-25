#include "ui/DayLogDialogs.h"

#include "core/StationTime.h"
#include "i18n.h"
#include "ui/Library.h"
#include "ui/Theme.h"
#include "ui/Widgets.h"

#include <QCheckBox>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QInputDialog>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QLocale>
#include <QMessageBox>
#include <QPushButton>
#include <QRadioButton>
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
QString hourSpan(const QDate &d, int slot)
{
    return QStringLiteral("%1 – %2:00").arg(eter::slotName(d, slot)).arg((eter::slotHour(d, slot) + 1) % 24, 2, 10, QLatin1Char('0'));
}
}

// ---------------------------------------------------------------- zárolás

LockDialog::LockDialog(const Scope &s, QWidget *parent) : QDialog(parent)
{
    setObjectName("lockDialog");
    setWindowTitle(TR("Zárolás"));
    auto *v = new QVBoxLayout(this);
    v->setSpacing(10);
    v->addWidget(caption(TR("MIT ZÁROL")));
    auto add = [&](What w, const QString &t, const QString &hint) {
        auto *r = new QRadioButton(t);
        r->setAccessibleDescription(hint);
        QFont f = r->font();
        f.setBold(true);
        r->setFont(f);
        auto *h = small(hint);
        h->setContentsMargins(26, 0, 0, 4);
        v->addWidget(r);
        v->addWidget(h);
        radios_.push_back({w, r});
    };
    if (s.items) {
        add(Items, s.items == 1 && !s.title.isEmpty() ? TR("Ezt az elemet: %1").arg(s.title) : TR("A kijelölt elemeket (%1)").arg(s.items),
            TR("Az elem marad; a helye változhat, ha köré más kerül."));
        if (s.items > 1) add(Order, TR("A kijelölt elemek sorrendjét"), TR("Az elemek és a sorrendjük is marad; közéjük sem kerül semmi."));
        if (!s.block.isEmpty()) add(Block, TR("A blokkot: %1").arg(s.block), TR("A blokk minden eleme és a sorrendje."));
    }
    if (!s.hour.isEmpty()) add(Hour, TR("Az órát: %1").arg(s.hour), TR("Az óra teljes tartalma; újragenerálás sem írja felül."));
    if (s.date.isValid())
        add(Day, TR("A teljes napot: %1").arg(QLocale().toString(s.date, QStringLiteral("MMMM d."))), TR("Minden hátralévő órája. A még nem generált órák is üresen maradnak."));
    if (!radios_.isEmpty()) radios_.first().second->setChecked(true);
    auto *row = new QHBoxLayout;
    row->addWidget(new QLabel(TR("Megjegyzés")));
    note_ = new QLineEdit;
    note_->setObjectName("lockNote");
    note_->setMaxLength(200);
    note_->setPlaceholderText(TR("nem kötelező; a zárolásnál látszik"));
    row->addWidget(note_, 1);
    v->addLayout(row);
    v->addWidget(small(TR("A hard fix pont zárolt elemnél is időben indul, és kiúsztathatja. Ha semmi nem szakíthatja meg, a védett műsor való rá.")));
    auto *b = new QHBoxLayout;
    b->addStretch(1);
    auto *cancel = new QPushButton(TR("Mégse"));
    auto *ok = new QPushButton(TR("Zárolás"));
    ok->setProperty("accent", true);
    ok->setDefault(true);
    b->addWidget(cancel);
    b->addWidget(ok);
    v->addLayout(b);
    connect(cancel, &QPushButton::clicked, this, &QDialog::reject);
    connect(ok, &QPushButton::clicked, this, &QDialog::accept);
    setMinimumWidth(520);
}

LockDialog::What LockDialog::what() const
{
    for (const auto &r : radios_)
        if (r.second->isChecked()) return r.first;
    return Items;
}

QString LockDialog::note() const { return note_->text().trimmed(); }

static QJsonObject infoOf(const QString &json) { return QJsonDocument::fromJson(json.toUtf8()).object(); }

QString LockDialog::shortText(const QString &json)
{
    const QJsonObject o = infoOf(json);
    const qint64 at = qint64(o.value("at").toDouble());
    if (!at) return o.value("by").toString();
    const QDateTime t = eter::local(at);
    return QStringLiteral("%1, %2").arg(o.value("by").toString(), t.toString(t.date() == eter::now().date() ? QStringLiteral("HH:mm") : QStringLiteral("MM. dd. HH:mm")));
}

QString LockDialog::noteText(const QString &json) { return infoOf(json).value("note").toString(); }

QString LockDialog::infoText(const QString &json)
{
    const QString note = noteText(json), who = shortText(json);
    QString out = who.isEmpty() ? TR("Zárolva") : TR("Zárolta: %1").arg(who);
    if (!note.isEmpty()) out += QStringLiteral(" · ") + TR("„%1”").arg(note);
    return out;
}

UnlockDialog::UnlockDialog(const QString &problem, const QString &info, const QString &what, bool hour, QWidget *parent) : QDialog(parent)
{
    setObjectName("unlockDialog");
    setWindowTitle(hour ? TR("Zárolt óra") : TR("Zárolt elem"));
    auto *v = new QVBoxLayout(this);
    v->setSpacing(10);
    auto *t = new QLabel(problem + QLatin1Char('.'));
    t->setObjectName("panelTitle");
    t->setWordWrap(true);
    v->addWidget(t);
    auto *i = new QLabel(LockDialog::infoText(info));
    i->setWordWrap(true);
    v->addWidget(i);
    auto *w = new QLabel(TR("Ezt szeretnéd: %1.").arg(what));
    w->setWordWrap(true);
    v->addWidget(w);
    keep_ = new QCheckBox(TR("Utána maradjon zárolva"));
    keep_->setObjectName("keepLocked");
    keep_->setChecked(true);
    v->addWidget(keep_);
    v->addWidget(small(TR("A mostani állapot a változatok közé kerül, onnan visszaállítható.")));
    auto *b = new QHBoxLayout;
    b->addStretch(1);
    auto *unlock = new QPushButton(hour ? TR("Óra feloldása") : TR("Feloldás"));
    unlock->setToolTip(TR("Feloldja, és végrehajtja a módosítást"));
    auto *now = new QPushButton(TR("Módosítás most"));
    now->setObjectName("unlockModify");
    auto *cancel = new QPushButton(TR("Mégse"));
    cancel->setProperty("accent", true);
    cancel->setDefault(true);
    for (QPushButton *x : {unlock, now}) x->setAutoDefault(false);
    b->addWidget(unlock);
    b->addWidget(now);
    b->addWidget(cancel);
    v->addLayout(b);
    connect(cancel, &QPushButton::clicked, this, &QDialog::reject);
    connect(unlock, &QPushButton::clicked, this, [this] {
        answer_ = 2;
        accept();
    });
    connect(now, &QPushButton::clicked, this, [this] {
        answer_ = 1;
        accept();
    });
    setMinimumWidth(500);
    cancel->setFocus();
}

bool UnlockDialog::keepLocked() const { return keep_->isChecked(); }

// ---------------------------------------------------------------- összevető táblázat

CompareTable::CompareTable(const QString &oldName, const QString &newName, const QString &settingsKey, QWidget *parent) : QTableWidget(0, 5, parent)
{
    setHorizontalHeaderLabels({TR("Kezdés"), oldName, newName, TR("Hossz"), TR("Mi változik")});
    verticalHeader()->hide();
    verticalHeader()->setDefaultSectionSize(27);
    setShowGrid(false);
    setSelectionBehavior(QAbstractItemView::SelectRows);
    setSelectionMode(QAbstractItemView::SingleSelection);
    setEditTriggers(QAbstractItemView::NoEditTriggers);
    horizontalHeader()->setHighlightSections(false);
    horizontalHeader()->setDefaultAlignment(Qt::AlignLeft | Qt::AlignVCenter);
    horizontalHeader()->setSectionResizeMode(1, QHeaderView::Stretch);
    horizontalHeader()->setSectionResizeMode(2, QHeaderView::Stretch);
    setColumnWidth(0, 78);
    setColumnWidth(3, 62);
    setColumnWidth(4, 190);
    makeColumnsResizable(this, settingsKey);
}

void CompareTable::clearAll()
{
    clearSpans();
    setRowCount(0);
}

QCheckBox *CompareTable::addHour(const QString &title, const QString &info, const QString &checkText, bool checked, bool locked)
{
    const int r = rowCount();
    insertRow(r);
    const QColor bg(locked ? "#1d2833" : "#23272e");
    auto *it = new QTableWidgetItem(title + QStringLiteral("   ") + info);
    QFont f = font();
    f.setBold(true);
    it->setFont(f);
    it->setBackground(bg);
    it->setFlags(Qt::ItemIsEnabled);
    if (locked) it->setIcon(theme::icon(theme::Icon::Lock, theme::blueSoft, true));
    it->setToolTip(it->text());
    setItem(r, 0, it);
    if (checkText.isEmpty()) {
        setSpan(r, 0, 1, 5);
        return nullptr;
    }
    setSpan(r, 0, 1, 3);
    setSpan(r, 3, 1, 2);
    auto *c = new QCheckBox(checkText);
    c->setChecked(checked);
    auto *cell = new QWidget;
    auto *l = new QHBoxLayout(cell);
    l->setContentsMargins(6, 0, 6, 0);
    l->addStretch(1);
    l->addWidget(c);
    auto *back = new QTableWidgetItem;
    back->setBackground(bg);
    back->setFlags(Qt::ItemIsEnabled);
    setItem(r, 3, back);
    setCellWidget(r, 3, cell);
    return c;
}

void CompareTable::addNote(const QString &text)
{
    const int r = rowCount();
    insertRow(r);
    auto *it = new QTableWidgetItem(text);
    it->setForeground(QColor("#9aa3af"));
    it->setFlags(Qt::ItemIsEnabled);
    it->setToolTip(text);
    setItem(r, 0, it);
    setSpan(r, 0, 1, 5);
}

int CompareTable::addRows(const QDate &date, int slot, const QVector<PlanRow> &oldRows, const QVector<PlanRow> &newRows, bool onlyDiff)
{
    const QVector<PlanRow> a = DayPlan::collapseAds(oldRows), b = DayPlan::collapseAds(newRows);
    const QVector<PlanDiff> diff = DayPlan::diff(a, b);
    const QVector<qint64> ta = DayPlan::starts(a), tb = DayPlan::starts(b);
    const QDateTime base = eter::slotStart(date, slot);
    auto name = [](const PlanRow &r) {
        if (r.ad) return r.adCount ? TR("Reklámblokk, %1 szpot").arg(r.adCount) : TR("Reklámblokk");
        return r.artist.isEmpty() ? r.title : r.title + QStringLiteral(" · ") + r.artist;
    };
    int changes = 0;
    for (const PlanDiff &d : diff) {
        const bool same = d.kind == PlanDiff::Same && !d.attr;
        if (!same) ++changes;
        if (same && onlyDiff) continue;
        const int r = rowCount();
        insertRow(r);
        const PlanRow &x = d.b >= 0 ? b[d.b] : a[d.a];
        const qint64 t = d.b >= 0 ? tb[d.b] : ta[d.a];
        QString what;
        QColor bg, fg("#9aa3af");
        switch (d.kind) {
        case PlanDiff::Same: what = x.ad ? TR("a kampányé marad") : d.attr ? TR("beállítás változik") : TR("változatlan"); break;
        case PlanDiff::Changed:
            what = TR("cserélt");
            bg = QColor("#2a2416");
            fg = theme::amberSoft;
            break;
        case PlanDiff::Added:
            what = x.ad ? TR("reklámblokk helye") : TR("új");
            bg = QColor("#1d2b22");
            fg = theme::green;
            break;
        case PlanDiff::Removed:
            what = x.ad ? TR("a kampányé marad") : TR("kikerül");
            if (!x.ad) {
                bg = QColor("#33211f");
                fg = theme::red;
            }
            break;
        }
        if (d.b >= 0) {
            QStringList extra;
            if (x.fixS >= 0) extra << TR("fix");
            if (x.lock) extra << (x.lock == 2 ? TR("zárolt sorrend") : TR("zárolt"));
            if (x.parked) extra << TR("kihagyva");
            if (!extra.isEmpty()) what += QStringLiteral(", ") + extra.join(QStringLiteral(", "));
        }
        auto put = [&](int col, const QString &text) {
            auto *it = new QTableWidgetItem(text);
            it->setToolTip(text);
            if (bg.isValid()) it->setBackground(bg);
            it->setData(Qt::UserRole, x.line);
            setItem(r, col, it);
            return it;
        };
        put(0, base.addMSecs(t).toString(QStringLiteral("HH:mm:ss")))->setForeground(QColor("#9aa3af"));
        put(1, d.a >= 0 ? name(a[d.a]) : QStringLiteral("–"));
        put(2, d.b >= 0 ? name(b[d.b]) : QStringLiteral("–"));
        put(3, formatMs(x.airMs));
        put(4, what)->setForeground(fg);
    }
    return changes;
}

// ---------------------------------------------------------------- változatok

static QString kindText(const LogVersion &v)
{
    if (v.kind == QLatin1String("first")) return TR("Első generálás");
    if (v.kind == QLatin1String("import")) return TR("Log beolvasása előtt");
    if (v.kind == QLatin1String("restore")) return TR("Visszaállítás előtt");
    if (v.kind == QLatin1String("regen")) return v.label.isEmpty() ? TR("Újragenerálás előtt") : TR("A(z) %1 óra újragenerálása előtt").arg(v.label);
    if (v.kind == QLatin1String("locked")) return TR("Zárolt rész módosítása előtt");
    return v.label.isEmpty() ? TR("Kézi mentés") : TR("Kézi mentés: „%1”").arg(v.label);
}

VersionsDialog::VersionsDialog(Database *db, const QDate &date, QWidget *parent) : QDialog(parent), db_(db), date_(date)
{
    setObjectName("versionsDialog");
    setWindowTitle(TR("Változatok · %1").arg(QLocale().toString(date, QStringLiteral("yyyy. MMMM d."))));
    auto *root = new QVBoxLayout(this);
    root->setSpacing(12);
    auto *cols = new QHBoxLayout;
    cols->setSpacing(14);
    list_ = new QListWidget;
    list_->setObjectName("versionList");
    list_->setAccessibleName(TR("Mentett változatok"));
    list_->setMinimumWidth(320);
    list_->setMaximumWidth(380);
    list_->setSpacing(2);
    cols->addWidget(list_);
    auto *right = new QVBoxLayout;
    right->setSpacing(8);
    title_ = new QLabel;
    title_->setObjectName("panelTitle");
    title_->setWordWrap(true);
    right->addWidget(title_);
    hours_ = new QTableWidget(0, 4);
    hours_->setObjectName("versionHours");
    hours_->setHorizontalHeaderLabels({TR("Visszaáll"), TR("Mentett"), TR("Mostani"), TR("A mostanihoz képest")});
    hours_->verticalHeader()->hide();
    hours_->setSelectionMode(QAbstractItemView::NoSelection);
    hours_->setEditTriggers(QAbstractItemView::NoEditTriggers);
    hours_->horizontalHeader()->setStretchLastSection(true);
    hours_->horizontalHeader()->setDefaultAlignment(Qt::AlignLeft | Qt::AlignVCenter);
    hours_->setColumnWidth(0, 150);
    hours_->setColumnWidth(1, 76);
    hours_->setColumnWidth(2, 76);
    makeColumnsResizable(hours_, QStringLiteral("versionHours"));
    hours_->setStyleSheet(QStringLiteral("QTableView::indicator { width: 14px; height: 14px; border-radius: 3px; }"
                                         "QTableView::indicator:unchecked { border: 1px solid %1; background: %2; }"
                                         "QTableView::indicator:unchecked:disabled { border: 1px solid %3; }"
                                         "QTableView::indicator:checked { border: 1px solid %4; background: %4; }")
                              .arg(theme::c("#6b7380").name(), theme::c("#15171b").name(), theme::c("#30353e").name(), theme::amber.name()));
    right->addWidget(hours_, 1);
    details_ = new QPushButton(TR("Elemenként megnézem…"));
    right->addWidget(details_, 0, Qt::AlignLeft);
    info_ = small();
    right->addWidget(info_);
    cols->addLayout(right, 1);
    root->addLayout(cols, 1);
    auto *b = new QHBoxLayout;
    auto *saveNow = new QPushButton(TR("Mostani mentése változatként…"));
    b->addWidget(saveNow);
    b->addWidget(small(TR("A változatok 30 napig maradnak meg.")), 1);
    auto *close = new QPushButton(TR("Bezárás"));
    close->setDefault(true);
    restore_ = new QPushButton;
    restore_->setObjectName("versionRestore");
    restore_->setProperty("accent", true);
    restore_->setAutoDefault(false);
    b->addWidget(close);
    b->addWidget(restore_);
    root->addLayout(b);
    resize(1080, 580);
    connect(close, &QPushButton::clicked, this, &QDialog::accept);
    connect(list_, &QListWidget::currentRowChanged, this, [this] { if (!filling_) showVersion(); });
    connect(hours_, &QTableWidget::itemChanged, this, [this] { if (!filling_) updateButton(); });
    connect(saveNow, &QPushButton::clicked, this, [this] {
        bool ok = false;
        const QString label = QInputDialog::getText(this, TR("Mentés változatként"), TR("Név (nem kötelező)"), QLineEdit::Normal, QString(), &ok).trimmed();
        if (!ok) return;
        if (!save || !save(date_, label)) {
            QMessageBox::warning(this, TR("Mentés változatként"), TR("A változat nem mentődött."));
            return;
        }
        reload(id_);
    });
    connect(details_, &QPushButton::clicked, this, [this] {
        QDialog dlg(this);
        dlg.setWindowTitle(TR("Eltérések elemenként"));
        dlg.resize(980, 620);
        auto *v = new QVBoxLayout(&dlg);
        auto *only = new QCheckBox(TR("Csak az eltérések"));
        only->setChecked(true);
        v->addWidget(only);
        auto *t = new CompareTable(TR("Mostani"), TR("Mentett"), QStringLiteral("versionCompare"));
        v->addWidget(t, 1);
        auto fill = [this, t, only] {
            t->clearAll();
            for (auto it = plan_.hours.cbegin(); it != plan_.hours.cend(); ++it) {
                const PlanHour cur = now_.hours.value(it.key());
                if (!now_.hours.contains(it.key())) continue;
                t->addHour(hourSpan(date_, it.key()), TR("mentett %1, mostani %2").arg(formatMs(it->ms()), formatMs(cur.ms())), {}, false, cur.held());
                if (!t->addRows(date_, it.key(), cur.rows, it->rows, only->isChecked())) t->addNote(TR("Nincs eltérés."));
            }
        };
        connect(only, &QCheckBox::toggled, t, fill);
        fill();
        auto *c = new QPushButton(TR("Bezárás"));
        connect(c, &QPushButton::clicked, &dlg, &QDialog::accept);
        v->addWidget(c, 0, Qt::AlignRight);
        dlg.exec();
    });
    connect(restore_, &QPushButton::clicked, this, [this] {
        const QSet<int> want = selected();
        if (want.isEmpty() || !restore) return;
        const QString text = restore(id_, want);
        reload(id_);
        info_->setText(TR("Visszaállítva: %1").arg(text));
    });
}

void VersionsDialog::reload(int keepId)
{
    now_ = current ? current(date_) : DayPlan();
    filling_ = true;
    list_->clear();
    int row = 0;
    const QVector<LogVersion> all = db_->logVersions(date_);
    for (const LogVersion &v : all) {
        const QDateTime t = eter::local(v.madeAt);
        QStringList sub{t.date() == eter::now().date() ? TR("ma %1").arg(t.toString(QStringLiteral("HH:mm"))) : t.toString(QStringLiteral("MM. dd. HH:mm"))};
        if (!v.who.isEmpty()) sub << v.who;
        if ((v.kind == QLatin1String("import") || v.kind == QLatin1String("locked")) && !v.label.isEmpty()) sub << v.label;
        auto *it = new QListWidgetItem(kindText(v) + QLatin1Char('\n') + sub.join(QStringLiteral(" · ")));
        it->setData(Qt::UserRole, v.id);
        it->setToolTip(it->text());
        list_->addItem(it);
        if (v.id == keepId) row = list_->count() - 1;
    }
    filling_ = false;
    if (list_->count()) list_->setCurrentRow(row);
    showVersion();
}

void VersionsDialog::showVersion()
{
    const QListWidgetItem *cur = list_->currentItem();
    id_ = cur ? cur->data(Qt::UserRole).toInt() : 0;
    plan_ = id_ ? DayPlan::fromData(db_->logVersionData(id_)) : DayPlan();
    title_->setText(cur ? cur->text().section(QLatin1Char('\n'), 0, 0) : TR("Ehhez a naphoz még nincs mentett változat."));
    filling_ = true;
    hours_->setRowCount(0);
    const int base = date_.toString("yyyyMMdd").toInt() * 100, nowKey = eter::keyOf(eter::now());
    int gone = 0;
    for (auto it = plan_.hours.cbegin(); it != plan_.hours.cend(); ++it) {
        if (base + it.key() <= nowKey) {
            ++gone;
            continue;
        }
        const PlanHour h = now_.hours.value(it.key());
        const QVector<PlanDiff> d = DayPlan::diff(DayPlan::collapseAds(h.rows), DayPlan::collapseAds(it->rows));
        QStringList what;
        const QString text = DayPlan::diffText(d);
        const bool changed = std::any_of(d.cbegin(), d.cend(), [](const PlanDiff &x) { return x.kind != PlanDiff::Same || x.attr; });
        if (h.program != it->program) what << (h.program.isEmpty() ? TR("a(z) „%1” védett műsor visszakerül").arg(it->program) : TR("a(z) „%1” védett műsor kikerül").arg(h.program));
        else if (!h.program.isEmpty()) what << TR("védett műsor: %1").arg(h.program);
        if (h.locked != it->locked) what << (it->locked ? TR("újra zárolt lesz") : TR("a zárolása megszűnik"));
        const bool any = changed || !what.isEmpty();
        if (changed || what.isEmpty()) what.prepend(text);
        const int r = hours_->rowCount();
        hours_->insertRow(r);
        auto *c = new QTableWidgetItem(hourSpan(date_, it.key()));
        c->setFlags(Qt::ItemIsEnabled | (any ? Qt::ItemIsUserCheckable : Qt::NoItemFlags));
        c->setCheckState(any && !h.held() ? Qt::Checked : Qt::Unchecked);      // a most zárolt óra csak külön kérésre
        c->setData(Qt::UserRole, it.key());
        if (h.held()) c->setIcon(theme::icon(theme::Icon::Lock, theme::blueSoft, true));
        hours_->setItem(r, 0, c);
        hours_->setItem(r, 1, new QTableWidgetItem(formatMs(it->ms())));
        hours_->setItem(r, 2, new QTableWidgetItem(formatMs(h.ms())));
        auto *w = new QTableWidgetItem((h.locked ? TR("most zárolt; ") : h.held() ? TR("%1 zárolt elem").arg(h.lockedRows()) + QStringLiteral("; ") : QString()) + what.join(QStringLiteral(", ")));
        w->setToolTip(w->text());
        if (!any) w->setForeground(QColor("#9aa3af"));
        hours_->setItem(r, 3, w);
    }
    filling_ = false;
    details_->setEnabled(hours_->rowCount() > 0);
    info_->setText(gone ? TR("A most szóló és a lement órák nem állíthatók vissza.") : QString());
    updateButton();
}

QSet<int> VersionsDialog::selected() const
{
    QSet<int> out;
    for (int r = 0; r < hours_->rowCount(); ++r)
        if (hours_->item(r, 0)->checkState() == Qt::Checked) out.insert(hours_->item(r, 0)->data(Qt::UserRole).toInt());
    return out;
}

void VersionsDialog::updateButton()
{
    const int n = int(selected().size());
    restore_->setText(n ? TR("%1 óra visszaállítása").arg(n) : TR("Visszaállítás"));
    restore_->setEnabled(n > 0);
}
