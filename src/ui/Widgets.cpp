#include "i18n.h"
#include "Widgets.h"
#include <QStyleOptionToolButton>
#include <QStylePainter>
#include <QHBoxLayout>
#include <QToolButton>

#include <QMainWindow>
#include <QStatusBar>
#include <QEvent>
#include "Theme.h"

#include <QMouseEvent>
#include <QHeaderView>
#include <QPainter>
#include <QPointer>
#include <QSet>
#include <QSettings>
#include <QTableView>
#include <QTimer>
#include <algorithm>
#include <cmath>

WaveformWidget::WaveformWidget(QWidget *parent) : QWidget(parent), played_(theme::amber)
{
    setMinimumHeight(44);
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    setCursor(Qt::PointingHandCursor);
}

void WaveformWidget::setPeaks(const QVector<float> &peaks)
{
    peaks_ = peaks;
    loading_ = false;
    update();
}

void WaveformWidget::clear()
{
    peaks_.clear();
    progress_ = 0.0;
    loading_ = false;
    message_.clear();
    update();
}

void WaveformWidget::setProgress(double fraction)
{
    fraction = std::clamp(fraction, 0.0, 1.0);
    if (std::abs(fraction - progress_) * width() < 0.5) return;
    progress_ = fraction;
    update();
}

void WaveformWidget::setMarker(double fraction)
{
    if (std::abs(fraction - marker_) < 1e-4) return;
    marker_ = fraction;
    update();
}

void WaveformWidget::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    p.setPen(Qt::NoPen);
    p.setBrush(theme::bg);
    p.drawRoundedRect(rect(), 4, 4);

    const int w = width(), h = height();
    if (peaks_.isEmpty() && !message_.isEmpty()) {
        QColor fill = played_;
        fill.setAlphaF(0.35);
        p.setBrush(fill);
        p.drawRoundedRect(QRectF(0, 0, progress_ * w, h), 4, 4);
        p.setPen(theme::text);
        p.drawText(rect().adjusted(8, 0, -8, 0), Qt::AlignCenter | Qt::TextSingleLine,
                   fontMetrics().elidedText(message_, Qt::ElideRight, w - 16));
        return;
    }
    if (peaks_.isEmpty()) {
        if (loading_) {
            p.setPen(theme::muted);
            p.drawText(rect(), Qt::AlignCenter, TR("Hullámforma készül…"));
        }
        return;
    }

    p.setRenderHint(QPainter::Antialiasing, false);
    const int step = 3;                       // 2 px oszlop, 1 px köz
    const int cols = std::max(1, w / step);
    const int playedX = static_cast<int>(progress_ * w);
    const double mid = h / 2.0;
    const QColor idle = theme::progressIdle(), played = warn_ == 2 ? theme::endWarn().color : played_;
    for (int c = 0; c < cols; ++c) {
        const int from = static_cast<int>(static_cast<qint64>(c) * peaks_.size() / cols);
        const int to = std::max(from + 1, static_cast<int>(static_cast<qint64>(c + 1) * peaks_.size() / cols));
        float v = 0.f;
        for (int i = from; i < to && i < peaks_.size(); ++i) v = std::max(v, peaks_[i]);
        // Enyhe gyökös skála, hogy a halk részek is látszódjanak.
        const double amp = std::sqrt(std::min(1.f, v)) * (mid - 3);
        const double half = std::max(1.0, amp);
        const int x = c * step;
        p.fillRect(QRectF(x, mid - half, 2, half * 2), x < playedX ? played : idle);
    }
    if (marker_ > 0.0 && marker_ < 1.0) {
        // Intro vége: kék vonal kis zászlóval
        const int mx = static_cast<int>(marker_ * w);
        p.fillRect(QRect(mx, 0, 1, h), theme::blue);
        p.fillRect(QRect(mx, 0, 5, 5), theme::blue);
    }
    if (mixMarker_ > 0.0 && mixMarker_ < 1.0) {
        const int mx = static_cast<int>(mixMarker_ * w);
        p.fillRect(QRect(mx, 0, 2, h), mixColor_);
        if (!mixLabel_.isEmpty()) {
            QFont f = font();
            f.setPixelSize(10);
            f.setWeight(QFont::Bold);
            p.setFont(f);
            const int tw = QFontMetrics(f).horizontalAdvance(mixLabel_) + 8;
            // A jel bal oldalára; ha ott nem fér el, a jobb oldalára.
            const QRect box(mx - tw - 2 >= 0 ? mx - tw - 2 : std::min(mx + 4, w - tw), 1, tw, 14);
            p.fillRect(box, theme::bg);
            p.setPen(mixColor_);
            p.drawText(box, Qt::AlignCenter, mixLabel_);
        }
    }
    p.fillRect(QRect(std::clamp(playedX - 1, 0, w - 2), 0, 2, h), theme::c(QColor(Qt::white)));
}

