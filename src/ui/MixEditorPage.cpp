#include "core/Paths.h"
#include "ui/Access.h"
#include "core/Station.h"
#include "core/StationTime.h"
#include "core/TransPlan.h"
#include "i18n.h"
#include "Widgets.h"
#include "FlowBox.h"
#include "MixEditorPage.h"
#include "Library.h"
#include "SchedulerPage.h"
#include "Theme.h"
#include "audio/Decoder.h"
#include "core/MusicKey.h"
#include "core/SmartMixConfig.h"

#include <QCheckBox>
#include <QComboBox>
#include <QDateTime>
#include <QDir>
#include <QDoubleSpinBox>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QFormLayout>
#include <QFrame>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QPushButton>
#include <QRadioButton>
#include <QScrollArea>
#include <QScrollBar>
#include <QSettings>
#include <QSplitter>
#include <QStandardPaths>
#include <QTableWidget>
#include <QTimer>
#include <QApplication>
#include <QHideEvent>
#include <QVBoxLayout>
#include <cmath>

static QString clockText(qint64 ms)
{
    if (ms < 0) ms = 0;
    return QStringLiteral("%1:%2.%3").arg(ms / 60000).arg(ms / 1000 % 60, 2, 10, QLatin1Char('0')).arg(ms / 100 % 10);
}

static double dbToGain(double db) { return std::pow(10.0, db / 20.0); }
static qint64 round100(qint64 v) { return qint64(std::llround(v / 100.0)) * 100; }

static void repolish(QWidget *w)
{
    w->style()->unpolish(w);
    w->style()->polish(w);
}

// Mono, 16 bites WAV írása.
bool writeMonoWav(const QString &path, const std::vector<float> &samples, int rate)
{
    QFile f(path);
    if (!f.open(QIODevice::WriteOnly | QIODevice::Truncate)) return false;
    const quint32 dataBytes = quint32(samples.size() * 2);
    QByteArray head;
    auto u32 = [&head](quint32 v) { head.append(reinterpret_cast<const char *>(&v), 4); };
    auto u16 = [&head](quint16 v) { head.append(reinterpret_cast<const char *>(&v), 2); };
    head.append("RIFF");
    u32(36 + dataBytes);
    head.append("WAVEfmt ");
    u32(16);
    u16(1);
    u16(1);
    u32(quint32(rate));
    u32(quint32(rate) * 2);
    u16(2);
    u16(16);
    head.append("data");
    u32(dataBytes);
    f.write(head);
    QByteArray pcm;
    pcm.resize(int(dataBytes));
    auto *out = reinterpret_cast<qint16 *>(pcm.data());
    for (size_t i = 0; i < samples.size(); ++i)
        out[i] = qint16(std::lround(std::clamp(samples[i], -1.f, 1.f) * 32767.f));
    return f.write(pcm) == pcm.size();
}

// ============================================================ idővonal

static const int kRuler = 24;
static int pairIndex(const QVector<MixPair> &pairs, int fromEntry, int toEntry);
static const theme::ColorTable<3> kBright{{"#b07a1e", "#2f6ea8", "#3f9a6b"}};
static const theme::ColorTable<3> kDim{{"#3d3220", "#1d3046", "#1f3d2e"}};
static const theme::ColorTable<3> kLine{{"#ffd58a", "#bfe0ff", "#b4f0cf"}};
static const theme::ColorTable<3> kTag{{"#f5a524", "#5cb0ff", "#45d483"}};

// Egysoros felirat, amely a végén három ponttal rövidül, ha nem fér ki (a teljes szöveg a súgóban).
class ElidedLabel : public QLabel {
public:
    explicit ElidedLabel(const QString &text, QWidget *parent = nullptr) : QLabel(text, parent)
    {
        setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
        setAlignment(Qt::AlignRight | Qt::AlignVCenter);
    }
    QSize minimumSizeHint() const override { return {20, QLabel::minimumSizeHint().height()}; }

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter p(this);
        p.setPen(palette().color(foregroundRole()));
        p.setFont(font());
        const QRect r = contentsRect();
        const QString t = fontMetrics().elidedText(text(), Qt::ElideRight, r.width());
        p.drawText(r, int(alignment()), t);
        if (t != text() && toolTip().isEmpty()) setToolTip(text());
    }
};

// Az idővonal fejléce: ha a cím és az eszközök egy sorban nem férnek el, az eszközök külön sorba kerülnek.
class WrapHeader : public QFrame {
public:
    QBoxLayout *box = nullptr;
    QWidget *tools = nullptr;

protected:
    void resizeEvent(QResizeEvent *e) override
    {
        QFrame::resizeEvent(e);
        if (!box || !tools) return;
        const auto dir = width() < tools->sizeHint().width() + 260 ? QBoxLayout::TopToBottom : QBoxLayout::LeftToRight;
        if (box->direction() != dir) box->setDirection(dir);
    }
};

MixTimeline::MixTimeline(QWidget *parent) : QWidget(parent)
{
    setMinimumHeight(300);
    setMinimumWidth(380);
    setMouseTracking(true);
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
    setClips({Clip(), Clip()});
}

void MixTimeline::setEnvelope(int k, const env::Envelope &e)
{
    if (k < 0 || k >= env_.size()) return;
    env_[k] = e;
    update();
}

void MixTimeline::setEnvelopeMode(bool on)
{
    envMode_ = on;
    envClip_ = envPoint_ = -1;
    setCursor(on ? Qt::CrossCursor : Qt::ArrowCursor);
    update();
}

double MixTimeline::envY(int k, double db) const
{
    const QRectF lane = laneRect(k);
    const double top = lane.top() + 30, bottom = lane.bottom() - 8;
    // dB-skála: 0 dB felül, a görbe alja (−40 dB) alul – így a gyakori −3…−15 dB-es szintek jól állíthatók.
    return top + std::clamp(-db / -env::kMinDb, 0.0, 1.0) * (bottom - top);
}

double MixTimeline::dbAtY(int k, double y) const
{
    const QRectF lane = laneRect(k);
    const double top = lane.top() + 30, bottom = lane.bottom() - 8;
    return std::round(std::clamp((y - top) / std::max(1.0, bottom - top), 0.0, 1.0) * env::kMinDb * 2) / 2;
}

int MixTimeline::laneAt(const QPointF &pos) const
{
    for (int k = 0; k < clips_.size(); ++k)
        if (laneRect(k).adjusted(0, 26, 0, 0).contains(pos)) return k;
    return -1;
}

bool MixTimeline::envPointAt(const QPointF &pos, int *k, int *i) const
{
    double best = 10.0;
    bool found = false;
    for (int c = 0; c < clips_.size(); ++c)
        for (int p = 0; p < env_[c].size(); ++p) {
            const double d = std::hypot(envX(c, env_[c][p].ms) - pos.x(), envY(c, env_[c][p].db) - pos.y());
            if (d < best) {
                best = d;
                *k = c;
                *i = p;
                found = true;
            }
        }
    return found;
}

void MixTimeline::setClips(const QVector<Clip> &clips)
{
    env_.resize(clips.size());
    clips_ = clips;
    while (clips_.size() < 2) clips_.push_back(Clip());
    if (clips_.size() > 3) clips_.resize(3);
    tr_.resize(clips_.size() - 1);
    vt_.resize(clips_.size() - 1);
    for (Clip &v : vt_) v = Clip();
    ovl_.resize(clips_.size() - 1);
    for (Clip &v : ovl_) v = Clip();
    active_ = std::min<int>(active_, tr_.size() - 1);
    update();
}

void MixTimeline::setClipWave(int k, const QVector<float> &peaks, qint64 durationMs)
{
    if (k < 0 || k >= clips_.size()) return;
    clips_[k].peaks = peaks;
    clips_[k].durMs = durationMs;
    update();
}

void MixTimeline::setVtWave(int j, const QVector<float> &peaks, qint64 durationMs, const QString &title)
{
    if (j < 0 || j >= vt_.size()) return;
    vt_[j].peaks = peaks;
    vt_[j].durMs = durationMs;
    vt_[j].title = title;
    update();
}

void MixTimeline::setOvlWave(int j, const QVector<float> &peaks, qint64 durationMs)
{
    if (j < 0 || j >= ovl_.size()) return;
    ovl_[j].peaks = peaks;
    ovl_[j].durMs = durationMs;
    update();
}

bool MixTimeline::hasOverlay() const
{
    for (const MixParams &p : tr_)
        if (p.ovlItemId) return true;
    return false;
}

// Hármas nézetben a harmadik elem a második eleje elé került: elengedve a második ráfekszik az átmenetre.
bool MixTimeline::overlayPending() const
{
    return clips_.size() == 3 && clipStart(2) < clipStart(1);
}

void MixTimeline::setParams(int j, const MixParams &p, bool center)
{
    if (j < 0 || j >= tr_.size()) return;
    tr_[j] = p;
    if (center) recenter();
    update();
}

void MixTimeline::setActive(int j)
{
    j = std::clamp<int>(j, 0, tr_.size() - 1);
    if (j == active_) return;
    active_ = j;
    update();
    emit activeChanged(j);
}

qint64 MixTimeline::cue(int k) const { return k <= 0 ? 0 : tr_[k - 1].cueInMs; }

qint64 MixTimeline::clipStart(int k) const
{
    qint64 t = 0;
    for (int i = 1; i <= k && i < clips_.size(); ++i) t += tr_[i - 1].mixOutMs - cue(i - 1);
    return t;
}

qint64 MixTimeline::naturalEnd(int k) const
{
    return clips_[k].durMs > 0 ? clipStart(k) + clips_[k].durMs - cue(k) : -1;
}

qint64 MixTimeline::clipEnd(int k) const
{
    const qint64 nat = naturalEnd(k);
    if (k >= tr_.size()) return nat;
    const qint64 end = clipStart(k) + outEndTrack(k) - cue(k);
    return nat >= 0 ? std::min(nat, end) : end;
}

// A kimenő elem vége a saját idejében. Ez a mix ponttól független: az elemek egymásba
// csúsztatása nem változtat rajta, csak az elem jobb szélének húzása.
qint64 MixTimeline::outEndTrack(int j) const
{
    const MixParams &p = tr_[j];
    qint64 end = p.outEndMs > 0 ? p.outEndMs : p.mixOutMs + p.fadeOutMs;
    if (clips_[j].durMs > 0) end = std::min(end, clips_[j].durMs);
    return std::max(end, p.mixOutMs);
}

void MixTimeline::recenter()
{
    // Két elemnél a mix pont a szélesség 45%-ánál; háromnál a két átmenet közepe kerül középre.
    if (tr_.size() == 1) viewStart_ = clipStart(1) - window_ * 45 / 100;
    else viewStart_ = (clipStart(1) + clipStart(2)) / 2 - window_ / 2;
    update();
    emit viewChanged();
}

void MixTimeline::setViewStart(qint64 ms)
{
    if (ms == viewStart_) return;
    viewStart_ = ms;
    update();
    emit viewChanged();
}

// A görgethető tartomány: az első elem elejétől az utolsó elem végéig, a voice trackekkel együtt.
qint64 MixTimeline::contentStart() const
{
    qint64 t = 0;
    for (int j = 0; j < tr_.size(); ++j)
        if (tr_[j].vtItemId) t = std::min(t, clipStart(j + 1) + tr_[j].vtOffsetMs);
    for (int j = 0; j < tr_.size(); ++j)
        if (tr_[j].ovlItemId) t = std::min(t, clipStart(j + 1) + tr_[j].ovlOffsetMs);
    return t - 2000;
}

qint64 MixTimeline::contentEnd() const
{
    const int last = clips_.size() - 1;
    qint64 t = naturalEnd(last) >= 0 ? naturalEnd(last) : clipStart(last) + 60000;
    for (int k = 0; k < last; ++k)
        if (naturalEnd(k) >= 0) t = std::max(t, naturalEnd(k));
    for (int j = 0; j < tr_.size(); ++j)
        if (tr_[j].vtItemId) t = std::max(t, clipStart(j + 1) + tr_[j].vtOffsetMs + vtLen(j));
    for (int j = 0; j < tr_.size(); ++j)
        if (tr_[j].ovlItemId) t = std::max(t, clipStart(j + 1) + tr_[j].ovlOffsetMs + ovlLen(j));
    return t + 2000;
}

void MixTimeline::setWindowMs(qint64 ms)
{
    window_ = std::clamp<qint64>(ms, 6000, 384000);
    recenter();
}

// Nagyítás úgy, hogy az x képpontnál lévő időpont a helyén maradjon (pl. az egérkurzor alatt).
void MixTimeline::zoomAt(qint64 ms, double x)
{
    const qint64 w = std::clamp<qint64>(ms, 6000, 384000);
    if (w == window_) return;
    const double frac = std::clamp(x / std::max(1, width()), 0.0, 1.0);
    const double anchor = double(viewStart_) + frac * double(window_);
    window_ = w;
    viewStart_ = qint64(std::llround(anchor - frac * double(window_)));
    update();
    emit viewChanged();
}

void MixTimeline::setPlayhead(qint64 ms)
{
    if (ms == playhead_) return;
    playhead_ = ms;
    update();
}

double MixTimeline::xOf(qint64 ms) const { return double(ms - viewStart_) / double(window_) * width(); }
qint64 MixTimeline::msAt(double x) const { return viewStart_ + qint64(x / std::max(1, width()) * double(window_)); }

QRectF MixTimeline::laneRect(int lane) const
{
    // Az elemek sávjai alatt a voice track sáv; ha van ráfektetett elem, alatta még egy sáv.
    const int n = clips_.size();
    const double h = height() - kRuler;
    const bool ovl = hasOverlay();
    const double clipH = h * (n == 2 ? (ovl ? 0.31 : 0.38) : (ovl ? 0.23 : 0.275));
    if (lane < n) return QRectF(0, kRuler + lane * clipH, width(), clipH);
    const double top = kRuler + n * clipH, rest = h - n * clipH;
    if (!ovl) return QRectF(0, top, width(), rest);
    const double half = std::floor(rest / 2);
    return lane == n ? QRectF(0, top, width(), half) : QRectF(0, top + half, width(), rest - half);
}

// A szintgörbe függőleges helye a sávon belül: 1,0 felül, 0 alul.
static double gainY(const QRectF &lane, double gain)
{
    const double top = lane.top() + 30, bottom = lane.bottom() - 8;
    return bottom - std::clamp(gain, 0.0, 1.0) * (bottom - top);
}

QPointF MixTimeline::handlePos(Handle h, int j) const
{
    if (j < 0 || j >= tr_.size()) return {};
    const MixParams &p = tr_[j];
    const QRectF out = laneRect(j), in = laneRect(j + 1);
    const qint64 mix = clipStart(j + 1);
    switch (h) {
    case MixPoint: return {xOf(mix), in.top()};
    case FadeOutEnd: return {xOf(clipEnd(j) - p.fadeOutMs), gainY(out, 1.0)};     // a kiúsztatás kezdete
    case FadeInEnd: return {xOf(mix + p.fadeInMs), gainY(in, 1.0)};
    case StartLevel: return {xOf(mix), gainY(in, p.fadeInMs > 0 ? dbToGain(p.startLevelDb) : 1.0)};
    case Intro: return {xOf(mix + p.introMs - p.cueInMs), in.bottom() - 8};
    case TrimLeft: return {xOf(mix), in.center().y() + 10};
    case TrimRight: return {xOf(clipEnd(j)), out.center().y() + 10};
    case Block: return {xOf(mix) + 60, in.center().y() + 10};
    case VtBlock: return {xOf(mix + p.vtOffsetMs) + 10, laneRect(clips_.size()).center().y() + 10};
    case OvlBlock: return {xOf(mix + p.ovlOffsetMs) + 10, laneRect(clips_.size() + 1).center().y() + 10};
    default: return {};
    }
}

void MixTimeline::drawWave(QPainter &p, const QRectF &lane, const QVector<float> &peaks, qint64 durMs,
                           qint64 trackAtLeftMs, const QColor &color) const
{
    if (peaks.isEmpty() || durMs <= 0) return;
    const double mid = lane.center().y() + 10;
    const double maxAmp = lane.height() / 2.0 - 22;
    const int w = width();
    for (int x = 0; x < w; x += 2) {
        const qint64 t0 = trackAtLeftMs + qint64(double(x) / w * window_);
        const qint64 t1 = trackAtLeftMs + qint64(double(x + 2) / w * window_);
        if (t1 < 0 || t0 >= durMs) continue;
        const int from = int(std::clamp<qint64>(t0 * peaks.size() / durMs, 0, peaks.size() - 1));
        const int to = int(std::clamp<qint64>(t1 * peaks.size() / durMs, from, peaks.size() - 1));
        float v = 0.f;
        for (int i = from; i <= to; ++i) v = std::max(v, peaks[i]);
        const double amp = std::max(0.5, std::sqrt(std::min(1.f, v)) * maxAmp);
        p.fillRect(QRectF(x, mid - amp, 2, amp * 2), color);
    }
}

