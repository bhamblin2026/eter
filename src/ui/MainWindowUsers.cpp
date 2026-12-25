// Felhasználónkénti munkaterek a főablakban: a fejléc gombja és menüje, a felhasználóváltás, a munkatér betöltése és mentése.
#include "MainWindow.h"

#include "DockPanels.h"
#include "Library.h"
#include "PlayerWidget.h"
#include "Shortcuts.h"
#include "Theme.h"
#include "UiCustom.h"
#include "UserSwitchDialog.h"
#include "Access.h"
#include "AccessDialogs.h"
#include "Widgets.h"
#include "Workspaces.h"
#include "core/ErrorLog.h"
#include "core/Secrets.h"
#include "core/Station.h"
#include "core/StationTime.h"
#include "i18n.h"

#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QDockWidget>
#include <QFontMetrics>
#include <QGridLayout>
#include <QInputDialog>
#include <QLabel>
#include <QLineEdit>
#include <QMenu>
#include <QMessageBox>
#include <QPainter>
#include <QPainterPath>
#include <QPushButton>
#include <QScrollArea>
#include <QSettings>
#include <QStackedWidget>
#include <QTimer>
#include <QToolButton>
#include <QVBoxLayout>

QPixmap userBadge(const QString &initials, const QColor &color, int px, qreal dpr)
{
    QPixmap pm(QSize(px, px) * dpr);
    pm.setDevicePixelRatio(dpr);
    pm.fill(Qt::transparent);
    QPainter p(&pm);
    p.setRenderHint(QPainter::Antialiasing);
    p.setPen(Qt::NoPen);
    p.setBrush(color);
    p.drawEllipse(QRectF(0.5, 0.5, px - 1, px - 1));
    QFont f = QApplication::font();
    f.setPixelSize(std::max(8, px * 2 / 5));
    f.setBold(true);
    p.setFont(f);
    p.setPen(theme::onColor(color));
    p.drawText(QRect(0, 0, px, px), Qt::AlignCenter, initials);
    return pm;
}

QPixmap stationBadge(int px, qreal dpr)
{
    QPixmap pm(QSize(px, px) * dpr);
    pm.setDevicePixelRatio(dpr);
    pm.fill(Qt::transparent);
    QPainter p(&pm);
    p.setRenderHint(QPainter::Antialiasing);
    p.setPen(Qt::NoPen);
    p.setBrush(theme::border);
    p.drawEllipse(QRectF(0.5, 0.5, px - 1, px - 1));
    // Adótorony: szár, talp és két hullám.
    p.scale(px / 24.0, px / 24.0);
    QPen pen(theme::text, 1.6);
    pen.setCapStyle(Qt::RoundCap);
    p.setPen(pen);
    p.setBrush(Qt::NoBrush);
    p.drawLine(QPointF(12, 11), QPointF(12, 18));
    p.drawLine(QPointF(8.5, 18), QPointF(15.5, 18));
    p.drawArc(QRectF(8.5, 7.5, 7, 7), 25 * 16, 130 * 16);
    p.drawArc(QRectF(6, 5, 12, 12), 25 * 16, 130 * 16);
    return pm;
}

// ---------------------------------------------------------------------------------------------- betöltés, mentés

void MainWindow::startWorkspaces()
{
    Workspaces &ws = Workspaces::instance();
    connect(&ws, &Workspaces::changed, this, &MainWindow::updateUserButton);
    auto *sw = new QAction(TR("Felhasználóváltás…"), this);
    bindShortcut(QStringLiteral("user_switch"), sw);
    sw->setShortcutContext(Qt::ApplicationShortcut);
    connect(sw, &QAction::triggered, this, [this] {
        if (Workspaces::instance().enabled()) openUserSwitch();
        else say(TR("A felhasználónkénti munkaterek ki vannak kapcsolva (Beállítások → Felhasználók)."), 6000);
    });
    addAction(sw);
    setupAccess();
    updateUserButton();
    // A panelek mérete az ablak méretével is változik: a felhasználó módosítása az, ami azonos ablakméretnél tér el.
    auto *t = new QTimer(this);
    t->setInterval(2000);
    connect(t, &QTimer::timeout, this, &MainWindow::watchDockGeometry);
    QTimer::singleShot(3000, this, [this, t] {
        wsReady_ = true;
        t->start();
    });
    connect(qApp, &QCoreApplication::aboutToQuit, this, [] { Workspaces::instance().announce(true); });
    if (!ws.enabled()) return;
    ws.announce();
    // Kérdés induláskor: a már futó program mellett, így az adást nem tartja fel. Automata üzemmódban nem kérdez.
    if (!Access::instance().required() && ws.startMode() == QLatin1String("ask") && modeKind() != 2) QTimer::singleShot(600, this, [this] { openUserSwitch(); });
}