void WaveformWidget::setMixMarker(double fraction, const QString &label, const QColor &color)
{
    if (qFuzzyCompare(fraction + 2.0, mixMarker_ + 2.0) && label == mixLabel_ && color == mixColor_) return;
    mixMarker_ = fraction;
    mixLabel_ = label;
    mixColor_ = color;
    update();
}

void WaveformWidget::mousePressEvent(QMouseEvent *e)
{
    if (e->button() == Qt::LeftButton && !peaks_.isEmpty() && width() > 0)
        emit seekRequested(std::clamp(e->position().x() / width(), 0.0, 1.0));
}

void WaveformWidget::mouseMoveEvent(QMouseEvent *e)
{
    if ((e->buttons() & Qt::LeftButton) && !peaks_.isEmpty() && width() > 0)
        emit seekRequested(std::clamp(e->position().x() / width(), 0.0, 1.0));
}

MeterWidget::MeterWidget(int barHeight, QWidget *parent) : QWidget(parent), bar_(barHeight)
{
    setFixedHeight(bar_ * 2 + 3);
    setMinimumWidth(80);
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
}

void MeterWidget::feed(float left, float right)
{
    // Kb. 30 ms-onként hívódik: gyors felfutás, lassú visszaesés.
    const float decay = 0.86f;
    const float nl = std::max(left, l_ * decay);
    const float nr = std::max(right, r_ * decay);
    if (std::abs(nl - l_) < 1e-4f && std::abs(nr - r_) < 1e-4f) return;
    l_ = nl < 1e-4f ? 0.f : nl;
    r_ = nr < 1e-4f ? 0.f : nr;
    update();
}

double MeterWidget::levelDb() const
{
    const float v = std::max(l_, r_);
    return v > 1e-4f ? 20.0 * std::log10(v) : -100.0;
}

void MeterWidget::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    p.setPen(Qt::NoPen);
    const int w = width();
    auto frac = [](float v) {
        if (v <= 1e-4f) return 0.0;
        const double db = 20.0 * std::log10(v);
        return std::clamp((db + 60.0) / 60.0, 0.0, 1.0);   // −60 … 0 dB
    };
    const double mid = (60.0 - 12.0) / 60.0, hot = (60.0 - 3.0) / 60.0;   // −12 dB fölött közepes, −3 dB fölött csúcs
    int y = 0;
    for (float v : {l_, r_}) {
        p.setBrush(theme::bg);
        p.drawRoundedRect(QRectF(0, y, w, bar_), 2, 2);
        const double f = frac(v);
        if (f > 0) {
            p.setBrush(theme::meterColor(0));
            p.drawRoundedRect(QRectF(0, y, w * std::min(f, mid), bar_), 2, 2);
            if (f > mid) {
                p.setBrush(theme::meterColor(1));
                p.drawRect(QRectF(w * mid, y, w * (std::min(f, hot) - mid), bar_));
            }
            if (f > hot) {
                p.setBrush(theme::meterColor(2));
                p.drawRect(QRectF(w * hot, y, w * (f - hot), bar_));
            }
        }
        y += bar_ + 3;
    }
}

// ------------------------------------------------------- visszaszámláló

