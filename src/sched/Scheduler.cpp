#include "Scheduler.h"
#include "AdPlanner.h"
#include "i18n.h"
#include "sched/ExternalPlaylist.h"
#include "core/ArtistSplit.h"
#include "core/MusicKey.h"
#include "core/Vocal.h"

#include <QRandomGenerator>
#include <random>
#include <algorithm>
#include <limits>

namespace {

struct Picker {
    QVector<Item> all;
    QHash<int, QVector<int>> byCategory;        // kategória → indexek
    QHash<int, qint64> itemLast;                // elem → utolsó (tényleges vagy tervezett) kezdés
    QHash<QString, qint64> artistLast;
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
    QString genreType;                          // az utolsó megadott műfaj (kisbetűvel) és hányszor jött egymás után
    int genreRun = 0;

    void note(const Item &it, qint64 at)
    {
        itemLast[it.id] = std::max(itemLast.value(it.id, 0), at);
        for (const QString &a : namesOf(it)) artistLast[a] = std::max(artistLast.value(a, 0), at);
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
        if (const QString g = Scheduler::genreKey(it); !g.isEmpty()) {
            genreRun = g == genreType ? genreRun + 1 : 1;
            genreType = g;
        }
    }

    qint64 lastOf(const Item &it) const { return itemLast.value(it.id, 0); }

    // A jelöltek sorba állítása az utolsó használat szerint (a legrégebbi elöl, az azonosak között véletlenül).
    // Csak az első `head` helyet rendezi: ha sorted < 0, az első `head` sorrendben áll; különben az első `head` a
    // legrégebbiek halmaza, és azon belül az első `sorted` a legrégebbiek halmaza (a sorrendjük nem számít).
    // A kulcsokat egyszer számolja ki (a rendezés közben nem keres a hash-táblában).
    void oldestFirst(QVector<int> &ok, int head, int sorted) const
    {
        if (ok.size() < 2 || head <= 0) return;
        struct Key { qint64 last; quint32 r; int i; };
        std::vector<Key> keys;
        keys.reserve(size_t(ok.size()));
        for (int i : ok) keys.push_back({lastOf(all[i]), quint32(rng()), i});
        auto less = [](const Key &a, const Key &b) { return a.last != b.last ? a.last < b.last : a.r < b.r; };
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
        const qint64 li = itemLast.value(it.id, 0);
        if (li && std::llabs(at - li) < titleGap) return false;
        for (const QString &a : namesOf(it)) {
            const qint64 la = artistLast.value(a, 0);
            if (la && std::llabs(at - la) < artistGap) return false;
        }
        return true;
    }

