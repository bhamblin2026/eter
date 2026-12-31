#include "ui/GenreCompleter.h"
#include "core/StationTime.h"
#include "core/CartNumbers.h"
#include "i18n.h"
#include "ItemEditor.h"
#include "AnalyzeNowDialog.h"
#include "SongSearchDialog.h"
#include "core/CoverArt.h"
#include "core/LibraryAnalyzer.h"
#include "core/LoudnessScanner.h"
#include "DateText.h"
#include <QDateEdit>
#include "Widgets.h"
#include "audio/FileTags.h"
#include <QGroupBox>
#include <QHeaderView>
#include <QTableWidget>
#include <QPixmap>
#include <memory>


#include "core/CueOut.h"
#include "TransOutEdit.h"
#include "core/MusicKey.h"
#include "core/Vocal.h"
#include "Library.h"
#include "Theme.h"
#include "audio/Decoder.h"

#include <QApplication>
#include <QCloseEvent>
#include <QComboBox>
#include <QMenu>
#include <QToolButton>
#include <QCompleter>
#include <QDoubleSpinBox>
#include <QFormLayout>
#include <QTabWidget>
#include <cmath>
#include <QDateTime>
#include <QCheckBox>
#include "audio/Analysis.h"
#include "sched/Scheduler.h"
#include <QGridLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QLocale>
#include <QMessageBox>
#include <QFileInfo>
#include <QFileDialog>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QPointer>
#include <QPushButton>
#include <QScrollBar>
#include <QSignalBlocker>
#include <QSpinBox>
#include <QKeyEvent>
#include <QWheelEvent>
#include <QScreen>
#include <QSettings>
#include <QShortcut>
#include <QRegularExpression>
#include <QScrollArea>
#include <QAbstractSpinBox>
#include <QTimer>
#include <QVBoxLayout>

static QColor kMarkerColorAt(int i) { const QColor m[7] = {theme::green, theme::blue, theme::amber, theme::red, QColor("#2dd4bf"), QColor("#f472b6"), QColor("#f472b6")}; return m[i]; }
// A fogantyúk sora a hullámforma fölött: időrendben, hogy a közeli jelölők címkéi ne takarják egymást.
static int kMarkerRow(int m) { static const int r[7] = {0, 2, 4, 3, 1, 5, 5}; return r[m]; }
static constexpr double kWaveTop = 94;
static const char *kMarkerShort[7] = {"KEZDŐPONT", "INTRO VÉGE", "OUTRO", "CUE OUT", "MIX IN", "HOOK ELEJE", "HOOK VÉGE"};
static constexpr qint64 kHookMs = 8000;      // ekkora hookot ajánl fel a szerkesztő

// Idő megadása perc:másodpercben is („1:23.45”), vagy csak másodpercben („83.45”); kijelzés: 1:23.45.
class TimeSpin : public QDoubleSpinBox {
public:
    using QDoubleSpinBox::QDoubleSpinBox;
    QString textFromValue(double v) const override { return format(v); }
    static QString format(double v)
    {
        const qint64 ms = std::llround(v * 1000);
        return QStringLiteral("%1:%2.%3").arg(ms / 60000).arg(ms / 1000 % 60, 2, 10, QLatin1Char('0')).arg(ms % 1000, 3, 10, QLatin1Char('0'));
    }
    double valueFromText(const QString &text) const override
    {
        QString t = text;
        t.remove(suffix()).replace(QLatin1Char(','), QLatin1Char('.'));
        t = t.trimmed();
        const qsizetype colon = t.indexOf(QLatin1Char(':'));
        if (colon < 0) return t.toDouble();
        return t.left(colon).toInt() * 60.0 + t.mid(colon + 1).toDouble();
    }
    QValidator::State validate(QString &input, int &) const override
    {
        if (!specialValueText().isEmpty() && input == specialValueText()) return QValidator::Acceptable;
        if (input.trimmed().isEmpty()) return QValidator::Intermediate;
        static const QRegularExpression re(QStringLiteral("^\\s*(\\d{1,3}:)?\\d{0,3}([.,]\\d{0,3})?\\s*$"));
        return re.match(input).hasMatch() ? QValidator::Acceptable : QValidator::Invalid;
    }
};

static QString clock(qint64 ms)
{
    ms = std::max<qint64>(0, ms);
    return QStringLiteral("%1:%2.%3").arg(ms / 60000).arg(ms / 1000 % 60, 2, 10, QLatin1Char('0')).arg(ms / 100 % 10);
}

// ================================================================ hullámforma

MarkerWave::MarkerWave(QWidget *parent) : QWidget(parent)
{
    setMinimumHeight(229);
    setMouseTracking(true);
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
}

void MarkerWave::setWave(const QVector<float> &peaks, qint64 durMs)
{
    peaks_ = peaks;
    durMs_ = durMs;
    viewMoved();
}

void MarkerWave::setDuration(qint64 durMs) { durMs_ = durMs; viewMoved(); }
void MarkerWave::setMarker(Marker m, qint64 ms)
{
    ms_[m] = ms;
    if (ms > 0 && drag_ == None) showMs(ms);   // nagyítva billentyűvel léptetve se tűnjön el
    update();
}
void MarkerWave::setAutoOutro(qint64 ms) { autoOutro_ = ms; update(); }

void MarkerWave::setPlayhead(qint64 ms)
{
    if (ms == playhead_) return;
    playhead_ = ms;
    update();
}

double MarkerWave::xOf(qint64 ms) const
{
    return durMs_ > 0 ? double(ms - viewStart()) / double(std::max<qint64>(1, viewSpan())) * width() : 0.0;
}
qint64 MarkerWave::msAt(double x) const
{
    if (durMs_ <= 0) return 0;
    return std::clamp<qint64>(viewStart() + std::llround(x / std::max(1, width()) * double(viewSpan())), 0, durMs_);
}

void MarkerWave::zoomBy(double factor, qint64 aroundMs)
{
    if (durMs_ <= 0) return;
    const qint64 oldStart = viewStart(), oldSpan = viewSpan();
    const qint64 span = std::clamp<qint64>(qint64(oldSpan / factor), std::min<qint64>(durMs_, 200), durMs_);
    // A mutató alatti pont helyben marad.
    const double rel = oldSpan > 0 ? double(aroundMs - oldStart) / double(oldSpan) : 0.5;
    span_ = span >= durMs_ ? 0 : span;
    view0_ = aroundMs - qint64(rel * span);
    view0_ = viewStart();
    viewMoved();
}

void MarkerWave::resetZoom()
{
    span_ = 0;
    view0_ = 0;
    viewMoved();
}

void MarkerWave::viewMoved()
{
    update();
    emit viewChanged();
}

void MarkerWave::scrollTo(qint64 startMs)
{
    if (startMs == viewStart()) return;
    view0_ = startMs;
    view0_ = viewStart();
    viewMoved();
}

// Nagyításkor a hullámforma alatt: mutatja és húzható, hol jár a látható rész. A helye megmarad, hogy a hullámforma ne ugráljon.
QScrollBar *MarkerWave::makeScrollBar(QWidget *parent)
{
    auto *bar = new QScrollBar(Qt::Horizontal, parent);
    bar->setObjectName("waveScroll");
    bar->setAccessibleName(TR("A hullámforma görgetése"));
    QSizePolicy sp = bar->sizePolicy();
    sp.setRetainSizeWhenHidden(true);
    bar->setSizePolicy(sp);
    bar->hide();
    auto sync = [this, bar] {
        const QSignalBlocker b(bar);
        const qint64 span = viewSpan();
        bar->setRange(0, int(std::max<qint64>(0, durMs_ - span)));
        bar->setPageStep(int(std::max<qint64>(1, span)));
        bar->setSingleStep(int(std::max<qint64>(1, span / 10)));
        bar->setValue(int(viewStart()));
        bar->setVisible(zoomed());
    };
    connect(this, &MarkerWave::viewChanged, bar, sync);
    connect(bar, &QScrollBar::valueChanged, this, [this](int v) { scrollTo(v); });
    return bar;
}

void MarkerWave::showMs(qint64 ms)
{
    if (!zoomed()) return;
    const qint64 s = viewStart(), span = viewSpan();
    if (ms >= s + span / 20 && ms <= s + span - span / 20) return;
    view0_ = ms - span / 2;
    view0_ = viewStart();
    viewMoved();
}

void MarkerWave::wheelEvent(QWheelEvent *e)
{
    if (durMs_ <= 0 || envMode_) return QWidget::wheelEvent(e);
    const QPoint d = e->angleDelta();
    if ((e->modifiers() & Qt::ShiftModifier) || std::abs(d.x()) > std::abs(d.y())) {
        // oldalra: egy görgetés a látható rész tizede
        const int steps = (std::abs(d.x()) > std::abs(d.y()) ? d.x() : d.y()) / 120;
        view0_ = viewStart() - steps * viewSpan() / 10;
        view0_ = viewStart();
        viewMoved();
    } else if (d.y() != 0) {
        zoomBy(std::pow(1.25, d.y() / 120.0), msAt(e->position().x()));
    }
    e->accept();
}

qint64 MarkerWave::firstAbove(double db) const
{
    if (peaks_.isEmpty() || durMs_ <= 0) return -1;
    const float thr = float(std::pow(10.0, db / 20.0));
    for (int i = 0; i < peaks_.size(); ++i)
        if (peaks_[i] >= thr) return qint64(i) * durMs_ / peaks_.size();
    return -1;
}

qint64 MarkerWave::lastAbove(double db) const
{
    if (peaks_.isEmpty() || durMs_ <= 0) return -1;
    const float thr = float(std::pow(10.0, db / 20.0));
    for (int i = int(peaks_.size()) - 1; i >= 0; --i)
        if (peaks_[i] >= thr) return std::min<qint64>(durMs_, qint64(i + 1) * durMs_ / peaks_.size());
    return -1;
}

// A jelölők fogantyúja felül van, egymás alatt három sorban, hogy közel állva se takarják egymást.
QPointF MarkerWave::markerPos(Marker m) const
{
    qint64 at = ms_[m];
    if (m == Outro && at <= 0) at = autoOutro_ > 0 ? autoOutro_ : durMs_;
    else if (m == CueOut && at <= 0) at = durMs_;
    else if (m == MixIn && at <= 0) at = ms_[CueIn];
    return {xOf(at), 9.0 + 14.0 * kMarkerRow(m)};
}

MarkerWave::Marker MarkerWave::hit(const QPointF &pos) const
{
    Marker best = None;
    double bestDist = 9.0;
    for (int m = 0; m < kMarkers; ++m) {
        if (!shown(m)) continue;
        const QPointF p = markerPos(Marker(m));
        // A fogantyú címkéje a vonaltól jobbra (az outróé és a cue outé balra) nyúlik.
        const QRectF label = (m == Outro || m == CueOut || m == HookIn) ? QRectF(p.x() - 78, p.y() - 8, 80, 16) : QRectF(p.x() - 2, p.y() - 8, 80, 16);
        if (label.contains(pos)) return Marker(m);
        const double d = std::abs(pos.x() - p.x());
        if (d < bestDist && pos.y() > kWaveTop - 2) { bestDist = d; best = Marker(m); }
    }
    return best;
}

