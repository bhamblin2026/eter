// Védett műsor: a műsor elemei, időpontja és viselkedése. A beillesztést a főablak végzi (MainWindow::insertProgram);
// az Időzítések lapon csak a beállításai látszanak (Settings), ott az elem és az időpont az időzítésé.
#pragma once
#include "db/Database.h"

#include <QDialog>
#include <functional>

class QButtonGroup;
class QCheckBox;
class QComboBox;
class QDateEdit;
class QLabel;
class QLineEdit;
class QPushButton;
class QTableWidget;
class QTimeEdit;

class ProgramDialog : public QDialog {
    Q_OBJECT
public:
    enum Mode { Create, Edit, Running, Settings };        // Running: a műsor már szól, csak a beállításai módosíthatók
    ProgramDialog(Database *db, Mode mode, QWidget *parent);

    void setName(const QString &name);
    void setStart(const QDateTime &t);
    void setItems(const QVector<Item> &items);
    void setSettings(const GuardSettings &s);
    QString name() const;
    QDateTime start() const;                              // „ekkorra érjen véget” esetén a hosszból visszaszámolva
    QVector<int> itemIds() const;
    GuardSettings settings() const;
    qint64 lengthMs() const;

    // A mentés: üres szöveg, ha sikerült (az ablak bezár), különben a hiba oka.
    std::function<QString()> commit;
    static QString span(qint64 ms);                       // ó:pp:mm

private:
    void addItems(const QVector<Item> &items);
    void moveSelected(int by);
    void refresh();

    Database *db_;
    Mode mode_;
    QVector<Item> items_;
    bool reservedOk_ = true;
    QLineEdit *name_ = nullptr;
    QDateEdit *date_ = nullptr;
    QComboBox *anchor_ = nullptr, *after_, *afterPlaylist_, *resume_;
    QTimeEdit *time_ = nullptr;
    QTableWidget *table_ = nullptr;
    QCheckBox *protect_, *natural_, *noStretch_;
    QButtonGroup *ads_;
    QLabel *avail_ = nullptr, *length_ = nullptr, *end_ = nullptr, *diff_ = nullptr, *hours_ = nullptr, *error_;
    QPushButton *ok_;
    GuardSettings base_;
};