CountdownOverlay::CountdownOverlay(QWidget *parent) : QWidget(parent)
{
    setAttribute(Qt::WA_TransparentForMouseEvents);
    setAttribute(Qt::WA_TranslucentBackground);
    setAttribute(Qt::WA_NoSystemBackground);
    setFocusPolicy(Qt::NoFocus);
    setAccessibleName(QStringLiteral("countdown"));
    hide();
    parent->installEventFilter(this);
}

bool CountdownOverlay::eventFilter(QObject *o, QEvent *e)
{
    if (o == parentWidget() && e->type() == QEvent::Resize) place();
    return false;
}

void CountdownOverlay::place()
{
    QWidget *p = parentWidget();
    const int w = std::min(560, std::max(260, p->width() - 32));
    const int h = 92;
    int bottom = p->height();
    // A főablakon (a dokkolt panelek fölött) az állapotsor fölé kerül.
    if (auto *mw = qobject_cast<QMainWindow *>(p))
        if (mw->statusBar() && mw->statusBar()->isVisible()) bottom -= mw->statusBar()->height();
    setGeometry((p->width() - w) / 2, bottom - h - 18, w, h);
    raise();
}

void CountdownOverlay::showCount(int seconds, double fraction, const QString &label)
{
    if (seconds <= 0) {
        if (isVisible()) hide();
        seconds_ = 0;
        return;
    }
    const bool changed = seconds != seconds_ || label != label_ || std::abs(fraction - fraction_) > 0.04;
    seconds_ = seconds;
    fraction_ = fraction;
    label_ = label;
    if (!isVisible()) {
        place();
        show();
        raise();
    }
    setProperty("debugText", QStringLiteral("%1 | %2").arg(seconds).arg(label));
    if (changed) update();
}

void CountdownOverlay::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    const QRectF r = QRectF(rect()).adjusted(2, 2, -2, -2);
    // Minden másodperc elején erősebb, utána halványul: a szám „üt”, de nem villog zavaróan.
    const double pulse = 0.72 + 0.28 * std::clamp(fraction_, 0.0, 1.0);
    QColor bg(150, 18, 24);
    bg.setAlphaF(0.82 * pulse + 0.1);
    p.setPen(QPen(QColor(255, 120, 110, 220), 2));
    p.setBrush(bg);
    p.drawRoundedRect(r, 14, 14);

    QFont big(theme::baseFamily());
    big.setPixelSize(62);
    big.setWeight(QFont::Bold);
    p.setFont(big);
    p.setPen(Qt::white);
    const QRectF numBox(r.left() + 18, r.top(), 96, r.height());
    p.drawText(numBox, Qt::AlignCenter, QString::number(seconds_));

    QFont small = font();
    small.setPixelSize(15);
    small.setWeight(QFont::DemiBold);
    p.setFont(small);
    p.setPen(QColor(255, 225, 222));
    const QRectF textBox(numBox.right() + 12, r.top() + 10, r.right() - numBox.right() - 28, r.height() - 20);
    p.drawText(textBox, Qt::AlignVCenter | Qt::AlignLeft | Qt::TextWordWrap,
               QFontMetrics(small).elidedText(label_, Qt::ElideRight, int(textBox.width() * 2 - 20)));
}

// ---- Resizable, remembered columns ------------------------------------------------------------------------------

