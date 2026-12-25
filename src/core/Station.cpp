#include "core/Station.h"

#include "i18n.h"

#include <QCoreApplication>
#include <QDir>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <QSettings>
#include <QStandardPaths>
#include <QUuid>

namespace station {

static QString g_current;

static QSettings registry() { return QSettings(QStringLiteral("Eter"), QStringLiteral("Eter-stations")); }
static bool validId(const QString &id)
{
    static const QRegularExpression re(QStringLiteral("^[a-z0-9]{4,16}$"));
    return re.match(id).hasMatch();
}

QString settingsApp(const QString &id) { return id.isEmpty() ? QStringLiteral("Eter") : QStringLiteral("Eter-") + id; }

static QVector<Entry> stored()
{
    QVector<Entry> out;
    for (const QJsonValue &v : QJsonDocument::fromJson(registry().value(QStringLiteral("list")).toByteArray()).array()) {
        const QJsonObject o = v.toObject();
        const QString id = o.value("id").toString();
        if (id.isEmpty() || validId(id)) out.push_back({id, o.value("name").toString()});
    }
    return out;
}

static void store(const QVector<Entry> &l)
{
    QJsonArray a;
    for (const Entry &e : l) a.append(QJsonObject{{"id", e.id}, {"name", e.name}});
    QSettings s = registry();
    s.setValue(QStringLiteral("list"), QJsonDocument(a).toJson(QJsonDocument::Compact));
    s.sync();
}

QVector<Entry> list()
{
    QVector<Entry> l = stored();
    for (int i = 0; i < l.size(); ++i)
        if (l[i].id.isEmpty()) {
            const Entry e = l.takeAt(i);
            l.prepend(e);
            break;
        }
    if (l.isEmpty() || !l.first().id.isEmpty()) l.prepend({QString(), QString()});
    if (l.first().name.isEmpty()) l.first().name = TR("Alapállomás");
    return l;
}

void select(int argc, char **argv)
{
    QString want = registry().value(QStringLiteral("current")).toString();
    for (int i = 1; i + 1 < argc; ++i)
        if (!qstrcmp(argv[i], "--station")) want = QString::fromLocal8Bit(argv[i + 1]);
    g_current.clear();
    if (validId(want))
        for (const Entry &e : stored())
            if (e.id == want) g_current = want;
    QCoreApplication::setApplicationName(settingsApp(g_current));
}

QString current() { return g_current; }

QString name()
{
    for (const Entry &e : list())
        if (e.id == g_current) return e.name;
    return {};
}

void setCurrent(const QString &id)
{
    QSettings s = registry();
    s.setValue(QStringLiteral("current"), id);
    s.sync();
}

void rename(const QString &id, const QString &name)
{
    QVector<Entry> l = list();
    for (Entry &e : l)
        if (e.id == id) e.name = name;
    store(l);
}

QString add(const QString &name)
{
    const QString id = QUuid::createUuid().toString(QUuid::Id128).left(8);
    QVector<Entry> l = list();
    l.push_back({id, name});
    // Csak ami biztosan a gépé vagy a megjelenésé; jelszó, cím, stream és adatbázis nem.
    const QSettings from;
    QSettings to(QStringLiteral("Eter"), settingsApp(id));
    static const char *groups[] = {"ui/", "audio/", "midi/", "mic/", "clock/", "window/", "library/", "mixer/", "players/", "playlist/"};
    for (const QString &k : from.allKeys()) {
        bool take = false;
        for (const char *g : groups) take = take || k.startsWith(QLatin1String(g));
        if (take) to.setValue(k, from.value(k));
    }
    to.sync();
    QDir().mkpath(dataDir(id));
    store(l);
    return id;
}

void remove(const QString &id)
{
    if (id.isEmpty() || id == g_current) return;
    QVector<Entry> l = list();
    l.removeIf([&](const Entry &e) { return e.id == id; });
    store(l);
}

QString dataDir(const QString &id)
{
    const QString base = QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation) + QStringLiteral("/eter");
    return id.isEmpty() ? base : base + QStringLiteral("/stations/") + id;
}
QString dataDir() { return dataDir(g_current); }

}
