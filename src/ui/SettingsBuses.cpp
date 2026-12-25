// Beállítások → Hangbuszok.
#include "ui/SettingsDialog.h"

#include "core/BusConfig.h"
#include "i18n.h"
#include "ui/MainWindow.h"
#include "ui/Theme.h"

#include <QCheckBox>
#include <QComboBox>
#include <QDoubleSpinBox>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QMessageBox>
#include <QPushButton>
#include <QVBoxLayout>

using E = eter::Engine;

void SettingsDialog::addBusesPage(QVBoxLayout *root)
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
    auto *on = new QCheckBox(TR("Hangbuszok használata"));
    on->setObjectName("busOn");
    root->addWidget(on);
    root->addWidget(small(TR("PGM: az adás, ezt kapja a stream és az adásrögzítés. AUD: próba, az adástól külön. AUX: kiegészítő, például egy második streamnek. CUE: fejhallgató. "
                             "Kikapcsolva minden a csatornánkénti hangkártyák szerint szól. Ki- és bekapcsolni csak akkor lehet, ha semmi sem szól.")));
    auto *body = new QWidget;
    auto *v = new QVBoxLayout(body);
    v->setContentsMargins(0, 6, 0, 0);
    v->setSpacing(10);
    root->addWidget(body);

    v->addWidget(cap(TR("MELYIK FORRÁS MELYIK BUSZRA MEGY")));
    auto *g = new QGridLayout;
    g->setHorizontalSpacing(18);
    g->setVerticalSpacing(6);
    g->setColumnStretch(0, 1);
    for (int b = 0; b < E::BusCount; ++b) {
        auto *l = new QLabel(BusConfig::busName(b));
        l->setObjectName("small");
        g->addWidget(l, 0, b + 1, Qt::AlignHCenter);
    }
    struct Ui {
        QCheckBox *send[E::BusSourceCount][E::BusCount] = {};
        QComboBox *dev[E::BusCount] = {};
        QDoubleSpinBox *db[E::BusCount] = {};
        QComboBox *in[2] = {}, *mode[2] = {};
    };
    auto ui = std::make_shared<Ui>();
    for (int s = 0; s < E::BusSourceCount; ++s) {
        g->addWidget(new QLabel(BusConfig::sourceName(s)), s + 1, 0);
        for (int b = 0; b < E::BusCount; ++b) {
            if (s == E::BusRemote && b == E::Cue) {
                auto *l = small(TR("a panelen"));
                l->setWordWrap(false);
                l->setToolTip(TR("A távoli mikrofonok belehallgatása a Távoli mikrofon panelen kapcsolható."));
                g->addWidget(l, s + 1, b + 1, Qt::AlignHCenter);
                continue;
            }
            auto *c = new QCheckBox;
            c->setObjectName(QStringLiteral("busSend%1%2").arg(s).arg(b));
            c->setAccessibleName(BusConfig::sourceName(s) + QStringLiteral(": ") + BusConfig::busName(b));
            if (b == E::Cue) c->setToolTip(TR("Bejelölve mindig a fejhallgatóba is szól; különben a Keverő CUE gombjával kapcsolható."));
            ui->send[s][b] = c;
            g->addWidget(c, s + 1, b + 1, Qt::AlignHCenter);
        }
    }
    const int last = E::BusSourceCount + 1;
    g->addWidget(new QLabel(TR("Előhallgatás")), last, 0);
    for (int b = 0; b < E::BusCount; ++b) {
        auto *c = new QCheckBox;
        c->setChecked(b == E::Cue);
        c->setEnabled(false);
        c->setAccessibleName(TR("Előhallgatás") + QStringLiteral(": ") + BusConfig::busName(b));
        g->addWidget(c, last, b + 1, Qt::AlignHCenter);
    }
    v->addLayout(g);
    v->addWidget(small(TR("A Keverő panelen ugyanezek gombokkal is kapcsolhatók. A CUE a fader előtti jelet adja. Automata módban az A, a B és a C lejátszó mindig a PGM buszon szól.")));

    v->addWidget(cap(TR("HOL SZÓL A BUSZ")));
    auto *o = new QGridLayout;
    o->setHorizontalSpacing(10);
    o->setVerticalSpacing(8);
    o->setColumnStretch(1, 1);
    const QString gets[] = {TR("stream, adásrögzítés, monitor"), TR("streamnek választható"), TR("streamnek választható"), TR("az előhallgatás is itt szól")};
    for (int b = 0; b < E::BusCount; ++b) {
        auto *name = new QLabel(QStringLiteral("<b>%1</b>").arg(BusConfig::busName(b)));
        auto *dev = ui->dev[b] = new QComboBox;
        dev->setObjectName(QStringLiteral("busDev%1").arg(b));
        dev->setAccessibleName(BusConfig::busName(b) + QStringLiteral(": ") + TR("Hangkártya"));
        dev->setMinimumContentsLength(16);
        dev->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
        auto *db = ui->db[b] = new QDoubleSpinBox;
        db->setRange(-60, 6);
        db->setDecimals(1);
        db->setSuffix(QStringLiteral(" dB"));
        db->setAccessibleName(BusConfig::busName(b) + QStringLiteral(": ") + TR("Hangerő"));
        db->setToolTip(TR("Csak a hangkártyára menő szint; a streamet és a rögzítést nem érinti"));
        auto *test = new QPushButton(TR("Teszthang"));
        connect(test, &QPushButton::clicked, this, [this, b] { main_->engine()->testToneBus(E::Bus(b)); });
        o->addWidget(name, b, 0);
        o->addWidget(dev, b, 1);
        o->addWidget(db, b, 2);
        o->addWidget(test, b, 3);
        o->addWidget(small(gets[b]), b, 4);
    }
    o->setColumnStretch(4, 1);
    v->addLayout(o);

    v->addWidget(cap(TR("ÉLŐ BEMENETEK")));
    auto *in = new QGridLayout;
    in->setHorizontalSpacing(10);
    in->setVerticalSpacing(8);
    in->setColumnStretch(1, 1);
    for (int k = 0; k < 2; ++k) {
        in->addWidget(new QLabel(BusConfig::sourceName(k ? E::BusLine : E::BusMic)), k, 0);
        ui->in[k] = new QComboBox;
        ui->in[k]->setObjectName(QStringLiteral("busIn%1").arg(k));
        ui->in[k]->setAccessibleName(BusConfig::sourceName(k ? E::BusLine : E::BusMic));
        ui->in[k]->setMinimumContentsLength(16);
        ui->in[k]->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
        ui->mode[k] = new QComboBox;
        ui->mode[k]->addItems({TR("sztereó"), TR("csak a bal"), TR("csak a jobb")});
        ui->mode[k]->setAccessibleName(TR("Csatorna"));
        in->addWidget(ui->in[k], k, 1);
        in->addWidget(ui->mode[k], k, 2);
    }
    in->setColumnStretch(3, 1);
    v->addLayout(in);
    v->addWidget(small(TR("A mikrofon a Mikrofon (ON AIR) gombbal nyílik. Csak akkor adj meg itt bemenetet, ha a mikrofon nem a keverőpulton keveredik az adásba, különben kétszer szól. "
                          "A vonalbemenet folyamatosan él azokon a buszokon, ahová küldöd. Az AUD, az AUX, a CUE és az élő bemenetek kb. 60 ms késéssel szólnak, ezért saját hangot a mikrofonból ne ezen át hallgass.")));
    auto *state = small(QString());
    state->setObjectName("busState");
    v->addWidget(state);
    auto *btns = new QHBoxLayout;
    auto *reset = new QPushButton(TR("Alaphelyzet"));
    btns->addWidget(reset);
    btns->addStretch(1);
    v->addLayout(btns);
    root->addStretch(1);

    auto fill = [=, this] {
        const BusConfig c = BusConfig::load();
        const QSignalBlocker b0(on);
        on->setChecked(c.on);
        body->setEnabled(c.on);
        for (int s = 0; s < E::BusSourceCount; ++s)
            for (int b = 0; b < E::BusCount; ++b)
                if (QCheckBox *x = ui->send[s][b]) {
                    const QSignalBlocker q(x);
                    x->setChecked(c.send[s][b]);
                }
        const QStringList names = main_->deviceNames();
        for (int b = 0; b < E::BusCount; ++b) {
            QComboBox *d = ui->dev[b];
            const QSignalBlocker q(d), q2(ui->db[b]);
            d->clear();
            if (b == E::Aud || b == E::AuxBus) d->addItem(TR("nincs kimenete"), QStringLiteral("@off"));
            d->addItem(TR("Alapértelmezett kimenet"), QString());
            for (const QString &n : names) d->addItem(n, n);
            const QString want = c.out[b].used ? c.out[b].device : QStringLiteral("@off");
            if (d->findData(want) < 0) d->addItem(want + QStringLiteral(" (") + TR("nem található") + QLatin1Char(')'), want);
            d->setCurrentIndex(d->findData(want));
            ui->db[b]->setValue(c.out[b].db);
        }
        const auto caps = main_->engine()->captureDevices();
        for (int k = 0; k < 2; ++k) {
            QComboBox *d = ui->in[k];
            const QSignalBlocker q(d), q2(ui->mode[k]);
            d->clear();
            d->addItem(TR("nincs"), QStringLiteral("@off"));
            d->addItem(TR("Alapértelmezett bemenet"), QString());
            for (const auto &x : caps) d->addItem(QString::fromStdString(x.name), QString::fromStdString(x.name));
            const QString want = c.in[k].used ? c.in[k].device : QStringLiteral("@off");
            if (d->findData(want) < 0) d->addItem(want + QStringLiteral(" (") + TR("nem található") + QLatin1Char(')'), want);
            d->setCurrentIndex(d->findData(want));
            ui->mode[k]->setCurrentIndex(c.in[k].mode);
        }
        QStringList t;
        if (c.on && !main_->busError().isEmpty()) t << main_->busError();
        if (c.on)
            for (int b : {int(E::Aud), int(E::AuxBus), int(E::Cue)})
                if (c.out[b].used && c.out[b].device == c.out[E::Pgm].device)
                    t << TR("A(z) %1 ugyanazon a hangkártyán szól, mint a PGM, ezért ott az adással együtt hallatszik. A streamben és a rögzítésben nincs benne.").arg(BusConfig::busName(b));
        state->setText(t.join(QLatin1Char('\n')));
        state->setStyleSheet(QStringLiteral("color: %1;").arg(theme::amberSoft.name()));
        state->setVisible(!t.isEmpty());
    };
    auto store = [=, this] {
        BusConfig c = BusConfig::load();
        for (int s = 0; s < E::BusSourceCount; ++s)
            for (int b = 0; b < E::BusCount; ++b)
                if (ui->send[s][b]) c.send[s][b] = ui->send[s][b]->isChecked();
        for (int b = 0; b < E::BusCount; ++b) {
            const QString d = ui->dev[b]->currentData().toString();
            c.out[b].used = d != QLatin1String("@off");
            if (c.out[b].used) c.out[b].device = d;
            c.out[b].db = ui->db[b]->value();
        }
        for (int k = 0; k < 2; ++k) {
            const QString d = ui->in[k]->currentData().toString();
            c.in[k].used = d != QLatin1String("@off");
            if (c.in[k].used) c.in[k].device = d;
            c.in[k].mode = ui->mode[k]->currentIndex();
        }
        if (!main_->setBusConfig(c)) QMessageBox::information(this, TR("Hangbuszok"), TR("Most szól valami. Állítsd le a lejátszást, és próbáld újra."));
        fill();
    };
    for (int s = 0; s < E::BusSourceCount; ++s)
        for (int b = 0; b < E::BusCount; ++b)
            if (ui->send[s][b]) connect(ui->send[s][b], &QCheckBox::toggled, this, [=, this](bool x) {
                // Ugyanaz, mint a keverő gombja: a szóló forrásnál rákérdez, Automatában a lejátszóknál nem engedi.
                if (b == E::Pgm && !x && !main_->mayLeaveProgram(s)) return fill();
                store();
            });
    for (int b = 0; b < E::BusCount; ++b) {
        connect(ui->dev[b], &QComboBox::activated, this, store);
        connect(ui->db[b], &QDoubleSpinBox::valueChanged, this, [this, ui, b] { main_->setBusLevel(b, ui->db[b]->value()); });
    }
    for (int k = 0; k < 2; ++k) {
        connect(ui->in[k], &QComboBox::activated, this, store);
        connect(ui->mode[k], &QComboBox::activated, this, store);
    }
    connect(on, &QCheckBox::toggled, this, [=, this](bool x) {
        BusConfig c = BusConfig::load();
        c.on = x;
        if (!main_->setBusConfig(c)) QMessageBox::information(this, TR("Hangbuszok"), TR("Most szól valami. Állítsd le a lejátszást, és próbáld újra."));
        fill();
    });
    connect(reset, &QPushButton::clicked, this, [=, this] {
        if (QMessageBox::question(this, TR("Hangbuszok"), TR("A forrásmátrix, a kimenetek és a szintek visszaállnak az alapértékekre. Mehet?")) != QMessageBox::Yes) return;
        BusConfig c = BusConfig::defaults();
        c.on = true;
        if (!main_->setBusConfig(c)) QMessageBox::information(this, TR("Hangbuszok"), TR("Most szól valami. Állítsd le a lejátszást, és próbáld újra."));
        fill();
    });
    connect(main_, &MainWindow::devicesChanged, body, fill);
    fill();
}
