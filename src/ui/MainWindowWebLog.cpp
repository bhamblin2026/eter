// A böngészős stúdió Napló és Riportok oldala (resources/remote/log.js): a lekérdezések és a napi szerkesztés. A jogot, az
// aláírást és az argumentumok alakját a net/RemoteControl már ellenőrizte. A szerkesztés ugyanazokat a műveleteket hívja,
// mint a Playlist szerkesztő „Generált napok” nézete (dayOps_), így a zárolás, a védett sorok és a visszavonás is ugyanaz.
#include "i18n.h"
#include "CommandPalette.h"
#include "MainWindow.h"
#include "db/Database.h"

#include "PlaylistEditorPage.h"
#include "net/RemoteControl.h"

#include <QJsonArray>
#include <QJsonObject>

namespace {

constexpr qint64 kShortMs = 3600000 - 120000;     // ennél rövidebb generált órát „rövid”-nek jelöljük
constexpr int kReportPage = 500;                  // egy válaszban legfeljebb ennyi riportsor
constexpr int kMaxReportDays = 92;

QDate dayOfInt(int day) { return QDate(day / 10000, day / 100 % 100, day % 100); }
int intOfDay(const QDate &d) { return d.year() * 10000 + d.month() * 100 + d.day(); }

} // namespace

// A sor a böngészőnek: kezdés (HH:mm:ss), cím, típus, hossz, állapot.
static QJsonObject webRow(int id, const QDateTime &start, const QString &title, const QString &artist, const QString &kind, qint64 lenMs, const char *st)
{
    return {{"id", id}, {"start", start.isValid() ? start.toString(QStringLiteral("HH:mm:ss")) : QString()}, {"title", title}, {"artist", artist},
            {"kind", kind}, {"lenMs", double(std::max<qint64>(0, lenMs))}, {"st", QLatin1String(st)}};
}

