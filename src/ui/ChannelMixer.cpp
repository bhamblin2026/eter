#include "i18n.h"
#include "ChannelMixer.h"
#include "Theme.h"

#include <QContextMenuEvent>
#include <QHelpEvent>
#include <QMenu>
#include <QMouseEvent>
#include <QPainter>
#include <QSettings>
#include <QTimer>
#include <QToolTip>
#include <QWheelEvent>

#include <algorithm>
#include <cmath>

static constexpr double kLabelH = 16, kDbH = 14, kMuteH = 16, kGap = 3;

ChannelMixer::ChannelMixer(QWidget *parent) : QWidget(parent)
{
    hidden_[Mic] = hidden_[Line] = true;
    setMouseTracking(true);
    setFocusPolicy(Qt::NoFocus);
    QSettings s;
    for (int i = 0; i < Count; ++i)
        strips_[i].db = std::clamp(s.value(QStringLiteral("mixer/db%1").arg(i), 0.0).toDouble(), kMinDb - 1, kMaxDb);
}

QString ChannelMixer::label(int i)
{
    static const char *l[] = {"A", "B", "C", "VT", "CART", "KI", "MIC", "LINE"};
    return i == Out ? TR("KI") : QString::fromLatin1(l[i]);
}

QString ChannelMixer::name(int i)
{
    switch (i) {
    case A:
    case B:
    case C: return TR("%1 lejátszó").arg(label(i));
    case Vt: return TR("Voice track");
    case Cart: return TR("Cartwall");
    case Mic: return TR("Mikrofon");
    case Line: return TR("Vonalbemenet");
    default: return TR("Fő kimenet");
    }
}

QColor ChannelMixer::color(int i)
{
    const QColor c[] = {theme::c("#f5a524"), theme::c("#5cb0ff"), theme::c("#3fd0b5"), theme::c("#c79bff"), theme::c("#ff8f85"),
                               theme::c("#e8eaed"), theme::c("#ff6b6b"), theme::c("#5fd6d6")};
    if (i >= 0 && i < 3) return theme::playerColor(i);    // a lejátszók saját színe (Beállítások → Megjelenés)
    return c[std::clamp(i, 0, int(Count) - 1)];
}

double ChannelMixer::posOf(double db)
{
    if (db < kMinDb) return 0.0;
    if (db < -40.0) return (db - kMinDb) / 20.0 * 0.15;
    return 0.15 + (std::min(db, kMaxDb) + 40.0) / (kMaxDb + 40.0) * 0.85;
}

double ChannelMixer::dbOfPos(double p)
{
    if (p <= 0.005) return kMinDb - 1;   // −∞
    if (p < 0.15) return kMinDb + p / 0.15 * 20.0;
    return -40.0 + (std::min(p, 1.0) - 0.15) / 0.85 * (kMaxDb + 40.0);
}

float ChannelMixer::gain(int strip) const
{
    const S &s = strips_[strip];
    if (s.muted || s.db < kMinDb) return 0.f;
    return float(std::pow(10.0, s.db / 20.0));
}

// A fader mozgatásakor másodpercenként több száz érték jön (MIDI): a lemezre írás (QSettings) késleltetve, egyszerre történik,
// hogy ne akassza meg a felületet.
void ChannelMixer::store(int strip)
{
    dirty_ |= 1u << strip;
    if (!saveTimer_) {
        saveTimer_ = new QTimer(this);
        saveTimer_->setSingleShot(true);
        saveTimer_->setInterval(400);
        connect(saveTimer_, &QTimer::timeout, this, &ChannelMixer::flushStore);
    }
    saveTimer_->start();
}

void ChannelMixer::flushStore()
{
    if (!dirty_) return;
    QSettings s;
    for (int i = 0; i < 32; ++i)
        if (dirty_ & (1u << i)) s.setValue(QStringLiteral("mixer/db%1").arg(i), strips_[i].db);
    dirty_ = 0;
}

