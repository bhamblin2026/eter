#include "db/PlayoutCheckpoint.h"

#include <QFile>
#include <QTemporaryDir>

int main()
{
    QTemporaryDir temp;
    if (!temp.isValid()) return 1;
    const QString path = temp.filePath("checkpoint.json");
    if (eter::PlayoutCheckpoint::read(path).interrupted) return 2;

    eter::PlayoutCheckpoint saved;
    saved.interrupted = true;
    saved.writtenAt = 1'800'000'000'000;
    saved.mode = 2;
    saved.active = {10, 100, 20, 0};
    saved.next = {11, 101, 21, 0};
    saved.deferred = {{12, 102, 21, saved.writtenAt + 5000}};
    saved.pendingFixed = {{13, 103, 21, saved.writtenAt + 600000}};
    saved.revision = QByteArray("revision");
    saved.position = 17'650;
    saved.protectedRecording = true;
    if (!saved.write(path)) return 3;
    auto loaded = eter::PlayoutCheckpoint::read(path);
    if (!loaded.valid || !loaded.interrupted || loaded.active != saved.active || loaded.next != saved.next
        || loaded.revision != saved.revision || loaded.position != saved.position
        || loaded.deferred != saved.deferred || loaded.pendingFixed != saved.pendingFixed || !loaded.protectedRecording) return 4;

    auto oversized = saved;
    oversized.deferred.resize(eter::PlayoutCheckpoint::maxDeferred + 1);
    if (oversized.write(path) || !eter::PlayoutCheckpoint::read(path).valid) return 5;

    saved.interrupted = false;
    if (!saved.write(path) || eter::PlayoutCheckpoint::read(path).interrupted) return 6;

    QFile broken(path);
    if (!broken.open(QIODevice::WriteOnly | QIODevice::Truncate) || broken.write("{") != 1) return 7;
    broken.close();
    loaded = eter::PlayoutCheckpoint::read(path);
    if (loaded.valid || !loaded.interrupted) return 8;
}
