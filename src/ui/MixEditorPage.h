// Mix editor: két vagy három egymást követő elem átmeneteinek beállítása idővonalon, előhallgatással.
#pragma once
#include "core/SmartMixConfig.h"
#include "audio/SmartMix.h"
#include "core/VolumeEnvelope.h"
#include <functional>
#include "audio/Engine.h"
#include "db/Database.h"

#include <QHash>
#include <QPointer>
#include <QWidget>
#include <atomic>
#include <memory>
#include <thread>
#include <vector>

class QCheckBox;
class QComboBox;
class QDialog;
class QDoubleSpinBox;
class QLabel;
class QPushButton;
class QRadioButton;
class QScrollBar;
class QTableWidget;
class QTimer;

struct MixPair {
    int fromEntry = 0, toEntry = 0;
    Item from, to;
    QString startText;               // a bejövő elem becsült kezdése
    bool fromOnAir = false;          // a kimenő elem éppen adásban van
    bool toOnAir = false;
    ClockTrans fromTrans, toTrans;   // a sorok érvényes átmenete (óraséma, elem, kategória)
    bool fromNatural = false;        // természetes lejátszás: a fájl végéig szól, átfedés nélkül
    // Az átmenetre ráfektetett playlist-elem (a két sor között áll a playlistben); ovlEntry == 0: nincs
    int ovlEntry = 0;
    Item ovlItem;
    qint64 ovlOffsetMs = 0;
    double ovlDuckDb = 0;
};

struct MixParams {
    qint64 mixOutMs = 0;             // a kimenő elem ezen pontján indul a bejövő
    qint64 outEndMs = 0;             // a kimenő elem itt hallgat el (a saját idejében); 0 = mix pont + kiúsztatás
    qint64 fadeOutMs = 2500;         // a vég előtti kiúsztatás hossza
    QString curve = "scurve";
    qint64 cueInMs = 0;
    qint64 fadeInMs = 0;
    double startLevelDb = 0;
    qint64 introMs = 0;              // a bejövő elem introjának vége (a szám saját idejében); 0 = nincs
    int vtItemId = 0;                // voice track; 0 = nincs
    qint64 vtOffsetMs = 0;           // kezdése a mix ponthoz képest
    double vtDuckDb = -9;
    int ovlEntry = 0;                // ráfektetett playlist-elem; 0 = nincs
    int ovlItemId = 0;
    QString ovlTitle;
    qint64 ovlDurMs = 0;
    qint64 ovlOffsetMs = 0;          // kezdése a mix ponthoz képest
    double ovlDuckDb = 0;
};

inline eter::FadeCurve curveFromName(const QString &name)
{
    if (name == "linear") return eter::FadeCurve::Linear;
    if (name == "log") return eter::FadeCurve::Log;
    if (name == "scurve") return eter::FadeCurve::SCurve;
    return eter::FadeCurve::Quadratic;
}

// Idővonal 2 vagy 3 elemmel (1 vagy 2 átmenettel) és a voice track sávval.
// Az időtengely az első elem saját ideje; a többi elem az előző mix pontjánál kezdődik.
class MixTimeline : public QWidget {
    Q_OBJECT
public:
    enum Handle { None, MixPoint, FadeOutEnd, FadeInEnd, StartLevel, Block, Intro, VtBlock, TrimLeft, TrimRight, OvlBlock };
    struct Clip {
        QString title;
        QVector<float> peaks;
        qint64 durMs = 0;
    };

    explicit MixTimeline(QWidget *parent = nullptr);
    void setClips(const QVector<Clip> &clips);              // 2 vagy 3 elem
    void setClipWave(int k, const QVector<float> &peaks, qint64 durationMs);
    void setVtWave(int j, const QVector<float> &peaks, qint64 durationMs, const QString &title);
    void setOvlWave(int j, const QVector<float> &peaks, qint64 durationMs);
    bool hasOverlay() const;                                // van-e ráfektetett elem a látható átmeneteken
    bool overlayPending() const;                            // hármas nézetben a harmadik elem a második elé került
    void setParams(int j, const MixParams &p, bool recenter);
    const MixParams &params(int j) const { return tr_[j]; }
    int transitions() const { return tr_.size(); }
    int active() const { return active_; }
    void setActive(int j);
    void setWindowMs(qint64 ms);
    void zoomAt(qint64 ms, double x);   // nagyítás az x képpontnál lévő időpont körül
    qint64 windowMs() const { return window_; }
    void setPlayhead(qint64 ms);     // az idővonal idejében; −1 = nincs
    void recenter();
    // Vízszintes görgetés: a nézet bal széle és a görgethető tartomány az idővonal idejében.
    qint64 viewStart() const { return viewStart_; }
    void setViewStart(qint64 ms);
    qint64 contentStart() const;
    qint64 contentEnd() const;

