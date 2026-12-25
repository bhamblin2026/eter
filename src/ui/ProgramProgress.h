// A védett műsor haladása az elemei határaival.
#pragma once
#include <QVector>
#include <QWidget>

class ProgramProgress : public QWidget {
public:
    explicit ProgramProgress(QWidget *parent = nullptr);
    void set(const QVector<double> &marks, double done);

protected:
    void paintEvent(QPaintEvent *) override;

private:
    QVector<double> marks_;
    double done_ = 0;
};
