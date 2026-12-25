// Saját rajzolású kis elemek: hullámforma és szintmérő.
#pragma once
#include <QLabel>
#include <QLayout>
#include <QToolButton>
#include <QVector>
#include <QWidget>

// A hangtár és a cartwall panel tetején lévő három fül: Hangtár / Cartwall / Lejátszott elemek.
// A nézet száma a régi legördülőé: 0 hangtár, 1 lejátszott elemek, 2 cartwall (a fülek sorrendje: 0, 2, 1).
class ViewTabs : public QWidget {
    Q_OBJECT
public:
    explicit ViewTabs(QWidget *parent = nullptr);
    void setCurrent(int view);          // jelzi a megadott fület (jel nélkül)
    int current() const { return current_; }
signals:
    void activated(int view);           // a felhasználó kattintott egy fülre
private:
    class QToolButton *btn_[3] = {nullptr, nullptr, nullptr};   // nézet száma szerint
    int current_ = 0;
};

class WaveformWidget : public QWidget {
    Q_OBJECT
public:
    explicit WaveformWidget(QWidget *parent = nullptr);
    void setPeaks(const QVector<float> &peaks);
    void clear();
    void setProgress(double fraction);          // 0..1
    void setPlayedColor(const QColor &c) { played_ = c; update(); }
    void setWarn(int phase) { if (phase != warn_) { warn_ = phase; update(); } }   // vége-figyelmeztetés (theme::endWarnPhase)
    void setLoading(bool on) { loading_ = on; update(); }
    // Hullámforma helyett felirat (élő stream): a haladás sávként látszik alatta.
    void setMessage(const QString &text) { if (text != message_) { message_ = text; update(); } }
    void setMarker(double fraction);            // intro vége; negatív = nincs
    // A mix pont (ahol a következő elem indul) felirattal; negatív = nincs.
    void setMixMarker(double fraction, const QString &label, const QColor &color);
    QSize sizeHint() const override { return {300, 44}; }

signals:
    void seekRequested(double fraction);

protected:
    void paintEvent(QPaintEvent *) override;
    void mousePressEvent(QMouseEvent *) override;
    void mouseMoveEvent(QMouseEvent *) override;

private:
    QVector<float> peaks_;
    double progress_ = 0.0;
    bool loading_ = false;
    QString message_;
    double marker_ = -1.0;
    double mixMarker_ = -1.0;
    QString mixLabel_;
    QColor mixColor_;
    QColor played_;
    int warn_ = 0;
};

class MeterWidget : public QWidget {
    Q_OBJECT
public:
    explicit MeterWidget(int barHeight = 6, QWidget *parent = nullptr);
    // Lineáris csúcsértékek (0..1+); a visszaesést a widget maga kezeli.
    void feed(float left, float right);
    double levelDb() const;
    QSize sizeHint() const override { return {160, bar_ * 2 + 3}; }

protected:
    void paintEvent(QPaintEvent *) override;

private:
    int bar_;
    float l_ = 0.f, r_ = 0.f;
};

// Visszaszámláló a főablak alján: az adásban lévő elem utolsó másodperceiben.
// Csak kijelzés: az egeret átengedi, fókuszt nem kap, nem takar el kattintható elemet.
class CountdownOverlay : public QWidget {
    Q_OBJECT
public:
    explicit CountdownOverlay(QWidget *parent);
    // seconds ≤ 0: elrejtés. fraction: az aktuális másodpercből hátralévő rész (0..1), a lüktetéshez.
    void showCount(int seconds, double fraction, const QString &label);
    void place();                                 // a szülő aljára, középre

protected:
    void paintEvent(QPaintEvent *) override;
    bool eventFilter(QObject *o, QEvent *e) override;

private:
    int seconds_ = 0;
    double fraction_ = 0;
    QString label_;
};

class QTableView;
// Every column of the table can be dragged to a new width, and the widths are remembered (QSettings
// ui/columns/<key>). The columns that were set to stretch keep filling the free space: when the window or another
// column changes size, they share the difference. Call it after the table's own column setup.
void makeColumnsResizable(QTableView *view, const QString &key);
void reloadColumnWidths();            // a mentett oszlopszélességek újra (munkatér betöltése)

// Eszközgomb, amely keskeny helyen „…”-ra rövidíti a feliratát (nem vágja le a két szélén). A méretjavaslat a teljes
// felirat szerinti marad.
class ElideToolButton : public QToolButton {
public:
    using QToolButton::QToolButton;
    // A felirat két oldalán együtt levont hely (alap: 22, a téma gombjaihoz). Beállítva a javasolt szélesség is ehhez
    // igazodik, így a gomb a saját méretén nem rövidül „…”-ra.
    // hintText: a gomb szokásos felirata; amíg átmenetileg más (rövidebb) áll rajta, a szélessége nem változik.
    void setTextPad(int px, const QString &hintText) { pad_ = px; hintText_ = hintText; ownHint_ = true; updateGeometry(); }
    QSize sizeHint() const override;
    QSize minimumSizeHint() const override;

protected:
    void paintEvent(QPaintEvent *e) override;

private:
    int pad_ = 22;
    bool ownHint_ = false;
    QString hintText_;
};

// Sortörő elrendezés: ami nem fér el egy sorban, a következő sorba kerül (például a playlist eszközsora keskeny panelen).
class FlowLayout : public QLayout {
public:
    explicit FlowLayout(QWidget *parent = nullptr);
    ~FlowLayout() override;
    void addItem(QLayoutItem *item) override;
    int count() const override { return int(items_.size()); }
    QLayoutItem *itemAt(int i) const override { return items_.value(i); }
    QLayoutItem *takeAt(int i) override { return i >= 0 && i < items_.size() ? items_.takeAt(i) : nullptr; }
    Qt::Orientations expandingDirections() const override { return {}; }
    bool hasHeightForWidth() const override { return true; }
    int heightForWidth(int w) const override { return doLayout(QRect(0, 0, w, 0), true); }
    QSize sizeHint() const override;   // egy sorban (mint egy vízszintes sor); keskenyebben tördel
    QSize minimumSize() const override;
    void setGeometry(const QRect &r) override;

private:
    int doLayout(const QRect &r, bool testOnly) const;
    QList<QLayoutItem *> items_;
};

// Felirat, amely keskeny helyen „…”-ra rövidül (a teljes szöveg a buborékban).
class ElideLabel : public QLabel {
public:
    using QLabel::QLabel;
    QSize minimumSizeHint() const override { return QSize(20, QLabel::minimumSizeHint().height()); }

protected:
    void paintEvent(QPaintEvent *e) override;
};
