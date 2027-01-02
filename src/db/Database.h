// SQLite adatbázis: hangtár, kategóriák, playlist, adásnapló.
#pragma once
#include <QSqlDatabase>
#include <QMutex>
#include "core/StationTime.h"
#include "db/ServerSync.h"

#include <QDate>
#include <QDateTime>
#include <QHash>
#include <QJsonObject>
#include <QObject>
#include <functional>
#include <QSet>
#include <QString>
#include <QStringList>
#include <algorithm>
#include <QVector>

struct Category {
    int id = 0;
    QString kind, name, color;
    int itemCount = 0;              // a saját elemei (és playlistjei)
    int parentId = 0;               // szülő kategória (alkategória); 0 = a típus alatt, gyökér
    int depth = 0;                  // a fában: 0 = gyökér
    int branchCount = 0;            // az egész ág elemszáma (a kategória és minden alkategóriája)
    QString path;                   // „THE MIX › 80s › Rock” (gyökérnél a név)
    QString label() const { return path.isEmpty() ? name : path; }
};

// Az óraséma elemének átmenete (Ütemező → Óraséma → Átmenet), a playlist sorában is: hogyan jön az elem az előző
// után (in), és hogyan jön utána a következő (out). Tárolva egy szövegként: „in:out:igazítás:halkítás”.
//   in:  auto (az automatikus mix), after (egymás után, átfedés nélkül), outro (az előző szám végére fekszik, az alatta
//        kiúszik), cut (a mix pontnál indul, az előzőt ½ mp alatt kiúsztatja)
//   out: auto, after (a következő a hallható vége után), intro (a következő szám alatta indul: az elem a szám intrójára
//        fekszik; csak megjelölt intrónál, különben egymás után)
//   align (intro): 0 = az elem vége az intró végére esik, 1 = a számmal együtt indul; duck: alatta a zene (dB).
struct ClockTrans {
    QString in = QStringLiteral("auto"), out = QStringLiteral("auto");
    int align = 0;
    double duckDb = -6;
    QString fixedMode;              // fix időpontú elemnél: "" = az általános szabály, "hard" = az időben kiúsztat, "soft" = megvárja a szólót
    // Soft fix pontnál az ablak: később (softWindowMin) és korábban (softEarlyMin) legfeljebb ennyi perc; −1 = az általános
    // beállítás (Ütemező → Szabályok → Soft fix pontok), kSoftAny (csak korábban) = bármennyivel, a pont soha nem vár.
    static constexpr int kSoftAny = 99;
    int softWindowMin = -1;
    int softEarlyMin = -1;
    // Töltelék: a program tette a fix pont elé egy hiány kitöltésére. Csak a hiányt tölti ki: a fix pontnál kiúszik, és
    // az időszámításban is csak ennyit számít (a hossza nem tol el és nem szorít ki semmit). Csak a playlist sorában.
    bool filler = false;
    // Kihagyható-e, amikor a program a fix pontokhoz igazít: 0 = az általános szabályok szerint, 1 = soha nem marad ki (ha nem
    // fér a fix pont elé, utána szól), 2 = elsőként marad ki.
    int drop = 0;
    bool noStretch = false;         // az időnyújtás nem nyúl hozzá (a playlist sorában, az elemnél vagy a kategóriánál)
    // Az automatikus igazítás nyoma a playlist sorában: Out = kivette (a sor ilyenkor parkol, a helyén marad), In = betette,
    // Keep = a kezelő visszaállította, az igazítás többé nem veszi ki. Kikapcsoláskor az Out visszajön, az In kikerül.
    enum Adjust { NoAdjust, Out, In, Keep };
    int adjust = NoAdjust;
    ClockTrans withoutAdjust() const { ClockTrans t = *this; t.adjust = NoAdjust; return t; }     // másolathoz, tervhez
    bool isAuto() const { return in == QLatin1String("auto") && out == QLatin1String("auto"); }
    bool isPlain() const { return isAuto() && fixedMode.isEmpty() && !filler && !drop && !noStretch && !adjust; }     // nincs mit tárolni
    QString toString() const
    {
        if (isPlain()) return QStringLiteral("");
        QString s = QStringLiteral("%1:%2:%3:%4:%5").arg(in, out).arg(align).arg(duckDb).arg(fixedMode);
        // 6. mező: később, 7. mező: korábban (a 0.110-es, csak 6 mezős alakban a 6. mindkét oldal volt).
        if (fixedMode == QLatin1String("soft") && (softWindowMin >= 0 || softEarlyMin >= 0))
            s += QStringLiteral(":%1:%2").arg(softWindowMin >= 0 ? QString::number(softWindowMin) : QString(),
                                              softEarlyMin >= 0 ? QString::number(softEarlyMin) : QString());
        // 8. mező: jelzők. F = töltelék, N = soha nem marad ki, E = elsőként marad ki, S = időnyújtás nélkül, R / A / K = az igazítás kivette / betette / nem veheti ki.
        const QString flags = (filler ? QStringLiteral("F") : QString()) + (drop == 1 ? QStringLiteral("N") : drop == 2 ? QStringLiteral("E") : QString())
                              + (noStretch ? QStringLiteral("S") : QString())
                              + (adjust == Out ? QStringLiteral("R") : adjust == In ? QStringLiteral("A") : adjust == Keep ? QStringLiteral("K") : QString());
        if (!flags.isEmpty()) s += QString(7 - int(s.count(QLatin1Char(':'))), QLatin1Char(':')) + flags;
        return s;
    }
    static ClockTrans fromString(const QString &s)
    {
        ClockTrans t;
        const QStringList p = s.split(QLatin1Char(':'));
        if (p.size() >= 2) {
            t.in = p[0].isEmpty() ? QStringLiteral("auto") : p[0];
            t.out = p[1].isEmpty() ? QStringLiteral("auto") : p[1];
        }
        if (p.size() >= 3) t.align = p[2].toInt();
        if (p.size() >= 4) t.duckDb = std::clamp(p[3].toDouble(), -30.0, 0.0);
        if (p.size() >= 5 && (p[4] == QLatin1String("hard") || p[4] == QLatin1String("soft"))) t.fixedMode = p[4];
        if (t.fixedMode == QLatin1String("soft")) {
            if (p.size() >= 6 && !p[5].isEmpty()) t.softWindowMin = std::clamp(p[5].toInt(), 0, 10);
            if (p.size() >= 8 && p[5].isEmpty() && p[6].isEmpty()) {
                // általános ablak (csak a jelzők miatt hosszabb a szöveg)
            } else if (p.size() >= 7) {
                if (!p[6].isEmpty()) t.softEarlyMin = p[6].toInt() >= kSoftAny ? kSoftAny : std::clamp(p[6].toInt(), 0, 10);
            } else {
                t.softEarlyMin = t.softWindowMin;      // régi alak: egy, mindkét oldalra érvényes ablak
            }
        }
        if (p.size() >= 8) {
            t.filler = p[7].contains(QLatin1Char('F'));
            t.noStretch = p[7].contains(QLatin1Char('S'));
            t.drop = p[7].contains(QLatin1Char('N')) ? 1 : p[7].contains(QLatin1Char('E')) ? 2 : 0;
            t.adjust = p[7].contains(QLatin1Char('R')) ? Out : p[7].contains(QLatin1Char('A')) ? In : p[7].contains(QLatin1Char('K')) ? Keep : NoAdjust;
        }
        return t;
    }
};