void MixTimeline::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    const int w = width();
    const int n = clips_.size();
    const QRectF vtLane = laneRect(n);
    p.fillRect(rect(), theme::panel);

    // Az átfedések sávja
    for (int j = 0; j < tr_.size(); ++j) {
        const double x0 = xOf(clipStart(j + 1)), x1 = xOf(clipEnd(j));
        if (x1 > x0) p.fillRect(QRectF(x0, laneRect(j).top(), x1 - x0, laneRect(j + 1).bottom() - laneRect(j).top()), theme::c("#20242c"));
    }

    // Vonalzó: a kijelölt átmenet mix pontjához viszonyított másodpercek
    QFont mono(theme::baseFamily());
    mono.setPixelSize(11);
    p.setFont(mono);
    const qint64 zero = clipStart(active_ + 1);
    qint64 step = 120000;
    for (qint64 s : {1000, 2000, 5000, 10000, 20000, 30000, 60000, 120000})
        if (double(s) / window_ * w >= 70) { step = s; break; }
    const qint64 first = (viewStart_ - zero) / step - 1;
    for (qint64 k = first; ; ++k) {
        const double x = xOf(zero + k * step);
        if (x > w) break;
        if (x < -80) continue;
        p.setPen(theme::c("#30353e"));
        p.drawLine(QPointF(x, 0), QPointF(x, kRuler));
        p.setPen(k == 0 ? theme::amberSoft : theme::muted);
        p.drawText(QPointF(x + 4, 16), k == 0 ? TR("mix pont")
                                             : TR("%1%2 mp").arg(k > 0 ? "+" : "−").arg(std::llabs(k * step) / 1000));
    }
    p.setPen(theme::c("#30353e"));
    p.drawLine(0, kRuler, w, kRuler);
    for (int lane = 1; lane <= n; ++lane) p.drawLine(QPointF(0, laneRect(lane).top()), QPointF(w, laneRect(lane).top()));

    // Hullámformák: halványan a teljes fájl, erősen az, ami ténylegesen szól
    for (int k = 0; k < n; ++k) {
        const QRectF lane = laneRect(k);
        const qint64 trackAtLeft = cue(k) + (viewStart_ - clipStart(k));
        drawWave(p, lane, clips_[k].peaks, clips_[k].durMs, trackAtLeft, kDim[k]);
        const double x0 = k == 0 ? 0 : std::max(0.0, xOf(clipStart(k)));
        const double x1 = k < tr_.size() ? std::min<double>(w, xOf(clipEnd(k))) : w;
        if (x1 > x0) {
            p.save();
            p.setClipRect(QRectF(x0, lane.top(), x1 - x0, lane.height()));
            drawWave(p, lane, clips_[k].peaks, clips_[k].durMs, trackAtLeft, kBright[k]);
            p.restore();
        }
        // A fájl vége
        const qint64 nat = naturalEnd(k);
        if (nat >= 0) {
            const double xe = xOf(nat);
            if (xe >= 0 && xe <= w) {
                p.setPen(QPen(theme::c("#6b7380"), 1, Qt::DashLine));
                p.drawLine(QPointF(xe, lane.top()), QPointF(xe, lane.bottom()));
            }
        }
    }
    // Voice trackek
    for (int j = 0; j < tr_.size(); ++j) {
        if (!tr_[j].vtItemId) continue;
        const qint64 at = clipStart(j + 1) + tr_[j].vtOffsetMs;
        const double x0 = xOf(at), x1 = xOf(at + vtLen(j));
        p.fillRect(QRectF(x0, vtLane.top() + 1, x1 - x0, vtLane.height() - 1), theme::c("#16303a"));
        drawWave(p, vtLane, vt_[j].peaks, vt_[j].durMs, viewStart_ - at, theme::c("#4fb6c9"));
    }
    // Ráfektetett elemek: a saját csatornájukon szólnak az átmenet fölött
    const QColor kOvl = theme::c("#b99cff");
    const bool ovlShown = hasOverlay();
    const QRectF ovlLane = laneRect(n + 1);
    if (ovlShown) {
        p.setPen(theme::c("#30353e"));
        p.drawLine(QPointF(0, ovlLane.top()), QPointF(w, ovlLane.top()));
        for (int j = 0; j < tr_.size(); ++j) {
            if (!tr_[j].ovlItemId) continue;
            const qint64 at = clipStart(j + 1) + tr_[j].ovlOffsetMs;
            const double x0 = xOf(at), x1 = xOf(at + ovlLen(j));
            p.fillRect(QRectF(x0, ovlLane.top() + 1, x1 - x0, ovlLane.height() - 1), theme::c("#2a2340"));
            drawWave(p, ovlLane, ovl_[j].peaks, ovl_[j].durMs, viewStart_ - at, kOvl);
            p.fillRect(QRectF(x0 - 1, ovlLane.top() + 1, 2, ovlLane.height() - 1), kOvl);
        }
    }

    p.setRenderHint(QPainter::Antialiasing);
    // Mix pontok: függőleges vonal a két érintett sávon és a voice track sávon át
    for (int j = 0; j < tr_.size(); ++j) {
        const double x = xOf(clipStart(j + 1));
        p.setPen(QPen(j == active_ ? theme::amber : theme::c("#8a6a2a"), 1.5, Qt::DashLine));
        p.drawLine(QPointF(x, laneRect(j).top()), QPointF(x, laneRect(j + 1).bottom()));
        p.drawLine(QPointF(x, vtLane.top()), QPointF(x, ovlShown ? ovlLane.bottom() : vtLane.bottom()));
    }

    // Intro vége
    for (int j = 0; j < tr_.size(); ++j) {
        if (tr_[j].introMs <= 0) continue;
        const QRectF lane = laneRect(j + 1);
        const double xi = xOf(clipStart(j + 1) + tr_[j].introMs - tr_[j].cueInMs);
        p.setPen(QPen(theme::blue, 1.5, Qt::DashLine));
        p.drawLine(QPointF(xi, lane.top() + 30), QPointF(xi, lane.bottom()));
        p.setFont(mono);
        p.setPen(theme::blueSoft);
        p.drawText(QPointF(xi + 10, lane.bottom() - 4), TR("intro vége ") + clockText(tr_[j].introMs));
    }

    // Szintgörbék elemenként: beúsztatás, teljes szint, kiúsztatás
    for (int k = 0; k < n; ++k) {
        const QRectF lane = laneRect(k);
        QPainterPath path;
        if (k == 0) {
            path.moveTo(-2, gainY(lane, 1.0));
        } else {
            const MixParams &in = tr_[k - 1];
            path.moveTo(xOf(clipStart(k)), gainY(lane, in.fadeInMs > 0 ? dbToGain(in.startLevelDb) : 1.0));
            path.lineTo(xOf(clipStart(k) + in.fadeInMs), gainY(lane, 1.0));
        }
        if (k < tr_.size()) {
            const MixParams &out = tr_[k];
            // Teljes szint a kiúsztatás kezdetéig, onnan a görbe az elem végéig.
            const qint64 end = clipEnd(k);
            const qint64 fadeStart = end - out.fadeOutMs;
            path.lineTo(xOf(fadeStart), gainY(lane, 1.0));
            if (out.fadeOutMs > 0) {
                const eter::FadeCurve curve = curveFromName(out.curve);
                for (int i = 1; i <= 40; ++i) {
                    const float f = i / 40.f;
                    path.lineTo(xOf(fadeStart + qint64(out.fadeOutMs * f)), gainY(lane, eter::fadeGain(curve, 1.f, 0.f, f)));
                }
            }
        } else {
            path.lineTo(w + 2, gainY(lane, 1.0));
        }
        p.setPen(QPen(kLine[k], 2));
        p.setBrush(Qt::NoBrush);
        p.drawPath(path);
    }

    // Hangerőgörbék: szerkesztő módban mindig, egyébként ha nem egyenesek.
    const QColor kEnv = theme::c("#f7f7f7");
    for (int k = 0; k < n; ++k) {
        const env::Envelope &e = env_[k];
        const bool flat = env::isFlat(e);
        if (!envMode_ && flat) continue;
        const QRectF lane = laneRect(k);
        const double x0 = k == 0 ? 0 : std::max(0.0, xOf(clipStart(k)));
        const double x1 = k < tr_.size() ? std::min<double>(w, xOf(clipEnd(k))) : w;
        if (x1 <= x0) continue;
        p.save();
        p.setClipRect(QRectF(x0, lane.top(), x1 - x0, lane.height()));
        QPainterPath path;
        path.moveTo(x0, envY(k, env::dbAt(e, itemMsAt(k, x0))));
        for (const env::Point &pt : e) path.lineTo(envX(k, pt.ms), envY(k, pt.db));
        path.lineTo(x1, envY(k, env::dbAt(e, itemMsAt(k, x1))));
        p.setPen(QPen(envMode_ ? kEnv : QColor(247, 247, 247, 150), envMode_ ? 2 : 1.5, envMode_ ? Qt::SolidLine : Qt::DashLine));
        p.setBrush(Qt::NoBrush);
        p.drawPath(path);
        for (int i = 0; i < e.size(); ++i) {
            const QPointF c(envX(k, e[i].ms), envY(k, e[i].db));
            const bool hot = envMode_ && k == envClip_ && i == envPoint_;
            p.setPen(QPen(theme::bg, 1.5));
            p.setBrush(hot ? theme::amber : kEnv);
            p.drawEllipse(c, envMode_ ? 5.5 : 3.5, envMode_ ? 5.5 : 3.5);
            if (hot || (envMode_ && e.size() <= 12)) {
                const QString t = std::abs(e[i].db) < 0.05 ? QStringLiteral("0 dB")
                                                           : QStringLiteral("%1 dB").arg(i18n::locale().toString(e[i].db, 'f', 1)).replace('-', QStringLiteral("−"));
                QFont f = font();
                f.setPixelSize(11);
                p.setFont(f);
                p.setPen(hot ? theme::amber : kEnv);
                p.drawText(QPointF(c.x() + 8, c.y() - 7), t);
            }
        }
        p.restore();
    }

    // Az elemek széle: itt fogható meg az elem eleje és vége
    auto edge = [&](double x, const QRectF &lane, const QColor &c, bool left) {
        p.setPen(Qt::NoPen);
        p.setBrush(c);
        p.drawRect(QRectF(x - 1.5, lane.top() + 30, 3, lane.height() - 34));
        const double cy = lane.center().y() + 10;
        p.drawRoundedRect(QRectF(left ? x - 1.5 : x - 6.5, cy - 12, 8, 24), 2, 2);
    };
    for (int j = 0; j < tr_.size(); ++j) {
        edge(xOf(clipEnd(j)), laneRect(j), kTag[j], false);
        edge(xOf(clipStart(j + 1)), laneRect(j + 1), kTag[j + 1], true);
    }

    // Fogópontok
    auto square = [&](Handle h, int j, const QColor &c) {
        const QPointF pos = handlePos(h, j);
        p.setPen(QPen(theme::bg, 2));
        p.setBrush(c);
        p.drawRoundedRect(QRectF(pos.x() - 6, pos.y() - 6, 12, 12), 2, 2);
    };
    for (int j = 0; j < tr_.size(); ++j) {
        square(MixPoint, j, theme::amber);
        square(FadeOutEnd, j, kLine[j]);
        square(FadeInEnd, j, kLine[j + 1]);
        if (tr_[j].fadeInMs > 0) square(StartLevel, j, kLine[j + 1]);
        if (tr_[j].introMs > 0) square(Intro, j, theme::blue);
    }

    // Lejátszófej
    if (playhead_ >= 0) {
        const double xp = xOf(playhead_);
        p.setPen(QPen(theme::c(QColor(Qt::white)), 2));
        p.drawLine(QPointF(xp, kRuler), QPointF(xp, height()));
    }

    // Sávcímkék
    QFont label = font();
    label.setPixelSize(12);
    p.setFont(label);
    auto tag = [&](const QRectF &lane, const QString &num, const QColor &c, const QString &text) {
        const int numW = p.fontMetrics().horizontalAdvance(num);
        const int tw = p.fontMetrics().horizontalAdvance(text) + numW + 34;
        p.setPen(Qt::NoPen);
        p.setBrush(theme::bg);
        p.drawRoundedRect(QRectF(8, lane.top() + 6, std::min<double>(tw, w - 16), 20), 3, 3);
        p.setPen(c);
        p.drawText(QPointF(16, lane.top() + 20), num);
        p.setPen(theme::text);
        p.drawText(QRectF(26 + numW, lane.top() + 6, w - 60, 20), Qt::AlignVCenter | Qt::AlignLeft,
                   p.fontMetrics().elidedText(text, Qt::ElideRight, w - 60));
    };
    for (int k = 0; k < n; ++k) {
        QString text = clips_[k].title;
        // Ennyi szól belőle ténylegesen (ha mindkét vége ismert)
        const qint64 end = clipEnd(k);
        if (k > 0 && end >= 0) text += TR("   ·   adásban %1").arg(clockText(end - clipStart(k)));
        tag(laneRect(k), QString::number(k + 1), kTag[k], text);
    }
    QStringList vtNames;
    for (int j = 0; j < tr_.size(); ++j)
        if (tr_[j].vtItemId) vtNames << vt_[j].title;
    tag(vtLane, TR("VT"), theme::c("#7fd6e8"),
        TR("VOICE TRACK   ") + (vtNames.isEmpty() ? TR("nincs") : vtNames.join(QStringLiteral(" · "))));
    if (ovlShown) {
        QStringList names;
        for (int j = 0; j < tr_.size(); ++j)
            if (tr_[j].ovlItemId) names << tr_[j].ovlTitle;
        tag(ovlLane, TR("RÁF"), kOvl, TR("RÁFEKTETVE   ") + names.join(QStringLiteral(" · ")));
    }
    // Húzás közben: a harmadik elem a második eleje elé került – elengedve a második ráfekszik.
    if (drag_.h != None && overlayPending()) {
        const QRectF mid = laneRect(1);
        p.setRenderHint(QPainter::Antialiasing);
        p.fillRect(mid.adjusted(0, 26, 0, 0), QColor(185, 156, 255, 40));
        QFont f = font();
        f.setPixelSize(13);
        f.setBold(true);
        p.setFont(f);
        const QString hint = TR("Engedd el: a(z) „%1” ráfekszik az 1 → 3 átmenetre, és mindhárom szólhat egyszerre").arg(clips_[1].title);
        QRectF box = QFontMetricsF(f).boundingRect(mid.adjusted(24, 30, -24, -4), Qt::AlignCenter | Qt::TextWordWrap, hint);
        box.adjust(-10, -6, 10, 6);
        p.setPen(Qt::NoPen);
        p.setBrush(QColor(16, 13, 26, 230));
        p.drawRoundedRect(box, 5, 5);
        p.setPen(kOvl);
        p.drawText(box, Qt::AlignCenter | Qt::TextWordWrap, hint);
    }
}

MixTimeline::Hit MixTimeline::hitTest(const QPointF &pos) const
{
    Hit hit;
    // 1. A szintgörbe négyzetei
    double best = 11.0;
    for (int j = 0; j < tr_.size(); ++j) {
        for (Handle h : {FadeOutEnd, FadeInEnd, StartLevel, Intro, MixPoint}) {
            if (h == StartLevel && tr_[j].fadeInMs <= 0) continue;
            if (h == Intro && tr_[j].introMs <= 0) continue;
            const QPointF hp = handlePos(h, j);
            const double d = std::hypot(hp.x() - pos.x(), hp.y() - pos.y());
            if (d < best) {
                best = d;
                hit = {h, j};
            }
        }
    }
    if (hit.h != None) return hit;
    // 2. Az elemek széle
    for (int j = 0; j < tr_.size(); ++j) {
        const QRectF out = laneRect(j), in = laneRect(j + 1);
        if (pos.y() > in.top() + 28 && pos.y() < in.bottom() && std::abs(pos.x() - xOf(clipStart(j + 1))) < 7) return {TrimLeft, j};
        if (pos.y() > out.top() + 28 && pos.y() < out.bottom() && std::abs(pos.x() - xOf(clipEnd(j))) < 7) return {TrimRight, j};
    }
    // 3. Ráfektetett elem
    if (hasOverlay()) {
        const QRectF ovlLane = laneRect(clips_.size() + 1);
        if (ovlLane.contains(pos)) {
            for (int j = 0; j < tr_.size(); ++j) {
                if (!tr_[j].ovlItemId) continue;
                const qint64 at = clipStart(j + 1) + tr_[j].ovlOffsetMs;
                if (pos.x() >= xOf(at) - 4 && pos.x() <= xOf(at + ovlLen(j))) return {OvlBlock, j};
            }
            return hit;
        }
    }
    // 4. Voice track
    const QRectF vtLane = laneRect(clips_.size());
    if (vtLane.contains(pos)) {
        for (int j = 0; j < tr_.size(); ++j) {
            if (!tr_[j].vtItemId) continue;
            const qint64 at = clipStart(j + 1) + tr_[j].vtOffsetMs;
            if (pos.x() >= xOf(at) && pos.x() <= xOf(at + vtLen(j))) return {VtBlock, j};
        }
        return hit;
    }
    // 4. Az elem teste: a bejövő elem (és vele a mix pont) mozgatása
    for (int j = tr_.size() - 1; j >= 0; --j) {
        const QRectF in = laneRect(j + 1);
        if (in.contains(pos) && pos.x() > xOf(clipStart(j + 1)) &&
            (j + 1 >= tr_.size() || pos.x() < xOf(clipEnd(j + 1))))
            return {Block, j};
    }
    return hit;
}

void MixTimeline::mousePressEvent(QMouseEvent *e)
{
    if (envMode_) {
        // Görbeszerkesztés: pont megfogása, jobb gombbal törlése; üres helyre kattintva új pont a görbén.
        const QPointF pos = e->position();
        int k = -1, i = -1;
        const bool onPoint = envPointAt(pos, &k, &i);
        if (e->button() == Qt::RightButton) {
            if (onPoint) {
                env_[k].remove(i);
                envClip_ = envPoint_ = -1;
                update();
                emit envelopeEdited(k);
            }
            return;
        }
        if (e->button() != Qt::LeftButton) return;
        if (!onPoint) {
            k = laneAt(pos);
            if (k < 0 || env_[k].size() >= env::kMaxPoints) return;
            const qint64 ms = std::max<qint64>(0, itemMsAt(k, pos.x()));
            env::Point pt{round100(ms), env::dbAt(env_[k], ms)};
            env_[k].append(pt);
            env::normalize(env_[k]);
            for (i = 0; i < env_[k].size(); ++i)
                if (env_[k][i].ms == pt.ms) break;
            emit envelopeEdited(k);
        }
        envClip_ = k;
        envPoint_ = i;
        pressPos_ = pos;
        pressed_ = true;
        moved_ = false;
        update();
        return;
    }
    if (e->button() != Qt::LeftButton) return;
    const QPointF pos = e->position();
    pressPos_ = pos;
    pressed_ = true;
    moved_ = false;
    drag_ = hitTest(pos);
    if (drag_.h == None) return;
    const int j = drag_.j;
    setActive(j);
    // Innentől a kimenő elem vége rögzített érték: a csúsztatás nem viszi magával.
    if (tr_[j].outEndMs <= 0) tr_[j].outEndMs = outEndTrack(j);
    const qint64 t = msAt(pos.x());
    switch (drag_.h) {
    case Block:
    case MixPoint:
    case TrimLeft: dragOffsetMs_ = double(t - clipStart(j + 1)); break;
    case TrimRight: dragOffsetMs_ = double(t - clipEnd(j)); break;
    case VtBlock: dragOffsetMs_ = double(t - (clipStart(j + 1) + tr_[j].vtOffsetMs)); break;
    case OvlBlock: dragOffsetMs_ = double(t - (clipStart(j + 1) + tr_[j].ovlOffsetMs)); break;
    default: dragOffsetMs_ = 0; break;
    }
}

