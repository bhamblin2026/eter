#include "DayPlan.h"

#include "i18n.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QStringList>
#include <algorithm>

qint64 PlanHour::ms() const
{
    qint64 out = 0;
    for (const PlanRow &r : rows)
        if (!r.overlay && !r.parked) out += r.airMs;
    return out;
}

int PlanHour::lockedRows() const
{
    return int(std::count_if(rows.cbegin(), rows.cend(), [](const PlanRow &r) { return r.lock != 0; }));
}

QByteArray DayPlan::toData() const
{
    QJsonObject o{{"v", 1}, {"date", date.toString(Qt::ISODate)}};
    QJsonArray hs;
    for (auto it = hours.cbegin(); it != hours.cend(); ++it) {
        const PlanHour &h = it.value();
        QJsonObject x{{"h", it.key()}};
        if (h.generated) x.insert("gen", true);
        if (h.empty) x.insert("empty", true);
        if (h.locked) x.insert("lock", h.lockInfo.isEmpty() ? QStringLiteral("{}") : h.lockInfo);
        if (!h.program.isEmpty()) x.insert("prog", h.program);
        QJsonArray rows;
        for (const PlanRow &r : h.rows) {
            QJsonObject y{{"i", r.itemId}, {"p", r.path}, {"t", r.title}, {"a", r.artist}, {"ms", double(r.airMs)}};
            if (r.fixS >= 0) y.insert("fix", r.fixS);
            if (!r.trans.isEmpty()) y.insert("tr", r.trans);
            if (r.group) {
                y.insert("g", r.group);
                y.insert("gn", r.groupName);
            }
            if (r.overlay) y.insert("ov", QJsonArray{double(r.overlayMs), r.overlayDb});
            if (!r.note.isEmpty()) y.insert("n", r.note);
            if (r.parked) y.insert("park", true);
            if (r.lock) {
                y.insert("l", r.lock);
                y.insert("li", r.lockInfo);
            }
            if (!r.scheduled) y.insert("man", true);
            if (r.ad) y.insert("ad", true);
            if (r.rot) y.insert("rot", r.rot);
            if (r.campaign) y.insert("c", QJsonArray{r.campaign, double(r.due)});
            rows.push_back(y);
        }
        x.insert("rows", rows);
        hs.push_back(x);
    }
    o.insert("hours", hs);
    QJsonArray ps;
    for (const PlanProgram &p : programs) {
        QJsonArray items;
        for (int id : p.items) items.push_back(id);
        ps.push_back(QJsonObject{{"name", p.name}, {"start", double(p.start)}, {"items", items}, {"set", p.settings}});
    }
    if (!ps.isEmpty()) o.insert("programs", ps);
    return qCompress(QJsonDocument(o).toJson(QJsonDocument::Compact));
}

DayPlan DayPlan::fromData(const QByteArray &data)
{
    DayPlan out;
    const QJsonObject o = QJsonDocument::fromJson(qUncompress(data)).object();
    out.date = QDate::fromString(o.value("date").toString(), Qt::ISODate);
    for (const QJsonValue &v : o.value("hours").toArray()) {
        const QJsonObject x = v.toObject();
        PlanHour h;
        h.generated = x.value("gen").toBool();
        h.empty = x.value("empty").toBool();
        h.locked = x.contains("lock");
        h.lockInfo = x.value("lock").toString();
        h.program = x.value("prog").toString();
        for (const QJsonValue &w : x.value("rows").toArray()) {
            const QJsonObject y = w.toObject();
            PlanRow r;
            r.itemId = y.value("i").toInt();
            r.path = y.value("p").toString();
            r.title = y.value("t").toString();
            r.artist = y.value("a").toString();
            r.airMs = qint64(y.value("ms").toDouble());
            r.fixS = y.value("fix").toInt(-1);
            r.trans = y.value("tr").toString();
            r.group = y.value("g").toInt();
            r.groupName = y.value("gn").toString();
            if (y.contains("ov")) {
                r.overlay = true;
                r.overlayMs = qint64(y.value("ov").toArray().at(0).toDouble());
                r.overlayDb = y.value("ov").toArray().at(1).toDouble();
            }
            r.note = y.value("n").toString();
            r.rot = y.value("rot").toInt();
            r.parked = y.value("park").toBool();
            r.lock = y.value("l").toInt();
            r.lockInfo = y.value("li").toString();
            r.scheduled = !y.value("man").toBool();
            r.ad = y.value("ad").toBool();
            r.campaign = y.value("c").toArray().at(0).toInt();
            r.due = qint64(y.value("c").toArray().at(1).toDouble());
            h.rows.push_back(r);
        }
        out.hours.insert(x.value("h").toInt(), h);
    }
    for (const QJsonValue &v : o.value("programs").toArray()) {
        const QJsonObject x = v.toObject();
        PlanProgram p{x.value("name").toString(), qint64(x.value("start").toDouble()), {}, x.value("set").toString()};
        for (const QJsonValue &i : x.value("items").toArray()) p.items << i.toInt();
        out.programs.push_back(p);
    }
    return out;
}

