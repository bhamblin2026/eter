// Külső szerver mód a főablakban: a háttérfigyelő jelzései (elérhetőség, külső változások, az író gép zárja),
// a kiesés és a visszatérés kezelése, a csak olvasó mód sávja és a szerver napi mentése helyi SQLite fájlba.
#include "net/ArtistInfo.h"
#include "MainWindow.h"

#include "db/Database.h"
#include "db/DbMigrate.h"
#include "db/DbMode.h"
#include "db/Dialect.h"
#include "db/ServerMonitor.h"
#include "i18n.h"
#include "net/RemoteSync.h"

#include <QApplication>
#include <QDate>
#include <QDateTime>
#include <QElapsedTimer>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QFrame>
#include <QHBoxLayout>
#include <QLabel>
#include <QMessageBox>
#include <QPointer>
#include <QPushButton>
#include <QSettings>
#include <QSqlDatabase>
#include <QStandardPaths>
#include <QStatusBar>
#include <QThread>
#include <QTimer>
#include <QToolBar>
#include <QVBoxLayout>

#include <atomic>
#include <cstdio>

// Kilépéskor a háttérszálak (mentés, betöltés) leállnak, és a program megvárja őket (ne maradjon félkész fájl).
static std::atomic<bool> g_dbQuit{false};

static void emitTableSignals(Database *db, const QStringList &tables)
{
    auto has = [&](std::initializer_list<const char *> names) {
        for (const char *n : names)
            if (tables.contains(QLatin1String(n))) return true;
        return false;
    };
    if (has({"categories", "item_categories"})) emit db->categoriesChanged();
    if (has({"clocks", "clock_slots", "clock_slot_weights", "clock_injects", "grid_overrides"})) emit db->clocksChanged();
    if (has({"week_grids", "week_grid", "week_grid_periods"})) {
        emit db->weekGridsChanged();
        emit db->clocksChanged();
    }
    if (has({"saved_playlists", "saved_playlist_items"})) emit db->savedPlaylistsChanged();
    if (has({"timed_events"})) emit db->timedEventsChanged();
}

void MainWindow::applyExternalChanges(const QStringList &tables, const QList<int> &itemIds, bool allItems)
{
    if (!db_) return;
    if (remoteSync_) remoteSync_->noteExternal(tables, itemIds, allItems);
    if (!db_->isServer()) {
        // Helyi mód, tükrözés (ServerSync): ahogy eddig.
        emitTableSignals(db_, tables);
        db_->notifyItemsChanged();
        return;
    }
    // Szerver mód: gyűjtés. Egy szkript sokszor egymás után ír; amíg ír, nem frissítünk minden körben, csak ha 2,5 mp-ig
    // csend van (vagy legkésőbb 20 mp után).
    for (const QString &t : tables) extTables_.insert(t);
    if (allItems) extAll_ = true;
    else
        for (int id : itemIds) extIds_.insert(id);
    if (extIds_.size() > 20000) {
        extAll_ = true;
        extIds_.clear();
    }
    if (!extTimer_) {
        extTimer_ = new QTimer(this);
        extTimer_->setSingleShot(true);
        connect(extTimer_, &QTimer::timeout, this, &MainWindow::flushExternalChanges);
    }
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    if (!extTimer_->isActive()) extFirstMs_ = now;
    const int quiet = qEnvironmentVariableIsSet("ETER_EXT_QUIET_MS") ? qEnvironmentVariableIntValue("ETER_EXT_QUIET_MS") : 2500;
    const qint64 left = 20000 - (now - extFirstMs_);
    extTimer_->start(int(qMax<qint64>(0, qMin<qint64>(quiet, left))));
}

