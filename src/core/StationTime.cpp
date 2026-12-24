#include "core/StationTime.h"

#include <QHash>
#include <QStringList>
#include <QTimeZone>
#include <algorithm>
#include <atomic>
#include <mutex>

namespace {
std::mutex gM;
QTimeZone gZone;                                        // érvénytelen: a gép időzónája
QByteArray gId;
std::atomic<qint64> gOffsetMs{0};

struct Day {
    int fold = -1;                                      // az ismétlődő óra
    qint64 second = 0;                                  // a második alkalom kezdete
    int hours = 24;
};
QHash<qint64, Day> gDays;                               // Julián-nap → a nap szerkezete

QTimeZone zone()
{
    std::lock_guard<std::mutex> l(gM);
    return gZone;
}

QDateTime make(qint64 ms, const QTimeZone &z)
{
    return z.isValid() ? QDateTime::fromMSecsSinceEpoch(ms, z) : QDateTime::fromMSecsSinceEpoch(ms);
}

qint64 offsetAt(qint64 secs, const QTimeZone &z) { return make(secs * 1000, z).offsetFromUtc(); }

// A faliórás idő lehetséges pillanatai. 2 = kétszer van (first < second), 1 = egyszer, 0 = kimarad (first: ahova eltolódik).
int resolve(const QDate &d, const QTime &t, const QTimeZone &z, qint64 *first, qint64 *second)
{
    const qint64 wall = (d.toJulianDay() - 2440588) * 86400 + QTime(0, 0).secsTo(t);
    const qint64 o1 = offsetAt(wall - 86400, z), o2 = offsetAt(wall + 86400, z);
    const qint64 a = wall - o1, b = wall - o2;
    const bool okA = offsetAt(a, z) == o1, okB = offsetAt(b, z) == o2;
    *first = *second = a;
    if (o1 == o2) return 1;
    if (okA && okB) {
        *first = std::min(a, b);
        *second = std::max(a, b);
        return 2;
    }
    if (okA) return 1;
    if (okB) {
        *first = *second = b;
        return 1;
    }
    return 0;
}

Day dayOf(const QDate &d)
{
    if (!d.isValid()) return {};
    QTimeZone z;
    {
        std::lock_guard<std::mutex> l(gM);
        const auto it = gDays.constFind(d.toJulianDay());
        if (it != gDays.cend()) return *it;
        z = gZone;
    }
    Day out;
    qint64 a = 0, b = 0, x = 0;
    resolve(d, QTime(0, 0), z, &a, &x);
    resolve(d.addDays(1), QTime(0, 0), z, &b, &x);
    out.hours = int((b - a + 1800) / 3600);
    if (b - a == 25 * 3600)                             // csak az egész órás átállítás ad külön órát
        for (int h = 0; h < 24; ++h) {
            qint64 f = 0, s = 0;
            if (resolve(d, QTime(h, 0), z, &f, &s) == 2 && s - f == 3600) {
                out.fold = h;
                out.second = s;
                break;
            }
        }
    if (out.fold < 0 && out.hours > 24) out.hours = 24;
    std::lock_guard<std::mutex> l(gM);
    if (gDays.size() > 4000) gDays.clear();
    gDays.insert(d.toJulianDay(), out);
    return out;
}
}

QDateTime eter::wallNow() { return make(QDateTime::currentMSecsSinceEpoch(), zone()); }
QDateTime eter::now() { return make(QDateTime::currentMSecsSinceEpoch() + gOffsetMs.load(), zone()); }
QDate eter::today() { return now().date(); }
void eter::setClockOffsetMs(qint64 ms) { gOffsetMs = ms; }

bool eter::setStationZone(const QByteArray &id)
{
    const QTimeZone z = id.isEmpty() ? QTimeZone() : QTimeZone(id);
    const bool ok = id.isEmpty() || z.isValid();
    std::lock_guard<std::mutex> l(gM);
    gZone = ok ? z : QTimeZone();
    gId = ok ? id : QByteArray();
    gDays.clear();
    return ok;
}

QByteArray eter::stationZone()
{
    std::lock_guard<std::mutex> l(gM);
    return gId;
}

QByteArray eter::effectiveZone()
{
    const QByteArray id = stationZone();
    return id.isEmpty() ? QTimeZone::systemTimeZoneId() : id;
}

bool eter::differsFromComputer(const QDateTime &t)
{
    return QDateTime::fromMSecsSinceEpoch(t.toMSecsSinceEpoch()).offsetFromUtc() != local(t).offsetFromUtc();
}

QDateTime eter::local(qint64 secs) { return make(secs * 1000, zone()); }
QDateTime eter::local(const QDateTime &t) { return t.isValid() ? make(t.toMSecsSinceEpoch(), zone()) : QDateTime(); }

QDateTime eter::at(const QDate &d, const QTime &t, bool second)
{
    if (!d.isValid() || !t.isValid()) return {};
    const QTimeZone z = zone();
    qint64 a = 0, b = 0;
    resolve(d, t, z, &a, &b);
    return make((second ? b : a) * 1000 + t.msec(), z);
}

QDateTime eter::dayStart(const QDate &d) { return at(d, QTime(0, 0)); }

QDateTime eter::hourStart(const QDateTime &t)
{
    const QTime c = t.time();
    return t.addMSecs(-(qint64(c.minute()) * 60000 + c.second() * 1000 + c.msec()));
}

