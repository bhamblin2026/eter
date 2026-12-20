#pragma once

#include "ScheduleTiming.h"

#include <unordered_map>
#include <vector>

namespace eter::timing {

enum class PlaylistIssue { MissingMedia, Disabled, InvalidDuration, PossibleRepeat, CommittedRepeat };

struct DiagnosticRow {
    int entryId;
    int itemId;
    Milliseconds duration;
    Milliseconds start;
    bool missing;
    bool enabled;
    bool fixed;
    bool parked;
};

struct DiagnosticFinding {
    int entryId;
    PlaylistIssue issue;
    int precedingEntry = 0;
};

inline std::vector<DiagnosticFinding> diagnosePlaylist(const std::vector<DiagnosticRow> &playlist,
                                                       Milliseconds repeatGap)
{
    std::vector<DiagnosticFinding> findings;
    std::unordered_map<int, const DiagnosticRow *> previous;
    for (const auto &row : playlist) {
        if (row.missing) findings.push_back({row.entryId, PlaylistIssue::MissingMedia});
        if (!row.enabled) findings.push_back({row.entryId, PlaylistIssue::Disabled});
        if (row.duration <= 0) findings.push_back({row.entryId, PlaylistIssue::InvalidDuration});
        if (row.parked || !row.start) continue;
        const auto found = previous.find(row.itemId);
        if (found != previous.end()) {
            const auto *prior = found->second;
            if (row.start >= prior->start && row.start - prior->start < repeatGap)
                findings.push_back({row.entryId, row.fixed && prior->fixed ? PlaylistIssue::CommittedRepeat : PlaylistIssue::PossibleRepeat,
                                    prior->entryId});
        }
        previous[row.itemId] = &row;
    }
    return findings;
}

} // namespace eter::timing