struct Item {
    int id = 0;
    int categoryId = 0;             // a fő kategória (ez látszik a hangtárban, ez szól a mix sablonnál)
    QVector<int> extraCategories;   // további kategóriák (25. séma): az ütemező és a szűrők ezekben is megtalálják
    bool inCategory(int c) const { return c && (categoryId == c || extraCategories.contains(c)); }
    bool inAnyCategory(const QSet<int> &cats) const
    {
        if (cats.contains(categoryId)) return true;
        for (int c : extraCategories)
            if (cats.contains(c)) return true;
        return false;
    }
    QString categoryName, kind, color;
    QString title, artist, path;
    qint64 durationMs = 0;
    qint64 lastPlayedAt = 0;        // Unix idő, 0 = még nem szólt
    qint64 mixOutMs = 0;            // ahol a következő elem indul; 0 = még nem ismert
    qint64 userMixOutMs = 0;        // a Mix editorban a számhoz mentett mix pont; 0 = nincs
    qint64 cueInMs = 0;             // innen indul a lejátszás
    qint64 fadeOutMs = -1;          // a számhoz mentett kiúsztatás; −1 = alapértelmezett
    QString fadeCurve;              // "linear", "log", "scurve" vagy üres
    qint64 introMs = 0;             // az intro vége (az ének kezdete); 0 = nincs megadva
    qint64 cueOutMs = 0;            // a számhoz mentett vég (itt hallgat el); 0 = nincs megadva
    qint64 mixInMs = 0;             // ez a pont illeszkedik az előző elem outro kezdetéhez (a kezdőpont után); 0 = a kezdőpont
    int energy = 0;                 // 1 nagyon nyugodt … 5 nagyon pörgős; 0 = nincs megadva
    double bpm = 0;                 // tempó; 0 = nem ismert
    int musicKey = 0;               // hangnem 1..24 (core/MusicKey.h); 0 = nem ismert
    int analysisVer = 0;            // a háttérelemzés verziója, amellyel már megnézte
    int vocal = 0;                  // ének (core/Vocal.h); 0 = nem ismert
    QString genre;                  // műfaj (szabad szöveg); üres = nincs megadva
    int dayparts = 0;               // napszakok bitmaszkja (lásd daypartOf); 0 = bármikor szólhat
    QString volumeEnv;              // hangerőgörbe (core/VolumeEnvelope.h: "ms:dB;…"); üres = változatlan hangerő
    qint64 autoIntroMs = -1;        // az intró-felismerés javaslata; −1 = nem nézte, 0 = nem talált
    int autoIntroConf = -1;         // a javaslat bizonyossága 0–100; −1 = nem ismert (régi módszer, vagy újraszámolásra vár)
    qint64 addedAt = 0;             // mikor került a hangtárba (unix mp)
    int playCount = 0;
    qint64 fileSize = 0;
    QString comment;                // megjegyzés (szabad szöveg)
    int ending = 0;                 // a befejezés: 0 = automatikus (a hullámformából), 1 = kiúszó, 2 = hirtelen
    int restHours = 0;              // saját rotáció: legalább ennyi óra két lejátszás között; 0 = az általános szabály
    int validFrom = 0, validUntil = 0;   // érvényesség (ÉÉÉÉHHNN, mindkét nap beleszámít); 0 = nincs korlát
    static int dayKey(const QDate &d) { return d.isValid() ? d.year() * 10000 + d.month() * 100 + d.day() : 0; }
    int validFromMin = 0, validUntilMin = 1439;   // a kezdő és a záró napon belül (perc)
    int validDays = 0;              // a hét érvényes napjai bitmaszkként (1 = hétfő … 64 = vasárnap); 0 = minden nap
    bool dayAllowed(int day) const
    {
        return !validDays || (validDays & (1 << (QDate(day / 10000, day / 100 % 100, day % 100).dayOfWeek() - 1)));
    }
    // A nap valamelyik részében érvényes-e.
    bool validOn(int day) const { return (!validFrom || day >= validFrom) && (!validUntil || day <= validUntil) && dayAllowed(day); }
    // A nap adott percében (0–1439) érvényes-e.
    bool validAt(int day, int minute) const
    {
        return validOn(day) && !(day == validFrom && minute < validFromMin) && !(day == validUntil && minute > validUntilMin);
    }
    bool validAt(const QDateTime &t) const { return validAt(dayKey(t.date()), t.time().hour() * 60 + t.time().minute()); }
    int rotWeight = 1;              // a változat súlya a szám rotációjában (core/CartRotation.h)
    int cartNo = 0, version = 0;    // szám és változata („1204-2”); 0 = nincs
    QString number() const;         // a beállított alakban (core/CartNumbers.h)
    QString client, talent, outCue; // ügyfél, bemondó, kimenő szöveg (az utolsó szavak)
    QString coopName;               // közös reklám: a partner; üres = nem közös
    int coopPct = 0;                // a partner része (%)
    double gainDb = 0;              // ennyivel hangosabban vagy halkabban szól (a fájl nem változik)
    double lufs = 0, peakDb = 0;    // mért hangosság; 0 = nincs megmérve, −99 = végig csend
    bool gainManual = false;        // a gainDb kézi, a mérés nem írja át
    bool measured() const { return lufs != 0; }
    static constexpr const char *kNoAudio = "nohang:";       // az útvonal helyén: még nincs hangja
    bool noAudio() const { return path.startsWith(QLatin1String(kNoAudio)); }
    bool hasAudioFile() const { return !path.isEmpty() && !noAudio() && !path.contains(QLatin1String("://")); }
    qint64 modifiedAt = 0;          // az adatok utolsó kézi módosítása (unix mp); 0 = még nem módosították
    bool enabled = true;            // kikapcsolt elem: az ütemező és a kitöltés nem választja (Hangtár → Kikapcsolt elemek)
    QString disabledReason;
    qint64 disabledAt = 0;          // unix mp
    ClockTrans trans;               // kilépés a következő elemre (például a következő szám intrójára); auto = a kategória szerint
    // Ennyi ideig tölti ki az adást: a kezdőponttól a mix pontig, ennek híján a végéig, egy becsült átfedéssel. (A
    // jelölőpontok a fájl elejétől mért helyek.)
    qint64 airEndMs() const                 // amennyi ideig szól: a kezdőponttól a végpontig
    {
        const qint64 end = cueOutMs > 0 && (durationMs <= 0 || cueOutMs < durationMs) ? cueOutMs : durationMs;
        return std::max<qint64>(0, end - cueInMs);
    }
    qint64 airMs() const
    {
        const qint64 end = cueOutMs > 0 && (durationMs <= 0 || cueOutMs < durationMs) ? cueOutMs : durationMs;
        const qint64 to = mixOutMs > 0 ? (end > 0 ? std::min(mixOutMs, end) : mixOutMs) : end - (end - cueInMs > 30000 ? 3000 : 0);
        return std::max<qint64>(0, to - cueInMs);
    }
    // Az intró hossza a kezdőponttól (az introMs a fájl elejétől mért pozíció: az ének kezdete). Ha a kezdőpont az
    // intró vége után van, nincs intró.
    // Hook: a szám ajánlójába kerülő részlet (a fájl elejétől); hookOutMs 0: nincs megjelölve. 45. séma.
    qint64 hookInMs = 0, hookOutMs = 0;
    bool hasHook() const { return hookOutMs > hookInMs && hookOutMs > 0; }
    qint64 introLenMs() const { return introMs > cueInMs ? introMs - cueInMs : 0; }
    // A javaslatot érdemes meghallgatni elfogadás előtt (eter::kIntroSure alatti, vagy a régi módszerrel készült).
    bool autoIntroUnsure() const { return autoIntroMs > 0 && autoIntroConf < 60; }
    qint64 autoIntroLenMs() const { return autoIntroMs > cueInMs ? autoIntroMs - cueInMs : 0; }
};

struct AnalysisJob {
    int id = 0;
    QString path;
    bool needBpm = false, needKey = false;
    bool needIntro = false;
    double bpm = 0;                 // a már ismert tempó (az intró végének ütemhez igazításához)
};

// Számkérés a weboldalról (Beállítások → Weboldal).
struct WebRequest {
    int id = 0;
    int remoteId = 0;               // az azonosítója a weboldalon
    int itemId = 0;
    QString title, artist;
    qint64 requestedAt = 0;         // unix mp
    QString status;                 // pending, queued, played, rejected, invalid, removed
    int entryId = 0;                // a playlist sora, amíg benne van
};


struct Entry {
    int id = 0;
    int playlistId = 0;
    int playlistKey = 0;            // ÉÉÉÉHHNNÓÓ – a sorrend ellenőrzéséhez
    QString source = "manual";      // "manual" vagy "scheduler"
    int fixedStartS = -1;           // fix kezdés az órán belül (mp), −1 = nincs
    int groupId = 0;                // kézzel készített playlist blokkja; 0 = nem tartozik blokkhoz
    QString groupName;
    bool overlay = false;           // az előtte és utána szóló elem átmenetére van ráfektetve
    qint64 overlayOffsetMs = 0;     // a kezdése a két elem közti mix ponthoz képest (negatív: előtte)
    ClockTrans trans;               // az óraséma szerinti átmenet (Ütemező → Óraséma → Átmenet)
    double overlayDuckDb = 0;       // ennyivel halkul alatta a zene
    QString note;                   // felirat a sor előtt (az órasémák „Jegyzet” eleme); üres = nincs
    bool parked = false;            // kihagyva, de a helyén marad (Delete / Shift+Delete); nem szól, nem számít az időbe
    int locked = 0;                 // 1: zárolt elem, 2: zárolt sorrend
    QString lockInfo;               // ki, mikor, miért (JSON)
    int rot = 0;                    // 0: ez a változat, 1: rotáló, betöltéskor dől el, 2: rotálva eldőlt
    Item item;
};

