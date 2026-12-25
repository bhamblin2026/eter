// Beállítások → Felhasználók, és Beállítások → Állomás munkatere (felhasználónkénti és állomásonkénti munkaterek).
#include "ui/SettingsDialog.h"

#include "core/ErrorLog.h"
#include "core/Secrets.h"
#include "db/Database.h"
#include "db/ServerSync.h"
#include "i18n.h"
#include "ui/Access.h"
#include "ui/MainWindow.h"
#include "ui/Theme.h"
#include "ui/UserSwitchDialog.h"
#include "ui/Workspaces.h"

#include <QCheckBox>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QFileDialog>
#include <QFormLayout>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QInputDialog>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMenu>
#include <QMessageBox>
#include <QPushButton>
#include <QRadioButton>
#include <QSettings>
#include <QTableWidget>
#include <QVBoxLayout>

namespace {

const QString kStation = QStringLiteral("station");

QLabel *caption(const QString &t)
{
    auto *c = new QLabel(t);
    c->setObjectName("caption");
    return c;
}
QLabel *note(const QString &t)
{
    auto *l = new QLabel(t);
    l->setObjectName("small");
    l->setWordWrap(true);
    return l;
}

// PIN-kódos felhasználót csak a kódja ismeretében lehet módosítani. A PIN a véletlen átírás ellen véd, nem jogosultság:
// az elfelejtett kód ezért törölhető (a hibanaplóba bekerül).
bool unlock(QWidget *parent, const Workspaces::User &u)
{
    if (u.pin.isEmpty() || u.id == Workspaces::instance().userId() || Access::instance().required()) return true;   // belépéssel a jogok döntenek
    for (;;) {
        QDialog dlg(parent);
        dlg.setWindowTitle(u.name);
        auto *v = new QVBoxLayout(&dlg);
        v->addWidget(new QLabel(TR("%1 PIN-kódja:").arg(u.name)));
        auto *pin = new QLineEdit;
        pin->setEchoMode(QLineEdit::Password);
        v->addWidget(pin);
        auto *bb = new QDialogButtonBox;
        auto *ok = bb->addButton(TR("Tovább"), QDialogButtonBox::AcceptRole);
        ok->setDefault(true);
        bb->addButton(TR("Mégse"), QDialogButtonBox::RejectRole);
        auto *forgot = bb->addButton(TR("Elfelejtett PIN…"), QDialogButtonBox::ActionRole);
        v->addWidget(bb);
        bool cleared = false;
        QObject::connect(bb, &QDialogButtonBox::accepted, &dlg, &QDialog::accept);
        QObject::connect(bb, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);
        QObject::connect(forgot, &QPushButton::clicked, &dlg, [&] {
            if (QMessageBox::question(&dlg, TR("Elfelejtett PIN"), TR("A PIN-kód törlődik, a munkaterek megmaradnak. %1 utána újat adhat meg. Töröljem?").arg(u.name)) != QMessageBox::Yes) return;
            QString err;
            cleared = Workspaces::instance().change([&](Workspaces::Index &x) { if (auto *me = x.user(u.id)) me->pin.clear(); }, &err);
            if (cleared) elog::warning(QStringLiteral("Munkaterek"), TR("Az elfelejtett PIN-kód törölve: %1").arg(u.name));
            dlg.accept();
        });
        if (dlg.exec() != QDialog::Accepted) return false;
        if (cleared || secrets::checkPin(pin->text(), u.pin)) return true;
        QMessageBox::warning(parent, u.name, TR("Hibás PIN-kód."));
    }
}

bool askNewPin(QWidget *parent, QString *hash)
{
    bool ok = false;
    const QString a = QInputDialog::getText(parent, TR("PIN-kód"), TR("Az új PIN-kód (legalább 4 karakter)"), QLineEdit::Password, QString(), &ok);
    if (!ok) return false;
    if (a.size() < 4) {
        QMessageBox::warning(parent, TR("PIN-kód"), TR("A PIN-kód legalább 4 karakter legyen."));
        return false;
    }
    const QString b = QInputDialog::getText(parent, TR("PIN-kód"), TR("Még egyszer"), QLineEdit::Password, QString(), &ok);
    if (!ok) return false;
    if (a != b) {
        QMessageBox::warning(parent, TR("PIN-kód"), TR("A két PIN-kód nem egyezik."));
        return false;
    }
    *hash = secrets::hashPin(a);
    return !hash->isEmpty();
}

// Az első bekapcsolás: mi legyen a mostani felülettel.
bool firstEnable(MainWindow *main, QWidget *parent)
{
    QDialog dlg(parent);
    dlg.setObjectName("userEnable");
    dlg.setWindowTitle(TR("Felhasználónkénti munkaterek bekapcsolása"));
    dlg.setMinimumWidth(560);
    auto *v = new QVBoxLayout(&dlg);
    v->setContentsMargins(20, 18, 20, 16);
    v->setSpacing(10);
    auto *lead = new QLabel(TR("Mi legyen a mostani felülettel?"));
    QFont f = lead->font();
    f.setBold(true);
    lead->setFont(f);
    v->addWidget(lead);
    v->addWidget(note(TR("A lapok, panelek, színek és oszlopok most ezen a gépen vannak elmentve. Egyik sem vész el.")));
    auto *both = new QRadioButton(TR("Legyen az állomás alapértelmezése, és az első felhasználóé is"));
    both->setChecked(true);
    auto *own = new QRadioButton(TR("Csak az első felhasználóé legyen; az állomás alapértelmezése a gyári felület"));
    v->addWidget(both);
    v->addWidget(own);
    auto *form = new QFormLayout;
    auto *name = new QLineEdit;
    name->setObjectName("firstUserName");
    auto *pin = new QLineEdit;
    pin->setEchoMode(QLineEdit::Password);
    pin->setPlaceholderText(TR("nem kötelező"));
    form->addRow(TR("Az első felhasználó neve"), name);
    form->addRow(TR("PIN-kód"), pin);
    v->addLayout(form);
    v->addWidget(note(TR("Hol tárolódik: az állomás adatbázisában, ezért a biztonsági mentésben is benne van. SQL szerverrel minden gépen ugyanaz a munkatér jön elő.")));
    auto *bb = new QDialogButtonBox;
    auto *ok = bb->addButton(TR("Bekapcsolás"), QDialogButtonBox::AcceptRole);
    ok->setEnabled(false);
    bb->addButton(TR("Mégse"), QDialogButtonBox::RejectRole);
    v->addWidget(bb);
    QObject::connect(name, &QLineEdit::textChanged, &dlg, [ok](const QString &t) { ok->setEnabled(!t.trimmed().isEmpty()); });
    QObject::connect(bb, &QDialogButtonBox::accepted, &dlg, [&] {
        if (!pin->text().isEmpty() && pin->text().size() < 4) {
            QMessageBox::warning(&dlg, TR("PIN-kód"), TR("A PIN-kód legalább 4 karakter legyen."));
            return;
        }
        dlg.accept();
    });
    QObject::connect(bb, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);
    if (dlg.exec() != QDialog::Accepted) return false;

    Workspaces &ws = Workspaces::instance();
    main->flushWorkspaceState();
    const QJsonObject now = ws.capture(Workspaces::groups());
    QJsonObject station = now;
    if (own->isChecked()) {
        // Gyári felület, de az állomás közös beállításai (üzemi színek, gyorsbillentyűk) a mostaniak.
        station = ws.capture(ws.index().stationGroups);
        station.insert(QStringLiteral("ui/playlistView"), 0);
    }
    Workspaces::User u;
    u.id = Workspaces::newId();
    u.name = name->text().trimmed();
    u.initials = Workspaces::initialsOf(u.name);
    u.color = Workspaces::palette().first();
    if (!pin->text().isEmpty()) u.pin = secrets::hashPin(pin->text());
    u.start = Workspaces::newId();
    u.spaces = {{u.start, TR("Alap")}};
    QString err;
    if (!ws.save(kStation, station, &err) || !ws.save(u.start, now, &err)
        || !ws.change([&](Workspaces::Index &x) { x.enabled = true; x.users.push_back(u); }, &err)) {
        QMessageBox::warning(parent, dlg.windowTitle(), TR("Nem sikerült: %1").arg(err));
        return false;
    }
    // Ezen a gépen a felület már az övé: nem kell betölteni, csak megjelölni.
    QSettings().setValue(QStringLiteral("workspace/space"), u.start);
    QSettings().setValue(QStringLiteral("workspace/user"), u.id);
    ws.save(u.start, now, &err);
    ws.save(kStation, station, &err);
    ws.setActive(u.id, u.start);
    main->updateUserButton();
    return true;
}

QTableWidget *table(const QStringList &head)
{
    auto *t = new QTableWidget(0, int(head.size()));
    t->setHorizontalHeaderLabels(head);
    t->verticalHeader()->hide();
    t->setSelectionBehavior(QAbstractItemView::SelectRows);
    t->setSelectionMode(QAbstractItemView::SingleSelection);
    t->setEditTriggers(QAbstractItemView::NoEditTriggers);
    t->setShowGrid(false);
    t->horizontalHeader()->setSectionResizeMode(QHeaderView::Stretch);
    return t;
}

} // namespace

