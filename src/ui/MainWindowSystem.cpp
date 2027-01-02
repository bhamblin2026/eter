// Állomásállapot és vészhelyzet, a munkaterek (lapok) sorrendje és elférése, a Rendszer oldal adatai.
#include "core/Paths.h"
#include "Access.h"
#include "MainWindow.h"
#include "PlaylistBar.h"
#include "PlaylistTable.h"

#include "SystemPage.h"
#include "EmergencyPlayout.h"
#include "Theme.h"
#include "UiCustom.h"
#include "audio/ProgramLogger.h"
#include "core/ErrorLog.h"
#include "i18n.h"
#include "net/Remote.h"
#include "net/RemoteControl.h"
#include "stream/StreamManager.h"

#include "Library.h"
#include "PlayerWidget.h"

#include <QBoxLayout>
#include <QEventLoop>
#include <QTimer>
#include <QDateTime>
#include <QDockWidget>
#include <QLabel>
#include <QMenu>
#include <QPushButton>
#include <QSettings>
#include <QStackedWidget>
#include <QStorageInfo>
#include <QSysInfo>
#include <QToolButton>

using eter::Engine;

// ---- Vészhelyzet -------------------------------------------------------------------------------------------------------

// Miért van vészhelyzet; üres = nincs. Kézi jelzés, tartós csend Automata módban, vagy minden bekapcsolt stream kiesett.
QString MainWindow::emergencyReason() const
{
    if (emergencyPlaying()) return TR("vészhelyzeti műsor szól: „%1” (%2)").arg(emg_->listName(), emergencyCauseText());
    if (emergencyManual_) return TR("kézi jelzés");
    if (audioDeadSince_ && programOutputDead(500)) return TR("a hangkimenet nem működik, a program újraindítja");
    if (emgOffer_ >= 0) return emergencyCauseText();
    QSettings s;
    const int secs = s.value(QStringLiteral("emergency/silenceS"), 10).toInt();
    if (secs > 0 && mode_ == Auto && !playoutHeld_ && hadPlayback_ && !stoppedByUser_ && !micOn_ && lastSoundMs_ > 0) {
        // A csend a hangszint utolsó méréséig számít. Ha a fő szál közben elakadt (például egy lassú adatbázis-lekérdezés miatt),
        // az elakadás ideje nem csend: a hang a háttérben szólt, a csúcsértékét a következő mérés hozza.
        const qint64 quiet = std::max(soundCheckedMs_, lastSoundMs_) - lastSoundMs_;
        // Természetes lejátszásnál a felvétel csendje szándékos: legalább egy percig nem riaszt.
        const Row *air = onAirPlayer() >= 0 ? const_cast<MainWindow *>(this)->rowById(players_[onAirPlayer()]->rowId) : nullptr;
        if (quiet >= (air && air->natural ? std::max(60, secs) : secs) * 1000LL) return TR("csend az adásban %1 mp óta").arg(quiet / 1000);
    }
    if (s.value(QStringLiteral("emergency/streams"), true).toBool() && streams_) {
        int on = 0;
        for (stream::Encoder *e : streams_->encoders()) on += e->active() || e->state() == stream::State::Error;
        if (on > 0 && streams_->downNames().size() >= on) return TR("minden stream kiesett");
    }
    return {};
}

