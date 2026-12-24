// Hangfelvétel a hangtárba (Produkció → Felvétel…): bármelyik hangbemenetről, sztereóban vagy monóban, WAV fájlba. A minták
// felvétel közben folyamatosan a lemezre kerülnek, így hosszú felvétel sem foglalja a memóriát. Adás közben is használható.
// Reklámszerkesztőből nyitva (cél elem) a felvétel annak az elemnek a hangja lesz.
#pragma once
#include <QDialog>
#include <QElapsedTimer>
#include <QFile>
#include <vector>

class Database;
class MeterWidget;
class QCheckBox;
class QComboBox;
class QLabel;
class QLineEdit;
class QPushButton;
class QTimer;
namespace eter { class Engine; }

class RecorderDialog : public QDialog {
    Q_OBJECT
public:
    RecorderDialog(Database *db, eter::Engine *engine, int targetItemId, int categoryId, QWidget *parent = nullptr);
    ~RecorderDialog() override;
    int targetItem() const { return target_; }
    bool recording() const { return recording_; }
    void releasePreview();                             // más kezdett előhallgatást
    static QString defaultFolder();
    // Tesztekhez
    void toggleForTest() { toggleRecord(); }
    void saveForTest() { save(); }
    void setTitleForTest(const QString &t);
    QString statusForTest() const;

    void renumbered(int before, int now) { if (target_ == before) target_ = now; }

signals:
    void saved(int itemId, bool normalize);            // új elem a hangtárban
    void recordedFor(int itemId, const QString &path, bool normalize);
    void previewStarting();

protected:
    void closeEvent(QCloseEvent *e) override;
    void reject() override;

private:
    void toggleRecord();
    void drain();
    void write(const std::vector<float> &x);
    void togglePlayback();
    void stopPlayback();
    void discard();
    void save();
    void tick();
    void updateUi();
    bool leave();                                      // mentetlen felvételnél rákérdez
    qint64 firstFrame() const;
    qint64 lastFrame() const;

    Database *db_;
    eter::Engine *engine_;
    int target_ = 0;
    QComboBox *source_, *channels_, *category_ = nullptr;
    QLineEdit *title_ = nullptr, *artist_ = nullptr, *folder_;
    QPushButton *record_, *play_, *again_, *discard_, *save_;
    QLabel *time_, *state_, *status_;
    MeterWidget *meter_;
    QCheckBox *trim_, *normalize_;
    QTimer *timer_;
    QFile raw_;
    int ch_ = 2;                                       // a mostani felvétel csatornái
    qint64 frames_ = 0, loudFirst_ = -1, loudLast_ = -1;
    float peak_ = 0;
    bool recording_ = false, playing_ = false, writeFailed_ = false;
    QElapsedTimer fake_;
    qint64 fakeFrames_ = 0;
};
