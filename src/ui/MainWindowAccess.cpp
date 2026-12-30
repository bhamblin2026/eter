// Belépés és jogok a főablakban: melyik panel és oldal melyik joghoz tartozik; és az állomás váltása.
#include "ui/MainWindow.h"

#include "core/ErrorLog.h"
#include "core/Station.h"
#include "i18n.h"
#include "ui/Access.h"
#include "ui/AdsPage.h"
#include "ui/CartwallPanel.h"
#include "ui/DockPanels.h"
#include "ui/Library.h"
#include "ui/MixEditorPage.h"
#include "ui/MixdownPage.h"
#include "ui/PlayerStrip.h"
#include "ui/PlaylistEditorPage.h"
#include "ui/ProductionPage.h"
#include "ui/RemoteMicPanel.h"
#include "ui/SchedulerPage.h"
#include "ui/StreamPage.h"
#include "ui/SystemPage.h"
#include "ui/TimedEventsPage.h"
#include "ui/Workspaces.h"

#include <QDockWidget>
#include <QMessageBox>
#include <QPushButton>
#include <QTimer>
#include <QToolButton>

void MainWindow::setupAccess()
{
    using A = Access;
    // Panelek. Ami itt nincs felsorolva (óra, infó, fülek, elrendezés), az nézet: szabad.
    static const QHash<QString, int> panels{
        {QStringLiteral("player"), A::Play}, {QStringLiteral("strip"), A::Play}, {QStringLiteral("control"), A::Play}, {QStringLiteral("mixer"), A::Play},
        {QStringLiteral("remotemic"), A::Play}, {QStringLiteral("cart"), A::Play}, {QStringLiteral("playlist"), A::Playlist},
        {QStringLiteral("requests"), A::Playlist}, {QStringLiteral("notes"), A::Playlist}, {QStringLiteral("library"), A::LibEdit}};
    for (auto it = panels.cbegin(); it != panels.cend(); ++it)
        if (QDockWidget *d = docks_.value(it.key()); d && d->widget()) A::tag(d->widget(), it.value());
    A::tag(schedPage_, A::Schedule);
    A::tag(eventsPage_, A::Schedule);
    A::tag(mixPage_, A::Playlist);
    A::tag(plPage_, A::Playlist);
    A::tag(mixdownPage_, A::LibEdit);
    A::tag(prodPage_, A::LibEdit);
    A::tag(adsPage_, A::Ads);
    A::tag(streamPage_, A::System);
    A::tag(systemPage_, A::System);
    for (QWidget *w : {static_cast<QWidget *>(modeAssist_), static_cast<QWidget *>(modeSemi_), static_cast<QWidget *>(modeAuto_)}) A::tag(w, A::Mode);
    for (QWidget *w : {static_cast<QWidget *>(mixAuto_), static_cast<QWidget *>(mixEditor_)}) A::tag(w, A::Playlist);
    A::tag(emgBar_, A::Emergency);
    A::tag(dbBar_, A::System);
    for (QWidget *w : {static_cast<QWidget *>(emergencyBtn_), static_cast<QWidget *>(pflBtn_), static_cast<QWidget *>(missingBtn_), static_cast<QWidget *>(viewBtn_[0]),
                       static_cast<QWidget *>(viewBtn_[1]), static_cast<QWidget *>(viewBtn_[2]), static_cast<QWidget *>(selListen_), static_cast<QWidget *>(selLib_)})
        A::free(w);

    // Menüpontok és gyorsbillentyűk.
    auto ids = [this](int perm, const QStringList &l) {
        for (const QString &id : l)
            if (QAction *a = scActions_.value(id)) A::tag(a, perm);
    };
    QStringList play{QStringLiteral("next"), QStringLiteral("fade_go"), QStringLiteral("end_after"), QStringLiteral("stop_all"), QStringLiteral("play_a"), QStringLiteral("play_b"), QStringLiteral("play_c"),
                     QStringLiteral("fade_a"), QStringLiteral("fade_b"), QStringLiteral("fade_c"), QStringLiteral("cart_stop")};
    for (int i = 1; i <= 16; ++i) play << QStringLiteral("cart_%1").arg(i);
    ids(A::Play, play);
    ids(A::Mode, {QStringLiteral("mode")});
    ids(A::Playlist, {QStringLiteral("fix_auto"), QStringLiteral("hard_time"), QStringLiteral("quick_vt"), QStringLiteral("undo"), QStringLiteral("redo")});
    ids(A::Emergency, {QStringLiteral("emergency_play")});
    ids(A::LibEdit, {QStringLiteral("import_files"), QStringLiteral("import_folder"), QStringLiteral("item_edit"), QStringLiteral("item_edit_2"), QStringLiteral("categories"), QStringLiteral("missing_library")});
    ids(A::System, {QStringLiteral("streams_start"), QStringLiteral("streams_stop"), QStringLiteral("settings_export"), QStringLiteral("settings_import"),
                    QStringLiteral("settings_restore"), QStringLiteral("wizard"), QStringLiteral("backup_restart")});
    A::tag(offAirAction_, A::Mode);
    A::tag(emergencyMarkAction_, A::Emergency);
    A::tag(hardDialogAction_, A::Playlist);

    Access &ac = Access::instance();
    ac.start(db_, this);
    connect(&ac, &Access::changed, this, [this] {
        updateUserButton();
        if (remote_ && remoteStateTimer_) remoteStateTimer_->start();
    });
    if (!ac.required()) return;
    if (ac.resume()) say(TR("Bejelentkezve: %1").arg(ac.userName()), 6000);
    else if (modeKind() != 2) QTimer::singleShot(600, this, [this] { if (Access::instance().userId().isEmpty()) openUserSwitch(); });
}

bool MainWindow::switchStation(const QString &id)
{
    if (id == station::current()) return false;
    if (anythingPlaying()) {
        QMessageBox::information(this, TR("Másik állomás"), TR("Adás közben nem lehet állomást váltani: a váltás újraindítja a programot. Előbb állítsd le az adást."));
        return false;
    }
    if (!Access::allow(Access::Mode, TR("Másik állomás"), true)) return false;
    QString name;
    for (const station::Entry &e : station::list())
        if (e.id == id) name = e.name;
    if (QMessageBox::question(this, TR("Másik állomás"), TR("Az Éter újraindul ezzel az állomással: „%1”. Saját adatbázisa, streamje és beállításai vannak. Mehet?").arg(name)) != QMessageBox::Yes) return false;
    elog::info(QStringLiteral("Állomások"), QStringLiteral("Váltás: %1").arg(name));
    station::setCurrent(id);
    relaunch({});
    return true;
}