void MixTimeline::mouseMoveEvent(QMouseEvent *e)
{
    const QPointF pos = e->position();
    if (envMode_) {
        if (envClip_ < 0 || !pressed_) {
            int k, i;
            setCursor(envPointAt(pos, &k, &i) ? Qt::SizeAllCursor : laneAt(pos) >= 0 ? Qt::CrossCursor : Qt::ArrowCursor);
            return;
        }
        if (!moved_ && (pos - pressPos_).manhattanLength() <= 3) return;
        moved_ = true;
        env::Envelope &e = env_[envClip_];
        if (envPoint_ < 0 || envPoint_ >= e.size()) return;
        // Időben a szomszédos pontok között marad, a szint dB-ben fél decibelenként.
        const qint64 lo = envPoint_ > 0 ? e[envPoint_ - 1].ms + 100 : 0;
        const qint64 hi = envPoint_ + 1 < e.size() ? e[envPoint_ + 1].ms - 100 : std::numeric_limits<qint64>::max();
        e[envPoint_].ms = std::clamp<qint64>(round100(itemMsAt(envClip_, pos.x())), lo, std::max(lo, hi));
        e[envPoint_].db = dbAtY(envClip_, pos.y());
        update();
        emit envelopeEdited(envClip_);
        return;
    }
    if (drag_.h == None) {
        // Kurzor: jelzi, mi fogható meg.
        const Hit h = hitTest(pos);
        setCursor(h.h == None ? Qt::ArrowCursor
                  : (h.h == Block || h.h == VtBlock || h.h == OvlBlock) ? Qt::SizeHorCursor
                  : (h.h == TrimLeft || h.h == TrimRight) ? Qt::SplitHCursor : Qt::PointingHandCursor);
        if (pressed_ && (pos - pressPos_).manhattanLength() > 4) moved_ = true;
        return;
    }
    // Néhány képpontnyi remegés még kattintás: nem módosít semmit.
    if (!moved_ && (pos - pressPos_).manhattanLength() <= 4) return;
    moved_ = true;
    const int j = drag_.j;
    MixParams &p = tr_[j];
    const qint64 t = msAt(pos.x()) - qint64(dragOffsetMs_);
    const qint64 outDur = clips_[j].durMs;
    qint64 minMix = cue(j) + 200;
    // Hármas nézetben a harmadik elem a második eleje elé is húzható (ráfektetés), de az első elem elé nem.
    if ((drag_.h == Block || drag_.h == MixPoint) && j == 1 && clips_.size() == 3 && !tr_[0].ovlItemId && !tr_[1].ovlItemId)
        minMix = std::min(minMix, cue(1) - clipStart(1) + 200);
    const qint64 maxMix = outDur > 0 ? outDur : std::max<qint64>(p.mixOutMs, minMix) + 600000;
    auto setNextStart = [&](qint64 timelineMs) {
        // A következő elem kezdete az idővonalon → a kimenő elem mix pontja a saját idejében.
        p.mixOutMs = round100(std::clamp<qint64>(cue(j) + (timelineMs - clipStart(j)), minMix, maxMix));
    };
    switch (drag_.h) {
    case MixPoint:
    case Block:
        // Csúsztatás: csak a következő elem kezdete változik, a kimenő elem hossza nem.
        setNextStart(t);
        break;
    case TrimRight: {
        // Az elem vége: itt hallgat el. A következő elem a helyén marad.
        const qint64 end = cue(j) + (t - clipStart(j));
        p.outEndMs = round100(std::clamp<qint64>(end, p.mixOutMs, outDur > 0 ? outDur : end));
        break;
    }
    case TrimLeft: {
        // Az elem eleje: a tartalom a helyén marad, csak később kezdődik (vagy korábban).
        qint64 d = round100(t - clipStart(j + 1));
        d = std::max(d, -p.cueInMs);
        d = std::clamp<qint64>(d, minMix - p.mixOutMs, maxMix - p.mixOutMs);
        const qint64 inDur = clips_[j + 1].durMs;
        if (inDur > 0) d = std::min(d, inDur - 500 - p.cueInMs);
        p.cueInMs += d;
        p.mixOutMs += d;
        break;
    }
    case FadeOutEnd:
        // A kiúsztatás kezdete: innen halkul az elem a végéig.
        p.fadeOutMs = round100(std::clamp<qint64>(clipEnd(j) - msAt(pos.x()), 0, 60000));
        break;
    case FadeInEnd:
        p.fadeInMs = round100(std::clamp<qint64>(msAt(pos.x()) - clipStart(j + 1), 0, 15000));
        break;
    case StartLevel: {
        const QRectF lane = laneRect(j + 1);
        const double top = lane.top() + 30, bottom = lane.bottom() - 8;
        const double gain = std::clamp((bottom - pos.y()) / (bottom - top), 0.01, 1.0);
        p.startLevelDb = std::round(std::clamp(20.0 * std::log10(gain), -40.0, 0.0) * 2) / 2;
        break;
    }
    case Intro:
        p.introMs = round100(std::max<qint64>(100, p.cueInMs + (msAt(pos.x()) - clipStart(j + 1))));
        break;
    case VtBlock:
        p.vtOffsetMs = round100(std::clamp<qint64>(t - clipStart(j + 1), -120000, 120000));
        break;
    case OvlBlock:
        p.ovlOffsetMs = round100(std::clamp<qint64>(t - clipStart(j + 1), -120000, 120000));
        break;
    default: break;
    }
    // A vég nem lehet a mix pont előtt (nem maradhat csend), a kiúsztatás nem lehet hosszabb az elemnél.
    p.outEndMs = std::max(p.outEndMs, p.mixOutMs);
    p.fadeOutMs = std::clamp<qint64>(p.fadeOutMs, 0, std::max<qint64>(0, p.outEndMs - cue(j)));
    update();
    emit paramsEdited(j);
}

void MixTimeline::mouseDoubleClickEvent(QMouseEvent *e)
{
    // Dupla kattintás egy ponton: törlés.
    if (!envMode_) return QWidget::mouseDoubleClickEvent(e);
    int k, i;
    if (envPointAt(e->position(), &k, &i)) {
        env_[k].remove(i);
        envClip_ = envPoint_ = -1;
        pressed_ = false;
        update();
        emit envelopeEdited(k);
    }
}

void MixTimeline::mouseReleaseEvent(QMouseEvent *e)
{
    if (envMode_) {
        pressed_ = moved_ = false;
        update();
        return;
    }
    const bool drop = moved_ && (drag_.h == Block || drag_.h == MixPoint) && drag_.j == 1 && overlayPending();
    const bool click = pressed_ && !moved_ && e->button() == Qt::LeftButton && !clips_.isEmpty();
    drag_ = Hit();
    pressed_ = moved_ = false;
    update();
    if (drop) emit overlayDropped();
    else if (click) emit timeClicked(std::max<qint64>(0, msAt(pressPos_.x())));
}

void MixTimeline::wheelEvent(QWheelEvent *e)
{
    // Vízszintes görgő vagy Shift + görgő: lapozás az időben; sima görgő: nagyítás.
    const QPoint d = e->angleDelta();
    if (d.x() != 0 || (e->modifiers() & Qt::ShiftModifier)) {
        const int delta = d.x() != 0 ? d.x() : d.y();
        setViewStart(viewStart_ - window_ * delta / 1200);
        return;
    }
    if (d.y() != 0) zoomAt(d.y() > 0 ? window_ / 2 : window_ * 2, e->position().x());   // a kurzor alatti pont marad a helyén
}

// ================================================================ oldal

static QFrame *panel()
{
    auto *f = new QFrame;
    f->setObjectName("panel");
    return f;
}

static const eter::Engine::Channel kClipCh[3] = {eter::Engine::Pfl, eter::Engine::Pfl2, eter::Engine::Pfl4};
static const eter::Engine::Channel kVtCh[2] = {eter::Engine::Pfl3, eter::Engine::Pfl5};
static const eter::Engine::Channel kOvlCh[2] = {eter::Engine::Pfl6, eter::Engine::Pfl7};