// Heti rács (előbeállítás). Az 1-es mindig megvan; az üres név a kijelzésben „Alap”.
struct WeekGrid {
    int id = 0;
    QString name;
    int position = 0;
};

// Időszak, amíg egy heti rács érvényes (yearly: minden évben, csak a hónap és a nap számít; átnyúlhat az év végén).
struct WeekGridPeriod {
    int id = 0;
    int gridId = 0;
    QDate from, to;
    bool yearly = false;
    bool contains(const QDate &d) const
    {
        if (!yearly) return d >= from && d <= to;
        const int md = d.month() * 100 + d.day(), a = from.month() * 100 + from.day(), b = to.month() * 100 + to.day();
        return a <= b ? (md >= a && md <= b) : (md >= a || md <= b);
    }
};

// Kézzel készített, elmentett playlist (a Playlist szerkesztőből).
struct SavedPlaylist {
    int id = 0;
    int categoryId = 0;
    QString name, categoryName, color;
    int count = 0;
    qint64 durationMs = 0;
};

// Egyedi mix két szomszédos playlist-sor között.
struct Transition {
    int toEntryId = 0, fromEntryId = 0;   // toEntryId == 0: nincs ilyen
    qint64 mixOutMs = 0;
    qint64 outEndMs = 0;                  // a kimenő elem itt hallgat el (a saját idejében); 0 = a mix pont + kiúsztatás
    qint64 fadeOutMs = 0;                 // a vég előtti kiúsztatás hossza
    QString fadeOutCurve = "scurve";
    qint64 cueInMs = 0;
    qint64 fadeInMs = 0;
    double startLevelDb = 0;
    int vtItemId = 0;                     // voice track az átmenet fölött; 0 = nincs
    qint64 vtOffsetMs = 0;                // a kezdése a mix ponthoz képest (negatív: előtte)
    double vtDuckDb = -9;                 // ennyivel halkul alatta a zene
};

struct Clock {
    int id = 0;
    QString name, color;
};

struct ClockSlot {
    int id = 0;
    int clockId = 0;
    int position = 0;
    QString type = "category";      // "category", "item", "fill", "note", "ads" (reklámblokk: a count a blokkhely sorszáma az órában)
    int categoryId = 0;
    int itemId = 0;
    int count = 1;
    int fixedOffsetS = -1;          // −1 = folytatólagos
    int energyMin = 0, energyMax = 0;   // a választható elemek energiája; 0 = nincs korlát
    int adGroupId = 0;              // „ads”: melyik blokkcsoport helyei között sorszám a count
    bool backtime = false;          // „ads”: a blokk a következő fix pontnál (vagy az óra végén) ér véget (visszaidőzítés)
    bool ownOnly = false;           // „category”/„fill”: csak a kategória saját elemei (különben az egész ága, az alkategóriákkal)
    bool upToFit = false;           // „category”: legfeljebb count darab, de csak amennyi a következő fix pontig elfér
    QString note;                   // "note": a playlistben megjelenő felirat (nem szól, nem foglal időt)
    int sweeperCategoryId = 0;      // sweeper az ide vezető átmenetre ebből a kategóriából; 0 = nincs
    double sweeperDuckDb = -6;      // ennyivel halkul alatta a zene
    ClockTrans trans;               // az elem átmenete (belépés, kilépés)
    QString label;                  // megjelenítéshez: kategória vagy elem neve
    QString kind, color;
    // Súlyozott kategóriaválasztás: (kategória, százalék) párok; üres = csak a categoryId kategóriából választ.
    QVector<QPair<int, int>> weights;
    // „hooks”: hook-ajánló (az adatbázisban „note” típusú sor, hook_count > 0). A források: elem azonosítója, vagy −kategória; 0 = nincs.
    int hookCount = 3, hookLenS = 8;
    bool hookMarkedOnly = false;
    int hookPick = 0;               // 0: a következő számok, 1: véletlenszerűen az órából, 2: véletlenszerűen időablakból
    int hookWindowMin = 60;         // az időablak hossza percben (hookPick 2)
    int hookSkip = 0;               // az ajánló utáni ennyi számot nem ajánlja
    bool hookUnique = false;        // egy szám ne szerepeljen az óra két ajánlójában
    int hookIntro = 0, hookSfx = 0, hookOutro = 0;
};

// Hook-ajánló egy sora a playlistben (hook_promos): amiből a hangja készül. A számok a sor után következők (MainWindowHooks.cpp).
struct HookPromo {
    int itemId = 0;                 // a hangtárelem, amelyet a playlist lejátszik
    int count = 3;                  // ennyi szám
    int lenS = 8;                   // a részlet hossza, ha a számnak nincs megjelölt hookja
    bool markedOnly = false;        // csak a megjelölt hookú számok
    int pick = 0, windowMin = 60, skip = 0;     // a számok kiválasztása (ClockSlot::hookPick, hookWindowMin, hookSkip)
    bool unique = false;
    QString picked;                 // a legutóbb kiválasztott számok (items.id, vesszővel): a sorsolás ettől marad meg
    int introItem = 0, sfxItem = 0, outroItem = 0;
    QString sig;                    // amiből a mostani hang készült; üres: még nem készült el
};

// Beszórás az óraséma szintjén: a zenei nyílások elemét `percent` százalék eséllyel a kategória egy eleme váltja.
struct ClockInject {
    int id = 0, clockId = 0, categoryId = 0;
    int percent = 10;
    QString fromMd, toMd;           // „HH-NN” időablak (évente ismétlődik); üres = mindig él
    QString label, color;           // megjelenítéshez: a kategória neve és színe
    bool activeOn(const QDate &day) const;
};

// Reklámkampány: érvényesség, heti rács (nap × óra adásszám), a spotjai (forgatva) és a blokkon belüli helye.
// Blokkcsoport: a blokkhelyek és a kampányok egy-egy csoporthoz tartoznak, és a kampány csak a saját csoportja blokkjaiba kerülhet
// (például reklám :10 és :40, rövid műsorok :25). A 0-s az alapcsoport: a beállításai a settings táblában vannak (ad_block_…). 46. séma.
struct AdGroup {
    int id = 0;
    QString name, color = QStringLiteral("#f5a524");
    int maxBlockS = 180, maxSpots = 6;
    int introItem = 0, outroItem = 0;
    bool hardFixed = false;
    bool named = true;              // az alapcsoportnál: kapott-e saját nevet
    // Blokkhossz és feltöltés (48. séma). A hosszba a blokk nyitó és záró eleme nem számít bele.
    int targetS = 0;                // célhossz; 0 = nincs (nincs „alultöltött” jelzés és feltöltés sem)
    int toleranceS = 5;
    bool fill = false;              // automatikus feltöltés a célhosszig
    int fillPos = 0;                // hova: 0 a reklámok után, 1 a reklámok előtt, 2 a reklámok között elosztva
    QString fillSources;            // „kategória:blokkonként_legfeljebb,…” fontossági sorrendben (0 = nincs határ)
    // Alul- vagy túltöltés: 0 rendben, −1 alultöltött, 1 túltöltött; diffMs: az eltérés (a célhossztól, illetve a legnagyobb hossztól).
    int check(qint64 lengthMs, qint64 *diffMs = nullptr) const
    {
        const qint64 tol = qint64(toleranceS) * 1000, over = lengthMs - qint64(maxBlockS) * 1000,
                     under = targetS > 0 ? qint64(targetS) * 1000 - lengthMs : 0;
        const int out = over > tol ? 1 : under > tol ? -1 : 0;
        if (diffMs) *diffMs = out > 0 ? over : out < 0 ? under : 0;
        return out;
    }
    QString blockTitle(int hour, int minute) const;      // a blokk neve a playlistben („REKLÁMBLOKK 10:40”, „RÖVID MŰSOROK 10:25”)
};

struct AdPlace { int minute = 0, group = 0; };

