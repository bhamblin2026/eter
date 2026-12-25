#include "core/CartNumbers.h"

#include "core/CartRotation.h"
#include "db/Database.h"
#include "db/Dialect.h"
#include "i18n.h"

#include <QDateTime>
#include <QFileInfo>
#include <QHash>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <QSet>
#include <QSettings>
#include <algorithm>
#include <atomic>

namespace {
std::atomic<int> g_digits{0}, g_versionDigits{0};
qint64 now() { return QDateTime::currentSecsSinceEpoch(); }
qint64 heldSince(const cartno::Config &c) { return c.holdDeleted ? now() - c.holdDays * 86400LL : now() + 1; }

// Ami foglalt egy sávban: az elemeké, a lefoglalt és a nemrég törölt számok. except: ennek az elemnek a számai nem számítanak.
QSet<int> usedNumbers(Database *db, int from, int to)
{
    QSet<int> used;
    DbQuery q;
    q.prepare("SELECT DISTINCT cart_no FROM items WHERE cart_no BETWEEN ? AND ?");
    q.addBindValue(from);
    q.addBindValue(to);
    if (q.exec())
        while (q.next()) used.insert(q.value(0).toInt());
    q.prepare("SELECT DISTINCT cart_no FROM cart_numbers WHERE cart_no BETWEEN ? AND ? AND (item_id IS NOT NULL OR note <> '' OR released_at = 0 OR released_at > ?)");
    q.addBindValue(from);
    q.addBindValue(to);
    q.addBindValue(heldSince(cartno::config(db)));
    if (q.exec())
        while (q.next()) used.insert(q.value(0).toInt());
    return used;
}
} // namespace

QString cartno::Config::toJson() const
{
    QJsonArray a;
    for (const Range &r : ranges) {
        QJsonArray cats;
        for (int c : r.categories) cats.append(c);
        a.append(QJsonObject{{"name", r.name}, {"from", r.from}, {"to", r.to}, {"kinds", QJsonArray::fromStringList(r.kinds)}, {"cats", cats}, {"auto", r.automatic}, {"blocked", r.blocked}});
    }
    return QString::fromUtf8(QJsonDocument(QJsonObject{{"digits", digits}, {"versionDigits", versionDigits}, {"hold", holdDeleted}, {"holdDays", holdDays},
                                                       {"warnOutside", warnOutside}, {"ranges", a}}).toJson(QJsonDocument::Compact));
}

cartno::Config cartno::Config::fromJson(const QString &json)
{
    Config c;
    const QJsonObject o = QJsonDocument::fromJson(json.toUtf8()).object();
    if (o.isEmpty()) return c;
    c.digits = std::clamp(o.value("digits").toInt(), 0, 7);
    c.versionDigits = std::clamp(o.value("versionDigits").toInt(), 0, 3);
    c.holdDeleted = o.value("hold").toBool(true);
    c.holdDays = std::clamp(o.value("holdDays").toInt(90), 1, 3650);
    c.warnOutside = o.value("warnOutside").toBool(true);
    for (const QJsonValue &v : o.value("ranges").toArray()) {
        const QJsonObject x = v.toObject();
        Range r;
        r.name = x.value("name").toString();
        r.from = std::clamp(x.value("from").toInt(), 1, kMaxNumber);
        r.to = std::clamp(x.value("to").toInt(), r.from, kMaxNumber);
        for (const QJsonValue &k : x.value("kinds").toArray()) r.kinds << k.toString();
        for (const QJsonValue &k : x.value("cats").toArray()) r.categories << k.toInt();
        r.automatic = x.value("auto").toBool();
        r.blocked = x.value("blocked").toBool();
        c.ranges.push_back(r);
    }
    return c;
}

const cartno::Range *cartno::Config::rangeOf(int no) const
{
    const Range *hit = nullptr;
    for (const Range &r : ranges)
        if (r.has(no)) {
            if (r.blocked) return &r;
            if (!hit) hit = &r;
        }
    return hit;
}

const cartno::Range *cartno::Config::rangeFor(const QString &kind, int category) const
{
    for (const Range &r : ranges)
        if (!r.blocked && r.categories.contains(category)) return &r;
    for (const Range &r : ranges)
        if (!r.blocked && r.kinds.contains(kind)) return &r;
    return nullptr;
}

cartno::Config cartno::config(Database *db) { return Config::fromJson(db->setting(QStringLiteral("numbering"), QString())); }

void cartno::setConfig(Database *db, const Config &c)
{
    db->setSetting(QStringLiteral("numbering"), c.toJson());
    applyFormat(c);
}

