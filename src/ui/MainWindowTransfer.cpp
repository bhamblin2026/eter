// A főablak: elemek törlése és a lejártak szabálya, mentés csomagba, csomag beolvasása, küldés másik Éternek, valamint a
// monitor- és a fejhallgató-kimenet.
#include "ui/Access.h"
#include "core/StationTime.h"
#include "MainWindow.h"
#include "ItemTransferDialogs.h"
#include "Library.h"
#include "ProductionPage.h"
#include "SpotEditor.h"
#include "core/ErrorLog.h"
#include "i18n.h"

#include <QDir>
#include <QEventLoop>
#include <QFileDialog>
#include <QFileInfo>
#include <QMessageBox>
#include <QSettings>
#include <QStackedWidget>
#include <QTimer>
#include <algorithm>
#include <cmath>

using eter::Engine;

// ---- Monitor és fejhallgató

MainWindow::MonitorConfig MainWindow::monitorConfig()
{
    QSettings s;
    MonitorConfig c;
    c.on = s.value(QStringLiteral("audio/monitor/on"), false).toBool();
    c.device = s.value(QStringLiteral("audio/monitor/device")).toString();
    c.mode = std::clamp(s.value(QStringLiteral("audio/monitor/mode"), 0).toInt(), 0, 2);
    c.input = s.value(QStringLiteral("audio/monitor/input")).toString();
    c.db = std::clamp(s.value(QStringLiteral("audio/monitor/db"), 0.0).toDouble(), -60.0, 6.0);
    c.muteOnMic = s.value(QStringLiteral("audio/monitor/muteOnMic"), true).toBool();
    c.phones = s.value(QStringLiteral("audio/phones/program"), false).toBool();
    c.phonesDb = std::clamp(s.value(QStringLiteral("audio/phones/db"), 0.0).toDouble(), -60.0, 6.0);
    return c;
}

void MainWindow::setMonitorConfig(const MonitorConfig &c)
{
    QSettings s;
    s.setValue(QStringLiteral("audio/monitor/on"), c.on);
    s.setValue(QStringLiteral("audio/monitor/device"), c.device);
    s.setValue(QStringLiteral("audio/monitor/mode"), c.mode);
    s.setValue(QStringLiteral("audio/monitor/input"), c.input);
    s.setValue(QStringLiteral("audio/monitor/db"), c.db);
    s.setValue(QStringLiteral("audio/monitor/muteOnMic"), c.muteOnMic);
    s.setValue(QStringLiteral("audio/phones/program"), c.phones);
    s.setValue(QStringLiteral("audio/phones/db"), c.phonesDb);
}

bool MainWindow::programOn(const QString &device) const
{
    for (int ch : {int(Engine::Player1), int(Engine::Player2), int(Engine::Player3), int(kCartRoute)})
        if (outputDeviceOf(ch) == device) return true;
    return false;
}

// Az eszközök megnyitása a beállítás szerint; a hiba szövege (üres: rendben). Az adás kimeneteit nem érinti.
QString MainWindow::applyMonitor()
{
    const MonitorConfig c = monitorConfig();
    std::string err;
    const bool ok = engine_.setMonitorOutput(c.on, c.device.toStdString(), Engine::AuxMode(c.mode), c.input.toStdString(), &err);
    applyMonitorLevel();
    monitorError_ = ok ? QString() : QString::fromStdString(err);
    return monitorError_;
}

void MainWindow::applyMonitorLevel()
{
    const MonitorConfig c = monitorConfig();
    auto linear = [](double db) { return db <= -60 ? 0.f : float(std::pow(10.0, db / 20.0)); };
    engine_.setMonitorLevel(linear(c.db), c.muteOnMic && micLocal_);
    engine_.setPhonesProgram(c.phones && !programOn(routes_[Engine::Pfl]), linear(c.phonesDb));
}

// ---- Törlés