void MarkerWave::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    const QRectF r = rect();
    p.fillRect(r, theme::c("#121418"));
    const double top = kWaveTop, bottom = r.height() - 18;
    const double mid = (top + bottom) / 2, half = (bottom - top) / 2;

    const qint64 cue = ms_[CueIn], intro = simple_ ? 0 : ms_[Intro];
    const qint64 outro = simple_ ? 0 : ms_[Outro] > 0 ? ms_[Outro] : autoOutro_;
    // Tartományok: a kezdőpont előtti rész sötét, az intro kék, az outro borostyán árnyalatú.
    if (durMs_ > 0) {
        if (cue > 0) p.fillRect(QRectF(0, top, xOf(cue), bottom - top), QColor(0, 0, 0, 110));
        if (intro > cue) p.fillRect(QRectF(xOf(cue), top, xOf(intro) - xOf(cue), bottom - top), QColor(92, 176, 255, 34));
        if (ms_[CueOut] > 0 && ms_[CueOut] < durMs_) p.fillRect(QRectF(xOf(ms_[CueOut]), top, r.width() - xOf(ms_[CueOut]), bottom - top), QColor(0, 0, 0, 110));
        if (ms_[MixIn] > cue) p.fillRect(QRectF(xOf(cue), top, xOf(ms_[MixIn]) - xOf(cue), bottom - top), QColor(45, 212, 191, 26));
        if (shown(HookIn) && ms_[HookOut] > ms_[HookIn])
            p.fillRect(QRectF(xOf(ms_[HookIn]), top, xOf(ms_[HookOut]) - xOf(ms_[HookIn]), bottom - top), QColor(244, 114, 182, 46));
        if (outro > 0 && outro < durMs_)
            p.fillRect(QRectF(xOf(outro), top, r.width() - xOf(outro), bottom - top), QColor(245, 165, 36, ms_[Outro] > 0 ? 40 : 18));
    }

    if (peaks_.isEmpty()) {
        p.setPen(theme::c("#6b7380"));
        p.drawText(QRectF(0, top, r.width(), bottom - top), Qt::AlignCenter,
                   durMs_ > 0 ? TR("Hullámforma készül…") : TR("A fájl nem olvasható"));
    } else {
        const int w = int(r.width());
        for (int x = 0; x < w; ++x) {
            const qint64 t0 = msAt(x), t1 = msAt(x + 1);
            const int a = int(t0 * peaks_.size() / std::max<qint64>(1, durMs_));
            const int b = std::max(a + 1, int(t1 * peaks_.size() / std::max<qint64>(1, durMs_)));
            float v = 0.f;
            for (int i = a; i < b && i < peaks_.size(); ++i) v = std::max(v, peaks_[i]);
            const qint64 t = msAt(x);
            QColor c("#8a93a0");
            if (t < cue) c = theme::c("#4a5160");
            else if (intro > cue && t < intro) c = theme::c("#7fb8ee");
            else if (outro > 0 && t >= outro) c = ms_[Outro] > 0 ? theme::c("#e0a84a") : theme::c("#a8946e");
            p.setPen(c);
            const double h = std::max(0.5, double(v) * half);
            p.drawLine(QPointF(x + 0.5, mid - h), QPointF(x + 0.5, mid + h));
        }
    }

    // Időskála
    QFont mono(theme::baseFamily());
    mono.setPixelSize(10);
    p.setFont(mono);
    if (durMs_ > 0) {
        static const qint64 steps[] = {10, 20, 50, 100, 200, 500, 1000, 2000, 5000, 10000, 15000, 30000, 60000, 120000, 300000, 600000};
        const qint64 span = viewSpan(), start = viewStart();
        qint64 step = steps[15];
        for (qint64 s : steps)
            if (double(s) / span * r.width() >= 70) { step = s; break; }
        const QString zoomText = zoomed() ? TR("×%1 · görgő: nagyítás · Shift+görgő: görgetés")
                                                .arg(i18n::locale().toString(double(durMs_) / span, 'f', 1))
                                          : QString();
        const double labelLimit = r.width() - 60 - (zoomText.isEmpty() ? 0 : QFontMetrics(mono).horizontalAdvance(zoomText) + 12);
        p.setPen(theme::c("#6b7380"));
        for (qint64 t = (start + step - 1) / step * step; t <= start + span; t += step) {
            const double x = xOf(t);
            p.drawLine(QPointF(x, bottom), QPointF(x, bottom + 4));
            QString text = QStringLiteral("%1:%2").arg(t / 60000).arg(t / 1000 % 60, 2, 10, QLatin1Char('0'));
            if (step < 100) text += QStringLiteral(".%1").arg(t % 1000, 3, 10, QLatin1Char('0'));
            else if (step < 1000) text += QStringLiteral(".%1").arg(t / 100 % 10);
            if (x < labelLimit) p.drawText(QPointF(x + 3, r.height() - 3), text);
        }
        if (!zoomText.isEmpty()) {
            p.setPen(theme::c("#9aa3ad"));
            p.drawText(QRectF(0, r.height() - 15, r.width() - 4, 14), Qt::AlignRight | Qt::AlignVCenter, zoomText);
        }
    }

    // Jelölők
    QFont label = font();
    label.setPixelSize(10);
    label.setWeight(QFont::DemiBold);
    p.setFont(label);
    for (int m = 0; m < kMarkers; ++m) {
        if (!shown(m)) continue;
        const bool unset = m != CueIn && m != HookIn && ms_[m] <= 0;
        if ((m == Intro || m == MixIn) && unset) continue;       // nincs megadva: nincs mit rajzolni
        const QPointF pos = markerPos(Marker(m));
        QColor c = kMarkerColorAt(m);
        if (unset) c.setAlpha(120);
        p.setPen(QPen(c, drag_ == m ? 2 : 1, unset ? Qt::DashLine : Qt::SolidLine));
        p.drawLine(QPointF(pos.x(), pos.y()), QPointF(pos.x(), bottom));
        const QString text = unset ? (m == CueOut ? TR("CUE OUT (a fájl vége)") : TR("OUTRO (auto)")) : i18n::text(kMarkerShort[m]);
        const double tw = QFontMetrics(label).horizontalAdvance(text) + 10;
        // A címke a vonaltól jobbra áll; az outróé (és ami a jobb szélen kilógna) balra.
        const bool leftSide = m == Outro || m == CueOut || (m == HookIn && pos.x() > tw) || pos.x() + tw > r.width();
        const QRectF box(leftSide ? pos.x() - tw : pos.x(), pos.y() - 7, tw, 14);
        p.setPen(Qt::NoPen);
        p.setBrush(c);
        p.drawRoundedRect(box, 2, 2);
        p.setPen(theme::onColor(c));
        p.drawText(box, Qt::AlignCenter, text);
    }

    // Hangerőgörbe
    if (durMs_ > 0 && (envMode_ || !env::isFlat(env_))) {
        p.setRenderHint(QPainter::Antialiasing);
        QPainterPath path;
        path.moveTo(0, envY(env::dbAt(env_, msAt(0))));
        for (const env::Point &pt : env_) path.lineTo(xOf(pt.ms), envY(pt.db));
        path.lineTo(r.width(), envY(env::dbAt(env_, msAt(r.width()))));
        p.setPen(QPen(envMode_ ? theme::c("#f7f7f7") : QColor(247, 247, 247, 150), envMode_ ? 2 : 1.5,
                      envMode_ ? Qt::SolidLine : Qt::DashLine));
        p.setBrush(Qt::NoBrush);
        p.drawPath(path);
        QFont f = font();
        f.setPixelSize(10);
        p.setFont(f);
        for (int i = 0; i < env_.size(); ++i) {
            const QPointF c = envPointPos(i);
            p.setPen(QPen(theme::c("#121418"), 1.5));
            p.setBrush(i == envDrag_ ? theme::amber : theme::c("#f7f7f7"));
            p.drawEllipse(c, envMode_ ? 5.5 : 3.5, envMode_ ? 5.5 : 3.5);
            if (envMode_) {
                p.setPen(i == envDrag_ ? theme::amber : theme::c("#f7f7f7"));
                const QString t = std::abs(env_[i].db) < 0.05 ? QStringLiteral("0 dB")
                                  : QStringLiteral("%1 dB").arg(i18n::locale().toString(env_[i].db, 'f', 1)).replace('-', QStringLiteral("−"));
                p.drawText(QPointF(c.x() + 8, c.y() - 7), t);
            }
        }
        p.setRenderHint(QPainter::Antialiasing, false);
    }

    if (playhead_ >= 0 && durMs_ > 0) {
        p.setPen(QPen(theme::c("#ffffff"), 1));
        p.drawLine(QPointF(xOf(playhead_), top - 4), QPointF(xOf(playhead_), bottom));
    }
}

void MarkerWave::setEnvelopeMode(bool on)
{
    envMode_ = on;
    envDrag_ = -1;
    drag_ = None;
    setCursor(on ? Qt::CrossCursor : Qt::ArrowCursor);
    update();
}

// dB-skála a hullámforma magasságában: 0 dB felül, −40 dB alul.
double MarkerWave::envY(double db) const
{
    const double top = kWaveTop, bottom = height() - 18;
    return top + std::clamp(-db / -env::kMinDb, 0.0, 1.0) * (bottom - top);
}

double MarkerWave::dbAtY(double y) const
{
    const double top = kWaveTop, bottom = height() - 18;
    return std::round(std::clamp((y - top) / std::max(1.0, bottom - top), 0.0, 1.0) * env::kMinDb * 2) / 2;
}

QPointF MarkerWave::envPointPos(int i) const { return {xOf(env_[i].ms), envY(env_[i].db)}; }

int MarkerWave::envPointAt(const QPointF &pos) const
{
    int best = -1;
    double bestD = 10.0;
    for (int i = 0; i < env_.size(); ++i) {
        const double d = std::hypot(envPointPos(i).x() - pos.x(), envPointPos(i).y() - pos.y());
        if (d < bestD) {
            bestD = d;
            best = i;
        }
    }
    return best;
}

void MarkerWave::mouseDoubleClickEvent(QMouseEvent *e)
{
    if (!envMode_) return QWidget::mouseDoubleClickEvent(e);
    const int i = envPointAt(e->position());
    if (i >= 0) {
        env_.remove(i);
        envDrag_ = -1;
        update();
        emit envelopeEdited();
    }
}

void MarkerWave::mousePressEvent(QMouseEvent *e)
{
    if (envMode_ && durMs_ > 0) {
        const QPointF pos = e->position();
        int i = envPointAt(pos);
        if (e->button() == Qt::RightButton) {
            if (i >= 0) {
                env_.remove(i);
                update();
                emit envelopeEdited();
            }
            return;
        }
        if (e->button() != Qt::LeftButton) return;
        if (i < 0) {
            if (pos.y() < 50 || env_.size() >= env::kMaxPoints) return;
            const qint64 ms = msAt(pos.x()) / 10 * 10;
            const env::Point pt{ms, env::dbAt(env_, ms)};
            env_.append(pt);
            env::normalize(env_);
            for (i = 0; i < env_.size(); ++i)
                if (env_[i].ms == pt.ms) break;
            emit envelopeEdited();
        }
        envDrag_ = i;
        envPress_ = pos;
        envMoved_ = false;
        update();
        return;
    }
    if (e->button() != Qt::LeftButton || durMs_ <= 0) return;
    drag_ = hit(e->position());
    if (drag_ == None) {
        emit seekRequested(msAt(e->position().x()));
    } else {
        if (drag_ == Outro && ms_[Outro] <= 0) dragFromMs_ = autoOutro_ > 0 ? autoOutro_ : durMs_;
        else if (drag_ == CueOut && ms_[CueOut] <= 0) dragFromMs_ = durMs_;
        else if (drag_ == MixIn && ms_[MixIn] <= 0) dragFromMs_ = ms_[CueIn];
        else dragFromMs_ = ms_[drag_];
        dragFromX_ = e->position().x();
    }
    update();
}

void MarkerWave::mouseMoveEvent(QMouseEvent *e)
{
    if (envMode_) {
        const QPointF pos = e->position();
        if (envDrag_ < 0 || !(e->buttons() & Qt::LeftButton)) {
            setCursor(envPointAt(pos) >= 0 ? Qt::SizeAllCursor : Qt::CrossCursor);
            return;
        }
        if (!envMoved_ && (pos - envPress_).manhattanLength() <= 3) return;
        envMoved_ = true;
        const qint64 lo = envDrag_ > 0 ? env_[envDrag_ - 1].ms + 100 : 0;
        const qint64 hi = envDrag_ + 1 < env_.size() ? env_[envDrag_ + 1].ms - 100 : durMs_;
        env_[envDrag_].ms = std::clamp<qint64>(msAt(pos.x()) / 10 * 10, lo, std::max(lo, hi));
        env_[envDrag_].db = dbAtY(pos.y());
        update();
        emit envelopeEdited();
        return;
    }
    if (drag_ == None) {
        setCursor(hit(e->position()) != None ? Qt::SizeHorCursor : Qt::ArrowCursor);
        return;
    }
    // Szabad húzás ezredmásodpercre; Shift: tizedannyit mozdul (finomhangolás). A jelölő onnan indul, ahol volt,
    // nem ugrik az egérhez.
    const double msPerPx = double(viewSpan()) / std::max(1, width());
    const double dx = e->position().x() - dragFromX_;
    const double factor = (e->modifiers() & Qt::ShiftModifier) ? 0.1 : 1.0;
    const qint64 t = std::clamp<qint64>(dragFromMs_ + std::llround(dx * msPerPx * factor), 0, durMs_);
    if (e->modifiers() & Qt::ShiftModifier) {
        // Shift lenyomásakor a viszonyítási pont a mostani hely: ne ugorjon.
        dragFromMs_ = t;
        dragFromX_ = e->position().x();
    }
    emit markerMoved(drag_, t);
}

void MarkerWave::mouseReleaseEvent(QMouseEvent *)
{
    envDrag_ = -1;
    drag_ = None;
    update();
}

// ================================================================ ablak

// A macOS-en a párbeszédablak teljes képernyője külön íróasztalt nyitna: ott a képernyőt kitöltő ablak.
#ifdef Q_OS_MACOS
static constexpr Qt::WindowState kFullState = Qt::WindowMaximized;
#else
static constexpr Qt::WindowState kFullState = Qt::WindowFullScreen;
#endif

