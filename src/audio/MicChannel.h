// Egy távoli mikrofon hangja: a hálózati szál írja (push), a kimeneti eszköz hangszála olvassa (render). A beállított
// tartalék (késés) elnyeli a hálózat ingadozását; a két óra eltérését egészen kicsi sebességváltás követi. Zárolás és
// memóriafoglalás nincs a hangszálon.
#pragma once
#include "Decoder.h"
#include "stream/Processor.h"
#include <atomic>
#include <cstdint>
#include <vector>

namespace eter {

class MicChannel {
public:
    static constexpr int64_t kFrames = kRate * 2;
    static constexpr int kBlock = 1024;

    void open(int targetMs, bool process);          // a felület szálán
    void close();
    bool active() const { return active_.load(std::memory_order_acquire); }

    void push(const float *mono, int n);            // a hálózati szál (egy író)
    // A hangszál: n <= kBlock minta; `mono` a feldolgozott jel a hangerővel, `air` az adásba menő (a nyitás/zárás átmenetével).
    // Hamis: a csatorna nem él (a pufferek nullázva).
    bool render(float *mono, float *air, int n);

    std::atomic<bool> air{false}, pfl{false};
    std::atomic<float> gain{1.f};
    std::atomic<float> peak{0.f};                   // a legutóbbi lekérdezés óta (a hangerő után)
    std::atomic<int> fillMs{0}, underruns{0};

private:
    float take(int64_t r, double pos) const;

    std::vector<float> ring_ = std::vector<float>(size_t(kFrames), 0.f);
    std::atomic<int64_t> wr_{0}, rd_{0};
    std::atomic<bool> active_{false};
    std::atomic_flag lock_ = ATOMIC_FLAG_INIT;      // a hangszál csak próbálkozik vele
    int64_t target_ = kRate / 10;
    bool process_ = false;
    // Csak a hangszál használja:
    stream::Processor proc_;
    std::vector<float> st_ = std::vector<float>(size_t(kBlock) * 2, 0.f);
    double frac_ = 0, avg_ = 0;
    bool primed_ = false;
    float env_ = 0.f, last_ = 0.f, gainNow_ = 1.f, airNow_ = 0.f;
};

} // namespace eter
