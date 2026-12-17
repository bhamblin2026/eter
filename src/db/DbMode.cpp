#include "DbMode.h"

#include <QSettings>

namespace dbmode {

bool serverSelected()
{
    if (qEnvironmentVariableIsSet("ETER_DB_SERVER")) return true;
    return QSettings().value("db/mode", QStringLiteral("local")).toString() == QLatin1String("server");
}

void setServerSelected(bool on) { QSettings().setValue("db/mode", on ? QStringLiteral("server") : QStringLiteral("local")); }

sqlsrv::Config serverConfig()
{
    sqlsrv::Config c = sqlsrv::Config::load();
    const QString env = qEnvironmentVariable("ETER_DB_SERVER");
    if (!env.isEmpty()) {
        const QStringList p = env.split(QLatin1Char(';'));
        if (p.size() >= 5) {
            c.host = p[0];
            c.port = p[1].toInt();
            c.user = p[2];
            c.password = p[3];
            c.database = p[4];
            c.verifyCert = false;
        }
    }
    c.enabled = true;
    return c;
}

QString serverLabel(const sqlsrv::Config &cfg) { return QStringLiteral("%1:%2/%3").arg(cfg.host).arg(cfg.port).arg(cfg.database); }

} // namespace dbmode
