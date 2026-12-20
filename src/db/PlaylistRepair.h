#pragma once

#include <QByteArray>
#include <QString>
#include <QVector>

struct RepairAddition {
    int item = 0;
    qint64 duration = 0;
    QString path;
    qint64 size = 0;
    qint64 modified = 0;
    qint64 lastPlayed = 0;
    bool operator==(const RepairAddition &) const = default;
};

struct PlaylistRepairWindow {
    int beforeEntry = 0; // Zero appends to the hour. Otherwise the existing fixed entry anchors the window.
    QVector<int> park;
    QVector<RepairAddition> add;
    bool operator==(const PlaylistRepairWindow &) const = default;
};

struct PlaylistRepair {
    int playlist = 0;
    int category = 0;
    int daypart = 0;
    QByteArray revision;
    QString id;
    QVector<PlaylistRepairWindow> windows;
    QString author;
};

enum class RepairResult { Applied, InvalidProposal, Stale, AlreadyApplied, ActiveRepair, Ineligible, StorageFailure };