namespace {

class ColumnFitter : public QObject {
public:
    ColumnFitter(QTableView *view, const QString &key) : QObject(view->horizontalHeader()), view_(view), key_(key)
    {
        QHeaderView *h = view->horizontalHeader();
        if (h->stretchLastSection() && h->count() > 0) flex_.insert(h->count() - 1);
        h->setStretchLastSection(false);
        for (int c = 0; c < h->count(); ++c) {
            const auto mode = h->sectionResizeMode(c);
            if (mode == QHeaderView::Stretch) flex_.insert(c);
            if (mode == QHeaderView::ResizeToContents) toContents_.insert(c);
            h->setSectionResizeMode(c, QHeaderView::Interactive);
        }
        h->setMinimumSectionSize(28);
        for (int c = 0; c < h->count(); ++c) factory_ << h->sectionSize(c);
        load();
        saveTimer_.setSingleShot(true);
        saveTimer_.setInterval(400);
        connect(&saveTimer_, &QTimer::timeout, this, [this] { save(); });
        connect(h, &QHeaderView::sectionResized, this, [this](int logical, int oldSize, int newSize) {
            if (fitting_) return;
            if (!oldSize || !newSize) {              // oszlop ki- vagy bekapcsolása: nem kézi szélesség
                if (oldSize) last_.insert(logical, oldSize);
                QTimer::singleShot(0, this, [this] { fit(-1); });
                return;
            }
            if (flex_.contains(logical)) {           // set by hand: from now on it keeps exactly this width
                pinned_.insert(logical);
                want_.insert(logical, newSize);
            }
            drag(logical, newSize - oldSize);
            keepWanted();
            saveTimer_.start();
        });
        connect(h, &QHeaderView::sectionCountChanged, this, [this] { QTimer::singleShot(0, this, [this] { fit(-1); }); });
        viewport_ = view->viewport();
        viewport_->installEventFilter(this);
    }

    // The saved widths (or the original ones) again: another user's workspace was loaded.
    void reload()
    {
        saveTimer_.stop();
        pinned_.clear();
        want_.clear();
        fitting_ = true;
        QHeaderView *h = view_->horizontalHeader();
        for (int c = 0; c < h->count() && c < factory_.size(); ++c) h->resizeSection(c, factory_[c]);
        fitting_ = false;
        restored_ = false;
        load();
        fit(-1);
    }

private:
    void load()
    {
        QHeaderView *h = view_->horizontalHeader();
        QSettings s;
        const QStringList saved = s.value(QStringLiteral("ui/columns/") + key_).toStringList();
        if (!saved.isEmpty() && saved.size() <= h->count()) {      // újabb verzióban új oszlop kerülhetett a végére
            restored_ = true;
            fitting_ = true;
            for (int c = 0; c < saved.size(); ++c)
                if (const int w = saved[c].toInt(); w >= 20) h->resizeSection(c, w);
            fitting_ = false;
            for (const QString &c : s.value(QStringLiteral("ui/columnsPinned/") + key_).toStringList())
                if (c.toInt() < h->count() && flex_.contains(c.toInt())) pinned_.insert(c.toInt());
        }
        keepWanted();
        for (int c = 0; c < saved.size() && c < h->count(); ++c)
            if (const int w = saved[c].toInt(); h->isSectionHidden(c) && w >= 20) {
                last_.insert(c, w);
                if (flex_.contains(c)) want_.insert(c, w);
            }
        for (int c : std::as_const(pinned_)) want_.insert(c, std::max(20, saved.value(c).toInt()));
    }

protected:
    bool eventFilter(QObject *o, QEvent *e) override
    {
        // Only the viewport's own pointer is compared: while the table is being destroyed it must not be asked anything.
        if ((e->type() == QEvent::Resize || e->type() == QEvent::Show) && o == viewport_) {
            if (!shown_ && view_->viewport()->width() > 0) {
                shown_ = true;
                // The columns sized to their contents get that width once, unless the user's own width is saved.
                if (!restored_) {
                    fitting_ = true;
                    for (int c : std::as_const(toContents_)) view_->resizeColumnToContents(c);
                    fitting_ = false;
                }
            }
            fit(-1);
        }
        if (e->type() == QEvent::Hide && o == viewport_ && saveTimer_.isActive()) {      // kilépés közvetlenül húzás után
            saveTimer_.stop();
            save();
        }
        return QObject::eventFilter(o, e);
    }

private:
    // The widths the user chose for the stretching columns. They share the space in this proportion: a temporarily narrow
    // window (while the program starts, for example) squeezes them, but must not make them forget their widths.
    void keepWanted()
    {
        QHeaderView *h = view_->horizontalHeader();
        for (int c : std::as_const(flex_))
            if (!pinned_.contains(c) && !h->isSectionHidden(c)) want_.insert(c, std::max(1, h->sectionSize(c)));
    }

