// A távoli mikrofonok a stúdióban: a kérés sávja a főablak tetején, és a dokkolható „Távoli mikrofon” panel.
#pragma once
#include <QFrame>
#include <QHash>
#include <QWidget>
#include <functional>

class QLabel;
class QPushButton;
class QSlider;
class QVBoxLayout;
class RemoteMic;

// Egyszerű vízszintes szintjelző (−50 … 0 dB).
class MicLevel : public QWidget {
public:
    explicit MicLevel(QWidget *parent = nullptr);
    void setPeak(float peak);
protected:
    void paintEvent(QPaintEvent *) override;
private:
    float level_ = 0;
};

// A kérés sávja: amíg valaki nem dönt, látszik. A műsorvezetői nézetben (full) az engedélyezett és az adásban lévő mikrofon
// is itt kezelhető, mert ott a panel nem látszik.
class RemoteMicBar : public QFrame {
    Q_OBJECT
public:
    RemoteMicBar(RemoteMic *rm, bool full, QWidget *parent = nullptr);
    bool wanted() const { return key_ != 0; }
    // A főablakban: ha a panel épp nem látszik, az engedélyezett és az adásban lévő mikrofon is itt kezelhető.
    std::function<bool()> panelHidden;
signals:
    void wantedChanged(bool on);
private:
    void refresh();
    void meters();
    RemoteMic *rm_;
    bool full_, all_ = false;
    int key_ = 0;
    QLabel *title_, *info_;
    MicLevel *level_;
    QPushButton *pfl_, *no_, *yes_;
};

class RemoteMicPanel : public QWidget {
    Q_OBJECT
public:
    explicit RemoteMicPanel(QWidget *parent = nullptr);
    void attach(RemoteMic *rm);
signals:
    void settingsRequested();
private:
    struct Row {
        QFrame *frame = nullptr;
        QLabel *name = nullptr, *state = nullptr, *info = nullptr, *gain = nullptr;
        MicLevel *level = nullptr;
        QSlider *slider = nullptr;
        QPushButton *pfl = nullptr, *no = nullptr, *main = nullptr;
    };
    void refresh();
    void meters();
    Row makeRow(int key);
    RemoteMic *rm_ = nullptr;
    QVBoxLayout *list_;
    QLabel *empty_;
    QPushButton *settings_;
    QHash<int, Row> rows_;
};
