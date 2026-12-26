#pragma once
#include <array>
#include <cstddef>
#include <cstdint>

namespace remotectl {

// A fresh signed snapshot is required for every mutating command. Times come from
// the server's monotonic clock, and each device has its own bounded window.
class SnapshotWindow {
public:
    static constexpr std::int64_t validityMs = 6000;

    void issue(std::int64_t id, std::int64_t now)
    {
        records_[next_] = {id, now};
        next_ = (next_ + 1) % records_.size();
    }

    bool contains(std::int64_t id, std::int64_t now) const
    {
        if (id <= 0 || now < 0) return false;
        for (const auto &record : records_)
            if (record.id == id && now >= record.at && now - record.at < validityMs) return true;
        return false;
    }

    bool consume(std::int64_t id, std::int64_t now)
    {
        if (!contains(id, now)) return false;
        for (auto &record : records_) {
            if (record.id != id) continue;
            record = {};
            return true;
        }
        return false;
    }

private:
    struct Record { std::int64_t id = 0, at = 0; };
    std::array<Record, 16> records_{};
    std::size_t next_ = 0;
};

} // namespace remotectl
