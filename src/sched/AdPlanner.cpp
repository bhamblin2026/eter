#include "AdPlanner.h"
#include "Scheduler.h"

#include <QRandomGenerator>

#include <algorithm>
#include <cmath>

QVector<AdFill> AdFill::parse(const QString &s)
{
    QVector<AdFill> out;
    for (const QString &part : s.split(QLatin1Char(','), Qt::SkipEmptyParts)) {
        const AdFill f{part.section(QLatin1Char(':'), 0, 0).toInt(), std::max(0, part.section(QLatin1Char(':'), 1, 1).toInt())};
        if (f.categoryId > 0) out << f;
    }
    return out;
}

QString AdFill::write(const QVector<AdFill> &l)
{
    QStringList out;
    for (const AdFill &f : l) out << QStringLiteral("%1:%2").arg(f.categoryId).arg(f.maxPerBlock);
    return out.join(QLatin1Char(','));
}

AdSettings AdSettings::load(Database *db)
{
    AdSettings s;
    s.maxBlockS = std::max(15, db->setting("ad_block_max_s", "180").toInt());
    s.maxSpots = std::max(1, db->setting("ad_block_max_n", "6").toInt());
    s.introItem = db->setting("ad_block_intro", "0").toInt();
    s.outroItem = db->setting("ad_block_outro", "0").toInt();
    s.onePerClient = db->setting("ad_one_per_client", "1") == QLatin1String("1");
    s.onePerSector = db->setting("ad_one_per_sector", "1") == QLatin1String("1");
    s.carry = db->setting("ad_carry", "1") == QLatin1String("1");
    s.hardFixed = db->setting("ad_block_hard", "0") == QLatin1String("1");
    s.maxDelayMin = std::max(0, db->setting("ad_max_delay_min", "0").toInt());
    return s;
}

void AdSettings::save(Database *db) const
{
    db->setSetting("ad_block_max_s", QString::number(maxBlockS));
    db->setSetting("ad_block_max_n", QString::number(maxSpots));
    db->setSetting("ad_block_intro", QString::number(introItem));
    db->setSetting("ad_block_outro", QString::number(outroItem));
    db->setSetting("ad_one_per_client", onePerClient ? "1" : "0");
    db->setSetting("ad_one_per_sector", onePerSector ? "1" : "0");
    db->setSetting("ad_carry", carry ? "1" : "0");
    db->setSetting("ad_block_hard", hardFixed ? "1" : "0");
    db->setSetting("ad_max_delay_min", QString::number(maxDelayMin));
}

AdPlanner::AdPlanner(Database *db) : db_(db), set_(AdSettings::load(db))
{
    groups_ = db->adGroups();
    camps_ = db->adCampaigns();
    for (const AdCampaign &c : std::as_const(camps_)) {
        rot_.insert(c.id, c.rot);
        for (int id : c.spots)
            if (!items_.contains(id)) items_.insert(id, db->item(id));
    }
    // Kategóriából válogató kampány: a kategória és az alkategóriái elemei (a további kategóriák szerint is), minden generáláskor frissen,
    // így az új epizód magától sorra kerül.
    auto loadPool = [&](int category) {
        if (!category || pools_.contains(category)) return;
        QVector<int> &pool = pools_[category];
        for (const Item &it : db->branchItems(category)) {
            if (!it.enabled || (it.durationMs <= 0 && !it.path.contains(QLatin1String("://")))) continue;
            pool << it.id;
            items_.insert(it.id, it);
        }
    };
    for (const AdCampaign &c : std::as_const(camps_))
        if (c.enabled) loadPool(c.categoryId);
    // A töltőforrások kategóriái is (saját promók, közérdekű közlemények, állomásjelzések).
    for (const AdGroup &g : std::as_const(groups_))
        if (g.fill && g.targetS > 0)
            for (const AdFill &f : AdFill::parse(g.fillSources)) loadPool(f.categoryId);
    if (!pools_.isEmpty()) {
        dayparts_ = Scheduler::daypartStarts(db);
        for (auto it = items_.cbegin(); it != items_.cend(); ++it)
            if (it->lastPlayedAt > 0) uses_[it.key()] << it->lastPlayedAt;
        QHash<int, qint64> offset;
        for (const Entry &e : db->pendingEntries()) {
            if (items_.contains(e.item.id)) uses_[e.item.id] << eter::keyStart(e.playlistKey).toSecsSinceEpoch() + offset[e.playlistKey] / 1000;
            if (!e.overlay) offset[e.playlistKey] += e.item.airMs();
        }
    }
    // Rotáló szám több változata egy kampányban: egy spot; hogy melyik változat szól, azt a rotáció dönti el.
    rotations_ = cartrot::Rotations(db);
    if (rotations_.isEmpty()) return;
    rotations_.setWaiting(db->pendingEntries());
    auto oneOfEach = [this](QVector<int> &ids) {
        QSet<int> seen;
        ids.removeIf([&](int id) {
            const cartrot::Cart *r = rotations_.cartOf(items_.value(id));
            if (!r || !r->set.on()) return false;
            if (seen.contains(r->no)) return true;
            seen.insert(r->no);
            return false;
        });
    };
    for (AdCampaign &c : camps_) oneOfEach(c.spots);
    for (QVector<int> &pool : pools_) oneOfEach(pool);
}

