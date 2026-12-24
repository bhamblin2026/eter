// Időnyújtás: a tempó változtatása a hangmagasság megtartásával (SoundTouch, TDStretch), néhány százalékos eltéréshez.
// Sztereó, 48 kHz. A kimenet hossza pontosan a bemenet hossza / tempó: az eleje és a vége nem csúszik el.
#pragma once
#include <cstdint>
#include <memory>

namespace eter {

class Stretch {
public:
    Stretch();
    ~Stretch();
    void start(double tempo);                       // új szakasz: 1,02 = 2 %-kal gyorsabb
    void put(const float *stereo, int frames);
    void finish();                                  // nincs több bemenet: a maradék is kijön
    int receive(float *stereo, int maxFrames);      // ennyi képkocka került ki
    double tempo() const { return tempo_; }

private:
    struct Impl;
    std::unique_ptr<Impl> d_;
    double tempo_ = 1.0;
    int64_t in_ = 0, out_ = 0;
    bool done_ = false;
};

} // namespace eter
