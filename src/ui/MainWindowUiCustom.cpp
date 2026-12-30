// A felület testreszabása a főablakban: az elemek megjelölése, a profilváltó gomb a fejlécben, a szerkesztő megnyitása.
#include "MainWindow.h"
#include "PlaylistBar.h"

#include "DockPanels.h"
#include "UiCustom.h"
#include "UiCustomEditor.h"
#include "i18n.h"

#include <QDockWidget>
#include <QHBoxLayout>
#include <QLabel>
#include <QMenu>
#include <QMenuBar>
#include <QPushButton>
#include <QStatusBar>
#include <QTimer>
#include <QToolButton>

void MainWindow::setupUiCustom()
{
    uic::Manager &m = uic::Manager::instance();
    m.install(this);
    using namespace uic;
    const QString gh = groupHeader(), gc = groupControl(), gp = groupPlaylist(), gs = groupStatus();
    // Fülek
    const std::tuple<const char *, QToolButton *, bool> tabs[] = {
        {"tab.live", tabLive_, false},      {"tab.scheduler", tabSched_, true}, {"tab.mix", tabMix_, true},
        {"tab.playlists", tabPl_, true},    {"tab.mixdown", tabMixdown_, true}, {"tab.stream", tabStream_, true},
        {"tab.log", tabLog_, true},         {"tab.system", tabSystem_, true}, {"tab.production", tabProd_, true},
        {"tab.events", tabEvents_, true},   {"tab.ads", tabAds_, true},         {"tab.settings", tabSettings_, true}};
    for (const auto &[key, b, simple] : tabs)
        if (b) tag(b, key, TR("„%1” fül").arg(b->text()), gh, (simple ? SimpleHidden : 0) | Textual);
    if (streamBadge_) tag(streamBadge_, "header.stream", TR("Stream jelző"), gh);
    if (requestsBtn_) tag(requestsBtn_, "header.requests", TR("Kérések"), gh, Textual);
    if (mixLabel_ && mixLabel_->parentWidget()) tag(mixLabel_->parentWidget(), "header.mixswitch", TR("„Átmenetek” kapcsoló"), gh, SimpleHidden);
    if (modeLabel_ && modeLabel_->parentWidget()) tag(modeLabel_->parentWidget(), "header.modeswitch", TR("„Üzemmód” kapcsoló"), gh);
    if (layoutBtn_) tag(layoutBtn_, "header.layout", TR("Elrendezés (zárolva)"), gh, SimpleHidden);
    if (cleanLayoutBtn_) tag(cleanLayoutBtn_, "header.layout", TR("Elrendezés (zárolva)"), gh, SimpleHidden);
    if (auto *p = findChild<QToolButton *>(QStringLiteral("presenterButton"))) tag(p, "header.presenter", TR("Műsorvezetői nézet"), gh);
    if (cleanPresenterBtn_) tag(cleanPresenterBtn_, "header.presenter", TR("Műsorvezetői nézet"), gh);
    if (gearBtn_) tag(gearBtn_, "header.gear", TR("Beállítások (⚙)"), gh);
    // Adásvezérlés
    if (nextBtn_) tag(nextBtn_, "control.next", TR("Következő"), gc);
    if (micBtn_) tag(micBtn_, "control.mic", TR("Mikrofon (ON AIR)"), gc);
    if (fadeGoBtn_) tag(fadeGoBtn_, "control.fadego", TR("FADE + GO"), gc, Textual);
    if (endBtn_) tag(endBtn_, "control.end", TR("END"), gc, Textual);
    if (auto *s = findChild<QPushButton *>(QStringLiteral("allStopButton"))) tag(s, "control.stop", TR("Stop (minden lejátszó)"), gc, Textual);
    if (mixerToggle_) tag(mixerToggle_, "control.mixer", TR("Keverő ▸"), gc, SimpleHidden);
    // Playlist
    if (auto *b = findChild<QPushButton *>(QStringLiteral("playlistRefresh"))) tag(b, "playlist.refresh", TR("Frissítés"), gp, SimpleHidden | IconOnly);
    if (auto *b = findChild<QPushButton *>(QStringLiteral("playlistHome"))) tag(b, "playlist.home", TR("Adásban"), gp, SimpleHidden | IconOnly);
    if (auto *b = findChild<QPushButton *>(QStringLiteral("quickVtButton"))) tag(b, "playlist.vt", TR("Voice track"), gp, SimpleHidden | IconOnly);
    if (auto *b = findChild<QPushButton *>(QStringLiteral("playlistInsert"))) tag(b, "playlist.insert", TR("Playlist beillesztése"), gp, SimpleHidden | IconOnly);
    for (int i = 0; i < kPlayers; ++i)
        if (toPlayer_[i])
            tag(toPlayer_[i], QStringLiteral("playlist.to%1").arg(i).toLatin1().constData(), TR("Betöltés a(z) %1 lejátszóba").arg(playerLetter(i)), gp,
                SimpleHidden | IconOnly);
    if (plDel_) tag(plDel_, "playlist.delete", TR("Törlés"), gp, IconOnly);
    if (plClear_) tag(plClear_, "playlist.clear", TR("Lista ürítése"), gp, SimpleHidden | IconOnly);
    if (plMore_) tag(plMore_, "playlist.more", TR("⋯ (további műveletek)"), gp, IconOnly);
    if (fixBtn_) tag(fixBtn_, "playlist.fix", TR("Igazítás…"), gp, IconOnly);
    if (hourBar_) tag(hourBar_, "playlist.hours", TR("Órasáv (0–23)"), gp);
    if (fixAutoBtn_) tag(fixAutoBtn_, "playlist.fixauto", TR("„Auto igazítás” kapcsoló"), gp, SimpleHidden);
    if (emergencyBtn_) tag(emergencyBtn_, "playlist.emergency", TR("Vészhelyzet…"), gp, SimpleHidden);
    if (fixBar_) tag(fixBar_, "playlist.fixbar", TR("Fix pont jelzősáv"), gp);
    // Állapotsor
    tag(statusBar(), "status.bar", TR("Az egész állapotsor"), gs);
    if (dbStatus_) tag(dbStatus_, "status.db", TR("Adatbázis"), gs);
    if (sqlStatus_) tag(sqlStatus_, "status.sql", TR("SQL szerver"), gs);
    if (extStatus_) tag(extStatus_, "status.ext", TR("Külső playlistek"), gs, SimpleHidden);
    if (schedStatus_) tag(schedStatus_, "status.sched", TR("Ütemező"), gs, SimpleHidden);
    if (audioStatus_) tag(audioStatus_, "status.audio", TR("Hang (eszköz, mintavétel)"), gs, SimpleHidden);
    if (loggerStatus_) tag(loggerStatus_, "status.logger", TR("Adásrögzítő"), gs, SimpleHidden);

    // Profilváltó gomb a fejlécben (a klasszikus nézetben a menüsor jobb szélén, a letisztultban a fülsorban).
    auto makeSwitch = [this] {
        auto *b = new QToolButton;
        b->setObjectName("uiProfileButton");
        b->setPopupMode(QToolButton::InstantPopup);
        b->setFocusPolicy(Qt::NoFocus);
        b->setStyleSheet(QStringLiteral("QToolButton::menu-indicator { image: none; width: 0; }"));
        b->setToolTip(TR("A felület profilja: Teljes, Egyszerű vagy saját (Ctrl+Shift+U: a következő)"));
        auto *menu = new QMenu(b);
        b->setMenu(menu);
        connect(menu, &QMenu::aboutToShow, this, [this, menu] { uic::fillProfileMenu(menu, [this] { openUiCustomizer(); }); });
        uic::tag(b, "header.uiprofile", TR("Felület (profilváltó)"), uic::groupHeader());
        uiProfileBtns_ << b;
        return b;
    };
    if (QWidget *corner = menuBar()->cornerWidget(Qt::TopRightCorner))
        if (auto *cl = qobject_cast<QHBoxLayout *>(corner->layout())) cl->insertWidget(0, makeSwitch());
    if (tabsLayout_ && cleanLayoutBtn_) {
        QToolButton *b = makeSwitch();
        tabsLayout_->insertWidget(tabsLayout_->indexOf(cleanLayoutBtn_), b, 0, Qt::AlignVCenter);
        b->setVisible(cleanUi_);
        cleanUiProfileBtn_ = b;
    }
    auto updateSwitch = [this] {
        const QString name = uic::Manager::instance().profileName(uic::Manager::instance().current());
        for (QToolButton *b : std::as_const(uiProfileBtns_))
            if (b) b->setText(TR("Felület: %1").arg(name) + QStringLiteral(" ▾"));
    };
    connect(&m, &uic::Manager::profileChanged, this, updateSwitch);
    updateSwitch();
    // Gyorsbillentyű: a következő profil.
    auto *cycle = new QAction(TR("Felületprofil váltása"), this);
    cycle->setShortcutContext(Qt::ApplicationShortcut);
    connect(cycle, &QAction::triggered, this, [this] {
        uic::Manager::instance().cycleProfile();
        say(TR("Felület: %1").arg(uic::Manager::instance().profileName(uic::Manager::instance().current())));
    });
    addAction(cycle);
    bindShortcut(QStringLiteral("ui_profile"), cycle);
    // Kattintás egy elemre szerkesztés közben: bal gomb elrejt / megjelenít, jobb gomb: ikon és felirat.
    connect(&m, &uic::Manager::itemClicked, this, [this](const QString &key, bool right) {
        uic::Manager &mm = uic::Manager::instance();
        if (right) uic::editButton(this, key);
        else mm.setHidden(key, !mm.isHidden(key));
    });
}

