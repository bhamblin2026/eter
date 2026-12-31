#include "EqDialog.h"
#include "Theme.h"
#include "i18n.h"

#include <QCheckBox>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QPainter>
#include <QPainterPath>
#include <QSignalBlocker>
#include <QSlider>
#include <QVBoxLayout>

#include <functional>

namespace {

class EqCurve : public QWidget {
public:
    std::function<stream::EqConfig()> get;
    explicit EqCurve(QWidget *parent = nullptr) : QWidget(parent) { setMinimumSize(420, 150); }

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        const QRectF r = QRectF(rect()).adjusted(1, 1, -1, -1);
        p.setPen(Qt::NoPen);
        p.setBrush(theme::c("#181b20"));
        p.drawRoundedRect(r, 6, 6);
        auto x = [&](double hz) { return r.left() + r.width() * std::log(hz / 20.0) / std::log(1000.0); };   // 20 Hz … 20 kHz
        auto y = [&](double db) { return r.center().y() - db / 15.0 * r.height() / 2; };
        QFont f = font();
        f.setPixelSize(10);
        p.setFont(f);
        for (double db : {-12.0, -6.0, 0.0, 6.0, 12.0}) {
            p.setPen(QPen(theme::c(db == 0 ? "#3a4150" : "#262b34"), 1));
            p.drawLine(QPointF(r.left(), y(db)), QPointF(r.right(), y(db)));
        }
        for (const auto &[hz, text] : {std::pair<double, const char *>{100, "100 Hz"}, {1000, "1 kHz"}, {10000, "10 kHz"}}) {
            p.setPen(QPen(theme::c("#262b34"), 1));
            p.drawLine(QPointF(x(hz), r.top()), QPointF(x(hz), r.bottom()));
            p.setPen(theme::c("#6b7380"));
            p.drawText(QPointF(x(hz) + 4, r.bottom() - 4), QString::fromLatin1(text));
        }
        const stream::EqConfig cfg = get();
        QPainterPath path;
        for (int i = 0; i <= 200; ++i) {
            const double hz = 20.0 * std::pow(1000.0, i / 200.0);
            const QPointF pt(x(hz), y(stream::Equalizer::responseDb(cfg, hz)));
            if (i) path.lineTo(pt);
            else path.moveTo(pt);
        }
        p.setPen(QPen(cfg.on ? theme::amber : theme::c("#6b7380"), 2));
        p.setBrush(Qt::NoBrush);
        p.setClipRect(r);
        p.drawPath(path);
    }
};

struct Preset {
    const char *name;
    std::array<double, 5> gain;
};

} // namespace

static QVector<std::pair<QString, std::array<double, 5>>> presets()
{
    return {{TR("Egyenes"), {0, 0, 0, 0, 0}},          {TR("Meleg hang"), {3, 1, 0, -1, -1}},
            {TR("Beszéd kiemelése"), {-3, -1, 1, 3, 1}}, {TR("Világosabb"), {0, 0, 0, 2, 3}},
            {TR("Mélyebb"), {4, 2, 0, 0, 0}},           {TR("Kis hangszóró"), {-6, 1, 0, 2, 2}}};
}