void SettingsDialog::addUsersPage(QVBoxLayout *root)
{
    Workspaces *ws = &Workspaces::instance();
    auto *on = new QCheckBox(TR("Felhasználónkénti munkaterek"));
    on->setObjectName("usersOn");
    root->addWidget(on);
    root->addWidget(note(TR("Mindenki a saját felületével dolgozik: a lapok, a panelek, a felületprofil, a színséma, a betűméret, a playlist-nézet és az "
                            "oszlopok váltanak vele. A fejlécben a nevére kattintva lehet váltani; az adást a váltás nem érinti. A hangeszközök, a MIDI, a "
                            "stream és az ablak helye gépenként marad.")));

    auto *body = new QWidget;
    auto *bv = new QVBoxLayout(body);
    bv->setContentsMargins(0, 6, 0, 0);
    bv->setSpacing(10);
    root->addWidget(body);
    auto *startRow = new QHBoxLayout;
    auto *start = new QComboBox;
    start->setObjectName("usersStart");
    start->addItem(TR("a legutóbbi felhasználó"), QStringLiteral("last"));
    start->addItem(TR("kérdezze meg"), QStringLiteral("ask"));
    start->addItem(TR("az állomás munkatere"), QStringLiteral("station"));
    start->setCurrentIndex(std::max(0, start->findData(ws->startMode())));
    startRow->addWidget(new QLabel(TR("Induláskor ezen a gépen")));
    startRow->addWidget(start);
    auto *sn = note(TR("Automata üzemmódban soha nem kérdez."));
    startRow->addWidget(sn, 1);
    bv->addLayout(startRow);
    connect(start, &QComboBox::activated, this, [start, ws] { ws->setStartMode(start->currentData().toString()); });

    auto *cols = new QHBoxLayout;
    cols->setSpacing(14);
    bv->addLayout(cols);
    auto *left = new QVBoxLayout;
    left->addWidget(caption(TR("FELHASZNÁLÓK")));
    auto *list = new QListWidget;
    list->setObjectName("usersList");
    list->setIconSize(QSize(26, 26));
    list->setFixedWidth(230);
    list->setMinimumHeight(230);
    left->addWidget(list, 1);
    auto *lb = new QHBoxLayout;
    auto *add = new QPushButton(TR("Új…"));
    add->setObjectName("userAdd");
    auto *copy = new QPushButton(TR("Másolat…"));
    auto *del = new QPushButton(TR("Törlés"));
    for (QPushButton *b : {add, copy, del}) lb->addWidget(b);
    left->addLayout(lb);
    cols->addLayout(left);

    auto *right = new QWidget;
    auto *rv = new QVBoxLayout(right);
    rv->setContentsMargins(0, 0, 0, 0);
    auto *form = new QFormLayout;
    auto *name = new QLineEdit;
    name->setObjectName("userName");
    form->addRow(TR("Név"), name);
    auto *badgeRow = new QHBoxLayout;
    auto *ini = new QLineEdit;
    ini->setMaxLength(3);
    ini->setFixedWidth(60);
    badgeRow->addWidget(ini);
    QVector<QPushButton *> swatches;
    for (const QString &c : Workspaces::palette()) {
        auto *b = new QPushButton;
        b->setProperty("color", c);
        b->setCheckable(true);
        b->setFixedSize(26, 26);
        b->setAccessibleName(TR("Szín: %1").arg(c));
        b->setStyleSheet(QStringLiteral("QPushButton { background: %1; border: 1px solid %1; border-radius: 4px; padding: 0; } QPushButton:checked { border: 3px solid %2; }").arg(c, theme::text.name()));
        theme::rawCss(b);
        badgeRow->addWidget(b);
        swatches << b;
    }
    badgeRow->addStretch(1);
    form->addRow(TR("Monogram és szín"), badgeRow);
    auto *pinRow = new QHBoxLayout;
    auto *pinState = new QLabel;
    auto *pinSet = new QPushButton;
    auto *pinDel = new QPushButton(TR("PIN törlése"));
    pinRow->addWidget(pinState);
    pinRow->addWidget(pinSet);
    pinRow->addWidget(pinDel);
    pinRow->addStretch(1);
    form->addRow(TR("PIN-kód"), pinRow);
    rv->addLayout(form);
    rv->addWidget(caption(TR("MUNKATEREI")));
    auto *spaces = table({TR("Név"), TR("Kezdő munkatér")});
    spaces->setObjectName("userSpaces");
    spaces->setMinimumHeight(120);
    rv->addWidget(spaces, 1);
    auto *sb = new QHBoxLayout;
    auto *sStart = new QPushButton(TR("Legyen ez a kezdő"));
    auto *sMore = new QPushButton(TR("Műveletek"));
    auto *moreMenu = new QMenu(sMore);
    sMore->setMenu(moreMenu);
    sb->addWidget(sStart);
    sb->addWidget(sMore);
    sb->addStretch(1);
    rv->addLayout(sb);
    rv->addWidget(note(TR("A PIN-kód a munkateret védi a véletlen átírástól. A funkciókat a belépés és a szerepek korlátozzák (lejjebb); bekapcsolt belépésnél a jelszó számít, nem a PIN.")));
    cols->addWidget(right, 1);

    auto *before = new QPushButton(TR("Vissza a gép korábbi felületére…"));
    before->setToolTip(TR("Ennek a gépnek a felülete az első munkatér betöltése előttről"));
    auto *bl = new QHBoxLayout;
    bl->addWidget(before);
    bl->addStretch(1);
    bv->addLayout(bl);
    root->addStretch(1);

    auto current = [list]() { return list->currentItem() ? list->currentItem()->data(Qt::UserRole).toString() : QString(); };
    auto currentSpace = [spaces]() { return spaces->currentRow() >= 0 ? spaces->item(spaces->currentRow(), 0)->data(Qt::UserRole).toString() : QString(); };
    auto fail = [this](const QString &e) { QMessageBox::warning(this, TR("Felhasználók"), e); };
    auto showUser = [=] {
        const Workspaces::Index ix = ws->index();
        const Workspaces::User *u = ix.user(current());
        right->setEnabled(u);
        copy->setEnabled(u);
        del->setEnabled(u);
        const QSignalBlocker b1(name), b2(ini);
        name->setText(u ? u->name : QString());
        ini->setText(u ? u->initials : QString());
        for (QPushButton *b : swatches) b->setChecked(u && b->property("color").toString() == u->color);
        pinState->setText(u && !u->pin.isEmpty() ? TR("beállítva") : TR("nincs"));
        pinSet->setText(u && !u->pin.isEmpty() ? TR("Módosítás…") : TR("Megadás…"));
        pinDel->setVisible(u && !u->pin.isEmpty());
        const QString keep = currentSpace();
        spaces->setRowCount(0);
        if (!u) return;
        for (const Workspaces::Space &s : u->spaces) {
            const int r = spaces->rowCount();
            spaces->insertRow(r);
            auto *a = new QTableWidgetItem(u->id == ws->userId() && s.id == ws->spaceId() ? TR("%1 (most ez látszik)").arg(s.name) : s.name);
            a->setData(Qt::UserRole, s.id);
            spaces->setItem(r, 0, a);
            spaces->setItem(r, 1, new QTableWidgetItem(s.id == u->start ? QStringLiteral("✓") : QString()));
            if (s.id == keep) spaces->selectRow(r);
        }
        if (spaces->currentRow() < 0 && spaces->rowCount()) spaces->selectRow(0);
    };
    auto refill = [=] {
        const Workspaces::Index ix = ws->index();
        const QSignalBlocker b0(on), b1(list);
        on->setChecked(ix.enabled);
        body->setVisible(ix.enabled);
        before->setVisible(ws->hasLocalBackup());
        const QString keep = current().isEmpty() ? ws->userId() : current();
        list->clear();
        for (const Workspaces::User &u : ix.users) {
            auto *it = new QListWidgetItem(QIcon(userBadge(u.initials, QColor(u.color), 26)), u.pin.isEmpty() ? u.name : TR("%1 (PIN)").arg(u.name), list);
            it->setData(Qt::UserRole, u.id);
            if (u.id == keep) list->setCurrentItem(it);
        }
        if (!list->currentItem() && list->count()) list->setCurrentRow(0);
        showUser();
    };
    addAccessSection(bv, current);
    connect(ws, &Workspaces::changed, this, refill);
    connect(list, &QListWidget::currentRowChanged, this, showUser);
    connect(list, &QListWidget::currentRowChanged, this, &SettingsDialog::accessUserChanged);
    ws->index(true);
    refill();

    connect(on, &QCheckBox::toggled, this, [=, this](bool v) {
        QString err;
        const Workspaces::Index ix = ws->index(true);
        if (!v && Access::instance().config().login) {
            fail(TR("Előbb kapcsold ki lejjebb a belépést."));
        } else if (!v) {
            if (QMessageBox::question(this, TR("Felhasználónkénti munkaterek"),
                                      TR("A kikapcsolás az állomás minden gépére érvényes. A mostani felület marad, a felhasználók és munkatereik megmaradnak. Kikapcsoljam?")) == QMessageBox::Yes
                && !ws->change([](Workspaces::Index &x) { x.enabled = false; }, &err)) fail(err);
        } else if (ix.users.isEmpty()) {
            firstEnable(main_, this);
        } else if (!ws->change([](Workspaces::Index &x) { x.enabled = true; }, &err)) {
            fail(err);
        }
        refill();
        main_->updateUserButton();
    });

    // Módosítás a felhasználón (PIN-nel védettnél a kódja kell).
    auto edit = [=, this](const std::function<void(Workspaces::User &)> &fn) {
        const Workspaces::Index ix = ws->index(true);
        const Workspaces::User *u = ix.user(current());
        QString err;
        const QString id = u ? u->id : QString();
        if (u && unlock(this, *u) && !ws->change([&](Workspaces::Index &x) { if (auto *me = x.user(id)) fn(*me); }, &err)) fail(err);
        refill();
    };
    connect(name, &QLineEdit::editingFinished, this, [=] {
        const QString t = name->text().trimmed();
        const Workspaces::Index ix = ws->index();
        const Workspaces::User *u = ix.user(current());
        if (!u || u->name == t) return;
        if (t.isEmpty()) return showUser();
        edit([t](Workspaces::User &x) {
            if (x.initials == Workspaces::initialsOf(x.name)) x.initials = Workspaces::initialsOf(t);
            x.name = t;
        });
    });
    connect(ini, &QLineEdit::editingFinished, this, [=] {
        const QString t = ini->text().trimmed().toUpper();
        const Workspaces::Index ix = ws->index();
        const Workspaces::User *u = ix.user(current());
        if (!u || u->initials == t) return;
        if (t.isEmpty()) return showUser();
        edit([t](Workspaces::User &x) { x.initials = t; });
    });
    for (QPushButton *b : swatches)
        connect(b, &QPushButton::clicked, this, [=] { edit([c = b->property("color").toString()](Workspaces::User &x) { x.color = c; }); });
    connect(pinSet, &QPushButton::clicked, this, [=, this] {
        const Workspaces::Index ix = ws->index(true);
        const Workspaces::User *u = ix.user(current());
        QString hash, err;
        if (!u || !unlock(this, *u) || !askNewPin(this, &hash)) return;
        if (!ws->change([&](Workspaces::Index &x) { if (auto *me = x.user(u->id)) me->pin = hash; }, &err)) fail(err);
    });
    connect(pinDel, &QPushButton::clicked, this, [=] { edit([](Workspaces::User &x) { x.pin.clear(); }); });

    // Új felhasználó: az állomás munkateréből; másolat: a kijelölt felhasználó munkatereivel.
    auto create = [=, this](const QString &fromId) {
        const Workspaces::Index ix = ws->index(true);
        const Workspaces::User *from = ix.user(fromId);
        bool ok = false;
        const QString n = QInputDialog::getText(this, from ? TR("Másolat készítése: %1").arg(from->name) : TR("Új felhasználó"), TR("Név"), QLineEdit::Normal, QString(), &ok).trimmed();
        if (!ok || n.isEmpty()) return;
        for (const Workspaces::User &x : ix.users)
            if (!x.name.compare(n, Qt::CaseInsensitive)) return fail(TR("Már van ilyen nevű felhasználó."));
        Workspaces::User u;
        u.id = Workspaces::newId();
        u.name = n;
        u.initials = Workspaces::initialsOf(n);
        u.color = Workspaces::palette().at(int(ix.users.size()) % int(Workspaces::palette().size()));
        QString err;
        const QVector<Workspaces::Space> src = from ? from->spaces : QVector<Workspaces::Space>{{kStation, TR("Alap")}};
        for (const Workspaces::Space &s : src) {
            const QJsonObject v = ws->load(s.id, &ok, &err).value("values").toObject();
            const QString id = Workspaces::newId();
            if (!ok || !ws->save(id, v, &err)) return fail(err);
            u.spaces.push_back({id, s.name});
            if (u.start.isEmpty() || (from && s.id == from->start)) u.start = id;
        }
        if (!ws->change([&](Workspaces::Index &x) { x.users.push_back(u); }, &err)) return fail(err);
        for (int i = 0; i < list->count(); ++i)
            if (list->item(i)->data(Qt::UserRole).toString() == u.id) list->setCurrentRow(i);
    };
    connect(add, &QPushButton::clicked, this, [=] { create({}); });
    connect(copy, &QPushButton::clicked, this, [=] { create(current()); });
    connect(del, &QPushButton::clicked, this, [=, this] {
        const Workspaces::Index ix = ws->index(true);
        const Workspaces::User *u = ix.user(current());
        if (!u) return;
        if (u->id == ws->userId()) return fail(TR("%1 munkatere van most betöltve. Előbb válts másik felhasználóra vagy az állomás munkaterére.").arg(u->name));
        Access &ac = Access::instance();
        const Access::Account acc = ac.config().accounts.value(u->id);
        if (ac.config().login && acc.role == QLatin1String("admin") && !acc.pass.isEmpty() && ac.config().admins() < 2) return fail(TR("%1 az utolsó rendszergazda, ezért nem törölhető.").arg(u->name));
        if (!unlock(this, *u)
            || QMessageBox::question(this, TR("Felhasználó törlése"), TR("%1 és a munkaterei (%2) végleg törlődnek. Töröljem?").arg(u->name).arg(u->spaces.size())) != QMessageBox::Yes) return;
        QString err;
        if (!ws->change([id = u->id](Workspaces::Index &x) { x.users.removeIf([&](const Workspaces::User &y) { return y.id == id; }); }, &err)) return fail(err);
        for (const Workspaces::Space &s : u->spaces) ws->removeSpace(s.id);
        if (ac.config().accounts.contains(u->id)) {
            ac.change([id = u->id](Access::Config &c) { c.accounts.remove(id); }, &err);
            Access::log(ac.userName(), TR("törölte ezt a felhasználót: %1").arg(u->name));
        }
    });

    connect(sStart, &QPushButton::clicked, this, [=] { edit([sid = currentSpace()](Workspaces::User &x) { if (x.space(sid)) x.start = sid; }); });
    connect(moreMenu, &QMenu::aboutToShow, this, [=, this] {
        moreMenu->clear();
        const Workspaces::Index ix = ws->index();
        const Workspaces::User *u = ix.user(current());
        const Workspaces::Space *s = u ? u->space(currentSpace()) : nullptr;
        if (u) {
            moreMenu->addAction(TR("A mostani felület mentése új munkatérként…"), this, [=, this, uid = u->id] {
                bool ok = false;
                const QString n = QInputDialog::getText(this, TR("Új munkatér"), TR("A munkatér neve"), QLineEdit::Normal, QString(), &ok).trimmed();
                if (!ok || n.isEmpty()) return;
                main_->flushWorkspaceState();
                const QString id = Workspaces::newId();
                QString err;
                const Workspaces::Index now = ws->index(true);
                const Workspaces::User *me = now.user(uid);
                if (!me || !unlock(this, *me)) return;
                if (!ws->save(id, ws->capture(Workspaces::groups()), &err)
                    || !ws->change([&](Workspaces::Index &x) { if (auto *y = x.user(uid)) { y->spaces.push_back({id, n}); if (y->start.isEmpty()) y->start = id; } }, &err)) fail(err);
            });
            moreMenu->addAction(TR("Importálás fájlból…"), this, [=, this, uid = u->id] {
                const QString path = QFileDialog::getOpenFileName(this, TR("Munkatér importálása"), QString(), TR("Éter munkatér (*.eterws)"));
                if (path.isEmpty()) return;
                QString n, err;
                const QJsonObject v = ws->importFile(path, &n, &err);
                if (v.isEmpty()) return fail(err.isEmpty() ? TR("A fájlban nincs munkatér.") : err);
                const Workspaces::Index now = ws->index(true);
                const Workspaces::User *me = now.user(uid);
                if (!me || !unlock(this, *me)) return;
                const QString id = Workspaces::newId();
                if (!ws->save(id, v, &err)
                    || !ws->change([&](Workspaces::Index &x) { if (auto *y = x.user(uid)) { y->spaces.push_back({id, n.isEmpty() ? TR("Importált") : n}); if (y->start.isEmpty()) y->start = id; } }, &err)) fail(err);
            });
        }
        if (!s) return;
        moreMenu->addSeparator();
        moreMenu->addAction(TR("Átnevezés…"), this, [=, this, sid = s->id, old = s->name] {
            bool ok = false;
            const QString n = QInputDialog::getText(this, TR("Munkatér átnevezése"), TR("A munkatér neve"), QLineEdit::Normal, old, &ok).trimmed();
            if (ok && !n.isEmpty()) edit([=](Workspaces::User &x) { for (Workspaces::Space &y : x.spaces) if (y.id == sid) y.name = n; });
        });
        auto *to = moreMenu->addMenu(TR("Másolás ide"));
        for (const Workspaces::User &x : ix.users)
            to->addAction(x.name, this, [=, uid = x.id, sid = s->id, n = s->name] {
                bool ok = false;
                QString err;
                const QJsonObject v = ws->load(sid, &ok, &err).value("values").toObject();
                const QString id = Workspaces::newId();
                if (!ok || !ws->save(id, v, &err)
                    || !ws->change([&](Workspaces::Index &y) { if (auto *z = y.user(uid)) { z->spaces.push_back({id, TR("%1 (másolat)").arg(n)}); if (z->start.isEmpty()) z->start = id; } }, &err)) fail(err);
            });
        moreMenu->addAction(TR("Exportálás fájlba…"), this, [=, this, sid = s->id, n = s->name] {
            QString file = n;
            for (QChar &c : file)
                if (!c.isLetterOrNumber() && c != QLatin1Char(' ') && c != QLatin1Char('-')) c = QLatin1Char('_');
            const QString path = QFileDialog::getSaveFileName(this, TR("Munkatér exportálása"), file + QStringLiteral(".eterws"), TR("Éter munkatér (*.eterws)"));
            QString err;
            if (!path.isEmpty() && !ws->exportSpace(sid, n, path, &err)) fail(err);
        });
        auto *rm = moreMenu->addAction(TR("Törlés"), this, [=, this, sid = s->id, n = s->name] {
            if (QMessageBox::question(this, TR("Munkatér törlése"), TR("Töröljem ezt a munkateret: %1?").arg(n)) != QMessageBox::Yes) return;
            edit([=](Workspaces::User &x) {
                x.spaces.removeIf([&](const Workspaces::Space &y) { return y.id == sid; });
                if (x.start == sid) x.start = x.spaces.isEmpty() ? QString() : x.spaces.first().id;
            });
            const Workspaces::Index now = ws->index();
            for (const Workspaces::User &x : now.users)
                if (x.space(sid)) return;                    // rossz PIN vagy hiba: megmaradt
            ws->removeSpace(sid);
        });
        rm->setEnabled(u->spaces.size() > 1 && s->id != ws->spaceId());
    });
    connect(before, &QPushButton::clicked, this, [=, this] {
        if (QMessageBox::question(this, TR("A gép korábbi felülete"), TR("Visszajön a gép felülete az első munkatér betöltése előttről, és ezen a gépen nem lesz kiválasztva felhasználó. Mehet?")) != QMessageBox::Yes) return;
        if (ws->restoreLocal()) main_->applyWorkspaceLive();
        refill();
    });
}