ItemEditorDialog::ItemEditorDialog(Database *db, eter::Engine *engine, int itemId, QWidget *parent)
    : QDialog(parent), db_(db), engine_(engine), cancel_(std::make_shared<std::atomic<bool>>(false))
{
    item_ = db_->item(itemId);
    durMs_ = item_.durationMs;
    setWindowTitle(TR("Elem szerkesztése – %1").arg(item_.title));
    resize(920, 640);
    // A gombsor fölötti rész görgethető: a Mentés alacsony képernyőn és nyitott címkéknél is elérhető.
    auto *outer = new QVBoxLayout(this);
    outer->setContentsMargins(0, 0, 0, 14);
    outer->setSpacing(10);
    scroll_ = new QScrollArea;
    scroll_->setObjectName("itemScroll");
    scroll_->setWidgetResizable(true);
    scroll_->setFrameShape(QFrame::NoFrame);
    scroll_->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    scroll_->setFocusPolicy(Qt::NoFocus);
    auto *content = new QWidget;
    content->setObjectName("itemPage");
    content->installEventFilter(this);
    auto *root = new QVBoxLayout(content);
    root->setContentsMargins(18, 16, 18, 0);
    root->setSpacing(10);
    outer->addWidget(scroll_, 1);

    // ---- adatok: három fül (a hullámforma és a jelölők alatta mindig látszanak)
    auto *tabs = new QTabWidget;
    tabs->setObjectName("editorTabs");
    tabs->setDocumentMode(true);
    auto makePage = [tabs](const QString &title) {
        auto *w = new QWidget;
        auto *l = new QVBoxLayout(w);
        l->setContentsMargins(4, 12, 4, 6);
        l->setSpacing(10);
        tabs->addTab(w, title);
        return l;
    };
    QVBoxLayout *pageData = makePage(TR("Adatok"));
    QVBoxLayout *pageFlow = makePage(TR("Ütemezés és elemzés"));
    QVBoxLayout *pageTrans = makePage(TR("Átmenet"));
    root->addWidget(tabs);
    auto *top = new QHBoxLayout;
    top->setSpacing(18);
    auto *form1 = new QFormLayout;
    form1->setHorizontalSpacing(10);
    form1->setVerticalSpacing(8);
    title_ = new QLineEdit(item_.title);
    title_->setMaxLength(200);
    artist_ = new QLineEdit(item_.artist);
    artist_->setMaxLength(200);
    form1->addRow(TR("Cím"), title_);
    form1->addRow(TR("Előadó"), artist_);
    number_ = new QSpinBox;
    number_->setObjectName("itemNumber");
    number_->setRange(0, cartno::kMaxNumber);
    number_->setSpecialValueText(TR("nincs"));
    number_->setValue(item_.cartNo);
    number_->setAccessibleName(TR("Szám"));
    version_ = new QSpinBox;
    version_->setObjectName("itemVersion");
    version_->setRange(0, cartno::kMaxVersion);
    version_->setSpecialValueText(QStringLiteral("–"));
    version_->setValue(item_.version);
    version_->setAccessibleName(TR("Változat"));
    auto *nextNo = new QPushButton(TR("Következő szabad"));
    nextNo->setObjectName("itemNextNumber");
    nextNo->setAutoDefault(false);
    auto *noRow = new QHBoxLayout;
    noRow->addWidget(number_);
    noRow->addWidget(new QLabel(QStringLiteral("-")));
    noRow->addWidget(version_);
    noRow->addWidget(nextNo);
    noRow->addStretch(1);
    form1->addRow(TR("Szám"), noRow);
    connect(nextNo, &QPushButton::clicked, this, [this] {
        const int category = category_->currentData().toInt();
        QString kind;
        for (const Category &c : db_->itemCategories())
            if (c.id == category) kind = c.kind;
        const int no = db_->nextCartNo(kind, category);
        if (!no) {
            status_->setText(TR("A tartomány betelt."));
            return;
        }
        number_->setValue(no);
        version_->setValue(1);
    });
    auto *form2 = new QFormLayout;
    form2->setHorizontalSpacing(10);
    form2->setVerticalSpacing(8);
    QString album;
    int year = 0;
    db_->itemExtra(itemId, &album, &year);
    album_ = new QLineEdit(album);
    album_->setMaxLength(200);
    year_ = new QSpinBox;
    year_->setRange(0, 2100);
    year_->setSpecialValueText(TR("nincs"));
    year_->setValue(year);
    year_->setFixedWidth(90);
    category_ = new QComboBox;
    category_->setIconSize(QSize(12, 12));
    for (const Category &c : db_->itemCategories())
        category_->addItem(swatchIcon(QColor(c.color)),
                           c.name.compare(kindLabel(c.kind), Qt::CaseInsensitive) == 0 ? c.label()   // „Zene · Zene” helyett csak „Zene”
                                                                                      : QStringLiteral("%1 · %2").arg(c.label(), kindLabel(c.kind)),
                           c.id);
    category_->setCurrentIndex(std::max(0, category_->findData(item_.categoryId)));
    auto *yearRow = new QHBoxLayout;
    yearRow->addWidget(year_);
    yearRow->addSpacing(10);
    yearRow->addWidget(new QLabel(TR("Kategória")));
    yearRow->addWidget(category_, 1);
    {
        // További kategóriák: az elem ezekben is megjelenik (ütemező, szűrők), a fő kategória a fenti.
        extraCats_ = new QToolButton;
        extraCats_->setObjectName("extraCategories");
        extraCats_->setPopupMode(QToolButton::InstantPopup);
        extraCats_->setToolTip(TR("További kategóriák: az elem ezekben is szerepel (ütemező, hangtár-szűrő, webes kérések)"));
        auto *menu = new QMenu(extraCats_);
        for (const Category &c : db_->itemCategories()) {
            QAction *a = menu->addAction(swatchIcon(QColor(c.color)), c.label());
            a->setCheckable(true);
            a->setData(c.id);
            a->setChecked(item_.extraCategories.contains(c.id));
            connect(a, &QAction::toggled, this, [this] {
                updateExtraCatsText();
                markDirty();
            });
        }
        extraCats_->setMenu(menu);
        yearRow->addWidget(extraCats_);
        updateExtraCatsText();
    }
    genre_ = new QLineEdit(item_.genre);
    genre_->setMaxLength(80);
    genre_->setPlaceholderText(TR("pl. Pop, Rock, Dance"));
    genre_->setToolTip(TR("Szabad szöveg; több műfaj vesszővel, pontosvesszővel vagy perjellel elválasztva. Az ütemező szabálya (Ütemező → Azonos műfaj egymás után) ezt figyeli: egyetlen közös műfaj is számít."));
    {
        auto *comp = new GenreCompleter(db_->genres(), genre_);
        genre_->setCompleter(comp);
    }
    form2->addRow(TR("Album"), album_);
    form2->addRow(TR("Műfaj"), genre_);
    form2->addRow(TR("Év"), yearRow);
    top->addLayout(form1, 1);
    top->addLayout(form2, 1);
    if (!db_->remoteHook) {                     // a távoli szerkesztő másolatából a borító nem jutna el a playoutra
        coverBtn_ = new QToolButton;
        coverBtn_->setObjectName("itemCover");
        coverBtn_->setFixedSize(104, 104);
        coverBtn_->setIconSize(QSize(96, 96));
        coverBtn_->setPopupMode(QToolButton::InstantPopup);
        coverBtn_->setToolTip(TR("Az elem borítója az Éterben (a hangfájl nem változik)"));
        coverBtn_->setAccessibleName(TR("Borító"));
        auto *menu = new QMenu(coverBtn_);
        menu->addAction(TR("Képfájl…"), this, [this] {
            const QString f = QFileDialog::getOpenFileName(this, TR("Borító"), QFileInfo(item_.path).absolutePath(), TR("Képek") + QStringLiteral(" (*.jpg *.jpeg *.png *.webp *.bmp)"));
            if (f.isEmpty()) return;
            const QByteArray jpg = cover::toJpeg(QImage(f));
            if (jpg.isEmpty()) status_->setText(TR("A kép nem olvasható: %1").arg(QFileInfo(f).fileName()));
            else setCover(jpg);
        });
        QAction *fromTag = menu->addAction(TR("A hangfájl címkéjéből"), this, [this] {
            eter::FileTags tags;
            QImage img;
            if (eter::readFileTags(item_.path.toStdString(), tags, true) && !tags.cover.empty()) img.loadFromData(tags.cover.data(), int(tags.cover.size()));
            const QByteArray jpg = cover::toJpeg(img);
            if (jpg.isEmpty()) status_->setText(TR("A hangfájlban nincs borító."));
            else setCover(jpg);
        });
        fromTag->setEnabled(item_.hasAudioFile());
        QAction *drop = menu->addAction(TR("Borító törlése"), this, [this] { setCover({}); });
        connect(menu, &QMenu::aboutToShow, drop, [this, drop] { drop->setEnabled(!cover_.isEmpty()); });
        coverBtn_->setMenu(menu);
        top->addWidget(coverBtn_, 0, Qt::AlignTop);
        setCover(db_->itemCover(itemId));
        coverChanged_ = false;
    }
    pageData->addLayout(top);
    {
        auto *cf = new QFormLayout;
        cf->setHorizontalSpacing(10);
        comment_ = new QLineEdit(item_.comment);
        comment_->setObjectName("itemComment");
        comment_->setMaxLength(1000);
        comment_->setPlaceholderText(TR("szabad szöveg, például: csak élő műsorban"));
        auto *find = new QPushButton(TR("Adatok keresése…"));
        find->setObjectName("itemSearchData");
        find->setAutoDefault(false);
        find->setToolTip(TR("Cím, előadó, album és év keresése a MusicBrainzben és (kulccsal) a Discogsban"));
        connect(find, &QPushButton::clicked, this, &ItemEditorDialog::searchData);
        auto *cr = new QHBoxLayout;
        cr->setSpacing(12);
        cr->addWidget(comment_, 1);
        cr->addWidget(find);
        cf->addRow(TR("Megjegyzés"), cr);
        pageData->addLayout(cf);
    }
    {
        // A fájl címkéi (ID3 stb.): csak olvasható nézet a borítóval; az átvett értékek az űrlapba kerülnek, a Mentés írja
        // őket az adatbázisba. A hangfájlhoz az Éter nem nyúl. Kinyitáskor olvassa be (hálózati meghajtón lassú lehet).
        auto *box = new QGroupBox(TR("A fájl címkéi (csak olvasható)"));
        box->setCheckable(true);
        box->setChecked(false);
        auto *boxLay = new QVBoxLayout(box);
        auto *body = new QWidget;
        auto *bodyLay = new QVBoxLayout(body);
        bodyLay->setContentsMargins(0, 0, 0, 0);
        auto *head = new QHBoxLayout;
        auto *tagInfo = new QLabel;
        tagInfo->setObjectName("small");
        auto *takeBtn = new QPushButton(TR("Kijelöltek átvétele"));
        takeBtn->setToolTip(TR("A kipipált címkék értéke bekerül a fenti mezőkbe (a Mentés gomb írja az adatbázisba)."));
        auto *rereadBtn = new QPushButton(TR("Újraolvasás"));
        head->addWidget(tagInfo, 1);
        head->addWidget(takeBtn);
        head->addWidget(rereadBtn);
        bodyLay->addLayout(head);
        auto *mid = new QHBoxLayout;
        auto *cover = new QLabel;
        cover->setFixedSize(120, 120);
        cover->setAlignment(Qt::AlignCenter);
        cover->setWordWrap(true);
        cover->setFrameShape(QFrame::StyledPanel);
        cover->setObjectName("small");
        auto *table = new QTableWidget(0, 4);
        table->setHorizontalHeaderLabels({QString(), TR("Címke"), TR("A fájlban"), TR("Az űrlapon")});
        table->verticalHeader()->setVisible(false);
        table->horizontalHeader()->setStretchLastSection(true);
        table->horizontalHeader()->setSectionResizeMode(2, QHeaderView::Stretch);
        table->setColumnWidth(0, 28);
        table->setColumnWidth(1, 130);
        table->setEditTriggers(QAbstractItemView::NoEditTriggers);
        table->setSelectionMode(QAbstractItemView::NoSelection);
        table->setFixedHeight(250);
        mid->addWidget(cover, 0, Qt::AlignTop);
        mid->addWidget(table, 1);
        bodyLay->addLayout(mid);
        body->setVisible(false);
        boxLay->addWidget(body);
        pageData->addWidget(box);
        auto tags = std::make_shared<eter::FileTags>();
        auto load = [this, tags, tagInfo, cover, table] {
            table->setRowCount(0);
            cover->clear();
            cover->setText(TR("nincs borító"));
            if (item_.path.contains(QStringLiteral("://")) || !eter::readFileTags(item_.path.toStdString(), *tags, true)) {
                tagInfo->setText(TR("A fájl címkéi nem olvashatók."));
                return;
            }
            QPixmap pm;
            if (!tags->cover.empty() && pm.loadFromData(tags->cover.data(), static_cast<uint>(tags->cover.size()))) {
                cover->setText(QString());
                cover->setPixmap(pm.scaled(cover->size() - QSize(4, 4), Qt::KeepAspectRatio, Qt::SmoothTransformation));
                cover->setToolTip(QStringLiteral("%1 × %2 · %3").arg(pm.width()).arg(pm.height()).arg(QString::fromStdString(tags->coverFormat)));
            }
            tagInfo->setText(TR("Formátum: %1 · %2 címke").arg(QString::fromStdString(tags->format)).arg(tags->all.size()));
            // 1 cím, 2 előadó, 3 album, 4 év, 5 műfaj, 6 BPM, 7 hangnem
            QSet<int> used;
            for (const auto &kv : tags->all) {
                const QString key = QString::fromStdString(kv.first).toLower();
                const QString val = QString::fromStdString(kv.second);
                int field = 0;
                QString form;
                if (key == QLatin1String("title")) { field = 1; form = title_->text(); }
                else if (key == QLatin1String("artist")) { field = 2; form = artist_->text(); }
                else if (key == QLatin1String("album")) { field = 3; form = album_->text(); }
                else if (key == QLatin1String("date") || key == QLatin1String("year") || key == QLatin1String("tdrc")) { field = 4; form = year_->value() ? QString::number(year_->value()) : QString(); }
                else if (key == QLatin1String("genre")) { field = 5; form = genre_->text(); }
                else if (key == QLatin1String("tbpm") || key == QLatin1String("bpm")) { field = 6; form = bpm_->value() > 0 ? QString::number(bpm_->value(), 'f', 1) : QString(); }
                else if (key == QLatin1String("tkey") || key == QLatin1String("initialkey") || key == QLatin1String("key")) { field = 7; form = key_->currentData().toInt() ? mkey::display(key_->currentData().toInt()) : QString(); }
                if (field && used.contains(field)) field = 0;
                if (field) used.insert(field);
                const int row = table->rowCount();
                table->insertRow(row);
                auto *chk = new QTableWidgetItem;
                if (field) {
                    bool differs = form.trimmed() != val.trimmed();
                    if (field == 4) differs = tags->year > 0 && tags->year != year_->value();
                    if (field == 6) differs = mkey::parseBpm(val) > 0 && qAbs(mkey::parseBpm(val) - bpm_->value()) > 0.05;
                    if (field == 7) differs = mkey::parse(val) > 0 && mkey::parse(val) != key_->currentData().toInt();
                    chk->setFlags(Qt::ItemIsUserCheckable | Qt::ItemIsEnabled);
                    chk->setCheckState(differs ? Qt::Checked : Qt::Unchecked);
                    chk->setData(Qt::UserRole, field);
                } else {
                    chk->setFlags(Qt::ItemIsEnabled);
                }
                table->setItem(row, 0, chk);
                table->setItem(row, 1, new QTableWidgetItem(QString::fromStdString(kv.first)));
                auto *v = new QTableWidgetItem(val.simplified().left(300));
                v->setToolTip(val.left(2000));
                table->setItem(row, 2, v);
                table->setItem(row, 3, new QTableWidgetItem(field ? (form.isEmpty() ? QStringLiteral("–") : form) : QString()));
            }
        };
        connect(box, &QGroupBox::toggled, this, [this, body, tags, load](bool on) {
            body->setVisible(on);
            if (on && !tags->ok) load();
            // Az elrendezés most változik: a kért magasság csak a frissítése után igaz.
            QTimer::singleShot(0, this, [this, on] { fitHeight(on); });
        });
        connect(rereadBtn, &QPushButton::clicked, this, [load] { load(); });
        connect(takeBtn, &QPushButton::clicked, this, [this, tags, table] {
            bool any = false;
            for (int r = 0; r < table->rowCount(); ++r) {
                const QTableWidgetItem *c = table->item(r, 0);
                if (!c || c->checkState() != Qt::Checked || !c->data(Qt::UserRole).isValid()) continue;
                switch (c->data(Qt::UserRole).toInt()) {
                case 1: title_->setText(QString::fromStdString(tags->title)); break;
                case 2: artist_->setText(QString::fromStdString(tags->artist)); break;
                case 3: album_->setText(QString::fromStdString(tags->album)); break;
                case 4: year_->setValue(tags->year); break;
                case 5: genre_->setText(QString::fromStdString(tags->genre).simplified().left(80)); break;
                case 6: bpm_->setValue(mkey::parseBpm(QString::fromStdString(tags->bpm))); break;
                case 7: key_->setCurrentIndex(std::max(0, key_->findData(mkey::parse(QString::fromStdString(tags->key))))); break;
                }
                any = true;
            }
            if (any) markDirty();
        });
    }
    pageData->addStretch(1);

    // Az ütemező szabályaihoz: energia, tempó, napszakok.
    auto *flow = new QHBoxLayout;
    flow->setSpacing(8);
    energy_ = new QComboBox;
    for (int e = 0; e <= 5; ++e) energy_->addItem(Scheduler::energyName(e), e);
    energy_->setCurrentIndex(std::clamp(item_.energy, 0, 5));
    energy_->setToolTip(TR("Az ütemező szabályaihoz: például ne jöjjön két lassú szám egymás után"));
    bpm_ = new QDoubleSpinBox;
    bpm_->setRange(0, 250);
    bpm_->setDecimals(1);
    bpm_->setSpecialValueText(TR("nem ismert"));
    bpm_->setSuffix(TR(" BPM"));
    bpm_->setValue(item_.bpm);
    bpm_->setFixedWidth(120);
    bpmEstimate_ = new QPushButton(TR("Becslés"));
    bpmEstimate_->setToolTip(TR("A tempó becslése a hangfájlból"));
    bpmTap_ = new QPushButton(TR("Ütem"));
    bpmTap_->setToolTip(TR("Kattints az ütemre (legalább négyszer): a tempó a kattintások üteméből jön"));
    flow->addWidget(new QLabel(TR("Energia")));
    flow->addWidget(energy_);
    flow->addSpacing(10);
    flow->addWidget(new QLabel(TR("Tempó")));
    flow->addWidget(bpm_);
    flow->addWidget(bpmEstimate_);
    flow->addWidget(bpmTap_);
    flow->addSpacing(10);
    key_ = new QComboBox;
    key_->addItem(TR("nem ismert"), 0);
    for (int n = 1; n <= 12; ++n)
        for (bool minor : {true, false}) {
            int k = 0;
            for (int c = 1; c <= 24; ++c)
                if (mkey::camelotNumber(c) == n && mkey::isMinor(c) == minor) k = c;
            const QString other = mkey::name(k, !mkey::camelotNotation());
            key_->addItem(mkey::display(k) + QStringLiteral("  ·  ") + other, k);
        }
    key_->setCurrentIndex(std::max(0, key_->findData(item_.musicKey)));
    key_->setToolTip(TR("Hangnem (Camelot-kerék): az ütemező szabályaihoz, hogy egymáshoz illő hangnemű számok kövessék egymást"));
    keyEstimate_ = new QPushButton(TR("Becslés"));
    keyEstimate_->setToolTip(TR("A hangnem becslése a hangfájlból"));
    flow->addWidget(new QLabel(TR("Hangnem")));
    flow->addWidget(key_);
    flow->addWidget(keyEstimate_);
    flow->addStretch(1);
    pageFlow->addLayout(flow);
    // Rotáció: az elem saját ismétlési ideje.
    {
        auto *rot = new QHBoxLayout;
        rot->setSpacing(8);
        rest_ = new QSpinBox;
        rest_->setObjectName("itemRest");
        rest_->setRange(0, 8760);
        rest_->setSpecialValueText(TR("az általános szabály"));
        rest_->setSuffix(TR(" óra"));
        rest_->setValue(item_.restHours);
        rest_->setToolTip(TR("Legalább ennyi idő teljen el két lejátszása között, ha ez több az ütemező általános szabályánál. "
                             "Például 24: naponta legfeljebb egyszer; 168: hetente. Ha a kategóriában nincs más választható elem, az ütemező ettől is eltér."));
        auto *rotLabel = new QLabel(TR("Rotáció: két lejátszás között legalább"));
        rotLabel->setBuddy(rest_);
        rot->addWidget(rotLabel);
        rot->addWidget(rest_);
        rot->addStretch(1);
        pageFlow->addLayout(rot);
        // Érvényesség: ezen kívül az ütemező, a kitöltés és a reklámtervező nem választja.
        auto *val = new QHBoxLayout;
        val->setSpacing(8);
        val->addWidget(new QLabel(TR("Érvényes")));
        auto mk = [&](const QString &text, const char *name, int day, QCheckBox *&box, QDateEdit *&edit) {
            box = new QCheckBox(text);
            box->setObjectName(QLatin1String(name));
            box->setChecked(day > 0);
            edit = new QDateEdit(day ? QDate(day / 10000, day / 100 % 100, day % 100) : eter::now().date());
            edit->setCalendarPopup(true);
            edit->setDisplayFormat(TR("yyyy. MM. dd."));
            edit->setAccessibleName(text);
            edit->setEnabled(day > 0);
            connect(box, &QCheckBox::toggled, edit, &QWidget::setEnabled);
            val->addWidget(box);
            val->addWidget(edit);
        };
        mk(TR("ettől:"), "validFrom", item_.validFrom, fromOn_, from_);
        mk(TR("eddig:"), "validUntil", item_.validUntil, untilOn_, until_);
        val->addStretch(1);
        for (QCheckBox *b : {fromOn_, untilOn_})
            b->setToolTip(TR("Az érvényességén kívül az ütemező, a kitöltés és a reklámok tervezése nem választja; ami már a playlistben van, az szól."));
        pageFlow->addLayout(val);
    }
    flow = new QHBoxLayout;
    flow->setSpacing(8);
    vocal_ = new QComboBox;
    for (int v : {vocal::Unknown, vocal::Male, vocal::Female, vocal::Group, vocal::Mixed, vocal::Instrumental})
        vocal_->addItem(v == vocal::Unknown ? vocal::name(v) : vocal::name(v) + QStringLiteral("  ·  ") + vocal::letter(v), v);
    vocal_->setCurrentIndex(std::max(0, vocal_->findData(item_.vocal)));
    vocal_->setToolTip(TR("Az ütemező „azonos ének egymás után legfeljebb” szabályához. A vegyes a férfi–női duett; a nem "
                          "ismert és az instrumentális nem számít bele a sorozatba."));
    auto *vocalLabel = new QLabel(TR("Ének"));
    vocalLabel->setBuddy(vocal_);
    flow->addWidget(vocalLabel);
    flow->addWidget(vocal_);
    flow->addSpacing(10);
    flow->addWidget(new QLabel(TR("Napszak")));
    for (int p = 0; p < Scheduler::kDayparts; ++p) {
        dayparts_[p] = new QCheckBox(Scheduler::daypartName(p));
        dayparts_[p]->setChecked(item_.dayparts & (1 << p));
        dayparts_[p]->setToolTip(TR("Az ütemező csak a bejelölt napszakokban teszi be; ha egyik sincs bejelölve, bármikor"));
        flow->addWidget(dayparts_[p]);
    }
    flow->addStretch(1);
    pageFlow->addLayout(flow);
    pageFlow->addStretch(1);
    // Kilépés a következő elemre: sweeper, jingle a következő szám intróján (korai átúsztatás).
    flow = new QHBoxLayout;
    flow->setSpacing(8);
    {
        const ClockTrans cat = categoryTrans(db_, item_.categoryId);
        const QString catText = cat.out == QLatin1String("intro") ? TR("a következő szám intrójára")
                              : cat.out == QLatin1String("after") ? TR("utána, átfedés nélkül") : TR("automatikus");
        transOut_ = new TransOutEdit(TR("A kategória szerint (%1)").arg(catText));
    }
    transOut_->setTrans(item_.trans);
    auto *transLabel = new QLabel(TR("Utána"));
    transLabel->setToolTip(TR("Hogyan jön a következő elem ez után az elem után"));
    flow->addWidget(transLabel);
    flow->addWidget(transOut_, 1);
    pageTrans->addLayout(flow);
    {
        auto *er = new QHBoxLayout;
        er->setSpacing(8);
        ending_ = new QComboBox;
        ending_->setObjectName("itemEnding");
        ending_->addItem(TR("automatikus (a hullámformából)"), 0);
        ending_->addItem(TR("kiúszó"), 1);
        ending_->addItem(TR("hirtelen"), 2);
        ending_->setCurrentIndex(std::clamp(item_.ending, 0, 2));
        ending_->setToolTip(TR("A szám befejezése. Az automatikus mix ezt használja a hullámformából felismert helyett: kiúszó végnél a "
                               "következő korábban, a halkulásra indul, hirtelen végnél szorosan a végére."));
        auto *el = new QLabel(TR("Befejezés"));
        el->setBuddy(ending_);
        er->addWidget(el);
        er->addWidget(ending_);
        noStretch_ = new QCheckBox(TR("Időnyújtás tiltva ennél az elemnél"));
        noStretch_->setObjectName("itemNoStretch");
        noStretch_->setToolTip(TR("A fix pontok előtti időnyújtás (Ütemező → Szabályok) ezt a számot nem gyorsítja és nem lassítja. Például élő felvételhez."));
        noStretch_->setChecked(item_.trans.noStretch);
        noStretch_->setVisible(item_.kind == QLatin1String("music") || item_.kind.isEmpty());
        er->addSpacing(14);
        er->addWidget(noStretch_);
        er->addStretch(1);
        pageTrans->addLayout(er);
    }
    info_ = new QLabel;
    info_->setObjectName("small");
    info_->setTextInteractionFlags(Qt::TextSelectableByMouse);
    pageTrans->addWidget(info_);
    pageTrans->addStretch(1);

    // ---- jelölőpontok
    auto *markCaption = new QLabel(TR("JELÖLŐPONTOK"));
    markCaption->setObjectName("caption");
    root->addSpacing(4);
    {
        auto *an = new QPushButton(TR("Elemzés most…"));
        an->setObjectName("itemAnalyzeNow");
        an->setAutoDefault(false);
        an->setToolTip(TR("Ennek az elemnek a hangerejét, jelölőpontjait, tempóját és hangnemét rögtön újraméri, a háttérelemzés előtt"));
        an->setEnabled(item_.hasAudioFile());
        connect(an, &QPushButton::clicked, this, &ItemEditorDialog::analyzeNow);
        auto *cr = new QHBoxLayout;
        cr->addWidget(markCaption, 1);
        cr->addWidget(an);
        root->addLayout(cr);
    }
    wave_ = new MarkerWave;
    wave_->setFocusPolicy(Qt::ClickFocus);   // Enter a jelölő idejéből ide tér vissza: a nyilak újra léptetnek
    wave_->setDuration(durMs_);
    wave_->setAccessibleName(TR("Hullámforma a jelölőpontokkal"));
    wave_->setEnvelope(env::fromString(item_.volumeEnv));
    connect(wave_, &MarkerWave::envelopeEdited, this, [this] {
        // Előhallgatás közben azonnal hallható.
        if (playing_) engine_->source(eter::Engine::Pfl).setEnvelope(env::toSource(wave_->envelope(), eter::kRate));
        markDirty();
    });
    root->addWidget(wave_, 1);
    root->addWidget(wave_->makeScrollBar(this));

    auto *transport = new QHBoxLayout;
    play_ = new QPushButton(TR("▶  Előhallgatás"));
    play_->setMinimumWidth(140);
    play_->setToolTip(TR("Lejátszás az előhallgatás kimenetén a hullámformán kijelölt ponttól (vagy a cue in-től) · Szóköz"));
    pos_ = new QLabel;
    QFont mono(theme::baseFamily());
    mono.setPixelSize(13);
    pos_->setFont(mono);
    // Kattintás a hullámformán: alapból csak kijelöli a pontot (a lejátszás a gombbal vagy Szóközzel indul onnan).
    clickPlays_ = new QCheckBox(TR("Kattintásra lejátszik"));
    clickPlays_->setToolTip(TR("Bekapcsolva a hullámformára kattintás rögtön onnan játssza le az elemet; kikapcsolva csak "
                               "kijelöli a pontot (lejátszás közben odaugrik)."));
    clickPlays_->setChecked(QSettings().value("editor/clickPlays", false).toBool());
    connect(clickPlays_, &QCheckBox::toggled, this, [](bool on) { QSettings().setValue("editor/clickPlays", on); });
    // Keskeny ablakban „…”-ra rövidül (különben a hosszabb fordításoknál az ablak szélesebb lenne a képernyőnél).
    auto *hint = new ElideLabel(TR("A jelölők a címkéjüknél vagy a vonaluknál fogva húzhatók · kattintás a hullámformán: a pont kijelölése · Szóköz: lejátszás · 1–7, ← →: jelölők"));
    hint->setToolTip(TR("Billentyűk a jelölőkhöz:\n1–7: cue in, intró vége, outro, cue out, mix in, hook eleje, hook vége kiválasztása\n← →: ±0,1 mp · Shift: ±1 mp · Alt: ±10 ms\nHúzás: ezredmásodpercre · Shift + húzás: tizedannyit mozdul\nGörgő: nagyítás a mutató körül · Shift + görgő: görgetés · + / − / 0: nagyítás, kicsinyítés, teljes\nEnter: pontos idő begépelése (1:23.456 vagy 83.456)\nP: meghallgatás a jelölő előtt 3 mp-cel\nM: a jelölő a lejátszási pozícióhoz (vagy a kijelölt ponthoz)\nSzóköz: előhallgatás indítása / leállítása"));
    hint->setObjectName("small");
    envBtn_ = new QPushButton(TR("Hangerőgörbe"));
    envBtn_->setCheckable(true);
    envBtn_->setToolTip(TR("A hangerő szerkesztése a hullámformán: kattintásra pont kerül a görbére, húzással állítható "
                           "(fel-le a szint, oldalra az idő), jobb gombbal vagy dupla kattintással törölhető. Bárhol szól az "
                           "elem, így szól."));
    envClear_ = new QPushButton(TR("Görbe törlése"));
    envClear_->setToolTip(TR("Végig eredeti hangerő"));
    transport->addWidget(play_);
    transport->addWidget(pos_);
    transport->addSpacing(12);
    transport->addWidget(clickPlays_);
    transport->addSpacing(12);
    transport->addWidget(envBtn_);
    transport->addWidget(envClear_);
    transport->addSpacing(12);
    // Nagyítás a kijelölt jelölő körül (görgővel a mutató körül), és a csend levágása egy gombbal.
    auto *zoomOut = new QPushButton(QStringLiteral("−"));
    auto *zoomIn = new QPushButton(QStringLiteral("+"));
    auto *zoomFit = new QPushButton(TR("Teljes"));
    for (QPushButton *b : {zoomOut, zoomIn}) b->setFixedWidth(34);
    zoomIn->setToolTip(TR("Nagyítás a kijelölt jelölő körül (+ billentyű; görgővel a mutató körül)"));
    zoomOut->setToolTip(TR("Kicsinyítés (− billentyű)"));
    zoomFit->setToolTip(TR("Az egész elem látszik (0 billentyű)"));
    zoomIn->setAccessibleName(TR("Nagyítás"));
    zoomOut->setAccessibleName(TR("Kicsinyítés"));
    auto *trim = new QPushButton(TR("Csend levágása"));
    trim->setObjectName("trimSilence");
    trim->setToolTip(TR("A kezdőpont az első hangra kerül (a kezdőpont küszöbe szerint, Beállítások → Mix); nem zenei "
                        "elemnél az outro is a hallható végére, hogy a következő elem rögtön utána induljon."));
    transport->addWidget(zoomOut);
    transport->addWidget(zoomIn);
    transport->addWidget(zoomFit);
    transport->addSpacing(12);
    transport->addWidget(trim);
    transport->addStretch(1);
    auto zoomAtMarker = [this](double f) {
        qint64 at = markerMs(currentMarker_);
        if (currentMarker_ == MarkerWave::Outro && at <= 0) at = item_.mixOutMs;
        wave_->zoomBy(f, at);
    };
    connect(zoomIn, &QPushButton::clicked, this, [zoomAtMarker] { zoomAtMarker(2.0); });
    connect(zoomOut, &QPushButton::clicked, this, [zoomAtMarker] { zoomAtMarker(0.5); });
    connect(zoomFit, &QPushButton::clicked, this, [this] { wave_->resetZoom(); });
    connect(trim, &QPushButton::clicked, this, &ItemEditorDialog::trimSilence);
    transport->addWidget(hint, 1);
    connect(envBtn_, &QPushButton::toggled, this, [this, hint](bool on) {
        setEnvelopeEditing(on);
        hint->setText(on ? TR("Kattints a hullámformára: új pont a görbén · húzd: szint és idő · jobb gomb vagy dupla kattintás: törlés")
                         : TR("A jelölők a címkéjüknél vagy a vonaluknál fogva húzhatók · kattintás a hullámformán: lejátszás onnan"));
    });
    connect(envClear_, &QPushButton::clicked, this, [this] {
        wave_->setEnvelope({});
        emit wave_->envelopeEdited();
    });
    root->addLayout(transport);

    auto *grid = new QGridLayout;
    grid->setHorizontalSpacing(8);
    grid->setVerticalSpacing(8);
    hooks_ = item_.kind.isEmpty() || item_.kind == QLatin1String("music");
    wave_->setHooks(hooks_);
    const QString names[7] = {TR("Kezdőpont"), TR("Intro vége"), TR("Outro kezdete"), TR("Cue out"), TR("Mix in"), TR("Hook eleje"), TR("Hook vége")};
    const QString tips[7] = {
        TR("Innen indul az elem lejátszása (az eleji csend vagy felvezetés átugrása)"),
        TR("Az intro vége, vagyis az ének kezdete; a lejátszó eddig visszaszámlál"),
        TR("Az outro kezdete: itt indul a következő elem (mix pont). Üresen hagyva a program találja meg. Rövid elemnél (jingle, "
           "voice track) korai outro kezdet: az elem a következő szám intrója fölé ér, és az elejét nem kell végigvárni."),
        TR("Itt hallgat el az elem: ami utána van, nem szól (a fájl vége helyett). Üresen a fájl vége."),
        TR("Ez a pont illeszkedik az előző elem outro kezdetéhez; az elem a kezdőpontjától ennyivel korábban indul, így a halk vagy "
           "felúszó kezdetű számok mélyebben, az előző szám vége alatt szólnak be. Üresen a kezdőpont."),
        TR("A szám legjellemzőbb részlete (hook): innen szól a hook-ajánlóban (Ütemező → Óraséma → Hook-ajánló). A szám lejátszását nem érinti."),
        TR("A hook-ajánlóban eddig szól a részlet, rövid kiúszással. Üresen a számnak nincs megjelölt hookja.")};
    const QString specials[7] = {QString(), TR("nincs"), TR("automatikus"), TR("a fájl vége"), TR("a kezdőpont"), QString(), TR("nincs")};
    const qint64 values[7] = {item_.cueInMs, item_.introMs, item_.userMixOutMs, item_.cueOutMs, item_.mixInMs, item_.hookInMs, item_.hookOutMs};
    // Az intró hossza a kezdőponttól (az „Intro vége” mező pozíció a fájl elejétől).
    auto *introExtra = new QHBoxLayout;
    introExtra->setSpacing(8);
    introLen_ = new QLabel;
    introLen_->setObjectName("small");
    introLen_->setToolTip(TR("Ennyi ideig szól a zene az ének előtt, a kezdőponttól számítva (ezt mutatja a playlist is)."));
    introExtra->addWidget(introLen_);
    introExtra->addStretch(1);
    grid->addLayout(introExtra, 2, 6);
    if (hooks_) {
        auto *hookExtra = new QHBoxLayout;
        hookExtra->setSpacing(8);
        hookSuggest_ = new QPushButton(TR("Hook keresése"));
        hookSuggest_->setObjectName("hookSuggest");
        hookSuggest_->setToolTip(TR("Megkeresi a szám leghangosabb, jellemzően a refrénre eső részét, és oda teszi a hook elejét és végét. Csak javaslat: érdemes meghallgatni."));
        connect(hookSuggest_, &QPushButton::clicked, this, &ItemEditorDialog::suggestHook);
        auto *hookPlay = new QPushButton(TR("▶ Hook"));
        hookPlay->setObjectName("hookPlay");
        hookPlay->setToolTip(TR("A hook meghallgatása az elejétől a végéig"));
        connect(hookPlay, &QPushButton::clicked, this, [this] {
            const qint64 in = markerMs(MarkerWave::HookIn), out = markerMs(MarkerWave::HookOut);
            if (out > in) playFrom(in, out);
            else status_->setText(TR("Még nincs megjelölt hook."));
        });
        hookLen_ = new QLabel;
        hookLen_->setObjectName("small");
        hookExtra->addWidget(hookSuggest_);
        hookExtra->addWidget(hookPlay);
        hookExtra->addStretch(1);
        grid->addLayout(hookExtra, 5, 6);
        grid->addWidget(hookLen_, 6, 6);
    }
    for (int m = 0; m < MarkerWave::kMarkers; ++m) {
        auto *dot = new QLabel;
        dot->setFixedSize(12, 12);
        theme::rawCss(dot);
        dot->setStyleSheet(QStringLiteral("background: %1; border-radius: 3px;").arg(kMarkerColorAt(m).name()));
        auto *name = new QLabel(names[m]);
        name->setToolTip(tips[m]);
        spin_[m] = new TimeSpin;
        spin_[m]->setDecimals(3);                 // 1 ms pontosság (a nyilak 10 ms-ot léptetnek)
        spin_[m]->setSingleStep(0.01);
        spin_[m]->setRange(0, std::max(0.1, durMs_ / 1000.0));
        spin_[m]->setMinimumWidth(130);
        spin_[m]->setToolTip(tips[m]);
        spin_[m]->setAccessibleName(names[m]);
        if (!specials[m].isEmpty()) spin_[m]->setSpecialValueText(specials[m]);
        spin_[m]->setValue(values[m] / 1000.0);
        name->setBuddy(spin_[m]);
        markerName_[m] = name;
        spin_[m]->installEventFilter(this);       // fókuszba kerülve ez lesz a billentyűvel léptetett jelölő
        auto *here = new QPushButton(TR("Ide: lejátszási pozíció"));
        here->setToolTip(TR("A jelölő arra a pontra kerül, ahol az előhallgatás most tart"));
        auto *listen = new QPushButton(m == MarkerWave::Outro || m == MarkerWave::CueOut || m == MarkerWave::HookOut ? TR("▶ 3 mp-cel előtte") : TR("▶ Innen"));
        listen->setToolTip(TR("Előhallgatás a jelölőtől"));
        auto *clear = new QPushButton(m == MarkerWave::CueIn || m == MarkerWave::HookIn ? TR("Az elejére") : m == MarkerWave::Outro ? TR("Automatikus") : TR("Törlés"));
        static const int kGridRow[7] = {0, 2, 3, 4, 1, 5, 6};      // időrendben: kezdőpont, mix in, intro, outro, cue out
        const int gr = kGridRow[m];
        grid->addWidget(dot, gr, 0);
        grid->addWidget(name, gr, 1);
        grid->addWidget(spin_[m], gr, 2);
        grid->addWidget(here, gr, 3);
        grid->addWidget(listen, gr, 4);
        grid->addWidget(clear, gr, 5);
        wave_->setMarker(MarkerWave::Marker(m), values[m]);
        if (m >= MarkerWave::HookIn && !hooks_)
            for (QWidget *w : std::initializer_list<QWidget *>{dot, name, spin_[m], here, listen, clear}) w->hide();

        connect(spin_[m], &QDoubleSpinBox::valueChanged, this, [this, m](double v) {
            if (m == MarkerWave::CueIn || m == MarkerWave::Intro) updateIntroLen();
            if (m == MarkerWave::HookIn || m == MarkerWave::HookOut) updateHookLen();
            if (loading_) return;
            wave_->setMarker(MarkerWave::Marker(m), qint64(std::llround(v * 1000)));
            markDirty();
        });
        connect(here, &QPushButton::clicked, this, [this, m] {
            if (!playing_ && cursorMs_ < 0) {
                status_->setText(TR("Előbb indítsd el az előhallgatást (vagy kattints a hullámformára), és ott nyomd meg, ahová "
                                    "a jelölő kerüljön."));
                return;
            }
            const qint64 ms = playing_ ? engine_->source(eter::Engine::Pfl).position() * 1000 / eter::kRate : cursorMs_;
            spin_[m]->setValue(ms / 1000.0);
            // A hook eleje után a vége még nincs meg: egy szokásos hosszú részlet, amely már csak igazítást kér.
            if (m == MarkerWave::HookIn && markerMs(MarkerWave::HookOut) <= ms)
                spin_[MarkerWave::HookOut]->setValue(std::min(durMs_, ms + kHookMs) / 1000.0);
        });
        connect(listen, &QPushButton::clicked, this, [this, m] {
            qint64 from = markerMs(m);
            if (m == MarkerWave::Outro) from = std::max<qint64>(0, (from > 0 ? from : item_.mixOutMs) - 3000);
            else if (m == MarkerWave::CueOut) from = std::max<qint64>(0, (from > 0 ? from : durMs_) - 3000);
            else if (m == MarkerWave::HookOut && from > 0) return playFrom(std::max<qint64>(0, from - 3000), from);
            playFrom(from);
        });
        connect(clear, &QPushButton::clicked, this, [this, m] { spin_[m]->setValue(0); });
        if (m == MarkerWave::Intro && item_.autoIntroMs > 0) {
            // Az intró-felismerés javaslata (Beállítások → Elemzés): egy kattintással elfogadható.
            auto *suggest = new QPushButton((item_.autoIntroUnsure() ? TR("Javaslat: %1 (ellenőrizd)") : TR("Javaslat: %1")).arg(TimeSpin::format(item_.autoIntroMs / 1000.0)));
            suggest->setObjectName("introSuggest");
            suggest->setToolTip(TR("Az automatikus intró-felismerés becslése. Kattintás: ez lesz az intró vége "
                                   "(előtte érdemes meghallgatni a „▶ Innen” gombbal)."));
            introExtra->insertWidget(0, suggest);
            connect(suggest, &QPushButton::clicked, this, [this, m] {
                spin_[m]->setValue(item_.autoIntroMs / 1000.0);
                setCurrentMarker(m);
            });
        }
    }
    grid->setColumnStretch(6, 1);
    wave_->setAutoOutro(item_.userMixOutMs > 0 ? 0 : item_.mixOutMs);
    root->addLayout(grid);

    auto *bottom = new QHBoxLayout;
    status_ = new QLabel;
    status_->setObjectName("small");
    status_->setWordWrap(true);
    auto *cancel = new QPushButton(TR("Bezárás"));
    save_ = new QPushButton(TR("Mentés"));
    save_->setProperty("accent", true);
    save_->setMinimumWidth(96);
    save_->setDefault(true);
    auto *clear = new QPushButton(TR("Ürítés"));
    clear->setObjectName("itemClear");
    clear->setToolTip(TR("Kiüríti a mezőket és a jelölőket. Mentésig az adatbázisban semmi nem változik."));
    another_ = new QPushButton(TR("Mentés és új elem…"));
    another_->setObjectName("itemAnother");
    another_->setToolTip(TR("Elmenti ezt az elemet, majd egy vagy több új hangfájlt vesz fel ugyanebbe a kategóriába, és sorban megnyitja őket."));
    connect(clear, &QPushButton::clicked, this, &ItemEditorDialog::clearFields);
    connect(another_, &QPushButton::clicked, this, [this] {
        if (dirty_ && !save()) return;
        const QStringList paths = QFileDialog::getOpenFileNames(this, TR("Új elemek felvétele"), QFileInfo(item_.path).absolutePath(),
                                                                TR("Hangfájlok") + QStringLiteral(" (*.mp3 *.wav *.flac *.ogg *.oga *.opus *.m4a *.aac *.mp2 *.aif *.aiff *.wma)"));
        if (!paths.isEmpty()) addAnother(paths);
    });
    bottom->addWidget(clear);
    bottom->addWidget(another_);
    another_->setVisible(!db_->remoteHook);              // a távoli szerkesztő nem vesz fel fájlt a stúdió gépén
    full_ = new QPushButton;
    full_->setObjectName("itemFull");
    connect(new QShortcut(QKeySequence(Qt::Key_F11), this), &QShortcut::activated, this, &ItemEditorDialog::toggleFull);
    connect(full_, &QPushButton::clicked, this, &ItemEditorDialog::toggleFull);
    bottom->addWidget(full_);
    bottom->addWidget(status_, 1);
    bottom->addWidget(cancel);
    if (QSettings().value(QStringLiteral("ui/itemEditorFull"), false).toBool()) setWindowState(kFullState);
    full_->setText(windowState() & kFullState ? TR("Kisebb ablak") : TR("Teljes képernyő"));
    full_->setToolTip(TR("Az ablak a teljes képernyőn, nagyobb hullámformával (F11). A program megjegyzi."));
    bottom->addWidget(save_);
    saveClose_ = new QPushButton(TR("Mentés és bezárás"));
    saveClose_->setToolTip(TR("Elmenti a módosításokat, és bezárja az ablakot (Ctrl+Enter)"));
    saveClose_->setShortcut(QKeySequence(Qt::CTRL | Qt::Key_Return));
    saveClose_->setProperty("accent", true);
    bottom->addWidget(saveClose_);
    bottom->setContentsMargins(18, 0, 18, 0);
    outer->addLayout(bottom);
    scroll_->setWidget(content);
    content->setAutoFillBackground(false);              // a háttér az ablaké
    scroll_->viewport()->setAutoFillBackground(false);
    fitWidth();
    scroll_->setMinimumHeight(260);
    // Görgetés közben a kerék ne állítson át egy mezőt, amely éppen az egér alá kerül.
    for (QWidget *w : content->findChildren<QWidget *>())
        if (qobject_cast<QAbstractSpinBox *>(w) || qobject_cast<QComboBox *>(w)) {
            w->setFocusPolicy(Qt::StrongFocus);
            w->installEventFilter(this);
        }
    // Kis képernyőn az ablak ne lógjon ki (a mentett vagy alapméret a képernyő szabad területéhez igazodik).
    QTimer::singleShot(0, this, [this] {
        const QScreen *sc = screen();
        if (!sc || windowState() & kFullState) return;
        const QRect avail = sc->availableGeometry();
        // Ha elfér, görgetősáv nélkül nyílik.
        const int full = height() - scroll_->height() + scroll_->widget()->minimumSizeHint().height();
        const int frame = frameGeometry().height() - height();
        const QSize want(qMin(width(), avail.width() - 16), qMin(qMax(height(), full), avail.height() - frame - 8));
        if (want != size()) resize(want.expandedTo(minimumSizeHint().boundedTo(avail.size())));
        QRect g = frameGeometry();
        if (!avail.contains(g)) {
            g.moveLeft(qBound(avail.left(), g.left(), qMax(avail.left(), avail.right() - g.width())));
            g.moveTop(qBound(avail.top(), g.top(), qMax(avail.top(), avail.bottom() - g.height())));
            move(g.topLeft());
        }
    });

    connect(ending_, &QComboBox::activated, this, [this] { markDirty(); });
    for (QCheckBox *b : {fromOn_, untilOn_}) connect(b, &QCheckBox::toggled, this, [this] { markDirty(); });
    for (QDateEdit *d : {from_, until_}) connect(d, &QDateEdit::dateChanged, this, [this] { markDirty(); });
    connect(rest_, &QSpinBox::valueChanged, this, [this] { if (!loading_) markDirty(); });
    for (QLineEdit *e : {title_, artist_, album_, genre_, comment_}) connect(e, &QLineEdit::textEdited, this, [this] { markDirty(); });
    for (QSpinBox *s : {number_, version_}) connect(s, &QSpinBox::valueChanged, this, [this] { markDirty(); });
    connect(year_, &QSpinBox::valueChanged, this, [this] { if (!loading_) markDirty(); });
    connect(category_, &QComboBox::activated, this, [this] { markDirty(); });
    connect(energy_, &QComboBox::activated, this, [this] { markDirty(); });
    connect(bpm_, &QDoubleSpinBox::valueChanged, this, [this] { if (!loading_) markDirty(); });
    connect(key_, &QComboBox::activated, this, [this] { markDirty(); });
    connect(vocal_, &QComboBox::activated, this, [this] { markDirty(); });
    connect(transOut_, &TransOutEdit::changed, this, [this] { if (!loading_) markDirty(); });
    connect(noStretch_, &QCheckBox::toggled, this, [this] { if (!loading_) markDirty(); });
    connect(keyEstimate_, &QPushButton::clicked, this, [this] {
        if (keyThread_.joinable()) return;
        keyEstimate_->setEnabled(false);
        status_->setText(TR("Hangnem becslése…"));
        QPointer<ItemEditorDialog> self(this);
        const std::string path = item_.path.toStdString();
        auto flag = cancel_;
        keyThread_ = std::thread([self, path, flag] {
            double confidence = 0;
            const int key = eter::estimateKey(path, *flag, &confidence);
            if (flag->load()) return;
            QMetaObject::invokeMethod(qApp, [self, key, confidence] {
                if (!self) return;
                if (self->keyThread_.joinable()) self->keyThread_.join();
                self->keyEstimate_->setEnabled(true);
                if (mkey::valid(key)) {
                    self->key_->setCurrentIndex(std::max(0, self->key_->findData(key)));
                    self->markDirty();
                    self->status_->setText(confidence < 0.05
                        ? TR("Becsült hangnem: %1 – bizonytalan (a párhuzamos dúr/moll is lehet).").arg(mkey::both(key))
                        : TR("Becsült hangnem: %1").arg(mkey::both(key)));
                } else {
                    self->status_->setText(TR("A hangnem nem állapítható meg (nincs elég hangmagasság-információ)."));
                }
            }, Qt::QueuedConnection);
        });
    });
    for (QCheckBox *b : dayparts_) connect(b, &QCheckBox::toggled, this, [this] { if (!loading_) markDirty(); });
    connect(bpmTap_, &QPushButton::clicked, this, [this] {
        // A legutóbbi kattintások átlagos távolsága; 2 mp szünet után újrakezdődik.
        const qint64 now = QDateTime::currentMSecsSinceEpoch();
        if (!taps_.isEmpty() && now - taps_.last() > 2000) taps_.clear();
        taps_ << now;
        if (taps_.size() > 12) taps_.remove(0);
        if (taps_.size() >= 4) bpm_->setValue(std::round(60000.0 * (taps_.size() - 1) / double(taps_.last() - taps_.first()) * 10) / 10);
        status_->setText(taps_.size() < 4 ? TR("Ütem: még %1 kattintás…").arg(4 - taps_.size()) : TR("Ütem: %1 BPM").arg(bpm_->value()));
    });
    connect(bpmEstimate_, &QPushButton::clicked, this, [this] {
        if (bpmThread_.joinable()) return;
        bpmEstimate_->setEnabled(false);
        status_->setText(TR("Tempó becslése…"));
        QPointer<ItemEditorDialog> self(this);
        const std::string path = item_.path.toStdString();
        auto flag = cancel_;
        bpmThread_ = std::thread([self, path, flag] {
            const double bpm = eter::estimateBpm(path, *flag);
            if (flag->load()) return;
            QMetaObject::invokeMethod(qApp, [self, bpm] {
                if (!self) return;
                if (self->bpmThread_.joinable()) self->bpmThread_.join();
                self->bpmEstimate_->setEnabled(true);
                if (bpm > 0) {
                    self->bpm_->setValue(bpm);
                    self->status_->setText(TR("Becsült tempó: %1 BPM (a fél- vagy dupla tempó is lehet: ellenőrizd az Ütem gombbal).").arg(bpm));
                } else {
                    self->status_->setText(TR("A tempó nem állapítható meg (nincs határozott ütem)."));
                }
            }, Qt::QueuedConnection);
        });
    });
    connect(cancel, &QPushButton::clicked, this, &ItemEditorDialog::reject);
    connect(save_, &QPushButton::clicked, this, [this] { save(); });
    connect(saveClose_, &QPushButton::clicked, this, [this] { if (!dirty_ || save()) reject(); });
    connect(play_, &QPushButton::clicked, this, &ItemEditorDialog::togglePreview);
    connect(wave_, &MarkerWave::seekRequested, this, &ItemEditorDialog::seekTo);
    connect(wave_, &MarkerWave::markerMoved, this, [this](int m, qint64 ms) {
        spin_[m]->setValue(ms / 1000.0);
        setCurrentMarker(m);
    });
    setCurrentMarker(MarkerWave::CueIn);
    updateIntroLen();
    updateHookLen();

    timer_ = new QTimer(this);
    timer_->setInterval(30);
    connect(timer_, &QTimer::timeout, this, &ItemEditorDialog::tick);
    loading_ = false;
    save_->setEnabled(false);
    saveClose_->setEnabled(false);
    updateInfo();

    // A hullámforma a háttérben készül; a pontos hossz és az automatikus mix pont is ebből jön.
    const std::string path = item_.path.toStdString();
    const int bins = int(std::clamp<qint64>(durMs_ / 25, 2000, 40000));
    const double threshold = db_->setting("auto_mix_threshold_db", "-24").toDouble();
    auto flag = cancel_;
    QPointer<ItemEditorDialog> self(this);
    thread_ = std::thread([self, path, bins, threshold, flag] {
        std::vector<float> peaks;
        int64_t total = 0;
        const bool ok = eter::scanPeaks(path, bins, peaks, total, *flag);
        if (flag->load()) return;
        const QVector<float> q(peaks.begin(), peaks.end());
        const qint64 dur = total * 1000 / eter::kRate;
        const qint64 autoMix = ok ? eter::autoMixOut(peaks, total, threshold) * 1000 / eter::kRate : 0;
        QMetaObject::invokeMethod(qApp, [self, ok, q, dur, autoMix] {
            if (!self) return;
            if (!ok) {
                self->wave_->setDuration(0);
                self->status_->setText(TR("A hangfájl nem olvasható, a jelölők nem állíthatók: %1").arg(self->item_.path));
                return;
            }
            self->durMs_ = dur;
            self->loading_ = true;
            for (QDoubleSpinBox *s : self->spin_) s->setMaximum(std::max(0.1, dur / 1000.0));
            self->loading_ = false;
            self->wave_->setWave(q, dur);
            if (self->item_.userMixOutMs <= 0 && autoMix > 0) self->item_.mixOutMs = autoMix;
            self->wave_->setAutoOutro(self->item_.mixOutMs);
            self->ready_ = true;
            self->updateInfo();
        }, Qt::QueuedConnection);
    });
}

