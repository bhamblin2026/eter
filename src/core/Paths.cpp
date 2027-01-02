#include "Paths.h"
#include "Station.h"

#include <QDateTime>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QMutex>
#include <QSettings>
#include <QStandardPaths>
#include <QUuid>

namespace paths {
namespace {

struct Def {
    const char *id;       // a beállításkulcs vége
    const char *key;      // a saját mappa kulcsa (ahol már volt ilyen beállítás, az marad)
    const char *sub;      // almappa a közös mappában
};
const Def kDefs[KindCount] = {
    {"artist", "storage/artist", "artist-images"}, {"voice", "storage/voice", "voicetracks"},  {"rec", "storage/rec", "recordings"},
    {"hooks", "storage/hooks", "hooks"},           {"mixproj", "storage/mixproj", "mixdown"},  {"mixout", "mixdown/dir", "mixdown-export"},
    {"logger", "logger/folder", "logger"},         {"talk", "talk/folder", "beszed"},          {"backup", "backup/folder", "backup-audio"},
    {"dbbackup", "storage/dbbackup", "database-backups"}, {"logs", "storage/logs", "logs"},
};

QString clean(const QString &d)
{
    const QString t = d.trimmed();
    return t.isEmpty() ? QString() : QDir::cleanPath(QDir::fromNativeSeparators(t));
}

QString musicDir()
{
    const QString m = QStandardPaths::writableLocation(QStandardPaths::MusicLocation);
    return m.isEmpty() ? QDir::homePath() : m;
}

QMutex g_mutex;
struct Probe { bool ok; qint64 at; };
QHash<QString, Probe> g_probes;

} // namespace

QString common() { return clean(QSettings().value(QStringLiteral("storage/common")).toString()); }

void setCommon(const QString &dir)
{
    QSettings s;
    if (clean(dir).isEmpty()) s.remove(QStringLiteral("storage/common"));
    else s.setValue(QStringLiteral("storage/common"), clean(dir));
    forget();
}

QString own(Kind k) { return clean(QSettings().value(QLatin1String(kDefs[k].key)).toString()); }

void setOwn(Kind k, const QString &dir)
{
    QSettings s;
    if (clean(dir).isEmpty()) s.remove(QLatin1String(kDefs[k].key));
    else s.setValue(QLatin1String(kDefs[k].key), clean(dir));
    forget();
}

bool customized(Kind k) { return !own(k).isEmpty() || !common().isEmpty(); }

QString builtIn(Kind k)
{
    const QString data = station::dataDir();
    switch (k) {
    case ArtistImages:
    case MixdownProjects: {
        QString d = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);
        if (d.isEmpty()) d = QDir::homePath() + QStringLiteral("/.eter");
        return d + (k == ArtistImages ? QStringLiteral("/artist-images") : QStringLiteral("/mixdown"));
    }
    case VoiceTracks: return data + QStringLiteral("/voicetracks");
    case Recordings: return data + QStringLiteral("/recordings");
    case Hooks: return data + QStringLiteral("/hooks");
    case MixdownExport: return musicDir() + QStringLiteral("/Eter/Mixdown");
    case Logger: return musicDir() + QStringLiteral("/Eter-logger");
    case Talk: return musicDir() + QStringLiteral("/Eter-beszed");
    case AudioBackup: return data + QStringLiteral("/backup-audio");
    case DbBackups: return data + QStringLiteral("/biztonsagi-mentesek");
    case Logs:
    case KindCount: break;        // a hibanapló beépített helyét az ErrorLog számolja
    }
    return {};
}

QString configured(Kind k)
{
    if (const QString o = own(k); !o.isEmpty()) return o;
    if (const QString c = common(); !c.isEmpty()) {
        const QString st = station::current();
        return QDir::cleanPath(c + (st.isEmpty() ? QString() : QStringLiteral("/stations/") + st) + QLatin1Char('/') + QLatin1String(kDefs[k].sub));
    }
    return builtIn(k);
}

bool usable(const QString &dir)
{
    if (dir.isEmpty()) return false;
    {
        QMutexLocker lock(&g_mutex);
        if (const auto it = g_probes.constFind(dir); it != g_probes.constEnd() && QDateTime::currentMSecsSinceEpoch() - it->at < 60000) return it->ok;
    }
    return probe(dir);
}

bool probe(const QString &dir)
{
    // A zár nélkül: egy kiesett hálózati meghajtó próbája sokáig tarthat.
    bool ok = QDir().mkpath(dir);
    if (ok) {
        QFile probe(QDir(dir).filePath(QStringLiteral(".eter-write-test-") + QUuid::createUuid().toString(QUuid::Id128)));
        ok = probe.open(QIODevice::WriteOnly);
        if (ok) probe.close(), probe.remove();
    }
    QMutexLocker lock(&g_mutex);
    g_probes.insert(dir, {ok, QDateTime::currentMSecsSinceEpoch()});
    return ok;
}

void forget()
{
    QMutexLocker lock(&g_mutex);
    g_probes.clear();
}

bool fallingBack(Kind k) { return customized(k) && k != Logs && !usable(configured(k)); }

QString dir(Kind k)
{
    const QString c = configured(k);
    if (!customized(k) || usable(c)) return c;
    return builtIn(k);
}

QStringList history(Kind k) { return QSettings().value(QStringLiteral("storage/history/") + QLatin1String(kDefs[k].id)).toStringList(); }

void remember(Kind k, const QString &dir)
{
    if (dir.isEmpty()) return;
    QStringList h = history(k);
    h.removeAll(dir);
    h.prepend(dir);
    QSettings().setValue(QStringLiteral("storage/history/") + QLatin1String(kDefs[k].id), h.mid(0, 10));
}

bool contains(Kind k, const QString &file)
{
    const QString f = clean(file);
    QStringList dirs{configured(k), builtIn(k)};
    dirs << history(k);
    for (const QString &d : std::as_const(dirs))
        if (!d.isEmpty() && f.startsWith(d + QLatin1Char('/'))) return true;
    return false;
}

QString find(Kind k, const QString &name)
{
    const QString here = dir(k) + QLatin1Char('/') + name;
    if (QFile::exists(here)) return here;
    for (const QString &d : history(k))
        if (QFile::exists(d + QLatin1Char('/') + name)) return d + QLatin1Char('/') + name;
    return here;
}

} // namespace paths
