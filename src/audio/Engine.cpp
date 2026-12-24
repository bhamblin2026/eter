#include "core/Diag.h"
#include <chrono>
#define MA_NO_DECODING
#define MA_NO_ENCODING
#define MA_NO_GENERATION
#define MA_NO_RESOURCE_MANAGER
#define MA_NO_NODE_GRAPH
#define MA_NO_ENGINE
// Windows: a Qt a főszálon egyszálas (STA) COM-ot használ. A miniaudio alapból többszálas módot kér, ami ott
// nem sikerül, mégis lezárja utána a COM-ot – ezzel a Qt-ét bontja le, és a WASAPI megnyitása összeomlik.
// Egyszálas móddal a nyitás és a zárás párban marad. (2 = COINIT_APARTMENTTHREADED)
#define MA_COINIT_VALUE 2
#define MINIAUDIO_IMPLEMENTATION
#include "i18n.h"
#undef slots   // a Qt kulcsszava ütközne az itteni `slots` taggal
#include "miniaudio.h"

#include "Engine.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstring>
#include <mutex>

namespace eter {

struct Engine::Impl {
    ma_context ctx;
    bool ok = false;
    // belehallgatás: egy író (az enkóder szála), egy olvasó (az előhallgatás kimenetének hangszála)
    static constexpr int64_t kMonFrames = kRate * 2;
    std::vector<float> monRing = std::vector<float>(static_cast<size_t>(kMonFrames) * 2, 0.f);
    std::atomic<int64_t> monWr{0}, monRd{0};
    std::atomic<bool> monOn{false};
    bool monPrimed = false;          // csak a hangszál használja

    // Monitor (0) és fejhallgató (1): minden kimeneti eszköz a saját gyűrűjébe ír (egy író: annak a hangszála), és a
    // monitort vagy a fejhallgatót szólaltató eszköz olvassa (egy olvasó). Az utolsó gyűrű a monitor bemenetéé.
    static constexpr int kFeedSlots = 8;
    struct Feed {
        static constexpr int64_t kFrames = kRate / 2;
        std::vector<float> ring = std::vector<float>(static_cast<size_t>(kFrames) * 2, 0.f);
        std::atomic<int64_t> wr{0}, rd{0};
        double frac = 0;             // az olvasó állapota
        bool primed = false;
        void push(const float *x, int n)
        {
            const int64_t w = wr.load(std::memory_order_relaxed);
            if (w - rd.load(std::memory_order_acquire) + n > kFrames) return;       // most nem olvassa senki
            for (int i = 0; i < n; ++i) {
                const int64_t at = ((w + i) % kFrames) * 2;
                ring[size_t(at)] = x[i * 2];
                ring[size_t(at) + 1] = x[i * 2 + 1];
            }
            wr.store(w + n, std::memory_order_release);
        }
        // A tartalék ~60 ms körül marad: a két eszköz órájának eltérését egészen kicsi (legfeljebb 0,3%) sebességváltás viszi el.
        void mix(float *out, int n, float g0, float g1)
        {
            const int64_t w = wr.load(std::memory_order_acquire);
            int64_t r = rd.load(std::memory_order_relaxed);
            const int64_t target = std::max<int64_t>(kRate * 6 / 100, int64_t(n) * 3);
            if (w - r > target * 4 || w - r > kFrames * 9 / 10) {                    // lemaradt: az elejét eldobja
                r = w - target;
                frac = 0;
            }
            if (!primed && w - r >= target) primed = true;
            if (primed) {
                const double step = 1.0 + std::clamp(double(w - r - target) / double(target), -1.0, 1.0) * 0.003;
                double pos = frac;
                int i = 0;
                for (; i < n; ++i, pos += step) {
                    const int64_t k = r + int64_t(pos);
                    if (k + 1 >= w) break;
                    const float t = float(pos - std::floor(pos)), g = g0 + (g1 - g0) * float(i) / float(n);
                    const size_t a = size_t((k % kFrames) * 2), b = size_t(((k + 1) % kFrames) * 2);
                    out[i * 2] += g * (ring[a] + (ring[b] - ring[a]) * t);
                    out[i * 2 + 1] += g * (ring[a + 1] + (ring[b + 1] - ring[a + 1]) * t);
                }
                r += int64_t(pos);
                frac = pos - std::floor(pos);
                if (i < n) primed = false;                                         // kifogyott: újra gyűjt
            }
            rd.store(std::min(r, w), std::memory_order_release);
        }
    };
    struct Aux {
        std::atomic<bool> on{false}, mute{false};
        std::atomic<int> mode{0};
        std::atomic<float> gain{1.f}, peak{0.f};
        float now = 0.f;             // a kisimított hangerő (az olvasó hangszála)
        Feed feeds[kFeedSlots + 1];
    } aux[2];
    ma_device auxIn;                 // a monitor bemenete (mikrofon)
    bool auxInOpen = false;

    // Távoli mikrofonok. A visszaküldött adás: kimenetenként egy mono gyűrű (a mikrofonok nélkül); a mikrofonok adásba ment
    // hangja a mikrofonokat keverő (gazda) kimenet gyűrűjével azonos sorszámon áll.
    static constexpr int64_t kRetFrames = kRate * 2;
    MicChannel mics[Engine::kMics];
    Feed micPfl[Engine::kMics];                      // belehallgatás az előhallgatás kimenetén
    std::atomic_flag micLock = ATOMIC_FLAG_INIT;     // két kimenet váltásakor se keverje egyszerre kettő
    float micMono[MicChannel::kBlock], micAir[MicChannel::kBlock], micStereo[MicChannel::kBlock * 2];
    std::atomic<bool> retOn{false};
    std::atomic<int> retMaster{-1};
    struct Ret {
        std::vector<float> ring = std::vector<float>(size_t(kRetFrames), 0.f);
        std::atomic<int64_t> wr{0}, rd{0};
    } ret[kFeedSlots];
    std::vector<float> retMic[Engine::kMics];
    int retLast = -1;                                // az olvasó szál használja

    Impl()
    {
        for (auto &v : retMic) v.assign(size_t(kRetFrames), 0.f);
    }