MixEditorPage::MixEditorPage(Database *db, eter::Engine *engine, QWidget *parent)
    : QWidget(parent), db_(db), engine_(engine), cancel_(std::make_shared<std::atomic<bool>>(false))
{
    autoMixDb_ = db_->setting("auto_mix_threshold_db", "-24").toDouble();
    smart_ = loadSmartMix(db_);
    defaultFadeMs_ = std::clamp(db_->setting("default_fade_out_ms", "2500").toInt(), 100, 15000);

    auto *root = new QHBoxLayout(this);
    root->setContentsMargins(0, 0, 0, 0);
    root->setSpacing(8);

    // Idővonal
    auto *tl = panel();
    auto *tv = new QVBoxLayout(tl);
    tv->setContentsMargins(1, 1, 1, 1);
    tv->setSpacing(0);
    auto *head = new WrapHeader;
    head->setObjectName("panelHeader");
    auto *h = new QHBoxLayout(head);
    h->setContentsMargins(10, 8, 10, 8);
    h->setSpacing(8);
    auto *nav = new QHBoxLayout;
    auto *tools = new FlowBox;
    auto *th = tools->flow;
    th->setSpacing(8);
    head->box = h;
    head->tools = tools;
    auto *prev = new QPushButton(QStringLiteral("‹"));
    Access::free(prev);
    prev->setAccessibleName(TR("Előző átmenet"));
    prev->setToolTip(TR("Előző átmenet"));
    auto *nextBtn = new QPushButton(QStringLiteral("›"));
    Access::free(nextBtn);
    nextBtn->setAccessibleName(TR("Következő átmenet"));
    nextBtn->setToolTip(TR("Következő átmenet"));
    title_ = new ElideLabel;
    title_->setObjectName("panelTitle");
    title_->setTextFormat(Qt::PlainText);
    title_->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    triple_ = new QPushButton(TR("3 elem"));
    Access::free(triple_);
    triple_->setCheckable(true);
    triple_->setToolTip(TR("Három egymást követő elem és a köztük lévő két átmenet szerkesztése egyszerre"));
    triple_->setChecked(QSettings().value("mix/triple", false).toBool());
    triple_->setProperty("active", triple_->isChecked());
    previewBtn_ = new QPushButton(TR("Előhallgatás"));
    Access::free(previewBtn_);
    previewBtn_->setIcon(theme::icon(theme::Icon::Play, theme::text));
    previewBtn_->setToolTip(TR("Az átmenet meghallgatása az előhallgatás kimenetén, a mix pont előtt 5 másodperccel indítva. Az adást nem érinti."));
    loop_ = new QCheckBox(TR("Ismétlés"));
    Access::free(loop_);
    loop_->setToolTip(TR("Az előhallgatás a végén újraindul, a közben módosított beállításokkal"));
    loop_->setChecked(QSettings().value("mix/loop", false).toBool());
    auto *zoomOut = new QPushButton(QStringLiteral("−"));
    Access::free(zoomOut);
    zoomOut->setAccessibleName(TR("Kicsinyítés"));
    auto *zoomIn = new QPushButton(QStringLiteral("+"));
    Access::free(zoomIn);
    zoomIn->setAccessibleName(TR("Nagyítás"));
    auto *zoomLabel = new QLabel;
    zoomLabel->setObjectName("mono");
    nav->addWidget(prev);
    nav->addWidget(nextBtn);
    nav->addWidget(title_, 1);
    h->addLayout(nav, 1);
    h->addWidget(tools);
    envBtn_ = new QPushButton(TR("Hangerőgörbe"));
    envBtn_->setCheckable(true);
    envBtn_->setToolTip(TR("Az elemek hangerejének szerkesztése a hullámformán: pontok letétele és húzása. A görbe az elemhez "
                           "tartozik, bárhol szól, így szól."));
    th->addWidget(triple_);
    th->addWidget(envBtn_);
    th->addWidget(previewBtn_);
    th->addWidget(loop_);
    th->addWidget(zoomOut);
    th->addWidget(zoomLabel);
    th->addWidget(zoomIn);
    tv->addWidget(head);
    autoBanner_ = new QLabel(TR("Automatikus mix van bekapcsolva: a két zene közti átmeneteket a program keveri, az itt mentett "
                                "beállításuk most nem érvényes (a voice track igen). A nem zenei elemek (jingle, hírek, reklám) "
                                "átmenetei a mentett beállítás szerint szólnak. A felső sáv „Mix editor” gombjával válthatsz."));
    autoBanner_->setWordWrap(true);
    autoBanner_->setStyleSheet(QStringLiteral("QLabel { background: #2a2414; color: #ffd58a; border: 1px solid #5a4313;"
                                              " border-radius: 4px; padding: 6px 10px; }"));
    autoBanner_->hide();
    tv->addWidget(autoBanner_);
    envHint_ = new QLabel(TR("Hangerőgörbe: kattints egy elem sávjára, és a görbén új pont jelenik meg · húzd a pontot: "
                             "fel-le a szint (0 … −40 dB), oldalra az idő · jobb gomb vagy dupla kattintás: a pont törlése · "
                             "a görbe a Mentéssel kerül az elemhez."));
    envHint_->setWordWrap(true);
    envHint_->setStyleSheet(QStringLiteral("QLabel { background: #262626; color: #f2f2f2; border: 1px solid #4a4a4a;"
                                           " border-radius: 4px; padding: 6px 10px; }"));
    envHint_->hide();
    tv->addWidget(envHint_);
    timeline_ = new MixTimeline;
    tv->addWidget(timeline_, 1);
    hscroll_ = new QScrollBar(Qt::Horizontal);
    hscroll_->setObjectName("mixScroll");
    hscroll_->setAccessibleName(TR("Idővonal görgetése"));
    hscroll_->setToolTip(TR("Az idővonal görgetése (Shift + görgő is)"));
    tv->addWidget(hscroll_);
    auto *foot = new QFrame;
    foot->setObjectName("panelFooter");
    auto *fh = new QHBoxLayout(foot);
    fh->setContentsMargins(10, 7, 10, 7);
    state_ = new QLabel;
    state_->setObjectName("small");
    // A hosszú súgósor rövidül, ha nem fér ki: ne szabja meg az idővonal legkisebb szélességét
    // (különben az átmenetlista összenyomódik).
    auto *hint = new ElidedLabel(TR("Húzható: az elemek teste és két széle, a négyzetek, a voice track · görgő: nagyítás, Shift + görgő: lapozás"));
    hint->setObjectName("small");
    hint->setToolTip(TR("Az elem teste: az elem (és a mix pont) elmozdul; az előtte lévő elem hossza nem változik.\n"
        "Az elem jobb széle: itt hallgat el az elem.\n"
        "Az elem bal széle: az eleje levágódik, a tartalom a helyén marad.\n"
        "Négyzetek: a kiúsztatás kezdete, a beúsztatás hossza, a kezdő szint, az intro vége."));
    fh->addWidget(state_);
    fh->addSpacing(12);
    fh->addWidget(hint, 1);
    tv->addWidget(foot);

    // Az átmenetek listája az idővonal mellett
    auto *lp = panel();
    lp->setMinimumWidth(240);
    auto *lv = new QVBoxLayout(lp);
    lv->setContentsMargins(1, 1, 1, 1);
    lv->setSpacing(0);
    auto *lhead = new QFrame;
    lhead->setObjectName("panelHeader");
    auto *lh = new QHBoxLayout(lhead);
    lh->setContentsMargins(10, 8, 10, 8);
    auto *ltitle = new QLabel(TR("Átmenetek"));
    ltitle->setObjectName("panelTitle");
    lh->addWidget(ltitle);
    lhead->setMinimumHeight(46);
    lv->addWidget(lhead);
    table_ = new QTableWidget(0, 3);
    table_->setHorizontalHeaderLabels({TR("Időpont"), TR("Kimenő → bejövő"), TR("Mix")});
    table_->verticalHeader()->hide();
    table_->verticalHeader()->setDefaultSectionSize(44);
    table_->setShowGrid(false);
    table_->setSelectionBehavior(QAbstractItemView::SelectRows);
    table_->setSelectionMode(QAbstractItemView::SingleSelection);
    table_->setEditTriggers(QAbstractItemView::NoEditTriggers);
    table_->setFrameShape(QFrame::NoFrame);
    table_->setWordWrap(false);              // a két sort mi törjük; a hosszú cím a sor végén rövidül
    table_->setTextElideMode(Qt::ElideRight);
    table_->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    auto *hh = table_->horizontalHeader();
    hh->setDefaultAlignment(Qt::AlignLeft | Qt::AlignVCenter);
    hh->setHighlightSections(false);
    hh->setSectionResizeMode(1, QHeaderView::Stretch);
    table_->setColumnWidth(0, 72);
    table_->setColumnWidth(2, 60);
    makeColumnsResizable(table_, QStringLiteral("mixEditor"));
    lv->addWidget(table_, 1);

    auto *split = new QSplitter(Qt::Horizontal);
    split->setHandleWidth(8);
    split->setChildrenCollapsible(false);
    split->addWidget(tl);
    split->addWidget(lp);
    split->setStretchFactor(0, 1);
    split->setStretchFactor(1, 0);
    split->setSizes({700, 360});

    // Jobb oldal: számszerű beállítások (görgethető, ha nem fér ki)
    auto *right = panel();
    right->setFixedWidth(346);
    auto *rightOuter = new QVBoxLayout(right);
    rightOuter->setContentsMargins(1, 1, 1, 1);
    rightOuter->setSpacing(0);

    // Hármas nézetben: melyik átmenetet mutatják a mezők
    actRow_ = new QFrame;
    actRow_->setObjectName("panelHeader");
    auto *al = new QHBoxLayout(actRow_);
    al->setContentsMargins(10, 8, 10, 8);
    al->setSpacing(6);
    for (int j = 0; j < 2; ++j) {
        act_[j] = new QPushButton(j == 0 ? TR("1 → 2 átmenet") : TR("2 → 3 átmenet"));
        Access::free(act_[j]);
        act_[j]->setCheckable(true);
        act_[j]->setToolTip(TR("Az alábbi mezők ezt az átmenetet mutatják"));
        al->addWidget(act_[j], 1);
        connect(act_[j], &QPushButton::clicked, this, [this, j] { timeline_->setActive(j); showParams(); });
    }
    rightOuter->addWidget(actRow_);

    auto *scroll = new QScrollArea;
    scroll->setFrameShape(QFrame::NoFrame);
    scroll->setWidgetResizable(true);
    scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    auto *inner = new QWidget;
    auto *rv = new QVBoxLayout(inner);
    rv->setContentsMargins(13, 10, 13, 10);
    rv->setSpacing(7);
    scroll->setWidget(inner);
    rightOuter->addWidget(scroll, 1);

    auto spin = [](double min, double max, double step, const QString &suffix) {
        auto *s = new QDoubleSpinBox;
        s->setRange(min, max);
        s->setSingleStep(step);
        s->setDecimals(1);
        s->setSuffix(suffix);
        s->setLocale(i18n::locale());
        return s;
    };
    auto cap = [&](const QString &text) {
        auto *c = new QLabel(text);
        c->setObjectName("caption");
        c->setTextFormat(Qt::PlainText);
        rv->addWidget(c);
        return c;
    };
    outCaption_ = cap(TR("KIMENŐ ELEM"));
    auto *f1 = new QFormLayout;
    f1->setVerticalSpacing(6);
    mixOut_ = spin(0, 36000, 0.1, TR(" mp"));
    mixOut_->setToolTip(TR("A kimenő elem ezen pontján indul a bejövő"));
    mixClock_ = new QLabel;
    mixClock_->setObjectName("mono");
    auto *mixRow = new QHBoxLayout;
    mixRow->addWidget(mixOut_, 1);
    mixRow->addWidget(mixClock_);
    fadeOut_ = spin(0, 60, 0.1, TR(" mp"));
    fadeOut_->setToolTip(TR("A kimenő elem a vége előtt ennyi idő alatt halkul el; 0: nincs kiúsztatás"));
    outEnd_ = spin(0, 36000, 0.1, TR(" mp"));
    outEnd_->setToolTip(TR("A kimenő elem itt hallgat el (a saját idejében). A csúsztatás nem változtat rajta, csak te."));
    curve_ = new QComboBox;
    curve_->addItem(TR("S-görbe"), "scurve");
    curve_->addItem(TR("Lineáris"), "linear");
    curve_->addItem(TR("Logaritmikus"), "log");
    f1->addRow(TR("Mix pont"), mixRow);
    f1->addRow(TR("Elem vége"), outEnd_);
    f1->addRow(TR("Kiúsztatás"), fadeOut_);
    f1->addRow(TR("Görbe"), curve_);
    rv->addLayout(f1);

    rv->addSpacing(2);
    inCaption_ = cap(TR("BEJÖVŐ ELEM"));
    auto *f2 = new QFormLayout;
    f2->setVerticalSpacing(6);
    cueIn_ = spin(0, 36000, 0.1, TR(" mp"));
    cueIn_->setToolTip(TR("A bejövő elem innen indul; ami előtte van, nem szól"));
    fadeIn_ = spin(0, 15, 0.1, TR(" mp"));
    startLevel_ = spin(-40, 0, 0.5, TR(" dB"));
    intro_ = spin(0, 600, 0.1, TR(" mp"));
    intro_->setSpecialValueText(TR("nincs"));
    intro_->setToolTip(TR("Az ének kezdete a számban. A lejátszó eddig visszaszámlál; mindig a számhoz mentődik."));
    f2->addRow(TR("Kezdőpont"), cueIn_);
    f2->addRow(TR("Beúsztatás"), fadeIn_);
    f2->addRow(TR("Kezdő szint"), startLevel_);
    f2->addRow(TR("Intro vége"), intro_);
    rv->addLayout(f2);

    rv->addSpacing(2);
    QLabel *vtCap = cap(TR("VOICE TRACK"));
    vtName_ = new QLabel;
    vtName_->setObjectName("small");
    vtName_->setTextFormat(Qt::PlainText);
    vtName_->setWordWrap(true);
    rv->addWidget(vtName_);
    auto *vtButtons = new QHBoxLayout;
    vtButtons->setSpacing(6);
    recordBtn_ = new QPushButton(TR("Felvétel"));
    recordBtn_->setToolTip(TR("Mikrofonfelvétel: az átmenet közben szól az előhallgatáson, te pedig rábeszélsz. Fejhallgatóval használd."));
    vtFile_ = new QPushButton(TR("Fájl…"));
    vtLibrary_ = new QPushButton(TR("Hangtár…"));
    vtRemove_ = new QPushButton(TR("Törlés"));
    vtRemove_->setToolTip(TR("A voice track levétele erről az átmenetről (a hangtárban megmarad)"));
    vtButtons->addWidget(recordBtn_);
    vtButtons->addWidget(vtFile_);
    vtButtons->addWidget(vtLibrary_);
    vtButtons->addWidget(vtRemove_);
    rv->addLayout(vtButtons);
    auto *f3 = new QFormLayout;
    f3->setVerticalSpacing(6);
    vtOffset_ = spin(-120, 120, 0.1, TR(" mp"));
    vtOffset_->setToolTip(TR("A voice track kezdése a mix ponthoz képest; negatív érték: előtte"));
    vtDuck_ = spin(-30, 0, 0.5, TR(" dB"));
    vtDuck_->setToolTip(TR("Ennyivel halkul a zene, amíg a voice track szól"));
    f3->addRow(TR("Kezdés"), vtOffset_);
    f3->addRow(TR("Zene alatta"), vtDuck_);
    rv->addLayout(f3);

    // Ráfektetett elem (csak ha van ezen az átmeneten)
    ovlBox_ = new QWidget;
    auto *ov = new QVBoxLayout(ovlBox_);
    ov->setContentsMargins(0, 4, 0, 0);
    ov->setSpacing(6);
    auto *ovlCap = new QLabel(TR("RÁFEKTETETT ELEM"));
    ovlCap->setObjectName("caption");
    ov->addWidget(ovlCap);
    ovlName_ = new QLabel;
    ovlName_->setObjectName("small");
    ovlName_->setTextFormat(Qt::PlainText);
    ovlName_->setWordWrap(true);
    ov->addWidget(ovlName_);
    auto *f4 = new QFormLayout;
    f4->setVerticalSpacing(6);
    ovlOffset_ = spin(-120, 120, 0.1, TR(" mp"));
    ovlOffset_->setToolTip(TR("A ráfektetett elem kezdése a mix ponthoz (a bejövő elem indulásához) képest; negatív érték: előtte"));
    ovlDuck_ = spin(-30, 0, 0.5, TR(" dB"));
    ovlDuck_->setToolTip(TR("Ennyivel halkul a zene, amíg a ráfektetett elem szól (0: nem halkul)"));
    f4->addRow(TR("Kezdés"), ovlOffset_);
    f4->addRow(TR("Zene alatta"), ovlDuck_);
    ov->addLayout(f4);
    ovlRemove_ = new QPushButton(TR("Önálló elemként"));
    ovlRemove_->setToolTip(TR("A ráfektetés megszüntetése: az elem újra a saját helyén, a lejátszókon szól"));
    ov->addWidget(ovlRemove_);
    rv->insertWidget(rv->indexOf(vtCap), ovlBox_);         // a voice track fölött, hogy görgetés nélkül látsszon
    ovlBox_->setVisible(false);

    rv->addSpacing(2);
    cap(TR("MENTÉS HELYE"));
    scopePair_ = new QRadioButton(TR("Csak ez az átmenet"));
    scopePair_->setChecked(true);
    scopePair_->setToolTip(TR("Az adott playlist-sorokhoz kötve; ha a sorrend megváltozik, érvényét veszti."));
    scopeItems_ = new QRadioButton(TR("Alapértelmezés a számokhoz"));
    scopeItems_->setToolTip(TR("A kimenő számhoz a mix pont és a kiúsztatás, a bejövőhöz a kezdőpont kerül; ezután mindig így szólnak. Voice track így nem menthető."));
    rv->addWidget(scopePair_);
    rv->addWidget(scopeItems_);
    rv->addStretch(1);
    save_ = new QPushButton(TR("Mentés"));
    save_->setProperty("accent", true);
    save_->setProperty("tall", true);
    reset_ = new QPushButton(TR("Visszaállítás automatikusra"));
    reset_->setToolTip(TR("Törli a kijelölt átmenethez mentett egyedi mixet; ha a számokhoz mentés van kijelölve, azok alapértelmezését is"));
    // A mentés gombjai a görgethető rész alatt, mindig láthatóan.
    auto *actions = new QVBoxLayout;
    actions->setContentsMargins(13, 8, 13, 12);
    actions->setSpacing(7);
    autoSave_ = new QCheckBox(TR("Automatikus mentés"));
    autoSave_->setToolTip(TR("A módosítás után néhány másodperccel, és másik átmenet megnyitásakor magától ment (a kijelölt mentési helyre)"));
    autoSave_->setChecked(QSettings().value("mix/autosave", true).toBool());
    actions->addWidget(save_);
    actions->addWidget(autoSave_);
    actions->addWidget(reset_);
    rightOuter->addLayout(actions);

    root->addWidget(split, 1);
    root->addWidget(right);

    timer_ = new QTimer(this);
    timer_->setInterval(25);
    timer_->setTimerType(Qt::PreciseTimer);
    connect(timer_, &QTimer::timeout, this, &MixEditorPage::previewTick);
    autoSaveTimer_ = new QTimer(this);
    autoSaveTimer_->setSingleShot(true);
    autoSaveTimer_->setInterval(1500);
    connect(autoSaveTimer_, &QTimer::timeout, this, [this] {
        // Húzás közben még nem: a gomb felengedése után ment.
        if (QApplication::mouseButtons() != Qt::NoButton) {
            autoSaveTimer_->start();
            return;
        }
        flushAutoSave();
    });
    connect(autoSave_, &QCheckBox::toggled, this, [this](bool on) {
        QSettings().setValue("mix/autosave", on);
        if (on) scheduleAutoSave();
        else autoSaveTimer_->stop();
    });

    auto updateZoom = [this, zoomLabel] { zoomLabel->setText(TR("%1 mp").arg(timeline_->windowMs() / 1000)); };
    connect(zoomOut, &QPushButton::clicked, this, [this, updateZoom] { timeline_->zoomAt(timeline_->windowMs() * 2, timeline_->width() / 2.0); });
    connect(zoomIn, &QPushButton::clicked, this, [this, updateZoom] { timeline_->zoomAt(timeline_->windowMs() / 2, timeline_->width() / 2.0); });
    updateZoom();
    connect(prev, &QPushButton::clicked, this, [this] { selectPair(currentIndex() - 1); });
    connect(nextBtn, &QPushButton::clicked, this, [this] { selectPair(currentIndex() + 1); });
    connect(previewBtn_, &QPushButton::clicked, this, &MixEditorPage::togglePreview);
    connect(loop_, &QCheckBox::toggled, this, [](bool on) { QSettings().setValue("mix/loop", on); });
    connect(triple_, &QPushButton::toggled, this, [this, updateZoom](bool on) {
        QSettings().setValue("mix/triple", on);
        triple_->setProperty("active", on);
        repolish(triple_);
        if (recordMode_) return;
        flushAutoSave();
        if (anyDirty()) emit message(TR("A nem mentett módosítások elvesztek a nézetváltáskor."));
        stopPreview();
        dirty_[0] = dirty_[1] = false;
        loadCurrent();
        updateZoom();
    });
    connect(table_, &QTableWidget::cellClicked, this, [this](int row, int) { selectPair(row); });
    connect(timeline_, &MixTimeline::paramsEdited, this, [this](int j) {
        dirty_[j] = true;
        showParams();
        syncScrollBar();
        scheduleAutoSave();
    });
    connect(timeline_, &MixTimeline::activeChanged, this, [this](int) { showParams(); });
    connect(timeline_, &MixTimeline::envelopeEdited, this, [this](int k) {
        if (k < 0 || k >= 3) return;
        envDirty_[k] = true;
        scheduleAutoSave();
        // Előhallgatás közben azonnal hallható.
        if (phase_ != 0 && k < pv_.n) engine_->source(kClipCh[k]).setEnvelope(env::toSource(timeline_->envelope(k), eter::kRate));
        showParams();
    });
    connect(envBtn_, &QPushButton::toggled, this, [this](bool on) {
        envBtn_->setProperty("active", on);
        repolish(envBtn_);
        envHint_->setVisible(on);
        timeline_->setEnvelopeMode(on);
    });
    connect(timeline_, &MixTimeline::viewChanged, this, &MixEditorPage::syncScrollBar);
    connect(timeline_, &MixTimeline::viewChanged, this, updateZoom);
    connect(hscroll_, &QScrollBar::valueChanged, this, [this](int v) {
        if (!loading_) timeline_->setViewStart(qint64(v) * 10);
    });
    for (QDoubleSpinBox *s : {mixOut_, outEnd_, fadeOut_, cueIn_, fadeIn_, startLevel_, intro_, vtOffset_, vtDuck_, ovlOffset_, ovlDuck_})
        connect(s, &QDoubleSpinBox::valueChanged, this, &MixEditorPage::fieldsEdited);
    connect(curve_, &QComboBox::activated, this, &MixEditorPage::fieldsEdited);
    connect(save_, &QPushButton::clicked, this, &MixEditorPage::save);
    connect(reset_, &QPushButton::clicked, this, &MixEditorPage::resetToAuto);
    connect(recordBtn_, &QPushButton::clicked, this, &MixEditorPage::toggleRecord);
    connect(vtFile_, &QPushButton::clicked, this, &MixEditorPage::chooseVtFile);
    connect(vtLibrary_, &QPushButton::clicked, this, &MixEditorPage::chooseVtFromLibrary);
    connect(vtRemove_, &QPushButton::clicked, this, [this] { setVtItem(0); });
    connect(ovlRemove_, &QPushButton::clicked, this, &MixEditorPage::dissolveOverlay);
    // A húzás eseménykezelője alatt ne épüljön át a lista: a ráfektetés a következő eseménykörben történik.
    connect(timeline_, &MixTimeline::overlayDropped, this, [this] { QTimer::singleShot(0, this, &MixEditorPage::makeOverlayFromTriple); });
    // Kattintás bármelyik sávban: előhallgatás onnan (ha már szól, onnan folytatódik).
    connect(timeline_, &MixTimeline::timeClicked, this, [this](qint64 ms) {
        if (recordMode_ || currentIndex() < 0) return;
        if (previewing()) stopPreview();
        startPreview(false, ms);
    });

    loadCurrent();
}

// A görgetősáv tartománya és helyzete az idővonalhoz igazodik (egység: 10 ms).
void MixEditorPage::syncScrollBar()
{
    const qint64 view = timeline_->viewStart(), window = timeline_->windowMs();
    // A tartomány mindig tartalmazza az éppen látható részt is.
    const qint64 lo = std::min(timeline_->contentStart(), view);
    const qint64 hi = std::max(timeline_->contentEnd(), view + window);
    const bool was = loading_;
    loading_ = true;
    hscroll_->setRange(int(lo / 10), int(std::max(lo, hi - window) / 10));
    hscroll_->setPageStep(int(window / 10));
    hscroll_->setSingleStep(int(std::max<qint64>(1, window / 200)));
    hscroll_->setValue(int(view / 10));
    loading_ = was;
}

MixEditorPage::~MixEditorPage()
{
    cancel_->store(true);
    for (auto &w : threads_)
        if (w.thread.joinable()) w.thread.join();
}

void MixEditorPage::reapThreads()
{
    for (auto it = threads_.begin(); it != threads_.end();) {
        if (it->done->load()) {
            if (it->thread.joinable()) it->thread.join();
            it = threads_.erase(it);
        } else {
            ++it;
        }
    }
}

int MixEditorPage::currentIndex() const
{
    for (int i = 0; i < pairs_.size(); ++i)
        if (pairs_[i].fromEntry == fromEntry_ && pairs_[i].toEntry == toEntry_) return i;
    return -1;
}

void MixEditorPage::setPairs(const QVector<MixPair> &pairs)
{
    // Ha a mutatott átmenet beállítása változott (kategória, elem, sor), újra kell számolni.
    auto shownTrans = [this] {
        const int i = currentIndex();
        QString s;
        for (int j = 0; i >= 0 && j < shown() && i + j < pairs_.size(); ++j)
            s += pairs_[i + j].fromTrans.toString() + QLatin1Char('|') + pairs_[i + j].toTrans.toString() + QLatin1Char(pairs_[i + j].fromNatural ? '1' : '0');
        return s;
    };
    const QString before = shownTrans();
    pairs_ = pairs;
    refreshTable();
    const int i = currentIndex();
    // Újratöltés kell, ha a szerkesztett pár eltűnt (lejátszották vagy átrendezték), vagy ha
    // megváltozott, hogy mi a harmadik elem (illetve hogy van-e egyáltalán).
    const bool wantThree = triple_->isChecked() && i >= 0 && i + 1 < pairs_.size();
    const int wantTo2 = wantThree ? pairs_[i + 1].toEntry : 0;
    const bool gone = i < 0 || (shown() == 2) != wantThree || wantTo2 != shownTo2_;
    if (gone) {
        if (engine_->recording()) engine_->stopRecording();
        recordMode_ = false;
        if (previewing()) stopPreview();
        dirty_[0] = dirty_[1] = false;
        if (i < 0) {
            fromEntry_ = pairs_.isEmpty() ? 0 : pairs_.first().fromEntry;
            toEntry_ = pairs_.isEmpty() ? 0 : pairs_.first().toEntry;
        }
        loadCurrent();
    } else if (before != shownTrans() && !anyDirty() && !recordMode_ && !previewing()) {
        loadCurrent();
    }
}

