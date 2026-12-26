#pragma once
#include <cstdint>

namespace eter::timing {

struct PreflightHistory {
    std::int64_t first = 0, last = 0, resolved = 0, acknowledged = 0;
    int occurrences = 0;

    void observe(std::int64_t now)
    {
        if (!first) first = now;
        if (!occurrences || resolved) {
            ++occurrences;
            resolved = 0;
            acknowledged = 0;
        }
        last = now;
    }

    void closeIfCovered(bool covered, std::int64_t now)
    {
        if (covered && first && !resolved) resolved = now;
    }
};

} // namespace eter::timing
