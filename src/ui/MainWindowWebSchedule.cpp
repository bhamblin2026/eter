// A böngészős stúdió Ütemezés oldala (resources/remote/sched.js): heti rács, generálás és órasémák. A jogot, az aláírást és
// az argumentumok alakját a net/RemoteControl már ellenőrizte. A módosítás ugyanazokat a Database-műveleteket hívja, mint a
// stúdió Ütemező oldala, és a sémaelem mezőit ugyanazok a szabályok kötik, mint ott (SchedulerPage::applySlot). Amit a
// böngészőben nem lehet szerkeszteni (arányok, beszórás, a program saját jelzői), mentéskor megmarad.
#include "i18n.h"
#include "Library.h"
#include "MainWindow.h"
#include "SchedulerPage.h"
#include "db/Database.h"
#include "net/RemoteControl.h"
#include "sched/ExternalPlaylist.h"

#include <QCryptographicHash>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLocale>

namespace {

constexpr int kUndoSteps = 20;
constexpr int kMaxGenDays = 90;

QDate dateOfInt(int day) { return QDate(day / 10000, day / 100 % 100, day % 100); }

QString fillKey(int clockId) { return QStringLiteral("fix_fill_category_clock_%1").arg(clockId); }

// Egy sémaelem a böngészőnek. A sorszám (id) és a megjelenítés nélkül ez adja a séma „változatát” is.
QJsonObject slotJson(const ClockSlot &s)
{
    QJsonArray weights;
    for (const auto &w : s.weights) weights.append(QJsonArray{w.first, w.second});
    return {{"type", s.type}, {"cat", s.categoryId}, {"item", s.itemId}, {"count", s.count}, {"upTo", s.upToFit}, {"own", s.ownOnly},
            {"fixed", s.fixedOffsetS}, {"emin", s.energyMin}, {"emax", s.energyMax}, {"adg", s.adGroupId}, {"back", s.backtime},
            {"note", s.note}, {"sw", s.sweeperCategoryId}, {"duck", s.sweeperDuckDb}, {"in", s.trans.in}, {"out", s.trans.out},
            {"align", s.trans.align}, {"tduck", s.trans.duckDb}, {"fix", s.trans.fixedMode}, {"swin", s.trans.softWindowMin},
            {"searly", s.trans.softEarlyMin}, {"drop", s.trans.drop}, {"hc", s.hookCount}, {"hl", s.hookLenS}, {"hm", s.hookMarkedOnly},
            {"hp", s.hookPick}, {"hw", s.hookWindowMin}, {"hs", s.hookSkip}, {"hu", s.hookUnique}, {"hi", s.hookIntro},
            {"hx", s.hookSfx}, {"ho", s.hookOutro}, {"weights", weights}};
}

// A böngészőből jött mezők az elemre; a hiányzó vagy tartományon kívüli érték nem ronthatja el a sort.
void applySlotJson(ClockSlot &s, const QJsonObject &o)
{
    const QString was = s.type;
    const QString type = o.value("type").toString();
    static const QStringList kTypes{"category", "item", "fill", "note", "ads", "hooks"};
    if (kTypes.contains(type)) s.type = type;
    auto num = [&](const char *k, int min, int max, int dflt) { return std::clamp(o.value(QLatin1String(k)).toInt(dflt), min, max); };
    auto pick = [&](const char *k, const QStringList &allowed, const QString &dflt) {
        const QString v = o.value(QLatin1String(k)).toString();
        return allowed.contains(v) ? v : dflt;
    };
    auto softMode = [&](bool on) {
        s.trans.softWindowMin = on ? num("swin", -1, 10, -1) : -1;
        int early = on ? o.value("searly").toInt(-1) : -1;
        s.trans.softEarlyMin = early == ClockTrans::kSoftAny ? early : std::clamp(early, -1, 10);
    };
    s.sweeperCategoryId = std::max(0, o.value("sw").toInt());
    s.sweeperDuckDb = std::clamp(o.value("duck").toDouble(-6), -30.0, 0.0);
    s.trans.in = pick("in", {"auto", "after", "outro", "cut"}, QStringLiteral("auto"));
    s.trans.out = pick("out", {"auto", "after", "intro"}, QStringLiteral("auto"));
    s.trans.align = num("align", 0, 1, 0);
    s.trans.duckDb = std::clamp(o.value("tduck").toDouble(-6), -30.0, 0.0);
    s.trans.drop = s.type == "note" || s.type == "ads" ? 0 : num("drop", 0, 2, 0);
    if (s.type == "note") {
        s.note = o.value("note").toString().trimmed().left(500);
        s.categoryId = 0;
        s.count = 1;
        s.upToFit = false;
        s.energyMin = s.energyMax = 0;
        s.fixedOffsetS = -1;
        s.sweeperCategoryId = 0;
        return;
    }
    if (s.type == "ads") {
        s.categoryId = s.itemId = 0;
        s.count = num("count", 1, 12, 1);
        s.adGroupId = std::max(0, o.value("adg").toInt());
        s.upToFit = false;
        s.energyMin = s.energyMax = 0;
        s.sweeperCategoryId = 0;
        s.fixedOffsetS = -1;
        s.backtime = o.value("back").toBool();
        s.trans.in = s.trans.out = QStringLiteral("auto");
        s.trans.fixedMode = pick("fix", {"hard", "soft"}, QString());
        softMode(s.trans.fixedMode == QLatin1String("soft"));
        return;
    }
    if (s.type == "hooks") {
        s.categoryId = s.itemId = 0;
        s.weights.clear();
        s.hookCount = num("hc", 1, 5, 3);
        s.hookLenS = num("hl", 3, 30, 8);
        s.hookMarkedOnly = o.value("hm").toBool();
        s.hookPick = num("hp", 0, 2, 0);
        s.hookWindowMin = num("hw", 5, 240, 60);
        s.hookSkip = num("hs", 0, 10, 0);
        s.hookUnique = o.value("hu").toBool();
        s.hookIntro = o.value("hi").toInt();
        s.hookSfx = o.value("hx").toInt();
        s.hookOutro = o.value("ho").toInt();
    } else if (s.type == "item") {
        s.itemId = std::max(0, o.value("item").toInt());
        s.categoryId = 0;
    } else {
        s.categoryId = std::max(0, o.value("cat").toInt());
        s.itemId = 0;
    }
    if (was == QLatin1String("ads") || was == QLatin1String("note")) s.note.clear();
    s.count = s.type == "category" ? num("count", 1, 20, 1) : 1;
    s.upToFit = s.type == "category" && o.value("upTo").toBool();
    s.ownOnly = (s.type == "category" || s.type == "fill") && o.value("own").toBool();
    s.backtime = false;
    const bool energy = s.type != "item" && s.type != "hooks";
    s.energyMin = energy ? num("emin", 0, 5, 0) : 0;
    s.energyMax = energy ? num("emax", 0, 5, 0) : 0;
    if (s.energyMin && s.energyMax && s.energyMin > s.energyMax) std::swap(s.energyMin, s.energyMax);
    s.fixedOffsetS = s.type == "fill" ? -1 : std::clamp(o.value("fixed").toInt(-1), -1, 3599);
    s.trans.fixedMode = s.fixedOffsetS >= 0 ? pick("fix", {"hard", "soft"}, QString()) : QString();
    softMode(s.trans.fixedMode == QLatin1String("soft"));
}

} // namespace