void ChannelMixer::setDb(int strip, double db)
{
    db = std::clamp(db, kMinDb - 1, kMaxDb);
    if (db < kMinDb) db = kMinDb - 1;
    if (std::abs(strips_[strip].db - db) < 1e-6) return;
    strips_[strip].db = db;
    store(strip);
    update();
    emit changed();
}

void ChannelMixer::setMuted(int strip, bool on)
{
    if (strips_[strip].muted == on) return;
    strips_[strip].muted = on;
    update();
    emit changed();
}

void ChannelMixer::toggleMute(int strip)
{
    const bool on = !strips_[strip].muted;
    if (on && confirmMute && !confirmMute(strip)) return;
    setMuted(strip, on);
}

void ChannelMixer::setOnAir(int strip, bool on)
{
    if (strips_[strip].onAir == on) return;
    strips_[strip].onAir = on;
    update();
}

void ChannelMixer::resetAll()
{
    for (int i = 0; i < Count; ++i) {
        strips_[i].db = 0.0;
        strips_[i].muted = false;
        store(i);
    }
    update();
    emit changed();
}

void ChannelMixer::feed(int strip, float peakL, float peakR)
{
    S &s = strips_[strip];
    auto toDb = [](float v) { return v > 1e-5f ? 20.0 * std::log10(double(v)) : -100.0; };
    const double l = toDb(peakL), r = toDb(peakR);
    if (peakL > 1.0f || peakR > 1.0f) s.clip = true;
    // Gyors felfutás, kb. 25 dB/mp esés (30 ms-onként 0,75 dB).
    s.levelL = std::max(l, s.levelL - 0.75);
    s.levelR = std::max(r, s.levelR - 0.75);
    const double top = std::max(l, r);
    if (top >= s.holdDb) {
        s.holdDb = top;
        s.holdTicks = 66;   // kb. 2 mp
    } else if (--s.holdTicks <= 0) {
        s.holdDb = std::max(-100.0, s.holdDb - 0.75);
    }
    if (compact_) update();
    else update(stripRect(strip).toAlignedRect());
}

int ChannelMixer::shownCount() const
{
    int n = 0;
    for (int i = 0; i < Count; ++i) n += hidden_[i] ? 0 : 1;
    return std::max(1, n);
}

int ChannelMixer::slotOf(int strip) const
{
    // A kimenet mindig az utolsó.
    int slot = 0;
    for (int i = 0; i < Count; ++i)
        if (!hidden_[i] && i != strip && i != Out && (strip == Out || i < strip)) ++slot;
    return slot;
}

void ChannelMixer::setStripHidden(int strip, bool hidden)
{
    if (strip < 0 || strip >= Count || hidden_[strip] == hidden) return;
    hidden_[strip] = hidden;
    update();
}

QRectF ChannelMixer::stripRect(int i) const
{
    const double w = double(width()) / shownCount();
    return QRectF(slotOf(i) * w, 0, w, height());
}

QRectF ChannelMixer::meterRect(int i) const
{
    const QRectF s = stripRect(i);
    return QRectF(s.left() + 3, kLabelH + kGap + 4, s.width() - 6, height() - kLabelH - kDbH - kMuteH - 3 * kGap - 4 - busHeight());
}

QRectF ChannelMixer::clipRect(int i) const
{
    const QRectF m = meterRect(i);
    return QRectF(m.center().x() - 7, m.top() - 5, 14, 4);
}

QRectF ChannelMixer::muteRect(int i) const
{
    const QRectF s = stripRect(i);
    const double w = std::min(30.0, s.width() - 8);
    return QRectF(s.center().x() - w / 2, height() - kMuteH - busHeight(), w, kMuteH);
}

// Széles csatornánál a négy gomb egymás mellett, különben kettesével.
double ChannelMixer::busHeight() const
{
    if (!buses_ || height() < 150) return 0;
    return double(width()) / shownCount() >= 116 ? 20 : 37;
}

