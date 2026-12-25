// A főablak dokkolható panelei: létrehozás, alaphelyzet, teljes méret, zárolás, mentett elrendezések, Ablakok menü.
#include "Access.h"
#include "MainWindow.h"
#include "UiCustom.h"
#include "UiCustomEditor.h"
#include "db/DbMode.h"

#include "CartwallPanel.h"
#include "DockPanels.h"
#include "Library.h"
#include "PlayerStrip.h"
#include "InfoWindow.h"
#include "NotesPanel.h"
#include "i18n.h"

#include "RemoteMicPanel.h"
#include <QAction>
#include <QApplication>
#include <QSessionManager>
#include <QTimer>
#include <QDockWidget>
#include <QInputDialog>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMenu>
#include <QMenuBar>
#include <QMessageBox>
#include <QSettings>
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
#include "Theme.h"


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
    const bool dbBar = dbBarTb_ && !dbBarTb_->isHidden();
    const bool ok = restoreState(state, version);
    ownToolBarLines();
    if (dbBarTb_) dbBarTb_->setVisible(dbBar);
    if (remoteMicTb_) remoteMicTb_->setVisible(remoteMicBar_->wanted());     // a mentett állapot ne hozza vissza üresen
    // Kikapcsolt távoli mikrofonnál a mentett állapot a paneljét se hozza vissza.
    if (remoteMicWasOn_ == 0)
        if (QDockWidget *d = docks_.value(QStringLiteral("remotemic"))) d->hide();
    applyDockCorners();
    return ok;
}

// A fülsor alatti sávok (adatbázis, távoli mikrofon) mindig saját sorban: egy régebbi verzióval mentett elrendezés még
// nem ismeri őket, és a visszatöltése a fülsor mellé tenné.
void MainWindow::ownToolBarLines()
{
    for (QToolBar *tb : {qobject_cast<QToolBar *>(dbBarTb_), remoteMicTb_})
        if (tb && !toolBarBreak(tb)) insertToolBarBreak(tb);
}

// Az ablak átméretezésekor a Qt a panelek pillanatnyi méretéből számol: kis ablakban a szélesebb panel összenyomódik,
// és visszanagyításkor is keskeny marad. Ezért az átméretezés előtti elrendezésből áll vissza minden új méretben, amíg
// a felhasználó maga nem nyúl a panelekhez (elválasztó húzása, áthelyezés, ki/be kapcsolás, másik elrendezés).
void MainWindow::windowResizing(const QSize &oldSize)
{
    if (!docksReady_ || !layoutReapplied_ || maxDock_ || !stack_ || stack_->currentIndex() != 0 || !oldSize.isValid() || oldSize == size()) return;
    if (!dockRefTimer_) {
        dockRefTimer_ = new QTimer(this);
        dockRefTimer_->setSingleShot(true);
        dockRefTimer_->setInterval(150);
        connect(dockRefTimer_, &QTimer::timeout, this, &MainWindow::refitDocks);
    }
    if (!dockRefTimer_->isActive() && (dockRef_.isEmpty() || dockRefVisible_ != liveVisibleDocks())) {
        dockRef_ = saveState(kDockVersion);
        dockRefVisible_ = liveVisibleDocks();
        dockRefSize_ = oldSize;
    }
    dockRefTimer_->start();
}

