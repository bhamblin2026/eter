// „Intró-felismerés ellenőrzése”: a kézzel megjelölt intrókhoz méri az automatikus felismerést (új és régi módszer).
// Semmit nem módosít; az eredmény szövegfájlba menthető (zene nélkül, címek csak külön kérésre).
#pragma once
#include <QDialog>

#include <atomic>
#include <thread>
#include <vector>

class Database;
class LibraryAnalyzer;
class QCheckBox;
class QComboBox;
class QLabel;
class QProgressBar;
class QPushButton;
class QTableWidget;

class IntroCheckDialog : public QDialog {
    Q_OBJECT
public:
    IntroCheckDialog(Database *db, LibraryAnalyzer *analyzer, QWidget *parent = nullptr);
    ~IntroCheckDialog() override;

    struct Row {
        QString path, title;
        double bpm = 0;
        qint64 manualMs = 0, newMs = 0, oldMs = 0;
        int confidence = 0;
        bool opened = false;     // a fájl olvasható volt
        QString detail;
    };
    // Egy módszer összesítése a kézi jelölésekhez képest.
    struct Stats {
        int all = 0, none = 0, half = 0, one = 0, two = 0, early = 0, late = 0;   // early/late: 2 mp-nél nagyobb eltérés
        qint64 median = 0;
    };
    static Stats stats(const std::vector<Row> &rows, bool oldMethod, int minConfidence = 0);
    QString report(bool titles) const;

private:
    void start();
    void stop();
    void done(int index, const Row &r);
    void finish();
    void showStats();
    void save();

    Database *db_;
    LibraryAnalyzer *analyzer_;
    QComboBox *count_;
    QPushButton *start_, *save_;
    QCheckBox *titles_;
    QProgressBar *bar_;
    QLabel *status_;
    QTableWidget *table_, *list_;
    std::vector<Row> jobs_, rows_;
    std::thread thread_;
    std::atomic<bool> cancel_{false};
    int available_ = 0;
    bool running_ = false;
};
