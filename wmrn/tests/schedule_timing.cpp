#include "sched/ScheduleTiming.h"

#include <cassert>
#include <iostream>

using namespace eter::timing;

int main()
{
    // A saved mix point is relative to the file, while the advance is relative to the cue.
    constexpr auto mixed = recording(120'000, 10'000, 98'000, 92'500);
    static_assert(mixed.advance == 82'500 && mixed.duration == 88'000);
    static_assert(recording(120'000, 10'000, 98'000, 110'000).advance == 88'000);
    static_assert(recording(120'000, 10'000, 98'000, 1).advance == 0);
    static_assert(recording(20'000, 25'000, 12'000, 0).duration == 0);
    static_assert(recording(20'000, -1, 90'000, 0).advance == 20'000);
    static_assert(recording(-1, 0, 0, 0).advance == 0);
    static_assert(recording(61'000, 0, 0, 0).advance == 58'000);
    static_assert(recording(61'000, 0, 0, 0, false).advance == 61'000);

    static_assert(marker(9'000, 10'000, MarkerMode::Wait).start == 10'000);
    static_assert(marker(9'000, 10'000, MarkerMode::Observe).start == 9'000);
    static_assert(marker(11'010, 10'000, MarkerMode::Wait).drift == -1'010);
    static_assert(marker(11'010, 10'000, MarkerMode::Wait).start == 11'010);
    static_assert(marker(11'010, 10'000, MarkerMode::Preempt).start == 10'000);
    static_assert(!marker(9'000, 10'000, MarkerMode::Preempt, 10'000).protectionConflict);
    constexpr auto conflict = marker(9'000, 10'000, MarkerMode::Preempt, 13'000);
    static_assert(conflict.protectionConflict && conflict.start == 13'000 && conflict.drift == 1'000);

    constexpr Milliseconds midnight = 1'893'542'400'000;
    static_assert(hour(midnight, midnight - 480).remaining == 480);
    static_assert(hour(midnight, midnight).remaining == 0 && hour(midnight, midnight).carryover == 0);
    static_assert(hour(midnight, midnight + hourMs + 120).carryover == hourMs + 120);

    // An accelerated day across midnight detects per-recording or per-hour rounding.
    constexpr auto shortItem = recording(2001, 100, 0, 0);
    Milliseconds cursor = midnight - 12 * hourMs;
    for (int slot = 0; slot < 24; ++slot) {
        const auto boundary = cursor + hourMs;
        for (int item = 0; item < 1800; ++item)
            cursor += shortItem.advance;
        const auto occupancy = hour(boundary, cursor);
        assert(occupancy.remaining == 178'200 && occupancy.carryover == 0);
        cursor = marker(cursor, boundary, MarkerMode::Wait).start;
    }
    assert(cursor == midnight + 12 * hourMs);
    std::cout << "Schedule timing checks passed\n";
}