void MainWindow::deleteItems(const QVector<int> &ids)
{
    if (!Access::allow(Access::LibDelete, TR("Törlés a hangtárból"))) return;
    EraseDialog d(db_, ids, this);
    if (d.exec() != QDialog::Accepted || d.allowed().isEmpty()) return;
    if (spotEditor_ && d.allowed().contains(spotEditor_->itemId()) && !spotEditor_->close()) return;
    stopOtherPreviews(nullptr);                            // a törölt elem előhallgatása (Windowson a fájl foglalt lenne)
    const libtrash::Result r = libtrash::run(db_, d.allowed(), d.trash());
    QString msg = TR("%1 elem törölve a hangtárból.").arg(r.removed);
    if (r.trashed) msg += QLatin1Char(' ') + TR("%1 fájl a Kukában.").arg(r.trashed);
    if (r.kept) msg += TR(" %1 elem a playlistben szerepel, ezért megmaradt.").arg(r.kept);
    if (!r.fileProblems.isEmpty()) msg += QLatin1Char(' ') + TR("Nem került a Kukába (megmaradt): %1").arg(r.fileProblems.join(QStringLiteral(", ")));
    if (r.fileProblems.isEmpty()) say(msg, 8000);
    else sayWarning(QStringLiteral("Hangtár"), msg, 15000);
}

// Naponta egyszer, azon a gépen, amelyik az adatbázist írja és adhat.
void MainWindow::eraseExpired(bool force)
{
    const EraseRule rule = EraseRule::load(db_);
    if (!rule.on || playoutHeld_ || (db_->isServer() && !dbWriter_)) return;
    const QString today = eter::now().date().toString(Qt::ISODate);
    if (!force && db_->setting(QStringLiteral("erase_expired_last")) == today) return;
    db_->setSetting(QStringLiteral("erase_expired_last"), today);
    QVector<int> ids = libtrash::expired(db_, rule.days);
    if (spotEditor_) ids.removeAll(spotEditor_->itemId());
    if (ids.isEmpty()) return;
    const libtrash::Result r = libtrash::run(db_, ids, rule.trash);
    if (!r.removed) return;
    const QString msg = TR("%1 lejárt elem törölve a hangtárból (%2 napja vagy régebben jártak le).").arg(r.removed).arg(rule.days);
    if (r.fileProblems.isEmpty()) say(msg, 10000);
    else sayWarning(QStringLiteral("Hangtár"), msg + QLatin1Char(' ') + TR("Nem került a Kukába (megmaradt): %1").arg(r.fileProblems.join(QStringLiteral(", "))), 15000);
}

// ---- Csomag és küldés

void MainWindow::setupTransfer()
{
    // A Vezérlőterem és a Playlist szerkesztő hangtára egyformán.
    QList<LibraryPanel *> panels = findChildren<LibraryPanel *>();
    if (!panels.contains(library_)) panels << library_;
    for (LibraryPanel *lp : std::as_const(panels)) {
        connect(lp, &LibraryPanel::deleteRequested, this, &MainWindow::deleteItems);
        connect(lp, &LibraryPanel::packageRequested, this, &MainWindow::savePackage);
        connect(lp, &LibraryPanel::sendRequested, this, &MainWindow::sendItems);
        connect(lp, &LibraryPanel::cartRequested, this, &MainWindow::openCart);
        connect(lp, &LibraryPanel::spotEditorRequested, this, [this](int id) { openSpotEditor(id); });
    }
    connect(prodPage_, &ProductionPage::packageRequested, this, &MainWindow::savePackage);
    connect(prodPage_, &ProductionPage::sendRequested, this, &MainWindow::sendItems);
    connect(prodPage_, &ProductionPage::readPackageRequested, this, [this] {
        const QString f = QFileDialog::getOpenFileName(this, TR("Éter-csomag beolvasása"), QSettings().value(QStringLiteral("transfer/folder")).toString(),
                                                       TR("Éter-csomag (*.eter.zip *.zip)"));
        if (!f.isEmpty()) readPackage(f);
    });
    auto *t = new QTimer(this);
    connect(t, &QTimer::timeout, this, [this] { eraseExpired(); });
    t->start(10 * 60000);
    QTimer::singleShot(5 * 60000, this, [this] { eraseExpired(); });          // induláskor nem azonnal
}