// Egy visszavonható böngészős lépés: ki tette, mi volt előtte, és mi lett utána (ha azóta más változtatott, nem vonható vissza).
struct WebSchedStep {
    QString who, label;
    std::function<bool()> unchanged;
    std::function<void()> revert;
};

static QVector<WebSchedStep> &webSchedUndo()
{
    static QVector<WebSchedStep> steps;
    return steps;
}

static void pushStep(WebSchedStep step)
{
    webSchedUndo().push_back(std::move(step));
    while (webSchedUndo().size() > kUndoSteps) webSchedUndo().removeFirst();
}

// A séma teljes tartalmának lenyomata (az elemek sorszáma nélkül, hogy a visszaállított sor is egyezzen).
static QString clockRev(Database *db, int id)
{
    QJsonObject o;
    for (const Clock &c : db->clocks())
        if (c.id == id) o = {{"name", c.name}, {"color", c.color}};
    o.insert("fill", db->setting(fillKey(id), QString()));
    QJsonArray list;
    for (const ClockSlot &s : db->clockSlots(id)) {
        QJsonObject x = slotJson(s);
        x.insert("flags", s.trans.toString());
        list.append(x);
    }
    o.insert("slots", list);
    return QString::fromLatin1(QCryptographicHash::hash(QJsonDocument(o).toJson(QJsonDocument::Compact), QCryptographicHash::Sha1).toHex().left(16));
}