void MainWindow::flushExternalChanges()
{
    QElapsedTimer t;
    t.start();
    const QStringList tables(extTables_.begin(), extTables_.end());
    const QSet<int> ids = extIds_;
    bool all = extAll_;
    extTables_.clear();
    extIds_.clear();
    extAll_ = false;
    QString how;
    // A kis táblák (kategóriák, órák, rácsok, …): a jelzések; a felület ezeket magától újraolvassa.
    if (tables.contains(QStringLiteral("categories"))) {
        if (extLoading_) extCatsDuringLoad_ = true;
        const QVector<Item> renamed = db_->refreshCachedCategoryNames();
        if (!renamed.isEmpty()) db_->notifyItemsUpdated(renamed);
    }
    const qint64 t0 = t.elapsed();
    emitTableSignals(db_, tables);
    if (qEnvironmentVariableIsSet("ETER_ITEMS_TRACE")) std::fprintf(stderr, "kis táblák jelzései: %lld ms (kategórianevek: %lld ms)\n", (long long)(t.elapsed() - t0), (long long)t0);
    const bool itemsTouched = tables.contains(QStringLiteral("items")) || tables.contains(QStringLiteral("item_categories"));
    if (itemsTouched && !all) {
        QElapsedTimer ta;
        ta.start();
        const Database::ItemDelta d = db_->applyExternalItems(ids);
        if (qEnvironmentVariableIsSet("ETER_ITEMS_TRACE")) std::fprintf(stderr, "applyExternalItems: %lld ms\n", (long long)ta.elapsed());
        if (d.full) {
            all = true;
        } else {
            if (extLoading_)      // a futó teljes betöltés régebbi pillanatképe felülírná: utána még egyszer
                for (int id : ids) extDuringLoad_.insert(id);
            if (!d.updatedItems.isEmpty()) db_->notifyItemsUpdated(d.updatedItems);
            if (!d.inserted.isEmpty() || !d.removed.isEmpty()) db_->notifyItemsChanged();
            how = QStringLiteral("részleges: %1 módosult, %2 új, %3 törölt").arg(d.updated.size()).arg(d.inserted.size()).arg(d.removed.size());
        }
    }
    if (itemsTouched && all) {
        reloadItemsInBackground();
        how = QStringLiteral("teljes (háttérben)");
    }
    if (qEnvironmentVariableIsSet("ETER_MONITOR_TRACE")) {
        std::printf("külső változás: %s · %s · %lld ms\n", qPrintable(tables.join(QLatin1Char(','))), qPrintable(how), static_cast<long long>(t.elapsed()));
        std::fflush(stdout);
    }
}

// A teljes hangtár beolvasása egy háttérszálon, saját kapcsolaton; a felület addig a régi adatokkal megy.
void MainWindow::reloadItemsInBackground()
{
    if (extLoading_) {
        extReloadAgain_ = true;
        return;
    }
    extLoading_ = true;
    const QHash<int, QString> paths = db_->categoryPathsCopy();
    const qint64 stamp = dialect::itemWriteCount();
    const qint64 logMax = db_->changeLogMax();
    const QString modStamp = db_->serverModStamp();   // trigger nélkül: a betöltés kezdete (a később írt elemek így behúzhatók)
    const sqlsrv::Config cfg = db_->serverConfig();
    sqlsrv::prepareTls(cfg);
    QPointer<MainWindow> self(this);
    QElapsedTimer *clock = new QElapsedTimer;
    clock->start();
    QThread *th = QThread::create([self, paths, stamp, logMax, modStamp, cfg, clock] {
        const QString name = QStringLiteral("eter_itemload_%1").arg(quintptr(QThread::currentThreadId()));
        bool ok = false;
        QVector<Item> items;
        if (!g_dbQuit && sqlsrv::openServer(cfg, name, true, 120).isEmpty()) {
            items = Database::loadAllItems(QSqlDatabase::database(name, false), paths, &ok);
            QSqlDatabase::database(name, false).close();
        }
        QSqlDatabase::removeDatabase(name);
        QMetaObject::invokeMethod(qApp, [self, items, ok, stamp, logMax, modStamp, clock] {
            const qint64 loadMs = clock->elapsed();
            delete clock;
            if (!self) return;
            self->extLoading_ = false;
            const QSet<int> again = self->extDuringLoad_;
            const bool cats = self->extCatsDuringLoad_;
            self->extDuringLoad_.clear();
            self->extCatsDuringLoad_ = false;
            if (ok) {
                QElapsedTimer ui;
                ui.start();
                self->db_->setItemsCache(items, stamp, logMax, modStamp);
                if (cats) self->db_->refreshCachedCategoryNames();
                if (!again.isEmpty()) self->db_->applyExternalItems(again);
                self->db_->notifyItemsChanged();
                if (qEnvironmentVariableIsSet("ETER_MONITOR_TRACE")) {
                    std::printf("hangtár háttérben betöltve: %lld elem, olvasás %lld ms, felület %lld ms\n", static_cast<long long>(items.size()),
                                static_cast<long long>(loadMs), static_cast<long long>(ui.elapsed()));
                    std::fflush(stdout);
                }
            }
            if (self->extReloadAgain_) {
                self->extReloadAgain_ = false;
                self->reloadItemsInBackground();
            }
        });
    });
    connect(th, &QThread::finished, th, &QObject::deleteLater);
    dbThreads_.removeAll(nullptr);
    dbThreads_ << th;
    th->start();
}

