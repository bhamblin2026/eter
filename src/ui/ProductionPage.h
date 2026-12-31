// Produkció munkatér: a hangtár elemei számmal, érvényességgel és állapottal, balra a kategóriákkal; innen készül az új reklám,
// az új változat és a felvétel. Dupla kattintás: reklámnál a Reklámszerkesztő, más elemnél az Elemszerkesztő.
#pragma once
#include "db/Database.h"

#include <QAbstractTableModel>
#include <QCollator>
#include <QWidget>
#include <functional>

class QAction;
class QLabel;
class QLineEdit;
class QTreeWidget;
class QTreeWidgetItem;
class QProgressBar;
class QPushButton;
class QTableView;
class QTimer;
namespace eter { class Engine; }

class ProductionModel : public QAbstractTableModel {
    Q_OBJECT
public:
    enum Column { Number, Title, Type, Length, From, Until, State, ColumnCount, Place = ColumnCount };
    enum StateKind { Valid, LastDay, NotYet, Expired, Missing, NoAudio, Disabled };
    explicit ProductionModel(QObject *parent = nullptr) : QAbstractTableModel(parent), collator_(QLocale()) { collator_.setCaseSensitivity(Qt::CaseInsensitive); collator_.setNumericMode(true); }
    void setItems(const QVector<Item> &all, const QSet<int> &missing);
    void setFilter(const QSet<int> &categories, const QString &text);
    int rowCount(const QModelIndex & = {}) const override { return int(rows_.size()); }
    int columnCount(const QModelIndex & = {}) const override { return place ? ColumnCount + 1 : ColumnCount; }
    std::function<QString(const Item &)> place;   // távoli szerkesztő: hol van a hang (külön oszlop)
    void setPlace(std::function<QString(const Item &)> f)
    {
        beginInsertColumns({}, ColumnCount, ColumnCount);
        place = std::move(f);
        endInsertColumns();
    }
    void placeChanged() { if (place && rowCount()) emit dataChanged(index(0, Place), index(rowCount() - 1, Place)); }
    QVariant data(const QModelIndex &index, int role) const override;
    QVariant headerData(int section, Qt::Orientation o, int role) const override;
    void sort(int column, Qt::SortOrder order) override;
    const Item *at(int row) const { return row >= 0 && row < rows_.size() ? &all_[rows_[row]] : nullptr; }
    int rowOf(int itemId) const;
    StateKind stateOf(const Item &it) const;
    static QString stateText(StateKind k);

private:
    void apply();
    QVector<Item> all_;
    QVector<int> rows_;
    QSet<int> missing_, cats_;
    QString text_;
    int sortColumn_ = Number;
    Qt::SortOrder order_ = Qt::AscendingOrder;
    QCollator collator_;
};

class ProductionPage : public QWidget {
    Q_OBJECT
public:
    ProductionPage(Database *db, eter::Engine *engine, std::function<QSet<int>()> missing, QWidget *parent = nullptr);
    void reload();                               // amikor látszik, azonnal; különben a következő megjelenéskor
    void selectItem(int id);
    int currentItem() const;
    QVector<int> selectedItems() const;
    int currentCategory() const;
    void releasePreview();
    void setOutputText(const QString &t);
    // Távoli szerkesztő: a hang előbb letöltődhet (prepare: igaz, ha már játszható; különben kész állapotban hívja a másodikat),
    // és külön oszlop mutatja, hol van. A csomagok és a küldés itt nincs.
    void setRemote(std::function<QString(const Item &)> place, std::function<bool(int id, std::function<void()> ready)> prepare);
    void placeChanged() { model_->placeChanged(); }
    QStringList rowsForTest() const;
    void setSearchForTest(const QString &t);
    void selectCategoryForTest(int id);

signals:
    void editRequested(int itemId);
    void newSpotRequested(bool withFile);
    void newVersionRequested(int itemId, int how);
    void recordRequested(int categoryId);
    void importRequested();
    void deleteRequested(const QVector<int> &ids);   // üres lista: csak a lejártak szabálya
    void packageRequested(const QVector<int> &ids);
    void sendRequested(const QVector<int> &ids);
    void readPackageRequested();
    void measureRequested(const QVector<int> &ids);
    void previewStarting();
    void message(const QString &text);

protected:
    void showEvent(QShowEvent *) override;
    bool eventFilter(QObject *o, QEvent *e) override;

private:
    void reloadNow();
    void applyFilter();
    void updateButtons();
    void togglePreview();
    void stopPreview();
    void contextMenu(const QPoint &pos);
    Database *db_;
    eter::Engine *engine_;
    std::function<QSet<int>()> missing_;
    ProductionModel *model_;
    QTreeWidget *cats_;
    static QString nodeKey(const QTreeWidgetItem *n);
    QSet<int> currentBranch() const;
    QTableView *view_;
    QLineEdit *search_;
    QPushButton *version_, *edit_, *delete_, *play_, *send_, *pack_;
    QAction *readPackage_ = nullptr;
    std::function<bool(int, std::function<void()>)> prepare_;
    int waitingFor_ = 0;                         // ez szólal meg, amint letöltődött
    QLabel *title_, *time_, *output_, *empty_;
    QProgressBar *progress_;
    QTimer *timer_ = nullptr, *delay_ = nullptr;
    std::string playing_;                        // az előhallgatott fájl; üres: nem szól
    bool stale_ = true, filling_ = false;
};