    // A program jele (a mikrofonok előtt) a visszaküldéshez, majd a gazda kimeneten a mikrofonok hozzákeverése.
    void mixMics(float *out, int frames, int slot, bool host)
    {
        const bool retNow = retOn.load(std::memory_order_acquire) && slot >= 0;
        int64_t w = 0;
        bool room = false;
        if (retNow) {
            Ret &t = ret[slot];
            w = t.wr.load(std::memory_order_relaxed);
            room = w - t.rd.load(std::memory_order_acquire) + frames <= kRetFrames;
            if (room)
                for (int i = 0; i < frames; ++i) t.ring[size_t((w + i) % kRetFrames)] = 0.5f * (out[i * 2] + out[i * 2 + 1]);
        }
        if (host && !micLock.test_and_set(std::memory_order_acquire)) {
            if (retNow) retMaster.store(slot, std::memory_order_relaxed);
            for (int k = 0; k < Engine::kMics; ++k) {
                MicChannel &m = mics[k];
                const bool pflOn = m.pfl.load(std::memory_order_relaxed);
                for (int at = 0; at < frames; at += MicChannel::kBlock) {
                    const int n = std::min(MicChannel::kBlock, frames - at);
                    const bool live = m.render(micMono, micAir, n);
                    if (live)
                        for (int i = 0; i < n; ++i) {
                            out[(at + i) * 2] += micAir[i];
                            out[(at + i) * 2 + 1] += micAir[i];
                        }
                    if (room)
                        for (int i = 0; i < n; ++i) retMic[k][size_t((w + at + i) % kRetFrames)] = micAir[i];
                    if (live && pflOn) {
                        for (int i = 0; i < n; ++i) micStereo[i * 2] = micStereo[i * 2 + 1] = micMono[i];
                        micPfl[k].push(micStereo, n);
                    }
                }
            }
            micLock.clear(std::memory_order_release);
        }
        if (room) ret[slot].wr.store(w + frames, std::memory_order_release);
    }
};

static void auxInputCallback(ma_device *dev, void *, const void *input, ma_uint32 frames)
{
    auto *im = static_cast<Engine::Impl *>(dev->pUserData);
    if (input) im->aux[0].feeds[Engine::Impl::kFeedSlots].push(static_cast<const float *>(input), int(frames));
}

struct Engine::OutDev {
    ma_device dev;
    Engine::Impl *impl = nullptr;
    bool open = false;
    int64_t lastCbNs = 0;               // a diagnosztikának: az előző kimeneti ciklus ideje (csak a hangszál írja)
    std::atomic<bool> closing{false};   // a program maga zárja be (a leállás ilyenkor nem hiba)
    std::atomic<Source *> slots[Engine::ChannelCount];
    std::atomic<int> toneLeft{0};
    double tonePhase = 0.0;
    int feedSlot = -1;                  // a gyűrűje a monitorhoz és a fejhallgatóhoz
    std::atomic<bool> monitorOut{false};   // a monitor ezen az eszközön szól
    std::vector<float> scratch = std::vector<float>(8192 * 2, 0.f);   // az előhallgatás különválasztásához
    // Adásrögzítés: az adásba szóló csatornák jele ide is kerül (egy író: a hangszál; egy olvasó: a felület szála).
    static constexpr int64_t kTapFrames = kRate * 10;
    std::atomic<bool> tap{false};
    std::vector<float> tapRing;
    std::atomic<int64_t> tapWr{0}, tapRd{0};
    // Kiegyenlítés a kimeneten: a beállítást a felület szála írja (pörgő zár), a hangszál átveszi.
    stream::Processor proc;
    stream::ProcConfig pend;
    std::atomic_flag cfgLock = ATOMIC_FLAG_INIT;
    std::atomic<bool> dirty{false}, procOn{false}, procPreview{false};
    std::atomic<float> mLufs{-70}, mGain{0}, mLim{0};

