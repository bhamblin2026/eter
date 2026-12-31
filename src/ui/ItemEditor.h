// Hangtárelem szerkesztője: az adatok (cím, előadó, album, év, kategória) és a jelölőpontok
// (kezdőpont, intro vége, outro kezdete) beállítása hullámformán, előhallgatással.
#pragma once
#include "audio/Engine.h"
#include "core/VolumeEnvelope.h"
#include "db/Database.h"

#include <QDialog>
#include <QVector>
#include <atomic>
#include <memory>
#include <thread>

class QComboBox;
class QCheckBox;
class QDoubleSpinBox;
class QLabel;
class QLineEdit;
class QPushButton;
class QSpinBox;
class QTimer;

class MarkerWave : public QWidget {
    Q_OBJECT
public:
    enum Marker { CueIn = 0, Intro = 1, Outro = 2, CueOut = 3, MixIn = 4, HookIn = 5, HookOut = 6, None = -1 };
    static constexpr int kMarkers = 7;
    explicit MarkerWave(QWidget *parent = nullptr);
    void setWave(const QVector<float> &peaks, qint64 durMs);
    void setDuration(qint64 durMs);
    void setSimple(bool on) { simple_ = on; update(); }   // csak a kezdőpont és a cue out látszik (Reklámszerkesztő)
    void setHooks(bool on) { hooks_ = on; update(); }     // a hook jelölői (csak zenénél)
    void setMarker(Marker m, qint64 ms);       // 0: nincs megadva (Intro, Outro)
    void setAutoOutro(qint64 ms);              // a program által talált mix pont, tájékoztatásul
    void setPlayhead(qint64 ms);               // −1: nem látszik
    qint64 marker(Marker m) const { return ms_[m]; }
    QPointF markerPos(Marker m) const;         // fejlesztői ellenőrzéshez
    double xOf(qint64 ms) const;
    // Hangerőgörbe: szerkesztő módban a hullámformára kattintva pont kerül a görbére, húzással állítható,
    // jobb gombbal vagy dupla kattintással törölhető. A jelölők ilyenkor nem mozdulnak.
    void setEnvelope(const env::Envelope &e) { env_ = e; update(); }
    const env::Envelope &envelope() const { return env_; }
    void setEnvelopeMode(bool on);
    bool envelopeMode() const { return envMode_; }
    QPointF envPointPos(int i) const;          // fejlesztői ellenőrzéshez
    // Nagyítás: görgővel a mutató körül, Shift + görgővel (vagy vízszintes görgetéssel) oldalra; a gombok a
    // kijelölt jelölő körül nagyítanak.
    void zoomBy(double factor, qint64 aroundMs);
    void resetZoom();
    void scrollTo(qint64 startMs);             // a látható rész kezdete
    class QScrollBar *makeScrollBar(QWidget *parent);   // a hullámforma alá; csak nagyításkor látszik
    bool zoomed() const { return viewSpan() < durMs_; }
    void showMs(qint64 ms);                    // ha nagyítva kívül esik, odagörget
    // A csend határai a hullámkép szerint (a küszöb dB-ben): az első és az utolsó hangos pont; −1: nincs ilyen.
    qint64 firstAbove(double db) const;
    qint64 lastAbove(double db) const;

signals:
    void viewChanged();                        // más rész látszik (nagyítás, görgetés, új hullámkép)
    void envelopeEdited();
    void markerMoved(int marker, qint64 ms);
    void seekRequested(qint64 ms);

protected:
    void paintEvent(QPaintEvent *) override;
    void mousePressEvent(QMouseEvent *) override;
    void mouseMoveEvent(QMouseEvent *) override;
    void mouseReleaseEvent(QMouseEvent *) override;
    void mouseDoubleClickEvent(QMouseEvent *) override;
    void wheelEvent(QWheelEvent *) override;

private:
    void viewMoved();
    qint64 viewStart() const { return std::clamp<qint64>(view0_, 0, std::max<qint64>(0, durMs_ - viewSpan())); }
    qint64 viewSpan() const { return span_ > 0 && span_ < durMs_ ? span_ : durMs_; }
    qint64 view0_ = 0, span_ = 0;              // a látható rész (span_ 0: az egész)
    qint64 dragFromMs_ = 0;                    // húzás: a jelölő helye és az egér helye a lenyomáskor
    double dragFromX_ = 0;
    double envY(double db) const;
    double dbAtY(double y) const;
    int envPointAt(const QPointF &pos) const;
    bool simple_ = false;
    bool hooks_ = false;
    bool shown(int m) const
    {
        if (m == HookIn || m == HookOut) return hooks_ && !simple_ && ms_[HookOut] > 0;
        return !simple_ || m == CueIn || m == CueOut;
    }
    env::Envelope env_;
    bool envMode_ = false;
    int envDrag_ = -1;
    QPointF envPress_;
    bool envMoved_ = false;
    qint64 msAt(double x) const;
    Marker hit(const QPointF &pos) const;
    QVector<float> peaks_;
    qint64 durMs_ = 0, autoOutro_ = 0, playhead_ = -1;
    qint64 ms_[kMarkers] = {};
    Marker drag_ = None;
};

class ItemEditorDialog : public QDialog {
    Q_OBJECT
public:
    ItemEditorDialog(Database *db, eter::Engine *engine, int itemId, QWidget *parent);
    ~ItemEditorDialog() override;