static QString serverBackupDir()
{
    const QString env = qEnvironmentVariable("ETER_SRVBACKUP_DIR");
    if (!env.isEmpty()) return env;
    return QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation) + QStringLiteral("/eter/biztonsagi-mentesek");
}

void MainWindow::startServerMode(bool writer)
{
    dbWriter_ = writer;
    dbLostWriter_ = false;
    if (artistInfo_) artistInfo_->setBackgroundAllowed(writer);
    // Felső sáv: kiesés (piros) vagy csak olvasó mód (sárga).
    dbBar_ = new QFrame;
    dbBar_->setObjectName("dbBar");
    auto *h = new QHBoxLayout(dbBar_);
    h->setContentsMargins(14, 6, 10, 6);
    dbBarText_ = new QLabel;
    dbBarText_->setObjectName("dbBarText");
    dbBarText_->setWordWrap(true);
    dbBarBtn_ = new QPushButton;
    dbBarBtn_->setObjectName("dbBarButton");
    h->addWidget(dbBarText_, 1);
    h->addWidget(dbBarBtn_);
    // A fülsor alatt, saját rögzített eszköztáron (a dokkolt panelek fölött, a teljes szélességben).
    auto *tb = new QToolBar(TR("Adatbázis"));
    tb->setObjectName("dbBarToolbar");
    tb->setMovable(false);
    tb->setFloatable(false);
    tb->setContextMenuPolicy(Qt::PreventContextMenu);
    tb->toggleViewAction()->setVisible(false);
    tb->setStyleSheet(QStringLiteral("QToolBar#dbBarToolbar { border: 0; padding: 0; spacing: 0; margin: 0; }"));
    dbBar_->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);
    tb->addWidget(dbBar_);
    addToolBarBreak(Qt::TopToolBarArea);
    addToolBar(Qt::TopToolBarArea, tb);
    dbBarTb_ = tb;
    tb->hide();
    connect(dbBarBtn_, &QPushButton::clicked, this, [this] {
        if (!dbOnline_) {
            if (dbMonitor_) dbMonitor_->pokeNow();
            return;
        }
        if (!dbWriter_) takeOverServer();
    });

    connect(qApp, &QCoreApplication::aboutToQuit, this, [this] {
        g_dbQuit = true;
        for (const QPointer<QThread> &t : std::as_const(dbThreads_))
            if (t) t->wait(5000);
    });
    dbMonitor_ = new ServerMonitor(db_->serverConfig(), db_->changeTracking(), writer, this);
    connect(dbMonitor_, &ServerMonitor::status, this, [this](bool ok, qint64 ms, const QString &err) {
        if (!ok) {
            if (dbOnline_ || !dialect::offline()) {
                dialect::setOffline(true);
                dbOnline_ = false;
                std::fprintf(stderr, "Az adatbázis-szerver nem érhető el: %s\n", qPrintable(err));
                sayWarning(TR("Adatbázis"), TR("Az adatbázis-szerver nem érhető el. Az adás megy tovább."), 8000);
            }
            dbError_ = err;
            updateDbUi();
            return;
        }
        dbMs_ = ms;
        if (!dbOnline_ || dialect::offline()) {
            // Visszatérés: a fő kapcsolat újranyitása, a sorban állt írások, majd minden újratöltése.
            QString e;
            if (!db_->reconnectServer(&e)) {
                dbError_ = e;
                updateDbUi();
                return;
            }
            dialect::setOffline(false);
            dialect::takeConnectionLost();
            int n = 0;
            if (dbWriter_) n = dialect::replayQueue(QSqlDatabase::database(), &e);
            dbOnline_ = true;
            dbError_.clear();
            std::fprintf(stderr, "Az adatbázis-szerver újra elérhető (sorból lefutott: %d)\n", n);
            applyExternalChanges(Database::watchedTables());
            say(TR("Az adatbázis-szerver újra elérhető."));
        } else if (dbWriter_ && dialect::queuedWrites() > 0) {
            QString e;                                    // ami átmeneti ok (például foglalt sor) miatt maradt a sorban
            dialect::replayQueue(QSqlDatabase::database(), &e);
        }
        updateDbUi();
    });
    connect(dbMonitor_, &ServerMonitor::externalChanges, this, &MainWindow::applyExternalChanges);
    connect(dbMonitor_, &ServerMonitor::writerLost, this, [this](const QString &by) {
        dbWriter_ = false;
        dbLostWriter_ = true;
        if (artistInfo_) artistInfo_->setBackgroundAllowed(false);
        dbWriterName_ = by;
        dbWriterAge_ = 0;
        dialect::setReadOnly(true);
        dbMonitor_->setWriter(false);
        holdPlayout();
        std::fprintf(stderr, "Az adatbázist átvette: %s\n", qPrintable(by));
        sayWarning(TR("Adatbázis"), TR("A(z) „%1” gép átvette az adatbázist: ez a gép mostantól csak olvas, és manuális üzemmódba váltott.").arg(by), 15000);
        updateDbUi();
    });
    connect(dbMonitor_, &ServerMonitor::writerSeen, this, [this](const QString &id, const QString &name, qint64 age) {
        dbWriterName_ = name;
        dbWriterAge_ = age;
        if (!dbWriter_ && id.isEmpty()) dbWriterName_.clear();
        updateDbUi();
    });
    // Egy lekérdezés a fő szálon megszakadt kapcsolatot jelzett: azonnal kapcsolat nélküli mód, a figyelő ellenőriz.
    auto *lostPoll = new QTimer(this);
    lostPoll->setInterval(300);
    connect(lostPoll, &QTimer::timeout, this, [this] {
        if (dialect::takeConnectionLost() && dbOnline_) {
            dbOnline_ = false;
            updateDbUi();
            dbMonitor_->pokeNow();
        }
    });
    lostPoll->start();
    if (!writer) {
        holdPlayout();
        const Database::WriterInfo wi = db_->writerInfo();
        dbWriterName_ = wi.name;
        dbWriterAge_ = wi.age;
    }
    // A szerver napi mentése helyi SQLite fájlba (az író gépen; db/serverBackupDays napig megtartva, 0: ki).
    auto *backupTimer = new QTimer(this);
    backupTimer->setInterval(30 * 60 * 1000);
    connect(backupTimer, &QTimer::timeout, this, [this] { serverBackupNow(false); });
    backupTimer->start();
    QTimer::singleShot(qEnvironmentVariableIsSet("ETER_SRVBACKUP_DIR") ? 3000 : 120000, this, [this] { serverBackupNow(false); });
    updateDbUi();
}

