#include "RemoteMicPanel.h"
#include "Theme.h"
#include "i18n.h"
#include "net/RemoteMic.h"

#include <QBoxLayout>
#include <QDateTime>
#include <QGridLayout>
#include <QLabel>
#include <QLocale>
#include <QMessageBox>
#include <QPainter>
#include <QPushButton>
#include <QScrollArea>
#include <QSignalBlocker>
#include <QSlider>
#include <algorithm>
#include <cmath>

namespace {

QString mmss(qint64 ms)
{
    const qint64 s = std::max<qint64>(0, ms / 1000);
    return QStringLiteral("%1:%2").arg(s / 60).arg(s % 60, 2, 10, QLatin1Char('0'));
}

QString gainText(int db) { return TR("Hangerő: %1 dB").arg(db > 0 ? QStringLiteral("+%1").arg(db) : QString::number(db)); }

QString delayText(int ms) { return TR("késés %1 mp").arg(i18n::locale().toString(ms / 1000.0, 'f', 2)); }

QString linkText(const RemoteMic::Mic &m)
{
    return delayText(m.delayMs) + QStringLiteral(" · ") + (m.dropouts ? TR("%1 rövid kiesés").arg(m.dropouts) : TR("nincs kiesés"));
}

const RemoteMic::Mic *micOf(const RemoteMic *rm, int key)
{
    for (const RemoteMic::Mic &m : rm->mics())
        if (m.key == key) return &m;
    return nullptr;
}

void tryOpen(RemoteMic *rm, int key, QWidget *parent)
{
    QString why;
    if (!rm->openAir(key, &why)) QMessageBox::information(parent, TR("Távoli mikrofon"), why);
}

} // namespace

MicLevel::MicLevel(QWidget *parent) : QWidget(parent)
{
    setFixedHeight(8);
    setMinimumWidth(70);
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    setAccessibleName(TR("Beszédszint"));
}

void MicLevel::setPeak(float peak)
{
    const float db = 20.f * std::log10(std::max(peak, 1e-5f)), v = std::clamp((db + 50.f) / 50.f, 0.f, 1.f);
    if (std::fabs(v - level_) < 0.004f) return;
    level_ = v;
    update();
}

void MicLevel::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    p.setPen(Qt::NoPen);
    p.setBrush(theme::c("#0f1114"));
    p.drawRoundedRect(rect(), 4, 4);
    if (level_ <= 0.01f) return;
    p.setBrush(level_ > 0.97f ? theme::c("#e5484d") : theme::c("#3fd0b5"));
    p.drawRoundedRect(QRectF(0, 0, width() * double(level_), height()), 4, 4);
}

// ---- A kérés sávja ------------------------------------------------------------------------------------------------

RemoteMicBar::RemoteMicBar(RemoteMic *rm, bool full, QWidget *parent) : QFrame(parent), rm_(rm), full_(full)
{
    setObjectName("remoteMicBar");
    auto *h = new QHBoxLayout(this);
    h->setContentsMargins(14, 8, 10, 8);
    h->setSpacing(10);
    auto *v = new QVBoxLayout;
    v->setSpacing(1);
    title_ = new QLabel;
    title_->setObjectName("remoteMicTitle");
    QFont f = title_->font();
    f.setBold(true);
    title_->setFont(f);
    title_->setTextFormat(Qt::PlainText);
    info_ = new QLabel;
    info_->setObjectName("small");
    info_->setTextFormat(Qt::PlainText);
    v->addWidget(title_);
    v->addWidget(info_);
    h->addLayout(v, 1);
    level_ = new MicLevel;
    level_->setMaximumWidth(160);
    h->addWidget(level_);
    pfl_ = new QPushButton(TR("Belehallgatás"));
    pfl_->setCheckable(true);
    pfl_->setToolTip(TR("Csak az előhallgatás kimenetén szól, adásba nem kerül"));
    no_ = new QPushButton;
    yes_ = new QPushButton;
    yes_->setObjectName("remoteMicYes");
    for (QPushButton *b : {pfl_, no_, yes_}) {
        b->setFocusPolicy(Qt::TabFocus);
        h->addWidget(b);
    }
    connect(pfl_, &QPushButton::clicked, this, [this](bool on) { rm_->setPfl(key_, on); });
    connect(no_, &QPushButton::clicked, this, [this] {
        const RemoteMic::Mic *m = micOf(rm_, key_);
        if (m && m->state == RemoteMic::Requested) rm_->reject(key_);
        else rm_->disconnectMic(key_);
    });
    connect(yes_, &QPushButton::clicked, this, [this] {
        const RemoteMic::Mic *m = micOf(rm_, key_);
        if (!m) return;
        if (m->state == RemoteMic::Requested) rm_->allow(key_);
        else if (m->state == RemoteMic::OnAir) rm_->closeAir(key_);
        else tryOpen(rm_, key_, window());
    });
    connect(rm_, &RemoteMic::micsChanged, this, &RemoteMicBar::refresh);
    connect(rm_, &RemoteMic::meters, this, &RemoteMicBar::meters);
    refresh();
}