void MainWindow::watchDockGeometry()
{
    Workspaces &ws = Workspaces::instance();
    if (!wsReady_ || !docksReady_ || !docking_ || maxDock_ || !ws.enabled() || !ws.adopted()) return;
    const QByteArray now = liveLayoutState();
    // Átméretezés után a panelek több lépésben állnak be: addig a mostani állapot az alap, amíg két egymás utáni nézés
    // ugyanazt nem látja. A már módosított elrendezésnél az átméretezés nem törli a jelzést.
    if (wsDock_.isEmpty() || size() != wsDockSize_) wsSettling_ = true;
    if (wsSettling_) {
        wsSettling_ = now != wsDock_ || size() != wsDockSize_;
        wsDock_ = now;
        wsDockSize_ = size();
        wsKeepModified_ = QSettings().value(QStringLiteral("workspace/dockModified")).toBool();
    } else {
        ws.setDockModified(wsKeepModified_ || now != wsDock_);
    }
    updateUserButton();
}

bool MainWindow::workspaceModified()
{
    flushWorkspaceState();
    watchDockGeometry();
    return Workspaces::instance().modified();
}

void MainWindow::flushWorkspaceState()
{
    if (!docksReady_ || !docking_) return;
    QSettings s;
    s.setValue(QStringLiteral("ui/dock/state"), liveLayoutState());
    s.setValue(QStringLiteral("ui/dock/visible"), liveVisibleDocks());
    s.setValue(QStringLiteral("ui/dock/size"), dockRef_.isEmpty() ? size() : dockRefSize_);
}

void MainWindow::applyWorkspaceLive(bool keepModified)
{
    // A panelek beállításai előbb a memóriába: a lenti lépések közben a program maga is írja őket.
    QSettings s;
    const bool docking = dockingSetting(), locked = s.value(QStringLiteral("ui/dock/locked"), false).toBool();
    const QByteArray state = s.value(QStringLiteral("ui/dock/state")).toByteArray();
    const bool hasVisible = s.contains(QStringLiteral("ui/dock/visible"));
    const QStringList visible = s.value(QStringLiteral("ui/dock/visible")).toStringList();
    const QSize ref = s.value(QStringLiteral("ui/dock/size")).toSize();
    const bool clean = s.contains(QStringLiteral("ui/clean")) ? s.value(QStringLiteral("ui/clean")).toBool() : true;
    const int view = storedPlaylistView();

    theme::reloadSettings();
    emit Shortcuts::instance().changed();
    uic::Manager::instance().reload();
    applyControlSize();
    applyListFonts();
    applyPlaylistFont();
    applyLengthMode();
    setPlaylistView(view);
    reloadColumnWidths();
    if (library_) library_->reloadView();

    if (maxDock_) toggleMaximize(maxDock_);
    const int page = stack_ ? stack_->currentIndex() : 0;
    if (page != 0) showPage(0);
    forgetDockRef();
    if (clean != cleanUi_) setCleanUi(clean, false);
    if (docking != docking_) setDockingEnabled(docking);
    if (docking_) {
        if (state.isEmpty() || !restoreDocks(state, kDockVersion)) applyDefaultLayout();
        else if (hasVisible) applyVisibleDocks(visible);
        savedDockState_ = state;
        if (ref.isValid() && ref != size() && !state.isEmpty()) {
            dockRef_ = state;
            dockRefVisible_ = liveVisibleDocks();
            dockRefSize_ = ref;
        }
    }
    setLayoutLocked(locked);
    applyTabOrder();
    applyTabVisibility();
    if (page != 0) showPage(page);
    fillWindowsMenu();
    updateUserButton();
    // A panelek a következő körökben állnak be: ami ezután változik, az a felhasználó módosítása.
    wsReady_ = false;
    wsDock_.clear();
    wsKeepModified_ = false;
    const QStringList mod = Workspaces::instance().modifiedGroups();
    QTimer::singleShot(1500, this, [this, keepModified, mod] {
        flushWorkspaceState();
        QStringList clean = Workspaces::groups();
        if (keepModified)                                  // csak egy része változott: a felhasználó mentetlen módosítása az marad
            for (const QString &g : mod) clean.removeAll(g);
        if (clean.size() == Workspaces::groups().size()) Workspaces::instance().rebase();
        else Workspaces::instance().rebaseGroups(clean);
        wsReady_ = true;
        watchDockGeometry();
        updateUserButton();
    });
}

