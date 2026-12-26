#include "i18n.h"
#include "LibraryAnalyzer.h"

#include "audio/Analysis.h"
#include "audio/Decoder.h"
#include "audio/VocalNet.h"
#include "core/CueOut.h"
#include "core/MusicKey.h"
#include "db/Database.h"

#include <QDateTime>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QSettings>
#include <QTimer>

#include <algorithm>
#include <cmath>

#ifdef _WIN32
#include <windows.h>
#else
#include <pthread.h>
#include <sched.h>
#include <sys/resource.h>
#include <unistd.h>
#ifdef __APPLE__
#include <pthread/qos.h>
#else
#include <sys/syscall.h>
#endif
#endif

static void lowerThreadPriority()
{
#ifdef _WIN32
    SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_IDLE);
    SetThreadPriority(GetCurrentThread(), THREAD_MODE_BACKGROUND_BEGIN);   // a lemezhez is háttérprioritással fér
#else
#if defined(__linux__)
    // Linuxon a szál saját „nice” értéke és ütemezési osztálya: csak akkor kap processzort, ha más nem kéri.
    const pid_t tid = static_cast<pid_t>(syscall(SYS_gettid));
    setpriority(PRIO_PROCESS, static_cast<id_t>(tid), 19);
#ifdef SCHED_IDLE
    sched_param p{};
    p.sched_priority = 0;
    pthread_setschedparam(pthread_self(), SCHED_IDLE, &p);
#endif
#ifdef SYS_ioprio_set
    // Lemezhozzáférés: „idle” osztály (IOPRIO_CLASS_IDLE = 3, IOPRIO_WHO_PROCESS = 1 a szálra).
    syscall(SYS_ioprio_set, 1, static_cast<int>(tid), 3 << 13);
#endif
#elif defined(__APPLE__)
    // macOS: „háttér” szolgáltatási osztály (alacsony processzor- és lemezprioritás).
    pthread_set_qos_class_self_np(QOS_CLASS_BACKGROUND, 0);
#endif
#endif
}

LibraryAnalyzer::Config LibraryAnalyzer::loadConfig()
{
    QSettings s;
    Config c;
    c.enabled = s.value("analysis/enabled", true).toBool();
    c.useWindow = s.value("analysis/useWindow", false).toBool();
    c.fromHour = std::clamp(s.value("analysis/from", 1).toInt(), 0, 23);
    c.toHour = std::clamp(s.value("analysis/to", 6).toInt(), 0, 23);
    c.camelot = s.value("analysis/notation", "camelot").toString() != QLatin1String("traditional");
    c.intro = s.value("analysis/intro", false).toBool();
    c.introApply = s.value("analysis/introApplySure", false).toBool();   // a régi módszerhez tartozó „introApply” nem öröklődik
    return c;
}

void LibraryAnalyzer::saveConfig(const Config &c)
{
    QSettings s;
    s.setValue("analysis/enabled", c.enabled);
    s.setValue("analysis/useWindow", c.useWindow);
    s.setValue("analysis/from", c.fromHour);
    s.setValue("analysis/to", c.toHour);
    s.setValue("analysis/notation", c.camelot ? "camelot" : "traditional");
    s.setValue("analysis/intro", c.intro);
    s.setValue("analysis/introApplySure", c.introApply);
}

bool LibraryAnalyzer::inWindow(int hour, int fromHour, int toHour)
{
    if (fromHour == toHour) return true;
    if (fromHour < toHour) return hour >= fromHour && hour < toHour;
    return hour >= fromHour || hour < toHour;   // éjfélen átnyúló ablak
}

void LibraryAnalyzer::lowerPriority() { lowerThreadPriority(); }

void LibraryAnalyzer::loadVocalModel()
{
    if (eter::VocalNet::shared()) return;
    QFile f(QStringLiteral(":/models/vocal.bin"));
    if (f.open(QIODevice::ReadOnly)) {
        const QByteArray d = f.readAll();
        eter::VocalNet::setShared(eter::VocalNet::load(reinterpret_cast<const uint8_t *>(d.constData()), size_t(d.size())));
    }
    if (!eter::VocalNet::shared()) qWarning("Az énekfelismerő modell nem tölthető be, az intró-felismerés a régi módszerrel megy.");
}

LibraryAnalyzer::LibraryAnalyzer(Database *db, QObject *parent) : QObject(parent), db_(db), timer_(new QTimer(this))
{
    loadVocalModel();
    timer_->setSingleShot(true);
    connect(timer_, &QTimer::timeout, this, &LibraryAnalyzer::tick);
    thread_ = std::thread([this] { worker(); });
    configure(loadConfig());
}

LibraryAnalyzer::~LibraryAnalyzer()
{
    {
        std::lock_guard<std::mutex> lk(mtx_);
        quit_ = true;
        queue_.clear();
    }
    cancel_.store(true);
    cv_.notify_all();
    if (thread_.joinable()) thread_.join();
}