void RemoteMicBar::refresh()
{
    const RemoteMic::Mic *show = nullptr;
    int waiting = 0;
    for (const RemoteMic::Mic &m : rm_->mics())
        if (m.state == RemoteMic::Requested) {
            ++waiting;
            if (!show || m.requestedAt < show->requestedAt) show = &m;
        }
    all_ = full_ || (panelHidden && panelHidden());
    if (!show && all_)
        for (const RemoteMic::Mic &m : rm_->mics())
            if (m.state == RemoteMic::OnAir || (m.state == RemoteMic::Allowed && (!show || show->state != RemoteMic::OnAir))) show = &m;
    const int key = show ? show->key : 0;
    const bool toggled = (key != 0) != (key_ != 0);
    key_ = key;
    if (full_) setVisible(key != 0);              // a főablakban az eszköztára tűnik el vele
    if (toggled) emit wantedChanged(key != 0);
    if (!show) return;
    const bool air = show->state == RemoteMic::OnAir, req = show->state == RemoteMic::Requested;
    title_->setText(req ? TR("%1 adásba kér").arg(show->name) : air ? TR("%1 · ADÁSBAN").arg(show->name) : TR("%1 · engedélyezve").arg(show->name));
    pfl_->setChecked(show->pfl);
    pfl_->setVisible(!air);
    no_->setText(req ? TR("Elutasítás") : TR("Bontás"));
    no_->setVisible(!air);
    yes_->setText(req ? TR("Engedélyezés") : air ? TR("Mikrofon ki") : TR("Mikrofon be"));
    const QColor edge = air ? QColor("#d13b32") : theme::amber;
    setStyleSheet(QStringLiteral("QFrame#remoteMicBar { background: %1; border: 1px solid %2; border-radius: 6px; }"
                                 "QPushButton#remoteMicYes { background: %2; border-color: %2; color: %3; font-weight: 700; }")
                      .arg(theme::c(air ? "#271818" : "#2a2416").name(), edge.name(), theme::onColor(edge).name()));
    setProperty("waiting", waiting);
    meters();
}

void RemoteMicBar::meters()
{
    if (!full_ && panelHidden && panelHidden() != all_) {
        all_ = !all_;                              // a refresh() ide visszatér: ne induljon újra
        refresh();
        return;
    }
    const RemoteMic::Mic *m = key_ ? micOf(rm_, key_) : nullptr;
    if (!m) return;
    level_->setPeak(m->peak);
    QStringList l{m->address, linkText(*m)};
    if (m->state == RemoteMic::OnAir) l.prepend(mmss(QDateTime::currentMSecsSinceEpoch() - m->airSince));
    if (const int n = property("waiting").toInt(); n > 1) l << TR("még %1 kérés vár").arg(n - 1);
    info_->setText(l.join(QStringLiteral(" · ")));
}

// ---- A panel ------------------------------------------------------------------------------------------------------

