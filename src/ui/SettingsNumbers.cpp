// Beállítások → Számozás: a cart-szám alakja, a tartományok, a szabályok, és hogy hol látszik a szám.
#include "ui/SettingsDialog.h"

#include "core/CartNumbers.h"
#include "db/Database.h"
#include "i18n.h"
#include "ui/MainWindow.h"
#include "ui/NumbersDialog.h"
#include "ui/Theme.h"

#include <QCheckBox>
#include <QComboBox>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QMessageBox>
#include <QPushButton>
#include <QSettings>
#include <QSpinBox>
#include <QTableWidget>
#include <QVBoxLayout>

void SettingsDialog::addNumbersPage(QVBoxLayout *root)
{
    auto small = [](const QString &t) {
        auto *l = new QLabel(t);
        l->setObjectName("small");
        l->setWordWrap(true);
        return l;
    };
    auto cap = [](const QString &t) {
        auto *l = new QLabel(t);
        l->setObjectName("caption");
        return l;
    };
    Database *db = main_->database();
    const cartno::Config cfg = cartno::config(db);
    root->addWidget(small(TR("A cart-szám az elem állandó azonosítója: nem függ a fájltól, és a hang cseréjekor is megmarad. Egy számnak több változata lehet. A beállítás az állomásé, minden gépen ugyanaz.")));
    root->addWidget(cap(TR("A SZÁM ALAKJA")));
    auto *h = new QHBoxLayout;
    auto *digits = new QComboBox;
    digits->setObjectName("numberDigits");
    digits->addItem(TR("ahogy van"), 0);
    for (int d = 4; d <= 7; ++d) digits->addItem(TR("%1 jegy, vezető nullákkal").arg(d), d);
    digits->setCurrentIndex(std::max(0, digits->findData(cfg.digits)));
    auto *vd = new QComboBox;
    vd->setObjectName("numberVersionDigits");
    vd->addItem(TR("ahogy van"), 0);
    for (int d = 2; d <= 3; ++d) vd->addItem(TR("%1 jegy").arg(d), d);
    vd->setCurrentIndex(std::max(0, vd->findData(cfg.versionDigits)));
    auto *sample = new QLabel;
    sample->setObjectName("numberSample");
    QFont sf = sample->font();
    sf.setPixelSize(17);
    sf.setBold(true);
    sample->setFont(sf);
    h->addWidget(new QLabel(TR("Szám")));
    h->addWidget(digits);
    h->addSpacing(8);
    h->addWidget(new QLabel(TR("Változat")));
    h->addWidget(vd);
    h->addSpacing(14);
    h->addWidget(sample);
    h->addStretch(1);
    root->addLayout(h);
    root->addWidget(small(TR("Csak a megjelenítés változik: a kereső az 1204-et, az 1204-2-t és a 0001204-002-t is megtalálja.")));

    root->addWidget(cap(TR("TARTOMÁNYOK")));
    auto *t = new QTableWidget(0, 5);
    t->setObjectName("rangeTable");
    t->setHorizontalHeaderLabels({TR("Név"), TR("Számok"), TR("Mire"), TR("Új elem száma"), TR("Szabad")});
    t->verticalHeader()->hide();
    t->setEditTriggers(QAbstractItemView::NoEditTriggers);
    t->setSelectionBehavior(QAbstractItemView::SelectRows);
    t->setSelectionMode(QAbstractItemView::SingleSelection);
    t->horizontalHeader()->setDefaultAlignment(Qt::AlignLeft | Qt::AlignVCenter);
    t->horizontalHeader()->setStretchLastSection(true);
    const int w[] = {150, 170, 200, 130};
    for (int i = 0; i < 4; ++i) t->setColumnWidth(i, w[i]);
    t->setMinimumHeight(190);
    root->addWidget(t);
    auto *b = new QHBoxLayout;
    auto *add = new QPushButton(TR("Új tartomány…"));
    add->setObjectName("rangeAdd");
    auto *edit = new QPushButton(TR("Szerkesztés…"));
    auto *del = new QPushButton(TR("Törlés"));
    auto *admin = new QPushButton(TR("Számok kezelése…"));
    admin->setObjectName("numbersOpen");
    for (QPushButton *x : {add, edit, del}) b->addWidget(x);
    b->addStretch(1);
    b->addWidget(admin);
    root->addLayout(b);
    root->addWidget(small(TR("Tartomány nélkül a „Következő szabad” gomb a legnagyobb szám utánit adja, 1001-től, és új elem nem kap magától számot. A már kiadott számokat egy új tartomány nem változtatja meg.")));

    root->addWidget(cap(TR("SZABÁLYOK")));
    root->addWidget(small(TR("Egy szám és változat csak egy elemé lehet; ezt az adatbázis is őrzi, két gépről egyszerre sem adható ki.")));
    auto *hold = new QCheckBox(TR("A törölt elem száma nem adható ki újra ennyi napig:"));
    hold->setObjectName("numberHold");
    hold->setChecked(cfg.holdDeleted);
    auto *days = new QSpinBox;
    days->setRange(1, 3650);
    days->setValue(cfg.holdDays);
    auto *hr = new QHBoxLayout;
    hr->addWidget(hold);
    hr->addWidget(days);
    hr->addStretch(1);
    root->addLayout(hr);
    auto *warn = new QCheckBox(TR("Rákérdezés, ha a kézzel beírt szám kívül esik az elem tartományán"));
    warn->setChecked(cfg.warnOutside);
    root->addWidget(warn);

    root->addWidget(cap(TR("HOL LÁTSZIK EZEN A GÉPEN")));
    auto *hs = new QHBoxLayout;
    const struct { const char *key; QString text; } where[] = {{"numbers/playlist", TR("playlist")}, {"numbers/player", TR("lejátszók")}, {"numbers/cart", TR("cartwall")}};
    for (const auto &x : where) {
        auto *c = new QCheckBox(x.text);
        c->setObjectName(QString::fromLatin1(x.key));
        c->setChecked(QSettings().value(QLatin1String(x.key), false).toBool());
        connect(c, &QCheckBox::toggled, this, [this, k = QString::fromLatin1(x.key)](bool on) {
            QSettings().setValue(k, on);
            main_->applyNumberFormat();
        });
        hs->addWidget(c);
        hs->addSpacing(8);
    }
    hs->addStretch(1);
    root->addLayout(hs);
    root->addWidget(small(TR("A hangtárban a Szám oszlop a fejlécen jobb gombbal kapcsolható be. A Produkció lapon és a Reklámszerkesztőben mindig látszik.")));
    root->addStretch(1);

    auto fill = [=] {
        const cartno::Config c = cartno::config(db);
        const int keep = t->currentRow();
        t->setRowCount(0);
        QHash<int, int> used;
        for (int i = 0; i < c.ranges.size(); ++i) {
            const cartno::Range &r = c.ranges[i];
            QSet<int> n;
            for (const cartno::Claim &x : cartno::claims(db, r.from, r.to)) n.insert(x.no);
            QStringList what;
            for (const QString &k : r.kinds) what << kindLabel(k);
            for (int k : r.categories) what << db->categoryPath(k);
            t->insertRow(i);
            const int freeN = r.size() - int(n.size());
            const QString cells[] = {r.name, cartno::format(r.from, 0) + QStringLiteral(" – ") + cartno::format(r.to, 0), r.blocked ? TR("tiltott") : what.join(QStringLiteral(", ")),
                                     r.blocked ? TR("nem adható ki") : r.automatic ? TR("magától kap") : TR("kézzel"), r.blocked ? QStringLiteral("–") : QString::number(freeN)};
            for (int k = 0; k < 5; ++k) {
                auto *it = new QTableWidgetItem(cells[k]);
                it->setToolTip(cells[k]);
                if (r.blocked) it->setForeground(theme::muted);
                else if (k == 4 && freeN < std::max(5, r.size() / 20)) it->setForeground(theme::amberSoft);
                t->setItem(i, k, it);
            }
        }
        if (t->rowCount()) t->setCurrentCell(std::clamp(keep, 0, t->rowCount() - 1), 0);
        edit->setEnabled(t->rowCount() > 0);
        del->setEnabled(t->rowCount() > 0);
        sample->setText(cartno::format(1204, 2));
    };
    auto apply = [=, this] {
        cartno::Config c = cartno::config(db);
        c.digits = digits->currentData().toInt();
        c.versionDigits = vd->currentData().toInt();
        c.holdDeleted = hold->isChecked();
        c.holdDays = days->value();
        c.warnOutside = warn->isChecked();
        cartno::setConfig(db, c);
        main_->applyNumberFormat();
        fill();
    };
    connect(digits, &QComboBox::activated, this, apply);
    connect(vd, &QComboBox::activated, this, apply);
    connect(hold, &QCheckBox::toggled, this, apply);
    connect(warn, &QCheckBox::toggled, this, apply);
    connect(days, &QSpinBox::editingFinished, this, apply);
    auto change = [=, this](int row) {
        cartno::Config c = cartno::config(db);
        cartno::Range r;
        if (row >= 0) r = c.ranges.value(row);
        else {
            r.automatic = true;
            r.from = 1001;
            for (const cartno::Range &x : std::as_const(c.ranges)) r.from = std::max(r.from, x.to + 1);
            r.to = std::min(cartno::kMaxNumber, r.from + 998);
        }
        QVector<cartno::Range> others = c.ranges;
        if (row >= 0) others.removeAt(row);
        if (!NumbersDialog::editRange(this, db, &r, others)) return;
        if (row >= 0) c.ranges[row] = r;
        else c.ranges << r;
        std::sort(c.ranges.begin(), c.ranges.end(), [](const auto &a, const auto &x) { return a.from < x.from; });
        cartno::setConfig(db, c);
        fill();
    };
    connect(add, &QPushButton::clicked, this, [change] { change(-1); });
    connect(edit, &QPushButton::clicked, this, [change, t] { if (t->currentRow() >= 0) change(t->currentRow()); });
    connect(t, &QTableWidget::cellDoubleClicked, this, [change](int r, int) { change(r); });
    connect(del, &QPushButton::clicked, this, [=, this] {
        const int r = t->currentRow();
        cartno::Config c = cartno::config(db);
        if (r < 0 || r >= c.ranges.size()) return;
        if (QMessageBox::question(this, TR("Számozás"), TR("Törlöd a(z) „%1” tartományt? A kiadott számok megmaradnak.").arg(c.ranges[r].name)) != QMessageBox::Yes) return;
        c.ranges.removeAt(r);
        cartno::setConfig(db, c);
        fill();
    });
    connect(admin, &QPushButton::clicked, this, [this] { main_->openNumbers(); });
    fill();
}
