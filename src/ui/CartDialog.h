// Egy cart-szám változatai és rotációja: melyik mikor szólhat, mekkora súllyal, és mi legyen, ha egyik sem.
#pragma once
#include "core/CartRotation.h"

#include <QDialog>

class MainWindow;
class QCheckBox;
class QComboBox;
class QLabel;
class QPushButton;
class QRadioButton;
class QSpinBox;
class QTableWidget;

class CartDialog : public QDialog {
    Q_OBJECT
public:
    CartDialog(MainWindow *main, int cartNo);
    int cartNo() const { return no_; }
    bool save();

protected:
    void closeEvent(QCloseEvent *e) override;

private:
    void load();                       // az adatbázisból; a mentetlen súlyok és jelölések maradnak
    void changed();
    void preview();
    void updateButtons();
    int current() const;
    cartrot::Settings form() const;
    MainWindow *main_;
    Database *db_;
    int no_;
    bool dirty_ = false, loading_ = false;
    QVector<Item> versions_;
    QHash<int, QLabel *> shares_;      // elemenként; a táblázat újraépítésekor cserélődnek
    QHash<int, QSpinBox *> spins_;
    QHash<int, int> weights_;          // mentésig
    QHash<int, bool> enabled_;
    QComboBox *mode_;
    QCheckBox *noRepeat_;
    QTableWidget *table_;
    QRadioButton *skip_, *other_, *last_;
    QSpinBox *otherNo_;
    QLabel *otherName_, *next_, *status_;
    QPushButton *edit_, *listen_, *split_, *save_;
};