RemoteMicPanel::RemoteMicPanel(QWidget *parent) : QWidget(parent)
{
    setObjectName("remoteMicPanel");
    auto *v = new QVBoxLayout(this);
    v->setContentsMargins(0, 0, 0, 0);
    auto *area = new QScrollArea;
    area->setWidgetResizable(true);
    area->setFrameShape(QFrame::NoFrame);
    auto *body = new QWidget;
    list_ = new QVBoxLayout(body);
    list_->setContentsMargins(10, 10, 10, 10);
    list_->setSpacing(8);
    empty_ = new QLabel;
    empty_->setObjectName("small");
    empty_->setWordWrap(true);
    empty_->setTextInteractionFlags(Qt::TextSelectableByMouse);
    settings_ = new QPushButton(TR("Beállítások…"));
    connect(settings_, &QPushButton::clicked, this, &RemoteMicPanel::settingsRequested);
    list_->addWidget(empty_);
    list_->addWidget(settings_, 0, Qt::AlignLeft);
    list_->addStretch(1);
    area->setWidget(body);
    v->addWidget(area);
}

void RemoteMicPanel::attach(RemoteMic *rm)
{
    rm_ = rm;
    connect(rm, &RemoteMic::micsChanged, this, &RemoteMicPanel::refresh);
    connect(rm, &RemoteMic::statusChanged, this, &RemoteMicPanel::refresh);
    connect(rm, &RemoteMic::meters, this, &RemoteMicPanel::meters);
    refresh();
}

RemoteMicPanel::Row RemoteMicPanel::makeRow(int key)
{
    Row r;
    r.frame = new QFrame;
    r.frame->setObjectName("remoteMicRow");
    auto *g = new QGridLayout(r.frame);
    g->setContentsMargins(12, 10, 12, 10);
    g->setHorizontalSpacing(12);
    g->setVerticalSpacing(6);
    r.name = new QLabel;
    r.name->setTextFormat(Qt::PlainText);
    QFont f = r.name->font();
    f.setBold(true);
    r.name->setFont(f);
    r.state = new QLabel;
    r.state->setFont(f);
    r.info = new QLabel;
    r.info->setObjectName("small");
    r.level = new MicLevel;
    r.slider = new QSlider(Qt::Horizontal);
    r.slider->setRange(-30, 15);
    r.slider->setAccessibleName(TR("Hangerő"));
    r.slider->setMinimumWidth(70);
    r.gain = new QLabel;
    r.gain->setObjectName("small");
    r.pfl = new QPushButton(TR("Belehallgatás"));
    r.pfl->setCheckable(true);
    r.pfl->setToolTip(TR("Csak az előhallgatás kimenetén szól, adásba nem kerül"));
    r.no = new QPushButton;
    r.main = new QPushButton;
    r.main->setObjectName("remoteMicMain");
    g->addWidget(r.name, 0, 0);
    g->addWidget(r.state, 0, 1, Qt::AlignRight);
    g->addWidget(r.level, 1, 0, 1, 2);
    g->addWidget(r.info, 2, 0, 1, 2);
    auto *vol = new QHBoxLayout;
    vol->addWidget(r.gain);
    vol->addWidget(r.slider, 1);
    g->addLayout(vol, 3, 0, 1, 2);
    auto *btn = new QHBoxLayout;
    btn->addWidget(r.no);
    btn->addWidget(r.pfl);
    btn->addWidget(r.main, 1);
    g->addLayout(btn, 4, 0, 1, 2);
    g->setColumnStretch(0, 1);
    connect(r.slider, &QSlider::valueChanged, this, [this, key, label = r.gain](int v) {
        rm_->setGain(key, float(v));
        label->setText(gainText(v));
    });
    connect(r.pfl, &QPushButton::clicked, this, [this, key](bool on) { rm_->setPfl(key, on); });
    connect(r.no, &QPushButton::clicked, this, [this, key] {
        const RemoteMic::Mic *m = micOf(rm_, key);
        if (m && m->state == RemoteMic::Requested) rm_->reject(key);
        else rm_->disconnectMic(key);
    });
    connect(r.main, &QPushButton::clicked, this, [this, key] {
        const RemoteMic::Mic *m = micOf(rm_, key);
        if (!m) return;
        if (m->state == RemoteMic::OnAir) rm_->closeAir(key);
        else if (m->state == RemoteMic::Requested) rm_->allow(key);
        else tryOpen(rm_, key, window());
    });
    return r;
}

