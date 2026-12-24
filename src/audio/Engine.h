// Hangmotor: kimeneti eszközök kezelése és a három csatorna útválasztása.
// Minden használatban lévő kimenethez egy eszköz nyílik; az ugyanarra a
// kimenetre állított csatornákat annak visszahívása keveri össze.
#pragma once
#include "Source.h"
#include "MicChannel.h"
#include "stream/Processor.h"

#include <array>
#include <map>
#include <set>
#include <memory>
#include <string>
#include <vector>

namespace eter {

struct DeviceInfo {
    std::string name;
    bool isDefault = false;
};

class Engine {
public:
    // Pfl2 … Pfl5: a Mix editor további előhallgató csatornái; mindig a Pfl kimenetén szólnak.
    // Vt: az adásban szóló voice track; mindig az 1-es lejátszó kimenetén szól.
    // Cart1 … Cart8: a cartwall hangjai; közös kimenetük a Cart1 útválasztásával állítható.
    // Ovl1, Ovl2: az átmenetre ráfektetett playlist-elemek; az 1-es lejátszó kimenetén szólnak.
    // Player3: a harmadik (C) lejátszó; saját kimenetre köthető.
    // Pfl6, Pfl7: a ráfektetett elemek előhallgatása a Mix editorban; a Pfl kimenetén szólnak.
    enum Channel { Player1 = 0, Player2 = 1, Pfl = 2, Pfl2 = 3, Vt = 4, Pfl3 = 5, Pfl4 = 6, Pfl5 = 7,
                   Cart1 = 8, CartLast = 15, Ovl1 = 16, Ovl2 = 17, Pfl6 = 18, Pfl7 = 19, Player3 = 20, ChannelCount = 21 };
    static constexpr int kOverlayVoices = 2;
    static constexpr int kCartVoices = 8;
    static constexpr int kRoutedChannels = 3;

    Engine();
    ~Engine();

    // backend: "" (automatikus), "pulseaudio", "alsa", "jack", "null"
    bool init(const std::string &backend, std::string *err = nullptr);
    void shutdown();
    bool ready() const;
    std::string backendName() const;

    std::vector<DeviceInfo> devices();

    // deviceName: "" = a rendszer alapértelmezett kimenete
    bool setRoute(Channel ch, const std::string &deviceName, std::string *err = nullptr);
    const std::string &route(Channel ch) const { return routes_[ch]; }
    bool routed(Channel ch) const { return routed_[ch]; }

    Source &source(Channel ch) { return sources_[ch]; }
    void testTone(Channel ch, int ms = 1200);

    // Felvétel az alapértelmezett bemenetről (mikrofon), mono, 48 kHz.
    // Felvétel a megadott bemenetről (üres: az alapértelmezett), egy vagy két csatornán.
    bool startRecording(std::string *err = nullptr, const std::string &device = {}, int channels = 1);
    std::vector<float> takeRecorded();   // az eddig felvett, még ki nem olvasott minták (hosszú felvételhez, folyamatos íráshoz)
    void recordPeaks(float &l, float &r);
    void refreshItemGains() { for (Source &s : sources_) s.refreshItemGain(); }             // az elemek saját hangereje változott: a betöltött csatornák is átveszik
    std::vector<float> stopRecording();
    bool recording() const;
    float recordPeak();                // csúcsszint a legutóbbi lekérdezés óta

    // Kiegyenlítés egy kimeneten (például külső hangprocesszor, Stereo Tool felé): AGC, kompresszor és limiter a kimenet
    // eszköz saját hangszálán (a felület szála nem terhelődik). Eszközönként állítható; ha az eszköz még nincs megnyitva,
    // a beállítás megnyitáskor él. Csak az adásba szóló csatornákat vivő kimeneten dolgozik; a rögzítés és a stream
    // a feldolgozatlan jelet kapja.
    void setOutputProcessing(const std::string &deviceName, const stream::ProcConfig &cfg, bool preview = false);   // preview: csak előhallgatást vivő kimeneten is dolgozik
    struct OutProcMeters { bool active = false; float lufs = -70, gainDb = 0, limGrDb = 0; };
    OutProcMeters outputProcMeters(const std::string &deviceName);

    // Adásrögzítéshez: az adásba szóló csatornák (lejátszók, voice track, ráfektetés, cartwall) jele, az előhallgatás
    // és a teszthang nélkül, sztereó 48 kHz. A felület szálán hívandó; ha több kimenet visz adást, összeadja őket.
    void setProgramTap(bool on);
    bool programTap() const { return tapOn_; }
    int readProgram(float *dst, int maxFrames);        // ennyi képkocka került dst-be

