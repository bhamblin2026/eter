// A távoli szerkesztő Reklám és Kérések lapja. A Reklám lap a stúdióé, a playout adatainak másolatán: a kampányok, a
// blokkhelyek és a blokkbeállítások a másolattal mennek át (net/RemoteSync), a lement és az ütemezett reklámok a playoutról
// jönnek. A Kérések listáját a playout küldi, a döntés ott hajtódik végre.
#include "core/StationTime.h"
#include "RemoteEditor.h"
#include "AdsPage.h"
#include "RequestsPanel.h"
#include "SchedulerPage.h"
#include "i18n.h"

#include <QApplication>
#include <QButtonGroup>
#include <QJsonArray>
#include <QJsonDocument>
#include <QPushButton>
#include <QScrollArea>
#include <QStackedWidget>
#include <QTimer>
#include <QVBoxLayout>

// Az időpont a szerkesztő óráján → szöveg a playoutnak (a két gép időzónája eltérhet; a falióra szerinti idő számít).
static QString wall(qint64 secs)
{
    return secs <= 0 || secs == std::numeric_limits<qint64>::max() ? QString() : eter::iso(eter::local(secs));
}

void RemoteEditorWindow::buildAdsAndRequests()
{
    adsHost_ = new QWidget;
    (new QVBoxLayout(adsHost_))->setContentsMargins(0, 0, 0, 0);
    stack_->addWidget(adsHost_);
    requests_ = new RequestsPanel;
    stack_->addWidget(requests_);
    auto ids = [](const QVector<int> &v) {
        QJsonArray a;
        for (int id : v) a.push_back(id);
        return a;
    };
    connect(requests_, &RequestsPanel::approved, this, [this, ids](const QVector<int> &v) { if (!v.isEmpty()) send(QStringLiteral("reqApprove"), QJsonObject{{"ids", ids(v)}}); });
    connect(requests_, &RequestsPanel::rejected, this, [this, ids](const QVector<int> &v) { if (!v.isEmpty()) send(QStringLiteral("reqReject"), QJsonObject{{"ids", ids(v)}}); });
    connect(requests_, &RequestsPanel::alertCleared, this, [this] { send(QStringLiteral("reqAlertClear"), {}); });
    // A „most lehet kérni” és a teljesülés magától is változik.
    auto *t = new QTimer(this);
    connect(t, &QTimer::timeout, this, [this] {
        if (!online_) return;
        if (client_->can(QStringLiteral("requests"))) send(QStringLiteral("requests"), {});
        if (adsPage_ && stack_->currentWidget() == adsHost_) refreshAdData();
    });
    t->start(30000);
}

void RemoteEditorWindow::requestsMessage(const QJsonObject &m)
{
    QVector<RequestsPanel::Request> list;
    int waiting = 0;
    for (const QJsonValue &v : m.value("rows").toArray()) {
        const QJsonArray a = v.toArray();
        list.push_back({a[0].toInt(), a[1].toString(), a[2].toString(), a[3].toString(), a[4].toString()});
        waiting += RequestsPanel::waits(list.last().status);
    }
    requests_->setData(list, {m.value("enabled").toBool(), m.value("approve").toBool(), m.value("open").toBool(), m.value("alert").toBool()});
    tabs_->button(Requests)->setText(m.value("alert").toBool() ? TR("Kérések – RIASZTÁS (%1)").arg(waiting) : waiting ? TR("Kérések (%1)").arg(waiting) : TR("Kérések"));
    if (waiting > waitingRequests_) say(TR("Számkérés jóváhagyásra vár (%1).").arg(waiting));
    waitingRequests_ = waiting;
}