void RemoteMicPanel::refresh()
{
    if (!rm_) return;
    const QVector<RemoteMic::Mic> &all = rm_->mics();
    for (int k : rows_.keys())
        if (!micOf(rm_, k)) {
            rows_[k].frame->hide();
            rows_.take(k).frame->deleteLater();        // a gomb kattintásából is ide juthat
        }
    empty_->setVisible(all.isEmpty());
    settings_->setVisible(all.isEmpty());
    if (all.isEmpty())
        empty_->setText(rm_->running() ? TR("Nincs csatlakozott távoli mikrofon. A telefonon ezt a címet kell megnyitni:\n%1").arg(rm_->urls().join(QLatin1Char('\n')))
                                       : rm_->statusText());
    int at = 0;
    for (const RemoteMic::Mic &m : all) {
        if (!rows_.contains(m.key)) {
            rows_.insert(m.key, makeRow(m.key));
            Row &n = rows_[m.key];
            const int db = int(std::lround(m.gainDb));
            const QSignalBlocker b(n.slider);
            n.slider->setValue(db);
            n.gain->setText(gainText(db));
        }
        Row &r = rows_[m.key];
        if (list_->indexOf(r.frame) != at) list_->insertWidget(at, r.frame);
        ++at;
        const bool air = m.state == RemoteMic::OnAir, lost = m.state == RemoteMic::Lost;
        r.name->setText(m.name);
        r.pfl->setChecked(m.pfl);
        r.pfl->setVisible(!air && !lost);
        r.no->setText(m.state == RemoteMic::Requested ? TR("Elutasítás") : TR("Bontás"));
        r.no->setVisible(!air);
        r.main->setVisible(!lost && m.state != RemoteMic::Testing);
        r.main->setText(air ? TR("Mikrofon ki") : m.state == RemoteMic::Requested ? TR("Engedélyezés") : TR("Mikrofon be"));
        const QColor edge = air ? QColor("#d13b32") : m.state == RemoteMic::Requested ? theme::amber : theme::c("#30353e");
        const QColor btn = air ? QColor("#d13b32") : theme::amber;
        const QString css = QStringLiteral("QFrame#remoteMicRow { background: %1; border: 1px solid %2; border-radius: 6px; }"
                                           "QPushButton#remoteMicMain { background: %3; border-color: %3; color: %4; font-weight: 700; }")
                                .arg(theme::c(air ? "#271818" : "#1b1e24").name(), edge.name(), btn.name(), theme::onColor(btn).name());
        if (r.frame->styleSheet() != css) r.frame->setStyleSheet(css);
    }
    meters();
}

void RemoteMicPanel::meters()
{
    if (!rm_ || !isVisible()) return;
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    for (const RemoteMic::Mic &m : rm_->mics()) {
        const auto it = rows_.constFind(m.key);
        if (it == rows_.cend()) continue;
        QString st;
        QColor c = theme::c("#9aa3af");
        switch (m.state) {
        case RemoteMic::Testing: st = TR("próbálja"); break;
        case RemoteMic::Requested: st = TR("ADÁSBA KÉR"), c = theme::amber; break;
        case RemoteMic::Allowed: st = TR("ENGEDÉLYEZVE"), c = theme::c("#7ee2a0"); break;
        case RemoteMic::OnAir: st = TR("ADÁSBAN · %1").arg(mmss(now - m.airSince)), c = theme::c("#ff9d95"); break;
        case RemoteMic::Lost: st = TR("MEGSZAKADT · %1").arg(mmss(now - m.lostSince)), c = theme::c("#ffd58a"); break;
        }
        it->state->setText(st);
        it->state->setStyleSheet(QStringLiteral("color: %1;").arg(c.name()));
        it->level->setPeak(m.peak);
        it->info->setText(m.state == RemoteMic::Lost ? TR("Ha visszatér, a mikrofonja zárva marad, amíg be nem kapcsolod.")
                                                     : m.address + QStringLiteral(" · ") + linkText(m) + (m.muted ? QStringLiteral(" · ") + TR("némítva az eszközön") : QString()));
    }
}