ItemEditorDialog::~ItemEditorDialog()
{
    cancel_->store(true);
    if (thread_.joinable()) thread_.join();
    if (bpmThread_.joinable()) bpmThread_.join();
    if (keyThread_.joinable()) keyThread_.join();
    if (hookThread_.joinable()) hookThread_.join();
    if (playing_) stopPreview();
}

void ItemEditorDialog::updateIntroLen()
{
    if (!introLen_ || !spin_[MarkerWave::CueIn] || !spin_[MarkerWave::Intro]) return;
    const qint64 cue = markerMs(MarkerWave::CueIn), intro = markerMs(MarkerWave::Intro);
    if (intro <= 0) introLen_->clear();
    else if (intro <= cue) introLen_->setText(TR("a kezdőpont után van: nincs intró"));
    else introLen_->setText(TR("intró: %1 a kezdőponttól").arg(TimeSpin::format((intro - cue) / 1000.0)));
}

void ItemEditorDialog::updateHookLen()
{
    if (!hookLen_ || !spin_[MarkerWave::HookOut]) return;
    const qint64 in = markerMs(MarkerWave::HookIn), out = markerMs(MarkerWave::HookOut);
    if (out <= 0) hookLen_->clear();
    else if (out <= in) hookLen_->setText(TR("a hook eleje után kell legyen"));
    else hookLen_->setText(TR("hook: %1 mp").arg(i18n::locale().toString((out - in) / 1000.0, 'f', 1)));
}