QRectF ChannelMixer::busRect(int i, int bus) const
{
    const double h = busHeight();
    if (h <= 0 || i == Out) return {};
    const QRectF s = stripRect(i).adjusted(3, 0, -3, 0);
    const bool row = h < 30;
    const double w = s.width() / (row ? 4 : 2), top = height() - h + 4;
    return row ? QRectF(s.left() + bus * w + 1, top, w - 2, 16) : QRectF(s.left() + (bus % 2) * w + 1, top + (bus / 2) * 17, w - 2, 15);
}

void ChannelMixer::setBuses(bool on)
{
    if (buses_ == on) return;
    buses_ = on;
    updateGeometry();
    update();
}

void ChannelMixer::setBus(int strip, int bus, bool on)
{
    if (strips_[strip].bus[bus] == on) return;
    strips_[strip].bus[bus] = on;
    update();
}

void ChannelMixer::paintBuses(QPainter &p, int i)
{
    static const char *full[] = {"PGM", "AUD", "AUX", "CUE"}, *one[] = {"P", "A", "X", "C"};
    static const char *on[] = {"#3fae72", "#d99a2b", "#8f7ae5", "#4a9be8"};
    QFont f = font();
    f.setPixelSize(9);
    f.setBold(true);
    p.setFont(f);
    for (int b = 0; b < 4; ++b) {
        const QRectF r = busRect(i, b);
        if (r.isEmpty()) return;
        const bool lit = strips_[i].bus[b];
        const QColor bg = lit ? theme::c(on[b]) : theme::c("#22262e");
        p.setPen(QPen(b == 0 && !lit ? theme::c("#e5484d") : lit ? bg : theme::c("#3a404b"), 1));     // nem megy adásba: piros keret
        p.setBrush(bg);
        p.drawRoundedRect(r, 3, 3);
        p.setPen(lit ? theme::onColor(bg) : theme::c("#9aa1ab"));
        p.drawText(r, Qt::AlignCenter, QString::fromLatin1(r.width() >= 25 ? full[b] : one[b]));
    }
}

double ChannelMixer::yOf(const QRectF &m, double db) const
{
    return m.bottom() - posOf(db) * m.height();
}

double ChannelMixer::dbAt(const QRectF &m, double y) const
{
    return dbOfPos((m.bottom() - y) / m.height());
}

int ChannelMixer::stripAt(const QPoint &p) const
{
    if (width() <= 0) return -1;
    const int slot = std::clamp(int(p.x() * shownCount() / width()), 0, shownCount() - 1);
    for (int i = 0; i < Count; ++i)
        if (!hidden_[i] && slotOf(i) == slot) return i;
    return -1;
}

static QString dbText(double db)
{
    if (db < ChannelMixer::kMinDb) return QStringLiteral("−∞");
    QString t = QString::number(db, 'f', 1);
    if (t == QLatin1String("-0.0")) t = QStringLiteral("0.0");
    return t.replace(QLatin1Char('-'), QStringLiteral("−"));
}

void ChannelMixer::setCompact(bool on)
{
    if (compact_ == on) return;
    compact_ = on;
    drag_ = -1;
    setCursor(Qt::ArrowCursor);
    updateGeometry();
    update();
}