    OutDev()
    {
        for (auto &s : slots) s.store(nullptr);
    }
    bool empty() const
    {
        if (monitorOut.load()) return false;
        for (auto &s : slots)
            if (s.load()) return false;
        return true;
    }
};

static bool isProgramChannel(int c)
{
    return c == Engine::Player1 || c == Engine::Player2 || c == Engine::Player3 || c == Engine::Vt || c == Engine::Ovl1 || c == Engine::Ovl2
           || (c >= Engine::Cart1 && c <= Engine::CartLast);
}

// A kimeneti eszköz eseményei a diagnosztikának (leállt, átirányult, megszakadt, folytatódott).
static void deviceNotification(const ma_device_notification *n)
{
    auto *o = n->pDevice ? static_cast<Engine::OutDev *>(n->pDevice->pUserData) : nullptr;
    if (o && o->closing.load()) return;
    switch (n->type) {
    case ma_device_notification_type_stopped: diag::audioDeviceEvent(0); break;
    case ma_device_notification_type_rerouted: diag::audioDeviceEvent(1); break;
    case ma_device_notification_type_interruption_began: diag::audioDeviceEvent(2); break;
    case ma_device_notification_type_interruption_ended: diag::audioDeviceEvent(3); break;
    default: break;
    }
}

static void dataCallback(ma_device *dev, void *output, const void *, ma_uint32 frames)
{
    auto *o = static_cast<Engine::OutDev *>(dev->pUserData);
    float *out = static_cast<float *>(output);   // a miniaudio előre kinullázza
    {
        // Késő kimeneti ciklus: a rendszer a szokásos időköz többszöröse után hívta a kimenetet (hallható akadás lehet).
        const int64_t nowNs = std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now().time_since_epoch()).count();
        const int64_t periodNs = int64_t(frames) * 1000000000LL / kRate;
        if (o->lastCbNs && nowNs - o->lastCbNs > std::max<int64_t>(4 * periodNs, 40000000LL) && nowNs - o->lastCbNs < 5000000000LL)
            diag::audioLateCycle();
        o->lastCbNs = nowNs;
    }
    // Előbb az adás csatornái, hogy a rögzítés ne tartalmazza az előhallgatást (ha ugyanazon a kimeneten szól).
    bool any = false;
    for (int c = 0; c < Engine::ChannelCount; ++c) {
        if (!isProgramChannel(c)) continue;
        if (Source *s = o->slots[c].load(std::memory_order_acquire)) {
            s->mixInto(out, static_cast<int>(frames));
            any = true;
        }
    }
    const bool micHost = o->slots[Engine::Vt].load(std::memory_order_acquire) != nullptr;
    if (o->impl && (any || micHost)) o->impl->mixMics(out, static_cast<int>(frames), o->feedSlot, micHost);
    if (any && o->tap.load(std::memory_order_acquire)) {
        const int64_t wr = o->tapWr.load(std::memory_order_relaxed), rd = o->tapRd.load(std::memory_order_acquire);
        if (wr - rd + frames <= Engine::OutDev::kTapFrames) {      // tele: a felület nem olvasta (elmarad egy darab)
            for (ma_uint32 i = 0; i < frames; ++i) {
                const int64_t at = ((wr + i) % Engine::OutDev::kTapFrames) * 2;
                o->tapRing[at] = out[i * 2];
                o->tapRing[at + 1] = out[i * 2 + 1];
            }
            o->tapWr.store(wr + frames, std::memory_order_release);
        }
    }
    // Az adás jele a monitornak és a fejhallgatónak, ha azok másik eszközön szólnak.
    Engine::Impl *aim = o->impl;
    const bool hasPfl = o->slots[Engine::Pfl].load(std::memory_order_acquire) != nullptr, isMon = o->monitorOut.load(std::memory_order_relaxed);
    const int nf = static_cast<int>(frames);
    if (any && aim && o->feedSlot >= 0) {
        if (!isMon && aim->aux[0].on.load(std::memory_order_relaxed) && aim->aux[0].mode.load(std::memory_order_relaxed) == Engine::AuxProgram)
            aim->aux[0].feeds[o->feedSlot].push(out, nf);
        if (!hasPfl && aim->aux[1].on.load(std::memory_order_relaxed)) aim->aux[1].feeds[o->feedSlot].push(out, nf);
    }
    const bool splitPreview = hasPfl && !isMon && aim && o->feedSlot >= 0 && frames * 2 <= o->scratch.size() && aim->aux[0].on.load(std::memory_order_relaxed)
                              && aim->aux[0].mode.load(std::memory_order_relaxed) == Engine::AuxPreview;
    if (splitPreview) std::copy(out, out + size_t(frames) * 2, o->scratch.begin());
    bool previewing = false;
    for (int c = 0; c < Engine::ChannelCount; ++c) {
        if (isProgramChannel(c)) continue;
        if (Source *s = o->slots[c].load(std::memory_order_acquire)) {
            previewing = previewing || s->playing();
            s->mixInto(out, static_cast<int>(frames));
        }
    }
    // Belehallgatás az előhallgatás kimenetén (a rögzítés és a stream ezt nem kapja meg).
    if (o->impl && o->slots[Engine::Pfl].load(std::memory_order_acquire) && o->impl->monOn.load(std::memory_order_acquire)) {
        Engine::Impl *im = o->impl;
        const int64_t wr = im->monWr.load(std::memory_order_acquire);
        int64_t rd = im->monRd.load(std::memory_order_relaxed);
        int64_t avail = wr - rd;
        if (avail > kRate / 2) {                     // túl sok gyűlt össze (lemaradt): vissza ~150 ms-ra
            rd = wr - kRate * 15 / 100;
            avail = wr - rd;
        }
        if (!im->monPrimed && avail >= kRate * 15 / 100) im->monPrimed = true;
        if (im->monPrimed) {
            const int64_t n = std::min<int64_t>(avail, frames);
            for (int64_t i = 0; i < n; ++i) {
                const int64_t at = ((rd + i) % Engine::Impl::kMonFrames) * 2;
                out[i * 2] += im->monRing[at];
                out[i * 2 + 1] += im->monRing[at + 1];
            }
            rd += n;
            if (n < frames) im->monPrimed = false;  // kifogyott: újra pufferel
        }
        im->monRd.store(rd, std::memory_order_release);
        previewing = true;
    }
    // Távoli mikrofon belehallgatása.
    if (o->impl && hasPfl)
        for (int k = 0; k < Engine::kMics; ++k)
            if (o->impl->mics[k].pfl.load(std::memory_order_relaxed)) {
                o->impl->micPfl[k].mix(out, nf, 1.f, 1.f);
                previewing = true;
            }
    if (splitPreview) {
        for (size_t i = 0; i < size_t(frames) * 2; ++i) o->scratch[i] = out[i] - o->scratch[i];
        aim->aux[0].feeds[o->feedSlot].push(o->scratch.data(), nf);
    }
    // Kiegyenlítés (a kimenet eszköz hangszálán): új beállítás átvétele, majd a teljes kevert jel feldolgozása.
    if (!o->cfgLock.test_and_set(std::memory_order_acquire)) {
        if (o->dirty.load(std::memory_order_relaxed)) {
            const bool wasOn = o->procOn.load(std::memory_order_relaxed);
            const bool on = o->pend.active();
            o->proc.configure(o->pend);
            if (on && !wasOn) o->proc.reset();
            o->procOn.store(on, std::memory_order_relaxed);
            o->dirty.store(false, std::memory_order_relaxed);
        }
        o->cfgLock.clear(std::memory_order_release);
    }
    if (o->procOn.load(std::memory_order_relaxed)) {
        bool program = o->procPreview.load(std::memory_order_relaxed);
        for (int c = 0; c < Engine::ChannelCount && !program; ++c)
            program = isProgramChannel(c) && o->slots[c].load(std::memory_order_relaxed);
        if (program) {
            o->proc.process(out, static_cast<int>(frames));
            const stream::ProcMeters m = o->proc.takeMeters();
            o->mLufs.store(m.shortTermLufs, std::memory_order_relaxed);
            o->mGain.store(m.agcGainDb, std::memory_order_relaxed);
            o->mLim.store(m.limGrDb, std::memory_order_relaxed);
        }
    }
    // A monitor és a fejhallgató a feldolgozás után: a kimenet kiegyenlítése rájuk nem hat.
    if (aim) {
        for (int c = 0; c < 2; ++c) {
            if (c == 0 ? !isMon : !hasPfl) continue;
            // A monitor és a fejhallgató ugyanazon az eszközön: az adás csak egyszer szóljon.
            if (c == 1 && isMon && aim->aux[0].on.load(std::memory_order_relaxed) && aim->aux[0].mode.load(std::memory_order_relaxed) == Engine::AuxProgram) continue;
            Engine::Impl::Aux &a = aim->aux[c];
            const bool open = a.on.load(std::memory_order_relaxed) && !a.mute.load(std::memory_order_relaxed) && !(c == 1 && previewing);
            const float want = open ? a.gain.load(std::memory_order_relaxed) : 0.f;
            if (!a.on.load(std::memory_order_relaxed) && a.now < 1e-4f) continue;
            const float next = a.now + (want - a.now) * std::min(1.f, float(frames) / float(kRate) / 0.03f);     // kb. 30 ms átmenet
            // Külön pufferbe kever, hogy a szintje mérhető legyen; a némítás alatt is olvas, így a tartalék friss marad.
            if (frames * 2 <= o->scratch.size()) {
                std::fill(o->scratch.begin(), o->scratch.begin() + ptrdiff_t(frames) * 2, 0.f);
                for (int s = 0; s <= Engine::Impl::kFeedSlots; ++s)
                    if (s != o->feedSlot) a.feeds[s].mix(o->scratch.data(), nf, a.now, next);
                float pk = 0;
                for (size_t i = 0; i < size_t(frames) * 2; ++i) {
                    pk = std::max(pk, std::fabs(o->scratch[i]));
                    out[i] += o->scratch[i];
                }
                if (pk > a.peak.load(std::memory_order_relaxed)) a.peak.store(pk, std::memory_order_relaxed);
            }
            a.now = next;
        }
    }
    int tone = o->toneLeft.load(std::memory_order_relaxed);
    if (tone > 0) {
        const int n = std::min<int>(tone, static_cast<int>(frames));
        const double step = 2.0 * 3.14159265358979323846 * 440.0 / kRate;
        for (int i = 0; i < n; ++i) {
            const float v = 0.25f * static_cast<float>(std::sin(o->tonePhase));
            o->tonePhase += step;
            out[i * 2] += v;
            out[i * 2 + 1] += v;
        }
        o->toneLeft.store(tone - n, std::memory_order_relaxed);
    }
}

