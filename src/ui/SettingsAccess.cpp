// Beállítások → Felhasználók: a belépés és a jogok; Beállítások → Állomások.
#include "ui/SettingsDialog.h"

#include "core/Station.h"
#include "db/Database.h"
#include "i18n.h"
#include "ui/Access.h"
#include "ui/AccessDialogs.h"
#include "ui/MainWindow.h"
#include "ui/Workspaces.h"

#include <QCheckBox>
#include <QComboBox>
#include <QHBoxLayout>
#include <QInputDialog>
#include <QLabel>
#include <QListWidget>
#include <QMessageBox>
#include <QPushButton>
#include <QSpinBox>
#include <QVBoxLayout>

static QLabel *caption(const QString &t)
{
    auto *c = new QLabel(t);
    c->setObjectName("caption");
    return c;
}
static QLabel *note(const QString &t)
{
    auto *l = new QLabel(t);
    l->setObjectName("small");
    l->setWordWrap(true);
    return l;
}

void SettingsDialog::addAccessSection(QVBoxLayout *root, const std::function<QString()> &current)
{
    Access *ac = &Access::instance();
    auto fail = [this](const QString &e) { if (!e.isEmpty()) QMessageBox::warning(this, TR("Belépés és jogok"), e); };
    auto nameOf = [](const QString &uid) {
        const Workspaces::Index ix = Workspaces::instance().index();
        const Workspaces::User *u = ix.user(uid);
        return u ? u->name : QString();
    };
    root->addSpacing(6);
    root->addWidget(caption(TR("BELÉPÉS ÉS JOGOK")));
    auto *on = new QCheckBox(TR("Belépés kell a módosításhoz"));
    on->setObjectName("accessOn");
    root->addWidget(on);
    root->addWidget(note(TR("Aki nincs bejelentkezve, csak nézhet. Az automata adás, az időzítések, a MIDI, a keverőpult és a távoli eszközök belépés nélkül is működnek. "
                            "Az állomás minden gépére érvényes.")));
    auto *body = new QWidget;
    auto *v = new QVBoxLayout(body);
    v->setContentsMargins(0, 4, 0, 0);
    v->setSpacing(8);
    root->addWidget(body);
    auto *who = new QLabel;
    v->addWidget(who);
    auto *row = new QHBoxLayout;
    auto *role = new QComboBox;
    role->setObjectName("accessRole");
    role->setMinimumWidth(180);
    auto *pass = new QPushButton;
    pass->setObjectName("accessPass");
    row->addWidget(new QLabel(TR("Szerep")));
    row->addWidget(role);
    row->addWidget(pass);
    row->addStretch(1);
    v->addLayout(row);
    auto *idleRow = new QHBoxLayout;
    auto *idle = new QSpinBox;
    idle->setObjectName("accessIdle");
    idle->setRange(0, 1440);
    idle->setSuffix(TR(" perc"));
    idle->setSpecialValueText(TR("soha"));
    idleRow->addWidget(new QLabel(TR("Kiléptet tétlenség után")));
    idleRow->addWidget(idle);
    idleRow->addStretch(1);
    v->addLayout(idleRow);
    auto *btns = new QHBoxLayout;
    auto *roles = new QPushButton(TR("Szerepek és jogok…"));
    roles->setObjectName("accessRolesBtn");
    auto *log = new QPushButton(TR("Belépési napló…"));
    btns->addWidget(roles);
    btns->addWidget(log);
    btns->addStretch(1);
    v->addLayout(btns);
    v->addWidget(note(TR("Elfelejtett rendszergazdai jelszónál tegyél ide egy üres fájlt, és indítsd újra a programot: %1. A belépés ettől kikapcsol, és új jelszót adhatsz.").arg(Access::recoveryFile())));

    auto fill = [=] {
        const QString uid = current();
        const Access::Config c = ac->config();
        const QSignalBlocker b1(on), b2(role), b3(idle);
        on->setChecked(c.login);
        body->setVisible(c.login);
        idle->setValue(c.idleMin);
        who->setText(uid.isEmpty() ? QString() : QStringLiteral("<b>%1</b>").arg(nameOf(uid).toHtmlEscaped()));
        role->clear();
        for (const Access::Role &r : c.roles) role->addItem(Access::roleName(r), r.id);
        const Access::Role *mine = c.roleOf(uid);
        role->setCurrentIndex(mine ? role->findData(mine->id) : -1);
        role->setEnabled(!uid.isEmpty());
        pass->setEnabled(!uid.isEmpty());
        pass->setText(c.accounts.value(uid).pass.isEmpty() ? TR("Jelszó megadása…") : TR("Új jelszó…"));
    };
    connect(ac, &Access::changed, body, fill);
    connect(this, &SettingsDialog::accessUserChanged, body, fill);
    fill();

    connect(on, &QCheckBox::toggled, this, [=, this](bool x) {
        QString err;
        if (!x) {
            if (QMessageBox::question(this, TR("Belépés és jogok"), TR("Kikapcsolod a belépést? Utána az állomás minden gépén bárki módosíthat. A szerepek és a jelszavak megmaradnak.")) == QMessageBox::Yes) {
                const QString by = ac->userName();
                if (ac->change([](Access::Config &c) { c.login = false; }, &err)) Access::log(by, TR("a belépést kikapcsolta"));
                else fail(err);
            }
            return fill();
        }
        ac->refresh();
        QString uid = current(), hash;
        const Access::Config c = ac->config();
        if (c.admins() < 1) {
            // Az első rendszergazda: a kijelölt felhasználó.
            if (uid.isEmpty()) {
                fail(TR("Előbb jelölj ki egy felhasználót a listában: ő lesz a rendszergazda."));
                return fill();
            }
            if (QMessageBox::question(this, TR("Belépés és jogok"), TR("%1 lesz a rendszergazda, és most jelszót kap. A többiek szerepet és jelszót tőle kapnak; addig csak nézhetnek. Mehet?").arg(nameOf(uid))) != QMessageBox::Yes
                || !accessdlg::newPassword(this, nameOf(uid), &hash)) return fill();
        } else if (c.accounts.value(uid).role != QLatin1String("admin") || c.accounts.value(uid).pass.isEmpty()) {
            uid.clear();                          // van rendszergazda, de nem ő van kijelölve: be kell lépnie
        }
        if (!ac->change([&](Access::Config &x) {
                x.login = true;
                if (!hash.isEmpty()) x.accounts[uid] = {QStringLiteral("admin"), hash};
            }, &err)) {
            fail(err);
            return fill();
        }
        if (!hash.isEmpty()) ac->login(uid, false);
        Access::log(ac->userName(), TR("a belépést bekapcsolta"));
        if (hash.isEmpty()) main_->openUserSwitch();
        fill();
    });
    connect(role, &QComboBox::activated, this, [=] {
        const QString uid = current(), id = role->currentData().toString(), text = role->currentText();
        QString err;
        if (ac->change([&](Access::Config &c) { c.accounts[uid].role = id; }, &err)) Access::log(ac->userName(), TR("%1 új szerepe: %2").arg(nameOf(uid), text));
        else fail(err);
        fill();
    });
    connect(pass, &QPushButton::clicked, this, [=, this] {
        const QString uid = current();
        QString hash, err;
        if (uid.isEmpty() || !accessdlg::newPassword(this, nameOf(uid), &hash)) return;
        if (ac->change([&](Access::Config &c) {
                Access::Account &a = c.accounts[uid];
                if (a.role.isEmpty()) a.role = QStringLiteral("viewer");
                a.pass = hash;
            }, &err)) Access::log(ac->userName(), TR("%1 új jelszót kapott").arg(nameOf(uid)));
        else fail(err);
        fill();
    });
    connect(idle, &QSpinBox::editingFinished, this, [=] {
        QString err;
        if (idle->value() != ac->config().idleMin && !ac->change([&](Access::Config &c) { c.idleMin = idle->value(); }, &err)) fail(err);
    });
    connect(roles, &QPushButton::clicked, this, [this] { accessdlg::editRoles(this); });
    connect(log, &QPushButton::clicked, this, [this] { accessdlg::showLog(this); });
}