void MainWindow::refitDocks()
{
    if (dockRef_.isEmpty() || maxDock_ || !stack_ || stack_->currentIndex() != 0) return;
    if (QGuiApplication::mouseButtons() & Qt::LeftButton) {        // még húzza az ablak szélét
        dockRefTimer_->start();
        return;
    }
    QVector<QDockWidget *> front;                                   // a fülek közül most elöl lévők elöl is maradnak
    for (QDockWidget *d : std::as_const(docks_))
        if (!d->isFloating() && d->isVisible() && !d->visibleRegion().isEmpty() && !tabifiedDockWidgets(d).isEmpty()) front << d;
    QHash<QDockWidget *, QRect> floating;                           // a kiemelt panelek a helyükön
    for (QDockWidget *d : std::as_const(docks_))
        if (d->isFloating()) floating.insert(d, d->geometry());
    refitting_ = true;
    setUpdatesEnabled(false);
    if (restoreDocks(dockRef_, kDockVersion)) applyVisibleDocks(dockRefVisible_);
    for (auto it = floating.cbegin(); it != floating.cend(); ++it) it.key()->setGeometry(it.value());
    for (QDockWidget *d : std::as_const(front)) d->raise();
    setUpdatesEnabled(true);
    refitting_ = false;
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
        {"remotemic", TR("Távoli mikrofon"), remoteMicPanel_ = new RemoteMicPanel},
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
        connect(dock, &QDockWidget::topLevelChanged, this, [this] { forgetDockRef(); });
        connect(dock, &QDockWidget::dockLocationChanged, this, [this] { forgetDockRef(); });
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
    s.setValue(QStringLiteral("ui/dock/size"), dockRef_.isEmpty() ? size() : dockRefSize_);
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
        refitting_ = true;
        if (restoreDocks(savedDockState_, kDockVersion) && !visible.isEmpty()) applyVisibleDocks(visible);
        refitting_ = false;
        // Kis ablakban lépett ki: a nagyobb ablakhoz tartozó elrendezés visszanagyításkor most is visszajön.
        const QSize ref = QSettings().value(QStringLiteral("ui/dock/size")).toSize();
        if (ref.isValid() && ref != size() && !visible.isEmpty()) {
            dockRef_ = savedDockState_;
            dockRefVisible_ = visible;
            dockRefSize_ = ref;
        }
    });
}