// Átmenet közben, vagy ha a szóló elem vége, a mix pontja vagy egy fix pont 6 mp-en belül jön.
bool MainWindow::transitionNear()
{
    int playing = 0;
    for (int i = 0; i < kPlayers; ++i) playing += players_[i]->isPlaying() ? 1 : 0;
    if (!playing) return false;
    if (playing > 1) return true;
    const int onAir = onAirPlayer();
    if (onAir >= 0 && players_[onAir]->playEnd() > 0) {
        qint64 end = players_[onAir]->playEnd();
        if (const int standby = standbyPlayer(); standby >= 0)
            if (const qint64 mix = planFor(onAir, standby).mixOutFrames; mix > 0) end = std::min(end, mix);
        if ((end - players_[onAir]->position()) * 1000 / eter::kRate < 6000) return true;
    }
    const QDateTime now = eter::now();
    for (const Row &r : rows_)
        if (r.live() && r.state != Row::Playing && r.fixedAt.isValid() && r.fixedAt > now && now.msecsTo(r.fixedAt) < 6000) return true;
    return false;
}

bool MainWindow::switchWorkspace(const QString &uid, const QString &sid)
{
    // A felület átépítése 1–2 mp-ig tart, és ennyivel késhetne egy éppen esedékes indítás: ilyenkor megvárja.
    const int token = ++wsSwitchToken_;
    if (transitionNear()) {
        say(TR("A munkatér az átmenet után tölt be."), 6000);
        auto *t = new QTimer(this);
        t->setInterval(250);
        connect(t, &QTimer::timeout, this, [this, t, token, uid, sid, left = 120]() mutable {
            if (token == wsSwitchToken_ && --left > 0 && transitionNear()) return;       // legfeljebb fél percig vár
            t->deleteLater();
            if (token == wsSwitchToken_) loadWorkspace(uid, sid);
        });
        t->start();
        return true;
    }
    return loadWorkspace(uid, sid);
}

bool MainWindow::loadWorkspace(const QString &uid, const QString &sid)
{
    Workspaces &ws = Workspaces::instance();
    flushWorkspaceState();
    QString err;
    if (!ws.activate(uid, sid, &err)) {
        QMessageBox::warning(this, TR("Felhasználóváltás"), TR("A munkatér nem tölthető be, a felület nem változott: %1").arg(err));
        return false;
    }
    applyWorkspaceLive();
    const Workspaces::Index ix = ws.index();
    const Workspaces::User *u = ix.user(uid);
    const Workspaces::Space *sp = u ? u->space(sid) : nullptr;
    const QString text = u ? TR("%1 munkatere betöltve: %2").arg(u->name, sp ? sp->name : QString()) : TR("Az állomás munkatere betöltve.");
    say(text, 6000);
    elog::info(QStringLiteral("Munkaterek"), text);
    return true;
}

