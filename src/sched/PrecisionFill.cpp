#include "PrecisionFill.h"

#include <cstdlib>
#include <tuple>
#include <unordered_set>

namespace eter::timing {
namespace {

constexpr std::size_t maxCandidates = 24;
constexpr std::size_t maxMovable = 12;
constexpr std::size_t maxVisits = 60'000;

struct Score {
    Milliseconds error;
    std::size_t changes;
    int programmingParked;
    std::int64_t parkingPriority;
    std::int64_t fillerPriority;

    auto values() const { return std::tie(error, changes, programmingParked, parkingPriority, fillerPriority); }
};

bool separated(const FillerCandidate &candidate, Milliseconds start, Milliseconds gap)
{
    return std::none_of(candidate.otherStarts.begin(), candidate.otherStarts.end(), [&](Milliseconds other) {
        return other == start || std::abs(other - start) < gap;
    });
}

} // namespace

CorrectionProposal proposeCorrection(const CorrectionInput &in)
{
    CorrectionProposal best;
    for (const auto &row : in.rows) best.originalDuration += row.duration;
    best.originalDiscrepancy = in.boundary - in.start - best.originalDuration;
    best.proposedDiscrepancy = best.originalDiscrepancy;
    best.proposedDuration = best.originalDuration;
    const auto tolerance = std::max<Milliseconds>(0, in.tolerance);
    if (std::abs(best.originalDiscrepancy) <= tolerance) {
        best.status = CorrectionStatus::WithinTolerance;
        return best;
    }

    std::vector<const FillerCandidate *> candidates;
    for (const auto &candidate : in.candidates) {
        if (in.allowFill && candidate.itemId > 0 && candidate.duration > 0 && candidate.categoryEligible
            && candidate.daypartEligible && !candidate.protectedRecording) candidates.push_back(&candidate);
    }
    std::vector<std::size_t> movable;
    if (best.originalDiscrepancy < 0 || (in.allowLongerReplacement && !candidates.empty())) {
        for (std::size_t i = 0; i < in.rows.size(); ++i) {
            const auto &row = in.rows[i];
            if (row.movable && !row.fixed && !row.protectedRecording && row.duration > 0) movable.push_back(i);
        }
        std::sort(movable.begin(), movable.end(), [&](auto a, auto b) {
            const auto &x = in.rows[a], &y = in.rows[b];
            return std::tuple{!x.filler, x.priority, std::abs(x.duration + best.originalDiscrepancy), a}
                 < std::tuple{!y.filler, y.priority, std::abs(y.duration + best.originalDiscrepancy), b};
        });
    }
    const auto need = std::max<Milliseconds>(0, best.originalDiscrepancy);
    const auto candidateError = [&](Milliseconds duration) {
        auto error = std::abs(duration - need);
        for (std::size_t n = 0; n < std::min(movable.size(), maxMovable); ++n) {
            const auto replacement = best.originalDiscrepancy + in.rows[movable[n]].duration;
            if (replacement > 0) error = std::min(error, std::abs(duration - replacement));
        }
        return error;
    };
    std::stable_sort(candidates.begin(), candidates.end(), [&](const auto *a, const auto *b) {
        return std::tuple{candidateError(a->duration), -std::int64_t(a->priority), a->itemId}
             < std::tuple{candidateError(b->duration), -std::int64_t(b->priority), b->itemId};
    });
    std::unordered_set<int> seen;
    candidates.erase(std::remove_if(candidates.begin(), candidates.end(), [&](const auto *candidate) {
        return !seen.insert(candidate->itemId).second;
    }), candidates.end());

    const bool narrowed = candidates.size() > maxCandidates || movable.size() > maxMovable;
    if (candidates.size() > maxCandidates) candidates.resize(maxCandidates);
    if (movable.size() > maxMovable) movable.resize(maxMovable);
    const int maxAdd = std::clamp(in.maxAdd, 0, 3);
    const int maxPark = std::clamp(in.maxPark, 0, 2);
    const int imagingLimit = std::max(0, in.maxImaging);
    Score bestScore{std::abs(best.originalDiscrepancy), 0, 0, 0, 0};
    std::vector<std::size_t> parking;
    std::vector<int> additions;
    std::vector<bool> parked(in.rows.size());

    auto searchParking = [&](auto &&self, std::size_t from) -> void {
        if (best.visited >= maxVisits) return;
        Milliseconds remaining = best.originalDuration;
        std::vector<int> parkIds;
        int programmingParked = 0;
        std::int64_t parkPriority = 0;
        for (auto index : parking) {
            const auto &row = in.rows[index];
            remaining -= row.duration;
            parkIds.push_back(row.entryId);
            programmingParked += !row.filler;
            parkPriority += row.priority;
        }
        std::sort(parkIds.begin(), parkIds.end());

        int run = std::min(in.imagingBefore, imagingLimit + 1);
        bool valid = true;
        bool joined = false;
        for (std::size_t i = 0; i < in.rows.size(); ++i) {
            if (parked[i]) { joined = true; continue; }
            if (!in.rows[i].imaging) {
                run = 0;
                joined = false;
            } else if (++run > imagingLimit && joined) {
                valid = false;
                break;
            }
        }

        auto fill = [&](auto &&next, Milliseconds duration, int imagingRun, std::int64_t priority) -> void {
            if (best.visited >= maxVisits) return;
            ++best.visited;
            const auto diff = in.boundary - in.start - duration;
            const Score score{std::abs(diff), parkIds.size() + additions.size(), programmingParked, parkPriority, -priority};
            if ((!in.preserveDeadline || diff >= std::min<Milliseconds>(0, best.originalDiscrepancy)) &&
                imagingRun + in.imagingAfter <= imagingLimit &&
                (score.values() < bestScore.values()
                 || (score.values() == bestScore.values() &&
                     std::tie(parkIds, additions) < std::tie(best.parkEntries, best.addItems)))) {
                bestScore = score;
                best.proposedDuration = duration;
                best.proposedDiscrepancy = diff;
                best.addItems = additions;
                best.parkEntries = parkIds;
            }
            // Positive audio lengths cannot improve an already overfilled tail.
            if (int(additions.size()) >= maxAdd || diff <= 0) return;
            for (const auto *candidate : candidates) {
                if (best.visited >= maxVisits) break;
                const int nextRun = candidate->imaging ? imagingRun + 1 : 0;
                if (nextRun > imagingLimit || std::find(additions.begin(), additions.end(), candidate->itemId) != additions.end()
                    || !separated(*candidate, in.start + duration, in.separation)) continue;
                additions.push_back(candidate->itemId);
                next(next, duration + candidate->duration, nextRun, priority + candidate->priority);
                additions.pop_back();
            }
        };
        if (valid) fill(fill, remaining, run, 0);
        if (int(parking.size()) >= maxPark) return;
        for (auto i = from; i < movable.size() && best.visited < maxVisits; ++i) {
            parking.push_back(movable[i]);
            parked[movable[i]] = true;
            self(self, i + 1);
            parked[movable[i]] = false;
            parking.pop_back();
        }
    };
    searchParking(searchParking, 0);
    if (bestScore.error <= tolerance) best.status = CorrectionStatus::WithinTolerance;
    else if (narrowed || best.visited >= maxVisits) best.status = CorrectionStatus::SearchLimited;
    else if (bestScore.changes > 0) best.status = CorrectionStatus::BestEffort;
    return best;
}

std::vector<TimingWindowProposal> proposeWindows(const std::vector<TimingWindowInput> &windows,
                                                const std::vector<FillerCandidate> &candidates)
{
    std::vector<TimingWindowProposal> results;
    std::unordered_set<int> reserved;
    Milliseconds originalCursor = 0, proposedCursor = 0;
    int precedingImaging = 0;
    for (const auto &window : windows) {
        auto input = window.correction;
        if (input.allowFill && !candidates.empty()) input.candidates = candidates;
        input.imagingBefore = std::max(input.imagingBefore, precedingImaging);
        const auto originalStart = results.empty() ? input.start : std::max(input.start, originalCursor);
        const auto proposedStart = results.empty() ? input.start : std::max(input.start, proposedCursor);
        input.start = proposedStart;
        for (auto &item : input.candidates)
            if (reserved.contains(item.itemId)) item.categoryEligible = false;
        auto plan = proposeCorrection(input);
        for (const int id : plan.addItems) reserved.insert(id);
        // Keep every commitment in the forecast. A late window never wins time by cutting program material.
        const auto originalBoundary = std::max(input.boundary, originalStart + plan.originalDuration);
        const auto proposedBoundary = std::max(input.boundary, proposedStart + plan.proposedDuration);
        plan.originalDiscrepancy = input.boundary - originalStart - plan.originalDuration;
        int suffix = input.imagingBefore;
        for (const auto &row : input.rows)
            if (std::find(plan.parkEntries.begin(), plan.parkEntries.end(), row.entryId) == plan.parkEntries.end())
                suffix = row.imaging ? suffix + 1 : 0;
        for (int id : plan.addItems) {
            const auto item = std::find_if(input.candidates.begin(), input.candidates.end(),
                                           [id](const FillerCandidate &c) { return c.itemId == id; });
            suffix = item != input.candidates.end() && item->imaging ? suffix + 1 : 0;
        }
        precedingImaging = window.commitmentImaging ? suffix + 1 : 0;
        results.push_back({std::move(plan), originalStart, proposedStart, originalBoundary, proposedBoundary});
        originalCursor = originalBoundary + window.commitment;
        proposedCursor = proposedBoundary + window.commitment;
    }
    return results;
}

} // namespace eter::timing
