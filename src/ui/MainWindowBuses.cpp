// Hangbuszok a főablakban: a beállítás átadása a hangmotornak, a keverő buszgombjai, és az, hogy a PGM-ről levett lejátszó
// nem az adásé: a program nem tölt bele, és ami szól rajta, nem kerül az adásnaplóba.
#include "ui/MainWindow.h"

#include "core/BusConfig.h"
#include "core/ErrorLog.h"
#include "core/VolumeEnvelope.h"
#include "i18n.h"
#include "stream/StreamManager.h"
#include "ui/BusMeters.h"
#include "ui/ChannelMixer.h"
#include "ui/PlayerWidget.h"

#include <QMessageBox>
#include <QSettings>
#include <cmath>

using eter::Engine;

static const int kStripOf[] = {ChannelMixer::A, ChannelMixer::B, ChannelMixer::C, ChannelMixer::Vt, ChannelMixer::Cart, ChannelMixer::Mic, -1, ChannelMixer::Line};

static int sourceOfStrip(int strip)
{
    for (int i = 0; i < Engine::BusSourceCount; ++i)
        if (kStripOf[i] == strip) return i;
    return -1;
}

static float linear(double db) { return db <= -60 ? 0.f : float(std::pow(10.0, db / 20.0)); }

// A kimenetek a beállításokból: buszokkal minden adásba szóló csatorna a PGM-é, az előhallgatás a CUE-é.
void MainWindow::loadRoutes()
{
    QSettings s;
    const BusConfig c = BusConfig::load();
    if (c.on) {
        routes_[Engine::Player1] = routes_[Engine::Player2] = routes_[Engine::Player3] = c.out[Engine::Pgm].device;
        routes_[Engine::Pfl] = c.out[Engine::Cue].device;
        cartRoute_ = QStringLiteral("@player1");
        return;
    }
    routes_[Engine::Player1] = s.value("audio/player1").toString();
    routes_[Engine::Player2] = s.value("audio/player2").toString();
    // A C lejátszó új: amíg nincs saját beállítása, a B kimenetén szól.
    routes_[Engine::Player3] = s.value("audio/player3", routes_[Engine::Player2]).toString();
    routes_[Engine::Pfl] = s.value("audio/pfl").toString();
    cartRoute_ = s.value("audio/cartwall", QStringLiteral("@player1")).toString();
}

// A buszok beállítása a hangmotorba (a kimenetek már megvannak); a hibák szövege, ha volt.
QStringList MainWindow::applyBuses()
{
    const BusConfig c = BusConfig::load();
    QStringList bad;
    std::string err;
    for (int i = 0; i < Engine::BusSourceCount; ++i)
        for (int b = 0; b < Engine::BusCount; ++b) engine_.setBusSend(Engine::BusSource(i), Engine::Bus(b), c.on ? c.send[i][b] : b == Engine::Pgm);
    for (int b = 0; b < Engine::BusCount; ++b) engine_.setBusGain(Engine::Bus(b), c.on ? linear(c.out[b].db) : 1.f);
    for (int b : {int(Engine::Aud), int(Engine::AuxBus)})
        if (!engine_.setBusOutput(Engine::Bus(b), c.on && c.out[b].used, c.out[b].device.toStdString(), &err)) bad << BusConfig::busName(b) + QStringLiteral(": ") + QString::fromStdString(err);
    for (int k = 0; k < 2; ++k)
        if (!engine_.setLiveInput(k, c.on && c.in[k].used, c.in[k].device.toStdString(), Engine::LiveMode(c.in[k].mode), &err))
            bad << BusConfig::sourceName(k ? Engine::BusLine : Engine::BusMic) + QStringLiteral(": ") + QString::fromStdString(err);
    busesOn_ = c.on;
    engine_.setBuses(c.on);
    ensureProgramBus();
    if (mixer_) {
        mixer_->setBuses(c.on);
        mixer_->setStripHidden(ChannelMixer::Mic, !(c.on && c.in[0].used));
        mixer_->setStripHidden(ChannelMixer::Line, !(c.on && c.in[1].used));
        syncBusButtons();
    }
    if (busMeters_) {
        busMeters_->setVisible(c.on);
        for (int b = 0; b < Engine::BusCount; ++b)
            busMeters_->setPlace(b, !c.out[b].used ? TR("nincs kimenete") : c.out[b].device.isEmpty() ? TR("alapértelmezett kimenet") : c.out[b].device);
    }
    if (streams_) streams_->setBuses(c.on);
    syncTrial();
    updateProgramTap();
    applyMixerGains();
    return bad;
}

