#pragma once

#include "ScheduleTiming.h"

namespace eter::timing {

enum class RecoveryPolicy { Hold, Resume, ResumeOrNext };
enum class RecoveryAction { Normal, Hold, Resume, Next };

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
