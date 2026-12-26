#pragma once

#include <cstdint>

namespace eter {

enum class EventClass { Completed, PartiallyPlayed, Skipped, Missed, Interrupted, ManuallyStopped, Replaced, Recovered, Unconfirmed };
enum class LocalEnd { Open, Finished, Mixed, Stopped, Error };

constexpr EventClass classifyLocalPlay(LocalEnd end, bool recovered, bool measured, std::int64_t frames)
{
    if (end == LocalEnd::Error) return EventClass::Interrupted;
    if (end == LocalEnd::Stopped) return EventClass::ManuallyStopped;
    if (end == LocalEnd::Open || (measured && frames <= 0)) return EventClass::Unconfirmed;
    if (recovered && end == LocalEnd::Finished) return EventClass::Recovered;
    return end == LocalEnd::Finished ? EventClass::Completed : EventClass::PartiallyPlayed;
}

} // namespace eter