void MainWindow::updateEmergency()
{
    // A csend akkortól számít, hogy a gép Automatában adhat: a kézi mód vagy a „Mindent megállít” alatti csend nem.
    if (mode_ != Auto || playoutHeld_ || stoppedByUser_ || micOn_) lastSoundMs_ = QDateTime::currentMSecsSinceEpoch();
    const QString why = emergencyReason();
    // A csend másodpercei nélkül: ugyanaz az ok nem új vészhelyzet.
    const bool on = !why.isEmpty();
    if (on != emergencyOn_) {
        emergencyOn_ = on;
        emergencyAck_ = false;
        if (on) {
            elog::error(QStringLiteral("Vészhelyzet"), TR("VÉSZHELYZET: %1").arg(why));
            sayError(QStringLiteral("Vészhelyzet"), TR("VÉSZHELYZET: %1").arg(why), 0);
        } else {
            elog::info(QStringLiteral("Vészhelyzet"), TR("A vészhelyzet megszűnt."));
            say(TR("A vészhelyzet megszűnt."), 10000);
        }
        if (remote_ && remote_->clientCount()) remoteStateTimer_->start();
        syncEmergencyUi();
    }
    emergencyWhy_ = why;
    if (on && emergencyBtn_) emergencyBtn_->setToolTip(TR("VÉSZHELYZET: %1").arg(why));
    if (!on || emergencyAck_ || !QSettings().value(QStringLiteral("emergency/alarm"), true).toBool()) {
        if (emergencyFlash_) {
            emergencyFlash_ = false;
            updateStationId();
        }
        return;
    }
    emergencyFlash_ = !emergencyFlash_;
    updateStationId();
    // Hangjelzés az előhallgatás kimenetén, de soha nem az adásén.
    if (++emergencyTick_ % 3 == 1 && !previewShared()) engine_.testTone(Engine::Pfl, 250);
}

void MainWindow::setEmergencyManual(bool on)
{
    emergencyManual_ = on;
    updateEmergency();
}

void MainWindow::openEmergencyMenu()
{
    QMenu m(this);
    Access::tag(&m, Access::Emergency);
    if (emergencyOn_) {
        m.addAction(TR("VÉSZHELYZET: %1").arg(emergencyWhy_))->setEnabled(false);
        m.addSeparator();
        if (!emergencyAck_) m.addAction(TR("Nyugtázás (a villogás és a hangjelzés leáll)"), this, [this] {
            emergencyAck_ = true;
            elog::info(QStringLiteral("Vészhelyzet"), TR("Nyugtázva."));
            updateEmergency();
        });
    }
    if (emergencyManual_) m.addAction(TR("A kézi jelzés vége"), this, [this] { setEmergencyManual(false); });
    else m.addAction(TR("Vészhelyzet jelzése"), this, [this] { setEmergencyManual(true); });
    m.addSeparator();
    fillEmergencyMenu(&m);
    m.addSeparator();
    Access::free(m.addAction(TR("Beállítások…"), this, [this] { openSettingsPage(TR("Vészhelyzeti műsor")); }));
    m.exec(emergencyBtn_->mapToGlobal(QPoint(0, emergencyBtn_->height())));
}

void MainWindow::syncEmergencyUi()
{
    if (!emergencyBtn_) return;
    emergencyBtn_->setAccessibleName(emergencyOn_ ? TR("VÉSZHELYZET") : TR("Vészhelyzet…"));
    if (!emergencyOn_)
        emergencyBtn_->setToolTip(TR("Vészhelyzet…") + QLatin1Char('\n') + TR("Vészhelyzet jelzése, vagy a vészhelyzeti műsor indítása"));
    const QColor c = theme::stateColor("emergency").isValid() ? theme::stateColor("emergency") : QColor(QStringLiteral("#b4141a"));
    theme::rawCss(emergencyBtn_);
    // Bekapcsolva a gomb egész felülete piros.
    emergencyBtn_->setIcon(emergencyOn_ ? plbar::toolIcon(plbar::Tool::Emergency, theme::onColor(c)) : plbar::toolIcon(plbar::Tool::Emergency, "#ff8f85"));
    emergencyBtn_->setStyleSheet(emergencyOn_ ? QStringLiteral("QPushButton { background: %1; border: 1px solid %1; }")
                                                    .arg(c.name())
                                              : QString());
    stationState_ = -1;
    updateStationId();
}