    int itemId() const { return item_.id; }
    void renumbered(int before, int now) { if (item_.id == before) item_.id = now; }   // távoli szerkesztő: a playout más azonosítót adott
    bool dirty() const { return dirty_; }
    void releasePreview();                     // más kezdett előhallgatást a közös csatornán
    void toggleFull();                         // teljes képernyő be / ki; megjegyzi
    QPushButton *full_ = nullptr;
    void suggestHook();                        // a hook helyének keresése a háttérben
    void trimSilence();                        // kezdőpont az első hangra (nem zenénél az outro a hallható végére)
    // Fejlesztői ellenőrzéshez
    MarkerWave *wave() { return wave_; }
    bool waveReady() const { return ready_; }
    void setMarkerSeconds(int marker, double seconds);
    void setTitleText(const QString &title);
    void playFrom(qint64 ms, qint64 untilMs = -1);
    bool previewing() const { return playing_; }
    bool save();
    void clearFields();                        // a mezők és a jelölők kiürítése (mentésig semmi nem változik)
    void addAnother(const QStringList &paths); // a fájlok felvétele ugyanebbe a kategóriába, és a szerkesztésük
    void setEnvelopeEditing(bool on);          // fejlesztői ellenőrzéshez is
    void analyzeNow();                         // az elem újramérése soron kívül
    void searchData();                         // adatok keresése (MusicBrainz, Discogs)
    void setCover(const QByteArray &jpeg);     // üres: nincs saját borító; a Mentés írja be

signals:
    void saved(int itemId);
    void nextRequested(const QVector<int> &itemIds);   // „Mentés és új elem…”: ezek szerkesztése jön sorban
    void previewStarting();
    void message(const QString &text);
    void analysisRunning(bool on);             // „Elemzés most”: közben a háttérelemzés szünetel

protected:
    void closeEvent(QCloseEvent *) override;
    void reject() override;
    void keyPressEvent(QKeyEvent *) override;     // Szóköz: előhallgatás; 1–3, nyilak, Enter, P, M: a jelölők
    bool eventFilter(QObject *obj, QEvent *ev) override;
    void fitWidth();                              // a görgethető rész vízszintesen mindig elfér
    void fitHeight(bool grow);                    // a fájl címkéinek nyitásakor nő az ablak (a képernyőig), csukásakor visszaáll
    class QScrollArea *scroll_ = nullptr;         // a gombsor fölötti rész; a Mentés sora mindig látszik
    int shutHeight_ = 0;                          // az ablak magassága a nyitás előtt
    int openHeight_ = 0;                          // amekkorára a nyitás állította

private:
    void seekTo(qint64 ms);                       // kattintás a hullámformán
    void togglePreview();
    qint64 cursorMs_ = -1;                        // a hullámformán kijelölt pont (ahonnan a lejátszás indul)
    int currentMarker_ = 0;                       // a billentyűvel léptetett jelölő
    class QLabel *markerName_[MarkerWave::kMarkers] = {};
    class QLabel *introLen_ = nullptr;       // az intró hossza a kezdőponttól
    void updateIntroLen();
    void setCurrentMarker(int m);
    class QCheckBox *clickPlays_ = nullptr;
    void stopPreview();
    void tick();
    void markDirty();
    void updateInfo();
    qint64 markerMs(int m) const;

    Database *db_;
    eter::Engine *engine_;
    Item item_;
    QLineEdit *title_, *artist_, *album_, *genre_;
    QSpinBox *year_;
    QSpinBox *number_ = nullptr, *version_ = nullptr;     // cart-szám és változat
    QLineEdit *comment_ = nullptr;
    QComboBox *ending_ = nullptr;
    QSpinBox *rest_ = nullptr;
    class QCheckBox *fromOn_ = nullptr, *untilOn_ = nullptr;
    class QDateEdit *from_ = nullptr, *until_ = nullptr;
    QPushButton *another_ = nullptr;
    QComboBox *category_, *energy_, *key_, *vocal_;
    class QToolButton *extraCats_ = nullptr;   // további kategóriák
    void updateExtraCatsText();
    class QCheckBox *noStretch_ = nullptr;     // időnyújtás tiltva
    class TransOutEdit *transOut_ = nullptr;   // kilépés a következő elemre (például a szám intrójára)
    QDoubleSpinBox *bpm_;
    QCheckBox *dayparts_[5];
    QPushButton *bpmEstimate_, *bpmTap_, *keyEstimate_;
    QVector<qint64> taps_;
    std::thread bpmThread_, keyThread_, hookThread_;
    bool hooks_ = false;                         // a hook jelölőinek sora látszik (zene)
    QPushButton *hookSuggest_ = nullptr;
    QLabel *hookLen_ = nullptr;                  // a hook hossza
    void updateHookLen();
    qint64 previewEnd_ = -1;                     // az előhallgatás itt áll meg (a hook vége); −1: végig
    MarkerWave *wave_;
    QDoubleSpinBox *spin_[MarkerWave::kMarkers] = {};
    QPushButton *play_, *save_, *saveClose_;
    QLabel *pos_, *info_, *status_;
    QTimer *timer_;
    qint64 durMs_ = 0;
    bool playing_ = false, dirty_ = false, ready_ = false, loading_ = true;
    class QPushButton *envBtn_ = nullptr, *envClear_ = nullptr;
    class QToolButton *coverBtn_ = nullptr;
    QByteArray cover_;                           // a borító az űrlapon
    bool coverChanged_ = false;
    std::unique_ptr<struct AnalyzeResult> analyzed_;      // az „Elemzés most” eredménye mentésig
    bool loudTaken_ = false;
    std::shared_ptr<std::atomic<bool>> cancel_;
    std::thread thread_;
};
