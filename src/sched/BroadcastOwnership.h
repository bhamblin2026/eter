#pragma once

#include <cstdint>

namespace eter {

enum class TransferPhase { Stable, Takeover, Handback };
enum class OwnershipDecision { NotReady, Maintenance, MissingAuthority, Stale, Conflict, Transition, Standby, Owner };

struct OwnershipObservation {
    int localNode = 0;
    int grantOwner = 0;
    int persistedOwner = 0;
    std::uint64_t grantEpoch = 0;
    std::uint64_t persistedEpoch = 0;
    std::int64_t now = 0;
    std::int64_t validUntil = 0;
    TransferPhase phase = TransferPhase::Stable;
    bool ready = false;
    bool maintenance = false;
    bool authorityReachable = false;
    bool authenticated = false;
    bool fenceEnforced = false;
    bool conflictingClaim = false;
    bool committed = false;
};

constexpr OwnershipDecision decideOwnership(const OwnershipObservation &state)
{
    if (state.maintenance) return OwnershipDecision::Maintenance;
    if (!state.ready || state.localNode <= 0) return OwnershipDecision::NotReady;
    if (!state.authorityReachable || !state.authenticated || !state.fenceEnforced)
        return OwnershipDecision::MissingAuthority;
    if (state.conflictingClaim || (state.grantEpoch == state.persistedEpoch &&
        state.persistedOwner > 0 && state.grantOwner != state.persistedOwner))
        return OwnershipDecision::Conflict;
    if (!state.grantEpoch || state.grantEpoch < state.persistedEpoch || state.validUntil <= state.now)
        return OwnershipDecision::Stale;
    if (!state.committed || state.phase != TransferPhase::Stable || state.grantEpoch != state.persistedEpoch)
        return OwnershipDecision::Transition;
    return state.grantOwner == state.localNode ? OwnershipDecision::Owner : OwnershipDecision::Standby;
}

} // namespace eter
