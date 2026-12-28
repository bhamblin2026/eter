// A hangkimenet őre: ha az eszköz kiesik (kihúzták, kikapcsolták, újraindult a meghajtója vagy a hangrendszer), a program
// magától újranyitja. A szóló elem onnan folytatódik, ahol megállt. Beállítások → Vészhelyzeti műsor → Hangkimenet.
#include "MainWindow.h"

#include "core/ErrorLog.h"
#include "i18n.h"

#include <QSettings>

using eter::Engine;

static QString outName(const std::string &n) { return n.empty() ? TR("alapértelmezett") : QString::fromStdString(n); }

bool MainWindow::programOutputDead(qint64 ms) const
{
    bool any = false;
    for (const Engine::OutputState &o : engine_.outputStates()) {
        if (!o.program) continue;
        any = true;
        if (o.alive && o.quietMs < ms) return false;
    }
    return any || !engine_.ready();
}

// A monitor, a buszok és az élő bemenetek a teljes újraindítás után.
void MainWindow::reapplyAudioExtras()
{
    busError_ = applyBuses().join(QStringLiteral("; "));
    applyMonitor();
    refreshDeviceLists();
}

// A kiesett, saját kimenet helyett az alapértelmezett szól; az előhallgatás nem, mert az az adásba kerülhetne.
void MainWindow::routeToDefault()
{
    QStringList moved;
    QSet<QString> dead;
    for (const Engine::OutputState &o : engine_.outputStates())
        if (!o.alive && !o.name.empty()) dead.insert(QString::fromStdString(o.name));
    for (int ch : {int(Engine::Player1), int(Engine::Player2), int(Engine::Player3)}) {
        if (!dead.contains(routes_[ch])) continue;
        const QString name = routes_[ch];
        if (!engine_.setRoute(static_cast<Engine::Channel>(ch), {})) continue;
        lostRoutes_.insert(ch, name);
        routes_[ch].clear();
        moved << name;
    }
    if (dead.contains(cartRoute_)) {
        lostRoutes_.insert(kCartRoute, cartRoute_);
        cartRoute_ = QStringLiteral("@player1");
    }
    applyCartRoute();
    if (moved.isEmpty()) return;
    moved.removeDuplicates();
    sayError(QStringLiteral("Hang"), TR("A kimenet nem jött vissza, az alapértelmezett szól helyette: %1").arg(moved.join(QStringLiteral(", "))), 0);
    refreshDeviceLists();
}

// Az alapértelmezettel helyettesített kimenetek vissza a helyükre, ha az eszköz tartósan újra megvan.
void MainWindow::restoreLostRoutes()
{
    if (lostRoutes_.isEmpty()) return;
    const QStringList names = deviceNames();
    QStringList back;
    for (auto it = lostRoutes_.begin(); it != lostRoutes_.end();) {
        const int ch = it.key();
        const QString name = it.value();
        if (!names.contains(name)) {
            lostSeen_.remove(name);
            ++it;
            continue;
        }
        if (!lostSeen_.contains(name)) {                   // egy kört vár: az éppen induló eszköz még eltűnhet
            back << name;
            ++it;
            continue;
        }
        bool ok;
        if (ch == kCartRoute) {
            cartRoute_ = name;
            ok = applyCartRoute();
            if (!ok) cartRoute_ = QStringLiteral("@player1"), applyCartRoute();
        } else {
            ok = engine_.setRoute(static_cast<Engine::Channel>(ch), name.toStdString());
            if (ok) routes_[ch] = name;
            else engine_.setRoute(static_cast<Engine::Channel>(ch), {});
            if (ch == Engine::Player1 && cartRoute_ == QLatin1String("@player1")) applyCartRoute();
        }
        if (!ok) {
            ++it;
            continue;
        }
        const QString msg = TR("A kimenet visszajött, újra ezen szól: %1").arg(name);
        elog::info(QStringLiteral("Hang"), msg);
        say(msg, 8000);
        it = lostRoutes_.erase(it);
    }
    for (const QString &n : std::as_const(back)) lostSeen_.insert(n);
    refreshDeviceLists();
}

