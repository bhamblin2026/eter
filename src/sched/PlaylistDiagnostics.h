#pragma once

#include "ScheduleTiming.h"

#include <unordered_map>
#include <vector>

namespace eter::timing {

enum class PlaylistIssue { MissingMedia, Disabled, InvalidDuration, PossibleRepeat, CommittedRepeat,
                          InvalidCue, MarkerConflict, ProtectedConflict, ProgrammingGap };
enum class FindingSeverity { Information, Warning, Critical, Blocking };

constexpr FindingSeverity severity(PlaylistIssue issue)
{
    switch (issue) {
    case PlaylistIssue::CommittedRepeat: return FindingSeverity::Information;
    case PlaylistIssue::PossibleRepeat:
    case PlaylistIssue::ProgrammingGap: return FindingSeverity::Warning;
    case PlaylistIssue::MarkerConflict: return FindingSeverity::Critical;
    default: return FindingSeverity::Blocking;
    }
}

struct DiagnosticRow {
    int entryId;
    int itemId;
    Milliseconds duration;
    Milliseconds start;
    bool missing;
    bool enabled;
    bool fixed;
    bool parked;
    Milliseconds cueIn = 0, cueOut = 0;
    Milliseconds advance = 0;
    bool markerConflict = false, protectionConflict = false;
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
        if (row.cueIn < 0 || (row.duration > 0 && row.cueIn >= row.duration)
            || (row.cueOut > 0 && (row.cueOut <= row.cueIn || row.cueOut > row.duration)))
            findings.push_back({row.entryId, PlaylistIssue::InvalidCue});
        if (row.protectionConflict) findings.push_back({row.entryId, PlaylistIssue::ProtectedConflict});
        else if (row.markerConflict) findings.push_back({row.entryId, PlaylistIssue::MarkerConflict});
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

inline std::vector<DiagnosticFinding> preflightPlaylist(std::vector<DiagnosticRow> playlist,
                                                        Milliseconds from, Milliseconds until, Milliseconds repeatGap)
{
    std::stable_sort(playlist.begin(), playlist.end(), [](const DiagnosticRow &left, const DiagnosticRow &right) {
        return left.start < right.start;
    });
    auto findings = diagnosePlaylist(playlist, repeatGap);
    if (until <= from) return findings;
    auto covered = from;
    for (const auto &row : playlist) {
        if (row.parked || !row.start || row.start >= until) continue;
        if (row.start > covered + 1000) findings.push_back({row.entryId, PlaylistIssue::ProgrammingGap});
        covered = std::max(covered, row.start + std::max<Milliseconds>(0, row.advance));
    }
    if (covered + 1000 < until) findings.push_back({0, PlaylistIssue::ProgrammingGap});
    return findings;
}

} // namespace eter::timing
