#include "core/CartRotation.h"
#include "core/StationTime.h"
#include "Scheduler.h"
#include "AdPlanner.h"
#include "i18n.h"
#include "sched/ExternalPlaylist.h"
#include "core/ArtistSplit.h"
#include "core/ErrorLog.h"
#include "core/MusicKey.h"
#include "core/Vocal.h"

#include <QMap>
#include <QRandomGenerator>
#include <random>
#include <algorithm>
#include <limits>

namespace {

struct Picker {
    QVector<Item> all;
    QHash<int, QVector<int>> byCategory;        // kategória → indexek
    // Elem, előadó → minden ismert (tényleges vagy tervezett) kezdése, időrendben. Nem elég a legkésőbbi: egy közbülső
    // óra újragenerálásakor a későbbi órák elfednék a közvetlenül előtte szólókat.
    QHash<int, QVector<qint64>> itemTimes;
    QHash<QString, QVector<qint64>> artistTimes;
    qint64 artistGap = 0, titleGap = 0;
    QString artistSeparators = artists::defaultSeparators();
    QString artistGroups;                          // előadócsoportok (artist_groups)
    mutable QHash<int, QStringList> artistNames;   // elem → előadói (az elválasztók szerint szétszedve)
    mutable QHash<QString, QStringList> splitCache;   // előadó-szöveg → előadói (sok elemnek ugyanaz az előadója)
    mutable std::mt19937 rng{QRandomGenerator::global()->generate()};   // a rendezés véletlen sorrendjéhez (gyors)

    const QStringList &namesOf(const Item &it) const
    {
        auto f = artistNames.find(it.id);
        if (f == artistNames.end()) {
            auto c = splitCache.find(it.artist);
            if (c == splitCache.end()) c = splitCache.insert(it.artist, artists::split(it.artist, artistSeparators, artistGroups));
            f = artistNames.insert(it.id, *c);
        }
        return *f;
    }
    GenerateResult *result = nullptr;
    // A zenei folyam szabályai (0 = nincs ilyen szabály)
    int slowMax = 0;                            // ennyi lassú (energia 1–2) szám jöhet egymás után
    int energyJump = 0;                         // két egymást követő szám energiája legfeljebb ennyivel tér el
    int bpmJumpPct = 0;                         // két egymást követő szám tempója legfeljebb ennyi százalékkal tér el
    int keyRule = 0;                            // hangnem (Camelot): 0 nincs, 1 előnyben az illő, 2 csak illő (ha van)
    int vocalMax = 0;                           // azonos ének (férfi, női, együttes, vegyes) legfeljebb ennyi egymás után
    int genreMax = 0;                           // azonos műfaj legfeljebb ennyi egymás után
    int daypart = -1;                           // az épp tervezett óra napszaka
    // Az utoljára betett zenei elem, és hány lassú szám áll a végén egymás után
    const Item *prev = nullptr;
    int slowRun = 0;
    int vocalType = 0, vocalRun = 0;            // az utolsó számító ének és hányszor jött egymás után
    genres::Run genreRun;                       // műfajonként: hányszor jött egymás után

    // Rotáló szám: a változatai közül egy áll a készletben; akkor választható, ha bármelyik változata szólhat.
    cartrot::Rotations rotations;
    QHash<int, int> repOf;                 // rotáló szám változata → a készletbeli elem
    QHash<int, int> versionIndex;          // változat elemazonosítója → a helye az all listában
    QHash<int, int> current;               // szám → a készletben álló (következőnek várt) változat helye
    QHash<int, QVector<int>> poolKeys;     // szám → a kategóriák, amelyek készletében áll
    int rep(int id) const { return repOf.isEmpty() ? id : repOf.value(id, id); }
    // A készletbe a megadott időpontban következő változat kerül.
    void expect(int no, const QDateTime &at)
    {
        const int now = versionIndex.value(rotations.peek(no, at).id, -1), was = current.value(no, -1);
        if (now < 0 || now == was) return;
        current[no] = now;
        for (int k : poolKeys.value(no))
            for (int &i : byCategory[k])
                if (i == was) i = now;
    }
    void expectAll(int playlistKey, const QDateTime &at)
    {
        if (current.isEmpty()) return;
        rotations.advanceTo(playlistKey);
        for (int no : current.keys()) expect(no, at);
    }
    void used(const Item &it, qint64 at)   // bekerült egy sora: a következő már a rákövetkező változat
    {
        if (!current.contains(it.cartNo)) return;
        const QDateTime t = QDateTime::fromSecsSinceEpoch(at);
        rotations.next(it.cartNo, t);
        expect(it.cartNo, t);
    }
    bool validAt(const Item &it, const QDateTime &t, int day, int minute) const { return rotations.cartOf(it) ? rotations.anyUsable(it.cartNo, t) : it.validAt(day, minute); }

    void note(const Item &it, qint64 at)
    {
        addTime(itemTimes[rep(it.id)], at);
        for (const QString &a : namesOf(it)) addTime(artistTimes[a], at);
    }
    static void addTime(QVector<qint64> &v, qint64 at)
    {
        if (v.isEmpty() || v.last() < at) { v.push_back(at); return; }
        const auto pos = std::lower_bound(v.begin(), v.end(), at);
        if (*pos != at) v.insert(pos, at);
    }
    // A megadott időponthoz legközelebbi kezdés távolsága (mp); ha még nem szólt: nagyon nagy.
    static qint64 nearest(const QVector<qint64> &v, qint64 at)
    {
        const auto pos = std::lower_bound(v.cbegin(), v.cend(), at);
        qint64 best = std::numeric_limits<qint64>::max();
        if (pos != v.cend()) best = *pos - at;
        if (pos != v.cbegin()) best = std::min(best, at - *(pos - 1));
        return best;
    }

    // A folyam az adott óra előtti elemektől folytatódik (akkor is, ha a későbbi órák már készen vannak).
    QMap<int, QVector<QPair<const Item *, bool>>> flowRows;     // óra → a sorai (nullptr: nem zenei rész; ráfektetett-e)
    void restartFlow(int key)
    {
        prev = nullptr;
        slowRun = vocalType = vocalRun = 0;
        genreRun.clear();
        auto it = flowRows.lowerBound(key);
        int back = 0;
        while (it != flowRows.begin() && back < 4) { --it; ++back; }
        for (; it != flowRows.end() && it.key() < key; ++it)
            for (const auto &r : it.value()) {
                if (r.first) follow(*r.first, r.second);
                else prev = nullptr;
            }
    }

    // A sorrendben következő elem: a folyam szabályaihoz ehhez képest nézzük a következőt. Ha közben nem zenei elem
    // (jingle, hírek) szól, az átmenet (tempó, hangnem, energia) nem számít; az ének és a lassú számok sorozata igen.
    void follow(const Item &it, bool overlay = false)
    {
        if (overlay) return;
        if (it.kind != QLatin1String("music")) {
            prev = nullptr;
            return;
        }
        prev = &it;
        slowRun = (it.energy > 0 && it.energy <= 2) ? slowRun + 1 : 0;
        // A nem ismert és az instrumentális ének nem számít bele, és nem is szakítja meg a sorozatot.
        if (vocal::counts(it.vocal)) {
            vocalRun = it.vocal == vocalType ? vocalRun + 1 : 1;
            vocalType = it.vocal;
        }
        // A műfaj nélküli szám nem számít bele, és nem is szakítja meg a sorozatot.
        genreRun.add(Scheduler::genreKeys(it));
    }

    // A jelöltek sorba állítása: elöl, ami az `at` időponttól a legtávolabb szól (rendszerint: a legrégebben szólt), az
    // azonosak között véletlenül.
    // Csak az első `head` helyet rendezi: ha sorted < 0, az első `head` sorrendben áll; különben az első `head` a
    // legrégebbiek halmaza, és azon belül az első `sorted` a legrégebbiek halmaza (a sorrendjük nem számít).
    // A kulcsokat egyszer számolja ki (a rendezés közben nem keres a hash-táblában).
    void oldestFirst(QVector<int> &ok, int head, int sorted, qint64 at) const
    {
        if (ok.size() < 2 || head <= 0) return;
        struct Key { qint64 away; quint32 r; int i; };
        std::vector<Key> keys;
        keys.reserve(size_t(ok.size()));
        for (int i : ok) keys.push_back({nearest(itemTimes.value(rep(all[i].id)), at), quint32(rng()), i});
        auto less = [](const Key &a, const Key &b) { return a.away != b.away ? a.away > b.away : a.r < b.r; };
        const auto mid = keys.begin() + std::min<qsizetype>(head, ok.size());
        if (sorted < 0) {
            std::partial_sort(keys.begin(), mid, keys.end(), less);
        } else {
            if (mid != keys.end()) std::nth_element(keys.begin(), mid, keys.end(), less);
            if (sorted > 0 && sorted < head) std::nth_element(keys.begin(), keys.begin() + sorted, mid, less);
        }
        for (qsizetype k = 0; k < ok.size(); ++k) ok[k] = keys[size_t(k)].i;
    }