// Az ütemező elvével: a legrégebben szólt harmadból véletlenül (ami még nem szólt, az elöl); előbb a napszaknak és a saját pihenőidejének
// megfelelők. Ha a választott most nem használható (lejárt, hiányzó fájl), a sorban következő jön.
QVector<int> AdPlanner::poolOrder(const AdCampaign &c, const QDateTime &at) const
{
    struct Key { int level; qint64 away; quint32 r; int id; };
    QVector<Key> keys;
    const qint64 t = at.toSecsSinceEpoch();
    const int day = Item::dayKey(at.date()), minute = at.time().hour() * 60 + at.time().minute(), part = Scheduler::daypartOf(at.time().hour(), dayparts_);
    auto *rng = QRandomGenerator::global();
    for (int id : pools_.value(c.categoryId)) {
        const Item it = items_.value(id);
        const bool rotating = rotations_.cartOf(it) && rotations_.cartOf(it)->set.on();
        qint64 away = std::numeric_limits<qint64>::max();
        for (qint64 u : uses_.value(id)) away = std::min(away, std::llabs(u - t));
        int level = 0;
        if (!rotating && it.dayparts && !(it.dayparts & (1 << part))) level = 2;
        else if (away < qint64(it.restHours) * 3600) level = 1;
        if (!rotating && !it.validAt(day, minute)) level = 3;            // a blokk percében még érvényes lehet: a sor végén marad
        keys << Key{level, away, rng->generate(), id};
    }
    std::sort(keys.begin(), keys.end(), [](const Key &a, const Key &b) {
        if (a.level != b.level) return a.level < b.level;
        return a.away != b.away ? a.away > b.away : a.r < b.r;
    });
    QVector<int> out;
    if (keys.isEmpty()) return out;
    const int best = int(std::count_if(keys.cbegin(), keys.cend(), [&](const Key &k) { return k.level == keys.first().level; }));
    const int pick = rng->bounded(std::max(1, (best + 2) / 3));
    out << keys[pick].id;
    for (int k = 0; k < keys.size(); ++k)
        if (k != pick) out << keys[k].id;
    return out;
}

const AdGroup &AdPlanner::group(int id) const
{
    for (const AdGroup &g : groups_)
        if (g.id == id) return g;
    return groups_.first();
}

int AdPlanner::nthOf(const QVector<AdBlockPlan> &blocks, int group, int n)
{
    for (int k = 0; k < blocks.size(); ++k)
        if (blocks[k].group == group && --n == 0) return k;
    return -1;
}

void AdPlanner::commitRotation()
{
    for (const AdCampaign &c : std::as_const(camps_))
        if (rot_.value(c.id) != c.rot) db_->setAdCampaignRot(c.id, rot_.value(c.id));
}

