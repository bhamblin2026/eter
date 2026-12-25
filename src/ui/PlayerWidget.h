#pragma once
#include "audio/SmartMix.h"
#include "audio/Engine.h"

#include <QFrame>
#include <atomic>
#include <memory>
#include <thread>

class QComboBox;
class QLabel;
class QPushButton;
class WaveformWidget;
class MeterWidget;

class PlayerWidget : public QFrame {
    Q_OBJECT
public:
    PlayerWidget(eter::Engine *engine, eter::Engine::Channel channel, QWidget *parent = nullptr);
    ~PlayerWidget() override;

    bool loadFile(const QString &path, QString *err = nullptr);
    bool isStream() const { return src_->isStream(); }
    void setStreamLength(qint64 ms);      // élő stream: a tervezett hossz (ennyi ideig szól, mielőtt továbblép)
    void eject();
    bool isLoaded() const { return src_->loaded(); }
    bool isPlaying() const { return src_->playing(); }
    bool endPending() const { return src_->finishedPending(); }   // a hangszálon véget ért, a tick() még nem jelezte
    bool heldByUser = false;              // a kezelő állította meg (Szünet / Stop / Cue gomb): az őrszem nem indít helyette
    bool isFading() const { return src_->fading(); }
    QString path() const { return QString::fromStdString(src_->path()); }

    int rowId = -1;                       // a betöltött playlist-sor azonosítója
    double autoMixDb = -24.0;             // automatikus mix pont küszöbe
    double autoCueDb = -45.0;             // automatikus kezdőpont küszöbe (a szám eleji csend vége)

    qint64 position() const { return src_->position(); }
    qint64 duration() const { return src_->duration(); }
    qint64 playEnd() const { return src_->playEnd(); }       // a Cue Out, ennek híján a fájl vége
    void setEnd(qint64 frame) { src_->setEnd(frame); }
    // Időnyújtás: a pozíció a fájl idejében halad, `tempó`-szor gyorsabban; a kijelzett hátralévő idő a tényleges.
    double tempo() const { return src_->tempo(); }
    bool setTempo(double t) { return src_->setTempo(t); }
    // Az a pont, ahol a következő elemnek indulnia kell; −1, amíg a hullámforma nincs kész.
    qint64 mixOutFrame() const { return mixOut_; }
    // „finished" = végigment, „mixed" = kiúsztatva ért véget
    bool atCue() const { return src_->position() == cue_; }
    QString finishReason() const { return fadeRequested_ ? QStringLiteral("mixed") : QStringLiteral("finished"); }

    void play();
    void pause();
    void stop();
    void fadeOut(int ms = 2500, eter::FadeCurve curve = eter::FadeCurve::Quadratic);
    // A kezdőpont beállítása (ha a lejátszó áll, oda is ugrik); a Stop és a CUE ide tér vissza.
    void cueTo(qint64 frame);
    qint64 cueFrame() const { return cue_; }
    // Az intro vége (az ének kezdete): a hullámformán jelölő, lejátszás közben visszaszámláló.
    void setIntro(qint64 frame) { intro_ = frame; }
    // Indítás beúsztatással (a Mix editorban beállított átmenethez).
    void playMixed(int fadeInMs, double startLevelDb);

    // A főablak időzítője hívja ~30 ms-onként.
    void tick(float *peakL = nullptr, float *peakR = nullptr);
    void setDevices(const QStringList &names, const QString &current);
    int index() const { return index_; }   // 0 = A, 1 = B, 2 = C
    QString letter() const { return QString(QChar('A' + index_)); }
    void setOutputName(const QString &name);
    void refreshArtistInfo() { updateArtistInfo(); }
    // A hangtárban megadott cím és előadó (a fájl saját címkéi helyett).
    void setTrial(bool on) { trial_ = on; }          // nem az adásba szól (hangbuszok): „PRÓBA” az „ADÁSBAN” helyett
    void setMeta(const QString &title, const QString &artist);
    void setVtChip(const QString &text);
    void setEndWarning(int phase);         // a vége-figyelmeztetés fázisa (theme::endWarnPhase): 0, 1 vagy 2
    // KIÚSZIK (vagy SZÓL, ha a következő alatt teljes hangerővel szól tovább) felirat
    void setLeaving(bool on, bool sounding = false)
    {
        if (on != leaving_ || sounding != sounding_) { leaving_ = on; sounding_ = sounding; refreshState(); }
    }   // üres: nincs voice track
    // A mix pont jelölése a hullámformán (frame; −1: nincs).
    void setMixPoint(qint64 frame, const QString &label, const QColor &color);
    // Az első hallható pont (a szám eleji csend vége); −1, amíg a hullámforma nincs kész.
    qint64 leadInFrame() const { return leadIn_; }
    const eter::MixProfile &mixProfile() const { return profile_; }   // az okos mixhez (a hullámforma beolvasása után)

signals:
    void outputChosen(const QString &deviceName);
    void stateChanged();
    void finished();                      // végére ért vagy kiúszott
    void ejecting();                      // a Kiadás gomb: a sor kihagyódik, még mielőtt a lejátszó kiürül
    void ejected();                       // a felhasználó kiadta
    void filesDropped(const QStringList &paths);
    void itemsDropped(const QVector<int> &itemIds);
    void scanned(qint64 totalFrames);     // elkészült a hullámforma, ismert a pontos hossz

protected:
    void dragEnterEvent(QDragEnterEvent *) override;
    void dropEvent(QDropEvent *) override;
    void resizeEvent(QResizeEvent *) override;
    void changeEvent(QEvent *) override;   // stílusváltás: a lejátszó saját színe újra

private:
    void refreshState();
    void setIntroText(const QString &text, bool live);
    // A borító és a szövegek mérete a panel szabad helyéhez igazodik (nagyobb panelen nagyobbak).
    void fitToSize();
    QPixmap photo_;                       // a borító / előadói kép négyzetesre vágva, eredeti méretben
    int endWarn_ = 0;
    int photoSide_ = 0, textStep_ = -1;
    void cancelScan();
    void startScan(const QString &path);

    eter::Engine *engine_;
    eter::Engine::Channel ch_;
    eter::Source *src_;

    QLabel *pill_, *title_, *artist_, *remainCaption_, *remain_, *elapsed_;
    // Előadói adatok (TheAudioDB, Beállítások → Előadói adatok): fotó, tények, életrajz.
    QLabel *artistPhoto_ = nullptr, *artistFacts_ = nullptr;
    class QToolButton *bioBtn_ = nullptr;
    QString artistKey_;
    void updateArtistInfo();
    void showBio();
    QComboBox *output_;
    WaveformWidget *wave_ = nullptr;
    MeterWidget *meter_;
    QPushButton *playBtn_ = nullptr, *pauseBtn_ = nullptr, *stopBtn_ = nullptr, *cueBtn_ = nullptr, *fadeBtn_ = nullptr, *ejectBtn_ = nullptr;

    std::thread scanThread_;
    std::shared_ptr<std::atomic<bool>> scanCancel_;
    int scanGeneration_ = 0;
    qint64 mixOut_ = -1;
    qint64 leadIn_ = -1;
    eter::MixProfile profile_;
    int index_ = 0;
    void applyPlayerSheet();
    void refreshIcons();
    bool leaving_ = false, sounding_ = false;
    QLabel *caption_ = nullptr, *vtChip_ = nullptr, *stretchChip_ = nullptr;
    QString outputName_;
    bool trial_ = false;
    bool fadeRequested_ = false;
    qint64 cue_ = 0;
    qint64 intro_ = 0;
    QLabel *introLabel_ = nullptr;
    QString lastState_;
};
