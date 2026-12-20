#pragma once

#include <QByteArray>
#include <QString>
#include <QVector>

struct PlaylistVersionRow {
    int entry = 0;
    int item = 0;
    int fixed = -1;
    int group = 0;
    qint64 overlay = 0;
    double duck = 0;
    bool scheduled = false;
    bool parked = false;
    bool overlaid = false;
    bool linked = false;
    bool pending = true;
    QString groupName;
    QString note;
    QString transition;
    QString segue;
    bool operator==(const PlaylistVersionRow &) const = default;
};

struct PlaylistVersion {
    QString id, parent, source, description, author;
    qint64 timestamp = 0;
    bool pinned = false;
    QVector<PlaylistVersionRow> rows;
    bool valid = false;
};

struct AsPlayedEvidence {
    int entry = 0;
    int item = 0;
    int playlist = 0;
    int fixedOffset = -1;
    int finished = 0;
    int interrupted = 0;
    int open = 0;
    qint64 started = 0;
    qint64 ended = 0;
    int playedSeconds = 0;
    QString version;
    QString mode;
    bool durable = false;
};
