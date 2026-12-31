// Ötsávos hangszínszabályzó egy kimeneten (48 kHz, sztereó): alsó polc 80 Hz, három harang (300 Hz, 1 kHz, 3,5 kHz),
// felső polc 10 kHz, sávonként ±12 dB. A kimenet eszköz saját hangszálán fut, a kiegyenlítés előtt.
// Az együtthatók az RBJ „Audio EQ Cookbook” képletei.
#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <complex>
#include <numbers>

namespace stream {

struct EqConfig {
    static constexpr int kBands = 5;
    static constexpr double kMaxDb = 12;
    static constexpr std::array<double, kBands> kFreq{80, 300, 1000, 3500, 10000};
    bool on = false;
    std::array<double, kBands> gain{};        // dB

    bool active() const { return on && std::any_of(gain.begin(), gain.end(), [](double g) { return std::fabs(g) > 0.05; }); }
    bool boosts() const { return on && std::any_of(gain.begin(), gain.end(), [](double g) { return g > 0.05; }); }
};

class Equalizer {
public:
    // A szűrők állapota megmarad, így a csúszka mozgatása lejátszás közben sem kattan.
    void configure(const EqConfig &c)
    {
        cfg_ = c;
        for (int i = 0; i < EqConfig::kBands; ++i) f_[i] = design(i, c.on ? c.gain[i] : 0);
    }
    bool active() const { return cfg_.active(); }
    void reset() { z_ = {}; }
    void process(float *stereo, int frames)
    {
        for (int i = 0; i < frames * 2; ++i) {
            double x = stereo[i];
            for (int b = 0; b < EqConfig::kBands; ++b) {
                const Coef &c = f_[b];
                double *z = z_[i & 1][b].data();
                const double y = c.b0 * x + z[0];
                z[0] = c.b1 * x - c.a1 * y + z[1];
                z[1] = c.b2 * x - c.a2 * y;
                x = y;
            }
            stereo[i] = float(x);
        }
    }
    // A görbéhez: az eredő erősítés dB-ben a megadott frekvencián.
    static double responseDb(const EqConfig &c, double hz)
    {
        const std::complex<double> z = std::polar(1.0, -2 * std::numbers::pi * hz / 48000.0);
        double db = 0;
        for (int i = 0; i < EqConfig::kBands; ++i) {
            const Coef f = design(i, c.gain[i]);
            db += 20 * std::log10(std::abs((f.b0 + f.b1 * z + f.b2 * z * z) / (1.0 + f.a1 * z + f.a2 * z * z)));
        }
        return db;
    }

private:
    struct Coef { double b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0; };
    static Coef design(int band, double db)
    {
        const double A = std::pow(10.0, std::clamp(db, -EqConfig::kMaxDb, EqConfig::kMaxDb) / 40.0);
        const double w = 2 * std::numbers::pi * EqConfig::kFreq[band] / 48000.0, cw = std::cos(w), sw = std::sin(w);
        double b0, b1, b2, a0, a1, a2;
        if (band == 0 || band == EqConfig::kBands - 1) {          // polc (meredekség: 1)
            const double k = 2 * std::sqrt(A) * sw / 2 * std::sqrt(2.0), s = band == 0 ? 1 : -1;
            b0 = A * ((A + 1) - s * (A - 1) * cw + k);
            b1 = s * 2 * A * ((A - 1) - s * (A + 1) * cw);
            b2 = A * ((A + 1) - s * (A - 1) * cw - k);
            a0 = (A + 1) + s * (A - 1) * cw + k;
            a1 = -s * 2 * ((A - 1) + s * (A + 1) * cw);
            a2 = (A + 1) + s * (A - 1) * cw - k;
        } else {                                                  // harang, Q = 0,9
            const double al = sw / (2 * 0.9);
            b0 = 1 + al * A;
            b1 = -2 * cw;
            b2 = 1 - al * A;
            a0 = 1 + al / A;
            a1 = -2 * cw;
            a2 = 1 - al / A;
        }
        return {b0 / a0, b1 / a0, b2 / a0, a1 / a0, a2 / a0};
    }

    EqConfig cfg_;
    std::array<Coef, EqConfig::kBands> f_{};
    std::array<std::array<std::array<double, 2>, EqConfig::kBands>, 2> z_{};
};

} // namespace stream
