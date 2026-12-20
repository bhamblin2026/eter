#pragma once

namespace eter::timing {

enum class ReconciliationFinding { Completed, Interrupted, Missed, Deferred, Uncertain, Eligible, ApprovalRequired };

struct ReconciliationEvidence {
    int finished = 0, interrupted = 0, open = 0;
    bool alreadyCompleted = false;
    bool pending = true;
    bool committed = false;
    bool protectedRecording = false;
    bool expiredFixed = false;
    bool deferred = false;
    bool available = true;
    bool durableIdentity = false;
};

constexpr ReconciliationFinding reconcileEvidence(const ReconciliationEvidence &e)
{
    if (e.finished > 1 || (e.finished && (e.interrupted || e.open))) return ReconciliationFinding::Uncertain;
    if (e.alreadyCompleted || (e.finished == 1 && e.durableIdentity)) return ReconciliationFinding::Completed;
    if (e.finished == 1) return ReconciliationFinding::Uncertain;
    if (e.open || e.interrupted) return ReconciliationFinding::Interrupted;
    if (e.deferred) return ReconciliationFinding::Deferred;
    if (e.expiredFixed && e.pending) return ReconciliationFinding::Missed;
    if (!e.available || e.committed || e.protectedRecording || !e.pending) return ReconciliationFinding::ApprovalRequired;
    return ReconciliationFinding::Eligible;
}

constexpr bool mayAcceptCompletion(const ReconciliationEvidence &e)
{
    return e.pending && !e.committed && !e.alreadyCompleted && e.durableIdentity
        && e.finished == 1 && !e.interrupted && !e.open;
}

} // namespace eter::timing
