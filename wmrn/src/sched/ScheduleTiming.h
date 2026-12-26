#pragma once

#include <algorithm>
#include <array>
#include <cstdint>
#include <optional>

namespace eter::timing {

using Milliseconds = std::int64_t;
inline constexpr Milliseconds hourMs = 3'600'000;

// A civil time can map to two instants (fall back) or none (spring forward).
// The station's civil schedule runs once at the first occurrence.
template <typename OffsetAt>
constexpr std::optional<Milliseconds> firstCivilInstant(Milliseconds wall, OffsetAt offsetAt)
{
    std::optional<Milliseconds> first;
    for (const auto sample : std::array{wall - 24 * hourMs, wall, wall + 24 * hourMs}) {
        const auto instant = wall - offsetAt(sample);
        if (instant + offsetAt(instant) == wall && (!first || instant < *first)) first = instant;
    }
    return first;
}

struct RecordingTiming {
    Milliseconds advance;  // Time from the cue to the next start.
    Milliseconds duration; // Time from the cue to the playable end.
};

constexpr RecordingTiming recording(Milliseconds duration, Milliseconds cueIn, Milliseconds cueOut,
                                    Milliseconds mixOut, bool estimateOverlap = true)
{
    duration = std::max<Milliseconds>(0, duration);
    const auto end = cueOut > 0 ? std::min(cueOut, duration) : duration;
    const auto start = std::clamp(cueIn, Milliseconds{0}, end);
    const auto length = end - start;
    // Stored markers are absolute media positions. Preserve the scheduler's fallback for long, unanalysed tracks.
    const auto next = mixOut > 0 ? std::clamp(mixOut, start, end) - start
                                : length - (estimateOverlap && length > 30'000 ? 3'000 : 0);
    return {next, length};
}

enum class MarkerMode { Observe, Wait, Preempt };

struct MarkerTiming {
    Milliseconds start;
    Milliseconds drift; // Positive means early, negative means late.
    bool protectionConflict;
    bool fixedConflict;
};

constexpr MarkerTiming marker(Milliseconds arrival, Milliseconds target, MarkerMode mode,
                              std::optional<Milliseconds> protectedUntil = {},
                              std::optional<Milliseconds> fixedUntil = {})
{
    const bool conflict = mode == MarkerMode::Preempt && protectedUntil && *protectedUntil > target;
    const bool fixedConflict = mode == MarkerMode::Preempt && fixedUntil && *fixedUntil > target;
    auto start = arrival;
    if (mode == MarkerMode::Preempt)
        start = conflict || fixedConflict ? arrival : target;
    if (conflict) start = std::max(start, *protectedUntil);
    if (fixedConflict) start = std::max(start, *fixedUntil);
    if (mode == MarkerMode::Wait)
        start = std::max(arrival, target);
    return {start, target - arrival, conflict, fixedConflict};
}

struct HourTiming {
    Milliseconds remaining;
    Milliseconds carryover;
};

constexpr HourTiming hour(Milliseconds boundary, Milliseconds programEnd)
{
    return {std::max<Milliseconds>(0, boundary - programEnd),
            std::max<Milliseconds>(0, programEnd - boundary)};
}

} // namespace eter::timing
