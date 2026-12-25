// Log beolvasása: 1. a fájl és az oszlopok, 2. összevetés a mostani nappal. A telepítést a főablak végzi.
#pragma once
#include "core/DayPlan.h"
#include "core/LogImport.h"
#include "db/Database.h"

#include <QDialog>
#include <QHash>
#include <QSet>
#include <functional>

class CompareTable;
class ExternalPlaylists;
class QCheckBox;
class QComboBox;
class QDateEdit;
class QLabel;
class QLineEdit;
class QPushButton;
class QSpinBox;
class QStackedWidget;
class QTableWidget;
class QTreeWidget;

class LogImportDialog : public QDialog {
    Q_OBJECT
public:
    LogImportDialog(Database *db, ExternalPlaylists *ext, const QDate &date, QWidget *parent);
    std::function<DayPlan(const QDate &)> current;
    std::function<QString(const DayPlan &, const QSet<int> &hours, const QString &fileName)> install;
    bool loadFile(const QString &path);
    QString result() const { return result_; }

    struct Found {
        int itemId = 0;
        QString newFile;                    // a hangtárban nincs, de a fájl megvan: telepítéskor bekerül
        QString title, artist;
        qint64 airMs = 0;
        QString problem;                    // letiltott, lejárt…; a sor ettől bekerül
        int several = 0;                    // ennyi elem illik rá
        bool missing() const { return !itemId && newFile.isEmpty(); }
    };

private:
    void buildFilePage();
    void buildComparePage();
    void fillFormats(const QString &select = {});
    void rebuildColumns();
    void saveFormat();
    void saveSample();
    bool check();                           // az összevetés elkészítése
    void indexLibrary();
    Found find(const logimp::Rec &r) const;
    void fillCompare();
    void updateCounts();
    void chooseItem();
    void doInstall();

    Database *db_;
    ExternalPlaylists *ext_;
    QStackedWidget *pages_;
    // 1. oldal
    QLineEdit *path_;
    QLabel *fileInfo_, *error_;
    QDateEdit *date_;
    QSpinBox *from_, *to_;
    QComboBox *format_;
    QTableWidget *columns_;
    QVector<QComboBox *> fields_;
    QCheckBox *byFile_, *byTitle_, *addFiles_;
    QPushButton *next_;
    logimp::Table table_;
    // 2. oldal
    QLabel *counts_, *sum_;
    QCheckBox *onlyDiff_;
    CompareTable *compare_;
    QTreeWidget *warnings_;
    QLabel *warnTitle_;
    QPushButton *choose_, *install_;
    QVector<logimp::Rec> recs_;
    QHash<int, Found> found_;               // sor → elem
    QHash<int, int> chosen_;                // sor → kézzel választott elem
    DayPlan now_, plan_;
    QSet<int> want_;                        // a cserélődő órák
    QHash<int, int> rowsIn_;                // óra → a fájl ennyi sora kerül bele
    int left_ = 0;
    bool ready_ = false;                    // az órák jelölése már megvan (a kezelőé), újraszámoláskor marad
    QString result_;
    // a hangtár keresőindexe
    QHash<int, Item> items_;
    QHash<QString, QVector<int>> pathIx_, nameIx_, titleIx_;
};