void LibraryAnalyzer::configure(const Config &c)
{
    cfg_ = c;
    batch_.clear();
    cursor_ = 0;                  // más beállítás (például intró is): elölről
    mkey::camelotNotation() = c.camelot;
    refreshCounts();
    timer_->start(busy_ ? 3000 : 1500);
    emit statusChanged();
}

void LibraryAnalyzer::setPaused(bool on)
{
    if (paused_ == on) return;
    paused_ = on;
    if (on && busy_) cancel_.store(true);
    timer_->start(1000);
    emit statusChanged();
}

void LibraryAnalyzer::restart()
{
    db_->resetAnalysis();
    batch_.clear();
    skip_.clear();
    cursor_ = 0;
    lastFullPass_ = QDateTime::currentMSecsSinceEpoch();
    lastError_.clear();
    refreshCounts();
    timer_->start(500);
    emit statusChanged();
}

void LibraryAnalyzer::refreshCounts()
{
    int p = 0, t = 0;
    db_->analysisCounts(kVersion, &p, &t, cfg_.intro);
    pending_ = p;
    total_ = t;
    lastCount_ = QDateTime::currentMSecsSinceEpoch();
}

void LibraryAnalyzer::tick()
{
    const bool allowed = cfg_.enabled && !paused_
                         && (!cfg_.useWindow || inWindow(eter::wallNow().time().hour(), cfg_.fromHour, cfg_.toHour));
    if (!allowed) {
        if (busy_) cancel_.store(true);   // az időablak lejárt vagy kikapcsolták: a folyamatban lévő is álljon le
        timer_->start(30000);
        emit statusChanged();
        return;
    }
    if (busy_) {
        timer_->start(3000);
        return;
    }
    // A teendőket 64-esével kéri le, az előző adag utolsó azonosítójától folytatva (a lekérdezés a főszálon fut; elölről
    // nagy hangtáron másodpercekig is tartana). A végére érve 30 percenként kezdi újra elölről (a megszakított vagy
    // most elérhetetlen elemekért), közben csak az új (nagyobb azonosítójú) elemeket nézi.
    const qint64 nowMs = QDateTime::currentMSecsSinceEpoch();
    if (!lastFullPass_) lastFullPass_ = nowMs;
    int pages = 0;
    for (;;) {
        if (batch_.empty()) {
            if (pages >= 3) {                 // csupa elérhetetlen fájl: a következő ütemben folytatja
                timer_->start(1000);
                return;
            }
            ++pages;
            const QVector<AnalysisJob> jobs = db_->analysisJobs(kVersion, 64, cfg_.intro, cursor_);
            if (jobs.isEmpty()) {
                if (cursor_ > 0 && nowMs - lastFullPass_ >= 30 * 60 * 1000) {
                    cursor_ = 0;
                    lastFullPass_ = nowMs;
                    skip_.clear();            // a leválasztott meghajtó azóta visszajöhetett
                    continue;
                }
                break;
            }
            cursor_ = jobs.last().id;
            const CueOutSettings co = CueOutSettings::load(db_);
            for (const AnalysisJob &j : jobs)
                batch_.push_back({j.id, j.path.toStdString(), j.needBpm, j.needKey, j.needIntro, j.bpm,
                                  co.onImport ? std::min(-1.0, co.musicDb) : 0.0, co.tailMs});
        }
        const Job j = batch_.front();
        batch_.pop_front();
        if (skip_.contains(j.id)) continue;
        if (!QFileInfo::exists(QString::fromStdString(j.path))) {
            skip_.insert(j.id);   // most nem érhető el; a következő teljes körben (vagy újraelemzéskor) újra megpróbálja
            continue;
        }
        {
            std::lock_guard<std::mutex> lk(mtx_);
            cancel_.store(false);
            queue_.push_back(j);
        }
        busy_ = true;
        cv_.notify_one();
        emit statusChanged();
        timer_->start(3000);
        return;
    }
    // Nincs több teendő: percenként ránéz az új elemekre (gyors), a teljes darabszámot ritkán kéri.
    if (nowMs - lastCount_ >= 30 * 60 * 1000) refreshCounts();
    timer_->start(60000);
    emit statusChanged();
}

