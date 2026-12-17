// A főablak dokkolható panelei: létrehozás, alaphelyzet, teljes méret, zárolás, mentett elrendezések, Ablakok menü.
#include "MainWindow.h"

#include "CartwallPanel.h"
#include "DockPanels.h"
#include "Library.h"
#include "PlayerStrip.h"
#include "PlayerWidget.h"
#include "InfoWindow.h"
#include "NotesPanel.h"
#include "i18n.h"

#include <QAction>
#include <QApplication>
#include <QSessionManager>
#include <QTimer>
#include <QDockWidget>
#include <QInputDialog>
#include <QLineEdit>
#include <sodium.h>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMenu>
#include <QCursor>
#include <QMenuBar>
#include <QMessageBox>
#include <QSettings>
#include <QDateTime>
#include <QLocale>
#include <QDialog>
#include <QPlainTextEdit>
#include <QStackedWidget>
#include <QTimer>
#include <QToolButton>
#include <QPainter>
#include <QPainterPath>
#include <QShortcut>
#include <QMap>
#include <memory>
#include <QPushButton>
#include "ChannelMixer.h"
#include <QToolBar>
#include <QLabel>
#include <QBoxLayout>
#include <QGridLayout>
#include "Theme.h"

static constexpr int kDockVersion = 1;

static QString operatorId(const QString &name)
{
    return QString::fromLatin1(name.toCaseFolded().toUtf8().toHex());
}

static bool operatorAdmin(const QString &name)
{
    return !name.isEmpty() && QSettings().value(QStringLiteral("wmrn/roles/") + operatorId(name)).toString() == QStringLiteral("admin");
}

static void operatorAudit(const QString &name, const QString &event)
{
    QSettings s;
    QStringList entries = s.value(QStringLiteral("wmrn/audit")).toStringList();
    entries.append(QDateTime::currentDateTimeUtc().toString(Qt::ISODate) + QStringLiteral(" | ") + name + QStringLiteral(" | ") + event);
    while (entries.size() > 1000) entries.removeFirst();
    s.setValue(QStringLiteral("wmrn/audit"), entries);
}

// Az Elrendezés gomb ikonja: négy panel (zárolva: lakat, borostyánszínnel).
static QIcon layoutIcon(bool locked)
{
    QPixmap pm(QSize(16, 16) * 2);
    pm.setDevicePixelRatio(2);
    pm.fill(Qt::transparent);
    QPainter p(&pm);
    p.setRenderHint(QPainter::Antialiasing);
    p.setPen(QPen(locked ? theme::amber : theme::c("#c9ced6"), 1.4));
    if (locked) {
        p.drawRoundedRect(QRectF(3, 7.5, 10, 6.5), 1.2, 1.2);
        p.drawArc(QRectF(5, 2.5, 6, 8), 0, 180 * 16);
    } else {
        p.drawRoundedRect(QRectF(2.5, 2.5, 5, 5), 1, 1);
        p.drawRoundedRect(QRectF(8.5, 2.5, 5, 5), 1, 1);
        p.drawRoundedRect(QRectF(2.5, 8.5, 11, 5), 1, 1);
    }
    return QIcon(pm);
}

void MainWindow::applyDockCorners()
{
    setCorner(Qt::TopRightCorner, Qt::RightDockWidgetArea);
    setCorner(Qt::BottomRightCorner, Qt::RightDockWidgetArea);
    setCorner(Qt::TopLeftCorner, Qt::LeftDockWidgetArea);
    setCorner(Qt::BottomLeftCorner, Qt::LeftDockWidgetArea);
}

// A mentett elrendezés visszatöltése. A mentett állapot a sarkok régi beosztását is visszahozná, ezért utána újra
// az oldalaké a sarok (a régebbi verziók elrendezéseinél is).
bool MainWindow::restoreDocks(const QByteArray &state, int version)
{
    const bool ok = restoreState(state, version);
    applyDockCorners();
    return ok;
}

void MainWindow::setupDocks()
{
    setDockNestingEnabled(true);
    setDockOptions(QMainWindow::AnimatedDocks | QMainWindow::AllowNestedDocks | QMainWindow::AllowTabbedDocks);
    setTabPosition(Qt::AllDockWidgetAreas, QTabWidget::North);
    // A jobb és a bal oldali dokkterület a teljes magasságot kapja (a sarkok az oldalaké): így egy panel – például a
    // playlist – az ablak szélére húzva fentről lefelé végig kitölti az oldalt. Az alap elrendezés nem használja.
    applyDockCorners();
    struct Def {
        const char *key;
        QString title;
        QWidget *content;
    };
    const Def defs[] = {
        {"player", TR("Lejátszó"), playerStack_},
        {"strip", TR("A, B, C lejátszó"), strip_},
        {"control", TR("Adásvezérlés"), ctlPanel_},
        {"clock", TR("Óra"), clockPanel_},
        {"mixer", TR("Keverő"), mixerPanel_},
        {"playlist", TR("Playlist"), playlistPanel_},
        {"library", TR("Hangtár"), library_},
        {"cart", TR("Cartwall"), cartPanel_},
        {"requests", TR("Számkérések"), nullptr},
        {"info", TR("Infó"), infoWindow()},
        {"notes", TR("Jegyzetek"), new NotesPanel(db_)},
    };
    for (const Def &d : defs) {
        QWidget *content = d.content;
        if (!content) {
            // A számkérések panel tartalma (korábban külön ablak volt).
            openRequestsDialog();
            content = requestsDlg_;
        }
        QDockWidget *dock = makeDock(QString::fromLatin1(d.key), d.title, content, this);
        docks_.insert(QString::fromLatin1(d.key), dock);
        dockOrder_ << QString::fromLatin1(d.key);
        if (DockTitleBar *t = dockTitle(dock)) connect(t, &DockTitleBar::maximizeRequested, this, [this, dock] { toggleMaximize(dock); });
    }
    // Az Infó panel állapota a hangtár Infó gombján és az Eszközök menüben.
    connect(docks_["info"], &QDockWidget::visibilityChanged, this, [this](bool) {
        const bool on = !docks_["info"]->isHidden();
        if (library_) library_->setInfoOpen(on);
        if (infoAction_) infoAction_->setChecked(on);
    });
    // Letisztult nézetben a kapcsolók az Adásvezérléssel együtt mozognak (ha az nem látszik, a fejlécbe kerülnek).
    connect(docks_["control"], &QDockWidget::visibilityChanged, this, [this](bool) {
        QTimer::singleShot(0, this, [this] { placeSwitches(); });
    });
    // Az A/B/C sáv megjelenése a régi kapcsolóval (Beállítások → Megjelenés) is egyezzen.
    connect(docks_["strip"], &QDockWidget::visibilityChanged, this, [this](bool) {
        if (!docksReady_) return;
        const bool on = !docks_["strip"]->isHidden();
        if (on != playerStripVisible()) QSettings().setValue(QStringLiteral("ui/playerStrip"), on);
    });

    docking_ = dockingSetting();
    applyDefaultLayout();
    const QByteArray saved = QSettings().value(QStringLiteral("ui/dock/state")).toByteArray();
    if (docking_ && !saved.isEmpty()) {
        if (!restoreDocks(saved, kDockVersion)) applyDefaultLayout();
        else if (QSettings().contains(QStringLiteral("ui/dock/visible")))
            applyVisibleDocks(QSettings().value(QStringLiteral("ui/dock/visible")).toStringList());
    }
    setLayoutLocked(QSettings().value(QStringLiteral("ui/dock/locked"), false).toBool());
    docksReady_ = true;
    savedDockState_ = saved;
    fillWindowsMenu();
    // Az elrendezés mentése nem csak szabályos kilépéskor: ha a gépet leállítják, vagy a program nem a bezárással
    // áll le, az addigi elrendezés is megmarad. Félpercenként, ha változott (a panelek közötti elválasztó
    // húzásáról nincs jelzés), és a rendszer leállásakor.
    auto *t = new QTimer(this);
    t->setInterval(30000);
    connect(t, &QTimer::timeout, this, &MainWindow::saveDockLayout);
    t->start();
    connect(qApp, &QGuiApplication::commitDataRequest, this, [this](QSessionManager &) { saveDockLayout(); });
    connect(qApp, &QCoreApplication::aboutToQuit, this, &MainWindow::saveDockLayout);
}

void MainWindow::saveDockLayout()
{
    if (!docksReady_ || !docking_ || !layoutReapplied_) return;
    const QByteArray state = liveLayoutState();
    if (state == savedDockState_) return;
    savedDockState_ = state;
    QSettings s;
    s.setValue(QStringLiteral("ui/dock/state"), state);
    s.setValue(QStringLiteral("ui/dock/visible"), liveVisibleDocks());
}