    // Bemenetek a streamhez (pl. keverőpult a hangkártya bemenetén): sztereó 48 kHz, eszközönként egy gyűrűtár.
    // Ugyanazt az eszközt több enkóder is használhatja (hivatkozásszámlálva). "" = az alapértelmezett bemenet.
    std::vector<DeviceInfo> captureDevices();
    bool openInput(const std::string &deviceName, std::string *err = nullptr);
    void closeInput(const std::string &deviceName);
    int readInput(const std::string &deviceName, float *dst, int maxFrames);   // a felület szálán
    // Vonalbemenet egy lejátszóba (Source „line:” útvonal): a bemenetet kizárólag ez olvassa, a lejátszó saját szálán.
    // Ha az eszközt már más használja (stream-bemenet, beszédfelvétel, másik vonalbemenet), nem nyitható meg.
    std::shared_ptr<PcmFeed> openLineFeed(const std::string &deviceName, std::string *err = nullptr);

    // Belehallgatás: kívülről (egyetlen író szálról, pl. a stream enkóderéből) jövő sztereó 48 kHz-es jel az
    // előhallgatás kimenetén. A kimenet ~150 ms-ot pufferel; ha az író lemarad vagy siet, igazodik.
    void setMonitor(bool on);
    bool monitoring() const;
    void pushMonitor(const float *stereo, int frames);

    // Monitor- és fejhallgató-kimenet. A monitor külön eszköz a stúdió hangfalának: az adást, az előhallgatást vagy egy
    // bemenetet (mikrofon) hallja. A fejhallgató az előhallgatás kimenete; kérésre az adás is szól benne, amíg nincs
    // előhallgatás. Az adás jelét nem érinti: a saját puffereikből szólnak (kb. 60 ms késéssel), az eszközök órájának
    // eltérését követve. Ami egy eszközön eleve szól, azt még egyszer nem keveri hozzá.
    enum AuxMode { AuxProgram = 0, AuxPreview = 1, AuxInput = 2 };
    bool setMonitorOutput(bool on, const std::string &deviceName, AuxMode mode, const std::string &inputName, std::string *err = nullptr);
    bool monitorOutputOn() const { return auxOpen_; }
    const std::string &monitorOutputDevice() const { return auxDevice_; }
    void setMonitorLevel(float gain, bool mute);
    void setPhonesProgram(bool on, float gain);      // az adás a fejhallgatóban, ha nincs előhallgatás
    void testToneMonitor(int ms = 1200);
    float monitorPeak();                             // csúcsszint a legutóbbi lekérdezés óta (0: monitor, a fejhallgatóé phonesPeak)
    float phonesPeak();

    // Távoli mikrofonok (telefon, laptop a hálózaton): az A lejátszó kimenetén, az adásba keverve szólnak (a rögzítés, a
    // stream és a monitor is hallja). micChannel: nyitás, zárás, hangerő; a hangot a hálózati szál írja bele.
    static constexpr int kMics = 4;
    MicChannel &micChannel(int slot);
    // Az adás visszaküldése a mikrofonoknak: `base` a mikrofonok nélküli adás (mono), `mics[k]` a k. mikrofon adásba ment
    // hangja, mintára egy időben. Egyetlen (hálózati) szál hívhatja. A visszaadott érték a minták száma.
    void setMicReturn(bool on);
    int readMicReturn(float *base, float *const mics[kMics], int maxFrames);

    struct Impl;
    struct OutDev;
    struct Recorder;
    struct InputDev;

private:
    void releaseDevice(const std::string &key, Channel ch);
    OutDev *openDevice(const std::string &deviceName, std::string *err);   // már nyitva: az; különben megnyitja
    void closeIfUnused(const std::string &key);
    bool setRouteOne(Channel ch, const std::string &deviceName, std::string *err);

    std::unique_ptr<Impl> impl_;
    std::array<Source, ChannelCount> sources_;
    std::array<std::string, ChannelCount> routes_;
    std::array<bool, ChannelCount> routed_{};
    std::map<std::string, std::unique_ptr<OutDev>> outs_;
    std::set<std::string> outProcPreview_;                // ezeken az előhallgatás önmagában is feldolgozott
    std::map<std::string, stream::ProcConfig> outProc_;   // eszközönként a kiegyenlítés beállítása
    std::unique_ptr<Recorder> rec_;
    std::map<std::string, std::unique_ptr<InputDev>> inputs_;
    bool auxOpen_ = false;
    std::string auxDevice_;
    bool tapOn_ = false;
    std::vector<float> tapMix_;
};

} // namespace eter
