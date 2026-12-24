#include "Stretch.h"

#include "TDStretch.h"

#include <algorithm>
#include <cmath>
#include <vector>

namespace eter {

struct Stretch::Impl {
    std::unique_ptr<soundtouch::TDStretch> td{soundtouch::TDStretch::newInstance()};
};

Stretch::Stretch() : d_(std::make_unique<Impl>())
{
    d_->td->setChannels(2);
    // Zenéhez, kis eltéréshez: 82 ms-os szakaszok, 14 ms-os keresés, 12 ms-os átúsztatás (rövid, éles hangoknál sincs „dadogás”).
    d_->td->setParameters(48000, 82, 14, 12);
}

Stretch::~Stretch() = default;

void Stretch::start(double tempo)
{
    tempo_ = std::clamp(tempo, 0.8, 1.25);
    d_->td->clear();
    d_->td->setTempo(tempo_);
    in_ = out_ = 0;
    done_ = false;
}

void Stretch::put(const float *stereo, int frames)
{
    if (frames <= 0 || done_) return;
    in_ += frames;
    d_->td->putSamples(stereo, uint32_t(frames));
}

void Stretch::finish()
{
    if (done_) return;
    done_ = true;
    // A feldolgozó csak teljes szakaszt ad ki: csenddel tolja ki a végét, a többlet a receive()-ben kimarad.
    const std::vector<float> zero(4096 * 2, 0.f);
    const int64_t want = std::llround(double(in_) / tempo_);
    for (int i = 0; i < 64 && out_ + int64_t(d_->td->numSamples()) < want; ++i) d_->td->putSamples(zero.data(), 4096);
}

int Stretch::receive(float *stereo, int maxFrames)
{
    int64_t n = std::min<int64_t>(maxFrames, d_->td->numSamples());
    if (done_) n = std::min<int64_t>(n, std::llround(double(in_) / tempo_) - out_);
    if (n <= 0) return 0;
    const int got = int(d_->td->receiveSamples(stereo, uint32_t(n)));
    out_ += got;
    return got;
}

} // namespace eter
