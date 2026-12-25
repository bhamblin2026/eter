// Keverőpult (Ember+): a pult jelei → műveletek, a program állapota → a pult lámpái, és az állapotsor jelzése.
#include "ember/ConsoleControl.h"
#include "i18n.h"
#include "ui/CartwallPanel.h"
#include "ui/ConsoleDialogs.h"
#include "ui/MainWindow.h"
#include "ui/PlayerWidget.h"
#include "ui/Theme.h"

#include <QPushButton>
#include <QSettings>
#include <QStatusBar>
#include <QStyle>
#include <QTimer>

void MainWindow::setupConsole()
{
    console_ = new ConsoleControl(this);
    connect(console_, &ConsoleControl::buttonPressed, this, &MainWindow::runControl);
    connect(console_, &ConsoleControl::faderStart, this, [this](const QString &id, bool open) { faderStartControl(id, open, console_->faderEnds()); });
    console_->stateValue = [this](const QString &s) { return consoleState(s); };

    // Állapotsor: csak bekapcsolt pultnál látszik; ha nincs kapcsolat, piros, és számolja az időt.
    consoleBtn_ = new QPushButton;
    consoleBtn_->setObjectName("consoleStatus");
    consoleBtn_->setFocusPolicy(Qt::NoFocus);
    consoleBtn_->setFlat(true);
    statusBar()->addPermanentWidget(consoleBtn_);
    connect(consoleBtn_, &QPushButton::clicked, this, [this] { showConsoleLog(this, console_); });
    auto refresh = [this] {
        consoleBtn_->setVisible(console_->enabled());
        if (!console_->enabled()) return;
        const EmberClient *c = console_->client();
        const bool bad = !c->connected();
        const qint64 s = c->downMs() / 1000;
        consoleBtn_->setText(!bad ? (console_->dryRun() ? TR("Keverőpult: próbaüzem") : TR("Keverőpult: kapcsolódva"))
                                  : TR("Keverőpult: nincs kapcsolat (%1)").arg(QStringLiteral("%1:%2").arg(s / 60).arg(s % 60, 2, 10, QLatin1Char('0'))));
        consoleBtn_->setToolTip(console_->statusText() + QLatin1Char('\n') + TR("Kattintásra a napló nyílik meg."));
        if (consoleBtn_->property("danger").toBool() != bad) {
            consoleBtn_->setProperty("danger", bad);
            consoleBtn_->style()->unpolish(consoleBtn_);
            consoleBtn_->style()->polish(consoleBtn_);
        }
    };
    connect(console_, &ConsoleControl::statusChanged, this, refresh);
    auto *t = new QTimer(this);
    t->setInterval(1000);
    connect(t, &QTimer::timeout, this, [this, refresh] {
        if (console_->enabled() && !console_->client()->connected()) refresh();
    });
    t->start();
    refresh();
}

QVariant MainWindow::consoleState(const QString &s)
{
    auto player = [&](const char *prefix) {
        const QLatin1String p(prefix);
        if (!s.startsWith(p) || s.size() != p.size() + 1) return -1;
        const int i = s.back().toLatin1() - 'a';
        return i >= 0 && i < kPlayers ? i : -1;
    };
    auto itemOf = [this](int i) -> const Row * { return i >= 0 && players_[i]->isLoaded() ? rowById(players_[i]->rowId) : nullptr; };
    if (const int i = player("playing_"); i >= 0) return players_[i]->isPlaying();
    if (const int i = player("ready_"); i >= 0) return players_[i]->isLoaded() && !players_[i]->isPlaying();
    if (const int i = player("title_"); i >= 0) {
        const Row *r = itemOf(i);
        return r ? r->item.title : QString();
    }
    if (s == QLatin1String("mic")) return micOn_;
    if (s == QLatin1String("auto")) return mode_ == Auto;
    if (s == QLatin1String("cart")) return cartPanel_ && cartPanel_->anyPlaying();
    const int on = onAirPlayer();
    if (s == QLatin1String("warn")) {
        const qint64 left = on >= 0 ? onAirLeftMs() : -1;
        return left > 0 && left <= qint64(theme::endWarn().secs) * 1000;
    }
    const Row *r = itemOf(on);
    if (s == QLatin1String("title")) return r ? r->item.title : QString();
    if (s == QLatin1String("artist")) return r ? r->item.artist : QString();
    if (s == QLatin1String("remain")) {
        if (on < 0) return QString();
        const qint64 left = std::max<qint64>(0, players_[on]->playEnd() - players_[on]->position()) / eter::kRate;
        return QStringLiteral("%1:%2").arg(left / 60).arg(left % 60, 2, 10, QLatin1Char('0'));
    }
    if (s == QLatin1String("next")) {
        for (const Row &x : rows_)
            if ((x.state == Row::Pending || x.state == Row::Cued) && !x.parked) return x.item.title;
        return QString();
    }
    return {};
}