    // A Qt fejléce a még ki nem számolt elrendezés közben elrejtett oszlop szélességét a teljes hosszban hagyhatja: üres hely
    // marad, és a cellák elcsúsznak. A fejléc hossza ilyenkor nagyobb a látható oszlopok összegénél; az újbóli elrejtés rendezi.
    void dropHiddenSpace()
    {
        QHeaderView *h = view_->horizontalHeader();
        auto wrong = [h] {
            int sum = 0;
            for (int c = 0; c < h->count(); ++c) sum += h->sectionSize(c);
            return h->length() != sum;
        };
        if (!h->hiddenSectionCount() || !wrong()) return;
        const bool was = fitting_;
        fitting_ = true;
        for (int c = 0; c < h->count(); ++c)
            if (h->isSectionHidden(c)) {
                h->setSectionHidden(c, false);
                h->setSectionHidden(c, true);
            }
        fitting_ = was;
    }

    // The stretching columns (apart from the one just dragged) share what is left of the visible width.
    void fit(int exclude)
    {
        QHeaderView *h = view_->horizontalHeader();
        const int avail = view_->viewport()->width();
        if (avail <= 0 || fitting_) return;
        dropHiddenSpace();
        QList<int> cols;
        int used = 0;
        for (int c = 0; c < h->count(); ++c) {
            if (h->isSectionHidden(c)) continue;
            if (pinned_.contains(c)) used += want_.value(c);
            else if (flex_.contains(c) && c != exclude) cols << c;
            else used += h->sectionSize(c);
        }
        // The columns set by hand keep their width (the table scrolls if it has to). If every stretching column is set by
        // hand, the last one fills the empty space on the right, but only while there is any.
        if (!pinned_.isEmpty()) {
            int last = -1;
            if (cols.isEmpty())
                for (int v = h->count() - 1; v >= 0 && last < 0; --v)
                    if (const int c = h->logicalIndex(v); !h->isSectionHidden(c) && pinned_.contains(c)) last = c;
            fitting_ = true;
            for (int c : std::as_const(pinned_))
                if (const int w = want_.value(c) + (c == last ? std::max(0, avail - used) : 0); !h->isSectionHidden(c) && h->sectionSize(c) != w) h->resizeSection(c, w);
            fitting_ = false;
        }
        if (cols.isEmpty()) return;
        const int minW = 110;      // a nyúló (cím, előadó…) oszlop ennél keskenyebb nem lesz: inkább görgethető a tábla
        const int target = std::max<int>(minW * cols.size(), avail - used);
        int current = 0;
        for (int c : cols) current += want_.value(c, 1);
        fitting_ = true;
        int left = target;
        for (int i = 0; i < cols.size(); ++i) {
            const int c = cols[i];
            int w = i == cols.size() - 1 ? left
                    : current > 0        ? int(qint64(want_.value(c, 1)) * target / current)
                                         : target / int(cols.size());
            w = std::max(minW, w);
            left -= w;
            if (h->sectionSize(c) != w) h->resizeSection(c, w);
        }
        fitting_ = false;
    }

    // The user drags the right edge of one column: only the nearest stretching column to its right gives or takes the
    // space, so the columns on the left stay where they are. Without such a column the table simply gets wider or
    // narrower (scrolls); any slack at the right end goes to the last stretching column.
    void drag(int logical, int delta)
    {
        QHeaderView *h = view_->horizontalHeader();
        const int avail = view_->viewport()->width();
        if (avail <= 0) return;
        const int minW = 110;
        fitting_ = true;
        int target = -1;
        for (int v = h->visualIndex(logical) + 1; v < h->count(); ++v) {
            const int c = h->logicalIndex(v);
            if (!h->isSectionHidden(c) && flex_.contains(c) && !pinned_.contains(c)) { target = c; break; }
        }
        if (target >= 0) h->resizeSection(target, std::max(minW, h->sectionSize(target) - delta));
        int total = 0;
        for (int c = 0; c < h->count(); ++c)
            if (!h->isSectionHidden(c)) total += h->sectionSize(c);
        if (total < avail) {
            int last = -1;
            for (int v = h->count() - 1; v >= 0; --v) {
                const int c = h->logicalIndex(v);
                if (!h->isSectionHidden(c) && flex_.contains(c) && c != logical) { last = c; break; }
            }
            if (last >= 0) h->resizeSection(last, h->sectionSize(last) + (avail - total));
        }
        fitting_ = false;
    }