void ItemEditorDialog::suggestHook()
{
    if (hookThread_.joinable() || !hookSuggest_) return;
    hookSuggest_->setEnabled(false);
    status_->setText(TR("Hook keresése…"));
    const qint64 cueOut = markerMs(MarkerWave::CueOut), end = cueOut > 0 ? cueOut : durMs_;
    const qint64 from = std::max({markerMs(MarkerWave::CueIn), markerMs(MarkerWave::Intro), qint64(end * 0.15)});
    const qint64 to = std::max(from + kHookMs, qint64(end * 0.9));
    QPointer<ItemEditorDialog> self(this);
    const std::string path = item_.path.toStdString();
    auto flag = cancel_;
    hookThread_ = std::thread([self, path, flag, from, to] {
        const qint64 in = eter::suggestHookMs(path, from, to, kHookMs, *flag);
        if (flag->load()) return;
        QMetaObject::invokeMethod(qApp, [self, in] {
            if (!self) return;
            if (self->hookThread_.joinable()) self->hookThread_.join();
            self->hookSuggest_->setEnabled(true);
            if (in < 0) {
                self->status_->setText(TR("A hangfájl nem olvasható."));
                return;
            }
            self->spin_[MarkerWave::HookIn]->setValue(in / 1000.0);
            self->spin_[MarkerWave::HookOut]->setValue(std::min(self->durMs_, in + kHookMs) / 1000.0);
            self->setCurrentMarker(MarkerWave::HookIn);
            self->status_->setText(TR("Javasolt hook: %1. Hallgasd meg a „▶ Hook” gombbal, és igazítsd, ha kell.").arg(TimeSpin::format(in / 1000.0)));
        }, Qt::QueuedConnection);
    });
}