// Az első megjelenéskor a mentett elrendezés még egyszer: a konstruktorban a panelek méretét az ablak akkori (nem
// végleges, például még nem teljes képernyős) méretéhez igazította, és az ablak felnagyításakor arányosan elcsúsztak.
void MainWindow::showEvent(QShowEvent *e)
{
    QMainWindow::showEvent(e);
    if (layoutReapplied_) return;
    QTimer::singleShot(0, this, [this] {
        if (layoutReapplied_) return;
        layoutReapplied_ = true;
        if (!docksReady_ || !docking_ || savedDockState_.isEmpty() || maxDock_) return;
        const QStringList visible = QSettings().value(QStringLiteral("ui/dock/visible")).toStringList();
        if (restoreDocks(savedDockState_, kDockVersion) && !visible.isEmpty()) applyVisibleDocks(visible);
    });
}

// Az alaphelyzet: a megszokott főablak. Fölül a lejátszó (alatta az A/B/C sáv), az adásvezérlés, az óra és a keverő;
// alatta a playlist és mellette a hangtár, fülként a cartwall és a számkérések.
void MainWindow::applyDefaultLayout()
{
    for (QDockWidget *d : std::as_const(docks_)) {
        d->setFloating(false);
        removeDockWidget(d);
    }
    QDockWidget *player = docks_["player"], *strip = docks_["strip"], *ctl = docks_["control"], *clock = docks_["clock"],
                *mixer = docks_["mixer"], *pl = docks_["playlist"], *lib = docks_["library"], *cart = docks_["cart"],
                *req = docks_["requests"], *info = docks_["info"], *notes = docks_["notes"];
    addDockWidget(Qt::TopDockWidgetArea, player);
    splitDockWidget(player, ctl, Qt::Horizontal);
    splitDockWidget(ctl, clock, Qt::Horizontal);
    splitDockWidget(player, strip, Qt::Vertical);
    splitDockWidget(clock, mixer, Qt::Vertical);
    addDockWidget(Qt::BottomDockWidgetArea, pl);
    splitDockWidget(pl, lib, Qt::Horizontal);
    tabifyDockWidget(lib, cart);
    tabifyDockWidget(cart, req);
    tabifyDockWidget(req, info);
    tabifyDockWidget(info, notes);
    for (QDockWidget *d : std::as_const(docks_)) d->show();
    info->hide();          // az Infó és a Jegyzetek az Ablakok menüből (vagy Ctrl+I) kapcsolható be, fülként a hangtár mellett
    notes->hide();
    strip->setVisible(playerStripVisible());
    req->hide();
    if (requestsBtn_ && requestsBtn_->isVisible()) req->show();
    lib->raise();
    // A méretek a megszokott főablakéi: a felső sor alacsony, a playlist és a hangtár kapja a helyet. (Az ablak
    // megjelenése után is, mert addig a panelek még nem tudják a végleges méretüket.)
    auto sizes = [this, player, strip, ctl, clock, mixer, pl, lib] {
        resizeDocks({player, ctl, clock}, {1000, 230, 300}, Qt::Horizontal);
        resizeDocks({clock, mixer}, {80, 170}, Qt::Vertical);
        resizeDocks({pl, lib}, {740, 680}, Qt::Horizontal);
        resizeDocks({player, strip, pl}, {200, 60, 800}, Qt::Vertical);
    };
    sizes();
    QTimer::singleShot(0, this, sizes);
    maxDock_ = nullptr;
    maxState_.clear();
}

void MainWindow::resetLayout()
{
    applyDefaultLayout();
    if (stack_ && stack_->currentIndex() != 0) {
        liveHidden_.clear();
        showPage(stack_->currentIndex());
    }
    say(TR("A panelek az alap elrendezésben."), 5000);
}

QStringList MainWindow::liveVisibleDocks()
{
    if (maxDock_) return maxVisible_;
    QStringList out;
    for (const QString &k : std::as_const(dockOrder_))
        if (QDockWidget *d = docks_.value(k); d && (!d->isHidden() || liveHidden_.contains(d))) out << k;
    return out;
}

// A visszatöltött elrendezés után a panelek láthatósága (a restoreState a bezárt paneleket nem hozza vissza).
void MainWindow::applyVisibleDocks(const QStringList &keys)
{
    for (const QString &k : std::as_const(dockOrder_))
        if (QDockWidget *d = docks_.value(k)) d->setVisible(keys.contains(k));
}

QByteArray MainWindow::liveLayoutState()
{
    if (maxDock_ && !maxState_.isEmpty()) return maxState_;
    if (stack_ && stack_->currentIndex() != 0 && !liveState_.isEmpty()) return liveState_;
    return saveState(kDockVersion);
}

// Teljes méret: a többi dokkolt panel elrejtve, újra kattintva vissza az előző elrendezés.
void MainWindow::toggleMaximize(QDockWidget *d)
{
    if (maxDock_) {
        QDockWidget *was = maxDock_;
        maxDock_ = nullptr;
        if (!maxState_.isEmpty()) {
            restoreDocks(maxState_, kDockVersion);
            applyVisibleDocks(maxVisible_);
        }
        maxState_.clear();
        if (DockTitleBar *t = dockTitle(was)) t->setMaximized(false);
        if (was == d) return;
    }
    maxVisible_ = liveVisibleDocks();
    maxState_ = saveState(kDockVersion);
    maxDock_ = d;
    for (QDockWidget *o : std::as_const(docks_))
        if (o != d && !o->isFloating() && o->isVisible()) o->hide();
    if (DockTitleBar *t = dockTitle(d)) t->setMaximized(true);
}

void MainWindow::setLayoutLocked(bool on)
{
    layoutLocked_ = on;
    QSettings().setValue(QStringLiteral("ui/dock/locked"), on);
    applyDockFeatures();
}

// A panelek tulajdonságai a két kapcsoló szerint: fix elrendezésben fejléc nélkül, zárolva mozdíthatatlanul.
void MainWindow::applyDockFeatures()
{
    const bool frozen = layoutLocked_ || !docking_;
    for (QDockWidget *d : std::as_const(docks_)) {
        d->setFeatures(frozen ? QDockWidget::NoDockWidgetFeatures
                              : QDockWidget::DockWidgetMovable | QDockWidget::DockWidgetFloatable | QDockWidget::DockWidgetClosable);
        if (DockTitleBar *t = dockTitle(d)) {
            t->setLocked(frozen);
            // Letisztult nézetben zárolva a panelek címsor nélkül (feloldva visszajön a fogantyú és a gombok).
            t->setFixed(!docking_ || (cleanUi_ && layoutLocked_));
        }
    }
    if (layoutBtn_) {
        layoutBtn_->setIcon(layoutIcon(frozen));
        layoutBtn_->setText(!docking_ ? TR("Fix elrendezés") : layoutLocked_ ? TR("Elrendezés zárolva") : TR("Elrendezés"));
        layoutBtn_->setToolTip(!docking_ ? TR("A panelek fixen, az eredeti elrendezésben (Ablakok menü → Önálló panelek)")
                               : layoutLocked_ ? TR("A panelek zárolva: nem mozdíthatók el, és nem zárhatók be (Ablakok menü → Elrendezés zárolása)")
                                               : TR("Panelek és elrendezések"));
        layoutBtn_->adjustSize();
        layoutBtn_->updateGeometry();   // a menüsor sarka igazodjon a felirathoz
    }
    if (cleanLayoutBtn_) {
        // A letisztult fejléc gombja is mutassa a zárolást (lakat ikon, felirat), mint a klasszikus.
        cleanLayoutBtn_->setIcon(layoutIcon(frozen));
        cleanLayoutBtn_->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
        cleanLayoutBtn_->setText((!docking_ ? TR("Fix elrendezés") : layoutLocked_ ? TR("Elrendezés zárolva") : TR("Elrendezés"))
                                 + QStringLiteral(" ▾"));
        cleanLayoutBtn_->setToolTip(layoutBtn_ ? layoutBtn_->toolTip() : QString());
    }
    if (lockAction_) lockAction_->setEnabled(docking_);
    fillWindowsMenu();
}

bool MainWindow::dockingSetting() { return QSettings().value(QStringLiteral("ui/dock/enabled"), true).toBool(); }

