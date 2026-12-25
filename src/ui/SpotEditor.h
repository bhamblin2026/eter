// Reklámszerkesztő: egy reklám minden adata egy ablakban (szám és változat, ügyfél, kampány, bemondó, kimenő szöveg, közös
// reklám), a hangja (kezdőpont, cue out, hangerő), az ideje (kezdet és vége percre, napok) és a változatai. Nem modális, adás
// közben is használható. Ami a program más részét kéri (felvétel, hangcsere, másik szerkesztő), azt a főablak adja.
#pragma once
#include "db/Database.h"

#include <QDialog>
#include <atomic>
#include <functional>
#include <memory>
#include <thread>

class MarkerWave;
class QCheckBox;
class QComboBox;
class QDateEdit;
class QDoubleSpinBox;
class QLabel;
class QLineEdit;
class QPlainTextEdit;
class QPushButton;
class QSpinBox;
class QTableWidget;
class QTimeEdit;
class QTimer;
namespace eter { class Engine; }

namespace spots {
// Új változat: ugyanaz a szám (ha még nincs, kap egyet), a következő sorszám, a forrás adatai, és a kampányaiban a forrás után.
// path üres: hang nélkül (a felvétel később készül). Az új elem azonosítója; 0 = hiba.
int newVersion(Database *db, int srcId, const QString &path, QString *err = nullptr);
// Új reklám egy hangfájlból (vagy üres path: hang nélkül), az első reklám kategóriába.
int newSpot(Database *db, const QString &path, const QString &title, QString *err = nullptr);
int adCategory(Database *db);
QString timeText(int day, int minute);           // „2026.12.31. 22:00”
}

class SpotEditor : public QDialog {
    Q_OBJECT
public:
    struct Backend {
        std::function<bool(int id, const QString &path)> replaceAudio;
        std::function<void(int id)> record, miniEditor, externalEditor, mixEditor, measure;
        std::function<double(double lufs, double peak)> gainFor;
        std::function<QString()> targetText;     // „−16 LUFS”
        std::function<bool()> externalReady;
    };
    SpotEditor(Database *db, eter::Engine *engine, const Backend &b, int itemId, QWidget *parent = nullptr);
    ~SpotEditor() override;
    int itemId() const { return item_.id; }
    void renumbered(int before, int now) { if (item_.id == before) item_.id = now; }   // távoli szerkesztő: a playout más azonosítót adott
    bool dirty() const { return dirty_; }
    void reloadItem() { load(item_.id); }        // közben máshol módosították
    void openItem(int id);                       // másik elem ugyanebben az ablakban (mentetlen adatnál rákérdez)
    void audioChanged();                         // más hangot kapott, vagy a jelölőit máshol állították: újratöltés, az űrlap adatai maradnak
    void loudnessMeasured();
    void releasePreview();
    bool save();
    // Tesztekhez
    void fillForTest(const std::function<void(SpotEditor *)> &f) { f(this); }
    QString summaryForTest() const;

    QSpinBox *number_, *version_, *coopPct_;
    QLineEdit *title_, *talent_, *outCue_, *coopName_, *file_;
    QComboBox *client_, *campaign_;
    QPlainTextEdit *comment_;
    QCheckBox *coop_, *fromOn_, *untilOn_, *days_[7], *enabled_;
    QDateEdit *from_, *until_;
    QTimeEdit *fromT_, *untilT_;
    QDoubleSpinBox *gain_, *cueIn_, *cueOut_;

signals:
    void saved(int itemId);
    void nextRequested();                        // „Mentés és új…”
    void cartRequested(int cartNo);
    void newVersionRequested(int itemId, int how);   // 0 hangfájlból, 1 felvétellel, 2 hang nélkül
    void previewStarting();

protected:
    void closeEvent(QCloseEvent *) override;
    void reject() override;
    void keyPressEvent(QKeyEvent *) override;
    void resizeEvent(QResizeEvent *) override;   // keskeny ablakban a hasábok egymás alatt

private:
    void load(int id);
    void loadWave();
    void stopWaveThread();
    void loadVersions();
    void clearFields();
    void wizard();
    void markDirty();
    void setDirty(bool on);
    void updateInfo();
    void updateSoundButtons();
    void togglePreview(qint64 fromMs = -1);
    void stopPreview();
    bool leave();
    bool saveFirst();                            // más művelet előtt a mentetlen adatok mentése (rákérdezés nélkül)

    Database *db_;
    eter::Engine *engine_;
    Backend b_;
    Item item_;
    int campaignId_ = 0;                         // a betöltéskori kampány
    class QBoxLayout *cols_ = nullptr;
    MarkerWave *wave_;
    QLabel *head_, *sub_, *dirtyLabel_, *of_, *info_, *status_, *loud_, *pos_;
    QPushButton *play_, *wizard_, *mini_, *ext_, *mix_, *record_, *replace_, *norm_, *saveClose_, *saveNew_, *folder_;
    QTableWidget *versions_;
    QTimer *timer_;
    qint64 durMs_ = 0;
    bool loading_ = false, dirty_ = false, playing_ = false, gainManual_ = false, normWhenMeasured_ = false;
    std::shared_ptr<std::atomic<bool>> cancel_;
    std::thread thread_;
    int waveGen_ = 0;
};