// Az állomás állapota a hívójel mellett.
//   ADÁSBAN: szól valami · ÜRESJÁRAT: adhat, de nem szól semmi · ADÁS NINCS: ez a gép nem adhat (csak olvasó, vagy kézzel
//   kikapcsolva) · KÉSZENLÉT: tartalék gép (a Tartalék adás ablakában) · VÉSZHELYZET: lásd emergencyReason().
void MainWindow::updateStationId()
{
    if (!station_ || !station_->isVisible() || !stationStatus_->isVisible()) return;
    const int state = emergencyOn_ ? (emergencyFlash_ ? 5 : 4) : maintenance_ ? 6 : playoutHeld_ ? 2 : anythingPlaying() ? 0 : 1;
    if (state == stationState_) return;
    stationState_ = state;
    const QString text = state == 6 ? TR("KARBANTARTÁS") : state >= 4 ? TR("VÉSZHELYZET") : state == 0 ? TR("ADÁSBAN") : state == 1 ? TR("ÜRESJÁRAT") : TR("ADÁS NINCS");
    const QColor alarm = theme::stateColor("emergency").isValid() ? theme::stateColor("emergency") : QColor(QStringLiteral("#b4141a"));
    const QColor col = state == 6 ? QColor(QStringLiteral("#f5a524")) : state == 4 ? alarm : state == 5 ? QColor(Qt::white) : state == 0 ? QColor(QStringLiteral("#e5484d"))
                     : state == 1 ? QColor(QStringLiteral("#d9a400")) : QColor(QStringLiteral("#6b7280"));
    stationStatus_->setText(text);
    stationStatus_->setStyleSheet(QStringLiteral("QLabel { background: %1; color: %2; font-weight: 700; letter-spacing: 1px; padding: 2px 8px; border-radius: 3px; }")
                                      .arg(col.name(), (state == 5 ? alarm : theme::onColor(col)).name()));
    theme::rawCss(stationStatus_);
}

// „Ez a gép most nem ad”: manuális módba vált, az időzítések nem indulnak; ami szól, végigszól.
void MainWindow::setOffAir(bool on)
{
    if (on) {
        offAirManual_ = true;
        holdPlayout();
        elog::info(QStringLiteral("Állomás"), TR("Ez a gép most nem ad (kézi kapcsolás)."));
    } else {
        offAirManual_ = false;
        if (!db_->isServer() || dbWriter_) playoutHeld_ = false;
        elog::info(QStringLiteral("Állomás"), TR("Ez a gép újra adhat (kézi kapcsolás)."));
    }
    say(on ? TR("ADÁS NINCS: ez a gép manuális módban van, és az időzítések sem indulnak.") : TR("Ez a gép újra adhat. Az üzemmódot te választod ki."), 8000);
    updateStationId();
}

// ---- Munkaterek ---------------------------------------------------------------------------------------------------------

QStringList MainWindow::defaultTabOrder()
{
    return {"live", "log", "production", "ads", "mix", "mixdown", "stream", "events", "system", "settings"};
}

QStringList MainWindow::tabOrder()
{
    QStringList o = QSettings().value(QStringLiteral("ui/tabOrder")).toStringList();
    const QStringList def = defaultTabOrder();
    o.removeIf([&](const QString &k) { return !def.contains(k); });
    for (int i = 0; i < def.size(); ++i)                          // újonnan megjelent lap: az alapsorrend szerinti szomszédja után
        if (!o.contains(def[i])) {
            const int after = i > 0 ? int(o.indexOf(def[i - 1])) : -1;
            o.insert(after + 1, def[i]);
        }
    return o;
}

QToolButton *MainWindow::tabButton(const QString &key) const
{
    const QHash<QString, QToolButton *> map{{"live", tabLive_}, {"log", tabLog_}, {"ads", tabAds_}, {"mix", tabMix_}, {"mixdown", tabMixdown_},
                                            {"stream", tabStream_}, {"events", tabEvents_}, {"system", tabSystem_}, {"production", tabProd_}, {"settings", tabSettings_}};
    return map.value(key);
}

void MainWindow::applyTabOrder()
{
    if (!tabsLayout_ || !tabLive_) return;
    int first = tabsLayout_->count();
    for (const QString &k : tabOrder())
        if (QToolButton *b = tabButton(k); b && tabsLayout_->indexOf(b) >= 0) first = std::min(first, tabsLayout_->indexOf(b));
    for (const QString &k : tabOrder())
        if (QToolButton *b = tabButton(k); b && tabsLayout_->indexOf(b) >= 0) {
            tabsLayout_->removeWidget(b);
            tabsLayout_->insertWidget(first++, b);
        }
    if (tabMore_) {
        tabsLayout_->removeWidget(tabMore_);
        tabsLayout_->insertWidget(first, tabMore_);
    }
}

