// Hangelemzés az ütemezőhöz: tempó (BPM) és hangnem becslése a fájlból.
#pragma once
#include <atomic>
#include <cstdint>
#include <string>

namespace eter {

// A szám tempója ütésszám/percben (60–200), a közepe körüli legfeljebb egy perc alapján. 0, ha nem állapítható meg
// (például beszéd, vagy nincs határozott ütem). `cancel` igazra állítva megszakítható.
double estimateBpm(const std::string &path, const std::atomic<bool> &cancel);

// A szám hangneme (core/MusicKey.h kódolás: 1–24; 0, ha nem állapítható meg, például beszéd vagy zaj).
// Kromagram (a 12 hangosztály energiája) a szám közepe körüli legfeljebb két percből, összevetve a dúr és moll
// hangnemprofilokkal. confidence: a legjobb és a második legjobb egyezés különbsége (0 … 1).
int estimateKey(const std::string &path, const std::atomic<bool> &cancel, double *confidence = nullptr);

// Az intró vége (ahol az ének belép), ezredmásodpercben a fájl elejétől; 0, ha nem található (például az ének
// rögtön indul, vagy nincs határozott váltás). Csak becslés: javaslatként kezelendő. bpm > 0: a talált pontot a
// legközelebbi erős ütéshez igazítja. A szám első legfeljebb 90 másodpercét (és legfeljebb a 60%-át) nézi.
// Régi módszer, modell nélkül (tartalék és összehasonlítás). A becslés: sávonkénti hangerő (16 sáv) változása a pont előtti és utáni 3 mp között, és ahol az ének sávja
// (250–3500 Hz) a középen szóló (nem oldalra keverő) hangban megerősödik.
int64_t estimateIntroMs(const std::string &path, double bpm, const std::atomic<bool> &cancel, std::string *debug = nullptr);

// Az intró vége az énekfelismerő hálóval (audio/VocalNet.h), a pontos indulás a hangelemzésből.
struct IntroEstimate {
    int64_t ms = 0;          // az intró vége a fájl elejétől; 0: nincs (hangszeres, az elején már énekelnek, vagy nem egyértelmű)
    int confidence = 0;      // 0 … 100; kIntroSure alatt érdemes ellenőrizni
    bool vocal = false;      // talált tartós éneket (akkor is, ha az rögtön az elején van, és ezért nincs intró)
    bool byModel = false;    // a háló döntött; hamis: nincs modell, a régi becslés (estimateIntroMs) eredménye
};
inline constexpr int kIntroSure = 60;
// A szám elejét 10 mp-es darabokban nézi, és megáll, amint tartós éneket talált; legfeljebb három percig (és legfeljebb a
// szám háromnegyedéig) keres. Tartós ének kell: egy-egy bekiáltás, vokál-effekt nem számít; a suttogást sem jelzi biztosan.
IntroEstimate estimateIntro(const std::string &path, double bpm, const std::atomic<bool> &cancel, std::string *debug = nullptr);

// Hook-javaslat: a [minMs, maxMs) tartomány leghangosabb lenMs hosszú része (jellemzően a refrén), az elejét egy közeli hangindításhoz
// igazítva. A kezdete ezredmásodpercben; −1: nem olvasható vagy megszakítva.
int64_t suggestHookMs(const std::string &path, int64_t minMs, int64_t maxMs, int64_t lenMs, const std::atomic<bool> &cancel);
} // namespace eter