void MixEditorPage::selectPair(int index)
{
    if (index < 0 || index >= pairs_.size()) return;
    if (recordMode_) return;
    flushAutoSave();
    if (anyDirty()) emit message(TR("Az előző átmenet nem mentett módosításai elvesztek."));
    stopPreview();
    dirty_[0] = dirty_[1] = false;
    fromEntry_ = pairs_[index].fromEntry;
    toEntry_ = pairs_[index].toEntry;
    loadCurrent();
    refreshTable();
}

// Az átmenet érvényes beállításai: egyedi mix, a számok alapértelmezése, vagy automatikus.
MixParams MixEditorPage::resolve(const MixPair &pair, int *kind) const
{
    MixParams p = resolveMix(pair, kind);
    if (pair.ovlEntry) {
        p.ovlEntry = pair.ovlEntry;
        p.ovlItemId = pair.ovlItem.id;
        p.ovlTitle = pair.ovlItem.title;
        const Wave w = waves_.value(pair.ovlItem.id);
        p.ovlDurMs = w.ready ? w.durMs : pair.ovlItem.durationMs;
        p.ovlOffsetMs = pair.ovlOffsetMs;
        p.ovlDuckDb = pair.ovlDuckDb;
    }
    return p;
}

// Ugyanaz, ami az adásban szól (MainWindow::planFor): az alapterv, rajta az óraséma, az elem vagy a kategória átmenete, végül a
// bejövő elem Mix in pontja. A mentett átmenet mindegyiknél erősebb. kind: 0 automatikus, 1 a számok jelölői, 2 egyedi, 3 beállítás.
MixParams MixEditorPage::resolveMix(const MixPair &pair, int *kind) const
{
    int k = 0;
    MixParams p = resolveBase(pair, &k);
    if (kind) *kind = k;
    const Wave wo = waves_.value(pair.from.id), wi = waves_.value(pair.to.id);
    const qint64 outDur = wo.ready ? wo.durMs : pair.from.durationMs, inDur = wi.ready ? wi.durMs : pair.to.durationMs;
    if (outDur <= 0 || inDur <= 0) return p;                 // élő stream: a hossza nem ismert
    if (pair.fromNatural) {
        p.mixOutMs = p.outEndMs = outDur;
        p.fadeOutMs = p.fadeInMs = 0;
        p.startLevelDb = 0;
        if (kind) *kind = 3;
        return p;
    }
    if (k == 2) return p;
    const Transition t = db_->transition(pair.toEntry);
    if (t.toEntryId && t.fromEntryId == pair.fromEntry) return p;
    auto music = [](const Item &it) { return it.kind.isEmpty() || it.kind == QLatin1String("music"); };
    auto end = [](const Item &it, const Wave &w, qint64 dur) {
        return transplan::audibleEndMs(w.ready ? w.profile : eter::MixProfile(), it.cueOutMs > 0 ? std::min(it.cueOutMs, dur) : dur);
    };
    transplan::Input x;
    x.out = pair.fromTrans;
    x.in = pair.toTrans;
    x.outCue = pair.from.cueInMs;
    x.outEnd = end(pair.from, wo, outDur);
    x.inCue = p.cueInMs;
    x.inEnd = end(pair.to, wi, inDur);
    x.inIntro = music(pair.to) ? pair.to.introMs : 0;
    x.mixOut = p.mixOutMs;
    if (transplan::ownMarkerWins(pair.from) && music(pair.to) && p.mixOutMs == pair.from.userMixOutMs
        && db_->setting("sweeper_intro_only", "1") != "0") {
        const bool fades = pair.from.cueOutMs <= 0 && (music(pair.from) || pair.from.fadeOutMs >= 0);
        x.markTail = std::max<qint64>(0, (fades ? std::min(x.outEnd, p.mixOutMs + p.fadeOutMs) : x.outEnd) - p.mixOutMs);
    }
    if (const transplan::Result r = transplan::apply(x); r.applies) {
        p.mixOutMs = r.mixOut;
        p.fadeOutMs = r.fadeOutMs;
        p.outEndMs = r.outEnd >= 0 ? r.outEnd : std::min(outDur, r.mixOut + r.fadeOutMs);
        if (!r.cut) {
            p.curve = QStringLiteral("scurve");
            p.fadeInMs = r.fadeInMs;
            p.startLevelDb = r.startLevelDb;
        }
        if (kind) *kind = 3;
    }
    // Mix in pont: a bejövő elem ennyivel korábban indul, a kimenő a saját mix pontjától halkul.
    const qint64 lead = pair.to.mixInMs > 0 ? pair.to.mixInMs - p.cueInMs : 0;
    if (lead > 0 && p.mixOutMs > 0 && x.out.out != QLatin1String("after") && x.in.in != QLatin1String("after") && x.in.in != QLatin1String("cut"))
        p.mixOutMs = std::min(p.mixOutMs, std::max(pair.from.cueInMs, p.mixOutMs - lead));
    return p;
}

MixParams MixEditorPage::resolveBase(const MixPair &pair, int *kind) const
{
    MixParams p;
    p.introMs = pair.to.introMs;
    const Transition t = db_->transition(pair.toEntry);
    const bool saved = t.toEntryId && t.fromEntryId == pair.fromEntry;
    // Automatikus mix módban a nem zenei elemek átmenetét is a program keveri (ha be van kapcsolva, és – a beállítástól
    // függően – nincs rá mentett beállítás): ugyanaz a terv látszik, ami az adásban szól.
    {
        auto music = [](const Item &it) { return it.kind.isEmpty() || it.kind == QLatin1String("music"); };
        const bool bothMusic = music(pair.from) && music(pair.to);
        const bool savedHere = saved || pair.from.userMixOutMs > 0 || pair.to.cueInMs > 0;
        const Wave wo = waves_.value(pair.from.id), wi = waves_.value(pair.to.id);
        const eter::SmartMixSettings &sm = smartFor(pair.from);
        if (autoActive_ && !bothMusic && sm.allItems && !(sm.savedWins && savedHere) && wo.ready && wo.profile.valid) {
            const eter::SmartMixPlan sp = eter::planAutoMix(wo.profile, wi.profile, music(pair.from), music(pair.to), pair.from.bpm,
                                                            pair.to.bpm, pair.from.musicKey, pair.to.musicKey, eter::withEnding(sm, pair.from.ending));
            if (sp.valid) {
                if (kind) *kind = 0;
                p.mixOutMs = sp.mixOutMs;
                p.outEndMs = sp.outEndMs;
                p.fadeOutMs = sp.fadeOutMs;
                p.curve = QStringLiteral("scurve");
                p.cueInMs = pair.to.cueInMs > 0 ? pair.to.cueInMs : wi.ready && wi.profile.valid ? sp.cueInMs : 0;
                if (saved) {
                    p.vtItemId = t.vtItemId;
                    p.vtOffsetMs = t.vtOffsetMs;
                    p.vtDuckDb = t.vtDuckDb;
                }
                return p;
            }
        }
    }
    if (saved) {
        p.mixOutMs = t.mixOutMs;
        p.outEndMs = t.outEndMs > 0 ? t.outEndMs : t.mixOutMs + t.fadeOutMs;
        p.fadeOutMs = t.fadeOutMs;
        p.curve = t.fadeOutCurve;
        p.cueInMs = t.cueInMs;
        p.fadeInMs = t.fadeInMs;
        p.startLevelDb = t.startLevelDb;
        p.vtItemId = t.vtItemId;
        p.vtOffsetMs = t.vtOffsetMs;
        p.vtDuckDb = t.vtDuckDb;
        if (kind) *kind = 2;
        return p;
    }
    const bool defaults = pair.from.userMixOutMs > 0 || pair.to.cueInMs > 0;
    if (kind) *kind = defaults ? 1 : 0;
    const Wave w = waves_.value(pair.from.id);
    // Automatikus mix módban két zene között az okos mix terve látszik (az adásban is az szól).
    auto isMusic = [](const Item &it) { return it.kind.isEmpty() || it.kind == QLatin1String("music"); };
    if (autoActive_ && smartFor(pair.from).enabled && isMusic(pair.from) && isMusic(pair.to) && w.ready && w.profile.valid) {
        const Wave wi = waves_.value(pair.to.id);
        const eter::SmartMixPlan sp = eter::planAutoMix(w.profile, wi.profile, true, true, pair.from.bpm, pair.to.bpm,
                                                        pair.from.musicKey, pair.to.musicKey, eter::withEnding(smartFor(pair.from), pair.from.ending));
        if (sp.valid) {
            if (kind) *kind = 0;
            p.mixOutMs = sp.mixOutMs;
            p.outEndMs = sp.outEndMs;
            p.fadeOutMs = sp.fadeOutMs;
            p.curve = QStringLiteral("scurve");
            p.cueInMs = pair.to.cueInMs > 0 ? pair.to.cueInMs : wi.ready && wi.profile.valid ? sp.cueInMs : 0;
            return p;
        }
    }
    if (pair.from.userMixOutMs > 0) p.mixOutMs = pair.from.userMixOutMs;
    else if (w.ready) p.mixOutMs = w.autoMixMs;
    else if (pair.from.mixOutMs > 0) p.mixOutMs = pair.from.mixOutMs;
    else p.mixOutMs = std::max<qint64>(0, pair.from.durationMs - defaultFadeMs_);
    // Nem zenei elem (szignál, hírek, reklám…) alapból nem halkul: a végéig szól, a következő a mix pontján indul alatta.
    const bool music = pair.from.kind.isEmpty() || pair.from.kind == QLatin1String("music");
    p.fadeOutMs = pair.from.fadeOutMs >= 0 ? pair.from.fadeOutMs : music ? defaultFadeMs_ : 0;
    p.curve = pair.from.fadeCurve.isEmpty() ? QStringLiteral("scurve") : pair.from.fadeCurve;
    p.cueInMs = pair.to.cueInMs;
    const qint64 dur = w.ready ? w.durMs : pair.from.durationMs;
    p.outEndMs = pair.from.cueOutMs > 0 ? pair.from.cueOutMs
                 : (!music && pair.from.fadeOutMs < 0 && dur > 0) ? dur : p.mixOutMs + p.fadeOutMs;
    if (dur > 0) p.outEndMs = std::min(p.outEndMs, dur);
    return p;
}

void MixEditorPage::loadCurrent()
{
    const int i = currentIndex();
    const bool has = i >= 0;
    for (QWidget *w : std::initializer_list<QWidget *>{outEnd_, mixOut_, fadeOut_, curve_, cueIn_, fadeIn_, startLevel_, intro_, save_, reset_,
                                                       previewBtn_, scopePair_, scopeItems_, recordBtn_, vtFile_, vtLibrary_,
                                                       vtRemove_, vtOffset_, vtDuck_})
        w->setEnabled(has);
    shownTo2_ = 0;
    if (!has) {
        title_->setText(TR("Nincs szerkeszthető átmenet"));
        state_->setText(TR("Legalább két elem kell a playlistbe"));
        timeline_->setClips({MixTimeline::Clip(), MixTimeline::Clip()});
        vtName_->setText(TR("Nincs voice track."));
        actRow_->setVisible(false);
        return;
    }
    // Hármas nézet, ha van harmadik elem is.
    const bool three = triple_->isChecked() && i + 1 < pairs_.size();
    QVector<Item> items{pairs_[i].from, pairs_[i].to};
    if (three) {
        items << pairs_[i + 1].to;
        shownTo2_ = pairs_[i + 1].toEntry;
    }
    auto name = [](const Item &it) { return it.artist.isEmpty() ? it.title : it.title + QStringLiteral(" – ") + it.artist; };
    QVector<MixTimeline::Clip> clips;
    QStringList titles;
    for (const Item &it : items) {
        requestWave(it);
        const Wave w = waves_.value(it.id);
        clips.push_back({name(it), w.peaks, w.ready ? w.durMs : it.durationMs});
        titles << it.title;
    }
    QString heading = titles.join(QStringLiteral("  →  "));
    for (int j = 0; j < (three ? 2 : 1); ++j)
        if (pairs_[i + j].ovlEntry) heading += TR("   ·   ráfektetve: %1").arg(pairs_[i + j].ovlItem.title);
    title_->setText(heading);
    timeline_->setClips(clips);
    shownItems_ = items;
    for (int k = 0; k < items.size(); ++k) {
        timeline_->setEnvelope(k, env::fromString(items[k].volumeEnv));
        envDirty_[k] = false;
    }
    for (int j = 0; j < shown(); ++j) timeline_->setParams(j, resolve(pairs_[i + j], &kind_[j]), false);
    // Hármas nézetben akkora ablak kell, hogy mindkét átmenet látsszon.
    if (three) {
        const qint64 span = timeline_->clipStart(2) - timeline_->clipStart(1);
        qint64 w = 24000;
        while (w < span * 2 && w < 384000) w *= 2;
        timeline_->setWindowMs(w);
    } else {
        timeline_->recenter();
    }
    for (int j = 0; j < shown(); ++j) {
        applyVt(j);
        applyOvl(j);
    }
    actRow_->setVisible(three);
    showParams();
    syncScrollBar();
}

void MixEditorPage::requestWave(const Item &item)
{
    if (!item.id || waves_.contains(item.id)) return;
    if (audioProvider_ && !audioProvider_(item)) return;
    // A tár ne nőjön a végtelenségig (hetekig futó adás): a már nem a playlistben lévő elemek hullámképe kikerül.
    if (waves_.size() >= kMaxWaves) pruneWaves();
    waves_.insert(item.id, Wave());
    const int id = item.id;
    const std::string path = item.path.toStdString();
    const int bins = int(std::clamp<qint64>(item.durationMs / 25, 2000, 40000));     // kb. 40 érték másodpercenként
    const double db = autoMixDb_;
    auto cancel = cancel_;
    reapThreads();
    auto done = std::make_shared<std::atomic<bool>>(false);
    Worker worker;
    worker.done = done;
    worker.thread = std::thread([this, id, path, bins, db, cancel, done] {
        struct Finish { std::shared_ptr<std::atomic<bool>> f; ~Finish() { f->store(true); } } finish{done};
        std::vector<float> peaks;
        int64_t total = 0;
        if (!eter::scanPeaks(path, bins, peaks, total, *cancel) || cancel->load()) {
            // Sikertelen beolvasás (például épp nem elérhető hálózati meghajtó): a bejegyzés kikerül, így később újra próbálja.
            if (!cancel->load())
                QMetaObject::invokeMethod(this, [this, id] {
                    if (auto it = waves_.find(id); it != waves_.end() && !it->ready) waves_.erase(it);
                }, Qt::QueuedConnection);
            return;
        }
        Wave w;
        w.peaks = QVector<float>(peaks.begin(), peaks.end());
        w.durMs = total * 1000 / eter::kRate;
        w.autoMixMs = eter::autoMixOut(peaks, total, db) * 1000 / eter::kRate;
        w.profile = eter::analyzeMixProfile(eter::envFromPeaks(peaks, w.durMs), w.durMs);
        w.ready = true;
        QMetaObject::invokeMethod(this, [this, id, w] {
            waves_[id] = w;
            waveReady(id);
        }, Qt::QueuedConnection);
    });
    threads_.push_back(std::move(worker));
}

void MixEditorPage::pruneWaves()
{
    // Megmarad: ami a playlistben van (a párok elemei, voice trackjei, ráfektetett elemei) és ami még töltődik.
    QSet<int> keep;
    for (const MixPair &pr : std::as_const(pairs_)) {
        keep.insert(pr.from.id);
        keep.insert(pr.to.id);
    }
    for (int j = 0; j < timeline_->transitions(); ++j) {
        keep.insert(timeline_->params(j).vtItemId);
        keep.insert(timeline_->params(j).ovlItemId);
    }
    for (auto it = waves_.begin(); it != waves_.end();) {
        if (it->ready && !keep.contains(it.key())) it = waves_.erase(it);
        else ++it;
    }
}

void MixEditorPage::waveReady(int itemId)
{
    const Wave w = waves_.value(itemId);   // másolat: a jelzés nyomán a tár ritkulhat (pruneWaves)
    emit waveLoaded(itemId);
    updateAutoBanner();
    const int i = currentIndex();
    if (i < 0) return;
    bool changed = false;
    for (int k = 0; k <= shown(); ++k) {
        const Item &it = k == 0 ? pairs_[i].from : pairs_[i + k - 1].to;
        if (it.id == itemId) timeline_->setClipWave(k, w.peaks, w.durMs);
    }
    for (int j = 0; j < shown(); ++j) {
        // Ha még nincs saját beállítás, a most megtalált automatikus mix pont érvényes.
        if ((pairs_[i + j].from.id == itemId || (autoActive_ && pairs_[i + j].to.id == itemId)) && !dirty_[j] && (kind_[j] == 0 || kind_[j] == 3)) {
            timeline_->setParams(j, resolve(pairs_[i + j], &kind_[j]), false);
            changed = true;
        }
        if (timeline_->params(j).vtItemId == itemId) applyVt(j);
        if (timeline_->params(j).ovlItemId == itemId) applyOvl(j);
    }
    if (changed) {
        if (!previewing()) timeline_->recenter();
        showParams();
    }
    syncScrollBar();
}

// A voice track hullámformája az idővonalon.
void MixEditorPage::applyVt(int j)
{
    const int id = timeline_->params(j).vtItemId;
    if (!id) {
        timeline_->setVtWave(j, {}, 0, {});
        return;
    }
    const Item it = db_->item(id);
    if (!it.id) {
        timeline_->setVtWave(j, {}, 0, TR("(törölt elem)"));
        return;
    }
    requestWave(it);
    const Wave w = waves_.value(id);
    timeline_->setVtWave(j, w.peaks, w.ready ? w.durMs : it.durationMs, it.title);
}