    qint64 cue(int k) const;         // a k. elem kezdőpontja a saját idejében
    qint64 clipStart(int k) const;   // a k. elem kezdete az idővonalon
    qint64 clipEnd(int k) const;     // a k. elem hallható vége az idővonalon
    qint64 outEndTrack(int j) const; // a j. átmenet kimenő elemének vége a saját idejében
    QPointF handlePos(Handle h, int j) const;

    // Hangerőgörbe (az elem saját idejében). Szerkesztő módban a sávokon pontok tehetők le és húzhatók;
    // a görbe mindig látszik, ha nem egyenes.
    void setEnvelope(int k, const env::Envelope &e);
    const env::Envelope &envelope(int k) const { return env_[k]; }
    void setEnvelopeMode(bool on);
    bool envelopeMode() const { return envMode_; }

signals:
    void envelopeEdited(int k);
    void paramsEdited(int j);
    void overlayDropped();                                  // a harmadik elemet a második eleje elé húzták: ráfektetés
    void timeClicked(qint64 ms);                            // kattintás (húzás nélkül) az idővonalon: előhallgatás innen
    void activeChanged(int j);
    void viewChanged();

protected:
    void paintEvent(QPaintEvent *) override;
    void mousePressEvent(QMouseEvent *) override;
    void mouseMoveEvent(QMouseEvent *) override;
    void mouseReleaseEvent(QMouseEvent *) override;
    void mouseDoubleClickEvent(QMouseEvent *) override;
    void wheelEvent(QWheelEvent *) override;

private:
    struct Hit {
        Handle h = None;
        int j = 0;
    };
    double xOf(qint64 ms) const;
public:
    qint64 msAt(double x) const;
    double xAt(qint64 ms) const { return xOf(ms); }
    QRectF laneRect(int lane) const;                        // 0..n−1: elemek, n: voice track
    qint64 playhead() const { return playhead_; }
private:
    qint64 naturalEnd(int k) const;
    qint64 vtLen(int j) const { return std::max<qint64>(vt_[j].durMs, 500); }
    qint64 ovlLen(int j) const { return std::max<qint64>(ovl_[j].durMs > 0 ? ovl_[j].durMs : tr_[j].ovlDurMs, 500); }
    Hit hitTest(const QPointF &pos) const;
    void drawWave(QPainter &p, const QRectF &lane, const QVector<float> &peaks, qint64 durMs,
                  qint64 trackAtLeftMs, const QColor &color) const;

    QVector<Clip> clips_;
    QVector<env::Envelope> env_;
    bool envMode_ = false;
    int envClip_ = -1, envPoint_ = -1;            // a húzott görbepont
    qint64 itemMsAt(int k, double x) const { return cue(k) + (msAt(x) - clipStart(k)); }
    double envX(int k, qint64 itemMs) const { return xOf(clipStart(k) + (itemMs - cue(k))); }
    double envY(int k, double db) const;
    double dbAtY(int k, double y) const;
    bool envPointAt(const QPointF &pos, int *k, int *i) const;
    int laneAt(const QPointF &pos) const;
    QVector<MixParams> tr_;
    QVector<Clip> vt_;
    QVector<Clip> ovl_;
    int active_ = 0;
    qint64 viewStart_ = 0, window_ = 24000;
    qint64 playhead_ = -1;
    Hit drag_;
    double dragOffsetMs_ = 0;
    QPointF pressPos_;
    bool pressed_ = false, moved_ = false;          // lenyomva, és el is mozdult (húzás, nem kattintás)
};

// Mono, 16 bites WAV írása (a voice track felvételekhez).
bool writeMonoWav(const QString &path, const std::vector<float> &samples, int rate);

class MixEditorPage : public QWidget {
    Q_OBJECT
public:
    MixEditorPage(Database *db, eter::Engine *engine, QWidget *parent = nullptr);
    ~MixEditorPage() override;

