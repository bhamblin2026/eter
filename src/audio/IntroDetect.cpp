// Intró-felismerés: hol kezdődik a tartós ének. A döntést az énekfelismerő háló hozza (VocalNet), a pontos helyet a hang
// változása adja a közelében (hangindítás az ének sávjában).
#include "audio/Analysis.h"
#include "audio/Decoder.h"
#include "audio/VocalNet.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <vector>

namespace eter {

namespace {

constexpr int kFps = VocalNet::kFps;
constexpr int kStep = 125;                                  // az ablakok 5 mp-enként követik egymást (felezve átfednek)
constexpr int kPerFrame = VocalNet::kRate16 / kFps;         // 640 minta

// Folyamatos olvasás 16 kHz-en, mono (a háló bemenete); 48 kHz-ről szűrve ritkít.
class Mono16 {
public:
    explicit Mono16(Decoder &d) : dec_(d), buf_(size_t(4096) * 2)
    {
        double sum = 0;
        for (int i = 0; i < kTaps; ++i) {                   // aluláteresztő: 7,3 kHz, Blackman-ablak
            const double x = i - (kTaps - 1) / 2.0, w = 2 * 3.14159265358979323846 * 7300.0 / kRate;
            const double a = 2 * 3.14159265358979323846 * i / (kTaps - 1);
            const double s = (std::abs(x) < 1e-9 ? w : std::sin(w * x) / x) * (0.42 - 0.5 * std::cos(a) + 0.08 * std::cos(2 * a));
            h_[size_t(i)] = float(s);
            sum += s;
        }
        for (float &v : h_) v = float(v / sum);
        in_.assign((kTaps - 1) / 2, 0.f);
    }
    // Legalább `want` mintáig olvas (összesen); hamis, ha vége a fájlnak vagy megszakították.
    bool fill(size_t want, const std::atomic<bool> &cancel)
    {
        while (out.size() < want) {
            if (cancel.load()) return false;
            const int n = end_ ? 0 : dec_.read(buf_.data(), 4096);
            if (n <= 0) {
                if (end_) return false;
                end_ = true;
                in_.insert(in_.end(), kTaps / 2, 0.f);
            }
            for (int i = 0; i < n; ++i) in_.push_back(0.5f * (buf_[size_t(i) * 2] + buf_[size_t(i) * 2 + 1]));
            size_t p = 0;
            for (; p + kTaps <= in_.size(); p += 3) {
                float s = 0.f;
                for (int i = 0; i < kTaps; ++i) s += h_[size_t(i)] * in_[p + size_t(i)];
                out.push_back(s);
            }
            in_.erase(in_.begin(), in_.begin() + long(p));
        }
        return true;
    }
    std::vector<float> out;

private:
    static constexpr int kTaps = 95;
    Decoder &dec_;
    std::vector<float> buf_, in_;
    std::array<float, kTaps> h_{};
    bool end_ = false;
};

double mean(const std::vector<float> &v, int a, int b)
{
    a = std::max(0, a);
    b = std::min(int(v.size()), b);
    if (b <= a) return 0;
    double s = 0;
    for (int i = a; i < b; ++i) s += v[size_t(i)];
    return s / (b - a);
}

double percentile(const std::vector<float> &v, int a, int b, double p)
{
    a = std::max(0, a);
    b = std::min(int(v.size()), b);
    if (b <= a) return 0;
    std::vector<float> x(v.begin() + a, v.begin() + b);
    const size_t k = std::min(x.size() - 1, size_t(p * double(x.size())));
    std::nth_element(x.begin(), x.begin() + long(k), x.end());
    return x[k];
}

struct Onset {
    int frame = -1;          // az ének kezdete (keret)
    double plateau = 0;      // mekkora az énekjelzés utána
    double before = 0;       // és előtte
};

// Az első tartós ének az éneksorban (sm: simított görbe). A küszöb a szám saját énekszintjéhez igazodik.
Onset findOnset(const std::vector<float> &sm, double need, int from)
{
    Onset o;
    const int n = int(sm.size()), W = 3 * kFps;
    int t = from;
    double run = mean(sm, t, t + W);
    for (; t + W <= n; ++t) {
        if (t > from) run += (sm[size_t(t + W - 1)] - sm[size_t(t - 1)]) / W;
        if (run >= need) break;
    }
    if (t + W > n) return o;
    o.plateau = percentile(sm, t, t + 8 * kFps, 0.7);
    int p = t;
    while (p < n - 1 && sm[size_t(p)] < 0.6 * o.plateau) ++p;
    // Visszafelé a jelzés aljáig; rövid (levegővétel, sorköz) szünetet átlép, ha előtte legalább fél mp ének van.
    const double lo = std::max(0.15, 0.45 * o.plateau);
    const int gapMax = int(0.8 * kFps), island = kFps / 2;
    int at = p;
    while (at > 0 && sm[size_t(at - 1)] >= lo) --at;
    for (;;) {
        int g = at;
        while (g > 0 && at - g < gapMax && sm[size_t(g - 1)] < lo) --g;
        if (g <= 0 || sm[size_t(g - 1)] < lo) break;
        int s = g;
        while (s > 0 && sm[size_t(s - 1)] >= lo) --s;
        if (g - s < island) break;
        at = s;
    }
    o.frame = at;
    o.before = mean(sm, at - 5 * kFps, at - kFps / 2);
    return o;
}

// A pontos indulás: a legnagyobb energia-növekedés az ének sávjában (300–3400 Hz, négy részsáv) a jelzett hely körül.
// A háló jelzése kissé elkent (±0,3 mp), ezért a közelebbi indítás előnyben van. Mintában adja vissza.
size_t refine(const std::vector<float> &pcm, size_t at, double *strength)
{
    constexpr int hop = 160;                                // 10 ms
    const double lo[] = {300, 600, 1100, 1900}, hi[] = {600, 1100, 1900, 3400};
    const long a = std::max(0L, long(at) - VocalNet::kRate16 * 3 / 2), b = std::min(long(pcm.size()), long(at) + VocalNet::kRate16);
    const int n = int((b - a) / hop);
    if (n < 40) return at;
    std::vector<double> flux(size_t(n), 0.0);
    for (int band = 0; band < 4; ++band) {
        // Másodfokú sáváteresztő szűrő (RBJ), majd 10 ms-os energia.
        const double f0 = std::sqrt(lo[band] * hi[band]), w0 = 2 * 3.14159265358979323846 * f0 / VocalNet::kRate16;
        const double alpha = std::sin(w0) * (hi[band] - lo[band]) / f0 / 2, a0 = 1 + alpha;
        const double b0 = alpha / a0, a1 = -2 * std::cos(w0) / a0, a2 = (1 - alpha) / a0;
        double x1 = 0, x2 = 0, y1 = 0, y2 = 0;
        std::vector<double> e(static_cast<size_t>(n), 0.0);
        for (int i = 0; i < n * hop; ++i) {
            const double x = pcm[size_t(a + i)], y = b0 * x - b0 * x2 - a1 * y1 - a2 * y2;
            x2 = x1; x1 = x; y2 = y1; y1 = y;
            e[size_t(i / hop)] += y * y;
        }
        for (double &v : e) v = 10 * std::log10(v / hop + 1e-7);
        for (int i = 12; i + 12 <= n; ++i) {
            double after = 0, bef = 0;
            for (int k = 0; k < 12; ++k) {
                after += e[size_t(i + k)];
                bef += e[size_t(i - 1 - k)];
            }
            flux[size_t(i)] += std::max(0.0, after - bef) / 12 / 4;
        }
    }
    const double c = double(long(at) - a) / hop;
    double best = 0;
    int bi = -1;
    for (int i = 12; i + 12 <= n; ++i) {
        const double d = (i - c) / 30.0, s = flux[size_t(i)] * std::exp(-0.5 * d * d);
        if (s > best) {
            best = s;
            bi = i;
        }
    }
    if (strength) *strength = bi < 0 ? 0 : flux[size_t(bi)];
    if (bi < 0 || flux[size_t(bi)] < 1.5) return at;        // nincs hallható indítás: marad a háló jelzése
    return size_t(a + long(bi) * hop);
}

} // namespace

IntroEstimate estimateIntro(const std::string &path, double bpm, const std::atomic<bool> &cancel, std::string *debug)
{
    IntroEstimate r;
    const std::shared_ptr<const VocalNet> net = VocalNet::shared();
    if (!net) {
        r.ms = estimateIntroMs(path, bpm, cancel, debug);
        r.confidence = r.ms > 0 ? 30 : 0;                   // a régi módszer eredménye mindig ellenőrizendő
        r.vocal = r.ms > 0;
        return r;
    }
    r.byModel = true;
    Decoder dec;
    if (!dec.open(path)) return r;
    const int64_t dur = dec.durationFrames();
    if (dur < int64_t(kRate) * 15) return r;                // túl rövid (jingle, sweeper)
    const int limit = int(std::min<int64_t>(int64_t(kRate) * 180, dur * 3 / 4) * kFps / kRate);

    Mono16 in(dec);
    std::vector<float> sing, talk, weight, o;
    auto smooth = [](const std::vector<float> &v, int n) {
        std::vector<float> s(static_cast<size_t>(n));
        for (int i = 0; i < n; ++i) s[size_t(i)] = float(mean(v, i - 5, std::min(n, i + 6)));
        return s;
    };
    Onset found, spoken;
    std::vector<float> sm, st;
    bool more = true;
    for (int k = 0; more && k < limit; k += kStep) {
        const size_t start = size_t(k) * kPerFrame;
        more = in.fill(start + VocalNet::kSamples, cancel);
        if (cancel.load()) return {};
        const int have = int(in.out.size() / kPerFrame);
        std::vector<float> pad;
        const float *x = in.out.data() + start;
        if (!more) {                                        // a fájl vége: csenddel kiegészítve
            if (in.out.size() <= start) break;
            pad.assign(in.out.begin() + long(start), in.out.end());
            pad.resize(VocalNet::kSamples, 0.f);
            x = pad.data();
        }
        net->run(x, o);
        sing.resize(size_t(k + VocalNet::kFrames), 0.f);
        talk.resize(sing.size(), 0.f);
        weight.resize(sing.size(), 0.f);
        for (int t = 0; t < VocalNet::kFrames; ++t) {
            const float *q = o.data() + size_t(t) * VocalNet::kClasses;
            float s = 0.f;
            for (int c = VocalNet::FemaleSinging; c <= VocalNet::SyntheticSinging; ++c) s += q[c];
            const float g = float(std::min(t + 1, VocalNet::kFrames - t));   // az ablak széle bizonytalanabb
            sing[size_t(k + t)] += g * std::min(1.f, s);
            talk[size_t(k + t)] += g * std::max({q[VocalNet::Speech], q[VocalNet::FemaleSpeech], q[VocalNet::MaleSpeech]});
            weight[size_t(k + t)] += g;
        }
        const int ready = std::min(have, more ? k + kStep : k + VocalNet::kFrames);   // eddig végleges
        for (int t = k; t < ready; ++t) {
            sing[size_t(t)] /= weight[size_t(t)];
            talk[size_t(t)] /= weight[size_t(t)];
        }
        sm = smooth(sing, ready);
        found = findOnset(sm, 0.25, 0);
        if (found.frame >= 0 && (found.frame + 9 * kFps <= ready || !more)) break;
        if (more) continue;
    }
    if (sm.empty()) return r;
    if (found.frame >= limit) found = {};
    st = smooth(talk, int(sm.size()));
    spoken = findOnset(st, 0.35, 0);
    if (spoken.frame >= limit) spoken = {};
    char line[240] = "no sustained singing";
    if (found.frame < 0 && spoken.frame < 0) {
        if (debug) {
            std::snprintf(line, sizeof line, "no sustained singing (peak %.2f)", sm.empty() ? 0.0 : double(*std::max_element(sm.begin(), sm.end())));
            *debug = line;
        }
        r.confidence = 100;
        return r;
    }
    const bool onlyTalk = found.frame < 0;
    const Onset &use = onlyTalk ? spoken : found;
    r.vocal = true;
    double strength = 0;
    const size_t coarse = size_t(use.frame) * kPerFrame;
    const size_t exact = refine(in.out, coarse, &strength);
    const int64_t ms = int64_t(exact) * 1000 / VocalNet::kRate16;
    // Bizonyosság: mennyire erős a jelzés az ének alatt, mennyire tiszta előtte, és nincs-e közben beszéd.
    double conf = 100 * std::clamp((use.plateau - 0.2) / 0.3, 0.0, 1.0) * std::clamp(1.25 - 1.6 * use.before / std::max(0.05, use.plateau), 0.0, 1.0);
    if (onlyTalk || (spoken.frame >= 0 && spoken.frame + kFps < found.frame)) conf = std::min(conf, 40.0);
    r.confidence = int(std::lround(conf));
    if (ms >= 1000) r.ms = ms;                              // az elején már énekelnek: nincs intró
    if (debug) {
        std::snprintf(line, sizeof line, "%s at %.2f s (model %.2f), level %.2f, before %.2f, onset %.1f dB, confidence %d",
                      onlyTalk ? "speech" : "singing", double(ms) / 1000.0, use.frame / double(kFps), use.plateau, use.before, strength, r.confidence);
        *debug = line;
    }
    return r;
}

} // namespace eter
