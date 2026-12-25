// Számok kezelése: a cart-számok foglaltsága tartományonként, az ütközések, a szám nélküli elemek, a tömeges kiosztás,
// átszámozás, foglalás, a lista be- és kivitele és az előzmények visszavonással (core/CartNumbers.h).
#pragma once
#include "core/CartNumbers.h"
#include "db/Database.h"

#include <QAbstractTableModel>
#include <QDialog>
#include <QSet>

class MainWindow;
class QComboBox;
class QLabel;
class QLineEdit;
class QPushButton;
class QTableView;
class QTabWidget;

// Egy tartomány térképe: egy kocka 1, 10, 100 … szám.
class NumberMap : public QWidget {
    Q_OBJECT
public:
    explicit NumberMap(QWidget *parent = nullptr);
    void setData(int from, int to, const QSet<int> &used, const QSet<int> &clash);
    int unit() const { return unit_; }
    QSize sizeHint() const override;
signals:
    void picked(int number);
protected:
    void paintEvent(QPaintEvent *) override;
    void mousePressEvent(QMouseEvent *e) override;
    bool event(QEvent *e) override;
private:
    int columns() const;
    int cellAt(const QPoint &p) const;
    int from_ = 0, to_ = -1, unit_ = 10;
    QVector<char> cells_;          // 0 szabad, 1 van foglalt, 2 ütközés
    QVector<int> counts_;
};

class NumbersModel : public QAbstractTableModel {
    Q_OBJECT
public:
    enum State { Fine, Free, Clash, Missing, Off, Reserved, Held, NoNumber };
    struct Line { int no = 0, to = 0, version = 0, item = 0, versions = 0; QString title, artist, kind; qint64 last = 0; State state = Fine; QString text; };
    using QAbstractTableModel::QAbstractTableModel;
    void setLines(const QVector<Line> &l);
    const Line *line(int row) const { return row >= 0 && row < lines_.size() ? &lines_[row] : nullptr; }
    int rowOf(int number) const;
    int rowCount(const QModelIndex &p = {}) const override { return p.isValid() ? 0 : int(lines_.size()); }
    int columnCount(const QModelIndex & = {}) const override { return 6; }
    QVariant data(const QModelIndex &i, int role) const override;
    QVariant headerData(int s, Qt::Orientation o, int role) const override;
private:
    QVector<Line> lines_;
};

class NumbersDialog : public QDialog {
    Q_OBJECT
public:
    explicit NumbersDialog(MainWindow *main);
    void refresh();
    enum Tab { Occupancy, Clashes, Unnumbered, History };
    void showTab(Tab t);

    // Külön is használt ablakok
    static bool editRange(QWidget *parent, Database *db, cartno::Range *r, const QVector<cartno::Range> &others);
    static bool assign(MainWindow *main, QWidget *parent, const QVector<int> &itemIds);   // üres: a szám nélküliek
    static bool renumber(MainWindow *main, QWidget *parent, const QVector<int> &itemIds);

    // A lista be- és kivitele
    static QString csv(Database *db);
    struct CsvResult { QVector<cartno::Change> changes; int lines = 0, unknown = 0, same = 0; QStringList problems; };
    static CsvResult readCsv(Database *db, const QString &text);

private:
    void fillOccupancy();
    void fillHistory();
    void updateButtons();
    QVector<int> selectedItems() const;
    QTableView *view() const;
    void reserveDialog();
    void giveNew(bool asVersion);
    MainWindow *main_;
    Database *db_;
    QTabWidget *tabs_;
    QComboBox *range_;
    QLabel *info_, *unit_, *status_;
    NumberMap *map_;
    QLineEdit *search_;
    QTableView *views_[3];
    NumbersModel *models_[3];
    class QTableWidget *history_;
    QPushButton *versions_, *assign_, *renumber_, *reserve_, *release_, *undo_, *newNo_, *newVer_;
    bool filling_ = false;
};