bool MainWindow::tabWanted(const QString &key) const
{
    const QStringList hidden = hiddenTabs();
    uic::Manager &m = uic::Manager::instance();
    auto off = [&](const char *k) { return hidden.contains(QLatin1String(k)) || m.isHidden(QStringLiteral("tab.") + QLatin1String(k)); };
    if (key == QLatin1String("log")) return !(off("scheduler") && off("playlists")) && !m.isHidden(QStringLiteral("tab.log"));
    if (key == QLatin1String("settings") && cleanUi_) return false;       // letisztult nézetben a ⚙ gomb
    return !off(key.toLatin1().constData());
}

// A fülsor igazítása a következő körben, egyszerre legfeljebb egy. Valódi időzítővel, hogy közben a felület többi
// eseménye (kattintás, rajzolás, bezárás) is sorra kerüljön.
void MainWindow::queueFit()
{
    if (fitQueued_) return;
    fitQueued_ = true;
    QTimer::singleShot(1, this, [this] {
        fitQueued_ = false;
        fitSwitches();
        fitTabs();
    });
}

// A fülek ki-be kapcsolása maga is átméretezheti a sort. Ha ettől rövid időn belül sokszor változna, igaz: ilyenkor
// a szűkebb változat marad, így az igazítás mindig megáll.
bool MainWindow::fitSettling(bool changed)
{
    if (!fitBurst_.isValid() || fitBurst_.elapsed() > 1000) {
        fitBurst_.start();
        fitChanges_ = 0;
    }
    if (changed) ++fitChanges_;
    return fitChanges_ > 8;
}

// Szűk ablak: ami nem fér ki a felső sávba, a „⋯” menübe kerül (a mostani lap füle mindig látszik).
void MainWindow::fitTabs()
{
    if (!tabMore_ || !tabsLayout_ || fittingTabs_) return;
    fittingTabs_ = true;
    QWidget *row = tabsLayout_->parentWidget();
    const int sp = std::max(0, tabsLayout_->spacing());
    QSet<QWidget *> tabs{tabMore_};
    QVector<QToolButton *> want;
    for (const QString &k : tabOrder())
        if (QToolButton *b = tabButton(k)) {
            tabs.insert(b);
            if (tabWanted(k)) want << b;
        }
    const QMargins mg = tabsLayout_->contentsMargins();
    int avail = std::min(width(), row->width()) - mg.left() - mg.right();
    for (int i = 0; i < tabsLayout_->count(); ++i) {
        QLayoutItem *it = tabsLayout_->itemAt(i);
        QWidget *w = it->widget();
        if (w && (tabs.contains(w) || w->isHidden())) continue;
        avail -= it->sizeHint().width() + (w ? sp : 0);
    }
    int total = 0;
    for (QToolButton *b : want) total += b->sizeHint().width() + sp;
    QVector<QToolButton *> show = want, over;
    if (total > avail && row->width() > 200) {
        const int moreW = tabMore_->sizeHint().width() + sp;
        int used = moreW;
        show.clear();
        for (QToolButton *b : want)                                       // a mostani lap és az első mindenképp
            if (b->isChecked() || b == want.first()) used += b->sizeHint().width() + sp;
        for (QToolButton *b : want) {
            const bool must = b->isChecked() || b == want.first();
            const int w = b->sizeHint().width() + sp;
            if (must) show << b;
            else if (used + w <= avail && over.isEmpty()) {
                show << b;
                used += w;
            } else over << b;
        }
    }
    if (fitSettling(over != tabsOver_) && over.size() < tabsOver_.size() &&
        std::all_of(tabsOver_.cbegin(), tabsOver_.cend(), [&want](QToolButton *b) { return want.contains(b) && !b->isChecked(); })) {
        fittingTabs_ = false;
        return;
    }
    for (QWidget *w : std::as_const(tabs)) {
        auto *b = static_cast<QToolButton *>(w);
        const bool vis = b == tabMore_ ? !over.isEmpty() : show.contains(b);
        if (b->isHidden() == vis) b->setVisible(vis);
    }
    tabsOver_ = over;
    fittingTabs_ = false;
}