void cartno::applyFormat(const Config &c)
{
    g_digits = c.digits;
    g_versionDigits = c.versionDigits;
}

QString cartno::format(int no, int version)
{
    if (no <= 0) return {};
    const QString n = QStringLiteral("%1").arg(no, g_digits, 10, QLatin1Char('0'));
    return version > 0 ? n + QLatin1Char('-') + QStringLiteral("%1").arg(version, g_versionDigits, 10, QLatin1Char('0')) : n;
}

QString cartno::listed(const Item &it)
{
    return it.cartNo > 0 && QSettings().value(QStringLiteral("numbers/playlist"), false).toBool() ? it.number() + QStringLiteral("  ") + it.title : it.title;
}

bool cartno::parse(const QString &text, int *no, int *version)
{
    static const QRegularExpression re(QStringLiteral("^\\s*(\\d{1,9})(?:\\s*[-/]\\s*(\\d{1,3}))?\\s*$"));
    const auto m = re.match(text);
    if (!m.hasMatch()) return false;
    const int n = m.captured(1).toInt();
    if (n < 1 || n > kMaxNumber) return false;
    if (no) *no = n;
    if (version) *version = m.captured(2).isEmpty() ? -1 : m.captured(2).toInt();
    return true;
}

bool cartno::matches(int no, int version, const QString &word)
{
    if (no <= 0 || word.isEmpty() || !word[0].isDigit()) return false;
    if (format(no, version).startsWith(word) || QStringLiteral("%1-%2").arg(no).arg(version).startsWith(word)) return true;
    int n = 0, v = -1;
    return parse(word, &n, &v) && n == no && (v < 0 || v == version);
}

int cartno::nextFree(Database *db, const QString &kind, int category, bool onlyAutomatic)
{
    const Config c = config(db);
    const Range *r = c.rangeFor(kind, category);
    if (onlyAutomatic && (!r || !r->automatic)) return 0;
    auto blocked = [&c](int no) {
        const Range *x = c.rangeOf(no);
        return x && x->blocked;
    };
    if (r) {
        // A sáv legnagyobb kiadott száma után (a kulcsból egy lépés, importnál is gyors); ha onnan már nincs, az első lyuk.
        int top = r->from - 1;
        DbQuery q;
        for (const char *t : {"items", "cart_numbers"}) {
            q.prepare(QStringLiteral("SELECT COALESCE(MAX(cart_no), 0) FROM %1 WHERE cart_no BETWEEN ? AND ?").arg(QLatin1String(t)));
            q.addBindValue(r->from);
            q.addBindValue(r->to);
            if (q.exec() && q.next()) top = std::max(top, q.value(0).toInt());
        }
        for (int n = top + 1; n <= r->to; ++n)
            if (!blocked(n)) return n;
        const QSet<int> used = usedNumbers(db, r->from, r->to);
        for (int n = r->from; n <= r->to; ++n)
            if (!used.contains(n) && !blocked(n)) return n;
        return 0;
    }
    // Tartomány nélkül, mint eddig: a legnagyobb után, 1001-től; a tartományokat kikerüli.
    DbQuery q;
    int top = 1000;
    QString where;
    for (const Range &x : c.ranges) where += QStringLiteral(" AND NOT (cart_no BETWEEN %1 AND %2)").arg(x.from).arg(x.to);
    for (const char *t : {"items", "cart_numbers"})
        if (q.exec(QStringLiteral("SELECT COALESCE(MAX(cart_no), 0) FROM %1 WHERE cart_no > 0%2").arg(QLatin1String(t), where)) && q.next()) top = std::max(top, q.value(0).toInt());
    for (int n = top + 1; n <= kMaxNumber; ++n) {
        const Range *x = c.rangeOf(n);
        if (!x) return n;
        n = x->to;
    }
    return 0;
}