void MainWindow::setDockingEnabled(bool on)
{
    QSettings().setValue(QStringLiteral("ui/dock/enabled"), on);
    if (on == docking_ || !docksReady_) {
        docking_ = on;
        if (docksReady_) applyDockFeatures();
        return;
    }
    if (maxDock_) toggleMaximize(maxDock_);
    const int page = stack_ ? stack_->currentIndex() : 0;
    if (page != 0) showPage(0);
    if (!on) {
        // Kikapcsolás: a saját elrendezés megmarad (bekapcsoláskor visszajön), a panelek az eredeti helyükre.
        QSettings().setValue(QStringLiteral("ui/dock/state"), saveState(kDockVersion));
        QSettings().setValue(QStringLiteral("ui/dock/visible"), liveVisibleDocks());
        docking_ = false;
        applyDefaultLayout();
    } else {
        docking_ = true;
        const QByteArray saved = QSettings().value(QStringLiteral("ui/dock/state")).toByteArray();
        if (!saved.isEmpty() && restoreDocks(saved, kDockVersion)) {
            if (QSettings().contains(QStringLiteral("ui/dock/visible")))
                applyVisibleDocks(QSettings().value(QStringLiteral("ui/dock/visible")).toStringList());
        }
    }
    applyDockFeatures();
    if (page != 0) showPage(page);
    say(on ? TR("Önálló panelek bekapcsolva: a panelek áthelyezhetők, kiemelhetők.")
           : TR("Fix elrendezés: minden panel az eredeti helyén."), 5000);
}

QStringList MainWindow::namedLayouts()
{
    QSettings s;
    s.beginGroup(QStringLiteral("ui/layouts"));
    QStringList names;
    for (const QString &k : s.childKeys()) names << QString::fromUtf8(QByteArray::fromHex(k.toLatin1()));
    s.endGroup();
    names.sort(Qt::CaseInsensitive);
    return names;
}

bool MainWindow::saveNamedLayout(const QString &name)
{
    if (name.trimmed().isEmpty()) return false;
    QJsonObject o;
    o["state"] = QString::fromLatin1(liveLayoutState().toBase64());
    o["geometry"] = QString::fromLatin1(saveGeometry().toBase64());
    o["visible"] = QJsonArray::fromStringList(liveVisibleDocks());
    QSettings().setValue(QStringLiteral("ui/layouts/") + QString::fromLatin1(name.trimmed().toUtf8().toHex()),
                         QJsonDocument(o).toJson(QJsonDocument::Compact));
    fillWindowsMenu();
    return true;
}

bool MainWindow::loadNamedLayout(const QString &name)
{
    const QJsonObject o = QJsonDocument::fromJson(
                              QSettings().value(QStringLiteral("ui/layouts/") + QString::fromLatin1(name.toUtf8().toHex())).toByteArray())
                              .object();
    const QByteArray state = QByteArray::fromBase64(o.value("state").toString().toLatin1());
    if (state.isEmpty()) return false;
    if (maxDock_) toggleMaximize(maxDock_);
    const int page = stack_ ? stack_->currentIndex() : 0;
    if (page != 0) showPage(0);
    const bool ok = restoreDocks(state, kDockVersion);
    if (ok && o.contains("visible")) {
        QStringList keys;
        for (const QJsonValue &v : o.value("visible").toArray()) keys << v.toString();
        applyVisibleDocks(keys);
    }
    if (page != 0) showPage(page);
    if (ok) say(TR("Elrendezés betöltve: %1").arg(name), 5000);
    return ok;
}

void MainWindow::fillLayoutMenu(QMenu *m)
{
    for (const QString &n : namedLayouts()) m->addAction(n, this, [this, n] { loadNamedLayout(n); });
    if (!namedLayouts().isEmpty()) m->addSeparator();
    m->addAction(TR("Elrendezés mentése…"), this, [this] {
        bool ok = false;
        const QString name = QInputDialog::getText(this, TR("Elrendezés mentése"), TR("Név (például: Reggeli műsor)"),
                                                   QLineEdit::Normal, QString(), &ok);
        if (!ok || name.trimmed().isEmpty()) return;
        if (namedLayouts().contains(name.trimmed())
            && QMessageBox::question(this, TR("Elrendezés mentése"), TR("Már van ilyen nevű elrendezés: felülírod?")) != QMessageBox::Yes)
            return;
        if (saveNamedLayout(name)) say(TR("Elrendezés mentve: %1").arg(name.trimmed()), 5000);
    });
    if (!namedLayouts().isEmpty()) {
        QMenu *del = m->addMenu(TR("Elrendezés törlése"));
        for (const QString &n : namedLayouts())
            del->addAction(n, this, [this, n] {
                QSettings().remove(QStringLiteral("ui/layouts/") + QString::fromLatin1(n.toUtf8().toHex()));
                fillWindowsMenu();
            });
    }
    m->addAction(TR("Alaphelyzet (a megszokott főablak)"), this, &MainWindow::resetLayout);
    m->addSeparator();
    if (!lockAction_) {
        // Állandó művelet (a menük újraépülnek, a gyorsbillentyű viszont mindig működjön). Ctrl+L az Adásnaplóé.
        lockAction_ = new QAction(TR("Elrendezés zárolása"), this);
        lockAction_->setCheckable(true);
        bindShortcut(QStringLiteral("layout_lock"), lockAction_);
        lockAction_->setShortcutContext(Qt::ApplicationShortcut);
        connect(lockAction_, &QAction::triggered, this, [this](bool on) { setLayoutLocked(on); });
        addAction(lockAction_);
    }
    lockAction_->setChecked(layoutLocked_);
    m->addAction(lockAction_);
}

void MainWindow::fillWindowsMenu()
{
    if (windowsMenu_) fillPanelsMenu(windowsMenu_);
}