// A séma elemeinek visszaállítása: a hozzáadott törlődik, a törölt visszakerül, a többi a régi tartalmát és helyét kapja.
static void restoreSlots(Database *db, int clockId, const QVector<ClockSlot> &before)
{
    db->beginBatch();
    QSet<int> have, keep;
    for (const ClockSlot &s : db->clockSlots(clockId)) have.insert(s.id);
    for (const ClockSlot &s : before) keep.insert(s.id);
    for (int id : std::as_const(have))
        if (!keep.contains(id)) db->deleteSlot(id);
    QVector<int> order;
    for (const ClockSlot &s : before) {
        if (have.contains(s.id)) {
            db->updateSlot(s);
            order << s.id;
        } else if (const int id = db->addSlot(s)) {
            order << id;
        }
    }
    db->reorderSlots(clockId, order);
    db->endBatch();
}

static bool clockExists(Database *db, int id)
{
    const int ext = ExternalPlaylists::clockId(db);
    const QVector<Clock> all = db->clocks();
    return id != ext && std::any_of(all.begin(), all.end(), [&](const Clock &c) { return c.id == id; });
}

static bool gridExists(Database *db, int id)
{
    const QVector<WeekGrid> all = db->weekGrids();
    return std::any_of(all.begin(), all.end(), [&](const WeekGrid &g) { return g.id == id; });
}

static QJsonArray clockList(Database *db)
{
    const int ext = ExternalPlaylists::clockId(db);
    const bool extOn = ext && ExternalPlaylists(db).enabled();
    QJsonArray out;
    for (const Clock &c : db->clocks()) {
        QJsonObject o{{"id", c.id}, {"name", c.name}, {"color", c.color}};
        if (c.id == ext) {
            o.insert("ext", true);
            o.insert("name", TR("Külső playlist"));
            if (!extOn) o.insert("off", true);
        }
        out.append(o);
    }
    return out;
}

QJsonObject MainWindow::remoteSchedQuery(const QString &what, const QJsonObject &args)
{
    const QDateTime now = eter::now();
    const QString undo = webSchedUndo().isEmpty() ? QString() : webSchedUndo().last().who;

    if (what == QLatin1String("grid")) {
        const int today = db_->gridFor(now.date());
        int grid = args.value("grid").toInt();
        if (!grid || !gridExists(db_, grid)) grid = today;
        QJsonArray grids;
        for (const WeekGrid &g : db_->weekGrids()) grids.append(QJsonObject{{"id", g.id}, {"name", Database::gridDisplayName(g)}});
        QJsonObject cells;
        const QHash<int, int> all = db_->weekGrid(grid);
        for (auto it = all.cbegin(); it != all.cend(); ++it) cells.insert(QString::number(it.key()), it.value());
        return {{"grid", grid}, {"current", today}, {"active", db_->activeWeekGrid()}, {"grids", grids}, {"clocks", clockList(db_)},
                {"cells", cells}, {"day", now.date().year() * 10000 + now.date().month() * 100 + now.date().day()},
                {"hour", now.time().hour()}, {"undoBy", undo}};
    }

    // Egy órába séma szerkesztéséhez minden: az elemei, a választható kategóriák, blokkcsoportok és színek.
    int id = args.value("id").toInt();
    QJsonArray clocks;
    for (const QJsonValue &v : clockList(db_))
        if (!v.toObject().value("ext").toBool()) clocks.append(v);
    if (!clockExists(db_, id)) id = clocks.isEmpty() ? 0 : clocks.first().toObject().value("id").toInt();
    QJsonArray cats, groups, colors;
    for (const Category &c : db_->itemCategories())
        cats.append(QJsonObject{{"id", c.id}, {"name", c.label()}, {"n", c.branchCount}, {"color", c.color}});
    for (const AdGroup &g : db_->adGroups()) groups.append(QJsonObject{{"id", g.id}, {"name", g.name}});
    for (const auto &c : paletteColors()) colors.append(QJsonArray{c.first, c.second});
    QJsonObject out{{"id", id}, {"clocks", clocks}, {"cats", cats}, {"groups", groups}, {"colors", colors}, {"undoBy", undo}};
    if (!id) return out;
    for (const Clock &c : db_->clocks())
        if (c.id == id) {
            out.insert("name", c.name);
            out.insert("color", c.color);
        }
    out.insert("fill", db_->setting(fillKey(id), QString()));
    out.insert("rev", clockRev(db_, id));
    const QVector<ClockSlot> list = db_->clockSlots(id);
    qint64 total = 0;
    const QVector<SlotText> texts = schedPage_->slotTexts(list, &total);
    QJsonArray slotArr;
    for (int i = 0; i < list.size(); ++i) {
        const ClockSlot &s = list[i];
        QJsonObject o = slotJson(s);
        o.insert("id", s.id);
        o.insert("kind", s.kind);
        o.insert("row", QJsonArray{texts[i].timing, texts[i].kind, texts[i].source, texts[i].estimate, texts[i].trans, texts[i].start});
        if (s.type == "item" && s.itemId) o.insert("itemTitle", s.label);
        if (s.type == "hooks") {
            QJsonObject titles;
            for (int src : {s.hookIntro, s.hookSfx, s.hookOutro})
                if (src > 0) titles.insert(QString::number(src), db_->item(src).title);
            o.insert("titles", titles);
        }
        slotArr.append(o);
    }
    out.insert("slots", slotArr);
    out.insert("totalMs", double(total));
    QStringList injects;
    for (const ClockInject &r : db_->clockInjects(id)) injects << QStringLiteral("%1 %2%").arg(r.label).arg(r.percent);
    if (!injects.isEmpty()) out.insert("injects", injects.join(QStringLiteral(", ")));
    return out;
}