QVector<PlanRow> DayPlan::collapseAds(const QVector<PlanRow> &rows)
{
    QVector<PlanRow> out;
    for (const PlanRow &r : rows) {
        if (!r.ad) {
            out.push_back(r);
            continue;
        }
        if (r.group && !out.isEmpty() && out.last().ad && out.last().group == r.group) {
            out.last().airMs += r.airMs;
            if (r.itemId) ++out.last().adCount;
            continue;
        }
        PlanRow x = r;
        x.title = TR("Reklámblokk");
        x.artist.clear();
        x.adCount = r.itemId ? 1 : 0;
        x.itemId = 0;
        x.path.clear();
        out.push_back(x);
    }
    return out;
}

static bool sameItem(const PlanRow &a, const PlanRow &b)
{
    if (a.ad || b.ad) return a.ad && b.ad;
    if (a.itemId && b.itemId) return a.itemId == b.itemId;
    return !a.path.isEmpty() && a.path == b.path;
}

QVector<PlanDiff> DayPlan::diff(const QVector<PlanRow> &a, const QVector<PlanRow> &b)
{
    const int n = int(a.size()), m = int(b.size());
    // A leghosszabb közös részsorozat: a változatlan sorok; a köztük maradók párban „cserélt”, a többi új vagy kikerül.
    QVector<QVector<int>> len(n + 1, QVector<int>(m + 1, 0));
    for (int i = n - 1; i >= 0; --i)
        for (int j = m - 1; j >= 0; --j)
            len[i][j] = sameItem(a[i], b[j]) ? len[i + 1][j + 1] + 1 : std::max(len[i + 1][j], len[i][j + 1]);
    QVector<PlanDiff> out;
    QVector<int> oldRows, newRows;
    auto flush = [&] {
        const int both = int(std::min(oldRows.size(), newRows.size()));
        for (int k = 0; k < both; ++k) out.push_back({PlanDiff::Changed, oldRows[k], newRows[k]});
        for (int k = both; k < oldRows.size(); ++k) out.push_back({PlanDiff::Removed, oldRows[k], -1});
        for (int k = both; k < newRows.size(); ++k) out.push_back({PlanDiff::Added, -1, newRows[k]});
        oldRows.clear();
        newRows.clear();
    };
    int i = 0, j = 0;
    while (i < n || j < m) {
        if (i < n && j < m && sameItem(a[i], b[j]) && len[i][j] == len[i + 1][j + 1] + 1) {
            flush();
            const PlanRow &x = a[i], &y = b[j];
            const bool attr = !x.ad && (x.fixS != y.fixS || x.lock != y.lock || x.trans != y.trans || x.note != y.note || x.parked != y.parked);
            out.push_back({PlanDiff::Same, i++, j++, attr});
        } else if (j >= m || (i < n && len[i + 1][j] >= len[i][j + 1])) {
            oldRows << i++;
        } else {
            newRows << j++;
        }
    }
    flush();
    return out;
}

QString DayPlan::diffText(const QVector<PlanDiff> &d)
{
    int n[4] = {}, attr = 0;
    for (const PlanDiff &x : d) {
        ++n[x.kind];
        if (x.kind == PlanDiff::Same && x.attr) ++attr;
    }
    QStringList out;
    if (n[PlanDiff::Added]) out << TR("%1 új").arg(n[PlanDiff::Added]);
    if (n[PlanDiff::Changed]) out << TR("%1 cserélt").arg(n[PlanDiff::Changed]);
    if (n[PlanDiff::Removed]) out << TR("%1 kikerül").arg(n[PlanDiff::Removed]);
    if (attr) out << TR("%1 más beállítású").arg(attr);
    return out.isEmpty() ? TR("változatlan") : out.join(QStringLiteral(", "));
}

QVector<qint64> DayPlan::starts(const QVector<PlanRow> &rows)
{
    QVector<qint64> out;
    qint64 t = 0;
    for (const PlanRow &r : rows) {
        if (r.fixS >= 0) t = r.fixS * 1000LL;
        out << t;
        if (!r.overlay && !r.parked) t += r.airMs;
    }
    return out;
}
