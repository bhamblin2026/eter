// Egy hangfájl hangossága: integrált hangosság (ITU-R BS.1770-4, kapuzva) és true peak (4× túlmintavételezés).
#pragma once
#include <atomic>
#include <string>

namespace eter {

struct Loudness {
    bool ok = false;             // olvasható volt, és van benne mérhető hang
    double lufs = -99;           // integrált hangosság (LUFS)
    double peakDb = -99;         // legnagyobb true peak (dBTP)
};
Loudness measureLoudness(const std::string &path, const std::atomic<bool> &cancel);

// Az erősítés (dB), amivel az elem a célhangosságra kerül úgy, hogy a csúcsa a megadott határ alatt marad.
double loudnessGain(const Loudness &m, double targetLufs, double maxPeakDb);

} // namespace eter