void MainWindow::openUiCustomizer()
{
    uic::Manager &m = uic::Manager::instance();
    if (!uiCustomDock_) {
        auto *panel = new uic::EditorPanel;
        uiCustomDock_ = new QDockWidget(TR("Felület testreszabása"), this);
        uiCustomDock_->setObjectName("uiCustomDock");   // nem része a mentett elrendezésnek (nincs a docks_ között)
        uiCustomDock_->setWidget(panel);
        uiCustomDock_->setFeatures(QDockWidget::NoDockWidgetFeatures);
        uiCustomDock_->setTitleBarWidget(new QWidget);
        uiCustomDock_->setMinimumWidth(330);
        addDockWidget(Qt::RightDockWidgetArea, uiCustomDock_);
        m.setEditorPanel(uiCustomDock_);
        connect(panel, &uic::EditorPanel::done, this, &MainWindow::closeUiCustomizer);
    }
    if (presenterMode()) setPresenterMode(false);
    uiCustomDock_->show();
    uiCustomDock_->raise();
    m.setEditMode(true);
    if (!uiOverlay_) uiOverlay_ = new uic::Overlay(this);
    uiOverlay_->show();
    uiOverlay_->raise();
    say(TR("Testreszabás: kattints egy elemre a főablakban (jobb gomb: ikon és felirat)."), 8000);
}

void MainWindow::closeUiCustomizer()
{
    uic::Manager::instance().setEditMode(false);
    if (uiOverlay_) uiOverlay_->hide();
    if (uiCustomDock_) uiCustomDock_->hide();
}
