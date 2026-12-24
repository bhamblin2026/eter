// A módosítások naplójának ablaka (Rendszer lap, Beállítások → Hálózat): szűrés időszakra, felhasználóra és szövegre, CSV.
#pragma once
#include "core/RemoteLog.h"

#include <QDialog>

class QComboBox;
class QLabel;
class QLineEdit;
class QTableWidget;

class RemoteLogDialog : public QDialog {
    Q_OBJECT
public:
    explicit RemoteLogDialog(QWidget *parent = nullptr);
private:
    void load();
    void fill();
    void saveCsv();
    QVector<rmtlog::Entry> all_, shown_;
    QComboBox *period_, *who_;
    QLineEdit *search_;
    QTableWidget *table_;
    QLabel *info_;
};
