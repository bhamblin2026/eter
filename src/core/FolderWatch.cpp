#include "FolderWatch.h"
#include "audio/Decoder.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QFileInfo>
#include <QHash>
#include <QPointer>
#include <QRegularExpression>
#include <condition_variable>
#include <mutex>
#include <thread>

struct FolderWatch::Shared {
    std::mutex m;
    std::condition_variable cv;
    QVector<WatchedFile> files;
    QSet<QString> known;
    bool pending = false, quit = false;
    QPointer<FolderWatch> owner;
    QSet<QString> reported;            // ami nem mérhető: egyszer kerül a naplóba
};

QString FolderWatch::stem(const QString &fileName)
{
    static const QRegularExpression digits(QStringLiteral("[0-9]+"));
    QString s = fileName.toLower();
    s.replace(digits, QStringLiteral("#"));
    return s;
}

bool FolderWatch::isAudio(const QString &fileName)
{
    static const QSet<QString> ext{QStringLiteral("mp3"), QStringLiteral("mp2"), QStringLiteral("wav"), QStringLiteral("flac"),
                                   QStringLiteral("ogg"), QStringLiteral("oga"), QStringLiteral("opus"), QStringLiteral("m4a"),
                                   QStringLiteral("aac"), QStringLiteral("wma"), QStringLiteral("aif"), QStringLiteral("aiff")};
    return ext.contains(QFileInfo(fileName).suffix().toLower());
}

static qint64 measure(const QString &path, QString *err)
{
    eter::Decoder d;
    std::string e;
    if (!d.open(path.toStdString(), &e)) {
        if (err) *err = QString::fromStdString(e);
        return -1;
    }
    const int64_t frames = d.durationFrames();
    if (frames <= 0) {
        if (err) *err = QStringLiteral("0 s");
        return -1;
    }
    return frames * 1000 / eter::kRate;
}

FolderWatch::FolderWatch(QObject *parent) : QObject(parent), s_(std::make_shared<Shared>())
{
    s_->owner = this;
    std::thread([sh = s_] {
        for (;;) {
            QVector<WatchedFile> files;
            QSet<QString> known;
            {
                std::unique_lock<std::mutex> lock(sh->m);
                sh->cv.wait(lock, [&] { return sh->pending || sh->quit; });
                if (sh->quit) return;
                files = sh->files;
                known = sh->known;
                sh->pending = false;
            }
            const qint64 now = QDateTime::currentSecsSinceEpoch();
            QVector<WatchChange> out;
            QHash<QString, QFileInfoList> dirs;          // a hiányzó fájlok mappáinak tartalma (egyszer olvasva)
            auto fail = [&](const QString &p, const QString &why) {
                std::lock_guard<std::mutex> lock(sh->m);
                if (sh->reported.contains(p)) return;
                sh->reported.insert(p);
                QMetaObject::invokeMethod(qApp, [sh, p, why] { if (sh->owner) emit sh->owner->failed(p, why); }, Qt::QueuedConnection);
            };
            for (const WatchedFile &f : std::as_const(files)) {
                {
                    std::lock_guard<std::mutex> lock(sh->m);
                    if (sh->quit) return;
                }
                const QFileInfo fi(f.path);
                QString target;
                qint64 size = 0, mtime = 0;
                if (fi.exists()) {
                    size = fi.size();
                    mtime = fi.lastModified().toSecsSinceEpoch();
                    if (size == f.size && mtime == f.mtime) continue;
                    if (now - mtime < kSettleSecs) continue;           // még íródik: a következő körben
                    target = f.path;
                } else {
                    // Eltűnt: ugyanabban a mappában a legújabb, ugyanilyen nevű (csak a számokban eltérő) fájl.
                    const QString dir = fi.absolutePath();
                    if (!dirs.contains(dir))
                        dirs.insert(dir, QDir(dir).entryInfoList(QDir::Files | QDir::Readable, QDir::Time));
                    const QString want = stem(fi.fileName());
                    for (const QFileInfo &c : dirs.value(dir)) {        // a legújabb elöl
                        if (!isAudio(c.fileName()) || stem(c.fileName()) != want) continue;
                        const QString p = c.absoluteFilePath();
                        if (known.contains(p)) continue;
                        if (now - c.lastModified().toSecsSinceEpoch() < kSettleSecs) break;   // a legújabb még íródik: várunk
                        target = p;
                        size = c.size();
                        mtime = c.lastModified().toSecsSinceEpoch();
                        break;
                    }
                    if (target.isEmpty()) continue;
                }
                QString err;
                const qint64 ms = measure(target, &err);
                if (ms <= 0) {
                    fail(target, err);
                    continue;
                }
                {
                    std::lock_guard<std::mutex> lock(sh->m);
                    sh->reported.remove(target);
                }
                known.insert(target);
                out.push_back(WatchChange{f.id, f.path, target, size, mtime, f.durationMs, ms});
            }
            std::lock_guard<std::mutex> lock(sh->m);
            if (sh->quit) return;
            if (!out.isEmpty())
                QMetaObject::invokeMethod(qApp, [sh, out] { if (sh->owner) emit sh->owner->changed(out); }, Qt::QueuedConnection);
        }
    }).detach();
}

FolderWatch::~FolderWatch()
{
    std::lock_guard<std::mutex> lock(s_->m);
    s_->quit = true;
    s_->cv.notify_all();
}

void FolderWatch::scan(const QVector<WatchedFile> &files, const QSet<QString> &known)
{
    std::lock_guard<std::mutex> lock(s_->m);
    s_->files = files;
    s_->known = known;
    s_->pending = true;
    s_->cv.notify_all();
}