bool MainWindow::saveWorkspace(bool asNew)
{
    Workspaces &ws = Workspaces::instance();
    const QString uid = ws.userId();
    const Workspaces::Index ix = ws.index(true);
    const Workspaces::User *u = ix.user(uid);
    if (!u) return false;
    flushWorkspaceState();
    QString sid = ws.spaceId(), err, name;
    if (asNew || !u->space(sid)) {
        bool ok = false;
        name = QInputDialog::getText(this, TR("Mentés új munkatérként"), TR("A munkatér neve"), QLineEdit::Normal, QString(), &ok).trimmed();
        if (!ok || name.isEmpty()) return false;
        for (const Workspaces::Space &s : u->spaces)
            if (!s.name.compare(name, Qt::CaseInsensitive)) {
                QMessageBox::information(this, TR("Mentés új munkatérként"), TR("Már van ilyen nevű munkatered."));
                return false;
            }
        sid = Workspaces::newId();
    } else {
        name = u->space(sid)->name;
    }
    const QJsonObject values = ws.capture(Workspaces::groups());
    if (!ws.save(sid, values, &err)
        || (!u->space(sid) && !ws.change([&](Workspaces::Index &x) {
               if (Workspaces::User *me = x.user(uid)) me->spaces.push_back({sid, name});
           }, &err))) {
        QMessageBox::warning(this, TR("Munkatér mentése"), TR("A munkatér nem mentődött: %1").arg(err));
        return false;
    }
    if (sid != ws.spaceId()) {
        QSettings().setValue(QStringLiteral("workspace/space"), sid);
        ws.save(sid, values, &err);              // a gépen tárolt változatszám is ehhez a munkatérhez tartozzon
    }
    ws.setActive(uid, sid);
    wsDock_.clear();
    wsKeepModified_ = false;
    watchDockGeometry();
    updateUserButton();
    say(TR("Munkatér mentve: %1").arg(name), 5000);
    return true;
}

void MainWindow::checkStationGroups()
{
    Workspaces &ws = Workspaces::instance();
    const Workspaces::Index ix = ws.index();
    if (!ix.enabled || !ws.adopted() || ws.stationActive()) return;
    QStringList changed, names;
    const QStringList mod = ws.modifiedGroups();
    for (const QString &g : ix.stationGroups)
        if (mod.contains(g) && g != QLatin1String("panels")) {
            changed << g;
            names << Workspaces::groupName(g);
        }
    if (changed.isEmpty()) return;
    QMessageBox box(QMessageBox::Question, TR("Az állomás közös beállításai"), TR("Megváltozott: %1").arg(names.join(QStringLiteral(", "))), QMessageBox::NoButton, this);
    box.setInformativeText(TR("Ezek az állomás közös beállításai, minden felhasználónál és gépen ugyanazok. Legyen mindenkinél ez az új?"));
    QPushButton *all = Access::instance().right(Access::System) == Access::Yes ? box.addButton(TR("Legyen mindenkinél ez"), QMessageBox::AcceptRole) : nullptr;
    box.addButton(TR("Vissza az állomáséra"), QMessageBox::RejectRole);
    box.exec();
    QString err;
    bool ok = false;
    if (all && box.clickedButton() == all) {
        ok = ws.mergeStation(changed, &err);
        if (ok) ws.rebaseGroups(changed);
    } else {
        ok = ws.applyGroups(QStringLiteral("station"), changed, &err);
        if (ok) {
            ws.rebaseGroups(changed);
            theme::reloadSettings();
            applyListFonts();
            applyPlaylistFont();
            emit Shortcuts::instance().changed();
            uic::Manager::instance().reload();
            reloadColumnWidths();
            applyTabOrder();
            applyTabVisibility();
        }
    }
    if (!ok) QMessageBox::warning(this, TR("Az állomás közös beállításai"), err);
}

// ---------------------------------------------------------------------------------------------- a fejléc gombja

