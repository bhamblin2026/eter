#include "audio/VocalNet.h"

#include <algorithm>
#include <cmath>
#include <complex>
#include <cstring>
#include <mutex>

namespace eter {

namespace {

float half(uint16_t h)
{
    const int e = (h >> 10) & 31, m = h & 1023;
    float v;
    if (e == 0) v = std::ldexp(float(m), -24);
    else if (e == 31) v = 0.f;                              // végtelen vagy NaN: hibás fájl, nem használható súly
    else v = std::ldexp(float(m + 1024), e - 25);
    return h & 0x8000 ? -v : v;
}

struct Reader {
    const uint8_t *p, *end;
    bool ok = true;
    int i32()
    {
        if (end - p < 4) { ok = false; return 0; }
        const uint32_t v = uint32_t(p[0]) | uint32_t(p[1]) << 8 | uint32_t(p[2]) << 16 | uint32_t(p[3]) << 24;
        p += 4;
        return int(v);
    }
    int dim(int hi)
    {
        const int v = i32();
        if (v < 1 || v > hi) ok = false;
        return ok ? v : 1;
    }
    void floats(std::vector<float> &out, size_t n)
    {
        const size_t bytes = (n * 2 + 3) / 4 * 4;
        if (!ok || size_t(end - p) < bytes) { ok = false; return; }
        out.resize(n);
        for (size_t i = 0; i < n; ++i) out[i] = half(uint16_t(p[i * 2] | p[i * 2 + 1] << 8));
        p += bytes;
    }
};

// Csatorna × frekvencia × idő.
struct Tensor {
    int c = 0, f = 0, t = 0;
    std::vector<float> v;
    void size(int c_, int f_, int t_) { c = c_; f = f_; t = t_; v.assign(size_t(c) * size_t(f) * size_t(t), 0.f); }
    size_t plane() const { return size_t(f) * size_t(t); }
    float *ch(int i) { return v.data() + size_t(i) * plane(); }
    const float *ch(int i) const { return v.data() + size_t(i) * plane(); }
};

void activate(float *x, size_t n, int act)
{
    if (act == 1)
        for (size_t i = 0; i < n; ++i) x[i] = x[i] > 0.f ? x[i] : 0.f;
    else if (act == 2)
        for (size_t i = 0; i < n; ++i) x[i] = x[i] * (std::min(6.f, std::max(0.f, x[i] + 3.f)) * (1.f / 6.f));
}

void pointwise(const Tensor &a, Tensor &o, int out, const float *w, const float *b, int act)
{
    o.size(out, a.f, a.t);
    const size_t n = a.plane();
    constexpr size_t kBlock = 512;                          // egy darab minden csatornája elférjen a gyorsítótárban
    for (size_t s = 0; s < n; s += kBlock) {
        const size_t m = std::min(kBlock, n - s);
        for (int k = 0; k < out; ++k) {
            float *__restrict y = o.ch(k) + s;
            const float bias = b[k];
            for (size_t i = 0; i < m; ++i) y[i] = bias;
            const float *row = w + size_t(k) * size_t(a.c);
            int j = 0;
            for (; j + 4 <= a.c; j += 4) {
                const float *__restrict x0 = a.ch(j) + s, *__restrict x1 = a.ch(j + 1) + s;
                const float *__restrict x2 = a.ch(j + 2) + s, *__restrict x3 = a.ch(j + 3) + s;
                const float w0 = row[j], w1 = row[j + 1], w2 = row[j + 2], w3 = row[j + 3];
                for (size_t i = 0; i < m; ++i) y[i] += w0 * x0[i] + w1 * x1[i] + w2 * x2[i] + w3 * x3[i];
            }
            for (; j < a.c; ++j) {
                const float *__restrict x = a.ch(j) + s;
                const float w0 = row[j];
                for (size_t i = 0; i < m; ++i) y[i] += w0 * x[i];
            }
            activate(y, m, act);
        }
    }
}

// Csatornánkénti szűrő (depthwise); from: mindegyik kimenet ugyanabból a bemeneti csatornából számol (az első réteg).
void depthwise(const Tensor &a, Tensor &o, int out, int k, int sf, int st, const float *w, const float *b, int act, bool single)
{
    const int p = (k - 1) / 2;
    o.size(out, (a.f + 2 * p - k) / sf + 1, (a.t + 2 * p - k) / st + 1);
    const int pt = a.t + 2 * p;
    std::vector<float> pad(size_t(a.f + 2 * p) * size_t(pt), 0.f);
    for (int c = 0; c < out; ++c) {
        if (c == 0 || !single)
            for (int f = 0; f < a.f; ++f)
                std::memcpy(pad.data() + size_t(f + p) * size_t(pt) + p, a.ch(single ? 0 : c) + size_t(f) * size_t(a.t), size_t(a.t) * sizeof(float));
        const float *kw = w + size_t(c) * size_t(k * k);
        for (int f = 0; f < o.f; ++f) {
            float *__restrict y = o.ch(c) + size_t(f) * size_t(o.t);
            for (int t = 0; t < o.t; ++t) y[t] = b[c];
            for (int i = 0; i < k; ++i)
                for (int j = 0; j < k; ++j) {
                    const float *__restrict x = pad.data() + size_t(f * sf + i) * size_t(pt) + j;
                    const float g = kw[i * k + j];
                    if (st == 1)
                        for (int t = 0; t < o.t; ++t) y[t] += g * x[t];
                    else
                        for (int t = 0; t < o.t; ++t) y[t] += g * x[t * st];
                }
        }
        activate(o.ch(c), o.plane(), act);
    }
}

// A bemenet: 128 sávos logaritmikus mel-spektrogram, ahogy a háló tanult (előkiemelés, 25 ms Hann-ablak, 10 ms lépés,
// 512-es FFT, 0–7000 Hz, Kaldi-féle háromszögek a mel-skálán).
constexpr int kMel = 128, kFft = 512, kWin = 400, kHop = 160;

struct MelTables {
    float window[kFft] = {};
    std::complex<float> tw[kFft / 2];
    int rev[kFft];
    struct Band { int from = 0; std::vector<float> w; } band[kMel];
    MelTables()
    {
        const double pi = 3.14159265358979323846;
        for (int i = 0; i < kWin; ++i) window[(kFft - kWin) / 2 + i] = float(0.5 - 0.5 * std::cos(2 * pi * i / (kWin - 1)));
        for (int i = 0; i < kFft / 2; ++i) tw[i] = {float(std::cos(2 * pi * i / kFft)), float(-std::sin(2 * pi * i / kFft))};
        for (int i = 0; i < kFft; ++i) {
            int r = 0;
            for (int b = 0; b < 9; ++b) r |= (i >> b & 1) << (8 - b);
            rev[i] = r;
        }
        auto mel = [](double f) { return 1127.0 * std::log(1.0 + f / 700.0); };
        const double hi = mel(7000.0), step = hi / (kMel + 1);
        for (int m = 0; m < kMel; ++m) {
            const double l = m * step, c = (m + 1) * step, r = (m + 2) * step;
            for (int k = 0; k < kFft / 2; ++k) {
                const double x = mel(k * double(VocalNet::kRate16) / kFft);
                const double g = std::max(0.0, std::min((x - l) / (c - l), (r - x) / (r - c)));
                if (g <= 0) continue;
                if (band[m].w.empty()) band[m].from = k;
                band[m].w.push_back(float(g));
            }
        }
    }
};

void melSpectrogram(const float *pcm, Tensor &out)
{
    static const MelTables tab;
    const int n = VocalNet::kSamples - 1;
    std::vector<float> x(size_t(n + kFft));
    for (int i = 0; i < n; ++i) x[size_t(i + kFft / 2)] = pcm[i + 1] - 0.97f * pcm[i];
    for (int i = 1; i <= kFft / 2; ++i) {                   // tükrözött szélek
        x[size_t(kFft / 2 - i)] = x[size_t(kFft / 2 + i)];
        x[size_t(kFft / 2 + n - 1 + i)] = x[size_t(kFft / 2 + n - 1 - i)];
    }
    const int frames = n / kHop + 1;
    out.size(1, kMel, frames);
    std::complex<float> a[kFft];
    float power[kFft / 2];
    for (int t = 0; t < frames; ++t) {
        const float *s = x.data() + size_t(t) * kHop;
        for (int i = 0; i < kFft; ++i) a[tab.rev[i]] = {s[i] * tab.window[i], 0.f};
        for (int len = 2; len <= kFft; len <<= 1)
            for (int i = 0; i < kFft; i += len)
                for (int k = 0; k < len / 2; ++k) {
                    const std::complex<float> w = tab.tw[k * (kFft / len)], v = a[i + k + len / 2];
                    const float re = v.real() * w.real() - v.imag() * w.imag(), im = v.real() * w.imag() + v.imag() * w.real();
                    const std::complex<float> u = a[i + k];
                    a[i + k] = {u.real() + re, u.imag() + im};
                    a[i + k + len / 2] = {u.real() - re, u.imag() - im};
                }
        for (int k = 0; k < kFft / 2; ++k) power[k] = a[k].real() * a[k].real() + a[k].imag() * a[k].imag();
        for (int m = 0; m < kMel; ++m) {
            float e = 0.f;
            const auto &b = tab.band[m];
            for (size_t k = 0; k < b.w.size(); ++k) e += b.w[k] * power[size_t(b.from) + k];
            out.v[size_t(m) * size_t(frames) + size_t(t)] = (std::log(std::max(e, 1e-7f)) + 4.5f) / 5.f;
        }
    }
}

std::mutex g_mtx;
std::shared_ptr<const VocalNet> g_net;

} // namespace

std::shared_ptr<const VocalNet> VocalNet::load(const uint8_t *data, size_t size)
{
    if (!data || size < 12 || std::memcmp(data, "ETVN", 4) != 0) return nullptr;
    Reader r{data + 4, data + size};
    if (r.i32() != 1) return nullptr;
    const int n = r.dim(500);
    auto net = std::make_shared<VocalNet>();
    int ch = 1, f = kMel, t = kSamples / kHop;              // a rétegek illeszkedésének ellenőrzése
    std::vector<int> saved;
    for (int i = 0; i < n && r.ok; ++i) {
        Layer l;
        l.type = r.i32();
        if (l.type == 1 || l.type == 2) {
            l.in = ch;
            l.out = r.dim(4096);
            l.kernel = r.dim(9);
            l.strideF = r.dim(4);
            l.strideT = l.type == 1 ? l.strideF : r.dim(4);
            l.act = r.i32();
            if (l.kernel % 2 == 0 || (l.type == 2 && l.out != ch) || (l.type == 1 && ch != 1)) return nullptr;
            r.floats(l.w, size_t(l.out) * size_t(l.kernel * l.kernel));
            r.floats(l.b, size_t(l.out));
            ch = l.out;
            f = (f - 1) / l.strideF + 1;
            t = (t - 1) / l.strideT + 1;
        } else if (l.type == 3 || l.type == 7) {
            l.in = r.dim(4096);
            l.out = r.dim(4096);
            if (l.type == 3) l.act = r.i32();
            if (l.in != ch) return nullptr;
            r.floats(l.w, size_t(l.in) * size_t(l.out));
            r.floats(l.b, size_t(l.out));
            ch = l.out;
        } else if (l.type == 4) {
            l.in = r.dim(4096);
            l.out = r.dim(4096);
            if (l.in != ch) return nullptr;
            r.floats(l.w, size_t(l.in) * size_t(l.out));
            r.floats(l.b, size_t(l.out));
            r.floats(l.w2, size_t(l.in) * size_t(l.out));
            r.floats(l.b2, size_t(l.in));
        } else if (l.type == 5) {
            if (!saved.empty()) return nullptr;
            saved = {ch, f, t};
        } else if (l.type == 6) {
            if (saved != std::vector<int>{ch, f, t}) return nullptr;
            saved.clear();
        } else {
            return nullptr;
        }
        net->layers_.push_back(std::move(l));
    }
    if (!r.ok || r.p != r.end || net->layers_.empty() || net->layers_.back().type != 7 || ch != kClasses || f != 1 || t != kFrames) return nullptr;
    return net;
}

void VocalNet::run(const float *pcm, std::vector<float> &out) const
{
    Tensor a, o, keep;
    melSpectrogram(pcm, a);
    for (const Layer &l : layers_) {
        switch (l.type) {
        case 1:
        case 2:
            depthwise(a, o, l.out, l.kernel, l.strideF, l.strideT, l.w.data(), l.b.data(), l.act, l.type == 1);
            std::swap(a, o);
            break;
        case 3:
        case 7:
            pointwise(a, o, l.out, l.w.data(), l.b.data(), l.act);
            std::swap(a, o);
            break;
        case 4: {
            std::vector<float> m(size_t(l.in)), h(size_t(l.out));
            for (int c = 0; c < l.in; ++c) {
                double s = 0;
                const float *x = a.ch(c);
                for (size_t i = 0; i < a.plane(); ++i) s += x[i];
                m[size_t(c)] = float(s / double(a.plane()));
            }
            for (int k = 0; k < l.out; ++k) {
                float s = l.b[size_t(k)];
                for (int c = 0; c < l.in; ++c) s += l.w[size_t(k) * size_t(l.in) + size_t(c)] * m[size_t(c)];
                h[size_t(k)] = std::max(0.f, s);
            }
            for (int c = 0; c < l.in; ++c) {
                float s = l.b2[size_t(c)];
                for (int k = 0; k < l.out; ++k) s += l.w2[size_t(c) * size_t(l.out) + size_t(k)] * h[size_t(k)];
                const float g = 1.f / (1.f + std::exp(-s));
                float *x = a.ch(c);
                for (size_t i = 0; i < a.plane(); ++i) x[i] *= g;
            }
            break;
        }
        case 5: keep = a; break;
        case 6:
            for (size_t i = 0; i < a.v.size(); ++i) a.v[i] += keep.v[i];
            break;
        default: break;
        }
    }
    out.resize(size_t(kFrames) * kClasses);
    for (int t = 0; t < kFrames; ++t)
        for (int c = 0; c < kClasses; ++c) out[size_t(t) * kClasses + size_t(c)] = 1.f / (1.f + std::exp(-a.ch(c)[t]));
}

void VocalNet::setShared(std::shared_ptr<const VocalNet> net)
{
    std::lock_guard<std::mutex> lk(g_mtx);
    g_net = std::move(net);
}

std::shared_ptr<const VocalNet> VocalNet::shared()
{
    std::lock_guard<std::mutex> lk(g_mtx);
    return g_net;
}

} // namespace eter