void MainWindow::syncBusButtons()
{
    if (!mixer_) return;
    for (int i = 0; i < Engine::BusSourceCount; ++i)
        if (kStripOf[i] >= 0)
            for (int b = 0; b < Engine::BusCount; ++b) mixer_->setBus(kStripOf[i], b, engine_.busSend(Engine::BusSource(i), Engine::Bus(b)));
}

// Az egész beállítás cseréje (Beállítások → Hangbuszok). Hamis: most nem lehet, mert szól valami.
bool MainWindow::setBusConfig(const BusConfig &c)
{
    const BusConfig old = BusConfig::load();
    const bool routes = c.on != old.on || (c.on && (c.out[Engine::Pgm].device != old.out[Engine::Pgm].device || c.out[Engine::Cue].device != old.out[Engine::Cue].device));
    if (routes && anythingPlaying()) {
        say(TR("Lejátszás közben a buszok nem kapcsolhatók be vagy ki, és a PGM és a CUE hangkártyája sem váltható."), 8000);
        return false;
    }
    c.save();
    if (routes) {
        elog::info(QStringLiteral("Hang"), c.on ? QStringLiteral("Hangbuszok bekapcsolva") : QStringLiteral("Hangbuszok kikapcsolva"));
        loadRoutes();
        openRoutes();
        reconcile();
        refreshTable();
    } else {
        bool was[3];
        for (int i = 0; i < 3; ++i) was[i] = onProgramBus(i);
        busError_ = applyBuses().join(QStringLiteral("; "));
        for (int i = 0; i < 3; ++i)
            if (was[i] != onProgramBus(i)) playerBusChanged(i, !was[i]);
    }
    if (!busError_.isEmpty()) sayWarning(QStringLiteral("Hang"), busError_, 12000);
    return true;
}

bool MainWindow::onProgramBus(int player) const
{
    return !busesOn_ || player < 0 || player > 2 || engine_.busSend(Engine::BusSource(Engine::BusA + player), Engine::Pgm);
}

// Automata módban a lejátszók mindig az adásba szólnak: különben a program a semmibe játszana.
void MainWindow::ensureProgramBus()
{
    if (!busesOn_ || mode_ != Auto) return;
    bool any = false;
    for (int i = 0; i < 3; ++i)
        if (!onProgramBus(i)) {
            if (players_[i]->isLoaded() && players_[i]->rowId < 0) players_[i]->eject();      // a próba ne kerüljön az adásba
            endTrial(i);
            engine_.setBusSend(Engine::BusSource(i), Engine::Pgm, true);
            engine_.setBusSend(Engine::BusSource(i), Engine::Aud, false);
            storeBusSend(i);
            any = true;
        }
    if (!any) return;
    say(TR("Automata módban a lejátszók a PGM buszon szólnak: visszakapcsolva."), 8000);
    syncBusButtons();
    syncTrial();
    reconcile();
}

void MainWindow::storeBusSend(int src)
{
    BusConfig c = BusConfig::load();
    for (int b = 0; b < Engine::Cue; ++b) c.send[src][b] = engine_.busSend(Engine::BusSource(src), Engine::Bus(b));       // a CUE gomb állása nem marad meg
    c.save();
}

bool MainWindow::mayLeaveProgram(int src)
{
    const bool player = src <= Engine::BusC;
    const auto locked = [&] { return player && mode_ == Auto; };
    if (locked()) {
        say(TR("Automata módban a lejátszók mindig a PGM buszon szólnak."), 8000);
        return false;
    }
    const bool sounding = player ? players_[src]->isPlaying()
                          : src == Engine::BusCart ? channelBusy(kCartRoute)
                          : src == Engine::BusMic  ? micLocal_
                          : src == Engine::BusVt   ? vtPlaying_
                                                   : false;
    if (sounding && QMessageBox::question(this, TR("PGM kikapcsolása"), TR("%1: most az adásba szól. A PGM kikapcsolásával a hangja eltűnik az adásból. Biztosan?").arg(BusConfig::sourceName(src)),
                                          QMessageBox::Yes | QMessageBox::No, QMessageBox::No) != QMessageBox::Yes) return false;
    return !locked();                                          // a kérdés közben is válthatott
}

void MainWindow::setBusLevel(int bus, double db)
{
    BusConfig c = BusConfig::load();
    c.out[bus].db = db;
    c.save();
    engine_.setBusGain(Engine::Bus(bus), linear(db));
}

