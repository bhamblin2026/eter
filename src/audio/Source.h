// Egy lejátszható csatorna (Lejátszó 1, Lejátszó 2 vagy előhallgatás).
// A dekódolás saját szálon tölt egy körpuffert; a hangkártya visszahívása
// (mixInto) ebből olvas, zárolás és memóriafoglalás nélkül.
#pragma once
#include "Decoder.h"
#include "Stream.h"

#include <algorithm>
#include <functional>
#include <memory>

#include <atomic>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace eter {

enum class FadeCurve { Quadratic = 0, Linear = 1, Log = 2, SCurve = 3 };

// Az úsztatás alakja: p = 0..1 előrehaladásnál a `from` és `to` erősítés közötti érték.
float fadeGain(FadeCurve curve, float from, float to, float p);

class Source {
public:
    Source();
    ~Source();

    // Felületi szálról hívható
    bool load(const std::string &path, std::string *err = nullptr);
    void unload();
    bool loaded() const { return loaded_.load(); }
    const std::string &path() const { return path_; }
    const std::string &title() const { return title_; }
    const std::string &artist() const { return artist_; }
    // Külső stream (http/https cím): a kapcsolódás és a formátum felismerése a dekódoló szálon történik, így a
    // load() nem blokkol. Ha a stream nem indul el (vagy végleg megszakad), az elem véget ér.
    bool isStream() const { return stream_ != nullptr || feed_ != nullptr; }
    bool isLine() const { return feed_ != nullptr; }
    // A vonalbemenet megnyitása (a hangmotor adja, hogy a bemeneti eszközt ő kezelje).
    using LineOpener = std::function<std::shared_ptr<PcmFeed>(const std::string &device, std::string *err)>;
    void setLineOpener(LineOpener f) { lineOpener_ = std::move(f); }
    std::string streamTitle() const { return stream_ ? stream_->streamTitle() : std::string(); }
    std::string streamState() const { return stream_ ? stream_->state() : std::string(); }

    // fadeInMs > 0: a megadott szintről (lineáris erősítés) úszik be.
    void play(int fadeInMs = 0, float fromGain = 0.f, FadeCurve curve = FadeCurve::Linear);
    void pause();
    void stop();                      // megáll és a kezdőpontra áll
    void seek(int64_t frame);
    void fadeOutAndStop(int ms, FadeCurve curve = FadeCurve::Quadratic);
    void setGain(float linear) { gain_.store(linear); }
    // A fő (OUT) fader: a hangra hat, a csatorna mérőjére (takePeaks) nem.
    void setMaster(float linear) { master_.store(linear); }
    // Halkítás beszéd alatt (voice track): 1,0 = nincs; a váltás kb. 0,2 mp alatt, kattanás nélkül megy végbe.
    void setDuck(float linear) { duck_.store(linear); }
    // Az elem hangerőgörbéje: (frame, lineáris erősítés) párok növekvő sorrendben; üres = nincs.
    // Felületi szálról hívható; a pontok között az erősítés dB-ben egyenletesen változik.
    // Az elem saját hangereje (a hangtárból): betöltéskor magától beáll, az útvonal szerint. A lekérdező a felületi
    // szálon állítható be; refreshItemGain() a szóló elemnél is átveszi az új értéket (kattanás nélkül).
    static void setGainLookup(std::function<float(const std::string &)> f);
    static float gainFor(const std::string &path);
    void refreshItemGain() { if (loaded()) itemGain_.store(gainFor(path_)); }
    void setItemGain(float g) { itemGain_.store(g); }        // másolatból játszott elemnél: az eredeti útvonalé
    float itemGain() const { return itemGain_.load(); }
    void setEnvelope(const std::vector<std::pair<int64_t, float>> &points);