QVector<AdBlockPlan> AdPlanner::planHour(const QDateTime &hour, const QSet<int> &unavailable, bool keepEmpty, bool withSpots)
{
    QVector<AdBlockPlan> blocks;
    const QDate day = hour.date();
    const int h = hour.time().hour();
    for (const AdPlace &p : db_->adPlaceListAt(day, h)) blocks.push_back(AdBlockPlan{p.minute, p.group, {}});
    if (!withSpots) return keepEmpty ? blocks : QVector<AdBlockPlan>{};
    // A tavaszi óraátállításkor kimaradó óra adásai: fele az előtte, fele az utána lévő órába (ahol van blokkhely).
    int moved = -1;                         // a kimaradó óra, ha ennek az órának jut belőle
    bool before = false;
    QSet<int> both;                         // ezeknek a csoportoknak a másik szomszédos órában is van helyük
    if (eter::dayHours(day) < 24 && eter::shiftRules().springAds) {
        for (int g : {h + 1, h - 1})
            if (g >= 0 && g < 24 && !eter::slotExists(day, g)) {
                moved = g;
                before = g > h;
                const int other = before ? g + 1 : g - 1;
                if (other >= 0 && other < 24 && eter::slotExists(day, other))
                    for (const AdPlace &p : db_->adPlaceListAt(day, other)) both.insert(p.group);
            }
    }
    struct Want { const AdCampaign *c; int block; };
    QVector<Want> wants;
    for (const AdCampaign &c : std::as_const(camps_)) {
        if (!c.activeOn(day)) continue;
        int n = c.at(day.dayOfWeek() - 1, h);
        // Csak a saját csoportja blokkjai jöhetnek szóba, akkor is, ha azok megteltek, a többi pedig üres.
        QVector<int> own;
        for (int k = 0; k < blocks.size(); ++k)
            if (blocks[k].group == c.groupId) own << k;
        if (moved >= 0 && !own.isEmpty()) {
            const int m = c.at(day.dayOfWeek() - 1, moved);
            n += !both.contains(c.groupId) ? m : before ? m / 2 : m - m / 2;
        }
        if (n <= 0) continue;
        if (own.isEmpty()) {
            unplaced_ += n;
            continue;
        }
        // Egyenletesen a blokkhelyek között; egy kampány egy blokkba legfeljebb egyszer (nincs minimális távolság).
        const int P = int(own.size());
        QVector<bool> used(P, false);
        int placed = 0;
        for (int i = 0; i < n; ++i) {
            const int pick = std::min(P - 1, int(std::floor((i + 0.5) * P / n)));
            // Ha több adás kell, mint ahány blokk: a megmaradt blokkok közül a legközelebbi szabad.
            int k = -1;
            for (int j = 0; j < P && k < 0; ++j) {
                const int c2 = (pick + j) % P;
                if (!used[c2]) k = c2;
            }
            if (k < 0) continue;
            used[k] = true;
            wants.push_back(Want{&c, own[k]});
            ++placed;
        }
        unplaced_ += n - placed;
    }
    // A spotok kiválasztása (forgatva) és blokkba rendezése: előbb az „első”, aztán a „bárhol”, végül az „utolsó”.
    std::stable_sort(wants.begin(), wants.end(), [](const Want &a, const Want &b) {
        auto rank = [](int p) { return p == 1 ? 0 : p == 2 ? 2 : 1; };
        return rank(a.c->position) < rank(b.c->position);
    });
    rotations_.advanceTo(eter::keyOf(hour));
    QVector<QSet<QString>> clients(blocks.size()), sectors(blocks.size());
    QVector<QSet<int>> campsIn(blocks.size());
    const int airDay = Item::dayKey(hour.date());
    for (const Want &w : std::as_const(wants)) {
        const AdCampaign &c = *w.c;
        int spot = 0;
        int drawn = 0;                      // a kategóriából választott elem (a rotáló számnál a képviselője)
        const QVector<int> pool = c.categoryId ? poolOrder(c, hour.addSecs(blocks[w.block].minute * 60)) : QVector<int>();
        const int choices = int(c.categoryId ? pool.size() : c.spots.size());
        for (int tries = 0; tries < choices && !spot; ++tries) {
            int id = 0;
            if (c.categoryId) {
                id = drawn = pool[tries];
            } else {
                const int r = rot_.value(c.id);
                id = c.spots[r % c.spots.size()];
                rot_[c.id] = r + 1;
            }
            if (const cartrot::Cart *cart = rotations_.cartOf(items_.value(id)); cart && cart->set.on()) {
                // Bármelyik változata szólhat; a blokkba a várható változat kerül, a hossza szerint.
                for (const AdBlockPlan &b : std::as_const(blocks))
                    if (const Item v = spot || b.group != c.groupId ? Item() : rotations_.peek(cart->no, hour.addSecs(b.minute * 60)); v.id && !unavailable.contains(v.id)) {
                        items_.insert(v.id, v);
                        spot = v.id;
                    }
                for (const AdBlockPlan &b : std::as_const(blocks))
                    for (const Item &v : cart->versions)
                        if (!spot && b.group == c.groupId && !unavailable.contains(v.id) && rotations_.usable(v, hour.addSecs(b.minute * 60))) {
                            items_.insert(v.id, v);
                            spot = v.id;
                        }
                continue;
            }
            if (!unavailable.contains(id) && items_.value(id).id && std::any_of(blocks.cbegin(), blocks.cend(), [&](const AdBlockPlan &b) { return b.group == c.groupId && items_.value(id).validAt(airDay, h * 60 + b.minute); })) spot = id;
        }
        if (!spot) {
            ++unplaced_;
            continue;
        }
        const qint64 ms = items_.value(spot).airMs();
        const QString client = c.client.trimmed().toLower();
        const QString sector = c.sector.trimmed().toLower();
        bool done = false;
        // A blokk kiválasztása: a legkevesebb spotot tartalmazó blokk (így minden blokkhely megtelik, nem csak a
        // „középső”), egyenlő terhelésnél az a blokkhely, amely a nap során eddig kevesebb adást kapott (így az
        // óránként kevés adás felváltva használja a helyeket), végül a kampány kívánt helyéhez legközelebbi. Ha a
        // „ami nem fér el, a következő blokkba kerül” ki van kapcsolva, csak ez az első jelölt jöhet szóba.
        QVector<int> order;
        for (int k = 0; k < blocks.size(); ++k)
            if (blocks[k].group == c.groupId) order.push_back(k);
        const AdGroup &lim = group(c.groupId);
        std::stable_sort(order.begin(), order.end(), [&](int x, int y) {
            if (blocks[x].spots.size() != blocks[y].spots.size()) return blocks[x].spots.size() < blocks[y].spots.size();
            const int ux = slotUse_.value(blocks[x].minute), uy = slotUse_.value(blocks[y].minute);
            if (ux != uy) return ux < uy;
            const int dx = std::abs(x - w.block), dy = std::abs(y - w.block);
            return dx != dy ? dx < dy : x < y;
        });
        // A percre megadott érvényességen kívüli blokkhelyek kiesnek.
        order.removeIf([&](int k) {
            const Item &it = items_[spot];
            const cartrot::Cart *cart = rotations_.cartOf(it);
            return cart && cart->set.on() ? !rotations_.anyUsable(cart->no, hour.addSecs(blocks[k].minute * 60)) : !it.validAt(airDay, h * 60 + blocks[k].minute);
        });
        for (int idx = 0; idx < order.size() && !done; ++idx) {
            const int k = order[idx];
            if (idx > 0 && !set_.carry) break;
            AdBlockPlan &b = blocks[k];
            if (campsIn[k].contains(c.id)) continue;
            if (set_.onePerClient && !client.isEmpty() && clients[k].contains(client)) continue;
            if (set_.onePerSector && !sector.isEmpty() && sectors[k].contains(sector)) continue;
            if (b.spots.size() >= lim.maxSpots || (b.lengthMs() + ms > qint64(lim.maxBlockS) * 1000 && !b.spots.isEmpty())) continue;
            b.spots.push_back(AdBlockPlan::Spot{spot, c.id, ms});
            if (const int no = items_.value(spot).cartNo; rotations_.cart(no)) rotations_.next(no, hour.addSecs(b.minute * 60));
            campsIn[k].insert(c.id);
            if (!client.isEmpty()) clients[k].insert(client);
            if (!sector.isEmpty()) sectors[k].insert(sector);
            ++slotUse_[b.minute];
            if (drawn) uses_[drawn] << hour.addSecs(b.minute * 60).toSecsSinceEpoch();
            done = true;
        }
        if (!done) ++unplaced_;
    }
    // Az „utolsó” helyű kampány a blokk végére (a rendezés miatt már ott van, de a továbbvitt spot elé kerülhetett).
    QHash<int, int> pos;
    for (const AdCampaign &c : std::as_const(camps_)) pos.insert(c.id, c.position);
    for (AdBlockPlan &b : blocks)
        std::stable_sort(b.spots.begin(), b.spots.end(), [&](const AdBlockPlan::Spot &x, const AdBlockPlan::Spot &y) {
            auto rank = [](int p) { return p == 1 ? 0 : p == 2 ? 2 : 1; };
            return rank(pos.value(x.campaignId)) < rank(pos.value(y.campaignId));
        });
    addFill(blocks, hour, unavailable);
    if (!keepEmpty)
        blocks.erase(std::remove_if(blocks.begin(), blocks.end(), [](const AdBlockPlan &b) { return b.spots.isEmpty(); }), blocks.end());
    return blocks;
}

