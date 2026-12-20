#pragma once

#include <cstdint>
#include <limits>
#include <optional>

namespace eter {

struct OutputLease {
    int owner = 0;
    std::uint64_t fence = 0;
    std::int64_t expires = 0;
};

// The transport supplies the verified identity. This interface belongs at the receiving output.
class OutputAuthorization {
public:
    virtual ~OutputAuthorization() = default;
    virtual bool permits(int authenticatedNode, std::uint64_t fence, std::int64_t now) const = 0;
};

struct AuthorityState {
    std::uint64_t generation = 0;
    OutputLease lease;
    std::int64_t time = 0;
    bool maintenance = false;
};

// An isolated authority model. A deployed authority must persist each accepted transition before
// returning a grant and must use a trusted clock and a single linearizable state store.
class LeaseAuthority final : public OutputAuthorization {
public:
    explicit LeaseAuthority(AuthorityState durable) : state_(durable), valid_(durable.time >= 0 &&
        (!durable.lease.owner || (durable.lease.owner > 0 && durable.lease.fence &&
            durable.lease.fence == durable.generation && durable.lease.expires > durable.time))) {}
    explicit LeaseAuthority(std::nullopt_t) : valid_(false) {}

    AuthorityState snapshot() const { return state_; }

    bool permits(int node, std::uint64_t fence, std::int64_t now) const override
    {
        return valid_ && !state_.maintenance && node > 0 && fence && node == state_.lease.owner &&
               fence == state_.lease.fence && now >= state_.time && now < state_.lease.expires;
    }

    bool grant(int node, std::uint64_t expected, std::int64_t now, std::int64_t ttl)
    {
        if (!canIssue(node, expected, now, ttl) || (state_.lease.owner && now < state_.lease.expires)) return false;
        issue(node, now, ttl);
        return true;
    }

    bool renew(int node, std::uint64_t fence, std::int64_t now, std::int64_t ttl)
    {
        if (!permits(node, fence, now) || !validRange(now, ttl)) return false;
        state_.time = now;
        if (now + ttl > state_.lease.expires) state_.lease.expires = now + ttl;
        return true;
    }

    bool release(int node, std::uint64_t fence, std::int64_t now)
    {
        if (!permits(node, fence, now)) return false;
        state_.time = now;
        state_.lease = {};
        return true;
    }

    // Only the current owner can transfer to a separately authenticated, ready receiver.
    bool handoff(int owner, std::uint64_t fence, int receiver, std::int64_t now, std::int64_t ttl)
    {
        if (owner == receiver || !permits(owner, fence, now) || !canIssue(receiver, fence, now, ttl)) return false;
        issue(receiver, now, ttl);
        return true;
    }

    // Called through the authority's administrative boundary.
    bool maintenance(bool enabled, std::uint64_t expected, std::int64_t now)
    {
        if (!valid_ || now < state_.time || expected != state_.generation ||
            state_.generation == std::numeric_limits<std::uint64_t>::max()) return false;
        state_.maintenance = enabled;
        state_.time = now;
        state_.lease = {};
        ++state_.generation;
        return true;
    }

private:
    static constexpr bool validRange(std::int64_t now, std::int64_t ttl)
    {
        return now >= 0 && ttl > 0 && ttl <= 60 && now <= std::numeric_limits<std::int64_t>::max() - ttl;
    }

    bool canIssue(int node, std::uint64_t expected, std::int64_t now, std::int64_t ttl) const
    {
        return valid_ && !state_.maintenance && node > 0 && expected == state_.generation && now >= state_.time &&
               expected < std::numeric_limits<std::uint64_t>::max() && validRange(now, ttl);
    }

    void issue(int node, std::int64_t now, std::int64_t ttl)
    {
        state_.time = now;
        state_.lease = {node, ++state_.generation, now + ttl};
    }

    AuthorityState state_;
    bool valid_;
};

} // namespace eter
