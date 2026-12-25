// Beállítások → Keverőpult (Ember+).
#include "ui/SettingsDialog.h"

#include "ember/ConsoleControl.h"
#include "i18n.h"
#include "ui/ConsoleDialogs.h"
#include "ui/MainWindow.h"
#include "ui/Theme.h"

#include <QCheckBox>
#include <QFileDialog>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QJsonDocument>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPointer>
#include <QPushButton>
#include <QRegularExpression>
#include <QSaveFile>
#include <QSpinBox>
#include <QTableWidget>
#include <QTimer>
#include <QVBoxLayout>

void SettingsDialog::addConsolePage(QVBoxLayout *root)
{
    ConsoleControl *cc = main_->console();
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
    root->addWidget(small(TR("Hálózaton elérhető keverőpult az Ember+ protokollal. A pult faderei és gombjai vezérlik az Étert, az Éter állapota pedig megjelenhet a pult "
                             "lámpáin. A hangot ez nem viszi át. Leírás: docs/mixing-console.md.")));
    auto *exp = new QLabel(TR("Kísérleti: adás előtt próbáld ki a saját pultoddal."));
    exp->setStyleSheet(QStringLiteral("color: %1;").arg(theme::c("#ffd58a").name()));
    root->addWidget(exp);
    if (!cc) return;

    auto *r1 = new QHBoxLayout;
    auto *on = new QCheckBox(TR("Kapcsolódás a pulthoz"));
    on->setObjectName("consoleOn");
    auto *status = new QLabel;
    status->setObjectName("consoleState");
    auto *logBtn = new QPushButton(TR("Napló…"));
    r1->addWidget(on);
    r1->addWidget(status, 1);
    r1->addWidget(logBtn);
    root->addLayout(r1);

    auto *r2 = new QHBoxLayout;
    auto *host = new QLineEdit(cc->host());
    host->setObjectName("consoleHost");
    host->setPlaceholderText(TR("például 192.168.1.50"));
    host->setMaximumWidth(200);
    auto *port = new QSpinBox;
    port->setObjectName("consolePort");
    port->setRange(1, 65535);
    port->setValue(cc->port());
    auto *probe = new QPushButton(TR("Kapcsolat ellenőrzése"));
    probe->setObjectName("consoleProbe");
    auto *name = new QLineEdit(cc->profile().name);
    name->setObjectName("consoleProfileName");
    name->setPlaceholderText(TR("a profil neve"));
    auto *loadBtn = new QPushButton(TR("Betöltés…")), *saveBtn = new QPushButton(TR("Mentés…"));
    auto *hostL = new QLabel(TR("Pult címe")), *portL = new QLabel(TR("Port")), *nameL = new QLabel(TR("Profil"));
    hostL->setBuddy(host);
    portL->setBuddy(port);
    nameL->setBuddy(name);
    r2->addWidget(hostL);
    r2->addWidget(host);
    r2->addWidget(portL);
    r2->addWidget(port);
    r2->addWidget(probe);
    r2->addSpacing(8);
    r2->addWidget(nameL);
    r2->addWidget(name, 1);
    r2->addWidget(loadBtn);
    r2->addWidget(saveBtn);
    root->addLayout(r2);
    auto *probeNote = small(QString());
    probeNote->setObjectName("consoleProbeNote");
    probeNote->hide();
    root->addWidget(probeNote);

    auto *dry = new QCheckBox(TR("Próbaüzem: a pult jelei csak a naplóba kerülnek, az Éterben semmi nem indul el tőlük"));
    dry->setObjectName("consoleDry");
    root->addWidget(dry);

    auto *start = new QLabel(QStringLiteral("<b>%1</b><p>1. %2</p><p>2. %3</p><p>3. %4</p><p>4. %5</p>")
                                 .arg(TR("Így kezdd"), TR("Kapcsold be az Ember+-t a pult saját beállítóprogramjában, és nézd meg a pult IP-címét."),
                                      TR("Írd be a címet, és ellenőrizd a kapcsolatot, majd kapcsold be. Az Éter beolvassa a pult jeleit."),
                                      TR("Tölts be egy kész pultprofilt, vagy add hozzá egyesével a gombokat és a fadereket."),
                                      TR("Nézd végig próbaüzemben, és csak utána engedd élesben.")));
    start->setWordWrap(true);
    start->setObjectName("consoleStart");
    start->setStyleSheet(QStringLiteral("QLabel#consoleStart { border: 1px solid %1; border-radius: 6px; padding: 12px; }").arg(theme::c("#30353e").name()));
    root->addWidget(start);

    auto makeTable = [](const QStringList &heads, const char *id) {
        auto *t = new QTableWidget(0, 5);
        t->setObjectName(id);
        t->setHorizontalHeaderLabels(heads);
        t->verticalHeader()->hide();
        t->verticalHeader()->setDefaultSectionSize(36);
        t->setShowGrid(false);
        t->setEditTriggers(QAbstractItemView::NoEditTriggers);
        t->setSelectionMode(QAbstractItemView::NoSelection);
        t->setFocusPolicy(Qt::NoFocus);
        t->setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        t->horizontalHeader()->setDefaultAlignment(Qt::AlignLeft | Qt::AlignVCenter);
        t->horizontalHeader()->setSectionResizeMode(0, QHeaderView::Stretch);
        t->horizontalHeader()->setSectionResizeMode(1, QHeaderView::ResizeToContents);
        t->horizontalHeader()->setSectionResizeMode(2, QHeaderView::Stretch);
        t->horizontalHeader()->setSectionResizeMode(3, QHeaderView::Fixed);
        t->setColumnWidth(3, 110);
        t->horizontalHeader()->setSectionResizeMode(4, QHeaderView::ResizeToContents);
        return t;
    };
    auto *h1 = new QHBoxLayout;
    h1->addWidget(cap(TR("A PULT VEZÉRLI AZ ÉTERT")), 1);
    auto *addB = new QPushButton(TR("+ Új hozzárendelés…"));
    addB->setObjectName("consoleAddBinding");
    h1->addWidget(addB);
    root->addLayout(h1);
    auto *tb = makeTable({TR("Jel a pulton"), TR("Mikor"), TR("Művelet az Éterben"), TR("Most"), QString()}, "consoleBindings");
    root->addWidget(tb);
    auto *h2 = new QHBoxLayout;
    h2->addWidget(cap(TR("AZ ÉTER JELEZ A PULTNAK")), 1);
    auto *addF = new QPushButton(TR("+ Új visszajelzés…"));
    addF->setObjectName("consoleAddFeedback");
    h2->addWidget(addF);
    root->addLayout(h2);
    auto *tf = makeTable({TR("Állapot az Éterben"), TR("Hogyan"), TR("Jel a pulton"), TR("Most"), QString()}, "consoleFeedbacks");
    root->addWidget(tf);
    auto *ends = new QCheckBox(TR("A fader lehúzása befejezi az elemet, és betölti a következőt"));
    ends->setObjectName("consoleFaderEnds");
    ends->setChecked(cc->faderEnds());
    ends->setToolTip(TR("Bekapcsolva a lehúzott fader lejátszottnak veszi az elemet, és a következő töltődik a lejátszóba. Kikapcsolva az elem megáll a kezdőpontján, és a fader újra felhúzva elölről indítja."));
    connect(ends, &QCheckBox::toggled, this, [cc](bool v) { cc->setFaderEnds(v); });
    root->addWidget(ends);
    root->addStretch(1);

    auto rowButtons = [this](std::function<void()> edit, std::function<void()> del) {
        auto *w = new QWidget;
        auto *l = new QHBoxLayout(w);
        l->setContentsMargins(4, 2, 0, 2);
        l->setSpacing(6);
        auto *e = new QPushButton(TR("Módosítás")), *d = new QPushButton(TR("Törlés"));
        l->addWidget(e);
        l->addWidget(d);
        // A táblázat a változás után újraépül: a gomb a saját kattintása közben nem törlődhet.
        connect(e, &QPushButton::clicked, this, [this, edit] { QTimer::singleShot(0, this, edit); });
        connect(d, &QPushButton::clicked, this, [this, del] { QTimer::singleShot(0, this, del); });
        return w;
    };
    auto apply = [this, cc](const ConsoleControl::Profile &p) {
        if (const QString bad = ConsoleControl::checked(p); !bad.isEmpty()) QMessageBox::warning(this, TR("Keverőpult"), bad);
        else cc->setProfile(p);
    };
    auto editB = [this, cc, apply](int n) {
        ConsoleAssignDialog d(cc, ConsoleAssignDialog::Control, this);
        if (n >= 0 && n < cc->profile().bindings.size()) d.setBinding(cc->profile().bindings[n]);
        if (d.exec() != QDialog::Accepted) return;
        ConsoleControl::Profile p = cc->profile();
        if (n >= 0 && n < p.bindings.size()) p.bindings[n] = d.binding();
        else p.bindings << d.binding();
        apply(p);
    };
    auto editF = [this, cc, apply](int n) {
        ConsoleAssignDialog d(cc, ConsoleAssignDialog::Lamp, this);
        if (n >= 0 && n < cc->profile().feedbacks.size()) d.setFeedback(cc->profile().feedbacks[n]);
        if (d.exec() != QDialog::Accepted) return;
        ConsoleControl::Profile p = cc->profile();
        if (n >= 0 && n < p.feedbacks.size()) p.feedbacks[n] = d.feedback();
        else p.feedbacks << d.feedback();
        apply(p);
    };
    connect(addB, &QPushButton::clicked, this, [editB] { editB(-1); });
    connect(addF, &QPushButton::clicked, this, [editF] { editF(-1); });

    auto now = [cc, tb, tf] {
        auto put = [](QTableWidget *t, int r, const QString &s, const QColor &c) {
            QTableWidgetItem *i = t->item(r, 3);
            if (!i) return;
            if (i->text() != s) i->setText(s);
            i->setForeground(c);
        };
        const auto &p = cc->profile();
        const bool there = cc->client()->connected();
        for (int n = 0; n < p.bindings.size() && n < tb->rowCount(); ++n) {
            const auto &b = p.bindings[n];
            const ember::Item *i = cc->client()->find(b.key);
            const int a = cc->activeNow(b);
            if (!there) put(tb, n, QStringLiteral("–"), theme::muted);
            else if (!i) put(tb, n, cc->client()->state() == EmberClient::Ready ? TR("nincs ilyen jel") : QStringLiteral("…"), theme::c("#ff8f85"));
            else if (b.when == QLatin1String("hold")) put(tb, n, a < 0 ? QStringLiteral("–") : a ? TR("nyitva") : TR("zárva"), a == 1 ? theme::c("#45d483") : QColor(theme::muted));
            else put(tb, n, a < 0 ? QStringLiteral("–") : a ? TR("be") : TR("ki"), a == 1 ? theme::c("#45d483") : QColor(theme::muted));
        }
        for (int n = 0; n < p.feedbacks.size() && n < tf->rowCount(); ++n) {
            const auto &f = p.feedbacks[n];
            const ember::Item *i = cc->client()->find(f.key);
            if (!there) put(tf, n, QStringLiteral("–"), theme::muted);
            else if (!i) put(tf, n, cc->client()->state() == EmberClient::Ready ? TR("nincs ilyen jel") : QStringLiteral("…"), theme::c("#ff8f85"));
            else if (!i->writable()) put(tf, n, TR("nem írható"), theme::c("#ff8f85"));
            else put(tf, n, cc->nowText(f), cc->stateValue && cc->stateValue(f.state).toBool() ? theme::c("#45d483") : QColor(theme::muted));
        }
    };
    auto fill = [=, this] {
        const auto &p = cc->profile();
        auto fit = [](QTableWidget *t) {
            t->setFixedHeight(t->horizontalHeader()->sizeHint().height() + t->rowCount() * t->verticalHeader()->defaultSectionSize() + 4);
            t->setVisible(t->rowCount() > 0);
        };
        tb->setRowCount(0);
        tb->setRowCount(int(p.bindings.size()));
        for (int n = 0; n < p.bindings.size(); ++n) {
            const auto &b = p.bindings[n];
            const QStringList c{b.label.isEmpty() ? b.key : b.label, ConsoleControl::whenLabel(b.when) + (b.invert ? TR(" (fordított)") : QString()), ConsoleControl::actionLabel(b.action), QString()};
            for (int k = 0; k < 4; ++k) tb->setItem(n, k, new QTableWidgetItem(c[k]));
            tb->item(n, 0)->setToolTip(b.key);
            tb->setCellWidget(n, 4, rowButtons([editB, n] { editB(n); }, [cc, n] {
                ConsoleControl::Profile q = cc->profile();
                if (n < q.bindings.size()) q.bindings.remove(n);
                cc->setProfile(q);
            }));
        }
        fit(tb);
        tf->setRowCount(0);
        tf->setRowCount(int(p.feedbacks.size()));
        for (int n = 0; n < p.feedbacks.size(); ++n) {
            const auto &f = p.feedbacks[n];
            const QStringList c{ConsoleControl::stateLabel(f.state), ConsoleControl::howLabel(f.how), f.label.isEmpty() ? f.key : f.label, QString()};
            for (int k = 0; k < 4; ++k) tf->setItem(n, k, new QTableWidgetItem(c[k]));
            tf->item(n, 2)->setToolTip(f.key);
            tf->setCellWidget(n, 4, rowButtons([editF, n] { editF(n); }, [cc, n] {
                ConsoleControl::Profile q = cc->profile();
                if (n < q.feedbacks.size()) q.feedbacks.remove(n);
                cc->setProfile(q);
            }));
        }
        fit(tf);
        if (!name->hasFocus()) name->setText(p.name);
        start->setVisible(p.bindings.isEmpty() && p.feedbacks.isEmpty() && !cc->client()->connected());
        now();
    };
    auto state = [=] {
        const QSignalBlocker b1(on), b2(dry);
        on->setChecked(cc->enabled());
        dry->setChecked(cc->dryRun());
        status->setText(cc->statusText());
        const bool good = cc->client()->connected(), bad = cc->enabled() && !good;
        status->setStyleSheet(QStringLiteral("color: %1;").arg(good ? theme::c("#45d483").name() : bad ? theme::c("#ff8f85").name() : QColor(theme::muted).name()));
        start->setVisible(cc->profile().bindings.isEmpty() && cc->profile().feedbacks.isEmpty() && !good);
        probe->setVisible(!cc->enabled());
        addB->setEnabled(good);
        addF->setEnabled(good);
        const QString tip = good ? QString() : TR("Előbb kapcsolódj a pulthoz: a jeleit onnan olvassa be a program.");
        addB->setToolTip(tip);
        addF->setToolTip(tip);
        now();
    };
    connect(cc, &ConsoleControl::statusChanged, this, state);
    connect(cc, &ConsoleControl::profileChanged, this, fill);
    auto *tick = new QTimer(this);
    connect(tick, &QTimer::timeout, this, [tb, now, status, cc] {
        if (!status->isVisible()) return;
        now();
        if (status->text() != cc->statusText()) status->setText(cc->statusText());
    });
    tick->start(250);
    fill();
    state();

    auto connection = [=] { cc->setConnection(on->isChecked(), host->text(), port->value()); };
    connect(on, &QCheckBox::toggled, this, [=] {
        connection();
        if (on->isChecked() && host->text().trimmed().isEmpty()) host->setFocus();
    });
    connect(host, &QLineEdit::editingFinished, this, connection);
    connect(port, &QSpinBox::editingFinished, this, connection);
    connect(dry, &QCheckBox::toggled, this, [cc](bool v) { cc->setDryRun(v); });
    connect(logBtn, &QPushButton::clicked, this, [this, cc] { showConsoleLog(this, cc); });
    connect(probe, &QPushButton::clicked, this, [=, this] {
        // Külön, rövid kapcsolat: csak megnézi, válaszol-e a pult; az Éterben semmi nem változik tőle.
        probeNote->show();
        if (host->text().trimmed().isEmpty()) {
            probeNote->setText(TR("Add meg a pult címét"));
            return;
        }
        probe->setEnabled(false);
        probeNote->setText(TR("Kapcsolódás…"));
        auto *c = new EmberClient(this);
        auto done = std::make_shared<bool>(false);
        auto finish = [=](const QString &t) {
            if (*done) return;
            *done = true;
            probeNote->setText(t);
            probe->setEnabled(true);
            c->disconnect();
            c->deleteLater();
        };
        connect(c, &EmberClient::stateChanged, probe, [=] {
            if (c->state() == EmberClient::Ready)
                finish(c->parameterCount() ? TR("Rendben: a pult válaszol (%1), %2 jel.").arg(c->deviceName().isEmpty() ? host->text() : c->deviceName()).arg(c->parameterCount())
                                           : TR("A kapcsolat létrejött, de a pult egy jelet sem adott. Ellenőrizd, hogy ezen a porton az Ember+ fut-e."));
            else if (c->state() == EmberClient::Waiting) finish(TR("Nincs kapcsolat: %1").arg(c->error()));
        });
        QTimer::singleShot(20000, c, [=] { finish(TR("A pult válaszol, de a jelei lassan érkeznek (eddig %1).").arg(c->parameterCount())); });
        c->open(host->text(), port->value());
    });
    connect(name, &QLineEdit::editingFinished, this, [=] {
        if (name->text().trimmed() == cc->profile().name) return;
        ConsoleControl::Profile p = cc->profile();
        p.name = name->text().trimmed();
        cc->setProfile(p);
    });
    const QString filter = TR("Pultprofil (*.eterpult)");
    connect(loadBtn, &QPushButton::clicked, this, [=, this] {
        const QString path = QFileDialog::getOpenFileName(this, TR("Pultprofil betöltése"), QString(), filter);
        if (!path.isEmpty()) loadConsoleProfile(this, cc, path);
    });
    connect(saveBtn, &QPushButton::clicked, this, [=, this] {
        QString base = cc->profile().name.isEmpty() ? QStringLiteral("keveropult") : cc->profile().name;
        base.replace(QRegularExpression(QStringLiteral("[\\\\/:*?\"<>|]")), QStringLiteral("-"));
        QString path = QFileDialog::getSaveFileName(this, TR("Pultprofil mentése"), base + QStringLiteral(".eterpult"), filter);
        if (path.isEmpty()) return;
        if (!path.endsWith(QLatin1String(".eterpult"))) path += QStringLiteral(".eterpult");
        QSaveFile f(path);
        if (!f.open(QIODevice::WriteOnly) || f.write(QJsonDocument(ConsoleControl::toJson(cc->profile())).toJson()) < 0 || !f.commit())
            QMessageBox::warning(this, TR("Pultprofil mentése"), TR("A fájl nem írható: %1").arg(f.errorString()));
    });
}