void MainWindow::savePackage(const QVector<int> &ids)
{
    if (ids.isEmpty()) return;
    auto *d = new PackageSaveDialog(db_, ids, this);
    connect(d, &PackageSaveDialog::message, this, [this](const QString &m) { say(m, 10000); });
    d->show();
}

void MainWindow::readPackage(const QString &file)
{
    auto *d = new PackageReadDialog(db_, file, this);
    if (!d->valid()) {
        QMessageBox::warning(this, TR("Éter-csomag beolvasása"), d->error());
        d->deleteLater();
        return;
    }
    connect(d, &PackageReadDialog::message, this, [this](const QString &m) { say(m, 10000); });
    connect(d, &PackageReadDialog::imported, this, [this](const QVector<int> &ids) {
        if (!ids.isEmpty() && prodPage_) prodPage_->selectItem(ids.first());
    });
    d->show();
}

void MainWindow::sendItems(const QVector<int> &ids)
{
    if (ids.isEmpty()) return;
    auto *d = new SendDialog(db_, ids, this);
    connect(d, &SendDialog::message, this, [this](const QString &m) { say(m, 10000); });
    d->show();
}

// ---- Fejlesztői ellenőrzés (ETER_XFER125_TEST: mappa; ETER_XFER125_PORT: a fogadó gép portja)

