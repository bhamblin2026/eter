#include "core/Diag.h"
#include "Source.h"
#include "Stretch.h"

#include <algorithm>
#include <chrono>
#include <cmath>

namespace eter {

Source::Source() : ring_(static_cast<size_t>(kRingFrames) * kChannels, 0.f) {}

Source::~Source() { stopThread(); }

void Source::stopThread()
{
    playing_.store(false);
    quit_.store(true);
    if (stream_) stream_->abort();       // a stream olvasása ne tartsa fel a szálat
    if (thread_.joinable()) thread_.join();
    quit_.store(false);
}

static std::mutex g_gainMx;
static std::function<float(const std::string &)> g_gainLookup;
void Source::setGainLookup(std::function<float(const std::string &)> f)
{
    std::lock_guard<std::mutex> lk(g_gainMx);
    g_gainLookup = std::move(f);
}
float Source::gainFor(const std::string &path)
{
    std::lock_guard<std::mutex> lk(g_gainMx);
    return g_gainLookup ? g_gainLookup(path) : 1.f;
}

bool Source::load(const std::string &path, std::string *err)
{
    unload();
    end_.store(0);
    loop_.store(false);
    loopTo_.store(0);
    if (isLineUrl(path)) {
        if (!lineOpener_) {
            if (err) *err = "line";
            return false;
        }
        std::string e;
        feed_ = lineOpener_(lineDevice(path), &e);
        if (!feed_) {
            if (err) *err = e.empty() ? std::string("line") : e;
            return false;
        }
        path_ = path;
        duration_.store(0);
    } else if (isStreamUrl(path)) {
        stream_ = openStreamInput(path);
        if (!stream_) {
            if (err) *err = "stream";
            return false;
        }
        openPending_.store(true);
        path_ = path;
        duration_.store(0);
    } else {
        if (!dec_.open(path, err)) return false;
        path_ = path;
        title_ = dec_.title();
        artist_ = dec_.artist();
        duration_.store(dec_.durationFrames());
    }
    {
        std::lock_guard<std::mutex> lk(ringMtx_);
        wr_.store(0);
        rd_.store(0);
        pos_.store(0);
        env_.clear();                    // az előző elem görbéje nem öröklődik
        posFrac_ = 0;
        itemGain_.store(gainFor(path_));
        itemGainNow_ = itemGain_.load();
    }
    tempo_.store(1.0);
    decodedEof_.store(false);
    flushPending_.store(false);
    seekReq_.store(-1);
    finished_.store(false);
    fadeTotal_.store(0);
    fadeLeft_.store(0);
    loaded_.store(true);
    thread_ = std::thread(&Source::decodeLoop, this);
    return true;
}

void Source::unload()
{
    stopThread();
    loaded_.store(false);
    dec_.close();
    stream_.reset();
    feed_.reset();                       // a bemeneti eszközt a hangmotor zárja be
    openPending_.store(false);
    streamStarted_ = false;
    path_.clear();
    title_.clear();
    artist_.clear();
    duration_.store(0);
    end_.store(0);
    pos_.store(0);
    finished_.store(false);
    fadeTotal_.store(0);
    duck_.store(1.f);
    duckNow_ = 1.f;
    {
        std::lock_guard<std::mutex> lk(ringMtx_);
        env_.clear();
    }
    peakL_.store(0.f);
    peakR_.store(0.f);
}

float fadeGain(FadeCurve curve, float from, float to, float p)
{
    p = std::clamp(p, 0.f, 1.f);
    switch (curve) {
    case FadeCurve::Linear: return from + (to - from) * p;
    case FadeCurve::SCurve: return from + (to - from) * (p * p * (3.f - 2.f * p));
    case FadeCurve::Log: {
        // dB-ben egyenletes: a fül számára egyenletes halkulás; −60 dB alatt csendnek számít.
        const float a = 20.f * std::log10(std::max(from, 0.001f));
        const float b = 20.f * std::log10(std::max(to, 0.001f));
        if (p >= 1.f) return to;
        return std::pow(10.f, (a + (b - a) * p) / 20.f);
    }
    default: return from + (to - from) * (p * (2.f - p));
    }
}

void Source::play(int fadeInMs, float fromGain, FadeCurve curve)
{
    if (!loaded_.load()) return;
    fadeTotal_.store(0);
    fadeLeft_.store(0);
    if (fadeInMs > 0) {
        const int64_t frames = std::max<int64_t>(1, static_cast<int64_t>(fadeInMs) * kRate / 1000);
        fadeFrom_.store(fromGain);
        fadeTo_.store(1.f);
        fadeCurve_.store(static_cast<int>(curve));
        fadeStops_.store(false);
        fadeLeft_.store(frames);
        fadeTotal_.store(frames);
    }
    finished_.store(false);
    if (stream_ && !streamStarted_) {
        // Élő stream első indítása: a betöltés óta dekódolt (régi) hang kimarad, az élő adáshoz közel indul.
        streamStarted_ = true;
        stream_->setPlaying(true);
        seek(0);
    }
    playing_.store(true);
    if (stream_) stream_->setPlaying(true);
}

void Source::pause()
{
    playing_.store(false);
    if (stream_) stream_->setPlaying(false);
}

void Source::stop()
{
    playing_.store(false);
    fadeTotal_.store(0);
    seek(0);
}

void Source::seek(int64_t frame)
{
    if (!loaded_.load()) return;
    const int64_t dur = duration_.load();
    if (dur > 0) frame = std::min(frame, dur);
    frame = std::max<int64_t>(0, frame);
    flushPending_.store(true);
    seekReq_.store(frame);
}

void Source::fadeOutAndStop(int ms, FadeCurve curve)
{
    if (!playing_.load()) return;
    const int64_t frames = std::max<int64_t>(1, static_cast<int64_t>(ms) * kRate / 1000);
    fadeTotal_.store(0);                 // egy esetleg még futó beúsztatás leállítása
    fadeFrom_.store(1.f);
    fadeTo_.store(0.f);
    fadeCurve_.store(static_cast<int>(curve));
    fadeStops_.store(true);
    fadeLeft_.store(frames);
    fadeTotal_.store(frames);
}

bool Source::setTempo(double tempo)
{
    tempo = std::clamp(tempo, 0.9, 1.1);
    if (std::fabs(tempo - 1.0) < 0.0005) tempo = 1.0;
    if (!loaded_.load() || playing_.load() || stream_ || feed_) return false;
    if (tempo == tempo_.load()) return true;
    const int64_t at = position();
    flushPending_.store(true);
    tempo_.store(tempo);
    seekReq_.store(at);                  // a már dekódolt rész újra készül, az új tempóval
    return true;
}

bool Source::setLoop(int64_t from)
{
    if (!loaded_.load() || playing_.load() || stream_ || feed_ || tempo_.load() != 1.0) return false;
    from = std::max<int64_t>(0, from);
    const int64_t to = playEnd();
    if (to > 0 && to - from < kRate / 20) return false;          // 50 ms alatt nincs értelme
    loopFrom_.store(from);
    loopTo_.store(end_.load() > 0 && end_.load() <= to ? end_.load() : 0);
    flushPending_.store(true);
    loop_.store(true);
    seekReq_.store(from);                // a már dekódolt rész újra készül, a vége után az elejével
    return true;
}

int64_t Source::position() const
{
    const int64_t s = seekReq_.load();
    return s >= 0 ? s : pos_.load();
}

void Source::takePeaks(float &l, float &r)
{
    l = peakL_.exchange(0.f);
    r = peakR_.exchange(0.f);
}

// Vonalbemenet: a bemenet jele kerül a körpufferbe. Adás előtt csak a legutóbbi kb. 0,2 mp marad meg (az indítás élő
// legyen, ne a betöltés óta gyűlt hang). A bemenet és a kimenet órája kicsit eltérhet: ha a puffer 0,5 mp fölé nő,
// a többlet kimarad (óránként legfeljebb egy-két apró ugrás); ha kiürül, csend szól, amíg jön adat. A tervezett hossz
// végén (duration) a forrás véget ér; 0 = amíg meg nem állítják.
void Source::lineLoop()
{
    constexpr int kChunk = 960;                 // 20 ms
    constexpr int64_t kKeep = kRate / 5, kMax = kRate / 2;
    std::vector<float> tmp(kChunk * kChannels);
    {
        std::vector<float> junk(kRate * kChannels);   // ami a betöltés előtt a bemeneten gyűlt, kimarad
        while (feed_->read(junk.data(), kRate) > 0) {}
    }
    while (!quit_.load()) {
        const int64_t s = seekReq_.load();
        if (s >= 0) {
            {
                std::lock_guard<std::mutex> lk(ringMtx_);
                rd_.store(wr_.load());
                pos_.store(s);
                decodedEof_.store(false);
            }
            int64_t expected = s;
            if (seekReq_.compare_exchange_strong(expected, -1)) flushPending_.store(false);
            continue;
        }
        if (decodedEof_.load()) {
            feed_->read(tmp.data(), kChunk);     // a bemenet ürítése (ne gyűljön)
            std::this_thread::sleep_for(std::chrono::milliseconds(10));
            continue;
        }
        const int n = feed_->read(tmp.data(), kChunk);
        if (n <= 0) {
            std::this_thread::sleep_for(std::chrono::milliseconds(4));
            continue;
        }
        const int64_t w = wr_.load();
        for (int i = 0; i < n; ++i) {
            const size_t idx = static_cast<size_t>((w + i) % kRingFrames) * kChannels;
            ring_[idx] = tmp[i * 2];
            ring_[idx + 1] = tmp[i * 2 + 1];
        }
        wr_.store(w + n);
        const bool on = playing_.load();
        const int64_t fill = wr_.load() - rd_.load();
        if ((!on && fill > kKeep) || (on && fill > kMax)) {
            std::lock_guard<std::mutex> lk(ringMtx_);
            rd_.store(wr_.load() - kKeep);       // a hangszál ilyenkor nem olvas (a zár nálunk)
        }
        const int64_t dur = duration_.load();
        if (on && dur > 0 && pos_.load() + (wr_.load() - rd_.load()) >= dur) decodedEof_.store(true);
    }
}

void Source::decodeLoop()
{
    if (feed_) {
        lineLoop();
        return;
    }
    constexpr int kChunk = 2048;
    std::vector<float> tmp(kChunk * kChannels);
    if (openPending_.exchange(false)) {
        // Stream: kapcsolódás és formátum-felismerés itt, a dekódoló szálon.
        if (!dec_.openStream(stream_)) decodedEof_.store(true);
    }
    std::unique_ptr<Stretch> stretch;           // csak nyújtott elemnél
    bool stretching = false, inputEnd = false;
    int64_t at = 0;                             // a következő dekódolt képkocka helye a fájlban (ismétlésnél)
    bool fresh = false;                         // a kör eleje óta még nem jött hang
    while (!quit_.load()) {
        const int64_t s = seekReq_.load();
        if (s >= 0) {
            {
                std::lock_guard<std::mutex> lk(ringMtx_);
                wr_.store(0);
                rd_.store(0);
                pos_.store(s);
                posFrac_ = 0;
                decodedEof_.store(false);
            }
            const double tempo = tempo_.load();
            stretching = tempo != 1.0;
            inputEnd = false;
            if (stretching) {
                if (!stretch) stretch = std::make_unique<Stretch>();
                stretch->start(tempo);
            }
            dec_.seek(s);
            at = s;
            fresh = true;
            // Ha közben újabb pozicionálás érkezett, azt a következő körben kezeljük.
            int64_t expected = s;
            if (seekReq_.compare_exchange_strong(expected, -1))
                flushPending_.store(false);
            continue;
        }

        const int64_t space = kRingFrames - (wr_.load() - rd_.load());
        if (space >= kChunk && !decodedEof_.load()) {
            const bool loop = loop_.load();
            int want = kChunk;
            if (const int64_t to = loopTo_.load(); loop && to > 0) want = int(std::clamp<int64_t>(to - at, 0, kChunk));
            int n = stretching ? stretch->receive(tmp.data(), kChunk) : want > 0 ? dec_.read(tmp.data(), want) : 0;
            if (loop) {
                if (n <= 0 && !fresh) {                       // a kör vége: folytatás az elejéről, a pufferben szünet nélkül
                    if (loopTo_.load() <= 0 || at < loopTo_.load()) loopTo_.store(at);
                    at = loopFrom_.load();
                    dec_.seek(at);
                    fresh = true;
                    continue;
                }
                if (n > 0) {
                    at += n;
                    fresh = false;
                }
            }
            if (stretching && n <= 0 && !inputEnd) {
                const int got = dec_.read(tmp.data(), kChunk);
                if (got > 0) {
                    stretch->put(tmp.data(), got);
                } else {
                    stretch->finish();
                    inputEnd = true;
                }
                continue;
            }
            if (n <= 0) {
                decodedEof_.store(true);
                continue;
            }
            // Egy író, egy olvasó: az írás nem zárol, így nem akasztja meg a hangszálat.
            // (A puffer ürítése ugyanezen a szálon történik, ezért nem ütközhet vele.)
            const int64_t w = wr_.load();
            for (int i = 0; i < n; ++i) {
                const size_t idx = static_cast<size_t>((w + i) % kRingFrames) * kChannels;
                ring_[idx] = tmp[i * 2];
                ring_[idx + 1] = tmp[i * 2 + 1];
            }
            wr_.store(w + n);
        } else {
            std::this_thread::sleep_for(std::chrono::milliseconds(4));
        }
    }
}

void Source::setEnvelope(const std::vector<std::pair<int64_t, float>> &points)
{
    std::lock_guard<std::mutex> lk(ringMtx_);
    env_ = points;
}

// A görbe értéke (lineáris erősítés) a megadott helyen; két pont között dB-ben egyenletes átmenet.
float Source::envAt(int64_t frame) const
{
    if (env_.empty()) return 1.f;
    if (frame <= env_.front().first) return env_.front().second;
    if (frame >= env_.back().first) return env_.back().second;
    const auto it = std::lower_bound(env_.begin(), env_.end(), frame,
                                     [](const std::pair<int64_t, float> &p, int64_t f) { return p.first < f; });
    const auto &b = *it, &a = *(it - 1);
    const float t = b.first > a.first ? float(frame - a.first) / float(b.first - a.first) : 1.f;
    const float floor = 1e-4f;                       // −80 dB: a csend is simán közelíthető
    const float la = std::log(std::max(a.second, floor)), lb = std::log(std::max(b.second, floor));
    const float g = std::exp(la + (lb - la) * t);
    return g <= floor * 1.01f ? 0.f : g;
}

void Source::mixInto(float *out, int frames, float *pre)
{
    if (!playing_.load(std::memory_order_relaxed) || flushPending_.load(std::memory_order_relaxed))
        return;
    std::unique_lock<std::mutex> lk(ringMtx_, std::try_to_lock);
    // Akadás a diagnosztikának: szól, a fájl még nem ért véget, mégsem volt elég adat (vagy a puffer épp foglalt). Az
    // indulás első fél másodpercét nem számoljuk (ott a puffer még töltődhet).
    const bool counts = !feed_ && pos_.load(std::memory_order_relaxed) > kRate / 2 && !decodedEof_.load(std::memory_order_relaxed);
    if (!lk.owns_lock()) {
        if (counts) diag::audioUnderrun();
        return;
    }

    const int64_t r = rd_.load();
    const int64_t avail = wr_.load() - r;
    int n = static_cast<int>(std::min<int64_t>(frames, avail));
    if (n < frames && counts) diag::audioUnderrun();
    // A beállított vég: a hátralévő minták a kimeneten (nyújtásnál a tempó szerint).
    constexpr int64_t kEndRamp = kRate / 100;
    const int64_t endAt = end_.load(std::memory_order_relaxed), nowAt = pos_.load(std::memory_order_relaxed);
    const bool looped = loop_.load(std::memory_order_relaxed);
    const int64_t endLeft = !looped && endAt > nowAt ? std::max<int64_t>(1, int64_t(double(endAt - nowAt) / tempo_.load(std::memory_order_relaxed))) : -1;
    const bool endHere = endLeft >= 0 && endLeft <= n;
    if (endHere) n = static_cast<int>(endLeft);

    const float gain = gain_.load(std::memory_order_relaxed);
    const float master = master_.load(std::memory_order_relaxed);
    const int64_t fadeTotal = fadeTotal_.load(std::memory_order_relaxed);
    int64_t fadeLeft = fadeLeft_.load(std::memory_order_relaxed);
    const float fadeFrom = fadeFrom_.load(std::memory_order_relaxed);
    const float fadeTo = fadeTo_.load(std::memory_order_relaxed);
    const FadeCurve curve = static_cast<FadeCurve>(fadeCurve_.load(std::memory_order_relaxed));
    const bool fadeStops = fadeStops_.load(std::memory_order_relaxed);
    const float duckTarget = duck_.load(std::memory_order_relaxed);
    float duck = duckNow_;
    const float igTarget = itemGain_.load(std::memory_order_relaxed);
    float ig = itemGainNow_;
    float pl = 0.f, pr = 0.f;
    // Hangerőgörbe: a blokk két végén számolva, közte egyenesen (egy blokk néhány ms).
    const bool hasEnv = !env_.empty();
    const int64_t at = pos_.load(std::memory_order_relaxed);
    const double tempo = tempo_.load(std::memory_order_relaxed);
    int64_t advance = n;                                    // ennyit halad a fájlban
    if (tempo != 1.0) {
        posFrac_ += double(n) * tempo;
        advance = int64_t(posFrac_);
        posFrac_ -= double(advance);
    }
    int64_t next = at + advance;
    if (looped)
        if (const int64_t to = loopTo_.load(std::memory_order_relaxed), from = loopFrom_.load(std::memory_order_relaxed); to > from && next >= to)
            next = from + (next - to) % (to - from);
    const float env0 = hasEnv ? envAt(at) : 1.f, env1 = hasEnv ? envAt(looped && next < at ? at : at + advance) : 1.f;
    const float envStep = n > 0 ? (env1 - env0) / float(n) : 0.f;

    for (int i = 0; i < n; ++i) {
        duck += (duckTarget - duck) * 0.0004f;
        ig += (igTarget - ig) * 0.0004f;
        float g = gain * duck * ig, h = duck * ig;             // h: a fader előtti jelhez
        if (hasEnv) {
            g *= env0 + envStep * float(i);
            h *= env0 + envStep * float(i);
        }
        if (fadeTotal > 0) {
            const float p = 1.f - static_cast<float>(fadeLeft) / static_cast<float>(fadeTotal);
            const float fg = fadeGain(curve, fadeFrom, fadeTo, p);
            g *= fg;
            h *= fg;
            if (fadeLeft > 0) --fadeLeft;
        }
        if (endLeft >= 0 && endLeft - i < kEndRamp) {
            g *= float(endLeft - i) / float(kEndRamp);
            h *= float(endLeft - i) / float(kEndRamp);
        }
        const size_t idx = static_cast<size_t>((r + i) % kRingFrames) * kChannels;
        const float l = ring_[idx] * g;                  // a csatorna szintje (ezt méri), még a fő fader előtt
        const float rr = ring_[idx + 1] * g;
        out[i * 2] += l * master;
        out[i * 2 + 1] += rr * master;
        if (pre) {
            pre[i * 2] += ring_[idx] * h;
            pre[i * 2 + 1] += ring_[idx + 1] * h;
        }
        pl = std::max(pl, std::fabs(l));
        pr = std::max(pr, std::fabs(rr));
    }
    duckNow_ = duck;
    itemGainNow_ = std::fabs(igTarget - ig) < 1e-4f ? igTarget : ig;
    rd_.store(r + n);
    pos_.store(next);

    if (pl > peakL_.load(std::memory_order_relaxed)) peakL_.store(pl, std::memory_order_relaxed);
    if (pr > peakR_.load(std::memory_order_relaxed)) peakR_.store(pr, std::memory_order_relaxed);

    if (fadeTotal > 0 && fadeTotal_.load(std::memory_order_relaxed) == fadeTotal) {
        fadeLeft_.store(fadeLeft);
        if (fadeLeft == 0) {
            fadeTotal_.store(0);
            if (fadeStops) {
                playing_.store(false);
                finished_.store(true);
            }
        }
    }
    if (fadeTotal > 0 && fadeStops && fadeLeft == 0) {
        // kiúszott
    } else if (endHere) {
        pos_.store(endAt);
        playing_.store(false);
        finished_.store(true);
    } else if (n < frames && decodedEof_.load() && wr_.load() == r + n) {
        playing_.store(false);
        finished_.store(true);
    }
}

} // namespace eter