void ChannelMixer::paintCompact(QPainter &p)
{
    // Kis oszlopok: a két csatorna nagyobbika, alul a betűjel; az adásban lévő lejátszóé kiemelve.
    int n = 0;
    for (int i = 0; i < Count; ++i)
        if (!hidden_[i]) ++n;
    if (!n) return;
    const double labelH = 12, gap = 4;
    const double slot = (width() - gap * (n + 1)) / n;
    const double w = std::min(slot, 14.0);
    const QRectF area(0, 2, width(), height() - labelH - 4);
    QFont f = font();
    f.setPixelSize(9);
    f.setBold(true);
    p.setFont(f);
    int k = 0;
    for (int i = 0; i < Count; ++i) {
        if (hidden_[i]) continue;
        const S &s = strips_[i];
        k = slotOf(i);
        const QRectF col(gap + k * (slot + gap) + (slot - w) / 2, area.top(), w, area.height());
        p.setPen(Qt::NoPen);
        p.setBrush(theme::c("#16181d"));
        p.drawRoundedRect(col, 2, 2);
        const double lvl = s.muted ? -100.0 : std::max(s.levelL, s.levelR);
        const double h = posOf(lvl) * col.height();
        if (h > 0.5) {
            p.setBrush(lvl > -3 ? theme::meterColor(2) : lvl > -12 ? theme::meterColor(1) : theme::meterColor(0));
            p.drawRoundedRect(QRectF(col.left(), col.bottom() - h, col.width(), h), 2, 2);
        }
        p.setPen(s.onAir ? color(i) : s.muted ? theme::c("#6b727c") : theme::c("#9aa3af"));
        p.drawText(QRectF(col.left() - 4, col.bottom() + 2, col.width() + 8, labelH), Qt::AlignCenter, label(i));
    }
}

void ChannelMixer::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    if (compact_) {
        paintCompact(p);
        return;
    }
    QFont f = font();
    for (int i = 0; i < Count; ++i) {
        if (hidden_[i]) continue;
        const S &s = strips_[i];
        const QRectF sr = stripRect(i);
        if (i == Out) {
            // A kimenet csak finoman válik el: a panel színe egy árnyalattal a szöveg felé.
            const QColor a = theme::panel, b = theme::text;
            p.fillRect(sr.adjusted(1, 0, -1, 0), QColor::fromRgbF(a.redF() + (b.redF() - a.redF()) * 0.04, a.greenF() + (b.greenF() - a.greenF()) * 0.04,
                                                                  a.blueF() + (b.blueF() - a.blueF()) * 0.04));
        }
        // Címke (az adásban lévő lejátszóé kiemelve; némítva áthúzva)
        f.setPixelSize(11);
        f.setBold(true);
        f.setStrikeOut(s.muted);
        p.setFont(f);
        const QRectF lr(sr.left(), 0, sr.width(), kLabelH);
        // Van jel a csatornán (−50 dB fölött): a betűjel zöld kitöltéssel, sötét betűvel.
        const bool signal = std::max(s.levelL, s.levelR) > -50.0;
        if (signal) {
            p.setPen(Qt::NoPen);
            p.setBrush(theme::c("#4cc38a"));
            p.drawRoundedRect(lr.adjusted(4, 1, -4, -1), 3, 3);
        }
        p.setPen(signal ? theme::onColor(theme::c("#4cc38a")) : s.muted ? theme::c("#6b727c") : color(i));
        p.drawText(lr, Qt::AlignCenter, label(i));
        f.setStrikeOut(false);
        // Jelszint: két sáv, a 0 dB fölött sárga, −6 fölött borostyán
        const QRectF m = meterRect(i);
        const double bw = std::max(3.0, std::min(6.0, m.width() / 6));
        const double cx = m.center().x();
        for (int ch = 0; ch < 2; ++ch) {
            const QRectF bar(cx - bw - 1.5 + ch * (bw + 3), m.top(), bw, m.height());
            p.setPen(Qt::NoPen);
            p.setBrush(theme::c("#0b0c0f"));
            p.drawRoundedRect(bar, 1.5, 1.5);
            const double lv = ch == 0 ? s.levelL : s.levelR;
            const double y = yOf(m, lv);
            if (y < bar.bottom() - 0.5) {
                QLinearGradient g(bar.bottomLeft(), bar.topLeft());
                // A szintjelző színei (Beállítások → Megjelenés → Szintjelzők)
                g.setColorAt(0.0, theme::meterColor(0));
                g.setColorAt(posOf(-12), theme::meterColor(0));
                g.setColorAt(posOf(-6), theme::meterColor(1));
                g.setColorAt(posOf(0), theme::meterColor(2));
                g.setColorAt(1.0, theme::meterColor(2));
                p.setBrush(g);
                p.drawRect(QRectF(bar.left(), y, bar.width(), bar.bottom() - y));
            }
            if (s.holdDb > -90) {
                const double hy = yOf(m, s.holdDb);
                p.fillRect(QRectF(bar.left(), hy - 1, bar.width(), 2), theme::meterColor(1).lighter(125));
            }
        }
        // Túlvezérlés-jelző (kattintásra törlődik)
        p.setPen(Qt::NoPen);
        p.setBrush(s.clip ? theme::meterColor(2) : theme::c("#2a2d33"));
        p.drawRoundedRect(clipRect(i), 1.5, 1.5);
        // 0 dB jel és a fader
        const double y0 = yOf(m, 0.0);
        p.setPen(QPen(theme::c("#6b727c"), 1));
        p.drawLine(QPointF(m.left(), y0), QPointF(m.left() + 3, y0));
        p.drawLine(QPointF(m.right() - 3, y0), QPointF(m.right(), y0));
        const double fy = yOf(m, s.db);
        const QRectF thumb(m.left() + 1, fy - 4, m.width() - 2, 8);
        p.setPen(QPen(QColor(0, 0, 0, 140), 1));
        p.setBrush(s.muted ? theme::c("#8a919b") : theme::c("#e8eaed"));
        p.drawRoundedRect(thumb, 2, 2);
        p.setPen(QPen(theme::c("#111317"), 1));
        p.drawLine(QPointF(thumb.left() + thumb.width() * 0.25, fy), QPointF(thumb.right() - thumb.width() * 0.25, fy));
        // dB érték
        f.setBold(false);
        f.setPixelSize(10);
        p.setFont(f);
        p.setPen(std::abs(s.db) < 0.05 ? theme::c("#9aa1ab") : theme::c("#ffd58a"));
        p.drawText(QRectF(sr.left(), m.bottom() + kGap, sr.width(), kDbH), Qt::AlignCenter, dbText(s.db));
        // Némítás gomb
        const QRectF mr = muteRect(i);
        p.setPen(QPen(s.muted ? theme::c("#ff8f85") : theme::c("#3a404b"), 1));
        p.setBrush(s.muted ? theme::c("#5a1f1b") : theme::c("#22262e"));
        p.drawRoundedRect(mr, 3, 3);
        f.setBold(true);
        f.setPixelSize(9);
        p.setFont(f);
        p.setPen(s.muted ? theme::c("#ffb4ae") : theme::c("#9aa1ab"));
        p.drawText(mr, Qt::AlignCenter, QStringLiteral("M"));
        if (buses_) paintBuses(p, i);
    }
}