void MainWindow::updateUserButton()
{
    if (!userBtn_) return;
    Workspaces &ws = Workspaces::instance();
    const Workspaces::Index ix = ws.index();
    if (userBtn_->isHidden() == ix.enabled) userBtn_->setVisible(ix.enabled);
    if (!ix.enabled) return;
    const Workspaces::User *u = ix.user(ws.userId());
    const bool mod = ws.modified();
    const QString name = u ? u->name : ws.stationActive() ? TR("Állomás") : TR("Felhasználó…");
    Access &ac = Access::instance();
    // Belépéssel: a bejelentkezett neve; a munkatér gazdája más is lehet, ha senki nincs bejelentkezve.
    if (ac.required() && ac.userId().isEmpty()) {
        const QString t = TR("Belépés") + QStringLiteral(" ▾"), k = QStringLiteral("login:") + theme::border.name();
        if (userBtn_->property("shown").toString() == k) return;
        userBtn_->setProperty("shown", k);
        userBtn_->setText(t);
        userBtn_->setIcon(QIcon(stationBadge(20)));
        userBtn_->setAccessibleName(TR("Nincs bejelentkezve senki"));
        userBtn_->setToolTip(TR("Nincs bejelentkezve senki: a módosításhoz be kell lépni. Az adás ettől függetlenül megy."));
        fitTabs();
        return;
    }
    const QString text = userBtn_->fontMetrics().elidedText(name, Qt::ElideRight, 130) + (mod && u ? QStringLiteral(" •") : QString()) + QStringLiteral(" ▾");
    const QString key = text + (u ? u->initials + u->color : QString()) + theme::border.name() + ac.userId();
    if (userBtn_->property("shown").toString() == key) return;
    userBtn_->setProperty("shown", key);
    userBtn_->setText(text);
    userBtn_->setIcon(QIcon(u ? userBadge(u->initials, QColor(u->color), 20) : stationBadge(20)));
    userBtn_->setAccessibleName(TR("Felhasználó: %1").arg(name));
    userBtn_->setToolTip(!u ? TR("Felhasználók és munkaterek") : mod ? TR("%1 · a munkatér módosult, és nincs mentve").arg(u->name) : TR("%1 · felhasználó és munkaterei").arg(u->name));
    fitTabs();
}

void MainWindow::fillUserMenu(QMenu *m)
{
    m->clear();
    Workspaces &ws = Workspaces::instance();
    const Workspaces::Index ix = ws.index();
    const Workspaces::User *u = ix.user(ws.userId());
    Access &ac = Access::instance();
    if (ac.required() && ac.userId().isEmpty()) {
        m->addAction(TR("Bejelentkezés…"), this, [this] { openUserSwitch(); });
        return;
    }
    const bool mod = workspaceModified();
    auto confirmDrop = [this] {
        if (!workspaceModified() || Workspaces::instance().stationActive()) return true;
        QMessageBox box(QMessageBox::Question, TR("Nem mentett munkatér"), TR("A munkatér módosult, és nincs mentve."), QMessageBox::NoButton, this);
        QPushButton *save = box.addButton(TR("Mentés és váltás"), QMessageBox::AcceptRole);
        QPushButton *drop = box.addButton(TR("Váltás mentés nélkül"), QMessageBox::DestructiveRole);
        box.addButton(TR("Mégse"), QMessageBox::RejectRole);
        box.exec();
        return box.clickedButton() == drop || (box.clickedButton() == save && saveWorkspace(false));
    };
    if (u) {
        const Access::Config acfg = ac.config();
        const Access::Role *role = ac.required() ? acfg.roleOf(ac.userId()) : nullptr;
        QAction *head = m->addAction(QIcon(userBadge(u->initials, QColor(u->color), 20)), role ? QStringLiteral("%1, %2").arg(u->name, Access::roleName(*role)) : u->name);
        head->setEnabled(false);
        m->addSeparator();
        for (const Workspaces::Space &s : u->spaces) {
            const bool cur = s.id == ws.spaceId();
            QAction *a = m->addAction(cur && mod ? TR("%1 (módosítva)").arg(s.name) : s.name);
            a->setCheckable(true);
            a->setChecked(cur);
            connect(a, &QAction::triggered, this, [this, uid = u->id, sid = s.id, cur, confirmDrop] {
                if (!cur && confirmDrop()) switchWorkspace(uid, sid);
            });
        }
        m->addSeparator();
        QAction *save = m->addAction(TR("Módosítások mentése"), this, [this] { saveWorkspace(false); });
        save->setEnabled(mod);
        m->addAction(TR("Mentés új munkatérként…"), this, [this] { saveWorkspace(true); });
        QAction *back = m->addAction(TR("Vissza a mentett állapotra"), this, [this, uid = u->id] { switchWorkspace(uid, Workspaces::instance().spaceId()); });
        back->setEnabled(mod);
        m->addSeparator();
    } else if (!ws.adopted()) {
        QAction *a = m->addAction(TR("Ezen a gépen még nincs kiválasztva felhasználó"));
        a->setEnabled(false);
        m->addSeparator();
    }
    QAction *st = m->addAction(QIcon(stationBadge(20)), TR("Állomás munkatere"));
    st->setCheckable(true);
    st->setChecked(ws.stationActive());
    connect(st, &QAction::triggered, this, [this, confirmDrop] {
        if ((!Workspaces::instance().stationActive() || workspaceModified()) && confirmDrop()) switchWorkspace({}, {});
    });
    QAction *sw = m->addAction(TR("Felhasználóváltás…"), this, [this] { openUserSwitch(); });
    sw->setShortcut(QKeySequence::fromString(Shortcuts::instance().key(QStringLiteral("user_switch"))));
    sw->setShortcutContext(Qt::WidgetShortcut);        // csak felirat: a művelet a főablaké
    if (ac.required()) {
        m->addSeparator();
        m->addAction(TR("Jelszó módosítása…"), this, [this] { accessdlg::changeOwnPassword(this); });
        m->addAction(TR("Kijelentkezés"), this, [] { Access::instance().logout(QString()); });
        m->addSeparator();
    }
    m->addAction(TR("Felhasználók beállítása…"), this, [this] { openSettingsPage(TR("Felhasználók")); });
}

