// A főablak: a távoli szerkesztők Reklám és Kérések lapja, és a módosítások naplója. A kampányok és a blokkhelyek a táblák
// másolatával mennek át (net/RemoteSync); innen a teljesülés és a riportok adatai, valamint a számkérések mennek.
#include "MainWindow.h"
#include "RemoteLogDialog.h"
#include "core/ErrorLog.h"
#include "core/RemoteLog.h"
#include "db/Database.h"
#include "i18n.h"
#include "net/Remote.h"

#include <QDateTime>
#include <QJsonArray>
#include <QJsonObject>
#include <QTimer>

// Ki, mikor, mit: az állapotsorba, a hibanaplóba és a módosítások naplójába.
void MainWindow::noteRemote(remote::Connection *c, const QString &area, const QString &what)
{
    if (what.isEmpty()) return;
    const QString who = !c ? QString() : c->user.isEmpty() ? TR("alap jelszó") : c->user;
    say(who.isEmpty() ? TR("Távoli szerkesztés – %1").arg(what) : TR("Távoli szerkesztés (%1) – %2").arg(who, what), 6000);
    elog::info(QStringLiteral("Távoli kapcsolat"), QStringLiteral("%1 (%2) – %3: %4").arg(who, c ? c->peer() : QString(), area, what));
    rmtlog::add(who, c ? c->peer() : QString(), area, what);
}

void MainWindow::openRemoteLog() { RemoteLogDialog(this).exec(); }

void MainWindow::remoteRequestsSoon()
{
    if (!remote_ || !remote_->count(remote::Server::Requesters)) return;
    if (!remoteRequestsTimer_) {
        remoteRequestsTimer_ = new QTimer(this);
        remoteRequestsTimer_->setSingleShot(true);
        remoteRequestsTimer_->setInterval(200);
        connect(remoteRequestsTimer_, &QTimer::timeout, this, [this] { if (remote_) remote_->broadcast(remoteRequests(), remote::Server::Requesters); });
    }
    if (!remoteRequestsTimer_->isActive()) remoteRequestsTimer_->start();
}

QJsonObject MainWindow::remoteRequests() const
{
    RequestsPanel::State s;
    QJsonArray rows;
    for (const RequestsPanel::Request &r : requestList(&s)) rows.push_back(QJsonArray{r.id, r.time, r.artist, r.title, r.status});
    return QJsonObject{{"t", "requests"}, {"rows", rows}, {"enabled", s.enabled}, {"approve", s.approve}, {"open", s.open}, {"alert", s.alert}};
}

bool MainWindow::remoteAdsOp(const QJsonObject &m, remote::Connection *c)
{
    const QString op = m.value("op").toString();
    const bool ads = op == QLatin1String("adCounts") || op == QLatin1String("adBlocks") || op == QLatin1String("adPlays") || op == QLatin1String("adScheduled");
    const bool requests = op == QLatin1String("requests") || op == QLatin1String("reqApprove") || op == QLatin1String("reqReject") || op == QLatin1String("reqAlertClear");
    if (!ads && !requests) return false;
    auto ack = [&](const QString &err, QJsonObject extra = {}) {
        extra.insert("t", "ack");
        extra.insert("id", m.value("id").toInt());
        extra.insert("ok", err.isEmpty());
        extra.insert("error", err);
        c->send(extra);
        return true;
    };
    const QString right = ads ? QStringLiteral("ads") : QStringLiteral("requests");
    if (!c->perms.contains(right)) return ack(TR("Ehhez nincs jogod (%1).").arg(remote::permName(right)));

    if (requests) {
        if (op == QLatin1String("requests")) {
            c->send(remoteRequests());
            return ack({});
        }
        if (op == QLatin1String("reqAlertClear")) {
            if (requestAlert_) noteRemote(c, remote::permName(right), TR("riasztás törölve"));
            clearRequestAlert();
        } else {
            const bool yes = op == QLatin1String("reqApprove");
            QStringList titles;
            const QVector<WebRequest> waiting = db_->webRequests({QStringLiteral("pending"), QStringLiteral("hold")});
            const QJsonArray ids = m.value("ids").toArray();
            for (const WebRequest &r : waiting) {
                if (!ids.contains(QJsonValue(r.id))) continue;
                titles << (r.artist.isEmpty() ? r.title : QStringLiteral("%1 – %2").arg(r.artist, r.title));
                if (yes) approveRequest(r.id);
                else rejectRequest(r.id);
            }
            if (titles.isEmpty()) return ack(TR("Ezt a kérést közben már elintézték."));
            noteRemote(c, remote::permName(right), (yes ? TR("jóváhagyva: %1") : TR("elutasítva: %1")).arg(titles.mid(0, 20).join(QStringLiteral(", "))));
        }
        remoteRequestsSoon();
        return ack({});
    }

    // Az időpontok a playout órája szerint, szövegként: a szerkesztő gépének időzónája nem számít. Üres: nincs határ.
    auto secs = [](const QString &s, qint64 none) {
        const QDateTime t = eter::fromIso(s);
        return t.isValid() ? t.toSecsSinceEpoch() : none;
    };
    const QDate from = QDate::fromString(m.value("from").toString(), Qt::ISODate), to = QDate::fromString(m.value("to").toString(), Qt::ISODate);
    if (op == QLatin1String("adCounts")) {
        QJsonArray rows;
        const QHash<int, int> n = db_->adPlayedCounts(secs(m.value("from").toString(), 0), secs(m.value("to").toString(), std::numeric_limits<qint64>::max()));
        for (auto it = n.constBegin(); it != n.constEnd(); ++it) rows.push_back(QJsonArray{it.key(), *it});
        return ack({}, QJsonObject{{"rows", rows}});
    }
    if (!from.isValid() || (op != QLatin1String("adBlocks") && !to.isValid())) return ack(TR("Érvénytelen nap."));
    QJsonArray rows;
    if (op == QLatin1String("adBlocks")) {
        for (const Database::AdBlockInfo &b : db_->adBlocksOn(from)) rows.push_back(QJsonArray{b.hour, b.name, b.spots, b.ms, b.group, b.lengthMs});
    } else if (op == QLatin1String("adPlays")) {
        for (const Database::AdPlay &p : db_->adPlays(eter::dayStart(from).toSecsSinceEpoch(), eter::dayStart(to.addDays(1)).toSecsSinceEpoch()))
            rows.push_back(QJsonArray{eter::iso(eter::local(p.at)), p.campaignId, p.campaign, p.client, p.title, p.durationMs});
    } else {
        for (const Database::AdScheduled &s : db_->adScheduled(from, to))
            rows.push_back(QJsonArray{s.date.toString(Qt::ISODate), s.hour, s.campaignId, s.block, s.campaign, s.client, s.title, s.status});
    }
    return ack({}, QJsonObject{{"rows", rows}});
}
