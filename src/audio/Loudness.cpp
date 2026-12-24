#include "audio/Loudness.h"
#include "audio/Decoder.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <vector>

namespace eter {
namespace {
// A K-súlyozás két szűrője 48 kHz-en (BS.1770-4, 1. és 2. táblázat).
struct Biquad {
    double b0, b1, b2, a1, a2, z1 = 0, z2 = 0;
    double run(double x)
    {
        const double y = b0 * x + z1;
        z1 = b1 * x - a1 * y + z2;
        z2 = b2 * x - a2 * y;
        return y;
    }
};
Biquad shelf() { return {1.53512485958697, -2.69169618940638, 1.19839281085285, -1.69065929318241, 0.73248077421585}; }
Biquad highpass() { return {1.0, -2.0, 1.0, -1.99004745483398, 0.99007225036621}; }

// 4× túlmintavételezés 48 együtthatós FIR-rel (ablakozott sinc), fázisonként 12.
constexpr int kPhases = 4, kTaps = 12;
std::array<std::array<float, kTaps>, kPhases> phases()
{
    std::array<std::array<float, kTaps>, kPhases> h{};
    const int n = kPhases * kTaps;
    const double mid = (n - 1) / 2.0;
    for (int p = 0; p < kPhases; ++p) {
        double sum = 0;
        std::array<double, kTaps> c{};
        for (int t = 0; t < kTaps; ++t) {
            const double x = (t * kPhases + p - mid) / kPhases;
            const double s = std::fabs(x) < 1e-9 ? 1.0 : std::sin(M_PI * x) / (M_PI * x);
            const double w = 0.5 + 0.5 * std::cos(M_PI * (t * kPhases + p - mid) / (mid + 1));
            c[t] = s * w;
            sum += c[t];
        }
        for (int t = 0; t < kTaps; ++t) h[p][t] = float(c[t] / sum);
    }
    return h;
}
double toLufs(double power) { return power > 0 ? -0.691 + 10 * std::log10(power) : -99; }
}

Loudness measureLoudness(const std::string &path, const std::atomic<bool> &cancel)
{
    Loudness out;
    Decoder dec;
    if (!dec.open(path)) return out;
    static const auto fir = phases();
    Biquad s1[2] = {shelf(), shelf()}, s2[2] = {highpass(), highpass()};
    std::array<float, kTaps * 2> hist[2]{};          // kétszer írt körpuffer: a szűrő mindig összefüggő ablakot lát
    int hp = 0;
    float peak = 0;
    constexpr int kHop = kRate / 10;                 // 100 ms; egy mérőblokk 400 ms, 75% átfedéssel
    std::vector<double> hops;
    double acc = 0;
    int inHop = 0;
    std::vector<float> buf(4096 * 2);
    for (;;) {
        if (cancel.load(std::memory_order_relaxed)) return out;
        const int n = dec.read(buf.data(), 4096);
        if (n <= 0) break;
        for (int i = 0; i < n; ++i) {
            hp = hp == 0 ? kTaps - 1 : hp - 1;
            for (int c = 0; c < 2; ++c) {
                const float x = buf[size_t(i) * 2 + c];
                const double k = s2[c].run(s1[c].run(x));
                acc += k * k;
                hist[c][hp] = hist[c][hp + kTaps] = x;
                peak = std::max(peak, std::fabs(x));
                // A túlmintavételezés csak ott számít, ahol a minták a csúcs közelében vannak.
                if (std::fabs(x) > peak * 0.5f) {
                    const float *w = hist[c].data() + hp;
                    for (int p = 0; p < kPhases; ++p) {
                        float y = 0;
                        for (int t = 0; t < kTaps; ++t) y += fir[p][t] * w[t];
                        peak = std::max(peak, std::fabs(y));
                    }
                }
            }
            if (++inHop == kHop) {
                hops.push_back(acc / kHop);
                acc = 0;
                inHop = 0;
            }
        }
    }
    if (inHop > 0 && hops.size() < 4) hops.push_back(acc / inHop);   // nagyon rövid elem
    if (hops.empty() || peak <= 0) return out;
    std::vector<double> blocks;
    if (hops.size() < 4) {
        double s = 0;
        for (double h : hops) s += h;
        blocks.push_back(s / double(hops.size()));
    } else {
        for (size_t i = 0; i + 4 <= hops.size(); ++i) blocks.push_back((hops[i] + hops[i + 1] + hops[i + 2] + hops[i + 3]) / 4);
    }
    auto gated = [&](double gate) {
        double s = 0;
        size_t n = 0;
        for (double b : blocks)
            if (toLufs(b) > gate) s += b, ++n;
        return n ? s / double(n) : 0.0;
    };
    const double abs = gated(-70);
    if (abs <= 0) return out;                        // végig csend
    out.lufs = toLufs(gated(std::max(-70.0, toLufs(abs) - 10)));
    out.peakDb = 20 * std::log10(peak);
    out.ok = true;
    return out;
}

double loudnessGain(const Loudness &m, double targetLufs, double maxPeakDb)
{
    if (!m.ok) return 0;
    const double g = std::min(targetLufs - m.lufs, maxPeakDb - m.peakDb);
    return std::round(std::clamp(g, -24.0, 20.0) * 10) / 10;
}
} // namespace eter
