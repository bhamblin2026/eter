// A négy hangbusz szintje a Keverő panel alján: név, hol szól, jelszint. Csak bekapcsolt buszoknál látszik.
#pragma once
#include <QWidget>

class BusMeters : public QWidget {
    Q_OBJECT
public:
    explicit BusMeters(QWidget *parent = nullptr);
    void setPlace(int bus, const QString &text);
    void feed(int bus, float peak);
    double levelDb(int bus) const { return level_[bus]; }
    QSize sizeHint() const override { return {240, 76}; }

protected:
    void paintEvent(QPaintEvent *) override;

private:
    QString place_[4];
    double level_[4] = {-100, -100, -100, -100};
};