struct Engine::Recorder {
    ma_device dev;
    bool open = false;
    std::mutex mtx;
    std::vector<float> data;
    int channels = 1;
    std::atomic<float> peak{0.f}, peakL{0.f}, peakR{0.f};
};

static void captureCallback(ma_device *dev, void *, const void *input, ma_uint32 frames)
{
    auto *r = static_cast<Engine::Recorder *>(dev->pUserData);
    const float *in = static_cast<const float *>(input);
    if (!in) return;
    float peak = 0.f;
    float side[2] = {0.f, 0.f};
    for (ma_uint32 i = 0; i < frames; ++i)
        for (int c = 0; c < r->channels; ++c) side[c] = std::max(side[c], std::fabs(in[i * ma_uint32(r->channels) + ma_uint32(c)]));
    if (r->channels == 1) side[1] = side[0];
    peak = std::max(side[0], side[1]);
    if (side[0] > r->peakL.load(std::memory_order_relaxed)) r->peakL.store(side[0], std::memory_order_relaxed);
    if (side[1] > r->peakR.load(std::memory_order_relaxed)) r->peakR.store(side[1], std::memory_order_relaxed);
    if (peak > r->peak.load(std::memory_order_relaxed)) r->peak.store(peak, std::memory_order_relaxed);
    std::lock_guard<std::mutex> lk(r->mtx);
    if (r->data.size() < static_cast<size_t>(kRate) * 600)       // legfeljebb 10 perc
        r->data.insert(r->data.end(), in, in + size_t(frames) * size_t(r->channels));
}

// Stream-bemenet: a hangszál ír a gyűrűbe, a felület szála olvas.
struct Engine::InputDev {
    ma_device dev;
    bool open = false;
    int refs = 0;
    bool exclusive = false;             // vonalbemenet olvassa: más nem nyithatja meg
    static constexpr int64_t kFrames = kRate * 10;
    std::vector<float> ring = std::vector<float>(static_cast<size_t>(kFrames) * 2, 0.f);
    std::atomic<int64_t> wr{0}, rd{0};
};

static void inputCallback(ma_device *dev, void *, const void *input, ma_uint32 frames)
{
    auto *in = static_cast<Engine::InputDev *>(dev->pUserData);
    const float *src = static_cast<const float *>(input);
    if (!src) return;
    const int64_t wr = in->wr.load(std::memory_order_relaxed), rd = in->rd.load(std::memory_order_acquire);
    if (wr - rd + frames > Engine::InputDev::kFrames) return;      // tele: senki nem olvassa
    for (ma_uint32 i = 0; i < frames; ++i) {
        const int64_t at = ((wr + i) % Engine::InputDev::kFrames) * 2;
        in->ring[at] = src[i * 2];
        in->ring[at + 1] = src[i * 2 + 1];
    }
    in->wr.store(wr + frames, std::memory_order_release);
}

std::vector<DeviceInfo> Engine::captureDevices()
{
    std::vector<DeviceInfo> out;
    if (!impl_->ok) return out;
    ma_device_info *infos = nullptr;
    ma_uint32 n = 0;
    if (ma_context_get_devices(&impl_->ctx, nullptr, nullptr, &infos, &n) != MA_SUCCESS) return out;
    for (ma_uint32 i = 0; i < n; ++i)
        out.push_back({infos[i].name, infos[i].isDefault != 0});
    return out;
}

bool Engine::openInput(const std::string &deviceName, std::string *err)
{
    if (!impl_->ok) {
        if (err) *err = i18n::textStd("A hangrendszer nem fut");
        return false;
    }
    auto it = inputs_.find(deviceName);
    if (it != inputs_.end()) {
        if (it->second->exclusive) {
            if (err) *err = i18n::textStd("A bemenetet egy vonalbemenet-elem használja: ") + deviceName;
            return false;
        }
        ++it->second->refs;
        return true;
    }
    auto in = std::make_unique<InputDev>();
    ma_device_config cfg = ma_device_config_init(ma_device_type_capture);
    cfg.capture.format = ma_format_f32;
    cfg.capture.channels = 2;           // a mono eszközt a miniaudio kettőzi
    cfg.sampleRate = kRate;
    cfg.periodSizeInMilliseconds = 20;
    cfg.dataCallback = inputCallback;
    cfg.pUserData = in.get();
    ma_device_id id;
    bool found = deviceName.empty();
    if (!found) {
        ma_device_info *infos = nullptr;
        ma_uint32 n = 0;
        if (ma_context_get_devices(&impl_->ctx, nullptr, nullptr, &infos, &n) == MA_SUCCESS)
            for (ma_uint32 i = 0; i < n; ++i)
                if (deviceName == infos[i].name) {
                    id = infos[i].id;
                    cfg.capture.pDeviceID = &id;
                    found = true;
                    break;
                }
    }
    if (!found) {
        if (err) *err = i18n::textStd("A bemenet nem található: ") + deviceName;
        return false;
    }
    ma_result r = ma_device_init(&impl_->ctx, &cfg, &in->dev);
    if (r == MA_SUCCESS) {
        in->open = true;
        r = ma_device_start(&in->dev);
    }
    if (r != MA_SUCCESS) {
        if (in->open) ma_device_uninit(&in->dev);
        if (err) *err = i18n::textStd("A bemenet nem nyitható meg: ") + ma_result_description(r);
        return false;
    }
    in->refs = 1;
    inputs_[deviceName] = std::move(in);
    return true;
}