    bool playing() const { return playing_.load(); }
    bool fading() const { return fadeTotal_.load() > 0 && fadeStops_.load(); }
    // Időnyújtás: a tempó változtatása változatlan hangmagassággal (1,02 = 2 %-kal gyorsabb). Csak álló, betöltött fájlnál
    // állítható; betöltéskor 1. A pozíció és a hossz továbbra is a fájl idejében értendő: lejátszás közben a pozíció
    // `tempó`-szor gyorsabban halad. A hangszál ettől nem dolgozik többet, a nyújtás a dekódoló szálon történik.
    bool setTempo(double tempo);
    double tempo() const { return tempo_.load(); }
    int64_t position() const;
    int64_t duration() const { return duration_.load(); }
    // Az elem beállított vége (Cue Out, a fájl elejétől): itt ér véget a lejátszás, mintapontosan, rövid (10 ms-os)
    // lecsengéssel. 0: a fájl vége. Ha a lejátszás már e pont után áll (oda kattintottak), a fájl végéig szól.
    void setEnd(int64_t frame) { end_.store(std::max<int64_t>(0, frame)); }
    int64_t end() const { return end_.load(); }
    int64_t playEnd() const                      // ahol a lejátszás véget ér
    {
        const int64_t d = duration_.load(), e = end_.load();
        return e > 0 && (d <= 0 || e < d) ? e : d;
    }
    // Ismétlés: a `from` és a vég (setEnd, ennek híján a fájl vége) közötti rész megszakítás nélkül újra és újra szól, amíg
    // le nem állítják. Betöltés után, indítás előtt hívandó; élő bemenetnél nincs. A pozíció körönként visszaugrik.
    bool setLoop(int64_t from);
    bool looping() const { return loop_.load(); }
    void setDuration(int64_t frames) { duration_.store(frames); }

    // Igaz, ha a legutóbbi hívás óta a lejátszás a végére ért vagy kiúszott.
    bool takeFinished() { return finished_.exchange(false); }
    bool finishedPending() const { return finished_.load(); }   // véget ért, de még senki nem dolgozta fel
    void takePeaks(float &l, float &r);

    // Hangszálról hívandó: hozzákeveri a saját jelét `out`-hoz.
    void mixInto(float *out, int frames, float *pre = nullptr);     // pre: ugyanez a csatorna hangereje (a fader) nélkül

private:
    void decodeLoop();
    void stopThread();

    static constexpr int64_t kRingFrames = kRate * 2;

    Decoder dec_;
    std::shared_ptr<StreamInput> stream_;   // csak a felületi szál állítja (load / unload)
    std::shared_ptr<PcmFeed> feed_;         // vonalbemenet (load / unload a felületi szálon)
    LineOpener lineOpener_;
    void lineLoop();
    std::atomic<bool> openPending_{false};  // a dekódoló szál nyitja meg (stream)
    bool streamStarted_ = false;            // a felületi szál használja
    std::string path_, title_, artist_;
    std::thread thread_;
    std::atomic<bool> quit_{false};
    std::atomic<bool> loaded_{false};

    std::vector<float> ring_;
    std::atomic<int64_t> wr_{0}, rd_{0};
    std::mutex ringMtx_;              // a hangszál csak try_lock-kal nyúl hozzá
    std::atomic<bool> decodedEof_{false};
    std::atomic<bool> flushPending_{false};
    std::atomic<int64_t> seekReq_{-1};

    std::atomic<bool> playing_{false};
    std::atomic<bool> finished_{false};
    std::atomic<int64_t> pos_{0};
    std::atomic<int64_t> duration_{0}, end_{0};
    std::atomic<bool> loop_{false};
    std::atomic<int64_t> loopFrom_{0}, loopTo_{0};   // loopTo_: 0, amíg a fájl tényleges vége nem ismert
    std::atomic<double> tempo_{1.0};
    double posFrac_ = 0;                // a pozíció törtrésze nyújtásnál (a ringMtx_ védi)
    std::atomic<float> gain_{1.f};
    std::atomic<float> master_{1.f};
    std::atomic<float> duck_{1.f};
    std::atomic<float> itemGain_{1.f};
    float itemGainNow_ = 1.f;           // csak a hangszál használja
    float duckNow_ = 1.f;               // csak a hangszál használja
    std::vector<std::pair<int64_t, float>> env_;   // a ringMtx_ védi (a hangszál is csak zárolva olvassa)
    float envAt(int64_t frame) const;
    std::atomic<int64_t> fadeTotal_{0}, fadeLeft_{0};
    std::atomic<float> fadeFrom_{1.f}, fadeTo_{0.f};
    std::atomic<int> fadeCurve_{0};
    std::atomic<bool> fadeStops_{true};
    std::atomic<float> peakL_{0.f}, peakR_{0.f};
};

} // namespace eter
