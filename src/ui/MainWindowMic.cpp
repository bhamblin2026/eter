// A Mikrofon (ON AIR) gomb és a webhookok eseményei (Beállítások → Mikrofon, Beállítások → Webhookok).
#include "ui/Access.h"
#include "core/StationTime.h"
#include "ui/MainWindow.h"
#include "ui/Shortcuts.h"

#include "i18n.h"
#include "net/RemoteMic.h"
#include "net/Webhooks.h"
#include "ui/CartwallPanel.h"
#include "ui/PlayerWidget.h"

#include <QAbstractSpinBox>
#include <QApplication>
#include <QDateTime>
#include <QDialog>
#include <QKeyEvent>
#include <QKeySequence>
#include <QLabel>
#include <QLineEdit>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QSettings>
#include <QTextEdit>
#include <QTimer>
#include <cmath>
#include <cstdio>

namespace {

QString mmss(qint64 ms)
{
    const qint64 s = std::max<qint64>(0, ms / 1000);
    return QStringLiteral("%1:%2").arg(s / 60).arg(s % 60, 2, 10, QLatin1Char('0'));
}

QString kindOf(const QString &kind)
{
    if (kind.isEmpty() || kind == QLatin1String("music")) return QStringLiteral("music");
    if (kind == QLatin1String("voicetrack")) return QStringLiteral("vt");
    return QStringLiteral("other");
}

} // namespace

void MainWindow::setupMic()
{
    webhooks_ = new Webhooks(this);
    micRamp_ = new QTimer(this);
    micRamp_->setInterval(20);
    connect(micRamp_, &QTimer::timeout, this, [this] {
        const float step = 20.f / float(std::max(20, micCfg_.rampMs)) * (1.f - float(std::pow(10.0, micCfg_.duckDb / 20.0)) + 0.0001f);
        if (std::abs(micGain_ - micTarget_) <= step) {
            micGain_ = micTarget_;
            micRamp_->stop();
        } else {
            micGain_ += micGain_ < micTarget_ ? step : -step;
        }
        applyMixerGains();
    });
    micAutoOff_ = new QTimer(this);
    micAutoOff_->setSingleShot(true);
    connect(micAutoOff_, &QTimer::timeout, this, [this] {
        if (remoteMic_) remoteMic_->closeAllAir(TR("automatikus kikapcsolás"));
        setMic(false, TR("A mikrofon %1 perc után magától kikapcsolt (Beállítások → Mikrofon).").arg(micCfg_.autoOffMin));
    });
    if (cartPanel_) {
        connect(cartPanel_, &CartwallPanel::started, this, [this](int slot, const QString &label) {
            QHash<QString, QString> v{{"event", Webhooks::eventKey(Webhooks::Cart)},
                                      {"time", eter::isoWall(eter::wallNow())},
                                      {"cart_slot", QString::number(slot + 1)},
                                      {"cart_title", label},
                                      {"mic", micOn_ ? "on" : "off"}};
            webhooks_->fire(Webhooks::Cart, v, QString(), TR("cart %1: %2").arg(slot + 1).arg(label));
        });
    }
    reloadMicSettings();
}

void MainWindow::reloadMicSettings()
{
    QSettings s;
    micCfg_.button = s.value("mic/button", true).toBool();
    micCfg_.key = Shortcuts::instance().key(QStringLiteral("mic"));
    micCfg_.ptt = s.value("mic/ptt", false).toBool();
    micCfg_.duckDb = std::clamp(s.value("mic/duckDb", -12.0).toDouble(), -40.0, 0.0);
    micCfg_.rampMs = std::clamp(s.value("mic/rampMs", 400).toInt(), 0, 5000);
    micCfg_.autoOffMin = std::clamp(s.value("mic/autoOffMin", 10).toInt(), 0, 240);
    micCfg_.log = s.value("mic/log", true).toBool();
    if (micOn_) {
        const bool duck = micLocal_ || !remoteMic_ || remoteMic_->config().duck;
        micTarget_ = duck ? float(std::pow(10.0, micCfg_.duckDb / 20.0)) : 1.f;
        if (micRamp_) micRamp_->start();
        if (micAutoOff_) {
            if (micCfg_.autoOffMin > 0) micAutoOff_->start(micCfg_.autoOffMin * 60000);
            else micAutoOff_->stop();
        }
    }
    updateMicView();
}

