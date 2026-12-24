#include "core/StationTime.h"
#include "StudioClock.h"
#include "Theme.h"
#include "i18n.h"
#include <QEvent>
#include <QPainter>
#include <QPolygonF>
#include <algorithm>
#include <cmath>

namespace {
// a b c d e f g szegmensek számjegyenként
const char *kSegs[10] = {"abcdef", "bc", "abdeg", "abcdg", "bcfg", "acdfg", "acdefg", "abc", "abcdefg", "abcdfg"};
}

StudioClock::StudioClock(QWidget *parent) : QWidget(parent)
{
    setObjectName("studioClock");
    setMinimumSize(minimumSizeHint());
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
    setAccessibleName(TR("Stúdióóra"));
}

void StudioClock::setTime(const QTime &t)
{
    if (t.second() == time_.second() && t.minute() == time_.minute() && t.hour() == time_.hour()) return;
    time_ = t;
    update();
}

void StudioClock::setStyle(const Style &s)
{
    style_ = s;
    update();
}

void StudioClock::changeEvent(QEvent *e)
{
    QWidget::changeEvent(e);
    if (e->type() == QEvent::StyleChange || e->type() == QEvent::PaletteChange) update();
}

double StudioClock::numberWidth(const QString &text, double w, double t, double gap)
{
    double tot = 0;
    for (const QChar ch : text) tot += ch == QLatin1Char(':') ? (2 * t * 0.55 + 4 + gap) : (w + t + gap);
    return std::max(0.0, tot - gap);
}

void StudioClock::drawNumber(QPainter &p, const QString &text, double x, double y, double w, double h, double t, double gap,
                             const QColor &on, const QColor &off) const
{
    const double g = std::max(0.8, t * 0.12), m = h / 2;
    auto hz = [&](double yy, double x0, double x1) {
        return QPolygonF({{x0, yy}, {x0 + t / 2, yy - t / 2}, {x1 - t / 2, yy - t / 2}, {x1, yy}, {x1 - t / 2, yy + t / 2}, {x0 + t / 2, yy + t / 2}});
    };
    auto vt = [&](double xx, double y0, double y1) {
        return QPolygonF({{xx, y0}, {xx + t / 2, y0 + t / 2}, {xx + t / 2, y1 - t / 2}, {xx, y1}, {xx - t / 2, y1 - t / 2}, {xx - t / 2, y0 + t / 2}});
    };
    p.setPen(Qt::NoPen);
    double cx = x;
    for (const QChar ch : text) {
        if (ch == QLatin1Char(':')) {
            const double r = t * 0.55;
            p.setBrush(on);
            p.drawEllipse(QPointF(cx + r + 2, y + h * 0.3), r, r);
            p.drawEllipse(QPointF(cx + r + 2, y + h * 0.7), r, r);
            cx += 2 * r + 4 + gap;
            continue;
        }
        const int d = ch.digitValue();
        if (d < 0 || d > 9) continue;
        const QString lit = QLatin1String(kSegs[d]);
        struct Seg { char id; QPolygonF poly; };
        const Seg segs[7] = {{'a', hz(0, t / 2 + g, w - t / 2 - g)},   {'b', vt(w, t / 2 + g, m - t / 2 - g)},
                             {'c', vt(w, m + t / 2 + g, h - t / 2 - g)}, {'d', hz(h, t / 2 + g, w - t / 2 - g)},
                             {'e', vt(0, m + t / 2 + g, h - t / 2 - g)}, {'f', vt(0, t / 2 + g, m - t / 2 - g)},
                             {'g', hz(m, t / 2 + g, w - t / 2 - g)}};
        for (const Seg &s : segs) {
            const bool isOn = lit.contains(QLatin1Char(s.id));
            if (!isOn && !off.isValid()) continue;
            p.setBrush(isOn ? on : off);
            p.drawPolygon(s.poly.translated(cx, y));
        }
        cx += w + t + gap;
    }
}

void StudioClock::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing, true);
    const double size = std::min(width(), height());
    if (size < 40) return;
    const double cx = width() / 2.0, cy = height() / 2.0;
    const double R = size / 2 - std::max(6.0, size * 0.055);

    const QColor lit = style_.lit.isValid() ? style_.lit : theme::c("#f5a524");
    const QColor five = style_.five.isValid() ? style_.five : theme::c("#3fd0b5");
    const QColor off = style_.off.isValid() ? style_.off : theme::c("#30353e");
    const QColor digits = style_.digits.isValid() ? style_.digits : theme::c("#e8eaed");
    QColor ghost = theme::c("#23272e");
    QColor face = theme::c("#16191e");
    // A világos sémán a számlap a panelszínnel egyezik, a keret a séma szegélye.
    p.setPen(QPen(theme::c("#30353e"), 2));
    p.setBrush(face);
    p.drawEllipse(QPointF(cx, cy), R + size * 0.05, R + size * 0.05);

    const QTime now = time_.isValid() ? time_ : eter::wallNow().time();
    const int litCount = style_.ringIsMinutes ? 60 - now.minute() : now.second() + 1;
    p.setPen(Qt::NoPen);
    for (int i = 0; i < 60; ++i) {
        const double a = (i * 6 - 90) * M_PI / 180.0;
        const bool isFive = i % 5 == 0;
        const bool isLit = i < litCount;
        QColor c = isLit ? lit : off;
        if (isFive) {
            c = five;
            if (!isLit) c.setAlphaF(0.45);
        }
        p.setBrush(c);
        const double r = size * (isFive ? 0.014 : 0.009);
        p.drawEllipse(QPointF(cx + R * std::cos(a), cy + R * std::sin(a)), r, r);
    }

    const bool withSec = style_.showSeconds;
    const double dw = size * 0.115, dh = size * 0.2, t = size * 0.028, gap = size * 0.012;
    const QString text = now.toString(QStringLiteral("HH:mm"));
    const double tw = numberWidth(text, dw, t, gap);
    const double ty = cy - dh / 2 - (withSec ? size * 0.04 : 0);
    drawNumber(p, text, cx - tw / 2, ty, dw, dh, t, gap, digits, style_.ghost ? ghost : QColor());
    if (withSec) {
        const double sw = size * 0.05, sh = size * 0.09, st = size * 0.013, sg = size * 0.008;
        const QString sec = QStringLiteral("%1").arg(now.second(), 2, 10, QLatin1Char('0'));
        const double w2 = numberWidth(sec, sw, st, sg);
        drawNumber(p, sec, cx - w2 / 2, cy + dh / 2 + size * 0.03, sw, sh, st, sg, lit, style_.ghost ? ghost : QColor());
    }
}