struct AdCampaign {
    int id = 0;
    QString name, client, color = QStringLiteral("#f5a524");
    QString sector;                 // ágazat (pénzügy, bank…): ugyanaz az ágazat nem kerül egy blokkba
    QDate startDate, endDate;
    int minGapMin = 20;             // két adása között legalább ennyi perc
    int position = 0;               // a blokkon belül: 0 bárhol, 1 első, 2 utolsó
    bool enabled = true;
    QByteArray grid;                // 7 × 24 adásszám (0–9), hétfő 0 órától
    int rot = 0;                    // a spotok forgatásának állása
    QVector<int> spots;             // hangtárelemek, sorrendben
    int groupId = 0;                // blokkcsoport; 0 = az alapcsoport (46. séma)
    int categoryId = 0;             // ha meg van adva: adásonként egy véletlen elem ebből a kategóriából (a spots ilyenkor nem számít; 44. séma)
    int at(int weekday0, int hour) const       // weekday0: 0 hétfő … 6 vasárnap
    {
        const int i = weekday0 * 24 + hour;
        return i >= 0 && i < grid.size() ? std::clamp(grid[i] - '0', 0, 9) : 0;
    }
    void set(int weekday0, int hour, int n)
    {
        if (grid.size() != 168) grid = QByteArray(168, '0');
        grid[weekday0 * 24 + hour] = char('0' + std::clamp(n, 0, 9));
    }
    int weekTotal() const { int s = 0; for (int d = 0; d < 7; ++d) for (int h = 0; h < 24; ++h) s += at(d, h); return s; }
    bool activeOn(const QDate &d) const { return enabled && d.isValid() && d >= startDate && d <= endDate; }
    int totalOrdered() const        // a kampány teljes időszakára
    {
        int s = 0;
        for (QDate d = startDate; d.isValid() && d <= endDate; d = d.addDays(1))
            for (int h = 0; h < 24; ++h) s += at(d.dayOfWeek() - 1, h);
        return s;
    }
};

// Cartwall: színes, névvel ellátott gombfal; a gombjai (cartok) azonnal indítható hangok.
struct Cartwall {
    int id = 0;
    QString name, color;
    int cols = 4, rows = 4;         // a rács mérete (oszlop × sor), legfeljebb 8 × 8
    QString owner;                  // a felhasználó azonosítója, aki egyedül látja; üres: közös
};

struct Cart {
    int slot = -1;                  // a gomb helye a falon, 0-tól
    int itemId = 0;                 // hangtárelem; 0 = tallózott fájl
    QString path, label;
    qint64 durationMs = 0;          // hangtárelemnél a Cue In és a Cue Out között (a carts() így adja)
    qint64 cueInMs = 0, cueOutMs = 0;   // csak olvasott: a hangtárelemé
    QString color;                  // a gomb saját színe; üres: a fal színe
    int spanW = 1, spanH = 1;       // a gomb mérete rácshelyekben (széles: 2 × 1, magas: 1 × 2, nagy: 2 × 2)
    bool loop = false;              // ismétlődik, amíg le nem állítják
    int cartNo = 0, version = 0;    // csak olvasott: a hangtárelem száma
    int rotating = 0;               // csak olvasott: rotáló számnál a változatok száma
};

// Időzített esemény: egy hangtárelem vagy egy mentett playlist adott időpontban bekerül a playlistbe,
// vagy azonnal elindul. Egyszeri (adott napon) vagy hetente ismétlődő (a kijelölt napokon).
struct TimedEvent {
    int id = 0;
    bool enabled = true;
    int itemId = 0;                 // hangtárelem, vagy …
    int playlistId = 0;             // … mentett playlist, vagy …
    int categoryId = 0;             // … alkalmanként egy véletlen elem ebből a kategóriából (a három közül pontosan az egyik)
    QString action = "next";        // "next": következőként, "end": a playlist végére, "start": azonnal indul, "program": védett műsor
    QString program;                // "program": a beállításai (GuardSettings JSON)
    int timeS = 0;                  // a nap ennyiedik másodperce
    QDate date;                     // egyszeri esemény napja; érvénytelen: hetente ismétlődik
    int weekdays = 0;               // ismétlődő esemény napjai: 1. bit hétfő … 7. bit vasárnap
    qint64 lastFiredAt = 0;         // a legutóbbi teljesült alkalom (Unix idő), hogy ne fusson kétszer
    QString label;                  // megjelenítéshez: az elem címe, a playlist vagy a kategória neve
};


// Védett műsor beállításai (Védett műsor ablak, Időzítések → Védett műsorként indul).
struct GuardSettings {
    bool protect = true;            // fix pont és időzítés nem szakítja meg, a sorrend marad, semmi nem kerül be és nem marad ki
    bool natural = true;            // természetes lejátszás: a teljes felvétel, csenddel, áttűnés nélkül
    bool noStretch = true;          // nincs időnyújtás és korai kiúsztatás
    enum Ads { Around, Between, Skip };
    int ads = Around;               // reklámblokkok: a műsor előtt és után, két elem között, kimaradnak
    QString after = QStringLiteral("time");      // utána: time, next, fix, playlist, stop
    int afterPlaylist = 0;          // after = playlist: a mentett playlist
    QString resume = QStringLiteral("clock");    // újraindítás után: clock, pos, start, next, normal, ask
    bool askNext = true;            // a Következő gomb kérdez
    QString toJson() const;
    static GuardSettings fromJson(const QString &s);
};

struct Program {
    int id = 0, groupId = 0;
    QString name;
    qint64 startAt = 0, endAt = 0;  // tervezett kezdés és vég (Unix idő)
    QString status = QStringLiteral("planned");  // planned, running, done, cancelled
    GuardSettings set;
    QString progress, missed, moved;             // JSON
    bool open() const { return status == QLatin1String("planned") || status == QLatin1String("running"); }
};

// Egy nap playlistjének mentett változata.
struct LogVersion {
    int id = 0;
    QDate date;
    qint64 madeAt = 0;
    QString kind, label, who;
};

struct LogRow {
    qint64 startedAt = 0, endedAt = 0;
    QString kind, title, artist, mode, endReason;
    int player = 0;
    int itemId = 0;                 // 0: az elem azóta törölve
};

// A típusok (kind) felirata a felületen
QString kindLabel(const QString &kind);
QStringList kindKeys();


class Database : public QObject {
    Q_OBJECT
public:
    explicit Database(QObject *parent = nullptr);
    ~Database() override;

    static constexpr int kSchemaVersion = 49;   // a legújabb séma (PRAGMA user_version)
    bool open(const QString &path, QString *err = nullptr);
    QString path() const { return path_; }
    // Külső szerver mód (MariaDB/MySQL): nincs helyi SQLite-fájl; a séma a szerveren van.
    bool openServer(const sqlsrv::Config &cfg, QString *err = nullptr);
    bool isServer() const { return server_; }
    // Szerver mód: újrakapcsolódás, változáskövetés („triggers” vagy „checksum”), az író gép zárja.
    bool reconnectServer(QString *err = nullptr);
    const sqlsrv::Config &serverConfig() const { return serverCfg_; }
    QString changeTracking() const { return changeTracking_; }
    static const QStringList &watchedTables();
    struct WriterInfo {
        QString id, name;
        qint64 heartbeat = 0;
        qint64 age = 0;          // mp az utolsó jelzés óta (a szerver órája szerint)
    };
    WriterInfo writerInfo();
    bool claimWriter();
    void serverHousekeeping() { housekeeping(); }   // szerver mód: csak az író gép futtatja, a zár megszerzése után
    void bumpExternalVersion() { ++externalVersion_; itemsCacheChanges_ = -1; catPathsValid_ = false; }   // külső változás: a hangtár-gyorsítótár érvénytelen

    // Az automatikus igazítás az üzemmódot követi (alap). Aki korábban tartósan kikapcsolta, annál a kézi kapcsoló marad.
    bool fixAutoFollows();
    QString setting(const QString &key, const QString &fallback = {});   // legfeljebb 5 mp-ig a memóriából
    // Az adástól független közös adatok (munkaterek): mindig frissen olvas, és külső szerveren a csak olvasó gép is írhatja.
    QString sharedSetting(const QString &key, bool *ok = nullptr);
    bool setSharedSetting(const QString &key, const QString &value, QString *err);
    bool removeSharedSetting(const QString &key);
    QHash<QString, QString> sharedSettings(const QString &prefix);
    void clearSettingsCache();
    void setSetting(const QString &key, const QString &value);

