#pragma once

#include "ScheduleTiming.h"

namespace eter::timing {

enum class RecoveryPolicy { Hold, Resume, ResumeOrNext };
enum class RecoveryAction { Normal, Hold, Resume, Next };

enum class RecoveryClass { ExactResume, SafeQueue, Reconcile, EmergencyAvailable, Manual };
enum class BroadcastPolicy { Manual, PlaybackOnly, Standby, ConditionalAutomatic, ApprovedEmergency };

struct RecoveryAssessment {
    bool exactPosition = false;
    bool verifiedNext = false;
    bool unresolvedCommitments = false;
    bool approvedEmergency = false;
};

constexpr RecoveryClass classifyRecovery(const RecoveryAssessment &state)
{
    if (state.exactPosition) return RecoveryClass::ExactResume;
    if (state.unresolvedCommitments) return RecoveryClass::Reconcile;
    if (state.verifiedNext) return RecoveryClass::SafeQueue;
    if (state.approvedEmergency) return RecoveryClass::EmergencyAvailable;
    return RecoveryClass::Manual;
}

struct BroadcastReadiness {
    bool configured = false, authorized = false, ownsBroadcast = false, playbackValidated = false;
    bool audioHealthy = false, encoderAvailable = false, noConflictingBroadcast = false;
    bool coordinationVerified = false, approvedEmergency = false;
};

constexpr bool encoderRecoveryAllowed(BroadcastPolicy policy, const BroadcastReadiness &state)
{
    const bool permitted = policy == BroadcastPolicy::ConditionalAutomatic
        || (policy == BroadcastPolicy::ApprovedEmergency && state.approvedEmergency);
    return permitted && state.configured && state.authorized && state.ownsBroadcast && state.playbackValidated
        && state.audioHealthy && state.encoderAvailable && state.noConflictingBroadcast && state.coordinationVerified;
}

struct RecoveryEvidence {
    bool interrupted = false;
    bool validCheckpoint = false;
    bool automatic = false;
    bool exactQueue = false;
    bool sameMedia = false;
    bool exactNext = false;
    Milliseconds age = 0;
    Milliseconds position = 0;
    Milliseconds duration = 0;
};

constexpr RecoveryAction recoveryAction(const RecoveryEvidence &saved, RecoveryPolicy policy)
{
    if (!saved.interrupted) return RecoveryAction::Normal;
    if (policy == RecoveryPolicy::Hold || !saved.validCheckpoint || !saved.automatic
        || saved.age < 0 || saved.age > 6 * hourMs) return RecoveryAction::Hold;
    if (saved.exactQueue && saved.sameMedia && saved.position >= 0
        && saved.duration > 1500 && saved.position < saved.duration - 1500) return RecoveryAction::Resume;
    if (policy == RecoveryPolicy::ResumeOrNext && saved.exactNext) return RecoveryAction::Next;
    return RecoveryAction::Hold;
}

} // namespace eter::timing