void MainWindow::openTabMoreMenu()
{
    QMenu m(this);
    for (QToolButton *b : std::as_const(tabsOver_)) m.addAction(b->text(), b, &QToolButton::click);
    m.exec(tabMore_->mapToGlobal(QPoint(0, tabMore_->height())));
}

// ---- Rendszer oldal ------------------------------------------------------------------------------------------------------

QVector<SystemLine> MainWindow::systemStatus()
{
    QVector<SystemLine> out;
    const QDateTime now = eter::now();
    if (emergencyOn_) out.push_back({SystemLine::Error, TR("Vészhelyzet"), emergencyWhy_, emergencyAck_ ? QString() : TR("Nyugtázás"), [this] { emergencyAck_ = true; updateEmergency(); }});
    {
        QDateTime end;
        for (const Row &r : std::as_const(rows_))
            if (r.live() && !r.overlay && plannedStart_.value(r.id).isValid()) end = plannedStart_.value(r.id).addMSecs(rowAirMs(r));
        const qint64 s = end.isValid() ? std::max<qint64>(0, now.secsTo(end)) : 0;
        const QString left = end.isValid() ? TR("a playlist %1 óra %2 percre elég").arg(s / 3600).arg(s / 60 % 60) : TR("a playlist üres");
        out.push_back({playoutHeld_ || !end.isValid() ? SystemLine::Warn : SystemLine::Ok, TR("Lejátszás"),
                       (playoutHeld_ ? TR("ez a gép most nem ad") : modeName(modeKind())) + QStringLiteral(", ") + left, {}, {}});
    }
    if (db_->isServer())
        out.push_back({!dbOnline_ ? SystemLine::Error : dbWriter_ ? SystemLine::Ok : SystemLine::Warn, TR("Adatbázis"),
                       !dbOnline_ ? TR("az SQL szerver nem érhető el, az adás megy tovább")
                                  : TR("SQL szerver, %1 ms").arg(dbMs_) + QStringLiteral(" · ") + (dbWriter_ ? TR("ez a gép ír") : TR("ez a gép csak olvas")),
                       TR("Mentés most"), [this] { serverBackupNow(true); }});
    else
        out.push_back({SystemLine::Ok, TR("Adatbázis"), TR("helyi, %1 elem").arg(db_->items().size()), TR("Mentés most"), [this] { exportDatabase(this); }});
    const int miss = missingInPlaylist();
    out.push_back({miss ? SystemLine::Warn : SystemLine::Ok, TR("Hangtár"), miss ? TR("%1 hiányzó fájl a playlistben").arg(miss) : TR("a playlist minden fájlja elérhető"),
                   miss ? TR("Lista") : QString(), [this] { showMissingFiles(); }});
    {
        const QDate t = now.date().addDays(1);
        int want = 0;
        for (int h = 0; h < eter::daySlots(t); ++h) want += eter::slotExists(t, h) && db_->clockAt(t, eter::slotHour(t, h)) > 0;
        const int have = int(db_->generatedHours(t).size());
        out.push_back({!want ? SystemLine::Off : have >= want ? SystemLine::Ok : SystemLine::Warn, TR("Ütemező"),
                       want ? TR("holnap %1 / %2 óra kész").arg(have).arg(want) : TR("nincs beállítva"), {}, {}});
    }
    if (!streams_->encoders().isEmpty()) {
        const QStringList down = streams_->downNames();
        const int act = streams_->activeCount(), air = streams_->onAirCount();
        const bool bad = !down.isEmpty() || streams_->anyError();
        out.push_back({bad ? SystemLine::Error : !act ? SystemLine::Off : air < act ? SystemLine::Warn : SystemLine::Ok, TR("Stream"),
                       (act ? TR("%1 / %2 ad").arg(air).arg(act) : TR("nincs elindítva")) + (down.isEmpty() ? QString() : QStringLiteral(" · ") + TR("kiesett: %1").arg(down.join(QStringLiteral(", ")))),
                       TR("Megnyitás"), [this] { showStreamPage(); }});
    }
    if (logger_ && logger_->config().enabled) {
        const QString err = logger_->lastError();
        const QString dir = logger_->config().folder.isEmpty() ? paths::dir(paths::Logger) : logger_->config().folder;
        const qint64 freeGb = QStorageInfo(dir).bytesAvailable() / 1000000000;
        out.push_back({!err.isEmpty() ? SystemLine::Error : freeGb >= 0 && freeGb < 5 ? SystemLine::Warn : logger_->activeNow() ? SystemLine::Ok : SystemLine::Off, TR("Rögzítés"),
                       !err.isEmpty() ? err : (logger_->activeNow() ? TR("rögzít") : TR("most nem rögzít")) + QStringLiteral(" · ") + TR("%1 GB szabad").arg(freeGb), {}, {}});
    }
    if (remote_)
        if (const int n = remote_->count(remote::Server::Backups)) out.push_back({SystemLine::Ok, TR("Tartalék gép"), TR("%1 kapcsolódva, készenlétben").arg(n), {}, {}});
    if (RemoteControl::loadConfig().enabled)
        out.push_back({SystemLine::Ok, TR("Távvezérlés"), TR("%1 eszköz párosítva").arg(remoteCtl_->devices().size()) + QStringLiteral(" · ")
                                                              + (remoteCtl_->live() ? TR("Távoli élő: BE") : TR("Távoli élő: KI")), {}, {}});
    return out;
}

