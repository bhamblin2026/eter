#pragma once

#include "ScheduleTiming.h"

#include <cstddef>
#include <vector>

namespace eter::timing {

struct CorrectionRow {
    int entryId;
    Milliseconds duration;
    bool imaging = false;
    bool movable = false;
    bool filler = false;
    bool protectedRecording = false;
    bool fixed = false;
    int priority = 0; // Lower priority is easier to park.
};

struct FillerCandidate {
    int itemId;
    Milliseconds duration;
    bool categoryEligible = true;
    bool daypartEligible = true;
    bool imaging = false;
    bool protectedRecording = false;
    int priority = 0; // Higher priority is preferred on a timing tie.
    std::vector<Milliseconds> otherStarts;
};

struct CorrectionInput {
    Milliseconds start = 0; // Start of the editable tail, on the absolute timeline.
    Milliseconds boundary = 0;
    Milliseconds tolerance = 0;
    Milliseconds separation = 0;
    int imagingBefore = 0;
    int imagingAfter = 0;
    int maxImaging = 2;
    int maxAdd = 3;
    int maxPark = 2;
    std::vector<CorrectionRow> rows;
    std::vector<FillerCandidate> candidates;
    bool allowFill = true;
    bool allowLongerReplacement = false;
    bool preserveDeadline = false;
};

enum class CorrectionStatus { WithinTolerance, BestEffort, NoEligibleChange, SearchLimited };

struct CorrectionProposal {
    Milliseconds originalDuration = 0;
    Milliseconds proposedDuration = 0;
    Milliseconds originalDiscrepancy = 0; // Positive indicates available time.
    Milliseconds proposedDiscrepancy = 0;
    std::vector<int> addItems;
    std::vector<int> parkEntries;
    CorrectionStatus status = CorrectionStatus::NoEligibleChange;
    std::size_t visited = 0;
};

struct TimingWindowInput {
    CorrectionInput correction;
    // Length of the fixed recording that follows this window. The closing window uses zero.
    Milliseconds commitment = 0;
    bool commitmentImaging = false;
};

struct TimingWindowProposal {
    CorrectionProposal correction;
    Milliseconds originalStart;
    Milliseconds proposedStart;
    Milliseconds originalBoundaryStart;
    Milliseconds proposedBoundaryStart;
};

std::vector<TimingWindowProposal> proposeWindows(const std::vector<TimingWindowInput> &windows,
                                                const std::vector<FillerCandidate> &candidates = {});

CorrectionProposal proposeCorrection(const CorrectionInput &input);

} // namespace eter::timing
