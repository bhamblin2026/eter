// Egy kimenet hangszínszabályzója: be/ki, kész beállítások, görbe és öt sáv. A változás azonnal hallható
// (changed jel); a Mégse a hívónál állítja vissza a korábbit.
#pragma once
#include "stream/Equalizer.h"

#include <QDialog>

class QCheckBox;
class QComboBox;
class QLabel;
class QSlider;

class EqDialog : public QDialog {
    Q_OBJECT
public:
    EqDialog(const QString &output, const stream::EqConfig &cfg, QWidget *parent = nullptr);
    stream::EqConfig config() const;

signals:
    void changed();

private:
    void update_();
    QCheckBox *on_;
    QComboBox *preset_;
    QWidget *curve_;
    QSlider *band_[stream::EqConfig::kBands];
    QLabel *value_[stream::EqConfig::kBands];
    bool setting_ = false;
};