// Az alaphelyzet: a megszokott főablak. Fölül a lejátszó (alatta az A/B/C sáv), az adásvezérlés, az óra és a keverő;
// alatta a playlist és mellette a hangtár, fülként a cartwall és a számkérések.
void MainWindow::applyDefaultLayout()
{
    forgetDockRef();
    for (QDockWidget *d : std::as_const(docks_)) {
        d->setFloating(false);
        removeDockWidget(d);
    }
    QDockWidget *player = docks_["player"], *strip = docks_["strip"], *ctl = docks_["control"], *clock = docks_["clock"],
                *mixer = docks_["mixer"], *pl = docks_["playlist"], *lib = docks_["library"], *cart = docks_["cart"],
                *req = docks_["requests"], *info = docks_["info"], *notes = docks_["notes"], *rmic = docks_["remotemic"];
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
    tabifyDockWidget(notes, rmic);
    for (QDockWidget *d : std::as_const(docks_)) d->show();
    info->hide();          // az Infó és a Jegyzetek az Ablakok menüből (vagy Ctrl+I) kapcsolható be, fülként a hangtár mellett
    notes->hide();
    rmic->setVisible(remoteMicWasOn_ == 1);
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

// A NexGen elrendezése: felül balra az óra (alatta a keverő), mellette a lejátszó és az adásvezérlés; alul a playlist
// és a hangtár. A panelek ugyanazok, utána tovább rendezhetők és elmenthetők.
void MainWindow::applyNexGenLayout()
{
    const bool stripOn = playerStripVisible();          // a panelek kivétele közben a sáv elrejtése átírná
    if (!docking_) setDockingEnabled(true);
    applyDefaultLayout();
    QDockWidget *player = docks_["player"], *strip = docks_["strip"], *ctl = docks_["control"], *clock = docks_["clock"],
                *mixer = docks_["mixer"], *pl = docks_["playlist"], *lib = docks_["library"];
    for (QDockWidget *d : {player, strip, ctl, clock, mixer}) removeDockWidget(d);
    addDockWidget(Qt::TopDockWidgetArea, clock);
    splitDockWidget(clock, player, Qt::Horizontal);
    splitDockWidget(player, ctl, Qt::Horizontal);
    splitDockWidget(clock, mixer, Qt::Vertical);
    splitDockWidget(player, strip, Qt::Vertical);
    for (QDockWidget *d : {player, ctl, clock, mixer}) d->show();
    strip->setVisible(stripOn);
    auto sizes = [=, this] {
        resizeDocks({clock, player, ctl}, {300, 1000, 230}, Qt::Horizontal);
        resizeDocks({clock, mixer}, {80, 170}, Qt::Vertical);
        resizeDocks({pl, lib}, {740, 680}, Qt::Horizontal);
        resizeDocks({player, strip, pl}, {200, 60, 800}, Qt::Vertical);
    };
    sizes();
    QTimer::singleShot(0, this, sizes);
    if (stack_ && stack_->currentIndex() != 0) {
        liveHidden_.clear();
        showPage(stack_->currentIndex());
    }
    placeSwitches();
    say(TR("NexGen elrendezés: az óra bal felül."), 5000);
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
    if (!dockRef_.isEmpty() && dockRefVisible_ == liveVisibleDocks()
        && (width() < dockRefSize_.width() || height() < dockRefSize_.height())) return dockRef_;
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
    forgetDockRef();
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
    m->addAction(TR("NexGen elrendezés (az óra bal felül)"), this, &MainWindow::applyNexGenLayout);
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
        if (fullScreenAction_) {
            fullScreenAction_->setChecked(isFullScreen());
            m->addAction(fullScreenAction_);
        }
        m->addSeparator();
    }
    m->addAction(dockingAction_);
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
        if (k == QLatin1String("remotemic") && remoteMicWasOn_ != 1) continue;     // kikapcsolt funkció
        QDockWidget *d = docks_.value(k);
        if (!d) continue;
        QAction *a = m->addAction(d->windowTitle());
        a->setCheckable(true);
        a->setChecked(!d->isHidden() || liveHidden_.contains(d));
        // Fix elrendezésben csak az A/B/C sáv és a számkérések kapcsolható (ahogy korábban is).
        a->setEnabled(docking_ || k == QLatin1String("strip") || k == QLatin1String("requests") || k == QLatin1String("info")
                      || k == QLatin1String("notes") || k == QLatin1String("remotemic"));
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
    {
        // A felület profilja (Teljes, Egyszerű, saját) és a testreszabás.
        m->addSeparator();
        QMenu *ui = m->addMenu(TR("Felület: %1").arg(uic::Manager::instance().profileName(uic::Manager::instance().current())));
        uic::fillProfileMenu(ui, [this] { openUiCustomizer(); });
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
    m->addSeparator();
    m->addAction(TR("Névjegy"), this, &MainWindow::about);
}

void MainWindow::updateDbStatus()
{
    if (!dbStatus_) return;
    if (db_->isServer()) {
        // A szerveren nem kérdezi le újra (COUNT(*) nagy táblán): a memóriában lévő hangtár mérete.
        const QString label = dbmode::serverLabel(db_->serverConfig());
        const qint64 n = db_->items().size();
        dbStatus_->setText(cleanUi_ ? TR("Adatbázis: %1 elem").arg(n) : TR("Adatbázis: %1 · %2 elem").arg(label).arg(n));
        dbStatus_->setToolTip(label);
        return;
    }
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
    // Az üzemmódgombok a feliratuk (a téma végleges betűjével mért) hossza szerint osztoznak a helyen.
    for (QToolButton *b : {modeAssist_, modeSemi_, modeAuto_})
        if (b) {
            const int w = b->sizeHint().width();
            if (auto *l = qobject_cast<QBoxLayout *>(b->parentWidget()->layout())) l->setStretchFactor(b, std::max(1, w));
            b->setMinimumWidth(inCtl ? 0 : w - 6);   // a fejlécben az üzemmód felirata nem rövidülhet
        }
    if (inCtl) {
        switchesBox_->show();
        if (switchMenuBtn_) switchMenuBtn_->hide();
    } else {
        fitSwitches();
    }
}

// A fejlécben a felirat nélküli, összenyomott kapcsolók helyett egy menügomb: letisztult nézetben mindig, klasszikusban
// akkor, ha a kapcsolók a teljes feliratukkal nem férnek el.
void MainWindow::fitSwitches()
{
    if (!switchMenuBtn_ || !switchesBox_ || !tabsLayout_ || tabsLayout_->indexOf(switchesBox_) < 0) return;
    uic::Manager &m = uic::Manager::instance();
    const bool modeOn = !m.isHidden(QStringLiteral("header.modeswitch")), mixOn = !m.isHidden(QStringLiteral("header.mixswitch"));
    bool menu = cleanUi_;
    if (!menu) {
        int need = switchesBox_->sizeHint().width();
        const QMargins mg = tabsLayout_->contentsMargins();
        need += mg.left() + mg.right();
        for (int i = 0; i < tabsLayout_->count(); ++i) {
            QLayoutItem *it = tabsLayout_->itemAt(i);
            QWidget *w = it->widget();
            const bool over = w && std::any_of(tabsOver_.begin(), tabsOver_.end(), [w](QToolButton *b) { return b == w; });   // a ⋯ menübe került lap is számít
            if (w == switchesBox_ || w == switchMenuBtn_ || w == tabMore_ || (w && w->isHidden() && !over)) continue;
            need += it->sizeHint().width() + (w ? std::max(0, tabsLayout_->spacing()) : 0);
        }
        menu = need > std::min(width(), tabsLayout_->parentWidget()->width());
    }
    if (!modeOn && !mixOn) {                       // a felület profilja mindkettőt elrejti
        switchMenuBtn_->hide();
        fitTabs();
        return;
    }
    if (fitSettling(switchesBox_->isHidden() != menu) && !menu && switchesBox_->isHidden()) menu = true;
    if (switchesBox_->isHidden() != menu) switchesBox_->setVisible(!menu);
    if (switchMenuBtn_->isHidden() == menu) switchMenuBtn_->setVisible(menu);
    fitTabs();
}

void MainWindow::openSwitchMenu()
{
    if (armedMode_ >= 0) {                         // „Biztos?”: maga a gomb a megerősítés
        requestModeKind(armedMode_, TR("főablak"), switchMenuBtn_);
        return;
    }
    uic::Manager &m = uic::Manager::instance();
    auto *menu = new QMenu(this);
    menu->setAttribute(Qt::WA_DeleteOnClose);
    Access::tag(menu, Access::Mode);
    auto head = [menu](const QString &t) { menu->addAction(t)->setEnabled(false); };
    auto item = [this, menu](const QString &t, bool on, std::function<void()> fn) {
        QAction *a = menu->addAction(t);
        a->setCheckable(true);
        a->setChecked(on);
        connect(a, &QAction::triggered, this, fn);
    };
    if (!m.isHidden(QStringLiteral("header.modeswitch"))) {
        head(TR("Üzemmód"));
        for (int k = 0; k < 3; ++k)
            item(modeName(k), modeKind() == k, [this, k] { requestModeKind(k, TR("főablak"), switchMenuBtn_); });
    }
    if (!m.isHidden(QStringLiteral("header.mixswitch"))) {
        if (!menu->isEmpty()) menu->addSeparator();
        head(TR("Átmenetek"));
        item(TR("Automatikus mix"), autoMix_, [this] { setAutoMix(true); });
        item(TR("Mix editor"), !autoMix_, [this] { setAutoMix(false); });
    }
    menu->popup(switchMenuBtn_->mapToGlobal(QPoint(0, switchMenuBtn_->height() + 2)));
}

void MainWindow::setCleanUi(bool on, bool fromUser)
{
    if (fromUser) forgetDockRef();
    const bool changed = on != cleanUi_;
    cleanUi_ = on;
    QSettings().setValue(QStringLiteral("ui/clean"), on);
    // Fejléc: ☰ menü, a menüsor rejtve; az Elrendezés, a Műsorvezetői nézet és a ⚙ a fejléc jobb szélén.
    menuBar()->setVisible(!on);
    for (QWidget *w : {static_cast<QWidget *>(burgerBtn_), static_cast<QWidget *>(brandLabel_), static_cast<QWidget *>(cleanLayoutBtn_),
                       static_cast<QWidget *>(cleanPresenterBtn_), static_cast<QWidget *>(gearBtn_), static_cast<QWidget *>(cleanUiProfileBtn_)})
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
