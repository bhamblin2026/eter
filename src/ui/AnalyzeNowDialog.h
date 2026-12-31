// Elemzés most (elemszerkesztő): egy elem hangerejének, jelölőinek, tempójának és hangnemének újramérése soron kívül. Amíg fut, a
// háttérelemzés szünetel. A kipipált eredmények az űrlapra kerülnek, a szerkesztő Mentés gombja írja be őket.
#pragma once
#include "audio/Analysis.h"
#include "audio/Loudness.h"
#include "db/Database.h"

#include <QDialog>
#include <atomic>
#include <memory>
#include <thread>

class QCheckBox;
class QLabel;
class QProgressBar;
class QPushButton;

struct AnalyzeResult {
    enum Row { Loud, CueIn, Intro, CueOut, Bpm, Key, Rows };
    bool done[Rows] = {};              // megvan a mérés (az értéke lehet „nincs”)
    bool take[Rows] = {};              // kipipálva
    eter::Loudness loud;
    qint64 cueInMs = 0, cueOutMs = 0;
    eter::IntroEstimate intro;
    double bpm = 0;
    int key = 0;
};

class AnalyzeNowDialog : public QDialog {
    Q_OBJECT
public:
    // now: az űrlap mostani értékei (jelölők, tempó, hangnem, hangerő)
    AnalyzeNowDialog(Database *db, const Item &now, QWidget *parent);
    ~AnalyzeNowDialog() override;
    const AnalyzeResult &result() const { return r_; }
    bool finished() const { return finished_; }

private:
    void showRow(int row);
    void updateState();
    QString nowText(int row) const;
    Database *db_;
    Item now_;
    AnalyzeResult r_;
    bool finished_ = false;
    QCheckBox *box_[AnalyzeResult::Rows];
    QLabel *new_[AnalyzeResult::Rows];
    QLabel *status_;
    QProgressBar *bar_;
    QPushButton *take_, *all_;
    std::shared_ptr<std::atomic<bool>> cancel_;
    std::thread thread_;
};