QVector<SystemLine> MainWindow::systemDevices()
{
    QVector<SystemLine> out;
    const QStringList names = deviceNames();
    auto add = [&](const QString &name, const QString &dev, int ch) {
        const bool gone = !dev.isEmpty() && !names.contains(dev);
        const bool busy = channelBusy(ch);
        out.push_back({gone ? SystemLine::Error : SystemLine::Ok, name, (dev.isEmpty() ? TR("Alapértelmezett kimenet") : dev) + (gone ? QStringLiteral(" · ") + TR("nem található") : QString()),
                       busy || gone ? QString() : TR("Teszthang"), [this, ch] { engine_.testTone(ch == kCartRoute ? Engine::Cart1 : static_cast<Engine::Channel>(ch)); }});
    };
    const char *letters[] = {"A", "B", "C"};
    const int chs[] = {Engine::Player1, Engine::Player2, Engine::Player3};
    for (int i = 0; i < activePlayers_ && i < 3; ++i) add(TR("%1 lejátszó").arg(QLatin1String(letters[i])), outputDeviceOf(chs[i]), chs[i]);
    add(TR("Cartwall"), outputDeviceOf(kCartRoute), kCartRoute);
    add(TR("Előhallgatás"), routes_[Engine::Pfl], Engine::Pfl);
    if (const MonitorConfig m = monitorConfig(); m.on) {
        const bool ok = engine_.monitorOutputOn();
        out.push_back({ok ? SystemLine::Ok : SystemLine::Error, TR("Monitor"), (m.device.isEmpty() ? TR("Alapértelmezett kimenet") : m.device) + (ok ? QString() : QStringLiteral(" · ") + monitorError_),
                       ok ? TR("Teszthang") : QString(), [this] { engine_.testToneMonitor(); }});
    }
    return out;
}

