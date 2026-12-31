#include "ui/PlaylistBar.h"

#include "core/StationTime.h"
#include "i18n.h"
#include "ui/Access.h"
#include "ui/Theme.h"

#include <QDate>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QIconEngine>
#include <QMenu>
#include <QPainter>
#include <QPainterPath>
#include <QPushButton>
#include <QResizeEvent>
#include <QStyle>

#include <algorithm>

namespace plbar {
namespace {

constexpr int kIconW = 24, kIconH = 20;

class ToolEngine : public QIconEngine {
public:
    ToolEngine(Tool tool, const char *color, const QColor &fixed, int player, int count)
        : tool_(tool), color_(color), fixed_(fixed), player_(player), count_(count) {}
    QIconEngine *clone() const override { return new ToolEngine(*this); }

    void paint(QPainter *p, const QRect &rect, QIcon::Mode mode, QIcon::State state) override
    {
        QColor c = fixed_.isValid() ? fixed_
                   : tool_ == Tool::ToPlayer ? theme::playerColor(player_)
                                             : theme::c(color_ ? color_ : "#e8eaed");
        // Bekapcsolt (kiemelt hátterű) nézetgomb; a saját színű gombok (auto igazítás) színe állapottól független.
        if (state == QIcon::On && !color_ && !fixed_.isValid() && tool_ != Tool::ToPlayer) c = theme::onColor(theme::amber);
        if (mode == QIcon::Disabled) c.setAlphaF(0.35);

        p->save();
        p->setRenderHint(QPainter::Antialiasing, true);
        const qreal s = std::min(rect.width() / qreal(kIconW), rect.height() / qreal(kIconH));
        p->translate(rect.x() + (rect.width() - kIconW * s) / 2, rect.y() + (rect.height() - kIconH * s) / 2);
        p->scale(s, s);

        const bool lettered = tool_ == Tool::ToPlayer || (tool_ == Tool::Inbox && count_ > 0);
        // Az ábrák 24×24-es rácson készültek: 20×20-ra kicsinyítve, a betűs gomboknál balra húzva.
        p->save();
        if (tool_ == Tool::ToPlayer) p->translate(-1, 2);
        else p->translate(lettered ? 0 : 2, 0);
        const qreal k = tool_ == Tool::ToPlayer ? 16.0 / 24 : lettered ? 16.0 / 24 : 20.0 / 24;
        if (tool_ == Tool::Inbox && lettered) p->translate(0, 2);
        p->scale(k, k);
        p->setPen(QPen(c, tool_ == Tool::ToPlayer ? 2.6 : 1.9, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        p->setBrush(Qt::NoBrush);
        draw(*p);
        p->restore();

        if (lettered) {
            QFont f(theme::baseFamily());
            f.setPixelSize(13);
            f.setBold(true);
            p->setFont(f);
            p->setPen(c);
            const QString t = tool_ == Tool::ToPlayer ? QString(QChar(u'A' + player_))
                              : count_ > 9 ? QStringLiteral("9+") : QString::number(count_);
            p->drawText(QRectF(14, 0, 11, kIconH), Qt::AlignCenter, t);
        }
        p->restore();
    }

    QPixmap pixmap(const QSize &size, QIcon::Mode mode, QIcon::State state) override
    {
        QPixmap pm(size);
        pm.fill(Qt::transparent);
        QPainter p(&pm);
        paint(&p, QRect(QPoint(0, 0), size), mode, state);
        return pm;
    }

private:
    void draw(QPainter &p) const
    {
        auto line = [&p](qreal x1, qreal y1, qreal x2, qreal y2) { p.drawLine(QPointF(x1, y1), QPointF(x2, y2)); };
        auto poly = [&p](std::initializer_list<QPointF> pts) { p.drawPolyline(QPolygonF(QVector<QPointF>(pts))); };
        switch (tool_) {
        case Tool::ViewNormal:
            p.drawRect(QRectF(4, 5, 16, 5));
            p.drawRect(QRectF(4, 14, 16, 5));
            break;
        case Tool::ViewCompact:
            for (int i = 0; i < 4; ++i) line(4, 6 + 4 * i, 20, 6 + 4 * i);
            break;
        case Tool::ViewCards:
            p.drawRect(QRectF(4, 4, 16, 7));
            p.drawRect(QRectF(4, 14, 16, 6));
            line(7, 7.5, 13, 7.5);
            break;
        case Tool::Refresh: {
            QPainterPath a;
            a.arcMoveTo(QRectF(4, 4, 16, 16), 20);
            a.arcTo(QRectF(4, 4, 16, 16), 20, 135);
            p.drawPath(a);
            poly({{4, 4}, {4, 9}, {9, 9}});
            QPainterPath b;
            b.arcMoveTo(QRectF(4, 4, 16, 16), 200);
            b.arcTo(QRectF(4, 4, 16, 16), 200, 135);
            p.drawPath(b);
            poly({{20, 20}, {20, 15}, {15, 15}});
            break;
        }
        case Tool::AutoOn:
        case Tool::AutoOff:
            p.drawEllipse(QPointF(12, 12), 8, 8);
            poly({{12, 8}, {12, 12}, {15, 14}});
            if (tool_ == Tool::AutoOff) line(4, 4, 20, 20);
            break;
        case Tool::Home:
            p.drawEllipse(QPointF(12, 12), 4.5, 4.5);
            line(12, 2, 12, 6);
            line(12, 18, 12, 22);
            line(2, 12, 6, 12);
            line(18, 12, 22, 12);
            break;
        case Tool::Mic:
            p.drawRoundedRect(QRectF(9, 3, 6, 11), 3, 3);
            {
                QPainterPath a;
                a.moveTo(5, 11);
                a.arcTo(QRectF(5, 4, 14, 14), 180, 180);
                p.drawPath(a);
            }
            line(12, 18, 12, 21);
            break;
        case Tool::Inbox:
            poly({{4, 13}, {7, 5}, {17, 5}, {20, 13}, {20, 19}, {4, 19}, {4, 13}});
            poly({{4, 13}, {9, 13}, {10, 15}, {14, 15}, {15, 13}, {20, 13}});
            break;
        case Tool::Insert:
            line(4, 6, 15, 6);
            line(4, 11, 15, 11);
            line(4, 16, 10, 16);
            line(18, 13, 18, 21);
            line(14, 17, 22, 17);
            break;
        case Tool::ToPlayer:
            line(3, 12, 17, 12);
            poly({{12, 7}, {17, 12}, {12, 17}});
            break;
        case Tool::Delete:
            line(4, 7, 20, 7);
            poly({{9, 7}, {9, 4}, {15, 4}, {15, 7}});
            poly({{6, 7}, {7, 20}, {17, 20}, {18, 7}});
            line(10, 11, 10, 16);
            line(14, 11, 14, 16);
            break;
        case Tool::Clear:
            line(4, 6, 20, 6);
            line(4, 11, 12, 11);
            line(4, 16, 12, 16);
            line(15, 12, 21, 18);
            line(21, 12, 15, 18);
            break;
        case Tool::More:
            for (int i = 0; i < 3; ++i) line(5 + 7 * i, 12, 5.3 + 7 * i, 12);
            break;
        case Tool::Emergency:
            poly({{12, 4}, {21, 20}, {3, 20}, {12, 4}});
            line(12, 10, 12, 14);
            line(12, 17, 12, 17.3);
            break;
        case Tool::Adjust:
            line(4, 7, 14, 7);
            line(18, 7, 20, 7);
            line(4, 17, 8, 17);
            line(12, 17, 20, 17);
            line(16, 5, 16, 9);
            line(10, 15, 10, 19);
            break;
        case Tool::Power: {
            line(12, 3, 12, 11);
            QPainterPath a;
            a.arcMoveTo(QRectF(4, 5, 16, 16), 125);
            a.arcTo(QRectF(4, 5, 16, 16), 125, 290);
            p.drawPath(a);
            break;
        }
        }
    }

    Tool tool_;
    const char *color_;
    QColor fixed_;
    int player_, count_;
};

int wallHour(int key) { return eter::slotHour(eter::keyDate(key), key % 100); }

void setProp(QWidget *w, const char *name, const QVariant &value)
{
    if (w->property(name) == value) return;
    w->setProperty(name, value);
    w->style()->unpolish(w);
    w->style()->polish(w);
}

}  // namespace

QIcon toolIcon(Tool tool, const char *color, int player, int count)
{
    return QIcon(new ToolEngine(tool, color, QColor(), player, count));
}

QIcon toolIcon(Tool tool, const QColor &color) { return QIcon(new ToolEngine(tool, nullptr, color, 0, 0)); }

void makeTool(QPushButton *b, const QIcon &icon, const QString &name, const QString &tip)
{
    b->setText(QString());
    b->setProperty("tool", true);
    b->setIcon(icon);
    b->setIconSize(QSize(kIconW, kIconH));
    b->setFocusPolicy(Qt::NoFocus);
    b->setAccessibleName(name);
    b->setToolTip(tip.isEmpty() ? name : name + QLatin1Char('\n') + tip);
}

HourBar::HourBar(QWidget *parent) : QWidget(parent)
{
    setObjectName(QStringLiteral("hourBar"));
    auto *h = new QHBoxLayout(this);
    h->setContentsMargins(10, 0, 10, 8);
    h->setSpacing(6);
    day_ = new QPushButton;
    day_->setObjectName(QStringLiteral("hourDay"));
    day_->setFocusPolicy(Qt::NoFocus);
    day_->setToolTip(TR("Nap váltása"));
    day_->setAccessibleName(TR("Nap váltása"));
    Access::free(day_);
    day_->hide();
    auto *menu = new QMenu(day_);
    day_->setMenu(menu);
    connect(menu, &QMenu::aboutToShow, this, [this, menu] {
        menu->clear();
        QDate last;
        const QDate shown = eter::keyDate(viewed_);
        for (int key : std::as_const(keys_)) {
            const QDate d = eter::keyDate(key);
            if (d == last) continue;
            last = d;
            QAction *a = menu->addAction(i18n::locale().toString(d, TR("yyyy. MMM d., dddd")), this, [this, key] { emit jumpRequested(key); });
            a->setCheckable(true);
            a->setChecked(d == shown);
        }
    });
    h->addWidget(day_, 0, Qt::AlignTop);
    grid_ = new QWidget;
    gl_ = new QGridLayout(grid_);
    gl_->setContentsMargins(0, 0, 0, 0);
    gl_->setSpacing(2);
    for (int i = 0; i < 24; ++i) {
        auto *b = new QPushButton(QString::number(i), grid_);
        b->setObjectName(QStringLiteral("hour%1").arg(i));
        b->setProperty("hourCell", true);
        b->setProperty("hour", QStringLiteral("empty"));
        b->setFocusPolicy(Qt::NoFocus);
        b->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
        b->setMinimumWidth(1);
        Access::free(b);
        connect(b, &QPushButton::clicked, this, [this, i] {
            if (target_[i]) emit jumpRequested(target_[i]);
        });
        hour_[i] = b;
    }
    h->addWidget(grid_, 1);
    arrange();
}

// Keskeny panelen két sor (0–11 és 12–23).
void HourBar::arrange()
{
    const int width = this->width() - 20 - (day_->isHidden() ? 0 : day_->sizeHint().width() + 6);
    const int columns = width >= 24 * 21 ? 24 : 12;
    if (columns == columns_) return;
    columns_ = columns;
    for (int i = 0; i < 24; ++i) gl_->removeWidget(hour_[i]);
    for (int i = 0; i < 24; ++i) gl_->addWidget(hour_[i], i / columns, i % columns);
    for (int i = 0; i < 24; ++i) gl_->setColumnStretch(i, i < columns ? 1 : 0);
}

void HourBar::resizeEvent(QResizeEvent *e)
{
    QWidget::resizeEvent(e);
    arrange();
}

void HourBar::setState(const QList<int> &keys, int viewed, int air, const QSet<int> &warn)
{
    if (keys == keys_ && viewed == viewed_ && air == air_ && warn == warn_) return;
    keys_ = keys;
    viewed_ = viewed;
    air_ = air;
    warn_ = warn;
    refresh();
}

void HourBar::refresh()
{
    const QDate shown = eter::keyDate(viewed_);
    bool more = false;
    int target[24] = {};
    bool warn[24] = {};
    for (int key : std::as_const(keys_)) {
        if (eter::keyDate(key) != shown) {
            more = true;
            continue;
        }
        const int h = wallHour(key);
        if (h < 0 || h > 23) continue;
        if (!target[h] || key < target[h]) target[h] = key;
        if (warn_.contains(key)) warn[h] = true;
    }
    const int airHour = air_ && eter::keyDate(air_) == shown ? wallHour(air_) : -1;
    const int seenHour = viewed_ ? wallHour(viewed_) : -1;
    for (int i = 0; i < 24; ++i) {
        target_[i] = target[i];
        QPushButton *b = hour_[i];
        const bool air = i == airHour;
        setProp(b, "hour", air ? QStringLiteral("air") : target[i] ? QStringLiteral("full") : QStringLiteral("empty"));
        setProp(b, "seen", i == seenHour);
        setProp(b, "warn", warn[i]);
        b->setEnabled(target[i] != 0);
        QString tip = QStringLiteral("%1:00").arg(i, 2, 10, QLatin1Char('0'));
        if (air) tip += QStringLiteral(" · ") + TR("most adásban");
        if (!target[i]) tip += QStringLiteral(" · ") + TR("üres");
        if (warn[i]) tip += QLatin1Char('\n') + TR("A fix időpontnál eltérés van.");
        b->setToolTip(tip);
        b->setAccessibleName(tip);
    }
    if (more != !day_->isHidden()) {
        day_->setVisible(more);
        columns_ = 0;
    }
    if (more) day_->setText(i18n::locale().toString(shown, QStringLiteral("ddd d.")));
    arrange();
}

QString HourBar::reportForTest() const
{
    QString cells;
    for (int i = 0; i < 24; ++i) {
        const QString st = hour_[i]->property("hour").toString();
        cells += st == QLatin1String("air") ? u'A' : st == QLatin1String("full") ? u'x' : u'.';
        if (hour_[i]->property("seen").toBool()) cells += u'*';
        if (hour_[i]->property("warn").toBool()) cells += u'!';
    }
    return QStringLiteral("sorok=%1 nap=%2 %3").arg(columns_ ? 24 / columns_ : 0).arg(day_->isHidden() ? QStringLiteral("-") : day_->text(), cells);
}

void HourBar::clickHourForTest(int hour)
{
    if (hour >= 0 && hour < 24) hour_[hour]->click();
}

}  // namespace plbar