void Engine::closeInput(const std::string &deviceName)
{
    auto it = inputs_.find(deviceName);
    if (it == inputs_.end()) return;
    if (--it->second->refs > 0) return;
    if (it->second->open) ma_device_uninit(&it->second->dev);
    inputs_.erase(it);
}

namespace {
class LineFeed : public PcmFeed {
public:
    LineFeed(Engine *e, std::string name, Engine::InputDev *in) : e_(e), name_(std::move(name)), in_(in) {}
    ~LineFeed() override { e_->closeInput(name_); }      // a felület szálán (Source::unload)
    int read(float *dst, int maxFrames) override;
    int available() const override;
    std::string name() const override { return name_; }
private:
    Engine *e_;
    std::string name_;
    Engine::InputDev *in_;
};
} // namespace

int LineFeed::available() const
{
    return int(in_->wr.load(std::memory_order_acquire) - in_->rd.load(std::memory_order_relaxed));
}

int LineFeed::read(float *dst, int maxFrames)
{
    const int64_t rd = in_->rd.load(std::memory_order_relaxed);
    const int n = static_cast<int>(std::min<int64_t>(in_->wr.load(std::memory_order_acquire) - rd, maxFrames));
    for (int i = 0; i < n; ++i) {
        const int64_t at = ((rd + i) % Engine::InputDev::kFrames) * 2;
        dst[i * 2] = in_->ring[at];
        dst[i * 2 + 1] = in_->ring[at + 1];
    }
    in_->rd.store(rd + std::max(0, n), std::memory_order_release);
    return std::max(0, n);
}

std::shared_ptr<PcmFeed> Engine::openLineFeed(const std::string &deviceName, std::string *err)
{
    if (inputs_.count(deviceName)) {
        if (err) *err = i18n::textStd("A bemenetet már más használja (stream, beszédfelvétel vagy másik lejátszó): ") + deviceName;
        return nullptr;
    }
    if (!openInput(deviceName, err)) return nullptr;
    InputDev *in = inputs_[deviceName].get();
    in->exclusive = true;
    return std::make_shared<LineFeed>(this, deviceName, in);
}

int Engine::readInput(const std::string &deviceName, float *dst, int maxFrames)
{
    auto it = inputs_.find(deviceName);
    if (it == inputs_.end() || maxFrames <= 0) return 0;
    InputDev *in = it->second.get();
    const int64_t rd = in->rd.load(std::memory_order_relaxed);
    const int n = static_cast<int>(std::min<int64_t>(in->wr.load(std::memory_order_acquire) - rd, maxFrames));
    for (int i = 0; i < n; ++i) {
        const int64_t at = ((rd + i) % InputDev::kFrames) * 2;
        dst[i * 2] = in->ring[at];
        dst[i * 2 + 1] = in->ring[at + 1];
    }
    in->rd.store(rd + n, std::memory_order_release);
    return std::max(0, n);
}

void Engine::setMonitor(bool on)
{
    if (on) impl_->monRd.store(impl_->monWr.load());
    impl_->monOn.store(on, std::memory_order_release);
}

bool Engine::monitoring() const { return impl_->monOn.load(); }

void Engine::pushMonitor(const float *stereo, int frames)
{
    if (!impl_->monOn.load(std::memory_order_acquire) || frames <= 0) return;
    const int64_t wr = impl_->monWr.load(std::memory_order_relaxed), rd = impl_->monRd.load(std::memory_order_acquire);
    if (wr - rd + frames > Impl::kMonFrames) return;         // tele (nincs kimenet, ami olvasná)
    for (int i = 0; i < frames; ++i) {
        const int64_t at = ((wr + i) % Impl::kMonFrames) * 2;
        impl_->monRing[at] = stereo[i * 2];
        impl_->monRing[at + 1] = stereo[i * 2 + 1];
    }
    impl_->monWr.store(wr + frames, std::memory_order_release);
}

Engine::Engine() : impl_(new Impl)
{
    for (Source &s : sources_)
        s.setLineOpener([this](const std::string &dev, std::string *err) { return openLineFeed(dev, err); });
}

bool Engine::recording() const { return rec_ && rec_->open; }

bool Engine::startRecording(std::string *err, const std::string &device, int channels)
{
    if (!impl_->ok) {
        if (err) *err = i18n::textStd("A hangrendszer nem fut");
        return false;
    }
    if (recording()) return true;
    rec_ = std::make_unique<Recorder>();
    rec_->data.reserve(static_cast<size_t>(kRate) * 60);
    ma_device_config cfg = ma_device_config_init(ma_device_type_capture);
    rec_->channels = channels == 2 ? 2 : 1;
    ma_device_id id{};
    if (!device.empty()) {
        ma_device_info *infos = nullptr;
        ma_uint32 n = 0;
        bool found = false;
        if (ma_context_get_devices(&impl_->ctx, nullptr, nullptr, &infos, &n) == MA_SUCCESS)
            for (ma_uint32 i = 0; i < n && !found; ++i)
                if (device == infos[i].name) id = infos[i].id, found = true;
        if (!found) {
            rec_.reset();
            if (err) *err = i18n::textStd("A bemenet nem található: ") + device;
            return false;
        }
        cfg.capture.pDeviceID = &id;
    }
    cfg.capture.format = ma_format_f32;
    cfg.capture.channels = ma_uint32(rec_->channels);
    cfg.sampleRate = kRate;
    cfg.periodSizeInMilliseconds = 10;
    cfg.dataCallback = captureCallback;
    cfg.pUserData = rec_.get();
    ma_result r = ma_device_init(&impl_->ctx, &cfg, &rec_->dev);
    if (r == MA_SUCCESS) {
        rec_->open = true;
        r = ma_device_start(&rec_->dev);
    }
    if (r != MA_SUCCESS) {
        if (rec_->open) ma_device_uninit(&rec_->dev);
        rec_.reset();
        if (err) *err = i18n::textStd("A felvétel nem indítható (van mikrofon?): ") + ma_result_description(r);
        return false;
    }
    return true;
}