QJsonObject MainWindow::remoteLogQuery(const QString &what, const QJsonObject &args)
{
    const QDateTime now = eter::now();
    const int nowKey = Scheduler::keyOf(now);

    if (what == QLatin1String("hours")) {
        int day = args.value("day").toInt();
        if (!day) day = intOfDay(now.date());
        const QDate date = dayOfInt(day);
        if (!date.isValid() || !dayOps_) return {{"hours", QJsonArray()}, {"day", day}, {"today", intOfDay(now.date())}};
        qint64 ms[25] = {};
        int n[25] = {};
        for (const DayRow &r : dayOps_->rows(date))
            if (r.hour >= 0 && r.hour < 25) {
                ms[r.hour] += r.lenMs;
                ++n[r.hour];
            }
        const QHash<int, QString> locks = db_->lockedHours(date);
        QJsonArray hours;
        for (int h = 0; h < 25; ++h) {
            if (!eter::slotExists(date, h)) continue;
            const int key = day * 100 + h;
            const char *st = key < nowKey ? "past" : key == nowKey ? "air" : !n[h] ? "none" : ms[h] < kShortMs ? "short" : "ok";
            QJsonObject o{{"key", key}, {"name", eter::keyHourName(key)}, {"st", QLatin1String(st)}, {"n", n[h]}, {"ms", double(ms[h])}};
            if (locks.contains(h)) o.insert("held", true);
            hours.append(o);
        }
        return {{"day", day}, {"today", intOfDay(now.date())}, {"hours", hours}};
    }

    if (what == QLatin1String("hour")) {
        const int key = args.value("key").toInt();
        const QDate date = dayOfInt(key / 100);
        if (!date.isValid() || !eter::slotExists(date, key % 100) || !dayOps_) return {{"key", key}, {"rows", QJsonArray()}, {"ro", true}};
        const bool past = key < nowKey;
        QJsonArray rows;
        // A lement órák és a mostani óra eddigi része az adásnaplóból jön (csak olvasható).
        if (key <= nowKey) {
            const qint64 from = eter::keyStart(key).toSecsSinceEpoch();
            for (const LogRow &l : db_->logBetween(from, from + 3600)) {
                if (l.endedAt <= 0) continue;               // ami most szól, az a playlist sorai közt van
                rows.append(webRow(0, eter::local(l.startedAt), l.title, l.artist, l.kind, (l.endedAt - l.startedAt) * 1000, "done"));
            }
        }
        if (!past) {
            const QHash<int, QString> locks = db_->lockedHours(date);
            for (const DayRow &r : dayOps_->rows(date)) {
                // A mostani órában a korábbi órákból átcsúszott, még hátralévő sorok is látszanak.
                if (r.hour != key % 100 && !(key == nowKey && r.hour < key % 100)) continue;
                QJsonObject o = webRow(r.entryId, r.start, r.item.title, r.item.artist, r.item.kind, r.lenMs,
                                       r.lock == 1 ? "playing" : r.lock == 2 ? "cued" : "pending");
                if (r.fixedAt.isValid()) o.insert("fixed", r.fixedAt.toString(QStringLiteral("HH:mm")));
                if (r.held || locks.contains(r.hour)) o.insert("held", true);
                if (const QString c = remoteCatColors_.value(r.item.categoryId); !c.isEmpty()) o.insert("cc", c);
                rows.append(o);
            }
        }
        return {{"key", key}, {"ro", past}, {"rows", rows}};
    }

    // Riportok
    const QDate from = dayOfInt(args.value("from").toInt()), to = dayOfInt(args.value("to").toInt());
    if (!from.isValid() || !to.isValid() || to < from || from.daysTo(to) >= kMaxReportDays) return {{"bad", "range"}, {"rows", QJsonArray()}, {"n", 0}};
    const qint64 a = eter::dayStart(from).toSecsSinceEpoch(), b = eter::dayStart(to.addDays(1)).toSecsSinceEpoch();
    const int offset = args.value("offset").toInt();
    auto when = [](qint64 at) { return eter::local(at).toString(QStringLiteral("yyyy-MM-dd HH:mm:ss")); };

    if (what == QLatin1String("report")) {
        const QString kind = args.value("kind").toString();
        const QStringList words = CommandPalette::fold(args.value("q").toString()).split(QLatin1Char(' '), Qt::SkipEmptyParts);
        const QVector<LogRow> log = db_->logBetween(a, b);
        QJsonArray rows;
        int n = 0;
        for (auto it = log.crbegin(); it != log.crend(); ++it) {          // a legfrissebb felül
            if (!kind.isEmpty() && it->kind != kind) continue;
            if (!words.isEmpty()) {
                const QString hay = CommandPalette::fold(it->title + QLatin1Char(' ') + it->artist);
                if (!std::all_of(words.begin(), words.end(), [&](const QString &w) { return hay.contains(w); })) continue;
            }
            if (n++ < offset || rows.size() >= kReportPage) continue;
            rows.append(QJsonArray{when(it->startedAt), it->kind, it->artist, it->title, it->endedAt > 0 ? double(it->endedAt - it->startedAt) * 1000 : -1.0,
                                   it->player, it->mode, it->endReason});
        }
        return {{"rows", rows}, {"n", n}, {"offset", offset}};
    }

    // Reklám adásigazolás: kampányonként a betervezett és az adásba ment darab, alatta az elhangzások.
    struct Sum { QString campaign, client; int sched = 0, aired = 0; qint64 ms = 0; };
    QMap<int, Sum> sum;
    for (const Database::AdScheduled &s : db_->adScheduled(from, to)) {
        Sum &x = sum[s.campaignId];
        x.campaign = s.campaign;
        x.client = s.client;
        ++x.sched;
    }
    const QVector<Database::AdPlay> plays = db_->adPlays(a, b);
    QJsonArray rows;
    for (const Database::AdPlay &p : plays) {
        Sum &x = sum[p.campaignId];
        x.campaign = p.campaign;
        x.client = p.client;
        ++x.aired;
        x.ms += p.durationMs;
    }
    for (int i = offset; i >= 0 && i < plays.size() && rows.size() < kReportPage; ++i)
        rows.append(QJsonArray{when(plays[i].at), plays[i].campaign, plays[i].client, plays[i].title, double(plays[i].durationMs)});
    QJsonArray sums;
    for (const Sum &x : std::as_const(sum)) sums.append(QJsonArray{x.campaign, x.client, x.sched, x.aired, double(x.ms)});
    return {{"sum", sums}, {"rows", rows}, {"n", int(plays.size())}, {"offset", offset}};
}