void MainWindow::toggleMic()
{
    if (!micOn_) return setMic(true);
    if (remoteMic_) remoteMic_->closeAllAir(TR("a stúdióból"));
    setMic(false);
}

void MainWindow::setMic(bool on, const QString &reason)
{
    micLocal_ = on;
    applyMixerGains();                         // a hangbuszok mikrofonja nyílik vagy zárul
    applyMonitorLevel();                       // a monitor elnémul, amíg a stúdió mikrofonja él (gerjedés ellen)
    updateMicState(reason);
}

// ON AIR: a stúdió mikrofonja vagy egy távoli mikrofon él.
void MainWindow::updateMicState(const QString &reason)
{
    const int remote = remoteMic_ ? remoteMic_->onAirCount() : 0;
    const bool on = micLocal_ || remote > 0;
    const bool duck = on && (micLocal_ || remoteMic_->config().duck);
    const float target = duck ? float(std::pow(10.0, micCfg_.duckDb / 20.0)) : 1.f;
    if (target != micTarget_) {
        micTarget_ = target;
        if (micCfg_.rampMs <= 0) {
            micGain_ = micTarget_;
            applyMixerGains();
        } else {
            micRamp_->start();
        }
    }
    if (on == micOn_) {
        updateMicView();
        return;
    }
    micOn_ = on;
    const QString mode = mode_ == Auto ? QStringLiteral("auto") : QStringLiteral("assist");
    if (on) {
        micSince_ = QDateTime::currentMSecsSinceEpoch();
        if (micCfg_.log) micLogId_ = db_->logMic(remote ? TR("Távoli mikrofon: %1").arg(remoteMic_->onAirNames()) : TR("Mikrofon"), mode);
        if (micCfg_.autoOffMin > 0) micAutoOff_->start(micCfg_.autoOffMin * 60000);
    } else {
        if (micLogId_) db_->logEnd(micLogId_, QStringLiteral("stopped"));
        micLogId_ = 0;
        micAutoOff_->stop();
    }
    // A webhookban az épp szóló elem is (például „a mikrofon a … után szólt”).
    QHash<QString, QString> v{{"event", Webhooks::eventKey(on ? Webhooks::MicOn : Webhooks::MicOff)},
                              {"time", eter::isoWall(eter::wallNow())},
                              {"mic", on ? "on" : "off"}};
    if (const int p = onAirPlayer(); p >= 0)
        if (const Row *row = rowById(players_[p]->rowId)) {
            v.insert("artist", row->item.artist);
            v.insert("title", row->item.title);
        }
    webhooks_->fire(on ? Webhooks::MicOn : Webhooks::MicOff, v, QString(), on ? TR("mikrofon be") : TR("mikrofon ki"));
    updateMicView();
    if (!reason.isEmpty()) sayWarning(TR("Mikrofon"), reason, 10000);
}

void MainWindow::updateMicView()
{
    if (!micBtn_) return;
    const QString key = micCfg_.ptt ? TR("%1 (nyomva)").arg(Shortcuts::display(micCfg_.key)) : Shortcuts::display(micCfg_.key);
    const QString elapsed = mmss(QDateTime::currentMSecsSinceEpoch() - micSince_);
    // Ha csak távoli mikrofon él, a gomb azt mutatja; a kattintás azt is zárja.
    const QString remote = remoteMic_ && !micLocal_ ? remoteMic_->onAirNames() : QString();
    micBtn_->setVisible(micCfg_.button);
    micBtn_->setChecked(micOn_);
    micBtn_->setText(!remote.isEmpty() ? micBtn_->fontMetrics().elidedText(remote, Qt::ElideRight, 88) + QLatin1Char('\n') + elapsed
                    : micOn_ ? QStringLiteral("ON AIR\n") + elapsed
                            : TR("Mikrofon") + (key.isEmpty() ? QString() : QLatin1Char('\n') + key));
    micBtn_->setToolTip(TR("Mikrofon (ON AIR): jelez (webhook, adásnapló), és amíg be van kapcsolva, halkítja a zenét. "
                           "A mikrofon hangja nem megy át a programon. (Beállítások → Mikrofon)")
                        + (remote.isEmpty() ? QString() : QStringLiteral("\n") + TR("Most távoli mikrofon szól: %1. A gomb azt is kikapcsolja.").arg(remote)));
    const QString style = micOn_ ? QStringLiteral("QPushButton#micButton { background: #e5484d; color: #ffffff; border: 1px solid #e5484d;"
                                                  " font-weight: 600; }")
                                 : QString();
    if (micBtn_->styleSheet() != style) micBtn_->setStyleSheet(style);
    if (micBadge_) {
        micBadge_->setVisible(micOn_);
        if (micOn_) micBadge_->setText(QStringLiteral("ON AIR · ") + elapsed);
    }
}

