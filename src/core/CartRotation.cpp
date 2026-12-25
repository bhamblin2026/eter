#include "core/CartRotation.h"

#include "core/StationTime.h"
#include "db/Dialect.h"
#include "i18n.h"
#include "sched/Scheduler.h"

#include <QJsonDocument>
#include <QJsonObject>
#include <QRandomGenerator>
#include <algorithm>

namespace {
const char *kModes[] = {"off", "order", "random", "weighted"};
const char *kFalls[] = {"skip", "other", "last"};
template <int N> int indexIn(const char *(&names)[N], const QString &s)
{
    for (int i = 0; i < N; ++i)
        if (s == QLatin1String(names[i])) return i;
    return 0;
}
quint32 draw(quint32 seed, quint32 n)                       // egyszerű, minden gépen azonos keverés
{
    quint64 x = (quint64(seed) << 32) ^ (quint64(n) * 0x9E3779B97F4A7C15ull);
    x = (x ^ (x >> 30)) * 0xBF58476D1CE4E5B9ull;
    x = (x ^ (x >> 27)) * 0x94D049BB133111EBull;
    return quint32((x ^ (x >> 31)) >> 16);
}
cartrot::Settings readSettings(const DbQuery &q, int o)
{
    cartrot::Settings s;
    s.mode = cartrot::Mode(indexIn(kModes, q.value(o).toString()));
    s.noRepeat = q.value(o + 1).toInt() != 0;
    s.fallback = cartrot::Fallback(indexIn(kFalls, q.value(o + 2).toString()));
    s.other = q.value(o + 3).toInt();
    return s;
}
} // namespace

QString cartrot::State::toJson() const
{
    QJsonObject c;
    for (auto it = credit.cbegin(); it != credit.cend(); ++it) c.insert(QString::number(it.key()), it.value());
    return QString::fromUtf8(QJsonDocument(QJsonObject{{"last", last}, {"seed", double(seed)}, {"n", double(count)}, {"credit", c}}).toJson(QJsonDocument::Compact));
}

cartrot::State cartrot::State::fromJson(const QString &json)
{
    State s;
    const QJsonObject o = QJsonDocument::fromJson(json.toUtf8()).object();
    s.last = o.value("last").toInt(-1);
    s.seed = quint32(o.value("seed").toDouble());
    s.count = quint32(o.value("n").toDouble());
    const QJsonObject c = o.value("credit").toObject();
    for (auto it = c.begin(); it != c.end(); ++it) s.credit.insert(it.key().toInt(), it->toInt());
    return s;
}

QString cartrot::modeName(Mode m) { return m == Order ? TR("sorban") : m == Random ? TR("véletlen") : m == Weighted ? TR("súlyozott") : TR("nincs rotáció"); }

cartrot::Rotations::Rotations(Database *db, const QSet<int> &missing) : missing_(missing)
{
    if (!any(db)) return;
    DbQuery q;
    if (!q.exec("SELECT cart_no, mode, no_repeat, fallback, other_no, state FROM cart_rotation WHERE mode <> 'off'")) return;
    while (q.next()) {
        Cart c;
        c.no = q.value(0).toInt();
        c.set = readSettings(q, 1);
        c.state = State::fromJson(q.value(5).toString());
        carts_.insert(c.no, c);
    }
    QSet<int> need;
    for (const Cart &c : std::as_const(carts_)) {
        need.insert(c.no);
        if (c.set.fallback == OtherCart && c.set.other > 0) need.insert(c.set.other);
    }
    for (const Item &it : db->items())
        if (it.cartNo > 0 && need.contains(it.cartNo)) {
            auto c = carts_.find(it.cartNo);
            if (c == carts_.end()) {                         // csak tartalék: rotáció nélkül az első használható változat
                Cart plain;
                plain.no = it.cartNo;
                c = carts_.insert(it.cartNo, plain);
            }
            c->versions.push_back(it);
        }
    for (Cart &c : carts_) std::sort(c.versions.begin(), c.versions.end(), [](const Item &a, const Item &b) { return std::pair(a.version, a.id) < std::pair(b.version, b.id); });
    dayparts_ = Scheduler::daypartStarts(db);
}

