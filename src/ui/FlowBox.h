// Tördelő sor (FlowLayout), amely alacsony ablakban is megtartja minden sorának a magasságát: a szomszédos, összenyomható
// rész (például az idővonal) adja át a helyet, a mezők nem csúsznak ki.
#pragma once
#include "Widgets.h"

#include <QWidget>

class FlowBox : public QWidget {
public:
    explicit FlowBox(QWidget *parent = nullptr) : QWidget(parent), flow(new FlowLayout(this)) { flow->setContentsMargins(0, 0, 0, 0); }
    FlowLayout *flow;

protected:
    void resizeEvent(QResizeEvent *e) override
    {
        QWidget::resizeEvent(e);
        const int h = flow->heightForWidth(width());
        if (h != minimumHeight()) setMinimumHeight(h);
    }
};
