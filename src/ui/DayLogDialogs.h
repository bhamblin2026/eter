// A generált napok ablakai: zárolás, zárolt rész módosítása, változatok; és a két állapotot egymás mellé tevő táblázat.
#pragma once
#include "core/DayPlan.h"
#include "db/Database.h"

#include <QDialog>
#include <QSet>
#include <QTableWidget>
#include <functional>

class QCheckBox;
class QLabel;
class QLineEdit;
class QListWidget;
class QPushButton;
class QRadioButton;

class LockDialog : public QDialog {
    Q_OBJECT
public:
    enum What { Items, Order, Block, Hour, Day };
    struct Scope {
        int items = 0;              // a kijelölt sorok száma
        QString title;              // egy sornál az elem címe
        QString block;              // a blokk neve (üres: nincs)
        QString hour;               // „18:00” (üres: nincs óra)
        QDate date;
    };
    LockDialog(const Scope &s, QWidget *parent);
    What what() const;
    QString note() const;
    static QString infoText(const QString &json);         // „Zárolta: Laci, 12. 25. 14:20 – „megjegyzés””
    static QString shortText(const QString &json);        // „Laci, 14:20”
    static QString noteText(const QString &json);

private:
    QVector<QPair<What, QRadioButton *>> radios_;
    QLineEdit *note_;
};

class UnlockDialog : public QDialog {
    Q_OBJECT
public:
    UnlockDialog(const QString &problem, const QString &info, const QString &what, bool hour, QWidget *parent);
    int answer() const { return answer_; }                // −1: mégse, 1: módosítás most, 2: feloldás
    bool keepLocked() const;

private:
    int answer_ = -1;
    QCheckBox *keep_;
};

// Órafejlécek és alattuk a két állapot sorai egymás mellett.
class CompareTable : public QTableWidget {
    Q_OBJECT
public:
    explicit CompareTable(const QString &oldName, const QString &newName, const QString &settingsKey, QWidget *parent = nullptr);
    void clearAll();
    // check: a fejléc jelölőnégyzete (üres felirat: nincs)
    QCheckBox *addHour(const QString &title, const QString &info, const QString &checkText, bool checked, bool locked);
    void addNote(const QString &text);
    int addRows(const QDate &date, int slot, const QVector<PlanRow> &oldRows, const QVector<PlanRow> &newRows, bool onlyDiff);     // az eltérések száma
};

class VersionsDialog : public QDialog {
    Q_OBJECT
public:
    VersionsDialog(Database *db, const QDate &date, QWidget *parent);
    std::function<DayPlan(const QDate &)> current;
    std::function<bool(const QDate &, const QString &label)> save;
    std::function<QString(int id, const QSet<int> &hours)> restore;
    void reload(int keepId = 0);

private:
    void showVersion();
    void updateButton();
    QSet<int> selected() const;

    Database *db_;
    QDate date_;
    QListWidget *list_;
    QTableWidget *hours_;
    QLabel *title_, *info_;
    QPushButton *details_, *restore_;
    DayPlan plan_, now_;
    int id_ = 0;
    bool filling_ = false;
};
