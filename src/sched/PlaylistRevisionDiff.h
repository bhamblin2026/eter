#pragma once

#include <cstddef>
#include <unordered_map>
#include <vector>

namespace eter {

struct RevisionChange {
    int before = -1, after = -1;
    bool reordered = false, modified = false;
};

template<class Rows>
std::vector<RevisionChange> comparePlaylistRows(const Rows &before, const Rows &after)
{
    std::unordered_map<int, int> previous, next, relative;
    const int countBefore = int(before.size()), countAfter = int(after.size());
    for (int i = 0; i < countBefore; ++i) previous.emplace(before[i].entry, i);
    for (int i = 0; i < countAfter; ++i) next.emplace(after[i].entry, i);
    std::vector<RevisionChange> changes;
    int rank = 0;
    for (int i = 0; i < countBefore; ++i) {
        if (next.contains(before[i].entry)) relative.emplace(before[i].entry, rank++);
        else changes.push_back({i, -1, false, false});
    }
    rank = 0;
    for (int i = 0; i < countAfter; ++i) {
        const auto &row = after[i];
        const auto prior = previous.find(row.entry);
        if (prior == previous.end()) {
            changes.push_back({-1, i, false, false});
            continue;
        }
        const bool moved = relative.at(row.entry) != rank++;
        const bool modified = before[prior->second] != row;
        if (moved || modified) changes.push_back({prior->second, i, moved, modified});
    }
    return changes;
}

} // namespace eter