    // Kategóriák
    QVector<Category> categories();
    QVector<Category> itemCategories();              // a hangtár kategóriái (a playlist típusúak nélkül)
    QVector<Category> playlistCategories();          // csak a playlist típusúak
    int addCategory(const QString &name, const QString &kind, const QString &color, QString *err = nullptr, int parentId = 0);
    // Alkategóriák: szülő beállítása (0 = gyökér); a típus a szülőé lesz, az egész ágon. Körbe nem tehető.
    bool setCategoryParent(int id, int parentId, QString *err = nullptr);
    QHash<int, int> categoryParents();               // kategória → szülő (gyorsítótárazva)
    QSet<int> categoryBranch(int id);                // a kategória és minden alkategóriája
    QString categoryPath(int id);                    // „THE MIX › 80s › Rock”
    // Kategória név vagy útvonal szerint („Rock”, „80s/Rock”, „THE MIX › 80s › Rock”; a végére illeszt, kis- és nagybetű
    // mindegy; több találatnál a legkevésbé mély). create: ha az útvonal eleje megvan, a hiányzó alkategóriákat
    // létrehozza alatta (*created: hány készült). 0 = nincs ilyen.
    int categoryByPath(const QString &path, bool create = false, int *created = nullptr);
    // A NexGen szokásos kategóriái (Songs, Spots, Promo … Temp): a hiányzók létrehozása; hány készült.
    struct PresetCategory { QString name, kind, color; };
    static QVector<PresetCategory> nexgenCategories();
    int addNexgenCategories();
    bool updateCategory(int id, const QString &name, const QString &kind, const QString &color, QString *err = nullptr);
    // toParent: az elemei, playlistjei és alkategóriái a szülőhöz kerülnek (különben csak üres kategória törölhető;
    // az alkategóriák ilyenkor is a szülő alá kerülnek).
    bool deleteCategory(int id, QString *err = nullptr, bool toParent = false);

    // Hangtár
    int itemIdByPath(const QString &path);              // 0 = nincs
    QHash<QString, int> itemPathIds();                  // minden elem fájlútja → azonosító (az importáláshoz)
    int addItem(const Item &item, QString *err = nullptr);
    // A teljes hangtár. Gyorsítótárból jön, amíg az adatbázis nem változott (az SQLite total_changes() ennél a
    // kapcsolatnál, a data_version a más kapcsolatok változásainál nő): nagy hangtárnál az indulás és az oldalak így
    // nem olvassák be többször ugyanazt.
    QVector<Item> items();
    // A gyorsítótár elengedése: a hangtár saját példánya így helyben módosítható, másolat nélkül (különben egy
    // nagy hangtár kétszer lenne a memóriában). A következő items() újra beolvas.
    void dropItemsCache();
    // Szerver mód, nagy hangtár: részleges frissítés a külső változásokból, illetve teljes beolvasás a háttérben.
    struct ItemDelta {
        QVector<int> updated, inserted, removed;
        QVector<Item> updatedItems;     // a módosultak friss adatai
        bool full = false;          // nincs érvényes gyorsítótár (vagy hiba): teljes újratöltés kell
    };
    ItemDelta applyExternalItems(const QSet<int> &ids);
    static QVector<Item> loadAllItems(class QSqlDatabase db, const QHash<int, QString> &paths, bool *ok);
    QHash<int, QString> categoryPathsCopy();
    QVector<Item> refreshCachedCategoryNames();
    void setItemsCache(const QVector<Item> &items, qint64 writeStamp, qint64 logMax, const QString &modStamp = QString());
    QString serverModStamp();       // a szerver ideje (NOW(6)) a trigger nélküli változáskövetéshez; üres, ha nem kell
    qint64 changeLogMax();          // a változásnapló utolsó sora (szerver mód, triggerekkel; különben 0)
    void updateCachedItem(const Item &fresh);
    void notifyItemsUpdated(const QVector<Item> &items) { emit itemsUpdated(items); }
    Item item(int id);
    int itemCount();
    void setItemsCategory(const QVector<int> &ids, int categoryId);
    // További kategóriák (egy fájl több kategóriában): hozzáadás / elvétel; a fő kategóriát nem érinti.
    void addItemsToCategory(const QVector<int> &ids, int categoryId);
    void removeItemsFromCategory(const QVector<int> &ids, int categoryId);
    void setItemExtraCategories(int id, const QVector<int> &categoryIds);
    QHash<int, int> extraCategoryCounts();          // kategória → hány elem van benne további kategóriaként
    // Az elem szerkesztőjéhez: album és év (ezek nincsenek az Item-ben), az adatok és a jelölőpontok mentése.
    void itemExtra(int id, QString *album, int *year);
    struct ItemStats { int plays7 = 0, plays30 = 0, requests = 0; qint64 lastRequestAt = 0; };
    ItemStats itemStats(int id);         // az Infó panelhez
    void updateItemDetails(int id, int categoryId, const QString &title, const QString &artist, const QString &album, int year);
    // Figyelt mappák (core/FolderWatch): az elemek ezekben a mappákban (id, útvonal, méret, módosítási idő, hossz).
    QVector<struct WatchedFile> filesUnder(const QStringList &folders);
    // A fájl megváltozott (vagy újabbra cserélődött): új útvonal, méret, idő és hossz. A fájl végéhez kötött jelölők
    // (kézi mix pont, végpont) a hossz változásával együtt mozdulnak, a programé (automatikus mix pont, hullámkép,
    // elemzés) újra elkészül.
    void touchItems(const QVector<int> &ids);
    void setItemNotes(int id, const QString &comment, int ending, int restHours);
    void setItemValidity(int id, int validFrom, int validUntil, int fromMin = 0, int untilMin = 1439);
    // hamis: a szám és változat közben másé lett, a többi adat elmentve, a szám a régi maradt
    bool setItemSpot(const Item &it);                        // szám, változat, ügyfél, bemondó, kimenő szöveg, közös reklám, napok
    void setItemLoudness(int id, double lufs, double peakDb);   // a mérés eredménye
    void setItemGain(int id, double gainDb, bool manual);
    // Sok elem automatikus erősítése egy tranzakcióban (a kézzel beállítottat nem írja át). A hangtár-gyorsítótárban
    // helyben módosít, így nagy hangtárnál nem olvassa újra az egészet.
    void setItemGains(const QVector<QPair<int, double>> &gains);
    QVector<Item> itemVersions(int cartNo);                  // egy szám változatai, sorrendben
    bool setItemNumber(int id, int cartNo, int version);     // hamis: foglalt (a szám nem változott)
    bool claimNumber(int cartNo, int version, int id, const QString &title);   // a cart_numbers sora; hamis: másé
    int nextCartNo(const QString &kind = QStringLiteral("ad"), int categoryId = 0);   // a következő szabad a tartományából; 0: betelt
    void autoNumber(int id);                                 // új elem: ha a tartománya automatikus, számot kap
    int cartOwner(int cartNo, int version, int exceptId);    // melyik elemé ez a szám és változat; 0 = szabad
    int addEmptyItem(const QString &title, int categoryId, QString *err = nullptr);   // elem hang nélkül
    int duplicateItem(int id, const QString &newPath, int categoryId, QString *err = nullptr);
    // Miért nem törölhető: a playlistben van, vagy futó (vagy később induló) kampány része. Ami nincs benne, az törölhető.
    QHash<int, QString> eraseBlockers(const QVector<int> &ids);
    bool refreshItemFile(int id, const QString &path, qint64 size, qint64 mtime, qint64 durationMs, qint64 oldDurationMs,
                         QString *err = nullptr);
    bool updateStream(int id, const QString &url, qint64 durationMs, QString *err = nullptr);   // élő stream elem
    // Energia, tempó és napszakok (az ütemező szabályaihoz); negatív érték: az a mező marad.
    void setItemFlow(const QVector<int> &ids, int energy, double bpm, int dayparts);
    void setItemKey(const QVector<int> &ids, int key);   // 0 = nincs megadva
    void setItemVocal(const QVector<int> &ids, int vocal);   // core/Vocal.h; 0 = nem ismert
    void setItemGenre(const QVector<int> &ids, const QString &genre);   // üres = nincs megadva
    QStringList genres();                                    // a hangtárban használt műfajok (ábécében)
    void setItemTrans(const QVector<int> &ids, const ClockTrans &trans);   // kilépés a következő elemre; auto = a kategória szerint
    // Online adatok gyorsítótára (TheAudioDB). found: 1 megvan, 0 nincs ilyen; fetchedAt: unix mp.
    struct OnlineMeta {
        bool known = false, found = false;
        QString data;
        qint64 fetchedAt = 0;
    };
    OnlineMeta onlineMeta(const QString &key);
    void setOnlineMeta(const QString &key, bool found, const QString &data);
    QByteArray itemCover(int itemId);                          // az elemhez tárolt borító (JPEG); üres: nincs
    void setItemCover(int itemId, const QByteArray &jpeg);     // üres: törlés
    QHash<QString, qint64> onlineMetaTimes(const QString &prefix, bool found);   // kulcs → mikor kérdeztük
    void clearOnlineMeta();
    // Az album és az év, csak ha még üres (a kézzel vagy a címkéből kapott adatot nem írja felül).
    void fillAlbumYear(int itemId, const QString &album, int year);
    QHash<int, QPair<QString, int>> albumYears();             // elem → (album, év); üres/0 = nincs
    // Háttérelemzés (tempó, hangnem): a még meg nem nézett zenék, a számlálók és az eredmény mentése.
    // intro: az intró-felismerés is be van kapcsolva (Beállítások → Elemzés).
    QVector<AnalysisJob> analysisJobs(int version, int limit, bool intro = false, int afterId = 0);
    void analysisCounts(int version, int *pending, int *total, bool intro = false);
    void setItemAnalysis(int itemId, int version, double bpm, int key);
    void resetAnalysis();
    void resetAnalysis(const QVector<int> &ids);          // a kijelöltek újraelemzése (a hangtár tömeges műveletei)
    // Intró-javaslat (0 = nem talált); apply: be is írja intróként, ha ott még nincs semmi.
    // A felismerés eredménye. apply: az üres intró helyére is beírja. Ha az elem újraszámolásra várt, a régi automatikus
    // jelölőt cseréli: biztos eredménynél (confidence ≥ 60) az újra, különben az intró üres lesz, és csak javaslat marad.
    void setItemAutoIntro(int itemId, qint64 ms, bool apply, int confidence = 100);
    int oldAutoIntroCount();                              // hány intró egyezik a régi módszer automatikus értékével
    int redoOldAutoIntros();                              // ezek újraszámolásra jelölése (a jelölő addig megmarad); hány lett
    int acceptAutoIntros(const QVector<int> &ids);        // a javaslatok elfogadása, ahol még nincs intró; hány lett
    // introMs: 0 = nincs; outroMs (az outro kezdete, vagyis a mix pont): 0 = automatikus.
    void setItemMarkers(int id, qint64 cueInMs, qint64 introMs, qint64 outroMs);
    void setItemHook(int id, qint64 inMs, qint64 outMs);              // outMs 0: nincs
    int hookCategory(bool create);                                    // a hook-ajánlók kategóriája; 0: még nincs
    int newHookPromo(const HookPromo &h, qint64 estimateMs);          // a playlistbe tehető elem azonosítója (egy régit újra felhasznál)
    QHash<int, HookPromo> hookPromos();
    void setHookPicked(int itemId, const QString &picked);
    bool setHookRender(int itemId, const QString &path, qint64 durationMs, const QString &title, const QString &artist, const QString &sig);
    void setItemEnds(int id, qint64 cueOutMs, qint64 mixInMs);   // 0 = nincs megadva
    void setItemLastPlayed(int id, qint64 unixSecs);      // csak előre viszi (átköltözéskor a régi rendszer adata)
    bool deleteItem(int id, QString *err = nullptr);
    // Duplikátumok összevonása: a removeIds elemek minden hivatkozása a keepId-re kerül, utána törlődnek a hangtárból
    // (a fájlok maradnak). Hány elemet vont össze.
    int mergeItems(int keepId, const QVector<int> &removeIds, QString *err = nullptr);
    // Az elem adatainak tömeges javítása: a cím (üres: marad) és az előadó.
    void setItemTitleArtist(int id, const QString &title, const QString &artist);
    void setItemDuration(int id, qint64 ms);
    void setItemAutoMix(int id, qint64 mixOutMs);
    void beginBatch();
    void endBatch();
    void notifyItemsChanged() { emit itemsChanged(); }
    // Mappaváltás (Tárhely és mappák): a hangtárban és a cartwallon szereplő fájlok, és az útvonalak átírása (régi → új).
    QStringList referencedFiles();
    int relocateFiles(const QHash<QString, QString> &map);
    void notifyItemAnalyzed(int itemId) { emit itemAnalyzed(itemId); }
    // Elemek ki- és visszakapcsolása (reason: miért; visszakapcsoláskor nem számít). Jelzi az itemsChanged-et.
    void setItemsEnabled(const QVector<int> &ids, bool enabled, const QString &reason = QString());