// A ráfektetett elem hullámformája az idővonalon.
void MixEditorPage::applyOvl(int j)
{
    const MixParams &p = timeline_->params(j);
    if (!p.ovlItemId) {
        timeline_->setOvlWave(j, {}, 0);
        return;
    }
    const Item it = db_->item(p.ovlItemId);
    if (!it.id) return;
    requestWave(it);
    const Wave w = waves_.value(it.id);
    timeline_->setOvlWave(j, w.peaks, w.ready ? w.durMs : it.durationMs);
}

void MixEditorPage::showParams()
{
    updateAutoBanner();
    const int i = currentIndex();
    const bool has = i >= 0;
    const int a = timeline_->active();
    loading_ = true;
    const MixParams &p = timeline_->params(a);
    mixOut_->setValue(p.mixOutMs / 1000.0);
    mixClock_->setText(clockText(p.mixOutMs));
    fadeOut_->setValue(p.fadeOutMs / 1000.0);
    outEnd_->setValue(timeline_->outEndTrack(a) / 1000.0);
    curve_->setCurrentIndex(std::max(0, curve_->findData(p.curve)));
    cueIn_->setValue(p.cueInMs / 1000.0);
    fadeIn_->setValue(p.fadeInMs / 1000.0);
    startLevel_->setValue(p.startLevelDb);
    startLevel_->setEnabled(p.fadeInMs > 0 && has);
    intro_->setValue(p.introMs / 1000.0);
    vtOffset_->setValue(p.vtOffsetMs / 1000.0);
    vtDuck_->setValue(p.vtDuckDb);
    vtOffset_->setEnabled(p.vtItemId && has);
    vtDuck_->setEnabled(p.vtItemId && has);
    vtRemove_->setEnabled(p.vtItemId && has && !recordMode_);
    ovlBox_->setVisible(has && p.ovlEntry);
    ovlOffset_->setValue(p.ovlOffsetMs / 1000.0);
    ovlDuck_->setValue(p.ovlDuckDb);
    ovlName_->setText(p.ovlEntry ? QStringLiteral("%1 · %2").arg(p.ovlTitle, formatMs(p.ovlDurMs)) : QString());
    for (int j = 0; j < 2; ++j) {
        act_[j]->setChecked(j == a);
        act_[j]->setProperty("active", j == a);
        repolish(act_[j]);
    }
    if (has) {
        const MixPair &pair = pairs_[i + a];
        outCaption_->setText(TR("KIMENŐ: ") + pair.from.title.toUpper());
        inCaption_->setText(TR("BEJÖVŐ: ") + pair.to.title.toUpper());
        if (p.vtItemId) {
            const Item it = db_->item(p.vtItemId);
            vtName_->setText(it.id ? QStringLiteral("%1 · %2").arg(it.title, formatMs(it.durationMs))
                                   : TR("A voice track már nincs a hangtárban."));
        } else {
            vtName_->setText(TR("Nincs voice track ezen az átmeneten."));
        }
    }
    loading_ = false;
    auto kindText = [this](int j) {
        return dirty_[j] ? TR("nem mentett módosítás")
               : kind_[j] == 2 ? TR("egyedi mix")
               : kind_[j] == 3 ? TR("átmenet-beállítás")
               : kind_[j] == 1 ? TR("a számok alapértelmezése") : TR("automatikus");
    };
    if (recordMode_) state_->setText(TR("felvétel…"));
    else if (!has) state_->setText(TR("Legalább két elem kell a playlistbe"));
    else if (shown() == 2) state_->setText(QStringLiteral("1 → 2: %1  ·  2 → 3: %2").arg(kindText(0), kindText(1)));
    else state_->setText(kindText(0));
}

void MixEditorPage::fieldsEdited()
{
    if (loading_) return;
    auto ms = [](QDoubleSpinBox *s) { return qint64(std::llround(s->value() * 10)) * 100; };
    const int a = timeline_->active();
    MixParams p = timeline_->params(a);
    p.mixOutMs = ms(mixOut_);
    p.fadeOutMs = ms(fadeOut_);
    // A mix pont átírása nem viszi magával az elem végét; a vég legfeljebb a mix pontig húzható vissza.
    p.outEndMs = std::max(ms(outEnd_), p.mixOutMs);
    p.curve = curve_->currentData().toString();
    p.cueInMs = ms(cueIn_);
    p.fadeInMs = ms(fadeIn_);
    p.startLevelDb = startLevel_->value();
    p.introMs = ms(intro_);
    p.vtOffsetMs = ms(vtOffset_);
    p.vtDuckDb = vtDuck_->value();
    if (p.ovlEntry) {
        p.ovlOffsetMs = ms(ovlOffset_);
        p.ovlDuckDb = ovlDuck_->value();
    }
    dirty_[a] = true;
    timeline_->setParams(a, p, false);
    showParams();
    scheduleAutoSave();
}

bool MixEditorPage::saveOne(int j, QVector<int> &changedItems)
{
    const MixPair pair = pairOf(j);
    const MixParams p = timeline_->params(j);
    db_->setItemIntro(pair.to.id, p.introMs);         // az intro mindig a szám tulajdonsága
    if (scopeItems_->isChecked()) {
        db_->setItemMixDefaults(pair.from.id, p.mixOutMs, p.fadeOutMs, p.curve, timeline_->outEndTrack(j));
        db_->setItemCueIn(pair.to.id, p.cueInMs);
        db_->deleteTransition(pair.toEntry);          // az alapértelmezés érvényesüljön, ne egy régi egyedi mix
    } else {
        Transition t;
        t.toEntryId = pair.toEntry;
        t.fromEntryId = pair.fromEntry;
        t.mixOutMs = p.mixOutMs;
        t.outEndMs = timeline_->outEndTrack(j);
        t.fadeOutMs = p.fadeOutMs;
        t.fadeOutCurve = p.curve;
        t.cueInMs = p.cueInMs;
        t.fadeInMs = p.fadeInMs;
        t.startLevelDb = p.fadeInMs > 0 ? p.startLevelDb : 0;
        t.vtItemId = p.vtItemId;
        t.vtOffsetMs = p.vtOffsetMs;
        t.vtDuckDb = p.vtDuckDb;
        db_->saveTransition(t);
    }
    changedItems << pair.from.id << pair.to.id;
    return true;
}

void MixEditorPage::save()
{
    const int i = currentIndex();
    if (i < 0) return;
    const int n = shown();
    // Ami módosult, az mentődik; ha semmi sem módosult, a kijelölt átmenet (például automatikusból egyedivé).
    QVector<int> which;
    for (int j = 0; j < n; ++j)
        if (dirty_[j]) which << j;
    QVector<int> envChanged;
    const bool envOnly = which.isEmpty() && (envDirty_[0] || envDirty_[1] || envDirty_[2]);
    saveEnvelopes(envChanged);
    if (envOnly) {
        // Csak a hangerőgörbe változott: az átmenet maradjon, ami volt (automatikus vagy egyedi).
        emit message(TR("Hangerőgörbe mentve (az elemhez: bárhol szól, így szól)."));
        emit mixSaved(envChanged);
        refreshTable();
        return;
    }
    if (which.isEmpty()) which << timeline_->active();
    if (scopeItems_->isChecked()) {
        for (int j : which) {
            if (timeline_->params(j).vtItemId) {
                emit message(TR("Voice track csak egy adott átmenethez menthető: válaszd a „Csak ez az átmenet” lehetőséget."));
                return;
            }
        }
    }
    QVector<int> changed = envChanged;
    struct Ovl { int entry; qint64 offset; double duck; };
    QVector<Ovl> overlays;
    for (int j : which) {
        saveOne(j, changed);
        const MixParams &p = timeline_->params(j);
        if (p.ovlEntry) overlays.push_back({p.ovlEntry, p.ovlOffsetMs, p.ovlDuckDb});
    }
    for (int j : which) dirty_[j] = false;
    for (const Ovl &o : overlays) emit overlayEdited(o.entry, true, o.offset, o.duck);
    emit message(scopeItems_->isChecked() ? TR("Mentve a számokhoz (mix pont, kiúsztatás, kezdőpont).")
                 : which.size() > 1 ? TR("Mindkét átmenet egyedi mixe mentve.")
                                    : TR("Egyedi mix mentve ehhez az átmenethez."));
    emit mixSaved(changed);                           // a főablak frissíti a párokat, az visszahat ide
    const int again = currentIndex();
    if (again >= 0) {
        for (int j = 0; j < shown(); ++j) {
            if (dirty_[j]) continue;
            timeline_->setParams(j, resolve(pairs_[again + j], &kind_[j]), false);
            applyVt(j);
        }
        showParams();
        refreshTable();
    }
}

void MixEditorPage::hideEvent(QHideEvent *e)
{
    flushAutoSave();                                  // a lap elhagyásakor (és kilépéskor) a függő módosítás is mentődik
    QWidget::hideEvent(e);
}

int MixEditorPage::activeToEntryForTest() const
{
    return currentIndex() >= 0 ? pairOf(timeline_->active()).toEntry : 0;
}

void MixEditorPage::nudgeMixForTest(qint64 deltaMs)
{
    const int a = timeline_->active();
    MixParams p = timeline_->params(a);
    p.mixOutMs = std::max<qint64>(1000, p.mixOutMs + deltaMs);
    timeline_->setParams(a, p, false);
    emit timeline_->paramsEdited(a);
}

void MixEditorPage::setAutoSaveForTest(bool on) { autoSave_->setChecked(on); }

void MixEditorPage::scheduleAutoSave()
{
    if (autoSaveTimer_ && autoSave_->isChecked() && anyDirty()) autoSaveTimer_->start();
}

void MixEditorPage::flushAutoSave()
{
    if (autoSaveTimer_) autoSaveTimer_->stop();
    if (!autoSave_ || !autoSave_->isChecked() || !anyDirty() || recordMode_ || currentIndex() < 0) return;
    save();
}

// A módosított hangerőgörbék mentése az elemekhez.
bool MixEditorPage::saveEnvelopes(QVector<int> &changedItems)
{
    bool any = false;
    for (int k = 0; k < shownItems_.size() && k < 3; ++k) {
        if (!envDirty_[k]) continue;
        const QString text = env::toString(timeline_->envelope(k));
        db_->setItemVolumeEnvelope(shownItems_[k].id, text);
        shownItems_[k].volumeEnv = text;
        // A párokban tárolt elemek is frissüljenek (ugyanaz az elem több átmenetben is szerepelhet).
        for (MixPair &pr : pairs_) {
            if (pr.from.id == shownItems_[k].id) pr.from.volumeEnv = text;
            if (pr.to.id == shownItems_[k].id) pr.to.volumeEnv = text;
        }
        changedItems << shownItems_[k].id;
        envDirty_[k] = false;
        any = true;
    }
    return any;
}

void MixEditorPage::resetToAuto()
{
    const int i = currentIndex();
    if (i < 0) return;
    const int a = timeline_->active();
    const MixPair pair = pairOf(a);
    db_->deleteTransition(pair.toEntry);
    if (scopeItems_->isChecked()) {
        db_->clearItemMixDefaults(pair.from.id);
        db_->setItemCueIn(pair.to.id, 0);
    }
    dirty_[a] = false;
    emit mixSaved({pair.from.id, pair.to.id});
    emit message(scopeItems_->isChecked() ? TR("Az egyedi mix és a számok alapértelmezése törölve.")
                                          : TR("Az átmenet egyedi mixe törölve."));
    const int again = currentIndex();
    if (again >= 0 && a < shown()) {
        timeline_->setParams(a, resolve(pairs_[again + a], &kind_[a]), false);
        applyVt(a);
        timeline_->recenter();
        showParams();
        refreshTable();
    }
}

void MixEditorPage::refreshTable()
{
    const QHash<int, int> custom = db_->transitionPairs();
    table_->setRowCount(pairs_.size());
    QFont mono(theme::baseFamily());
    mono.setPixelSize(12);
    const int cur = currentIndex();
    for (int r = 0; r < pairs_.size(); ++r) {
        const MixPair &pair = pairs_[r];
        const bool isCustom = custom.value(pair.toEntry, 0) == pair.fromEntry;
        const bool defaults = pair.from.userMixOutMs > 0 || pair.to.cueInMs > 0;
        const bool trans = pair.fromNatural || pair.fromTrans.out != QLatin1String("auto") || pair.toTrans.in != QLatin1String("auto");
        QString mix = isCustom ? TR("egyedi") : trans ? TR("beállítás") : defaults ? TR("számok") : TR("auto");
        if (isCustom && db_->transition(pair.toEntry).vtItemId) mix += TR("\n+ VT");
        if (pair.ovlEntry) mix += TR("\n+ RÁF");
        // Ami éppen adásban van, azt jelöljük.
        const QString when = pair.fromOnAir && pair.toOnAir ? TR("ADÁSBAN")
                             : pair.fromOnAir ? TR("%1\nADÁSBAN").arg(pair.startText) : pair.startText;
        const QString names = pair.ovlEntry ? QStringLiteral("%1 (+ %2)\n→ %3").arg(pair.from.title, pair.ovlItem.title, pair.to.title)
                                            : QStringLiteral("%1\n→ %2").arg(pair.from.title, pair.to.title);
        const QString cells[3] = {when, names, mix};
        const bool shownRow = cur >= 0 && r >= cur && r < cur + shown();
        for (int c = 0; c < 3; ++c) {
            auto *item = new QTableWidgetItem(cells[c]);
            if (c == 0) item->setFont(mono);
            if (pair.fromOnAir || pair.toOnAir) {
                item->setBackground(theme::c("#3a2c10"));
                item->setForeground(theme::amberSoft);
            } else if (c == 2 && (isCustom || defaults)) {
                item->setForeground(theme::amberSoft);
            } else if (c == 2) {
                item->setForeground(theme::c("#c9ced6"));
            }
            if (c == 1) {
                item->setToolTip(QStringLiteral("%1 → %2").arg(pair.from.title, pair.to.title) +
                                 (pair.fromOnAir ? TR("\nA kimenő elem most adásban van.") : QString()));
                if (shownRow) {
                    QFont f = item->font();
                    f.setBold(true);
                    item->setFont(f);
                }
            }
            table_->setItem(r, c, item);
        }
    }
    if (cur >= 0) table_->setCurrentCell(cur, 0);
}

// ------------------------------------------------------------ ráfektetés

// Hármas nézetben a harmadik elemet a második eleje elé húzták: a második ráfekszik az 1 → 3 átmenetre.
// Az új átmenet a kimenő elem végét és kiúsztatását, a bejövő elem kezdőpontját és beúsztatását viszi tovább.
void MixEditorPage::makeOverlayFromTriple()
{
    const int i = currentIndex();
    if (i < 0 || shown() != 2 || i + 1 >= pairs_.size() || !timeline_->overlayPending()) return;
    stopPreview();
    const MixPair a = pairs_[i], b = pairs_[i + 1];          // A → B, B → C
    if (a.toOnAir || b.toOnAir || b.toEntry == 0) {
        // A középső vagy a harmadik elem már szól: ezen már nem lehet változtatni.
        emit message(TR("Adásban lévő elem nem fektethető rá, és nem fektethető rá adásban lévő elemre."));
        dirty_[0] = dirty_[1] = false;
        loadCurrent();
        return;
    }
    const MixParams p0 = timeline_->params(0), p1 = timeline_->params(1);
    const qint64 cStart = timeline_->clipStart(2);            // az első elem saját idejében
    const qint64 bStart = timeline_->clipStart(1);
    Transition t;
    t.fromEntryId = a.fromEntry;
    t.toEntryId = b.toEntry;
    t.mixOutMs = std::max<qint64>(0, cStart);
    t.outEndMs = std::max(timeline_->outEndTrack(0), t.mixOutMs);
    t.fadeOutMs = p0.fadeOutMs;
    t.fadeOutCurve = p0.curve;
    t.cueInMs = p1.cueInMs;
    t.fadeInMs = p1.fadeInMs;
    t.startLevelDb = p1.fadeInMs > 0 ? p1.startLevelDb : 0;
    // A meglévő voice track a helyén marad (az idővonalon ugyanott szól).
    if (p0.vtItemId) {
        t.vtItemId = p0.vtItemId;
        t.vtOffsetMs = bStart + p0.vtOffsetMs - cStart;
        t.vtDuckDb = p0.vtDuckDb;
    } else if (p1.vtItemId) {
        t.vtItemId = p1.vtItemId;
        t.vtOffsetMs = p1.vtOffsetMs;
        t.vtDuckDb = p1.vtDuckDb;
    }
    db_->saveTransition(t);
    dirty_[0] = dirty_[1] = false;
    // A kettes nézet mutatja az új átmenetet, alatta a ráfektetett elem sávjával.
    setTriple(false);
    fromEntry_ = a.fromEntry;
    toEntry_ = b.toEntry;
    emit overlayEdited(a.toEntry, true, round100(bStart - cStart), 0);
    emit mixSaved({a.from.id, b.to.id});
    showEntries(a.fromEntry, b.toEntry);
    emit message(TR("„%1” ráfektetve a(z) „%2” → „%3” átmenetre: mindhárom szólhat egyszerre. Feloldás: „Önálló elemként”.")
                     .arg(a.to.title, a.from.title, b.to.title));
}

void MixEditorPage::setRemoteMode(bool on)
{
    remoteMode_ = on;
    recordBtn_->setVisible(!on);
    vtFile_->setVisible(!on);
}

void MixEditorPage::fileArrived(int itemId)
{
    if (const auto w = waves_.constFind(itemId); w != waves_.constEnd()) {
        if (w->ready) return;
        waves_.remove(itemId);
    }
    const Item it = db_->item(itemId);
    for (const Item &x : std::as_const(shownItems_))
        if (x.id == itemId) requestWave(it);
    for (int j = 0; j < shown(); ++j) {
        if (timeline_->params(j).vtItemId == itemId) applyVt(j);
        if (timeline_->params(j).ovlItemId == itemId) applyOvl(j);
    }
}

void MixEditorPage::setVtUploader(VtUploader uploader, bool allowed)
{
    vtUploader_ = std::move(uploader);
    const bool show = !remoteMode_ || (vtUploader_ && allowed);
    recordBtn_->setVisible(show);
    vtFile_->setVisible(show);
}