remotectl::Result MainWindow::remoteSchedOp(const remotectl::Device &dev, const QString &cmd, const QJsonObject &args)
{
    using remotectl::Result;
    auto no = [](const QString &why) { return Result{false, why, {}}; };
    const QString who = dev.id;
    Database *db = db_;
    SchedulerPage *page = schedPage_;
    auto done = [&](const QString &msg) {
        page->externalChange();
        return Result{true, msg, {}};
    };

    if (cmd == QLatin1String("sundo")) {
        if (webSchedUndo().isEmpty() || webSchedUndo().last().who != who) return no(TR("A legutóbbi lépést nem te tetted; a stúdió és a többi szerkesztő lépését nem vonhatod vissza."));
        if (!webSchedUndo().last().unchanged()) {
            webSchedUndo().removeLast();
            return no(TR("Azóta a stúdióban is változott, ezért nem vonható vissza."));
        }
        const WebSchedStep step = webSchedUndo().takeLast();
        step.revert();
        return done(TR("visszavonva: %1").arg(step.label));
    }

    if (cmd == QLatin1String("sactive")) {
        const int grid = args.value("grid").toInt(), was = db->activeWeekGrid();
        if (!gridExists(db, grid)) return no(TR("A heti rács már nincs meg."));
        db->setActiveWeekGrid(grid);
        const QString label = TR("az aktív rács beállítása");
        pushStep({who, label, [db, grid] { return db->activeWeekGrid() == grid; }, [db, was] { db->setActiveWeekGrid(was); }});
        return done(label);
    }

    if (cmd == QLatin1String("sgrid")) {
        const int grid = args.value("grid").toInt(), clock = args.value("clock").toInt();
        if (!gridExists(db, grid)) return no(TR("A heti rács már nincs meg."));
        if (clock && clock != ExternalPlaylists::clockId(db) && !clockExists(db, clock)) return no(TR("Az óraséma már nincs meg."));
        const QHash<int, int> old = db->weekGrid(grid);
        QHash<int, int> before;
        for (const QJsonValue &v : args.value("cells").toArray()) before.insert(v.toInt(), old.value(v.toInt()));
        auto write = [db, grid](const QHash<int, int> &cells) {
            db->beginBatch();
            for (auto it = cells.cbegin(); it != cells.cend(); ++it) db->setGrid(grid, it.key() / 100, it.key() % 100, it.value());
            db->endBatch();
        };
        QHash<int, int> after = before;
        for (int &v : after) v = clock;
        write(after);
        const QString label = clock ? TR("%1 óra beállítva.").arg(after.size()) : TR("%1 óra kiürítve.").arg(after.size());
        pushStep({who, label,
                  [db, grid, after] {
                      const QHash<int, int> now = db->weekGrid(grid);
                      for (auto it = after.cbegin(); it != after.cend(); ++it)
                          if (now.value(it.key()) != it.value()) return false;
                      return true;
                  },
                  [write, before] { write(before); }});
        return done(label);
    }

    if (cmd == QLatin1String("sgen")) {
        const QDate from = dateOfInt(args.value("from").toInt()), to = dateOfInt(args.value("to").toInt());
        const int a = args.value("h1").toInt(), b = args.value("h2").toInt();
        const bool replace = args.value("replace").toBool();
        const QDateTime now = eter::now();
        if (!from.isValid() || !to.isValid() || to < from || now.date().daysTo(to) > kMaxGenDays) return no(TR("Érvénytelen időszak."));
        if (!db->hasWeekGrid() && !ExternalPlaylists(db).enabled()) return no(TR("A heti rács üres: előbb rendelj sémát legalább egy órához."));
        // Ugyanaz a kiválasztás, mint a stúdió generálás ablakában (a már elmúlt órák nélkül; éjfélen átnyúló sáv is lehet).
        const QDateTime thisHour = eter::hourStart(now);
        QVector<QDateTime> hours;
        QStringList noClock;
        int had = 0;
        for (QDate d = std::max(from, now.date()); d <= to; d = d.addDays(1))
            for (int slot = 0; slot < eter::daySlots(d); ++slot) {
                if (!eter::slotExists(d, slot)) continue;
                const int k = eter::slotHour(d, slot);
                const bool in = a <= b ? (k >= a && k <= b) : (k >= a || k <= b);
                const QDateTime t = eter::slotStart(d, slot);
                if (!in || t < thisHour) continue;
                hours << t;
                if (!db->clockAt(t)) noClock << QLocale().toString(t, QStringLiteral("MM.dd. HH:00"));
                else if (db->playlistGenerated(db->playlistFor(t))) ++had;
            }
        if (hours.isEmpty()) return no(TR("A megadott időszakban nincs hátralévő óra."));
        QStringList parts{page->generateForWeb(hours, replace)};
        if (had && !replace) parts << TR("ebből %1 már kész, marad").arg(had);
        if (!noClock.isEmpty())
            parts << TR("%1 órához nincs séma a heti rácsban").arg(noClock.size()) + QStringLiteral(": ") + noClock.mid(0, 6).join(QStringLiteral(", "))
                         + (noClock.size() > 6 ? QStringLiteral(" …") : QString());
        return {true, parts.join(QStringLiteral(" · ")), {}};
    }

    // Órasémák
    const QString color = args.value("color").toString(), name = args.value("name").toString().trimmed();
    if (cmd == QLatin1String("snew") || cmd == QLatin1String("scopy")) {
        if (cmd == QLatin1String("scopy") && !clockExists(db, args.value("id").toInt())) return no(TR("Az óraséma már nincs meg."));
        QString err;
        int id = 0;
        if (cmd == QLatin1String("snew")) {
            id = db->addClock(name, color, &err);
        } else {
            id = db->duplicateClock(args.value("id").toInt(), name);
            if (id) db->setSetting(fillKey(id), db->setting(fillKey(args.value("id").toInt()), QString()));
        }
        if (!id) return no(err.isEmpty() ? TR("Ilyen nevű óraséma már van.") : err);
        const QString label = TR("új óraséma: %1").arg(name), rev = clockRev(db, id);
        const QHash<int, int> none;
        pushStep({who, label,
                  [db, id, rev] {
                      for (const WeekGrid &g : db->weekGrids())
                          for (int v : db->weekGrid(g.id))
                              if (v == id) return false;        // időközben beosztották
                      return clockRev(db, id) == rev;
                  },
                  [db, id] { db->deleteClock(id); }});
        return done(label);
    }

    const int clock = args.value(cmd == QLatin1String("sclock") || cmd == QLatin1String("sdel") ? "id" : "clock").toInt();
    if (!clockExists(db, clock)) return no(TR("Az óraséma már nincs meg."));
    if (cmd == QLatin1String("sdel")) {
        db->deleteClock(clock);
        webSchedUndo().clear();             // a törölt sémára hivatkozó lépések már nem vonhatók vissza
        return done(TR("óraséma törölve"));
    }
    if (cmd == QLatin1String("sclock")) {
        Clock was;
        for (const Clock &c : db->clocks())
            if (c.id == clock) was = c;
        const QString fill = args.value("fill").toString(), oldFill = db->setting(fillKey(clock), QString());
        QString err;
        if (!db->updateClock(clock, name, color, &err)) return no(err);
        db->setSetting(fillKey(clock), fill);
        const QString label = TR("óraséma módosítva: %1").arg(name), rev = clockRev(db, clock);
        pushStep({who, label, [db, clock, rev] { return clockRev(db, clock) == rev; },
                  [db, clock, was, oldFill] {
                      db->updateClock(clock, was.name, was.color);
                      db->setSetting(fillKey(clock), oldFill);
                  }});
        return done(label);
    }

    // Sémaelemek
    const QVector<ClockSlot> before = db->clockSlots(clock);
    QVector<int> order, chosen;
    for (const ClockSlot &s : before) order << s.id;
    const QJsonArray asked = args.value("ids").toArray();
    for (int id : std::as_const(order))
        if (asked.contains(id)) chosen << id;           // a séma sorrendjében
    QString label;

    if (cmd == QLatin1String("sadd")) {
        const QVector<Category> cats = db->itemCategories();
        if (cats.isEmpty()) return no(TR("Előbb hozz létre kategóriát a hangtárban."));
        const int after = int(order.indexOf(args.value("after").toInt()));
        const int at = after < 0 ? int(order.size()) : after + 1;
        ClockSlot s;
        s.clockId = clock;
        s.type = QStringLiteral("category");
        s.categoryId = at > 0 && before[at - 1].categoryId ? before[at - 1].categoryId : cats.first().id;
        const int id = db->addSlot(s);
        if (!id) return no(TR("a beszúrás nem sikerült"));
        order.insert(at, id);
        db->reorderSlots(clock, order);
        label = TR("sémaelem hozzáadva");
    } else if (cmd == QLatin1String("sslot")) {
        if (args.value("rev").toString() != clockRev(db, clock)) return no(TR("A sémát közben a stúdió vagy más módosította; nem írtam felül. Nézd meg, és mentsd újra."));
        const int row = int(order.indexOf(args.value("id").toInt()));
        if (row < 0) return no(TR("a sor már nem létezik"));
        ClockSlot s = before[row];
        applySlotJson(s, args.value("slot").toObject());
        const QVector<Category> cats = db->itemCategories();
        auto hasCat = [&](int c) { return std::any_of(cats.begin(), cats.end(), [&](const Category &x) { return x.id == c; }); };
        if ((s.type == "category" || s.type == "fill") && !hasCat(s.categoryId)) return no(TR("Válassz kategóriát."));
        if (s.type == "item" && !db->item(s.itemId).id) return no(TR("Az elem már nincs a hangtárban."));
        if (s.sweeperCategoryId && !hasCat(s.sweeperCategoryId)) s.sweeperCategoryId = 0;
        for (int *src : {&s.hookIntro, &s.hookSfx, &s.hookOutro})
            if ((*src > 0 && !db->item(*src).id) || (*src < 0 && !hasCat(-*src))) *src = 0;
        db->updateSlot(s);
        label = TR("sémaelem mentve");
    } else if (chosen.isEmpty()) {
        return no(TR("a sor már nem létezik"));
    } else if (cmd == QLatin1String("sdelslot")) {
        db->beginBatch();
        for (int id : std::as_const(chosen)) db->deleteSlot(id);
        db->endBatch();
        label = TR("%1 sor törölve").arg(chosen.size());
    } else if (cmd == QLatin1String("sdup")) {
        int at = int(order.indexOf(chosen.last())) + 1;
        db->beginBatch();
        for (const ClockSlot &s : before)
            if (chosen.contains(s.id))
                if (const int id = db->addSlot(s)) order.insert(at++, id);
        db->reorderSlots(clock, order);
        db->endBatch();
        label = TR("%1 sor kettőzve").arg(chosen.size());
    } else if (cmd == QLatin1String("smove")) {
        const int target = args.value("before").toInt();
        if (chosen.contains(target)) return no(TR("a célhely már nem létezik"));
        for (int id : std::as_const(chosen)) order.removeOne(id);
        int at = target ? int(order.indexOf(target)) : int(order.size());
        if (at < 0) return no(TR("a célhely már nem létezik"));
        for (int id : std::as_const(chosen)) order.insert(at++, id);
        db->reorderSlots(clock, order);
        label = TR("%1 sor áthelyezve").arg(chosen.size());
    } else {
        return no(TR("ismeretlen parancs"));
    }
    const QString rev = clockRev(db, clock);
    pushStep({who, label, [db, clock, rev] { return clockRev(db, clock) == rev; }, [db, clock, before] { restoreSlots(db, clock, before); }});
    return done(label);
}