std::vector<float> Engine::stopRecording()
{
    std::vector<float> out;
    if (!rec_) return out;
    if (rec_->open) ma_device_uninit(&rec_->dev);     // megvárja a futó visszahívást
    out = std::move(rec_->data);
    rec_.reset();
    return out;
}

std::vector<float> Engine::takeRecorded()
{
    std::vector<float> out;
    if (!rec_) return out;
    out.reserve(static_cast<size_t>(kRate));
    std::lock_guard<std::mutex> lk(rec_->mtx);
    out.swap(rec_->data);
    return out;
}

void Engine::recordPeaks(float &l, float &r)
{
    l = rec_ ? rec_->peakL.exchange(0.f) : 0.f;
    r = rec_ ? rec_->peakR.exchange(0.f) : 0.f;
}

float Engine::recordPeak() { return rec_ ? rec_->peak.exchange(0.f) : 0.f; }

Engine::~Engine() { shutdown(); }

bool Engine::ready() const { return impl_->ok; }

bool Engine::init(const std::string &backend, std::string *err)
{
    shutdown();
    ma_context_config cfg = ma_context_config_init();
    cfg.pulse.pApplicationName = "Éter";
    cfg.jack.pClientName = "Eter";

    ma_backend one;
    const ma_backend *list = nullptr;
    ma_uint32 count = 0;
    // Automatikus sorrend: PulseAudio (PipeWire alatt is ez szól), ALSA, JACK.
    // Windowson: WASAPI, ennek híján DirectSound. Amelyik rendszer az adott gépen nincs, azt a miniaudio átugorja.
    static const ma_backend autoList[] = {ma_backend_wasapi, ma_backend_dsound, ma_backend_pulseaudio, ma_backend_alsa,
                                          ma_backend_jack, ma_backend_null};
    if (backend == "pulseaudio") one = ma_backend_pulseaudio;
    else if (backend == "wasapi") one = ma_backend_wasapi;
    else if (backend == "dsound") one = ma_backend_dsound;
    else if (backend == "alsa") one = ma_backend_alsa;
    else if (backend == "jack") one = ma_backend_jack;
    else if (backend == "null") one = ma_backend_null;
    else {
        list = autoList;
        count = sizeof(autoList) / sizeof(autoList[0]);
    }
    if (!list) {
        list = &one;
        count = 1;
    }
    ma_result r = ma_context_init(list, count, &cfg, &impl_->ctx);
    if (r != MA_SUCCESS) {
        if (err) *err = i18n::textStd("A hangrendszer nem indítható: ") + ma_result_description(r);
        return false;
    }
    impl_->ok = true;
    return true;
}

void Engine::shutdown()
{
    stopRecording();
    for (Source &s : sources_)          // a vonalbemenet szála a bemenet pufferét olvassa: előbb az álljon le
        if (s.isLine()) s.unload();
    for (auto &kv : inputs_)
        if (kv.second->open) ma_device_uninit(&kv.second->dev);
    inputs_.clear();
    if (impl_->auxInOpen) ma_device_uninit(&impl_->auxIn);
    impl_->auxInOpen = false;
    auxOpen_ = false;
    impl_->aux[0].on.store(false);
    for (auto &kv : outs_) {
        kv.second->closing.store(true);
        if (kv.second->open) ma_device_uninit(&kv.second->dev);
    }
    outs_.clear();
    routed_.fill(false);
    if (impl_->ok) {
        ma_context_uninit(&impl_->ctx);
        impl_->ok = false;
    }
}

std::string Engine::backendName() const
{
    if (!impl_->ok) return "nincs";
    switch (impl_->ctx.backend) {
    case ma_backend_pulseaudio: return "PulseAudio / PipeWire";
    case ma_backend_alsa: return "ALSA";
    case ma_backend_jack: return "JACK";
    case ma_backend_wasapi: return "WASAPI";
    case ma_backend_dsound: return "DirectSound";
    case ma_backend_null: return i18n::textStd("nincs hangeszköz (néma)");
    default: return ma_get_backend_name(impl_->ctx.backend);
    }
}

std::vector<DeviceInfo> Engine::devices()
{
    std::vector<DeviceInfo> out;
    if (!impl_->ok) return out;
    ma_device_info *infos = nullptr;
    ma_uint32 n = 0;
    if (ma_context_get_devices(&impl_->ctx, &infos, &n, nullptr, nullptr) != MA_SUCCESS) return out;
    for (ma_uint32 i = 0; i < n; ++i)
        out.push_back({infos[i].name, infos[i].isDefault != 0});
    return out;
}

void Engine::releaseDevice(const std::string &key, Channel ch)
{
    auto it = outs_.find(key);
    if (it == outs_.end()) return;
    it->second->slots[ch].store(nullptr, std::memory_order_release);
    closeIfUnused(key);
}

void Engine::closeIfUnused(const std::string &key)
{
    auto it = outs_.find(key);
    if (it == outs_.end()) return;
    if (it->second->empty()) {
        it->second->closing.store(true);
        if (it->second->open) ma_device_uninit(&it->second->dev);   // megvárja a futó visszahívást
        outs_.erase(it);
    }
}

bool Engine::setRoute(Channel ch, const std::string &deviceName, std::string *err)
{
    if (ch == Pfl) {
        const bool ok = setRouteOne(Pfl, deviceName, err);
        if (ok) {
            setRouteOne(Pfl2, deviceName, nullptr);
            setRouteOne(Pfl3, deviceName, nullptr);
            setRouteOne(Pfl4, deviceName, nullptr);
            setRouteOne(Pfl5, deviceName, nullptr);
            setRouteOne(Pfl6, deviceName, nullptr);
            setRouteOne(Pfl7, deviceName, nullptr);
        }
        return ok;
    }
    if (ch == Player1) {
        const bool ok = setRouteOne(Player1, deviceName, err);
        if (ok) {
            setRouteOne(Vt, deviceName, nullptr);
            setRouteOne(Ovl1, deviceName, nullptr);
            setRouteOne(Ovl2, deviceName, nullptr);
        }
        return ok;
    }
    if (ch == Cart1) {
        const bool ok = setRouteOne(Cart1, deviceName, err);
        if (ok)
            for (int c = Cart1 + 1; c <= CartLast; ++c) setRouteOne(static_cast<Channel>(c), deviceName, nullptr);
        return ok;
    }
    return setRouteOne(ch, deviceName, err);
}