    bool separated(const Item &it, qint64 at) const
    {
        if (const auto t = itemTimes.constFind(rep(it.id)); t != itemTimes.cend() && nearest(*t, at) < std::max<qint64>(titleGap, qint64(it.restHours) * 3600)) return false;   // a saját rotáció az erősebb
        for (const QString &a : namesOf(it))
            if (const auto t = artistTimes.constFind(a); t != artistTimes.cend() && nearest(*t, at) < artistGap) return false;
        return true;
    }

    bool flows(const Item &it) const
    {
        if (it.kind != QLatin1String("music")) return true;
        if (slowMax > 0 && it.energy > 0 && it.energy <= 2 && slowRun >= slowMax) return false;
        if (vocalMax > 0 && vocal::counts(it.vocal) && it.vocal == vocalType && vocalRun >= vocalMax) return false;
        if (genreMax > 0 && genreRun.with(Scheduler::genreKeys(it)) > genreMax) return false;
        if (!prev) return true;
        if (energyJump > 0 && it.energy > 0 && prev->energy > 0 && std::abs(it.energy - prev->energy) > energyJump) return false;
        if (bpmJumpPct > 0 && it.bpm > 0 && prev->bpm > 0) {
            // A fél- és kétszeres tempó is illeszkedik (ugyanaz az ütem).
            double ratio = it.bpm / prev->bpm;
            if (ratio < 0.75) ratio *= 2;
            if (ratio > 1.5) ratio /= 2;
            if (std::abs(ratio - 1.0) * 100.0 > bpmJumpPct) return false;
        }
        if (keyRule >= 2 && !keyFits(it)) return false;
        return true;
    }

    // Illik-e a hangneme az előző zenééhez (a Camelot-kerék szomszédja, vagy a párhuzamos dúr/moll). Ismeretlen
    // hangnem mindenhez illik.
    bool keyFits(const Item &it) const
    {
        return it.kind != QLatin1String("music") || !prev || mkey::compatible(prev->musicKey, it.musicKey);
    }

    static bool inBand(const Item &it, int lo, int hi)
    {
        // Ismeretlen energiájú elem bármelyik sávba belefér.
        if (it.energy <= 0) return true;
        return (lo <= 0 || it.energy >= lo) && (hi <= 0 || it.energy <= hi);
    }

    bool inDaypart(const Item &it) const { return it.dayparts == 0 || rotations.cartOf(it) || daypart < 0 || (it.dayparts & (1 << daypart)); }

    std::function<bool(const Item &)> only;     // kiegészítő feltétel, amelyből a pick() nem enged

    // Elem választása a kategóriából a tervezett `at` időpontra. bestFitMs > 0: a hátralévő időhöz
    // legjobban illő hosszúságút keresi (óra végi kitöltéshez). energyMin/Max: a hely energiasávja (0 = nincs).
    // Előbb minden szabály szerint; ha így nincs jelölt, sorban lazít: a folyam szabályai, az energiasáv, az ismétlés,
    // végül a napszak. nullptr, ha a kategória üres.
    const Item *pick(int categoryId, qint64 at, qint64 bestFitMs = 0, int energyMin = 0, int energyMax = 0)
    {
        const QVector<int> &pool = byCategory[categoryId];
        if (pool.isEmpty()) return nullptr;
        const QDateTime atTime = eter::local(at);
        const int day = Item::dayKey(atTime.date()), minute = atTime.time().hour() * 60 + atTime.time().minute();
        QVector<int> ok;
        bool relaxed = false;
        int used = 0;
        for (int level = 0; level < 5 && ok.isEmpty(); ++level) {
            used = level;
            for (int i : pool) {
                const Item &it = all[i];
                if (!validAt(it, atTime, day, minute)) continue;        // lejárt vagy még nem érvényes: soha
                if (only && !only(it)) continue;
                if (level < 4 && !inDaypart(it)) continue;
                if (level < 3 && !separated(it, at)) continue;
                if (level < 2 && !inBand(it, energyMin, energyMax)) continue;
                if (level < 1 && !flows(it)) continue;
                ok << i;
            }
            if (ok.isEmpty()) relaxed = true;
        }
        if (ok.isEmpty()) return nullptr;                       // minden elem lejárt
        if (relaxed && result) result->noteRelaxed(used);
        // Legrégebben használt elöl; az azonosak között véletlen sorrend. Nagy kategóriánál nem rendezi az egészet:
        // csak a legrégebben szólt kétharmadot választja le, azon belül a harmadot (a választáshoz ennyi kell).
        int take = relaxed ? 1 : std::max<int>(1, (ok.size() + 2) / 3);
        oldestFirst(ok, std::min<int>(ok.size(), take * 2), take, at);
        if (keyRule == 1 && !relaxed && prev && mkey::valid(prev->musicKey)) {
            // Előnyben az illő hangnemű: előbb a legrégebben szólt harmadban keres, aztán a kétharmadban.
            for (int span : {take, std::min<int>(ok.size(), take * 2)}) {
                QVector<int> fit;
                for (int k = 0; k < span; ++k)
                    if (keyFits(all[ok[k]])) fit << ok[k];
                if (!fit.isEmpty()) {
                    ok = fit;
                    take = int(fit.size());
                    break;
                }
            }
        }
        ok.resize(take);
        int chosen = ok[QRandomGenerator::global()->bounded(take)];
        if (bestFitMs > 0) {
            for (int i : ok)
                if (std::llabs(all[i].airMs() - bestFitMs) < std::llabs(all[chosen].airMs() - bestFitMs)) chosen = i;
        }
        return &all[chosen];
    }

    // A kategória átlagos elemhossza (a kitöltés tervezéséhez).
    qint64 averageMs(int categoryId) const
    {
        const QVector<int> &pool = byCategory[categoryId];
        qint64 sum = 0;
        int n = 0;
        for (int i : pool)
            if (all[i].airMs() > 0) { sum += all[i].airMs(); ++n; }
        return n ? sum / n : 0;
    }

    // Az utolsó 1–3 elem együttes kiválasztása úgy, hogy összesen a hátralévő `leftMs`-hez a legközelebb érjenek
    // (±tolMs-en belül egyformán jó; ezek közül a régebben szólt elemek előnyben). A jelöltek a szabályoknak
    // megfelelő, legrégebben használt elemek; ha így nincs elég, lazít, mint a pick().
    QVector<int> planFit(int categoryId, qint64 at, qint64 leftMs, qint64 tolMs, int energyMin, int energyMax, int maxK = 3)
    {
        const QVector<int> &pool = byCategory[categoryId];
        const QDateTime atTime = eter::local(at);
        const int day = Item::dayKey(atTime.date()), minute = atTime.time().hour() * 60 + atTime.time().minute();
        QVector<int> ok;
        int used = 0;
        for (int level = 0; level < 5 && ok.size() < 3; ++level) {
            ok.clear();
            used = level;
            for (int i : pool) {
                const Item &it = all[i];
                if (it.airMs() <= 0 || !validAt(it, atTime, day, minute)) continue;
                if (level < 4 && !inDaypart(it)) continue;
                if (level < 3 && !separated(it, at)) continue;
                if (level < 2 && !inBand(it, energyMin, energyMax)) continue;
                if (level < 1 && !flows(it)) continue;
                ok << i;
            }
        }
        if (used > 0 && result && !ok.isEmpty()) result->noteRelaxed(used);
        if (ok.isEmpty()) return {};
        oldestFirst(ok, std::min<int>(ok.size(), 60), -1, at);   // a legrégebben szólt 60, sorrendben
        if (ok.size() > 60) ok.resize(60);
        const int n = int(ok.size());
        auto distinct = [&](int a, int b) { return !artists::shareAny(namesOf(all[a]), namesOf(all[b])); };
        // Költség: a tűrésen túli eltérés (ms), majd a zenei folyam szabályait sértő átmenetek száma (a legjobb
        // sorrendben, az előző zenétől kezdve: tempó, energiaugrás, hangnem), végül a jelöltek „kora” (a helyük összege).
        const bool anyFlowRule = keyRule > 0 || bpmJumpPct > 0 || energyJump > 0 || vocalMax > 0 || genreMax > 0 || slowMax > 0;
        int lastHard = 0;
        auto keyMisses = [&](QVector<int> &order) {
            // A legjobb sorrend: legfeljebb 3 elemnél minden permutációt megnéz.
            if (!anyFlowRule) return 0;
            std::sort(order.begin(), order.end());
            int bestCost = 99, bestHard = 0;
            QVector<int> bestOrder = order;
            do {
                int cost = 0, hard = 0;
                const Item *last = prev;
                int vType = vocalType, vRun = vocalRun, sRun = slowRun;
                genres::Run gRun = genreRun;
                for (int i : order) {
                    const Item &it = all[i];
                    if (slowMax > 0) {
                        sRun = (it.energy > 0 && it.energy <= 2) ? sRun + 1 : 0;
                        if (sRun > slowMax) { cost += 2; ++hard; }
                    }
                    if (vocalMax > 0 && vocal::counts(it.vocal)) {
                        vRun = it.vocal == vType ? vRun + 1 : 1;
                        vType = it.vocal;
                        if (vRun > vocalMax) { cost += 2; ++hard; }
                    }
                    if (genreMax > 0 && gRun.add(Scheduler::genreKeys(it)) > genreMax) { cost += 2; ++hard; }
                    if (last) {
                        const int jump = Scheduler::tempoJumpPct(last->bpm, it.bpm);
                        if (bpmJumpPct > 0 && jump > bpmJumpPct) { cost += 2; ++hard; }
                        if (energyJump > 0 && it.energy > 0 && last->energy > 0 && std::abs(it.energy - last->energy) > energyJump) { cost += 2; ++hard; }
                        if (keyRule > 0 && !mkey::compatible(last->musicKey, it.musicKey)) { cost += keyRule; if (keyRule >= 2) ++hard; }
                    }
                    last = &it;
                }
                if (cost < bestCost) { bestCost = cost; bestHard = hard; bestOrder = order; }
            } while (bestCost > 0 && std::next_permutation(order.begin(), order.end()));
            order = bestOrder;
            lastHard = bestHard;
            return bestCost;
        };
        struct Best { qint64 miss = std::numeric_limits<qint64>::max(); int keys = 99, hard = 0; int rank = 0; QVector<int> pick; } best;
        auto consider = [&](std::initializer_list<int> idx) {
            qint64 sum = 0;
            int rank = 0;
            for (int k : idx) { sum += all[ok[k]].airMs(); rank += k; }
            const qint64 miss = std::max<qint64>(0, std::llabs(sum - leftMs) - tolMs);
            if (miss > best.miss) return;
            QVector<int> order;
            for (int k : idx) order << ok[k];
            const int keys = keyMisses(order);
            if (miss < best.miss || keys < best.keys || (keys == best.keys && rank < best.rank)) {
                best.miss = miss;
                best.keys = keys;
                best.hard = lastHard;
                best.rank = rank;
                best.pick = order;
            }
        };
        for (int a = 0; a < n; ++a) {
            consider({a});
            for (int b = a + 1; b < n && maxK >= 2; ++b) {
                if (!distinct(ok[a], ok[b])) continue;
                consider({a, b});
                for (int c = b + 1; c < n && maxK >= 3; ++c)
                    if (distinct(ok[a], ok[c]) && distinct(ok[b], ok[c])) consider({a, b, c});
            }
        }
        // A folyam szabályához: amelyik illeszkedik az előzőhöz, az kerüljön előre (ha van folyam-szabály, a sorrendet
        // már a keyMisses() választotta).
        if (!anyFlowRule)
            std::stable_sort(best.pick.begin(), best.pick.end(), [&](int x, int y) { return flows(all[x]) && !flows(all[y]); });
        else if (best.hard > 0 && result && used == 0)
            result->noteRelaxed(1);   // a pontos kitöltéshez a zenei folyam egy szabályából engedni kellett
        return best.pick;
    }
};

} // namespace

