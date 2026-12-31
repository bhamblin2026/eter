#include "ui/AirProgress.h"

#include "i18n.h"
#include "ui/Theme.h"

#include <QEvent>
#include <QHelpEvent>
#include <QPainter>
#include <QToolTip>

#include <algorithm>

bool AirProgress::Line::operator==(const Line &o) const
{
    if (title != o.title || left != o.left || ad != o.ad || segments.size() != o.segments.size()) return false;
    for (int i = 0; i < segments.size(); ++i)
        if (segments[i].weight != o.segments[i].weight || std::abs(segments[i].filled - o.segments[i].filled) > 0.004) return false;
    return true;
}

AirProgress::AirProgress(QWidget *parent) : QWidget(parent)
{
    setObjectName("airProgress");
    QSizePolicy p(QSizePolicy::Expanding, QSizePolicy::Fixed);
    p.setHeightForWidth(false);
    setSizePolicy(p);
}

void AirProgress::setLines(const Line &item, const Line &block)
{
    if (item == item_ && block == block_) return;
    item_ = item;
    block_ = block;
    setAccessibleDescription(TR("Elem") + QStringLiteral(": ") + item_.title + QLatin1Char(' ') + item_.left + QStringLiteral(". ")
                             + TR("Blokk") + QStringLiteral(": ") + block_.title + QLatin1Char(' ') + block_.left);
    update();
}

// Keskeny panelen a folyamatjelző a felirat alá kerül.
int AirProgress::rowHeight() const
{
    const int line = fontMetrics().height();
    return wide() ? std::max(line + 4, 24) : line + 14;
}

QSize AirProgress::sizeHint() const { return {320, 2 * rowHeight() + 6}; }
QSize AirProgress::minimumSizeHint() const { return {160, 2 * rowHeight() + 6}; }

bool AirProgress::event(QEvent *e)
{
    if (e->type() == QEvent::ToolTip) {
        const auto *h = static_cast<QHelpEvent *>(e);
        const Line &l = h->pos().y() < rowHeight() + 3 ? item_ : block_;
        if (l.title.isEmpty()) QToolTip::hideText();
        else QToolTip::showText(h->globalPos(), l.title, this);
        return true;
    }
    if (e->type() == QEvent::Resize || e->type() == QEvent::FontChange) {
        const int want = 2 * rowHeight() + 6;
        if (height() != want) setFixedHeight(want);
    }
    return QWidget::event(e);
}

void AirProgress::paintEvent(QPaintEvent *)
{
    QPainter g(this);
    g.setRenderHint(QPainter::Antialiasing);
    const QFontMetrics fm = fontMetrics();
    QFont bold = font();
    bold.setBold(true);
    const int capW = std::max(fm.horizontalAdvance(TR("Elem")), fm.horizontalAdvance(TR("Blokk"))) + 10;
    const int leftW = QFontMetrics(bold).horizontalAdvance(QStringLiteral("−00:00")) + 8;

    auto row = [&](int y, const QString &caption, const Line &l) {
        const int h = rowHeight(), textH = wide() ? h : fm.height();
        g.setFont(font());
        g.setPen(theme::muted);
        g.drawText(QRect(0, y, capW, textH), Qt::AlignLeft | Qt::AlignVCenter, caption);
        const int titleW = wide() ? std::max(120, (width() - capW - leftW) * 2 / 5) : width() - capW - leftW;
        g.setPen(theme::text);
        g.drawText(QRect(capW, y, titleW, textH), Qt::AlignLeft | Qt::AlignVCenter,
                   fm.elidedText(l.title.isEmpty() ? QStringLiteral("—") : l.title, Qt::ElideRight, titleW));
        g.setFont(bold);
        g.drawText(QRect(width() - leftW, y, leftW, textH), Qt::AlignRight | Qt::AlignVCenter, l.left);

        const QRectF bar = wide() ? QRectF(capW + titleW + 10, y + (h - 8) / 2.0, width() - capW - titleW - leftW - 16, 8)
                                  : QRectF(0, y + textH + 3, width(), 7);
        g.setPen(Qt::NoPen);
        const QColor lit = l.ad ? theme::amber : theme::blue;
        QColor off = theme::muted;
        off.setAlpha(70);
        double total = 0;
        for (const Segment &s : l.segments) total += std::max(1.0, s.weight);
        if (l.segments.isEmpty()) {
            g.setBrush(off);
            g.drawRoundedRect(bar, 3, 3);
            return;
        }
        const int n = int(l.segments.size());
        const double gap = n > 1 && bar.width() > n * 5 ? 2 : 0, room = bar.width() - gap * (n - 1);
        double x = bar.x();
        for (const Segment &s : l.segments) {
            const double w = room * std::max(1.0, s.weight) / total;
            const QRectF r(x, bar.y(), w, bar.height());
            g.setBrush(off);
            g.drawRoundedRect(r, 2, 2);
            if (s.filled > 0) {
                g.setBrush(lit);
                g.drawRoundedRect(QRectF(r.x(), r.y(), w * std::min(1.0, s.filled), r.height()), 2, 2);
            }
            x += w + gap;
        }
    };
    row(0, TR("Elem"), item_);
    row(rowHeight() + 6, TR("Blokk"), block_);
}