cartno::Check cartno::check(Database *db, int no, int version, int itemId)
{
    if (no <= 0) return {};
    const Config c = config(db);
    if (const int other = db->cartOwner(no, version, itemId)) return {Check::Refuse, TR("A(z) %1 szám foglalt: „%2”.").arg(format(no, version), db->item(other).title)};
    const Range *r = c.rangeOf(no);
    if (r && r->blocked) return {Check::Refuse, TR("A(z) %1 szám tiltott tartományban van (%2).").arg(format(no, 0), r->name)};
    const Item it = db->item(itemId);
    if (it.id && it.cartNo == no) return {};                      // a számot már ő viseli, csak a változat más
    for (const Claim &x : claims(db, no, no)) {
        if (x.itemId || (x.note.isEmpty() && x.releasedAt > 0 && x.releasedAt <= heldSince(c))) continue;
        if (!x.note.isEmpty()) return {Check::Ask, TR("A(z) %1 számot lefoglalták: %2.").arg(format(no, 0), x.who.isEmpty() ? x.note : x.note + QStringLiteral(", ") + x.who)};
        if (x.releasedAt > 0 && c.holdDeleted) return {Check::Ask, TR("A(z) %1 szám nemrég törölt elemé volt: „%2”.").arg(format(no, 0), x.title)};
    }
    if (c.warnOutside && !c.ranges.isEmpty() && it.id) {
        const Range *own = c.rangeFor(it.kind, it.categoryId);
        if (own && !own->has(no)) return {Check::Ask, TR("A(z) %1 szám nincs a(z) „%2” tartományban (%3 – %4).").arg(format(no, 0), own->name, format(own->from, 0), format(own->to, 0))};
    }
    return {};
}

void cartno::reconcile(Database *db)
{
    applyFormat(config(db));
    Database::Batch batch(db);
    DbQuery q;
    // Ami már nem az elemé (külső írás, régi program), az felszabadul; a törölt elem száma ettől a pillanattól vár.
    QVector<QPair<int, int>> stale;
    if (q.exec("SELECT n.cart_no, n.version FROM cart_numbers n JOIN items i ON i.id = n.item_id WHERE i.cart_no <> n.cart_no OR i.version <> n.version"))
        while (q.next()) stale.push_back({q.value(0).toInt(), q.value(1).toInt()});
    for (const auto &s : std::as_const(stale)) {
        q.prepare("DELETE FROM cart_numbers WHERE cart_no = ? AND version = ?");
        q.addBindValue(s.first);
        q.addBindValue(s.second);
        q.exec();
    }
    q.prepare("UPDATE cart_numbers SET released_at = ? WHERE item_id IS NULL AND note = '' AND released_at = 0");
    q.addBindValue(now());
    q.exec();
    q.prepare("DELETE FROM cart_numbers WHERE item_id IS NULL AND note = '' AND released_at > 0 AND released_at < ?");
    q.addBindValue(now() - 3700 * 86400LL);
    q.exec();
    struct Need { int no, version, id; QString title; };
    QVector<Need> need;
    if (q.exec("SELECT i.cart_no, i.version, i.id, i.title FROM items i LEFT JOIN cart_numbers n ON n.cart_no = i.cart_no AND n.version = i.version "
               "WHERE i.cart_no > 0 AND (n.cart_no IS NULL OR n.item_id IS NULL) ORDER BY i.id"))
        while (q.next()) need.push_back({q.value(0).toInt(), q.value(1).toInt(), q.value(2).toInt(), q.value(3).toString()});
    for (const Need &n : std::as_const(need)) db->claimNumber(n.no, n.version, n.id, n.title);
}

QVector<cartno::Claim> cartno::claims(Database *, int from, int to)
{
    QVector<Claim> out;
    DbQuery q;
    q.prepare("SELECT cart_no, version, COALESCE(item_id, 0), title, note, who, released_at FROM cart_numbers WHERE cart_no BETWEEN ? AND ? ORDER BY cart_no, version");
    q.addBindValue(from);
    q.addBindValue(to);
    if (q.exec())
        while (q.next()) out.push_back({q.value(0).toInt(), q.value(1).toInt(), q.value(2).toInt(), q.value(3).toString(), q.value(4).toString(), q.value(5).toString(), q.value(6).toLongLong()});
    return out;
}

bool cartno::reserve(Database *db, int from, int to, const QString &note, const QString &who, QString *err)
{
    if (note.trimmed().isEmpty() || from < 1 || to < from || to > kMaxNumber || to - from >= 1000) {
        if (err) *err = TR("Egyszerre legfeljebb 1000 szám foglalható, és jegyzet is kell hozzá.");
        return false;
    }
    const QSet<int> used = usedNumbers(db, from, to);
    if (!used.isEmpty()) {
        if (err) *err = TR("Van közte foglalt: %1.").arg(format(*std::min_element(used.begin(), used.end()), 0));
        return false;
    }
    Database::Batch batch(db);
    DbQuery q;
    q.prepare("DELETE FROM cart_numbers WHERE cart_no BETWEEN ? AND ? AND item_id IS NULL");
    q.addBindValue(from);
    q.addBindValue(to);
    q.exec();
    for (int n = from; n <= to; ++n) {
        q.prepare("INSERT INTO cart_numbers (cart_no, version, note, who) VALUES (?, 0, ?, ?)");
        q.addBindValue(n);
        q.addBindValue(note.trimmed());
        q.addBindValue(who.isEmpty() ? QStringLiteral("") : who);
        q.exec();
    }
    return true;
}

