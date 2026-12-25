// Felhasználóváltás: a felhasználók csempéi, az állomás munkatere, PIN-kód, és a mentetlen munkatér kérdése.
#pragma once
#include <QDialog>
#include <QIcon>

class MainWindow;

QPixmap userBadge(const QString &initials, const QColor &color, int px, qreal dpr = 2);
QPixmap stationBadge(int px, qreal dpr = 2);

class UserSwitchDialog : public QDialog {
    Q_OBJECT
public:
    UserSwitchDialog(MainWindow *main, const QString &uid);

private:
    void select(const QString &uid);
    void go(bool save);
    MainWindow *main_;
    QString uid_;                    // a kiválasztott; üres: az állomás
    QList<class QPushButton *> tiles_;
    class QLabel *who_ = nullptr, *error_ = nullptr, *dirty_ = nullptr;
    class QWidget *pinRow_, *spaceRow_;
    class QLineEdit *pin_;
    class QComboBox *space_;
    class QPushButton *go_ = nullptr, *saveGo_ = nullptr;
    class QCheckBox *stay_ = nullptr;
    bool login_ = false;             // belépés (jelszóval), nem csak munkatérváltás
};