void MainWindow::buildSystemPage()
{
    SystemBackend b;
    b.status = [this] { return systemStatus(); };
    b.devices = [this] { return systemDevices(); };
    b.footer = [this] {
        const qint64 s = upTime_.elapsed() / 1000;
        return TR("Éter %1 · séma %2 · %3 · fut %4 nap %5 órája").arg(QStringLiteral(ETER_VERSION)).arg(Database::kSchemaVersion).arg(QSysInfo::prettyProductName())
            .arg(s / 86400).arg(s / 3600 % 24);
    };
    b.actions = {{TR("Beállítások…"), [this] { openSettings(); }},
                 {TR("Hangeszközök…"), [this] { openSettingsPage(TR("Általános és hang")); }},
                 {TR("Diagnosztika…"), [this] { openSettingsPage(TR("Diagnosztika")); }},
                 {TR("Adatbázis mentése…"), [this] { exportDatabase(this); }},
                 {TR("Adatbázis és mentések…"), [this] { openSettingsPage(TR("Adatbázis")); }},
                 {TR("Frissítés keresése…"), [this] { showUpdateDialog(); }},
                 {TR("Távoli módosítások…"), [this] { openRemoteLog(); }}};
    b.spaces = [this] {
        QVector<SystemBackend::Space> out;
        const QStringList hidden = hiddenTabs();
        for (const QString &k : tabOrder()) {
            QToolButton *t = tabButton(k);
            if (!t || (k == QLatin1String("settings") && cleanUi_)) continue;
            const bool on = k == QLatin1String("log") ? !(hidden.contains("scheduler") && hidden.contains("playlists")) : !hidden.contains(k);
            out.push_back({k, t->text(), k == QLatin1String("live") ? TR("mindig látszik") : k == QLatin1String("log") ? TR("Playlist szerkesztő és Ütemező")
                                                       : k == QLatin1String("system") ? TR("ez az oldal") : QString(), on || k == QLatin1String("live"), k == QLatin1String("live")});
        }
        return out;
    };
    b.setSpaces = [this](const QStringList &order, const QStringList &off) {
        QSettings().setValue(QStringLiteral("ui/tabOrder"), order);
        QStringList hidden = hiddenTabs();
        for (const QString &k : order) {
            const QStringList keys = k == QLatin1String("log") ? QStringList{"scheduler", "playlists"} : QStringList{k};
            const bool wasOff = std::all_of(keys.begin(), keys.end(), [&](const QString &x) { return hidden.contains(x); });
            if (off.contains(k) == wasOff) continue;                       // a Naplón belül csak az egyik rejtett: marad
            for (const QString &x : keys) hidden.removeAll(x);
            if (off.contains(k)) hidden << keys;
        }
        setHiddenTabs(hidden);
        applyTabOrder();
        applyTabVisibility();
    };
    systemPage_ = new SystemPage(b);
}