// Egy lekérdezés a playoutról: azonnal a legutóbb kapott válasz, és ha az már régi, közben megy az új kérés.
QJsonArray RemoteEditorWindow::adData(const QString &op, const QJsonObject &args)
{
    const QString key = op + QString::fromUtf8(QJsonDocument(args).toJson(QJsonDocument::Compact));
    AdAnswer &a = adAnswers_[key];
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    if (online_ && now - a.at > 20000) {
        a.at = now;
        if (adAnswers_.size() > 200) adAnswers_.clear(), adAnswers_[key].at = now;
        send(op, args, [this, key](const QJsonObject &r) {
            if (!r.value("ok").toBool()) return;
            AdAnswer &a = adAnswers_[key];
            const QJsonArray rows = r.value("rows").toArray();
            if (rows == a.rows) return;
            a.rows = rows;
            // Több válasz egy frissítésben.
            if (!adRefresh_) {
                adRefresh_ = true;
                QTimer::singleShot(50, this, [this] {
                    adRefresh_ = false;
                    if (adsPage_) adsPage_->countsChanged();
                });
            }
        });
    }
    return adAnswers_.value(key).rows;
}

void RemoteEditorWindow::refreshAdData()
{
    for (AdAnswer &a : adAnswers_) a.at = 0;
    adsPage_->countsChanged();
}

void RemoteEditorWindow::setupAds()
{
    adAnswers_.clear();
    if (client_->can(QStringLiteral("requests"))) send(QStringLiteral("requests"), {});
    if (!client_->can(QStringLiteral("ads"))) return;
    if (adsPage_) {
        adsPage_->changedElsewhere();
        return;
    }
    db_->adSource.counts = [this](qint64 from, qint64 to) {
        QHash<int, int> out;
        for (const QJsonValue &v : adData(QStringLiteral("adCounts"), QJsonObject{{"from", wall(from)}, {"to", wall(to)}})) out.insert(v[0].toInt(), v[1].toInt());
        return out;
    };
    db_->adSource.blocks = [this](const QDate &day) {
        QVector<Database::AdBlockInfo> out;
        for (const QJsonValue &v : adData(QStringLiteral("adBlocks"), QJsonObject{{"from", day.toString(Qt::ISODate)}}))
            out.push_back({v[0].toInt(), v[1].toString(), v[2].toInt(), v[3].toInteger(), v[4].toInt(), v[5].toInteger(v[3].toInteger())});
        return out;
    };
    // A riport ablaka megvárja a választ; addig nem kezelhető.
    auto report = [this](const char *op, const QDate &from, const QDate &to) {
        QPointer<QWidget> dlg = QApplication::activeModalWidget();
        if (dlg) dlg->setEnabled(false);
        QJsonObject r;
        ask(QLatin1String(op), QJsonObject{{"from", from.toString(Qt::ISODate)}, {"to", to.toString(Qt::ISODate)}}, &r, 60000);
        if (dlg) dlg->setEnabled(true);
        return r.value("rows").toArray();
    };
    db_->adSource.plays = [report](qint64 from, qint64 to) {
        QVector<Database::AdPlay> out;
        for (const QJsonValue &v : report("adPlays", eter::local(from).date(), eter::local(to - 1).date()))
            out.push_back({eter::fromIso(v[0].toString()).toSecsSinceEpoch(), v[1].toInt(), v[2].toString(), v[3].toString(), v[4].toString(), v[5].toInteger()});
        return out;
    };
    db_->adSource.scheduled = [report](const QDate &from, const QDate &to) {
        QVector<Database::AdScheduled> out;
        for (const QJsonValue &v : report("adScheduled", from, to))
            out.push_back({QDate::fromString(v[0].toString(), Qt::ISODate), v[1].toInt(), v[2].toInt(), v[3].toString(), v[4].toString(), v[5].toString(), v[6].toString(), v[7].toString()});
        return out;
    };
    adsPage_ = new AdsPage(db_);
    adsPage_->setAudioCheck([this](int id) { return !mirror_->missing().contains(id); });
    auto *s = new QScrollArea;
    s->setFrameShape(QFrame::NoFrame);
    s->setWidgetResizable(true);
    s->setWidget(adsPage_);
    adsHost_->layout()->addWidget(s);
    adsPage_->reload();
    connect(adsPage_, &AdsPage::message, this, [this](const QString &t) { say(t); });
    connect(adsPage_, &AdsPage::regenerateRequested, this, [this] {
        if (!schedPage_) {
            say(TR("A generáláshoz a „Napló” jog kell."), 8000);
            return;
        }
        schedPage_->generateDialog();
    });
    connect(db_, &Database::adsChanged, adsPage_, &AdsPage::changedElsewhere);
    connect(mirror_, &remsync::Mirror::settingsChanged, adsPage_, &AdsPage::changedElsewhere);
    connect(mirror_, &remsync::Mirror::rowRenumbered, adsPage_, &AdsPage::rowRenumbered);
    connect(mirror_, &remsync::Mirror::itemRenumbered, adsPage_, &AdsPage::itemRenumbered);
}