    void save()
    {
        QHeaderView *h = view_->horizontalHeader();
        QStringList w;
        QStringList pins;
        for (int c : std::as_const(pinned_)) pins << QString::number(c);
        QSettings().setValue(QStringLiteral("ui/columnsPinned/") + key_, pins);
        for (int c = 0; c < h->count(); ++c)
            w << QString::number(flex_.contains(c)         ? want_.value(c, h->sectionSize(c))
                                 : h->isSectionHidden(c) ? last_.value(c, factory_.value(c))      // bekapcsolva a régi szélességével jön vissza
                                                         : h->sectionSize(c));
        QSettings().setValue(QStringLiteral("ui/columns/") + key_, w);
    }

    QTableView *view_;
    QWidget *viewport_ = nullptr;
    QString key_;
    QSet<int> flex_, toContents_;
    QHash<int, int> want_;
    QHash<int, int> last_;      // a kikapcsolt oszlopok szélessége
    QSet<int> pinned_;          // stretching columns whose width the user set
    QVector<int> factory_;      // the widths set in the code
    QTimer saveTimer_;
    bool fitting_ = false;
    bool restored_ = false;
    bool shown_ = false;
};

QList<QPointer<ColumnFitter>> &fitters()
{
    static QList<QPointer<ColumnFitter>> l;
    return l;
}

} // namespace

void makeColumnsResizable(QTableView *view, const QString &key)
{
    if (!view || view->horizontalHeader()->property("eterColumns").isValid()) return;
    view->horizontalHeader()->setProperty("eterColumns", key);
    fitters() << new ColumnFitter(view, key);
}

void reloadColumnWidths()
{
    fitters().removeAll(nullptr);
    for (const QPointer<ColumnFitter> &f : std::as_const(fitters()))
        if (f) f->reload();
}


// ---------------------------------------------------------------- ViewTabs

ViewTabs::ViewTabs(QWidget *parent) : QWidget(parent)
{
    auto *outer = new QHBoxLayout(this);
    outer->setContentsMargins(0, 0, 0, 0);
    auto *frame = new QWidget;
    frame->setObjectName("viewSwitch");             // a téma szegmentált kapcsolója festi, mint az Üzemmódot
    frame->setAttribute(Qt::WA_StyledBackground);
    outer->addWidget(frame);
    auto *l = new QHBoxLayout(frame);
    l->setContentsMargins(2, 2, 2, 2);
    l->setSpacing(2);
    struct Tab { int view; QString text; QString tip; };
    const Tab tabs[3] = {
        {0, TR("Hangtár"), TR("A hangtár: a kategóriafa, a keresés és az elemek")},
        {2, TR("Cartwall"), TR("A cartwall: gyorsindító gombok jingle-nek, hatásoknak")},
        {1, TR("Lejátszott elemek"), TR("Az adásba ment elemek naplója")},
    };
    for (const Tab &t : tabs) {
        auto *b = new QToolButton;
        b->setText(t.text);
        b->setToolTip(t.tip);
        b->setCheckable(true);
        b->setAutoRaise(false);
        b->setFocusPolicy(Qt::TabFocus);                 // Tab-bal elérhető, kattintásra nem veszi el a fókuszt
        const int view = t.view;
        connect(b, &QToolButton::clicked, this, [this, view] {
            setCurrent(view);
            emit activated(view);
        });
        btn_[view] = b;
        l->addWidget(b);
    }
    setCurrent(0);
}

void ViewTabs::setCurrent(int view)
{
    current_ = std::clamp(view, 0, 2);
    for (int v = 0; v < 3; ++v) btn_[v]->setChecked(v == current_);
}

// ---- ElideToolButton ----