void MainWindow::updateDbUi()
{
    if (!dbBar_) return;
    const QString label = dbmode::serverLabel(db_->serverConfig());
    if (sqlStatus_) {
        sqlStatus_->setVisible(true);
        if (!dbOnline_) {
            sqlStatus_->setText(TR("Adatbázis: nem érhető el"));
            sqlStatus_->setStyleSheet(QStringLiteral("color: #ff8f85;"));
        } else if (!dbWriter_) {
            sqlStatus_->setText(TR("Adatbázis: csak olvasás"));
            sqlStatus_->setStyleSheet(QStringLiteral("color: #f5c451;"));
        } else {
            sqlStatus_->setText(TR("Adatbázis: szerver · %1 ms").arg(dbMs_));
            sqlStatus_->setStyleSheet(QString());
        }
        sqlStatus_->setToolTip(TR("Külső szerver: %1 · változáskövetés: %2").arg(label, db_->changeTracking() == QLatin1String("triggers")
                                                                                            ? TR("változásnapló")
                                                                                            : TR("időbélyeg és ellenőrzőösszeg (10 mp)")));
    }
    if (!dbOnline_) {
        dbBar_->setStyleSheet(QStringLiteral("#dbBar { background: #3a1d1f; border-bottom: 1px solid #e5484d; } #dbBarText { color: #ffd0cc; font-weight: 600; }"));
        const int q = dialect::queuedWrites();
        dbBarText_->setText(TR("AZ ADATBÁZIS-SZERVER NEM ÉRHETŐ EL (%1) – az adás a betöltött playlistből megy tovább. Az adásnapló %2 bejegyzése "
                               "várakozik, és a kapcsolat visszatértével felkerül; más változás most nem menthető.").arg(label).arg(q)
                            + (dbError_.isEmpty() ? QString() : QStringLiteral("\n") + dbError_.left(200)));
        dbBarBtn_->setText(TR("Újrapróbálás most"));
        dbBarBtn_->setVisible(true);
        dbBarTb_->show();
    } else if (!dbWriter_) {
        dbBar_->setStyleSheet(QStringLiteral("#dbBar { background: #3a311a; border-bottom: 1px solid #f5c451; } #dbBarText { color: #ffe7a8; font-weight: 600; }"));
        QString who = dbWriterName_.isEmpty() ? TR("egy másik gép") : TR("a(z) „%1” gép").arg(dbWriterName_);
        QString t = dbLostWriter_ ? TR("CSAK OLVASÁS – %1 átvette az adatbázist. Ez a gép manuális üzemmódba váltott: ami szól, végigszól, a következő elem csak kézzel indul (és nem naplózódik); az időzítések itt nem indulnak.").arg(who)
                                  : TR("CSAK OLVASÁS – %1 ír az adatbázisba. Ezen a gépen a változtatások nem mentődnek; a lejátszás csak kézzel indul, az időzítések nem futnak.").arg(who);
        if (dbWriterAge_ > 30) t += QLatin1Char(' ') + TR("(Az író gép %1 mp óta nem jelentkezik.)").arg(dbWriterAge_);
        dbBarText_->setText(t);
        dbBarBtn_->setText(dbLostWriter_ ? TR("Visszaveszem") : TR("Átveszem"));
        dbBarBtn_->setVisible(true);
        dbBarTb_->show();
    } else {
        dbBarTb_->hide();
    }
    // Fejlesztéshez: a sáv képe állapotonként (ETER_DBBAR_SHOT=mappa).
    if (qEnvironmentVariableIsSet("ETER_DBBAR_SHOT")) {
        const QString st = !dbOnline_ ? QStringLiteral("offline") : !dbWriter_ ? QStringLiteral("olvaso") : QStringLiteral("rendben");
        QTimer::singleShot(400, this, [this, st] { grab().save(qEnvironmentVariable("ETER_DBBAR_SHOT") + QStringLiteral("/dbbar-") + st + QStringLiteral(".png")); });
    }
}