void cartno::release(Database *, int from, int to)
{
    DbQuery q;
    q.prepare("DELETE FROM cart_numbers WHERE cart_no BETWEEN ? AND ? AND item_id IS NULL");
    q.addBindValue(from);
    q.addBindValue(to);
    q.exec();
}

// ---------------------------------------------------------------- több elem egyszerre

static void writeHistory(const QVector<cartno::Change> &done, const QString &label, const QString &who)
{
    QJsonArray a;
    for (const cartno::Change &c : done) a.append(QJsonArray{c.item, c.no0, c.v0, c.no1, c.v1});
    DbQuery q;
    q.prepare("INSERT INTO cart_history (made_at, who, label, data) VALUES (?, ?, ?, ?)");
    q.addBindValue(now());
    q.addBindValue(who.isEmpty() ? QStringLiteral("") : who);
    q.addBindValue(label);
    q.addBindValue(QJsonDocument(a).toJson(QJsonDocument::Compact));
    q.exec();
    q.prepare("DELETE FROM cart_history WHERE made_at < ?");
    q.addBindValue(now() - 365 * 86400LL);
    q.exec();
}

// A változók előbb elengedik a régi számukat: így egymás számát is megkaphatják (eltolás, csere).
static QVector<cartno::Change> moveNumbers(Database *db, const QVector<cartno::Change> &changes)
{
    QVector<cartno::Change> todo, done;
    for (cartno::Change c : changes) {
        const Item it = db->item(c.item);
        if (!it.id || (it.cartNo == c.no1 && it.version == c.v1)) continue;
        c.no0 = it.cartNo;
        c.v0 = it.version;
        todo.push_back(c);
    }
    for (const cartno::Change &c : std::as_const(todo)) db->setItemNumber(c.item, 0, 0);
    QVector<cartno::Change> failed;
    for (const cartno::Change &c : std::as_const(todo)) {
        if (db->setItemNumber(c.item, c.no1, c.v1)) done.push_back(c);
        else failed.push_back(c);
    }
    for (const cartno::Change &c : std::as_const(failed)) db->setItemNumber(c.item, c.no0, c.v0);   // marad a régi, ha még szabad
    // A rotáció beállítása a számmal együtt megy, ha minden változata egy helyre került.
    QHash<int, int> went;
    for (const cartno::Change &c : std::as_const(done))
        if (c.no0 > 0) went.insert(c.no0, went.contains(c.no0) && went.value(c.no0) != c.no1 ? -1 : c.no1);
    db->dropItemsCache();
    cartrot::moved(db, went);
    return done;
}

int cartno::apply(Database *db, const QVector<Change> &changes, const QString &label, const QString &who)
{
    QVector<Change> done;
    {
        Database::Batch batch(db);
        done = moveNumbers(db, changes);
        if (!done.isEmpty()) writeHistory(done, label, who);
    }
    if (!done.isEmpty()) db->notifyItemsChanged();
    return int(done.size());
}

QVector<cartno::History> cartno::history(Database *)
{
    QVector<History> out;
    DbQuery q;
    if (q.exec("SELECT id, made_at, who, label, data, undone FROM cart_history ORDER BY id DESC LIMIT 200"))
        while (q.next())
            out.push_back({q.value(0).toInt(), q.value(1).toLongLong(), q.value(2).toString(), q.value(3).toString(),
                           int(QJsonDocument::fromJson(q.value(4).toByteArray()).array().size()), q.value(5).toInt() != 0});
    return out;
}

int cartno::undo(Database *db, int historyId, int *skipped)
{
    DbQuery q;
    q.prepare("SELECT data FROM cart_history WHERE id = ? AND undone = 0");
    q.addBindValue(historyId);
    if (!q.exec() || !q.next()) return 0;
    const QJsonArray a = QJsonDocument::fromJson(q.value(0).toByteArray()).array();
    QVector<Change> back;
    for (const QJsonValue &v : a) {
        const QJsonArray c = v.toArray();
        const Item it = db->item(c.at(0).toInt());
        if (it.id && it.cartNo == c.at(3).toInt() && it.version == c.at(4).toInt()) back.push_back({it.id, it.cartNo, it.version, c.at(1).toInt(), c.at(2).toInt()});
    }
    int n = 0;
    {
        Database::Batch batch(db);
        n = int(moveNumbers(db, back).size());
        q.prepare("UPDATE cart_history SET undone = 1 WHERE id = ?");
        q.addBindValue(historyId);
        q.exec();
    }
    if (skipped) *skipped = int(a.size()) - n;
    db->notifyItemsChanged();
    return n;
}

