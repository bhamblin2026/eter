#pragma once

#include "ScheduleTiming.h"

#include <QDateTime>
#include <QString>
#include <QTimeZone>

namespace eter::timing {

inline QDateTime civilInstant(const QDate &date, const QTime &time, const QTimeZone &zone)
{
    if (!date.isValid() || !time.isValid() || !zone.isValid()) return {};
    const auto wall = QDateTime(date, time, Qt::UTC).toMSecsSinceEpoch();
    const auto first = firstCivilInstant(wall, [&](Milliseconds instant) {
        return zone.offsetFromUtc(QDateTime::fromMSecsSinceEpoch(instant, Qt::UTC)) * Milliseconds{1000};
    });
    return first ? QDateTime::fromMSecsSinceEpoch(*first, zone) : QDateTime{};
}

inline QDateTime hourSlot(const QDateTime &time)
{
    return civilInstant(time.date(), QTime(time.time().hour(), 0), time.timeZone());
}

inline QDateTime elapsedHour(const QDateTime &time)
{
    if (!time.isValid()) return {};
    return time.addMSecs(-QTime(time.time().hour(), 0).msecsTo(time.time()));
}

inline QDateTime storedHour(int key, const QTimeZone &zone = QTimeZone::systemTimeZone())
{
    return civilInstant(QDate::fromString(QString::number(key / 100), "yyyyMMdd"), QTime(key % 100, 0), zone);
}

} // namespace eter::timing
