#include "core/ExternalEditor.h"

#include "audio/Decoder.h"
#include "core/ErrorLog.h"
#include "db/Database.h"

#include <QDateTime>
#include <QFileInfo>
#include <QProcess>
#include <QSettings>

namespace exted {

QString program() { return QSettings().value(QStringLiteral("tools/externalEditor")).toString().trimmed(); }

QString arguments()
{
    const QString a = QSettings().value(QStringLiteral("tools/externalEditorArgs"), QStringLiteral("%f")).toString().trimmed();
    return a.isEmpty() ? QStringLiteral("%f") : a;
}

bool configured() { return !program().isEmpty(); }

bool open(Database *db, int itemId, QObject *owner, const std::function<void(const QString &)> &done, QString *err)
{
    const Item it = db->item(itemId);
    const QString path = it.path;
    if (!it.id || path.isEmpty() || !QFileInfo::exists(path)) {
        if (err) *err = path;
        return false;
    }
    QStringList args = QProcess::splitCommand(arguments());
    bool hadFile = false;
    for (QString &a : args)
        if (a.contains(QLatin1String("%f"))) {
            a.replace(QLatin1String("%f"), path);
            hadFile = true;
        }
    if (!hadFile) args << path;
    const QDateTime before = QFileInfo(path).lastModified();
    const qint64 sizeBefore = QFileInfo(path).size();
    auto *proc = new QProcess(owner);
    proc->setProgram(program());
    proc->setArguments(args);
    QObject::connect(proc, &QProcess::finished, owner, [=](int, QProcess::ExitStatus) {
        proc->deleteLater();
        const QFileInfo fi(path);
        if (fi.lastModified() == before && fi.size() == sizeBefore) {
            done(QString());
            return;
        }
        // A fájl megváltozott: a hossz újramérése (a jelölők a régiek maradnak, ezeket érdemes átnézni).
        eter::Decoder dec;
        qint64 ms = it.durationMs;
        if (dec.open(path.toStdString())) ms = dec.durationFrames() * 1000 / eter::kRate;
        if (ms > 0 && ms != it.durationMs) db->setItemDuration(itemId, ms);
        db->notifyItemAnalyzed(itemId);
        elog::info(QStringLiteral("Hangtár"), QStringLiteral("„%1” a külső szerkesztőben megváltozott (hossz: %2 ms → %3 ms)")
                                                   .arg(it.title).arg(it.durationMs).arg(ms));
        done(path);
    });
    QObject::connect(proc, &QProcess::errorOccurred, owner, [proc, done](QProcess::ProcessError e) {
        if (e != QProcess::FailedToStart) return;
        proc->deleteLater();
        done(QStringLiteral("!") + proc->program());
    });
    proc->start();
    return true;
}
} // namespace exted
