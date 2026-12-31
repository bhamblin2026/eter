// Az „Elem” és a „Blokk” sora az órapanelen, a hívójel alatt: cím, folyamatjelző és visszaszámlálás.
#pragma once
#include <QVector>
#include <QWidget>

class AirProgress : public QWidget {
public:
    struct Segment {
        double weight = 1;       // a hossza (ms)
        double filled = 0;       // 0..1
    };
    struct Line {
        QString title;           // üres: nincs mit mutatni
        QString left;            // „−1:53”
        QVector<Segment> segments;
        bool ad = false;         // reklámblokk: borostyán
        bool operator==(const Line &o) const;
    };

    explicit AirProgress(QWidget *parent = nullptr);
    void setLines(const Line &item, const Line &block);
    const Line &itemLine() const { return item_; }
    const Line &blockLine() const { return block_; }

    QSize sizeHint() const override;
    QSize minimumSizeHint() const override;

protected:
    void paintEvent(QPaintEvent *) override;
    bool event(QEvent *e) override;

private:
    bool wide() const { return width() >= 460; }
    int rowHeight() const;
    Line item_, block_;
};
