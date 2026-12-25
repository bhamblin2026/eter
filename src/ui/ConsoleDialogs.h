// A keverőpult (Ember+) ablakai: hozzárendelés (tallózás, tanulás a pultról), visszajelzés, napló, pultprofil betöltése.
#pragma once
#include "ember/ConsoleControl.h"

#include <QDialog>

class ConsoleAssignDialog : public QDialog {
    Q_OBJECT
public:
    enum Kind { Control, Lamp, PickControl, PickLamp };         // Pick: csak a jel választása (profil hiányzó jeléhez)
    ConsoleAssignDialog(ConsoleControl *cc, Kind kind, QWidget *parent);
    ~ConsoleAssignDialog() override;
    void setBinding(const ConsoleControl::Binding &b);
    void setFeedback(const ConsoleControl::Feedback &f);
    ConsoleControl::Binding binding() const;
    ConsoleControl::Feedback feedback() const;
    QString key() const { return key_; }
    QString label() const { return label_; }

private:
    void fillTree();
    void filter();
    void choose(const QString &key);
    void setLearning(bool on);
    void onValue(const ember::Item *i, const QVariant &before);
    void refresh();
    bool suits(const ember::Item *i) const;
    QString problem() const;

    ConsoleControl *cc_;
    Kind kind_;
    bool learning_ = false;
    QString key_, label_;
    class QTreeWidget *tree_;
    class QTableWidget *moved_;
    class QStackedWidget *stack_;
    class QLineEdit *search_;
    class QPushButton *browseBtn_, *learnBtn_ = nullptr, *ok_;
    class QLabel *signal_, *now_, *note_, *problem_, *learnCount_;
    class QComboBox *what_, *how_;
    class QCheckBox *invert_ = nullptr, *limitOn_ = nullptr;
    class QDoubleSpinBox *limit_ = nullptr;
    class QWidget *limitRow_ = nullptr;
    QHash<QString, class QTreeWidgetItem *> items_;
};

void showConsoleLog(QWidget *parent, ConsoleControl *cc);
// Hamis: a felhasználó meggondolta magát, vagy a fájl nem jó.
bool loadConsoleProfile(QWidget *parent, ConsoleControl *cc, const QString &path);
