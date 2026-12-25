// A belépés és a jogok kisebb ablakai.
#pragma once
#include <QString>
class QWidget;
class MainWindow;

namespace accessdlg {

bool permit(QWidget *parent, int perm, const QString &what, QString *who);      // más felhasználó engedélye egy műveletre
bool newPassword(QWidget *parent, const QString &user, QString *hash);          // új jelszó, kétszer
void editRoles(QWidget *parent);
void showLog(QWidget *parent);
void changeOwnPassword(QWidget *parent);

}