    bool flows(const Item &it) const
    {
        if (it.kind != QLatin1String("music")) return true;
        if (slowMax > 0 && it.energy > 0 && it.energy <= 2 && slowRun >= slowMax) return false;
        if (vocalMax > 0 && vocal::counts(it.vocal) && it.vocal == vocalType && vocalRun >= vocalMax) return false;
        if (genreMax > 0 && genreRun >= genreMax && Scheduler::genreKey(it) == genreType && !genreType.isEmpty()) return false;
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

    bool inDaypart(const Item &it) const { return it.dayparts == 0 || daypart < 0 || (it.dayparts & (1 << daypart)); }

    // Elem választása a kategóriából a tervezett `at` időpontra. bestFitMs > 0: a hátralévő időhöz
    // legjobban illő hosszúságút keresi (óra végi kitöltéshez). energyMin/Max: a hely energiasávja (0 = nincs).
    // Előbb minden szabály szerint; ha így nincs jelölt, sorban lazít: a folyam szabályai, az energiasáv, az ismétlés,
    // végül a napszak. nullptr, ha a kategória üres.
    const Item *pick(int categoryId, qint64 at, qint64 bestFitMs = 0, int energyMin = 0, int energyMax = 0)
    {
        const QVector<int> &pool = byCategory[categoryId];
        if (pool.isEmpty()) return nullptr;
        QVector<int> ok;
        bool relaxed = false;
        int used = 0;
        for (int level = 0; level < 5 && ok.isEmpty(); ++level) {
            used = level;
            for (int i : pool) {
                const Item &it = all[i];
                if (level < 4 && !inDaypart(it)) continue;
                if (level < 3 && !separated(it, at)) continue;
                if (level < 2 && !inBand(it, energyMin, energyMax)) continue;
                if (level < 1 && !flows(it)) continue;
                ok << i;
            }
            if (ok.isEmpty()) relaxed = true;
        }
        if (relaxed && result) result->noteRelaxed(used);
        // Legrégebben használt elöl; az azonosak között véletlen sorrend. Nagy kategóriánál nem rendezi az egészet:
        // csak a legrégebben szólt kétharmadot választja le, azon belül a harmadot (a választáshoz ennyi kell).
        int take = relaxed ? 1 : std::max<int>(1, (ok.size() + 2) / 3);
        oldestFirst(ok, std::min<int>(ok.size(), take * 2), take);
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
        QVector<int> ok;
        int used = 0;
        for (int level = 0; level < 5 && ok.size() < 3; ++level) {
            ok.clear();
            used = level;
            for (int i : pool) {
                const Item &it = all[i];
                if (it.airMs() <= 0) continue;
                if (level < 4 && !inDaypart(it)) continue;
                if (level < 3 && !separated(it, at)) continue;
                if (level < 2 && !inBand(it, energyMin, energyMax)) continue;
                if (level < 1 && !flows(it)) continue;
                ok << i;
            }
        }
        if (used > 0 && result && !ok.isEmpty()) result->noteRelaxed(used);
        if (ok.isEmpty()) return {};
        oldestFirst(ok, std::min<int>(ok.size(), 60), -1);   // a legrégebben szólt 60, sorrendben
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
                int vType = vocalType, vRun = vocalRun, sRun = slowRun, gRun = genreRun;
                QString gType = genreType;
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
                    if (genreMax > 0) {
                        if (const QString g = Scheduler::genreKey(it); !g.isEmpty()) {
                            gRun = g == gType ? gRun + 1 : 1;
                            gType = g;
                            if (gRun > genreMax) { cost += 2; ++hard; }
                        }
                    }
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
    int vType = 0, vRun = 0, gRun = 0;
    QString gType;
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
        if (const QString g = genreKey(e.item); !g.isEmpty()) {
            gRun = g == gType ? gRun + 1 : 1;
            gType = g;
            ++st.genreKnown;
            if (genreMax <= 0 || gRun <= genreMax) ++st.genreOk;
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

GenerateResult Scheduler::generate(const QDateTime &from, int hours, bool replace)
{
    if (!db_->hasWeekGrid() && !(ext_ && ext_->enabled())) return {};
    const QDateTime start(from.date(), QTime(from.time().hour(), 0));
    if (replace) db_->deleteSchedulerEntriesFrom(keyOf(start));
    QVector<QDateTime> list;
    for (int h = 0; h < hours; ++h) list << start.addSecs(qint64(h) * 3600);
    return generateHours(list, from, false);
}

GenerateResult Scheduler::generateHours(QVector<QDateTime> hours, const QDateTime &now, bool replace)
{
    GenerateResult result;
    const bool extOn = ext_ && ext_->enabled();
    const int extClock = ext_ ? ExternalPlaylists::clockId(db_) : 0;
    if (!db_->hasWeekGrid() && !extOn) return result;
    // Óra elejére kerekítve, időrendben, ismétlés és a már elmúlt órák nélkül.
    for (QDateTime &h : hours) h = QDateTime(h.date(), QTime(h.time().hour(), 0));
    std::sort(hours.begin(), hours.end());
    hours.erase(std::unique(hours.begin(), hours.end()), hours.end());
    const QDateTime thisHour(now.date(), QTime(now.time().hour(), 0));
    hours.erase(std::remove_if(hours.begin(), hours.end(), [&](const QDateTime &h) { return h < thisHour; }), hours.end());
    if (replace) {
        db_->beginBatch();
        for (const QDateTime &h : hours) db_->deleteSchedulerEntriesAt(keyOf(h));
        db_->endBatch();
    }

    // Előbb megnézi, van-e egyáltalán elkészítendő óra: a percenkénti ellenőrzésnél többnyire minden kész, és akkor a
    // választó felépítése (a teljes hangtár átnézése) fölösleges munka volna a főszálon.
    if (!replace) {
        bool work = false;
        for (const QDateTime &hour : std::as_const(hours)) {
            const int clockId = db_->clockAt(hour.date(), hour.time().hour());
            if (!clockId && !extOn) continue;
            const int playlist = db_->playlistFor(hour.date(), hour.time().hour());
            if (db_->playlistGenerated(playlist) && (hour <= thisHour || db_->playlistEntryCount(playlist) > 0)) continue;
            work = true;
            break;
        }
        if (!work) {
            for (const QDateTime &hour : std::as_const(hours)) {
                if (!db_->clockAt(hour.date(), hour.time().hour()) && !extOn) ++result.noClock;
                else ++result.alreadyDone;
            }
            return result;
        }
    }

    Picker picker;
    picker.result = &result;
    picker.all = db_->items();
    picker.artistGap = db_->setting("artist_separation_min", "90").toLongLong() * 60;
    picker.titleGap = db_->setting("title_separation_min", "240").toLongLong() * 60;
    picker.artistSeparators = db_->setting("artist_separators", artists::defaultSeparators());
    picker.artistGroups = db_->setting("artist_groups", "");
    picker.slowMax = db_->setting("rule_slow_max", "0").toInt();
    picker.energyJump = db_->setting("rule_energy_jump", "0").toInt();
    picker.bpmJumpPct = db_->setting("rule_bpm_jump_pct", "0").toInt();
    picker.keyRule = std::clamp(db_->setting("rule_key", "0").toInt(), 0, 2);
    picker.vocalMax = std::clamp(db_->setting("rule_vocal_max", "0").toInt(), 0, 20);
    picker.genreMax = std::clamp(db_->setting("rule_genre_max", "0").toInt(), 0, 20);
    const qint64 tolMs = std::clamp(db_->setting("fill_tolerance_s", "15").toLongLong(), 0LL, 120LL) * 1000;
    const QVector<int> starts = daypartStarts(db_);
    const QHash<int, int> catParents = db_->categoryParents();
    for (int i = 0; i < picker.all.size(); ++i) {
        const Item &it = picker.all[i];
        // Kikapcsolt elem, vagy aminek nincs lejátszható hossza (sérült fájl): nem kerül be. (Élő stream: a tervezett hossza.)
        const bool playable = it.enabled && (it.durationMs > 0 || it.path.contains(QLatin1String("://")));
        if (playable && !unavailable_.contains(it.id)) {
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
        }
        if (it.lastPlayedAt > 0) picker.note(it, it.lastPlayedAt);
    }
    // A már sorban álló elemek is számítanak az ismétlési szabálynál.
    {
        QHash<int, qint64> offset;               // óra → eddigi hossz
        for (const Entry &e : db_->pendingEntries()) {
            const QDate d = QDate::fromString(QString::number(e.playlistKey / 100), "yyyyMMdd");
            const qint64 base = QDateTime(d, QTime(e.playlistKey % 100, 0)).toSecsSinceEpoch();
            picker.note(e.item, base + offset[e.playlistKey] / 1000);
            if (!e.overlay) offset[e.playlistKey] += e.item.airMs();   // a ráfektetett elem nem foglal időt
        }
    }
    // A folyam szabályai a legutolsó, már sorban álló zenei elemtől folytatódnak.
    QHash<int, int> indexOf;
    for (int i = 0; i < picker.all.size(); ++i) indexOf.insert(picker.all[i].id, i);
    for (const Entry &e : db_->pendingEntries())
        if (indexOf.contains(e.item.id)) picker.follow(picker.all[indexOf.value(e.item.id)], e.overlay);
        else if (!e.overlay && e.item.kind != QLatin1String("music")) picker.prev = nullptr;

    const qint64 nowSecs = now.toSecsSinceEpoch();
    QString pendingNote;                         // „Jegyzet” elem: a következő betett elem elé kerül felirat
    db_->beginBatch();
    AdPlanner ads(db_);
    const AdSettings &adSet = ads.settings();
    const Item adIntro = adSet.introItem ? db_->item(adSet.introItem) : Item();
    const Item adOutro = adSet.outroItem ? db_->item(adSet.outroItem) : Item();
    for (const QDateTime &hour : std::as_const(hours)) {
        int clockId = db_->clockAt(hour.date(), hour.time().hour());   // a napra érvényes heti rácsból
        // „Külső playlist” óra (vagy séma nélküli óra, ha a figyelt mappa be van kapcsolva): a fájlból készül.
        const bool extHour = (extClock && clockId == extClock) || (extOn && !clockId);
        if (!clockId && !extHour) {
            ++result.noClock;
            continue;
        }
        const int playlist = db_->playlistFor(hour.date(), hour.time().hour());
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
        QVector<ClockSlot> slots_ = db_->clockSlots(clockId);
        for (ClockSlot &cs : slots_)          // „csak a saját elemei”: a kategória saját készlete (−azonosító)
            if (cs.ownOnly && cs.categoryId > 0 && (cs.type == "category" || cs.type == "fill")) cs.categoryId = -cs.categoryId;
        if (slots_.isEmpty()) continue;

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
        pendingNote.clear();
        const qint64 base = hour.toSecsSinceEpoch();
        picker.daypart = daypartOf(hour.time().hour(), starts);
        // Reklámblokkok (Reklám: kampányok és blokkhelyek): a blokkhely percéhez legközelebbi két elem közé kerülnek.
        // Az óraséma „Reklámblokk” elemei a blokkhelyek sorszáma szerint (1., 2. …) foglalják le a blokkjaikat; ami nincs
        // lefoglalva (és nem üres), az a régi módon, a legközelebbi két elem közé kerül.
        const QVector<AdBlockPlan> allBlocks = ads.planHour(hour, unavailable_, true);
        QSet<int> claimedAds;
        for (const ClockSlot &cs : slots_)
            if (cs.type == "ads") claimedAds.insert(cs.count - 1);
        QVector<AdBlockPlan> adBlocks;
        for (int k = 0; k < allBlocks.size(); ++k)
            if (!claimedAds.contains(k) && !allBlocks[k].spots.isEmpty()) adBlocks.push_back(allBlocks[k]);
        int nextAd = 0;
        auto adBlockMs = [&](const AdBlockPlan &b) {
            return b.lengthMs() + (adIntro.id ? adIntro.airMs() : 0) + (adOutro.id ? adOutro.airMs() : 0);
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
        const bool sweeperIntroOnly = db_->setting("sweeper_intro_only", "1") == "1";
        QVector<int> slotEntries;                // a folyó hely bekerült elemei (az átmenet beállításához)
        // mode: 0 = a Reklám oldal beállítása szerint (HARD, ha be van kapcsolva), 1 = hard, 2 = soft;
        // startSec: a blokk kezdete az órán belül (−1: a blokkhely perce).
        auto addAdBlock = [&](const AdBlockPlan &b, int mode = 0, int startSec = -1, int softWindowMin = -1, int softEarlyMin = -1) {
            const int gid = db_->nextGroupId();
            const QString gname = TR("REKLÁMBLOKK %1:%2").arg(hour.time().hour()).arg(b.minute, 2, 10, QLatin1Char('0'));
            bool first = true;
            auto put = [&](const Item &it, int campaign) {
                if (!it.id) return;
                if (base + (t + it.airMs()) / 1000 <= nowSecs) {      // már elmúlt
                    t += it.airMs();
                    return;
                }
                const bool hard = mode == 1 || (mode == 0 && adSet.hardFixed);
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
            put(adIntro, 0);
            for (const AdBlockPlan::Spot &sp : b.spots) put(db_->item(sp.itemId), sp.campaignId);
            put(adOutro, 0);
            picker.prev = nullptr;                // a zenei folyam a blokk után újrakezdődik
            ++result.adBlocks;
        };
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
                if (const Item *sw = picker.pick(pendingSweeper, base + t / 1000)) {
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
                        ++result.entries;
                    }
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
            if (indexOf.contains(it.id)) picker.follow(picker.all[indexOf.value(it.id)]);
            else if (it.kind != QLatin1String("music")) picker.prev = nullptr;
            t += it.airMs();
            ++result.entries;
        };
        auto fillUntil = [&](int category, qint64 untilMs, int eMin, int eMax, const ClockSlot *forSlot = nullptr) {
            // Kitöltés a határig: amíg sok idő van hátra, egyenként választ; az utolsó 1–3 elemet együtt, úgy, hogy
            // összesen a lehető legpontosabban (±tolerancia) érjenek a határhoz. Hosszú (például 6–8 perces) számoknál
            // így sem marad nagy csonkítás vagy üres idő a fix pont előtt.
            const qint64 avg = std::max<qint64>(60000, picker.averageMs(category));
            for (int guard = 0; guard < 5000 && t < untilMs; ++guard) {
                const qint64 left = untilMs - adBefore(untilMs) - t;
                if (left <= tolMs) break;                       // elég közel: a fix pont pontosan jön
                if (left <= 3 * avg + tolMs) {
                    const QVector<int> plan = picker.planFit(category, base + t / 1000, left, tolMs, eMin, eMax);
                    if (plan.isEmpty()) break;
                    for (int i : plan) add(picker.all[i], -1);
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
            const int idx = cs.count - 1;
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
                const int idx = slot.count - 1;
                if (idx < 0 || idx >= allBlocks.size()) { ++result.empty; continue; }    // ennyi blokkhely nincs ebben az órában
                const AdBlockPlan &b = allBlocks[idx];
                if (b.spots.isEmpty()) {
                    // Üres blokk: helyőrző felirat (nem szól, nem foglal időt). Kampánnyal újragenerálva megtelik.
                    const QString text = TR("REKLÁMBLOKK %1:%2 – üres (nincs kampány)").arg(hour.time().hour()).arg(b.minute, 2, 10, QLatin1Char('0'));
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
            if (slot.type == "item") {
                const Item it = db_->item(slot.itemId);
                if (it.id) add(it, fixed);
                else ++result.empty;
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
                    add(*it, n == 0 ? fixed : -1);
                }
                if (slot.kind == "music") {
                    fillCategory = slot.categoryId;
                    fillMin = slot.energyMin;
                    fillMax = slot.energyMax;
                }
            }
            if ((!slot.trans.isAuto() || !slot.trans.fixedMode.isEmpty()) && !slotEntries.isEmpty()) {
                // Az átmenet: a belépés a hely első elemére, a kilépés az utolsóra kerül.
                if (slotEntries.size() == 1) {
                    db_->setEntryTrans(slotEntries.first(), slot.trans);
                } else {
                    ClockTrans first = slot.trans, last = slot.trans;
                    first.out = QStringLiteral("auto");
                    last.in = QStringLiteral("auto");
                    last.fixedMode.clear();       // a fix idő az első elemé
                    if (!first.isAuto() || !first.fixedMode.isEmpty()) db_->setEntryTrans(slotEntries.first(), first);
                    if (!last.isAuto()) db_->setEntryTrans(slotEntries.last(), last);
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
    db_->endBatch();
    return result;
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