int Scheduler::tempoJumpPct(double a, double b)
{
    if (a <= 0 || b <= 0) return -1;
    double ratio = b / a;
    if (ratio < 0.75) ratio *= 2;   // a fél- és kétszeres tempó ugyanaz az ütem
    if (ratio > 1.5) ratio /= 2;
    return int(std::lround(std::abs(ratio - 1.0) * 100.0));
}

FlowStats Scheduler::flowStats(const QVector<Entry> &entries, int bpmPct, int keyRule, int vocalMax, int genreMax)
{
    FlowStats st;
    const Item *prev = nullptr;
    int vType = 0, vRun = 0;
    genres::Run gRun;
    for (const Entry &e : entries) {
        if (e.overlay) continue;
        if (e.item.kind != QLatin1String("music")) {
            prev = nullptr;                     // jingle után nincs zenei átmenet
            continue;
        }
        if (vocal::counts(e.item.vocal)) {
            vRun = e.item.vocal == vType ? vRun + 1 : 1;
            vType = e.item.vocal;
            ++st.vocalKnown;
            if (vocalMax <= 0 || vRun <= vocalMax) ++st.vocalOk;
        }
        if (const int n = gRun.add(genreKeys(e.item)); n > 0) {
            ++st.genreKnown;
            if (genreMax <= 0 || n <= genreMax) ++st.genreOk;
        }
        if (prev) {
            ++st.transitions;
            const int jump = tempoJumpPct(prev->bpm, e.item.bpm);
            if (jump >= 0) {
                ++st.tempoKnown;
                if (bpmPct <= 0 || jump <= bpmPct) ++st.tempoOk;
            }
            if (mkey::valid(prev->musicKey) && mkey::valid(e.item.musicKey)) {
                ++st.keyKnown;
                if (mkey::compatible(prev->musicKey, e.item.musicKey)) ++st.keyOk;
            }
        }
        prev = &e.item;
    }
    (void)keyRule;
    return st;
}

FlowRules FlowRules::load(Database *db)
{
    FlowRules r;
    r.bpmJumpPct = db->setting("rule_bpm_jump_pct", "0").toInt();
    r.keyRule = std::clamp(db->setting("rule_key", "0").toInt(), 0, 2);
    r.energyJump = db->setting("rule_energy_jump", "0").toInt();
    return r;
}

int FlowRules::tier(const Item *a, const Item *b) const
{
    if (!a || !b || a->kind != QLatin1String("music") || b->kind != QLatin1String("music")) return 0;
    bool bpmOk = true;
    if (bpmJumpPct > 0 && a->bpm > 0 && b->bpm > 0) {
        double ratio = b->bpm / a->bpm;           // a fél- és kétszeres tempó is illeszkedik (ugyanaz az ütem)
        if (ratio < 0.75) ratio *= 2;
        if (ratio > 1.5) ratio /= 2;
        bpmOk = std::abs(ratio - 1.0) * 100.0 <= bpmJumpPct;
    }
    const bool keyOk = keyRule == 0 || mkey::compatible(a->musicKey, b->musicKey);
    const bool energyOk = energyJump == 0 || a->energy <= 0 || b->energy <= 0 || std::abs(a->energy - b->energy) <= energyJump;
    if (bpmOk && keyOk && energyOk) return 0;
    return bpmOk ? 1 : 2;
}

bool Scheduler::sweeperFits(const Item &sweeper, const Item &next)
{
    return next.introMs > 0 && sweeper.airMs() <= next.introMs + 500;
}

qint64 Scheduler::sweeperIntroEndMs(const Item &sweeper, const Item &next)
{
    // A teljes hossza számít: a lecsengése se szóljon az énekbe.
    const qint64 whole = (sweeper.cueOutMs > 0 ? sweeper.cueOutMs : sweeper.durationMs) - sweeper.cueInMs;
    return whole > 0 ? std::max<qint64>(0, next.introLenMs() - whole) : 0;
}

bool Scheduler::sweeperInside(const Item &sweeper, const Item &next)
{
    // A teljes hossza számít (a ráfektetett elem a saját outro jelölője után is végigszól), az intró pedig a kezdőponttól.
    const qint64 whole = (sweeper.cueOutMs > 0 ? sweeper.cueOutMs : sweeper.durationMs) - sweeper.cueInMs;
    return next.kind == QLatin1String("music") && next.introLenMs() > 0 && whole > 0 && whole <= next.introLenMs();
}

void Scheduler::noteLocks(const QVector<int> &keys, int fromKey)
{
    int key = 0, cluster = 0;
    qint64 t = 0;
    const Entry *prev = nullptr;
    const QVector<Entry> all = db_->pendingEntries();
    const QHash<int, QString> lockedHours = db_->lockedPlaylists();
    for (const Entry &e : all) {
        if (keys.isEmpty() ? e.playlistKey < fromKey : !keys.contains(e.playlistKey)) continue;
        if (key != e.playlistKey) {
            key = e.playlistKey;
            t = 0;
            prev = nullptr;
            held_.remove(key);
        }
        if (e.fixedStartS >= 0) t = std::max(t, e.fixedStartS * 1000LL);
        if (e.locked && !lockedHours.contains(e.playlistId)) {
            const bool joined = prev && prev->locked && ((prev->locked == 2 && e.locked == 2) || (e.groupId && prev->groupId == e.groupId));
            if (!joined) ++cluster;
            held_[key].push_back({e.id, t, cluster});
        }
        if (!e.overlay && !e.parked) t += e.item.airMs();
        prev = &e;
    }
}

