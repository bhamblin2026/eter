// Dátumok egységes, rövid alakja a felületen (Beállítások → Óra → Dátumformátum), az idő mindig 24 órás.
#pragma once
#include "core/StationTime.h"

#include "i18n.h"

#include <QDateTime>
#include <QLocale>
#include <QSettings>

namespace datetext {

inline QString date(const QDate &d)
{
    const QString f = QSettings().value(QStringLiteral("ui/dateFormat"), QStringLiteral("lang")).toString();
    if (f == QLatin1String("os")) return QLocale::system().toString(d, QLocale::ShortFormat);
    if (f == QLatin1String("us")) return d.toString(QStringLiteral("MM/dd/yyyy"));
    if (f == QLatin1String("uslong")) return QLocale(QLocale::English, QLocale::UnitedStates).toString(d, QStringLiteral("MMM d, yyyy"));
    if (f == QLatin1String("iso")) return d.toString(Qt::ISODate);
    return d.toString(TR("yyyy.MM.dd."));
}

// Év nélkül, keskeny helyre.
inline QString shortDate(const QDate &d)
{
    const QString f = QSettings().value(QStringLiteral("ui/dateFormat"), QStringLiteral("lang")).toString();
    if (f == QLatin1String("us")) return d.toString(QStringLiteral("MM/dd"));
    if (f == QLatin1String("uslong")) return QLocale(QLocale::English, QLocale::UnitedStates).toString(d, QStringLiteral("MMM d"));
    if (f == QLatin1String("iso")) return d.toString(QStringLiteral("MM-dd"));
    return d.toString(TR("MM.dd."));
}

inline QString dateTime(const QDateTime &t, bool seconds = false)
{
    return date(t.date()) + QLatin1Char(' ') + t.time().toString(seconds ? QStringLiteral("HH:mm:ss") : QStringLiteral("HH:mm")) + eter::foldMark(t);
}

inline QString shortDateTime(const QDateTime &t) { return shortDate(t.date()) + QLatin1Char(' ') + t.time().toString(QStringLiteral("HH:mm")) + eter::foldMark(t); }

} // namespace datetext
