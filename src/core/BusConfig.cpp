#include "core/BusConfig.h"

#include "i18n.h"

#include <QSettings>
#include <algorithm>

QString BusConfig::busName(int bus)
{
    static const char *n[] = {"PGM", "AUD", "AUX", "CUE"};
    return QString::fromLatin1(n[std::clamp(bus, 0, 3)]);
}

QString BusConfig::sourceName(int src)
{
    switch (src) {
    case E::BusA: return TR("%1 lejátszó").arg(QStringLiteral("A"));
    case E::BusB: return TR("%1 lejátszó").arg(QStringLiteral("B"));
    case E::BusC: return TR("%1 lejátszó").arg(QStringLiteral("C"));
    case E::BusVt: return TR("Voice track, ráfektetett elemek");
    case E::BusCart: return TR("Cartwall");
    case E::BusMic: return TR("Mikrofon");
    case E::BusRemote: return TR("Távoli mikrofonok");
    default: return TR("Vonalbemenet");
    }
}

BusConfig BusConfig::defaults()
{
    const QSettings s;
    BusConfig c;
    for (int i = 0; i < E::BusSourceCount; ++i) c.send[i][i == E::BusLine ? E::Aud : E::Pgm] = true;
    c.out[E::Pgm] = {true, s.value(QStringLiteral("audio/player1")).toString(), 0};
    c.out[E::Cue] = {true, s.value(QStringLiteral("audio/pfl")).toString(), 0};
    return c;
}

BusConfig BusConfig::load()
{
    const QSettings s;
    BusConfig c = defaults();
    c.on = s.value(QStringLiteral("bus/on"), false).toBool();
    for (int b = 0; b < E::BusCount; ++b) {
        const QString k = QStringLiteral("bus/%1/").arg(busName(b).toLower());
        if (s.contains(k + QStringLiteral("device"))) c.out[b].device = s.value(k + QStringLiteral("device")).toString();
        if (b == E::Aud || b == E::AuxBus) c.out[b].used = s.value(k + QStringLiteral("used"), false).toBool();
        c.out[b].db = std::clamp(s.value(k + QStringLiteral("db"), 0.0).toDouble(), -60.0, 6.0);
    }
    for (int i = 0; i < E::BusSourceCount; ++i) {
        const QString v = s.value(QStringLiteral("bus/send%1").arg(i)).toString();
        if (v.size() == E::BusCount)
            for (int b = 0; b < E::BusCount; ++b) c.send[i][b] = v[b] == QLatin1Char('1');
    }
    for (int i = 0; i < 2; ++i) {
        const QString k = i ? QStringLiteral("bus/line/") : QStringLiteral("bus/mic/");
        c.in[i].used = s.value(k + QStringLiteral("used"), false).toBool();
        c.in[i].device = s.value(k + QStringLiteral("device")).toString();
        c.in[i].mode = std::clamp(s.value(k + QStringLiteral("mode"), 0).toInt(), 0, 2);
    }
    return c;
}

void BusConfig::save() const
{
    QSettings s;
    s.setValue(QStringLiteral("bus/on"), on);
    for (int b = 0; b < E::BusCount; ++b) {
        const QString k = QStringLiteral("bus/%1/").arg(busName(b).toLower());
        s.setValue(k + QStringLiteral("device"), out[b].device);
        s.setValue(k + QStringLiteral("used"), out[b].used);
        s.setValue(k + QStringLiteral("db"), out[b].db);
    }
    for (int i = 0; i < E::BusSourceCount; ++i) {
        QString v;
        for (int b = 0; b < E::BusCount; ++b) v += QLatin1Char(send[i][b] ? '1' : '0');
        s.setValue(QStringLiteral("bus/send%1").arg(i), v);
    }
    for (int i = 0; i < 2; ++i) {
        const QString k = i ? QStringLiteral("bus/line/") : QStringLiteral("bus/mic/");
        s.setValue(k + QStringLiteral("used"), in[i].used);
        s.setValue(k + QStringLiteral("device"), in[i].device);
        s.setValue(k + QStringLiteral("mode"), in[i].mode);
    }
}