// ---- Fejlesztői ellenőrzés (ETER_SYNC128_TEST: mappa; ETER_SYNC128_ROLE: a = a teljes forgatókönyv, b = a „másik”
// szerkesztő, c = jog nélkül)

#include "AdReportDialog.h"
#include <QEventLoop>
#include <QFile>
#include <QTableWidget>

void RemoteEditorWindow::sync128Test(const QString &dir)
{
    const QString role = qEnvironmentVariable("ETER_SYNC128_ROLE", "a");
    auto p = [&](const QString &t) { std::printf("[%s] %s\n", qPrintable(role), qPrintable(t)); std::fflush(stdout); };
    auto wait = [](int ms) { QEventLoop l; QTimer::singleShot(ms, &l, &QEventLoop::quit); l.exec(); };
    auto until = [&](const std::function<bool()> &f, int ms) { for (int t = 0; t < ms && !f(); t += 50) wait(50); return f(); };
    auto touch = [&](const char *n) { QFile f(dir + QLatin1Char('/') + QLatin1String(n)); f.open(QIODevice::WriteOnly); };
    auto seen = [&](const char *n) { return QFile::exists(dir + QLatin1Char('/') + QLatin1String(n)); };
    auto flushed = [&](const char *what) { const bool ok = until([&] { return mirror_->pending() == 0; }, 15000); p(QStringLiteral("%1: átment=%2").arg(QString::fromUtf8(what)).arg(ok)); };
    auto cells = [&](const char *name, QWidget *in) {
        QStringList out;
        if (auto *t = in->findChild<QTableWidget *>(QLatin1String(name)))
            for (int r = 0; r < std::min(6, t->rowCount()); ++r) {
                QStringList l;
                for (int c = 0; c < t->columnCount(); ++c) l << (t->item(r, c) ? t->item(r, c)->text() : QString());
                out << l.join(QStringLiteral(" | "));
            }
        return out.join(QStringLiteral(" // "));
    };
    auto dump = [&](const char *when) {
        p(QStringLiteral("== %1").arg(QString::fromUtf8(when)));
        for (const AdCampaign &c : db_->adCampaigns())
            p(QStringLiteral("  kampány %1 „%2” / %3, %4–%5, be=%6, heti %7, spotok %8").arg(c.id).arg(c.name, c.client, c.startDate.toString(Qt::ISODate), c.endDate.toString(Qt::ISODate)).arg(c.enabled)
                  .arg(c.weekTotal()).arg(c.spots.size()));
        QStringList l;
        for (int d = 0; d < 8; ++d) {
            int n = 0;
            for (const auto &x : db_->adPlaces(d)) n += int(x.size());
            l << QStringLiteral("%1%2").arg(n).arg(d && db_->adPlacesOwn(d) ? QStringLiteral("(saját)") : QString());
        }
        p(QStringLiteral("  blokkhelyek: %1; max. hossz %2, max. spot %3").arg(l.join(QLatin1Char(' ')), db_->setting("ad_block_max_s", "-"), db_->setting("ad_block_max_n", "-")));
    };
    connect(mirror_, &remsync::Mirror::refused, this, [p](const QString &w) { p(QStringLiteral("elutasítva: ") + w); });
    connect(mirror_, &remsync::Mirror::rowRenumbered, this, [p](const QString &t, int a, int b) { p(QStringLiteral("  új azonosító: %1 %2 → %3").arg(t).arg(a).arg(b)); });
    connect(mirror_, &remsync::Mirror::conflict, this, [p](const remsync::Mirror::Conflict &c) {
        QStringList f, o;
        for (const auto &x : c.fields) f << QStringLiteral("%1: itt %2, ott %3").arg(x.column, x.mine.toString(), x.theirs.toString());
        for (const auto &x : c.also) o << x.first;
        p(QStringLiteral("ütközés: %1 „%2” [%3] + %4").arg(c.table, c.title, f.join(QStringLiteral("; ")), o.join(QLatin1Char(','))));
    });
    connect(this, &RemoteEditorWindow::opAnswered, this, [p](int, bool ok, const QString &e) { if (!ok) p(QStringLiteral("hiba: ") + e); });
    if (!until([&] { return mirror_->synced(); }, 60000)) {
        p(QStringLiteral("NINCS MÁSOLAT"));
        return;
    }
    wait(700);
    p(QStringLiteral("jogok: %1; Reklám lap: %2, Kérések lap: %3; vár: %4").arg(client_->perms().join(QLatin1Char(','))).arg(tabs_->button(Ads)->isVisibleTo(this))
          .arg(tabs_->button(Requests)->isVisibleTo(this)).arg(mirror_->pending()));
    QVector<int> songs;
    for (const Item &i : db_->items()) if (songs.size() < 4) songs << i.id;
    if (role == QLatin1String("c")) {
        AdCampaign k;
        k.name = QStringLiteral("Tiltott");
        k.startDate = k.endDate = eter::now().date();
        db_->saveAdCampaign(k);
        db_->setAdPlaces(0, {{10, {15}}});
        db_->setSetting("ad_block_max_s", "33");
        flushed("jog nélkül");
        for (const char *op : {"adCounts", "adPlays", "adBlocks", "requests", "reqApprove", "reqAlertClear"}) send(QLatin1String(op), QJsonObject{{"ids", QJsonArray{1, 2}}});
        wait(800);
        dump("jog nélkül");
        return;
    }
    auto campaign = [&](const QString &n) { for (const AdCampaign &c : db_->adCampaigns()) if (c.name == n) return c; return AdCampaign(); };
    if (role == QLatin1String("b")) {
        touch("b-kesz");
        until([&] { return seen("a-1"); }, 60000);
        wait(1500);
        dump("péter látja");
        p(QStringLiteral("péter kérései: %1").arg(cells("requestsTable", requests_)));
        client_->disconnectFromHost();
        emit client_->lost(QStringLiteral("próba"));
        retry_->stop();
        AdCampaign c = campaign(QStringLiteral("Téli akció"));
        c.name = QStringLiteral("Péter akciója");
        c.client = QStringLiteral("Péter Kft.");
        db_->saveAdCampaign(c);
        AdCampaign n;
        n.name = QStringLiteral("Péter új kampánya");
        n.startDate = eter::now().date();
        n.endDate = n.startDate.addDays(5);
        n.grid = QByteArray(168, '1');
        n.spots = {songs[1], songs[2]};
        db_->saveAdCampaign(n);
        auto pl = db_->adPlaces(0);
        pl[5] = {10, 50};
        db_->setAdPlaces(0, pl);
        db_->setSetting("ad_block_max_n", "9");
        emit db_->adsChanged();
        touch("b-levalt");
        until([&] { return seen("a-2"); }, 30000);
        client_->setKeyCache(target_.salt, target_.key);
        client_->connectTo(target_.host, target_.port, target_.user, target_.password);
        until([&] { return mirror_->synced(); }, 15000);
        until([&] { return conflictCount() > 0; }, 8000);
        wait(800);
        p(QStringLiteral("ütközések a sávban: %1\n  enyém: %2\n  övé: %3").arg(conflictCount()).arg(conflictText(true).replace(QLatin1Char('\n'), QStringLiteral(" / ")), conflictText(false).replace(QLatin1Char('\n'), QStringLiteral(" / "))));
        while (conflictCount()) answerConflict(true);
        flushed("döntés után");
        wait(1500);
        dump("péter végén");
        touch("b-2");
        until([&] { return seen("a-3"); }, 60000);
        wait(3500);
        dump("péter a törlések után");
        return;
    }
    until([&] { return seen("b-kesz"); }, 20000);
    showPage(Ads);
    // ---- új kampány a lapon
    auto *add = adsPage_->findChild<QPushButton *>(QStringLiteral("adsNew"));
    add->click();
    AdCampaign k = db_->adCampaigns().value(0);
    p(QStringLiteral("itt felvett kampány: %1").arg(k.id));
    k.name = QStringLiteral("Téli akció");
    k.client = QStringLiteral("Kovács Kft.");
    k.grid = QByteArray(168, '2');
    k.spots = {songs[0], songs[3]};
    k.endDate = k.startDate.addDays(20);
    db_->saveAdCampaign(k);
    adsPage_->changedElsewhere();
    QHash<int, QVector<int>> pl;
    for (int h = 0; h < 24; ++h) pl[h] = {20, 40};
    db_->setAdPlaces(0, pl);
    pl.remove(3);
    db_->setAdPlaces(1, pl, true);
    db_->setSetting("ad_block_max_s", "400");
    flushed("kampány");
    wait(500);
    dump("anna");
    // ---- generálás az új blokkokkal
    const int cat = db_->item(songs[3]).categoryId;
    const int clock = db_->addClock(QStringLiteral("Séma"), "#5cb0ff");
    ClockSlot s;
    s.clockId = clock;
    s.type = "category";
    s.categoryId = cat;
    s.count = 14;
    db_->addSlot(s);
    for (int d = 0; d < 7; ++d) for (int h = 0; h < 24; ++h) db_->setGrid(1, d, h, clock);
    emit db_->clocksChanged();
    schedPage_->generateNow();
    p(QStringLiteral("generálás: %1").arg(schedPage_->generateInfo()));
    touch("studio");
    until([&] { return seen("studio-kesz"); }, 8000);
    adsPage_->showViewForTest(1);
    wait(700);
    refreshAdData();
    wait(1200);
    p(QStringLiteral("teljesülés: %1").arg(cells("adsReport", adsPage_)));
    p(QStringLiteral("blokkok: %1").arg(cells("adsBlocks", adsPage_)));
    grab().save(dir + QStringLiteral("/reklam-helyek.png"));
    adsPage_->showViewForTest(0);
    wait(500);
    grab().save(dir + QStringLiteral("/reklam.png"));
    {
        AdReportDialog dlg(db_, eter::now().date(), this);
        for (int t = 0; t < 2; ++t) {
            dlg.setForTest(t, 0, true, eter::now().date(), eter::now().date().addDays(1));
            wait(300);
            p(QStringLiteral("riport %1: %2 (%3 sor)").arg(t).arg(dlg.summaryForTest().replace(QLatin1Char('\n'), QStringLiteral(" / "))).arg(dlg.detailRowsForTest()));
        }
    }
    // ---- kérések
    p(QStringLiteral("kérések: %1 — fül: %2").arg(cells("requestsTable", requests_), tabs_->button(Requests)->text()));
    showPage(Requests);
    wait(300);
    grab().save(dir + QStringLiteral("/keresek.png"));
    emit requests_->approved({1});
    emit requests_->rejected({2});
    wait(900);
    p(QStringLiteral("döntés után: %1 — fül: %2").arg(cells("requestsTable", requests_), tabs_->button(Requests)->text()));
    emit requests_->rejected({2});
    wait(400);
    touch("a-1");
    until([&] { return seen("b-levalt"); }, 30000);
    AdCampaign c = campaign(QStringLiteral("Téli akció"));
    c.name = QStringLiteral("Anna akciója");
    c.endDate = c.endDate.addDays(1);
    db_->saveAdCampaign(c);
    auto q = db_->adPlaces(0);
    q[6] = {30};
    db_->setAdPlaces(0, q);
    emit db_->adsChanged();
    flushed("Anna módosítása");
    touch("a-2");
    until([&] { return seen("b-2"); }, 60000);
    wait(1500);
    dump("anna Péter döntése után");
    db_->deleteAdCampaign(campaign(QStringLiteral("Péter új kampánya")).id);
    emit db_->adsChanged();
    flushed("törlés");
    wait(2800);
    dump("anna végén");
    touch("a-3");
    wait(500);
}
