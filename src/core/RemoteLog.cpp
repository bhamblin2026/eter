#include "core/StationTime.h"
#include "RemoteLog.h"

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QHash>
#include <QJsonDocument>
#include <QJsonObject>
#include <QStandardPaths>

#include <algorithm>

namespace rmtlog {

QString directory() { return QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation) + QStringLiteral("/eter/tavoli-naplo"); }
static QString fileOf(const QDate &d) { return directory() + QLatin1Char('/') + d.toString(QStringLiteral("yyyy-MM")) + QStringLiteral(".jsonl"); }

void add(const QString &who, const QString &from, const QString &area, const QString &what)
{
    if (what.isEmpty()) return;
    const QDateTime now = eter::wallNow();
    static QHash<QString, qint64> recent;
    const QString key = QStringList{who, from, area, what}.join(QChar(1));
    for (auto it = recent.begin(); it != recent.end();) it = now.toSecsSinceEpoch() - *it >= 60 ? recent.erase(it) : std::next(it);
    if (recent.contains(key)) return;
    recent.insert(key, now.toSecsSinceEpoch());
    QDir dir(directory());
    static bool cleaned = false;
    if (!cleaned) {
        cleaned = true;
        dir.mkpath(QStringLiteral("."));
        const QString oldest = now.date().addYears(-2).toString(QStringLiteral("yyyy-MM"));
        for (const QString &f : dir.entryList({QStringLiteral("????-??.jsonl")}, QDir::Files))
            if (f.left(7) < oldest) dir.remove(f);
    }
    QFile f(fileOf(now.date()));
    if (!f.open(QIODevice::WriteOnly | QIODevice::Append)) return;
    f.write(QJsonDocument(QJsonObject{{"at", now.toSecsSinceEpoch()}, {"who", who}, {"from", from}, {"area", area}, {"what", what.left(1000)}}).toJson(QJsonDocument::Compact) + '\n');
}

QVector<Entry> read(const QDate &from, const QDate &to)
{
    QVector<Entry> out;
    const qint64 lo = eter::dayStart(from).toSecsSinceEpoch(), hi = eter::dayStart(to.addDays(1)).toSecsSinceEpoch();
    for (QDate m(from.year(), from.month(), 1); m <= to; m = m.addMonths(1)) {
        QFile f(fileOf(m));
        if (!f.open(QIODevice::ReadOnly)) continue;
        while (!f.atEnd()) {
            const QJsonObject o = QJsonDocument::fromJson(f.readLine()).object();
            const qint64 at = o.value("at").toInteger();
            if (at >= lo && at < hi) out.push_back({at, o.value("who").toString(), o.value("from").toString(), o.value("area").toString(), o.value("what").toString()});
        }
    }
    std::stable_sort(out.begin(), out.end(), [](const Entry &a, const Entry &b) { return a.at < b.at; });
    std::reverse(out.begin(), out.end());
    return out;
}

}
