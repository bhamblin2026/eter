#include "MicChannel.h"
#include <algorithm>
#include <cmath>

namespace eter {

void MicChannel::open(int targetMs, bool process)
{
    active_.store(false, std::memory_order_release);
    while (lock_.test_and_set(std::memory_order_acquire)) {}
    target_ = int64_t(std::clamp(targetMs, 20, 1000)) * kRate / 1000;
    process_ = process;
    wr_.store(0);
    rd_.store(0);
    frac_ = 0;
    primed_ = false;
    env_ = last_ = airNow_ = 0.f;
    gainNow_ = gain.load();
    air.store(false);
    pfl.store(false);
    peak.store(0.f);
    fillMs.store(0);
    underruns.store(0);
    if (process) {
        stream::ProcConfig c = stream::ProcConfig::fromPreset(stream::ProcConfig::Medium);   // AGC, kompresszor, limiter
        c.agcSpeedSec = 4;                                                                   // beszédhez gyorsabb
        proc_.configure(c);
        proc_.reset();
    }
    lock_.clear(std::memory_order_release);
    active_.store(true, std::memory_order_release);
}

void MicChannel::close()
{
    active_.store(false, std::memory_order_release);
    while (lock_.test_and_set(std::memory_order_acquire)) {}
    air.store(false);
    pfl.store(false);
    lock_.clear(std::memory_order_release);
}

void MicChannel::push(const float *mono, int n)
{
    if (!active() || n <= 0) return;
    const int64_t w = wr_.load(std::memory_order_relaxed);
    if (w - rd_.load(std::memory_order_acquire) + n > kFrames) return;       // senki nem olvassa
    for (int i = 0; i < n; ++i) ring_[size_t((w + i) % kFrames)] = mono[i];
    wr_.store(w + n, std::memory_order_release);
}

float MicChannel::take(int64_t r, double pos) const
{
    const int64_t k = r + int64_t(pos);
    const float t = float(pos - std::floor(pos));
    const float a = ring_[size_t(k % kFrames)], b = ring_[size_t((k + 1) % kFrames)];
    return a + (b - a) * t;
}

bool MicChannel::render(float *mono, float *airOut, int n)
{
    std::fill(mono, mono + n, 0.f);
    std::fill(airOut, airOut + n, 0.f);
    if (!active() || lock_.test_and_set(std::memory_order_acquire)) return false;
    const int64_t w = wr_.load(std::memory_order_acquire);
    int64_t r = rd_.load(std::memory_order_relaxed);
    if (!primed_ && w - r >= target_) {
        primed_ = true;
        r = w - target_;                          // az élőhöz a beállított késéssel
        frac_ = 0;
        env_ = 0.f;
    }
    int64_t jumpFrom = -1;
    double jumpPos = 0;
    if (primed_ && w - r > target_ + kRate / 4) { // egy akadás után összegyűlt: rövid átúszással az élőhöz ugrik
        jumpFrom = r;
        jumpPos = frac_;
        r = w - target_;
        frac_ = 0;
    }
    if (primed_) {
        // A telt tartalék 20 ms-os lépésekben ugrál: az átlaga számít (kb. 1 mp), így a hangmagasság nem remeg.
        if (jumpFrom >= 0 || env_ <= 0.f) avg_ = double(target_);
        avg_ += (double(w - r) - avg_) * std::min(1.0, double(n) / double(kRate));
        const double err = (avg_ - double(target_)) / double(target_);
        const double step = 1.0 + std::clamp(err, -1.0, 1.0) * 0.004;
        double pos = frac_;
        constexpr int kJump = 240;                // 5 ms
        for (int i = 0; i < n; ++i) {
            float x;
            if (primed_ && r + int64_t(pos) + 1 < w) {
                x = take(r, pos);
                if (jumpFrom >= 0 && i < kJump) {
                    const float t = float(i) / float(kJump);
                    x = take(jumpFrom, jumpPos + i) * (1.f - t) + x * t;
                }
                last_ = x;
                env_ = std::min(1.f, env_ + 1.f / 240.f);
                pos += step;
            } else {                              // kifogyott: 5 ms alatt elhalkul, aztán újra gyűjt
                if (primed_) underruns.fetch_add(1, std::memory_order_relaxed);
                primed_ = false;
                env_ = std::max(0.f, env_ - 1.f / 240.f);
                x = last_;
            }
            mono[i] = x * env_;
        }
        r += int64_t(pos);
        frac_ = pos - std::floor(pos);
    } else if (env_ > 0.f) {
        for (int i = 0; i < n && env_ > 0.f; ++i) {
            env_ = std::max(0.f, env_ - 1.f / 240.f);
            mono[i] = last_ * env_;
        }
    }
    rd_.store(std::min(r, w), std::memory_order_release);
    fillMs.store(int((w - std::min(r, w)) * 1000 / kRate), std::memory_order_relaxed);
    if (process_) {
        for (int i = 0; i < n; ++i) st_[size_t(i) * 2] = st_[size_t(i) * 2 + 1] = mono[i];
        proc_.process(st_.data(), n);
        for (int i = 0; i < n; ++i) mono[i] = st_[size_t(i) * 2];
    }
    const float g = gain.load(std::memory_order_relaxed), a = air.load(std::memory_order_relaxed) ? 1.f : 0.f;
    constexpr float kRamp = 1.f / (0.02f * float(kRate));                    // nyitás és zárás 20 ms alatt
    float pk = 0.f;
    for (int i = 0; i < n; ++i) {
        gainNow_ += (g - gainNow_) * 0.002f;
        airNow_ += std::clamp(a - airNow_, -kRamp, kRamp);
        mono[i] = std::clamp(mono[i] * gainNow_, -1.f, 1.f);
        airOut[i] = mono[i] * airNow_;
        pk = std::max(pk, std::fabs(mono[i]));
    }
    if (pk > peak.load(std::memory_order_relaxed)) peak.store(pk, std::memory_order_relaxed);
    lock_.clear(std::memory_order_release);
    return true;
}

} // namespace eter