qint64 ItemEditorDialog::markerMs(int m) const { return qint64(std::llround(spin_[m]->value() * 1000)); }

void ItemEditorDialog::updateInfo()
{
    const QString last = item_.lastPlayedAt > 0
        ? i18n::locale().toString(eter::local(item_.lastPlayedAt), TR("yyyy. MMM d. HH:mm"))
        : TR("még nem szólt");
    const auto when = [](qint64 t) { return datetext::dateTime(eter::local(t)); };
    info_->setText(TR("Hossz: %1   ·   Utoljára adásban: %2   ·   Fájl: %3").arg(clock(durMs_), last, item_.path) + QLatin1Char('\n')
                   + TR("Felvéve: %1   ·   Módosítva: %2").arg(item_.addedAt > 0 ? when(item_.addedAt) : QStringLiteral("–"),
                                                               item_.modifiedAt > 0 ? when(item_.modifiedAt) : TR("még nem")));
    if (!playing_)
        pos_->setText(cursorMs_ >= 0 ? QStringLiteral("%1 / %2").arg(clock(cursorMs_), clock(durMs_))
                                     : QStringLiteral("  –  / %1").arg(clock(durMs_)));
}

void ItemEditorDialog::updateExtraCatsText()
{
    if (!extraCats_) return;
    int n = 0;
    for (QAction *a : extraCats_->menu()->actions()) n += a->isChecked() ? 1 : 0;
    extraCats_->setText(n ? TR("+%1 kategória").arg(n) : TR("+ kategória"));
}