// Csak olvasó gép (induláskor így döntött a felhasználó, vagy egy másik gép átvette az írást): ne legyen két gép egyszerre
// adásban. Manuális üzemmódba vált (ami szól, végigszól, a következő elem csak kézzel indul), és az időzítések sem
// indulnak. A mentett üzemmód-beállítás nem változik.
void MainWindow::holdPlayout()
{
    playoutHeld_ = true;
    if (qEnvironmentVariableIsSet("ETER_MONITOR_TRACE")) {
        std::printf("lejátszás visszafogva (üzemmód előtte: %s)\n", mode_ == Auto ? "automata" : "manuális");
        std::fflush(stdout);
    }
    if (mode_ == Auto) {
        const QVariant saved = QSettings().value(QStringLiteral("ui/mode"));
        setModeKind(0);
        QSettings().setValue(QStringLiteral("ui/mode"), saved);
    }
}

void MainWindow::takeOverServer()
{
    if (!qEnvironmentVariableIsSet("ETER_SQL_AUTOCONFIRM")
        && QMessageBox::question(this, TR("Az adatbázis átvétele"),
                                 TR("Ez a gép lesz az író: %1 ezután csak olvas, és manuális üzemmódba vált (ami ott szól, végigszól). Átveszed?")
                                     .arg(dbWriterName_.isEmpty() ? TR("a másik gép") : TR("a(z) „%1” gép").arg(dbWriterName_)),
                                 QMessageBox::Yes | QMessageBox::No, QMessageBox::No) != QMessageBox::Yes)
        return;
    if (!db_->claimWriter()) {
        QMessageBox::warning(this, TR("Az adatbázis átvétele"), TR("Az átvétel nem sikerült (a szerver nem érhető el)."));
        return;
    }
    dialect::setReadOnly(false);
    dbWriter_ = true;
    dbLostWriter_ = false;
    playoutHeld_ = false;
    if (artistInfo_) artistInfo_->setBackgroundAllowed(true);
    dbMonitor_->setWriter(true);
    // Amíg ez a gép csak olvasott, a másik írt: minden újratöltése.
    applyExternalChanges(Database::watchedTables());
    say(TR("Az adatbázist átvetted: ez a gép ír bele."));
    updateDbUi();
}

