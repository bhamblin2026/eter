// Távoli mikrofonok a főablakban: a kérés sávja, a panel, a Mikrofon (ON AIR) állapot összekötése és a telefonra küldött adatok.
#include "ui/MainWindow.h"

#include "core/ErrorLog.h"
#include "core/StationTime.h"
#include "i18n.h"
#include "net/RemoteMic.h"
#include "ui/PlayerWidget.h"
#include "ui/PresenterView.h"
#include "ui/RemoteMicPanel.h"
#include "ui/SettingsDialog.h"

#include <QBoxLayout>
#include <QCoreApplication>
#include <QDockWidget>
#include <QMenu>
#include <QPushButton>
#include <QThread>
#include <QToolBar>
#include <QStackedWidget>
#include <QTimer>

void MainWindow::setupRemoteMic()
{
    remoteMic_ = new RemoteMic(&engine_, remoteCtl_, this);
    remoteMic_->buildInfo = [this] { return remoteMicInfo(); };
    remoteMicPanel_->attach(remoteMic_);
    connect(remoteMicPanel_, &RemoteMicPanel::settingsRequested, this, [this] { openSettingsPage(TR("Távoli mikrofon")); });
    // A panelek fölé, eszköztárként: így minden lapon látszik.
    auto *bar = new RemoteMicBar(remoteMic_, false);
    bar->panelHidden = [this] { return !remoteMicPanel_->isVisible() || remoteMicPanel_->visibleRegion().isEmpty(); };
    auto *tb = new QToolBar(this);
    tb->setObjectName(QStringLiteral("remoteMicToolBar"));
    tb->setMovable(false);
    tb->setFloatable(false);
    tb->toggleViewAction()->setVisible(false);
    tb->setContextMenuPolicy(Qt::PreventContextMenu);
    tb->setStyleSheet(QStringLiteral("QToolBar#remoteMicToolBar { border: 0; padding: 4px 6px; spacing: 0; margin: 0; }"));
    bar->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);
    tb->addWidget(bar);
    remoteMicTb_ = tb;
    remoteMicBar_ = bar;
    addToolBarBreak(Qt::TopToolBarArea);
    addToolBar(Qt::TopToolBarArea, tb);
    tb->setVisible(bar->wanted());
    connect(bar, &RemoteMicBar::wantedChanged, tb, &QToolBar::setVisible);
    connect(remoteMic_, &RemoteMic::airChanged, this, [this] { updateMicState(QString()); });
    connect(remoteMic_, &RemoteMic::notice, this, [this](const QString &t, bool warn) {
        if (warn) sayWarning(TR("Távoli mikrofon"), t, 10000);
        else say(t, 6000);
    });
    connect(remoteMic_, &RemoteMic::requested, this, [this](const QString &name) { say(TR("%1 adásba kér").arg(name), 8000); });
    connect(remoteMic_, &RemoteMic::statusChanged, this, &MainWindow::updateRemoteMicDock);
    updateRemoteMicDock();
}

// A panel csak bekapcsolt funkciónál kínálkozik az Ablakok menüben; bekapcsoláskor magától megjelenik.
void MainWindow::updateRemoteMicDock()
{
    QDockWidget *d = docks_.value(QStringLiteral("remotemic"));
    if (!d || !remoteMic_) return;
    const bool on = remoteMic_->config().enabled;
    if (remoteMicWasOn_ >= 0 && on != bool(remoteMicWasOn_)) {
        if (on && docking_) {
            if (!d->isFloating() && dockWidgetArea(d) == Qt::NoDockWidgetArea) tabifyDockWidget(docks_.value(QStringLiteral("library")), d);
            // Más lapon állva (a beállításokból kapcsolták be) a Vezérlőteremre visszatérve jelenik meg.
            if (stack_ && stack_->currentIndex() != 0 && !d->isFloating()) {
                if (!liveHidden_.contains(d)) liveHidden_ << d;
            } else {
                d->show();
                d->raise();
            }
        } else if (!on) {
            liveHidden_.removeAll(d);
            d->hide();
        }
    }
    if (remoteMicWasOn_ < 0 && !on) d->hide();
    remoteMicWasOn_ = on;
    fillWindowsMenu();
}

void MainWindow::reconfigureRemoteMic() { remoteMic_->configure(false); }

void MainWindow::addPresenterMicBar()
{
    if (auto *l = qobject_cast<QBoxLayout *>(presenter_->layout())) l->insertWidget(0, new RemoteMicBar(remoteMic_, true));
}

// Ami a telefonon látszik: a most szóló elem és a vége, a következő, és a következő fix pont.
QJsonObject MainWindow::remoteMicInfo()
{
    auto text = [](const Item &it) { return it.artist.isEmpty() ? it.title : it.artist + QStringLiteral(" – ") + it.title; };
    QJsonObject o;
    if (const int p = onAirPlayer(); p >= 0)
        if (const Row *r = rowById(players_[p]->rowId)) {
            o.insert("now", text(r->item));
            o.insert("endMs", double(onAirLeftMs()));
        }
    for (const Row &r : std::as_const(rows_))
        if (!r.parked && (r.state == Row::Cued || r.state == Row::Pending)) {
            o.insert("next", text(r.item));
            break;
        }
    if (!fixes_.isEmpty())
        if (const Row *r = rowById(fixes_.first().rowId)) {
            o.insert("fix", r->item.title);
            o.insert("fixMs", double(eter::now().msecsTo(fixes_.first().fixedAt)));
        }
    return o;
}

