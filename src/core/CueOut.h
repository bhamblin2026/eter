// Cue out küszöb: a fájl végi csend levágása. A végpont (cue out) ott van, ahol a hang a fájl végén végleg a küszöb
// alá esik, plusz egy rövid lecsengés (hogy a halk farok ne vágódjon le élesen). Zenére és nem zenei elemre (jingle,
// hangsáv…) külön küszöb. A „Csend levágása” (elemszerkesztő, tömeges) és az importáláskori elemzés használja.
#pragma once
#include "db/Database.h"

#include <algorithm>

struct CueOutSettings {
    double musicDb = -50, jingleDb = -40;
    qint64 tailMs = 300;                // lecsengés a küszöb alatti ponttól
    bool onTrim = true;                 // a „Csend levágása” a cue outot is beállítja (csak ahol még nincs)
    bool onImport = false;              // az importáláskori (háttér)elemzés is

    static CueOutSettings load(Database *db)
    {
        CueOutSettings s;
        s.musicDb = db->setting("cue_out_music_db", "-50").toDouble();
        s.jingleDb = db->setting("cue_out_jingle_db", "-40").toDouble();
        s.tailMs = std::clamp<qint64>(db->setting("cue_out_tail_ms", "300").toLongLong(), 0, 5000);
        s.onTrim = db->setting("cue_out_trim", "1") == QLatin1String("1");
        s.onImport = db->setting("cue_out_import", "0") == QLatin1String("1");
        return s;
    }
    static bool isMusic(const Item &it) { return it.kind.isEmpty() || it.kind == QLatin1String("music"); }
    double thresholdFor(const Item &it) const { return isMusic(it) ? musicDb : jingleDb; }
};

// A cue out az utolsó, a küszöb fölötti pont (lastMs) után a lecsengéssel; 0, ha nincs mit levágni (a vég kevesebb mint
// minTrimMs-re van) vagy nincs hang.
inline qint64 cueOutAfterLast(qint64 lastMs, qint64 durMs, qint64 tailMs, qint64 minTrimMs = 250)
{
    if (lastMs <= 0 || durMs <= 0) return 0;
    const qint64 out = std::min(durMs, lastMs + std::max<qint64>(0, tailMs));
    return out <= durMs - minTrimMs ? out : 0;
}