QSize ElideToolButton::sizeHint() const
{
    QSize s = QToolButton::sizeHint();
    if (ownHint_) {
        ensurePolished();
        const QFontMetrics fm(font());
        s.setWidth(std::max(fm.horizontalAdvance(text()), fm.horizontalAdvance(hintText_)) + pad_ + 8);
    }
    return s;
}

QSize ElideToolButton::minimumSizeHint() const
{
    return ownHint_ ? QSize(24, QToolButton::minimumSizeHint().height()) : QToolButton::minimumSizeHint();
}

void ElideToolButton::paintEvent(QPaintEvent *)
{
    QStylePainter p(this);
    QStyleOptionToolButton opt;
    initStyleOption(&opt);
    const int room = width() - pad_ - (opt.icon.isNull() ? 0 : opt.iconSize.width() + 4);
    QFont f = font();
    const int need = QFontMetrics(f).horizontalAdvance(opt.text);
    if (need > room) opt.text = QFontMetrics(f).elidedText(opt.text, Qt::ElideRight, qMax(room, 0));
    p.drawComplexControl(QStyle::CC_ToolButton, opt);
}

// ---- FlowLayout ----

FlowLayout::FlowLayout(QWidget *parent) : QLayout(parent) {}

FlowLayout::~FlowLayout()
{
    while (QLayoutItem *it = takeAt(0)) delete it;
}

void FlowLayout::addItem(QLayoutItem *item) { items_ << item; }

QSize FlowLayout::minimumSize() const
{
    QSize s;
    for (QLayoutItem *it : items_) s = s.expandedTo(it->minimumSize());
    const QMargins m = contentsMargins();
    return s + QSize(m.left() + m.right(), m.top() + m.bottom());
}

QSize FlowLayout::sizeHint() const
{
    int w = 0, h = 0, n = 0;
    for (QLayoutItem *it : items_) {
        if (it->isEmpty()) continue;
        const QSize s = it->sizeHint();
        w += s.width();
        h = qMax(h, s.height());
        ++n;
    }
    const QMargins m = contentsMargins();
    const int gap = spacing() >= 0 ? spacing() : 6;
    return QSize(w + qMax(0, n - 1) * gap + m.left() + m.right(), h + m.top() + m.bottom());
}

void FlowLayout::setGeometry(const QRect &r)
{
    QLayout::setGeometry(r);
    doLayout(r, false);
}

int FlowLayout::doLayout(const QRect &rect, bool testOnly) const
{
    const QMargins m = contentsMargins();
    const QRect area = rect.adjusted(m.left(), m.top(), -m.right(), -m.bottom());
    const int gap = spacing() >= 0 ? spacing() : 6;
    int x = area.x(), y = area.y(), lineH = 0;
    // Soronként: az elemek a sor magasságában, függőlegesen középre.
    QList<QPair<QLayoutItem *, QRect>> line;
    auto flush = [&] {
        if (!testOnly)
            for (auto &[it, g] : line) it->setGeometry(QRect(g.x(), g.y() + (lineH - g.height()) / 2, g.width(), g.height()));
        line.clear();
    };
    for (QLayoutItem *it : items_) {
        if (it->isEmpty()) continue;
        QSize sz = it->sizeHint();
        sz.setWidth(qMin(sz.width(), qMax(it->minimumSize().width(), area.width())));   // a sornál szélesebb elem is férjen el
        if (x > area.x() && x + sz.width() > area.right() + 1) {
            flush();
            x = area.x();
            y += lineH + gap;
            lineH = 0;
        }
        line.append({it, QRect(QPoint(x, y), sz)});
        x += sz.width() + gap;
        lineH = qMax(lineH, sz.height());
    }
    flush();
    return y + lineH - rect.y() + m.bottom();
}

void ElideLabel::paintEvent(QPaintEvent *e)
{
    const QRect r = contentsRect();
    if (fontMetrics().horizontalAdvance(text()) <= r.width() || textFormat() == Qt::RichText) {
        QLabel::paintEvent(e);
        return;
    }
    QPainter p(this);
    p.setPen(palette().color(foregroundRole()));
    p.drawText(r, int(alignment()) | Qt::TextSingleLine, fontMetrics().elidedText(text(), Qt::ElideRight, r.width()));
}
