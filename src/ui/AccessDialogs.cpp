#include "ui/AccessDialogs.h"

#include "core/Secrets.h"
#include "core/StationTime.h"
#include "i18n.h"
#include "ui/Access.h"
#include "ui/Theme.h"
#include "ui/Workspaces.h"

#include <QComboBox>
#include <QDialog>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QHeaderView>
#include <QInputDialog>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPushButton>
#include <QTableWidget>
#include <QVBoxLayout>

namespace accessdlg {

static QLabel *note(const QString &t)
{
    auto *l = new QLabel(t);
    l->setObjectName("small");
    l->setWordWrap(true);
    return l;
}

static QLabel *errorLabel()
{
    auto *l = new QLabel;
    l->setStyleSheet(QStringLiteral("color: #ff8f85;"));
    l->setWordWrap(true);
    l->hide();
    return l;
}

bool permit(QWidget *parent, int perm, const QString &what, QString *who)
{
    Access &ac = Access::instance();
    const Access::Config cfg = ac.config();
    const Workspaces::Index ix = Workspaces::instance().index();
    QDialog dlg(parent);
    dlg.setObjectName("accessPermit");
    dlg.setWindowTitle(TR("Művelet más jogával"));
    dlg.setMinimumWidth(460);
    auto *v = new QVBoxLayout(&dlg);
    v->setContentsMargins(20, 18, 20, 16);
    v->setSpacing(10);
    auto *lead = new QLabel(TR("Ehhez nincs jogod: %1").arg(what));
    lead->setWordWrap(true);
    QFont f = lead->font();
    f.setBold(true);
    lead->setFont(f);
    v->addWidget(lead);
    const Access::Role *mine = cfg.roleOf(ac.userId());
    v->addWidget(note(TR("%1 szerepe: %2. A szükséges jog: %3. Valaki, akinek van hozzá joga, most engedélyezheti.")
                          .arg(ac.userName(), mine ? Access::roleName(*mine) : QString(), Access::permName(perm))));
    auto *form = new QFormLayout;
    auto *user = new QComboBox;
    user->setObjectName("permitUser");
    for (const Workspaces::User &u : ix.users) {
        const Access::Role *r = cfg.roleOf(u.id);
        if (u.id != ac.userId() && r && r->right(perm) == Access::Yes && !cfg.accounts.value(u.id).pass.isEmpty())
            user->addItem(QStringLiteral("%1 (%2)").arg(u.name, Access::roleName(*r)), u.id);
    }
    auto *pass = new QLineEdit;
    pass->setObjectName("permitPass");
    pass->setEchoMode(QLineEdit::Password);
    form->addRow(TR("Ki engedélyezi"), user);
    form->addRow(TR("Jelszó"), pass);
    v->addLayout(form);
    auto *err = errorLabel();
    v->addWidget(err);
    v->addWidget(note(TR("Csak erre az egy műveletre szól. A bejelentkezett felhasználó nem változik.")));
    auto *bb = new QDialogButtonBox;
    auto *ok = bb->addButton(TR("Engedélyezés"), QDialogButtonBox::AcceptRole);
    ok->setObjectName("permitOk");
    ok->setProperty("accent", true);
    ok->setDefault(true);
    bb->addButton(TR("Mégse"), QDialogButtonBox::RejectRole);
    v->addWidget(bb);
    if (!user->count()) {
        ok->setEnabled(false);
        err->setText(TR("Nincs olyan felhasználó jelszóval, akinek ehhez joga lenne."));
        err->show();
    }
    QObject::connect(bb, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);
    QObject::connect(bb, &QDialogButtonBox::accepted, &dlg, [&] {
        QString e;
        if (ac.verify(user->currentData().toString(), pass->text(), &e)) return dlg.accept();
        err->setText(e);
        err->show();
        pass->selectAll();
        pass->setFocus();
    });
    pass->setFocus();
    if (dlg.exec() != QDialog::Accepted) return false;
    const Workspaces::User *u = ix.user(user->currentData().toString());
    *who = u ? u->name : QString();
    return true;
}

bool newPassword(QWidget *parent, const QString &user, QString *hash)
{
    QDialog dlg(parent);
    dlg.setObjectName("accessPassword");
    dlg.setWindowTitle(TR("Jelszó"));
    dlg.setMinimumWidth(380);
    auto *v = new QVBoxLayout(&dlg);
    v->addWidget(new QLabel(TR("%1 új jelszava (legalább 8 karakter)").arg(user)));
    auto *form = new QFormLayout;
    auto *a = new QLineEdit, *b = new QLineEdit;
    a->setObjectName("newPass1");
    b->setObjectName("newPass2");
    a->setEchoMode(QLineEdit::Password);
    b->setEchoMode(QLineEdit::Password);
    form->addRow(TR("Új jelszó"), a);
    form->addRow(TR("Még egyszer"), b);
    v->addLayout(form);
    auto *err = errorLabel();
    v->addWidget(err);
    auto *bb = new QDialogButtonBox;
    bb->addButton(TR("Mentés"), QDialogButtonBox::AcceptRole)->setDefault(true);
    bb->addButton(TR("Mégse"), QDialogButtonBox::RejectRole);
    v->addWidget(bb);
    QObject::connect(bb, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);
    QObject::connect(bb, &QDialogButtonBox::accepted, &dlg, [&] {
        QString e;
        if (Access::passwordOk(a->text(), &e) && a->text() != b->text()) e = TR("A két jelszó nem egyezik.");
        if (e.isEmpty()) return dlg.accept();
        err->setText(e);
        err->show();
    });
    if (dlg.exec() != QDialog::Accepted) return false;
    *hash = secrets::hashPin(a->text());
    return !hash->isEmpty();
}

void changeOwnPassword(QWidget *parent)
{
    Access &ac = Access::instance();
    const QString uid = ac.userId();
    if (uid.isEmpty()) return;
    bool ok = false;
    const QString old = QInputDialog::getText(parent, TR("Jelszó módosítása"), TR("A mostani jelszavad"), QLineEdit::Password, QString(), &ok);
    if (!ok) return;
    QString err, hash;
    if (!ac.verify(uid, old, &err)) {
        QMessageBox::warning(parent, TR("Jelszó módosítása"), err);
        return;
    }
    if (!newPassword(parent, ac.userName(), &hash)) return;
    if (!ac.change([&](Access::Config &c) { c.accounts[uid].pass = hash; }, &err)) {
        QMessageBox::warning(parent, TR("Jelszó módosítása"), err);
        return;
    }
    Access::log(ac.userName(), TR("a saját jelszavát módosította"));
}

void editRoles(QWidget *parent)
{
    Access &ac = Access::instance();
    ac.refresh();
    QVector<Access::Role> roles = ac.config().roles;
    QDialog dlg(parent);
    dlg.setObjectName("accessRoles");
    dlg.setWindowTitle(TR("Szerepek és jogok"));
    dlg.resize(900, 560);
    auto *v = new QVBoxLayout(&dlg);
    auto *t = new QTableWidget;
    t->setObjectName("accessMatrix");
    t->setSelectionMode(QAbstractItemView::NoSelection);
    t->setEditTriggers(QAbstractItemView::NoEditTriggers);
    t->setShowGrid(false);
    v->addWidget(t, 1);
    v->addWidget(note(TR("Kérdez: megerősítés után megteheti, és a naplóba kerül. A rendszergazda mindig mindent megtehet. Aki nincs bejelentkezve, csak nézhet; az automata adás ettől függetlenül megy.")));
    std::function<void()> fill = [&] {
        t->clear();
        t->setRowCount(Access::PermCount);
        t->setColumnCount(int(roles.size()));
        QStringList cols, lines;
        for (const Access::Role &r : std::as_const(roles)) cols << Access::roleName(r);
        for (int p = 0; p < Access::PermCount; ++p) lines << Access::permName(p);
        t->setHorizontalHeaderLabels(cols);
        t->setVerticalHeaderLabels(lines);
        t->verticalHeader()->setDefaultAlignment(Qt::AlignLeft | Qt::AlignVCenter);
        t->verticalHeader()->setDefaultSectionSize(36);
        t->horizontalHeader()->setSectionResizeMode(QHeaderView::Stretch);
        for (int c = 0; c < roles.size(); ++c)
            for (int p = 0; p < Access::PermCount; ++p) {
                auto *b = new QComboBox;
                b->addItems({TR("igen"), TR("kérdez"), TR("nem")});
                b->setCurrentIndex(2 - int(roles[c].right(p)));
                b->setEnabled(roles[c].id != QLatin1String("admin"));
                b->setAccessibleName(cols[c] + QStringLiteral(": ") + lines[p]);
                QObject::connect(b, &QComboBox::activated, &dlg, [&roles, c, p](int i) {
                    QString &s = roles[c].rights;
                    s = s.leftJustified(Access::PermCount, QLatin1Char('n'));
                    s[p] = QLatin1Char(i == 0 ? 'y' : i == 1 ? 'a' : 'n');
                });
                t->setCellWidget(p, c, b);
            }
    };
    fill();
    auto *h = new QHBoxLayout;
    auto *add = new QPushButton(TR("Új szerep…"));
    auto *del = new QPushButton(TR("Szerep törlése…"));
    h->addWidget(add);
    h->addWidget(del);
    h->addStretch(1);
    auto *cancel = new QPushButton(TR("Mégse"));
    auto *save = new QPushButton(TR("Mentés"));
    save->setProperty("accent", true);
    h->addWidget(cancel);
    h->addWidget(save);
    v->addLayout(h);
    QObject::connect(cancel, &QPushButton::clicked, &dlg, &QDialog::reject);
    QObject::connect(add, &QPushButton::clicked, &dlg, [&] {
        bool ok = false;
        const QString n = QInputDialog::getText(&dlg, TR("Új szerep"), TR("Név"), QLineEdit::Normal, QString(), &ok).trimmed();
        if (!ok || n.isEmpty()) return;
        roles.push_back({Workspaces::newId(), n, Access::builtinRoles().first().rights});
        fill();
    });
    QObject::connect(del, &QPushButton::clicked, &dlg, [&] {
        QStringList names;
        QVector<int> at;
        for (int i = 0; i < roles.size(); ++i)
            if (!roles[i].name.isEmpty()) {
                names << roles[i].name;
                at << i;
            }
        if (names.isEmpty()) {
            QMessageBox::information(&dlg, TR("Szerep törlése"), TR("Csak a saját szerepek törölhetők, és most nincs ilyen."));
            return;
        }
        bool ok = false;
        const QString n = QInputDialog::getItem(&dlg, TR("Szerep törlése"), TR("Akinek ez a szerepe, csak nézhet, amíg másikat nem kap."), names, 0, false, &ok);
        if (!ok) return;
        roles.removeAt(at[names.indexOf(n)]);
        fill();
    });
    QObject::connect(save, &QPushButton::clicked, &dlg, [&] {
        QString err;
        if (!ac.change([&](Access::Config &c) { c.roles = roles; }, &err)) {
            QMessageBox::warning(&dlg, dlg.windowTitle(), err);
            return;
        }
        Access::log(ac.userName(), TR("a szerepek jogait módosította"));
        dlg.accept();
    });
    dlg.exec();
}

void showLog(QWidget *parent)
{
    QDialog dlg(parent);
    dlg.setObjectName("accessLog");
    dlg.setWindowTitle(TR("Belépési napló"));
    dlg.resize(760, 480);
    auto *v = new QVBoxLayout(&dlg);
    v->addWidget(note(TR("Belépések, kilépések, hibás jelszavak, engedélyek és jogosultság-változások ezen a gépen.")));
    const QVector<Access::Event> all = Access::history();
    auto *t = new QTableWidget(int(std::min<qsizetype>(all.size(), 5000)), 3);
    t->setHorizontalHeaderLabels({TR("Időpont"), TR("Felhasználó"), TR("Esemény")});
    t->verticalHeader()->hide();
    t->setEditTriggers(QAbstractItemView::NoEditTriggers);
    t->setSelectionBehavior(QAbstractItemView::SelectRows);
    t->horizontalHeader()->setStretchLastSection(true);
    t->horizontalHeader()->setDefaultAlignment(Qt::AlignLeft | Qt::AlignVCenter);
    for (int i = 0; i < t->rowCount(); ++i) {
        t->setItem(i, 0, new QTableWidgetItem(eter::local(all[i].at).toString(QStringLiteral("yyyy. MM. dd. HH:mm:ss"))));
        t->setItem(i, 1, new QTableWidgetItem(all[i].who));
        t->setItem(i, 2, new QTableWidgetItem(all[i].what));
    }
    t->setColumnWidth(0, 170);
    t->setColumnWidth(1, 160);
    v->addWidget(t, 1);
    auto *c = new QPushButton(TR("Bezárás"));
    QObject::connect(c, &QPushButton::clicked, &dlg, &QDialog::accept);
    v->addWidget(c, 0, Qt::AlignRight);
    dlg.exec();
}

}