void SettingsDialog::addStationSpacePage(QVBoxLayout *root)
{
    Workspaces *ws = &Workspaces::instance();
    root->addWidget(caption(TR("AZ ÁLLOMÁS MUNKATERE")));
    root->addWidget(note(TR("Ebből indul minden új felhasználó, és ez látszik, ha az állomás munkatere van kiválasztva. Soronként megadható, hogy a felhasználó "
                            "eltérhet-e tőle. Az állomás egy adatbázis: SQL szerverrel minden gépen ugyanaz.")));
    auto *off = note(TR("Előbb kapcsold be a felhasználónkénti munkatereket (Felhasználók lap)."));
    root->addWidget(off);
    auto *body = new QWidget;
    auto *v = new QVBoxLayout(body);
    v->setContentsMargins(0, 4, 0, 0);
    v->setSpacing(10);
    root->addWidget(body);
    auto *grid = new QGridLayout;
    grid->setHorizontalSpacing(18);
    grid->setVerticalSpacing(7);
    int r = 0;
    for (const QString &t : {TR("Beállítás"), TR("Ki dönti el"), TR("Mit jelent")}) {
        auto *l = new QLabel(t);
        l->setObjectName("muted");
        grid->addWidget(l, 0, r++);
    }
    struct Row {
        QString group;
        QComboBox *who;
        QLabel *means;
    };
    QVector<Row> rows;
    r = 1;
    for (const QString &g : Workspaces::groups()) {
        auto *who = new QComboBox;
        who->setObjectName(QStringLiteral("station_") + g);
        who->addItem(TR("a felhasználó"));
        who->addItem(TR("az állomás"));
        who->setAccessibleName(TR("%1: ki dönti el").arg(Workspaces::groupName(g)));
        auto *means = note(QString());
        grid->addWidget(new QLabel(Workspaces::groupName(g)), r, 0);
        grid->addWidget(who, r, 1);
        grid->addWidget(means, r, 2);
        rows.push_back({g, who, means});
        ++r;
    }
    for (const QString &t : {TR("Ablak helye, képernyő, nagyítás"), TR("Hangeszközök, MIDI, stream")}) {
        grid->addWidget(new QLabel(t), r, 0);
        grid->addWidget(new QLabel(TR("ez a gép")), r, 1);
        grid->addWidget(note(TR("Gépenként külön, váltáskor nem változik")), r, 2);
        ++r;
    }
    grid->setColumnStretch(2, 1);
    v->addLayout(grid);
    auto *br = new QHBoxLayout;
    auto *make = new QPushButton(TR("A mostani felület legyen az állomásé…"));
    make->setObjectName("stationFromCurrent");
    br->addWidget(make);
    br->addStretch(1);
    v->addLayout(br);
    v->addSpacing(6);
    v->addWidget(caption(TR("GÉPEK")));
    auto *mt = table({TR("Gép"), TR("Most ki használja"), TR("Induláskor")});
    mt->setObjectName("stationMachines");
    mt->setMinimumHeight(110);
    v->addWidget(mt);
    v->addWidget(note(TR("Több gép csak közös SQL szerverrel látszik itt.")));
    root->addStretch(1);

    auto refill = [=] {
        const Workspaces::Index ix = ws->index();
        off->setVisible(!ix.enabled);
        body->setVisible(ix.enabled);
        for (const Row &x : rows) {
            const bool st = ix.stationGroups.contains(x.group);
            x.who->setCurrentIndex(st ? 1 : 0);
            x.means->setText(st ? TR("Mindenkinél ugyanaz, a felhasználó nem térhet el") : TR("Ez a kiindulás, a felhasználó átállíthatja"));
        }
        if (!ix.enabled) return;
        mt->setRowCount(0);
        for (const Workspaces::Machine &m : ws->machines()) {
            const Workspaces::User *u = ix.user(m.user);
            const int k = mt->rowCount();
            mt->insertRow(k);
            mt->setItem(k, 0, new QTableWidgetItem(m.id == sqlsrv::clientId() ? TR("%1 (ez a gép)").arg(m.name) : m.name));
            mt->setItem(k, 1, new QTableWidgetItem(u ? u->name : m.user == kStation ? TR("az állomás munkatere") : TR("senki")));
            mt->setItem(k, 2, new QTableWidgetItem(m.start == QLatin1String("ask") ? TR("kérdezze meg") : m.start == QLatin1String("station") ? TR("az állomás munkatere") : TR("a legutóbbi felhasználó")));
        }
    };
    connect(ws, &Workspaces::changed, this, refill);
    refill();
    for (const Row &x : rows)
        connect(x.who, &QComboBox::activated, this, [=, this](int i) {
            QString err;
            if (i == 1) {
                // Az állomás értéke a mostani felületé legyen, vagy a korábban mentett.
                QMessageBox box(QMessageBox::Question, Workspaces::groupName(x.group), TR("Mi legyen az állomás közös értéke?"), QMessageBox::NoButton, this);
                QPushButton *now = box.addButton(TR("Ami most látszik"), QMessageBox::AcceptRole);
                QPushButton *old = box.addButton(TR("Az állomás mentett értéke"), QMessageBox::ActionRole);
                box.addButton(TR("Mégse"), QMessageBox::RejectRole);
                box.exec();
                if (box.clickedButton() != now && box.clickedButton() != old) return refill();
                if (box.clickedButton() == now) {
                    main_->flushWorkspaceState();
                    if (!ws->mergeStation({x.group}, &err)) {
                        QMessageBox::warning(this, Workspaces::groupName(x.group), err);
                        return refill();
                    }
                }
            }
            const bool ok = ws->change([&](Workspaces::Index &ix) {
                ix.stationGroups.removeAll(x.group);
                if (i == 1) ix.stationGroups << x.group;
            }, &err);
            if (!ok) QMessageBox::warning(this, Workspaces::groupName(x.group), err);
            else if (i == 1 && ws->adopted() && ws->applyGroups(kStation, {x.group}, &err)) main_->applyWorkspaceLive(true);
            refill();
        });
    connect(make, &QPushButton::clicked, this, [=, this] {
        if (QMessageBox::question(this, TR("Az állomás munkatere"), TR("Az állomás munkatere a mostani felület lesz. A felhasználók saját munkaterei nem változnak. Mehet?")) != QMessageBox::Yes) return;
        main_->flushWorkspaceState();
        QString err;
        if (!ws->save(kStation, ws->capture(Workspaces::groups()), &err)) QMessageBox::warning(this, TR("Az állomás munkatere"), err);
        else {
            if (ws->stationActive()) ws->setActive({}, kStation);
            else ws->rebaseGroups(ws->index().stationGroups);
            main_->notify(TR("Az állomás munkatere mentve."));
        }
        refill();
    });
}