    void setPairs(const QVector<MixPair> &pairs);
    void stopPreview();
    // Távoli szerkesztő: a voice track felvétele és fájlból betöltése itt nem érhető el (a playout gépén nem lenne meg).
    void setRemoteMode(bool on);
    // Távoli szerkesztő: igaz, ha az elem hangja itt van; különben elindítja a letöltését, és utána a fileArrived-et hívja.
    void setAudioProvider(std::function<bool(const Item &)> f) { audioProvider_ = std::move(f); }
    void fileArrived(int itemId);
    void renumbered() { waves_.clear(); }
    // Automatikus mix: a zenék közti mentett átmenetek most nem érvényesek (a nem zeneieké igen).
    void setAutoMixActive(bool on);
    void reloadSmartMix();          // az okos mix beállításai megváltoztak
    QString smartPlanText() const;  // az aktuális átmenet okos mix terve (üres, ha nem érvényes)
    // Távoli szerkesztő: a felvett vagy fájlból választott voice track feltöltése a playoutra. A done a playouton
    // létrejött elem azonosítójával hívandó (0: nem sikerült). allowed: a felhasználónak van-e joga hozzá.
    using VtUploader = std::function<void(const QString &localPath, const QString &title, std::function<void(int itemId)> done)>;
    void setVtUploader(VtUploader uploader, bool allowed);
    bool previewing() const { return phase_ != 0; }
    MixTimeline *timeline() { return timeline_; }

    // Egyszerűsített kezelés a playlistbe nyíló mini szerkesztőnek: egy pár (kimenő → bejövő sor) érvényes
    // beállításai, a mix pont mentése egyedi mixként, visszaállítás, előhallgatás, hullámforma.
    bool quickParams(int fromEntry, int toEntry, MixParams *out, int *kind = nullptr);
    void quickSetMix(int fromEntry, int toEntry, qint64 mixOutMs);
    void quickReset(int fromEntry, int toEntry);
    void quickPreviewToggle(int fromEntry, int toEntry);
    void quickPreviewFrom(int fromEntry, int toEntry, qint64 outMs);   // a kimenő elem idejében; ha már szól, onnan folytatja
    bool quickPreviewing(int fromEntry, int toEntry) const;
    // Az előhallgatás helye a kimenő (első) elem idejében, ms; −1: nem szól.
    qint64 previewOutMs() const;
    QVector<float> quickWave(const Item &item, qint64 *durMs);
    void selectEntries(int fromEntry, int toEntry);

signals:
    void waveLoaded(int itemId);
    // A ráfektetett elem beállítása (on = false: feloldás) – a főablak menti és frissíti a playlistet.
    void overlayEdited(int entryId, bool on, qint64 offsetMs, double duckDb);
    void mixSaved(const QVector<int> &itemIds);
    void previewStarting();
    void message(const QString &text);

private:
    struct Wave {
        QVector<float> peaks;
        qint64 durMs = 0, autoMixMs = 0;
        bool ready = false;
        eter::MixProfile profile;     // az okos mixhez
    };
public:
    void selectPair(int index);
    // Tesztekhez: az aktív átmenet bejövő sora, és egy módosítás (a mix pont eltolása) úgy, mintha a felületen történt volna.
    int activeToEntryForTest() const;
    void nudgeMixForTest(qint64 deltaMs);
    void setAutoSaveForTest(bool on);
private:
    void loadCurrent();
    class QLabel *autoBanner_ = nullptr;
    bool autoActive_ = false;
    eter::SmartMixSettings smart_;
    mutable MixSettingsCache mixCache_;   // a kimenő elem kategóriájának mix sablonja szerint
    const eter::SmartMixSettings &smartFor(const Item &from) const { return mixCache_.get(db_, from.categoryId).smart; }
    void updateAutoBanner();
    MixParams resolve(const MixPair &pair, int *kind) const;
    MixParams resolveBase(const MixPair &pair, int *kind) const;  // az átmenet-beállítások és a Mix in pont nélkül
    MixParams resolveMix(const MixPair &pair, int *kind) const;   // a ráfektetett elem nélkül
    void requestWave(const Item &item);
    std::function<bool(const Item &)> audioProvider_;
    void waveReady(int itemId);
    void showParams();
    void fieldsEdited();
    void hideEvent(QHideEvent *e) override;
    void save();
    void scheduleAutoSave();          // automatikus mentés: a módosítás után rövid várakozással
    void flushAutoSave();             // automatikus mentésnél a függő módosítás mentése most (átmenetváltás előtt)
    bool saveOne(int j, QVector<int> &changedItems);
    void resetToAuto();
    void togglePreview();
    void startPreview(bool forRecording, qint64 atMs = -1);   // atMs: az idővonal ideje, ahonnan szól
    void startPreviewAt(qint64 timelineMs);
    void previewTick();
    void applyVt(int j);
    void setVtItem(int itemId);
    void chooseVtFile();
    void chooseVtFromLibrary();
    void applyOvl(int j);
    void makeOverlayFromTriple();
    void dissolveOverlay();
    void setTriple(bool on);                               // a hármas nézet kapcsolója, újratöltés nélkül
    void showEntries(int fromEntry, int toEntry);
    void toggleRecord();
    void finishRecording();
    void refreshTable();
    int currentIndex() const;
    int shown() const { return timeline_->transitions(); }      // a szerkesztett átmenetek száma
    const MixPair &pairOf(int j) const { return pairs_[currentIndex() + j]; }
    bool anyDirty() const { return dirty_[0] || dirty_[1] || envDirty_[0] || envDirty_[1] || envDirty_[2]; }

