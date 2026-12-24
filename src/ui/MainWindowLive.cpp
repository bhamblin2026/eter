// A főablak: élő parancsok a távoli szerkesztőből. Csak „Élő vezérlés” joggal, és amíg a stúdióban a „Távoli élő” be van
// kapcsolva; a végrehajtás ugyanaz, mint a böngészős távvezérlőnél (remoteExecute).
#include "MainWindow.h"
#include "PlayerWidget.h"
#include "db/Database.h"
#include "i18n.h"
#include "net/Remote.h"
#include "net/RemoteControl.h"

#include <QDateTime>
#include <QJsonArray>
#include <QJsonObject>
#include <QTimer>

void MainWindow::setRemoteLiveForTest(bool on) { if (remoteCtl_) remoteCtl_->setLive(on); }

bool MainWindow::remoteLiveOp(const QJsonObject &m, remote::Connection *c)
{
    const QString op = m.value("op").toString();
    if (op != QLatin1String("live") && op != QLatin1String("carts")) return false;
    auto ack = [&](const QString &err, QJsonObject extra = {}) {
        extra.insert("t", "ack");
        extra.insert("id", m.value("id").toInt());
        extra.insert("ok", err.isEmpty());
        extra.insert("error", err);
        c->send(extra);
        return true;
    };
    if (!c->perms.contains(QStringLiteral("live"))) return ack(TR("Ehhez nincs jogod (%1).").arg(remote::permName(QStringLiteral("live"))));
    if (op == QLatin1String("carts")) return ack({}, QJsonObject{{"walls", remoteControlState().value("carts").toArray()}});
    if (!remoteCtl_ || !remoteCtl_->live()) return ack(TR("A stúdióban a Távoli élő ki van kapcsolva."));

    // Akadozó hálózaton megkésett parancs ne hajtódjon végre: a szerkesztő a playout órája szerinti időt küldi.
    const QDateTime at = eter::fromIso(m.value("at").toString());
    if (!at.isValid() || std::llabs(at.msecsTo(eter::now())) > 5000) return ack(TR("A parancs túl későn ért ide, ezért nem hajtódott végre."));
    const QString cmd = m.value("cmd").toString();
    static const QStringList known{QStringLiteral("next"), QStringLiteral("play"), QStringLiteral("fade"), QStringLiteral("cue"), QStringLiteral("mode"),
                                   QStringLiteral("fixauto"), QStringLiteral("cart"), QStringLiteral("stop")};
    if (!known.contains(cmd)) return ack(TR("ismeretlen parancs"));
    const QJsonObject args = m.value("args").toObject();
    // Arra az elemre vonatkozik, amelyet a szerkesztő látott: ha közben továbblépett az adás, nem.
    if (m.contains("row")) {
        const int row = m.value("row").toInt();
        const QString letter = args.value("player").toString();
        const int p = cmd == QLatin1String("next") ? onAirPlayer() : letter.size() == 1 ? letter.at(0).unicode() - 'A' : -1;
        const int here = p >= 0 && p < kPlayers && players_[p]->isLoaded() ? players_[p]->rowId : 0;
        if (here != row) return ack(TR("Közben már más elem van a lejátszóban, ezért a parancs nem hajtódott végre."));
    }
    if (cmd == QLatin1String("mode")) {
        static const QStringList kinds{QStringLiteral("manual"), QStringLiteral("assist"), QStringLiteral("auto")};
        const int kind = int(kinds.indexOf(args.value("kind").toString()));
        if (kind < 0) return ack(TR("ismeretlen parancs"));
        QString why;
        if (kind != modeKind() && !args.value("confirm").toBool() && modeGuardAsks(&why)) return ack({}, QJsonObject{{"confirm", why}});
    }
    remotectl::Device dev;
    dev.name = c->user.isEmpty() ? c->peer() : c->user;
    const remotectl::Result r = remoteExecute(dev, cmd, args);
    if (!r.ok) return ack(r.msg);
    noteRemote(c, remote::permName(QStringLiteral("live")), r.msg);
    remoteStateTimer_->start();
    return ack({}, QJsonObject{{"msg", r.msg}});
}
