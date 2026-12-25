#include "ScreenGuard.h"

#include "core/ErrorLog.h"

#include <QApplication>
#include <QScreen>
#include <QTimer>
#include <QWidget>
#include <algorithm>
#include <limits>

namespace screenguard {

QRect placeFor(const QRect &w, const QVector<QRect> &screens)
{
    if (screens.isEmpty() || !w.isValid()) return {};
    // Elérhető, ha a felső sávjából legalább 120 × 16 képpont (kis ablaknál a fele) látszik: ott megfogható.
    const QRect bar(w.left(), w.top(), w.width(), std::min(32, w.height()));
    const int needW = std::min(120, std::max(1, w.width() / 2)), needH = std::min(16, bar.height());
    for (const QRect &s : screens) {
        const QRect v = s.intersected(bar);
        if (v.width() >= needW && v.height() >= needH) return {};
    }
    const QPoint c = w.center();
    const QRect *best = &screens.first();
    qint64 bestD = std::numeric_limits<qint64>::max();
    for (const QRect &s : screens) {
        const qint64 dx = c.x() < s.left() ? s.left() - c.x() : c.x() > s.right() ? c.x() - s.right() : 0;
        const qint64 dy = c.y() < s.top() ? s.top() - c.y() : c.y() > s.bottom() ? c.y() - s.bottom() : 0;
        const qint64 d = dx * dx + dy * dy;
        if (d < bestD) {
            bestD = d;
            best = &s;
        }
    }
    const int width = std::min(w.width(), best->width()), height = std::min(w.height(), best->height());
    return {std::clamp(w.left(), best->left(), best->right() + 1 - width), std::clamp(w.top(), best->top(), best->bottom() + 1 - height), width, height};
}

int rescue()
{
    QVector<QRect> areas;
    if (QScreen *p = QGuiApplication::primaryScreen()) areas << p->availableGeometry();
    for (QScreen *s : QGuiApplication::screens())
        if (s != QGuiApplication::primaryScreen()) areas << s->availableGeometry();
    areas.removeIf([](const QRect &r) { return r.width() < 200 || r.height() < 150; });      // átmenetileg képernyő nélkül
    int moved = 0;
    for (QWidget *w : QApplication::topLevelWidgets()) {
        const Qt::WindowType t = w->windowType();
        if (!w->isVisible() || w->isMinimized() || (t != Qt::Window && t != Qt::Dialog && t != Qt::Tool && t != Qt::Sheet)) continue;
        const QRect frame = w->frameGeometry();
        const QRect to = placeFor(frame, areas);
        if (!to.isValid()) continue;
        const Qt::WindowStates state = w->windowState();
        if (state & (Qt::WindowMaximized | Qt::WindowFullScreen)) w->showNormal();
        const QSize extra = w->frameGeometry().size() - w->size();
        const QSize size = (state & (Qt::WindowMaximized | Qt::WindowFullScreen)) ? w->size().boundedTo(to.size() - extra) : to.size() - extra;
        w->resize(size.expandedTo(w->minimumSize()));
        w->move(to.topLeft());
        if (state & Qt::WindowFullScreen) w->showFullScreen();
        else if (state & Qt::WindowMaximized) w->showMaximized();
        ++moved;
    }
    if (moved) elog::info(QStringLiteral("Ablakok"), QStringLiteral("%1 ablak a látható képernyőre került (a képernyők megváltoztak)").arg(moved));
    return moved;
}

void install()
{
    // A rendszer maga is áthelyezhet ablakokat, és a képernyők egymás után jelentkeznek: előbb kivárja, majd még egyszer megnézi.
    auto *t = new QTimer(qApp);
    t->setSingleShot(true);
    t->setInterval(700);
    auto *again = new QTimer(qApp);
    again->setSingleShot(true);
    again->setInterval(3000);
    QObject::connect(t, &QTimer::timeout, qApp, [] { rescue(); });
    QObject::connect(again, &QTimer::timeout, qApp, [] { rescue(); });
    auto soon = [t, again] {
        t->start();
        again->start();
    };
    auto watch = [soon](QScreen *s) { QObject::connect(s, &QScreen::availableGeometryChanged, qApp, soon); };
    for (QScreen *s : QGuiApplication::screens()) watch(s);
    QObject::connect(qApp, &QGuiApplication::screenAdded, qApp, [watch, soon](QScreen *s) {
        watch(s);
        soon();
    });
    QObject::connect(qApp, &QGuiApplication::screenRemoved, qApp, soon);
}

} // namespace screenguard
