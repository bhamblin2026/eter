#include "sched/ScheduleClock.h"

#include <iostream>

int main()
{
    using namespace eter::timing;
    const QTimeZone zone("America/New_York");
    const auto fall = civilInstant(QDate(2026, 11, 1), QTime(1, 30), zone);
    const auto repeat = fall.addSecs(3600);
    const auto spring = civilInstant(QDate(2027, 3, 14), QTime(3, 0), zone);
    if (!zone.isValid() || !fall.isValid() || fall.offsetFromUtc() != -4 * 3600
        || !repeat.isValid() || repeat.time() != QTime(1, 30) || repeat.offsetFromUtc() != -5 * 3600
        || hourSlot(repeat) != storedHour(2026110101, zone) || hourSlot(repeat) != fall.addSecs(-1800)
        || elapsedHour(repeat).offsetFromUtc() != -5 * 3600 || elapsedHour(repeat).time() != QTime(1, 0)
        || civilInstant(QDate(2027, 3, 14), QTime(2, 30), zone).isValid()
        || !spring.isValid() || spring.offsetFromUtc() != -4 * 3600
        || spring.addSecs(-3600).time() != QTime(1, 0)
        || civilInstant(QDate(2027, 3, 15), QTime(0, 0), zone).addSecs(-3600).date() != QDate(2027, 3, 14)) {
        std::cerr << "America/New_York scheduling transition regression\n";
        return 1;
    }
}