// Töltelék a célhosszig: a reklámok elosztása után, a forrásokból fontossági sorrendben (amíg az elsőből fér, onnan).
// Fizetett spot nem marad ki miatta, és az üres (kampány nélküli) blokk üres marad. A töltelék nem reklámadás.
void AdPlanner::addFill(QVector<AdBlockPlan> &blocks, const QDateTime &hour, const QSet<int> &unavailable)
{
    const int airDay = Item::dayKey(hour.date()), h = hour.time().hour();
    for (AdBlockPlan &b : blocks) {
        const AdGroup &g = group(b.group);
        if (!g.fill || g.targetS <= 0 || b.spots.isEmpty()) continue;
        const qint64 target = qint64(g.targetS) * 1000, tol = qint64(g.toleranceS) * 1000,
                     limit = std::min<qint64>(target + tol, qint64(g.maxBlockS) * 1000 + tol);
        const QDateTime at = hour.addSecs(b.minute * 60);
        QSet<int> in;
        for (const AdBlockPlan::Spot &x : std::as_const(b.spots)) in.insert(x.itemId);
        QVector<AdBlockPlan::Spot> extra;
        qint64 len = b.lengthMs();
        for (const AdFill &f : AdFill::parse(g.fillSources)) {
            int used = 0;
            while (len < target - tol && (!f.maxPerBlock || used < f.maxPerBlock)) {
                AdCampaign pick;
                pick.categoryId = f.categoryId;
                int chosen = 0;
                for (int id : poolOrder(pick, at)) {
                    const Item it = items_.value(id);
                    if (in.contains(id) || unavailable.contains(id) || !it.validAt(airDay, h * 60 + b.minute)) continue;
                    if (it.airMs() <= 0 || len + it.airMs() > limit) continue;
                    chosen = id;
                    break;
                }
                if (!chosen) break;                  // ebből a forrásból már semmi nem fér be: jön a következő
                const qint64 ms = items_.value(chosen).airMs();
                extra.push_back(AdBlockPlan::Spot{chosen, 0, ms, true});
                in.insert(chosen);
                uses_[chosen] << at.toSecsSinceEpoch();
                len += ms;
                ++used;
            }
        }
        if (extra.isEmpty()) continue;
        if (g.fillPos == 1) {
            b.spots = extra + b.spots;
        } else if (g.fillPos == 2 && b.spots.size() > 1) {
            // A reklámok közötti hézagokba, egyenletesen; az első és az utolsó spot a helyén marad.
            QVector<AdBlockPlan::Spot> mixed;
            const int gaps = int(b.spots.size()) - 1, n = int(extra.size());
            int next = 0;
            for (int k = 0; k < b.spots.size(); ++k) {
                mixed << b.spots[k];
                if (k < gaps)
                    for (const int upTo = (n * (k + 1) + gaps - 1) / gaps; next < upTo; ++next) mixed << extra[next];
            }
            b.spots = mixed;
        } else {
            b.spots += extra;
        }
    }
}