    // Számkérések a weboldalról
    int addWebRequest(const WebRequest &r);     // 0: már megvan (ugyanaz a távoli azonosító)
    WebRequest webRequestByRemote(int remoteId);
    QVector<WebRequest> webRequests(const QStringList &statuses = {});
    void setWebRequestStatus(int id, const QString &status, int entryId = -1);

    // Playlist
    int playlistFor(const QDate &date, int slot, int *key = nullptr);   // slot: eter::slotOf (ősszel 0–24)
    int playlistFor(const QDateTime &t, int *key = nullptr) { return playlistFor(t.date(), eter::slotOf(t), key); }
    Entry addEntry(int playlistId, int itemId, const QString &source = "manual", int fixedStartS = -1,
                   int groupId = 0, const QString &groupName = {}, bool rotate = true);
    int nextGroupId();
    // Zárolás (Napló → Generált napok). level: 0 = nincs, 1 = elem, 2 = sorrend
    void setEntriesLocked(const QVector<int> &entryIds, int level, const QString &info);
    void setHourLocked(int playlistId, bool on, const QString &info);
    QHash<int, QString> lockedPlaylists();                       // óra (playlistId) → ki, mikor, miért
    QHash<int, QString> lockedHours(const QDate &date);          // óraszám → ki, mikor, miért
    bool hourHeld(int key);                                      // zárolt vagy foglalt óra, vagy van benne zárolt sor
    // A nap mentett változatai
    int addLogVersion(const LogVersion &v, const QByteArray &data);
    QVector<LogVersion> logVersions(const QDate &date);
    QByteArray logVersionData(int id);
    // Védett műsorok
    QVector<Program> openPrograms();                             // a tervezettek és a futók, időrendben
    bool saveProgram(Program &p);                                // id = 0: új; az azonosítót beírja
    void setProgramProgress(int id, const QString &json);
    void setEntriesAside(const QVector<int> &entryIds, int programId);
    QVector<Entry> asideEntries(int programId);
    // Az áthelyezett sor (reklám) vissza a félretettek közé: az eredeti órájába és helyére.
    void returnAside(int entryId, int programId, int playlistId, int position);
    void restoreAside(int programId, int fromKey = 0);           // fromKey: csak ettől az órától
    QHash<int, int> entryPositions(const QVector<int> &entryIds);
    void finishAside(int programId);                             // a műsor lement: a félretett sorok kimaradtak
    int asideCount(int programId);
    void setAdDue(int entryId, qint64 dueAt);
    void setEntryFixedStart(int entryId, int fixedStartS);       // −1: nincs fix időpont
    void setHourReserved(int playlistId, int value);             // 0: nem foglalt, −1: szándékosan üres, különben a műsor
    int hourReserved(int playlistId);
    QHash<int, int> reservedHours(const QDate &date);            // óra → foglalás
    void clearReservations(int programId);
    // A séma frissítése: előtte mentés, utána ellenőrzés; a jelentése (üres: most nem volt frissítés).
    struct Migration {
        int from = 0, to = 0;
        QString backup;                  // a frissítés előtti másolat
        bool backupFailed = false;       // a mentés nem sikerült, ezért nem frissített
        bool ok = true;                  // az ellenőrzés mindent rendben talált
        qint64 ms = 0;
        QStringList lines;
        bool happened() const { return from > 0 && to > from; }
    };
    const Migration &migration() const { return migration_; }
    // A sémafrissítés haladása (az indítóképernyőnek). A hosszú szakaszok alatt is rendszeresen jön, a fő szálon.
    struct MigrationProgress {
        enum Stage { Backup, Update, Check, Done };
        int from = 0, to = 0;
        Stage stage = Backup;
        int percent = -1;                // -1: nem ismert
        bool backupSkipped = false;
    };
    using MigrationObserver = void (*)(const MigrationProgress &);
    static void setMigrationObserver(MigrationObserver o) { migrationObserver_ = o; }
    void setMigrateWithoutBackup(bool on) { migrateNoBackup_ = on; }
    QString lastMigrationReport();       // a legutóbbi frissítés jelentése (az adatbázisból)
    Migration migration_;
    static inline MigrationObserver migrationObserver_ = nullptr;
    void notifyMigration(MigrationProgress::Stage stage, int percent = -1) const;
    void notifyMigrationVersion(int version) const;      // az Update szakaszban: eddig a sémáig jutott
    // Hosszú SQLite-művelet külön szálon, saját kapcsolattal; közben a haladás jelzése (a felület nem áll meg).
    void runMigrationJob(MigrationProgress::Stage stage, const std::function<void(QSqlDatabase &)> &job,
                         const std::function<int()> &percent = {}) const;
    bool migrateNoBackup_ = false;
    QHash<QString, qint64> tableCounts();
    bool backupBeforeMigration(int from, QString *err);
    void finishMigration(const QHash<QString, qint64> &before, qint64 startedMs);
    // Több művelet egyetlen tranzakcióban: amíg él, a beágyazott beginBatch/endBatch nem zárja le.
    struct Batch {
        explicit Batch(Database *d) : db(d) { if (db->batchHold_++ == 0) db->beginRaw(); }
        ~Batch() { if (--db->batchHold_ == 0) db->commitRaw(); }
        Batch(const Batch &) = delete;
        Database *db;
    };
    int batchHold_ = 0;
    void beginRaw();
    void commitRaw();
    void setEntryGroup(int entryId, int groupId, const QString &groupName);
    void setEntryOverlay(int entryId, bool on, qint64 offsetMs = 0, double duckDb = 0);
    void setEntryTrans(int entryId, const ClockTrans &t);
    void setEntryNote(int entryId, const QString &note);