void Scheduler::settleLocks(int key)
{
    const QVector<Held> held = held_.take(key);
    if (held.isEmpty()) return;
    QHash<int, Entry> kept;
    QVector<Entry> list;
    QSet<int> heldIds;
    for (const Held &h : held) heldIds.insert(h.entry);
    for (const Entry &e : db_->pendingEntries()) {
        if (e.playlistKey != key) continue;
        if (heldIds.contains(e.id)) kept.insert(e.id, e);
        else list.push_back(e);
    }
    if (kept.isEmpty() || list.isEmpty()) return;
    qint64 credit = 0;                          // a zárolt sorok kieső másai: ennyivel kevesebb új zenének kell kimaradnia
    auto drop = [&](int i) {
        db_->deleteEntry(list[i].id);
        list.remove(i);
        while (i < list.size() && list[i].overlay && list[i].source == QLatin1String("scheduler")) {   // a ráfektetett elem a párjával megy
            db_->deleteEntry(list[i].id);
            list.remove(i);
        }
    };
    // Ami a zárolt sor mása (ugyanaz az elem, vagy ugyanarra a fix időre), abból egy marad: a zárolt.
    const QHash<int, int> ads = [&] {
        QVector<int> ids;
        for (const Entry &e : std::as_const(list)) ids << e.id;
        return db_->adEntryCampaigns(ids);
    }();
    for (const Entry &k : std::as_const(kept))
        for (int i = int(list.size()) - 1; i >= 0; --i) {
            const Entry &e = list[i];
            if (e.source != QLatin1String("scheduler") || e.locked || e.groupId || ads.contains(e.id)) continue;
            if (e.item.id == k.item.id || (k.fixedStartS >= 0 && e.fixedStartS == k.fixedStartS)) {
                credit += e.overlay ? 0 : e.item.airMs();
                drop(i);
            }
        }
    auto removable = [&](int i) {
        const Entry &e = list[i];
        return e.source == QLatin1String("scheduler") && !e.locked && !e.groupId && !e.overlay && e.fixedStartS < 0 && e.trans.drop != 1
               && e.item.kind == QLatin1String("music") && !(i + 1 < list.size() && list[i + 1].overlay);
    };
    for (int from = 0; from < held.size();) {
        QVector<Entry> cluster;
        const qint64 at = held[from].atMs;
        const int id = held[from].cluster;
        qint64 len = 0;
        for (; from < held.size() && held[from].cluster == id; ++from)
            if (kept.contains(held[from].entry)) {
                cluster << kept.value(held[from].entry);
                if (!cluster.last().overlay && !cluster.last().parked) len += cluster.last().item.airMs();
            }
        if (cluster.isEmpty()) continue;
        qint64 t = 0;
        int i = 0;
        for (; i < list.size(); ++i) {
            if (list[i].fixedStartS >= 0) {
                if (list[i].fixedStartS * 1000LL > at) break;            // a rá következő fix pont elé
                t = std::max(t, list[i].fixedStartS * 1000LL);
            }
            const qint64 ms = list[i].overlay || list[i].parked ? 0 : list[i].item.airMs();
            if (list[i].fixedStartS < 0 && t + ms / 2 >= at) break;
            t += ms;
        }
        while (i > 0 && i < list.size() && (list[i].overlay || (list[i].groupId && list[i].groupId == list[i - 1].groupId))) ++i;
        qint64 freed = std::min(credit, len);
        credit -= freed;
        for (int j = i; j < list.size() && freed < len;) {
            if (list[j].fixedStartS >= 0) break;
            const qint64 ms = list[j].item.airMs();
            if (removable(j) && freed + ms / 2 <= len) {
                freed += ms;
                drop(j);
            } else {
                ++j;
            }
        }
        for (int j = i - 1; j >= 0 && freed < len; --j) {
            const qint64 ms = list[j].item.airMs();
            if (removable(j) && freed + ms / 2 <= len) {
                freed += ms;
                drop(j);
                --i;
            }
            if (j < list.size() && list[j].fixedStartS >= 0) break;
        }
        for (int k = 0; k < cluster.size(); ++k) list.insert(i + k, cluster[k]);
    }
    QVector<QPair<int, int>> order;
    for (const Entry &e : std::as_const(list)) order.push_back({e.id, e.playlistId});
    db_->saveOrder(order);
}

bool Scheduler::dailyMode(Database *db) { return db->setting(QStringLiteral("generate_mode"), QStringLiteral("ahead")) == QLatin1String("daily"); }

QTime Scheduler::dailyAt(Database *db)
{
    const QTime t = QTime::fromString(db->setting(QStringLiteral("generate_at"), QStringLiteral("23:45")), QStringLiteral("HH:mm"));
    return t.isValid() ? t : QTime(23, 45);
}

int Scheduler::dailyDays(Database *db) { return std::clamp(db->setting(QStringLiteral("generate_days"), QStringLiteral("1")).toInt(), 1, 7); }

int Scheduler::aheadHours(Database *db, const QDateTime &now)
{
    if (!dailyMode(db)) return std::clamp(db->setting(QStringLiteral("generate_ahead_hours"), QStringLiteral("24")).toInt(), 1, 168);
    return int(std::max<qint64>(1, eter::hourStart(now).secsTo(eter::dayStart(now.date().addDays(dailyDays(db) + 1))) / 3600));
}

GenerateResult Scheduler::generate(const QDateTime &from, int hours, bool replace)
{
    if (!db_->hasWeekGrid() && !(ext_ && ext_->enabled())) return {};
    const QDateTime start = eter::hourStart(from);
    if (replace) {
        if (beforeReplace) beforeReplace({}, keyOf(start));
        noteLocks({}, keyOf(start));
        db_->deleteSchedulerEntriesFrom(keyOf(start));
    }
    QVector<QDateTime> list;
    for (int h = 0; h < hours; ++h) list << start.addSecs(qint64(h) * 3600);
    return generateHours(list, from, false);
}

// A választó feltöltése: a hangtár, a szabályok, a kategóriák készletei, az eddigi és a már sorban álló lejátszások.
static void setupPicker(Picker &picker, Database *db, const QSet<int> &unavailable)
{
    picker.all = db->items();
    // Rotáló számok: a készletbe a következőnek várt változat kerül, a hossza szerint tervez.
    picker.rotations = cartrot::Rotations(db, unavailable);
    if (!picker.rotations.isEmpty()) {
        picker.rotations.setWaiting(db->pendingEntries());
        QHash<int, int> chosen;
        for (int i = 0; i < picker.all.size(); ++i) {
            const Item &it = picker.all[i];
            const cartrot::Cart *c = picker.rotations.cartOf(it);
            if (!c || !c->set.on()) continue;
            if (!chosen.contains(c->no)) {
                chosen.insert(c->no, it.id);
                picker.current.insert(c->no, i);
            }
            picker.repOf.insert(it.id, chosen.value(c->no));
            picker.versionIndex.insert(it.id, i);
        }
    }
    picker.artistGap = db->setting("artist_separation_min", "90").toLongLong() * 60;
    picker.titleGap = db->setting("title_separation_min", "240").toLongLong() * 60;
    picker.artistSeparators = db->setting("artist_separators", artists::defaultSeparators());
    picker.artistGroups = db->setting("artist_groups", "");
    picker.slowMax = db->setting("rule_slow_max", "0").toInt();
    picker.energyJump = db->setting("rule_energy_jump", "0").toInt();
    picker.bpmJumpPct = db->setting("rule_bpm_jump_pct", "0").toInt();
    picker.keyRule = std::clamp(db->setting("rule_key", "0").toInt(), 0, 2);
    picker.vocalMax = std::clamp(db->setting("rule_vocal_max", "0").toInt(), 0, 20);
    picker.genreMax = std::clamp(db->setting("rule_genre_max", "0").toInt(), 0, 20);
    const QHash<int, int> catParents = db->categoryParents();
    for (int i = 0; i < picker.all.size(); ++i) {
        const Item &it = picker.all[i];
        // Kikapcsolt elem, vagy aminek nincs lejátszható hossza (sérült fájl): nem kerül be. (Élő stream: a tervezett hossza.)
        const bool playable = it.enabled && (it.durationMs > 0 || it.path.contains(QLatin1String("://")));
        const bool rotating = picker.repOf.contains(it.id);
        if (rotating ? picker.rep(it.id) == it.id : playable && !unavailable.contains(it.id)) {
            // Alkategóriák: az elem a kategóriája minden ősének készletébe is bekerül (a szülő kategória az egész ágból
            // válogat); a −azonosító kulcs a kategória saját elemei („csak a saját elemei” az óraséma elemén).
            QSet<int> keys;
            auto addWithAncestors = [&](int c) {
                keys.insert(-c);
                for (int guard = 0; c > 0 && guard < 64 && !keys.contains(c); ++guard) {
                    keys.insert(c);
                    c = catParents.value(c);
                }
            };
            addWithAncestors(it.categoryId);
            for (int c : it.extraCategories) addWithAncestors(c);   // további kategóriák (egy elem több kategóriában)
            for (int k : std::as_const(keys)) picker.byCategory[k] << i;
            if (rotating) picker.poolKeys.insert(it.cartNo, QVector<int>(keys.cbegin(), keys.cend()));
        }
        if (it.lastPlayedAt > 0) picker.note(it, it.lastPlayedAt);
    }
    // A már sorban álló elemek is számítanak az ismétlési szabálynál.
    {
        QHash<int, qint64> offset;               // óra → eddigi hossz
        for (const Entry &e : db->pendingEntries()) {
            const qint64 base = eter::keyStart(e.playlistKey).toSecsSinceEpoch();
            picker.note(e.item, base + offset[e.playlistKey] / 1000);
            if (!e.overlay) offset[e.playlistKey] += e.item.airMs();   // a ráfektetett elem nem foglal időt
        }
    }
}

