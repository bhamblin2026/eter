#include "AdPlanner.h"

#include <algorithm>
#include <cmath>

AdSettings AdSettings::load(Database *db)
{
    AdSettings s;
    s.maxBlockS = std::max(15, db->setting("ad_block_max_s", "180").toInt());
    s.maxSpots = std::max(1, db->setting("ad_block_max_n", "6").toInt());
    s.introItem = db->setting("ad_block_intro", "0").toInt();
    s.outroItem = db->setting("ad_block_outro", "0").toInt();
    s.onePerClient = db->setting("ad_one_per_client", "1") == QLatin1String("1");
    s.carry = db->setting("ad_carry", "1") == QLatin1String("1");
    s.hardFixed = db->setting("ad_block_hard", "0") == QLatin1String("1");
    return s;
}

void AdSettings::save(Database *db) const
{
    db->setSetting("ad_block_max_s", QString::number(maxBlockS));
    db->setSetting("ad_block_max_n", QString::number(maxSpots));
    db->setSetting("ad_block_intro", QString::number(introItem));
    db->setSetting("ad_block_outro", QString::number(outroItem));
    db->setSetting("ad_one_per_client", onePerClient ? "1" : "0");
    db->setSetting("ad_carry", carry ? "1" : "0");
    db->setSetting("ad_block_hard", hardFixed ? "1" : "0");
}

AdPlanner::AdPlanner(Database *db) : db_(db), set_(AdSettings::load(db))
{
    camps_ = db->adCampaigns();
    for (const AdCampaign &c : std::as_const(camps_)) {
        rot_.insert(c.id, c.rot);
        for (int id : c.spots)
            if (!items_.contains(id)) items_.insert(id, db->item(id));
    }
}

void AdPlanner::commitRotation()
{
    for (const AdCampaign &c : std::as_const(camps_))
        if (rot_.value(c.id) != c.rot) db_->setAdCampaignRot(c.id, rot_.value(c.id));
}

QVector<AdBlockPlan> AdPlanner::planHour(const QDateTime &hour, const QSet<int> &unavailable)
{
    QVector<AdBlockPlan> blocks;
    const QDate day = hour.date();
    const int h = hour.time().hour();
    const QVector<int> places = db_->adPlacesAt(day, h);
    for (int m : places) blocks.push_back(AdBlockPlan{m, {}});
    const qint64 base = hour.toSecsSinceEpoch();
    struct Want { const AdCampaign *c; int block; };
    QVector<Want> wants;
    for (const AdCampaign &c : std::as_const(camps_)) {
        if (!c.activeOn(day)) continue;
        const int n = c.at(day.dayOfWeek() - 1, h);
        if (n <= 0) continue;
        if (blocks.isEmpty()) {
            unplaced_ += n;
            continue;
        }
        // Egyenletesen a blokkhelyek között; egy kampány egy blokkba legfeljebb egyszer (nincs minimális távolság).
        const int P = int(blocks.size());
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
            wants.push_back(Want{&c, k});
            ++placed;
        }
        unplaced_ += n - placed;
    }
    // A spotok kiválasztása (forgatva) és blokkba rendezése: előbb az „első”, aztán a „bárhol”, végül az „utolsó”.
    std::stable_sort(wants.begin(), wants.end(), [](const Want &a, const Want &b) {
        auto rank = [](int p) { return p == 1 ? 0 : p == 2 ? 2 : 1; };
        return rank(a.c->position) < rank(b.c->position);
    });
    QVector<QSet<QString>> clients(blocks.size());
    QVector<QSet<int>> campsIn(blocks.size());
    for (const Want &w : std::as_const(wants)) {
        const AdCampaign &c = *w.c;
        int spot = 0;
        for (int tries = 0; tries < c.spots.size() && !spot; ++tries) {
            const int r = rot_.value(c.id);
            const int id = c.spots[r % c.spots.size()];
            rot_[c.id] = r + 1;
            if (!unavailable.contains(id) && items_.value(id).id) spot = id;
        }
        if (!spot) {
            ++unplaced_;
            continue;
        }
        const qint64 ms = items_.value(spot).airMs();
        const QString client = c.client.trimmed().toLower();
        bool done = false;
        for (int k = w.block; k < blocks.size() && !done; ++k) {
            if (k > w.block && !set_.carry) break;
            AdBlockPlan &b = blocks[k];
            if (campsIn[k].contains(c.id)) continue;
            if (set_.onePerClient && !client.isEmpty() && clients[k].contains(client)) continue;
            if (b.spots.size() >= set_.maxSpots || (b.lengthMs() + ms > qint64(set_.maxBlockS) * 1000 && !b.spots.isEmpty())) continue;
            b.spots.push_back(AdBlockPlan::Spot{spot, c.id, ms});
            campsIn[k].insert(c.id);
            if (!client.isEmpty()) clients[k].insert(client);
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
    blocks.erase(std::remove_if(blocks.begin(), blocks.end(), [](const AdBlockPlan &b) { return b.spots.isEmpty(); }), blocks.end());
    return blocks;
}