cartrot::Rotations cartrot::Rotations::trial(Database *db, int cartNo, const Settings &s, const QVector<Item> &versions, const QSet<int> &missing)
{
    Rotations r;
    r.missing_ = missing;
    r.dayparts_ = Scheduler::daypartStarts(db);
    Cart c;
    c.no = cartNo;
    c.set = s;
    c.versions = versions;
    DbQuery q;
    q.prepare("SELECT state FROM cart_rotation WHERE cart_no = ?");
    q.addBindValue(cartNo);
    if (q.exec() && q.next()) c.state = State::fromJson(q.value(0).toString());
    r.carts_.insert(cartNo, c);
    if (s.fallback == OtherCart && s.other > 0 && s.other != cartNo) {
        Cart o;
        o.no = s.other;
        o.versions = db->itemVersions(s.other);
        o.set = settings(db, s.other);
        r.carts_.insert(o.no, o);
    }
    return r;
}

bool cartrot::Rotations::usable(const Item &it, const QDateTime &at) const
{
    if (!it.enabled || it.noAudio() || missing_.contains(it.id) || !it.validAt(at)) return false;
    return !it.dayparts || (it.dayparts & (1 << Scheduler::daypartOf(at.time().hour(), dayparts_)));
}

bool cartrot::Rotations::anyUsable(int cartNo, const QDateTime &at, bool ignoreMissing) const
{
    const Cart *c = cart(cartNo);
    if (!c) return false;
    Rotations all;
    if (ignoreMissing) all.dayparts_ = dayparts_;
    const Rotations &r = ignoreMissing ? all : *this;
    return std::any_of(c->versions.cbegin(), c->versions.cend(), [&](const Item &it) { return r.usable(it, at); });
}

Item cartrot::Rotations::pick(Cart &c, const QDateTime &at) const
{
    QVector<const Item *> ok;
    for (const Item &it : std::as_const(c.versions))
        if (usable(it, at)) ok << &it;
    if (ok.isEmpty()) return {};
    State &s = c.state;
    if (c.set.noRepeat && c.set.mode != Order && ok.size() > 1) ok.removeIf([&s](const Item *it) { return it->version == s.last; });
    const Item *hit = ok.first();
    if (c.set.mode == Order) {
        for (const Item *it : std::as_const(ok))
            if (it->version > s.last) { hit = it; break; }   // a legutóbbi után, a végén újra elölről
    } else if (c.set.mode == Random) {
        hit = ok[int(draw(s.seed, s.count) % quint32(ok.size()))];
    } else if (c.set.mode == Weighted) {
        // Egyenletesen elosztott súlyozás: mindenki gyűjti a súlyát, a legtöbbet gyűjtött jön, és leadja az összeget.
        int total = 0, best = std::numeric_limits<int>::min();
        for (const Item *it : std::as_const(ok)) {
            const int w = std::max(1, it->rotWeight), have = (s.credit[it->version] += w);
            total += w;
            if (have > best) {
                best = have;
                hit = it;
            }
        }
        s.credit[hit->version] -= total;
    }
    s.last = hit->version;
    ++s.count;
    return *hit;
}

Item cartrot::Rotations::peek(int cartNo, const QDateTime &at) const
{
    Cart c = carts_.value(cartNo);
    return c.no ? pick(c, at) : Item();
}
void cartrot::Rotations::setWaiting(const QVector<Entry> &pending)
{
    waiting_.clear();
    for (const Entry &e : pending)
        if (const Cart *c = e.rot == 1 ? cartOf(e.item) : nullptr; c && c->set.on()) waiting_.push_back({e.playlistKey, c->no});
    std::stable_sort(waiting_.begin(), waiting_.end(), [](const auto &a, const auto &b) { return a.first < b.first; });
}
void cartrot::Rotations::advanceTo(int playlistKey)
{
    int n = 0;
    while (n < waiting_.size() && waiting_[n].first <= playlistKey) {
        next(waiting_[n].second, std::max(eter::now(), eter::keyStart(waiting_[n].first)));
        ++n;
    }
    waiting_.remove(0, n);
}
Item cartrot::Rotations::next(int cartNo, const QDateTime &at, bool *fallback)
{
    if (fallback) *fallback = false;
    const auto c = carts_.find(cartNo);
    if (c == carts_.end()) return {};
    if (const Item it = pick(*c, at); it.id) return it;
    if (fallback) *fallback = true;
    if (c->set.fallback == OtherCart && c->set.other != cartNo)
        if (const auto o = carts_.find(c->set.other); o != carts_.end()) return pick(*o, at);
    if (c->set.fallback == LastValid) {
        const Item *best = nullptr;
        const int day = Item::dayKey(at.date());
        for (const Item &it : std::as_const(c->versions)) {
            if (it.kind == QLatin1String("ad") || !it.enabled || it.noAudio() || missing_.contains(it.id)) continue;
            if (it.validFrom && it.validFrom > day) continue;                 // még nem kezdődött el
            if (!best || std::pair(it.validUntil ? it.validUntil : 99999999, it.version) > std::pair(best->validUntil ? best->validUntil : 99999999, best->version)) best = &it;
        }
        if (best) return *best;
    }
    return {};
}