void SettingsDialog::addStationsPage(QVBoxLayout *root)
{
    root->addWidget(caption(TR("ÁLLOMÁSOK EZEN A GÉPEN")));
    root->addWidget(note(TR("Minden állomásnak saját adatbázisa, streamje, felhasználói és beállításai vannak. Egyszerre egy állomás fut; a váltás újraindítja a programot, ezért adás közben nem érhető el.")));
    auto *list = new QListWidget;
    list->setObjectName("stationList");
    list->setMinimumHeight(180);
    root->addWidget(list);
    auto *h = new QHBoxLayout;
    auto *go = new QPushButton(TR("Váltás erre"));
    go->setObjectName("stationGo");
    auto *add = new QPushButton(TR("Új állomás…"));
    add->setObjectName("stationAdd");
    auto *ren = new QPushButton(TR("Átnevezés…"));
    auto *del = new QPushButton(TR("Levétel a listáról…"));
    for (QPushButton *b : {go, add, ren, del}) h->addWidget(b);
    h->addStretch(1);
    root->addLayout(h);
    root->addWidget(note(TR("Az új állomás üres hangtárral indul, a gép mostani megjelenésével és hangeszközeivel. A streamet, a mentéseket és a kapcsolatokat ott kell beállítani. "
                            "SQL szerverhez az új állomás elindítása után, a Beállítások → SQL szerver lapon csatlakozhatsz.")));
    root->addStretch(1);
    auto cur = [list] { return list->currentItem() ? list->currentItem()->data(Qt::UserRole).toString() : station::current(); };
    auto fill = [=](const QString &keep) {
        list->clear();
        for (const station::Entry &e : station::list()) {
            auto *it = new QListWidgetItem(e.id == station::current() ? TR("%1 (most ez fut)").arg(e.name) : e.name, list);
            it->setData(Qt::UserRole, e.id);
            it->setToolTip(station::dataDir(e.id));
            if (e.id == keep) list->setCurrentItem(it);
        }
    };
    auto state = [=] {
        const bool now = cur() == station::current();
        go->setEnabled(!now);
        del->setEnabled(!now && !cur().isEmpty());
    };
    connect(list, &QListWidget::currentRowChanged, this, state);
    fill(station::current());
    state();
    connect(go, &QPushButton::clicked, this, [=, this] { main_->switchStation(cur()); });
    connect(add, &QPushButton::clicked, this, [=, this] {
        bool ok = false;
        const QString n = QInputDialog::getText(this, TR("Új állomás"), TR("Az állomás neve"), QLineEdit::Normal, QString(), &ok).trimmed();
        if (!ok || n.isEmpty()) return;
        for (const station::Entry &e : station::list())
            if (!e.name.compare(n, Qt::CaseInsensitive)) {
                QMessageBox::information(this, TR("Új állomás"), TR("Már van ilyen nevű állomás."));
                return;
            }
        fill(station::add(n));
    });
    connect(ren, &QPushButton::clicked, this, [=, this] {
        QString old;
        for (const station::Entry &e : station::list())
            if (e.id == cur()) old = e.name;
        bool ok = false;
        const QString n = QInputDialog::getText(this, TR("Állomás átnevezése"), TR("Az állomás neve"), QLineEdit::Normal, old, &ok).trimmed();
        if (!ok || n.isEmpty()) return;
        const QString id = cur();
        station::rename(id, n);
        fill(id);
    });
    connect(del, &QPushButton::clicked, this, [=, this] {
        if (QMessageBox::question(this, TR("Levétel a listáról"), TR("Az állomás lekerül a listáról. Az adatbázisa és a beállításai a lemezen maradnak itt: %1. Mehet?").arg(station::dataDir(cur()))) != QMessageBox::Yes) return;
        station::remove(cur());
        fill(station::current());
    });
}
