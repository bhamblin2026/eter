// A blokkcsoport hosszának és automatikus feltöltésének szerkesztője (Reklám → Blokkhelyek és beállítások).
#pragma once
#include "db/Database.h"
#include "sched/AdPlanner.h"

#include <QWidget>

#include <functional>

class QCheckBox;
class QComboBox;
class QListWidget;
class QPushButton;
class QSpinBox;

class AdFillEditor : public QWidget {
public:
    AdFillEditor(Database *db, std::function<void()> changed, QWidget *parent = nullptr);
    void load(const AdGroup &g);
    void store(AdGroup &g) const;
    void addSource(int categoryId);      // a teszteknek is

private:
    void refreshList(int select);
    void updateButtons();
    void changedNow();
    Database *db_;
    std::function<void()> changed_;
    bool loading_ = false;
    QSpinBox *target_, *tolerance_, *perBlock_;
    QCheckBox *fill_;
    QComboBox *pos_;
    QListWidget *list_;
    QPushButton *add_, *up_, *down_, *remove_;
    QVector<AdFill> sources_;
};