// Fejlesztéshez (ETER_RMIC_TEST=<mappa>): a mappa „cmd” fájljából olvasott stúdióparancsok; a válasz a kimenetre kerül.
QString MainWindow::remoteMicTest(const QString &what)
{
    const QStringList w = what.split(QLatin1Char(' '));
    auto keyOf = [&](const QString &name) {
        for (const RemoteMic::Mic &m : remoteMic_->mics())
            if (m.name == name) return m.key;
        return 0;
    };
    const int k = keyOf(w.value(1));
    QString why;
    if (w[0] == QLatin1String("pair")) return remoteCtl_->openPairing(w.value(1), w.value(2).toInt(), &why) + why;
    if (w[0] == QLatin1String("approve")) {
        const QString c = remoteCtl_->pairing().check;
        remoteCtl_->approvePairing(true);
        return c;
    }
    if (w[0] == QLatin1String("allow")) remoteMic_->allow(k);
    else if (w[0] == QLatin1String("reject")) remoteMic_->reject(k);
    else if (w[0] == QLatin1String("open")) return remoteMic_->openAir(k, &why) ? QStringLiteral("ok") : why;
    else if (w[0] == QLatin1String("close")) remoteMic_->closeAir(k);
    else if (w[0] == QLatin1String("drop")) remoteMic_->disconnectMic(k);
    else if (w[0] == QLatin1String("pfl")) remoteMic_->setPfl(k, w.value(2) == QLatin1String("1"));
    else if (w[0] == QLatin1String("live")) remoteCtl_->setLive(w.value(1) == QLatin1String("1"));
    else if (w[0] == QLatin1String("button")) toggleMic();
    else if (w[0] == QLatin1String("kill")) remoteCtl_->disableAll();
    else if (w[0] == QLatin1String("next")) nextNow();
    else if (w[0] == QLatin1String("presenter")) setPresenterMode(w.value(1) == QLatin1String("1"));
    else if (w[0] == QLatin1String("shot")) return grab().save(w.value(1)) ? QStringLiteral("kép") : QStringLiteral("nincs kép");
    else if (w[0] == QLatin1String("freeze")) QThread::msleep(w.value(1).toUInt());
    else if (w[0] == QLatin1String("rights")) {
        for (const auto &d : remoteCtl_->devices())
            if (d.name == w.value(1)) remoteCtl_->setRights(d.id, w.value(2).toInt());
    } else if (w[0] == QLatin1String("block")) {
        for (const auto &d : remoteCtl_->devices())
            if (d.name == w.value(1)) remoteCtl_->setBlocked(d.id, w.value(2) == QLatin1String("1"));
    } else if (w[0] == QLatin1String("set")) {                  // be- és kikapcsolás, mint a Beállításokból
        RemoteMic::Config c = RemoteMic::loadConfig();
        c.enabled = w.value(1) == QLatin1String("1");
        c.cert = w.value(2).toInt();
        c.certFile = w.value(3);
        c.keyFile = w.value(4);
        RemoteMic::saveConfig(c);
        reconfigureRemoteMic();
    } else if (w[0] == QLatin1String("pairshot")) {
        QDialog *d = makePairDialog(remoteCtl_, this, remotectl::Mic, remoteMic_->url());
        d->show();
        d->findChild<QPushButton *>(QStringLiteral("primary"))->click();
        QCoreApplication::processEvents();
        const QString code = remoteCtl_->pairing().code;
        d->grab().save(w.value(1));
        d->close();
        return remoteMic_->url() + QLatin1Char('#') + remotectl::formatCode(code);
    } else if (w[0] == QLatin1String("status")) return remoteMic_->statusText();
    QStringList l;
    static const char *names[] = {"próba", "kér", "engedélyezve", "ADÁSBAN", "megszakadt"};
    for (const RemoteMic::Mic &m : remoteMic_->mics())
        l << QStringLiteral("%1=%2 szint %3 késés %4 kiesés %5%6").arg(m.name, QString::fromUtf8(names[m.state])).arg(m.peak, 0, 'f', 3).arg(m.delayMs).arg(m.dropouts)
                 .arg(m.muted ? QStringLiteral(" némítva") : QString());
    return QStringLiteral("%1 | ON AIR %2 gomb „%3” halkítás %4").arg(l.isEmpty() ? QStringLiteral("-") : l.join(QStringLiteral("; "))).arg(micOn_)
        .arg(micBtn_->text().replace(QLatin1Char('\n'), QLatin1Char('/'))).arg(micTarget_, 0, 'f', 2);
}
