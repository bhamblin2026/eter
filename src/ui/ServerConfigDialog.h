// A külső SQL szerver kapcsolódási adatai egy kis ablakban (az indításkori hibaablak „Beállítások…” gombja).
#pragma once

class QWidget;

namespace serverdlg {
// true: a felhasználó mentette az adatokat (sql/* beállítások).
bool edit(QWidget *parent);
}
