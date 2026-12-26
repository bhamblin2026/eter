#include "sched/BroadcastOwnership.h"
#include "sched/PlayoutRecovery.h"
#include <cassert>
using namespace eter;
using namespace eter::timing;
int main() {
    OwnershipObservation o{};
    o.localNode=o.persistedOwner=o.grantOwner=1;
    o.grantEpoch=o.persistedEpoch=4;
    o.now=100; o.validUntil=101;
    o.ready=o.committed=o.authenticated=o.authorityReachable=o.fenceEnforced=true;
    assert(decideOwnership(o)==OwnershipDecision::Owner);
    auto x=o; x.localNode=2;
    assert(decideOwnership(x)==OwnershipDecision::Standby);
    x=o; x.now=101;
    assert(decideOwnership(x)==OwnershipDecision::Stale);
    x=o; x.persistedOwner=2;
    assert(decideOwnership(x)==OwnershipDecision::Conflict);
    x=o; x.fenceEnforced=false;
    assert(decideOwnership(x)==OwnershipDecision::MissingAuthority);
    for(auto phase:{TransferPhase::Takeover,TransferPhase::Handback}) {
        x=o; x.phase=phase;
        assert(decideOwnership(x)==OwnershipDecision::Transition);
    }
    for(unsigned m=0;m<512;++m) {
        BroadcastReadiness b{bool(m&1),bool(m&2),bool(m&4),bool(m&8),bool(m&16),
                             bool(m&32),bool(m&64),bool(m&128),bool(m&256)};
        for(auto p:{BroadcastPolicy::Manual,BroadcastPolicy::PlaybackOnly,BroadcastPolicy::Standby,
                    BroadcastPolicy::ConditionalAutomatic,BroadcastPolicy::ApprovedEmergency}) {
            bool expected=(p==BroadcastPolicy::ConditionalAutomatic && (m&255)==255)
                       || (p==BroadcastPolicy::ApprovedEmergency && m==511);
            assert(encoderRecoveryAllowed(p,b)==expected);
        }
    }
    RecoveryEvidence r{true,true,true,true,true,true,6*hourMs,8499,10000};
    assert(recoveryAction(r,RecoveryPolicy::Resume)==RecoveryAction::Resume);
    r.position=8500;
    assert(recoveryAction(r,RecoveryPolicy::Resume)==RecoveryAction::Hold);
    assert(recoveryAction(r,RecoveryPolicy::ResumeOrNext)==RecoveryAction::Next);
    r.exactNext=false;
    assert(recoveryAction(r,RecoveryPolicy::ResumeOrNext)==RecoveryAction::Hold);
    r.position=0; ++r.age;
    assert(recoveryAction(r,RecoveryPolicy::Resume)==RecoveryAction::Hold);
    r.age=-1;
    assert(recoveryAction(r,RecoveryPolicy::Resume)==RecoveryAction::Hold);
    r.age=1; r.sameMedia=false;
    assert(recoveryAction(r,RecoveryPolicy::Resume)==RecoveryAction::Hold);
}
