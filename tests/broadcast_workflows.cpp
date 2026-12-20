#include "sched/BroadcastEvidence.h"
#include "sched/OwnershipAuthority.h"

#include <cassert>

using namespace eter;

struct SimulatedOutput {
    const OutputAuthorization *authority = nullptr;
    bool write(int authenticatedPeer, std::uint64_t fence, std::int64_t now) const
    {
        return authority && authority->permits(authenticatedPeer, fence, now);
    }
};

int main()
{
    assert(classifyLocalPlay(LocalEnd::Finished, false, true, 120) == EventClass::Completed);
    assert(classifyLocalPlay(LocalEnd::Finished, false, true, 0) == EventClass::Unconfirmed);
    assert(classifyLocalPlay(LocalEnd::Finished, true, true, 120) == EventClass::Recovered);
    assert(classifyLocalPlay(LocalEnd::Open, false, false, 0) == EventClass::Unconfirmed);
    assert(classifyLocalPlay(LocalEnd::Mixed, false, true, 120) == EventClass::PartiallyPlayed);
    assert(classifyLocalPlay(LocalEnd::Stopped, false, true, 120) == EventClass::ManuallyStopped);
    assert(classifyLocalPlay(LocalEnd::Error, false, false, 0) == EventClass::Interrupted);

    LeaseAuthority authority(AuthorityState{});
    SimulatedOutput output{&authority};
    assert(!authority.grant(0, 0, 10, 10));
    assert(authority.grant(1, 0, 10, 10));
    assert(!authority.grant(2, 0, 10, 10));
    assert(!authority.grant(2, 1, 19, 10));
    assert(!output.write(2, 1, 19));
    assert(output.write(1, 1, 19));
    assert(!output.write(1, 1, 20));
    assert(!authority.renew(1, 1, 20, 10));
    assert(authority.grant(2, 1, 20, 10));

    LeaseAuthority restarted(authority.snapshot());
    output.authority = nullptr;
    assert(!output.write(2, 2, 21));
    output.authority = &restarted;
    assert(!output.write(1, 1, 21));
    assert(!restarted.grant(1, 1, 21, 10));
    assert(restarted.renew(2, 2, 21, 10));
    assert(!restarted.handoff(1, 1, 2, 21, 10));
    assert(restarted.handoff(2, 2, 1, 22, 10));
    assert(!restarted.handoff(2, 2, 1, 22, 10));
    LeaseAuthority afterHandback(restarted.snapshot());
    output.authority = &afterHandback;
    assert(!output.write(2, 2, 23));
    assert(output.write(1, 3, 23));
    assert(afterHandback.maintenance(true, 3, 24));
    assert(!output.write(1, 3, 24));
    assert(!afterHandback.grant(2, 4, 24, 10));
    assert(afterHandback.maintenance(false, 4, 25));
    assert(afterHandback.grant(2, 5, 25, 10));
    assert(!afterHandback.release(2, 5, 25));
    assert(afterHandback.release(2, 6, 25));
    assert(!output.write(2, 6, 25));

    LeaseAuthority missing(std::nullopt);
    assert(!missing.grant(1, 0, 12, 10));
    assert(!missing.permits(1, 1, 12));
    LeaseAuthority invalid({1, {1, 2, 99}, 10, false});
    assert(!invalid.permits(1, 2, 12));
    assert(!invalid.grant(2, 1, 12, 10));
}