void MainWindow::openUserSwitch(const QString &uid)
{
    if (userDialog_ && userDialog_->isVisible()) {
        userDialog_->raise();
        userDialog_->activateWindow();
        return;
    }
    auto *d = new UserSwitchDialog(this, uid.isEmpty() ? Workspaces::instance().userId() : uid);
    d->setAttribute(Qt::WA_DeleteOnClose);
    userDialog_ = d;
    d->show();                                         // nem modális: az adás közben kezelhető marad
}

// ---------------------------------------------------------------------------------------------- a váltás ablaka

UserSwitchDialog::UserSwitchDialog(MainWindow *main, const QString &uid) : QDialog(main), main_(main), uid_(uid)
{
    login_ = Access::instance().required();
    setWindowTitle(login_ ? TR("Bejelentkezés") : TR("Felhasználóváltás"));
    setObjectName("userSwitch");
    resize(620, 560);
    auto *v = new QVBoxLayout(this);
    v->setContentsMargins(20, 18, 20, 16);
    v->setSpacing(12);
    auto *lead = new QLabel(TR("Ki dolgozik most ezen a gépen?"));
    lead->setObjectName("title");
    QFont lf = lead->font();
    lf.setBold(true);
    lead->setFont(lf);
    v->addWidget(lead);
    auto *sub = new QLabel(login_ ? TR("Az adás közben is szól. Belépés nélkül a gép Automata módban tovább játszik; csak a módosításhoz kell belépni.") : TR("A felület átvált az ő munkaterére. Az adás, a lejátszók és a playlist közben változatlanul megy tovább."));
    sub->setObjectName("small");
    sub->setWordWrap(true);
    v->addWidget(sub);
    if (const auto stations = station::list(); login_ && stations.size() > 1) {
        auto *h = new QHBoxLayout;
        auto *box = new QComboBox;
        for (const station::Entry &e : stations) box->addItem(e.name, e.id);
        box->setCurrentIndex(std::max(0, box->findData(station::current())));
        h->addWidget(new QLabel(TR("Állomás")));
        h->addWidget(box);
        h->addStretch(1);
        v->addLayout(h);
        connect(box, &QComboBox::activated, this, [this, box] {
            const QString id = box->currentData().toString();
            if (id != station::current() && !main_->switchStation(id)) box->setCurrentIndex(std::max(0, box->findData(station::current())));
        });
    }

    Workspaces &ws = Workspaces::instance();
    const Workspaces::Index ix = ws.index(true);
    const Access::Config acfg = Access::instance().config();
    const QString now = login_ ? Access::instance().userId() : ws.userId();
    auto *box = new QWidget;
    auto *grid = new QGridLayout(box);
    grid->setContentsMargins(0, 0, 0, 0);
    grid->setSpacing(8);
    auto tile = [&](const QString &id, const QPixmap &icon, const QString &text) {
        auto *b = new QPushButton(QIcon(icon), text);
        b->setProperty("uid", id);
        b->setCheckable(true);
        b->setAutoExclusive(true);
        b->setAutoDefault(false);
        b->setIconSize(QSize(34, 34));
        b->setMinimumHeight(54);
        b->setStyleSheet(QStringLiteral("QPushButton { text-align: left; padding: 6px 12px; } QPushButton:checked { border: 2px solid #f5a524; background: #30353e; color: #e8eaed; }"));
        connect(b, &QPushButton::clicked, this, [this, id] { select(id); });
        tiles_ << b;
        return b;
    };
    int n = 0;
    for (const Workspaces::User &u : ix.users) {
        const Workspaces::Space *s = u.space(u.start);
        QString second = s ? s->name : QString();
        if (login_)
            if (const Access::Role *r = acfg.roleOf(u.id)) second = Access::roleName(*r);
        if (u.id == now) second += QStringLiteral(" · ") + TR("most aktív");
        if (!login_ && !u.pin.isEmpty()) second += QStringLiteral(" · ") + TR("PIN-kóddal");
        grid->addWidget(tile(u.id, userBadge(u.initials, QColor(u.color), 34), QString(u.name).replace(QLatin1Char('&'), QStringLiteral("&&")) + QLatin1Char('\n') + second.replace(QLatin1Char('&'), QStringLiteral("&&"))), n / 2, n % 2);
        ++n;
    }
    grid->setColumnStretch(0, 1);
    grid->setColumnStretch(1, 1);
    if (!login_) grid->addWidget(tile(QString(), stationBadge(34), TR("Állomás munkatere") + QLatin1Char('\n') + TR("Felhasználó nélkül, az állomás közös felületével")), (n + 1) / 2, 0, 1, 2);
    grid->setRowStretch((n + 1) / 2 + 1, 1);
    auto *scroll = new QScrollArea;
    scroll->setWidgetResizable(true);
    scroll->setFrameShape(QFrame::NoFrame);
    scroll->setWidget(box);
    scroll->viewport()->setAutoFillBackground(false);
    box->setAutoFillBackground(false);
    scroll->setStyleSheet(QStringLiteral("QScrollArea, QScrollArea > QWidget > QWidget { background: transparent; }"));
    v->addWidget(scroll, 1);

    who_ = new QLabel;
    QFont wf = who_->font();
    wf.setBold(true);
    who_->setFont(wf);
    v->addWidget(who_);
    auto row = [&](const QString &label, QWidget *field) {
        auto *w = new QWidget;
        auto *h = new QHBoxLayout(w);
        h->setContentsMargins(0, 0, 0, 0);
        auto *l = new QLabel(label);
        l->setMinimumWidth(100);
        l->setBuddy(field);
        h->addWidget(l);
        h->addWidget(field);
        h->addStretch(1);
        v->addWidget(w);
        return w;
    };
    pin_ = new QLineEdit;
    pin_->setObjectName("userPin");
    pin_->setEchoMode(QLineEdit::Password);
    pin_->setMaxLength(login_ ? 128 : 32);
    pin_->setFixedWidth(login_ ? 240 : 150);
    pinRow_ = row(login_ ? TR("Jelszó") : TR("PIN-kód"), pin_);
    space_ = new QComboBox;
    space_->setMinimumWidth(240);
    spaceRow_ = row(TR("Munkatér"), space_);
    if (login_) {
        stay_ = new QCheckBox(TR("Maradjak bejelentkezve ezen a gépen"));
        stay_->setObjectName("userStay");
        v->addWidget(stay_);
    }
    error_ = new QLabel;
    error_->setStyleSheet(QStringLiteral("color: #ff8f85;"));
    error_->setWordWrap(true);
    error_->hide();
    v->addWidget(error_);
    dirty_ = new QLabel;
    dirty_->setWordWrap(true);
    dirty_->hide();
    v->addWidget(dirty_);
    auto *bottom = new QHBoxLayout;
    auto *cancel = new QPushButton(login_ ? TR("Csak nézem") : TR("Mégse"));
    cancel->setAutoDefault(false);
    go_ = new QPushButton(login_ ? TR("Belépés") : TR("Váltás"));
    go_->setProperty("accent", true);
    go_->setDefault(true);
    saveGo_ = new QPushButton(login_ ? TR("Mentés és belépés") : TR("Mentés és váltás"));
    saveGo_->setProperty("accent", true);
    saveGo_->hide();
    bottom->addStretch(1);
    bottom->addWidget(cancel);
    bottom->addWidget(go_);
    bottom->addWidget(saveGo_);
    v->addLayout(bottom);
    connect(cancel, &QPushButton::clicked, this, &QDialog::reject);
    connect(go_, &QPushButton::clicked, this, [this] { go(false); });
    connect(saveGo_, &QPushButton::clicked, this, [this] { go(true); });

    const Workspaces::User *cur = ix.user(ws.userId());
    if (cur && main_->workspaceModified()) {
        dirty_->setText(TR("%1 munkatere módosult, és nincs mentve.").arg(cur->name));
        dirty_->show();
        go_->setText(login_ ? TR("Belépés mentés nélkül") : TR("Váltás mentés nélkül"));
        go_->setProperty("accent", false);
        go_->setDefault(false);
        saveGo_->show();
        saveGo_->setDefault(true);
    }
    select(ix.user(uid_) ? uid_ : ix.users.isEmpty() ? QString() : ix.users.first().id);
}