    // Cartwall
    QVector<Cartwall> cartwalls();
    int addCartwall(const QString &name, const QString &color, const QString &owner = {});
    void setCartwallOwner(int id, const QString &owner);      // üres: közös
    void updateCartwall(int id, const QString &name, const QString &color);
    void setCartwallGrid(int id, int cols, int rows);
    void deleteCartwall(int id);
    QVector<Cart> carts(int wallId);
    void setCart(int wallId, const Cart &cart);
    void clearCart(int wallId, int slot);

    // Időzített események
    QVector<TimedEvent> timedEvents();
    int saveTimedEvent(const TimedEvent &e);            // id == 0: új; visszaadja az azonosítót
    void deleteTimedEvent(int id);
    void markEventFired(int id, qint64 occurrence, bool disable);

    // Mentett playlistek
    QVector<SavedPlaylist> savedPlaylists();
    QVector<Item> savedPlaylistItems(int playlistId);
    // id == 0: új; visszaadja az azonosítót, hiba esetén 0-t.
    int saveSavedPlaylist(int id, int categoryId, const QString &name, const QVector<int> &itemIds, QString *err = nullptr);
    void deleteSavedPlaylist(int id);
    bool playlistGenerated(int playlistId);
    QSet<int> generatedHours(const QDate &date);
    void applyStationTime();                        // az állomás időzónája és az óraátállítás szabályai a beállításokból
    int playlistKeyOf(int playlistId);              // ÉÉÉÉHHNNÓÓ; 0, ha nincs ilyen óra   // a nap legenerált órái (új playlist-rekordot nem hoz létre)
    int playlistEntryCount(int playlistId);   // az óra elemei (bármilyen állapotban)
    void markGenerated(int playlistId, int clockId);
    // A megadott órától kezdve törli az ütemező még várakozó sorait (újrageneráláshoz).
    void deleteSchedulerEntriesAt(int key);       // egy óra (ÉÉÉÉHHNNÓÓ) várakozó ütemezett sorai
    void deleteSchedulerEntriesFrom(int fromKey);
    // A megadott óra előtti, le nem játszott ütemezett sorok törlése.
    void purgeSchedulerEntriesBefore(int beforeKey);

    // Ütemező: órasémák és heti rács
    QVector<Clock> clocks();
    int addClock(const QString &name, const QString &color, QString *err = nullptr);
    bool updateClock(int id, const QString &name, const QString &color, QString *err = nullptr);
    void deleteClock(int id);
    int duplicateClock(int id, const QString &newName);
    QVector<ClockSlot> clockSlots(int clockId);
    int addSlot(const ClockSlot &slot);
    void updateSlot(const ClockSlot &slot);
    void deleteSlot(int slotId);
    QVector<QPair<int, int>> slotWeights(int slotId);
    void setSlotWeights(int slotId, const QVector<QPair<int, int>> &weights);
    // Reklám (lásd AdCampaign, sched/AdPlanner): kampányok, blokkhelyek, a playlist reklámsorai és az adásigazolás.
    QVector<AdCampaign> adCampaigns();
    QVector<Item> branchItems(int categoryId);     // a kategória és az alkategóriái elemei, a további kategóriák szerint is
    int saveAdCampaign(const AdCampaign &c);             // új (id 0) vagy módosítás; az azonosító (0: hiba)
    void deleteAdCampaign(int id);
    void setAdCampaignRot(int id, int rot);
    // Blokkhelyek: weekday 0 = minden nap, 1–7 = hétfő–vasárnap saját beállítása; óránként a percek.
    QHash<int, QVector<int>> adPlaces(int weekday);      // óra → percek (rendezve)
    bool adPlacesOwn(int weekday);                       // van-e saját beállítása a napnak
    // groups: óra × 60 + perc → csoport (ami nincs benne: az alapcsoporté)
    void setAdPlaces(int weekday, const QHash<int, QVector<int>> &places, bool own = true, const QHash<int, int> &groups = {});
    QHash<int, int> adPlaceGroups(int weekday);          // óra × 60 + perc → csoport, csak ahol nem az alapcsoport
    QVector<AdPlace> adPlaceListAt(const QDate &day, int hour);      // az adott napra érvényes helyek, a csoportjukkal
    QVector<AdGroup> adGroups();                         // elöl az alapcsoport (id 0)
    AdGroup adGroup(int id);
    int addAdGroup(const AdGroup &g);
    void updateAdGroup(const AdGroup &g);
    bool deleteAdGroup(int id, QString *err = nullptr);  // csak kampány nélkül; a blokkhelyei és az órasémák rá mutató elemei törlődnek
    QVector<int> adPlacesAt(const QDate &day, int hour); // az adott napra érvényes percek
    void markAdEntry(int entryId, int campaignId, qint64 dueAt = 0);
    QHash<int, int> adEntryCampaigns(const QVector<int> &entryIds);   // sor → kampány
    QHash<int, int> adEntryGroups(const QVector<int> &entryIds);      // sor → a kampány blokkcsoportja
    QHash<int, qint64> adEntryDue(const QVector<int> &entryIds);      // sor → a blokk tervezett kezdete (unix mp)
    void markAdExpired(int entryId);                                  // a késés határa miatt kimaradt (a riporthoz)
    QHash<int, int> adPlayedCounts(qint64 from, qint64 to);           // kampány → adásba ment spotok (az időszakban)
    struct AdPlay { qint64 at = 0; int campaignId = 0; QString campaign, client, title; qint64 durationMs = 0; };
    QVector<AdPlay> adPlays(qint64 from, qint64 to);
    // Ütemezett riport: a playlist reklámsorai (élő) és a korábbi napoké (a tisztításkor az ad_schedule_hist-be mentve).
    struct AdScheduled { QDate date; int hour = 0; int campaignId = 0; QString block, campaign, client, title, status; };
    QVector<AdScheduled> adScheduled(const QDate &from, const QDate &to);
    // ms: a reklámok hossza; group és lengthMs: a blokk csoportja és teljes hossza (nyitó és záró elem nélkül, töltelékkel).
    struct AdBlockInfo { int hour = 0; QString name; int spots = 0; qint64 ms = 0; int group = 0; qint64 lengthMs = 0; int blockId = 0; };    // blockId: a playlist csoportja (csak helyben)
    // Távoli szerkesztő: a lement és az ütemezett reklámok a playoutról jönnek.
    struct AdSource {
        std::function<QHash<int, int>(qint64 from, qint64 to)> counts;
        std::function<QVector<AdPlay>(qint64 from, qint64 to)> plays;
        std::function<QVector<AdScheduled>(const QDate &from, const QDate &to)> scheduled;
        std::function<QVector<AdBlockInfo>(const QDate &day)> blocks;
    } adSource;
    QVector<AdBlockInfo> adBlocksOn(const QDate &day);   // a nap playlistjében lévő reklámblokkok
    QVector<ClockInject> clockInjects(int clockId);
    void setClockInjects(int clockId, const QVector<ClockInject> &rules);
    void reorderSlots(int clockId, const QVector<int> &slotIds);
    QHash<int, int> weekGrid();                          // az aktív rács (ma érvényes): nap*100+óra → séma
    QHash<int, int> weekGrid(int gridId);
    int clockAt(const QDate &date, int hour);           // a faliórán mutatott óra (0–23)
    int clockAt(const QDateTime &t) { return clockAt(t.date(), t.time().hour()); }
    bool hasWeekGrid();                                  // van-e bármelyik rácsban beosztott óra            // az adott órára érvényes rács sémája; 0 = nincs
    // Heti rácsok: kézzel választott aktív rács (active_week_grid), amit egy időszak felülírhat.
    QVector<WeekGrid> weekGrids();
    int addWeekGrid(const QString &name, int copyFrom = 0);
    void renameWeekGrid(int id, const QString &name);
    bool deleteWeekGrid(int id);                         // az utolsó rács nem törölhető
    int activeWeekGrid();                                // a kézzel választott (alapból az 1-es)
    void setActiveWeekGrid(int id);
    int gridFor(const QDate &date);                      // az adott napon érvényes rács
    QVector<WeekGridPeriod> weekGridPeriods();
    int addWeekGridPeriod(const WeekGridPeriod &p);
    void updateWeekGridPeriod(const WeekGridPeriod &p);
    void deleteWeekGridPeriod(int id);
    static QString gridDisplayName(const WeekGrid &g);
    void setGrid(int weekday, int hour, int clockId);    // az aktív rácsba; clockId 0 = törlés
    void setGrid(int gridId, int weekday, int hour, int clockId);
    void setEntryStatus(int entryId, const QString &status);
    void setEntryRot(int entryId, int rot);
    void setEntryItem(int entryId, int itemId, int rot);      // a rotáló sor várható vagy eldőlt változata
    void setItemRotWeight(int itemId, int weight);
    void setEntryParked(int entryId, bool parked);   // kihagyva, de a helyén marad
    void deleteEntry(int entryId);
    int openEntriesForItem(int itemId);          // hány playlist-sor vár még erre az elemre vagy szól éppen (nem lejátszott, nem kihagyott)
    void deleteDoneEntriesForItem(int itemId);   // az elem lejátszott és kihagyott sorai a playlistekből
    void saveOrder(const QVector<QPair<int, int>> &entryAndPlaylist);
    QVector<Entry> pendingEntries();
    QVector<Entry> readEntries(const QString &where);
    bool itemInPlaylist(int itemId);