void cartrot::Rotations::commit(Database *, int cartNo) const
{
    const Cart *c = cart(cartNo);
    if (!c || !c->set.on()) return;
    DbQuery q;
    q.prepare("UPDATE cart_rotation SET state = ? WHERE cart_no = ?");
    q.addBindValue(c->state.toJson());
    q.addBindValue(cartNo);
    q.exec();
}

cartrot::Settings cartrot::settings(Database *, int cartNo)
{
    DbQuery q;
    q.prepare("SELECT mode, no_repeat, fallback, other_no FROM cart_rotation WHERE cart_no = ?");
    q.addBindValue(cartNo);
    return q.exec() && q.next() ? readSettings(q, 0) : Settings();
}

void cartrot::save(Database *db, int cartNo, const Settings &s)
{
    DbQuery q;
    q.prepare("SELECT state FROM cart_rotation WHERE cart_no = ?");
    q.addBindValue(cartNo);
    const bool have = q.exec() && q.next();
    if (have) q.prepare("UPDATE cart_rotation SET mode = ?, no_repeat = ?, fallback = ?, other_no = ? WHERE cart_no = ?");
    else q.prepare("INSERT INTO cart_rotation (mode, no_repeat, fallback, other_no, cart_no, state) VALUES (?, ?, ?, ?, ?, ?)");
    q.addBindValue(QString::fromLatin1(kModes[s.mode]));
    q.addBindValue(s.noRepeat ? 1 : 0);
    q.addBindValue(QString::fromLatin1(kFalls[s.fallback]));
    q.addBindValue(s.other);
    q.addBindValue(cartNo);
    if (!have) {
        State first;
        first.seed = QRandomGenerator::global()->generate();
        q.addBindValue(first.toJson());
    }
    q.exec();
    int n = 0;
    if (q.exec("SELECT COUNT(*) FROM cart_rotation WHERE mode <> 'off'") && q.next()) n = q.value(0).toInt();
    db->setSetting(QStringLiteral("cart_rotations"), QString::number(n));
}

bool cartrot::any(Database *db) { return db->setting(QStringLiteral("cart_rotations"), QStringLiteral("0")).toInt() > 0; }

void cartrot::moved(Database *db, const QHash<int, int> &numbers)
{
    if (!any(db)) return;
    struct Row { int no; QVariantList v; };
    QVector<Row> rows;
    DbQuery q;
    if (q.exec("SELECT cart_no, mode, no_repeat, fallback, other_no, state FROM cart_rotation"))
        while (q.next())
            if (const int to = numbers.value(q.value(0).toInt()); to > 0 && to != q.value(0).toInt()) {
                // Csak ha a szám minden változata elment onnan.
                if (db->itemVersions(q.value(0).toInt()).isEmpty()) rows.push_back({q.value(0).toInt(), {q.value(1), q.value(2), q.value(3), q.value(4), q.value(5)}});
            }
    for (const Row &r : std::as_const(rows)) {
        q.prepare("DELETE FROM cart_rotation WHERE cart_no = ? OR cart_no = ?");
        q.addBindValue(r.no);
        q.addBindValue(numbers.value(r.no));
        q.exec();
    }
    for (const Row &r : std::as_const(rows)) {
        q.prepare("INSERT INTO cart_rotation (cart_no, mode, no_repeat, fallback, other_no, state) VALUES (?, ?, ?, ?, ?, ?)");
        q.addBindValue(numbers.value(r.no));
        for (const QVariant &v : r.v) q.addBindValue(v);
        q.exec();
    }
    for (const Row &r : std::as_const(rows)) {
        q.prepare("UPDATE cart_rotation SET other_no = ? WHERE other_no = ? AND fallback = 'other'");
        q.addBindValue(numbers.value(r.no));
        q.addBindValue(r.no);
        q.exec();
    }
}