bool Engine::setRouteOne(Channel ch, const std::string &deviceName, std::string *err)
{
    if (!impl_->ok) {
        if (err) *err = i18n::textStd("A hangrendszer nem fut");
        return false;
    }
    if (routed_[ch] && routes_[ch] == deviceName && outs_.count(deviceName)) return true;

    if (routed_[ch]) releaseDevice(routes_[ch], ch);
    routed_[ch] = false;
    routes_[ch] = deviceName;

    OutDev *o = openDevice(deviceName, err);
    if (!o) return false;
    o->slots[ch].store(&sources_[ch], std::memory_order_release);
    routed_[ch] = true;
    return true;
}

Engine::OutDev *Engine::openDevice(const std::string &deviceName, std::string *err)
{
    auto it = outs_.find(deviceName);
    if (it == outs_.end()) {
        ma_device_id id;
        const ma_device_id *idPtr = nullptr;
        if (!deviceName.empty()) {
            ma_device_info *infos = nullptr;
            ma_uint32 n = 0;
            ma_context_get_devices(&impl_->ctx, &infos, &n, nullptr, nullptr);
            for (ma_uint32 i = 0; i < n; ++i) {
                if (deviceName == infos[i].name) {
                    id = infos[i].id;
                    idPtr = &id;
                    break;
                }
            }
            if (!idPtr) {
                if (err) *err = i18n::textStd("A kimenet nem található: ") + deviceName;
                return nullptr;
            }
        }
        auto dev = std::make_unique<OutDev>();
        dev->impl = impl_.get();
        for (int s = 0; s < Impl::kFeedSlots && dev->feedSlot < 0; ++s) {
            bool taken = false;
            for (auto &kv : outs_) taken = taken || kv.second->feedSlot == s;
            if (!taken) dev->feedSlot = s;
        }
        ma_device_config cfg = ma_device_config_init(ma_device_type_playback);
        cfg.playback.pDeviceID = idPtr;
        cfg.playback.format = ma_format_f32;
        cfg.playback.channels = kChannels;
        cfg.sampleRate = kRate;
        cfg.periodSizeInMilliseconds = 10;
        cfg.dataCallback = dataCallback;
        cfg.notificationCallback = deviceNotification;
        cfg.pUserData = dev.get();
        ma_result r = ma_device_init(&impl_->ctx, &cfg, &dev->dev);
        if (r == MA_SUCCESS) {
            dev->open = true;
            r = ma_device_start(&dev->dev);
        }
        if (r != MA_SUCCESS) {
            dev->closing.store(true);
            if (dev->open) ma_device_uninit(&dev->dev);
            if (err) *err = i18n::textStd("A kimenet nem nyitható meg: ") + ma_result_description(r);
            return nullptr;
        }
        dev->tapRing.assign(static_cast<size_t>(OutDev::kTapFrames) * 2, 0.f);
        dev->tap.store(tapOn_);
        if (auto pc = outProc_.find(deviceName); pc != outProc_.end()) {
            dev->pend = pc->second;
            dev->dirty.store(true);
            dev->procPreview.store(outProcPreview_.count(deviceName) > 0);
        }
        it = outs_.emplace(deviceName, std::move(dev)).first;
    }
    return it->second.get();
}

bool Engine::setMonitorOutput(bool on, const std::string &deviceName, AuxMode mode, const std::string &inputName, std::string *err)
{
    Impl::Aux &a = impl_->aux[0];
    a.on.store(false);
    if (impl_->auxInOpen) ma_device_uninit(&impl_->auxIn);
    impl_->auxInOpen = false;
    if (auxOpen_ && (!on || deviceName != auxDevice_)) {
        if (auto it = outs_.find(auxDevice_); it != outs_.end()) it->second->monitorOut.store(false);
        closeIfUnused(auxDevice_);
        auxOpen_ = false;
    }
    if (!on) return true;
    if (!impl_->ok) {
        if (err) *err = i18n::textStd("A hangrendszer nem fut");
        return false;
    }
    OutDev *o = openDevice(deviceName, err);
    if (!o) return false;
    if (mode == AuxInput) {
        ma_device_id id;
        const ma_device_id *idPtr = nullptr;
        if (!inputName.empty()) {
            ma_device_info *infos = nullptr;
            ma_uint32 n = 0;
            if (ma_context_get_devices(&impl_->ctx, nullptr, nullptr, &infos, &n) == MA_SUCCESS)
                for (ma_uint32 i = 0; i < n && !idPtr; ++i)
                    if (inputName == infos[i].name) id = infos[i].id, idPtr = &id;
        }
        ma_device_config cfg = ma_device_config_init(ma_device_type_capture);
        cfg.capture.pDeviceID = idPtr;
        cfg.capture.format = ma_format_f32;
        cfg.capture.channels = 2;
        cfg.sampleRate = kRate;
        cfg.periodSizeInMilliseconds = 10;
        cfg.dataCallback = auxInputCallback;
        cfg.pUserData = impl_.get();
        ma_result r = !inputName.empty() && !idPtr ? MA_NO_DEVICE : ma_device_init(&impl_->ctx, &cfg, &impl_->auxIn);
        if (r == MA_SUCCESS) {
            impl_->auxInOpen = true;
            r = ma_device_start(&impl_->auxIn);
        }
        if (r != MA_SUCCESS) {
            if (impl_->auxInOpen) ma_device_uninit(&impl_->auxIn);
            impl_->auxInOpen = false;
            if (auxOpen_) o->monitorOut.store(false);
            auxOpen_ = false;
            closeIfUnused(deviceName);
            if (err) *err = i18n::textStd("A bemenet nem nyitható meg: ") + ma_result_description(r);
            return false;
        }
    }
    auxDevice_ = deviceName;
    auxOpen_ = true;
    a.mode.store(mode);
    o->monitorOut.store(true);
    a.on.store(true, std::memory_order_release);
    return true;
}

void Engine::setMonitorLevel(float gain, bool mute)
{
    impl_->aux[0].gain.store(gain);
    impl_->aux[0].mute.store(mute);
}