void MixEditorPage::setTriple(bool on)
{
    const QSignalBlocker block(triple_);
    triple_->setChecked(on);
    triple_->setProperty("active", on);
    repolish(triple_);
    QSettings().setValue("mix/triple", on);
}

// A megadott pár megjelenítése akkor is, ha a szerkesztő közben (a lista frissülésekor) már magától rá állt.
void MixEditorPage::showEntries(int fromEntry, int toEntry)
{
    if (pairIndex(pairs_, fromEntry, toEntry) < 0) return;
    fromEntry_ = fromEntry;
    toEntry_ = toEntry;
    dirty_[0] = dirty_[1] = false;
    loadCurrent();
    refreshTable();
}

void MixEditorPage::dissolveOverlay()
{
    const int i = currentIndex();
    if (i < 0) return;
    const int j = timeline_->active();
    const MixParams p = timeline_->params(j);
    if (!p.ovlEntry) return;
    stopPreview();
    const MixPair pair = pairOf(j);
    dirty_[0] = dirty_[1] = false;
    // Hármas nézetben az új sorrend: kimenő → (a volt ráfektetett) → bejövő.
    setTriple(true);
    fromEntry_ = pair.fromEntry;
    toEntry_ = p.ovlEntry;
    emit overlayEdited(p.ovlEntry, false, 0, 0);
    showEntries(pair.fromEntry, p.ovlEntry);
    emit message(TR("A ráfektetés megszűnt: „%1” újra önálló elem.").arg(p.ovlTitle));
}

// ----------------------------------------------------------- voice track

void MixEditorPage::setVtItem(int itemId)
{
    if (currentIndex() < 0) return;
    const int a = timeline_->active();
    MixParams p = timeline_->params(a);
    if (p.vtItemId == itemId) return;
    p.vtItemId = itemId;
    if (!itemId) p.vtOffsetMs = 0;
    dirty_[a] = true;
    scopePair_->setChecked(true);                     // voice track csak átmenethez menthető
    timeline_->setParams(a, p, false);
    applyVt(a);
    showParams();
    scheduleAutoSave();
}

void MixEditorPage::chooseVtFile()
{
    if (vtDialog_) vtDialog_->close();
    auto *dlg = new QFileDialog(window(), TR("Voice track betöltése fájlból"), QSettings().value("ui/lastDir").toString(),
                                TR("Hangfájlok (*.%1);;Minden fájl (*)").arg(audioExtensions().join(" *.")));
    dlg->setAttribute(Qt::WA_DeleteOnClose);
    dlg->setFileMode(QFileDialog::ExistingFile);
    vtDialog_ = dlg;
    connect(dlg, &QFileDialog::fileSelected, this, [this](const QString &path) {
        if (path.isEmpty()) return;
        if (vtUploader_) {
            // Távoli szerkesztő: a fájl a playoutra kerül, ott lesz belőle voice track.
            emit message(TR("A voice track feltöltése a playoutra…"));
            vtUploader_(path, QFileInfo(path).completeBaseName(), [this](int id) { if (id) setVtItem(id); });
            return;
        }
        int id = db_->itemIdByPath(path);
        if (!id) {
            eter::Decoder dec;
            if (!dec.open(path.toStdString())) {
                emit message(TR("Ez a fájl nem olvasható hangként."));
                return;
            }
            Item it;
            it.categoryId = db_->voiceTrackCategory();
            it.path = path;
            it.title = QString::fromStdString(dec.title()).trimmed();
            if (it.title.isEmpty()) it.title = QFileInfo(path).completeBaseName();
            it.artist = QStringLiteral("");
            it.durationMs = dec.durationFrames() * 1000 / eter::kRate;
            id = db_->addItem(it);
            db_->notifyItemsChanged();
        }
        if (id) setVtItem(id);
    });
    dlg->setModal(false);
    dlg->show();
    dlg->raise();
    dlg->activateWindow();
}

void MixEditorPage::chooseVtFromLibrary()
{
    if (vtDialog_) vtDialog_->close();
    auto *dlg = new ItemPickerDialog(db_, window(), QStringLiteral("picker_category_vt"));
    dlg->setAttribute(Qt::WA_DeleteOnClose);
    vtDialog_ = dlg;
    connect(dlg, &ItemPickerDialog::picked, this, [this](int itemId) { setVtItem(itemId); });
    dlg->setModal(false);
    dlg->show();
    dlg->raise();
    dlg->activateWindow();
}

void MixEditorPage::toggleRecord()
{
    if (recordMode_) {
        finishRecording();
        return;
    }
    if (currentIndex() < 0) return;
    stopPreview();
    std::string err;
    if (!engine_->startRecording(&err)) {
        emit message(QString::fromStdString(err));
        return;
    }
    recordMode_ = true;
    recordFor_ = timeline_->active();
    recordBtn_->setText(TR("Felvétel vége"));
    recordBtn_->setProperty("danger", true);
    repolish(recordBtn_);
    startPreview(true);
    if (!previewing()) {                              // nem sikerült elindítani az előhallgatást
        engine_->stopRecording();
        recordMode_ = false;
        recordBtn_->setText(TR("Felvétel"));
        recordBtn_->setProperty("danger", false);
        repolish(recordBtn_);
    }
    showParams();
}

void MixEditorPage::finishRecording()
{
    if (!recordMode_) return;
    std::vector<float> samples = engine_->stopRecording();
    const qint64 startedAt = previewStartMs_;
    const int j = recordFor_;
    recordMode_ = false;
    recordBtn_->setText(TR("Felvétel"));
    recordBtn_->setProperty("danger", false);
    repolish(recordBtn_);
    stopPreview();
    if (currentIndex() < 0 || j >= shown()) return;

    // A csend levágása az elejéről és a végéről (küszöb: −40 dB), kis ráhagyással.
    const float threshold = 0.01f;
    size_t first = 0, last = samples.size();
    while (first < samples.size() && std::fabs(samples[first]) < threshold) ++first;
    while (last > first && std::fabs(samples[last - 1]) < threshold) --last;
    if (last <= first || last - first < size_t(eter::kRate) / 4) {
        showParams();
        emit message(TR("A felvétel üres vagy túl halk – nem jött jel a mikrofonról."));
        return;
    }
    first = first > size_t(eter::kRate) / 10 ? first - eter::kRate / 10 : 0;
    last = std::min(samples.size(), last + size_t(eter::kRate) / 4);
    const std::vector<float> cut(samples.begin() + first, samples.begin() + last);

    const QString dir = paths::dir(paths::VoiceTracks);
    QDir().mkpath(dir);
    const QDateTime now = eter::wallNow();
    const QString path = dir + QStringLiteral("/vt-%1.wav").arg(now.toString("yyyyMMdd-HHmmss"));
    if (!writeMonoWav(path, cut, eter::kRate)) {
        showParams();
        emit message(TR("A felvétel nem menthető ide: %1").arg(path));
        return;
    }
    const QString title = TR("Voice track %1").arg(now.toString("MM.dd. HH:mm:ss"));
    const qint64 durMs = qint64(cut.size()) * 1000 / eter::kRate;
    // A felvétel az előhallgatás indulásakor kezdődött; a levágott csenddel későbbre kerül.
    const qint64 offset = round100(startedAt + qint64(first) * 1000 / eter::kRate - timeline_->clipStart(j + 1));
    const int fromEntry = pairs_[currentIndex()].fromEntry;
    auto apply = [this, j, offset, durMs, fromEntry](int id) {
        if (!id) {
            showParams();
            return;
        }
        // Közben másik átmenetre váltottak: a voice track a hangtárban megvan, de ide nem kerül automatikusan.
        if (currentIndex() < 0 || pairs_[currentIndex()].fromEntry != fromEntry || j >= shown()) {
            emit message(TR("A voice track elkészült, de közben másik átmenetet nyitottál meg; a Hangtár… gombbal választható."));
            return;
        }
        MixParams p = timeline_->params(j);
        p.vtItemId = id;
        p.vtOffsetMs = offset;
        dirty_[j] = true;
        scopePair_->setChecked(true);
        timeline_->setParams(j, p, false);
        applyVt(j);
        showParams();
        scheduleAutoSave();
        emit message(TR("Felvétel kész (%1). Hallgasd vissza, igazítsd a helyét, majd mentsd.").arg(formatMs(durMs)));
    };
    if (vtUploader_) {
        emit message(TR("A felvétel feltöltése a playoutra…"));
        vtUploader_(path, title, apply);
        return;
    }
    Item it;
    it.categoryId = db_->voiceTrackCategory();
    it.path = path;
    it.title = title;
    it.artist = QStringLiteral("");
    it.durationMs = durMs;
    const int id = db_->addItem(it);
    db_->notifyItemsChanged();
    apply(id);
}

// ---------------------------------------------------------- előhallgatás

void MixEditorPage::togglePreview()
{
    if (recordMode_) {
        finishRecording();
        return;
    }
    if (previewing()) stopPreview();
    else startPreview(false);
}

void MixEditorPage::startPreview(bool forRecording, qint64 atMs)
{
    const int i = currentIndex();
    if (i < 0) return;
    emit previewStarting();
    const int nTr = shown();
    pv_ = {};
    pv_.n = nTr + 1;
    std::string err;
    for (int k = 0; k < pv_.n; ++k) {
        const Item &it = k == 0 ? pairs_[i].from : pairs_[i + k - 1].to;
        if (!engine_->source(kClipCh[k]).load(it.path.toStdString(), &err)) {
            for (int c = 0; c < 3; ++c) engine_->source(kClipCh[c]).unload();
            emit message(QString::fromStdString(err));
            return;
        }
        engine_->source(kClipCh[k]).setEnvelope(env::toSource(timeline_->envelope(k), eter::kRate));
    }
    const int a = timeline_->active();
    for (int j = 0; j < nTr; ++j) {
        pv_.tr[j] = timeline_->params(j);
        if (forRecording && j == a) pv_.tr[j].vtItemId = 0;       // felvétel közben a korábbi voice track nem szól
        if (pv_.tr[j].vtItemId) {
            const Item it = db_->item(pv_.tr[j].vtItemId);
            if (it.id && engine_->source(kVtCh[j]).load(it.path.toStdString(), &err)) {
                engine_->source(kVtCh[j]).setEnvelope(env::toSource(env::fromString(it.volumeEnv), eter::kRate));
                const Wave w = waves_.value(it.id);
                pv_.vtDur[j] = w.ready ? w.durMs : it.durationMs;
            }
        }
        if (pv_.tr[j].ovlItemId) {
            const Item it = db_->item(pv_.tr[j].ovlItemId);
            if (it.id && engine_->source(kOvlCh[j]).load(it.path.toStdString(), &err)) {
                engine_->source(kOvlCh[j]).setEnvelope(env::toSource(env::fromString(it.volumeEnv), eter::kRate));
                if (it.cueInMs > 0) engine_->source(kOvlCh[j]).seek(it.cueInMs * eter::kRate / 1000);
                const Wave w = waves_.value(it.id);
                pv_.ovlDur[j] = std::max<qint64>(1, w.ready ? w.durMs : it.durationMs);
            }
        }
    }
    for (int k = 0; k < pv_.n; ++k) {
        pv_.cue[k] = timeline_->cue(k);
        pv_.start[k] = timeline_->clipStart(k);
        const Item &it = k == 0 ? pairs_[i].from : pairs_[i + k - 1].to;
        const Wave w = waves_.value(it.id);
        pv_.dur[k] = w.ready ? w.durMs : it.durationMs;
    }
    for (int j = 0; j < nTr; ++j) pv_.tr[j].outEndMs = timeline_->outEndTrack(j);
    if (atMs >= 0) {
        startPreviewAt(atMs);
    } else {
    // Honnan indul: az első átmenet előtt 5 mp-cel. Hármas nézetben, ha a középső elem hosszú,
    // és a második átmenet van kijelölve, akkor közvetlenül az előtt.
    int firstClip = 0;
    if (pv_.n == 3 && a == 1 && pv_.tr[1].mixOutMs - pv_.cue[1] > 30000) {
        firstClip = 1;
        pv_.vtStarted[0] = true;
        pv_.ovlStarted[0] = true;
    }
    const int j0 = firstClip;
    qint64 pos = pv_.tr[j0].mixOutMs - 5000;
    if (pv_.vtDur[j0] > 0) pos = std::min(pos, pv_.tr[j0].mixOutMs + pv_.tr[j0].vtOffsetMs - 2000);
    if (pv_.ovlDur[j0] > 0) pos = std::min(pos, pv_.tr[j0].mixOutMs + pv_.tr[j0].ovlOffsetMs - 2000);
    pos = std::max(pos, pv_.cue[firstClip]);
    previewStartMs_ = pv_.start[firstClip] + (pos - pv_.cue[firstClip]);
    for (int k = 0; k < pv_.n; ++k)
        engine_->source(kClipCh[k]).seek((k == firstClip ? pos : pv_.cue[k]) * eter::kRate / 1000);
    pv_.started = firstClip;
    engine_->source(kClipCh[firstClip]).play();
    }
    phase_ = 1;
    previewNowMs_ = previewStartMs_;
    previewBtn_->setText(TR("Leállítás"));
    previewBtn_->setIcon(theme::icon(theme::Icon::Stop, theme::blueSoft));
    previewBtn_->setProperty("active", true);
    repolish(previewBtn_);
    timer_->start();
}

void MixEditorPage::previewTick()
{
    float l, r;
    for (int k = 0; k < 3; ++k) engine_->source(kClipCh[k]).takePeaks(l, r);
    for (int j = 0; j < 2; ++j) engine_->source(kVtCh[j]).takePeaks(l, r);
    for (int j = 0; j < 2; ++j) engine_->source(kOvlCh[j]).takePeaks(l, r);

    const int k = pv_.started;
    auto &cur = engine_->source(kClipCh[k]);
    const qint64 posMs = cur.position() * 1000 / eter::kRate;
    const qint64 now = pv_.start[k] + (posMs - pv_.cue[k]);        // az idővonal ideje
    timeline_->setPlayhead(now);
    previewNowMs_ = now;

    // A következő elem indítása a mix pontnál
    if (k < pv_.n - 1) {
        const MixParams &p = pv_.tr[k];
        if (posMs >= p.mixOutMs || !cur.playing()) {
            engine_->source(kClipCh[k + 1]).play(int(p.fadeInMs), float(dbToGain(p.startLevelDb)));
            pv_.started = k + 1;
        }
    }

    // Az elemek vége: a beállított végpont előtt indul a kiúsztatás (a mix ponttól függetlenül).
    for (int c = 0; c < pv_.n - 1; ++c) {
        auto &src = engine_->source(kClipCh[c]);
        if (pv_.faded[c] || !src.playing()) continue;
        const MixParams &p = pv_.tr[c];
        const qint64 pos = src.position() * 1000 / eter::kRate;
        qint64 end = p.outEndMs > 0 ? p.outEndMs : p.mixOutMs + p.fadeOutMs;
        if (pv_.dur[c] > 0) end = std::min(end, pv_.dur[c]);
        const bool cutsEarly = pv_.dur[c] <= 0 || end < pv_.dur[c] - 50;
        if (p.fadeOutMs > 0 && pos >= end - p.fadeOutMs) {
            pv_.faded[c] = true;
            src.fadeOutAndStop(int(std::max<qint64>(30, end - pos)), curveFromName(p.curve));
        } else if (p.fadeOutMs <= 0 && cutsEarly && pos >= end - 30) {
            pv_.faded[c] = true;
            src.fadeOutAndStop(30);               // kiúsztatás nélküli vég: rövid lecsengés, hogy ne kattanjon
        }
    }

    // Voice trackek: a saját időpontjukban indulnak, alattuk a zene halkul.
    for (int j = 0; j < pv_.n - 1; ++j) {
        auto &vt = engine_->source(kVtCh[j]);
        if (pv_.vtDur[j] > 0 && !pv_.vtStarted[j] && now >= pv_.start[j + 1] + pv_.tr[j].vtOffsetMs) {
            pv_.vtStarted[j] = true;
            vt.play();
            ++pv_.vtPlaying;
            for (int c = 0; c < pv_.n; ++c) engine_->source(kClipCh[c]).setDuck(float(dbToGain(pv_.tr[j].vtDuckDb)));
        }
        if (pv_.vtStarted[j] && vt.takeFinished()) {
            if (--pv_.vtPlaying <= 0)
                for (int c = 0; c < pv_.n; ++c) engine_->source(kClipCh[c]).setDuck(1.f);
        }
    }
    // Ráfektetett elemek: a saját időpontjukban indulnak, a zenével együtt szólnak.
    for (int j = 0; j < pv_.n - 1; ++j) {
        auto &ov = engine_->source(kOvlCh[j]);
        if (pv_.ovlDur[j] > 0 && !pv_.ovlStarted[j] && now >= pv_.start[j + 1] + pv_.tr[j].ovlOffsetMs) {
            pv_.ovlStarted[j] = true;
            ov.play();
            if (pv_.tr[j].ovlDuckDb < 0)
                for (int c = 0; c < pv_.n; ++c) engine_->source(kClipCh[c]).setDuck(float(dbToGain(pv_.tr[j].ovlDuckDb)));
        }
        if (pv_.ovlStarted[j] && ov.takeFinished() && pv_.tr[j].ovlDuckDb < 0 && pv_.vtPlaying <= 0)
            for (int c = 0; c < pv_.n; ++c) engine_->source(kClipCh[c]).setDuck(1.f);
    }

    bool anyPlaying = false;
    for (int c = 0; c < pv_.n; ++c) anyPlaying = anyPlaying || engine_->source(kClipCh[c]).playing();

    if (recordMode_) {
        const float peak = engine_->recordPeak();
        state_->setText(TR("felvétel… %1  ·  szint: %2").arg(clockText(std::max<qint64>(0, now - previewStartMs_)))
                            .arg(peak > 0.001f ? TR("%1 dB").arg(20.0 * std::log10(peak), 0, 'f', 0) : TR("nincs jel")));
        // Felvétel közben az utolsó elem a végéig szól; legfeljebb 3 perc után leáll.
        if (now - previewStartMs_ > 180000 || (pv_.started == pv_.n - 1 && !anyPlaying)) finishRecording();
        return;
    }

    if (pv_.started == pv_.n - 1) {
        const int j = pv_.n - 2;
        const MixParams &p = pv_.tr[j];
        qint64 tail = std::max((p.outEndMs > 0 ? p.outEndMs : p.mixOutMs + p.fadeOutMs) - p.mixOutMs, p.fadeInMs);
        if (pv_.vtDur[j] > 0) tail = std::max(tail, p.vtOffsetMs + pv_.vtDur[j]);
        if (pv_.ovlDur[j] > 0) tail = std::max(tail, p.ovlOffsetMs + pv_.ovlDur[j]);
        if (p.introMs > p.cueInMs) tail = std::max(tail, p.introMs - p.cueInMs);
        tail = std::min<qint64>(tail + 4000, 120000);
        const qint64 lastMs = engine_->source(kClipCh[pv_.n - 1]).position() * 1000 / eter::kRate - pv_.cue[pv_.n - 1];
        if (lastMs >= tail || !anyPlaying) {
            const bool again = loop_->isChecked();
            stopPreview();
            if (again) startPreview(false);           // a közben módosított beállításokkal indul újra
        }
    }
}