    // Mix
    Transition transition(int toEntryId);
    void saveTransition(const Transition &t);
    void deleteTransition(int toEntryId);
    QHash<int, int> transitionPairs();                   // bejövő sor → kimenő sor
    QVector<Transition> transitionsFor(const QVector<int> &toEntryIds);

    // Távoli szerkesztő: a playout adatainak helyi tükre (a playout azonosítóival).
    struct MirrorRow {
        Entry entry;
        QString status;                                  // pending, playing, played, skipped
    };
    bool mirrorState(const QVector<MirrorRow> &rows, const QVector<Transition> &transitions);
    // A generált órák adatai a playoutról (azonosító, elkészült-e, melyik sémából); a mirrorState után.
    struct MirrorHour { int id = 0, key = 0, clockId = 0; bool generated = false; };
    void mirrorHours(const QVector<MirrorHour> &hours);
    QVector<MirrorHour> hoursFrom(int key);              // a playout oldalán: a megadott órától (ÉÉÉÉHHNNÓÓ)
    // Ha be van állítva, az élő playlist átmeneteinek mentése ide is jelzi magát: a távoli szerkesztő így küldi tovább a
    // playoutnak. (Az elemek adatait a net/RemoteSync viszi át.)
    std::function<void(const QString &op, const QJsonObject &args)> remoteHook;
    // Távoli szerkesztő: mely elemeket írtuk a legutóbbi kérdés óta (hamis: nem tudni). Így a saját írás után nem kell a teljes
    // hangtárat újraolvasni.
    std::function<bool(QSet<int> *ids)> ownItemWrites;
    std::function<void(const QString &key, const QString &value)> settingHook;   // egy beállítást elmentettek
    void setItemMixDefaults(int itemId, qint64 mixOutMs, qint64 fadeOutMs, const QString &curve, qint64 cueOutMs);
    void clearItemMixDefaults(int itemId);
    void setItemCueIn(int itemId, qint64 cueInMs);
    void setItemIntro(int itemId, qint64 introMs);
    void setItemVolumeEnvelope(int itemId, const QString &envelope);   // üres: törlés
    int voiceTrackCategory();            // az első voice track típusú kategória; ha nincs, létrehozza

    // Adásnapló
    int logStart(const Item &item, int entryId, int player, const QString &mode);   // kapcsolat nélkül: negatív, ideiglenes azonosító
    void logEnd(int logId, const QString &reason);
    int logMic(const QString &title, const QString &mode);
    // Mikor ért véget (Unix idő) az adott óra legutóbb adásba ment sora; 0: abból az órából még semmi nem szólt.
    qint64 lastAiredEnd(int hourKey);
    QVector<LogRow> log(int limit);
    QVector<LogRow> logBetween(qint64 fromSecs, qint64 toSecs);   // időrendben; toSecs már nem számít bele
    struct TopRow { int itemId = 0; QString title, artist; int plays = 0; };
    // A legtöbbet játszott zenék a megadott időpont (unix mp) óta, a játszások száma szerint csökkenően.
    QVector<TopRow> topPlayed(qint64 since, int limit);

signals:
    void categoriesChanged();
    void itemsChanged();
    void itemsUpdated(const QVector<Item> &items);   // meglévő elemek adatai változtak (kívülről); a lista helyben frissül
    void itemAnalyzed(int itemId);            // egy elem adatai változtak (háttérelemzés, online album/év): csak a sora frissül
    void itemPlayed(int itemId, qint64 at);   // adásba ment (unix mp): csak a „Legutóbb adásban” és a lejátszásszám változott
    void itemsMerged(const QHash<int, int> &removedToKept);   // duplikátumok összevonása után
    void clocksChanged();
    void savedPlaylistsChanged();
    void timedEventsChanged();
    void adsChanged();                     // a kampányok vagy a blokkhelyek máshol változtak (távoli szerkesztés)
    void weekGridsChanged();

private:
    bool createSchema(QString *err);
    struct PendingLog { qint64 startedAt = 0; int player = 1; QString kind, title; };
    QHash<int, PendingLog> pendingLogs_;             // kapcsolat nélkül indult elemek (ideiglenes, negatív azonosító)
    int lastPendingLog_ = 0;
    int logIdOf(const class DbQuery &q, const PendingLog &p);
    QHash<int, int> catParents_;
    bool catParentsValid_ = false;
    QHash<int, QString> catPath_;                    // alkategória → teljes útvonal (az elemek kategórianevéhez)
    bool catPathsValid_ = false;
    void ensureCatPaths();
    void housekeeping();
    QString path_;
    sqlsrv::Config serverCfg_;
    void tagServerConnection();
    void ensureServerExtras();
    QString changeTracking_;
    qint64 ownSeen_ = 0;            // a változásnaplóból eddig behúzott saját írások
    struct CachedSetting { bool found = false; QString value; qint64 at = 0; };
    QHash<QString, CachedSetting> settingsCache_;
    QMutex settingsMx_;
    QHash<int, QPair<QString, int>> albumYearsCache_;   // albumYears(): 10 percig
    qint64 albumYearsAt_ = 0;
    QMutex albumYearsMx_;
    void noteAlbumYear(int itemId, const QString &album, int year, bool onlyEmpty);
    QString ownModSeen_;            // trigger nélküli módban: a szerver ideje (eter_mod) a legutóbbi betöltéskor / behúzáskor
    bool cacheCurrent() const;                                       // a hangtár-gyorsítótár a saját írásokhoz képest naprakész
    void patchCache(const QHash<int, std::function<void(Item &)>> &changes);   // a most kiírt mezők átvezetése a gyorsítótárba
    int modColumns_ = -1;           // trigger nélküli mód: van-e eter_mod az items és az item_categories táblán (−1: még nem néztük)
    bool catchUpByModStamp();
    bool catchUpOwnItemWrites();
    bool server_ = false;
    qint64 externalVersion_ = 0;
    bool createSchemaServer(QString *err);
    static QStringList serverSchemaTables();
    void dropServerTables(const QStringList &tables);
    QVector<Item> itemsCache_;
    qint64 itemsCacheChanges_ = -1, itemsCacheVersion_ = -1;
};
