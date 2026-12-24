// Az elem (vagy a kategória) kilépése a következő elemre: automatikus, utána átfedés nélkül, vagy a következő szám
// intrójára fekszik (például egy sweeper vagy jingle: a szám alatta indul). Az elemszerkesztőben és a Kategóriák ablakban.
#pragma once
#include "db/Database.h"

#include <QWidget>

class QComboBox;
class QDoubleSpinBox;
class QLabel;

// A kategória alapbeállítása (a beállítások között tárolva); auto = nincs.
ClockTrans categoryTrans(Database *db, int categoryId);      // az érvényes (a szülőtől örökölve, ha nincs saját)
ClockTrans categoryOwnTrans(Database *db, int categoryId);   // csak a saját beállítása
bool categoryNoStretch(Database *db, int categoryId);         // az időnyújtás tiltva (a szülőtől örökölve is)
void setCategoryTrans(Database *db, int categoryId, const ClockTrans &trans);

class TransOutEdit : public QWidget {
    Q_OBJECT
public:
    // autoText: az első lehetőség felirata (az elemnél „a kategória szerint”, a kategóriánál „automatikus”).
    explicit TransOutEdit(const QString &autoText, QWidget *parent = nullptr);
    void setTrans(const ClockTrans &t);
    ClockTrans trans() const;           // csak a kilépés (out, align, duckDb); in = auto

signals:
    void changed();

private:
    void updateEnabled();
    QComboBox *mode_, *align_;
    QDoubleSpinBox *duck_;
    QLabel *duckLabel_;
};