EqDialog::EqDialog(const QString &output, const stream::EqConfig &cfg, QWidget *parent) : QDialog(parent)
{
    setWindowTitle(TR("Hangszínszabályzó – %1").arg(output));
    auto *root = new QVBoxLayout(this);
    auto *top = new QHBoxLayout;
    on_ = new QCheckBox(TR("Hangszínszabályzó bekapcsolva"));
    on_->setChecked(cfg.on);
    top->addWidget(on_);
    top->addStretch(1);
    preset_ = new QComboBox;
    preset_->setAccessibleName(TR("Kész beállítás"));
    for (const auto &pr : presets()) preset_->addItem(pr.first);
    preset_->addItem(TR("Egyéni"));
    top->addWidget(preset_);
    root->addLayout(top);
    auto *curve = new EqCurve;
    curve->get = [this] { return config(); };
    curve_ = curve;

    auto *bands = new QGridLayout;
    const QString names[] = {TR("Mély"), TR("Alsó közép"), TR("Közép"), TR("Jelenlét"), TR("Magas")};
    const QString freqs[] = {QStringLiteral("80 Hz"), QStringLiteral("300 Hz"), QStringLiteral("1 kHz"), TR("3,5 kHz"), QStringLiteral("10 kHz")};
    for (int i = 0; i < stream::EqConfig::kBands; ++i) {
        value_[i] = new QLabel;
        value_[i]->setAlignment(Qt::AlignHCenter);
        band_[i] = new QSlider(Qt::Vertical);
        band_[i]->setRange(-24, 24);              // fél dB-es lépés
        band_[i]->setPageStep(2);
        band_[i]->setTickPosition(QSlider::TicksBothSides);
        band_[i]->setTickInterval(12);
        band_[i]->setMinimumHeight(130);
        band_[i]->setValue(int(std::lround(cfg.gain[i] * 2)));
        band_[i]->setAccessibleName(QStringLiteral("%1 %2").arg(names[i], freqs[i]));
        auto *label = new QLabel(QStringLiteral("%1\n%2").arg(names[i], freqs[i]));
        label->setObjectName("small");
        label->setAlignment(Qt::AlignHCenter);
        bands->addWidget(value_[i], 0, i, Qt::AlignHCenter);
        bands->addWidget(band_[i], 1, i, Qt::AlignHCenter);
        bands->addWidget(label, 2, i, Qt::AlignHCenter);
    }
    root->addWidget(curve_);
    root->addLayout(bands);
    auto *note = new QLabel(TR("Csak ezt a kimenetet módosítja: a stream és a rögzítés az eredeti hangot kapja. Emelésnél limiter véd a torzulástól."));
    note->setObjectName("small");
    note->setWordWrap(true);
    root->addWidget(note);
    auto *bb = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    root->addWidget(bb);
    connect(bb, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(bb, &QDialogButtonBox::rejected, this, &QDialog::reject);

    connect(on_, &QCheckBox::toggled, this, [this] { update_(); });
    for (QSlider *s : band_)
        connect(s, &QSlider::valueChanged, this, [this] {
            if (setting_) return;
            if (!on_->isChecked()) {                     // a csúszka mozgatása be is kapcsolja
                const QSignalBlocker block(on_);
                on_->setChecked(true);
            }
            update_();
        });
    connect(preset_, &QComboBox::activated, this, [this](int index) {
        const auto list = presets();
        if (index < 0 || index >= list.size()) return;
        setting_ = true;
        for (int i = 0; i < stream::EqConfig::kBands; ++i) band_[i]->setValue(int(std::lround(list[index].second[i] * 2)));
        setting_ = false;
        const QSignalBlocker block(on_);
        on_->setChecked(true);
        update_();
    });
    update_();
}

stream::EqConfig EqDialog::config() const
{
    stream::EqConfig c;
    c.on = on_->isChecked();
    for (int i = 0; i < stream::EqConfig::kBands; ++i) c.gain[i] = band_[i]->value() / 2.0;
    return c;
}

void EqDialog::update_()
{
    const stream::EqConfig c = config();
    for (int i = 0; i < stream::EqConfig::kBands; ++i)
        value_[i]->setText(TR("%1 dB").arg(QStringLiteral("%1%2").arg(c.gain[i] > 0 ? QStringLiteral("+") : QString(), QString::number(c.gain[i], 'f', 1))));
    const auto list = presets();
    int match = list.size();                             // egyéni
    for (int i = 0; i < list.size() && match == list.size(); ++i)
        if (list[i].second == c.gain) match = i;
    preset_->setCurrentIndex(match);
    curve_->update();
    emit changed();
}