void LibraryAnalyzer::worker()
{
    lowerThreadPriority();
    for (;;) {
        Job job;
        {
            std::unique_lock<std::mutex> lk(mtx_);
            cv_.wait(lk, [this] { return quit_ || !queue_.empty(); });
            if (quit_) return;
            job = queue_.front();
            queue_.pop_front();
        }
        QElapsedTimer clock;
        clock.start();
        double bpm = 0;
        int key = 0;
        if (job.bpm && !cancel_.load()) bpm = eter::estimateBpm(job.path, cancel_);
        if (job.key && !cancel_.load()) key = eter::estimateKey(job.path, cancel_);
        eter::IntroEstimate intro;
        if (job.intro && !cancel_.load()) intro = eter::estimateIntro(job.path, bpm > 0 ? bpm : job.knownBpm, cancel_);
        // Cue out: az utolsó, a küszöb fölötti pont (a lecsengést és a „van-e már cue out” döntést a főszál végzi).
        qint64 lastAbove = -1, durMs = 0;
        if (job.cueOutDb < 0 && !cancel_.load()) {
            std::vector<float> peaks;
            int64_t total = 0;
            if (eter::scanPeaks(job.path, 4000, peaks, total, cancel_) && !peaks.empty() && total > 0) {
                durMs = total * 1000 / eter::kRate;
                const float lim = float(std::pow(10.0, job.cueOutDb / 20.0));
                const int n = int(peaks.size());
                for (int k = n - 1; k >= 0; --k)
                    if (peaks[k] >= lim) { lastAbove = std::min<qint64>(durMs, qint64(k + 1) * durMs / n); break; }
            }
        }
        const qint64 ms = clock.elapsed();
        QMetaObject::invokeMethod(this, [this, id = job.id, bpm, key, ms, didIntro = job.intro, introMs = qint64(intro.ms), introConf = intro.confidence, lastAbove, durMs, tail = job.cueOutTailMs] {
            finished(id, bpm, key, ms, didIntro, introMs, introConf, lastAbove, durMs, tail);
        }, Qt::QueuedConnection);
    }
}

void LibraryAnalyzer::finished(int id, double bpm, int key, qint64 ms, bool didIntro, qint64 introMs, int introConf, qint64 lastAboveMs, qint64 durMs, qint64 tailMs)
{
    busy_ = false;
    if (cancel_.exchange(false)) {
        // Megszakítva: nem jelöljük elemzettnek, legközelebb újra sorra kerül.
        timer_->start(1000);
        emit statusChanged();
        return;
    }
    db_->setItemAnalysis(id, kVersion, bpm, key);
    if (didIntro) db_->setItemAutoIntro(id, introMs, cfg_.introApply && introConf >= eter::kIntroSure, introConf);
    if (lastAboveMs > 0) {
        // A kézzel megadott cue outot nem írja felül; a kezdőpont, az intro és az outro után kell legyen.
        const Item it = db_->item(id);
        const qint64 out = cueOutAfterLast(lastAboveMs, durMs, tailMs);
        if (it.id && it.cueOutMs <= 0 && out > std::max({it.cueInMs, it.introMs, it.userMixOutMs})) db_->setItemEnds(id, out, it.mixInMs);
    }
    ++doneSession_;
    spentMs_ += ms;
    // A darabszám lekérdezése a teljes hangtáron fut: nem minden elem után, csak időnként (közben csökkentjük).
    if (pending_ > 0) --pending_;
    if (pending_ == 0 || ++sinceCount_ >= 1000) {
        sinceCount_ = 0;
        refreshCounts();
    }
    // A hangtár nézete csak az érintett sort frissíti (a teljes újratöltés nagy hangtárnál másodpercekre megállítaná
    // a felületet); a végén egyszer minden nézet frissül.
    db_->notifyItemAnalyzed(id);
    if (pending_ == 0) db_->notifyItemsChanged();
    timer_->start(int(std::clamp<qint64>(ms, 500, 2000)));   // szünet két elem között: a gyors (csak intró) elemzés után rövidebb
    emit statusChanged();
}

QString LibraryAnalyzer::status() const
{
    if (!cfg_.enabled) return TR("Kikapcsolva · elemzésre vár: %1 / %2 zene").arg(pending_).arg(total_);
    if (total_ == 0) return TR("A hangtárban még nincs zene.");
    if (pending_ == 0) return TR("Kész: mind a(z) %1 zene elemezve.").arg(total_);
    QString left = TR("hátra: %1 zene").arg(pending_);
    if (doneSession_ >= 3) {
        const qint64 perItem = spentMs_ / doneSession_ + 2000;
        const qint64 mins = perItem * pending_ / 60000;
        left += mins >= 120 ? TR(", kb. %1 óra").arg((mins + 30) / 60) : TR(", kb. %1 perc").arg(std::max<qint64>(1, mins));
    }
    if (paused_) return TR("Szünetel · %1").arg(left);
    if (cfg_.useWindow && !inWindow(eter::wallNow().time().hour(), cfg_.fromHour, cfg_.toHour))
        return TR("Az időablakra vár (%1:00 – %2:00) · %3").arg(cfg_.fromHour).arg(cfg_.toHour).arg(left);
    QString s = TR("Elemez · %1").arg(left);
    if (!skip_.isEmpty()) s += TR(" · %1 fájl most nem érhető el").arg(skip_.size());
    return s;
}
