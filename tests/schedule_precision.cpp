#include "sched/PrecisionFill.h"
#include "sched/PlaylistDiagnostics.h"
#include "sched/BroadcastOwnership.h"
#include "sched/RecoveryReconciliation.h"
#include "sched/PlayoutRecovery.h"

#include <cassert>
#include <chrono>
#include <iostream>
#include <set>

using namespace eter::timing;
using namespace std::chrono;

constexpr Milliseconds utc(int y, unsigned m, unsigned d, int h = 0, int min = 0)
{
    return duration_cast<milliseconds>(
        sys_days{year{y}/month{m}/day{d}}.time_since_epoch() + hours{h} + minutes{min}).count();
}

int main()
{
    // Transition instants and offsets from the America/New_York IANA rules.
    constexpr auto offset = [](Milliseconds instant) {
        return instant >= utc(2026, 11, 1, 6) && instant < utc(2027, 3, 14, 7)
            ? -5 * hourMs : -4 * hourMs;
    };
    static_assert(firstCivilInstant(utc(2026, 11, 1, 1, 30), offset) == utc(2026, 11, 1, 5, 30));
    static_assert(firstCivilInstant(utc(2026, 11, 1, 2), offset) == utc(2026, 11, 1, 7));
    static_assert(!firstCivilInstant(utc(2027, 3, 14, 2, 30), offset));
    static_assert(firstCivilInstant(utc(2027, 3, 14, 3), offset) == utc(2027, 3, 14, 7));
    static_assert(firstCivilInstant(utc(2027, 3, 15), offset) == utc(2027, 3, 15, 4));

    constexpr auto firstProtectedEnd = utc(2026, 11, 1, 7, 30);
    constexpr auto secondProtectedEnd = firstProtectedEnd + 2 * hourMs;
    constexpr auto firstMarker = marker(secondProtectedEnd, utc(2026, 11, 1, 6), MarkerMode::Preempt, secondProtectedEnd);
    static_assert(firstMarker.protectionConflict && firstMarker.start == secondProtectedEnd);
    constexpr auto nextMarker = marker(firstMarker.start + 2000, utc(2026, 11, 1, 6), MarkerMode::Preempt,
                                       secondProtectedEnd, firstMarker.start + 5000);
    static_assert(nextMarker.fixedConflict && nextMarker.protectionConflict && nextMarker.start == secondProtectedEnd + 5000);
    static_assert(marker(secondProtectedEnd, utc(2026, 11, 1, 8), MarkerMode::Wait).start == secondProtectedEnd);
    static_assert(hour(utc(2026, 11, 1, 8), secondProtectedEnd).carryover == hourMs + hourMs / 2);

    CorrectionInput exact;
    exact.start = 10'000;
    exact.boundary = 100'000;
    exact.separation = 60'000;
    exact.rows = {{1, 30'000}};
    exact.candidates = {
        {12, 30'000, true, true, false, false, 0, {}},
        {10, 30'000, true, true, false, false, 0, {}},
        {11, 30'000, true, true, false, false, 1, {}},
        {30, 60'000, true, false, false, false, 30, {}},
        {32, 60'000, true, true, false, true, 30, {}},
        {33, 60'000, false, true, false, false, 30, {}},
        {34, 60'000, true, true, false, false, 30, {90'000}},
    };
    auto plan = proposeCorrection(exact);
    assert(plan.status == CorrectionStatus::WithinTolerance);
    assert((plan.addItems == std::vector<int>{10, 11}));
    assert(plan.parkEntries.empty() && plan.proposedDiscrepancy == 0);
    std::reverse(exact.candidates.begin(), exact.candidates.end());
    assert(proposeCorrection(exact).addItems == plan.addItems);
    exact.candidates.push_back({40, 60'000, true, true, false, false, 0, {}});
    assert(proposeCorrection(exact).addItems == std::vector<int>{40});
    exact.rows.push_back({50, 59'000});
    exact.tolerance = 1'000;
    assert(proposeCorrection(exact).addItems.empty());

    CorrectionInput overflow;
    overflow.boundary = hourMs;
    overflow.rows = {{1, hourMs - 30'000, false, true, false, true},
                     {2, 20'000, true, true, true}, {3, 20'000, false, true},
                     {4, 10'000, true, true, true, false, true}};
    plan = proposeCorrection(overflow);
    assert(plan.parkEntries == std::vector<int>{2});
    assert(plan.proposedDiscrepancy == 0 && plan.originalDiscrepancy == -20'000);
    overflow.rows[1].duration = 45'000;
    overflow.rows[2].movable = false;
    overflow.rows[2].duration = 10'000;
    overflow.candidates = {{41, 10'000, true, true, false, false, 0, {}}};
    plan = proposeCorrection(overflow);
    assert(plan.parkEntries == std::vector<int>{2} && plan.addItems == std::vector<int>{41});
    overflow.rows[1].protectedRecording = true;
    assert(proposeCorrection(overflow).status == CorrectionStatus::NoEligibleChange);

    CorrectionInput imaging;
    imaging.boundary = 30'000;
    imaging.rows = {{1, 10'000, true}};
    imaging.imagingBefore = 1;
    imaging.imagingAfter = 1;
    imaging.candidates = {{50, 20'000, true, true, true, false, 100, {}},
                          {51, 20'000, true, true, false, false, 0, {}}};
    assert(proposeCorrection(imaging).addItems == std::vector<int>{51});
    imaging.candidates.pop_back();
    plan = proposeCorrection(imaging);
    assert(plan.addItems.empty() && plan.proposedDiscrepancy == 20'000);

    CorrectionInput order;
    order.boundary = 60'000;
    order.separation = 20'000;
    order.candidates = {{1, 30'000, true, true, false, false, 0, {-10'000}},
                        {2, 30'000, true, true, false, false, 0, {}}};
    assert((proposeCorrection(order).addItems == std::vector<int>{2, 1}));
    order.rows = {{1, 30'000}, {2, 15'000, true}, {3, 10'000, false, true, true}, {4, 15'000, true}};
    order.boundary = 60'000;
    order.maxImaging = 1;
    order.candidates.clear();
    assert(proposeCorrection(order).parkEntries.empty()); // Parking would join two liners.

    CorrectionInput bounded;
    bounded.boundary = 20'001;
    for (int id = 1; id <= 500; ++id)
        bounded.candidates.push_back({id, 1000, true, true, false, false, 0, {}});
    plan = proposeCorrection(bounded);
    assert(plan.status == CorrectionStatus::SearchLimited && plan.visited <= 60'000);
    assert(std::set<int>(plan.addItems.begin(), plan.addItems.end()).size() == plan.addItems.size());

    CorrectionInput beforeMarker;
    beforeMarker.start = 100'000;
    beforeMarker.boundary = 160'000;
    beforeMarker.rows = {{1, 40'000}};
    CorrectionInput betweenMarkers;
    betweenMarkers.boundary = 220'000;
    betweenMarkers.rows = {{2, 50'000, false, true, true}, {3, 30'000, false, true, false, true}};
    CorrectionInput afterMarker;
    afterMarker.boundary = 320'000;
    afterMarker.rows = {{4, 75'000, false, false, false, true}};
    std::vector<TimingWindowInput> clock{{beforeMarker, 10'000}, {betweenMarkers, 5'000}, {afterMarker, 0}};
    const std::vector<FillerCandidate> ids{{100, 20'000, true, true, false, false, 0, {}}};
    const auto preview = proposeWindows(clock, ids);
    assert(preview.size() == 3);
    assert(preview[0].correction.addItems == std::vector<int>{100});
    assert(preview[1].correction.parkEntries == std::vector<int>{2});
    assert(preview[1].originalBoundaryStart == 250'000 && preview[1].proposedBoundaryStart == 220'000);
    assert(preview[2].originalStart == 255'000 && preview[2].proposedStart == 225'000);
    assert(preview[2].correction.addItems.empty()); // A filler selected earlier cannot repeat in this hour.

    const auto findings = diagnosePlaylist({
        {1, 40, 60'000, 100'000, false, true, true, false},
        {2, 40, 60'000, 101'000, false, true, true, false},
        {3, 40, 60'000, 102'000, false, true, false, false},
        {4, 41, 0, 102'000, true, false, false, false},
        {5, 40, 60'000, 103'000, false, true, false, true},
    }, 10'000);
    assert(findings.size() == 5 && findings[0].issue == PlaylistIssue::CommittedRepeat
           && findings[1].issue == PlaylistIssue::PossibleRepeat);

    CorrectionInput substitution;
    substitution.boundary = 10'000;
    substitution.allowLongerReplacement = true;
    substitution.rows = {{1, 6000, false, true, true}};
    substitution.candidates = {{99, 10'000, true, true, false, false, 0, {}}};
    auto substitute = proposeCorrection(substitution);
    assert(substitute.parkEntries == std::vector<int>{1} && substitute.addItems == std::vector<int>{99});
    substitution.rows[0].protectedRecording = true;
    assert(proposeCorrection(substitution).parkEntries.empty());
    substitution.preserveDeadline = true;
    substitution.candidates[0].duration = 4500;
    assert(proposeCorrection(substitution).addItems.empty());

    const auto preflight = preflightPlaylist({{1, 1, 5000, 1000, false, true, true, false,
                                               6000, 0, 5000, true, true}}, 1000, 10000, 0);
    assert(preflight.size() == 3);
    assert(severity(preflight[0].issue) == FindingSeverity::Blocking);
    assert(preflight[1].issue == PlaylistIssue::ProtectedConflict);
    assert(preflight[2].issue == PlaylistIssue::ProgrammingGap);
    static_assert(classifyRecovery({false, true, false, false}) == RecoveryClass::SafeQueue);
    static_assert(classifyRecovery({false, true, true, true}) == RecoveryClass::Reconcile);
    static_assert(classifyRecovery({false, false, false, true}) == RecoveryClass::EmergencyAvailable);
    static_assert(classifyRecovery({false, false, false, false}) == RecoveryClass::Manual);
    static_assert(!encoderRecoveryAllowed(BroadcastPolicy::ConditionalAutomatic,
                                          {true, true, false, true, true, true, true, true, false}));
    static_assert(!encoderRecoveryAllowed(BroadcastPolicy::Standby,
                                          {true, true, true, true, true, true, true, true, true}));
    static_assert(encoderRecoveryAllowed(BroadcastPolicy::ConditionalAutomatic,
                                         {true, true, true, true, true, true, true, true, false}));

    constexpr ReconciliationEvidence cleanCompletion{1, 0, 0, false, true, false, true, true, true, true, true};
    static_assert(reconcileEvidence(cleanCompletion) == ReconciliationFinding::Completed);
    static_assert(mayAcceptCompletion(cleanCompletion));
    auto uncertain = cleanCompletion;
    uncertain.durableIdentity = false;
    assert(reconcileEvidence(uncertain) == ReconciliationFinding::Uncertain && !mayAcceptCompletion(uncertain));
    uncertain = cleanCompletion;
    uncertain.finished = 2;
    assert(reconcileEvidence(uncertain) == ReconciliationFinding::Uncertain && !mayAcceptCompletion(uncertain));
    uncertain = cleanCompletion;
    uncertain.finished = 0;
    assert(reconcileEvidence(uncertain) == ReconciliationFinding::Deferred);
    uncertain.deferred = false;
    assert(reconcileEvidence(uncertain) == ReconciliationFinding::Missed);
    uncertain.open = 1;
    assert(reconcileEvidence(uncertain) == ReconciliationFinding::Interrupted && !mayAcceptCompletion(uncertain));

    using eter::OwnershipDecision;
    using eter::TransferPhase;
    const eter::OwnershipObservation primary{1, 1, 1, 8, 8, 10, 20, TransferPhase::Stable,
        true, false, true, true, true, false, true};
    assert(eter::decideOwnership(primary) == OwnershipDecision::Owner);
    auto observed = primary;
    observed.localNode = 2;
    assert(eter::decideOwnership(observed) == OwnershipDecision::Standby);
    observed.authorityReachable = false;
    assert(eter::decideOwnership(observed) == OwnershipDecision::MissingAuthority);
    observed = primary;
    observed.grantEpoch = 7;
    assert(eter::decideOwnership(observed) == OwnershipDecision::Stale);
    observed = primary;
    observed.now = observed.validUntil;
    assert(eter::decideOwnership(observed) == OwnershipDecision::Stale);
    observed = primary;
    observed.grantOwner = 2; // Conflicting duplicate of the last committed epoch.
    assert(eter::decideOwnership(observed) == OwnershipDecision::Conflict);
    observed = primary;
    observed.phase = TransferPhase::Takeover;
    assert(eter::decideOwnership(observed) == OwnershipDecision::Transition);
    observed.phase = TransferPhase::Handback;
    assert(eter::decideOwnership(observed) == OwnershipDecision::Transition);
    observed = primary;
    observed.maintenance = true;
    assert(eter::decideOwnership(observed) == OwnershipDecision::Maintenance);

    constexpr RecoveryEvidence recovered{true, true, true, true, true, true, 4000, 12345, 60000};
    static_assert(recoveryAction(recovered, RecoveryPolicy::Resume) == RecoveryAction::Resume);
    static_assert(recoveryAction(recovered, RecoveryPolicy::Hold) == RecoveryAction::Hold);
    auto changed = recovered;
    changed.exactQueue = false;
    assert(recoveryAction(changed, RecoveryPolicy::ResumeOrNext) == RecoveryAction::Next);
    changed.validCheckpoint = false;
    assert(recoveryAction(changed, RecoveryPolicy::ResumeOrNext) == RecoveryAction::Hold);
    changed = recovered;
    changed.sameMedia = false;
    assert(recoveryAction(changed, RecoveryPolicy::Resume) == RecoveryAction::Hold);
    changed = recovered;
    changed.age = 24 * hourMs;
    assert(recoveryAction(changed, RecoveryPolicy::ResumeOrNext) == RecoveryAction::Hold);
    changed = recovered;
    changed.position = changed.duration;
    assert(recoveryAction(changed, RecoveryPolicy::Resume) == RecoveryAction::Hold);
    changed.interrupted = false;
    assert(recoveryAction(changed, RecoveryPolicy::Resume) == RecoveryAction::Normal);

    // Thirty station days with mixed-length items and exact short-form filler. Each completed hour
    // becomes the next hour's input anchor, exposing cumulative error or accidental duplicate filler.
    auto cursor = utc(2027, 3, 11);
    for (int h = 0; h < 30 * 24; ++h) {
        CorrectionInput hourInput;
        hourInput.start = cursor;
        hourInput.boundary = utc(2027, 3, 11) + (h + 1) * hourMs;
        hourInput.rows = {{1, 32 * 60'000 + 321, false, false, false, true},
                          {2, 26 * 60'000 - 321 + h % 3 * 10'000}, {3, 55'000, true}};
        hourInput.candidates = {{60, 25'000, true, true, true, false, 0, {}},
                                {61, 40'000, true, true, false, false, 0, {}},
                                {62, 55'000, true, true, false, false, 0, {}},
                                {63, 45'000, true, true, true, false, 0, {}}};
        const auto result = proposeCorrection(hourInput);
        assert(result.proposedDiscrepancy == 0 && result.parkEntries.empty());
        cursor += result.proposedDuration;
        assert(cursor == hourInput.boundary);
        if (h % 24 == 23) {
            auto acrossMidnight = recovered;
            acrossMidnight.age = cursor + 5000 - (cursor - 2000);
            const int day = h / 24;
            if (day % 3 == 1) acrossMidnight.sameMedia = false;
            if (day % 3 == 2) acrossMidnight.exactQueue = false;
            const auto action = recoveryAction(acrossMidnight, RecoveryPolicy::ResumeOrNext);
            assert(action == (day % 3 == 0 ? RecoveryAction::Resume : RecoveryAction::Next));
        }
    }

    std::cout << "Civil timing and precision correction checks passed\n";
}