cartno::Plan cartno::plan(Database *db, const QVector<Item> &items, bool fromFileName, bool sameTitle)
{
    static const QRegularExpression lead(QStringLiteral("^(\\d{3,7})(?:-(\\d{1,3}))?(?=[\\s_.-]|$)"));
    const Config c = config(db);
    Plan p;
    QHash<const Range *, QSet<int>> usedIn;
    QHash<const Range *, int> pointer;
    auto usedOf = [&](const Range *r) -> QSet<int> & {
        auto it = usedIn.find(r);
        if (it == usedIn.end()) {
            it = usedIn.insert(r, usedNumbers(db, r->from, r->to));
            int top = r->from - 1;
            for (int n : std::as_const(*it)) top = std::max(top, n);
            pointer.insert(r, top + 1);
        }
        return *it;
    };
    // Aki már számozott: azonos cím és előadó szerint, és a kiosztott párok.
    QHash<QString, int> byTitle;
    QSet<QPair<int, int>> pairs;
    QSet<int> numbers;
    auto keyOf = [](const Item &it) { return it.kind + QLatin1Char('\x1f') + it.artist.simplified().toCaseFolded() + QLatin1Char('\x1f') + it.title.simplified().toCaseFolded(); };
    QHash<int, int> top;
    for (const Item &it : db->items())
        if (it.cartNo > 0) {
            pairs.insert({it.cartNo, it.version});
            numbers.insert(it.cartNo);
            top[it.cartNo] = std::max(top.value(it.cartNo), it.version);
            if (!byTitle.contains(keyOf(it))) byTitle.insert(keyOf(it), it.cartNo);
        }
    for (const Item &it : items) {
        Plan::Row r;
        r.item = it.id;
        const Range *range = c.rangeFor(it.kind, it.categoryId);
        if (range) r.range = range->name;
        if (fromFileName && it.hasAudioFile()) {
            const auto m = lead.match(QFileInfo(it.path).completeBaseName());
            const int no = m.hasMatch() ? m.captured(1).toInt() : 0;
            if (no > 0) {
                const int v = m.captured(2).isEmpty() ? 1 : m.captured(2).toInt();
                const Range *in = c.rangeOf(no);
                r.no = no;
                r.version = v;
                const bool reserved = !numbers.contains(no) && !usedNumbers(db, no, no).isEmpty();
                if (pairs.contains({no, v}) || (m.captured(2).isEmpty() && numbers.contains(no)) || reserved || (in && in->blocked)) {
                    r.from = Plan::Row::Taken;
                    ++p.taken;
                } else {
                    r.from = Plan::Row::File;
                    if (in) {
                        r.range = in->name;
                        usedOf(in).insert(no);
                    }
                }
                if (r.from == Plan::Row::File) {
                    pairs.insert({no, v});
                    numbers.insert(no);
                    top[no] = std::max(top.value(no), v);
                    if (!byTitle.contains(keyOf(it))) byTitle.insert(keyOf(it), no);
                    ++p.given;
                }
                p.rows.push_back(r);
                continue;
            }
        }
        if (sameTitle && !it.title.isEmpty() && byTitle.contains(keyOf(it))) {
            const int no = byTitle.value(keyOf(it));
            if (top.value(no) > 0 && top.value(no) < kMaxVersion) {    // a változat nélküli szám marad magában
                r.no = no;
                r.version = ++top[no];
                r.from = Plan::Row::Same;
                pairs.insert({no, r.version});
                ++p.given;
                p.rows.push_back(r);
                continue;
            }
        }
        if (!range) {
            r.from = Plan::Row::NoRange;
            ++p.left;
            p.rows.push_back(r);
            continue;
        }
        QSet<int> &used = usedOf(range);
        auto ok = [&](int n) {
            const Range *x = c.rangeOf(n);
            return !used.contains(n) && !(x && x->blocked);
        };
        int n = pointer.value(range);
        while (n <= range->to && !ok(n)) ++n;
        if (n > range->to) {
            n = range->from;
            while (n <= range->to && !ok(n)) ++n;
        }
        if (n > range->to) {
            r.from = Plan::Row::Full;
            ++p.left;
        } else {
            used.insert(n);
            pointer[range] = std::max(pointer.value(range), n + 1);
            r.no = n;
            r.version = 1;
            numbers.insert(n);
            pairs.insert({n, 1});
            top[n] = 1;
            if (!byTitle.contains(keyOf(it))) byTitle.insert(keyOf(it), n);
            ++p.given;
        }
        p.rows.push_back(r);
    }
    return p;
}