Item Scheduler::pickFrom(int categoryId, const QDateTime &at, bool *relaxed)
{
    GenerateResult r;
    Picker picker;
    picker.result = &r;
    setupPicker(picker, db_, unavailable_);
    picker.expectAll(keyOf(at), at);
    picker.daypart = daypartOf(at.time().hour(), daypartStarts(db_));
    const Item *it = picker.pick(categoryId, at.toSecsSinceEpoch());
    if (relaxed) *relaxed = r.relaxed > 0;
    return it ? *it : Item();
}

GenerateResult Scheduler::generateHours(QVector<QDateTime> hours, const QDateTime &now, bool replace)
{
    GenerateResult result;
    QSet<int> ownWarned;                      // a „csak a saját elemei” figyelmeztetése egyszer kategóriánként
    const bool extOn = ext_ && ext_->enabled();
    const int extClock = ext_ ? ExternalPlaylists::clockId(db_) : 0;
    if (!db_->hasWeekGrid() && !extOn) return result;
    // Óra elejére kerekítve, időrendben, ismétlés és a már elmúlt órák nélkül.
    for (QDateTime &h : hours) h = eter::hourStart(h);
    std::sort(hours.begin(), hours.end());
    hours.erase(std::unique(hours.begin(), hours.end()), hours.end());
    const QDateTime thisHour = eter::hourStart(now);
    hours.erase(std::remove_if(hours.begin(), hours.end(), [&](const QDateTime &h) { return h < thisHour; }), hours.end());
    // Foglalt óra (védett műsor, vagy szándékosan üres) és zárolt óra: nem készül el és nem készül újra.
    hours.erase(std::remove_if(hours.begin(), hours.end(), [&](const QDateTime &h) {
        if (!db_->reservedHours(h.date()).contains(eter::slotOf(h)) && !db_->lockedHours(h.date()).contains(eter::slotOf(h))) return false;
        ++result.alreadyDone;
        return true;
    }), hours.end());
    if (replace && !hours.isEmpty()) {
        QVector<int> keys;
        for (const QDateTime &h : std::as_const(hours)) keys << keyOf(h);
        if (beforeReplace) beforeReplace(keys, 0);
        noteLocks(keys, 0);
        db_->beginBatch();
        for (const QDateTime &h : hours) db_->deleteSchedulerEntriesAt(keyOf(h));
        db_->endBatch();
    }

    // Előbb megnézi, van-e egyáltalán elkészítendő óra: a percenkénti ellenőrzésnél többnyire minden kész, és akkor a
    // választó felépítése (a teljes hangtár átnézése) fölösleges munka volna a főszálon.
    if (!replace) {
        bool work = false;
        for (const QDateTime &hour : std::as_const(hours)) {
            const int clockId = db_->clockAt(hour);
            if (!clockId && !extOn) continue;
            const int playlist = db_->playlistFor(hour);
            if (db_->playlistGenerated(playlist) && (hour <= thisHour || db_->playlistEntryCount(playlist) > 0)) continue;
            work = true;
            break;
        }
        if (!work) {
            for (const QDateTime &hour : std::as_const(hours)) {
                if (!db_->clockAt(hour) && !extOn) ++result.noClock;
                else ++result.alreadyDone;
            }
            return result;
        }
    }

    Picker picker;
    picker.result = &result;
    setupPicker(picker, db_, unavailable_);
    const qint64 tolMs = std::clamp(db_->setting("fill_tolerance_s", "15").toLongLong(), 0LL, 120LL) * 1000;
    const QVector<int> starts = daypartStarts(db_);
    // A folyam szabályai az óra előtti, már sorban álló zenei elemtől folytatódnak (lásd restartFlow).
    QHash<int, int> indexOf;
    for (int i = 0; i < picker.all.size(); ++i) indexOf.insert(picker.all[i].id, i);
    for (const Entry &e : db_->pendingEntries())
        if (indexOf.contains(e.item.id)) picker.flowRows[e.playlistKey].push_back({&picker.all.at(indexOf.value(e.item.id)), e.overlay});
        else if (!e.overlay && e.item.kind != QLatin1String("music")) picker.flowRows[e.playlistKey].push_back({nullptr, false});

    const qint64 nowSecs = now.toSecsSinceEpoch();
    QString pendingNote;                         // „Jegyzet” elem: a következő betett elem elé kerül felirat
    db_->beginBatch();
    const eter::ShiftRules rules = eter::shiftRules();
    AdPlanner ads(db_);
    // A blokk nyitó és záró eleme a csoportjáé (a reklámszignál nem kerül a műsorok elé).
    auto adIntroOf = [&](const AdBlockPlan &b) { const int id = ads.group(b.group).introItem; return id ? db_->item(id) : Item(); };
    auto adOutroOf = [&](const AdBlockPlan &b) { const int id = ads.group(b.group).outroItem; return id ? db_->item(id) : Item(); };
    for (const QDateTime &hour : std::as_const(hours)) {
        int clockId = db_->clockAt(hour);   // a napra érvényes heti rácsból
        // „Külső playlist” óra (vagy séma nélküli óra, ha a figyelt mappa be van kapcsolva): a fájlból készül.
        const bool extHour = (extClock && clockId == extClock) || (extOn && !clockId);
        if (!clockId && !extHour) {
            ++result.noClock;
            continue;
        }
        const int playlist = db_->playlistFor(hour);
        if (db_->playlistGenerated(playlist)) {
            // Egy már generált, de azóta teljesen kiürített (pl. Lista ürítése) jövőbeli óra újra elkészül, különben
            // a lista elfogyna. A folyó óra marad, ahogy hagyták (a lejátszott elemei a naplóba kerülhettek).
            if (hour <= thisHour || db_->playlistEntryCount(playlist) > 0) {
                ++result.alreadyDone;
                continue;
            }
            ++result.refilled;
        }
        if (extHour) {
            const int n = extOn ? ext_->importHour(hour, now) : -1;
            if (n >= 0) {
                ++result.hours;
                ++result.external;
                result.entries += n;
                continue;
            }
            // Nincs fájl ehhez az órához: a tartalék sémából (ha van).
            const bool explicitExt = clockId != 0;
            clockId = explicitExt ? ext_->fallbackClock() : 0;
            if (extOn && explicitExt) ext_->noteMissing(hour, clockId != 0);
            if (!clockId) {
                ++result.noClock;
                continue;
            }
            ++result.fallback;
        }
        picker.expectAll(eter::keyOf(hour), std::max(hour, now));
        QVector<ClockSlot> slots_ = db_->clockSlots(clockId);
        for (ClockSlot &cs : slots_) {        // „csak a saját elemei”: a kategória saját készlete (−azonosító)
            if (!cs.ownOnly || cs.categoryId <= 0 || (cs.type != "category" && cs.type != "fill")) continue;
            // Ha a kategóriába közvetlenül nincs (bekapcsolt) elem téve, mert minden az alkategóriáiban van, a hely üresen maradna, és a kitöltés
            // nélkül az óra fele csend lenne: ilyenkor az egész ágból válogat, és szól róla.
            if (picker.byCategory.value(-cs.categoryId).isEmpty()) {
                if (!ownWarned.contains(cs.categoryId)) {
                    ownWarned.insert(cs.categoryId);
                    elog::warning(QStringLiteral("Ütemező"), TR("A(z) „%1” kategóriának nincs saját eleme (mind az alkategóriáiban van), ezért a „csak a saját elemei” helyek "
                                                                 "az egész ágból válogatnak. Az órasémában kapcsold ki ezt a jelölőt, vagy tegyél elemeket közvetlenül a kategóriába.")
                                                                  .arg(db_->categoryPath(cs.categoryId)));
                }
                ++result.relaxed;
                continue;
            }
            cs.categoryId = -cs.categoryId;
        }
        if (slots_.isEmpty()) continue;
        // Az őszi óraátállítás ismétlődő (B) órája: a reklám és – ha úgy van beállítva – minden nem zenei elem kimarad.
        const bool again = eter::slotSecond(hour.date(), eter::slotOf(hour));
        const bool againAds = !again || (rules.fallOwn && rules.fallAds);
        if (again && !againAds) slots_.removeIf([](const ClockSlot &cs) { return cs.type != "ads" && cs.type != "note" && cs.kind == QLatin1String("ad"); });
        if (again && !rules.fallOwn) {
            QVector<ClockSlot> music;
            for (ClockSlot cs : std::as_const(slots_)) {
                if (cs.kind != QLatin1String("music") || (cs.type != "category" && cs.type != "fill" && cs.type != "item")) continue;
                cs.fixedOffsetS = -1;
                cs.sweeperCategoryId = 0;
                music << cs;
            }
            const auto cat = std::find_if(music.cbegin(), music.cend(), [](const ClockSlot &cs) { return cs.categoryId != 0; });
            if (cat != music.cend()) {
                ClockSlot fill = *cat;                  // az óra végéig zene
                fill.type = QStringLiteral("fill");
                slots_ = music << fill;
            }
        }

        // Beszórás (az óraséma szabályai, az aktuális napra érvényesek) és súlyozott kategóriaválasztás.
        QVector<ClockInject> injects;
        for (const ClockInject &r : db_->clockInjects(clockId))
            if (r.activeOn(hour.date()) && !picker.byCategory[r.categoryId].isEmpty()) injects << r;
        // Az elem kategóriája: előbb a beszórás dobása (a zenei nyílásoknál), aztán a súlyozott választás; ha egy
        // kategóriából elfogyott a választható szám, a súlya arányosan a többire kerül (a százalékok újraszámolódnak).
        auto chooseCat = [&](const ClockSlot &slot) -> int {
            auto *rng = QRandomGenerator::global();
            if (slot.kind == QLatin1String("music"))
                for (const ClockInject &r : injects)
                    if (rng->bounded(100) < r.percent) return r.categoryId;
            if (slot.type == "category" && !slot.weights.isEmpty()) {
                int total = 0;
                for (const auto &w : slot.weights)
                    if (!picker.byCategory[w.first].isEmpty()) total += w.second;
                if (total > 0) {
                    int roll = rng->bounded(total);
                    for (const auto &w : slot.weights) {
                        if (picker.byCategory[w.first].isEmpty()) continue;
                        if (roll < w.second) return w.first;
                        roll -= w.second;
                    }
                }
            }
            return slot.categoryId;
        };
        // Az előző óra sémájának végén álló jegyzet ennek az órának az első eleme elé kerül (a saját órájában nincs utána elem).
        pendingNote.clear();
        if (const int before = db_->clockAt(hour.addSecs(-3600)); before && before != extClock) {
            const QVector<ClockSlot> prevSlots = db_->clockSlots(before);
            for (int k = int(prevSlots.size()) - 1; k >= 0 && prevSlots[k].type == "note"; --k)
                if (const QString text = prevSlots[k].note.trimmed(); !text.isEmpty())
                    pendingNote = pendingNote.isEmpty() ? text : text + QStringLiteral("\n") + pendingNote;
        }
        const int hourKey = keyOf(hour);
        picker.restartFlow(hourKey);
        const qint64 base = hour.toSecsSinceEpoch();
        picker.daypart = daypartOf(hour.time().hour(), starts);
        // Reklámblokkok (Reklám: kampányok és blokkhelyek): a blokkhely percéhez legközelebbi két elem közé kerülnek.
        // Az óraséma „Reklámblokk” elemei a blokkhelyek sorszáma szerint (1., 2. …) foglalják le a blokkjaikat; ami nincs
        // lefoglalva (és nem üres), az a régi módon, a legközelebbi két elem közé kerül.
        const QVector<AdBlockPlan> allBlocks = ads.planHour(hour, unavailable_, true, againAds);
        QSet<int> claimedAds;
        for (const ClockSlot &cs : slots_)
            if (cs.type == "ads") claimedAds.insert(AdPlanner::nthOf(allBlocks, cs.adGroupId, cs.count));
        QVector<AdBlockPlan> adBlocks;
        for (int k = 0; k < allBlocks.size(); ++k)
            if (!claimedAds.contains(k) && !allBlocks[k].spots.isEmpty()) adBlocks.push_back(allBlocks[k]);
        int nextAd = 0;
        auto adBlockMs = [&](const AdBlockPlan &b) {
            const Item in = adIntroOf(b), out = adOutroOf(b);
            return b.lengthMs() + (in.id ? in.airMs() : 0) + (out.id ? out.airMs() : 0);
        };
        // A határ előtti, még be nem tett blokkok hossza: ennyivel kevesebb zene fér a határig.
        auto adBefore = [&](qint64 untilMs) {
            qint64 sum = 0;
            for (int k = nextAd; k < adBlocks.size(); ++k)
                if (qint64(adBlocks[k].minute) * 60000 < untilMs) sum += adBlockMs(adBlocks[k]);
            return sum;
        };
        qint64 t = 0;                            // ms az óra elejétől
        int fillCategory = 0;                    // a legutóbbi kategória: ebből pótol a fix pont előtt
        int fillMin = 0, fillMax = 0;            // és annak energiasávja
        int pendingSweeper = 0;                  // a hely sweeper kategóriája: az első eleme előtti átmenetre
        double sweeperDuck = -6;
        const QString sweeperMode = db_->setting("sweeper_intro_only", "1");     // 1: csak intróra, különben önállóan; 0: mindig; 2: csak intróra, különben kimarad
        const bool sweeperIntroOnly = sweeperMode == "1";
        QVector<int> slotEntries;                // a folyó hely bekerült elemei (az átmenet beállításához)
        // mode: 0 = a Reklám oldal beállítása szerint (HARD, ha be van kapcsolva), 1 = hard, 2 = soft;
        // startSec: a blokk kezdete az órán belül (−1: a blokkhely perce).
        int jingleRun = 0;                       // ennyi jingle áll most egymás után
        auto addAdBlock = [&](const AdBlockPlan &b, int mode = 0, int startSec = -1, int softWindowMin = -1, int softEarlyMin = -1) {
            const int gid = db_->nextGroupId();
            const AdGroup &own = ads.group(b.group);
            const QString gname = own.blockTitle(hour.time().hour(), b.minute) + eter::foldMark(hour);
            bool first = true;
            auto put = [&](const Item &it, int campaign) {
                if (!it.id) return;
                if (base + (t + it.airMs()) / 1000 <= nowSecs) {      // már elmúlt
                    t += it.airMs();
                    return;
                }
                const bool hard = mode == 1 || (mode == 0 && own.hardFixed);
                const bool fix = first && (hard || mode == 2);
                const int at = std::clamp(startSec >= 0 ? startSec : b.minute * 60, 0, 3599);
                const Entry e = db_->addEntry(playlist, it.id, "scheduler", fix ? at : -1, gid, gname);
                if (e.id && campaign) db_->markAdEntry(e.id, campaign, base + at);   // a blokk tervezett kezdete (a késés határához)
                if (e.id && fix) {
                    ClockTrans tr;
                    tr.fixedMode = hard ? QStringLiteral("hard") : QStringLiteral("soft");
                    if (!hard) {                                    // a szlot saját soft ablaka
                        tr.softWindowMin = softWindowMin;
                        tr.softEarlyMin = softEarlyMin;
                    }
                    db_->setEntryTrans(e.id, tr);
                }
                first = false;
                t += it.airMs();
                ++result.entries;
            };
            put(adIntroOf(b), 0);
            for (const AdBlockPlan::Spot &sp : b.spots) put(db_->item(sp.itemId), sp.campaignId);
            put(adOutroOf(b), 0);
            jingleRun = 0;
            picker.prev = nullptr;                // a zenei folyam a blokk után újrakezdődik
            picker.flowRows[hourKey].push_back({nullptr, false});
            ++result.adBlocks;
        };
        // Jingle, liner, promó halmozódása: a kategória-helyekről legfeljebb ennyi kerül egymás után (0 = nincs szabály).
        // A fix elem, az óraséma konkrét eleme és a reklámblokk nem számít „kihagyhatónak”.
        const int jingleMax = std::clamp(db_->setting("rule_jingle_max", "0").toInt(), 0, 10);
        auto crowded = [&](const Item &it) { return jingleMax > 0 && it.kind == QLatin1String("jingle") && jingleRun >= jingleMax; };
        auto add = [&](const Item &it, int fixed) {
            // Reklámblokk: ha az elem nagyobbik fele már a blokkhely után szólna, a blokk elé kerül (a fix
            // időpontú elemet nem tolja el: a blokk utána jön).
            while (fixed < 0 && nextAd < adBlocks.size() && t + it.airMs() / 2 >= qint64(adBlocks[nextAd].minute) * 60000)
                addAdBlock(adBlocks[nextAd++]);
            // A már elmúlt időre (a folyó óra eleje) nem kerül be elem, csak az idő halad.
            if (base + (t + it.airMs()) / 1000 <= nowSecs) {
                t += it.airMs();
                pendingNote.clear();
                pendingSweeper = 0;
                return;
            }
            if (pendingSweeper) {
                // Sweeper: ráfektetve az előző elem és ez közti átmenetre (a mix pontnál indul), időt nem foglal.
                // „Kimarad” mód: csak zene elé, és csak olyan sweeper, amely teljes hosszában elfér az intró alatt.
                const Item *sw = nullptr;
                const bool skipMode = sweeperMode == "2";
                if (!skipMode || it.kind == QLatin1String("music")) {
                    if (skipMode) picker.only = [&it](const Item &x) { return Scheduler::sweeperInside(x, it); };
                    sw = picker.pick(pendingSweeper, base + t / 1000);
                    picker.only = nullptr;
                }
                if (sw) {
                    const Entry se = db_->addEntry(playlist, sw->id, "scheduler", -1);
                    // Ráfektetve csak akkor, ha a következő számnak van intrója, és a sweeper belefér (a zene az
                    // intró alatt szól, ének nincs); különben a sweeper önállóan, a szám elé kerül (időt foglal).
                    const bool over = !sweeperIntroOnly || Scheduler::sweeperFits(*sw, it);
                    if (se.id && !over) t += sw->airMs();
                    if (se.id) {
                        if (over) db_->setEntryOverlay(se.id, true, 0, sweeperDuck);
                        if (!pendingNote.isEmpty()) {
                            // A felirat a hely elé kerül: a sweeper fölé.
                            db_->setEntryNote(se.id, pendingNote);
                            pendingNote.clear();
                        }
                        picker.note(*sw, base + t / 1000);
                        picker.used(*sw, base + t / 1000);
                        ++result.entries;
                    }
                } else if (skipMode) {
                    ++result.sweepersSkipped;
                } else {
                    ++result.empty;
                }
                pendingSweeper = 0;
            }
            const Entry added = db_->addEntry(playlist, it.id, "scheduler", fixed);
            if (added.id) slotEntries << added.id;
            if (!pendingNote.isEmpty() && added.id) {
                db_->setEntryNote(added.id, pendingNote);
                pendingNote.clear();
            }
            picker.note(it, base + t / 1000);
            picker.used(it, base + t / 1000);
            jingleRun = it.kind == QLatin1String("jingle") ? jingleRun + 1 : 0;
            if (indexOf.contains(it.id)) {
                const Item *known = &picker.all.at(indexOf.value(it.id));
                picker.follow(*known);
                picker.flowRows[hourKey].push_back({known, false});
            } else if (it.kind != QLatin1String("music")) {
                picker.prev = nullptr;
                picker.flowRows[hourKey].push_back({nullptr, false});
            }
            t += it.airMs();
            ++result.entries;
        };
        // Töltelék: ha a kitöltés utolsó eleme jócskán túllógna a fix ponton (például 5 perces töltelék fél perc hiányra), a
        // sora töltelék lesz: csak a hiányt tölti ki, a fix pontnál kiúszik, és nem tolja el a listát.
        QSet<int> fillerEntries;
        const int softLate = std::clamp(db_->setting("soft_late_min", db_->setting("soft_window_min", "2")).toInt(), 0, 10);
        auto lateOf = [&](const ClockSlot &cs) -> qint64 {      // ennyi késés még rendben van a pontnál
            if (cs.trans.fixedMode != QLatin1String("soft")) return tolMs;
            return std::max<qint64>(tolMs, qint64(cs.trans.softWindowMin >= 0 ? cs.trans.softWindowMin : softLate) * 60000);
        };
        auto trimToFix = [&](qint64 untilMs) {
            if (slotEntries.isEmpty() || t <= untilMs + tolMs || adBefore(untilMs) > 0) return;
            qint64 late = -1;
            for (const ClockSlot &cs : slots_)
                if (cs.type != "ads" && cs.type != "note" && cs.fixedOffsetS >= 0 && qint64(cs.fixedOffsetS) * 1000 == untilMs) { late = lateOf(cs); break; }
                else if (cs.type == "ads" && untilMs < 3600000 && late < 0) late = -2;
            if (late == -2 && untilMs < 3600000) late = std::max<qint64>(tolMs, qint64(softLate) * 60000);     // reklámblokk
            if (untilMs >= 3600000) {
                // Az óra vége: csak ha a következő óra fix elemmel kezdődik.
                const QDateTime next = hour.addSecs(3600);
                late = -1;
                for (const ClockSlot &cs : db_->clockSlots(db_->clockAt(next))) {
                    if (cs.type == "note") continue;
                    if (cs.type != "ads" && cs.fixedOffsetS == 0) late = lateOf(cs);
                    break;
                }
            }
            if (late < 0 || t <= untilMs + late) return;
            ClockTrans tr;
            tr.filler = true;
            db_->setEntryTrans(slotEntries.last(), tr);
            db_->setEntryRot(slotEntries.last(), 0);           // a töltelék hossza számít: nem rotál
            fillerEntries.insert(slotEntries.last());
            t = untilMs;
        };
        const qint64 earlyMs = qint64(std::clamp(db_->setting("hard_early_s", "20").toInt(), 0, 60)) * 1000;
        auto fillUntil = [&](int category, qint64 untilMs, int eMin, int eMax, const ClockSlot *forSlot = nullptr) {
            // Kitöltés a határig: amíg sok idő van hátra, egyenként választ; az utolsó 1–3 elemet együtt, úgy, hogy
            // összesen a lehető legpontosabban (±tolerancia) érjenek a határhoz. Hosszú (például 6–8 perces) számoknál
            // így sem marad nagy csonkítás vagy üres idő a fix pont előtt.
            const qint64 avg = std::max<qint64>(60000, picker.averageMs(category));
            for (int guard = 0; guard < 5000 && t < untilMs; ++guard) {
                const qint64 left = untilMs - adBefore(untilMs) - t;
                // Elég közel: a fix pont pontosan jön, vagy ennyivel korábban is indulhat (egy csonka szám rosszabb lenne).
                if (left <= std::max(tolMs, earlyMs)) break;
                if (left <= 3 * avg + tolMs) {
                    const QVector<int> plan = picker.planFit(category, base + t / 1000, left, tolMs, eMin, eMax);
                    if (plan.isEmpty()) break;
                    const int before = slotEntries.size();
                    for (int i : plan) add(picker.all[i], -1);
                    if (slotEntries.size() > before) trimToFix(untilMs);
                    continue;                                   // ha még maradt idő (rövid elemek), újra tervez
                }
                const Item *it = picker.pick(forSlot ? chooseCat(*forSlot) : category, base + t / 1000, 0, eMin, eMax);
                if (!it && forSlot) it = picker.pick(category, base + t / 1000, 0, eMin, eMax);   // a beszórt kategória nem adott elemet
                if (!it || it->durationMs <= 0) break;
                add(*it, -1);
            }
        };

        // A fix pontok (ms az óra elejétől): a fix időpontú elemek és a nem üres reklámblokk elemek kezdete. A
        // visszaidőzített blokk a következő fix pontnál (vagy az óra végén) ér véget, ezért hátulról számoljuk.
        QVector<qint64> fixedMs(slots_.size(), -1);
        for (int s = slots_.size() - 1; s >= 0; --s) {
            const ClockSlot &cs = slots_[s];
            if (cs.type != "ads") {
                if (cs.fixedOffsetS >= 0 && cs.type != "note") fixedMs[s] = qint64(cs.fixedOffsetS) * 1000;
                continue;
            }
            const int idx = AdPlanner::nthOf(allBlocks, cs.adGroupId, cs.count);
            if (idx < 0 || idx >= allBlocks.size()) continue;
            const AdBlockPlan &b = allBlocks[idx];
            if (b.spots.isEmpty()) { fixedMs[s] = std::min<qint64>(qint64(b.minute) * 60000, 3599000); continue; }   // helyőrző: csak a felirat helye
            qint64 start = qint64(b.minute) * 60000;
            if (cs.backtime) {
                qint64 end = 3600000;
                for (int n = s + 1; n < slots_.size(); ++n)
                    if (fixedMs[n] >= 0) { end = fixedMs[n]; break; }
                start = std::max<qint64>(0, end - adBlockMs(b));
            }
            fixedMs[s] = std::min<qint64>(start, 3599000);
        }
        for (int s = 0; s < slots_.size(); ++s) {
            const ClockSlot &slot = slots_[s];
            qint64 nextFixed = 3600000;          // a következő fix pont (vagy az óra vége)
            for (int n = s + 1; n < slots_.size(); ++n)
                if (fixedMs[n] >= 0) { nextFixed = fixedMs[n]; break; }

            if (slot.type == "ads") {
                const int idx = AdPlanner::nthOf(allBlocks, slot.adGroupId, slot.count);
                if (idx < 0 || idx >= allBlocks.size()) { ++result.empty; continue; }    // ennyi blokkhely nincs ebben az órában
                const AdBlockPlan &b = allBlocks[idx];
                if (b.spots.isEmpty()) {
                    // Üres blokk: helyőrző felirat (nem szól, nem foglal időt). Kampánnyal újragenerálva megtelik.
                    const QString text = TR("%1 – üres (nincs kampány)").arg(ads.group(b.group).blockTitle(hour.time().hour(), b.minute));
                    // A helyőrző helyén az előtte lévő zene véget ér, a felirat a következő elem elé kerül.
                    if (fillCategory) fillUntil(fillCategory, fixedMs[s], fillMin, fillMax);
                    pendingNote = pendingNote.isEmpty() ? text : pendingNote + QStringLiteral("\n") + text;
                    // Az üres blokk helyén a zene folytatódik a következő fix pontig (a felirat az első elemre kerül).
                    if (fillCategory) fillUntil(fillCategory, nextFixed, fillMin, fillMax);
                    continue;
                }
                const qint64 startMs = fixedMs[s];
                if (fillCategory) fillUntil(fillCategory, startMs, fillMin, fillMax);
                t = std::max(t, startMs);
                pendingSweeper = 0;
                const int mode = slot.trans.fixedMode == QLatin1String("hard") ? 1 : slot.trans.fixedMode == QLatin1String("soft") ? 2 : 0;
                addAdBlock(b, mode, int(startMs / 1000), slot.trans.softWindowMin, slot.trans.softEarlyMin);
                continue;
            }

            if (slot.type == "note") {
                // Csak felirat: a következő elem elé kerül, nem szól és nem foglal időt.
                const QString text = slot.note.trimmed();
                if (!text.isEmpty()) pendingNote = pendingNote.isEmpty() ? text : pendingNote + QStringLiteral("\n") + text;
                continue;
            }
            int fixed = slot.fixedOffsetS;
            if (fixed >= 0) {
                // Ha a fix pontig még maradna üres idő, az előző kategóriából pótoljuk.
                if (fillCategory) fillUntil(fillCategory, qint64(fixed) * 1000, fillMin, fillMax);
                t = std::max(t, qint64(fixed) * 1000);
            }
            pendingSweeper = slot.sweeperCategoryId;  // a hely első eleme előtti átmenetre
            sweeperDuck = slot.sweeperDuckDb;
            slotEntries.clear();
            if (slot.type == "hooks") {
                // Hook-ajánló: a jingle-jei most dőlnek el; a hangja az adás előtt készül el, a tényleg utána jövő számokból.
                const qint64 when = base + t / 1000;
                auto source = [&](int src) -> Item {
                    if (src > 0) {
                        const Item it = db_->item(src);
                        return it.validAt(hour.addSecs(std::clamp<qint64>(t / 1000, 0, 3599))) ? it : Item();
                    }
                    const Item *it = src < 0 ? picker.pick(-src, when) : nullptr;
                    if (!it) return {};
                    picker.used(*it, when);
                    return *it;
                };
                if (when + 30 > nowSecs) {
                    HookPromo h;
                    h.count = slot.hookCount;
                    h.lenS = slot.hookLenS;
                    h.markedOnly = slot.hookMarkedOnly;
                    h.pick = slot.hookPick;
                    h.windowMin = slot.hookWindowMin;
                    h.skip = slot.hookSkip;
                    h.unique = slot.hookUnique;
                    const Item in = source(slot.hookIntro), fx = slot.hookCount > 1 ? source(slot.hookSfx) : Item(), out = source(slot.hookOutro);
                    h.introItem = in.id;
                    h.sfxItem = fx.id;
                    h.outroItem = out.id;
                    const Item promo = db_->item(db_->newHookPromo(h, hookEstimateMs(h.count, h.lenS, in, fx, out, db_->setting("hook_fade_ms", "250").toInt())));
                    if (promo.id) add(promo, fixed);
                    else ++result.empty;
                }
            } else if (slot.type == "item") {
                const Item it = db_->item(slot.itemId);
                const QDateTime slotAt = hour.addSecs(fixed >= 0 ? fixed : std::clamp<qint64>(t / 1000, 0, 3599));
                if (it.id && !(picker.repOf.contains(it.id) ? picker.rotations.anyUsable(it.cartNo, slotAt) : it.validAt(slotAt))) {
                    ++result.expired;
                    elog::warning(QStringLiteral("Ütemező"), TR("„%1” kimaradt %2-kor: lejárt vagy még nem érvényes.").arg(it.title, hour.toString(QStringLiteral("yyyy-MM-dd HH:00"))));
                } else if (it.id) {
                    add(picker.repOf.contains(it.id) ? picker.all.at(picker.current.value(it.cartNo)) : it, fixed);
                } else {
                    ++result.empty;
                }
            } else if (slot.type == "fill") {
                const qint64 before = t;
                fillUntil(slot.categoryId, nextFixed, slot.energyMin, slot.energyMax, &slot);
                if (t == before && picker.byCategory[slot.categoryId].isEmpty()) ++result.empty;
                fillCategory = slot.categoryId;
                fillMin = slot.energyMin;
                fillMax = slot.energyMax;
            } else {
                const qint64 slotAvg = std::max<qint64>(60000, picker.averageMs(slot.categoryId));
                for (int n = 0; n < std::max(1, slot.count); ++n) {
                    // „Legfeljebb ennyi, amennyi elfér”: a következő fix pont előtt megáll; az utolsó (legfeljebb 3,
                    // de a darabszámon belül maradó) elemet együtt választja, hogy a lehető legpontosabban érjen oda.
                    const qint64 left = nextFixed - adBefore(nextFixed) - t;
                    if (slot.upToFit && n > 0 && left <= tolMs) break;
                    const int remaining = std::max(1, slot.count) - n;
                    if (slot.upToFit && n > 0 && left <= std::min(remaining, 3) * slotAvg + tolMs) {
                        const int planCat = chooseCat(slot);
                        QVector<int> plan = picker.planFit(planCat, base + t / 1000, left, tolMs, slot.energyMin, slot.energyMax,
                                                           std::min(remaining, 3));
                        if (plan.isEmpty() && planCat != slot.categoryId)     // a választott kategóriából nincs: az alapból
                            plan = picker.planFit(slot.categoryId, base + t / 1000, left, tolMs, slot.energyMin, slot.energyMax,
                                                  std::min(remaining, 3));
                        for (int i : plan)
                            if (picker.all[i].airMs() <= left + tolMs || plan.size() > 1) add(picker.all[i], -1);
                        break;
                    }
                    const int pickCat = chooseCat(slot);
                    const Item *it = picker.pick(pickCat, base + t / 1000, slot.upToFit && left < 480000 ? left : 0,
                                                 slot.energyMin, slot.energyMax);
                    if (!it && pickCat != slot.categoryId)           // a választott kategóriából nincs elem: az alapból
                        it = picker.pick(slot.categoryId, base + t / 1000, slot.upToFit && left < 480000 ? left : 0,
                                         slot.energyMin, slot.energyMax);
                    if (!it) { ++result.empty; break; }
                    if (slot.upToFit && n > 0 && it->airMs() > left + tolMs) break;
                    if (fixed < 0 && crowded(*it)) {          // már elég jingle szólt egymás után
                        ++result.crowded;
                        break;
                    }
                    add(*it, n == 0 ? fixed : -1);
                }
                if (slot.kind == "music") {
                    fillCategory = slot.categoryId;
                    fillMin = slot.energyMin;
                    fillMax = slot.energyMax;
                }
            }
            if (!slot.trans.isPlain() && !slotEntries.isEmpty()) {
                // Az átmenet: a belépés a hely első elemére, a kilépés az utolsóra kerül.
                if (slotEntries.size() == 1) {
                    ClockTrans one = slot.trans;
                    one.filler = fillerEntries.contains(slotEntries.first());
                    db_->setEntryTrans(slotEntries.first(), one);
                } else {
                    ClockTrans first = slot.trans, last = slot.trans;
                    first.out = QStringLiteral("auto");
                    last.in = QStringLiteral("auto");
                    last.fixedMode.clear();       // a fix idő az első elemé
                    last.filler = fillerEntries.contains(slotEntries.last());
                    if (!first.isPlain()) db_->setEntryTrans(slotEntries.first(), first);
                    if (!last.isPlain()) db_->setEntryTrans(slotEntries.last(), last);
                    ClockTrans mid;                // a kihagyhatóság a hely minden elemére érvényes
                    mid.drop = slot.trans.drop;
                    if (mid.drop)
                        for (int k = 1; k + 1 < slotEntries.size(); ++k) db_->setEntryTrans(slotEntries[k], mid);
                }
            }
            slotEntries.clear();
        }
        pendingSweeper = 0;
        while (nextAd < adBlocks.size()) addAdBlock(adBlocks[nextAd++]);   // az óra végén maradt blokkok
        db_->markGenerated(playlist, clockId);
        ++result.hours;
    }
    ads.commitRotation();
    result.adUnplaced = ads.unplaced();
    for (const QDateTime &hour : std::as_const(hours)) settleLocks(keyOf(hour));
    db_->endBatch();
    return result;
}

