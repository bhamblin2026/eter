#include "ui/BusMeters.h"

#include "core/BusConfig.h"
#include "ui/ChannelMixer.h"
#include "ui/Theme.h"

#include <QPainter>
#include <cmath>

BusMeters::BusMeters(QWidget *parent) : QWidget(parent)
{
    setObjectName("busMeters");
    setFixedHeight(76);
}

void BusMeters::setPlace(int bus, const QString &text)
{
    place_[bus] = text;
    setToolTip(QStringLiteral("PGM: %1\nAUD: %2\nAUX: %3\nCUE: %4").arg(place_[0], place_[1], place_[2], place_[3]));
    update();
}

void BusMeters::feed(int bus, float peak)
{
    level_[bus] = std::max(peak > 1e-5f ? 20.0 * std::log10(double(peak)) : -100.0, level_[bus] - 0.75);
    update();
}

void BusMeters::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    QFont f = font();
    f.setPixelSize(11);
    const double h = height() / 4.0;
    const double placeW = width() > 300 ? width() * 0.34 : 0, dbW = 34;
    for (int b = 0; b < 4; ++b) {
        const QRectF r(0, b * h, width(), h);
        f.setBold(true);
        p.setFont(f);
        p.setPen(theme::text);
        p.drawText(r.adjusted(4, 0, 0, 0), Qt::AlignLeft | Qt::AlignVCenter, BusConfig::busName(b));
        f.setBold(false);
        p.setFont(f);
        p.setPen(theme::muted);
        if (placeW > 0) p.drawText(QRectF(38, r.top(), placeW, h), Qt::AlignLeft | Qt::AlignVCenter, p.fontMetrics().elidedText(place_[b], Qt::ElideRight, int(placeW) - 6));
        const QRectF bar(38 + placeW, r.center().y() - 3, width() - 38 - placeW - dbW - 6, 6);
        p.setPen(Qt::NoPen);
        p.setBrush(theme::c("#0b0c0f"));
        p.drawRoundedRect(bar, 2, 2);
        const double lv = level_[b], w = ChannelMixer::posOf(lv) * bar.width();
        if (w > 1) {
            p.setBrush(lv > -3 ? theme::meterColor(2) : lv > -12 ? theme::meterColor(1) : theme::meterColor(0));
            p.drawRoundedRect(QRectF(bar.left(), bar.top(), w, bar.height()), 2, 2);
        }
        p.setPen(theme::muted);
        p.drawText(QRectF(width() - dbW - 2, r.top(), dbW, h), Qt::AlignRight | Qt::AlignVCenter,
                   lv < -60 ? QStringLiteral("−∞") : QString::number(std::lround(lv)).replace(QLatin1Char('-'), QStringLiteral("−")));
    }
}