// A panelek listája (pipával, az Infó és a Jegyzetek is), majd az elrendezések. Ugyanez az Ablakok menüben, az Elrendezés
// gomb menüjében és a panelek fejlécén / a fülsoron jobb gombbal.
void MainWindow::fillPanelsMenu(QMenu *m)
{
    m->clear();
    if (!dockingAction_) {
        dockingAction_ = new QAction(TR("Önálló panelek (áthelyezhető, kiemelhető ablakok)"), this);
        dockingAction_->setCheckable(true);
        connect(dockingAction_, &QAction::triggered, this, [this](bool on) { setDockingEnabled(on); });
    }
    dockingAction_->setChecked(docking_);
    if (presenterAction_) {
        m->addAction(presenterAction_);
        m->addSeparator();
    }
    m->addAction(dockingAction_);
    QMenu *workflow = m->addMenu(QStringLiteral("Broadcast workflow"));
    workflow->setEnabled(!presenterMode());
    // Local operator identity; this does not gate emergency playout controls.
    QMenu *operators = workflow->addMenu(QStringLiteral("Operators"));
    const QString currentOperator = property("wmrnOperator").toString();
    operators->addAction(currentOperator.isEmpty() ? QStringLiteral("Not signed in")
        : QStringLiteral("Signed in: %1").arg(currentOperator))->setEnabled(false);
    operators->addAction(QStringLiteral("Sign in / switch operator"), this, [this] {
        if (presenterMode()) return;
        bool ok = false;
        const QString name = QInputDialog::getText(this, QStringLiteral("Operator sign in"),
            QStringLiteral("Username:"), QLineEdit::Normal, QString(), &ok).trimmed();
        if (!ok || name.isEmpty()) return;
        const QString key = QStringLiteral("wmrn/operators/") + QString::fromLatin1(name.toCaseFolded().toUtf8().toHex());
        const QByteArray hash = QSettings().value(key).toByteArray();
        const QByteArray password = QInputDialog::getText(this, QStringLiteral("Operator sign in"),
            QStringLiteral("Password:"), QLineEdit::Password, QString(), &ok).toUtf8();
        if (!ok) return;
        if (sodium_init() < 0 || hash.isEmpty() ||
            crypto_pwhash_str_verify(hash.constData(), password.constData(), password.size()) != 0) {
            QMessageBox::warning(this, QStringLiteral("Operator sign in"), QStringLiteral("Invalid username or password."));
            return;
        }
        setProperty("wmrnOperator", name);
        operatorAudit(name, QStringLiteral("Signed in"));
        say(QStringLiteral("Operator signed in: %1").arg(name), 5000);
    });
    QSettings operatorSettings;
    operatorSettings.beginGroup(QStringLiteral("wmrn/operators"));
    const bool firstOperator = operatorSettings.childKeys().isEmpty();
    QAction *createOperator = operators->addAction(QStringLiteral("Create local operator"));
    createOperator->setEnabled(firstOperator || operatorAdmin(currentOperator));
    connect(createOperator, &QAction::triggered, this, [this] {
        if (presenterMode()) return;
        QSettings settings;
        settings.beginGroup(QStringLiteral("wmrn/operators"));
        const bool first = settings.childKeys().isEmpty();
        if (!first && !operatorAdmin(property("wmrnOperator").toString())) return;
        bool ok = false;
        const QString name = QInputDialog::getText(this, QStringLiteral("Create operator"),
            QStringLiteral("Username (spaces allowed):"), QLineEdit::Normal, QString(), &ok).trimmed();
        if (!ok || name.isEmpty() || name.size() > 128) return;
        const QString key = QString::fromLatin1(name.toCaseFolded().toUtf8().toHex());
        if (settings.contains(key)) {
            QMessageBox::warning(this, QStringLiteral("Create operator"), QStringLiteral("Username already exists."));
            return;
        }
        const QString password = QInputDialog::getText(this, QStringLiteral("Create operator"),
            QStringLiteral("Password (at least 8 characters):"), QLineEdit::Password, QString(), &ok);
        if (!ok) return;
        if (password.size() < 8) {
            QMessageBox::warning(this, QStringLiteral("Create operator"), QStringLiteral("Password must contain at least 8 characters."));
            return;
        }
        const QString confirm = QInputDialog::getText(this, QStringLiteral("Create operator"),
            QStringLiteral("Confirm password:"), QLineEdit::Password, QString(), &ok);
        if (!ok || confirm != password) return;
        const QByteArray bytes = password.toUtf8();
        char hash[crypto_pwhash_STRBYTES];
        if (sodium_init() < 0 || crypto_pwhash_str(hash, bytes.constData(), bytes.size(),
                crypto_pwhash_OPSLIMIT_INTERACTIVE, crypto_pwhash_MEMLIMIT_INTERACTIVE) != 0) {
            QMessageBox::warning(this, QStringLiteral("Create operator"), QStringLiteral("Password hashing failed."));
            return;
        }
        settings.setValue(key, QByteArray(hash));
        QSettings().setValue(QStringLiteral("wmrn/roles/") + key, first ? QStringLiteral("admin") : QStringLiteral("operator"));
        operatorAudit(name, first ? QStringLiteral("Initial administrator created") : QStringLiteral("Operator account created"));
        settings.sync();
        if (settings.status() != QSettings::NoError) {
            QMessageBox::warning(this, QStringLiteral("Create operator"), QStringLiteral("Could not save operator."));
            return;
        }
        say(QStringLiteral("Local operator created. Sign in to use it."), 5000);
    });
    QAction *changePassword = operators->addAction(QStringLiteral("Change my password"));
    changePassword->setEnabled(!currentOperator.isEmpty());
    connect(changePassword, &QAction::triggered, this, [this] {
        const QString name = property("wmrnOperator").toString();
        if (name.isEmpty() || presenterMode()) return;
        const QString key = QStringLiteral("wmrn/operators/") + operatorId(name);
        QSettings settings;
        const QByteArray oldHash = settings.value(key).toByteArray();
        bool ok = false;
        const QByteArray oldPassword = QInputDialog::getText(this, QStringLiteral("Change password"),
            QStringLiteral("Current password:"), QLineEdit::Password, QString(), &ok).toUtf8();
        if (!ok) return;
        if (sodium_init() < 0 || oldHash.isEmpty() ||
            crypto_pwhash_str_verify(oldHash.constData(), oldPassword.constData(), oldPassword.size()) != 0) {
            QMessageBox::warning(this, QStringLiteral("Change password"), QStringLiteral("Incorrect current password."));
            return;
        }
        const QString password = QInputDialog::getText(this, QStringLiteral("Change password"),
            QStringLiteral("New password (at least 8 characters):"), QLineEdit::Password, QString(), &ok);
        if (!ok) return;
        if (password.size() < 8) {
            QMessageBox::warning(this, QStringLiteral("Change password"), QStringLiteral("Password must contain at least 8 characters."));
            return;
        }
        const QString confirmation = QInputDialog::getText(this, QStringLiteral("Change password"),
            QStringLiteral("Confirm new password:"), QLineEdit::Password, QString(), &ok);
        if (!ok || confirmation != password) return;
        const QByteArray bytes = password.toUtf8();
        char hash[crypto_pwhash_STRBYTES];
        if (crypto_pwhash_str(hash, bytes.constData(), bytes.size(),
            crypto_pwhash_OPSLIMIT_INTERACTIVE, crypto_pwhash_MEMLIMIT_INTERACTIVE) != 0) {
            QMessageBox::warning(this, QStringLiteral("Change password"), QStringLiteral("Password hashing failed."));
            return;
        }
        settings.setValue(key, QByteArray(hash));
        settings.sync();
        if (settings.status() != QSettings::NoError) {
            QMessageBox::warning(this, QStringLiteral("Change password"), QStringLiteral("Could not save password."));
            return;
        }
        operatorAudit(name, QStringLiteral("Password changed"));
        say(QStringLiteral("Operator password changed."), 5000);
    });
    QAction *auditView = operators->addAction(QStringLiteral("Operator activity history"));
    auditView->setEnabled(operatorAdmin(currentOperator));
    connect(auditView, &QAction::triggered, this, [this] {
        if (!operatorAdmin(property("wmrnOperator").toString()) || presenterMode()) return;
        auto *dialog = new QDialog(this);
        dialog->setAttribute(Qt::WA_DeleteOnClose);
        dialog->setWindowTitle(QStringLiteral("Operator activity history (UTC)"));
        auto *layout = new QVBoxLayout(dialog);
        auto *history = new QPlainTextEdit(dialog);
        history->setReadOnly(true);
        history->setPlainText(QSettings().value(QStringLiteral("wmrn/audit")).toStringList().join(QLatin1Char('\n')));
        layout->addWidget(history);
        dialog->resize(760, 420);
        dialog->show();
    });
    QAction *savePrefs = operators->addAction(QStringLiteral("Save my workspace preferences"));
    savePrefs->setEnabled(!currentOperator.isEmpty());
    connect(savePrefs, &QAction::triggered, this, [this] {
        const QString name = property("wmrnOperator").toString();
        if (name.isEmpty() || presenterMode()) return;
        const QString id = QString::fromLatin1(name.toCaseFolded().toUtf8().toHex());
        QSettings settings;
        settings.beginGroup(QStringLiteral("wmrn/preferences/") + id);
        settings.setValue(QStringLiteral("countdown"), countdownSetting());
        settings.setValue(QStringLiteral("playlistView"), playlistView());
        settings.setValue(QStringLiteral("layout"), liveLayoutState());
        settings.setValue(QStringLiteral("visible"), liveVisibleDocks());
        settings.sync();
        if (settings.status() == QSettings::NoError)
            say(QStringLiteral("Operator preferences saved."), 5000);
        else QMessageBox::warning(this, QStringLiteral("Preferences"), QStringLiteral("Could not save preferences."));
    });
    QAction *loadPrefs = operators->addAction(QStringLiteral("Restore my workspace preferences"));
    loadPrefs->setEnabled(!currentOperator.isEmpty());
    connect(loadPrefs, &QAction::triggered, this, [this] {
        const QString name = property("wmrnOperator").toString();
        if (name.isEmpty() || presenterMode()) return;
        const QString id = QString::fromLatin1(name.toCaseFolded().toUtf8().toHex());
        QSettings settings;
        settings.beginGroup(QStringLiteral("wmrn/preferences/") + id);
        if (!settings.contains(QStringLiteral("countdown"))) {
            say(QStringLiteral("No saved operator preferences."), 5000);
            return;
        }
        setCountdownSecs(settings.value(QStringLiteral("countdown"), 10).toInt());
        setPlaylistView(qBound(0, settings.value(QStringLiteral("playlistView"), 0).toInt(), 2));
        const QByteArray state = settings.value(QStringLiteral("layout")).toByteArray();
        if (docking_ && !layoutLocked_ && !state.isEmpty()) {
            showPage(0);
            if (maxDock_) toggleMaximize(maxDock_);
            if (restoreDocks(state, kDockVersion))
                applyVisibleDocks(settings.value(QStringLiteral("visible")).toStringList());
        }
        say(QStringLiteral("Operator preferences restored."), 5000);
    });
    QAction *signOut = operators->addAction(QStringLiteral("Sign out"));
    signOut->setEnabled(!currentOperator.isEmpty());
    connect(signOut, &QAction::triggered, this, [this] {
        operatorAudit(property("wmrnOperator").toString(), QStringLiteral("Signed out"));
        setProperty("wmrnOperator", QString());
        say(QStringLiteral("Operator signed out; playout continues."), 5000);
    });
    QMenu *station = workflow->addMenu(QStringLiteral("Station"));
    const QString stationName = QSettings().value(QStringLiteral("wmrn/station/displayName"),
        QStringLiteral("Éter")).toString();
    station->addAction(stationName)->setEnabled(false);
    station->addAction(QStringLiteral("Configure station display name"), this, [this] {
        if (presenterMode()) return;
        bool ok = false;
        const QString name = QInputDialog::getText(this, QStringLiteral("Station identity"),
            QStringLiteral("Station display name (does not change stream routing):"), QLineEdit::Normal,
            QSettings().value(QStringLiteral("wmrn/station/displayName"), QStringLiteral("Éter")).toString(), &ok).trimmed();
        if (!ok || name.isEmpty() || name.size() > 128) return;
        QSettings().setValue(QStringLiteral("wmrn/station/displayName"), name);
        say(QStringLiteral("Station display name saved: %1").arg(name), 5000);
    });
    workflow->addAction(QStringLiteral("Control Room"), this, [this] {
        if (presenterMode()) return;
        showPage(0);
        if (maxDock_) toggleMaximize(maxDock_);
        if (!docking_) setDockingEnabled(true);
        if (layoutLocked_) {
            QMessageBox::information(this, QStringLiteral("Control Room"),
                QStringLiteral("Unlock the workspace layout before applying the Control Room preset."));
            return;
        }
        if (property("wmrnClassicControlRoom").toBool()) return;
        // Preserve the operator's existing workspace before rearranging the live panels.
        setProperty("wmrnPreviousControlRoomState", liveLayoutState());
        setProperty("wmrnPreviousControlRoomVisible", liveVisibleDocks());
        for (QDockWidget *dock : std::as_const(docks_)) {
            dock->setFloating(false);
            removeDockWidget(dock);
            dock->hide();
        }
        auto *player = docks_.value(QStringLiteral("player"));
        auto *control = docks_.value(QStringLiteral("control"));
        auto *clock = docks_.value(QStringLiteral("clock"));
        auto *log = docks_.value(QStringLiteral("playlist"));
        addDockWidget(Qt::TopDockWidgetArea, clock);
        addDockWidget(Qt::BottomDockWidgetArea, log);
        splitDockWidget(log, control, Qt::Horizontal);
        liveHidden_.clear();
        for (auto *dock : {clock, log, control}) dock->show();
        liveHidden_.append(player);
        // WMRN studio reference IMG_0084: compact header, broad log, right-hand transport.
        // Cartwall, mixer and player strip remain accessible as separate panels.
        setProperty("wmrnPreviousControlRoomStyle", styleSheet());
        setProperty("wmrnClassicControlRoom", true);
        if (ctlLayout_ && !ctlPanel_->findChild<QWidget *>(QStringLiteral("wmrnClassicTransport"))) {
            auto *transport = new QWidget(ctlPanel_);
            transport->setObjectName(QStringLiteral("wmrnClassicTransport"));
            auto *buttons = new QVBoxLayout(transport);
            buttons->setContentsMargins(2, 2, 2, 2);
            auto *fadeGo = new QPushButton(QStringLiteral("Fade-N-Go"), transport);
            fadeGo->setToolTip(QStringLiteral("Transition to the next cued event using the configured mix."));
            connect(fadeGo, &QPushButton::clicked, this, [this] {
                if (!presenterMode() && property("wmrnClassicControlRoom").toBool()) next();
            });
            auto *fade = new QPushButton(QStringLiteral("Fade"), transport);
            auto *end = new QPushButton(QStringLiteral("End"), transport);
            fade->setToolTip(QStringLiteral("Fade the current on-air player. Automation mode governs subsequent playback."));
            end->setToolTip(QStringLiteral("End the current on-air player immediately. Automation mode governs subsequent playback."));
            connect(fade, &QPushButton::clicked, this, [this] {
                if (presenterMode() || !property("wmrnClassicControlRoom").toBool()) return;
                const int p = onAirPlayer();
                if (p >= 0) players_[p]->fadeOut(fadeMs_);
            });
            connect(end, &QPushButton::clicked, this, [this] {
                if (presenterMode() || !property("wmrnClassicControlRoom").toBool()) return;
                const int p = onAirPlayer();
                if (p >= 0) players_[p]->stop();
            });
            // IMG_0084: master stop/start above side-by-side Fade/End,
            // followed by a full-width Fade-N-Go button.
            auto *master = new QHBoxLayout;
            auto *stop = new QPushButton(QStringLiteral("■"), transport);
            auto *start = new QPushButton(QStringLiteral("▶"), transport);
            stop->setMinimumHeight(64);
            start->setMinimumHeight(64);
            stop->setStyleSheet(QStringLiteral("font-size: 32px;"));
            start->setStyleSheet(QStringLiteral("font-size: 32px;"));
            stop->setToolTip(QStringLiteral("Stop all playback"));
            start->setToolTip(QStringLiteral("Start next cued event"));
            connect(stop, &QPushButton::clicked, this, [this] { if (!presenterMode()) stopAll(); });
            connect(start, &QPushButton::clicked, this, [this] { if (!presenterMode()) next(); });
            master->addWidget(stop);
            master->addWidget(start);
            buttons->addLayout(master);
            auto *fadeEnd = new QHBoxLayout;
            fadeEnd->addWidget(fade);
            fadeEnd->addWidget(end);
            buttons->addLayout(fadeEnd);
            buttons->addWidget(fadeGo);
            auto *status = new QLabel(transport);
            status->setAlignment(Qt::AlignCenter);
            status->setStyleSheet(QStringLiteral("QLabel { background: #000000; color: #ffffff; padding: 5px; font-weight: bold; }"));
            // Station identity belongs in the horizontal clock/header panel (IMG_0084).
            auto *header = new QWidget(clockPanel_);
            header->setObjectName(QStringLiteral("wmrnClassicHeader"));
            auto *headerLayout = new QHBoxLayout(header);
            headerLayout->setContentsMargins(0, 0, 0, 0);
            headerLayout->addWidget(status);
            if (clockPanel_->layout()) clockPanel_->layout()->addWidget(header);
            else header->hide();
            auto *eventInfo = new QLabel(transport);
            eventInfo->setWordWrap(true);
            eventInfo->setMinimumHeight(48);
            eventInfo->setStyleSheet(QStringLiteral("QLabel { background: #ffffff; color: #101010; border: 1px inset #888888; padding: 4px; }"));
            status->setMinimumWidth(190);
            status->setStyleSheet(QStringLiteral("QLabel { background: #101418; color: white; font-size: 26px; font-weight: bold; padding: 4px; }"));
            auto *info = new QGridLayout;
            info->setSpacing(1);
            eventInfo->setMinimumHeight(28);
            eventInfo->setAlignment(Qt::AlignCenter);
            auto *blockInfo = new QLabel(QStringLiteral("—"), header);
            blockInfo->setAlignment(Qt::AlignCenter);
            blockInfo->setStyleSheet(QStringLiteral("QLabel { background: #d4d0c8; color: #202020; border: 1px inset #aaaaaa; font-size: 18px; font-weight: bold; }"));
            info->addWidget(new QLabel(QStringLiteral("Event"), header), 0, 0);
            info->addWidget(eventInfo, 0, 1);
            info->addWidget(new QLabel(QStringLiteral("Block"), header), 1, 0);
            info->addWidget(blockInfo, 1, 1);
            info->setColumnStretch(1, 1);
            headerLayout->addLayout(info, 1);
            auto *classicClock = new QLabel(QDateTime::currentDateTime().toString(QStringLiteral("HH:mm:ss")), header);
            classicClock->setObjectName(QStringLiteral("wmrnClassic24HourClock"));
            classicClock->setAlignment(Qt::AlignCenter);
            classicClock->setMinimumWidth(210);
            classicClock->setStyleSheet(QStringLiteral("QLabel { background: #101418; color: #ffffff; font-family: Consolas; font-size: 36px; font-weight: bold; padding: 4px; }"));
            // IMG_0084: date above clock, far left of station identification.
            auto *clockBox = new QWidget(header);
            clockBox->setStyleSheet(QStringLiteral("background: #101418; color: white;"));
            auto *clockStack = new QVBoxLayout(clockBox);
            clockStack->setContentsMargins(4, 1, 4, 1);
            clockStack->setSpacing(0);
            auto *classicDate = new QLabel(clockBox);
            classicDate->setStyleSheet(QStringLiteral("font-family: Arial; font-size: 14px; font-weight: bold;"));
            classicClock->setAlignment(Qt::AlignLeft | Qt::AlignVCenter);
            classicClock->setStyleSheet(QStringLiteral("QLabel { background: #101418; color: white; font-family: Arial; font-size: 30px; font-weight: bold; padding: 0px; }"));
            clockStack->addWidget(classicDate);
            clockStack->addWidget(classicClock);
            headerLayout->insertWidget(0, clockBox);
            auto updateClassicClock = [classicClock, classicDate] {
                const auto now = QDateTime::currentDateTime();
                classicClock->setText(now.toString(QStringLiteral("HH:mm:ss")));
                classicDate->setText(QLocale(QLocale::English, QLocale::UnitedStates).toString(now.date(), QStringLiteral("dddd, MMMM d, yyyy")));
            };
            auto *clockTimer = new QTimer(classicClock);
            clockTimer->setTimerType(Qt::PreciseTimer);
            connect(clockTimer, &QTimer::timeout, classicClock, updateClassicClock);
            updateClassicClock();
            clockTimer->start(100);
            auto updateTransport = [this, transport, fade, end, fadeGo, status, eventInfo, blockInfo] {
                const bool active = transport->isVisible() && !presenterMode() && property("wmrnClassicControlRoom").toBool();
                if (!active) return;
                const int current = onAirPlayer();
                const bool onAir = current >= 0;
                const Row *event = onAir ? rowById(players_[current]->rowId) : nullptr;
                eventInfo->setText(event ? event->item.title : QStringLiteral("No event on air"));
                blockInfo->setText(event && !event->groupName.isEmpty()
                    ? event->groupName : QStringLiteral("—"));
                fade->setEnabled(onAir);
                end->setEnabled(onAir);
                fadeGo->setEnabled(standbyPlayer() >= 0);
                status->setText(QSettings().value(QStringLiteral("wmrn/station/displayName"), QStringLiteral("Éter")).toString());
            };
            auto *transportTimer = new QTimer(transport);
            connect(transportTimer, &QTimer::timeout, transport, updateTransport);
            transportTimer->start(250);
            auto *functions = new QHBoxLayout;
            functions->setSpacing(2);
            auto addFunction = [this, transport, functions](const QString &name, auto action) {
                auto *button = new QPushButton(name, transport);
                connect(button, &QPushButton::clicked, this, action);
                functions->addWidget(button);
            };
            addFunction(QStringLiteral("Log"), [this] { if (!presenterMode()) openLog(); });
            addFunction(QStringLiteral("Prod"), [this] {
                if (presenterMode()) return;
                if (auto *dock = docks_.value(QStringLiteral("library"))) {
                    liveHidden_.removeAll(dock);
                    dock->show();
                    dock->raise();
                }
            });
            addFunction(QStringLiteral("Clocks"), [this] { if (!presenterMode()) showPage(1); });
            addFunction(QStringLiteral("Back Page"), [this] {
                if (presenterMode()) return;
                if (isFullScreen()) {
                    if (property("wmrnWasMaximized").toBool()) showMaximized();
                    else showNormal();
                } else {
                    setProperty("wmrnWasMaximized", isMaximized());
                    showFullScreen();
                }
            });
            auto *bottom = new QToolBar(QStringLiteral("Control Room Functions"), this);
            bottom->setObjectName(QStringLiteral("wmrnClassicFunctions"));
            bottom->setMovable(false);
            bottom->setFloatable(false);
            auto *functionWidget = new QWidget(bottom);
            functionWidget->setLayout(functions);
            bottom->addWidget(functionWidget);
            addToolBar(Qt::BottomToolBarArea, bottom);
            auto openPanel = [this](const QString &key) {
                if (presenterMode()) return;
                if (auto *dock = docks_.value(key)) {
                    liveHidden_.removeAll(dock);
                    dock->show();
                    dock->raise();
                }
            };
            addFunction(QStringLiteral("Cart Deck"), [openPanel] { openPanel(QStringLiteral("cart")); });
            addFunction(QStringLiteral("Wall"), [openPanel] { openPanel(QStringLiteral("cart")); });
            addFunction(QStringLiteral("Segue Editor"), [this] { if (!presenterMode()) showPage(2); });
            addFunction(QStringLiteral("Voice TRAC"), [this] {
                if (!presenterMode()) showPage(2);
            });
            addFunction(QStringLiteral("Event Mode"), [this] {
                if (presenterMode()) return;
                QMenu menu(this);
                auto *assist = menu.addAction(QStringLiteral("Assist"));
                auto *automatic = menu.addAction(QStringLiteral("Auto"));
                assist->setCheckable(true);
                automatic->setCheckable(true);
                assist->setChecked(mode_ == Assist);
                automatic->setChecked(mode_ == Auto);
                connect(assist, &QAction::triggered, this, [this] { setMode(Assist); });
                connect(automatic, &QAction::triggered, this, [this] { setMode(Auto); });
                menu.exec(QCursor::pos());
            });
            addFunction(QStringLiteral("Options Menu"), [this] { if (!presenterMode()) menuBar()->setVisible(!menuBar()->isVisible()); });
            ctlLayout_->addWidget(transport);
            updateTransport();
        }
        if (auto *transport = ctlPanel_->findChild<QWidget *>(QStringLiteral("wmrnClassicTransport"))) transport->show();
        if (auto *header = clockPanel_->findChild<QWidget *>(QStringLiteral("wmrnClassicHeader"))) header->show();
        if (auto *bar = findChild<QToolBar *>(QStringLiteral("wmrnClassicFunctions"))) bar->show();
        setStyleSheet(QStringLiteral(
            "QMainWindow, QDockWidget, QMenuBar, QToolBar { background: #d4d0c8; color: #202020; }"
            "QDockWidget::title { background: #b7b7b7; color: #202020; padding: 2px; }"
            "QPushButton, QToolButton { background: #d4d0c8; color: #202020; border: 2px outset #eeeeee; padding: 4px; font-weight: bold; }"
            "QPushButton:pressed, QToolButton:pressed { border: 2px inset #aaaaaa; }"
            "QHeaderView::section { background: #d4d0c8; color: #202020; font-weight: bold; padding: 2px; border: 1px outset #eeeeee; }"
            "QScrollBar:vertical { background: #d4d0c8; width: 16px; }"
            "QScrollBar::handle:vertical { background: #c0c0c0; border: 1px outset #eeeeee; min-height: 20px; }"
            "QTableView { background: #ffffff; alternate-background-color: #f2f2f2; color: #202020; gridline-color: #c0c0c0; selection-background-color: #315b91; selection-color: #ffffff; }"));
        auto resize = [this, player, control, clock, log] {
            if (!property("wmrnClassicControlRoom").toBool()) return;
            resizeDocks({log, control}, {1150, 330}, Qt::Horizontal);
            resizeDocks({clock, log}, {90, 910}, Qt::Vertical);
        };
        resize();
        QTimer::singleShot(0, this, resize);
        refreshTable();
        say(QStringLiteral("Broadcast Control Room workspace applied."), 5000);
    });
    workflow->addAction(QStringLiteral("Restore previous workspace"), this, [this] {
        if (presenterMode() || layoutLocked_) return;
        const QByteArray state = property("wmrnPreviousControlRoomState").toByteArray();
        if (state.isEmpty()) return;
        showPage(0);
        if (maxDock_) toggleMaximize(maxDock_);
        if (restoreDocks(state, kDockVersion)) {
            applyVisibleDocks(property("wmrnPreviousControlRoomVisible").toStringList());
            setProperty("wmrnClassicControlRoom", false);
            if (auto *transport = ctlPanel_->findChild<QWidget *>(QStringLiteral("wmrnClassicTransport"))) transport->hide();
            if (auto *header = clockPanel_->findChild<QWidget *>(QStringLiteral("wmrnClassicHeader"))) header->hide();
            if (auto *bar = findChild<QToolBar *>(QStringLiteral("wmrnClassicFunctions"))) bar->hide();
            menuBar()->show();
            setStyleSheet(property("wmrnPreviousControlRoomStyle").toString());
            refreshTable();
        }
    });
    workflow->addAction(QStringLiteral("Station Log - upcoming programming"), this, [this] {
        if (presenterMode()) return;
        showPage(0);
        if (auto *dock = docks_.value(QStringLiteral("playlist"))) {
            liveHidden_.removeAll(dock);
            dock->show();
            dock->raise();
        }
    });
    workflow->addAction(QStringLiteral("As-played Log"), this, [this] { if (!presenterMode()) openLog(); });
    workflow->addAction(QStringLiteral("Back Page - full screen"), this, [this] {
        if (presenterMode()) return;
        showPage(0);
        if (!isFullScreen()) {
            setProperty("wmrnWasMaximized", isMaximized());
            showFullScreen();
        }
    });
    QMenu *prod = workflow->addMenu(QStringLiteral("Prod"));
    prod->addAction(QStringLiteral("Audio Library"), this, [this] {
        if (presenterMode()) return;
        showPage(0);
        if (auto *dock = docks_.value(QStringLiteral("library"))) {
            liveHidden_.removeAll(dock);
            dock->show();
            dock->raise();
        }
    });
    // Production library sections use existing category kinds, not duplicate audio records.
    const auto openProdKind = [this](const QString &kind) {
        if (presenterMode() || !library_) return;
        showPage(0);
        library_->setView(0);
        library_->setSmartFilter(QString());
        library_->selectCategoryNode(0, kind);
        if (auto *dock = docks_.value(QStringLiteral("library"))) {
            liveHidden_.removeAll(dock);
            dock->show();
            dock->raise();
        }
        library_->focusList();
    };
    const QString sections[][2] = {
        {QStringLiteral("Songs"), QStringLiteral("music")},
        {QStringLiteral("Spots"), QStringLiteral("ad")},
        {QStringLiteral("Imaging / Jingles"), QStringLiteral("jingle")},
        {QStringLiteral("News"), QStringLiteral("news")},
        {QStringLiteral("Voice Tracks"), QStringLiteral("voicetrack")},
        {QStringLiteral("Other / Archive Audio"), QStringLiteral("other")}
    };
    for (const auto &section : sections) {
        const QString kind = section[1];
        prod->addAction(section[0], this, [openProdKind, kind] { openProdKind(kind); });
    }
    prod->addSeparator();
    prod->addAction(QStringLiteral("Advertising Planner"), this, [this] { if (!presenterMode()) showPage(7); });
    prod->addAction(QStringLiteral("Mix Editor"), this, [this] { if (!presenterMode()) showPage(2); });
    prod->addAction(QStringLiteral("Playlist Editor"), this, [this] { if (!presenterMode()) showPage(3); });
    prod->addAction(QStringLiteral("Mixdown"), this, [this] { if (!presenterMode()) showPage(5); });
    workflow->addAction(QStringLiteral("Programming Clocks"), this, [this] { if (!presenterMode()) showPage(1); });
    // WMRN broadcast workflow: reuse the existing live widgets, never create a second playout engine.
    QAction *fullScreen = m->addAction(QStringLiteral("Full-screen workspace"));
    fullScreen->setCheckable(true);
    fullScreen->setChecked(isFullScreen());
    fullScreen->setEnabled(!presenterMode());
    connect(fullScreen, &QAction::triggered, this, [this](bool on) {
        if (presenterMode()) return;
        if (on) {
            setProperty("wmrnWasMaximized", isMaximized());
            showFullScreen();
        } else if (property("wmrnWasMaximized").toBool()) {
            showMaximized();
        } else {
            showNormal();
        }
    });
    QMenu *separate = m->addMenu(QStringLiteral("Separate workspace windows"));
    separate->setEnabled(docking_ && !layoutLocked_ && !presenterMode());
    for (const QString &key : std::as_const(dockOrder_)) {
        QDockWidget *dock = docks_.value(key);
        if (!dock) continue;
        QAction *action = separate->addAction(dock->windowTitle());
        action->setCheckable(true);
        action->setChecked(dock->isFloating());
        connect(action, &QAction::triggered, this, [this, dock](bool floating) {
            if (!docking_ || layoutLocked_ || presenterMode()) return;
            if (!floating && stack_ && stack_->currentIndex() != 0) showPage(0);
            dock->setFloating(floating);
            liveHidden_.removeAll(dock);
            dock->show();
            dock->raise();
        });
    }
    {
        QAction *clean = m->addAction(TR("Letisztult főablak"));
        clean->setCheckable(true);
        clean->setChecked(cleanUi_);
        clean->setToolTip(TR("Egysoros fejléc ☰ menüvel, címsor nélküli panelek, tömör keverő; kikapcsolva a klasszikus főablak"));
        connect(clean, &QAction::triggered, this, [this](bool on) {
            setCleanUi(on);
            say(on ? TR("Letisztult főablak: a menü a ☰ gomb alatt; a panelek az Elrendezés → Elrendezés zárolása kikapcsolásával mozgathatók.")
                   : TR("Klasszikus főablak."), 8000);
        });
    }
    m->addSeparator();
    QAction *head = m->addAction(docking_ ? TR("Panelek") : TR("Panelek (fix elrendezés)"));
    head->setEnabled(false);
    for (const QString &k : std::as_const(dockOrder_)) {
        QDockWidget *d = docks_.value(k);
        if (!d) continue;
        QAction *a = m->addAction(d->windowTitle());
        a->setCheckable(true);
        a->setChecked(!d->isHidden() || liveHidden_.contains(d));
        // Fix elrendezésben csak az A/B/C sáv és a számkérések kapcsolható (ahogy korábban is).
        a->setEnabled(docking_ || k == QLatin1String("strip") || k == QLatin1String("requests") || k == QLatin1String("info")
                      || k == QLatin1String("notes"));
        connect(a, &QAction::triggered, this, [this, d](bool on) {
            if (on) {
                if (stack_ && stack_->currentIndex() != 0 && !d->isFloating()) showPage(0);
                d->show();
                d->raise();
            } else {
                liveHidden_.removeAll(d);
                d->hide();
            }
        });
    }
    m->addSeparator();
    {
        QMenu *pv = m->addMenu(TR("Playlist-nézet"));
        const QString names[3] = {TR("Normál"), TR("Tömör"), TR("Kártya")};
        for (int k = 0; k < 3; ++k) {
            QAction *a = pv->addAction(names[k]);
            a->setCheckable(true);
            a->setChecked(playlistView() == k);
            connect(a, &QAction::triggered, this, [this, k] { setPlaylistView(k); });
        }
    }
    if (!docking_) return;
    m->addSeparator();
    QAction *lh = m->addAction(TR("Elrendezés"));
    lh->setEnabled(false);
    fillLayoutMenu(m);
}

