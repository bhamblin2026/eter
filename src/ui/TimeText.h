// Időzóna és óraátállítás szövegei.
#pragma once
#include "core/StationTime.h"

namespace timetext {
QString zoneCity(const QByteArray &id);                 // „Europe/Budapest” → „Budapest”
QString utc(int offsetS);                               // „UTC+1”
QString shift(const eter::Shift &s);
}
