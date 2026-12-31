// Reklám: kampányok (érvényesség, spotok, heti rács nap × óra adásszámmal), a blokkhelyek (óránként szabadon
// választott percek, naponként saját beállítással), a blokkok beállításai, és a teljesülés (mai terv, lement,
// adásigazolás). A blokkokat a playlist generálása rakja össze (sched/AdPlanner).
#pragma once
#include "db/Database.h"

#include <QWidget>
#include <QHash>
#include <QDate>
#include <functional>

class QCheckBox;
class QComboBox;
class QDateEdit;
class QLabel;
class QLineEdit;
class QListWidget;
class QPushButton;
class QSpinBox;
class QStackedWidget;
class QTableWidget;
class QToolButton;
class QVBoxLayout;

// A heti rács: 7 nap × 24 óra, cellánként az adásszám. Kattintás: +1 (3 után 0), jobb gomb: −1; húzással a többi
// cella is az első cella új értékét kapja.
class AdGrid : public QWidget {
    Q_OBJECT
public:
    explicit AdGrid(QWidget *parent = nullptr);
    void setGrid(const QByteArray &g);
    QByteArray grid() const { return grid_; }
    void setAccent(const QColor &c) { accent_ = c; update(); }
    QSize sizeHint() const override { return {900, 260}; }
    QSize minimumSizeHint() const override { return {640, 230}; }
signals:
    void changed();
protected:
    void paintEvent(QPaintEvent *) override;
    void mousePressEvent(QMouseEvent *e) override;
    void mouseMoveEvent(QMouseEvent *e) override;
    void mouseReleaseEvent(QMouseEvent *) override;
private:
    QRect cellRect(int d, int h) const;
    bool cellAt(const QPoint &p, int *d, int *h) const;
    QByteArray grid_ = QByteArray(168, '0');
    QColor accent_{"#f5a524"};
    int paintValue_ = -1;
};

class AdsPage : public QWidget {
    Q_OBJECT
public:
    AdsPage(Database *db, QWidget *parent = nullptr);
    void reload();
    // A kampányok, a blokkhelyek vagy a teljesülés máshol változtak: frissül, amit épp nem itt szerkesztenek.
    void changedElsewhere();
    void countsChanged();                  // csak a lement és az ütemezett reklámok száma változott
    // Távoli szerkesztő: van-e a spotnak hangja a playouton (itt a fájl nem feltétlenül van meg).
    void setAudioCheck(std::function<bool(int itemId)> f) { audioOk_ = std::move(f); }
    void rowRenumbered(const QString &table, int before, int now);
    void itemRenumbered(int before, int now);
    void selectCampaignForTest(int index);
    void showViewForTest(int view);
signals:
    void message(const QString &text);
    void regenerateRequested();           // a kampány vagy a blokkhelyek változtak: a jövőbeli órák újragenerálhatók
    void blockActivated(int playlistGroup);   // a nap egyik blokkjára kattintottak
private:
    QWidget *buildCampaigns();
    QWidget *buildPlaces();
    void fillList();
    void showCampaign(int id);
    QString spotProblem(int itemId, const QDate &day) const;
    std::function<bool(int)> audioOk_;
    bool keepEditor_ = false;              // a lista újratöltése nem írja át a szerkesztett mezőket
    mutable QHash<QString, std::pair<qint64, bool>> fileSeen_;
    void saveCurrent();
    void scheduleSave();
    void addSpots();
    void updateSummary();
    void loadPlaces();
    void savePlaces();
    void rebuildPlaceRows();
    void refreshReport();
    void openReports();

    Database *db_;
    QVector<AdCampaign> camps_;
    AdCampaign cur_;
    bool loading_ = false;
    class QTimer *saveTimer_ = nullptr;
    QStackedWidget *views_ = nullptr;
    QToolButton *viewBtn_[2] = {nullptr, nullptr};
    // kampányok
    QListWidget *list_ = nullptr;
    QComboBox *filter_ = nullptr;
    QLineEdit *search_ = nullptr, *name_ = nullptr, *client_ = nullptr;
    QComboBox *sector_ = nullptr;
    QStringList sectorList() const;       // a beállított ágazatok + a kampányokon használtak
    void editSectors();
    void refreshSectors();
    QPushButton *color_ = nullptr, *pause_ = nullptr, *copy_ = nullptr, *del_ = nullptr;
    QDateEdit *from_ = nullptr, *to_ = nullptr;
    QComboBox *pos_ = nullptr;
    QListWidget *spots_ = nullptr;
    // Blokkcsoportok: a kampányé, a lista szűrője, a blokkhelyek lapján az aktív (ide kerül az új hely, ennek a beállításai látszanak).
    QComboBox *campGroup_ = nullptr, *groupFilter_ = nullptr;
    QVector<AdGroup> groups_;
    int curGroup_ = 0;
    QHash<int, int> placeGroups_;          // óra × 60 + perc → csoport (ami nincs benne: az alapcsoporté)
    QWidget *groupBar_ = nullptr;
    class QToolButton *groupMenu_ = nullptr;
    QLabel *limitsCaption_ = nullptr;
    const AdGroup &groupOf(int id) const;
    void reloadGroups();
    void selectGroup(int id);
    void loadGroupFields();
    void newGroup();
    void editGroup(int what);              // 0 név, 1 szín, 2 törlés
    void movePlace(int hour, int minute, int group);
    QLabel *sourceCaption_ = nullptr, *categoryNote_ = nullptr;
    QComboBox *source_ = nullptr, *category_ = nullptr;      // kiválasztott spotok vagy véletlen elem kategóriából
    QStackedWidget *sourceStack_ = nullptr;
    QPushButton *addSpot_ = nullptr;
    void reloadCategories();
    void showSource();
    int formCategory() const;              // a kategória az űrlapon; 0: kiválasztott spotok
    struct PoolInfo { int all = 0, usable = 0; qint64 minMs = 0, maxMs = 0; };
    PoolInfo poolInfo(int categoryId, const QDate &day) const;
    AdGrid *grid_ = nullptr;
    QLabel *summary_ = nullptr, *state_ = nullptr;
    QWidget *editor_ = nullptr, *empty_ = nullptr;
    // blokkhelyek
    QComboBox *weekday_ = nullptr;
    QCheckBox *own_ = nullptr;
    QWidget *placeRows_ = nullptr;
    QVBoxLayout *placeLayout_ = nullptr;
    QHash<int, QVector<int>> places_;
    int shownDay_ = -1;
    QSpinBox *maxLen_ = nullptr, *maxN_ = nullptr;
    class AdFillEditor *fillEditor_ = nullptr;
    class QLabel *blockSummary_ = nullptr;
    QComboBox *intro_ = nullptr, *outro_ = nullptr;
    QCheckBox *onePerClient_ = nullptr, *onePerSector_ = nullptr, *carry_ = nullptr, *hard_ = nullptr;
    QSpinBox *maxDelay_ = nullptr;
    // teljesülés
    QDateEdit *day_ = nullptr;
    QTableWidget *report_ = nullptr, *blocks_ = nullptr;
};
