// Beérkezett voice trackek: amit a párosított telefonokról és laptopokról küldtek. A várakozók meghallgathatók,
// jóváhagyhatók vagy elutasíthatók.
#pragma once
#include <QDialog>

class MainWindow;
class RemoteVt;

class VtInboxDialog : public QDialog {
    Q_OBJECT
public:
    VtInboxDialog(MainWindow *main, RemoteVt *vt);

private:
    void refresh();
    void buttons();
    QString current() const;
    MainWindow *main_;
    RemoteVt *vt_;
    class QTableWidget *table_;
    class QLabel *info_;
    class QPushButton *play_, *reject_, *approve_;
};
