// Az óraséma, az elem vagy a kategória átmenet-beállításának (ClockTrans) hatása egy átmenet tervére. Az adás (MainWindow)
// és a Mix editor ugyanezt használja, hogy a szerkesztő azt mutassa, ami szólni fog.
#pragma once
#include "audio/SmartMix.h"
#include "db/Database.h"

#include <algorithm>
#include <cmath>

namespace transplan {

struct Input {
    ClockTrans out, in;              // a kimenő és a bejövő elem érvényes beállítása
    qint64 unit = 1;                 // 1 ms ennyi egység (képkockában kRate / 1000, ezredmásodpercben 1)
    qint64 outCue = 0, outEnd = 0;   // a kimenő elem kezdőpontja és hallható vége
    qint64 inCue = 0, inEnd = 0;     // a bejövőé
    qint64 inIntro = 0;              // a bejövő zene intrójának vége (a fájl elejétől); 0: nincs, vagy nem zene
    qint64 mixOut = 0;               // az eddigi terv mix pontja
    qint64 markTail = 0;             // rövid elem a saját jelölőjén indítaná a következőt: ennyi hallatszik még belőle (0: nem ilyen)
};

struct Result {
    bool applies = false;            // hamis: a terv változatlan
    qint64 mixOut = 0;
    qint64 outEnd = -1;              // −1: a mix pont és a kiúsztatás adja
    int fadeOutMs = 0, fadeInMs = 0;
    double startLevelDb = 0;
    bool cut = false;                // csak a kiúsztatás változik (fadeIn, startLevel marad)
};

// Mennyivel lóghat rá a rövid elem vége a következő számra: −1, ha a jelölő jó, ahogy van; különben a szám intrójának hossza (vagy 0).
inline qint64 markOverlap(qint64 intro, qint64 tail, qint64 unit)
{
    intro = std::max<qint64>(0, intro);
    return tail <= std::max<qint64>(1000 * unit, intro > 0 ? intro + 500 * unit : 0) ? -1 : intro;
}

inline Result apply(const Input &x)
{
    Result r;
    const qint64 outEnd = std::max(x.outCue, x.outEnd);
    auto after = [&] {
        r.applies = true;
        r.mixOut = r.outEnd = outEnd;
        r.fadeOutMs = 100;           // csak a kattanás ellen
    };
    if (x.out.out == QLatin1String("intro")) {
        // A következő szám az elem alatt indul: az elem a szám intrójára fekszik (csak ha van intró, és belefér).
        const qint64 intro = x.inIntro > 0 ? x.inIntro - x.inCue : 0;
        if (intro <= 0 || outEnd - x.outCue > intro + 500 * x.unit) {
            after();
            return r;
        }
        r.applies = true;
        r.mixOut = x.out.align == 1 ? x.outCue : std::max(x.outCue, outEnd - intro);
        r.outEnd = outEnd;
        r.fadeOutMs = 150;
        r.startLevelDb = std::clamp(x.out.duckDb, -30.0, 0.0);
        r.fadeInMs = r.startLevelDb < 0 ? int(std::max<qint64>(100, (outEnd - r.mixOut) / x.unit)) : 0;
    } else if (x.out.out == QLatin1String("after") || x.in.in == QLatin1String("after")) {
        after();
    } else if (x.in.in == QLatin1String("outro")) {
        // Az elem az előző végére fekszik: vele együtt ér véget, alatta az előző kiúszik.
        r.applies = true;
        r.mixOut = std::max(x.outCue, outEnd - std::max<qint64>(0, x.inEnd - x.inCue));
        r.outEnd = outEnd;
        r.fadeOutMs = int(std::max<qint64>(100, (outEnd - r.mixOut) / x.unit));
    } else if (x.in.in == QLatin1String("cut")) {
        // A mix pontnál indul, az előzőt ½ mp alatt kiúsztatja.
        r.applies = r.cut = true;
        r.mixOut = x.mixOut;
        r.fadeOutMs = 500;
    } else if (x.markTail > 0) {
        // A sweeper vége nem szólhat bele az énekbe: csak a szám intrójára fekhet, a rövid lecsengés (1 mp) bármire.
        const qint64 intro = markOverlap(x.inIntro > 0 ? x.inIntro - x.inCue : 0, x.markTail, x.unit);
        if (intro < 0) return r;
        r.applies = true;
        r.mixOut = std::max(x.mixOut, outEnd - intro);
        r.outEnd = outEnd;
        r.fadeOutMs = 100;
    }
    return r;
}

// Az elem hallható vége (ms): a szám szintje alatt legfeljebb 24 dB-lel; endMs-nél (a fájl vagy a cue out vége) nem később.
inline qint64 audibleEndMs(const eter::MixProfile &pr, qint64 endMs)
{
    if (!pr.valid || pr.rawDb.empty()) return std::max<qint64>(0, endMs);
    const double thr = std::max(-60.0, pr.bodyDb - 24);
    int e = int(pr.rawDb.size()) - 1;
    while (e > 0 && pr.rawDb[size_t(e)] < thr) --e;
    return std::max<qint64>(0, std::min(endMs, qint64(e + 1) * 100));
}

// Rövid elem (jingle, sweeper, legfeljebb 30 mp) saját outro jelölője pontosabb, mint az elem vagy a kategória általános
// „Utána” beállítása: ilyenkor a jelölő érvényes. (A sorban vagy az órasémában megadott átmenet ennél erősebb.)
inline bool ownMarkerWins(const Item &it) { return it.userMixOutMs > 0 && it.durationMs > 0 && it.durationMs <= 30000; }

} // namespace transplan