// A Mikrofon gomb billentyűje (alap: F8): kapcsoló, vagy nyomva tartva szól. Csak a főablakban (és a belőle kiemelt
// paneleken), és szövegmezőben csak funkcióbillentyűként.
bool MainWindow::micKeyMatches(const QKeyEvent *k) const
{
    if (!micBtn_ || micCfg_.key.isEmpty()) return false;
    return Shortcuts::matches(k, micCfg_.key);   // egyedülálló jobb oldali módosító is lehet
}

bool MainWindow::micKeyEvent(QKeyEvent *k, bool press)
{
    if (k->isAutoRepeat() || !micKeyMatches(k)) return false;
    QWidget *active = QApplication::activeWindow();
    bool ours = active == this;
    for (QWidget *w = active; !ours && w; w = w->parentWidget())
        if (qobject_cast<QDialog *>(w)) break;
        else if (w == this) ours = true;
    if (!ours || QApplication::activePopupWidget() || QApplication::activeModalWidget()) return false;
    const bool fkey = k->key() >= Qt::Key_F1 && k->key() <= Qt::Key_F35;
    if (QWidget *f = QApplication::focusWidget(); !fkey && f
        && (qobject_cast<QLineEdit *>(f) || qobject_cast<QAbstractSpinBox *>(f) || qobject_cast<QTextEdit *>(f) || qobject_cast<QPlainTextEdit *>(f)))
        return false;
    if (press && !Access::allow(Access::Play, TR("Mikrofon"))) return true;
    if (micCfg_.ptt) setMic(press);
    else if (press) toggleMic();
    return true;
}

// Új elem adásban / az adás leállt: a webhookoknak (a „Most szól” frissítésével egy ütemben).
void MainWindow::fireTrackHooks()
{
    if (!webhooks_) return;
    const int onAir = onAirPlayer();
    const Row *row = onAir >= 0 ? rowById(players_[onAir]->rowId) : nullptr;
    if (row) {
        hookIdleSince_ = 0;
        if (row->id == hookRowId_) return;
        hookRowId_ = row->id;
        QHash<QString, QString> v{{"event", Webhooks::eventKey(Webhooks::Track)},
                                  {"time", eter::isoWall(eter::wallNow())},
                                  {"artist", row->item.artist},
                                  {"title", row->item.title},
                                  {"category", row->item.categoryName},
                                  {"kind", row->item.kind.isEmpty() ? QStringLiteral("music") : row->item.kind},
                                  {"duration", mmss(row->item.durationMs + 500)},
                                  {"duration_s", QString::number((row->item.durationMs + 500) / 1000)},
                                  {"player", QString(QChar('A' + onAir))},
                                  {"mic", micOn_ ? "on" : "off"},
                                  {"next_artist", QString()},
                                  {"next_title", QString()}};
        if (const int sb = standbyPlayer(); sb >= 0)
            if (const Row *n = rowById(players_[sb]->rowId)) {
                v.insert("next_artist", n->item.artist);
                v.insert("next_title", n->item.title);
            }
        const QString what = row->item.artist.isEmpty() ? row->item.title : row->item.artist + QStringLiteral(" – ") + row->item.title;
        webhooks_->fire(Webhooks::Track, v, kindOf(row->item.kind), what);
        return;
    }
    if (hookRowId_ <= 0) return;
    if (std::any_of(std::begin(players_), std::end(players_), [](PlayerWidget *p) { return p->isPlaying(); })) return;
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    if (!hookIdleSince_) hookIdleSince_ = now;
    if (now - hookIdleSince_ < 3000) return;
    hookRowId_ = 0;
    webhooks_->fire(Webhooks::Stop,
                    {{"event", Webhooks::eventKey(Webhooks::Stop)}, {"time", eter::isoWall(eter::wallNow())},
                     {"mic", micOn_ ? "on" : "off"}},
                    QString(), TR("szünet"));
}