void ChannelMixer::mousePressEvent(QMouseEvent *e)
{
    if (compact_) return;
    const int i = stripAt(e->position().toPoint());
    if (i < 0 || e->button() != Qt::LeftButton) return;
    const QPointF pt = e->position();
    if (muteRect(i).adjusted(-2, -2, 2, 2).contains(pt)) {
        toggleMute(i);
        return;
    }
    for (int b = 0; b < 4 && buses_; ++b)
        if (busRect(i, b).contains(pt)) {
            emit busClicked(i, b);
            return;
        }
    if (clipRect(i).adjusted(-4, -3, 4, 3).contains(pt)) {
        strips_[i].clip = false;
        strips_[i].holdDb = -100;
        update();
        return;
    }
    const QRectF m = meterRect(i);
    const double fy = yOf(m, strips_[i].db);
    // Csak a fader gombját lehet megfogni (adás közben egy véletlen kattintás ne ugrassa a szintet).
    if (m.adjusted(-2, -6, 2, 6).contains(pt) && std::abs(pt.y() - fy) <= 7) {
        drag_ = i;
        dragOffset_ = pt.y() - fy;
        setCursor(Qt::ClosedHandCursor);
    }
}

void ChannelMixer::mouseMoveEvent(QMouseEvent *e)
{
    if (compact_) return;
    const QPointF pt = e->position();
    if (drag_ < 0) {
        const int i = stripAt(pt.toPoint());
        const bool overThumb = i >= 0 && std::abs(pt.y() - yOf(meterRect(i), strips_[i].db)) <= 7 && meterRect(i).adjusted(-2, -6, 2, 6).contains(pt);
        setCursor(overThumb ? Qt::OpenHandCursor : Qt::ArrowCursor);
        return;
    }
    double db = dbAt(meterRect(drag_), pt.y() - dragOffset_);
    if (std::abs(db) < 0.75) db = 0.0;   // 0 dB-nél „megakad”
    else if (db >= kMinDb) db = std::round(db * 10.0) / 10.0;
    setDb(drag_, db);
}