// Napi szerkesztés a böngészőből: beszúrás egy sor elé vagy az óra végére, áthelyezés, törlés, csere, visszavonás.
remotectl::Result MainWindow::remoteLogOp(const remotectl::Device &dev, const QString &cmd, const QJsonObject &args)
{
    using remotectl::Result;
    auto no = [](const QString &why) { return Result{false, why, {}}; };
    if (!dayOps_) return no(TR("ismeretlen parancs"));
    // A visszavonás és a zárolás tudja, hogy nem a stúdió kezelője dolgozik (nincs felugró ablak, a sajátját vonhatja vissza).
    undoWho_ = dev.name + QStringLiteral("|web:") + dev.id;
    const QString me = undoWho_;
    struct Reset { QString &s; ~Reset() { s.clear(); } } reset{undoWho_};

    if (cmd == QLatin1String("dundo")) {
        if (undo_.isEmpty() || undo_.last().who != me) return no(TR("A legutóbbi lépést nem te tetted; a stúdió és a többi szerkesztő lépését nem vonhatod vissza."));
        const QString label = undo_.last().label;
        undoPlaylist();
        return {true, TR("visszavonva: %1").arg(label), {}};
    }

    const QDateTime now = eter::now();
    const int key = args.value("key").toInt(), before = args.value("before").toInt();
    const QDate date = dayOfInt(key / 100);
    if (!date.isValid() || !eter::slotExists(date, key % 100) || now.date().daysTo(date) > 366) return no(TR("Érvénytelen óra."));
    if (key < Scheduler::keyOf(now)) return no(TR("A lement óra nem szerkeszthető."));
    auto movable = [this](int id) {
        const Row *r = rowById(id);
        return r && (r->state == Row::Pending || r->state == Row::Cued);
    };
    // Csak a még várakozó sorok; a szólót és a betöltöttet innen sem lehet mozgatni vagy törölni.
    QVector<int> ids;
    const QJsonArray asked = cmd == QLatin1String("dswap") ? QJsonArray{args.value("id")} : args.value("ids").toArray();
    for (const QJsonValue &v : asked)
        if (const Row *r = rowById(v.toInt()); r && r->state == Row::Pending && !ids.contains(r->id)) ids << r->id;
    if (before && !movable(before)) return no(TR("a célhely már nem létezik"));
    auto locked = [&](const QVector<int> &rows, int target, int playlist, bool moving) -> QString {
        const QString bad = lockProblem(rows, target, playlist, moving);
        return bad.isEmpty() ? bad : bad + TR(": a stúdióban oldható fel.");
    };

    if (cmd == QLatin1String("dins")) {
        QVector<int> items;
        for (const QJsonValue &v : args.value("items").toArray())
            if (db_->item(v.toInt()).enabled && db_->item(v.toInt()).id) items << v.toInt();
        if (items.isEmpty()) return no(TR("Az elem már nincs a hangtárban."));
        const int playlist = db_->playlistFor(date, key % 100);
        if (const QString bad = locked({}, before ? indexOfRow(before) : -1, playlist, false); !bad.isEmpty()) return no(bad);
        const int had = int(rows_.size());
        dayOps_->insert(items, before, playlist);
        if (int(rows_.size()) == had) return no(TR("a beszúrás nem sikerült"));
        return {true, items.size() == 1 ? TR("beszúrva: %1").arg(db_->item(items.first()).title) : TR("%1 elem beszúrva").arg(items.size()), {}};
    }
    if (ids.isEmpty()) return no(cmd == QLatin1String("dmove") ? TR("Csak a még várakozó sorok rendezhetők át.") : TR("Csak a még várakozó sor törölhető."));
    if (cmd == QLatin1String("dmove")) {
        const int playlist = db_->playlistFor(date, key % 100);
        if (const QString bad = locked(ids, before ? indexOfRow(before) : -1, playlist, true); !bad.isEmpty()) return no(bad);
        dayOps_->move(ids, before, playlist);
        return {true, TR("%1 sor áthelyezve").arg(ids.size()), {}};
    }
    if (cmd == QLatin1String("ddel")) {
        if (const QString bad = locked(ids, -1, 0, false); !bad.isEmpty()) return no(bad);
        dayOps_->remove(ids);
        return {true, TR("%1 sor törölve").arg(ids.size()), {}};
    }
    if (cmd == QLatin1String("dswap")) {
        const Item it = db_->item(args.value("item").toInt());
        if (!it.id || !it.enabled) return no(TR("Az elem már nincs a hangtárban."));
        const Row *old = rowById(ids.first());
        const QString was = old->item.title;
        const int playlist = old->playlistId, at = indexOfRow(old->id);
        if (const QString bad = locked(ids, at, playlist, false); !bad.isEmpty()) return no(bad);
        PlaylistUndo undo(this, TR("csere"));
        dayOps_->insert({it.id}, ids.first(), playlist);
        dayOps_->remove(ids);
        return {true, TR("csere: %1 → %2").arg(was, it.title), {}};
    }
    return no(TR("ismeretlen parancs"));
}