qint64 Scheduler::hookEstimateMs(int count, int lenS, const Item &intro, const Item &sfx, const Item &outro, int fadeMs)
{
    auto len = [](const Item &it) { return it.id ? it.airMs() : 0; };
    // Ami egy hook után jön, a kiúszása alatt indul.
    const int overlaps = std::max(0, outro.id ? count : count - 1);
    return len(intro) + len(outro) + qint64(count) * lenS * 1000 + qint64(std::max(0, count - 1)) * len(sfx) - qint64(overlaps) * std::clamp(fadeMs, 50, 2000);
}

QVector<int> Scheduler::daypartStarts(Database *db)
{
    QVector<int> out;
    for (const QString &p : db->setting("daypart_starts", "0,6,10,15,19").split(QLatin1Char(','))) out << p.trimmed().toInt();
    if (out.size() != kDayparts) out = {0, 6, 10, 15, 19};
    out[0] = 0;
    for (int i = 1; i < kDayparts; ++i) out[i] = std::clamp(out[i], out[i - 1], 24);
    return out;
}

int Scheduler::daypartOf(int hour, const QVector<int> &starts)
{
    int part = 0;
    for (int i = 0; i < starts.size(); ++i)
        if (hour >= starts[i]) part = i;
    return part;
}

QString Scheduler::daypartName(int part)
{
    switch (part) {
    case 0: return TR("Éjjel");
    case 1: return TR("Reggel");
    case 2: return TR("Napközben");
    case 3: return TR("Délután");
    default: return TR("Este");
    }
}

QString Scheduler::energyName(int energy)
{
    switch (energy) {
    case 1: return TR("1 – nagyon nyugodt");
    case 2: return TR("2 – nyugodt");
    case 3: return TR("3 – közepes");
    case 4: return TR("4 – lendületes");
    case 5: return TR("5 – nagyon pörgős");
    default: return TR("nincs megadva");
    }
}