// A keverő egyik buszgombja.
void MainWindow::toggleBus(int strip, int bus)
{
    const int src = sourceOfStrip(strip);
    if (src < 0 || !busesOn_) return;
    const auto s = Engine::BusSource(src);
    const bool on = !engine_.busSend(s, Engine::Bus(bus));
    const bool player = src <= Engine::BusC;
    if (bus == Engine::Pgm && !on && !mayLeaveProgram(src)) return;
    engine_.setBusSend(s, Engine::Bus(bus), on);
    if (bus != Engine::Cue) storeBusSend(src);
    elog::info(QStringLiteral("Hang"), QStringLiteral("Busz: %1 → %2 %3").arg(BusConfig::sourceName(src), BusConfig::busName(bus), on ? QStringLiteral("be") : QStringLiteral("ki")));
    if (player && bus == Engine::Pgm) playerBusChanged(src, on);
    syncBusButtons();
}

void MainWindow::playerBusChanged(int player, bool on)
{
    PlayerWidget *p = players_[player];
    Row *row = p->isLoaded() ? rowById(p->rowId) : nullptr;
    if (p->isPlaying() && row) {
        // Ami közben az adásból kikerül, annak a naplósora lezárul; ami bekerül, attól kezdve számít.
        if (!on) {
            db_->logEnd(row->logId, QStringLiteral("stopped"));
            row->logId = 0;
        } else if (!row->logId) {
            row->logId = db_->logStart(row->item, row->id, player + 1, mode_ == Auto ? "auto" : "assist");
        }
    } else if (p->isPlaying() && p->rowId < 0 && trial_[player].id) {
        if (on) {
            trialLog_[player] = db_->logStart(trial_[player], 0, player + 1, QStringLiteral("assist"));
            say(TR("A próbán szóló elem most az adásba szól: %1").arg(trial_[player].title), 10000);
        } else if (trialLog_[player]) {
            db_->logEnd(trialLog_[player], QStringLiteral("stopped"));
            trialLog_[player] = 0;
        }
    } else if (!on && row && row->state == Row::Cued) {
        row->state = Row::Pending;                             // az adásé volt: másik lejátszóba kerül
        row->player = -1;
        p->eject();
    }
    if (!on) say(TR("A(z) %1 lejátszó nem az adásba szól: a program nem tölt bele, és ami szól rajta, nem kerül az adásnaplóba.").arg(QChar('A' + player)), 10000);
    syncTrial();
    reconcile();
    refreshTable();
    updateNowPlaying();
}

void MainWindow::syncTrial()
{
    for (int i = 0; i < 3; ++i) players_[i]->setTrial(!onProgramBus(i));
}

void MainWindow::loadTrial(const Item &it, int player)
{
    if (it.id <= 0) return;
    PlayerWidget *p = players_[player];
    if (p->isPlaying()) {
        say(TR("A(z) %1 lejátszó szól, most nem tölthető bele új elem.").arg(QChar('A' + player)));
        return;
    }
    p->eject();
    QString err;
    if (!p->loadFile(it.path, &err)) {
        say(TR("Nem tölthető be: %1 – %2").arg(it.title, err), 9000);
        return;
    }
    p->rowId = -1;
    trial_[player] = it;
    p->setMeta(playerTitle(it), it.artist);
    if (p->isStream()) p->setStreamLength(it.durationMs);
    engine_.source(playerChannel(player)).setEnvelope(env::toSource(env::fromString(it.volumeEnv), eter::kRate));
    p->setEnd(it.cueOutMs * eter::kRate / 1000);
    p->cueTo(it.cueInMs * eter::kRate / 1000);
    p->setIntro(it.introMs * eter::kRate / 1000);
    say(TR("Próba a(z) %1 lejátszón: %2. Nem megy adásba, a playlist nem változott.").arg(QChar('A' + player)).arg(it.title), 8000);
}

void MainWindow::endTrial(int player)
{
    if (trialLog_[player]) db_->logEnd(trialLog_[player], QStringLiteral("finished"));
    trialLog_[player] = 0;
    trial_[player] = Item();
}

void MainWindow::feedBusMeters(float *otherPeak)
{
    if (!busesOn_) return;
    for (int k = 0; k < 2; ++k) {
        const float pk = engine_.livePeak(k);
        if (mixer_) mixer_->feed(k ? ChannelMixer::Line : ChannelMixer::Mic, pk, pk);
        if (engine_.busSend(k ? Engine::BusLine : Engine::BusMic, Engine::Pgm)) *otherPeak = std::max(*otherPeak, pk * (mixer_ ? mixer_->gain(ChannelMixer::Out) : 1.f));
    }
    for (int b = 0; b < Engine::BusCount; ++b) {
        busPeak_[b] = engine_.busPeak(Engine::Bus(b));
        if (busMeters_) busMeters_->feed(b, busPeak_[b]);
    }
}