void Engine::setPhonesProgram(bool on, float gain)
{
    impl_->aux[1].gain.store(gain);
    impl_->aux[1].on.store(on, std::memory_order_release);
}

float Engine::monitorPeak() { return impl_->aux[0].peak.exchange(0.f); }
float Engine::phonesPeak() { return impl_->aux[1].peak.exchange(0.f); }

void Engine::testToneMonitor(int ms)
{
    if (!auxOpen_) return;
    if (auto it = outs_.find(auxDevice_); it != outs_.end()) it->second->toneLeft.store(ms * kRate / 1000);
}

void Engine::setOutputProcessing(const std::string &deviceName, const stream::ProcConfig &cfg, bool preview)
{
    outProc_[deviceName] = cfg;
    if (preview) outProcPreview_.insert(deviceName);
    else outProcPreview_.erase(deviceName);
    auto it = outs_.find(deviceName);
    if (it == outs_.end()) return;
    OutDev *o = it->second.get();
    o->procPreview.store(preview, std::memory_order_relaxed);
    while (o->cfgLock.test_and_set(std::memory_order_acquire)) {}   // a hangszál csak rövid ideig tartja
    o->pend = cfg;
    o->dirty.store(true, std::memory_order_relaxed);
    o->cfgLock.clear(std::memory_order_release);
}

Engine::OutProcMeters Engine::outputProcMeters(const std::string &deviceName)
{
    OutProcMeters m;
    auto it = outs_.find(deviceName);
    if (it == outs_.end()) return m;
    m.active = it->second->procOn.load(std::memory_order_relaxed);
    m.lufs = it->second->mLufs.load(std::memory_order_relaxed);
    m.gainDb = it->second->mGain.load(std::memory_order_relaxed);
    m.limGrDb = it->second->mLim.load(std::memory_order_relaxed);
    return m;
}

MicChannel &Engine::micChannel(int slot) { return impl_->mics[std::clamp(slot, 0, kMics - 1)]; }

void Engine::setMicReturn(bool on) { impl_->retOn.store(on, std::memory_order_release); }

int Engine::readMicReturn(float *base, float *const mics[kMics], int maxFrames)
{
    Impl *im = impl_.get();
    const int m = im->retMaster.load(std::memory_order_acquire);
    if (m < 0 || maxFrames <= 0) return 0;
    auto avail = [im](int s) { return im->ret[s].wr.load(std::memory_order_acquire) - im->ret[s].rd.load(std::memory_order_relaxed); };
    // Bekapcsoláskor és a gazda kimenet váltásakor, vagy ha az olvasó lemaradt: a régi hang eldobva.
    if (m != im->retLast || avail(m) > kRate / 4) {
        im->retLast = m;
        for (int s = 0; s < Impl::kFeedSlots; ++s) {
            const int64_t a = avail(s), keep = s == m ? kRate / 50 : 0;
            if (a > keep) im->ret[s].rd.fetch_add(a - keep, std::memory_order_release);
        }
    }
    const int n = int(std::min<int64_t>(avail(m), maxFrames));
    if (n <= 0) return 0;
    std::fill(base, base + n, 0.f);
    for (int s = 0; s < Impl::kFeedSlots; ++s) {
        Impl::Ret &t = im->ret[s];
        const int64_t a = avail(s);
        if (s != m && a > n + kRate / 10) t.rd.fetch_add(a - n, std::memory_order_release);     // másik óra: a többlet kimarad
        const int take = int(std::min<int64_t>(avail(s), n));
        const int64_t rd = t.rd.load(std::memory_order_relaxed);
        for (int i = 0; i < take; ++i) base[i] += t.ring[size_t((rd + i) % Impl::kRetFrames)];
        if (s == m)
            for (int k = 0; k < kMics; ++k)
                for (int i = 0; i < n; ++i) mics[k][i] = im->retMic[k][size_t((rd + i) % Impl::kRetFrames)];
        t.rd.store(rd + take, std::memory_order_release);
    }
    return n;
}

void Engine::setProgramTap(bool on)
{
    tapOn_ = on;
    for (auto &kv : outs_) {
        // Bekapcsoláskor a régi tartalom eldobva: a rögzítés mostantól indul.
        kv.second->tapRd.store(kv.second->tapWr.load());
        kv.second->tap.store(on, std::memory_order_release);
    }
}

int Engine::readProgram(float *dst, int maxFrames)
{
    if (!tapOn_ || maxFrames <= 0) return 0;
    // Az A lejátszó kimenete az óra: ennyit olvasunk; a többi adást vivő kimenet ugyanennyit tesz hozzá.
    OutDev *master = nullptr;
    if (routed_[Player1]) {
        auto it = outs_.find(routes_[Player1]);
        if (it != outs_.end()) master = it->second.get();
    }
    if (!master)
        for (auto &kv : outs_)
            if (kv.second->tapWr.load() != kv.second->tapRd.load()) { master = kv.second.get(); break; }
    if (!master) return 0;
    auto avail = [](OutDev *o) { return o->tapWr.load(std::memory_order_acquire) - o->tapRd.load(std::memory_order_relaxed); };
    const int n = static_cast<int>(std::min<int64_t>(avail(master), maxFrames));
    if (n <= 0) return 0;
    std::memset(dst, 0, sizeof(float) * size_t(n) * 2);
    for (auto &kv : outs_) {
        OutDev *o = kv.second.get();
        int64_t a = avail(o);
        if (o != master && a > n + kRate / 2) {                     // lemaradt (másik óra): a többlet eldobva
            o->tapRd.fetch_add(a - n);
            a = n;
        }
        const int take = static_cast<int>(std::min<int64_t>(a, n));
        const int64_t rd = o->tapRd.load(std::memory_order_relaxed);
        for (int i = 0; i < take; ++i) {
            const int64_t at = ((rd + i) % OutDev::kTapFrames) * 2;
            dst[i * 2] += o->tapRing[at];
            dst[i * 2 + 1] += o->tapRing[at + 1];
        }
        o->tapRd.store(rd + take, std::memory_order_release);
    }
    return n;
}

void Engine::testTone(Channel ch, int ms)
{
    if (!routed_[ch]) return;
    auto it = outs_.find(routes_[ch]);
    if (it != outs_.end()) it->second->toneLeft.store(ms * kRate / 1000);
}

} // namespace eter