void MainWindow::sys123Test(const QString &dir)
{
    auto p = [](const QString &t) { std::printf("%s\n", qPrintable(t)); std::fflush(stdout); };
    auto wait = [](int ms) { QEventLoop l; QTimer::singleShot(ms, &l, &QEventLoop::quit); l.exec(); };
    auto tabs = [this] {
        QStringList out;
        for (const QString &k : tabOrder())
            if (QToolButton *b = tabButton(k); b && !b->isHidden()) out << (b->isChecked() ? QStringLiteral("[%1]").arg(b->text()) : b->text());
        QStringList o;
        for (QToolButton *b : tabsOver_) o << b->text();
        return out.join(QStringLiteral(" | ")) + (o.isEmpty() ? QString() : QStringLiteral("  ⋯(") + o.join(QStringLiteral(", ")) + QLatin1Char(')'));
    };
    resize(1500, 900); wait(300);
    p(QStringLiteral("1500 px: ") + tabs());
    grab().save(dir + "/fo.png");
    const int plW0 = table_->width();
    setEmergencyManual(true); wait(1500);
    grab().save(dir + "/vesz0.png");
    p(QStringLiteral("playlist szélessége: %1 -> vészhelyzetben %2").arg(plW0).arg(table_->width()));
    setEmergencyManual(false); wait(1200);
    for (int w : {1300, 1100}) { resize(w, 900); wait(300); p(QStringLiteral("%1 px (kapott %2): ").arg(w).arg(width()) + tabs()); }
    showPage(8); wait(300); p(QStringLiteral("Rendszer: ") + tabs());
    resize(1500, 900); wait(500);
    showPage(0); wait(400);
    p(QStringLiteral("más oldalon 1100 -> 1500: %1 (kiinduló %2)").arg(table_->width()).arg(plW0));
    for (int w : {1100, 1250, 1000, 1500}) { resize(w, w * 3 / 5); wait(500); p(QStringLiteral("  %1 px: playlist %2, hangtár %3").arg(w).arg(table_->width()).arg(library_->width())); }
    dock("cart")->raise(); wait(100); resize(1100, 800); wait(500); resize(1500, 900); wait(500);
    p(QStringLiteral("  a Cartwall fül elöl maradt: %1").arg(!dock("cart")->visibleRegion().isEmpty()));
    dock("library")->raise();
    forgetDockRef(); resizeDocks({dock("playlist"), dock("library")}, {500, 950}, Qt::Horizontal); wait(200);
    const int own = table_->width();
    resize(1100, 800); wait(500); resize(1500, 900); wait(500);
    p(QStringLiteral("  saját szélesség %1 -> %2").arg(own).arg(table_->width()));
    showPage(8); wait(300);
    p(QStringLiteral("playlist szélessége 1100 -> 1500 px után: %1").arg(table_->width()));
    grab().save(dir + "/rendszer.png");
    p(systemPage_->linesForTest().join(QLatin1Char('\n')));
    tabLog_->click(); wait(300); p(QStringLiteral("Napló: ") + tabs() + QStringLiteral(" oldal=%1 váltó=%2").arg(stack_->currentIndex()).arg(logBar_->isVisible()));
    tabSched_->click(); wait(300); p(QStringLiteral("Ütemező: oldal=%1").arg(stack_->currentIndex()));
    grab().save(dir + "/naplo.png");
    showPage(0); tabLog_->click(); p(QStringLiteral("újra Napló: oldal=%1").arg(stack_->currentIndex()));
    showPage(0);
    // sorrend és elrejtés
    SystemPage *sp = systemPage_;
    Q_UNUSED(sp);
    QSettings().setValue("ui/tabOrder", QStringList{"live", "system", "log", "ads"});
    setHiddenTabs({"mixdown"}); applyTabOrder(); applyTabVisibility(); wait(200);
    p(QStringLiteral("átrendezve: ") + tabs());
    QSettings().remove("ui/tabOrder"); setHiddenTabs({}); applyTabOrder(); applyTabVisibility();
    // állapotok
    p(QStringLiteral("állapot: %1").arg(stationStatus_->text()));
    setEmergencyManual(true); wait(2500);
    p(QStringLiteral("kézi: %1 ok=„%2” gomb=%3").arg(stationStatus_->text(), emergencyWhy_, emergencyBtn_->accessibleName()));
    grab().save(dir + "/vesz.png");
    setEmergencyManual(false); wait(1200);
    p(QStringLiteral("vége: %1").arg(stationStatus_->text()));
    // csend Automata módban
    QSettings().setValue("emergency/silenceS", 3);
    lastSoundMs_ = 1;                                              // régi csend kézi módban
    wait(1200); setModeKind(2); wait(1100);
    p(QStringLiteral("régi csend után Automata: vész=%1 (0 a jó)").arg(emergencyOn_));
    wait(1500);
    p(QStringLiteral("automata, szól: %1 vész=%2").arg(stationStatus_->text()).arg(emergencyOn_));
    lastSoundMs_ = 1; engine_.source(Engine::Player1).setGain(1.f);
    for (PlayerWidget *pw : players_) pw->eject();
    for (Row &r : rows_) if (r.state == Row::Pending || r.state == Row::Cued) r.state = Row::Skipped;
    wait(6500);
    p(QStringLiteral("automata, csend: %1 ok=„%2”").arg(stationStatus_->text(), emergencyWhy_));
    setOffAir(true); wait(1300);
    p(QStringLiteral("nem ad: %1 mód=%2").arg(stationStatus_->text()).arg(modeKind()));
    setOffAir(false); wait(1300);
    p(QStringLiteral("újra adhat: %1").arg(stationStatus_->text()));
}