    Database *db_;
    eter::Engine *engine_;
    QVector<MixPair> pairs_;
    int fromEntry_ = 0, toEntry_ = 0;      // a szerkesztett (első) pár
    int shownTo2_ = 0;                      // hármas nézetben a második átmenet bejövő sora
    bool dirty_[2] = {false, false};
    bool envDirty_[3] = {false, false, false};   // a k. elem hangerőgörbéje módosult
    QVector<Item> shownItems_;              // az idővonalon látható elemek (2 vagy 3)
    QPushButton *envBtn_ = nullptr;
    QLabel *envHint_ = nullptr;
    bool saveEnvelopes(QVector<int> &changedItems);
    int kind_[2] = {0, 0};                  // 0 automatikus, 1 a számok alapértelmezése, 2 egyedi
    bool loading_ = false;

    MixTimeline *timeline_;
    QScrollBar *hscroll_;
    void syncScrollBar();
    QLabel *title_, *state_, *mixClock_;
    QPushButton *previewBtn_, *triple_, *act_[2];
    QWidget *actRow_;
    QTableWidget *table_;
    QDoubleSpinBox *outEnd_;
    QDoubleSpinBox *mixOut_, *fadeOut_, *cueIn_, *fadeIn_, *startLevel_, *intro_, *vtOffset_, *vtDuck_;
    QLabel *vtName_, *outCaption_, *inCaption_;
    QPushButton *recordBtn_, *vtFile_, *vtLibrary_, *vtRemove_;
    QLabel *ovlName_ = nullptr;
    QDoubleSpinBox *ovlOffset_ = nullptr, *ovlDuck_ = nullptr;
    QPushButton *ovlRemove_ = nullptr;
    QWidget *ovlBox_ = nullptr;
    QCheckBox *loop_, *autoSave_;
    QTimer *autoSaveTimer_ = nullptr;
    QComboBox *curve_;
    QRadioButton *scopePair_, *scopeItems_;
    QPushButton *save_, *reset_;

    QHash<int, Wave> waves_;
    static constexpr int kMaxWaves = 400;   // e fölött a playlistben már nem szereplők hullámképe kikerül
    void pruneWaves();
    // Hullámforma-beolvasó szálak; a befejezetteket a következő indítás előtt összegyűjtjük, így a
    // folyamatos adás alatt nem halmozódnak fel.
    struct Worker {
        std::thread thread;
        std::shared_ptr<std::atomic<bool>> done;
    };
    std::vector<Worker> threads_;
    void reapThreads();
    std::shared_ptr<std::atomic<bool>> cancel_;
    double autoMixDb_ = -24.0;
    qint64 defaultFadeMs_ = 2500;

    // Előhallgatás
    QTimer *timer_;
    int phase_ = 0;                         // 0 áll, 1 szól
    qint64 previewNowMs_ = -1;              // az előhallgatás helye az idővonalon
    struct {
        int n = 2;                          // elemek száma
        MixParams tr[2];
        qint64 cue[3] = {0, 0, 0}, start[3] = {0, 0, 0};
        int started = 0;                    // a legutóbb elindított elem
        bool vtStarted[2] = {false, false};
        bool faded[3] = {false, false, false};  // az elem kiúsztatása már elindult
        qint64 dur[3] = {0, 0, 0};
        qint64 vtDur[2] = {0, 0};
        qint64 ovlDur[2] = {0, 0};
        bool ovlStarted[2] = {false, false};
        int vtPlaying = 0;
    } pv_;
    bool recordMode_ = false;
    bool remoteMode_ = false;
    VtUploader vtUploader_;
    int recordFor_ = 0;                     // melyik átmenethez készül a felvétel
    qint64 previewStartMs_ = 0;             // az idővonalon, ahonnan az előhallgatás indult
    QPointer<QDialog> vtDialog_;
};