void ItemEditorDialog::markDirty()
{
    dirty_ = true;
    save_->setEnabled(true);
    saveClose_->setEnabled(true);
    status_->setText(TR("Nem mentett módosítások."));
}

void ItemEditorDialog::setMarkerSeconds(int marker, double seconds) { spin_[marker]->setValue(seconds); }

void ItemEditorDialog::setTitleText(const QString &title)
{
    title_->setText(title);
    markDirty();
}

void ItemEditorDialog::seekTo(qint64 ms)
{
    ms = std::clamp<qint64>(ms, 0, std::max<qint64>(0, durMs_));
    if (clickPlays_ && clickPlays_->isChecked()) {
        playFrom(ms);
        return;
    }
    cursorMs_ = ms;
    if (playing_) {
        engine_->source(eter::Engine::Pfl).seek(ms * eter::kRate / 1000);   // lejátszás közben odaugrik
        return;
    }
    wave_->setPlayhead(ms);
    pos_->setText(QStringLiteral("%1 / %2").arg(clock(ms), clock(durMs_)));
}

void ItemEditorDialog::togglePreview()
{
    if (playing_) stopPreview();
    else playFrom(cursorMs_ >= 0 ? cursorMs_ : markerMs(MarkerWave::CueIn));
}

void ItemEditorDialog::setCurrentMarker(int m)
{
    if (m < 0 || m >= MarkerWave::kMarkers) return;
    currentMarker_ = m;
    for (int i = 0; i < MarkerWave::kMarkers; ++i) {
        if (!markerName_[i]) continue;
        QFont f = markerName_[i]->font();
        f.setBold(i == m);
        markerName_[i]->setFont(f);
        markerName_[i]->setText((i == m ? QStringLiteral("▸ ") : QString()) + markerName_[i]->text().remove(QStringLiteral("▸ ")));
    }
}

void ItemEditorDialog::toggleFull()
{
    const bool on = !(windowState() & kFullState);
    setWindowState(on ? windowState() | kFullState : windowState() & ~kFullState);
    QSettings().setValue(QStringLiteral("ui/itemEditorFull"), on);
    full_->setText(on ? TR("Kisebb ablak") : TR("Teljes képernyő"));
    if (!on) QTimer::singleShot(0, this, [this] {          // ha így nyílt, a normál méret kilóghat a képernyőről
        const QScreen *sc = screen();
        if (!sc || windowState() & kFullState) return;
        const QRect a = sc->availableGeometry();
        resize(std::min(width(), a.width() - 16), std::min(height(), a.height() - 48));
        if (!a.contains(frameGeometry())) move(a.center() - QPoint(width() / 2, height() / 2));
    });
}

void ItemEditorDialog::fitWidth()
{
    const int w = scroll_->widget()->minimumSizeHint().width() + scroll_->verticalScrollBar()->sizeHint().width();
    if (scroll_->minimumWidth() != w) scroll_->setMinimumWidth(w);
}

void ItemEditorDialog::fitHeight(bool grow)
{
    if (!isVisible() || isMaximized() || isFullScreen()) return;
    const QScreen *sc = screen();
    if (!sc) return;
    if (grow) {
        const QRect avail = sc->availableGeometry();
        const int frame = frameGeometry().height() - height();
        const int full = height() - scroll_->height() + scroll_->widget()->minimumSizeHint().height();
        shutHeight_ = height();
        openHeight_ = qMax(height(), qMin(full, avail.height() - frame - 8));
        resize(width(), openHeight_);
        const QRect g = frameGeometry();
        if (g.bottom() > avail.bottom()) move(g.left(), qMax(avail.top(), avail.bottom() - g.height()));
    } else if (shutHeight_ > 0) {
        if (height() == openHeight_) resize(width(), shutHeight_);      // ha közben kézzel méretezték, úgy marad
        shutHeight_ = 0;
    }
}

bool ItemEditorDialog::eventFilter(QObject *obj, QEvent *ev)
{
    if (scroll_ && obj == scroll_->widget() && ev->type() == QEvent::LayoutRequest) fitWidth();
    if (ev->type() == QEvent::Wheel)
        if (auto *w = qobject_cast<QWidget *>(obj); w && !w->hasFocus() && (qobject_cast<QAbstractSpinBox *>(w) || qobject_cast<QComboBox *>(w))) {
            ev->ignore();                       // a görgethető rész kapja meg
            return true;
        }
    if (ev->type() == QEvent::FocusIn)
        for (int m = 0; m < MarkerWave::kMarkers; ++m)
            if (obj == spin_[m]) setCurrentMarker(m);
    return QDialog::eventFilter(obj, ev);
}

void ItemEditorDialog::keyPressEvent(QKeyEvent *e)
{
    // Szóköz: a szövegmezők és a gombok maguk kezelik (oda nem jut el); egyébként előhallgatás / leállítás.
    if (e->key() == Qt::Key_Space && e->modifiers() == Qt::NoModifier && !e->isAutoRepeat()) {
        togglePreview();
        return;
    }
    // Jelölők billentyűvel: 1–3 választ (kezdőpont, intro vége, outro kezdete), a nyilak léptetik
    // (0,1 mp; Shift: 1 mp; Alt: 10 ms), Enter: a pontos idő begépelése, P: meghallgatás, M: a lejátszófejhez.
    const Qt::KeyboardModifiers mods = e->modifiers() & ~Qt::KeypadModifier;
    if (mods == Qt::NoModifier && e->key() >= Qt::Key_1 && e->key() <= (hooks_ ? Qt::Key_7 : Qt::Key_5)) {
        setCurrentMarker(e->key() - Qt::Key_1);
        return;
    }
    if ((e->key() == Qt::Key_Left || e->key() == Qt::Key_Right) && !qobject_cast<QComboBox *>(focusWidget())) {
        const int dir = e->key() == Qt::Key_Left ? -1 : 1;
        const qint64 step = mods & Qt::ShiftModifier ? 1000 : mods & Qt::AltModifier ? 10 : 100;
        const int m = currentMarker_;
        qint64 ms = markerMs(m);
        if (m == MarkerWave::Outro && ms <= 0) ms = item_.mixOutMs;      // az automatikus pontból indul
        else if (m == MarkerWave::CueOut && ms <= 0) ms = durMs_;
        else if (m == MarkerWave::MixIn && ms <= 0) ms = markerMs(MarkerWave::CueIn);
        spin_[m]->setValue(std::clamp<qint64>(ms + dir * step, 0, durMs_) / 1000.0);
        return;
    }
    if ((e->key() == Qt::Key_Return || e->key() == Qt::Key_Enter) && mods == Qt::NoModifier) {
        QWidget *f = focusWidget();
        for (int m = 0; m < MarkerWave::kMarkers; ++m)
            if (f && (f == spin_[m] || spin_[m]->isAncestorOf(f))) {
                // A begépelt idő érvényes: a fókusz vissza a hullámformára, a nyilak megint léptetnek.
                spin_[m]->interpretText();
                wave_->setFocus();
                return;
            }
        if (qobject_cast<QLineEdit *>(f) || qobject_cast<QComboBox *>(f)) {
            QDialog::keyPressEvent(e);        // a szövegmezőkben az Enter a régi módon ment (alapgomb)
            return;
        }
        spin_[currentMarker_]->setFocus();
        spin_[currentMarker_]->selectAll();
        return;
    }
    if ((e->key() == Qt::Key_Plus || e->key() == Qt::Key_Minus || e->key() == Qt::Key_0) && !qobject_cast<QLineEdit *>(focusWidget())
        && !qobject_cast<QAbstractSpinBox *>(focusWidget())) {
        if (e->key() == Qt::Key_0) {
            wave_->resetZoom();
        } else {
            qint64 at = markerMs(currentMarker_);
            if (currentMarker_ == MarkerWave::Outro && at <= 0) at = item_.mixOutMs;
            wave_->zoomBy(e->key() == Qt::Key_Plus ? 2.0 : 0.5, at);
        }
        return;
    }
    if (mods == Qt::NoModifier && e->key() == Qt::Key_P) {
        const qint64 at = markerMs(currentMarker_) > 0 ? markerMs(currentMarker_)
                        : currentMarker_ == MarkerWave::Outro ? item_.mixOutMs : currentMarker_ == MarkerWave::CueOut ? durMs_ : 0;
        playFrom(std::max<qint64>(0, at - 3000));
        return;
    }
    if (mods == Qt::NoModifier && e->key() == Qt::Key_M) {
        if (playing_ || cursorMs_ >= 0) {
            const qint64 ms = playing_ ? engine_->source(eter::Engine::Pfl).position() * 1000 / eter::kRate : cursorMs_;
            spin_[currentMarker_]->setValue(ms / 1000.0);
        }
        return;
    }
    QDialog::keyPressEvent(e);
}

// Csend levágása: a kezdőpont az első hangra; nem zenei elemnél (jingle, station ID …) az outro a hallható végére.
void ItemEditorDialog::trimSilence()
{
    const double db = db_->setting("auto_cue_threshold_db", "-45").toDouble();
    const qint64 first = wave_->firstAbove(db), last = wave_->lastAbove(db);
    if (first < 0) {
        status_->setText(TR("A hullámkép még nem készült el, vagy az elem végig csend (a küszöb: %1 dB).").arg(db));
        return;
    }
    // A hullámkép egy sávjának eleje: a hang ennél nem korábban kezdődik.
    spin_[MarkerWave::CueIn]->setValue(first / 1000.0);
    QString msg = TR("Kezdőpont: %1").arg(TimeSpin::format(first / 1000.0));
    const bool music = item_.kind.isEmpty() || item_.kind == QLatin1String("music");
    if (!music && last > first && last < durMs_) {
        spin_[MarkerWave::Outro]->setValue(last / 1000.0);
        msg += TR(" · outro: %1 (a hallható vég)").arg(TimeSpin::format(last / 1000.0));
    }
    // Cue out: ahol a hang a fájl végén végleg a (zenére és nem zenére külön) küszöb alá esik, plusz lecsengés.
    const CueOutSettings co = CueOutSettings::load(db_);
    if (co.onTrim) {
        const qint64 lastOut = wave_->lastAbove(co.thresholdFor(item_));
        qint64 out = cueOutAfterLast(lastOut, durMs_, co.tailMs);
        // A cue out az intro vége, az outro és a kezdőpont után kell legyen.
        const qint64 floor = std::max<qint64>({qint64(spin_[MarkerWave::CueIn]->value() * 1000), qint64(spin_[MarkerWave::Intro]->value() * 1000),
                                               qint64(spin_[MarkerWave::Outro]->value() * 1000)});
        if (out > 0 && out <= floor) out = floor < durMs_ - 250 ? floor + 1 : 0;
        if (out > 0) {
            spin_[MarkerWave::CueOut]->setValue(out / 1000.0);
            msg += TR(" · cue out: %1 (küszöb %2 dB, lecsengés %3 ms)").arg(TimeSpin::format(out / 1000.0)).arg(co.thresholdFor(item_)).arg(co.tailMs);
        } else {
            msg += TR(" · a cue out nem változott (a hang a fájl végéig tart a küszöb fölött)");
        }
    }
    status_->setText(msg);
}

void ItemEditorDialog::playFrom(qint64 ms, qint64 untilMs)
{
    previewEnd_ = untilMs;
    emit previewStarting();                    // a főablak és a Mix editor előhallgatása leáll
    auto &pfl = engine_->source(eter::Engine::Pfl);
    std::string err;
    pfl.takeFinished();
    if (!pfl.load(item_.path.toStdString(), &err)) {
        status_->setText(TR("Nem játszható le: %1").arg(QString::fromStdString(err)));
        return;
    }
    pfl.setEnvelope(env::toSource(wave_->envelope(), eter::kRate));
    if (ms > 0) pfl.seek(ms * eter::kRate / 1000);
    pfl.play();
    playing_ = true;
    play_->setText(TR("■  Leállítás"));
    timer_->start();
}