int eter::slotOf(const QDateTime &t)
{
    const int h = t.time().hour();
    const Day d = dayOf(t.date());
    if (d.fold < 0 || h < d.fold) return h;
    if (h > d.fold) return h + 1;
    return t.toSecsSinceEpoch() >= d.second ? h + 1 : h;
}

int eter::slotHour(const QDate &date, int slot)
{
    const Day d = dayOf(date);
    return std::clamp(d.fold >= 0 && slot > d.fold ? slot - 1 : slot, 0, 23);
}

bool eter::slotSecond(const QDate &date, int slot)
{
    const Day d = dayOf(date);
    return d.fold >= 0 && slot == d.fold + 1;
}

QDateTime eter::slotStart(const QDate &d, int slot) { return at(d, QTime(slotHour(d, slot), 0), slotSecond(d, slot)); }

int eter::daySlots(const QDate &d) { return dayOf(d).fold >= 0 ? 25 : 24; }
int eter::dayHours(const QDate &d) { return dayOf(d).hours; }

bool eter::slotExists(const QDate &d, int slot)
{
    if (slot < 0 || slot >= daySlots(d)) return false;
    return dayOf(d).hours >= 24 || !inGap(d, QTime(slot, 0));
}

bool eter::inGap(const QDate &d, const QTime &t)
{
    qint64 a = 0, b = 0;
    return d.isValid() && t.isValid() && dayOf(d).hours < 24 && resolve(d, t, zone(), &a, &b) == 0;
}

QString eter::slotName(const QDate &d, int slot)
{
    const Day x = dayOf(d);
    QString s = QStringLiteral("%1:00").arg(slotHour(d, slot), 2, 10, QLatin1Char('0'));
    if (x.fold >= 0 && slot == x.fold) s += QStringLiteral(" A");
    if (x.fold >= 0 && slot == x.fold + 1) s += QStringLiteral(" B");
    return s;
}

QString eter::foldMark(const QDateTime &t)
{
    if (!t.isValid()) return {};
    const Day x = dayOf(t.date());
    if (x.fold < 0 || t.time().hour() != x.fold) return {};
    return t.toSecsSinceEpoch() >= x.second ? QStringLiteral(" B") : QStringLiteral(" A");
}

int eter::keyOf(const QDateTime &t)
{
    const QDate d = t.date();
    return (d.year() * 10000 + d.month() * 100 + d.day()) * 100 + slotOf(t);
}

QDate eter::keyDate(int key)
{
    const int d = key / 100;
    return QDate(d / 10000, d / 100 % 100, d % 100);
}

QDateTime eter::keyStart(int key) { return slotStart(keyDate(key), key % 100); }
QString eter::keyHourName(int key) { return slotName(keyDate(key), key % 100); }

eter::Shift eter::nextShift(const QDateTime &after)
{
    const QTimeZone z = zone();
    qint64 lo = after.toSecsSinceEpoch();
    const qint64 o = offsetAt(lo, z);
    qint64 hi = lo;
    for (int day = 0; day < 370; ++day) {
        lo = hi;
        hi = lo + 86400;
        if (offsetAt(hi, z) == o) continue;
        while (hi - lo > 1) {
            const qint64 m = (lo + hi) / 2;
            (offsetAt(m, z) == o ? lo : hi) = m;
        }
        Shift s;
        s.at = make(hi * 1000, z);
        s.deltaS = int(offsetAt(hi, z) - o);
        s.to = s.at.time();
        s.from = s.to.addSecs(-s.deltaS);
        return s;
    }
    return {};
}

static eter::ShiftRules gRules;
eter::ShiftRules eter::shiftRules()
{
    std::lock_guard<std::mutex> l(gM);
    return gRules;
}
void eter::setShiftRules(const ShiftRules &r)
{
    std::lock_guard<std::mutex> l(gM);
    gRules = r;
}
QString eter::ShiftRules::toString() const
{
    return QStringLiteral("%1,%2,%3,%4,%5,%6").arg(int(fallOwn)).arg(int(fallEvents)).arg(int(fallAds)).arg(int(springEvents)).arg(int(springAds)).arg(warnDays);
}
eter::ShiftRules eter::ShiftRules::fromString(const QString &s)
{
    ShiftRules r;
    const QStringList p = s.split(QLatin1Char(','));
    if (p.size() != 6) return r;
    r.fallOwn = p[0].toInt();
    r.fallEvents = p[1].toInt();
    r.fallAds = p[2].toInt();
    r.springEvents = p[3].toInt();
    r.springAds = p[4].toInt();
    r.warnDays = std::clamp(p[5].toInt(), 0, 30);
    return r;
}

bool eter::summerTime(const QDateTime &t) { return t.isDaylightTime(); }

QString eter::iso(const QDateTime &t, bool ms)
{
    return t.isValid() ? t.toOffsetFromUtc(t.offsetFromUtc()).toString(ms ? Qt::ISODateWithMs : Qt::ISODate) : QString();
}

QDateTime eter::fromIso(const QString &s)
{
    const QDateTime t = QDateTime::fromString(s, Qt::ISODateWithMs);
    if (!t.isValid()) return {};
    return t.timeSpec() == Qt::LocalTime ? at(t.date(), t.time()) : local(t);
}

QString eter::isoWall(const QDateTime &t) { return t.toString(QStringLiteral("yyyy-MM-ddTHH:mm:ss")); }
