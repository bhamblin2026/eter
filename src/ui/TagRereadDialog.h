// Címkék újraolvasása a hangfájlokból (ID3 és társai): a kijelölt elemek adatait frissíti. A fájlhoz nem nyúl.
#pragma once
#include "core/TagSync.h"

#include <QDialog>
#include <QHash>
#include <QVector>

#include <atomic>
#include <memory>
#include <mutex>

class Database;
class QCheckBox;
class QLabel;
class QProgressBar;
class QPushButton;
class QRadioButton;
class QTimer;
namespace eter { struct FileTags; }

class TagRereadDialog : public QDialog {
    Q_OBJECT
public:
    TagRereadDialog(Database *db, const QVector<int> &ids, QWidget *parent);
    ~TagRereadDialog() override;
    // Fejlesztői ellenőrzéshez: azonnali, ablak nélküli futtatás. Visszaadja: frissített elemek száma.
    static int runNow(Database *db, const QVector<int> &ids, const tagsync::Fields &fields, bool overwrite, QStringList *summary = nullptr);

private:
    struct Job;
    void start();
    void step();
    void finish();

    Database *db_;
    QVector<int> ids_;
    QVector<QCheckBox *> fieldBoxes_;
    QRadioButton *fillEmpty_ = nullptr, *overwrite_ = nullptr;
    QCheckBox *autoBox_ = nullptr;
    QLabel *status_ = nullptr;
    QProgressBar *progress_ = nullptr;
    QPushButton *go_ = nullptr, *close_ = nullptr;
    QTimer *timer_ = nullptr;
    std::shared_ptr<Job> job_;
    tagsync::Fields fields_;
    bool overwriteMode_ = false;
    int done_ = 0, updated_ = 0, unreadable_ = 0, unchanged_ = 0;
    QHash<QString, int> perField_;
};