void MainWindow::serverBackupNow(bool manual)
{
    if (!db_ || !db_->isServer() || dbBackupRunning_) return;
    if (!manual && (!dbWriter_ || !dbOnline_)) return;
    const int keep = QSettings().value(QStringLiteral("db/serverBackupDays"), 7).toInt();
    if (!manual && keep <= 0) return;
    const QString dir = serverBackupDir();
    QDir().mkpath(dir);
    const QString base = QStringLiteral("szerver-%1-").arg(QString::number(qHash(dbmode::serverLabel(db_->serverConfig())), 16));
    const QString target = QDir(dir).filePath(base + eter::today().toString(Qt::ISODate) + QStringLiteral(".sqlite"));
    if (!manual && QFile::exists(target)) return;
    dbBackupRunning_ = true;
    const sqlsrv::Config cfg = db_->serverConfig();
    sqlsrv::prepareTls(cfg);
    QPointer<MainWindow> self(this);
    QThread *t = QThread::create([self, cfg, target, dir, base, keep, manual] {
        QString err;
        const QString part = target + QStringLiteral(".part");
        const bool ok = dbmig::fromServer(cfg, part, [](int, const QString &) { return !g_dbQuit.load(); }, &err);
        if (ok) {
            QFile::remove(target);
            QFile::rename(part, target);
            // A régebbi napi mentések törlése (a legújabb „keep” marad).
            QStringList files = QDir(dir).entryList({base + QStringLiteral("*.sqlite")}, QDir::Files, QDir::Name);
            while (keep > 0 && files.size() > keep) QFile::remove(QDir(dir).filePath(files.takeFirst()));
        } else {
            QFile::remove(part);
        }
        QMetaObject::invokeMethod(qApp, [self, ok, err, target, manual] {
            if (!self) return;
            self->dbBackupRunning_ = false;
            std::fprintf(stderr, "Szerver mentése: %s %s\n", ok ? "kész" : "HIBA", qPrintable(ok ? target : err));
            if (manual) {
                if (ok) self->say(TR("A szerver mentése kész: %1").arg(QDir::toNativeSeparators(target)), 10000);
                else QMessageBox::warning(self, TR("A szerver mentése"), TR("A mentés nem sikerült:\n%1").arg(err));
            }
        });
    });
    connect(t, &QThread::finished, t, &QObject::deleteLater);
    dbThreads_.removeAll(nullptr);
    dbThreads_ << t;
    t->start();
}