void MainWindow::xfer125Test(const QString &dir, const QStringList &files)
{
    auto p = [](const QString &t) { std::printf("%s\n", qPrintable(t)); std::fflush(stdout); };
    auto wait = [](int ms) { QEventLoop l; QTimer::singleShot(ms, &l, &QEventLoop::quit); l.exec(); };
    resize(1500, 900);
    QString err;
    const int today = Item::dayKey(eter::today());
    auto day = [](int d) { return Item::dayKey(eter::today().addDays(d)); };
    // Négy elem: szám és adatok, playlistben lévő, kampányban lévő, rég lejárt.
    QVector<int> ids;
    for (int i = 0; i < files.size(); ++i) {
        const QString copy = dir + QStringLiteral("/forras/elem%1.").arg(i + 1) + QFileInfo(files[i]).suffix();
        QDir().mkpath(QFileInfo(copy).path());
        QFile::remove(copy);
        QFile::copy(files[i], copy);
        ids << spots::newSpot(db_, copy, QStringLiteral("Próbaelem %1").arg(i + 1), &err);
    }
    Item a = db_->item(ids[0]);
    a.cartNo = 2001;
    a.version = 1;
    a.client = QStringLiteral("Kovács Kft.");
    a.talent = QStringLiteral("Nagy Eszter");
    a.outCue = QStringLiteral("…űrhajó!");
    a.validDays = 31;
    db_->setItemSpot(a);
    db_->setItemValidity(a.id, day(-2), day(30), 360, 1320);
    db_->setItemMarkers(a.id, 150, 700, 0);
    db_->setItemGain(a.id, -3.5, true);
    db_->setItemNotes(a.id, QStringLiteral("Megjegyzés, árvíztűrő"), 0, 0);
    AdCampaign c;
    c.name = QStringLiteral("Futó kampány");
    c.startDate = eter::today();
    c.endDate = eter::today().addDays(5);
    c.spots = {ids[2]};
    db_->saveAdCampaign(c);
    db_->setItemValidity(ids[3], 0, day(-40));
    db_->notifyItemsChanged();
    appendItems({ids[1]});
    p(QStringLiteral("hangtár panelek: %1").arg(findChildren<LibraryPanel *>().size()));
    wait(300);
    // csomag
    auto *save = new PackageSaveDialog(db_, ids, this);
    save->startForTest(dir, QStringLiteral("proba"));
    save->show();
    wait(900);
    save->grab().save(dir + "/mentes.png");
    save->close();
    const QString pack = dir + QStringLiteral("/proba.eter.zip");
    p(QStringLiteral("csomag: %1 bájt, hiba: %2").arg(QFileInfo(pack).size()).arg(itempack::Worker::readIndex(pack, &err).isEmpty() ? err : QStringLiteral("nincs")));
    auto describe = [&](const QString &what) {
        QStringList l;
        for (const Item &it : db_->items())
            if (it.title.startsWith(QStringLiteral("Próbaelem"))) l << QStringLiteral("%1|%2|%3|%4|be=%5 cue=%6 intro=%7 %8dB %9").arg(it.number(), it.title, it.categoryName, it.client).arg(it.enabled).arg(it.cueInMs).arg(it.introMs).arg(it.gainDb).arg(spots::timeText(it.validUntil, it.validUntilMin));
        p(what + QStringLiteral(" (%1):\n    ").arg(l.size()) + l.join(QStringLiteral("\n    ")));
    };
    describe(QStringLiteral("kiinduló"));
    for (int how : {2, 1, 0}) {
        auto *r = new PackageReadDialog(db_, pack, this);
        r->show();
        r->startForTest(dir + QStringLiteral("/be%1").arg(how), how);
        wait(1200);
        r->grab().save(dir + QStringLiteral("/beolvasas%1.png").arg(how));
        r->close();
        describe(QStringLiteral("beolvasás, mód %1; fájlok: %2").arg(how).arg(QDir(dir + QStringLiteral("/be%1").arg(how)).entryList(QDir::Files).size()));
    }
    // sérült csomag
    {
        QFile f(pack);
        const QString bad = dir + QStringLiteral("/serult.eter.zip");
        QFile::remove(bad);
        f.copy(bad);
        QFile b(bad);
        b.open(QIODevice::ReadWrite);
        b.seek(5000);
        b.write("XXXXXXXX");
        b.close();
        auto *r = new PackageReadDialog(db_, bad, this);
        const int before = int(db_->items().size());
        r->startForTest(dir + QStringLiteral("/rossz"), 0);
        wait(900);
        p(QStringLiteral("sérült csomagból: %1 új elem (4-ből 3 a jó), fájl: %2").arg(db_->items().size() - before).arg(QDir(dir + QStringLiteral("/rossz")).entryList(QDir::Files).size()));
        r->show();
        r->grab().save(dir + "/serult.png");
        r->close();
        QFile junk(dir + "/szemet.zip");
        junk.open(QIODevice::WriteOnly);
        junk.write(QByteArray(3000, 'x'));
        junk.close();
        PackageReadDialog j(db_, dir + "/szemet.zip", this);
        j.setAttribute(Qt::WA_DeleteOnClose, false);
        p(QStringLiteral("szemét fájl: elfogadva=%1, %2").arg(j.valid()).arg(j.error()));
    }
    // törlés
    {
        EraseDialog d(db_, {ids[0], ids[1], ids[2], ids[3]}, this);
        p(QStringLiteral("törölhető: %1 (2 a jó)\n    %2").arg(d.allowed().size()).arg(d.blockedTextForTest().replace(QLatin1Char('\n'), QStringLiteral("\n    "))));
        d.show();
        wait(200);
        d.grab().save(dir + "/torles.png");
        const QString file = db_->item(ids[0]).path;
        const auto r = libtrash::run(db_, {ids[0], ids[1], ids[2]}, true);
        p(QStringLiteral("törölve %1, kukában %2, maradt %3, hiba: %4, a fájl megvan: %5").arg(r.removed).arg(r.trashed).arg(r.kept).arg(r.fileProblems.join(',')).arg(QFileInfo::exists(file)));
        EraseRule rule;
        rule.on = true;
        rule.days = 30;
        EraseRule::save(db_, rule);
        const QVector<int> exp = libtrash::expired(db_, 30);
        eraseExpired();
        p(QStringLiteral("lejárt szabály: %1 lejárt volt, a régi elem megvan: %2 (0 a jó), a fájlja megvan: %3 (1 a jó)").arg(exp.size()).arg(db_->item(ids[3]).id != 0).arg(QFileInfo::exists(dir + "/forras/elem4." + QFileInfo(files[3]).suffix())));
        rule.on = false;
        EraseRule::save(db_, rule);
    }
    // küldés
    if (const int port = qEnvironmentVariableIntValue("ETER_XFER125_PORT"); port > 0) {
        QVector<int> mine;
        for (const Item &it : db_->items())
            if (it.title.startsWith(QStringLiteral("Próbaelem"))) mine << it.id;
        mine = mine.mid(0, 4);
        ItemSender::Target t;
        t.name = QStringLiteral("Stúdió 2");
        t.host = QStringLiteral("127.0.0.1");
        t.port = quint16(port);
        for (int how : {0, 2, 1, 0}) {
            auto *s = new SendDialog(db_, mine, this);
            s->show();
            s->startForTest(t, QStringLiteral("teszt"), how);
            for (int i = 0; i < 60 && !s->statusForTest().contains(TR("A küldés kész: %1.").section(QLatin1Char('%'), 0, 0)); ++i) wait(100);
            p(QStringLiteral("küldés, mód %1: %2").arg(how).arg(s->statusForTest()));
            s->grab().save(dir + QStringLiteral("/kuldes%1.png").arg(how));
            s->close();
        }
        auto *s = new SendDialog(db_, mine, this);
        s->startForTest(t, QStringLiteral("rossz"), 0);
        wait(2500);
        p(QStringLiteral("rossz jelszó: %1").arg(s->statusForTest()));
        s->close();
    }
    // monitor: a „null” hangrendszer két nevén két külön eszköz
    {
        const QStringList dev = deviceNames();
        p(QStringLiteral("kimenetek: %1").arg(dev.join(QStringLiteral(", "))));
        const QString other = dev.value(0);
        MonitorConfig m;
        m.on = true;
        m.device = other;
        setMonitorConfig(m);
        p(QStringLiteral("monitor hibája: „%1”").arg(applyMonitor()));
        auto &air = engine_.source(Engine::Player1), &pfl = engine_.source(Engine::Pfl);
        air.load(files[0].toStdString());
        air.play();
        auto peaks = [&](const QString &what) {
            wait(500);
            engine_.monitorPeak();
            engine_.phonesPeak();
            wait(500);
            p(QStringLiteral("%1: monitor %2, fejhallgató %3").arg(what).arg(engine_.monitorPeak(), 0, 'f', 3).arg(engine_.phonesPeak(), 0, 'f', 3));
        };
        peaks(QStringLiteral("adás szól, monitor=adás"));
        m.db = -20;
        setMonitorConfig(m);
        applyMonitorLevel();
        peaks(QStringLiteral("  −20 dB"));
        m.db = 0;
        setMonitorConfig(m);
        micLocal_ = true;
        applyMonitorLevel();
        peaks(QStringLiteral("  bekapcsolt mikrofon"));
        micLocal_ = false;
        applyMonitorLevel();
        m.mode = 1;
        setMonitorConfig(m);
        applyMonitor();
        peaks(QStringLiteral("monitor=előhallgatás, nem szól"));
        pfl.load(files[1].toStdString());
        pfl.play();
        peaks(QStringLiteral("  szól az előhallgatás"));
        // fejhallgató: az előhallgatás a másik eszközre kerül
        pfl.unload();
        m.on = false;
        m.phones = true;
        setMonitorConfig(m);
        engine_.setRoute(Engine::Pfl, other.toStdString());
        routes_[Engine::Pfl] = other;
        applyMonitor();
        peaks(QStringLiteral("fejhallgató, nincs előhallgatás"));
        pfl.load(files[1].toStdString());
        pfl.play();
        peaks(QStringLiteral("  szól az előhallgatás"));
        pfl.unload();
        peaks(QStringLiteral("  utána"));
        m.mode = 2;
        m.on = true;
        setMonitorConfig(m);
        p(QStringLiteral("monitor=bemenet, hiba: „%1”").arg(applyMonitor()));
        m = MonitorConfig();
        setMonitorConfig(m);
        applyMonitor();
        air.unload();
    }
    Q_UNUSED(today);
    showPage(9);
    wait(500);
    grab().save(dir + "/produkcio.png");
}