void ChannelMixer::mouseReleaseEvent(QMouseEvent *)
{
    if (drag_ >= 0) setCursor(Qt::OpenHandCursor);
    drag_ = -1;
}

void ChannelMixer::mouseDoubleClickEvent(QMouseEvent *e)
{
    if (compact_) return;
    const int i = stripAt(e->position().toPoint());
    if (i >= 0 && meterRect(i).adjusted(-2, -6, 2, 6).contains(e->position())) setDb(i, 0.0);
}

void ChannelMixer::wheelEvent(QWheelEvent *e)
{
    if (compact_) return;
    const int i = stripAt(e->position().toPoint());
    if (i < 0) return;
    const int delta = e->angleDelta().y() != 0 ? e->angleDelta().y() : e->angleDelta().x();
    if (delta == 0) return;
    const double step = (e->modifiers() & Qt::ShiftModifier) ? 0.1 : 1.0;
    double db = strips_[i].db < kMinDb ? kMinDb : strips_[i].db;
    db += delta > 0 ? step : -step;
    db = std::round(db * 10.0) / 10.0;
    setDb(i, db < kMinDb ? kMinDb - 1 : db);
    e->accept();
}

void ChannelMixer::contextMenuEvent(QContextMenuEvent *e)
{
    if (compact_) return;
    const int i = stripAt(e->pos());
    if (i < 0) return;
    QMenu menu(this);
    menu.addSection(name(i));
    menu.addAction(TR("0 dB"), this, [this, i] { setDb(i, 0.0); });
    menu.addAction(strips_[i].muted ? TR("Némítás feloldása") : TR("Némítás"), this, [this, i] { toggleMute(i); });
    if (buses_ && i != Out) {
        menu.addSeparator();
        for (int b = 0; b < 4; ++b) {
            QAction *a = menu.addAction(QStringList{TR("PGM: adás"), TR("AUD: próba"), TR("AUX: kiegészítő"), TR("CUE: fejhallgató")}[b], this, [this, i, b] { emit busClicked(i, b); });
            a->setCheckable(true);
            a->setChecked(strips_[i].bus[b]);
        }
    }
    menu.addSeparator();
    menu.addAction(TR("Minden csatorna vissza 0 dB-re"), this, [this] { resetAll(); });
    menu.exec(e->globalPos());
}

bool ChannelMixer::event(QEvent *e)
{
    if (e->type() == QEvent::ToolTip) {
        auto *h = static_cast<QHelpEvent *>(e);
        const int i = stripAt(h->pos());
        if (i >= 0) {
            QToolTip::showText(h->globalPos(),
                               TR("%1: %2 dB%3\nHúzd a fadert · görgő ±1 dB (Shift: ±0,1) · dupla kattintás: 0 dB · jobb klikk: menü")
                                   .arg(name(i), dbText(strips_[i].db), strips_[i].muted ? TR(" · némítva") : QString()),
                               this);
            return true;
        }
    }
    return QWidget::event(e);
}

QString ChannelMixer::debugText() const
{
    QStringList parts;
    for (int i = 0; i < Count; ++i)
        if (!hidden_[i])
            parts << QStringLiteral("%1=%2%3").arg(label(i), dbText(strips_[i].db), strips_[i].muted ? QStringLiteral("(M)") : QString());
    return parts.join(QLatin1Char(' '));
}
