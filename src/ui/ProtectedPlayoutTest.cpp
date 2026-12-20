#include "MainWindow.h"

#include "PlayerWidget.h"
#include "sched/ScheduleClock.h"
#include "Theme.h"

#include <QApplication>
#include <QDataStream>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QSqlQuery>
#include <QTimer>

#include <cstdio>
#include <cstdlib>

namespace {

bool tone(const QString &path, int seconds)
{
    QFile file(path);
    if (!file.open(QIODevice::WriteOnly)) return false;
    QDataStream out(&file);
    out.setByteOrder(QDataStream::LittleEndian);
    const quint32 rate = 48000, frameBytes = 2, bytes = rate * frameBytes * seconds;
    out.writeRawData("RIFF", 4);
    out << quint32(36 + bytes);
    out.writeRawData("WAVEfmt ", 8);
    out << quint32(16) << quint16(1) << quint16(1) << rate << (rate * frameBytes) << quint16(frameBytes) << quint16(16);
    out.writeRawData("data", 4);
    out << bytes;
    for (quint32 frame = 0; frame < rate * seconds; ++frame)
        out << qint16((frame % 100 < 50) ? 2200 : -2200);
    return out.status() == QDataStream::Ok && file.flush();
}

int logCount(int entry, const QString &reason = {})
{
    QSqlQuery query;
    query.prepare(reason.isEmpty() ? "SELECT COUNT(*) FROM play_log WHERE entry_id = ?"
                                   : "SELECT COUNT(*) FROM play_log WHERE entry_id = ? AND end_reason = ?");
    query.addBindValue(entry);
    if (!reason.isEmpty()) query.addBindValue(reason);
    return query.exec() && query.next() ? query.value(0).toInt() : -1;
}

int fixtureFailure(const char *message)
{
    std::fprintf(stderr, "Protected playout: %s\n", message);
    return 1;
}

} // namespace

int protectedPlayoutTest(const QString &phase, const QString &path)
{
    const QFileInfo fixture(path);
    const bool seed = phase == QLatin1String("seed");
    if ((!seed && phase != QLatin1String("recover")) || fixture.fileName() != QLatin1String("protected-playout.sqlite")
        || !fixture.isAbsolute() || fixture.exists() == seed) return fixtureFailure("invalid isolated fixture path or phase");
    const QString dbPath = fixture.absoluteFilePath();
    const QString checkpointPath = dbPath + QStringLiteral(".playout-v1.json");
    Database db;
    QString error;
    if (!db.open(dbPath, &error)) return fixtureFailure("cannot open disposable database");
    int archiveEntry = 0, markerEntry = 0;
    qint64 checkpointPosition = 0;
    if (seed) {
        db.setSetting("playout_recovery_policy", "resume");
        db.setSetting("auto_generate", "0");
        const int category = db.addCategory(QStringLiteral("Fixture"), "other", "#888888");
        const QString archivePath = fixture.dir().filePath("archive.wav");
        const QString markerPath = fixture.dir().filePath("marker.wav");
        if (!tone(archivePath, 12) || !tone(markerPath, 1)) return fixtureFailure("cannot write synthetic media");
        Item archive, marker;
        archive.categoryId = marker.categoryId = category;
        archive.title = QStringLiteral("Protected archive");
        marker.title = QStringLiteral("Fixed marker");
        archive.path = archivePath;
        marker.path = markerPath;
        archive.durationMs = 12000;
        marker.durationMs = 1000;
        const int archiveItem = db.addItem(archive), markerItem = db.addItem(marker);
        if (!archiveItem || !markerItem) return fixtureFailure("cannot create synthetic recordings");
        db.setSetting("schedule_protected_items", QString::number(archiveItem));
        const QDateTime real = QDateTime::currentDateTime();
        const QDateTime before(real.date(), QTime(23, 59, 56));
        eter::setClockOffsetMs(real.msecsTo(before));
        const int previous = db.playlistFor(real.date(), 23), next = db.playlistFor(real.date().addDays(1), 0);
        archiveEntry = db.addEntry(previous, archiveItem, QStringLiteral("scheduler")).id;
        markerEntry = db.addEntry(next, markerItem, QStringLiteral("scheduler"), 1).id;
        if (!archiveEntry || !markerEntry) return fixtureFailure("cannot queue fixture");
    } else {
        const auto saved = eter::PlayoutCheckpoint::read(checkpointPath);
        if (!saved.interrupted || !saved.valid || !saved.active.entry || saved.deferred.size() != 1)
            return fixtureFailure("checkpoint omitted active or deferred recording");
        archiveEntry = saved.active.entry;
        markerEntry = saved.deferred.first().entry;
        checkpointPosition = saved.position;
        const auto real = QDateTime::currentDateTime();
        eter::setClockOffsetMs(real.msecsTo(QDateTime::fromMSecsSinceEpoch(saved.deferred.first().fixedAt + 4000)));
    }

    theme::apply(*qobject_cast<QApplication *>(QCoreApplication::instance()));
    MainWindow window(&db, QStringLiteral("null"), nullptr, checkpointPath, false);
    if (seed) {
        window.setMode(MainWindow::Auto);
        QTimer::singleShot(100, &window, [&window] { window.next(); });
        QTimer::singleShot(7200, &window, [&] {
            const auto saved = eter::PlayoutCheckpoint::read(checkpointPath);
            if (!saved.valid || saved.active.entry != archiveEntry || saved.position < 2000
                || saved.deferred.size() != 1 || saved.deferred.first().entry != markerEntry || logCount(markerEntry) != 0) {
                QCoreApplication::exit(fixtureFailure("archive did not continue through the fixed commitment"));
                return;
            }
            std::puts("Protected playout: durable checkpoint and deferred midnight marker recorded.");
            std::fflush(stdout);
            std::_Exit(42);
        });
    } else {
        QTimer::singleShot(450, &window, [&] {
            bool resumed = false;
            for (int index = 0; index < 3; ++index) {
                const auto *player = window.playerWidget(index);
                if (player && player->isPlaying() && player->rowId == archiveEntry
                    && player->position() * 1000 / eter::kRate >= checkpointPosition) resumed = true;
            }
            if (!resumed || logCount(markerEntry) != 0)
                QCoreApplication::exit(fixtureFailure("archive did not resume from its saved position"));
        });
        QTimer::singleShot(14000, &window, [&] {
            const bool passed = logCount(archiveEntry, QStringLiteral("finished")) == 1
                && logCount(archiveEntry, QStringLiteral("error")) == 1 && logCount(markerEntry) == 1;
            if (passed) std::puts("Protected playout: resumed through natural completion and aired the deferred marker once.");
            QCoreApplication::exit(passed ? 0 : fixtureFailure("unexpected completion or duplicate fixed marker"));
        });
    }
    return QApplication::exec();
}