void ItemEditorDialog::stopPreview()
{
    if (!playing_) return;
    auto &pfl = engine_->source(eter::Engine::Pfl);
    pfl.stop();
    pfl.unload();
    releasePreview();
}

void ItemEditorDialog::releasePreview()
{
    if (!playing_) return;
    playing_ = false;
    timer_->stop();
    play_->setText(TR("▶  Előhallgatás"));
    wave_->setPlayhead(cursorMs_);               // a kijelölt pont látszik tovább (−1: semmi)
    updateInfo();
}

void ItemEditorDialog::tick()
{
    if (!playing_) return;
    auto &pfl = engine_->source(eter::Engine::Pfl);
    if (pfl.takeFinished() || !pfl.playing() || (previewEnd_ > 0 && pfl.position() * 1000 / eter::kRate >= previewEnd_)) {
        stopPreview();
        return;
    }
    const qint64 ms = pfl.position() * 1000 / eter::kRate;
    wave_->setPlayhead(ms);
    pos_->setText(QStringLiteral("%1 / %2").arg(clock(ms), clock(durMs_)));
}

bool ItemEditorDialog::save()
{
    const QString title = title_->text().trimmed();
    if (title.isEmpty()) {
        status_->setText(TR("A cím nem lehet üres."));
        title_->setFocus();
        return false;
    }
    qint64 cue = markerMs(MarkerWave::CueIn), intro = markerMs(MarkerWave::Intro), outro = markerMs(MarkerWave::Outro);
    if (intro > 0 && intro <= cue) {
        status_->setText(TR("Az intro vége a kezdőpont után kell legyen."));
        return false;
    }
    if (outro > 0 && outro <= std::max(cue, intro)) {
        status_->setText(TR("Az outro kezdete a kezdőpont és az intro vége után kell legyen."));
        return false;
    }
    const qint64 cueOut = markerMs(MarkerWave::CueOut), mixIn = markerMs(MarkerWave::MixIn);
    if (mixIn > 0 && mixIn <= cue) {
        status_->setText(TR("A mix in a kezdőpont után kell legyen."));
        return false;
    }
    if (cueOut > 0 && cueOut <= std::max({cue, intro, outro, mixIn})) {
        status_->setText(TR("A cue out a kezdőpont, az intro vége, az outro kezdete és a mix in után kell legyen."));
        return false;
    }
    qint64 hookIn = markerMs(MarkerWave::HookIn), hookOut = markerMs(MarkerWave::HookOut);
    if (hookIn > 0 && hookOut <= 0) {                    // csak az eleje van meg: a szokásos hosszal
        hookOut = std::min(durMs_, hookIn + kHookMs);
        spin_[MarkerWave::HookOut]->setValue(hookOut / 1000.0);
    }
    if (hookOut > 0 && hookOut <= hookIn) {
        status_->setText(TR("A hook vége a hook eleje után kell legyen."));
        return false;
    }
    const int no = number_->value(), ver = no > 0 ? version_->value() : 0;
    if (no != item_.cartNo || ver != item_.version) {
        const cartno::Check c = cartno::check(db_, no, ver, item_.id);
        if (c.level == cartno::Check::Refuse
            || (c.level == cartno::Check::Ask && QMessageBox::question(this, TR("Szám"), c.text + QLatin1Char('\n') + TR("Mégis ezt a számot kapja?")) != QMessageBox::Yes)) {
            status_->setText(c.text);
            number_->setFocus();
            return false;
        }
        if (!db_->setItemNumber(item_.id, no, ver)) {
            status_->setText(TR("A számot közben más elem kapta meg."));
            return false;
        }
    }
    db_->updateItemDetails(item_.id, category_->currentData().toInt(), title, artist_->text(), album_->text(), year_->value());
    if (extraCats_) {
        QVector<int> extra;
        for (QAction *a : extraCats_->menu()->actions())
            if (a->isChecked() && a->data().toInt() != category_->currentData().toInt()) extra << a->data().toInt();
        std::sort(extra.begin(), extra.end());
        QVector<int> before = item_.extraCategories;
        std::sort(before.begin(), before.end());
        if (extra != before) db_->setItemExtraCategories(item_.id, extra);
    }
    if (comment_->text().trimmed() != item_.comment || ending_->currentData().toInt() != item_.ending || rest_->value() != item_.restHours)
        db_->setItemNotes(item_.id, comment_->text(), ending_->currentData().toInt(), rest_->value());
    if (const int f = fromOn_->isChecked() ? Item::dayKey(from_->date()) : 0, u = untilOn_->isChecked() ? Item::dayKey(until_->date()) : 0;
        f != item_.validFrom || u != item_.validUntil)
        db_->setItemValidity(item_.id, f, u, f == item_.validFrom ? item_.validFromMin : 0, u == item_.validUntil ? item_.validUntilMin : 1439);
    db_->touchItems({item_.id});
    if (genre_->text().simplified() != item_.genre) db_->setItemGenre({item_.id}, genre_->text());
    db_->setItemMarkers(item_.id, cue, intro, outro);
    if (cueOut != item_.cueOutMs || mixIn != item_.mixInMs) db_->setItemEnds(item_.id, cueOut, mixIn);
    if (hookIn != item_.hookInMs || hookOut != item_.hookOutMs) db_->setItemHook(item_.id, hookIn, hookOut);
    const QString envText = env::toString(wave_->envelope());
    if (envText != item_.volumeEnv) db_->setItemVolumeEnvelope(item_.id, envText);
    int mask = 0;
    for (int p = 0; p < Scheduler::kDayparts; ++p)
        if (dayparts_[p]->isChecked()) mask |= 1 << p;
    if (mask == (1 << Scheduler::kDayparts) - 1) mask = 0;
    db_->setItemFlow({item_.id}, energy_->currentData().toInt(), bpm_->value(), mask);
    if (key_->currentData().toInt() != item_.musicKey) db_->setItemKey({item_.id}, key_->currentData().toInt());
    if (vocal_->currentData().toInt() != item_.vocal) db_->setItemVocal({item_.id}, vocal_->currentData().toInt());
    ClockTrans trans = transOut_->trans();
    trans.noStretch = noStretch_->isChecked();
    if (trans.toString() != item_.trans.toString()) db_->setItemTrans({item_.id}, trans);
    if (coverChanged_) db_->setItemCover(item_.id, cover_);
    coverChanged_ = false;
    if (analyzed_) {
        if (loudTaken_) {
            db_->setItemLoudness(item_.id, analyzed_->loud.lufs, analyzed_->loud.peakDb);
            db_->setItemGain(item_.id, LoudnessScanner::gainFor(analyzed_->loud.lufs, analyzed_->loud.peakDb, LoudnessScanner::loadConfig()), false);
        }
        db_->setItemAnalysis(item_.id, LibraryAnalyzer::kVersion, 0, 0);       // a háttérelemzésnek már nincs dolga vele
        analyzed_.reset();
        loudTaken_ = false;
    }
    item_ = db_->item(item_.id);
    dirty_ = false;
    save_->setEnabled(false);
    saveClose_->setEnabled(false);
    setWindowTitle(TR("Elem szerkesztése – %1").arg(item_.title));
    wave_->setAutoOutro(item_.userMixOutMs > 0 ? 0 : item_.mixOutMs);
    status_->setText(TR("Elmentve."));
    updateInfo();
    emit db_->categoriesChanged();             // a kategóriák elemszáma változhatott
    db_->notifyItemsChanged();
    emit saved(item_.id);
    return true;
}

void ItemEditorDialog::setCover(const QByteArray &jpeg)
{
    if (!coverBtn_) return;
    QPixmap pm;
    if (!jpeg.isEmpty()) pm.loadFromData(jpeg);
    cover_ = pm.isNull() ? QByteArray() : jpeg;
    coverBtn_->setIcon(pm.isNull() ? QIcon() : QIcon(pm.scaled(192, 192, Qt::KeepAspectRatio, Qt::SmoothTransformation)));
    coverBtn_->setText(TR("+ borító"));
    coverBtn_->setToolButtonStyle(pm.isNull() ? Qt::ToolButtonTextOnly : Qt::ToolButtonIconOnly);
    if (loading_) return;
    coverChanged_ = true;
    markDirty();
}

void ItemEditorDialog::searchData()
{
    SongData now;
    now.title = title_->text();
    now.artist = artist_->text();
    now.album = album_->text();
    now.year = year_->value();
    now.cover = cover_;
    SongSearchDialog d(now, durMs_, coverBtn_ != nullptr, this);
    if (d.exec() != QDialog::Accepted) return;
    const SongData p = d.picked();
    if (p.haveTitle) title_->setText(p.title.left(title_->maxLength()));
    if (p.haveArtist) artist_->setText(p.artist.left(artist_->maxLength()));
    if (p.haveAlbum) album_->setText(p.album.left(album_->maxLength()));
    if (p.haveYear) year_->setValue(p.year);
    if (p.haveCover) setCover(p.cover);
    markDirty();
}

void ItemEditorDialog::analyzeNow()
{
    Item now = item_;
    now.title = title_->text();
    now.artist = artist_->text();
    now.cueInMs = markerMs(MarkerWave::CueIn);
    now.introMs = markerMs(MarkerWave::Intro);
    now.cueOutMs = markerMs(MarkerWave::CueOut);
    now.bpm = bpm_->value();
    now.musicKey = key_->currentData().toInt();
    emit analysisRunning(true);
    AnalyzeNowDialog d(db_, now, this);
    const bool ok = d.exec() == QDialog::Accepted;
    emit analysisRunning(false);
    if (!ok) return;
    using R = AnalyzeResult;
    const R &r = d.result();
    if (r.take[R::CueIn]) spin_[MarkerWave::CueIn]->setValue(r.cueInMs / 1000.0);
    if (r.take[R::Intro]) spin_[MarkerWave::Intro]->setValue(r.intro.ms / 1000.0);
    if (r.take[R::CueOut]) spin_[MarkerWave::CueOut]->setValue(r.cueOutMs / 1000.0);
    if (r.take[R::Bpm]) bpm_->setValue(r.bpm);
    if (r.take[R::Key]) key_->setCurrentIndex(std::max(0, key_->findData(r.key)));
    analyzed_ = std::make_unique<R>(r);
    loudTaken_ = r.take[R::Loud] && r.loud.ok;
    markDirty();
    status_->setText(TR("Az új mérések az űrlapon vannak. A Mentés gomb írja be őket."));
}

void ItemEditorDialog::clearFields()
{
    title_->setText(QFileInfo(item_.path).completeBaseName());       // cím nélkül nem menthető: a fájl neve
    for (QLineEdit *e : {artist_, album_, genre_, comment_}) e->clear();
    year_->setValue(0);
    energy_->setCurrentIndex(0);
    bpm_->setValue(0);
    key_->setCurrentIndex(0);
    vocal_->setCurrentIndex(std::max(0, vocal_->findData(0)));
    ending_->setCurrentIndex(0);
    rest_->setValue(0);
    fromOn_->setChecked(false);
    untilOn_->setChecked(false);
    for (QCheckBox *d : dayparts_) d->setChecked(false);
    for (QDoubleSpinBox *s : spin_)
        if (s) s->setValue(0);
    markDirty();
    title_->setFocus();
    title_->selectAll();
}

void ItemEditorDialog::addAnother(const QStringList &paths)
{
    QVector<int> ids;
    QStringList bad;
    for (const QString &path : paths) {
        if (const int have = db_->itemIdByPath(path)) {
            ids << have;
            continue;
        }
        eter::Decoder dec;
        if (!dec.open(path.toStdString())) {
            bad << QFileInfo(path).fileName();
            continue;
        }
        Item it;
        it.categoryId = category_->currentData().toInt();
        it.path = path;
        it.title = QString::fromStdString(dec.title()).trimmed();
        if (it.title.isEmpty()) it.title = QFileInfo(path).completeBaseName();
        it.artist = QString::fromStdString(dec.artist()).trimmed();
        it.genre = QString::fromStdString(dec.genre()).simplified().left(80);
        it.durationMs = dec.durationFrames() * 1000 / eter::kRate;
        if (const int id = db_->addItem(it)) ids << id;
        else bad << QFileInfo(path).fileName();
    }
    if (!bad.isEmpty()) QMessageBox::warning(this, TR("Új elemek felvétele"), TR("Nem vehető fel: %1").arg(bad.join(QStringLiteral(", "))));
    if (ids.isEmpty()) return;
    emit db_->categoriesChanged();
    db_->notifyItemsChanged();
    const QVector<int> next = ids;
    dirty_ = false;
    emit nextRequested(next);
}

void ItemEditorDialog::setEnvelopeEditing(bool on)
{
    if (envBtn_->isChecked() != on) {
        envBtn_->setChecked(on);                // a toggled jel visszahív ide
        return;
    }
    envBtn_->setProperty("active", on);
    envBtn_->style()->unpolish(envBtn_);
    envBtn_->style()->polish(envBtn_);
    wave_->setEnvelopeMode(on);
}

void ItemEditorDialog::reject()
{
    if (dirty_ && QMessageBox::question(this, TR("Nem mentett módosítások"),
                                        TR("A módosítások nincsenek elmentve. Bezárod mentés nélkül?"),
                                        QMessageBox::Yes | QMessageBox::No, QMessageBox::No) != QMessageBox::Yes)
        return;
    stopPreview();
    QDialog::reject();
}

void ItemEditorDialog::closeEvent(QCloseEvent *e)
{
    reject();                                  // a bezárás gomb is megkérdezi a nem mentett módosításokat
    e->setAccepted(!isVisible());              // elfogadva törlődik is az ablak: elutasítva rejtve maradna, és ez az elem nem nyílna meg újra
}
