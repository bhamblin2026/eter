// Énekfelismerő neurális háló az intró-felismeréshez: egy kis konvolúciós háló (MobileNetV3-szerű, kb. 350 ezer súly),
// amely 40 ms-onként megmondja, mekkora valószínűséggel szól ének, rap, beszéd. A súlyok a szabadon felhasználható
// (MIT) EfficientSED „fmn04” modelljéből valók (scripts/export_vocal_model.py, THIRD-PARTY-NOTICES.md); a futtatása
// saját kód, külső könyvtár nem kell hozzá. Qt-mentes; a run() több szálból is hívható.
#pragma once
#include <cstddef>
#include <cstdint>
#include <memory>
#include <vector>

namespace eter {

class VocalNet {
public:
    enum Class { FemaleSinging, MaleSinging, ChildSinging, Singing, Rapping, SyntheticSinging, Choir, Chant, Humming,
                 Yodeling, Speech, FemaleSpeech, MaleSpeech, Whispering, kClasses };
    static constexpr int kRate16 = 16000;
    static constexpr int kSamples = kRate16 * 10;   // egy ablak: 10 mp, mono, 16 kHz
    static constexpr int kFrames = 250;             // ablakonként ennyi eredmény (25 / mp)
    static constexpr int kFps = 25;

    // A modellfájl (resources/models/vocal.bin) tartalma; nullptr, ha hibás vagy más változatú.
    static std::shared_ptr<const VocalNet> load(const uint8_t *data, size_t size);
    // Egy ablak kiértékelése: out[keret * kClasses + osztály] valószínűség (0 … 1), kFrames keret.
    void run(const float *pcm, std::vector<float> &out) const;

    // Az egész programban használt modell (indításkor kell megadni; nullptr: nincs, az intró-felismerés a régi módszerrel megy).
    static void setShared(std::shared_ptr<const VocalNet> net);
    static std::shared_ptr<const VocalNet> shared();

private:
    struct Layer {
        int type = 0;
        int in = 0, out = 0, kernel = 1, strideF = 1, strideT = 1, act = 0;
        std::vector<float> w, b, w2, b2;
    };
    std::vector<Layer> layers_;
};

} // namespace eter