void UserSwitchDialog::select(const QString &uid)
{
    uid_ = uid;
    for (QPushButton *b : std::as_const(tiles_)) b->setChecked(b->property("uid").toString() == uid);
    Workspaces &ws = Workspaces::instance();
    const Workspaces::Index ix = ws.index();
    const Workspaces::User *u = ix.user(uid);
    who_->setText(u ? u->name : TR("Állomás munkatere"));
    pinRow_->setVisible(login_ ? u && u->id != Access::instance().userId() : u && !u->pin.isEmpty() && u->id != ws.userId());
    if (login_ && dirty_ && saveGo_) {                 // a saját munkaterét nem kell lecserélni: nincs mit menteni
        const bool other = main_->workspaceModified() && ix.user(ws.userId()) && uid != ws.userId();
        dirty_->setVisible(other);
        saveGo_->setVisible(other);
        go_->setText(other ? TR("Belépés mentés nélkül") : TR("Belépés"));
        (other ? saveGo_ : go_)->setDefault(true);
    }
    spaceRow_->setVisible(u && u->spaces.size() > 1);
    space_->clear();
    if (u) {
        for (const Workspaces::Space &s : u->spaces) space_->addItem(s.name, s.id);
        space_->setCurrentIndex(std::max(0, space_->findData(u->id == ws.userId() ? ws.spaceId() : u->start)));
    }
    error_->hide();
    pin_->clear();
    if (pinRow_->isVisibleTo(this)) pin_->setFocus();
}

