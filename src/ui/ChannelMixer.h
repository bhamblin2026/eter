#pragma once
// Mini mixer a főablak óra-paneljén: a három lejátszó, a voice track, a cartwall és a fő kimenet jelszintje
// (a fader után) és fadere, némítással. A faderek a mix és a hangerőgörbe fölött hatnak: az egész csatorna lesz
// hangosabb vagy halkabb. A beállítás (dB) újraindítás után is megmarad; a némítás nem (biztonsági okból).
#include <QColor>
#include <QString>
#include <QWidget>

#include <array>
#include <functional>

class ChannelMixer : public QWidget {
    Q_OBJECT
public:
    enum Strip { A = 0, B = 1, C = 2, Vt = 3, Cart = 4, Out = 5, Mic = 6, Line = 7, Count = 8 };      // Mic, Line: élő bemenetek (hangbuszok)
    static constexpr double kMinDb = -60.0, kMaxDb = 6.0;

    explicit ChannelMixer(QWidget *parent = nullptr);
    ~ChannelMixer() override { flushStore(); }

    void feed(int strip, float peakL, float peakR);   // a 30 ms-os időzítőből: a csatorna csúcsszintje (lineáris)
    double db(int strip) const { return strips_[strip].db; }   // a fader állása; kMinDb alatt: −∞
    bool muted(int strip) const { return strips_[strip].muted; }
    float gain(int strip) const;                      // lineáris erősítés (némítva 0)
    void setDb(int strip, double db);
    void setMuted(int strip, bool on);
    void setOnAir(int strip, bool on);
    void resetAll();
    // Hangbuszok: csatornánként négy gomb (PGM, AUD, AUX, CUE). A gomb csak jelez (busClicked), az állását setBus adja.
    void setBuses(bool on);
    void setBus(int strip, int bus, bool on);
    bool bus(int strip, int bus) const { return strips_[strip].bus[bus]; }
    void setStripHidden(int strip, bool hidden);       // két lejátszónál a C csatorna nem látszik
    static double posOf(double db);                   // 0..1 (alulról); kMinDb alatt 0
    static double dbOfPos(double p);                                  // minden csatorna 0 dB, némítás nélkül
    QString debugText() const;                        // fejlesztéshez

    // Némítás előtt megkérdezhető (pl. az adásban lévő lejátszónál); igaz: mehet.
    std::function<bool(int strip)> confirmMute;

    QSize sizeHint() const override { return compact_ ? QSize(120, 60) : buses_ ? QSize(380, 230) : QSize(240, 150); }
    QSize minimumSizeHint() const override { return compact_ ? QSize(90, 44) : buses_ ? QSize(230, 170) : QSize(180, 120); }
    // Tömör nézet (letisztult főablak): csak a jelszintek kis oszlopokban, a csatornák betűjelével; faderek nélkül.
    void setCompact(bool on);
    bool compact() const { return compact_; }

signals:
    void busClicked(int strip, int bus);
    void changed();                                   // fader vagy némítás változott

protected:
    void paintEvent(QPaintEvent *) override;
    void mousePressEvent(QMouseEvent *e) override;
    void mouseMoveEvent(QMouseEvent *e) override;
    void mouseReleaseEvent(QMouseEvent *e) override;
    void mouseDoubleClickEvent(QMouseEvent *e) override;
    void wheelEvent(QWheelEvent *e) override;
    void contextMenuEvent(QContextMenuEvent *e) override;
    bool event(QEvent *e) override;                   // súgó a csatorna nevével és értékével

private:
    struct S {
        double db = 0.0;
        bool muted = false, onAir = false, clip = false;
        double levelL = -100, levelR = -100;          // a kijelzett szint (lassan esik)
        double holdDb = -100;
        int holdTicks = 0;
        bool bus[4] = {true, false, false, false};
    };
    std::array<S, Count> strips_;
    std::array<bool, Count> hidden_{};
    bool compact_ = false, buses_ = false;
    double busHeight() const;                         // a buszgombok sávja (0: nincs)
    QRectF busRect(int i, int bus) const;
    void paintBuses(QPainter &p, int i);
    void paintCompact(QPainter &p);
    int shownCount() const;
    int slotOf(int strip) const;                      // a látható csatornák közti hely
    int drag_ = -1;
    double dragOffset_ = 0;

    int stripAt(const QPoint &p) const;
    QRectF stripRect(int i) const;
    QRectF meterRect(int i) const;                    // a jelszint és a fader sávja
    QRectF muteRect(int i) const;
    QRectF clipRect(int i) const;
    double yOf(const QRectF &m, double db) const;
    double dbAt(const QRectF &m, double y) const;
    static QString label(int i);
    static QColor color(int i);
    static QString name(int i);
    void store(int strip);
    void flushStore();
    void toggleMute(int strip);
    unsigned dirty_ = 0;
    class QTimer *saveTimer_ = nullptr;
};