QMenu *MainWindow::createPopupMenu()
{
    auto *m = new QMenu(this);
    fillPanelsMenu(m);
    return m;
}

// ---------------------------------------------------------------------------------------------------------------
// Letisztult főablak

// Új telepítésen a letisztult főablak az alapértelmezett. Ahol már van mentett elrendezés (korábbi verzió), és még
// senki nem választott, ott a megszokott klasszikus nézet marad; a választás egyszer elmentődik.
bool MainWindow::cleanUiSetting()
{
    QSettings s;
    if (!s.contains(QStringLiteral("ui/clean"))) s.setValue(QStringLiteral("ui/clean"), !s.contains(QStringLiteral("ui/dock/state")));
    return s.value(QStringLiteral("ui/clean"), true).toBool();
}

void MainWindow::buildBurgerMenu(QMenu *m)
{
    // A menüsor menüi változatlanul (a menüsor ilyenkor rejtve van, a menük ugyanazok).
    m->clear();
    for (QAction *a : menuBar()->actions())
        if (a->menu()) m->addMenu(a->menu());
}

void MainWindow::updateDbStatus()
{
    if (!dbStatus_) return;
    if (cleanUi_) {
        dbStatus_->setText(TR("Adatbázis: %1 elem").arg(db_->itemCount()));
        dbStatus_->setToolTip(db_->path());
    } else {
        dbStatus_->setText(TR("Adatbázis: %1 · %2 elem").arg(db_->path()).arg(db_->itemCount()));
        dbStatus_->setToolTip(QString());
    }
}

