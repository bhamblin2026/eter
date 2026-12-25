// Ha egy képernyő kiesik (kihúzott monitor, lekapcsolt dokkoló) vagy a mérete változik, a látható részen kívülre került
// ablakok a legközelebbi képernyőre kerülnek.
#pragma once
#include <QRect>
#include <QVector>

class QWidget;

namespace screenguard {
void install();                                              // a QApplication létrejötte után egyszer
int rescue();                                                // az elveszett ablakok vissza; ennyit mozgatott
// A hely, ahová az ablak kerül: üres, ha a címsora elérhető (a képernyők a tálca nélküli területek).
QRect placeFor(const QRect &window, const QVector<QRect> &screens);
} // namespace screenguard
