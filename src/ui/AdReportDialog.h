// Reklám riportok: (1) ütemezett riport – egy kampány mely napokra és órákra van betervezve egy időszakban (kiderül, ha egy
// megrendelő sosem kapott adást); (2) adásigazolás – a ténylegesen adásba ment spotok egy időszakra vagy a kampány
// idejére. Mindkettő összesítővel (kampányonként) és részletes listával, CSV-be menthető.
#pragma once
#include "db/Database.h"

#include <QDialog>

class QCheckBox;
class QComboBox;
class QDateEdit;
class QLabel;
class QTableWidget;

class AdReportDialog : public QDialog {
    Q_OBJECT
public:
    AdReportDialog(Database *db, const QDate &day, QWidget *parent = nullptr);
    // Fejlesztéshez: riport típusa (0 ütemezett, 1 adásigazolás), kampány (0 = mind), időszak.
    void setForTest(int type, int campaignIndex, bool ownPeriod, const QDate &from, const QDate &to);
    QString summaryForTest() const;
    int detailRowsForTest() const;
signals:
    void message(const QString &text);
private:
    void refresh();
    void saveDetails();
    void saveSummary();
    bool writeCsv(const QString &suggest, const QStringList &header, const QVector<QStringList> &rows);

    Database *db_;
    QVector<AdCampaign> camps_;
    QVector<AdGroup> groups_;
    QComboBox *type_ = nullptr, *camp_ = nullptr, *group_ = nullptr;
    QCheckBox *own_ = nullptr;
    QDateEdit *from_ = nullptr, *to_ = nullptr;
    QTableWidget *summary_ = nullptr, *details_ = nullptr;
    QLabel *info_ = nullptr, *note_ = nullptr;
    QDate rangeFrom_, rangeTo_;
    QStringList detailHeader_, summaryHeader_;
    QVector<QStringList> detailRows_, summaryRows_;
};
