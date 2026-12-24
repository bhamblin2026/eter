#include "core/LoudnessScanner.h"
#include "audio/Stream.h"
#include "db/Database.h"

#include <QDateTime>
#include <QFileInfo>
#include <QSettings>
#include <QTimer>
#include <algorithm>
#ifdef Q_OS_WIN
#include <windows.h>
#elif defined(Q_OS_LINUX)
#include <sys/resource.h>
#include <sys/syscall.h>
#include <unistd.h>
#endif

LoudnessScanner::Config LoudnessScanner::loadConfig()
{
    QSettings s;
    Config c;
    c.measureNew = s.value(QStringLiteral("loudness/new"), false).toBool();
    c.target = std::clamp(s.value(QStringLiteral("loudness/target"), -16.0).toDouble(), -30.0, -8.0);
    c.maxPeak = std::clamp(s.value(QStringLiteral("loudness/peak"), -1.0).toDouble(), -9.0, 0.0);
    return c;
}

void LoudnessScanner::saveConfig(const Config &c)
{
    QSettings s;
    s.setValue(QStringLiteral("loudness/new"), c.measureNew);
    s.setValue(QStringLiteral("loudness/target"), c.target);
    s.setValue(QStringLiteral("loudness/peak"), c.maxPeak);
}

double LoudnessScanner::gainFor(double lufs, double peakDb, const Config &c)
{
    eter::Loudness m;
    m.ok = lufs > -90;
    m.lufs = lufs;
    m.peakDb = peakDb;
    return eter::loudnessGain(m, c.target, c.maxPeak);
}

LoudnessScanner::LoudnessScanner(Database *db, QObject *parent) : QObject(parent), db_(db), cfg_(loadConfig())
{
    timer_ = new QTimer(this);
    timer_->setInterval(400);
    connect(timer_, &QTimer::timeout, this, &LoudnessScanner::tick);
    timer_->start();
    thread_ = std::thread([this] { worker(); });
}

LoudnessScanner::~LoudnessScanner()
{
    cancel_.store(true);
    {
        std::lock_guard<std::mutex> lk(mx_);
        quit_ = true;
    }
    cv_.notify_all();
    if (thread_.joinable()) thread_.join();
}

void LoudnessScanner::configure(const Config &c)
{
    cfg_ = c;
    lastLook_ = 0;
}

void LoudnessScanner::measure(const QVector<int> &ids)
{
    for (int i = int(ids.size()) - 1; i >= 0; --i) {
        failed_.remove(ids[i]);
        queue_.erase(std::remove(queue_.begin(), queue_.end(), ids[i]), queue_.end());
        queue_.push_front(ids[i]);
    }
    emit statusChanged();
    tick();
}

void LoudnessScanner::measureLibrary()
{
    const QSet<int> have(queue_.begin(), queue_.end());
    failed_.clear();
    for (const Item &it : db_->items())
        if (!it.measured() && it.hasAudioFile() && !have.contains(it.id)) queue_.push_back(it.id);
    done_ = 0;
    emit statusChanged();
    tick();
}

void LoudnessScanner::stop()
{
    queue_.clear();
    emit statusChanged();
}

int LoudnessScanner::applyTarget()
{
    int n = 0;
    db_->beginBatch();
    for (const Item &it : db_->items()) {
        if (!it.measured() || it.gainManual) continue;
        const double g = gainFor(it.lufs, it.peakDb, cfg_);
        if (std::abs(g - it.gainDb) < 0.05) continue;
        db_->setItemGain(it.id, g, false);
        ++n;
    }
    db_->endBatch();
    if (n) db_->notifyItemsChanged();
    return n;
}

void LoudnessScanner::tick()
{
    if (paused_ || busy_) return;
    // Az új elemek: a felvétel után legfeljebb fél perccel sorra kerülnek.
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    if (queue_.empty() && cfg_.measureNew && now - lastLook_ > 30000) {
        lastLook_ = now;
        const qint64 since = QSettings().value(QStringLiteral("loudness/since"), 0).toLongLong();
        for (const Item &it : db_->items())
            if (it.addedAt >= since && !it.measured() && it.hasAudioFile() && !failed_.contains(it.id)) queue_.push_back(it.id);
        if (!queue_.empty()) emit statusChanged();
    }
    while (!queue_.empty()) {
        const int id = queue_.front();
        queue_.pop_front();
        const Item it = db_->item(id);
        if (!it.id || !it.hasAudioFile()) continue;
        busy_ = true;
        {
            std::lock_guard<std::mutex> lk(mx_);
            job_ = {id, it.path.toStdString()};
        }
        cv_.notify_all();
        return;
    }
}

void LoudnessScanner::worker()
{
    // A legkisebb elsőbbséggel: az adást ne zavarja.
#ifdef Q_OS_WIN
    SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_LOWEST);
#elif defined(Q_OS_LINUX)
    setpriority(PRIO_PROCESS, id_t(syscall(SYS_gettid)), 15);
#endif
    for (;;) {
        Job j;
        {
            std::unique_lock<std::mutex> lk(mx_);
            cv_.wait(lk, [this] { return quit_ || job_.id; });
            if (quit_) return;
            j = job_;
            job_ = {};
        }
        const eter::Loudness m = eter::measureLoudness(j.path, cancel_);
        if (cancel_.load()) return;
        QMetaObject::invokeMethod(this, [this, j, m] { finished(j.id, QString::fromStdString(j.path), m); }, Qt::QueuedConnection);
    }
}

void LoudnessScanner::finished(int id, const QString &path, const eter::Loudness &m)
{
    busy_ = false;
    ++done_;
    const Item it = db_->item(id);
    if (it.id && it.path == path && !paused_) {        // közben nem cserélték le a hangját
        // A végig néma fájl is meg van mérve (nem próbálja újra), de az erősítése 0; ami nem olvasható, az később újra sorra kerül.
        if (m.ok || QFileInfo(path).isReadable()) {
            db_->setItemLoudness(id, m.ok ? m.lufs : -99, m.ok ? m.peakDb : -99);
            if (!it.gainManual) db_->setItemGain(id, eter::loudnessGain(m, cfg_.target, cfg_.maxPeak), false);
            db_->notifyItemAnalyzed(id);
            emit measured(id);
        } else {
            failed_.insert(id);
        }
    }
    emit statusChanged();
    QTimer::singleShot(60, this, &LoudnessScanner::tick);
}
