#pragma once

#include <QByteArray>
#include <QString>
#include <QVector>

namespace eter {

struct QueueIdentity {
    int entry = 0;
    int item = 0;
    int playlist = 0;
    qint64 fixedAt = 0; // UTC milliseconds, or zero for an ordinary recording.
    bool operator==(const QueueIdentity &) const = default;
};

struct PlayoutCheckpoint {
    static constexpr int maxDeferred = 2048;
    bool interrupted = false;
    bool valid = false;
    qint64 writtenAt = 0;
    int mode = 0;
    QueueIdentity active, next;
    QByteArray revision, nextRevision;
    qint64 position = 0, mediaBytes = 0, mediaModified = 0;
    QString mediaPath;
    bool protectedRecording = false;
    QVector<QueueIdentity> pendingFixed, deferred;

    bool operator==(const PlayoutCheckpoint &) const = default;
    static PlayoutCheckpoint read(const QString &path);
    bool write(const QString &path) const;
};

} // namespace eter