void MainWindow::audioGuardTick()
{
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    if (now - audioCheckMs_ < 500) return;
    audioCheckMs_ = now;
    QStringList deadNames;
    bool programDead = false, programAlive = false;
    for (const Engine::OutputState &o : engine_.outputStates()) {
        if (o.alive) programAlive = programAlive || o.program;
        else deadNames << outName(o.name), programDead = programDead || o.program;
    }
    const bool dead = !deadNames.isEmpty() || (audioDeadSince_ && !engine_.ready());
    if (!dead) {
        if (audioDeadSince_) {
            if (!audioAliveSince_) audioAliveSince_ = now;
            if (now - audioAliveSince_ < 3000) return;     // tartósan él: a hiba lezárva
            const QString msg = TR("A hangkimenet újra működik (%1 mp után, %2 kísérlet).").arg((audioAliveSince_ - audioDeadSince_) / 1000).arg(audioTries_);
            elog::info(QStringLiteral("Hang"), msg);
            say(msg, 10000);
            audioDeadSince_ = audioAliveSince_ = 0;
            audioTries_ = 0;
        }
        if (!lostRoutes_.isEmpty() && now - audioLostMs_ >= 5000) {
            audioLostMs_ = now;
            restoreLostRoutes();
        }
        return;
    }
    audioAliveSince_ = 0;
    if (programDead) lastSoundMs_ = std::max(lastSoundMs_, now - 5000);      // nem az elem néma: a csendfigyelő ne ugorjon tovább
    if (!audioDeadSince_) {
        audioDeadSince_ = now;
        audioNextTry_ = now + 500;
        audioTries_ = 0;
        const QString msg = TR("A hangkimenet leállt: %1").arg(deadNames.join(QStringLiteral(", ")));
        if (programDead) sayError(QStringLiteral("Hang"), msg, 0);
        else sayWarning(QStringLiteral("Hang"), msg, 10000);
    }
    QSettings s;
    if (!s.value(QStringLiteral("audio/recover"), true).toBool() || now < audioNextTry_) return;
    const int every = std::clamp(s.value(QStringLiteral("audio/recoverEveryS"), 3).toInt(), 1, 60);
    const int most = std::clamp(s.value(QStringLiteral("audio/recoverTries"), 10).toInt(), 1, 100);
    ++audioTries_;
    // Az első kísérlet csak a kiesett eszközt nyitja újra; utána, ha az adás sehol sem szól, a teljes hangrendszert.
    std::string err;
    bool ok = true;
    if ((audioTries_ > 1 && !programAlive && (programDead || !engine_.ready())) || !engine_.ready()) {
        // Amíg a hangrendszer (például a PipeWire) maga is újraindul, ne váltson másikra: csak a kísérletek végén választhat újat.
        ok = engine_.restartDevices(audioTries_ < most ? engine_.backendKey() : backend_.toStdString(), &err);
        if (engine_.silent() && backend_ != QLatin1String("null")) ok = false;      // csak a néma kimenet jutott: tovább próbálja
        reapplyAudioExtras();
    } else {
        for (const Engine::OutputState &o : engine_.outputStates())
            if (!o.alive && !engine_.reopenOutput(o.name, &err)) ok = false;
    }
    elog::info(QStringLiteral("Hang"), QStringLiteral("A hangkimenet újraindítása, %1. kísérlet: %2").arg(audioTries_)
                                           .arg(ok ? QStringLiteral("megnyílt") : QString::fromStdString(err)));
    if (!ok && audioTries_ >= most && programDead) {
        if (s.value(QStringLiteral("audio/recoverDefault"), true).toBool()) routeToDefault();
        restoreLostRoutes();
    }
    audioNextTry_ = QDateTime::currentMSecsSinceEpoch() + (audioTries_ < most ? every : 30) * 1000LL;   // a kísérletek után ritkábban
}

// Kézzel, a Vészhelyzet… menüből vagy a Beállításokból.
bool MainWindow::restartAudioNow()
{
    std::string err;
    bool ok = engine_.restartDevices(engine_.backendKey(), &err);
    if (!ok) ok = engine_.restartDevices(backend_.toStdString(), &err);
    reapplyAudioExtras();
    lostSeen_ = QSet<QString>(lostRoutes_.cbegin(), lostRoutes_.cend());
    restoreLostRoutes();
    if (ok) {
        const QString msg = TR("A hangeszközök újraindultak.");
        elog::info(QStringLiteral("Hang"), msg);
        say(msg, 6000);
    } else {
        sayError(QStringLiteral("Hang"), TR("A hangeszközök újraindítása nem sikerült: %1").arg(QString::fromStdString(err)), 10000);
    }
    return ok;
}