void UserSwitchDialog::go(bool save)
{
    Workspaces &ws = Workspaces::instance();
    const Workspaces::Index ix = ws.index();
    const Workspaces::User *u = ix.user(uid_);
    auto fail = [this](const QString &t) {
        error_->setText(t);
        error_->show();
    };
    if (login_) {
        QString err;
        Access &ac = Access::instance();
        if (!u) return fail(TR("Válassz felhasználót."));
        if (u->id != ac.userId() && !ac.verify(u->id, pin_->text(), &err)) {
            pin_->selectAll();
            pin_->setFocus();
            return fail(err);
        }
        if (save && !main_->saveWorkspace(false)) return;
        const QString id = u->id, sid = space_->currentData().toString();
        const bool same = u->spaces.isEmpty() || (id == ws.userId() && sid == ws.spaceId());
        ac.login(id, stay_ && stay_->isChecked());
        accept();
        if (!same) main_->switchWorkspace(id, sid);
        return;
    }
    if (u && !u->pin.isEmpty() && u->id != ws.userId() && !secrets::checkPin(pin_->text(), u->pin)) {
        elog::warning(QStringLiteral("Munkaterek"), TR("Hibás PIN-kód: %1").arg(u->name));
        pin_->selectAll();
        pin_->setFocus();
        return fail(TR("Hibás PIN-kód."));
    }
    if (u && u->spaces.isEmpty()) return fail(TR("Ennek a felhasználónak nincs munkatere (Beállítások → Felhasználók)."));
    if (save && !main_->saveWorkspace(false)) return;
    const QString sid = u ? space_->currentData().toString() : QString();
    if (main_->switchWorkspace(uid_, sid)) accept();
}