// A jobb szélső sáv ikonjai: számkérések (beszédbuborék), jegyzetek (sorok), infó (kör, benne i).
static QIcon railIcon(int kind)
{
    QPixmap pm(QSize(20, 20) * 2);
    pm.setDevicePixelRatio(2);
    pm.fill(Qt::transparent);
    QPainter p(&pm);
    p.setRenderHint(QPainter::Antialiasing);
    p.setPen(QPen(theme::c("#c9ced6"), 1.5, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    p.setBrush(Qt::NoBrush);
    if (kind == 0) {
        QPainterPath b;
        b.addRoundedRect(QRectF(3, 4, 14, 10), 3, 3);
        p.drawPath(b);
        p.drawLine(QPointF(7, 14), QPointF(6, 17.5));
        p.drawLine(QPointF(6, 17.5), QPointF(10, 14));
        p.drawLine(QPointF(7, 8), QPointF(13, 8));
        p.drawLine(QPointF(7, 11), QPointF(11, 11));
    } else if (kind == 1) {
        p.drawRoundedRect(QRectF(4, 3, 12, 14), 2, 2);
        for (double y : {7.0, 10.0, 13.0}) p.drawLine(QPointF(7, y), QPointF(13, y));
    } else {
        p.drawEllipse(QRectF(3, 3, 14, 14));
        p.drawLine(QPointF(10, 9), QPointF(10, 14));
        p.setBrush(theme::c("#c9ced6"));
        p.drawEllipse(QPointF(10, 6.3), 0.9, 0.9);
    }
    return QIcon(pm);
}

// Az Átmenetek és az Üzemmód: a fülsorban egymás mellett, vagy letisztult nézetben az Adásvezérlésben egymás alatt.
// Ha az Adásvezérlés nem látszik (bezárták, vagy a többi lapon rejtve van), letisztult nézetben is a fejlécbe kerülnek.
void MainWindow::placeSwitches()
{
    if (!switchesBox_ || !tabsLayout_ || !ctlLayout_) return;
    QDockWidget *ctl = docks_.value(QStringLiteral("control"));
    const bool inCtl = cleanUi_ && ctl && !ctl->isHidden();
    const bool nowInCtl = ctlLayout_->indexOf(switchesBox_) >= 0;
    if (inCtl != nowInCtl || (!inCtl && tabsLayout_->indexOf(switchesBox_) < 0)) {
        if (nowInCtl) ctlLayout_->removeWidget(switchesBox_);
        else tabsLayout_->removeWidget(switchesBox_);
        if (inCtl) ctlLayout_->addWidget(switchesBox_);
        else tabsLayout_->insertWidget(tabsLayout_->indexOf(cleanLayoutBtn_), switchesBox_, 0, Qt::AlignVCenter);
    }
    const QBoxLayout::Direction dir = inCtl ? QBoxLayout::TopToBottom : QBoxLayout::LeftToRight;
    switchesLayout_->setDirection(dir);
    switchesLayout_->setSpacing(inCtl ? 6 : 16);
    for (QBoxLayout *l : {mixSwLayout_, modeSwLayout_}) {
        l->setDirection(dir);
        l->setSpacing(inCtl ? 2 : 6);
    }
    for (QLabel *l : {mixLabel_, modeLabel_})
        if (l) l->setAlignment(inCtl ? Qt::AlignLeft | Qt::AlignVCenter : Qt::AlignCenter);
    switchesBox_->show();
}

void MainWindow::setCleanUi(bool on, bool fromUser)
{
    const bool changed = on != cleanUi_;
    cleanUi_ = on;
    QSettings().setValue(QStringLiteral("ui/clean"), on);
    // Fejléc: ☰ menü, a menüsor rejtve; az Elrendezés, a Műsorvezetői nézet és a ⚙ a fejléc jobb szélén.
    menuBar()->setVisible(!on);
    for (QWidget *w : {static_cast<QWidget *>(burgerBtn_), static_cast<QWidget *>(brandLabel_), static_cast<QWidget *>(cleanLayoutBtn_),
                       static_cast<QWidget *>(cleanPresenterBtn_), static_cast<QWidget *>(gearBtn_)})
        if (w) w->setVisible(on);
    // A menük Alt+betűvel a ☰ alól (a rejtett menüsor ezt nem kezeli).
    qDeleteAll(altShortcuts_);
    altShortcuts_.clear();
    if (on) {
        // Betűnként egy gyorsbillentyű; ha több menünek ugyanaz a betűje (például egy fordításban), az ismételt
        // lenyomás a következőt nyitja (két azonos QShortcut egyikét sem indítaná el).
        QMap<QChar, QList<QMenu *>> byKey;
        for (QAction *a : menuBar()->actions()) {
            QMenu *sub = a->menu();
            const int amp = a->text().indexOf(QLatin1Char('&'));
            if (!sub || amp < 0 || amp + 1 >= a->text().size()) continue;
            byKey[a->text().at(amp + 1).toUpper()] << sub;
        }
        for (auto it = byKey.cbegin(); it != byKey.cend(); ++it) {
            auto *sc = new QShortcut(QKeySequence(QStringLiteral("Alt+") + it.key()), this);
            const QList<QMenu *> menus = it.value();
            auto next = std::make_shared<int>(0);
            connect(sc, &QShortcut::activated, this, [this, menus, next] {
                QMenu *sub = menus.value(*next % menus.size());
                *next = (*next + 1) % menus.size();
                for (QMenu *m : menus)
                    if (m != sub && m->isVisible()) m->hide();
                if (sub) sub->popup(burgerBtn_->mapToGlobal(QPoint(0, burgerBtn_->height())));
            });
            altShortcuts_ << sc;
        }
    }
    placeSwitches();
    // Tömör keverő (a gombbal kinyitható).
    if (mixer_) mixer_->setCompact(on);
    if (mixerToggle_) {
        mixerToggle_->setVisible(on);
        mixerToggle_->setText(TR("Keverő ▸"));
    }
    // Playlist: a Törlés és a Lista ürítése a ⋯ menüben.
    if (plDel_) plDel_->setVisible(!on);
    if (plClear_) plClear_->setVisible(!on);
    if (plMore_) plMore_->setVisible(on);
    // Jobb szélső sáv: Számkérések, Jegyzetek, Infó.
    if (on && !rail_) {
        rail_ = new QToolBar(TR("Mellékpanelek"), this);
        rail_->setObjectName("sideRail");
        rail_->setMovable(false);
        rail_->setFloatable(false);
        rail_->setOrientation(Qt::Vertical);
        rail_->setIconSize(QSize(20, 20));
        rail_->setContextMenuPolicy(Qt::PreventContextMenu);
        rail_->toggleViewAction()->setVisible(false);
        const std::pair<const char *, QString> items[] = {
            {"requests", TR("Számkérések")}, {"notes", TR("Jegyzetek")}, {"info", TR("Infó (Ctrl+I)")}};
        int k = 0;
        for (const auto &[key, tip] : items) {
            QDockWidget *d = docks_.value(QString::fromLatin1(key));
            QAction *a = rail_->addAction(railIcon(k++), tip);
            a->setCheckable(true);
            if (!d) continue;
            a->setChecked(!d->isHidden());
            connect(a, &QAction::triggered, this, [this, d](bool show) {
                if (show) {
                    if (stack_ && stack_->currentIndex() != 0 && !d->isFloating()) showPage(0);
                    d->show();
                    d->raise();
                } else {
                    d->hide();
                }
            });
            connect(d, &QDockWidget::visibilityChanged, a, [a, d](bool) { a->setChecked(!d->isHidden()); });
        }
        addToolBar(Qt::RightToolBarArea, rail_);
    }
    if (rail_) rail_->setVisible(on);
    applyTabVisibility();
    updateDbStatus();
    if (changed && fromUser && on && docking_ && docksReady_) {
        // Letisztult nézetben zárolva indul (címsor nélküli panelek); feloldva a panelek ugyanúgy mozgathatók.
        // A korábbi zárolás a klasszikusra visszaváltáskor visszajön.
        QSettings().setValue(QStringLiteral("ui/cleanPrevLocked"), layoutLocked_);
        setLayoutLocked(true);
        QDockWidget *player = docks_.value(QStringLiteral("player")), *ctl = docks_.value(QStringLiteral("control")),
                    *clock = docks_.value(QStringLiteral("clock")), *mixer = docks_.value(QStringLiteral("mixer"));
        if (player && ctl && clock && mixer && !maxDock_) {
            auto sizes = [this, player, ctl, clock, mixer] {
                resizeDocks({player, ctl, clock}, {1000, 270, 170}, Qt::Horizontal);
                resizeDocks({clock, mixer}, {100, 110}, Qt::Vertical);
            };
            sizes();
            QTimer::singleShot(0, this, sizes);
        }
    }
    if (changed && fromUser && !on && docking_ && docksReady_) {
        setLayoutLocked(QSettings().value(QStringLiteral("ui/cleanPrevLocked"), layoutLocked_).toBool());
        QDockWidget *player = docks_.value(QStringLiteral("player")), *ctl = docks_.value(QStringLiteral("control")),
                    *clock = docks_.value(QStringLiteral("clock")), *mixer = docks_.value(QStringLiteral("mixer"));
        if (player && ctl && clock && mixer && !maxDock_) {
            auto sizes = [this, player, ctl, clock, mixer] {   // a klasszikus felső sor arányai
                resizeDocks({player, ctl, clock}, {1000, 230, 300}, Qt::Horizontal);
                resizeDocks({clock, mixer}, {80, 170}, Qt::Vertical);
            };
            sizes();
            QTimer::singleShot(0, this, sizes);
        }
    }
    applyDockFeatures();
}