void MixEditorPage::startPreviewAt(qint64 t)
{
    // Az idővonal t időpontjától: ami ott épp szól, a megfelelő helyéről indul, a többi a maga idején.
    t = std::max(t, pv_.start[0]);
    int last = 0;                                            // az utolsó elem, amely t-ig elindult
    for (int k = 1; k < pv_.n; ++k)
        if (pv_.start[k] <= t) last = k;
    previewStartMs_ = t;
    for (int k = 0; k < pv_.n; ++k) {
        auto &src = engine_->source(kClipCh[k]);
        if (k > last) {
            src.seek(pv_.cue[k] * eter::kRate / 1000);
            continue;
        }
        const qint64 into = t - pv_.start[k];                    // ennyivel a kezdete után
        qint64 end = pv_.dur[k] > 0 ? pv_.dur[k] : pv_.cue[k] + into + 1;
        if (k < pv_.n - 1) end = std::min(end, pv_.tr[k].outEndMs > 0 ? pv_.tr[k].outEndMs : end);
        const qint64 pos = pv_.cue[k] + into;
        if (pos >= end - 30 && k < last) {                       // már elhallgatott
            pv_.faded[k] = true;
            continue;
        }
        src.seek(pos * eter::kRate / 1000);
        if (k > 0) {
            // Beúsztatás közben: a hátralévő részével, a megfelelő szintről.
            const MixParams &p = pv_.tr[k - 1];
            const double g0 = dbToGain(p.startLevelDb);
            if (into < p.fadeInMs) {
                const double f = double(into) / double(std::max<qint64>(1, p.fadeInMs));
                src.play(int(p.fadeInMs - into), float(g0 + (1.0 - g0) * f));
            } else {
                src.play();
            }
        } else {
            src.play();
        }
    }
    pv_.started = last;
    // Voice trackek és ráfektetett elemek: ami t-nél már tart, a megfelelő helyéről szól; ami véget ért, nem indul.
    for (int j = 0; j < pv_.n - 1; ++j) {
        if (pv_.vtDur[j] > 0) {
            const qint64 into = t - (pv_.start[j + 1] + pv_.tr[j].vtOffsetMs);
            if (into >= pv_.vtDur[j]) pv_.vtStarted[j] = true;
            else if (into > 0) {
                auto &vt = engine_->source(kVtCh[j]);
                vt.seek(into * eter::kRate / 1000);
                pv_.vtStarted[j] = true;
                vt.play();
                ++pv_.vtPlaying;
                for (int c = 0; c < pv_.n; ++c) engine_->source(kClipCh[c]).setDuck(float(dbToGain(pv_.tr[j].vtDuckDb)));
            }
        }
        if (pv_.ovlDur[j] > 0) {
            const qint64 into = t - (pv_.start[j + 1] + pv_.tr[j].ovlOffsetMs);
            if (into >= pv_.ovlDur[j]) pv_.ovlStarted[j] = true;
            else if (into > 0) {
                auto &ov = engine_->source(kOvlCh[j]);
                const Item it = db_->item(pv_.tr[j].ovlItemId);
                ov.seek((std::max<qint64>(0, it.cueInMs) + into) * eter::kRate / 1000);
                pv_.ovlStarted[j] = true;
                ov.play();
                if (pv_.tr[j].ovlDuckDb < 0)
                    for (int c = 0; c < pv_.n; ++c) engine_->source(kClipCh[c]).setDuck(float(dbToGain(pv_.tr[j].ovlDuckDb)));
            }
        }
    }
}

void MixEditorPage::stopPreview()
{
    if (phase_ == 0) return;
    phase_ = 0;
    timer_->stop();
    for (int k = 0; k < 3; ++k) engine_->source(kClipCh[k]).unload();
    for (int j = 0; j < 2; ++j) engine_->source(kVtCh[j]).unload();
    for (int j = 0; j < 2; ++j) engine_->source(kOvlCh[j]).unload();
    timeline_->setPlayhead(-1);
    previewBtn_->setText(TR("Előhallgatás"));
    previewBtn_->setIcon(theme::icon(theme::Icon::Play, theme::text));
    previewBtn_->setProperty("active", false);
    repolish(previewBtn_);
    if (recordMode_) {
        // Felvétel közben állt le (például fülváltás miatt): a felvételt eldobjuk.
        engine_->stopRecording();
        recordMode_ = false;
        recordBtn_->setText(TR("Felvétel"));
        recordBtn_->setProperty("danger", false);
        repolish(recordBtn_);
        showParams();
    }
}

// ------------------------------------------------------- mini szerkesztő

static int pairIndex(const QVector<MixPair> &pairs, int fromEntry, int toEntry)
{
    for (int i = 0; i < pairs.size(); ++i)
        if (pairs[i].fromEntry == fromEntry && pairs[i].toEntry == toEntry) return i;
    return -1;
}

bool MixEditorPage::quickParams(int fromEntry, int toEntry, MixParams *out, int *kind)
{
    const int i = pairIndex(pairs_, fromEntry, toEntry);
    if (i < 0) return false;
    const MixPair &pair = pairs_[i];
    requestWave(pair.from);
    requestWave(pair.to);
    int k = 0;
    MixParams p = resolve(pair, &k);
    // Az elem vége ugyanúgy, mint az idővonalon: legalább a mix pont, legfeljebb a fájl vége.
    const Wave w = waves_.value(pair.from.id);
    const qint64 dur = w.ready ? w.durMs : pair.from.durationMs;
    qint64 end = p.outEndMs > 0 ? p.outEndMs : p.mixOutMs + p.fadeOutMs;
    if (dur > 0) end = std::min(end, dur);
    p.outEndMs = std::max(end, p.mixOutMs);
    if (out) *out = p;
    if (kind) *kind = k;
    return true;
}

void MixEditorPage::quickSetMix(int fromEntry, int toEntry, qint64 mixOutMs)
{
    MixParams p;
    if (!quickParams(fromEntry, toEntry, &p)) return;
    const MixPair pair = pairs_[pairIndex(pairs_, fromEntry, toEntry)];
    Transition t;
    t.toEntryId = toEntry;
    t.fromEntryId = fromEntry;
    t.mixOutMs = std::max<qint64>(0, mixOutMs);
    // A csúsztatás nem vágja le a kimenő elemet: a vége csak akkor mozdul, ha a mix pont túllépné.
    t.outEndMs = std::max(p.outEndMs, t.mixOutMs);
    t.fadeOutMs = p.fadeOutMs;
    t.fadeOutCurve = p.curve;
    t.cueInMs = p.cueInMs;
    t.fadeInMs = p.fadeInMs;
    t.startLevelDb = p.fadeInMs > 0 ? p.startLevelDb : 0;
    t.vtItemId = p.vtItemId;
    t.vtOffsetMs = p.vtOffsetMs;
    t.vtDuckDb = p.vtDuckDb;
    db_->saveTransition(t);
    emit mixSaved({pair.from.id, pair.to.id});
    // Ha a nagy szerkesztő éppen ezt a párt mutatja, és nincs benne mentetlen módosítás, frissül.
    const int cur = currentIndex();
    if (cur >= 0 && !anyDirty())
        for (int j = 0; j < shown(); ++j)
            if (pairs_[cur + j].fromEntry == fromEntry && pairs_[cur + j].toEntry == toEntry) {
                timeline_->setParams(j, resolve(pairs_[cur + j], &kind_[j]), false);
                showParams();
            }
    refreshTable();
}

void MixEditorPage::quickReset(int fromEntry, int toEntry)
{
    const int i = pairIndex(pairs_, fromEntry, toEntry);
    if (i < 0) return;
    const MixPair pair = pairs_[i];
    db_->deleteTransition(toEntry);
    emit mixSaved({pair.from.id, pair.to.id});
    emit message(TR("Az átmenet egyedi mixe törölve."));
    const int cur = currentIndex();
    if (cur >= 0 && !anyDirty())
        for (int j = 0; j < shown(); ++j)
            if (pairs_[cur + j].fromEntry == fromEntry && pairs_[cur + j].toEntry == toEntry) {
                timeline_->setParams(j, resolve(pairs_[cur + j], &kind_[j]), false);
                showParams();
            }
    refreshTable();
}

void MixEditorPage::selectEntries(int fromEntry, int toEntry)
{
    const int i = pairIndex(pairs_, fromEntry, toEntry);
    if (i >= 0 && currentIndex() != i) selectPair(i);
}

qint64 MixEditorPage::previewOutMs() const
{
    if (phase_ == 0 || previewNowMs_ < 0 || pv_.n < 1) return -1;
    return previewNowMs_ - pv_.start[0] + pv_.cue[0];
}

bool MixEditorPage::quickPreviewing(int fromEntry, int toEntry) const
{
    return phase_ != 0 && fromEntry_ == fromEntry && toEntry_ == toEntry;
}

void MixEditorPage::quickPreviewToggle(int fromEntry, int toEntry)
{
    if (phase_ != 0) {
        const bool same = quickPreviewing(fromEntry, toEntry);
        stopPreview();
        if (same) return;
    }
    const int i = pairIndex(pairs_, fromEntry, toEntry);
    if (i < 0) return;
    if (currentIndex() != i) flushAutoSave();
    if (anyDirty() && currentIndex() != i) {
        emit message(TR("A Mix editorban mentetlen módosítás van; előbb mentsd vagy állítsd vissza."));
        return;
    }
    if (currentIndex() != i) selectPair(i);
    startPreview(false);
}

void MixEditorPage::quickPreviewFrom(int fromEntry, int toEntry, qint64 outMs)
{
    if (recordMode_) return;
    const int i = pairIndex(pairs_, fromEntry, toEntry);
    if (i < 0) return;
    if (currentIndex() != i) flushAutoSave();
    if (anyDirty() && currentIndex() != i) {
        emit message(TR("A Mix editorban mentetlen módosítás van; előbb mentsd vagy állítsd vissza."));
        return;
    }
    if (phase_ != 0) stopPreview();
    if (currentIndex() != i) selectPair(i);
    // A kimenő elem ideje → az idővonal ideje (mint a previewOutMs fordítva).
    startPreview(false, outMs - timeline_->cue(0) + timeline_->clipStart(0));
}

QVector<float> MixEditorPage::quickWave(const Item &item, qint64 *durMs)
{
    requestWave(item);
    const Wave w = waves_.value(item.id);
    if (durMs) *durMs = w.ready ? w.durMs : item.durationMs;
    return w.ready ? w.peaks : QVector<float>();
}

void MixEditorPage::setAutoMixActive(bool on)
{
    autoActive_ = on;
    if (autoBanner_) autoBanner_->setVisible(on);
    updateAutoBanner();
    if (currentIndex() >= 0 && !anyDirty()) loadCurrent();   // a sávok a most érvényes tervet mutassák
}

void MixEditorPage::reloadSmartMix()
{
    smart_ = loadSmartMix(db_);
    mixCache_.clear();
    defaultFadeMs_ = std::clamp(db_->setting("default_fade_out_ms", "2500").toInt(), 100, 15000);
    updateAutoBanner();
    if (currentIndex() >= 0 && !anyDirty()) loadCurrent();
}

static QString secText(int ms) { return QString::number(ms / 1000.0, 'f', 1); }

QString MixEditorPage::smartPlanText() const
{
    const int i = currentIndex();
    if (i < 0) return {};
    const MixPair &pr = pairs_[i];
    const eter::SmartMixSettings &smart_ = smartFor(pr.from);    // a kimenő elem kategóriájának sablonja szerint
    if (!smart_.enabled) return {};
    auto music = [](const Item &it) { return it.kind.isEmpty() || it.kind == QLatin1String("music"); };
    const bool bothMusic = music(pr.from) && music(pr.to);
    const Transition t = db_->transition(pr.toEntry);
    const bool saved = t.toEntryId && t.fromEntryId == pr.fromEntry;
    if (pr.fromNatural || (!saved && (pr.fromTrans.out != QLatin1String("auto") || pr.toTrans.in != QLatin1String("auto"))))
        return TR("Ennél az átmenetnél az óraséma, az elem vagy a kategória átmenet-beállítása szól; itt ez látszik.");
    if (!bothMusic) {
        const bool savedHere = saved || pr.from.userMixOutMs > 0 || pr.to.cueInMs > 0;
        if (!smart_.allItems) return {};
        if (smart_.savedWins && savedHere) return TR("Ennél az átmenetnél a mentett beállítás szól (automatikus mix módban is).");
    }
    const Wave wo = waves_.value(pr.from.id), wi = waves_.value(pr.to.id);
    if (!wo.ready || !wo.profile.valid) return TR("Okos mix: a kimenő elem elemzése még folyik…");
    const eter::SmartMixPlan sp = eter::planAutoMix(wo.profile, wi.profile, music(pr.from), music(pr.to), pr.from.bpm,
                                                    pr.to.bpm, pr.from.musicKey, pr.to.musicKey, eter::withEnding(smart_, pr.from.ending));
    if (!sp.valid) return {};
    QString hidden;
    if (sp.hiddenAtMs > 0)
        hidden = TR(" A kimenő szám végén rejtett rész van: a szám a csendnél (%1) véget ér.").arg(clockText(sp.hiddenAtMs));
    if (sp.segue) {
        QString text = TR("Automatikus mix (nem zenei elem): a következő a hallható vége után indul (%1)").arg(clockText(sp.mixOutMs));
        if (smart_.segueGapMs > 0) text += TR(", %1 mp szünettel").arg(secText(smart_.segueGapMs));
        if (sp.cueInMs > 0) text += TR("; a következő elején %1 mp csend kimarad").arg(secText(int(sp.cueInMs)));
        return text + QStringLiteral(".") + hidden;
    }
    QStringList why;
    why << (sp.fadeEnding ? TR("lecsengő vég (%1 mp)").arg(secText(sp.fadeLenMs)) : TR("hirtelen vég"));
    if (wi.ready && wi.profile.valid)
        why << (sp.softIntro ? TR("lágy intró (%1 mp)").arg(secText(sp.introRampMs)) : TR("erős kezdés"));
    if (smart_.flowAware) {
        if (sp.tempoJumpPct >= 0) why << TR("tempó %1 %").arg(sp.tempoJumpPct);
        if (mkey::valid(pr.from.musicKey) && mkey::valid(pr.to.musicKey))
            why << (sp.keyClash ? TR("hangnem nem illik (%1 → %2)").arg(mkey::display(pr.from.musicKey), mkey::display(pr.to.musicKey))
                                : TR("hangnem illik (%1 → %2)").arg(mkey::display(pr.from.musicKey), mkey::display(pr.to.musicKey)));
    }
    QString result = sp.overlapMs <= smart_.tightMs + 50
                         ? TR("szoros illesztés a hallható végén (%1)").arg(clockText(sp.mixOutMs))
                         : TR("a következő %1 mp-cel a hallható vége előtt indul (%2)").arg(secText(sp.overlapMs), clockText(sp.mixOutMs));
    if (sp.flowLimited) result += TR(", a tempó vagy a hangnem miatt rövidebb átfedéssel");
    QString tplName;
    if (const int tid = mixCache_.get(db_, pr.from.categoryId).templateId)
        for (const MixTemplate &t : loadMixTemplates(db_))
            if (t.id == tid) tplName = t.name;
    return TR("Okos mix ennél az átmenetnél: %1 → %2.").arg(why.join(QStringLiteral(" · ")), result) + hidden
           + (tplName.isEmpty() ? QString() : TR(" (Mix sablon: %1)").arg(tplName));
}

void MixEditorPage::updateAutoBanner()
{
    if (!autoBanner_ || !autoActive_) return;
    QString text = !smart_.allItems
        ? TR("Automatikus mix van bekapcsolva: a két zene közti átmeneteket a program keveri, az itt mentett "
             "beállításuk most nem érvényes (a voice track igen). A nem zenei elemek (jingle, hírek, reklám) "
             "átmenetei a mentett beállítás szerint szólnak. A felső sáv „Mix editor” gombjával válthatsz.")
        : smart_.savedWins
        ? TR("Automatikus mix van bekapcsolva: az átmeneteket a program keveri (a nem zenei elemekét is: csend nélkül, "
             "szorosan). A két zene közti átmenet itt mentett beállítása most nem érvényes; a jingle, hírek, reklám "
             "átmenetének mentett beállítása igen. A voice track mindig marad. A felső sáv „Mix editor” gombjával válthatsz.")
        : TR("Automatikus mix van bekapcsolva: minden átmenetet a program kever (a nem zenei elemekét is: csend nélkül, "
             "szorosan); az itt mentett beállítás most nem érvényes, a voice track igen. A felső sáv „Mix editor” "
             "gombjával válthatsz.");
    const QString plan = smartPlanText();
    if (!plan.isEmpty()) text += QStringLiteral("\n") + plan;
    autoBanner_->setText(text);
}
