#include "core/Paths.h"
#include "Access.h"
#include "PlaylistBar.h"
#include "BusMeters.h"
#include "core/StationTime.h"
#include "i18n.h"
#include "net/Webhooks.h"
#include "ui/SystemPage.h"
#include "MainWindow.h"
#include "ui/AirProgress.h"
#include "DateText.h"
#include "Shortcuts.h"
#include "FirstStartWizard.h"
#include "PresenterView.h"
#include "EmergencyPlayout.h"
#include "CommandPalette.h"
#include "ProductionPage.h"
#include "QuickVtDialog.h"
#include "audio/TalkRecorder.h"
#include "StudioClock.h"
#include "TransOutEdit.h"
#include "SettingsTransfer.h"
#include "db/ServerSync.h"
#include "net/ArtistInfo.h"
#include "audio/Stream.h"
#include "net/Remote.h"
#include "net/RemoteMic.h"
#include "net/RemoteSync.h"
#include "Library.h"
#include "PlayerWidget.h"
#include "PlayerStrip.h"
#include "DockPanels.h"
#include <QDockWidget>
#include <QToolBar>
#include "core/NowPlaying.h"
#include "core/VolumeEnvelope.h"
#include "MixEditorPage.h"
#include "PlaylistEditorPage.h"
#include "CartwallPanel.h"
#include "ItemEditor.h"
#include "AdsPage.h"
#include "TimedEventsPage.h"
#include "MiniMix.h"
#include "core/TransPlan.h"
#include <QFileInfo>
#include <algorithm>
#include <QScrollBar>
#include "PlaylistTable.h"
#include "ProgramDialog.h"
#include "SchedulerPage.h"
#include "SettingsDialog.h"
#include "InfoWindow.h"
#include "core/ErrorLog.h"
#include "core/Diag.h"
#include "ui/SettingsDialog.h"
#include <QSqlQuery>
#include <QUrl>
#include <QDesktopServices>
#include "midi/MidiControl.h"
#include "core/LibraryAnalyzer.h"
#include "core/SmartMixConfig.h"
#include "core/MusicKey.h"
#include "core/Vocal.h"
#include "ChannelMixer.h"
#include "MixdownPage.h"
#include "Theme.h"
#include "TimeText.h"
#include "Widgets.h"
#include "UiCustom.h"
#include "audio/ProgramLogger.h"
#include "stream/StreamManager.h"
#include "core/BadFiles.h"
#include "StreamPage.h"

#include <QApplication>
#include <QClipboard>
#include <QKeyEvent>
#include <QCloseEvent>
#include <functional>
#include <QComboBox>
#include <QDir>
#include <QFile>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QLocale>
#include <QMenuBar>
#include <QMessageBox>
#include <QProcess>
#include <QSysInfo>
#include <QNetworkInterface>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonArray>
#include <QPainter>
#include <QPainterPath>
#include <QProgressBar>
#include <QPushButton>
#include <QScreen>
#include <QSettings>
#include <QSplitter>
#include <QStackedWidget>
#include <QStatusBar>
#include <QStyledItemDelegate>
#include <QTimeZone>
#include <QThread>
#include <QTimer>
#include <QWidgetAction>
#include <QToolButton>
#include <QToolTip>
#include <QInputDialog>
#include <QLineEdit>
#include <QKeyEvent>
#include <QPlainTextEdit>
#include <QDialog>
#include <QVBoxLayout>
#include <cmath>

using eter::Engine;

static const int kChipRole = Qt::UserRole + 1;
static const int kGroupRole = Qt::UserRole + 2;     // 1: blokk tagja, 2: blokk fejléce
// A sor azonosítója a táblázat első oszlopában: elemnél a sor, fejlécnél a blokk első sora (−1: más).
// A kijelölés ebből olvasható akkor is, ha a sorok listája már változott, de a táblázat még nem frissült.
static const int kRowIdRole = Qt::UserRole + 3;
static const int kHeadIdRole = Qt::UserRole + 4;
static const int kNoteRowRole = Qt::UserRole + 20;   // a jegyzetsor elemének azonosítója

// A playlist sorai: a főablak rajzolja őket, a sor fajtája (elem, blokkfejléc, óra, mini mix) szerint.
class RowDelegate : public QStyledItemDelegate {
public:
    RowDelegate(MainWindow *w, QObject *parent) : QStyledItemDelegate(parent), w_(w) {}
    void paint(QPainter *p, const QStyleOptionViewItem &opt, const QModelIndex &idx) const override
    {
        w_->paintPlaylistRow(p, opt, idx.row());
    }

private:
    MainWindow *w_;
};

// Külön ablak egy oldalnak (Ütemező, Mix editor). Saját felső szintű ablak (nem a főablaké), hogy a főablak
// elé-mögé szabadon kerülhessen, és másik monitorra is tehető legyen; a helyét és méretét megjegyzi.
namespace {

// A sor tényleges lejátszási hossza képkockában: a cue in és a cue out (ha nincs, a fájl vége) között; nem a teljes
// fájlhossz. A megjelenített hossz és az összegek ezt használják.
qint64 runFrames(const Item &it, qint64 fileFrames)
{
    const qint64 totalMs = fileFrames * 1000 / eter::kRate;
    const qint64 endMs = it.cueOutMs > 0 ? std::min(it.cueOutMs, totalMs > 0 ? totalMs : it.cueOutMs) : totalMs;
    return std::max<qint64>(0, endMs - it.cueInMs) * eter::kRate / 1000;
}
class PageWindow : public QWidget {
public:
    PageWindow(const QString &title, const QString &key, std::function<void()> onClose)
        : QWidget(nullptr, Qt::Window), key_(key), onClose_(std::move(onClose))
    {
        setWindowTitle(TR("Éter – %1").arg(title));
        setWindowIcon(theme::appIcon());
        setObjectName("pageWindow");
        auto *l = new QVBoxLayout(this);
        l->setContentsMargins(0, 0, 0, 0);
        resize(1360, 860);
        const QByteArray geo = QSettings().value(key_).toByteArray();
        if (!geo.isEmpty()) restoreGeometry(geo);
    }
    void saveGeo() { QSettings().setValue(key_, saveGeometry()); }

protected:
    void closeEvent(QCloseEvent *e) override
    {
        saveGeo();
        if (onClose_) onClose_();
        QWidget::closeEvent(e);
    }

private:
    QString key_;
    std::function<void()> onClose_;
};
} // namespace

// A playlist-nézet választó gombjainak ikonja (normál: sorok, tömör: vékony sorok, kártya: lekerekített kártyák).
// A playlist nézetváltó ikonjai: kikapcsolva a szöveg árnyalatában, a kiválasztott a kiemelő színen olvasható színnel.
static QFrame *makePanel()
{
    auto *f = new QFrame;
    f->setObjectName("panel");
    return f;
}

static void repolish(QWidget *w)
{
    w->style()->unpolish(w);
    w->style()->polish(w);
}

MainWindow::MainWindow(Database *db, const QString &backendOverride, QWidget *parent)
    : QMainWindow(parent), db_(db), scheduler_(db), ext_(db)
{
    db_->applyStationTime();                    // minden más előtt: a lista kulcsai és a fix idők már az állomás idejében
    setWindowTitle(TR("Éter"));
    setWindowIcon(theme::appIcon());
    resize(1440, 900);
    setMinimumSize(1100, 640);

    QSettings s;
    backend_ = backendOverride.isEmpty() ? s.value("audio/backend").toString() : backendOverride;
    loadRoutes();
    fadeMs_ = std::clamp(db_->setting("default_fade_out_ms", "2500").toInt(), 100, 15000);
    scheduler_.setExternal(&ext_);
    scheduler_.beforeReplace = [this](const QVector<int> &keys, int fromKey) { beforeRegenerate(keys, fromKey); };
    {   // az időzített eseményből bekerült sorok jelölése (a sorok betöltése előtt)
        const QJsonObject o = QJsonDocument::fromJson(db_->setting("timed_entries", "{}").toUtf8()).object();
        for (auto it = o.begin(); it != o.end(); ++it) timedEntries_.insert(it.key().toInt(), it.value().toInt());
    }
    tooltipsOn_ = QSettings().value(QStringLiteral("ui/tooltips"), true).toBool();
    qApp->installEventFilter(this);   // jobb Ctrl: Következő

    autoMix_ = db_->setting("mix_mode", "auto") != QLatin1String("editor");
    // Előadói adatok (Beállítások → Előadói adatok). A lejátszók előtt: a létrejöttükkor feliratkoznak a frissítéseire.
    artistInfo_ = new ArtistInfoService(db_, this);
    streams_ = new StreamManager(this);
    elog::startupMark("előadói adatok, stream");
    buildUi();
    elog::startupMark("felület (hangtár betöltése)");
    buildMenus();
    setupControlShortcuts();
    applyLengthMode();
    syncFixAutoUi();
    connect(&Shortcuts::instance(), &Shortcuts::changed, this, &MainWindow::applyShortcuts);
    applyShortcuts();
    if (cleanUiSetting()) setCleanUi(true, false);
    startAudio();
    elog::startupMark("hangeszközök");
    setAutoMix(autoMix_);
    {
        // A használt lejátszók száma (Beállítások → Általános és hang → Lejátszók).
        const int n = std::clamp(QSettings().value(QStringLiteral("players/count"), int(kPlayers)).toInt(), 2, int(kPlayers));
        activePlayers_ = n;
        for (int i = 0; i < kPlayers; ++i)
            if (toPlayer_[i]) toPlayer_[i]->setVisible(playerUsable(i));
        if (mixer_) mixer_->setStripHidden(ChannelMixer::C, n < kPlayers);
    }
    setupMidi();
    setupConsole();
    elog::startupMark("MIDI");
    setupMic();
    setupUpdates();
    // Beállítások automatikus mentése: indulás után kis idővel, majd tíz percenként megnézi, esedékes-e (a gyakoriságot a Beállítások adja).
    {
        auto *autosave = new QTimer(this);
        autosave->setInterval(10 * 60 * 1000);
        connect(autosave, &QTimer::timeout, this, [] { settingsx::autoSaveIfDue(); });
        autosave->start();
        QTimer::singleShot(45 * 1000, this, [] { settingsx::autoSaveIfDue(); });
        QTimer::singleShot(1500, this, [this] {
            // Új telepítés (nincs beállítás, nincs mentés): az első beállítás varázsló; különben, ha kell, a visszaállítás.
            if (!settingsx::offerRestoreAtStart(this)) maybeRunFirstStartWizard();
            if (QSettings().value(QStringLiteral("presenter/atStart"), false).toBool()
                && QGuiApplication::platformName() != QLatin1String("offscreen"))
                setPresenterMode(true);
        });
    }
    // A „program indulásakor” bekapcsolt stream enkóderek – kicsit később, hogy a hang már menjen.
    updateStreamBadge();
    QTimer::singleShot(1500, this, [this] { streams_->autoStart(); });
    if (db_->migration().happened())
        QTimer::singleShot(2500, this, [this] {
            if (!db_->migration().ok) sayWarning(QStringLiteral("Adatbázis"), TR("Az adatbázis frissült, de az ellenőrzés eltérést talált. (Adatbázis → A legutóbbi adatbázis-frissítés jelentése)"), 0);
            else say(TR("Az adatbázis frissült a(z) %1. sémára; a frissítés előtti mentés megvan. (Adatbázis → A legutóbbi adatbázis-frissítés jelentése)").arg(db_->migration().to), 20000);
        });
    // Az előző futás egy hangfájl dekódolása közben omlott össze: ezt a fájlt mostantól kihagyja.
    if (const QString bad = badfiles::takeNewlyAdded(); !bad.isEmpty())
        QTimer::singleShot(2500, this, [this, bad] {
            sayWarning(QStringLiteral("Hangfájl"), TR("Az előző futás ennek a fájlnak a dekódolása közben omlott össze, ezért a program "
                                                      "kihagyja: %1 (Súgó → Kihagyott fájlok)").arg(QFileInfo(bad).fileName()), 20000);
        });
    reloadMixSettings();

    // Az előző futásból megmaradt, még le nem játszott sorok
    // Ami az ütemezőtől egy már elmúlt órára maradt, az nem kerül adásba. (Az állomás ideje már előbb kell.)
    db_->purgeSchedulerEntriesBefore(Scheduler::keyOf(eter::now()));
    loadHardTime();
    loadPrograms();
    loadHourLocks();
    for (const Entry &e : db_->pendingEntries()) rows_.push_back(makeRow(e));
    checkProgramResume();
    checkStartPoint();
    elog::startupMark("playlist betöltése");

    timer_ = new QTimer(this);
    timer_->setTimerType(Qt::PreciseTimer);
    connect(timer_, &QTimer::timeout, this, &MainWindow::tick);
    timer_->start(30);
    applyClockStyle();
    applyControlSize();
    updateClock();
    reconcile();
    refreshTable();
    {
        // Régi „auto” = a megállás-jelölőt tiszteletben tartó automata → ma „Live Assist”.
        const QString m = s.value("ui/mode").toString();
        const QStringList o = s.value(QStringLiteral("ui/fixAutoOverride")).toString().split(QLatin1Char(':'));   // a módváltás törli
        setModeKind(maintenance_ ? 0 : m == "full" ? 2 : (m == "semi" || m == "auto") ? 1 : 0);
        // A kézi átkapcsolás a következő módváltásig él, újraindítás után is („mód:érték”).
        if (o.size() == 2 && o[0].toInt() == modeKind() && fixAutoFollows()) fixAutoOverride_ = o[1].toInt() ? 1 : 0;
        storeFixOverride();
        syncFixAutoUi();
    }

    const QByteArray geo = s.value("window/geometry").toByteArray();
    if (!geo.isEmpty()) restoreGeometry(geo);

    // Távoli szerkesztés: az állapot és a hangtár változásait késleltetve, összevonva küldjük.
    remoteStateTimer_ = new QTimer(this);
    remoteStateTimer_->setSingleShot(true);
    remoteStateTimer_->setInterval(250);
    connect(remoteStateTimer_, &QTimer::timeout, this, [this] { if (remote_) remote_->broadcast(remoteState()); });
    remoteLibTimer_ = new QTimer(this);
    remoteLibTimer_->setSingleShot(true);
    remoteLibTimer_->setInterval(800);
    connect(remoteLibTimer_, &QTimer::timeout, this, [this] {
        if (!remote_ || !remote_->clientCount()) return;
        if (remote_->count(remote::Server::Editors)) {
            remote_->broadcast(remoteState(), remote::Server::Editors);   // a hangtár után a playlist is újra kell (a tükör így épül)
        }
        // A tartalékok a teljes adatbázis másolatát kapják, de ritkábban (fél perccel a változás után).
        if (remote_->count(remote::Server::Backups) && snapshotTimer_ && !snapshotTimer_->isActive()) snapshotTimer_->start();
    });
    connect(db_, &Database::itemsChanged, this, [this] { if (remote_ && remote_->clientCount()) remoteLibTimer_->start(); });
    // Duplikátumok összevonása: a playlist sorai a megtartott elemre mutatnak (a még nem szólók az adataira is váltanak).
    connect(db_, &Database::itemsMerged, this, [this](const QHash<int, int> &map) {
        bool any = false;
        for (Row &row : rows_) {
            const auto it = map.constFind(row.item.id);
            if (it == map.constEnd()) continue;
            any = true;
            if (row.state == Row::Pending) {
                if (const Item fresh = db_->item(it.value()); fresh.id) {
                    row.item = fresh;
                    protectRow(row);
                }
            } else {
                row.item.id = it.value();
            }
        }
        if (any) refreshTable();
        // A kampányok spotjai is a megtartott elemre kerültek.
        for (const char *k : {"ad_block_intro", "ad_block_outro"})
            if (const int kept = map.value(db_->setting(QLatin1String(k), "0").toInt())) db_->setSetting(QLatin1String(k), QString::number(kept));
        if (adsPage_) adsPage_->reload();
    });
    reloadCatTrans();
    connect(db_, &Database::categoriesChanged, this, [this] {
        reloadCatTrans();                                 // a kategóriák alapértelmezett kilépése változhatott
        updateStartTimes();
        if (remote_ && remote_->clientCount()) remoteLibTimer_->start();
        mixCache_.clear();      // a kategóriák mix sablonja változhatott
        ++mixVersion_;
        if (mixPage_) mixPage_->reloadSmartMix();
    });
    configureRemote();

    // Hiányzó fájlok: változás után rövid késleltetéssel, és percenként újra (a hálózati meghajtó eltűnhet).
    fileCheckTimer_ = new QTimer(this);
    fileCheckTimer_->setSingleShot(true);
    fileCheckTimer_->setInterval(1500);
    connect(fileCheckTimer_, &QTimer::timeout, this, &MainWindow::requestFileCheck);
    fileRecheckTimer_ = new QTimer(this);
    fileRecheckTimer_->setInterval(60000);
    connect(fileRecheckTimer_, &QTimer::timeout, this, &MainWindow::requestFileCheck);
    fileRecheckTimer_->start();
    reloadWatchedFolders();
    startEmergencyPlayout();
    requestFileCheck();

    logger_ = std::make_unique<ProgramLogger>();
    nowPlaying_ = new NowPlaying(this);
    nowPlaying_->configure(NowPlaying::loadConfig());
    initWeb();
    configureLogger();
    configureTalk();
    watchStoragePaths();
    setupLoudness();
    analyzer_ = new LibraryAnalyzer(db_, this);
    if (maintenance_ || qEnvironmentVariable("ETER_ANALYZE") == QLatin1String("0")) analyzer_->setPaused(true);

    // Tartalék playoutoknak: a változások után fél perccel, és tíz percenként mindenképp új adatbázis-másolat.
    snapshotTimer_ = new QTimer(this);
    snapshotTimer_->setSingleShot(true);
    snapshotTimer_->setInterval(30000);
    connect(snapshotTimer_, &QTimer::timeout, this, &MainWindow::sendSnapshot);
    // A tartalékok a beállítások változását percenként, a teljes másolatot (az ütemező módosításaival) ötpercenként is megkapják.
    auto *prefsTimer = new QTimer(this);
    prefsTimer->setInterval(60000);
    connect(prefsTimer, &QTimer::timeout, this, [this] { sendPrefs(); });
    prefsTimer->start();
    auto *fullTimer = new QTimer(this);
    fullTimer->setInterval(5 * 60000);
    connect(fullTimer, &QTimer::timeout, this, &MainWindow::sendSnapshot);
    fullTimer->start();
    auto *periodic = new QTimer(this);
    periodic->setInterval(10 * 60000);
    connect(periodic, &QTimer::timeout, this, &MainWindow::sendSnapshot);
    periodic->start();
    setupUiCustom();
}

MainWindow::~MainWindow()
{
    timer_->stop();
    hookStop_->store(true);
    if (hookThread_.joinable()) hookThread_.join();
    // Az elrendezés mentése (akkor is, ha a program nem az ablak bezárásával lép ki).
    if (docksReady_ && docking_) {
        QSettings().setValue("ui/dock/state", liveLayoutState());
        QSettings().setValue("ui/dock/visible", liveVisibleDocks());
    }
    // A panelek a bomló ablak tagjai után szűnnek meg: a jelzéseik már ne érjék el.
    docksReady_ = false;
    for (QDockWidget *d : std::as_const(docks_)) d->disconnect(this);
    if (remote_) {
        // Elsőként és csendben: a leállítás már nem értesítheti a bomló ablakot. A tartalékok megtudják, hogy ez
        // szabályos leállás (nem kell átvenniük az adást).
        remote_->goodbye();
        remote_->disconnect(this);
        delete remoteSync_;
        remoteSync_ = nullptr;
        delete remote_;
        remote_ = nullptr;
    }
    // A nyitva maradt párbeszédablakok (pl. az elemszerkesztő előhallgatása) a hangmotor forrásait használják:
    // még a motor leállítása előtt zárjuk be őket, különben a bontásuk már felszabadított memóriához nyúlna.
    for (const QPointer<QDialog> &d : [this] {
             QList<QPointer<QDialog>> l;
             for (QDialog *x : findChildren<QDialog *>()) l << x;
             return l;
         }())
        delete d.data();
    // A külön ablakos oldalak (Mix editor: előhallgatás a hangmotoron) még a motor leállítása előtt szűnjenek meg.
    for (QWidget *w : {schedWindow_, mixWindow_})
        if (auto *pw = static_cast<PageWindow *>(w)) pw->saveGeo();
    if (mixPage_) mixPage_->stopPreview();
    delete mixPage_;      // akár a főablakban, akár a külön ablakban van
    delete schedPage_;
    mixPage_ = nullptr;
    schedPage_ = nullptr;
    delete mixWindow_;
    delete schedWindow_;
    mixWindow_ = schedWindow_ = nullptr;
    stopLoudness();
    delete analyzer_;   // a szála még az adatbázis előtt álljon le
    analyzer_ = nullptr;
    // A távoli mikrofon szálja a hangmotor csatornáiba ír, és a távvezérlőt használja: mindkettő előtt álljon le.
    if (remoteMic_) {
        remoteMic_->disconnect();
        delete remoteMic_;
        remoteMic_ = nullptr;
    }
    engine_.shutdown();
}

void MainWindow::closeEvent(QCloseEvent *e)
{
    // A szerkesztők mentetlen munkája: kilépéskor nyom nélkül elveszne.
    QStringList unsaved;
    if (plPage_ && plPage_->hasUnsaved()) unsaved << TR("a szerkesztett playlist (Napló)");
    if (mixdownPage_ && mixdownPage_->hasUnsaved()) unsaved << TR("a mixdown");
    if (!unsaved.isEmpty()
        && QMessageBox::question(this, TR("Nem mentett módosítások"), TR("Nincs elmentve: %1. Kilépsz mentés nélkül?").arg(unsaved.join(QStringLiteral(", "))),
                                 QMessageBox::Yes | QMessageBox::No, QMessageBox::No) != QMessageBox::Yes) {
        e->ignore();
        return;
    }
    if (anythingPlaying()) {
        int answer = askQuitOnAir();
        if (answer == QuitNow && !Access::allow(Access::Mode, TR("Kilépés adás közben"), true)) answer = QuitCancel;
        if (answer != QuitNow) {
            e->ignore();
            // Az ablakok a bezárás kezelése után mozdulnak.
            if (answer == QuitMinimize) QTimer::singleShot(0, this, [this] { minimizeAll(); });
            else if (answer == QuitCloseOthers) QTimer::singleShot(0, this, [this] { closeOtherWindows(); });
            return;
        }
    }
    for (Row &row : rows_)
        if (row.logId) db_->logEnd(row.logId, "stopped");
    if (nowPlaying_) nowPlaying_->writeIdle();
    QSettings().setValue("window/geometry", saveGeometry());
    rememberStartSpace();
    if (docksReady_ && docking_) {
        QSettings().setValue("ui/dock/state", liveLayoutState());
        QSettings().setValue("ui/dock/visible", liveVisibleDocks());
    }
    for (QWidget *w : {schedWindow_, mixWindow_})
        if (w && w->isVisible()) {
            static_cast<PageWindow *>(w)->saveGeo();
            QSettings().setValue(w == mixWindow_ ? "window/mixeditorOpen" : "window/schedulerOpen", true);
            w->hide();
        } else if (w) {
            QSettings().setValue(w == mixWindow_ ? "window/mixeditorOpen" : "window/schedulerOpen", false);
        }
    e->accept();
}

// ---------------------------------------------------------------- felület

void MainWindow::buildUi()
{
    auto *central = new QWidget;
    auto *root = new QVBoxLayout(central);
    root->setContentsMargins(0, 0, 0, 0);
    root->setSpacing(0);

    // Munkaterület fülek
    auto *tabRow = new QWidget;
    tabRow->setObjectName("tabRow");
    tabRow->setAttribute(Qt::WA_StyledBackground);
    auto *tabs = new QHBoxLayout(tabRow);
    tabs->setContentsMargins(8, 0, 8, 0);
    tabs->setSpacing(2);
    tabsLayout_ = tabs;
    // Letisztult főablak: a menüsor a ☰ gomb alatt (a menük ugyanazok, Alt+betűvel is nyílnak).
    burgerBtn_ = new QToolButton;
    burgerBtn_->setObjectName("burgerBtn");
    burgerBtn_->setText(QStringLiteral("☰"));
    burgerBtn_->setToolTip(TR("Menü: Fájl, Szerkesztés, Lejátszás, Adatbázis, Ablakok, Eszközök, Súgó"));
    burgerBtn_->setAccessibleName(TR("Menü"));
    burgerBtn_->setAutoRaise(true);
    burgerBtn_->setFocusPolicy(Qt::NoFocus);
    burgerBtn_->setPopupMode(QToolButton::InstantPopup);
    burgerBtn_->setStyleSheet(QStringLiteral("QToolButton#burgerBtn { font-size: 17px; padding: 0 8px; }"
                                             "QToolButton#burgerBtn::menu-indicator { image: none; width: 0; }"));
    {
        auto *bm = new QMenu(burgerBtn_);
        connect(bm, &QMenu::aboutToShow, this, [this, bm] { buildBurgerMenu(bm); });
        burgerBtn_->setMenu(bm);
    }
    burgerBtn_->hide();
    tabs->addWidget(burgerBtn_);
    brandLabel_ = new QLabel(QStringLiteral("Éter"));
    brandLabel_->setObjectName("brandLabel");
    brandLabel_->setStyleSheet(QStringLiteral("QLabel#brandLabel { color: #f5a524; font-weight: 700; padding: 0 10px 0 2px; }"));
    theme::rawCss(brandLabel_);
    brandLabel_->hide();
    tabs->addWidget(brandLabel_);
    auto addTab = [&](const QString &text, bool enabled, const QString &tip) {
        auto *b = new QToolButton;
        b->setText(text);
        b->setCheckable(true);
        b->setEnabled(enabled);
        b->setToolTip(tip);
        b->setFocusPolicy(Qt::NoFocus);
        tabs->addWidget(b);
        return b;
    };
    tabLive_ = addTab(TR("Vezérlőterem"), true, TR("Az adás: lejátszók, playlist, hangtár, cartwall"));
    tabLog_ = addTab(TR("Napló"), true, TR("Az adásnapok szerkesztése: Playlist szerkesztő és Ütemező"));
    connect(tabLog_, &QToolButton::clicked, this, [this] { showPage(separatePageWindows() || !tabWantedKey("scheduler") ? 3 : tabWantedKey("playlists") ? lastLogPage_ : 1); });
    // A Napló két oldala a lap tetején váltható.
    logBar_ = new QWidget;
    logBar_->setObjectName("tabRow");
    logBar_->setAttribute(Qt::WA_StyledBackground);
    auto *logTabs = new QHBoxLayout(logBar_);
    logTabs->setContentsMargins(4, 0, 4, 0);
    logTabs->setSpacing(2);
    auto addLogTab = [logTabs](const QString &text, const QString &tip) {
        auto *b = new QToolButton;
        b->setText(text);
        b->setCheckable(true);
        b->setToolTip(tip);
        b->setFocusPolicy(Qt::NoFocus);
        logTabs->addWidget(b);
        return b;
    };
    tabPl_ = addLogTab(TR("Playlist szerkesztő"), TR("Egyéni playlistek összeállítása és mentése"));
    connect(tabPl_, &QToolButton::clicked, this, [this] { showPage(3); });
    tabSched_ = addLogTab(TR("Ütemező"), TR("Heti rács és órasémák"));
    logTabs->addStretch(1);
    logBar_->hide();
    connect(tabLive_, &QToolButton::clicked, this, [this] { showPage(0); });
    connect(tabSched_, &QToolButton::clicked, this, [this] { showPage(1); });
    tabMix_ = addTab(TR("Mix editor"), true, TR("Az átmenetek beállítása"));
    connect(tabMix_, &QToolButton::clicked, this, [this] { showPage(2); });
    tabMixdown_ = addTab(TR("Mixdown"), true, TR("Elemek sorozatából (voice trackekkel) egyetlen hangfájl, MP3 vagy WAV"));
    connect(tabMixdown_, &QToolButton::clicked, this, [this] { showPage(5); });
    tabStream_ = addTab(TR("Stream"), true, TR("Icecast / Shoutcast enkóderek: az adás az interneten"));
    connect(tabStream_, &QToolButton::clicked, this, [this] { showPage(6); });
    tabEvents_ = addTab(TR("Időzítések"), true, TR("Elem vagy playlist időzített beküldése a playlistbe vagy adásba"));
    connect(tabEvents_, &QToolButton::clicked, this, [this] { showPage(4); });
    tabAds_ = addTab(TR("Reklám"), true, TR("Reklámkampányok, heti rács, blokkhelyek és teljesülés"));
    connect(tabAds_, &QToolButton::clicked, this, [this] { showPage(7); });
    tabProd_ = addTab(TR("Produkció"), true, TR("Reklámok, jingle-ek és felvételek: szám, változatok, érvényesség"));
    connect(tabProd_, &QToolButton::clicked, this, [this] { showPage(9); });
    tabSystem_ = addTab(TR("Rendszer"), true, TR("Rendszerállapot, hangeszközök, munkaterek, mentések"));
    connect(tabSystem_, &QToolButton::clicked, this, [this] { showPage(8); });
    auto *settingsTab = addTab(TR("Beállítások"), true, TR("Hangkimenetek beállítása"));
    settingsTab->setCheckable(false);
    connect(settingsTab, &QToolButton::clicked, this, &MainWindow::openSettings);
    tabSettings_ = settingsTab;
    tabMore_ = addTab(QStringLiteral("⋯"), true, TR("További lapok (nem férnek ki a sávba)"));
    tabMore_->setCheckable(false);
    tabMore_->setAccessibleName(TR("További lapok"));
    tabMore_->hide();
    connect(tabMore_, &QToolButton::clicked, this, &MainWindow::openTabMoreMenu);
    // STREAM jelző: hány enkóder ad; csak akkor látszik, ha van enkóder. Kattintásra a Stream fül.
    streamBadge_ = new QToolButton;
    streamBadge_->setObjectName("streamBadge");
    streamBadge_->setFocusPolicy(Qt::NoFocus);
    streamBadge_->setCursor(Qt::PointingHandCursor);
    streamBadge_->hide();
    tabs->addSpacing(8);
    tabs->addWidget(streamBadge_);
    connect(streamBadge_, &QToolButton::clicked, this, [this] {
        showStreamPage();
        if (streamPage_) streamPage_->selectFirstProblem();
    });
    // Elrendezés: a panelek ki- és bekapcsolása, mentett elrendezések, alaphelyzet, zárolás (ugyanaz, mint az Ablakok menü).
    layoutBtn_ = new QToolButton;
    layoutBtn_->setObjectName("layoutBtn");
    layoutBtn_->setAutoRaise(true);
    layoutBtn_->setToolButtonStyle(Qt::ToolButtonIconOnly);
    layoutBtn_->setIconSize(QSize(16, 16));
    layoutBtn_->setFocusPolicy(Qt::NoFocus);
    layoutBtn_->setPopupMode(QToolButton::InstantPopup);
    {
        auto *lm = new QMenu(layoutBtn_);
        connect(lm, &QMenu::aboutToShow, this, [this, lm] { fillPanelsMenu(lm); });
        layoutBtn_->setMenu(lm);
    }
    tabs->addStretch(1);

    // Az Átmenetek és az Üzemmód kapcsoló egy dobozban: klasszikus nézetben a fülsor jobb oldalán (egymás mellett),
    // letisztult nézetben az Adásvezérlés panelen (egymás alatt).
    switchesBox_ = new QWidget;
    switchesLayout_ = new QBoxLayout(QBoxLayout::LeftToRight, switchesBox_);
    switchesLayout_->setContentsMargins(0, 0, 0, 0);
    switchesLayout_->setSpacing(16);
    // Átmenetek: automatikus mix vagy a Mix editor mentett beállításai
    {
        auto *mixSw = new QWidget;
        mixSwLayout_ = new QBoxLayout(QBoxLayout::LeftToRight, mixSw);
        mixSwLayout_->setContentsMargins(0, 0, 0, 0);
        mixSwLayout_->setSpacing(6);
        mixLabel_ = new QLabel(TR("Átmenetek"));
        mixLabel_->setObjectName("small");
        auto *mixBox = new QWidget;
        mixBox->setObjectName("modeSwitch");
        mixBox->setAttribute(Qt::WA_StyledBackground);
        auto *xl = new QHBoxLayout(mixBox);
        xl->setContentsMargins(2, 2, 2, 2);
        xl->setSpacing(2);
        auto mk = [&](const QString &text, const QString &tip) {
            auto *b = new ElideToolButton;   // keskeny helyen „Automatikus…”, nem levágva
            b->setText(text);
            b->setCheckable(true);
            b->setFocusPolicy(Qt::NoFocus);
            b->setToolTip(tip);
            b->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
            xl->addWidget(b);
            return b;
        };
        mixAuto_ = mk(TR("Automatikus mix"),
                      TR("A zenék közti átmeneteket a program a hullámforma alapján maga keveri. A nem zenei elemek "
                         "(jingle, hírek, reklám) átmenetei a mentett beállítások szerint szólnak."));
        mixEditor_ = mk(TR("Mix editor"), TR("Minden átmenet a Mix editorban mentett beállítások szerint szól"));
        connect(mixAuto_, &QToolButton::clicked, this, [this] { setAutoMix(true); });
        connect(mixEditor_, &QToolButton::clicked, this, [this] { setAutoMix(false); });
        mixSwLayout_->addWidget(mixLabel_, 0, Qt::AlignVCenter);
        mixSwLayout_->addWidget(mixBox, 0, Qt::AlignVCenter);
        switchesLayout_->addWidget(mixSw);
    }

    // Üzemmód
    auto *modeSw = new QWidget;
    modeSwLayout_ = new QBoxLayout(QBoxLayout::LeftToRight, modeSw);
    modeSwLayout_->setContentsMargins(0, 0, 0, 0);
    modeSwLayout_->setSpacing(6);
    modeLabel_ = new QLabel(TR("Üzemmód"));
    modeLabel_->setObjectName("small");
    auto *modeBox = new QWidget;
    modeBox->setObjectName("modeSwitch");
    modeBox->setAttribute(Qt::WA_StyledBackground);
    auto *ml = new QHBoxLayout(modeBox);
    ml->setContentsMargins(2, 2, 2, 2);
    ml->setSpacing(2);
    auto modeButton = [&](const QString &text, const QString &tip) {
        auto *b = new ElideToolButton;
        b->setText(text);
        b->setCheckable(true);
        b->setFocusPolicy(Qt::NoFocus);
        b->setToolTip(tip);
        b->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
        b->setMinimumWidth(0);
        b->setStyleSheet(QStringLiteral("QToolButton { padding-left: 1px; padding-right: 1px; font-weight: 400; }"));   // három gomb fér a keskeny dokkba
        b->setTextPad(2, text);
        ml->addWidget(b, std::max(1, b->sizeHint().width()));   // a hely a feliratok hossza szerint oszlik el; a kiválasztottat a kitöltött háttér jelzi
        return b;
    };
    modeAssist_ = modeButton(modeName(0),
                             TR("Minden elemet te indítasz a jobb Ctrl-lal (F9); a következő addig betöltve vár"));
    modeSemi_ = modeButton(modeName(1),
                           TR("Mindent magától lejátszik, de a „Megállás ez után” jelölőnél megáll"));
    modeAuto_ = modeButton(modeName(2),
                           TR("Mindent magától lejátszik, a megállás-jelölőket is átlépi"));
    connect(modeAssist_, &QToolButton::clicked, this, [this] { requestModeKind(0, TR("főablak"), modeAssist_); });
    connect(modeSemi_, &QToolButton::clicked, this, [this] { requestModeKind(1, TR("főablak"), modeSemi_); });
    connect(modeAuto_, &QToolButton::clicked, this, [this] { requestModeKind(2, TR("főablak"), modeAuto_); });
    modeSwLayout_->addWidget(modeLabel_, 0, Qt::AlignVCenter);
    modeSwLayout_->addWidget(modeBox, 0, Qt::AlignVCenter);
    switchesLayout_->addWidget(modeSw);
    // Számkérések a weboldalról (csak ha be van kapcsolva, vagy jóváhagyásra vár valami)
    requestsBtn_ = new QToolButton;
    requestsBtn_->setObjectName("requestsBtn");
    requestsBtn_->setText(TR("Kérések"));
    requestsBtn_->setFocusPolicy(Qt::NoFocus);
    requestsBtn_->setVisible(false);
    connect(requestsBtn_, &QToolButton::clicked, this, &MainWindow::openRequestsDialog);
    tabs->addWidget(requestsBtn_, 0, Qt::AlignVCenter);
    tabs->addSpacing(12);
    tabs->addWidget(switchesBox_, 0, Qt::AlignVCenter);
    switchMenuBtn_ = new QToolButton;
    switchMenuBtn_->setObjectName("switchMenuBtn");
    switchMenuBtn_->setFocusPolicy(Qt::NoFocus);
    switchMenuBtn_->setToolTip(TR("Üzemmód és átmenetek"));
    switchMenuBtn_->hide();
    connect(switchMenuBtn_, &QToolButton::clicked, this, &MainWindow::openSwitchMenu);
    tabs->addWidget(switchMenuBtn_, 0, Qt::AlignVCenter);
    tabRow->installEventFilter(this);      // átméretezéskor: elférnek-e a kapcsolók
    // Letisztult nézetben a fejléc jobb szélén: Elrendezés, Műsorvezetői nézet, Beállítások (⚙).
    cleanLayoutBtn_ = new QToolButton;
    cleanLayoutBtn_->setObjectName("cleanLayoutBtn");
    cleanLayoutBtn_->setText(TR("Elrendezés") + QStringLiteral(" ▾"));
    cleanLayoutBtn_->setStyleSheet(QStringLiteral("QToolButton#cleanLayoutBtn::menu-indicator { image: none; width: 0; }"));
    cleanLayoutBtn_->setToolTip(TR("Panelek és elrendezések"));
    cleanLayoutBtn_->setFocusPolicy(Qt::NoFocus);
    cleanLayoutBtn_->setPopupMode(QToolButton::InstantPopup);
    {
        auto *lm = new QMenu(cleanLayoutBtn_);
        connect(lm, &QMenu::aboutToShow, this, [this, lm] { fillPanelsMenu(lm); });
        cleanLayoutBtn_->setMenu(lm);
    }
    cleanPresenterBtn_ = new QToolButton;
    cleanPresenterBtn_->setObjectName("cleanPresenterBtn");
    cleanPresenterBtn_->setText(TR("Műsorvezetői nézet"));
    cleanPresenterBtn_->setToolTip(TR("Egyszerű, nagy betűs nézet a műsorvezetőnek (F11)"));
    cleanPresenterBtn_->setFocusPolicy(Qt::NoFocus);
    connect(cleanPresenterBtn_, &QToolButton::clicked, this, [this] { setPresenterMode(true); });
    gearBtn_ = new QToolButton;
    gearBtn_->setObjectName("gearBtn");
    gearBtn_->setText(QStringLiteral("⚙"));
    gearBtn_->setToolTip(TR("Beállítások (Ctrl+,)"));
    gearBtn_->setAccessibleName(TR("Beállítások"));
    gearBtn_->setFocusPolicy(Qt::NoFocus);
    connect(gearBtn_, &QToolButton::clicked, this, &MainWindow::openSettings);
    // A felhasználó (Beállítások → Felhasználók): csak akkor látszik, ha a felhasználónkénti munkaterek be vannak kapcsolva.
    userBtn_ = new QToolButton;
    userBtn_->setObjectName("userBtn");
    userBtn_->setFocusPolicy(Qt::NoFocus);
    userBtn_->setPopupMode(QToolButton::InstantPopup);
    userBtn_->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
    userBtn_->setIconSize(QSize(20, 20));
    userBtn_->setStyleSheet(QStringLiteral("QToolButton#userBtn::menu-indicator { image: none; width: 0; }"));
    {
        auto *um = new QMenu(userBtn_);
        connect(um, &QMenu::aboutToShow, this, [this, um] { fillUserMenu(um); });
        userBtn_->setMenu(um);
    }
    userBtn_->hide();
    tabs->addWidget(userBtn_, 0, Qt::AlignVCenter);
    for (QToolButton *b : {cleanLayoutBtn_, cleanPresenterBtn_, gearBtn_}) {
        b->hide();
        tabs->addSpacing(0);
        tabs->addWidget(b, 0, Qt::AlignVCenter);
    }
    // A fülsor egy rögzített eszköztáron: alatta a dokkolható panelek és a fülek oldalai.
    tabRow->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);
    auto *tabBar = new QToolBar(TR("Fülek"));
    tabBar->setObjectName("tabToolbar");
    tabBar->setMovable(false);
    tabBar->setFloatable(false);
    tabBar->setContextMenuPolicy(Qt::PreventContextMenu);
    tabBar->toggleViewAction()->setVisible(false);
    tabBar->setStyleSheet(QStringLiteral("QToolBar#tabToolbar { border: 0; padding: 0; spacing: 0; margin: 0; }"));
    tabBar->addWidget(tabRow);
    addToolBar(Qt::TopToolBarArea, tabBar);

    auto *body = new QWidget;
    auto *bodyLayout = new QVBoxLayout(body);
    bodyLayout->setContentsMargins(8, 8, 8, 8);
    bodyLayout->setSpacing(8);
    buildDeck();

    library_ = new LibraryPanel(db_);
    library_->setInputDeviceProvider([this] {
        QStringList out;
        for (const eter::DeviceInfo &d : engine_.captureDevices()) out << QString::fromStdString(d.name);
        return out;
    });
    library_->setFooter(buildPflBar());
    connect(library_, &LibraryPanel::addToPlaylist, this, [this](const QVector<int> &ids) { appendItems(ids); });
    connect(library_, &LibraryPanel::message, this, [this](const QString &m) { say(m, 9000); });
    connect(library_, &LibraryPanel::editRequested, this, [this](int id) { openItemEditor(id); });
    connect(library_, &LibraryPanel::scheduleRequested, this, [this](int id) {
        showPage(4);
        eventsPage_->newForItem(id);
    });
    connect(library_, &LibraryPanel::selectionTouched, this, [this] {
        lastSelectionInLibrary_ = true;
        infoFromList_ = false;
        infoRow_ = -1;
        if (info_) info_->selectionChanged();
    });
    connect(library_, &LibraryPanel::infoRequested, this, &MainWindow::toggleInfoWindow);
    connect(library_, &LibraryPanel::previewRequested, this, [this] {
        lastSelectionInLibrary_ = true;
        if (pflActive_) stopPfl();
        togglePfl();
    });

    // A playlist, a hangtár és a cartwall önálló panelek (lásd setupDocks).
    playlistPanel_ = buildPlaylistPanel();
    cartPanel_ = new CartwallPanel(db_, &engine_);
    {
        auto *view = new ViewTabs;
        view->setObjectName("cartView");
        view->setCurrent(2);
        connect(view, &ViewTabs::activated, this, [this](int i) { showRight(i); });
        cartPanel_->setHeaderWidget(view);
    }
    connect(cartPanel_, &CartwallPanel::message, this, [this](const QString &m) { say(m, 8000); });
    connect(cartPanel_, &CartwallPanel::wallsChanged, this, [this] { remoteCartsAge_.invalidate(); });
    connect(library_, &LibraryPanel::viewRequested, this, [this](int v) { showRight(v); });
    schedPage_ = new SchedulerPage(db_, &scheduler_);
    connect(schedPage_, &SchedulerPage::message, this, [this](const QString &m) { say(m, 8000); });
    connect(schedPage_, &SchedulerPage::fixAutoToggled, this, [this](bool on) { setFixAutoEnabled(on, TR("Ütemező beállítások")); });
    connect(schedPage_, &SchedulerPage::fixAutoFollowChanged, this, [this] {
        fixAutoOverride_ = -1;
        storeFixOverride();
        fixAutoSwitched(fixAutoBtn_ && fixAutoBtn_->isChecked());
        syncFixAutoUi();
        updateFixBar();
    });
    connect(schedPage_, &SchedulerPage::generated, this, [this](const GenerateResult &) {
        syncRowsFromDb();
        reconcile();
        refreshTable();
    });
    stack_ = new QStackedWidget;
    stack_->addWidget(new QWidget);    // 0: az Adás – a dokkolt panelek töltik ki (a középső rész ilyenkor rejtve)
    mixPage_ = new MixEditorPage(db_, &engine_);
    connect(mixPage_, &MixEditorPage::message, this, [this](const QString &m) { say(m, 8000); });
    connect(mixPage_, &MixEditorPage::mixSaved, this, &MainWindow::onMixSaved);
    connect(mixPage_, &MixEditorPage::overlayEdited, this, [this](int entryId, bool on, qint64 offsetMs, double duckDb) {
        setRowOverlay(entryId, on, offsetMs, duckDb);
    });
    connect(mixPage_, &MixEditorPage::waveLoaded, this, [this] { if (mini_) updateMini(); });
    connect(mixPage_, &MixEditorPage::previewStarting, this, [this] {
        if (itemEditor_) itemEditor_->releasePreview();
        if (pflActive_) stopPfl();        // egyszerre csak egy előhallgatás szólhat
    });
    // Az Ütemező és a Mix editor: 1920×1080-nál kisebb képernyőn külön ablakban nyílik (mellette látszik az adás),
    // nagyobbon a főablakban, mint a többi oldal. A két oldal a helyének megfelelően kerül az egyikbe vagy a másikba.
    auto host = [](QWidget *page) {
        auto *h = new QWidget;
        auto *l = new QVBoxLayout(h);
        l->setContentsMargins(0, 0, 0, 0);
        l->addWidget(page);
        return h;
    };
    schedHost_ = host(schedPage_);
    mixHost_ = host(mixPage_);
    stack_->addWidget(schedHost_);
    stack_->addWidget(mixHost_);
    schedWindow_ = makePageWindow(schedPage_, TR("Ütemező"), QStringLiteral("window/scheduler"));
    mixWindow_ = makePageWindow(mixPage_, TR("Mix editor"), QStringLiteral("window/mixeditor"));
    plPage_ = new PlaylistEditorPage(db_);
    connect(plPage_, &PlaylistEditorPage::message, this, [this](const QString &m) { say(m, 8000); });
    connect(plPage_, &PlaylistEditorPage::editRequested, this, [this](int id) { openItemEditor(id); });
    connect(plPage_, &PlaylistEditorPage::insertRequested, this, [this](int id) { insertSavedPlaylist(id); });
    {
        // Generált napok: a szerkesztő a főablak soraival dolgozik, így az adás-playlist és a szerkesztő mindig egyezik.
        DayBackend b;
        b.rows = [this](const QDate &date) {
            QVector<DayRow> out;
            const int from = date.toString("yyyyMMdd").toInt() * 100, to = from + 24;
            for (const Row &r : std::as_const(rows_)) {
                if (r.playlistKey < from || r.playlistKey > to || r.parked) continue;
                if (r.state != Row::Pending && r.state != Row::Cued && r.state != Row::Playing) continue;
                DayRow d;
                d.entryId = r.id;
                d.playlistId = r.playlistId;
                d.hour = r.playlistKey % 100;
                d.item = r.item;
                d.lenMs = r.frames > 0 ? runFrames(r.item, r.frames) * 1000 / eter::kRate : r.item.durationMs;
                d.start = r.state == Row::Playing && r.startedAt.isValid() ? r.startedAt : plannedStart_.value(r.id);
                d.lock = r.state == Row::Playing ? 1 : r.state == Row::Cued ? 2 : 0;
                if (r.player >= 0) d.player = QChar('A' + r.player);
                d.manual = !r.scheduled;
                d.fixedAt = r.fixedAt;
                d.programId = r.programId;
                d.held = r.lock;
                d.heldInfo = r.lockInfo;
                out.push_back(d);
            }
            return out;
        };
        // Az óra (playlistId) helye a sorok között: a megadott sor elé, vagy az óra végére.
        auto indexFor = [this](int before, int key) {
            if (before)
                for (int i = 0; i < rows_.size(); ++i)
                    if (rows_[i].id == before) return i;
            int i = int(rows_.size());
            while (i > 0 && rows_[i - 1].playlistKey > key) --i;
            return i;
        };
        b.move = [this, indexFor](const QVector<int> &ids, int before, int playlistId) {
            forcePlaylistId_ = playlistId;
            forcePlaylistKey_ = db_->playlistKeyOf(playlistId);
            moveRows(ids, indexFor(before, forcePlaylistKey_));
            forcePlaylistId_ = forcePlaylistKey_ = 0;
        };
        b.insert = [this, indexFor](const QVector<int> &itemIds, int before, int playlistId) {
            forcePlaylistId_ = playlistId;
            forcePlaylistKey_ = db_->playlistKeyOf(playlistId);
            appendItems(itemIds, indexFor(before, forcePlaylistKey_));
            forcePlaylistId_ = forcePlaylistKey_ = 0;
        };
        b.remove = [this](const QVector<int> &ids) {
            PlaylistUndo undo(this, TR("törlés"));
            removeRows(ids);
        };
        b.generate = [this](const QVector<QDateTime> &hours, bool replace) {
            const GenerateResult r = scheduler_.generateHours(hours, eter::now(), replace);
            syncRowsFromDb();
            reconcile();
            refreshTable();
            return PlaylistEditorPage::generatedText(r);
        };
        b.copyHour = [this](int playlistId) { return copyHour(playlistId); };
        b.pasteHour = [this](int playlistId, bool replace) { return pasteHour(playlistId, replace); };
        b.clearHour = [this](int playlistId) { return clearHour(playlistId); };
        b.programs = [this](const QDate &date) {
            QVector<DayProgram> out;
            const QDateTime from = eter::dayStart(date), to = eter::dayStart(date.addDays(1));
            for (const Program &p : std::as_const(programs_)) {
                const QDateTime s = eter::local(p.startAt), e = eter::local(p.endAt);
                if (s < to && e > from) out.push_back({p.id, p.name, s, e, db_->asideCount(p.id), p.status == QLatin1String("running")});
            }
            return out;
        };
        b.programEdit = [this](int id, const QDate &date) { openProgramDialog(id, date); };
        b.programAside = [this](int id) { showProgramAside(id); };
        b.programRestore = [this](int id) { restoreProgram(id); };
        b.programEnd = [this](int id) { askEndProgram(id); };
        b.reserve = [this](int playlistId, bool on) {
            db_->setHourReserved(playlistId, on ? -1 : 0);
            say(on ? TR("Az óra foglalt: az ütemező nem készíti el.") : TR("Az óra foglalása törölve; a következő generáláskor elkészül."), 8000);
        };
        b.lockHours = [this](const QVector<int> &playlistIds, bool on) {
            if (on) openLockDialog({}, playlistIds.value(0), {});
            else askUnlock(playlistIds);
        };
        b.lockDay = [this](const QDate &date, bool on) {
            if (on) openLockDialog({}, 0, date);
            else askUnlock(dayPlaylists(date));
        };
        b.lockRows = [this](const QVector<int> &ids, bool on) {
            if (on) openLockDialog(ids, 0, {});
            else lockRows(ids, 0, {});
        };
        b.versions = [this](const QDate &date) { openVersionsDialog(date); };
        b.importLog = [this](const QDate &date) { openLogImport(date); };
        dayOps_ = std::make_unique<DayBackend>(b);        // a távoli szerkesztők ugyanezeket hívják (MainWindowSchedule.cpp)
        plPage_->setDayBackend(b);
    }
    stack_->addWidget(plPage_);
    eventsPage_ = new TimedEventsPage(db_);
    connect(eventsPage_, &TimedEventsPage::message, this, [this](const QString &m) { say(m, 8000); });
    stack_->addWidget(eventsPage_);
    mixdownPage_ = new MixdownPage(db_, &engine_);
    connect(mixdownPage_, &MixdownPage::message, this, [this](const QString &m) { say(m, 10000); });
    connect(mixdownPage_, &MixdownPage::previewStarting, this, [this] {
        if (pflActive_) stopPfl();
        if (mixPage_) mixPage_->stopPreview();
        if (itemEditor_) itemEditor_->releasePreview();
    });
    stack_->addWidget(mixdownPage_);   // 5
    streamPage_ = new StreamPage(streams_, &engine_);
    connect(streamPage_, &StreamPage::message, this, [this](const QString &m) { say(m, 8000); });
    stack_->addWidget(streamPage_);    // 6
    adsPage_ = new AdsPage(db_);
    connect(db_, &Database::adsChanged, adsPage_, &AdsPage::changedElsewhere);
    connect(adsPage_, &AdsPage::message, this, [this](const QString &m) { say(m, 8000); });
    connect(adsPage_, &AdsPage::regenerateRequested, this, [this] { if (schedPage_) schedPage_->generateDialog(); });
    connect(adsPage_, &AdsPage::blockActivated, this, &MainWindow::jumpToBlock);
    stack_->addWidget(adsPage_);       // 7
    buildSystemPage();
    stack_->addWidget(systemPage_);    // 8
    buildProductionPage();
    setupTransfer();
    stack_->addWidget(prodPage_);      // 9
    updateProductionOutput();
    connect(streams_, &StreamManager::statusChanged, this, &MainWindow::updateStreamBadge);
    connect(streams_, &StreamManager::encoderDown, this, [this](const QString &name, const QString &reason) {
        sayWarning(QStringLiteral("Stream"), TR("STREAM KIESETT: %1. %2").arg(name, reason), 0);
        if (webhooks_)
            webhooks_->fire(Webhooks::StreamDown, {{"event", Webhooks::eventKey(Webhooks::StreamDown)}, {"time", eter::isoWall(eter::wallNow())},
                                                   {"stream", name}, {"reason", reason}}, QString(), TR("stream kiesett: %1").arg(name));
    });
    connect(streams_, &StreamManager::encoderUp, this, [this](const QString &name) {
        elog::info(QStringLiteral("Stream"), TR("Újra ad: %1").arg(name));
        say(TR("A stream újra ad: %1").arg(name), 15000);
        if (webhooks_)
            webhooks_->fire(Webhooks::StreamUp, {{"event", Webhooks::eventKey(Webhooks::StreamUp)}, {"time", eter::isoWall(eter::wallNow())},
                                                 {"stream", name}, {"reason", QString()}}, QString(), TR("stream helyreállt: %1").arg(name));
    });
    connect(streams_, &StreamManager::listChanged, this, [this] {
        updateStreamBadge();
        updateProgramTap();
        syncStreamInputs();
        updateNowPlaying();
    });
    events_ = db_->timedEvents();
    connect(db_, &Database::timedEventsChanged, this, [this] { events_ = db_->timedEvents(); });
    bodyLayout->addWidget(logBar_);
    bodyLayout->addWidget(stack_, 1);
    lastLogPage_ = QSettings().value(QStringLiteral("ui/lastLogPage"), 3).toInt() == 1 ? 1 : 3;
    root->addWidget(body, 1);
    // A legutóbb nyitva hagyott külön ablakok újra megnyílnak (a főablak megjelenése után).
    QTimer::singleShot(0, this, [this] {
        if (!separatePageWindows()) return;
        if (QSettings().value("window/schedulerOpen", false).toBool()) showPage(1);
        if (QSettings().value("window/mixeditorOpen", false).toBool()) showPage(2);
        raise();                  // az adás ablaka legyen elöl
        activateWindow();
    });
    setCentralWidget(central);
    central_ = central;
    setupDocks();
    showPage(0);
    applyTabOrder();
    applyTabVisibility();
    showRight(db_->setting("right_view", db_->setting("left_view", "0") == QLatin1String("1") ? "2" : "0").toInt());
    countdown_ = new CountdownOverlay(this);        // az utolsó 10 másodperc; csak kijelzés, nem kattintható

    dbStatus_ = new QLabel;
    statusBar()->addPermanentWidget(dbStatus_);
    sqlStatus_ = new QLabel;
    sqlStatus_->hide();
    statusBar()->addPermanentWidget(sqlStatus_);
    extStatus_ = new QToolButton;
    extStatus_->setObjectName("statusLink");
    extStatus_->setAutoRaise(true);
    extStatus_->setFocusPolicy(Qt::NoFocus);
    extStatus_->hide();
    connect(extStatus_, &QToolButton::clicked, this, [this] { openSettingsPage(TR("Külső playlistek")); });
    statusBar()->addPermanentWidget(extStatus_);
    shiftStatus_ = new QLabel;                  // közelgő óraátállítás
    shiftStatus_->setObjectName("shiftStatus");
    shiftStatus_->setStyleSheet(QStringLiteral("color: %1;").arg(theme::amberSoft.name()));
    shiftStatus_->hide();
    statusBar()->addPermanentWidget(shiftStatus_);
    schedStatus_ = new QLabel;
    statusBar()->addPermanentWidget(schedStatus_);
    audioStatus_ = new QLabel;
    statusBar()->addPermanentWidget(audioStatus_);
    loggerStatus_ = new QLabel;
    loggerStatus_->hide();
    statusBar()->addPermanentWidget(loggerStatus_);
    statusBar()->setSizeGripEnabled(false);
    setupRemoteControl();
    setupRemoteMic();
    setupRemoteVt();
    applyNumberFormat();
    connect(db_, &Database::itemsChanged, this, &MainWindow::refreshRowNumbers);
    connect(db_, &Database::itemsChanged, this, &MainWindow::expectVersions);
    {
        auto *t = new QTimer(this);                      // a dátum és a napszak magától is változtat a várhatón
        connect(t, &QTimer::timeout, this, &MainWindow::expectVersions);
        t->start(60000);
    }
    connect(db_, &Database::itemsChanged, this, &MainWindow::updateDbStatus);
    // A hangtárban módosított elemek (cím, előadó, kis- és nagybetű, cue-in …) a playlist soraiban is frissülnek.
    // Gyűjtve: egy sorozatnyi módosítás (például tömeges javítás vagy a háttérelemzés) egyszer frissít.
    rowItemsTimer_ = new QTimer(this);
    rowItemsTimer_->setSingleShot(true);
    rowItemsTimer_->setInterval(400);
    connect(rowItemsTimer_, &QTimer::timeout, this, &MainWindow::refreshRowItems);
    connect(db_, &Database::itemsChanged, rowItemsTimer_, qOverload<>(&QTimer::start));
    connect(db_, &Database::itemsUpdated, rowItemsTimer_, qOverload<>(&QTimer::start));
    updateDbStatus();
}

QWidget *MainWindow::buildDeck()
{
    auto *deck = new QWidget;
    auto *row = new QHBoxLayout(deck);
    row->setContentsMargins(0, 0, 0, 0);
    row->setSpacing(8);

    // Egyszerre egy lejátszó látszik (az adásban lévő); alatta a sáv mutatja mindhárom állapotát.
    auto *deckLeft = new QWidget;
    auto *dl = new QVBoxLayout(deckLeft);
    dl->setContentsMargins(0, 0, 0, 0);
    dl->setSpacing(6);
    playerStack_ = new QStackedWidget;
    strip_ = new PlayerStrip;
    Q_UNUSED(dl);
    Q_UNUSED(deckLeft);
    connect(strip_, &PlayerStrip::tileClicked, this, [this](int i) {
        pinnedPlayer_ = i;
        pinnedOnAir_ = -2;
        pinnedAt_ = QDateTime::currentMSecsSinceEpoch();
        updatePlayerView();
    });
    for (int i = 0; i < kPlayers; ++i) {
        auto *p = new PlayerWidget(&engine_, playerChannel(i));
        players_[i] = p;
        playerStack_->addWidget(p);
        connect(p, &PlayerWidget::finished, this, [this, i] { onPlayerFinished(i); });
        connect(p, &PlayerWidget::ejecting, this, [this, i] { markEjected(i); });
        connect(p, &PlayerWidget::ejected, this, [this, i] { onPlayerEjected(i); });
        connect(p, &PlayerWidget::stateChanged, this, [this] { syncRowStates(); });
        connect(p, &PlayerWidget::scanned, this, [this, i](qint64 total) {
            if (Row *r = rowById(players_[i]->rowId); r && !players_[i]->isStream() && total < eter::kRate / 10) {
                // A fájl megnyílt, de nincs benne lejátszható hang (sérült): a sor kimarad, az elem kikapcsol.
                const int item = r->item.id, rowId = r->id;
                const QString title = r->item.title;
                if (!players_[i]->isPlaying()) {
                    r->state = Row::Failed;           // előbb a sor zárul, utána ürül a lejátszó
                    r->player = -1;
                    db_->setEntryStatus(rowId, "skipped");
                    players_[i]->eject();
                }
                disableBrokenItem(item, title, TR("sérült fájl: nincs benne lejátszható hang"));
                reconcile();
                refreshTable();
                return;
            }
            if (Row *r = rowById(players_[i]->rowId)) {
                // Az eleji csend levágása (Beállítások → Mix): a hullámkép elkészültével a kezdőpont az első hangra áll.
                if (r->state == Row::Cued && !players_[i]->isPlaying() && players_[i]->position() <= players_[i]->cueFrame())
                    players_[i]->cueTo(startFrameFor(*r, i));
                r->frames = total;
                r->item.durationMs = total * 1000 / eter::kRate;
                db_->setItemDuration(r->item.id, r->item.durationMs);
                if (players_[i]->mixOutFrame() >= 0) {
                    r->item.mixOutMs = players_[i]->mixOutFrame() * 1000 / eter::kRate;
                    db_->setItemAutoMix(r->item.id, r->item.mixOutMs);
                }
                refreshTable();
            }
        });
        connect(p, &PlayerWidget::itemsDropped, this, [this, i](const QVector<int> &ids) {
            if (ids.isEmpty()) return;
            if (!onProgramBus(i)) return loadTrial(db_->item(ids.first()), i);
            const int before = rows_.size();
            ++lockPass_;                                      // egyenesen a lejátszóba: élő művelet
            appendItems(ids);
            --lockPass_;
            if (rows_.size() > before) loadRowInto(rows_[before].id, i);
        });
        connect(p, &PlayerWidget::filesDropped, this, [this, i](const QStringList &paths) {
            library_->importPaths(paths, [this, i](const QVector<int> &ids) {
                if (ids.isEmpty()) return;
                if (!onProgramBus(i)) return loadTrial(db_->item(ids.first()), i);
                const int before = rows_.size();
                ++lockPass_;
                appendItems(ids);
                --lockPass_;
                if (rows_.size() > before) loadRowInto(rows_[before].id, i);
            });
        });
    }

    // Adásvezérlés
    auto *ctl = makePanel();
    ctl->setMinimumWidth(180);
    auto *cl = new QVBoxLayout(ctl);
    cl->setContentsMargins(12, 10, 12, 10);
    cl->setSpacing(8);
    auto *ctlCaption = new QLabel(TR("ADÁSVEZÉRLÉS"));
    ctlCaption->setObjectName("caption");
    ctlCaption->hide();                 // a panel fejléce már mutatja a nevét
    nextBtn_ = new QPushButton(TR("Következő\nJobb Ctrl"));
    nextBtn_->setObjectName("nextButton");
    nextBtn_->setProperty("accent", true);
    nextBtn_->setFocusPolicy(Qt::NoFocus);
    nextBtn_->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
    nextBtn_->setToolTip(TR("Elindítja a készenlétben álló lejátszót, a szólót kiúsztatja"));
    nextBtn_->setMinimumHeight(70);
    auto *stopBtn = new QPushButton(TR("Stop"));
    stopBtn->setObjectName("allStopButton");
    stopBtn->setProperty("danger", true);
    stopBtn->setProperty("tall", true);
    stopBtn->setFocusPolicy(Qt::NoFocus);
    stopBtn->setToolTip(TR("Mindhárom lejátszót azonnal megállítja"));
    cl->addWidget(ctlCaption);
    cl->addWidget(nextBtn_, 1);
    fadeGoBtn_ = new QPushButton(TR("FADE + GO"));
    fadeGoBtn_->setObjectName("fadeGoButton");
    fadeGoBtn_->setFocusPolicy(Qt::NoFocus);
    fadeGoBtn_->setProperty("tall", true);
    fadeGoBtn_->setToolTip(TR("A szóló elem kiúszik, és amikor elhalkult, indul a következő (nincs egymásra szólás)"));
    connect(fadeGoBtn_, &QPushButton::clicked, this, &MainWindow::fadeAndGo);
    endBtn_ = new QPushButton(TR("END"));
    endBtn_->setObjectName("endButton");
    endBtn_->setCheckable(true);
    endBtn_->setFocusPolicy(Qt::NoFocus);
    endBtn_->setProperty("tall", true);
    endBtn_->setToolTip(TR("A szóló elem végigszól, utána a lejátszás megáll; újabb kattintás visszavonja"));
    connect(endBtn_, &QPushButton::clicked, this, &MainWindow::toggleEndAfter);
    auto *goRow = new QHBoxLayout;
    goRow->setSpacing(8);
    goRow->addWidget(fadeGoBtn_, 1);
    goRow->addWidget(endBtn_, 1);
    cl->addLayout(goRow);
    // Mikrofon (ON AIR) gomb a Stop mellett (Beállítások → Mikrofon): jelez (webhook, napló) és halkítja a zenét.
    micBtn_ = new QPushButton;
    micBtn_->setObjectName("micButton");
    micBtn_->setCheckable(true);
    micBtn_->setProperty("tall", true);
    micBtn_->setFocusPolicy(Qt::NoFocus);
    connect(micBtn_, &QPushButton::clicked, this, [this] { toggleMic(); });
    auto *ctlRow = new QHBoxLayout;
    ctlRow->setSpacing(8);
    ctlRow->addWidget(micBtn_, 1);
    ctlRow->addWidget(stopBtn, 1);
    cl->addLayout(ctlRow);
    ctlLayout_ = cl;
    connect(nextBtn_, &QPushButton::clicked, this, &MainWindow::next);
    connect(stopBtn, &QPushButton::clicked, this, &MainWindow::stopAll);
    ctlPanel_ = ctl;

    // Óra és szint
    auto *clk = makePanel();
    clk->setMinimumWidth(200);
    auto *kl = new QVBoxLayout(clk);
    kl->setContentsMargins(12, 10, 12, 10);
    kl->setSpacing(4);
    clock_ = new QLabel;
    clock_->setObjectName("clock");
    date_ = new QLabel;
    date_->setObjectName("small");
    // Felül az óra, alatta egy sorban a dátum és az óra végéig hátralévő idő, a panel többi része a mini mixer.
    auto *dateRow = new QHBoxLayout;
    toHour_ = new QLabel;
    toHour_->setObjectName("mono");
    toHour_->setToolTip(TR("Az óra végéig hátralévő idő"));
    dateRow->addWidget(date_);
    dateRow->addStretch(1);
    dateRow->addWidget(toHour_);
    masterDb_ = new QLabel(clk);   // a régi „Lejátszók” szintmérő: a mixer „KI” csatornája vette át (rejtve marad)
    masterDb_->hide();
    master_ = new MeterWidget(8);
    master_->setParent(clk);
    master_->hide();
    mixer_ = new ChannelMixer;
    mixer_->setObjectName("channelMixer");
    mixer_->confirmMute = [this](int strip) {
        // Az adásban szóló lejátszó vagy a fő kimenet némítása előtt rákérdez.
        const bool onAirStrip = strip <= ChannelMixer::C && strip == onAirPlayer() && players_[strip]->isPlaying();
        const bool out = strip == ChannelMixer::Out && anythingPlaying();
        if (!onAirStrip && !out) return true;
        return QMessageBox::question(this, TR("Némítás"),
                                     out ? TR("A fő kimenet némításával az adás elnémul. Biztosan?")
                                         : TR("Az adásban szóló lejátszót némítod – az adás elnémul. Biztosan?"))
               == QMessageBox::Yes;
    };
    connect(mixer_, &ChannelMixer::changed, this, &MainWindow::applyMixerGains);
    connect(mixer_, &ChannelMixer::busClicked, this, &MainWindow::toggleBus);
    // Felül az óra (digitális vagy stúdióóra) és mellette – széles panelen – vagy alatta az állomásazonosító (hívójel és
    // üzemállapot); a dátum sora az óra alatt vagy fölött (Beállítások → Óra).
    studio_ = new StudioClock;
    auto *clockCol = new QVBoxLayout;
    clockCol->setContentsMargins(0, 0, 0, 0);
    clockCol->setSpacing(4);
    clockCol->addWidget(clock_);
    clockCol->addWidget(studio_, 10);
    clockNote_ = new QLabel;                    // a gép saját ideje, ha eltér; óraátállításkor az ismétlődő óra magyarázata
    clockNote_->setObjectName("small");
    clockNote_->setWordWrap(true);
    clockNote_->hide();
    clockCol->addWidget(clockNote_);
    station_ = new QFrame;
    station_->setObjectName("stationId");
    station_->setAttribute(Qt::WA_StyledBackground);
    auto *stl = new QVBoxLayout(station_);
    stl->setContentsMargins(12, 8, 12, 8);
    stl->setSpacing(2);
    stationName_ = new QLabel;
    stationName_->setObjectName("stationName");
    stationName_->setAlignment(Qt::AlignCenter);
    stationName_->installEventFilter(this);                 // dupla kattintás: az állomások
    stationStatus_ = new QLabel;
    stationStatus_->setObjectName("stationStatus");
    stationStatus_->setAlignment(Qt::AlignCenter);
    stl->addWidget(stationName_);
    stl->addWidget(stationStatus_);
    station_->hide();
    clockTop_ = new QBoxLayout(QBoxLayout::LeftToRight);
    clockTop_->setContentsMargins(0, 0, 0, 0);
    clockTop_->setSpacing(10);
    clockTop_->addLayout(clockCol, 1);
    clockTop_->addWidget(station_, 0);
    dateRowW_ = new QWidget;
    dateRow->setContentsMargins(0, 0, 0, 0);
    dateRowW_->setLayout(dateRow);
    kl->addLayout(clockTop_, 10);
    kl->addWidget(dateRowW_);
    airProgress_ = new AirProgress;          // „Elem” és „Blokk” folyamatjelző a hívójel alatt
    kl->addWidget(airProgress_);
    clk->installEventFilter(this);
    micBadge_ = new QLabel;
    micBadge_->setObjectName("micBadge");
    micBadge_->setStyleSheet(QStringLiteral("QLabel { background: #e5484d; color: #ffffff; font-weight: 600; letter-spacing: 1px;"
                                            " padding: 3px 9px; }"));
    micBadge_->hide();
    kl->addWidget(micBadge_, 0, Qt::AlignLeft);
    kl->addStretch(1);
    clockPanel_ = clk;
    // A keverő külön panel (a lejátszók, a voice track, a cartwall és a kimenet szintje).
    auto *mix = makePanel();
    auto *mxl = new QVBoxLayout(mix);
    mxl->setContentsMargins(8, 6, 8, 6);
    mxl->addWidget(mixer_, 1);
    busMeters_ = new BusMeters;
    busMeters_->hide();
    mxl->addWidget(busMeters_);
    // Letisztult nézetben a keverő tömör (csak a jelszintek); ezzel a gombbal nyílik ki a teljes keverő.
    mixerToggle_ = new QToolButton;
    mixerToggle_->setObjectName("mixerToggle");
    mixerToggle_->setText(TR("Keverő ▸"));
    mixerToggle_->setToolTip(TR("A teljes keverő (faderek, némítás) kinyitása vagy összecsukása"));
    mixerToggle_->setFocusPolicy(Qt::NoFocus);
    mixerToggle_->setAutoRaise(true);
    mixerToggle_->hide();
    connect(mixerToggle_, &QToolButton::clicked, this, [this] {
        const bool expand = mixer_->compact();
        mixer_->setCompact(!expand);
        mixerToggle_->setText(expand ? TR("◂ Tömör keverő") : TR("Keverő ▸"));
        forgetDockRef();
        if (QDockWidget *d = docks_.value(QStringLiteral("mixer")))
            resizeDocks({d}, {expand ? 240 : 130}, Qt::Horizontal);
    });
    mxl->addWidget(mixerToggle_, 0, Qt::AlignHCenter);
    mixerPanel_ = mix;
    Q_UNUSED(row);
    deck->deleteLater();
    return nullptr;
}

// A lapok (fülek) listája a Beállítások → Lapok oldalhoz: kulcs, felirat. A „Beállítások” fül elrejtése után is
// elérhető az Eszközök → Beállítások menüből (Ctrl+,).
QVector<std::pair<QString, QString>> MainWindow::tabList()
{
    return {{"live", TR("Vezérlőterem")},  {"scheduler", TR("Ütemező")},  {"mix", TR("Mix editor")},
            {"playlists", TR("Playlist szerkesztő")}, {"mixdown", TR("Mixdown")}, {"stream", TR("Stream")},
            {"events", TR("Időzítések")}, {"ads", TR("Reklám")}, {"production", TR("Produkció")}, {"system", TR("Rendszer")},
            {"settings", TR("Beállítások")}};
}

QStringList MainWindow::hiddenTabs()
{
    return QSettings().value("ui/hiddenTabs").toStringList();
}

void MainWindow::setHiddenTabs(const QStringList &keys)
{
    QSettings().setValue("ui/hiddenTabs", keys);
}

// A rejtett lap gombja eltűnik; a lap a háttérben tovább működik (például az időzítések lefutnak). Ha éppen az
// látszott, az Adás lap jön elő.
bool MainWindow::playerStripVisible()
{
    return QSettings().value(QStringLiteral("ui/playerStrip"), true).toBool();
}

void MainWindow::setPlayerStripVisible(bool on)
{
    QSettings().setValue(QStringLiteral("ui/playerStrip"), on);
    if (QDockWidget *d = docks_.value(QStringLiteral("strip"))) d->setVisible(on);
}

void MainWindow::applyTabVisibility()
{
    const QStringList hidden = hiddenTabs();
    tabSched_->setVisible(!hidden.contains(QLatin1String("scheduler")));
    tabPl_->setVisible(!hidden.contains(QLatin1String("playlists")));
    fitTabs();
    if (hidden.contains(QLatin1String("scheduler")) && schedWindow_) schedWindow_->hide();
    if (hidden.contains(QLatin1String("mix")) && mixWindow_) mixWindow_->hide();
    static const char *pageKeys[] = {"live", "scheduler", "mix", "playlists", "events", "mixdown", "stream", "ads", "system", "production"};
    const int cur = stack_ ? stack_->currentIndex() : 0;
    if (cur > 0 && cur < 10 && hidden.contains(QLatin1String(pageKeys[cur]))) showPage(0);
}

void MainWindow::refreshPlayersArtistInfo()
{
    for (PlayerWidget *p : players_) p->refreshArtistInfo();
    // Bekapcsoláskor a már betöltött elemek előadói is sorra kerülnek.
    if (artistInfo_)
        for (PlayerWidget *p : players_)
            if (p->rowId >= 0)
                if (const Row *r = rowById(p->rowId)) artistInfo_->requestForPlayer(r->item.id);
}

void MainWindow::setServerSync(ServerSync *sync)
{
    sync_ = sync;
    if (!sync_) return;
    auto update = [this] {
        const ServerSync::State st = sync_->state();
        sqlStatus_->setVisible(st != ServerSync::Off);
        const bool bad = st == ServerSync::Offline || st == ServerSync::LostLock || st == ServerSync::Failed;
        sqlStatus_->setText(bad ? TR("SQL szerver: nem ír") : st == ServerSync::Online ? TR("SQL szerver: rendben") : TR("SQL szerver: …"));
        sqlStatus_->setStyleSheet(bad ? QStringLiteral("color: #ff8f85;") : QString());
        sqlStatus_->setToolTip(TR("SQL szerver: %1").arg(sync_->statusText()));
    };
    connect(sync_, &ServerSync::statusChanged, this, update);
    // Külső eszköz által a szerveren végzett változások átvétele után a felület is frissül.
    connect(sync_, &ServerSync::externalChanges, this, [this](const QStringList &tables, int) { applyExternalChanges(tables, {}, true); });
    update();
}

void MainWindow::changeEvent(QEvent *e)
{
    if (e->type() == QEvent::StyleChange) {
        // A színséma váltásakor a kódban rajzolt ikonok is az új színekkel készülnek.
        if (pflBtn_ && !pflBtn_->property("pflOn").toBool()) pflBtn_->setIcon(theme::icon(theme::Icon::Play, theme::text));
    }
    QMainWindow::changeEvent(e);
}

// A jobb oldali panel: 0 hangtár, 1 lejátszott elemek, 2 cartwall.
void MainWindow::showRight(int view)
{
    view = std::clamp(view, 0, 2);
    // A hangtár és a cartwall külön panel: a kért panel előre kerül (ha fülcsoportban vannak, az lesz a látható fül).
    if (view == 2) {
        if (auto *c = cartPanel_->findChild<ViewTabs *>("cartView")) c->setCurrent(2);
        if (QDockWidget *d = docks_.value(QStringLiteral("cart"))) {
            d->show();
            d->raise();
        }
    } else {
        library_->setView(view);
        if (QDockWidget *d = docks_.value(QStringLiteral("library"))) {
            d->show();
            d->raise();
        }
    }
    if (db_->setting("right_view", "0").toInt() != view) db_->setSetting("right_view", QString::number(view));
}

QWidget *MainWindow::buildPlaylistPanel()
{
    auto *panel = makePanel();
    auto *v = new QVBoxLayout(panel);
    v->setContentsMargins(1, 1, 1, 1);
    v->setSpacing(0);

    auto *head = new QFrame;
    head->setObjectName("playlistHead");
    // Sortörő: keskeny panelen a gombok a következő sorba kerülnek (nem vágódnak le a jobb szélen).
    auto *h = new FlowLayout(head);
    h->setContentsMargins(10, 8, 10, 8);
    h->setSpacing(6);
    auto *title = new QLabel(TR("Playlist"));
    title->setObjectName("panelTitle");
    title->hide();                      // a panel fejléce már mutatja a nevét
    // Egységes, felirat nélküli ikonos gombok; a leírás a buborékban.
    auto mk = [](plbar::Tool tool, const QString &name, const QString &tip, const char *color = nullptr) {
        auto *b = new QPushButton;
        plbar::makeTool(b, plbar::toolIcon(tool, color), name, tip);
        return b;
    };
    for (int i = 0; i < kPlayers; ++i) {
        toPlayer_[i] = new QPushButton;
        plbar::makeTool(toPlayer_[i], plbar::toolIcon(plbar::Tool::ToPlayer, nullptr, i), TR("Betöltés a(z) %1 lejátszóba").arg(playerLetter(i)),
                        TR("A kijelölt sor betöltése a(z) %1 lejátszóba").arg(playerLetter(i)));
        connect(toPlayer_[i], &QPushButton::clicked, this, [this, i] { loadRowInto(selectedRowId(), i); });
    }
    auto *home = mk(plbar::Tool::Home, TR("Adásban"), TR("Vissza az adásban lévő elemhez (Home)"));
    home->setObjectName("playlistHome");
    Access::free(home);
    connect(home, &QPushButton::clicked, this, &MainWindow::jumpToPlaying);
    auto *del = mk(plbar::Tool::Delete, TR("Törlés"), TR("A kijelölt sor törlése a playlistből (Delete)"));
    auto *clear = mk(plbar::Tool::Clear, TR("Lista ürítése"), TR("Minden, ami nem szól éppen, kikerül a playlistből"));
    // Mentett playlist beillesztése blokként
    auto *plBtn = mk(plbar::Tool::Insert, TR("Playlist beillesztése"),
                     TR("Mentett playlist beillesztése blokként (a Playlist szerkesztőben készíthető)"));
    plBtn->setObjectName("playlistInsert");
    auto *plMenu = new QMenu(plBtn);
    plBtn->setMenu(plMenu);
    connect(plMenu, &QMenu::aboutToShow, this, [this, plMenu] {
        plMenu->clear();
        const QVector<SavedPlaylist> lists = db_->savedPlaylists();
        QString category;
        for (const SavedPlaylist &p : lists) {
            if (p.categoryName != category) {
                category = p.categoryName;
                plMenu->addSection(category);
            }
            plMenu->addAction(swatchIcon(QColor(p.color)),
                              TR("%1   (%2 elem · %3)").arg(p.name).arg(p.count).arg(formatMs(p.durationMs)), this,
                              [this, id = p.id] { insertSavedPlaylist(id); });
        }
        if (lists.isEmpty()) plMenu->addAction(TR("Még nincs mentett playlist"))->setEnabled(false);
        plMenu->addSeparator();
        plMenu->addAction(TR("Playlist szerkesztő megnyitása…"), this, [this] { showPage(3); });
    });
    auto *vtBtn = mk(plbar::Tool::Mic, TR("Voice track"), TR("Gyors voice track: felvétel, név, beillesztés a playlistbe (Ctrl+R)"));
    vtBtn->setObjectName("quickVtButton");
    connect(vtBtn, &QPushButton::clicked, this, [this] { openQuickVt(); });
    vtInboxBtn_ = mk(plbar::Tool::Inbox, TR("Voice trackek"), TR("Beérkezett voice trackek, amelyek jóváhagyásra várnak"), "#ffc34d");
    vtInboxBtn_->setObjectName("vtInboxButton");
    Access::free(vtInboxBtn_);                          // megnézni bárki megnézheti; a jóváhagyás joga az ablakban
    vtInboxBtn_->hide();
    connect(vtInboxBtn_, &QPushButton::clicked, this, [this] { openVtInbox(); });
    h->addWidget(title);
    // Nézetváltó: normál, tömör, kártya (a választás megmarad).
    playlistView_ = storedPlaylistView();
    plFont_ = playlistFontFamily();
    plPx_ = playlistFontPx();
    {
        // A három nézet gombja ugyanolyan, mint a többi; az aktív kiemelt hátterű.
        auto *grp = new QWidget;
        grp->setObjectName("playlistViewSwitch");
        uic::tag(grp, "playlist.view", TR("Nézetváltó (normál, tömör, kártya)"), uic::groupPlaylist(), uic::SimpleHidden);
        auto *gl = new QHBoxLayout(grp);
        gl->setContentsMargins(0, 0, 4, 0);
        gl->setSpacing(6);
        const QString names[3] = {TR("Normál"), TR("Tömör"), TR("Kártya")};
        const QString tips[3] = {TR("Normál nézet: kezdési idő, típusikon, hossz, állapot"),
                                 TR("Tömör nézet: egysoros, kb. kétszer annyi elem látszik"),
                                 TR("Kártya nézet: nagy cím, színsáv, idősáv; messziről is jól olvasható")};
        for (int k = 0; k < 3; ++k) {
            auto *b = new QPushButton;
            b->setCheckable(true);
            b->setChecked(k == playlistView_);
            const plbar::Tool icons[3] = {plbar::Tool::ViewNormal, plbar::Tool::ViewCompact, plbar::Tool::ViewCards};
            plbar::makeTool(b, plbar::toolIcon(icons[k]), names[k], tips[k]);
            b->setAccessibleName(TR("Playlist-nézet: %1").arg(names[k]));
            connect(b, &QPushButton::clicked, this, [this, k] { setPlaylistView(k); });
            viewBtn_[k] = b;
            gl->addWidget(b);
        }
        h->addWidget(grp);
    }
    {
        auto *refresh = mk(plbar::Tool::Refresh, TR("Frissítés"), TR("A playlist újraolvasása az adatbázisból: reklámblokkok, külső szerkesztés, a hangtárban módosított elemek"));
        refresh->setObjectName("playlistRefresh");
        refresh->setAccessibleName(TR("Playlist frissítése"));
        connect(refresh, &QPushButton::clicked, this, [this] { refreshPlaylistFromDb(); });
        h->addWidget(refresh);
    }
    {
        // A fix pontok automatikus igazításának főkapcsolója (tartós; a menüben, MIDI-ről és távolról is).
        fixAutoBtn_ = mk(plbar::Tool::AutoOff, TR("Automatikus igazítás"), QString());
        fixAutoBtn_->setObjectName("fixAutoButton");
        fixAutoBtn_->setCheckable(true);
        connect(fixAutoBtn_, &QPushButton::toggled, this, [this](bool on) { setFixAutoEnabled(on, TR("playlist gomb")); });
        h->addWidget(fixAutoBtn_);
    }
    emergencyBtn_ = mk(plbar::Tool::Emergency, TR("Vészhelyzet…"), TR("Vészhelyzet jelzése, vagy a vészhelyzeti műsor indítása"), "#ff8f85");
    emergencyBtn_->setObjectName("emergencyButton");
    connect(emergencyBtn_, &QPushButton::clicked, this, &MainWindow::openEmergencyMenu);
    h->addWidget(home);
    h->addWidget(vtBtn);
    h->addWidget(vtInboxBtn_);
    h->addWidget(plBtn);
    for (QPushButton *b : toPlayer_) h->addWidget(b);
    h->addWidget(del);
    h->addWidget(clear);
    // Letisztult nézetben a Törlés és a Lista ürítése a ⋯ menüben (a Delete és a jobb gomb ugyanúgy működik).
    plDel_ = del;
    plClear_ = clear;
    plMore_ = mk(plbar::Tool::More, TR("További műveletek"), TR("További műveletek: törlés, lista ürítése"));
    {
        auto *more = new QMenu(plMore_);
        more->addAction(TR("Törlés"), QKeySequence(Qt::Key_Delete), this, &MainWindow::removeSelected);
        more->addAction(TR("Lista ürítése…"), this, [this] { clearList(); });
        plMore_->setMenu(more);
    }
    plMore_->hide();
    h->addWidget(plMore_);
    // A vészhelyzet gombja mindig a sor jobb szélén, a többitől elkülönítve.
    auto *headRow = new QWidget;
    auto *hr = new QHBoxLayout(headRow);
    hr->setContentsMargins(0, 0, 10, 0);
    hr->setSpacing(6);
    hr->addWidget(head, 1);
    hr->addWidget(emergencyBtn_, 0, Qt::AlignVCenter);
    v->addWidget(headRow);
    hourBar_ = new plbar::HourBar;
    connect(hourBar_, &plbar::HourBar::jumpRequested, this, &MainWindow::jumpToHour);
    v->addWidget(hourBar_);

    // A következő fix időpont: mennyit késik vagy siet hozzá a playlist (csak ha számít).
    fixBar_ = new QFrame;
    fixBar_->setObjectName("fixBar");
    auto *fb = new QHBoxLayout(fixBar_);
    fb->setContentsMargins(12, 3, 6, 3);
    fixText_ = new QLabel;
    fixText_->setTextFormat(Qt::RichText);
    fixText_->setWordWrap(false);
    fixText_->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);   // a hosszú szöveg nem méretezi át az ablakot
    fixBtn_ = mk(plbar::Tool::Adjust, TR("Igazítás…"), TR("Kitöltés vagy rövidítés, hogy a fix idejű elem pontosan induljon"));
    fixOnBtn_ = mk(plbar::Tool::Power, TR("Bekapcsolás"), TR("Az automatikus igazítás visszakapcsolása"));
    fixOnBtn_->hide();
    connect(fixOnBtn_, &QPushButton::clicked, this, [this] { setFixAutoEnabled(true, TR("jelzősáv")); });
    fb->addWidget(fixText_, 1);
    fb->addWidget(fixBtn_, 0, Qt::AlignVCenter);
    fb->addWidget(fixOnBtn_, 0, Qt::AlignVCenter);
    // A sáv olyan magas, hogy a 36 px-es gomb elférjen benne, és ne lógjon ki alul.
    fixBar_->setFixedHeight(42);
    fixBar_->hide();
    connect(fixBtn_, &QPushButton::clicked, this, &MainWindow::openFixDialog);
    v->addWidget(buildMaintenanceBar());
    v->addWidget(buildEmergencyBar());
    v->addWidget(buildProgramBar());
    v->addWidget(fixBar_);
    v->addWidget(buildSelectionBar());

    table_ = new PlaylistTable;
    table_->setObjectName("playlistTable");
    table_->setColumnCount(6);
    table_->setHorizontalHeaderLabels({TR("Kezdés"), TR("Cím"), TR("Előadó"),
                                       TR("Kategória"), TR("Hossz"), TR("Állapot")});
    table_->verticalHeader()->hide();
    table_->verticalHeader()->setDefaultSectionSize(30);
    table_->setShowGrid(false);
    table_->setSelectionBehavior(QAbstractItemView::SelectRows);
    table_->setSelectionMode(QAbstractItemView::ExtendedSelection);   // több sor: Ctrl / Shift + kattintás
    table_->setEditTriggers(QAbstractItemView::NoEditTriggers);
    table_->setFrameShape(QFrame::NoFrame);
    table_->setItemDelegate(new RowDelegate(this, table_));
    table_->setHorizontalScrollMode(QAbstractItemView::ScrollPerPixel);
    table_->setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
    auto *hh = table_->horizontalHeader();
    hh->setDefaultAlignment(Qt::AlignLeft | Qt::AlignVCenter);
    hh->setHighlightSections(false);
    // Egy látható oszlop: a sort a RowDelegate rajzolja egészben. A többi oszlop rejtett, a szövegeit
    // a hozzáférhetőség és a fejlesztői ellenőrzés használja.
    hh->setSectionResizeMode(0, QHeaderView::Stretch);
    for (int c = 1; c < 6; ++c) table_->setColumnHidden(c, true);
    hh->hide();
    table_->verticalHeader()->setSectionResizeMode(QHeaderView::Fixed);
    table_->setMouseTracking(true);
    v->addWidget(table_, 1);

    auto *foot = new QFrame;
    foot->setObjectName("panelFooter");
    uic::tag(foot, "playlist.footer", TR("Lábléc (elemszám, tipp)"), uic::groupPlaylist());
    auto *f = new QHBoxLayout(foot);
    f->setContentsMargins(10, 7, 10, 7);
    listInfo_ = new QLabel;
    listInfo_->setObjectName("small");
    auto *hint = new ElideLabel(TR("Elem hozzáadása: húzd ide a hangtárból · a sorok és a blokkok húzással átrendezhetők"));
    hint->setObjectName("small");
    listHint_ = hint;
    hint->setToolTip(hint->text());
    hint->setMinimumWidth(40);
    hint->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    hint->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
    f->addWidget(listInfo_);
    missingBtn_ = new QPushButton;
    missingBtn_->setFocusPolicy(Qt::NoFocus);
    missingBtn_->setToolTip(TR("A playlist néhány elemének fájlja nem érhető el – kattints a részletekért"));
    missingBtn_->setStyleSheet(QStringLiteral("QPushButton { color: #ffb4ae; background: #3a1d1f; border: 1px solid #e5484d;"
                                              " border-radius: 4px; padding: 2px 10px; font-weight: 600; }"));
    missingBtn_->hide();
    connect(missingBtn_, &QPushButton::clicked, this, &MainWindow::showMissingFiles);
    f->addWidget(missingBtn_);
    f->addSpacing(12);
    f->addWidget(hint, 1);
    v->addWidget(foot);

    connect(del, &QPushButton::clicked, this, &MainWindow::removeSelected);
    connect(clear, &QPushButton::clicked, this, [this] { clearList(); });
    connect(table_, &PlaylistTable::deletePressed, this, [this] { deleteKey(false); });
    connect(table_, &PlaylistTable::shiftDeletePressed, this, [this] { deleteKey(true); });
    connect(table_, &PlaylistTable::escapePressed, this, [this] {
        if (table_->selectionModel()->selectedRows().size() > 1) table_->clearSelection();
    });
    connect(table_, &PlaylistTable::selectAllPressed, this, &MainWindow::selectAllPending);
    connect(table_, &PlaylistTable::homePressed, this, &MainWindow::jumpToPlaying);
    connect(table_, &PlaylistTable::copyPressed, this, [this] { copyRows(false); });
    connect(table_, &PlaylistTable::cutPressed, this, [this] { copyRows(true); });
    connect(table_, &PlaylistTable::pastePressed, this, [this] { pasteRows(-1, true); });
    connect(table_, &PlaylistTable::rowMoved, this, &MainWindow::onViewRowMoved);
    connect(table_, &PlaylistTable::viewGeometryChanged, this, &MainWindow::placeMini);
    connect(table_->verticalHeader(), &QHeaderView::sectionResized, this, &MainWindow::placeMini);
    table_->setContextMenuPolicy(Qt::CustomContextMenu);
    // Kézi görgetés: ha az adásban lévő elem kikerül a látható részből, a lista nem ugrik vissza rá,
    // amíg vissza nem görgetnek hozzá.
    connect(table_->verticalScrollBar(), &QScrollBar::valueChanged, this, [this] {
        if (!programmaticScroll_) hourPicked_ = 0;
        updateHourBar();
        if (programmaticScroll_) return;
        listTouched_.start();                              // bármi görgette el (keresés is): az idő innen számít
        const bool visible = followTargetVisible();
        if (visible != follow_) {
            follow_ = visible;
            if (follow_) followedRowId_ = -1;
        }
    });
    listTouched_.start();
    connect(table_, &QWidget::customContextMenuRequested, this, &MainWindow::playlistContextMenu);
    connect(table_, &PlaylistTable::itemsDropped, this, [this](const QVector<int> &ids, int at) {
        appendItems(ids, insertIndexForView(at));
    });
    connect(table_, &PlaylistTable::pathsDropped, this, [this](const QStringList &paths, int at) {
        // Előbb a hangtárba kerülnek (kategóriával), utána a playlistbe.
        const int index = insertIndexForView(at);
        const int anchor = index < rows_.size() ? rows_[index].id : -1;
        library_->importPaths(paths, [this, anchor](const QVector<int> &ids) {
            appendItems(ids, anchor >= 0 ? indexOfRow(anchor) : -1);
        });
    });
    connect(table_, &QTableWidget::itemSelectionChanged, this, [this] {
        lastSelectionInLibrary_ = false;
        updateSelectionInfo();
        // A lista újraépítése ugyanazt a sort jelöli ki: az nem új kijelölés.
        if (const int id = selectedRowId(); id >= 0 && id != infoRow_) {
            infoRow_ = id;
            infoFromList_ = true;
            if (info_) info_->selectionChanged();
        }
    });
    connect(table_, &QTableWidget::cellPressed, this, [this](int v, int) {
        lastSelectionInLibrary_ = false;
        if (v < 0 || v >= view_.size() || view_[v].kind != ViewRow::Item) return;      // a már kijelölt sorra kattintva is
        infoRow_ = rows_[view_[v].row].id;
        infoFromList_ = true;
        if (info_) info_->selectionChanged();
    });
    // Blokkfejléc: kattintásra kinyílik vagy becsukódik (a dupla kattintás egynek számít).
    connect(table_, &QTableWidget::cellClicked, this, [this](int v, int) {
        if (v < 0 || v >= view_.size()) return;
        if (view_[v].kind == ViewRow::Item) {
            // A sor jobb szélén: a crossfade jel a mini mix editort nyitja.
            const QPoint pos = table_->viewport()->mapFromGlobal(QCursor::pos());
            const int vw = table_->viewport()->width();
            if (pos.x() >= vw - int(64 * playlistScale()) && pos.x() < vw - int(34 * playlistScale())) return;   // (a stop gomb megszűnt; a jelölő a jobb gombos menüből állítható)
            if (pos.x() >= vw - int(34 * playlistScale()) && nextPlayableAfter(view_[v].row) >= 0) {
                // A lista újraépítése ne a táblázat saját egérkezelője alatt történjen.
                const int id = rows_[view_[v].row].id;
                QTimer::singleShot(0, this, [this, id] { if (rowById(id)) toggleMini(id); });
            }
            return;
        }
        if (view_[v].kind != ViewRow::Header) return;
        const qint64 now = QDateTime::currentMSecsSinceEpoch();
        if (now - lastToggleMs_ < QApplication::doubleClickInterval()) return;
        lastToggleMs_ = now;
        toggleGroup(rows_[view_[v].first].groupId);
    });
    connect(table_, &QTableWidget::cellDoubleClicked, this, [this](int v, int) {
        if (v < 0 || v >= view_.size() || view_[v].kind != ViewRow::Item) return;
        const QPoint pos = table_->viewport()->mapFromGlobal(QCursor::pos());
        if (pos.x() >= table_->viewport()->width() - int(64 * playlistScale())) return;           // a jobb szélső jelek nem betöltés
        const int r = view_[v].row;
        // A dupla kattintás választható (Beállítások → Megjelenés): betöltés, következőnek, szerkesztő, előhallgatás,
        // átmenet, semmi.
        const QString action = playlistDoubleClickAction();
        if (action == QLatin1String("none")) return;
        if (action == QLatin1String("edit")) {
            openItemEditor(rows_[r].item.id);
            return;
        }
        if (action == QLatin1String("preview")) {
            if (pflActive_) stopPfl();
            table_->setCurrentCell(v, 0);
            lastSelectionInLibrary_ = false;
            togglePfl();
            return;
        }
        if (action == QLatin1String("transition")) {
            if (nextPlayableAfter(r) >= 0) toggleMini(rows_[r].id);
            else say(TR("Ez után nincs következő elem, így nincs átmenet."));
            return;
        }
        if (action == QLatin1String("next")) {
            markNext(rows_[r].id);
            return;
        }
        int target = -1;
        for (int i = 0; i < activePlayers_; ++i)
            if (!players_[i]->isLoaded()) { target = i; break; }
        if (target < 0) {
            // Mind foglalt: a legkésőbbi várakozó elem helyére (a készenlétben álló marad).
            int worst = -1;
            for (int i = 0; i < activePlayers_; ++i)
                if (!players_[i]->isPlaying() && (target < 0 || indexOfRow(players_[i]->rowId) > worst)) {
                    target = i;
                    worst = indexOfRow(players_[i]->rowId);
                }
        }
        if (target < 0) {
            say(activePlayers_ == kPlayers ? TR("Mindhárom lejátszó szól, most nem tölthető be új elem.")
                                           : TR("Mindkét lejátszó szól, most nem tölthető be új elem."));
            return;
        }
        loadRowInto(rows_[r].id, target);
    });
    return panel;
}

QWidget *MainWindow::buildPflBar()
{
    auto *foot = new QFrame;
    foot->setObjectName("panelFooter");
    uic::tag(foot, "library.pfl", TR("Előhallgatás sáv"), uic::groupLibrary(), uic::SimpleHidden);
    auto *f = new QHBoxLayout(foot);
    f->setContentsMargins(10, 7, 10, 7);
    f->setSpacing(10);
    auto *badge = new QLabel(QStringLiteral("P"));
    badge->setObjectName("badgeP");
    pflBtn_ = new QPushButton(TR("Előhallgatás"));
    pflBtn_->setFocusPolicy(Qt::NoFocus);
    pflBtn_->setIcon(theme::icon(theme::Icon::Play, theme::text));
    pflBtn_->setToolTip(TR("A hangtárban vagy a playlistben kijelölt elem meghallgatása az előhallgatás kimenetén (Ctrl+P)"));
    auto *mid = new QVBoxLayout;
    mid->setSpacing(4);
    pflTitle_ = new QLabel;
    pflTitle_->setObjectName("small");
    pflTitle_->setTextFormat(Qt::PlainText);
    pflTitle_->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    pflProgress_ = new QProgressBar;
    pflProgress_->setRange(0, 1000);
    pflProgress_->setTextVisible(false);
    mid->addWidget(pflTitle_);
    mid->addWidget(pflProgress_);
    auto *outLabel = new QLabel(TR("Kimenet"));
    outLabel->setObjectName("small");
    pflOutput_ = new QComboBox;
    pflOutput_->setFocusPolicy(Qt::NoFocus);
    pflOutput_->setMinimumWidth(170);
    pflOutput_->setMaximumWidth(240);
    f->addWidget(badge);
    f->addWidget(pflBtn_);
    f->addLayout(mid, 1);
    f->addWidget(outLabel);
    f->addWidget(pflOutput_);
    connect(pflBtn_, &QPushButton::clicked, this, &MainWindow::togglePfl);
    connect(pflOutput_, &QComboBox::activated, this, [this](int i) {
        changeRoute(Engine::Pfl, pflOutput_->itemData(i).toString());
    });
    stopPfl();
    return foot;
}

void MainWindow::buildMenus()
{
    auto *file = menuBar()->addMenu(TR("&Fájl"));
    bindShortcut(QStringLiteral("import_files"), file->addAction(TR("Fájlok importálása…"), library_, &LibraryPanel::chooseFiles));
    bindShortcut(QStringLiteral("import_folder"), file->addAction(TR("Mappa importálása…"), library_, &LibraryPanel::chooseFolder));
    file->addSeparator();
    file->addAction(TR("Távoli szerkesztő…"), this, [this] {
        // Külön folyamat szerkesztő módban: egy másik gépen futó playout playlistjéhez csatlakozik.
        // AppImage-ből a csomag maga indítandó (a belső útvonal a kilépés után eltűnne).
        const QString appImage = qEnvironmentVariable("APPIMAGE");
        const QString exe = appImage.isEmpty() ? QCoreApplication::applicationFilePath() : appImage;
        if (!QProcess::startDetached(exe, {QStringLiteral("--editor")}))
            sayError(QStringLiteral("Felület"), TR("A szerkesztő nem indítható: %1").arg(exe));
    });
    bindShortcut(QStringLiteral("remote_editor"), file->actions().constLast());
    file->addAction(TR("Újraindítás tartalék playoutként…"), this, [this] {
        // Ezen a gépen ezután a fő playout tükre fut készenlétben (a saját adás leáll).
        if (anythingPlaying()) {
            QMessageBox::information(this, TR("Tartalék playout"), TR("Előbb állítsd le az adást ezen a gépen."));
            return;
        }
        if (QMessageBox::question(this, TR("Tartalék playout"),
                                  TR("Az Éter tartalék playoutként indul újra: egy fő playout gépet tükröz, és átveszi az adást, ha az "
                                     "eltűnik. A tartalék saját másolatot használ, ennek a gépnek a hangtárához nem nyúl.\n\nÚjraindítod?"),
                                  QMessageBox::Yes | QMessageBox::No, QMessageBox::No) != QMessageBox::Yes)
            return;
        const QString appImage = qEnvironmentVariable("APPIMAGE");
        const QString exe = appImage.isEmpty() ? QCoreApplication::applicationFilePath() : appImage;
        if (QProcess::startDetached(exe, {QStringLiteral("--backup")})) close();
    });
    bindShortcut(QStringLiteral("backup_restart"), file->actions().constLast());
    file->addSeparator();
    bindShortcut(QStringLiteral("quit"), file->addAction(TR("Kilépés"), this, &QWidget::close));

    auto *edit = menuBar()->addMenu(TR("&Szerkesztés"));
    undoAction_ = edit->addAction(TR("Visszavonás"), this, &MainWindow::undoPlaylist);
    redoAction_ = edit->addAction(TR("Újra"), this, &MainWindow::redoPlaylist);
    bindShortcut(QStringLiteral("undo"), undoAction_);
    bindShortcut(QStringLiteral("redo"), redoAction_);
    updateUndoActions();

    auto *play = menuBar()->addMenu(TR("&Lejátszás"));
    // A Következő alapból a jobb Ctrl (eventFilter; egyedülálló módosító, QKeySequence-ként nem adható meg, ezért a
    // felirat mutatja); más billentyűre állítva a menüpont gyorsbillentyűje.
    bindShortcut(QStringLiteral("next"), play->addAction(TR("Következő"), this, &MainWindow::next));
    bindShortcut(QStringLiteral("stop_all"), play->addAction(TR("Mindent megállít"), this, &MainWindow::stopAll));
    bindShortcut(QStringLiteral("fade_go"), play->addAction(TR("FADE + GO: kiúsztatás, majd a következő"), this, &MainWindow::fadeAndGo));
    bindShortcut(QStringLiteral("end_after"), play->addAction(TR("END: megállás a szóló elem után"), this, &MainWindow::toggleEndAfter));
    play->addSeparator();
    autoAction_ = play->addAction(TR("Automata üzemmód"), this, [this](bool on) {
        const int kind = on ? (semi_ ? 1 : 2) : 0;
        requestModeKind(kind, TR("menü / gyorsbillentyű"), kind == 0 ? modeAssist_ : kind == 1 ? modeSemi_ : modeAuto_);
    });
    autoAction_->setCheckable(true);
    bindShortcut(QStringLiteral("mode"), autoAction_);
    fixAutoAction_ = play->addAction(TR("Fix pontok automatikus igazítása"), this, [this](bool on) { setFixAutoEnabled(on, TR("menü")); });
    fixAutoAction_->setCheckable(true);
    bindShortcut(QStringLiteral("fix_auto"), fixAutoAction_);
    hardAction_ = play->addAction(TR("HARD pontok pontos időben"), this, [this](bool on) { setHardTimeManual(on); });
    hardAction_->setCheckable(true);
    hardAction_->setChecked(true);
    hardAction_->setToolTip(TR("Kikapcsolva a HARD fix elemek a sorukra szólnak, és nem szakítanak meg semmit; a következő időzített váltásig érvényes."));
    bindShortcut(QStringLiteral("hard_time"), hardAction_);
    offAirAction_ = play->addAction(TR("Ez a gép most nem ad (ADÁS NINCS)"), this, [this](bool on) { setOffAir(on); });
    offAirAction_->setCheckable(true);
    offAirAction_->setToolTip(TR("Manuális módba vált, és az időzítések sem indulnak; ami szól, végigszól."));
    emergencyMarkAction_ = play->addAction(TR("Vészhelyzet jelzése / vége"), this, [this] { setEmergencyManual(!emergencyManual_); });
    bindShortcut(QStringLiteral("emergency_play"), play->addAction(TR("Vészhelyzeti műsor: indítás / vissza"), this, [this] {
        if (emergencyPlaying()) backToNormal(true);
        else askEmergencyProgramme(manualEmergencyList());
    }));
    hardDialogAction_ = play->addAction(TR("HARD pontok be- és kikapcsolása időpont szerint…"), this, &MainWindow::openHardTimeDialog);
    bindShortcut(QStringLiteral("fix_prev"), play->addAction(TR("Előző fix pont"), this, [this] { jumpFix(-1); }));
    bindShortcut(QStringLiteral("fix_next"), play->addAction(TR("Következő fix pont"), this, [this] { jumpFix(1); }));
    play->addSeparator();
    bindShortcut(QStringLiteral("pfl"), play->addAction(TR("Előhallgatás indítása / leállítása"), this, &MainWindow::togglePfl));

    auto *data = menuBar()->addMenu(TR("&Adatbázis"));
    bindShortcut(QStringLiteral("item_edit"),
                 data->addAction(TR("Elem szerkesztése… (adatok, intro, outro)"), this, [this] { openItemEditor(); }));
    data->addSeparator();
    bindShortcut(QStringLiteral("categories"), data->addAction(TR("Kategóriák…"), library_, &LibraryPanel::openCategories));
    data->addAction(TR("Számok kezelése…"), this, &MainWindow::openNumbers);
    bindShortcut(QStringLiteral("log"), data->addAction(TR("Adásnapló…"), this, &MainWindow::openLog));
    data->addSeparator();
    data->addAction(TR("A legutóbbi adatbázis-frissítés jelentése…"), this, &MainWindow::showMigrationReport);
    bindShortcut(QStringLiteral("missing_playlist"), data->addAction(TR("Hiányzó fájlok a playlistben…"), this, &MainWindow::showMissingFiles));
    bindShortcut(QStringLiteral("missing_library"),
                 data->addAction(TR("Hiányzó fájlok keresése a hangtárban…"), this, &MainWindow::scanLibraryFiles));

    // Ablakok: a panelek ki- és bekapcsolása, a mentett elrendezések, az alaphelyzet és a zárolás.
    windowsMenu_ = menuBar()->addMenu(TR("A&blakok"));
    if (layoutBtn_) {
        // Az Elrendezés gomb a menüsor jobb szélén (a fülsorban nincs rá hely).
        layoutBtn_->setText(TR("Elrendezés"));
        layoutBtn_->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
        // A menüsor jobb szélén: Műsorvezetői nézet és Elrendezés.
        auto *corner = new QWidget;
        auto *cl = new QHBoxLayout(corner);
        cl->setContentsMargins(0, 0, 0, 0);
        cl->setSpacing(6);
        auto *presenterBtn = new QToolButton;
        presenterBtn->setObjectName("presenterButton");
        presenterBtn->setText(TR("Műsorvezetői nézet"));
        presenterBtn->setToolTip(TR("Egyszerű, nagy betűs nézet a műsorvezetőnek (F11)"));
        connect(presenterBtn, &QToolButton::clicked, this, [this] { setPresenterMode(true); });
        cl->addWidget(presenterBtn);
        cl->addWidget(layoutBtn_);
        menuBar()->setCornerWidget(corner, Qt::TopRightCorner);
        setLayoutLocked(layoutLocked_);
    }
    presenterAction_ = new QAction(TR("Műsorvezetői nézet"), this);
    presenterAction_->setShortcutContext(Qt::ApplicationShortcut);
    bindShortcut(QStringLiteral("presenter"), presenterAction_);
    connect(presenterAction_, &QAction::triggered, this, [this] { setPresenterMode(!presenterMode()); });
    addAction(presenterAction_);
    fullScreenAction_ = new QAction(TR("Teljes képernyő"), this);
    fullScreenAction_->setCheckable(true);
    fullScreenAction_->setShortcutContext(Qt::ApplicationShortcut);
    bindShortcut(QStringLiteral("fullscreen"), fullScreenAction_);
    connect(fullScreenAction_, &QAction::triggered, this, [this] { setFullScreen(!isFullScreen()); });
    addAction(fullScreenAction_);
    {
        // Vészkijárat zárolt módban: PIN-kérés (a többi gyorsbillentyű ilyenkor nem működik).
        auto *emergency = new QAction(this);
        emergency->setShortcutContext(Qt::ApplicationShortcut);
        emergencyAction_ = emergency;
        bindShortcut(QStringLiteral("presenter_exit"), emergency);
        connect(emergency, &QAction::triggered, this, [this] { if (presenterMode()) setPresenterMode(false); });
        addAction(emergency);
    }
    connect(windowsMenu_, &QMenu::aboutToShow, this, &MainWindow::fillWindowsMenu);
    fillWindowsMenu();
    auto *tools = menuBar()->addMenu(TR("&Eszközök"));
    paletteAction_ = tools->addAction(TR("Parancskereső…"), this, &MainWindow::openCommandPalette);
    bindShortcut(QStringLiteral("palette"), paletteAction_);
    bindShortcut(QStringLiteral("load_number"), tools->addAction(TR("Betöltés szám szerint…"), this, &MainWindow::openLoadByNumber));
    bindShortcut(QStringLiteral("quick_vt"), tools->addAction(TR("Gyors voice track…"), this, [this] { openQuickVt(); }));
    Access::free(tools->addAction(TR("Beérkezett voice trackek…"), this, [this] { openVtInbox(); }));
    tools->addSeparator();
    bindShortcut(QStringLiteral("settings_export"), tools->addAction(TR("Beállítások exportálása…"), this, [this] { settingsx::exportDialog(this); }));
    bindShortcut(QStringLiteral("settings_import"), tools->addAction(TR("Beállítások importálása…"), this, [this] { settingsx::importDialog(this); }));
    bindShortcut(QStringLiteral("settings_restore"),
                 tools->addAction(TR("Beállítások visszaállítása mentésből…"), this, [this] { settingsx::restoreDialog(this); }));
    bindShortcut(QStringLiteral("wizard"), tools->addAction(TR("Első beállítás varázsló…"), this, &MainWindow::openFirstStartWizard));
    tools->addSeparator();
    addRemoteKillAction(tools);
    tools->addSeparator();
    maintAction_ = tools->addAction(TR("Karbantartási mód"));
    maintAction_->setObjectName("maintenanceAction");
    maintAction_->setCheckable(true);
    maintAction_->setChecked(maintenance_);
    connect(maintAction_, &QAction::toggled, this, &MainWindow::setMaintenance);
    bindShortcut(QStringLiteral("settings"), tools->addAction(TR("Beállítások…"), this, &MainWindow::openSettings));
    infoAction_ = tools->addAction(TR("Infó panel"), this, &MainWindow::toggleInfoWindow);
    infoAction_->setCheckable(true);
    bindShortcut(QStringLiteral("info"), infoAction_);
    bindShortcut(QStringLiteral("stream_encoder"), tools->addAction(TR("Stream enkóder…"), this, &MainWindow::showStreamPage));
    tools->addAction(TR("Minden stream indítása"), this, [this] {
        if (streams_->encoders().isEmpty()) {
            showStreamPage();
            say(TR("Még nincs stream enkóder: a Stream fülön adhatsz hozzá."), 8000);
            return;
        }
        streams_->startAll();
    });
    bindShortcut(QStringLiteral("streams_start"), tools->actions().constLast());
    bindShortcut(QStringLiteral("streams_stop"), tools->addAction(TR("Minden stream leállítása"), this, [this] { streams_->stopAll(); }));

    auto *help = menuBar()->addMenu(TR("Sú&gó"));
    help->addAction(TR("Kihagyott fájlok…"), this, [this] {
        // Amelyik hangfájl dekódolása közben a program összeomlott, azt kihagyja (amíg a fájl nem változik).
        const QVector<badfiles::Entry> l = badfiles::list();
        if (l.isEmpty()) {
            QMessageBox::information(this, TR("Kihagyott fájlok"), TR("Nincs kihagyott fájl: egyik hangfájl sem okozott összeomlást."));
            return;
        }
        QStringList lines;
        for (const badfiles::Entry &e : l)
            lines << QStringLiteral("%1  (%2)").arg(QDir::toNativeSeparators(e.path), datetext::dateTime(QDateTime::fromString(e.at, Qt::ISODate)));
        QMessageBox box(QMessageBox::Information, TR("Kihagyott fájlok"),
                        TR("Ezeknek a fájloknak a dekódolása közben a program összeomlott, ezért nem játssza le és nem elemzi "
                           "őket. Ha egy fájlt kicserélsz vagy javítasz, magától újra próbálja."),
                        QMessageBox::Close, this);
        box.setDetailedText(lines.join(QLatin1Char('\n')));
        QPushButton *clear = box.addButton(TR("Lista törlése"), QMessageBox::DestructiveRole);
        box.exec();
        if (box.clickedButton() == clear) {
            badfiles::clear();
            say(TR("A kihagyott fájlok listája törölve: a program újra megpróbálja őket."), 8000);
        }
    });
    help->addAction(TR("Hibajelentés készítése…"), this, [this] { showDiagReport(this, this); });
    help->addAction(TR("Hibanapló mappája…"), this, [this] {
        // A program mappájában (logs/), napi szövegfájlokban: hibák, figyelmeztetések, váratlan kilépés.
        const QString dir = elog::directory();
        if (dir.isEmpty() || !QDesktopServices::openUrl(QUrl::fromLocalFile(dir)))
            QMessageBox::information(this, TR("Hibanapló"), TR("A hibanapló mappája: %1").arg(QDir::toNativeSeparators(dir)));
    });
    help->addAction(TR("Névjegy"), this, &MainWindow::about);
}

QString MainWindow::diagSummary()
{
    QStringList l;
    l << TR("Üzemmód: %1").arg(modeName(modeKind()));
    l << TR("Hangrendszer: %1").arg(QString::fromStdString(engine_.backendName()));
    const char *names[] = {"A", "B", "C"};
    const eter::Engine::Channel chans[] = {eter::Engine::Player1, eter::Engine::Player2, eter::Engine::Player3};
    for (int i = 0; i < 3; ++i) {
        const auto ch = chans[i];
        const QString r = QString::fromStdString(engine_.route(ch));
        l << TR("%1 lejátszó kimenete: %2").arg(QLatin1String(names[i]), r.isEmpty() ? TR("alapértelmezett") : r);
    }
    if (db_) {
        if (db_->isServer()) {
            QSqlQuery q;
            const QString ver = q.exec(QStringLiteral("SELECT VERSION()")) && q.next() ? q.value(0).toString() : QStringLiteral("?");
            l << TR("Adatbázis: külső szerver (%1), változásfigyelés: %2").arg(ver, db_->changeTracking());
        } else {
            l << TR("Adatbázis: helyi SQLite, %1 MB").arg(QFileInfo(db_->path()).size() >> 20);
        }
        l << TR("Hangtár: %1 elem · playlist: %2 sor").arg(db_->itemCount()).arg(rows_.size());
    }
    return l.join(QLatin1Char('\n'));
}

QString MainWindow::modeName(int kind)
{
    return kind == 0 ? TR("Manuális") : kind == 1 ? TR("Live Assist") : TR("Automata");
}

void MainWindow::setModeKind(int kind)
{
    const bool changed = kind != modeKind(), was = fixAutoEnabled();
    semi_ = kind == 1;
    setMode(kind == 0 ? Assist : Auto);
    ensureProgramBus();
    if (changed) {
        fixAutoOverride_ = -1;
        storeFixOverride();
    }
    if (changed && fixAutoFollows()) {
        if (was != fixAutoEnabled()) {
            elog::info(QStringLiteral("Pontos idő"), fixAutoEnabled() ? TR("A fix pontok automatikus igazítása bekapcsolva (%1).").arg(TR("az üzemmód szerint"))
                                                                      : TR("A fix pontok automatikus igazítása kikapcsolva (%1).").arg(TR("az üzemmód szerint")));
            fixAutoSwitched(was);
        }
        syncFixAutoUi();
        updateFixBar();
    }
}

void MainWindow::updateModeButtons()
{
    const int kind = modeKind();
    QToolButton *btns[3] = {modeAssist_, modeSemi_, modeAuto_};
    for (int k = 0; k < 3; ++k) {
        if (!btns[k]) continue;
        btns[k]->setChecked(kind == k);
        btns[k]->setText(armedMode_ == k ? TR("Biztos?") : modeName(k));
        if (btns[k]->property("armed").toBool() != (armedMode_ == k)) {
            btns[k]->setProperty("armed", armedMode_ == k);
            btns[k]->style()->unpolish(btns[k]);
            btns[k]->style()->polish(btns[k]);
        }
    }
    if (switchMenuBtn_) {
        const bool armed = armedMode_ >= 0;
        switchMenuBtn_->setText(armed ? TR("Biztos?") + QStringLiteral(" ") + modeName(armedMode_)
                                      : TR("Üzemmód") + QStringLiteral(": ") + modeName(kind) + QStringLiteral(" ▾"));
        if (switchMenuBtn_->property("armed").toBool() != armed) {
            switchMenuBtn_->setProperty("armed", armed);
            switchMenuBtn_->style()->unpolish(switchMenuBtn_);
            switchMenuBtn_->style()->polish(switchMenuBtn_);
        }
    }
    if (autoAction_) autoAction_->setChecked(mode_ == Auto);
    // Karbantartási módban a mentett üzemmód megmarad (utána ahhoz tér vissza).
    if (!maintenance_) QSettings().setValue("ui/mode", kind == 0 ? "assist" : kind == 1 ? "semi" : "full");
}

void MainWindow::setMode(Mode mode)
{
    mode_ = mode;
    disarmMode();
    const int kind = modeKind();
    if (loggedMode_ >= 0 && loggedMode_ != kind) {
        say(kind == 0 ? TR("Manuális üzemmód: a következő elemet a jobb Ctrl-lal indítod.")
            : kind == 1 ? TR("Live Assist üzemmód: mindent magától lejátszik, a „Megállás ez után” jelölőnél megáll.")
                        : TR("Automata üzemmód: mindent magától lejátszik."));
        elog::info(QStringLiteral("Üzemmód"), QStringLiteral("%1 → %2%3").arg(modeName(loggedMode_), modeName(kind),
                                                                               modeSource_.isEmpty() ? QString() : QStringLiteral(" (%1)").arg(modeSource_)));
    }
    loggedMode_ = kind;
}

void MainWindow::disarmMode()
{
    if (armTimer_) armTimer_->stop();
    armedMode_ = -1;
    updateModeButtons();
}

// Rákérdezne-e most a módváltás védelme? „off”: soha; „playing”: ha valami szól; „critical” (alap): ha valami szól, és
// közben átmenet van, 20 mp-en belül váltás jön, reklám szól, él a mikrofon, vagy egy percen belül fix pont következik.
bool MainWindow::modeGuardAsks(QString *why)
{
    const QString guard = QSettings().value(QStringLiteral("ui/modeGuard"), QStringLiteral("critical")).toString();
    if (guard == QLatin1String("off") || !anythingPlaying()) return false;
    auto because = [&](const QString &t) {
        if (why) *why = t;
        return true;
    };
    int playing = 0;
    for (int i = 0; i < kPlayers; ++i) playing += players_[i]->isPlaying() ? 1 : 0;
    if (playing > 1) return because(TR("épp átmenet van"));
    if (micOn_) return because(TR("él a mikrofon"));
    const int onAir = onAirPlayer();
    if (onAir >= 0) {
        const Row *r = rowById(players_[onAir]->rowId);
        if (r && r->item.kind == QLatin1String("ad")) return because(TR("reklám szól"));
        qint64 end = players_[onAir]->playEnd();
        const int standby = standbyPlayer();
        if (standby >= 0) {
            const qint64 mix = planFor(onAir, standby).mixOutFrames;
            if (mix > 0) end = std::min(end, mix);
        }
        const qint64 leftMs = (end - players_[onAir]->position()) * 1000 / eter::kRate;
        if (players_[onAir]->playEnd() > 0 && leftMs < 20000) return because(TR("20 mp-en belül a következő elem jön"));
    }
    const QDateTime now = eter::now();
    for (const Row &r : rows_)
        if (r.live() && r.state != Row::Playing && r.fixedAt.isValid() && r.fixedAt > now && now.secsTo(r.fixedAt) <= 60)
            return because(TR("egy percen belül fix pont jön (%1)").arg(r.fixedAt.toString(QStringLiteral("HH:mm:ss"))));
    if (guard == QLatin1String("playing")) return because(TR("adásban szól valami"));
    return false;
}

bool MainWindow::requestModeKind(int kind, const QString &source, QWidget *anchor)
{
    if (kind == modeKind()) {
        disarmMode();
        return false;
    }
    const qint64 nowMs = QDateTime::currentMSecsSinceEpoch();
    QString why;
    const bool confirmed = armedMode_ == kind && nowMs - armedAt_ <= 5000;
    // Dupla kattintás (vagy ismétlődő billentyű) nem számít megerősítésnek.
    if (confirmed && nowMs - armedAt_ < std::max(500, QApplication::doubleClickInterval())) {
        updateModeButtons();
        return false;
    }
    if (!confirmed && modeGuardAsks(&why)) {
        armedMode_ = kind;
        armedAt_ = nowMs;
        if (!armTimer_) {
            armTimer_ = new QTimer(this);
            armTimer_->setSingleShot(true);
            connect(armTimer_, &QTimer::timeout, this, &MainWindow::disarmMode);
        }
        armTimer_->start(5000);
        updateModeButtons();
        const QString msg = TR("Átváltasz erre: %1? Most kockázatos (%2). A váltáshoz nyomd meg még egyszer 5 mp-en belül.").arg(modeName(kind), why);
        say(msg, 5000);
        if (anchor && anchor->isVisible()) QToolTip::showText(anchor->mapToGlobal(QPoint(0, anchor->height() + 2)), msg, anchor, {}, 5000);
        return false;
    }
    QToolTip::hideText();
    modeSource_ = source;
    setModeKind(kind);
    modeSource_.clear();
    return true;
}

// ------------------------------------------------------------------- hang

void MainWindow::say(const QString &msg, int ms) { statusBar()->showMessage(msg, ms); }

void MainWindow::sayError(const QString &area, const QString &msg, int ms)
{
    elog::error(area, msg);
    say(msg, ms);
}

void MainWindow::sayWarning(const QString &area, const QString &msg, int ms)
{
    elog::warning(area, msg);
    say(msg, ms);
}

void MainWindow::startAudio()
{
    applyMixerGains();   // a mini mixer faderjei (a hangmotor újraindítása után is)
    std::string err;
    if (!engine_.init(backend_.toStdString(), &err)) {
        // A kért háttérrendszer nem megy: automatikus választás.
        if (!engine_.init({}, &err)) {
            audioStatus_->setText(TR("Hang: nem indult el"));
            sayError(QStringLiteral("Hang"), QString::fromStdString(err), 0);
            refreshDeviceLists();
            return;
        }
        sayWarning(QStringLiteral("Hang"), TR("A beállított hangrendszer nem érhető el, automatikus választás történt."), 10000);
    }
    audioStatus_->setText(TR("Hang: %1 · 48 kHz").arg(QString::fromStdString(engine_.backendName())));
    if (engine_.silent() && backend_ != QLatin1String("null"))
        sayWarning(QStringLiteral("Hang"), TR("Nem található működő hangrendszer: a program fut, de nem szól. Beállítások → Hangeszközök."), 0);
    // A hangmotor (újra)indult: a stream bemenetei újra megnyílnak.
    streamInputs_.clear();
    syncStreamInputs();
    openRoutes();
}

// A csatornák kimeneteinek megnyitása (induláskor, és a hangbuszok ki- és bekapcsolásakor).
void MainWindow::openRoutes()
{
    std::string err;
    QStringList missing;
    for (int ch : {int(Engine::Player1), int(Engine::Player2), int(Engine::Player3), int(Engine::Pfl)}) {
        if (!engine_.setRoute(static_cast<Engine::Channel>(ch), routes_[ch].toStdString(), &err)) {
            if (!routes_[ch].isEmpty()) missing << routes_[ch], lostRoutes_.insert(ch, routes_[ch]);   // ha később bekapcsolják, visszakerül
            routes_[ch].clear();
            engine_.setRoute(static_cast<Engine::Channel>(ch), {}, &err);
        }
    }
    if (!applyCartRoute(&err)) {
        if (cartRoute_ != QLatin1String("@player1") && !cartRoute_.isEmpty()) missing << cartRoute_, lostRoutes_.insert(kCartRoute, cartRoute_);
        cartRoute_ = QStringLiteral("@player1");
        applyCartRoute(&err);
    }
    if (!missing.isEmpty())
        sayWarning(QStringLiteral("Hang"), TR("Nem található kimenet, az alapértelmezett szól helyette: %1").arg(missing.join(", ")), 0);
    busError_ = applyBuses().join(QStringLiteral("; "));
    if (!busError_.isEmpty()) sayWarning(QStringLiteral("Hang"), busError_, 12000);
    refreshDeviceLists();
    if (const QString e = applyMonitor(); !e.isEmpty()) sayWarning(QStringLiteral("Hang"), TR("A monitor-kimenet nem szól: %1").arg(e), 12000);
}

QStringList MainWindow::deviceNames()
{
    QStringList out;
    for (const auto &d : engine_.devices()) out << QString::fromStdString(d.name);
    return out;
}

static QString outProcKey(const QString &device)
{
    return QStringLiteral("audio/outproc/") + (device.isEmpty() ? QStringLiteral("default") : QString::fromLatin1(device.toUtf8().toHex()));
}

int MainWindow::outputPreset(const QString &device) const
{
    return std::clamp(QSettings().value(outProcKey(device), 0).toInt(), 0, 4);
}

// Az előhallgatás saját feldolgozása: csak ha a kimenete külön eszköz (az adás eszközén az adás beállítása él).
bool MainWindow::previewShared() const
{
    for (int ch : {int(Engine::Player1), int(Engine::Player2), int(Engine::Player3), int(kCartRoute)})
        if (outputDeviceOf(ch) == routes_[Engine::Pfl]) return true;
    return false;
}

int MainWindow::previewPreset() const { return std::clamp(QSettings().value(QStringLiteral("audio/outproc_pfl"), 0).toInt(), 0, 4); }

void MainWindow::setPreviewPreset(int preset)
{
    QSettings().setValue(QStringLiteral("audio/outproc_pfl"), std::clamp(preset, 0, 4));
    applyOutputProcessing();
}

// A lista ötödik eleme („külső processzor elé”) a feldolgozóban külön készlet.
static stream::ProcConfig outProcConfig(int index) { return stream::ProcConfig::fromPreset(index == 4 ? stream::ProcConfig::External : index); }

static QString outEqKey(const QString &device, bool preview)
{
    if (preview) return QStringLiteral("audio/eq_pfl");
    return QStringLiteral("audio/eq/") + (device.isEmpty() ? QStringLiteral("default") : QString::fromLatin1(device.toUtf8().toHex()));
}

stream::EqConfig MainWindow::outputEq(const QString &device, bool preview) const
{
    // „be;sáv1;…;sáv5”, a sávok dB-ben
    stream::EqConfig c;
    const QStringList f = QSettings().value(outEqKey(device, preview)).toString().split(QLatin1Char(';'));
    if (f.size() != stream::EqConfig::kBands + 1) return c;
    c.on = f[0] == QLatin1String("1");
    for (int i = 0; i < stream::EqConfig::kBands; ++i)
        c.gain[i] = std::clamp(f[i + 1].toDouble(), -stream::EqConfig::kMaxDb, stream::EqConfig::kMaxDb);
    return c;
}

void MainWindow::setOutputEq(const QString &device, const stream::EqConfig &cfg, bool preview)
{
    QStringList f{cfg.on ? QStringLiteral("1") : QStringLiteral("0")};
    for (double g : cfg.gain) f << QString::number(g, 'f', 1);
    QSettings().setValue(outEqKey(device, preview), f.join(QLatin1Char(';')));
    applyOutputProcessing();
}

void MainWindow::setOutputPreset(const QString &device, int preset)
{
    QSettings().setValue(outProcKey(device), std::clamp(preset, 0, 4));
    applyOutputProcessing();
}

QString MainWindow::outputDeviceOf(int ch) const
{
    if (ch == kCartRoute) return cartRoute_ == QLatin1String("@player1") ? routes_[Engine::Player1] : cartRoute_;
    return routes_[ch];
}

void MainWindow::applyOutputProcessing()
{
    for (int ch : {int(Engine::Player1), int(Engine::Player2), int(Engine::Player3), int(kCartRoute)}) {
        const QString dev = outputDeviceOf(ch);
        engine_.setOutputProcessing(dev.toStdString(), outProcConfig(outputPreset(dev)));
        engine_.setOutputEq(dev.toStdString(), outputEq(dev));
    }
    if (!previewShared()) {
        engine_.setOutputProcessing(routes_[Engine::Pfl].toStdString(), outProcConfig(previewPreset()), true);
        engine_.setOutputEq(routes_[Engine::Pfl].toStdString(), outputEq(routes_[Engine::Pfl], true));
    }
}

void MainWindow::refreshDeviceLists()
{
    applyOutputProcessing();
    applyMonitorLevel();
    const QStringList names = deviceNames();
    pflOutput_->blockSignals(true);
    pflOutput_->clear();
    pflOutput_->addItem(TR("Alapértelmezett kimenet"), QString());
    for (const QString &n : names) pflOutput_->addItem(n, n);
    pflOutput_->setCurrentIndex(std::max(0, pflOutput_->findData(routes_[Engine::Pfl])));
    pflOutput_->blockSignals(false);
    for (int i = 0; i < kPlayers; ++i)
        if (players_[i]) {
            const QString r = routes_[playerChannel(i)];
            players_[i]->setOutputName(r.isEmpty() ? TR("alapértelmezett kimenet") : r);
        }
    emit devicesChanged();
}

bool MainWindow::channelBusy(int ch)
{
    if (ch == kCartRoute) {
        for (int c = Engine::Cart1; c <= Engine::CartLast; ++c)
            if (engine_.source(static_cast<Engine::Channel>(c)).playing()) return true;
        return false;
    }
    if (ch == Engine::Player1) {
        // Az A lejátszó kimenetén szól a voice track és a ráfektetett elem is.
        for (Engine::Channel c : {Engine::Player1, Engine::Vt, Engine::Ovl1, Engine::Ovl2, Engine::Emg1, Engine::Emg2})
            if (engine_.source(c).playing()) return true;
        return false;
    }
    return engine_.source(static_cast<Engine::Channel>(ch)).playing();
}

bool MainWindow::anythingPlaying()
{
    return channelBusy(Engine::Player1) || channelBusy(Engine::Player2) || channelBusy(Engine::Player3)
           || channelBusy(Engine::Pfl) || channelBusy(kCartRoute);
}

// A cartwall kimenete: saját eszköz, vagy az A lejátszóé.
bool MainWindow::applyCartRoute(std::string *err)
{
    const QString device = cartRoute_ == QLatin1String("@player1") ? routes_[Engine::Player1] : cartRoute_;
    return engine_.setRoute(Engine::Cart1, device.toStdString(), err);
}

bool MainWindow::changeRoute(int ch, const QString &deviceName)
{
    if (busesOn_) {
        say(TR("A hangbuszok be vannak kapcsolva: a kimenetek a Beállítások → Hangbuszok lapon adhatók meg."), 8000);
        refreshDeviceLists();
        return false;
    }
    if (ch == kCartRoute) {
        if (channelBusy(kCartRoute)) {
            say(TR("A cartwall éppen szól, a kimenete most nem váltható."));
            refreshDeviceLists();
            return false;
        }
        const QString previous = cartRoute_;
        cartRoute_ = deviceName;
        std::string err;
        const bool ok = applyCartRoute(&err);
        if (ok) {
            QSettings().setValue("audio/cartwall", cartRoute_);
            say(TR("Cartwall kimenete: %1")
                    .arg(deviceName == QLatin1String("@player1") ? TR("az A lejátszóé")
                         : deviceName.isEmpty() ? TR("alapértelmezett") : deviceName), 4000);
            lostRoutes_.remove(kCartRoute);
        } else {
            sayError(QStringLiteral("Hang"), QString::fromStdString(err), 10000);
            cartRoute_ = previous;
            if (!applyCartRoute(&err)) {
                cartRoute_ = QStringLiteral("@player1");
                applyCartRoute(&err);
            }
        }
        refreshDeviceLists();
        return ok;
    }
    // Ha a cartwall az A lejátszó kimenetét követi, vele együtt vált; közben ne szóljon.
    if (ch == Engine::Player1 && cartRoute_ == QLatin1String("@player1") && channelBusy(kCartRoute)) {
        say(TR("A cartwall éppen szól az A lejátszó kimenetén, a kimenet most nem váltható."));
        refreshDeviceLists();
        return false;
    }
    if (ch != Engine::Player1 && ch != Engine::Player2 && ch != Engine::Player3 && ch != Engine::Pfl) return false;
    const char *key = ch == Engine::Player1 ? "audio/player1" : ch == Engine::Player2 ? "audio/player2"
                      : ch == Engine::Player3 ? "audio/player3" : "audio/pfl";
    const QString label = ch == Engine::Player1 ? TR("Az A lejátszó") : ch == Engine::Player2 ? TR("A B lejátszó")
                          : ch == Engine::Player3 ? TR("A C lejátszó") : TR("Az előhallgatás");
    if (channelBusy(ch)) {
        say(TR("%1 éppen szól, a kimenete most nem váltható.").arg(label));
        refreshDeviceLists();
        return false;
    }
    std::string err;
    const bool ok = engine_.setRoute(static_cast<Engine::Channel>(ch), deviceName.toStdString(), &err);
    if (ok) {
        lostRoutes_.remove(ch);
        routes_[ch] = deviceName;
        updateProductionOutput();
        QSettings().setValue(key, deviceName);
        if (ch == Engine::Player1 && cartRoute_ == QLatin1String("@player1")) applyCartRoute();
        say(TR("%1 kimenete: %2")
                .arg(label,
                     deviceName.isEmpty() ? TR("alapértelmezett") : deviceName), 4000);
    } else {
        sayError(QStringLiteral("Hang"), QString::fromStdString(err), 10000);
        // Visszaállunk az előző, működő kimenetre.
        if (!engine_.setRoute(static_cast<Engine::Channel>(ch), routes_[ch].toStdString(), &err)) {
            routes_[ch].clear();
            engine_.setRoute(static_cast<Engine::Channel>(ch), {}, &err);
        }
    }
    refreshDeviceLists();
    return ok;
}

bool MainWindow::changeBackend(const QString &backend)
{
    if (anythingPlaying()) {
        say(TR("Lejátszás közben a hangrendszer nem váltható."));
        return false;
    }
    const QString previous = backend_;
    std::string err;
    if (!engine_.init(backend.toStdString(), &err)) {
        sayError(QStringLiteral("Hang"), QString::fromStdString(err), 10000);
        backend_ = previous;
        startAudio();
        return false;
    }
    backend_ = backend;
    QSettings().setValue("audio/backend", backend_);
    startAudio();
    return true;
}

// ------------------------------------------------------------- lejátszás

void MainWindow::tick()
{
    // A csatornák mérői a saját szintet mutatják; ami az adásról szól (OUT, csendfigyelés), az a fő fader utáni.
    const float master = mixer_ ? mixer_->gain(ChannelMixer::Out) : 1.f;
    float peakL = 0.f, peakR = 0.f;
    float playerPeak[kPlayers] = {};
    float otherPeak = 0.f;         // cartwall, voice track, ráfektetett elem
    for (int i = 0; i < kPlayers; ++i) {
        float l = 0.f, r = 0.f;
        players_[i]->tick(&l, &r);
        playerPeak[i] = std::max(l, r) * master;
        if (mixer_) {
            mixer_->feed(i, l, r);
            mixer_->setOnAir(i, i == onAirPlayer() && players_[i]->isPlaying());
        }
        peakL = std::max(peakL, l * master);
        peakR = std::max(peakR, r * master);
    }
    {
        float cl = 0.f, cr = 0.f;
        if (cartPanel_) cartPanel_->tick(&cl, &cr);
        if (mixer_) {
            mixer_->feed(ChannelMixer::Cart, cl, cr);
            mixer_->feed(ChannelMixer::Vt, vtPeak_[0], vtPeak_[1]);
        }
        otherPeak = std::max({cl, cr, vtPeak_[0], vtPeak_[1], ovlPeak_[0], ovlPeak_[1]}) * master;
        peakL = std::max({peakL, cl * master, vtPeak_[0] * master, ovlPeak_[0] * master});
        peakR = std::max({peakR, cr * master, vtPeak_[1] * master, ovlPeak_[1] * master});
        if (emg_) {
            float el = 0.f, er = 0.f;
            emg_->tick(&el, &er);
            el *= master;
            er *= master;
            otherPeak = std::max({otherPeak, el, er});
            peakL = std::max(peakL, el);
            peakR = std::max(peakR, er);
        }
        vtPeak_[0] = vtPeak_[1] = ovlPeak_[0] = ovlPeak_[1] = 0.f;
        feedBusMeters(&otherPeak);
        if (busesOn_) peakL = peakR = busPeak_[Engine::Pgm];        // a kimenet szintje az adásé, a próbáé nem
    }
    if (mixer_) mixer_->feed(ChannelMixer::Out, peakL, peakR);
    master_->feed(peakL, peakR);
    const double db = master_->levelDb();
    masterDb_->setText(db <= -60.0 ? TR("−∞ dB")
                                   : i18n::locale().toString(db, 'f', 1).replace('-', QStringLiteral("−")) +
                                         TR(" dB"));

    // Automata: a szóló elem mix pontjánál indul a következő.
    for (int i = 0; i < kPlayers; ++i)
        if (!players_[i]->isPlaying()) handedOver_[i] = -1;
    // Három lejátszóval a kiúszó (vagy a következő alatt tovább szóló) elemek mellett is indulhat a következő.
    if (mode_ == Auto && !emergencyPlaying()) {
        const int onAir = onAirPlayer();
        if (onAir >= 0) {
            PlayerWidget *p = players_[onAir];
            const int standby = standbyPlayer();
            const qint64 mix = planFor(onAir, standby).mixOutFrames;
            // A szám legvégére eső mix pontnál is váltson (a lejátszás pozíciója nem mindig éri el a hosszt).
            const qint64 reach = p->playEnd() > eter::kRate ? std::min(mix, p->playEnd() - eter::kRate / 10) : mix;
            if (mix >= 0 && p->position() >= reach && standby >= 0 && !standbyIsEarlyFixed() && !holdAfter(onAir)) {
                // Ha a következő csak pár másodpercig szólna a fix elem előtt, kimarad, és a fix elem indul korábban.
                const bool dropped = dropShortBeforeFixed();
                if (!dropped || (standbyPlayer() >= 0 && !standbyIsEarlyFixed())) {
                    const qint64 leftMs = std::max<qint64>(0, p->playEnd() - p->position()) * 1000 / eter::kRate;
                    startStandby(onAir, static_cast<int>(std::clamp<qint64>(leftMs, 50, fadeMs_)));
                }
            }
        }
    } else if (assistAutoTrans_) {
        // Manuális mód: csak a kézzel beállított átmenet indul magától, a mix pontnál (a fix időpontú elem
        // manuális módban továbbra sem indul magától, ezért az a műsorvezetőre vár).
        const int onAir = onAirPlayer(), standby = standbyPlayer();
        if (onAir >= 0 && standby >= 0 && pendingStartRowId_ < 0) {
            PlayerWidget *p = players_[onAir];
            const Row *in = rowById(players_[standby]->rowId);
            if (in && !in->fixedAt.isValid() && customPairs_.value(in->id, -1) == p->rowId && !holdAfter(onAir)) {
                const qint64 mix = planFor(onAir, standby).mixOutFrames;
                const qint64 reach = p->playEnd() > eter::kRate ? std::min(mix, p->playEnd() - eter::kRate / 10) : mix;
                if (mix >= 0 && p->position() >= reach) {
                    const qint64 leftMs = std::max<qint64>(0, p->playEnd() - p->position()) * 1000 / eter::kRate;
                    elog::info(QStringLiteral("Lejátszás"),
                               QStringLiteral("Manuális mód: a kézzel beállított átmenet magától indul (%1)").arg(in->item.title));
                    startStandby(onAir, static_cast<int>(std::clamp<qint64>(leftMs, 50, fadeMs_)));
                }
            }
        }
    }
    soundCheckedMs_ = QDateTime::currentMSecsSinceEpoch();
    if (std::max({playerPeak[0], playerPeak[1], playerPeak[2], otherPeak}) > 0.0018f) lastSoundMs_ = soundCheckedMs_;   // −55 dBFS
    audioGuardTick();
    hookTick();
    guardDeadAir(playerPeak, otherPeak);
    guardStall(otherPeak);
    emergencyPlayoutTick();

    runOutFades();
    runVoiceTrack();
    runOverlays();
    updateCountdown();
    pumpLogger();

    // Előhallgatás
    auto &pfl = engine_.source(Engine::Pfl);
    float l, r;
    pfl.takePeaks(l, r);
    if (!pflActive_) {
        // a Mix editor előhallgatása használja a csatornát, vagy semmi sem szól rajta
    } else if (pfl.takeFinished()) {
        stopPfl();
    } else if (pfl.loaded() && pfl.duration() > 0) {
        pflProgress_->setValue(static_cast<int>(1000.0 * pfl.position() / pfl.duration()));
    }

    nextBtn_->setEnabled(standbyPlayer() >= 0);
    if (endBtn_) {
        const bool playing = onAirPlayer() >= 0;
        endBtn_->setEnabled(playing);
        endBtn_->setChecked(endArmed());
        fadeGoBtn_->setEnabled(standbyPlayer() >= 0 && !(fadeGoRow_ && !playing));
    }
    updatePlayerView();
    updateNowPlaying();
    // A playlist mini mix editorának előhallgatása: a lejátszófej valós időben (minden ütemben) halad.
    if (mini_ && mini_->isVisible())
        mini_->setPreviewHead(mixPage_->quickPreviewing(mini_->fromEntry(), mini_->toEntry()) ? mixPage_->previewOutMs() : -1);
    if (++clockDivider_ >= 6) {
        clockDivider_ = 0;
        updateClock();
        programTick();
        applySchedule();
        updateStartTimes();
        autoGenerate();
        runTimedEvents();
        expireLateAds();
        updateEmergency();
        // A főkapcsolót másik gép (szerver mód) vagy a távvezérlő is átállíthatta: tíz másodpercenként egyeztet.
        if (fixAutoBtn_ && ++fixSyncTick_ % 10 == 0 && fixAutoBtn_->isChecked() != fixAutoEnabled()) {
            fixAutoSwitched(fixAutoBtn_->isChecked());
            syncFixAutoUi();
            updateFixBar();
        }
        if (hardAction_ && fixSyncTick_ % 10 == 0) {
            if (hardSig_ != db_->setting(QStringLiteral("hard_time_events")) + db_->setting(QStringLiteral("hard_time_manual"))) hardTimeChanged();
            const QSignalBlocker b(hardAction_);
            hardAction_->setChecked(hardActiveAt(eter::now()));       // az időzített váltás is látszik a menüben
        }
        autoAdjustFixes();
        returnToPlaying();
        followPlaying();
        table_->viewport()->update();                       // haladási sávok, hátralévő idők
        // A szerkesztők 3 másodpercenként friss időpontokat kapnak (a becsült kezdések telnek).
        if (remote_ && remote_->clientCount() && ++remoteTick_ >= 17) {
            remoteTick_ = 0;
            remoteStateTimer_->start();
        }
        if (mini_) {
            const Row *a = rowById(expandedRowId_);
            mini_->setPlayhead(a && a->state == Row::Playing && a->player >= 0 ? players_[a->player]->position() * 1000 / eter::kRate : -1);
            mini_->setPreviewing(mixPage_->quickPreviewing(mini_->fromEntry(), mini_->toEntry()));
        }
    }
}

// ------------------------------------------------------- mini mix editor

// A sor után következő, még adásba kerülő elem (a Mix editor párjai is így képződnek).
int MainWindow::nextPlayableAfter(int index) const
{
    if (index < 0 || index >= rows_.size()) return -1;
    const Row &a = rows_[index];
    if (a.state != Row::Playing && a.state != Row::Cued && a.state != Row::Pending) return -1;
    if (a.parked) return -1;
    if (a.overlay && (a.overlayVoice >= 0 || overlayActive(index))) return -1;     // ráfektetett elem: nincs saját átmenete
    for (int j = index + 1; j < rows_.size(); ++j) {
        const Row &b = rows_[j];
        if (b.state != Row::Playing && b.state != Row::Cued && b.state != Row::Pending) continue;
        if (b.parked) continue;
        if (b.overlay && (b.overlayVoice >= 0 || overlayActive(j))) continue;
        return j;
    }
    return -1;
}

// ------------------------------------------------------- ráfektetett elemek

qint64 MainWindow::overlayStartMs(const Row &b, const Row *c) const
{
    // Az ütemező sweepere és a kért szám elé tett jingle vagy sweeper (a kézzel ráfektetett elem nem).
    if (!(b.scheduled || requestJingles_.contains(b.id)) || b.overlayOffsetMs != 0 || !c || !(c->item.kind.isEmpty() || c->item.kind == QLatin1String("music"))) return b.overlayOffsetMs;
    if (db_->setting("sweeper_align", "start") != QLatin1String("intro_end")) return 0;
    return Scheduler::sweeperIntroEndMs(b.item, c->item);
}

int MainWindow::beforeOverlays(int index) const
{
    while (index > 0 && index <= rows_.size() && rows_[index - 1].overlay) --index;
    return index;
}

QVector<int> MainWindow::overlaysOf(int index) const
{
    QVector<int> out;
    for (int j = index - 1; j >= 0 && rows_[j].overlay; --j)
        if (rows_[j].live()) out << rows_[j].id;
    return out;
}

bool MainWindow::overlayTargets(int index, int *a, int *c) const
{
    if (index < 0 || index >= rows_.size()) return false;
    const Row &r = rows_[index];
    if (!r.overlay) return false;
    const bool sounding = r.state == Row::Playing && r.overlayVoice >= 0;
    if (!sounding && !r.live()) return false;
    int ai = -1, ci = -1;
    // A kihagyott sorokat átlépi: azok nem szólnak.
    for (int j = index - 1; j >= 0; --j)
        if (!rows_[j].overlay && !rows_[j].parked) { ai = j; break; }
    // A célja a közvetlenül utána álló szám; ha az kimaradt (parkol, kihagyva), a ráfektetés sem szól – egy másik számra sem.
    for (int j = index + 1; j < rows_.size(); ++j) {
        if (rows_[j].overlay) continue;
        if (rows_[j].parked) break;
        const Row::State st = rows_[j].state;
        if (st == Row::Pending || st == Row::Cued || st == Row::Playing) ci = j;
        break;
    }
    if (a) *a = ai;
    if (c) *c = ci;
    return sounding || (ai >= 0 && ci >= 0);
}

void MainWindow::applyDuck()
{
    double gain = vtPlaying_ ? vtDuckGain_ : 1.0;
    for (const OverlayVoice &v : ovl_)
        if (v.rowId >= 0) gain = std::min(gain, v.duckGain);
    engine_.source(Engine::Player1).setDuck(static_cast<float>(gain));
    engine_.source(Engine::Player2).setDuck(static_cast<float>(gain));
    engine_.source(Engine::Player3).setDuck(static_cast<float>(gain));
}

bool MainWindow::startOverlay(Row &row)
{
    int voice = -1;
    for (int v = 0; v < Engine::kOverlayVoices; ++v)
        if (ovl_[v].rowId < 0) { voice = v; break; }
    if (voice < 0) return false;                       // mindkét csatorna foglalt: a következő körben újra
    if (!decideVersion(row)) {
        refreshTable();
        return false;
    }
    auto &src = engine_.source(static_cast<Engine::Channel>(Engine::Ovl1 + voice));
    std::string err;
    if (!src.load(row.item.path.toStdString(), &err)) {
        row.state = Row::Failed;
        db_->setEntryStatus(row.id, "skipped");
        sayError(QStringLiteral("Lejátszás"), TR("A ráfektetett elem nem tölthető be: %1").arg(QString::fromStdString(err)), 9000);
        refreshTable();
        return false;
    }
    src.setEnvelope(env::toSource(env::fromString(row.item.volumeEnv), eter::kRate));
    if (row.item.cueInMs > 0) src.seek(row.item.cueInMs * eter::kRate / 1000);
    src.setEnd(row.item.cueOutMs * eter::kRate / 1000);
    src.play();
    OverlayVoice &v = ovl_[voice];
    v.rowId = row.id;
    v.duckGain = std::pow(10.0, std::min(0.0, row.overlayDuckDb) / 20.0);
    v.logId = db_->logStart(row.item, row.id, 1, mode_ == Auto ? "auto" : "assist");
    row.state = Row::Playing;
    row.overlayVoice = voice;
    row.startedAt = eter::now();
    db_->setEntryStatus(row.id, "playing");
    applyDuck();
    refreshTable();
    return true;
}

void MainWindow::endOverlay(int voice, const QString &reason)
{
    OverlayVoice &v = ovl_[voice];
    if (v.rowId < 0) return;
    engine_.source(static_cast<Engine::Channel>(Engine::Ovl1 + voice)).unload();
    db_->logEnd(v.logId, reason);
    if (Row *row = rowById(v.rowId)) {
        row->state = Row::Played;
        row->overlayVoice = -1;
        db_->setEntryStatus(row->id, "played");
    }
    v = OverlayVoice();
    applyDuck();
    trimHistory();
    refreshTable();
}

// A ráfektetett elemek indítása és lezárása; a 30 ms-os időzítő hívja.
void MainWindow::runOverlays()
{
    for (int v = 0; v < Engine::kOverlayVoices; ++v) {
        if (ovl_[v].rowId < 0) continue;
        auto &src = engine_.source(static_cast<Engine::Channel>(Engine::Ovl1 + v));
        float l, r;
        src.takePeaks(l, r);
        ovlPeak_[0] = std::max(ovlPeak_[0], l);
        ovlPeak_[1] = std::max(ovlPeak_[1], r);
        if (src.takeFinished() || !src.playing()) endOverlay(v, "finished");
    }
    // A várakozó ráfektetett elemek közül az, amelyiknek eljött az ideje (a lista elejét elég nézni).
    int seen = 0;
    for (int i = 0; i < rows_.size(); ++i) {
        Row &b = rows_[i];
        if (b.state == Row::Played || b.state == Row::Skipped || b.state == Row::Failed) continue;
        if (++seen > 40) break;
        if (!b.overlay || b.state != Row::Pending || b.parked) continue;
        int ai = -1, ci = -1;
        if (!overlayTargets(i, &ai, &ci) || ci < 0) continue;
        const Row &c = rows_[ci];
        // „Kimarad” mód: ha a sweeper (azóta) nem fér el teljesen a szám intrója alatt, vagy nem zene jön utána, kimarad. Akkor dől el,
        // amikor a következő elem már betöltve van: addig a lista és az intró jelölője is változhat.
        if (b.scheduled && db_->setting("sweeper_intro_only", "1") == "2" && !Scheduler::sweeperInside(b.item, c.item)) {
            if (c.state == Row::Pending) continue;
            elog::info(QStringLiteral("Lejátszás"), QStringLiteral("„%1” sweeper kimaradt a „%2” előtt (nem fér el az intrója alatt)").arg(b.item.title, c.item.title));
            b.state = Row::Skipped;
            db_->setEntryStatus(b.id, "skipped");
            refreshTable();
            return;
        }
        // Az ütemező sweepere csak intróra fekszik rá: ha a következő számnak (azóta) nincs intrója, vagy a sweeper nem
        // fér bele, önálló elem lesz a szám előtt. Csak amíg van rá idő (a mix pont előtt legalább 5 mp-cel).
        if (b.scheduled && c.state != Row::Playing && db_->setting("sweeper_intro_only", "1") == "1"
            && !Scheduler::sweeperFits(b.item, c.item)) {
            bool late = false;
            if (ai >= 0 && rows_[ai].state == Row::Playing && rows_[ai].player >= 0 && c.state == Row::Cued && c.player >= 0) {
                const qint64 mix = planFor(rows_[ai].player, c.player).mixOutFrames;
                late = mix >= 0 && players_[rows_[ai].player]->position() > mix - 5 * eter::kRate;
            }
            if (!late) {
                elog::info(QStringLiteral("Lejátszás"), QStringLiteral("„%1” sweeper önállóan szól a „%2” előtt (a számnak nincs intrója, vagy rövidebb a sweepernél)")
                                                            .arg(b.item.title, c.item.title));
                setRowOverlay(b.id, false, 0, 0);
                return;
            }
        }
        const qint64 startMs = overlayStartMs(b, &c);
        const qint64 offsetFrames = startMs * eter::kRate / 1000;
        bool go = false;
        if (c.state == Row::Playing && c.player >= 0) {
            // A bejövő elem már szól: a mix ponthoz (az ő kezdetéhez) képest indul.
            const PlayerWidget *pc = players_[c.player];
            const qint64 elapsed = pc->position() - pc->cueFrame();
            if (elapsed > std::max<qint64>(offsetFrames, 0) + 3 * eter::kRate) {
                // Jóval elmúlt az ideje (például menet közben fektették rá): kimarad, nem szól bele utólag.
                b.state = Row::Skipped;
                db_->setEntryStatus(b.id, "skipped");
                sayWarning(QStringLiteral("Lejátszás"), TR("A ráfektetett „%1” kimaradt: az ideje már elmúlt.").arg(b.item.title), 9000);
                refreshTable();
                return;
            }
            go = startMs <= 0 || elapsed >= offsetFrames;
        } else if (startMs < 0 && ai >= 0 && rows_[ai].state == Row::Playing && rows_[ai].player >= 0
                   && c.state == Row::Cued && c.player >= 0) {
            // A mix pont előtt induló elem: a kimenő elem tervezett mix pontjához képest.
            const qint64 mix = planFor(rows_[ai].player, c.player).mixOutFrames;
            go = mix >= 0 && players_[rows_[ai].player]->position() >= mix + offsetFrames;
        }
        if (go) {
            startOverlay(b);
            return;                                    // egy körben egy indítás; a sorok közben frissültek
        }
    }
}

bool MainWindow::setRowOverlay(int rowId, bool on, qint64 offsetMs, double duckDb)
{
    Row *row = rowById(rowId);
    if (!row) return false;
    if (row->state != Row::Pending && row->state != Row::Cued) {
        say(TR("Csak várakozó elem fektethető rá az átmenetre."));
        return false;
    }
    const int index = indexOfRow(rowId);
    offsetMs = std::clamp<qint64>(offsetMs, -120000, 120000);
    duckDb = std::clamp(duckDb, -30.0, 0.0);
    if (on) {
        const bool was = row->overlay;
        row->overlay = true;
        int ai = -1, ci = -1;
        if (!overlayTargets(index, &ai, &ci)) {
            row->overlay = was;
            say(TR("Ráfektetni csak két elem közé lehet: kell előtte és utána is egy elem."));
            return false;
        }
        row->overlayOffsetMs = offsetMs;
        row->overlayDuckDb = duckDb;
        if (row->state == Row::Cued && row->player >= 0) {
            const int p = row->player;
            row->state = Row::Pending;
            row->player = -1;
            players_[p]->eject();
        }
    } else {
        if (!row->overlay) return true;
        // A két szomszéd közti egyedi átmenet a ráfektetéshez tartozott: a feloldással az is megszűnik.
        int ai = -1, ci = -1;
        overlayTargets(index, &ai, &ci);
        if (ai >= 0 && ci >= 0) {
            const Transition t = db_->transition(rows_[ci].id);
            if (t.toEntryId && t.fromEntryId == rows_[ai].id) db_->deleteTransition(rows_[ci].id);
        }
        row = rowById(rowId);
        row->overlay = false;
        row->overlayOffsetMs = 0;
        row->overlayDuckDb = 0;
    }
    db_->setEntryOverlay(rowId, on, offsetMs, duckDb);
    ++mixVersion_;
    reconcile();
    refreshTable();
    return true;
}

namespace {
// A mini mix editor jele a playlist sorának jobb szélén: két egymást keresztező hangerőgörbe (crossfade).
void drawCrossfadeIcon(QPainter *p, const QRectF &box, bool open)
{
    p->save();
    p->setRenderHint(QPainter::Antialiasing, true);
    const QRectF r(box.center().x() - 8, box.center().y() - 6, 16, 12);
    if (open) {
        p->setPen(Qt::NoPen);
        p->setBrush(theme::c(QColor(255, 255, 255, 40)));
        p->drawRoundedRect(r.adjusted(-4, -4, 4, 4), 4, 4);
    }
    p->setBrush(Qt::NoBrush);
    QPainterPath down, up;
    down.moveTo(r.topLeft());
    down.cubicTo(QPointF(r.left() + r.width() * 0.55, r.top()), QPointF(r.left() + r.width() * 0.45, r.bottom()), r.bottomRight());
    up.moveTo(r.bottomLeft());
    up.cubicTo(QPointF(r.left() + r.width() * 0.55, r.bottom()), QPointF(r.left() + r.width() * 0.45, r.top()), r.topRight());
    p->setPen(QPen(open ? theme::c(QColor(Qt::white)) : theme::c("#9aa3af"), 1.7, Qt::SolidLine, Qt::RoundCap));
    p->drawPath(down);
    p->setPen(QPen(open ? theme::c("#8fe0ff") : theme::c("#6f8fb0"), 1.7, Qt::SolidLine, Qt::RoundCap));
    p->drawPath(up);
    p->restore();
}

// „Megállás ez után” gomb: kikapcsolva halvány négyzet, bekapcsolva piros.
} // namespace

// Fix időpontú sor: az időben kiúsztat (HARD), vagy megvárja a szóló elemet (SOFT)? Az óra szlotja dönt, ha megadta;
// különben az általános szabály (Ütemező → Fix időpontkor).
bool MainWindow::fixFades(const Row &r) const
{
    if (r.trans.fixedMode == QLatin1String("hard")) return true;
    if (r.trans.fixedMode == QLatin1String("soft")) return false;
    return db_->setting("fixed_time_policy", "fade") == QLatin1String("fade");
}

bool MainWindow::isSoftFix(const Row &r) const
{
    return r.fixedAt.isValid() && r.timed != 2 && r.trans.fixedMode == QLatin1String("soft");
}

// A soft ablak két oldala: későbbi érkezés (softLateMs) és korábbi indulás (softEarlyMs). Az általános értékek a
// beállításokból (Ütemező → Szabályok → Soft fix pontok); a régi, egyetlen „soft_window_min” mindkét oldal alapja.
void MainWindow::refreshSoftGeneral() const
{
    const qint64 nowMs = QDateTime::currentMSecsSinceEpoch();
    if (softLateGen_ >= 0 && nowMs - softWindowAt_ <= 5000) return;
    const QString both = db_->setting(QStringLiteral("soft_window_min"), QStringLiteral("2"));
    softLateGen_ = std::clamp(db_->setting(QStringLiteral("soft_late_min"), both).toInt(), 0, 10);
    const int e = db_->setting(QStringLiteral("soft_early_min"), both).toInt();
    softEarlyGen_ = e >= ClockTrans::kSoftAny ? ClockTrans::kSoftAny : std::clamp(e, 0, 10);
    softWindowAt_ = nowMs;
}

qint64 MainWindow::softLateMs(const Row &r) const
{
    if (!isSoftFix(r)) return 0;
    if (r.trans.softWindowMin >= 0) return qint64(r.trans.softWindowMin) * 60000;
    refreshSoftGeneral();
    return qint64(softLateGen_) * 60000;
}

qint64 MainWindow::softEarlyMs(const Row &r) const
{
    if (!isSoftFix(r)) return 0;
    int m = r.trans.softEarlyMin;
    if (m < 0) {
        refreshSoftGeneral();
        m = softEarlyGen_;
    }
    return m >= ClockTrans::kSoftAny ? kSoftAnyMs : qint64(m) * 60000;
}

QString MainWindow::softWindowText(qint64 earlyMs, qint64 lateMs)
{
    if (earlyMs >= kSoftAnyMs) return TR("korábban bármennyivel, később legfeljebb %1 perc").arg(lateMs / 60000);
    if (earlyMs == lateMs) return TR("± %1 perc").arg(lateMs / 60000);
    return TR("korábban %1, később %2 perc").arg(earlyMs / 60000).arg(lateMs / 60000);
}

// Az üzemmódot követi: Automata módban be, Live Assist és Manuális módban ki (a kézi átkapcsolás a következő módváltásig él).
bool MainWindow::fixAutoFollows() const
{
    return db_->fixAutoFollows();
}

bool MainWindow::fixAutoEnabled() const
{
    if (fixAutoFollows()) return fixAutoOverride_ >= 0 ? fixAutoOverride_ == 1 : modeKind() == 2;
    return db_->setting(QStringLiteral("fix_auto_enabled"), QStringLiteral("1")) != QLatin1String("0");
}

// Tartós: az adatbázisba kerül (szerver módban minden gép ugyanazt látja), és a naplóba, hogy ki és honnan kapcsolta.
void MainWindow::setFixAutoEnabled(bool on, const QString &source)
{
    if (on != fixAutoEnabled() && fixAutoFollows()) {
        // Csak a következő módváltásig, csak ezen a gépen: utána megint az üzemmód dönt.
        const bool was = fixAutoEnabled();
        fixAutoOverride_ = on == (modeKind() == 2) ? -1 : on ? 1 : 0;
        storeFixOverride();
        elog::info(QStringLiteral("Pontos idő"), on ? TR("A fix pontok automatikus igazítása bekapcsolva (%1).").arg(source)
                                                    : TR("A fix pontok automatikus igazítása kikapcsolva (%1).").arg(source));
        say(fixAutoOverride_ < 0 ? (on ? TR("Automatikus igazítás: BE (az üzemmód szerint)") : TR("Automatikus igazítás: KI (az üzemmód szerint)"))
                                 : (on ? TR("Automatikus igazítás: BE, a következő módváltásig") : TR("Automatikus igazítás: KI, a következő módváltásig")), 6000);
        fixAutoSwitched(was);
    } else if (on != fixAutoEnabled()) {
        db_->setSetting(QStringLiteral("fix_auto_enabled"), on ? QStringLiteral("1") : QStringLiteral("0"));
        elog::info(QStringLiteral("Pontos idő"), on ? TR("A fix pontok automatikus igazítása bekapcsolva (%1).").arg(source)
                                                    : TR("A fix pontok automatikus igazítása kikapcsolva (%1).").arg(source));
        say(on ? TR("Automatikus igazítás: BE") : TR("Automatikus igazítás: KI – a program csak jelzi a fix pontok eltérését."), 6000);
        fixAutoSwitched(!on);
    }
    syncFixAutoUi();
    updateFixBar();
}

void MainWindow::syncFixAutoUi()
{
    const bool on = fixAutoEnabled();
    if (fixAutoAction_) {
        const QSignalBlocker b(fixAutoAction_);
        fixAutoAction_->setChecked(on);
    }
    if (fixAutoBtn_) {
        const QSignalBlocker b(fixAutoBtn_);
        fixAutoBtn_->setChecked(on);
        const QString name = on ? TR("Auto igazítás: BE") : TR("Auto igazítás: KI");
        plbar::makeTool(fixAutoBtn_, plbar::toolIcon(on ? plbar::Tool::AutoOn : plbar::Tool::AutoOff, on ? "#9ff0c0" : "#ffb3a5"), name,
                        TR("A fix pontok automatikus igazítása (kitöltés, rövidítés, csere). Kikapcsolva a program semmit nem "
                           "szúr be és nem vesz ki, csak jelzi az eltérést. Tartós: kikapcsolva marad, amíg vissza nem kapcsolják."));
        // Az ikon maga mutatja az állapotot: a bekapcsolt gomb nem kap kiemelt hátteret.
        if (fixAutoFollows())
            fixAutoBtn_->setToolTip(fixAutoBtn_->toolTip() + QLatin1Char('\n') + TR("Az üzemmódot követi: Automata módban be, Live Assist és Manuális módban ki."));
        fixAutoBtn_->setStatusTip(fixAutoFollows() ? TR("Az üzemmódot követi: Automata módban be, Live Assist és Manuális módban ki.") : QString());
        theme::rawCss(fixAutoBtn_);
        fixAutoBtn_->setStyleSheet(on ? QStringLiteral("QPushButton { border: 1px solid #2f9e5b; background: #173826; }")
                                      : QStringLiteral("QPushButton { border: 1px solid #e0533b; background: #3d1a14; }"));
    }
}

// A szóló elem után a következő nem indul magától: védett műsor vége, END, FADE + GO közben, illetve „Megállás ez után”
// (ezt Automata üzemmód átlépi, az END-et nem).
bool MainWindow::holdAfter(int player) const
{
    if (player < 0) return false;
    const int row = players_[player]->rowId;
    if (row == programHoldRow_ || (row && (row == endRow_ || row == fadeGoRow_))) return true;
    return !(mode_ == Auto && !semi_) && stopAfter_.contains(row);
}

bool MainWindow::endArmed() const
{
    const int onAir = onAirPlayer();
    return endRow_ && onAir >= 0 && players_[onAir]->rowId == endRow_;
}

void MainWindow::toggleEndAfter()
{
    const int onAir = onAirPlayer();
    const Row *row = onAir >= 0 ? rowById(players_[onAir]->rowId) : nullptr;
    if (!row) {
        say(TR("END: most nem szól elem."));
    } else if (endRow_ == row->id) {
        endRow_ = 0;
        say(TR("END visszavonva: a lejátszás „%1” után megy tovább.").arg(row->item.title));
    } else {
        endRow_ = row->id;
        fadeGoRow_ = 0;
        elog::info(QStringLiteral("Lejátszás"), QStringLiteral("END: megállás „%1” után").arg(row->item.title));
        say(TR("END: „%1” végigszól, utána a lejátszás megáll.").arg(row->item.title));
    }
}

void MainWindow::fadeAndGo()
{
    // Már fut: a kiúszó elem közben nem számít adásban lévőnek, a második nyomás ne indítsa el azonnal a következőt.
    if (fadeGoRow_) {
        for (auto *p : players_)
            if (p->rowId == fadeGoRow_ && p->isPlaying()) return;
        fadeGoRow_ = 0;                    // közben kézzel leállították
    }
    const int onAir = onAirPlayer();
    if (onAir < 0) {                       // nem szól semmi: mint a Következő
        next();
        return;
    }
    const Row *row = rowById(players_[onAir]->rowId);
    if (!row || players_[onAir]->isFading()) return;
    if (row->guarded)
        if (const Program *p = programById(row->programId); p && p->set.askNext && p->status == QLatin1String("running")) {
            askProgramNext(p->id);
            return;
        }
    if (standbyPlayer() < 0) {
        say(TR("Nincs készenlétben álló lejátszó."));
        return;
    }
    endRow_ = 0;
    fadeGoRow_ = row->id;
    elog::info(QStringLiteral("Lejátszás"), QStringLiteral("FADE + GO: „%1” kiúszik").arg(row->item.title));
    players_[onAir]->fadeOut(fadeMs_);
}

// A stop jel csak a még le nem futott, önálló (nem ráfektetett) elemeken van, amelyek után jön még valami.
bool MainWindow::canStopAfter(int index) const
{
    if (index < 0 || index >= rows_.size()) return false;
    const Row &r = rows_[index];
    if (r.overlay || !(r.state == Row::Pending || r.state == Row::Cued || r.state == Row::Playing)) return false;
    return nextPlayableAfter(index) >= 0 || stopAfter_.contains(r.id);
}

void MainWindow::toggleStopAfter(int rowId)
{
    const Row *row = rowById(rowId);
    if (!row) return;
    if (stopAfter_.remove(rowId)) {
        say(TR("„%1” után a lejátszás megy tovább.").arg(row->item.title));
    } else {
        stopAfter_.insert(rowId);
        say(TR("„%1” után megáll a lejátszás; a következő elem kézzel indul.").arg(row->item.title));
    }
    saveStopAfter();
    refreshTable();
}

void MainWindow::saveStopAfter()
{
    QStringList ids;
    for (int id : std::as_const(stopAfter_))
        if (rowById(id)) ids << QString::number(id);
    db_->setSetting("stop_after", ids.join(QLatin1Char(',')));
}

void MainWindow::toggleMini(int rowId)
{
    expandedRowId_ = expandedRowId_ == rowId ? -1 : rowId;
    refreshTable();
    if (miniView_ >= 0) {
        programmaticScroll_ = true;
        table_->scrollTo(table_->model()->index(miniView_, 0), QAbstractItemView::EnsureVisible);
        programmaticScroll_ = false;
    }
}

void MainWindow::updateMini()
{
    // A mini szerkesztő egyetlen, a táblázat nézetére helyezett widget (nem a táblázat cellawidgete):
    // a sorok újraépítése így nem törli és nem hozza létre újra, csak a helyére kerül.
    int wv = -1;
    for (int v = 0; v < view_.size(); ++v)
        if (view_[v].kind == ViewRow::Wave) wv = v;
    const int ai = wv >= 0 ? view_[wv].row : -1;
    const int bi = ai >= 0 ? nextPlayableAfter(ai) : -1;
    if (wv < 0 || bi < 0) {
        if (wv < 0 && expandedRowId_ >= 0 && !rowById(expandedRowId_)) expandedRowId_ = -1;
        miniView_ = -1;
        if (mini_) {
            if (mixPage_->quickPreviewing(mini_->fromEntry(), mini_->toEntry())) mixPage_->stopPreview();
            mini_->hide();
        }
        return;
    }
    const Row &a = rows_[ai], &b = rows_[bi];
    if (!mini_) {
        auto *m = new MiniMix(table_->viewport());
        mini_ = m;
        connect(m, &MiniMix::mixChanged, this, [this, m](qint64 ms) {
            const int from = m->fromEntry(), to = m->toEntry();
            // A mentés újraépíti a listát: ne a widget saját eseménykezelője alatt történjen.
            QTimer::singleShot(0, this, [this, from, to, ms] { mixPage_->quickSetMix(from, to, ms); });
        });
        connect(m, &MiniMix::previewRequested, this, [this, m] {
            if (pflActive_) stopPfl();
            mixPage_->quickPreviewToggle(m->fromEntry(), m->toEntry());
            m->setPreviewing(mixPage_->quickPreviewing(m->fromEntry(), m->toEntry()));
        });
        connect(m, &MiniMix::previewFromRequested, this, [this, m](qint64 outMs) {
            if (pflActive_) stopPfl();
            mixPage_->quickPreviewFrom(m->fromEntry(), m->toEntry(), outMs);
            m->setPreviewing(mixPage_->quickPreviewing(m->fromEntry(), m->toEntry()));
        });
        connect(m, &MiniMix::resetRequested, this, [this, m] {
            const int from = m->fromEntry(), to = m->toEntry();
            QTimer::singleShot(0, this, [this, from, to] { mixPage_->quickReset(from, to); });
        });
        connect(m, &MiniMix::editorRequested, this, [this, m] {
            const int from = m->fromEntry(), to = m->toEntry();
            QTimer::singleShot(0, this, [this, from, to] {
                mixPage_->selectEntries(from, to);
                showPage(2);
            });
        });
    }
    miniView_ = wv;
    MixParams p;
    int kind = 0;
    if (mixPage_->quickParams(a.id, b.id, &p, &kind))
        mini_->setPair(a.id, b.id, a.item.title, b.item.title, p, kind);
    qint64 da = 0, dbur = 0;
    const QVector<float> pa = mixPage_->quickWave(a.item, &da), pb = mixPage_->quickWave(b.item, &dbur);
    mini_->setWaves(pa, da, pb, dbur);
    mini_->setPreviewing(mixPage_->quickPreviewing(a.id, b.id));
    placeMini();
}

void MainWindow::placeMini()
{
    if (!mini_) return;
    if (miniView_ < 0 || miniView_ >= table_->rowCount()) {
        mini_->hide();
        return;
    }
    const QRect r = table_->visualRect(table_->model()->index(miniView_, 0));
    if (!r.isValid()) {
        mini_->hide();
        return;
    }
    const QRect g(0, r.top(), table_->viewport()->width(), r.height());
    if (mini_->geometry() != g) mini_->setGeometry(g);
    if (!mini_->isVisible()) mini_->show();
}

void MainWindow::expandStandbyTransition()
{
    // A készenlétben álló sor; ha nincs (minden lejátszó foglalt), az első várakozó.
    for (const Row::State want : {Row::Cued, Row::Pending})
        for (const Row &r : rows_)
            if (r.state == want && !r.parked) {
                if (expandedRowId_ != r.id) toggleMini(r.id);
                return;
            }
}

bool MainWindow::miniOpen() const { return mini_ && miniView_ >= 0; }

MiniMixCanvas *MainWindow::miniCanvas() { return mini_ ? mini_->canvas() : nullptr; }

// ------------------------------------------------------- a sorok rajza

static QColor mixColor(const QColor &a, const QColor &b, double t)
{
    return QColor(int(a.red() + (b.red() - a.red()) * t), int(a.green() + (b.green() - a.green()) * t),
                  int(a.blue() + (b.blue() - a.blue()) * t));
}

static QString mmss(qint64 ms)
{
    ms = std::max<qint64>(0, ms);
    return QStringLiteral("%1:%2").arg(ms / 60000).arg(ms / 1000 % 60, 2, 10, QLatin1Char('0'));
}

// A playlist-sor rajzolása a beállított betűmérettel: a sort a mérettel arányosan nagyítjuk/kicsinyítjük, így a kiosztás
// (térközök, oszlopok) a betűvel együtt arányos marad, bármilyen felbontáson.
void MainWindow::paintPlaylistRow(QPainter *p, const QStyleOptionViewItem &opt, int v) const
{
    const bool wave = v >= 0 && v < view_.size() && view_[v].kind == ViewRow::Wave;
    const double s = wave ? 1.0 : playlistScale();
    QStyleOptionViewItem o = opt;
    if (!plFont_.isEmpty()) o.font.setFamily(plFont_);
    if (qFuzzyCompare(s, 1.0)) {
        paintPlaylistRowAt(p, o, v);
        return;
    }
    p->save();
    p->setClipRect(opt.rect);
    p->translate(opt.rect.topLeft());
    p->scale(s, s);
    o.rect = QRect(0, 0, int(std::ceil(opt.rect.width() / s)), int(std::ceil(opt.rect.height() / s)));
    paintPlaylistRowAt(p, o, v);
    p->restore();
}

QString MainWindow::playlistFontFamily() { return QSettings().value("playlist/fontFamily").toString(); }
int MainWindow::playlistFontPx() { return std::clamp(QSettings().value("playlist/fontPx", 13).toInt(), 10, 22); }

void MainWindow::applyListFonts()
{
    if (library_) library_->applyFont();
    for (CartButton *b : findChildren<CartButton *>()) b->update();
}

void MainWindow::applyPlaylistFont()
{
    const QString family = playlistFontFamily();
    const int px = playlistFontPx();
    if (family == plFont_ && px == plPx_) return;
    plFont_ = family;
    plPx_ = px;
    const int keep = selectedRowId();
    applyRowHeights();
    table_->viewport()->update();
    if (keep >= 0) selectRowId(keep);
    followPlaying();
}

void MainWindow::paintPlaylistRowAt(QPainter *p, const QStyleOptionViewItem &opt, int v) const
{
    if (v < 0 || v >= view_.size()) return;
    const ViewRow &vr = view_[v];
    // A sorok listája és a nézet egy pillanatra eltérhet (a frissítés előtt): ilyenkor nincs mit rajzolni.
    if ((vr.kind == ViewRow::Item || vr.kind == ViewRow::Wave) && (vr.row < 0 || vr.row >= rows_.size())) return;
    if (vr.kind == ViewRow::Header && (vr.first < 0 || vr.first + vr.count > rows_.size() || vr.count <= 0)) return;
    if (vr.kind == ViewRow::Note && (vr.first < 0 || vr.first >= rows_.size())) return;
    const QRect r = opt.rect;
    const bool selected = opt.state & QStyle::State_Selected;
    // A kijelölés színe: saját állapotszín, különben áttetsző fehér.
    auto selFill = [] { QColor c = theme::stateColor("selected"); if (!c.isValid()) return theme::c(QColor(255, 255, 255, 26)); c.setAlpha(70); return c; };
    auto selLine = [] { const QColor c = theme::stateColor("selected"); return c.isValid() ? c : theme::c(QColor(255, 255, 255, 170)); };
    const QColor panel = theme::c("#1b1e24"), line = theme::c("#0f1114");
    // Betűk: a hangtár listájához igazodnak (az alkalmazás betűje 13 px, normál vastagság; a számok ugyanez a betű, 12 px).
    QFont sans = opt.font, sansBold = opt.font, small = opt.font, titleF = opt.font, mono(theme::baseFamily()), monoBig(theme::baseFamily()), monoSmall(theme::baseFamily());
    sans.setPixelSize(13);
    titleF.setPixelSize(13);
    sansBold.setPixelSize(13);
    sansBold.setWeight(QFont::DemiBold);          // csak a csoportfejlécekhez, nyilakhoz, ikonokhoz
    small.setPixelSize(12);
    mono.setPixelSize(12);
    monoBig.setPixelSize(13);
    monoSmall.setPixelSize(10);
    p->save();
    p->setClipRect(r);

    if (vr.kind == ViewRow::Hour) {
        p->fillRect(r, theme::c("#121418"));
        p->fillRect(QRect(r.left(), r.bottom(), r.width(), 1), theme::c("#30353e"));
        const int key = vr.hourKey;
        const QDate d = eter::keyDate(key);
        QString text = eter::keyHourName(key) + QStringLiteral(" – ") + eter::keyStart(key).addSecs(3600).toString(QStringLiteral("HH:mm"));
        if (d.isValid() && d != eter::now().date()) text += QStringLiteral("  ·  ") + formatDateLong(d);
        p->setFont(monoSmall);
        p->setPen(theme::c("#c9ced6"));
        p->drawText(r.adjusted(12, 0, -12, 0), Qt::AlignLeft | Qt::AlignVCenter, text);
        p->restore();
        return;
    }
    if (vr.kind == ViewRow::Wave) {
        p->fillRect(r, theme::c("#101215"));
        p->restore();
        return;
    }
    if (vr.kind == ViewRow::Note) {
        // Az órasémák „Jegyzet” eleme: csak felirat az alatta álló elem előtt.
        const Row &next = rows_[vr.first];
        const bool done = next.state != Row::Pending && next.state != Row::Cued && next.state != Row::Playing;
        p->fillRect(r, theme::c("#1d1a12"));
        p->fillRect(QRect(r.left(), r.top(), 5, r.height()), theme::c("#c9a04a"));
        if (selected) {
            p->fillRect(r, mixColor(theme::c("#1d1a12"), theme::c("#c9a04a"), 0.30));
            p->fillRect(QRect(r.left(), r.top(), 5, r.height()), theme::c("#e0b85c"));
        }
        p->fillRect(QRect(r.left(), r.bottom(), r.width(), 1), theme::c("#30353e"));
        if (done) p->setOpacity(0.5);
        QFont f = sans;
        f.setItalic(true);
        p->setFont(f);
        p->setPen(theme::c("#e8d6a8"));
        const QString text = QStringLiteral("✎  ") + QString(next.note).replace(QLatin1Char('\n'), QStringLiteral("  ·  "));
        p->drawText(r.adjusted(14, 0, -12, 0), Qt::AlignLeft | Qt::AlignVCenter,
                    QFontMetrics(f).elidedText(text, Qt::ElideRight, r.width() - 26));
        p->restore();
        return;
    }

    if (vr.kind == ViewRow::Header) {
        const Row &head = rows_[vr.first];
        const bool open = expanded_.contains(head.groupId);
        qint64 frames = 0;
        int done = 0, playing = -1, cued = -1, firstLive = vr.first;
        QString nowTitle;
        bool foundLive = false, adBlock = false;
        for (int i = vr.first; i < vr.first + vr.count; ++i) {
            const Row &m = rows_[i];
            frames += runFrames(m.item, m.frames);
            if (m.state == Row::Playing) { playing = m.player; nowTitle = m.item.title; }
            else if (m.state == Row::Cued) { if (cued < 0) cued = m.player; }
            else if (m.state != Row::Pending) ++done;
            if (!foundLive && (m.state == Row::Playing || m.state == Row::Cued || m.state == Row::Pending)) { firstLive = i; foundLive = true; }
            if (m.item.kind == QLatin1String("ad")) adBlock = true;
        }
        QColor bg = theme::c("#262b34"), stripe = theme::c("#8a93a0"), statusColor = theme::c("#c9ced6");
        if (adBlock) { const QColor c = theme::stateColor("ad").isValid() ? theme::stateColor("ad") : theme::amber; bg = mixColor(panel, c, 0.16); stripe = c; }   // reklámblokk
        if (head.programId) { bg = theme::c("#16283a"); stripe = theme::blue; }
        QString status;
        if (playing >= 0) { status = TR("ADÁSBAN · %1/%2").arg(done + 1).arg(vr.count); bg = mixColor(panel, theme::amber, 0.42); stripe = theme::amber; statusColor = theme::c(QColor(Qt::white)); }
        else if (done == vr.count) { status = TR("lejátszva"); p->setOpacity(0.55); }
        else if (cued >= 0) { status = TR("KÉSZENLÉT · %1").arg(cued + 1); bg = mixColor(panel, theme::blue, 0.30); stripe = theme::blue; statusColor = theme::c(QColor(Qt::white)); }
        else if (done > 0) status = TR("%1/%2 lejátszva").arg(done).arg(vr.count);
        p->fillRect(r, bg);
        p->fillRect(QRect(r.left(), r.top(), 5, r.height()), stripe);
        p->fillRect(QRect(r.left(), r.bottom(), r.width(), 1), line);
        int x = r.left() + 13;
        p->setFont(mono);
        p->setPen(theme::c("#e8eaed"));
        p->drawText(QRect(x, r.top(), 74, r.height()), Qt::AlignVCenter, firstLive < startText_.size() ? startText_[firstLive] : QString());
        x += 82;
        const int right = r.right() - 10;
        p->setFont(sans);
        p->setPen(statusColor);
        p->drawText(QRect(right - 118, r.top(), 118, r.height()), Qt::AlignVCenter, status);
        p->setFont(monoBig);
        p->setPen(theme::c("#e8eaed"));
        p->drawText(QRect(right - 118 - 70, r.top(), 64, r.height()), Qt::AlignVCenter | Qt::AlignRight,
                    head.programId ? ProgramDialog::span(frames * 1000 / eter::kRate) : theme::formatTime(frames));
        p->setFont(sans);
        p->setPen(theme::c("#9aa3af"));
        p->drawText(QRect(right - 118 - 70 - 80, r.top(), 74, r.height()), Qt::AlignVCenter | Qt::AlignRight, TR("%1 elem").arg(vr.count));
        // Reklámblokk: a tartalom hossza a célhoz képest és az alul-/túltöltés vagy késés jelzése.
        const BlockBadge badge = blockBadge(vr.first, vr.count);
        int badgeSpace = 0;
        if (!badge.text.isEmpty()) {
            const int bw = QFontMetrics(sansBold).horizontalAdvance(badge.text) + 16, bx = right - 118 - 70 - 80 - 8 - bw;
            const QRect box(bx, r.center().y() - 10, bw, 20);
            p->setPen(Qt::NoPen);
            p->setBrush(badge.back);
            p->drawRoundedRect(box, 4, 4);
            p->setBrush(Qt::NoBrush);
            p->setFont(sansBold);
            p->setPen(badge.fore);
            p->drawText(box, Qt::AlignCenter, badge.text);
            badgeSpace = bw + 8;
            if (r.width() >= 760) {
                const int lw = QFontMetrics(mono).horizontalAdvance(badge.length) + 8;
                p->setFont(mono);
                p->setPen(theme::c("#c9ced6"));
                p->drawText(QRect(bx - lw - 6, r.top(), lw, r.height()), Qt::AlignVCenter | Qt::AlignRight, badge.length);
                badgeSpace += lw + 6;
            }
        }
        QString title = QStringLiteral("%1  %2").arg(open ? QStringLiteral("▾") : QStringLiteral("▸"), head.groupName);
        if (!badge.expected.isEmpty()) title += QStringLiteral(" · ") + badge.expected;
        if (!open && !nowTitle.isEmpty()) title += TR("  –  most: %1").arg(nowTitle);
        if (head.programId) {
            theme::icon(theme::Icon::Shield, theme::blueSoft).paint(p, QRect(x, r.center().y() - 7, 16, 16));
            x += 22;
        }
        p->setFont(sansBold);
        p->setPen(theme::c("#f3f4f6"));
        const int tw = right - 118 - 70 - 80 - x - 8 - badgeSpace;
        p->drawText(QRect(x, r.top(), tw, r.height()), Qt::AlignVCenter, QFontMetrics(sansBold).elidedText(title, Qt::ElideRight, tw));
        if (selected) {
            p->setOpacity(1.0);
            p->fillRect(r, theme::c(QColor(255, 255, 255, 26)));
            p->setPen(theme::c(QColor(255, 255, 255, 170)));
            p->setBrush(Qt::NoBrush);                      // a típusikon ecsetje ne töltse ki a sort
        p->drawRect(r.adjusted(0, 0, -1, -1));
        }
        p->restore();
        return;
    }

    // Elem
    const int i = vr.row;
    const Row &row = rows_[i];
    const bool member = row.groupId && vr.count > 0;
    QColor cat(row.item.color);
    if (!cat.isValid()) cat = theme::c("#8a93a0");
    const bool strong = row.item.kind != QLatin1String("music");
    QColor bg = mixColor(panel, cat, strong ? 0.34 : 0.16), stripe = cat, statusColor("#c9ced6");
    QString status;
    bool dim = false;
    switch (row.state) {
    case Row::Playing: {
        const bool out = row.player >= 0 && leaving(row.player);
        // A teljes sor a lejátszó színét kapja (nem csak a bal csík): A/B/C a Beállítások → Megjelenés szerinti színnel.
        stripe = theme::stateColor("onair").isValid() ? theme::stateColor("onair") : row.player >= 0 ? playerColor(row.player) : theme::amber;
        bg = mixColor(panel, stripe, out ? 0.22 : 0.45);
        status = rowPlayerStatus(row);
        statusColor = out ? theme::amberSoft : theme::c(QColor(Qt::white));
        break;
    }
    case Row::Cued: {
        const bool standby = standbyPlayer() == row.player;
        stripe = theme::stateColor("next").isValid() ? theme::stateColor("next") : row.player >= 0 ? playerColor(row.player) : theme::blue;
        bg = mixColor(panel, stripe, standby ? 0.32 : 0.16);
        status = rowPlayerStatus(row);
        statusColor = standby ? theme::c(QColor(Qt::white)) : theme::blueSoft;
        break;
    }
    case Row::Pending:
        if (row.parked) { status = row.trans.adjust == ClockTrans::Out ? TR("auto kivette") : TR("kihagyva"); dim = true; }
        else if (row.fixedAt.isValid()) { status = TR("FIX %1").arg(row.fixedAt.toString("HH:mm:ss")); statusColor = theme::amberSoft; }
        else if (row.fixedRaw.isValid()) status = TR("FIX KI %1").arg(row.fixedRaw.toString("HH:mm"));
        // Saját állapotszínek (Beállítások → Megjelenés → Üzemi színek): fix idejű, reklám, letiltott.
        if (const QColor c = theme::stateColor(row.parked || !row.item.enabled ? "disabled" : row.fixedAt.isValid() ? "fixed"
                                               : row.item.kind == QLatin1String("ad") ? "ad" : ""); c.isValid()) {
            stripe = c;
            bg = mixColor(panel, c, 0.30);
        }
        if (!row.item.enabled && status.isEmpty()) { status = TR("letiltva"); dim = true; }
        break;
    default:
        break;
    }
    // Túllógás a HARD pont előtt: előre jelzett kihagyás (áthúzva) vagy a belelógó utolsó elem része.
    if (row.live() && programMiss_.contains(row.id)) {
        status = TR("kimarad: védett műsor");
        dim = true;
        statusColor = theme::c("#c9ced6");
        titleF.setStrikeOut(true);
    } else if (const auto ov = overrun_.constFind(row.id); ov != overrun_.cend() && row.live()) {
        status = ov->text;
        if (ov->skip) {
            dim = true;
            statusColor = theme::c("#c9ced6");
            titleF.setStrikeOut(true);
        } else {
            statusColor = theme::amberSoft;
        }
    } else if (row.trans.filler && row.live()) {
        status = TR("töltelék");
        statusColor = theme::c("#9fd0ff");
    } else if (row.trans.adjust == ClockTrans::In && row.state == Row::Pending && status.isEmpty()) {
        status = TR("auto betette");
        statusColor = theme::c("#9fd0ff");
    }
    switch (row.state) {
    case Row::Played: status = TR("lejátszva"); dim = true; break;
    case Row::Skipped: status = TR("kihagyva"); dim = true; break;
    case Row::Failed:
        bg = mixColor(panel, theme::c("#e5484d"), 0.22);
        stripe = theme::c("#e5484d");
        status = TR("hibás fájl");
        statusColor = theme::c("#ffb4ae");
        break;
    default:
        break;
    }
    if (noVersion_.contains(row.id) && row.live()) {
        dim = true;
        status = TR("nincs változata");
        statusColor = theme::c("#ffb4ae");
    }
    if (rowMissing(row)) {
        // A fájl nem érhető el: adásba kerülésekor kimaradna.
        const QColor warn = theme::stateColor("warning").isValid() ? theme::stateColor("warning") : theme::c("#e5484d");
        bg = mixColor(panel, warn, 0.30);
        stripe = warn;
        status = TR("HIÁNYZÓ FÁJL");
        statusColor = theme::stateColor("warning").isValid() ? theme::readable(warn, bg, 4.5) : theme::c("#ffb4ae");
    }
    const QColor purple = theme::c("#b99cff");
    const bool ovlActive = row.overlay && (row.overlayVoice >= 0 || overlayActive(i));
    if (ovlActive && row.state == Row::Playing) {
        bg = mixColor(panel, purple, 0.45);
        stripe = purple;
        status = TR("RÁFEKTETVE · SZÓL");
        statusColor = theme::c(QColor(Qt::white));
    } else if (ovlActive) {
        bg = mixColor(panel, purple, 0.20);
        stripe = purple;
        status = TR("RÁFEKTETVE");
        statusColor = theme::c("#ddd2ff");
    }
    // Lejátszott sor saját színnel (Beállítások → Megjelenés, vagy a NexGen séma ciánkékje): halványítás helyett.
    if (row.state == Row::Played) {
        const QColor played = theme::playedColor();
        if (played.isValid()) {
            dim = false;
            bg = mixColor(panel, played, 0.30);
            stripe = played;
            statusColor = played.lighter(130);
        }
    }
    // Váltakozó sorháttér a playlistben is (Megjelenés → Listák); a szóló és a betöltött sor színe marad.
    if (theme::listStyle().stripes && theme::listStyle().playlist && v % 2 && row.state != Row::Playing && row.state != Row::Cued) {
        bg = mixColor(bg, QColor(0, 0, 0), panel.lightness() < 128 ? 0.28 : 0.08);
    }
    if (playlistView_ != 0) {
        // Tömör (egysoros) és kártya nézet: ugyanazok az állapotszínek és jelzések, más elrendezéssel.
        const QString startTxt = i < startText_.size() ? startText_[i] : QString();
        const bool compact = playlistView_ == 1;
        const bool ovlIndent = row.overlay && (ovlActive || dim);
        const bool canExpand = nextPlayableAfter(i) >= 0;
        const QColor sub = theme::c("#c3c8d0");
        // az elem melletti jelzések (IDŐZÍTÉS, FIX, KÉRÉS, ...), mint a normál nézetben
        QStringList chips;
        QVector<QColor> chipColors;
        if (row.guarded && !dim) { chips << TR("VÉDETT"); chipColors << theme::blue; }
        if (rowLock(row) && !dim) { chips << TR("ZÁROLT"); chipColors << theme::blueSoft; }
        if (row.timed) { chips << TR("IDŐZÍTÉS"); chipColors << theme::c("#5cb0ff"); }
        if (row.fixedAt.isValid()) { chips << QStringLiteral("FIX"); chipColors << theme::amber; }
        if (requestEntries_.contains(row.id) || requestJingles_.contains(row.id)) { chips << TR("KÉRÉS"); chipColors << theme::c("#4cc38a"); }
        if (const QString rc = rotChip(row); !rc.isEmpty()) { chips << rc; chipColors << theme::c("#7a6bd8"); }
        if (eter::isLineUrl(row.item.path.toStdString())) { chips << TR("VONALBEMENET"); chipColors << theme::c("#3fd0b5"); }
        else if (eter::isLineUrl(row.item.path.toStdString())) { chips << TR("VONALBEMENET"); chipColors << theme::c("#3fd0b5"); }
        else if (eter::isStreamUrl(row.item.path.toStdString())) { chips << TR("ÉLŐ STREAM"); chipColors << theme::c("#3fd0b5"); }
        for (const FixInfo &f : fixes_)
            if (f.rowId == row.id && std::llabs(f.diffMs) >= 5000) {
                chips << (f.diffMs > 0 ? QStringLiteral("−") : QStringLiteral("+")) + mmss(std::llabs(f.diffMs));
                chipColors << (f.diffMs > 0 ? theme::c("#e5484d") : theme::amber);
            }
        if (const QString st = stretchText(row); !st.isEmpty()) { chips << st; chipColors << theme::c("#2b7f95"); }
        if (vtFrom_.contains(row.id)) { chips << QStringLiteral("VT"); chipColors << theme::c("#f472b6"); }
        const bool mixOffRow = mixOff_.contains(row.id);
        if (customFrom_.contains(row.id)) {
            // Manuális módban magától induló átmenet: „MIX ▶”, zölden.
            const bool go = assistAutoGo(row.id);
            chips << (go ? QStringLiteral("MIX ▶") : QStringLiteral("MIX"));
            chipColors << (go ? theme::green : theme::c("#9aa3af"));
        }
        if (row.overlay && !ovlActive && !dim) { chips << TR("RÁF"); chipColors << purple; }
        // az átmenet jelzése (↝ intróra, egymás után, ...)
        QString transNote;
        {
            const ClockTrans t = effTrans(row);
            if (!row.overlay && !t.isAuto())
                transNote = t.in == QLatin1String("cut") ? TR("kiúsztat")
                          : t.in == QLatin1String("outro") ? TR("a végére")
                          : t.in == QLatin1String("after") || t.out == QLatin1String("after") ? TR("egymás után")
                          : t.out == QLatin1String("intro") ? QStringLiteral("↝ ") + TR("intróra") : QString();
        }
        if (!transNote.isEmpty()) { chips << transNote; chipColors << theme::c("#4a78a8"); }
        // haladás és hátralévő idő
        double progress = -1;
        QString remain;
        if (row.state == Row::Playing && row.overlayVoice >= 0) {
            auto &src = const_cast<eter::Engine &>(engine_).source(static_cast<eter::Engine::Channel>(eter::Engine::Ovl1 + row.overlayVoice));
            const qint64 dur = src.playEnd(), pos = src.position();
            if (dur > 0) { progress = std::clamp(double(pos) / double(dur), 0.0, 1.0); remain = QStringLiteral("−") + mmss((dur - pos) * 1000 / eter::kRate); }
        } else if (row.state == Row::Playing && row.player >= 0) {
            const PlayerWidget *pw = players_[row.player];
            const qint64 dur = pw->playEnd(), pos = pw->position();
            if (dur > 0) { progress = std::clamp(double(pos) / double(dur), 0.0, 1.0); remain = QStringLiteral("−") + mmss(qint64(double(dur - pos) / pw->tempo()) * 1000 / eter::kRate); }
        }
        const QString lenTxt = lengthText(row);
        auto drawChips = [&](int &right, int cy, int boxH) {
            p->setFont(monoSmall);
            for (int c = 0; c < chips.size(); ++c) {
                const int w = QFontMetrics(monoSmall).horizontalAdvance(chips[c]) + 12;
                const QRect box(right - w, cy - boxH / 2, w, boxH);
                const bool off = mixOffRow && chips[c] == QLatin1String("MIX");
                p->fillRect(box, off ? mixColor(panel, theme::c("#4a5160"), 0.5) : mixColor(panel, chipColors[c], 0.55));
                p->setPen(off ? theme::c("#8a93a0") : theme::c(QColor(Qt::white)));
                p->drawText(box, Qt::AlignCenter, chips[c]);
                if (off) p->drawLine(box.left() + 4, box.center().y(), box.right() - 4, box.center().y());
                right -= w + 4;
            }
        };
        if (dim) p->setOpacity(0.55);
        if (compact) {
            p->fillRect(r, bg);
            int x = r.left();
            if (member) { p->fillRect(QRect(x, r.top(), 3, r.height()), theme::c("#8a93a0")); x += 8; }
            if (ovlIndent) { p->fillRect(QRect(x + 3, r.top(), 2, r.height()), mixColor(panel, purple, 0.7)); x += 12; }
            p->fillRect(QRect(x, r.top(), 4, r.height()), stripe);
            p->fillRect(QRect(r.left(), r.bottom(), r.width(), 1), line);
            if (stopAfter_.contains(row.id)) p->fillRect(QRect(r.left(), r.bottom() - 1, r.width(), 2), theme::c("#e5484d"));   // itt megáll
            x += 12;
            QFont m12 = mono;
            m12.setPixelSize(12);
            p->setFont(m12);
            p->setPen(theme::c("#e8eaed"));
            p->drawText(QRect(x, r.top(), 64, r.height()), Qt::AlignLeft | Qt::AlignVCenter, startTxt);
            x += 68;
            p->fillRect(QRect(x, r.center().y() - 4, 8, 8), cat);
            x += 14;
            int right = r.right() - 4;
            if (canExpand) drawCrossfadeIcon(p, QRectF(r.right() - 30, r.top(), 26, r.height()), row.id == expandedRowId_);
            right = r.right() - 64;
            p->setFont(m12);
            p->setPen(theme::c(QColor(Qt::white)));
            p->drawText(QRect(right - 44, r.top(), 44, r.height()), Qt::AlignRight | Qt::AlignVCenter, remain.isEmpty() ? lengthMain(row, nullptr) : remain);
            right -= 52;
            if (row.item.introLenMs() > 0 && !row.overlay && row.item.kind == QLatin1String("music")) {
                // az intró hossza a kezdőponttól (mint a normál nézet első oszlopának alján)
                const QString it = TR("intro %1").arg(mmss(row.item.introLenMs()));
                p->setFont(monoSmall);
                p->setPen(sub);
                const int w = QFontMetrics(monoSmall).horizontalAdvance(it) + 4;
                p->drawText(QRect(right - w, r.top(), w, r.height()), Qt::AlignRight | Qt::AlignVCenter, it);
                right -= w + 10;
            }
            if (!status.isEmpty()) {
                QFont st = small;
                st.setPixelSize(11);
                st.setWeight(QFont::DemiBold);
                p->setFont(st);
                p->setPen(statusColor);
                const int w = QFontMetrics(st).horizontalAdvance(status) + 4;
                p->drawText(QRect(right - w, r.top(), w, r.height()), Qt::AlignRight | Qt::AlignVCenter, status);
                right -= w + 10;
            }
            drawChips(right, r.center().y(), 14);
            const int tw = std::max(40, right - 8 - x);
            const QFont tf = titleF;
            const QString title = QFontMetrics(tf).elidedText(listTitle(row.item), Qt::ElideRight, tw);
            p->setFont(tf);
            p->setPen(theme::c("#f3f4f6"));
            p->drawText(QRect(x, r.top(), tw, r.height()), Qt::AlignLeft | Qt::AlignVCenter, title);
            const int tl = QFontMetrics(tf).horizontalAdvance(title);
            if (!row.item.artist.isEmpty() && tw - tl > 40) {
                p->setFont(sans);
                p->setPen(sub);
                p->drawText(QRect(x + tl + 6, r.top(), tw - tl - 6, r.height()), Qt::AlignLeft | Qt::AlignVCenter,
                            QFontMetrics(sans).elidedText(QStringLiteral("– ") + row.item.artist, Qt::ElideRight, tw - tl - 6));
            }
            if (progress >= 0) {
                p->fillRect(QRect(r.left(), r.bottom() - 2, r.width(), 2), QColor(0, 0, 0, 90));
                p->fillRect(QRect(r.left(), r.bottom() - 2, int(r.width() * progress), 2), theme::c(QColor(Qt::white)));
            }
            if (selected) {
                p->setOpacity(1.0);
                p->fillRect(r, selFill());
                p->setPen(selLine());
                p->setBrush(Qt::NoBrush);
                p->drawRect(r.adjusted(0, 0, -1, -1));
            }
            p->restore();
            return;
        }
        // Kártya: balra idősáv a kezdési idővel, jobbra a lekerekített kártya.
        p->fillRect(r, panel);
        const bool playing = row.state == Row::Playing;
        const bool standby = row.state == Row::Cued && standbyPlayer() == row.player;
        const QColor railColor = playing ? stripe : row.fixedAt.isValid() ? theme::amber : theme::c("#30353e");
        p->fillRect(QRect(r.left() + 8, r.top(), 2, r.height()), railColor);
        p->setFont(mono);
        p->setPen(playing || row.fixedAt.isValid() ? theme::amberSoft : theme::c("#e8eaed"));
        p->drawText(QRect(r.left() + 16, r.top() + 8, 70, 18), Qt::AlignLeft | Qt::AlignVCenter, startTxt);
        const QString railNote = playing ? TR("most") : standby ? TR("következő") : row.fixedAt.isValid() ? QStringLiteral("FIX") : QString();
        if (!railNote.isEmpty()) {
            p->setFont(monoSmall);
            p->setPen(theme::c("#8d96a3"));
            p->drawText(QRect(r.left() + 16, r.top() + 26, 70, 14), Qt::AlignLeft | Qt::AlignVCenter, railNote);
        }
        const int indent = (member ? 14 : 0) + (ovlIndent ? 14 : 0);
        const QRect card(r.left() + 84 + indent, r.top() + 4, r.width() - 84 - indent - 8, r.height() - 8);
        p->setRenderHint(QPainter::Antialiasing, true);
        QPainterPath path;
        path.addRoundedRect(card, 6, 6);
        p->save();
        p->setClipPath(path);
        p->fillRect(card, bg);
        p->fillRect(QRect(card.left(), card.top(), 6, card.height()), stripe);
        if (progress >= 0) {
            p->fillRect(QRect(card.left(), card.bottom() - 4, card.width(), 5), QColor(0, 0, 0, 90));
            p->fillRect(QRect(card.left(), card.bottom() - 4, int(card.width() * progress), 5), theme::amber);
        }
        p->restore();
        if (playing) {
            p->setPen(QPen(QColor(245, 165, 36, 150), 1));
            p->setBrush(Qt::NoBrush);
            p->drawPath(path);
        }
        // jobb oszlop: hossz (adásban: hátralévő idő) és az állapot jelvénye
        QFont lenFont(theme::baseFamily());
        lenFont.setPixelSize(16);
        p->setFont(lenFont);
        p->setPen(theme::c(QColor(Qt::white)));
        p->drawText(QRect(card.right() - 124, card.top() + 5, 110, 26), Qt::AlignRight | Qt::AlignVCenter, lenTxt);
        int pillW = 0;
        if (!status.isEmpty() || !remain.isEmpty()) {
            QFont st = small;
            st.setPixelSize(11);
            st.setWeight(QFont::DemiBold);
            const QString txt = status.isEmpty() ? remain : (remain.isEmpty() || !playing) ? status : status + QStringLiteral("  ") + remain;
            pillW = QFontMetrics(st).horizontalAdvance(txt) + 16;
            const QRect pill(card.right() - 14 - pillW, card.top() + 32, pillW, 18);   // alatta a stop és a crossfade jel
            p->setPen(Qt::NoPen);
            p->setBrush(playing ? theme::amber : standby ? theme::blue : QColor(0, 0, 0, 90));
            p->drawRoundedRect(pill, 9, 9);
            p->setBrush(Qt::NoBrush);
            p->setFont(st);
            p->setPen(playing ? theme::c("#17120a") : standby ? theme::c("#07121f") : statusColor);
            p->drawText(pill, Qt::AlignCenter, txt);
        }
        p->setRenderHint(QPainter::Antialiasing, false);
        int rightEdge = card.right() - 14 - std::max(pillW, 110) - 8;
        // cím, előadó, kategória (és a tempó / hangnem)
        const int tx = card.left() + 20;
        const int tw = std::max(60, rightEdge - tx);
        const QFont tf = titleF;
        p->setFont(tf);
        p->setPen(theme::c("#f6f7f9"));
        p->drawText(QRect(tx, card.top() + 9, tw, 24), Qt::AlignLeft | Qt::AlignVCenter, QFontMetrics(tf).elidedText(listTitle(row.item), Qt::ElideRight, tw));
        const QFont af = sans;
        p->setFont(af);
        p->setPen(theme::c("#b4bcc8"));
        p->drawText(QRect(tx, card.top() + 33, tw, 18), Qt::AlignLeft | Qt::AlignVCenter, QFontMetrics(af).elidedText(row.item.artist, Qt::ElideRight, tw));
        p->setRenderHint(QPainter::Antialiasing, true);
        p->setPen(Qt::NoPen);
        p->setBrush(cat);
        p->drawRoundedRect(QRectF(tx, card.top() + 56, 8, 8), 2, 2);
        p->setBrush(Qt::NoBrush);
        p->setRenderHint(QPainter::Antialiasing, false);
        QFont cf = sans;
        cf.setPixelSize(11);
        p->setFont(cf);
        p->setPen(theme::c("#aab2be"));
        QString meta = row.item.categoryName;
        if (row.item.kind == QLatin1String("music")) {
            if (row.item.introLenMs() > 0 && !row.overlay) meta += QStringLiteral("  ·  ") + TR("intro %1").arg(mmss(row.item.introLenMs()));
            QStringList flow;
            if (row.item.bpm > 0) flow << QString::number(row.item.bpm, 'f', 0);
            if (mkey::valid(row.item.musicKey)) flow << mkey::display(row.item.musicKey);
            if (row.item.vocal) flow << vocal::letter(row.item.vocal);
            if (!flow.isEmpty()) meta += QStringLiteral("  ·  ") + (flowIssue_.contains(row.id) ? QStringLiteral("⚠ ") : QString()) + flow.join(QStringLiteral(" · "));
        }
        const int metaW = std::max(40, tw - 14);
        p->drawText(QRect(tx + 14, card.top() + 54, metaW, 14), Qt::AlignLeft | Qt::AlignVCenter, QFontMetrics(cf).elidedText(meta, Qt::ElideRight, metaW));
        // jelzések a kártya alsó sorában, a jobb oszlop mellett
        int chipRight = rightEdge;
        drawChips(chipRight, card.top() + 62, 16);
        if (canExpand) drawCrossfadeIcon(p, QRectF(card.right() - 30, card.top() + 53, 26, 20), row.id == expandedRowId_);
        if (stopAfter_.contains(row.id)) p->fillRect(QRect(card.left(), r.bottom() - 1, card.width(), 2), theme::c("#e5484d"));
        if (selected) {
            p->setOpacity(1.0);
            p->setPen(Qt::NoPen);
            p->setBrush(selFill());
            p->setRenderHint(QPainter::Antialiasing, true);
            p->drawPath(path);
            p->setBrush(Qt::NoBrush);
            p->setPen(QPen(theme::c(QColor(255, 255, 255, 190)), 2));
            p->drawRoundedRect(QRectF(card).adjusted(1, 1, -1, -1), 5, 5);
        }
        p->restore();
        return;
    }
    if (dim) p->setOpacity(0.55);
    p->fillRect(r, bg);
    int x = r.left();
    if (member) {                                       // blokk tagja: szürke sáv és behúzás
        p->fillRect(QRect(x, r.top(), 3, r.height()), theme::c("#8a93a0"));
        x += 8;
    }
    if (row.overlay && (ovlActive || dim)) {                // ráfektetett elem: behúzva, a két szomszédja közé kötve
        p->fillRect(QRect(x + 3, r.top(), 2, r.height()), mixColor(panel, purple, 0.7));
        x += 12;
    }
    p->fillRect(QRect(x, r.top(), 5, r.height()), stripe);
    p->fillRect(QRect(r.left(), r.bottom(), r.width(), 1), line);
    if (stopAfter_.contains(row.id)) p->fillRect(QRect(r.left(), r.bottom() - 1, r.width(), 2), theme::c("#e5484d"));   // itt megáll
    x += 13;
    const QColor sub = theme::c("#c3c8d0");
    // 1. kezdés és jelölő
    p->setFont(mono);
    p->setPen(theme::c("#e8eaed"));
    p->drawText(QRect(x, r.top() + 7, 80, 18), Qt::AlignLeft | Qt::AlignVCenter, i < startText_.size() ? startText_[i] : QString());
    p->setFont(monoSmall);
    p->setPen(sub);
    QString note = row.item.introLenMs() > 0 ? TR("intro %1").arg(mmss(row.item.introLenMs())) : row.item.categoryName;
    if (row.overlay) {
        int ci = -1;
        overlayTargets(i, nullptr, &ci);
        const qint64 off = overlayStartMs(row, ci >= 0 ? &rows_[ci] : nullptr);
        note = TR("mix %1 mp").arg((off > 0 ? QStringLiteral("+") : off < 0 ? QStringLiteral("−") : QString()) + i18n::locale().toString(std::llabs(off) / 1000.0, 'f', 1));
        if (off != row.overlayOffsetMs) note += QStringLiteral(" · ") + TR("az ének előtt");
    }
    const ClockTrans rowTrans = effTrans(row);
    if (!row.overlay && !rowTrans.isAuto()) {
        // Az óraséma (vagy az elem, a kategória) szerinti átmenet (rövid felirat; a teljes leírás a sor súgójában).
        const ClockTrans &t = rowTrans;
        note = t.in == QLatin1String("cut") ? TR("kiúsztat")
             : t.in == QLatin1String("outro") ? TR("a végére")
             : t.in == QLatin1String("after") || t.out == QLatin1String("after") ? TR("egymás után")
             : t.out == QLatin1String("intro") ? QStringLiteral("↝ ") + TR("intróra") : note;
        p->setPen(theme::c("#ffd88a"));
    }
    p->drawText(QRect(x, r.top() + 26, 80, 14), Qt::AlignLeft | Qt::AlignVCenter, QFontMetrics(monoSmall).elidedText(note, Qt::ElideRight, 76));
    p->setPen(sub);
    x += 82;
    // 2. típusikon
    {
        p->setRenderHint(QPainter::Antialiasing, true);
        const QRectF box(x + 2, r.center().y() - 13, 26, 26);
        p->setPen(Qt::NoPen);
        p->setBrush(cat);
        p->drawRoundedRect(box, 6, 6);
        const QString k = row.item.kind;
        const QString glyph = k == QLatin1String("music") ? QStringLiteral("♪") : k == QLatin1String("jingle") ? QStringLiteral("✦")
                            : k == QLatin1String("news") ? QStringLiteral("≡") : k == QLatin1String("ad") ? QStringLiteral("◆")
                            : k == QLatin1String("voicetrack") ? QStringLiteral("●") : QStringLiteral("•");
        QFont g = sansBold;
        g.setPixelSize(15);
        p->setFont(g);
        p->setPen(theme::onColor(cat));
        p->drawText(box, Qt::AlignCenter, glyph);
        p->setBrush(Qt::NoBrush);
        p->setRenderHint(QPainter::Antialiasing, false);
    }
    x += 36;
    // 3. hossz és hátralévő idő
    p->setFont(monoBig);
    p->setPen(theme::c(QColor(Qt::white)));
    QString lenSub;
    p->drawText(QRect(x, r.top() + 5, 64, 22), Qt::AlignLeft | Qt::AlignVCenter, lengthMain(row, &lenSub));
    if (!lenSub.isEmpty() && row.state != Row::Playing) {
        p->setFont(monoSmall);
        p->setPen(theme::c("#b4bcc8"));
        p->drawText(QRect(x, r.top() + 27, 64, 14), Qt::AlignLeft | Qt::AlignVCenter, QStringLiteral("/ ") + lenSub);
    }
    double progress = -1;
    if (row.state == Row::Playing && row.overlayVoice >= 0) {
        auto &src = const_cast<eter::Engine &>(engine_).source(static_cast<eter::Engine::Channel>(eter::Engine::Ovl1 + row.overlayVoice));
        const qint64 dur = src.playEnd(), pos = src.position();
        if (dur > 0) {
            progress = std::clamp(double(pos) / double(dur), 0.0, 1.0);
            p->setFont(monoSmall);
            p->setPen(theme::c("#ece6ff"));
            p->drawText(QRect(x, r.top() + 27, 64, 14), Qt::AlignLeft | Qt::AlignVCenter,
                        QStringLiteral("−") + mmss((dur - pos) * 1000 / eter::kRate));
        }
    } else if (row.state == Row::Playing && row.player >= 0) {
        const PlayerWidget *pw = players_[row.player];
        const qint64 dur = pw->playEnd(), pos = pw->position();
        if (dur > 0) {
            progress = std::clamp(double(pos) / double(dur), 0.0, 1.0);
            p->setFont(monoSmall);
            p->setPen(theme::c("#ffe7b8"));
            p->drawText(QRect(x, r.top() + 27, 64, 14), Qt::AlignLeft | Qt::AlignVCenter,
                        QStringLiteral("−") + mmss((dur - pos) * 1000 / eter::kRate));
        }
    }
    x += 66;
    // a jobb oldal: nyíl, állapot, jelzések
    int right = r.right() - 4;
    const bool canExpand = nextPlayableAfter(i) >= 0;
    if (canExpand) drawCrossfadeIcon(p, QRectF(r.right() - 30, r.top(), 26, r.height()), row.id == expandedRowId_);
    right = r.right() - 64;
    p->setFont(small);
    p->setPen(statusColor);
    QFont st = small;
    st.setWeight(QFont::DemiBold);
    p->setFont(st);
    // Keskeny panelen az állapot az előadó helyére kerül, különben ráíródna a címre.
    const bool narrow = right - 118 - 8 - x < 90;
    if (!narrow) {
        p->drawText(QRect(right - 112, r.top(), 112, r.height()), Qt::AlignVCenter | Qt::AlignLeft, status);
        right -= 118;
    } else {
        right = canExpand ? r.right() - 32 : r.right() - 4;
    }
    QStringList chips;
    QVector<QColor> chipColors;
    if (row.timed) { chips << TR("IDŐZÍTÉS"); chipColors << theme::c("#5cb0ff"); }
    if (row.fixedAt.isValid()) { chips << QStringLiteral("FIX"); chipColors << theme::amber; }
    if (requestEntries_.contains(row.id) || requestJingles_.contains(row.id)) { chips << TR("KÉRÉS"); chipColors << theme::c("#4cc38a"); }
    if (const QString rc = rotChip(row); !rc.isEmpty()) { chips << rc; chipColors << theme::c("#7a6bd8"); }
    if (eter::isStreamUrl(row.item.path.toStdString())) { chips << TR("ÉLŐ STREAM"); chipColors << theme::c("#3fd0b5"); }
    for (const FixInfo &f : fixes_)
        if (f.rowId == row.id && std::llabs(f.diffMs) >= 5000) {
            // Mennyit késik (+) vagy siet (−) a playlist ehhez a fix ponthoz.
            chips << (f.diffMs > 0 ? QStringLiteral("−") : QStringLiteral("+")) + mmss(std::llabs(f.diffMs));
            chipColors << (f.diffMs > 0 ? theme::c("#e5484d") : theme::amber);
        }
    if (const QString st = stretchText(row); !st.isEmpty()) { chips << st; chipColors << theme::c("#2b7f95"); }
    if (vtFrom_.contains(row.id)) { chips << QStringLiteral("VT"); chipColors << theme::c("#f472b6"); }
    const bool mixOff = mixOff_.contains(row.id);
    if (customFrom_.contains(row.id)) {
        const bool go = assistAutoGo(row.id);
        chips << (go ? QStringLiteral("MIX ▶") : QStringLiteral("MIX"));
        chipColors << (go ? theme::green : theme::c("#9aa3af"));
    }
    if (row.overlay && !ovlActive && !dim) { chips << TR("RÁF"); chipColors << purple; }   // jelölve, de nincs mire ráfeküdnie
    p->setFont(monoSmall);
    for (int c = 0; c < chips.size(); ++c) {
        const int w = QFontMetrics(monoSmall).horizontalAdvance(chips[c]) + 12;
        const QRect box(right - w, r.center().y() - 8, w, 16);
        // Automatikus mixnél a két zene közti mentett mix nem érvényes: szürkén, áthúzva.
        const bool off = mixOff && chips[c] == QLatin1String("MIX");
        p->fillRect(box, off ? mixColor(panel, theme::c("#4a5160"), 0.5) : mixColor(panel, chipColors[c], 0.55));
        p->setPen(off ? theme::c("#8a93a0") : theme::c(QColor(Qt::white)));
        p->drawText(box, Qt::AlignCenter, chips[c]);
        if (off) p->drawLine(box.left() + 4, box.center().y(), box.right() - 4, box.center().y());
        right -= w + 4;
    }
    // 4. cím és előadó
    const int tw = std::max(40, right - 8 - x);
    p->setFont(titleF);
    p->setPen(theme::c("#f3f4f6"));
    p->drawText(QRect(x, r.top() + 6, tw, 20), Qt::AlignLeft | Qt::AlignVCenter, QFontMetrics(titleF).elidedText(listTitle(row.item), Qt::ElideRight, tw));
    // A második sor jobb végén a tempó és a hangnem; ha az előző zenéhez képest sérül egy szabály, figyelmeztetéssel.
    int artistW = tw;
    const bool statusBelow = narrow && !status.isEmpty();
    if (row.item.kind == QLatin1String("music") && !statusBelow) {
        QStringList flow;
        if (row.item.bpm > 0) flow << QString::number(row.item.bpm, 'f', 0);
        if (mkey::valid(row.item.musicKey)) flow << mkey::display(row.item.musicKey);
        if (row.item.vocal) flow << vocal::letter(row.item.vocal);
        const bool issue = flowIssue_.contains(row.id);
        QString text = flow.join(QStringLiteral(" · "));
        if (issue) text = QStringLiteral("⚠ ") + text;
        if (!text.isEmpty()) {
            QFont f = monoSmall;
            f.setPixelSize(11);
            const int fw = QFontMetrics(f).horizontalAdvance(text) + 4;
            if (fw < tw / 2) {
                p->setFont(f);
                p->setPen(issue ? theme::c("#ffb347") : sub);
                p->drawText(QRect(x + tw - fw, r.top() + 26, fw, 16), Qt::AlignRight | Qt::AlignVCenter, text);
                artistW = tw - fw - 8;
            }
        }
    }
    const QFont lowF = statusBelow ? st : sans;
    p->setFont(lowF);
    p->setPen(statusBelow ? statusColor : sub);
    p->drawText(QRect(x, r.top() + 26, artistW, 16), Qt::AlignLeft | Qt::AlignVCenter,
                QFontMetrics(lowF).elidedText(statusBelow ? status : row.item.artist, Qt::ElideRight, artistW));
    // haladás
    if (progress >= 0) {
        p->fillRect(QRect(r.left(), r.bottom() - 3, r.width(), 3), QColor(0, 0, 0, 90));
        p->fillRect(QRect(r.left(), r.bottom() - 3, int(r.width() * progress), 3), theme::c(QColor(Qt::white)));
    }
    if (selected) {
        p->setOpacity(1.0);
        p->fillRect(r, selFill());
        p->setPen(selLine());
        p->setBrush(Qt::NoBrush);                      // a típusikon ecsetje ne töltse ki a sort
        p->drawRect(r.adjusted(0, 0, -1, -1));
    }
    p->restore();
}

// ------------------------------------------------------------ időzítések

// Az időzített események. A „Következőként” és az „Azonnal indul” esemény öt perccel előbb bekerül a playlistbe, fix
// időponttal (látszik, áthelyezhető), és a fix idejű elemek szabályai szerint indul: az óraséma ugyanarra az időre eső
// fix eleme elé kerül, így előbb az esemény szól, utána az óra eleje (nem vetélkednek). „A playlist végére”
// esedékességkor kerül be. Egy alkalom csak egyszer; ha az időpontja több mint egy perce elmúlt (a program akkor nem
// futott), kimarad.
// Késve induló reklám (Reklám → Blokkbeállítások): ha egy spot a blokk tervezett kezdete után a megadott időn belül
// sem került adásba, abban az időpontban kimarad (a kampányból és a blokkhelyről nem törlődik; másnap újra betervezi
// az ütemező). Ha a blokk már elindult, a többi spotja végigmegy. Ha egy blokk minden spotja kimaradt, a blokk
// intrója és zárása is.
void MainWindow::expireLateAds()
{
    if (playoutHeld_ || !db_) return;
    const qint64 nowMs = QDateTime::currentMSecsSinceEpoch();
    if (nowMs - adDelayReadAt_ > 30000) {       // a beállítás félpercenként (nem minden másodpercben az adatbázisból)
        adDelayReadAt_ = nowMs;
        adMaxDelayMin_ = std::max(0, db_->setting(QStringLiteral("ad_max_delay_min"), QStringLiteral("0")).toInt());
    }
    if (adMaxDelayMin_ <= 0) return;
    QVector<int> need;
    for (const Row &r : rows_)
        if (r.live() && r.state != Row::Playing && !adDue_.contains(r.id)) need << r.id;
    if (!need.isEmpty()) {
        if (adDue_.size() > 20000) adDue_.clear();
        const QHash<int, qint64> due = db_->adEntryDue(need);
        for (int id : need) adDue_.insert(id, due.value(id, 0));
    }
    const qint64 now = nowMs / 1000, limit = qint64(adMaxDelayMin_) * 60;
    QSet<int> startedGroups;
    for (const Row &r : rows_)
        if (r.groupId && (r.state == Row::Playing || r.state == Row::Played)) startedGroups.insert(r.groupId);
    // Soft blokknál a határ az ablak végétől számít (addig a blokk szabályosan késhet).
    QHash<int, qint64> softExtra;
    for (const Row &r : rows_)
        if (r.groupId && isSoftFix(r)) softExtra.insert(r.groupId, softLateMs(r) / 1000);
    QVector<int> expired;
    QSet<int> groups;
    for (const Row &r : rows_) {
        if (!r.live() || r.state == Row::Playing || r.guarded) continue;
        const qint64 due = adDue_.value(r.id, 0);
        if (due <= 0 || now <= due + limit + softExtra.value(r.groupId, 0)) continue;
        if (r.groupId && startedGroups.contains(r.groupId)) continue;   // a blokk már szól: a spotjai végigmennek
        expired << r.id;
        if (r.groupId) groups.insert(r.groupId);
    }
    if (expired.isEmpty()) return;
    // A blokk többi sora (intró, zárás), ha a blokkban nem marad élő reklámspot.
    QVector<int> extra;
    for (int g : std::as_const(groups)) {
        bool liveAd = false;
        for (const Row &r : rows_)
            if (r.groupId == g && r.live() && adDue_.value(r.id, 0) > 0 && !expired.contains(r.id)) liveAd = true;
        if (liveAd) continue;
        for (const Row &r : rows_)
            if (r.groupId == g && r.live() && r.state != Row::Playing && !expired.contains(r.id)) extra << r.id;
    }
    db_->beginBatch();
    auto skip = [&](int id, bool ad) {
        for (Row &r : rows_) {
            if (r.id != id) continue;
            const int pl = r.player;
            const bool cued = r.state == Row::Cued && pl >= 0;
            r.state = Row::Skipped;
            r.player = -1;
            db_->setEntryStatus(r.id, "skipped");
            if (ad) db_->markAdExpired(r.id);
            if (cued) players_[pl]->eject();
            break;
        }
    };
    for (int id : std::as_const(expired)) skip(id, true);
    for (int id : std::as_const(extra)) skip(id, false);
    persistOrder();
    db_->endBatch();
    reconcile();
    refreshTable();
    std::fprintf(stderr, "Késve induló reklám: %d spot kimaradt (határ: %d perc)\n", int(expired.size()), adMaxDelayMin_);
    sayWarning(TR("Reklám"), TR("%1 reklámspot kimaradt, mert %2 percnél többet késett volna (csak ebben az időpontban; a kampányban "
                                 "megmarad).").arg(expired.size()).arg(adMaxDelayMin_), 12000);
}

void MainWindow::devAdExpireTest(int campaignId)
{
    // 2–4. sor: lejárt blokk (intró a 2., spotok a 3–4.), 5–6.: elindult blokk lejárt spottal, 7.: még nem esedékes spot.
    const qint64 now = QDateTime::currentSecsSinceEpoch();
    auto dump = [this](const char *t) {
        std::printf("%s:", t);
        for (const Row &r : std::as_const(rows_))
            std::printf(" %d[%s]", r.groupId, r.state == Row::Skipped ? "kimaradt" : r.state == Row::Played ? "lejátszva"
                                                          : r.state == Row::Playing ? "SZÓL" : r.state == Row::Cued ? "cued" : r.state == Row::Failed ? "hiba" : "vár");
        std::printf("\n");
    };
    if (rows_.size() < 8) { std::printf("kevés sor\n"); return; }
    for (int i = 1; i < 8; ++i) rows_[i].state = Row::Pending;   // az álmeghajtóval a nem létező fájlok hibásak
    for (int i : {2, 3, 4}) rows_[i].groupId = 901;
    for (int i : {5, 6}) rows_[i].groupId = 902;
    rows_[5].state = Row::Played;
    db_->markAdEntry(rows_[3].id, campaignId, now - 600);
    db_->markAdEntry(rows_[4].id, campaignId, now - 600);
    db_->markAdEntry(rows_[6].id, campaignId, now - 600);
    db_->markAdEntry(rows_[7].id, campaignId, now + 600);
    dump("előtte");
    db_->setSetting(QStringLiteral("ad_max_delay_min"), QStringLiteral("0"));
    adDelayReadAt_ = 0;
    expireLateAds();
    dump("határ nélkül");
    db_->setSetting(QStringLiteral("ad_max_delay_min"), QStringLiteral("5"));
    adDelayReadAt_ = 0;
    expireLateAds();
    dump("5 perc");
    const QHash<int, qint64> due = db_->adEntryDue({rows_[3].id, rows_[7].id});
    std::printf("due ok: %d %d\n", int(due.value(rows_[3].id) == now - 600), int(due.value(rows_[7].id) == now + 600));
    std::fflush(stdout);
}

void MainWindow::runTimedEvents()
{
    // Csak olvasó gép (szerver mód, egy másik gép ír): az időzítések ott futnak, itt nem (két gép ne induljon egyszerre).
    if (playoutHeld_ || maintenance_) return;
    const QDateTime now = eter::now();
    constexpr int kLeadS = 5 * 60;
    for (const TimedEvent &e : QVector<TimedEvent>(events_)) {
        if (!e.enabled) continue;
        const QDateTime at = TimedEventsPage::nextOccurrence(e, now.addSecs(-60));
        if (!at.isValid()) continue;
        // Védett műsorba esik: aznap kimarad, és nem szól pótlólag.
        if (const Program *p = at <= now.addSecs(kLeadS) ? programAt(at) : nullptr; p && e.lastFiredAt < at.toSecsSinceEpoch()) {
            const QString program = p->name;
            for (Program &x : programs_)
                if (x.id == p->id) addProgramMissed(x, at, e.label, true);
            db_->markEventFired(e.id, at.toSecsSinceEpoch(), e.date.isValid());
            events_ = db_->timedEvents();
            elog::info(QStringLiteral("Időzítés"), QStringLiteral("„%1” (%2) kimarad: a(z) „%3” védett műsorba esik")
                                                       .arg(e.label, at.toString(QStringLiteral("HH:mm:ss")), program));
            continue;
        }
        const bool ahead = e.action != QLatin1String("end");
        if (at > now.addSecs(ahead ? kLeadS : 0)) continue;
        const qint64 occ = at.toSecsSinceEpoch();
        if (e.lastFiredAt >= occ) continue;
        db_->markEventFired(e.id, occ, e.date.isValid());     // egyszeri esemény után kikapcsol
        events_ = db_->timedEvents();
        if (e.action == QLatin1String("program")) fireProgramEvent(e, at);
        else {
            ++lockPass_;                                      // az időzítés a zárolt órában is bekerül
            fireTimedEvent(e, at);
            --lockPass_;
        }
    }
    // Manuális módban a fix időpontok nem indulnak maguktól; az „Azonnal indul” esemény igen (mint eddig), ha a timed/autoStartManual be van kapcsolva.
    if (mode_ != Auto && pendingStartRowId_ < 0 && QSettings().value(QStringLiteral("timed/autoStartManual"), true).toBool()) {
        for (int i = firstMovable(); i < rows_.size(); ++i) {
            const Row &r = rows_[i];
            if (r.timed != 2 || !r.fixedAt.isValid() || r.fixedAt > now || r.fixedAt.secsTo(now) > 60 || timedStarted_.contains(r.id)) continue;
            timedStarted_.insert(r.id);
            const int id = r.id;
            ++lockPass_;                                      // az időzítés a zárolt órában is indul
            if (i != firstMovable()) moveRow(i, firstMovable(), true);
            --lockPass_;
            pendingStartRowId_ = id;
            pendingStartUntil_ = now.addSecs(30);
            say(TR("Időzítés: „%1” indul.").arg(rowById(id) ? rowById(id)->item.title : QString()), 8000);
            break;
        }
    }
    // Az időzítve indítandó elem indítása, amint a készenlétben álló lejátszóba került.
    if (pendingStartRowId_ >= 0) {
        const int standby = standbyPlayer();
        if (standby >= 0 && players_[standby]->rowId == pendingStartRowId_) {
            pendingStartRowId_ = -1;
            startStandby(onAirPlayer(), fadeMs_);
        } else if (!rowById(pendingStartRowId_) || now > pendingStartUntil_) {
            pendingStartRowId_ = -1;
            sayWarning(QStringLiteral("Időzítés"), TR("Az időzített elem nem indulhatott el: egyik lejátszó sem szabadult fel időben."), 10000);
        }
    }
}

// Az időzített eseményből bekerült sorok (bejegyzés → mód) a beállítások között, hogy újraindítás után is
// megmaradjon a jelölésük és a viselkedésük; csak a még listában lévők.
void MainWindow::dropTimedEntry(int entryId)
{
    // A törölt sor azonosítója újra kiosztható: a régi „időzített” jelzés nem maradhat meg rajta.
    if (!timedEntries_.remove(entryId)) return;
    QJsonObject o;
    for (auto it = timedEntries_.cbegin(); it != timedEntries_.cend(); ++it) o.insert(QString::number(it.key()), it.value());
    db_->setSetting("timed_entries", QString::fromUtf8(QJsonDocument(o).toJson(QJsonDocument::Compact)));
}

void MainWindow::saveTimedEntries()
{
    QJsonObject o;
    for (const Row &r : std::as_const(rows_))
        if (r.timed) o.insert(QString::number(r.id), r.timed);
    db_->setSetting("timed_entries", QString::fromUtf8(QJsonDocument(o).toJson(QJsonDocument::Compact)));
}

// Véletlen elem az időzítés kategóriájából, az ütemező ismétlési szabályaival. id == 0: nincs választható elem (az üzenet kiment).
Item MainWindow::pickTimedItem(const TimedEvent &e, const QDateTime &at)
{
    bool relaxed = false;
    const Item it = scheduler_.pickFrom(e.categoryId, at, &relaxed);
    if (!it.id) {
        sayWarning(QStringLiteral("Időzítés"), TR("Időzítés: a(z) „%1” kategóriában most nincs választható elem, kimaradt.").arg(e.label), 10000);
        return {};
    }
    elog::info(QStringLiteral("Időzítés"), QStringLiteral("„%1” kategória, %2: „%3”%4").arg(e.label, at.toString(QStringLiteral("HH:mm:ss")), it.title,
                   relaxed ? QStringLiteral(" (minden elem megsértette volna az ismétlési szabályt vagy a napszakot: a legrégebben szólt)") : QString()));
    return it;
}

void MainWindow::fireTimedEvent(const TimedEvent &e, const QDateTime &at)
{
    QVector<int> ids;
    QString name = e.label;
    int groupId = 0;
    if (e.itemId) {
        ids << e.itemId;
    } else if (e.categoryId) {
        const Item it = pickTimedItem(e, at);
        if (!it.id) return;
        ids << it.id;
        name += QStringLiteral(": ") + it.title;
    } else {
        for (const Item &it : db_->savedPlaylistItems(e.playlistId)) ids << it.id;
        groupId = db_->nextGroupId();
    }
    if (ids.isEmpty()) {
        sayWarning(QStringLiteral("Időzítés"), TR("Időzítés: „%1” üres vagy már nincs meg, kimaradt.").arg(name), 10000);
        return;
    }
    if (e.action == QLatin1String("end")) {
        appendItems(ids, -1, groupId, name);
        say(TR("Időzítés: „%1” a playlist végére került.").arg(name), 8000);
        return;
    }

    // Fix időpontú sor(ok) az esemény órájának playlistjében. A helye: az első várakozó elem elé, amely az esemény
    // idejére vagy később fix, vagy a becslés szerint akkor vagy később kezdődik (az óraséma ugyanerre az időre eső fix
    // eleme elé, így az esemény szól elsőként). Blokk közepére nem kerül: a blokk elé.
    int index = rows_.size();
    for (int i = firstMovable(); i < rows_.size(); ++i) {
        const Row &r = rows_[i];
        if (r.overlay) continue;
        const QDateTime planned = plannedStart_.value(r.id);
        if ((r.fixedAt.isValid() && r.fixedAt >= at.addSecs(-1)) || (planned.isValid() && planned >= at)) {
            index = i;
            break;
        }
    }
    if (const Program *p = index < rows_.size() ? programById(rows_[index].programId) : nullptr; p && p->set.protect && at.toSecsSinceEpoch() >= p->startAt)
        while (index < rows_.size() && rows_[index].programId == p->id) ++index;      // a védett műsor végét megvárja
    while (index > firstMovable() && index < rows_.size() && rows_[index].groupId && rows_[index - 1].groupId == rows_[index].groupId)
        --index;
    // Ugyanaz az esemény ugyanarra az időre már bent van (például kézzel visszahúzva): nem kerül be még egyszer.
    // (Véletlen elemnél az esemény „lefutott” jele elég: ugyanabból a kategóriából két időzítés is kérhet egy-egy elemet.)
    for (const Row &r : std::as_const(rows_))
        if (!e.categoryId && r.timed && r.fixedAt == at && (r.item.id == ids.first() || (r.rot && r.cartNo() == db_->item(ids.first()).cartNo)) && (r.state == Row::Pending || r.state == Row::Cued)) return;
    // A tavaszi óraátállítás miatt eltolt események: az első fix az átállítás pillanatára, a többi sorban utána jön.
    bool follow = false;
    if (eter::inGap(at.date(), QTime(0, 0).addSecs(e.timeS)))
        for (int i = 0; i < rows_.size(); ++i)
            if (rows_[i].timed && rows_[i].fixedAt == at) {
                follow = true;
                index = i + 1;
                while (index < rows_.size() && (rows_[index].overlay || shiftFollowers_.contains(rows_[index].id)
                                                || (rows_[index].groupId && rows_[index].groupId == rows_[index - 1].groupId))) ++index;
                break;
            }
    int key = 0;
    const int playlist = db_->playlistFor(at, &key);
    const int offset = follow ? -1 : at.time().minute() * 60 + at.time().second();
    const int mode = e.action == QLatin1String("start") ? 2 : 1;
    int added = 0;
    for (int i = 0; i < ids.size(); ++i) {
        const Entry en = db_->addEntry(playlist, ids[i], QStringLiteral("manual"), i == 0 ? offset : -1, groupId, groupId ? name : QString());
        if (!en.id) continue;
        if (follow) shiftFollowers_.insert(en.id);
        else timedEntries_.insert(en.id, mode);
        rows_.insert(index + added, makeRow(en));
        ++added;
    }
    if (!added) return;
    saveTimedEntries();
    persistOrder();
    reconcile();
    refreshTable();
    elog::info(QStringLiteral("Időzítés"), QStringLiteral("„%1” bekerült a playlistbe, fix %2 (%3)")
                   .arg(name, at.toString("HH:mm:ss"), e.action == QLatin1String("start") ? QStringLiteral("azonnal indul") : QStringLiteral("következőként")));
    say(TR("Időzítés: „%1” bekerült a playlistbe, %2-kor szól.").arg(name, at.toString("HH:mm:ss")), 8000);
}

// ------------------------------------------------------------ követés

int MainWindow::followTargetView() const
{
    // Az adásban lévő elem; ha kettő szól (átúsztatás), az újabb. Ha semmi sem szól, a készenlétben álló.
    int index = -1;
    for (int i = 0; i < rows_.size(); ++i)
        if (rows_[i].state == Row::Playing) index = i;
    if (index < 0)
        for (int i = 0; i < rows_.size() && index < 0; ++i)
            if (rows_[i].state == Row::Cued) index = i;
    if (index < 0) return -1;
    for (int v = 0; v < view_.size(); ++v) {
        if (view_[v].kind == ViewRow::Item && view_[v].row == index) return v;
        if (view_[v].kind == ViewRow::Header && index >= view_[v].first && index < view_[v].first + view_[v].count
            && !expanded_.contains(rows_[index].groupId))
            return v;                                       // becsukott blokkban: a fejléce
    }
    return -1;
}

bool MainWindow::followTargetVisible() const
{
    const int v = followTargetView();
    if (v < 0) return true;
    const QRect r = table_->visualRect(table_->model()->index(v, 0));
    return r.isValid() && r.bottom() > 0 && r.top() < table_->viewport()->height();
}

// Az órasáv állapota: mely órákban van elem, mi látszik a lista tetején, mi szól, és hol van eltérés.
void MainWindow::updateHourBar()
{
    if (!hourBar_ || !table_) return;
    QList<int> keys;
    int air = 0;
    for (const Row &r : std::as_const(rows_)) {
        if (!r.playlistKey) continue;
        if (keys.isEmpty() || keys.last() != r.playlistKey) keys << r.playlistKey;
        if (r.state == Row::Playing) air = r.playlistKey;
    }
    std::sort(keys.begin(), keys.end());
    keys.erase(std::unique(keys.begin(), keys.end()), keys.end());
    if (!air) air = eter::keyOf(eter::now());
    // A nézett óra: a lista tetején látszó sor órája (a kattintott óra, amíg kézzel el nem görgetnek).
    int viewed = keys.contains(hourPicked_) ? hourPicked_ : 0;
    if (!viewed) {
        const int top = std::max(0, table_->rowAt(2));
        for (int v = top; v < view_.size() && !viewed; ++v) {
            const ViewRow &vr = view_[v];
            const int i = vr.kind == ViewRow::Item || vr.kind == ViewRow::Wave ? vr.row : vr.first;
            if (i >= 0 && i < rows_.size()) viewed = rows_[i].playlistKey;
        }
    }
    if (!viewed) viewed = air;
    QSet<int> warn;
    for (const FixInfo &f : std::as_const(fixes_)) {
        if (std::llabs(f.diffMs) < 5000 || f.inWindow()) continue;
        if (const Row *r = rowById(f.rowId)) warn.insert(r->playlistKey);
    }
    hourBar_->setState(keys, viewed, air, warn);
}

// Ugrás egy órára: az óra fejléce (vagy az óra első eleme) a lista tetejére kerül. Csak a nézet mozdul.
void MainWindow::jumpToHour(int key)
{
    if (!table_) return;
    int v = -1;
    for (int k = 0; k < view_.size() && v < 0; ++k)
        if (view_[k].kind == ViewRow::Hour && view_[k].hourKey == key) v = k;
    for (int i = 0; i < rows_.size() && v < 0; ++i)          // blokkon belüli óra: nincs saját fejléce
        if (rows_[i].playlistKey == key)
            for (int k = 0; k < view_.size() && v < 0; ++k)
                if ((view_[k].kind == ViewRow::Item && view_[k].row == i)
                    || (view_[k].kind == ViewRow::Header && i >= view_[k].first && i < view_[k].first + view_[k].count
                        && !expanded_.contains(rows_[i].groupId)))
                    v = k;
    if (v < 0) return;
    programmaticScroll_ = true;
    table_->scrollTo(table_->model()->index(v, 0), QAbstractItemView::PositionAtTop);
    programmaticScroll_ = false;
    // Mint a kézi görgetésnél: ha az adásban lévő elem kikerült a képből, a lista nem ugrik vissza azonnal.
    hourPicked_ = key;
    listTouched_.start();
    follow_ = followTargetVisible();
    if (follow_) followedRowId_ = -1;
    updateHourBar();
}

// A Reklám oldal napi listájából: a playlist a blokkhoz ugrik (ha még benne van).
void MainWindow::jumpToBlock(int groupId)
{
    for (int i = 0; i < rows_.size(); ++i) {
        if (rows_[i].groupId != groupId) continue;
        showPage(0);
        jumpToHour(rows_[i].playlistKey);
        for (int v = 0; v < view_.size(); ++v)
            if ((view_[v].kind == ViewRow::Header && view_[v].first == i) || (view_[v].kind == ViewRow::Item && view_[v].row == i)) {
                programmaticScroll_ = true;
                table_->selectRow(v);
                table_->scrollTo(table_->model()->index(v, 0), QAbstractItemView::PositionAtCenter);
                programmaticScroll_ = false;
                break;
            }
        return;
    }
    say(TR("Ez a blokk már nincs a playlistben."), 5000);
}

// Vissza az adásban lévő elemhez (⌂ gomb, Home): a lista újra követi a lejátszást.
void MainWindow::jumpToPlaying()
{
    if (!table_) return;
    follow_ = true;
    followedRowId_ = -1;
    hourPicked_ = 0;
    followPlaying();
    updateHourBar();
    table_->setFocus();
}

// Elgörgetett lista, amelyhez egy ideje senki nem nyúlt: a szóló elem visszakerül a helyére, és a lista újra követi.
void MainWindow::returnToPlaying()
{
    if (follow_ || !table_) return;
    const int secs = QSettings().value(QStringLiteral("follow/returnS"), 30).toInt();
    if (secs <= 0) return;
    if (QApplication::mouseButtons() != Qt::NoButton || QApplication::activePopupWidget() || QApplication::activeModalWidget()
        || (mini_ && mini_->isVisible())) {
        listTouched_.restart();
        return;
    }
    if (listTouched_.elapsed() < qint64(secs) * 1000) return;
    follow_ = true;
    followedRowId_ = -1;
    followPlaying();
}

// Ha a követés be van kapcsolva, az adásban lévő elem a lista tetejére kerül (előtte egy sorral),
// amikor új elem indul, vagy amikor kikerülne a látható részből.
void MainWindow::followPlaying()
{
    if (!follow_ || !table_) return;
    const int v = followTargetView();
    if (v < 0) return;
    const int rowIndex = view_[v].kind == ViewRow::Item ? view_[v].row : view_[v].first;
    const int id = rowIndex < rows_.size() ? rows_[rowIndex].id : -1;
    if (id == followedRowId_ && followTargetVisible()) return;
    followedRowId_ = id;
    programmaticScroll_ = true;
    table_->scrollTo(table_->model()->index(std::max(0, v - 1), 0), QAbstractItemView::PositionAtTop);
    programmaticScroll_ = false;
}

void MainWindow::updateClock()
{
    const QDateTime now = eter::now();
    clock_->setText(now.toString("HH:mm:ss") + eter::foldMark(now));
    if (studio_) studio_->setTime(now.time());
    updateMicView();
    date_->setText(formatDateLong(now.date()));
    if (now.time().second() == 0) {
        applyStationStyle();   // a hívójelet másik gép is átírhatta (közös adatbázis)
        const QByteArray zone = eter::stationZone();
        db_->applyStationTime();
        if (zone != eter::stationZone()) stationTimeChanged();
    }
    updateShiftInfo(now);
    updateStationId();
    updateAirProgress();
    const int left = 3600 - (now.time().minute() * 60 + now.time().second());
    toHour_->setText(QStringLiteral("%1:%2").arg(left / 60).arg(left % 60, 2, 10, QLatin1Char('0')));
}

void MainWindow::updateShiftInfo(const QDateTime &now)
{
    static const auto mmss = [](qint64 s) { return QStringLiteral("%1:%2").arg(s / 60).arg(s % 60, 2, 10, QLatin1Char('0')); };
    auto hm = [](const QTime &t) { return t.toString(QStringLiteral("H:mm")); };
    if (now.time().second() == 0 || !shiftNext_.at.isValid() || shiftNext_.at <= now) shiftNext_ = eter::nextShift(now);
    const QString mark = eter::foldMark(now);
    QString note;
    bool strong = !mark.isEmpty();
    if (mark == QLatin1String(" A"))
        note = TR("Nyári idő. %1 múlva %2 helyett ismét %3.").arg(mmss((now.msecsTo(shiftNext_.at) + 999) / 1000), hm(shiftNext_.from), hm(shiftNext_.to));
    else if (!mark.isEmpty())
        note = TR("Téli idő: a(z) %1 órás óra második alkalma.").arg(now.time().hour());
    else if (eter::differsFromComputer(now) && QSettings().value(QStringLiteral("clock/ownTime"), true).toBool())
        note = TR("Ezen a gépen: %1 (%2)").arg(QDateTime::fromMSecsSinceEpoch(now.toMSecsSinceEpoch()).toString(QStringLiteral("HH:mm:ss")), timetext::zoneCity(QTimeZone::systemTimeZoneId()));
    clockNote_->setText(note);
    clockNote_->setVisible(!note.isEmpty());
    clockNote_->setStyleSheet(strong ? QStringLiteral("color: %1;").arg(theme::amberSoft.name()) : QString());
    const int warn = eter::shiftRules().warnDays;
    const bool soon = warn > 0 && shiftNext_.at.isValid() && now.secsTo(shiftNext_.at) <= qint64(warn) * 86400;
    if (soon) {
        const QDate d = shiftNext_.at.addSecs(-1).date();
        const int left = int(now.date().daysTo(d));
        shiftStatus_->setText(TR("Óraátállítás %1: %2 → %3").arg(left <= 0 ? TR("ma") : left == 1 ? TR("holnap") : i18n::locale().dayName(d.dayOfWeek()), hm(shiftNext_.from), hm(shiftNext_.to)));
        shiftStatus_->setToolTip(shiftNext_.deltaS < 0 ? TR("Az ismétlődő órára is készül playlist. Beállítások → Óra és időzóna")
                                                       : TR("A kimaradó óra időzítéseiről és reklámjairól: Beállítások → Óra és időzóna"));
    }
    shiftStatus_->setVisible(soon);
}

// Más időzóna: a sorok fix ideje és a listában mutatott idők az új óra szerint.
void MainWindow::stationTimeChanged()
{
    elog::info(QStringLiteral("Óra"), QStringLiteral("az állomás időzónája: %1").arg(QString::fromLatin1(eter::effectiveZone())));
    shiftNext_ = {};
    lastGenerateMinute_ = -1;
    QHash<int, Entry> entries;
    for (const Entry &e : db_->pendingEntries()) entries.insert(e.id, e);
    for (Row &r : rows_) {
        if (r.startedAt.isValid()) r.startedAt = eter::local(r.startedAt);
        if (r.plannedAt.isValid()) r.plannedAt = eter::local(r.plannedAt);
        const auto e = entries.constFind(r.id);
        if (e == entries.cend() || e->fixedStartS < 0) continue;
        r.fixedRaw = eter::keyStart(e->playlistKey).addSecs(e->fixedStartS);
        applyHardTime(r);
    }
    if (logger_) logger_->configure(logger_->config());
    reconcile();
    refreshTable();
    if (remote_) remote_->broadcast(remoteState());
    remoteDaysSoon();
    updateClock();
}

// A dátum hosszú alakja a beállított formátumban (Beállítások → Óra → Dátumformátum): a felület nyelve szerint (alap),
// az operációs rendszer szerint, USA (MM/DD/YYYY), angol hosszú (Saturday, August 18, 2018) vagy ISO (YYYY-MM-DD).
QString MainWindow::formatDateLong(const QDate &d)
{
    const QString f = QSettings().value(QStringLiteral("ui/dateFormat"), QStringLiteral("lang")).toString();
    if (f == QLatin1String("os")) return QLocale::system().toString(d, QLocale::LongFormat);
    if (f == QLatin1String("us")) return d.toString(QStringLiteral("MM/dd/yyyy"));
    if (f == QLatin1String("uslong")) return QLocale(QLocale::English, QLocale::UnitedStates).toString(d, QStringLiteral("dddd, MMMM d, yyyy"));
    if (f == QLatin1String("iso")) return d.toString(Qt::ISODate);
    return i18n::locale().toString(d, TR("yyyy. MMM d., dddd"));
}

// Állomásazonosító (Beállítások → Állomás és rendszer): hívójel és alatta az üzemállapot. A név az adatbázisban (minden
// gépen ugyanaz), a kinézet gépenként.
void MainWindow::applyStationStyle()
{
    if (!station_) return;
    QSettings s;
    stationText_ = db_ ? db_->setting(QStringLiteral("station_name"), QString()).trimmed() : QString();
    if (db_) theme::setStationAccent(QColor(db_->setting(QStringLiteral("station_accent"), QString())));
    station_->setVisible(!stationText_.isEmpty());
    stationName_->setText(stationText_);
    const int px = std::clamp(s.value(QStringLiteral("station/size"), 28).toInt(), 12, 120);
    const QColor fg(s.value(QStringLiteral("station/fg")).toString()), bgc(s.value(QStringLiteral("station/bg")).toString());
    station_->setStyleSheet(QStringLiteral("QFrame#stationId { background: %1; border-radius: 6px; }"
                                           "QLabel#stationName { color: %2; font-size: %3px; font-weight: 700; letter-spacing: 1px; }")
                                .arg((bgc.isValid() ? bgc : theme::panel2).name(), (fg.isValid() ? fg : theme::text).name()).arg(px));
    theme::rawCss(station_);
    stationStatus_->setVisible(s.value(QStringLiteral("station/status"), true).toBool());
    if (airProgress_) airProgress_->setVisible(s.value(QStringLiteral("station/progress"), true).toBool());
    // A leghosszabb állapot szélessége: a felirat váltása (VÉSZHELYZET) ne méretezze át a panelt.
    QFont sf = stationStatus_->font();
    sf.setWeight(QFont::Bold);
    sf.setLetterSpacing(QFont::AbsoluteSpacing, 1);
    int sw = 0;
    for (const QString &t : {TR("ADÁSBAN"), TR("ÜRESJÁRAT"), TR("ADÁS NINCS"), TR("VÉSZHELYZET"), TR("KARBANTARTÁS")}) sw = std::max(sw, QFontMetrics(sf).horizontalAdvance(t));
    stationStatus_->setMinimumWidth(sw + 20);
    stationState_ = -1;
    updateStationId();
}

void MainWindow::applyControlSize()
{
    // Alacsony lejátszógombok (Beállítások → Megjelenés): a Következő gomb kb. 40 %-kal alacsonyabb, a szélessége marad.
    const bool compact = theme::compactControls();
    if (nextBtn_) {
        nextBtn_->setMinimumHeight(compact ? 42 : 70);
        nextBtn_->setMaximumHeight(compact ? 48 : QWIDGETSIZE_MAX);
    }
    if (ctlLayout_ && nextBtn_) ctlLayout_->setStretchFactor(nextBtn_, compact ? 0 : 1);
}

// Az Óra panel kinézete: digitális (saját betűvel, mérettel, színnel) vagy stúdióóra; az elemek külön ki-be kapcsolhatók.
void MainWindow::applyClockStyle()
{
    if (!clock_ || !studio_) return;
    QSettings s;
    const bool studio = s.value("clock/style", "digital").toString() == QLatin1String("studio");
    auto styleOf = [&s](const QString &e, QLabel *lab, bool defBold) {
        const QString k = QStringLiteral("clock/") + e + QLatin1Char('/');
        lab->setVisible(s.value(k + "on", true).toBool());
        QStringList css;
        const QString font = s.value(k + "font").toString();
        if (!font.isEmpty()) css << QStringLiteral("font-family: \"%1\";").arg(font);
        if (const int px = s.value(k + "size", 0).toInt(); px > 0) css << QStringLiteral("font-size: %1px;").arg(px);
        const QString col = s.value(k + "color").toString();
        if (QColor(col).isValid()) css << QStringLiteral("color: %1;").arg(QColor(col).name());
        if (s.contains(k + "bold")) css << QStringLiteral("font-weight: %1;").arg(s.value(k + "bold").toBool() ? 700 : 400);
        Q_UNUSED(defBold);
        lab->setStyleSheet(css.isEmpty() ? QString() : QStringLiteral("QLabel { ") + css.join(QLatin1Char(' ')) + QStringLiteral(" }"));
        if (!css.isEmpty()) theme::rawCss(lab);       // a saját szín nem kerül a színséma átképezésébe
    };
    styleOf("time", clock_, false);
    styleOf("hour", toHour_, false);
    styleOf("date", date_, false);
    // A dátum sora az óra fölött vagy alatta.
    if (auto *kl = clockPanel_ ? qobject_cast<QVBoxLayout *>(clockPanel_->layout()) : nullptr) {
        const bool above = s.value("clock/date/above", false).toBool();
        kl->removeWidget(dateRowW_);
        kl->insertWidget(above ? 0 : kl->indexOf(clockTop_) + 1, dateRowW_);
    }
    applyStationStyle();
    // Az Óra panel saját háttérszíne (üres: a színséma szerint).
    if (clockPanel_) {
        const QColor bgc(s.value("clock/bg").toString());
        const QString sheet = bgc.isValid() ? QStringLiteral("QFrame#%1 { background: %2; }").arg(clockPanel_->objectName(), bgc.name()) : QString();
        if (clockPanel_->styleSheet() != sheet) {
            theme::rawCss(clockPanel_);
            clockPanel_->setStyleSheet(sheet);
        }
    }
    clock_->setVisible(!studio && s.value("clock/time/on", true).toBool());
    studio_->setVisible(studio);
    StudioClock::Style st;
    st.ringIsMinutes = s.value("clock/s/minutes", false).toBool();
    auto col = [&s](const char *key) {
        const QColor c(s.value(QStringLiteral("clock/s/") + QLatin1String(key)).toString());
        return c.isValid() ? c : QColor();
    };
    st.lit = col("lit");
    st.five = col("five");
    st.off = col("off");
    st.digits = col("digits");
    st.ghost = s.value("clock/s/ghost", true).toBool();
    st.showSeconds = s.value("clock/s/seconds", true).toBool();
    studio_->setStyle(st);
}

// A készenlétben álló lejátszó: a betöltött, álló lejátszók közül a playlistben legelöl lévő elemé.
int MainWindow::standbyPlayer() const
{
    int best = -1, bestIndex = 0;
    for (int i = 0; i < kPlayers; ++i) {
        if (!players_[i]->isLoaded() || players_[i]->isPlaying() || !onProgramBus(i)) continue;
        int idx = indexOfRow(players_[i]->rowId);
        // A már lejátszott, vagy épp most véget ért (a hangszálon leállt, de a végét a felület még nem dolgozta fel)
        // elem lejátszója nem készenléti: ha ezt indítaná, az elem elölről újra szólna (kétszer szóló jingle).
        if (idx >= 0 && rows_[idx].state != Row::Cued && rows_[idx].state != Row::Pending) continue;
        if (idx < 0) idx = 1 << 29;                       // kézzel, playlist nélkül betöltött
        if (best < 0 || idx < bestIndex) {
            best = i;
            bestIndex = idx;
        }
    }
    return best;
}

int MainWindow::onAirPlayer() const
{
    int best = -1, bestIndex = -1;
    for (int i = 0; i < kPlayers; ++i) {
        if (!players_[i]->isPlaying() || leaving(i) || !onProgramBus(i)) continue;
        const int idx = indexOfRow(players_[i]->rowId);
        if (best < 0 || idx > bestIndex) {
            best = i;
            bestIndex = idx;
        }
    }
    return best;
}

// A Mix editorban erre a párra mentett átmenet a Cue Out utánra is tehető: ilyenkor a kimenő elem addig szól.
void MainWindow::extendEndForPlan(int player, const MixPlan &plan)
{
    const Row *r = rowById(players_[player]->rowId);
    if (!r || r->item.cueOutMs <= 0) return;
    qint64 end = r->item.cueOutMs * eter::kRate / 1000;
    if (plan.saved && plan.mixOutFrames >= 0)
        end = std::max({end, plan.outEndFrames, plan.mixOutFrames + std::max(0, plan.fadeOutMs) * qint64(eter::kRate) / 1000});
    players_[player]->setEnd(end);
}

void MainWindow::startStandby(int fadeOutPlayer, int fadeMs)
{
    const int standby = standbyPlayer();
    if (standby < 0) return;
    waitingForFixed_ = false;
    const bool hasOut = fadeOutPlayer >= 0 && fadeOutPlayer != standby;
    const MixPlan plan = planFor(hasOut ? fadeOutPlayer : -1, standby);
    PlayerWidget *in = players_[standby];
    if (plan.cueInFrames >= 0 && plan.cueInFrames != in->cueFrame()) in->cueTo(plan.cueInFrames);
    if (plan.fadeInMs > 0) in->playMixed(plan.fadeInMs, plan.startLevelDb);
    else in->play();
    if (!hasOut) return;
    // Voice track, ha az átmenethez tartozik, és még nem indult el a mix pont előtt.
    if (plan.vtItemId && in->rowId != vtDoneTo_ && !vtPlaying_) {
        vtDoneTo_ = in->rowId;
        if (plan.vtOffsetMs <= 0) {
            startVoiceTrack(plan.vtItemId, plan.vtDuckDb);
        } else {
            vtPending_.toRowId = in->rowId;
            vtPending_.player = standby;
            vtPending_.startFrame = in->cueFrame() + plan.vtOffsetMs * eter::kRate / 1000;
            vtPending_.itemId = plan.vtItemId;
            vtPending_.duckDb = plan.vtDuckDb;
        }
    }
    PlayerWidget *out = players_[fadeOutPlayer];
    extendEndForPlan(fadeOutPlayer, plan);
    handedOver_[fadeOutPlayer] = out->rowId;          // innentől kiúszó: tovább szólhat, de már nem ő van adásban
    const qint64 leftMs = std::max<qint64>(0, out->playEnd() - out->position()) * 1000 / eter::kRate;
    // Beállított végpont: a kimenő elem addig szól tovább, és ott úszik ki. Ha a váltás jóval a mix pont
    // előtt történik (kézi indítás, fix időpont), a kimenő elem azonnal kiúszik, mint eddig.
    const bool atMixPoint = plan.mixOutFrames >= 0 && out->position() >= plan.mixOutFrames - eter::kRate;
    if (plan.fadeStartFrames >= 0 && plan.outEndFrames < 0 && !plan.nonMusic && atMixPoint) {
        // Mix in: a következő már elindult, a kimenő elem a saját mix pontjáig teljes hangerővel szól, onnan úszik ki.
        const qint64 fadeMs = plan.fadeOutMs >= 0 ? plan.fadeOutMs : fadeMs_;
        OutFade &f = outFade_[fadeOutPlayer];
        f.rowId = out->rowId;
        f.startFrame = plan.fadeStartFrames;
        f.endFrame = std::min(out->playEnd(), f.startFrame + fadeMs * eter::kRate / 1000);
        f.fadeMs = static_cast<int>(std::max<qint64>(1, (f.endFrame - f.startFrame) * 1000 / eter::kRate));
        f.curve = plan.curve;
        runOutFades();
        return;
    }
    if (plan.outEndFrames >= 0 && plan.fadeOutMs >= 0 && atMixPoint) {
        OutFade &f = outFade_[fadeOutPlayer];
        f.rowId = out->rowId;
        f.endFrame = std::min(plan.outEndFrames, out->playEnd());
        f.fadeMs = plan.fadeOutMs;
        f.startFrame = f.endFrame - qint64(plan.fadeOutMs) * eter::kRate / 1000;
        f.curve = plan.curve;
        runOutFades();
        return;
    }
    if (plan.nonMusic && atMixPoint) {
        // Nem zenei elem a mix pontján: nem halkul, a saját végéig szól a következő alatt.
        return;
    }
    if (plan.fadeOutMs > 0 || (plan.fadeOutMs == 0 && atMixPoint)) {
        // Beállított kiúsztatás; 0 esetén a kimenő elem a saját végéig szól – de csak a mix ponton. Ha a váltás jóval
        // előtte történik (fix időpont, kézi indítás), a 0 nem azt jelenti, hogy a szám a következő alatt végig
        // szóljon: akkor az általános kiúsztatás jár (lent).
        const int ms = static_cast<int>(std::min<qint64>(plan.fadeOutMs, leftMs));
        if (ms > 0) out->fadeOut(ms, plan.curve);
    } else {
        out->fadeOut(static_cast<int>(std::clamp<qint64>(std::min<qint64>(fadeMs, leftMs), 50, 60000)), plan.curve);
    }
}

// Átadott, de nem halkuló elem (például a következő alatt végig szóló jingle).
bool MainWindow::soundingOn(int player) const
{
    const PlayerWidget *p = players_[player];
    return p->isPlaying() && !p->isFading() && handedOver_[player] >= 0 && handedOver_[player] == p->rowId
           && !(outFade_[player].rowId >= 0 && outFade_[player].rowId == p->rowId);
}

bool MainWindow::leaving(int player) const
{
    const PlayerWidget *p = players_[player];
    return p->isFading() || (outFade_[player].rowId >= 0 && outFade_[player].rowId == p->rowId)
           || (handedOver_[player] >= 0 && handedOver_[player] == p->rowId);
}

// A beállított végpontjukig szóló kimenő elemek kiúsztatása; a 30 ms-os időzítő hívja.
void MainWindow::runOutFades()
{
    for (int i = 0; i < kPlayers; ++i) {
        OutFade &f = outFade_[i];
        if (f.rowId < 0) continue;
        PlayerWidget *p = players_[i];
        if (p->rowId != f.rowId || !p->isPlaying() || p->isFading()) {
            f.rowId = -1;
            continue;
        }
        const qint64 pos = p->position();
        const qint64 leftMs = std::max<qint64>(0, f.endFrame - pos) * 1000 / eter::kRate;
        if (f.fadeMs > 0 && pos >= f.startFrame) {
            f.rowId = -1;
            p->fadeOut(static_cast<int>(std::max<qint64>(30, leftMs)), f.curve);
        } else if (f.fadeMs <= 0 && leftMs <= 30) {
            // Kiúsztatás nélküli vég: ha az elem a saját vége előtt áll meg, rövid lecsengés, hogy ne kattanjon.
            f.rowId = -1;
            if (f.endFrame < p->playEnd() - eter::kRate / 20) p->fadeOut(30, f.curve);
        }
    }
}

// Az adásban szóló voice track indítása és lezárása; a 30 ms-os időzítő hívja.
void MainWindow::runVoiceTrack()
{
    auto &vt = engine_.source(Engine::Vt);
    if (vtPlaying_) {
        float l, r;
        vt.takePeaks(l, r);
        vtPeak_[0] = std::max(vtPeak_[0], l);
        vtPeak_[1] = std::max(vtPeak_[1], r);
        if (vt.takeFinished() || !vt.playing()) endVoiceTrack("finished");
        return;
    }
    // A mix pont után induló voice track: a bejövő elem megfelelő pontján.
    if (vtPending_.toRowId >= 0) {
        PlayerWidget *p = vtPending_.player >= 0 ? players_[vtPending_.player] : nullptr;
        if (!p || p->rowId != vtPending_.toRowId || !p->isPlaying()) {
            vtPending_.toRowId = -1;
        } else if (p->position() >= vtPending_.startFrame) {
            vtPending_.toRowId = -1;
            startVoiceTrack(vtPending_.itemId, vtPending_.duckDb);
        }
        return;
    }
    // A mix pont előtt induló voice track: csak automata üzemmódban tudjuk előre, mikor jön a váltás.
    if (mode_ != Auto) return;
    const int onAir = onAirPlayer();
    const int standby = standbyPlayer();
    if (onAir < 0 || standby < 0) return;
    if (holdAfter(onAir)) return;
    const MixPlan plan = planFor(onAir, standby);
    const int toId = players_[standby]->rowId;
    if (!plan.vtItemId || plan.vtOffsetMs >= 0 || plan.mixOutFrames < 0 || toId == vtDoneTo_) return;
    if (players_[onAir]->position() >= plan.mixOutFrames + plan.vtOffsetMs * eter::kRate / 1000) {
        vtDoneTo_ = toId;
        startVoiceTrack(plan.vtItemId, plan.vtDuckDb);
    }
}

void MainWindow::startVoiceTrack(int itemId, double duckDb)
{
    const Item item = db_->item(itemId);
    if (!item.id) return;
    auto &vt = engine_.source(Engine::Vt);
    std::string err;
    if (!vt.load(item.path.toStdString(), &err)) {
        sayError(QStringLiteral("Lejátszás"), TR("A voice track nem tölthető be: %1").arg(QString::fromStdString(err)), 9000);
        return;
    }
    vt.setEnvelope(env::toSource(env::fromString(item.volumeEnv), eter::kRate));
    vt.setEnd(item.cueOutMs * eter::kRate / 1000);
    vt.play();
    vtTitle_ = item.title;
    vtDuckDbShown_ = duckDb;
    vtDuckGain_ = std::pow(10.0, duckDb / 20.0);
    vtPlaying_ = true;
    applyDuck();
    vtLogId_ = db_->logStart(item, 0, 1, mode_ == Auto ? "auto" : "assist");
    say(TR("Voice track szól: %1").arg(item.title), 0);
}

void MainWindow::endVoiceTrack(const QString &reason)
{
    engine_.source(Engine::Vt).unload();
    db_->logEnd(vtLogId_, reason);
    vtLogId_ = 0;
    vtPlaying_ = false;
    applyDuck();
    statusBar()->clearMessage();
}

// A főablak lejátszója: az adásban lévő (ennek híján a készenlétben álló) látszik; alatta a sáv.
void MainWindow::updatePlayerView()
{
    if (!playerStack_ || !strip_) return;
    const int onAir = onAirPlayer(), standby = standbyPlayer();
    const qint64 nowMs = QDateTime::currentMSecsSinceEpoch();
    if (pinnedPlayer_ >= 0 && (nowMs - pinnedAt_ > 20000 || (onAir >= 0 && onAir != pinnedOnAir_ && pinnedOnAir_ != -2))) pinnedPlayer_ = -1;
    if (pinnedPlayer_ >= 0 && pinnedOnAir_ == -2) pinnedOnAir_ = onAir;
    int show = pinnedPlayer_;
    if (show < 0) show = onAir;
    if (show < 0) show = standby;
    if (show < 0)
        for (int i = 0; i < kPlayers; ++i)
            if (players_[i]->isPlaying()) show = i;
    if (show < 0) show = shownPlayer_;
    if (show != shownPlayer_ || playerStack_->currentIndex() != show) {
        shownPlayer_ = show;
        playerStack_->setCurrentIndex(show);
    }

    // Mix pont a szóló elemen: hol indul a következő, és milyen beállítással.
    for (int i = 0; i < kPlayers; ++i) {
        PlayerWidget *p = players_[i];
        p->setLeaving(p->isPlaying() && leaving(i), soundingOn(i));
        if (i == onAir && standby >= 0) {
            const MixPlan plan = planFor(onAir, standby);
            const bool automatic = autoMixMode(rowById(p->rowId), rowById(players_[standby]->rowId), planTransition_.toEntryId != 0) != 0;
            const QString label = automatic ? TR("AUTO MIX → %1").arg(playerLetter(standby))
                                  : planTransition_.toEntryId ? TR("MENTETT MIX → %1").arg(playerLetter(standby))
                                                              : TR("MIX → %1").arg(playerLetter(standby));
            p->setMixPoint(plan.mixOutFrames, label, playerColor(standby));
            extendEndForPlan(i, plan);
        } else {
            p->setMixPoint(-1, {}, {});
        }
    }

    // Voice track
    QString vtLeft;
    if (vtPlaying_) {
        auto &vt = engine_.source(Engine::Vt);
        vtLeft = QStringLiteral("−") + mmss(std::max<qint64>(0, vt.duration() - vt.position()) * 1000 / eter::kRate);
    }
    for (int i = 0; i < kPlayers; ++i)
        players_[i]->setVtChip(vtPlaying_ && i == onAir ? TR("VT SZÓL · %1").arg(vtLeft) : QString());
    strip_->setVoiceTrack(vtPlaying_ ? vtTitle_ : QString(),
                          vtPlaying_ ? TR("SZÓL · zene %1 dB").arg(i18n::locale().toString(vtDuckDbShown_, 'f', 0).replace('-', QStringLiteral("−")))
                                     : QString(),
                          vtLeft);

    QVector<PlayerStrip::Tile> tiles;
    for (int i = 0; i < kPlayers; ++i) {
        const PlayerWidget *p = players_[i];
        if (!playerUsable(i) && !p->isLoaded()) continue;   // két lejátszónál a C csak addig látszik, amíg szól
        PlayerStrip::Tile t;
        t.letter = playerLetter(i);
        t.color = playerColor(i);
        t.shown = i == shownPlayer_;
        const QString r = routes_[playerChannel(i)];
        t.output = r.isEmpty() ? TR("alapért.") : r;
        if (p->isLoaded()) {
            const Row *row = rowById(p->rowId);
            t.title = row ? (row->item.artist.isEmpty() ? row->item.title : row->item.title + QStringLiteral(" – ") + row->item.artist)
                      : !trial_[i].title.isEmpty() ? trial_[i].title
                          : QFileInfo(p->path()).completeBaseName();
            const qint64 dur = p->playEnd(), pos = p->position();
            if (p->isPlaying()) {
                t.state = !onProgramBus(i) ? PlayerStrip::Trial : !leaving(i) ? PlayerStrip::OnAir : soundingOn(i) ? PlayerStrip::Sounding : PlayerStrip::Leaving;
                t.time = QStringLiteral("−") + mmss(std::max<qint64>(0, dur - pos) * 1000 / eter::kRate);
                if (i == onAir) t.warn = theme::endWarnPhase(onAirLeftMs());
            } else {
                t.state = i == standby ? PlayerStrip::Ready : pos != p->cueFrame() ? PlayerStrip::Paused : PlayerStrip::Loaded;
                if (dur > 0) t.time = mmss(std::max<qint64>(0, dur - p->cueFrame()) * 1000 / eter::kRate);
            }
        }
        tiles << t;
    }
    strip_->setTiles(tiles);

    const QString nk = Shortcuts::display(Shortcuts::instance().key(QStringLiteral("next")));   // a beállított billentyű
    const QString nextText = standby >= 0 ? (nk.isEmpty() ? TR("Következő\n%1 lejátszó").arg(playerLetter(standby))
                                                          : TR("Következő\n%1 lejátszó · %2").arg(playerLetter(standby), nk))
                                          : (nk.isEmpty() ? TR("Következő") : TR("Következő\n%1").arg(nk));
    if (nextBtn_->text() != nextText) nextBtn_->setText(nextText);
}

QString MainWindow::rowPlayerStatus(const Row &row) const
{
    if (row.player < 0) return row.state == Row::Playing ? TR("ADÁSBAN") : TR("KÉSZENLÉT");
    const QString l = playerLetter(row.player);
    if (row.state == Row::Playing && !onProgramBus(row.player)) return TR("PRÓBA · %1").arg(l);
    if (row.state == Row::Playing)
        return !leaving(row.player) ? TR("ADÁSBAN · %1").arg(l) : soundingOn(row.player) ? TR("SZÓL · %1").arg(l) : TR("KIÚSZIK · %1").arg(l);
    return standbyPlayer() == row.player ? TR("KÉSZENLÉT · %1").arg(l) : TR("BETÖLTVE · %1").arg(l);
}

static bool isMusicKind(const QString &kind) { return kind.isEmpty() || kind == QLatin1String("music"); }

bool MainWindow::autoMixApplies(const Row *from, const Row *to) const
{
    return autoMix_ && from && to && isMusicKind(from->item.kind) && isMusicKind(to->item.kind);
}

// 0: a mentett beállítás (vagy az alapértelmezés) szól; 1: két zene, automatikus mix; 2: nem zenei elem is van az
// átmenetben, és automatikus mix módban azt is a program keveri (Beállítások → Automatikus mix → Minden elem).
int MainWindow::autoMixMode(const Row *from, const Row *to, bool hasSaved) const
{
    if (!autoMix_ || !from || !to) return 0;
    // Rövid elem (jingle, voice track, sweeper, legfeljebb 30 mp) saját outro jelölője akkor is érvényes, ha az elem
    // zenei kategóriában van: a következő elem a jelölőnél indul, alatta (a jelölőt a felhasználó tette oda).
    if (from->item.userMixOutMs > 0 && from->item.durationMs <= 30000 && smartFor(from).savedWins) return 0;
    if (isMusicKind(from->item.kind) && isMusicKind(to->item.kind)) return 1;
    const eter::SmartMixSettings &sm = smartFor(from);   // a kimenő elem kategóriájának sablonja (ha van)
    if (!sm.allItems) return 0;
    if (sm.savedWins) {
        // A kézzel mentett átmenet, és az elem saját (az elemszerkesztőben vagy a Mix editorban mentett) mix pontja
        // és kezdőpontja érvényes marad.
        if (hasSaved) return 0;
        if (from->item.userMixOutMs > 0 || to->item.cueInMs > 0) return 0;
    }
    return 2;
}

QColor MainWindow::playerColor(int i)
{
    return theme::playerColor(std::clamp(i, 0, kPlayers - 1));   // Beállítások → Megjelenés
}

void MainWindow::setAutoMix(bool on)
{
    const bool changed = on != autoMix_;
    autoMix_ = on;
    if (mixAuto_) mixAuto_->setChecked(on);
    if (mixEditor_) mixEditor_->setChecked(!on);
    if (db_->setting("mix_mode", "auto") != (on ? "auto" : "editor")) db_->setSetting("mix_mode", on ? "auto" : "editor");
    if (mixPage_) mixPage_->setAutoMixActive(on);
    if (!changed) return;
    ++mixVersion_;
    if (remote_ && remoteStateTimer_ && remote_->clientCount()) remoteStateTimer_->start();
    say(on ? TR("Automatikus mix: a zenék közti átmeneteket a program keveri; a nem zenei elemeké a mentett beállítás szerint szól.")
           : TR("Mix editor: minden átmenet a mentett beállítások szerint szól."), 8000);
    refreshTable();
}

// „Most szól”: az adásban lévő (nem kiúszó) elem és a készenlétben álló. Ha csak kiúszó elem szól, marad az előző;
// ha 3 mp-ig semmi sem szól, a szünet szövege kerül ki.
void MainWindow::updateNowPlaying()
{
    fireTrackHooks();
    if (!nowPlaying_) return;
    const NowPlaying::Config &c = nowPlaying_->config();
    const bool np = c.fileEnabled || c.icecastEnabled;
    const bool st = streams_ && streams_->wantsTitles();
    if (!np && !st) return;
    // Ugyanaz a cím a Now playing fájlnak / Icecastnak és a stream enkódereknek.
    auto setTracks = [&](const NowPlaying::Track &a, const NowPlaying::Track &b) {
        if (np) nowPlaying_->setTracks(a, b);
        if (st) streams_->setTracks(a, b);
    };
    auto trackOf = [this](int player) {
        NowPlaying::Track t;
        if (player < 0) return t;
        const PlayerWidget *p = players_[player];
        if (!p->isLoaded()) return t;
        if (const Row *row = rowById(p->rowId)) {
            t.itemId = row->item.id;
            t.title = row->item.title;
            t.artist = row->item.artist;
            t.category = row->item.categoryName;
            t.durationMs = row->item.durationMs;
            t.music = isMusicKind(row->item.kind);
        } else {
            t.title = QFileInfo(p->path()).completeBaseName();
        }
        return t;
    };
    const int onAir = onAirPlayer();
    if (onAir < 0 && emergencyPlaying()) {
        NowPlaying::Track t, n;
        if (const auto *x = emg_->current()) t = {x->id, x->title, x->artist, x->category, x->durationMs, isMusicKind(x->kind)};
        if (const auto *x = emg_->next()) n = {x->id, x->title, x->artist, x->category, x->durationMs, isMusicKind(x->kind)};
        nowIdleSince_ = 0;
        setTracks(t, n);
        return;
    }
    const NowPlaying::Track next = trackOf(standbyPlayer());
    if (onAir >= 0) {
        nowIdleSince_ = 0;
        setTracks(trackOf(onAir), next);
        return;
    }
    const bool anything = std::any_of(std::begin(players_), std::end(players_), [](PlayerWidget *p) { return p->isPlaying(); });
    if (anything) return;                                  // csak kiúszó elem szól: marad az előző cím
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    if (!nowIdleSince_) nowIdleSince_ = now;
    if (now - nowIdleSince_ >= 3000) setTracks({}, next);
}

// A mini mixer faderjei a hangmotor csatornáinak erősítéseként (a mix és a hangerőgörbe fölött). A fő kimenet
// minden adásba menő csatornára hat; a ráfektetett elemek csak a fő kimenet faderét követik.
void MainWindow::applyMixerGains()
{
    if (!mixer_) return;
    const float out = mixer_->gain(ChannelMixer::Out);
    // A fő fader külön megy a hangmotornak: a többi csatorna mérője a saját szintjét mutatja.
    const auto set = [this, out](Engine::Channel c, float gain) {
        engine_.source(c).setGain(gain);
        engine_.source(c).setMaster(out);
    };
    for (int i = 0; i < kPlayers; ++i) set(playerChannel(i), mixer_->gain(i) * micGain_);
    set(Engine::Vt, mixer_->gain(ChannelMixer::Vt));
    for (int c = Engine::Cart1; c <= Engine::CartLast; ++c) set(static_cast<Engine::Channel>(c), mixer_->gain(ChannelMixer::Cart));
    for (int v = 0; v < Engine::kOverlayVoices; ++v) set(static_cast<Engine::Channel>(Engine::Ovl1 + v), 1.f);
    if (emg_) emg_->setGain(micGain_, out);
    // Élő bemenetek (hangbuszok): a mikrofon csak bekapcsolva szól.
    engine_.setLiveGain(0, micLocal_ ? mixer_->gain(ChannelMixer::Mic) : 0.f, out);
    engine_.setLiveGain(1, mixer_->gain(ChannelMixer::Line), out);
}

// Csendvédelem: automata módban, ha a szóló elem második felében hosszabb ideig nem szól semmi (rejtett szám,
// hosszú csend a fájlban), indul a következő elem. A mini mixer faderje nem számít: a jelet a fader előtt nézi.
void MainWindow::guardDeadAir(const float *playerPeak, float otherPeak)
{
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    bool quiet = false;
    const int onAir = onAirPlayer();
    const Row *airRow = onAir >= 0 ? rowById(players_[onAir]->rowId) : nullptr;
    if (mode_ == Auto && deadAirOn_ && onAir >= 0 && !(airRow && airRow->natural) && otherPeak < 0.003f && !vtPlaying_ && !players_[onAir]->isStream()) {
        PlayerWidget *p = players_[onAir];   // (élő streamnél az újrakapcsolódás ideje dönt, lásd Beállítások)
        const float gain = mixer_ ? mixer_->gain(onAir) * mixer_->gain(ChannelMixer::Out) : 1.f;
        const bool othersSilent = std::none_of(std::begin(players_), std::end(players_), [&](PlayerWidget *q) {
            const int k = int(std::find(std::begin(players_), std::end(players_), q) - std::begin(players_));
            return k != onAir && q->isPlaying() && playerPeak[k] > 0.003f;
        });
        quiet = gain > 0.001f && othersSilent && p->isPlaying() && p->playEnd() > 0 && p->position() > p->playEnd() / 2
                && playerPeak[onAir] / gain < 0.00316f;        // −50 dBFS
    }
    if (!quiet || programOutputDead(500)) {                // kiesett hangkimenetnél nem az elem néma
        deadSince_ = 0;
        return;
    }
    if (!deadSince_) deadSince_ = now;
    if (now - deadSince_ < deadAirMs_) return;
    deadSince_ = 0;
    if (standbyPlayer() < 0 || standbyIsEarlyFixed() || holdAfter(onAir)) return;
    sayError(QStringLiteral("Lejátszás"), TR("Csend az adásban (%1 mp): indul a következő elem.").arg(deadAirMs_ / 1000.0, 0, 'f', 1), 8000);
    startStandby(onAir, 200);
}

// Őrszem: automata módban semmi sem szól, pedig van mit indítani, és nem a kezelő állította meg (Mindent leállít,
// Szünet / Stop a lejátszón), és nem fix idejű elemre vár. Ilyenkor a lejátszás valahol elakadt: 4 másodperc után a
// következő elem indul, és a naplóba kerül. (A csendvédelem csak a szóló elemen belüli csendet figyeli.)
void MainWindow::guardStall(float otherPeak)
{
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    bool anyPlaying = false, held = false;
    for (int i = 0; i < kPlayers; ++i) {
        anyPlaying = anyPlaying || players_[i]->isPlaying();
        held = held || (players_[i]->isLoaded() && players_[i]->heldByUser);
    }
    if (anyPlaying) {
        stoppedByUser_ = false;
        hadPlayback_ = true;
    }
    // Indítás után automata módban is ez indítja a lejátszást (szándékos: a gép újraindulása után megy tovább az adás).
    if (mode_ != Auto || anyPlaying || held || emergencyPlaying() || programResume_ || startAsk_ || stoppedByUser_ || vtPlaying_ || otherPeak > 0.003f || micOn_) {
        stallSince_ = 0;
        return;
    }
    if (!stallSince_) {
        stallSince_ = now;
        return;
    }
    if (now - stallSince_ < 4000) return;
    stallSince_ = 0;
    const bool stale = releaseStaleRows();
    reconcile();
    const int standby = standbyPlayer();
    if (standby < 0 || standbyIsEarlyFixed()) {
        if (stale) refreshTable();
        return;                                   // nincs mit indítani, vagy a fix időpontra vár (az indítja)
    }
    const Row *row = rowById(players_[standby]->rowId);
    const QString title = row ? row->item.title : QStringLiteral("?");
    if (!hadPlayback_) {
        // Indítás után, automata módban: nem hiba, a műsor magától indul.
        elog::info(QStringLiteral("Lejátszás"), QStringLiteral("Indítás után automata módban: a lejátszás elindul (%1)").arg(title));
        say(TR("Automata mód: a lejátszás elindul."), 6000);
    } else {
        elog::warning(QStringLiteral("Lejátszás"), QStringLiteral("Automata módban 4 mp óta nem szólt semmi%1: újraindítás (%2)")
                                                       .arg(waitingForFixed_ ? QStringLiteral(" (fix elemre várt)") : QString(), title));
        sayError(QStringLiteral("Lejátszás"), TR("A lejátszás elakadt: indul a következő elem."), 8000);
    }
    startStandby(-1, 0);
    refreshTable();
}

void MainWindow::reloadMixSettings()
{
    smart_ = loadSmartMix(db_);
    assistAutoTrans_ = db_->setting("assist_auto_transitions", "0") == QLatin1String("1");
    // Lejátszott elemek a playlistben: 30 marad (alap), vagy a beállított szám (0: azonnal eltűnnek).
    keepPlayed_ = db_->setting("remove_played", "0") == QLatin1String("1") ? std::clamp(db_->setting("keep_played", "0").toInt(), 0, 30) : 30;
    // Elem–lejátszó hozzárendelés (alapból kikapcsolva).
    playerMap_.clear();
    if (db_->setting("player_map", "0") == QLatin1String("1"))
        for (const QString &k : kindKeys()) {
            const int p = db_->setting(QStringLiteral("player_map_") + k, "-1").toInt();
            if (p >= 0 && p < kPlayers) playerMap_.insert(k, p);
        }
    stopAfter_.clear();
    for (const QString &id : db_->setting("stop_after").split(QLatin1Char(','), Qt::SkipEmptyParts)) stopAfter_.insert(id.toInt());
    if (table_) table_->viewport()->update();
    mixCache_.clear();
    deadAirOn_ = deadAirGuard(db_);
    deadAirMs_ = deadAirMs(db_);
    const double mixDb = db_->setting("auto_mix_threshold_db", "-24").toDouble();
    const double cueDb = db_->setting("auto_cue_threshold_db", "-45").toDouble();
    for (auto *p : players_) {
        p->autoMixDb = mixDb;
        p->autoCueDb = cueDb;
    }
    ++mixVersion_;   // a terv újraszámolása
    if (table_) {
        const int before = rows_.size();
        trimHistory();                         // a „lejátszott elemek eltűnnek” beállítás azonnal érvényesül
        if (rows_.size() != before) {
            persistOrder();
            refreshTable();
        }
    }
    if (mixPage_) mixPage_->reloadSmartMix();
}

void MainWindow::configureNowPlaying()
{
    nowPlaying_->configure(NowPlaying::loadConfig());
    if (streams_) streams_->setNowPlayingConfig(NowPlaying::loadConfig());
    updateNowPlaying();
}

QString MainWindow::nowPlayingStatus() const
{
    return nowPlaying_ ? nowPlaying_->status() : QString();
}

// Élő stream az átmenetben: a kimenő stream a tervezett hossza végén 2 mp alatt kiúszik, a következő elem a kiúszás
// elején indul; a bejövő streamben nem lehet ugrani (nincs kezdőpont). A mentett voice track marad.
// Mix in pont: a következő elem Mix in pontja illeszkedik a kimenő elem mix pontjához (outro kezdetéhez), vagyis az elem a
// kezdőpontjától (Mix in − Cue in) ennyivel korábban indul – a halk vagy felúszó kezdetű számok mélyebben szólnak be.
// A kimenő elem a saját mix pontjától kezd halkulni. Mentett (kézi) átmenetnél, „egymás után” és „vágás” átmenetnél,
// valamint adatfolyamnál nem érvényes.
void MainWindow::applyMixIn(MixPlan &plan, int outPlayer, int inPlayer)
{
    if (outPlayer < 0 || inPlayer < 0 || plan.mixOutFrames <= 0 || planTransition_.toEntryId) return;
    if (players_[outPlayer]->isStream() || players_[inPlayer]->isStream()) return;
    const Row *outRow = rowById(players_[outPlayer]->rowId), *inRow = rowById(players_[inPlayer]->rowId);
    if (!outRow || !inRow || inRow->item.mixInMs <= 0) return;
    const ClockTrans outTrans = effTrans(*outRow), inTrans = effTrans(*inRow);
    if (outTrans.out == QLatin1String("after") || inTrans.in == QLatin1String("after") || inTrans.in == QLatin1String("cut")) return;
    const qint64 cue = plan.cueInFrames >= 0 ? plan.cueInFrames : players_[inPlayer]->cueFrame();
    const qint64 lead = inRow->item.mixInMs * eter::kRate / 1000 - cue;
    if (lead <= 0) return;
    const qint64 floor = players_[outPlayer]->cueFrame();
    const qint64 trigger = std::max(floor, plan.mixOutFrames - lead);
    if (trigger >= plan.mixOutFrames) return;
    plan.fadeStartFrames = plan.mixOutFrames;
    plan.mixOutFrames = trigger;
}

MainWindow::MixPlan MainWindow::planFor(int outPlayer, int inPlayer)
{
    const Row *natOut = outPlayer >= 0 && !players_[outPlayer]->isStream() ? rowById(players_[outPlayer]->rowId) : nullptr;
    const Row *natIn = inPlayer >= 0 ? rowById(players_[inPlayer]->rowId) : nullptr;
    if (natOut && natOut->natural) {
        // Természetes lejátszás: a fájl végéig szól, a következő utána indul (a mentett átmenet sem számít).
        MixPlan plan;
        plan.mixOutFrames = plan.outEndFrames = players_[outPlayer]->playEnd();
        plan.fadeOutMs = 0;
        return plan;
    }
    MixPlan plan = planForBase(outPlayer, inPlayer);
    if (natIn && natIn->natural) {
        plan.cueInFrames = -1;
        plan.fadeInMs = 0;
        plan.vtItemId = 0;
    }
    plan.saved = planTransition_.toEntryId != 0;
    applyClockTrans(plan, outPlayer, inPlayer);
    if (outPlayer >= 0 && players_[outPlayer]->isStream()) {
        const qint64 end = players_[outPlayer]->mixOutFrame();
        const qint64 fade = 2 * eter::kRate;
        if (end > 0) {
            plan.mixOutFrames = std::max<qint64>(0, end - fade);
            plan.outEndFrames = end;
            plan.fadeOutMs = 2000;
            plan.curve = eter::FadeCurve::SCurve;
            plan.nonMusic = false;
        }
    }
    if (inPlayer >= 0 && players_[inPlayer]->isStream()) {
        plan.cueInFrames = -1;
        plan.fadeInMs = 0;
    }
    applyMixIn(plan, outPlayer, inPlayer);
    return plan;
}

// Fejlesztéshez: az adásban szóló lejátszó kiürítése jelzés nélkül, mintha a lejátszás vége elveszett volna.
void MainWindow::dropOnAirForTest()
{
    const int p = onAirPlayer();
    if (p >= 0) players_[p]->eject();
}

qint64 MainWindow::onAirLeftMsForTest() const
{
    const int p = onAirPlayer();
    if (p < 0) return -1;
    return std::max<qint64>(0, players_[p]->playEnd() - players_[p]->position()) * 1000 / eter::kRate;
}

QString MainWindow::playersForTest()
{
    QStringList out;
    for (int p = 0; p < kPlayers; ++p) {
        const PlayerWidget *pw = players_[p];
        if (!pw->isPlaying()) continue;
        const Row *r = rowById(pw->rowId);
        out << QStringLiteral("%1@%2%3").arg(r ? r->item.title : QStringLiteral("?"))
                   .arg(pw->position() * 10 / eter::kRate / 10.0, 0, 'f', 1)
                   .arg(leaving(p) ? QStringLiteral("↓") : QString());
    }
    out.sort();
    return out.join(QStringLiteral(" + "));
}

// Az elem hallható vége (képkocka): a kimenő jel a szám szintje alatt legfeljebb 24 dB-lel; a kijelölt kifutási pontnál
// (cue out) nem később. Hullámkép nélkül a fájl (vagy a cue out) vége.
qint64 MainWindow::audibleEndFrame(int player)
{
    const PlayerWidget *p = players_[player];
    qint64 end = p->playEnd();
    if (const Row *r = rowById(p->rowId); r && r->natural) return end;
    if (const Row *r = rowById(p->rowId); r && r->item.cueOutMs > 0) end = std::min(end, r->item.cueOutMs * eter::kRate / 1000);
    if (const eter::MixProfile &pr = p->mixProfile(); pr.valid && !pr.rawDb.empty())
        end = std::min(end, transplan::audibleEndMs(pr, std::numeric_limits<qint64>::max()) * eter::kRate / 1000);
    return std::max<qint64>(0, end);
}

// A sor érvényes átmenete: az óraséma (vagy a sor) beállítása; ha a kilépés automatikus, az elemé, ennek híján a
// kategóriáé (Hangtár → Kategóriák…, Elem szerkesztése: „Utána”). Rövid elemnél a saját outro jelölő ez utóbbiaknál erősebb.
ClockTrans MainWindow::effTrans(const Row &row) const
{
    ClockTrans t = row.trans;
    if (t.out != QLatin1String("auto")) return t;
    const ClockTrans *own = nullptr;
    if (row.item.trans.out != QLatin1String("auto")) {
        own = &row.item.trans;
    } else {
        const auto it = catTrans_.constFind(row.item.categoryId);
        if (it != catTrans_.constEnd() && it->out != QLatin1String("auto")) own = &*it;
    }
    if (own && transplan::ownMarkerWins(row.item) && (!autoMix_ || smartFor(&row).savedWins)) return t;
    if (own) {
        t.out = own->out;
        t.align = own->align;
        t.duckDb = own->duckDb;
    }
    return t;
}

void MainWindow::reloadCatTrans()
{
    catTrans_.clear();
    catNoStretch_.clear();
    for (const Category &c : db_->categories()) {
        if (categoryNoStretch(db_, c.id)) catNoStretch_.insert(c.id);
        const ClockTrans t = categoryTrans(db_, c.id);
        if (!t.isAuto()) catTrans_.insert(c.id, t);
    }
}

// Az óraséma szerinti átmenet (Ütemező → Óraséma → Átmenet): a kimenő elem „Kilépés”, a bejövő „Belépés” beállítása
// felülírja az automatikus mixet. A Mix editorban mentett átmenet ennél is erősebb (az marad).
void MainWindow::applyClockTrans(MixPlan &plan, int outPlayer, int inPlayer)
{
    if (outPlayer < 0 || inPlayer < 0 || planTransition_.toEntryId) return;
    const Row *outRow = rowById(players_[outPlayer]->rowId), *inRow = rowById(players_[inPlayer]->rowId);
    if (!outRow || !inRow) return;
    // A kimenő elem kilépése: az óraséma (sor), ennek híján az elem, majd a kategória beállítása.
    const ClockTrans outTrans = effTrans(*outRow), inTrans = effTrans(*inRow);
    // Rövid elem (sweeper, jingle) a saját outro jelölőjén indítaná a számot: a jelölő utáni rész hossza.
    const qint64 mark = outRow->item.userMixOutMs * eter::kRate / 1000;
    qint64 markTail = 0;
    if (transplan::ownMarkerWins(outRow->item) && isMusicKind(inRow->item.kind) && plan.mixOutFrames == mark
        && db_->setting("sweeper_intro_only", "1") != "0") {
        qint64 end = audibleEndFrame(outPlayer);
        if (!plan.nonMusic && plan.outEndFrames < 0) end = std::min(end, mark + qint64(plan.fadeOutMs >= 0 ? plan.fadeOutMs : fadeMs_) * eter::kRate / 1000);
        markTail = std::max<qint64>(0, end - mark);
    }
    if (outTrans.isAuto() && inTrans.isAuto() && !markTail) return;
    if (players_[outPlayer]->isStream() || players_[inPlayer]->isStream()) return;
    transplan::Input x;
    x.out = outTrans;
    x.in = inTrans;
    x.unit = eter::kRate / 1000;
    x.outCue = players_[outPlayer]->cueFrame();
    x.outEnd = audibleEndFrame(outPlayer);
    x.inCue = plan.cueInFrames >= 0 ? plan.cueInFrames : players_[inPlayer]->cueFrame();
    x.inEnd = audibleEndFrame(inPlayer);
    x.inIntro = isMusicKind(inRow->item.kind) ? inRow->item.introMs * x.unit : 0;
    x.mixOut = plan.mixOutFrames;
    x.markTail = markTail;
    const transplan::Result r = transplan::apply(x);
    if (!r.applies) return;
    plan.mixOutFrames = r.mixOut;
    plan.outEndFrames = r.outEnd;
    plan.fadeOutMs = r.fadeOutMs;
    plan.nonMusic = false;
    if (r.cut) return;
    plan.curve = eter::FadeCurve::SCurve;
    plan.fadeInMs = r.fadeInMs;
    plan.startLevelDb = r.startLevelDb;
}

MainWindow::MixPlan MainWindow::planForBase(int outPlayer, int inPlayer)
{
    MixPlan plan;
    const Row *outRow = outPlayer >= 0 ? rowById(players_[outPlayer]->rowId) : nullptr;
    const Row *inRow = inPlayer >= 0 ? rowById(players_[inPlayer]->rowId) : nullptr;
    const int from = outRow ? outRow->id : -1, to = inRow ? inRow->id : -1;
    // Az adatbázist csak akkor kérdezzük, ha a pár vagy a mentett mixek megváltoztak.
    if (from != planFrom_ || to != planTo_ || planVersion_ != mixVersion_) {
        planFrom_ = from;
        planTo_ = to;
        planVersion_ = mixVersion_;
        planTransition_ = (from > 0 && to > 0) ? db_->transition(to) : Transition();
        if (planTransition_.fromEntryId != from) planTransition_ = Transition();
    }
    // Automatikus mix: két zene között a hullámforma alapján, a mentett időzítéstől függetlenül; a nem zenei elemek
    // (jingle, reklám, hírek, voice track) átmeneteinél is, ha be van kapcsolva, és nincs rájuk mentett beállítás.
    // A mentett voice track megmarad.
    // A böngészőből küldött voice track átmenete úgy szól, ahogy felvették.
    const bool asRecorded = planTransition_.toEntryId && vtAsRecorded(outRow->item.id, inRow->item.id, planTransition_.vtItemId);
    if (const int how = asRecorded ? 0 : autoMixMode(outRow, inRow, planTransition_.toEntryId != 0)) {
        // A Cue Out után az elem nem szól: a hullámkép is csak addig számít.
        const eter::MixProfile &full = players_[outPlayer]->mixProfile();
        const bool cut = full.valid && outRow->item.cueOutMs > 0 && outRow->item.cueOutMs < full.durMs;
        const eter::MixProfile po = cut ? eter::trimProfile(full, outRow->item.cueOutMs) : full;
        const bool outMusic = isMusicKind(outRow->item.kind), inMusic = isMusicKind(inRow->item.kind);
        const eter::SmartMixSettings &sm = smartFor(outRow);   // a kimenő elem kategóriájának mix sablonja
        if ((sm.enabled || how == 2) && po.valid) {
            const eter::MixProfile none;
            const eter::MixProfile &pi = inPlayer >= 0 ? players_[inPlayer]->mixProfile() : none;
            const eter::SmartMixPlan sp = eter::planAutoMix(po, pi, outMusic, inMusic, outRow->item.bpm, inRow->item.bpm,
                                                            outRow->item.musicKey, inRow->item.musicKey, eter::withEnding(sm, outRow->item.ending));
            if (sp.valid) {
                plan.mixOutFrames = sp.mixOutMs * eter::kRate / 1000;
                plan.outEndFrames = sp.outEndMs * eter::kRate / 1000;
                plan.fadeOutMs = sp.fadeOutMs;
                plan.curve = eter::FadeCurve::SCurve;
                if (inPlayer >= 0 && inRow->item.cueInMs <= 0) {
                    if (pi.valid && sp.cueInMs > 0) plan.cueInFrames = sp.cueInMs * eter::kRate / 1000;
                    else if (!pi.valid && players_[inPlayer]->leadInFrame() > 0) plan.cueInFrames = players_[inPlayer]->leadInFrame();
                }
                if (planTransition_.toEntryId) {
                    plan.vtItemId = planTransition_.vtItemId;
                    plan.vtOffsetMs = planTransition_.vtOffsetMs;
                    plan.vtDuckDb = planTransition_.vtDuckDb;
                }
                return plan;
            }
        }
        if (how == 1) {
            plan.mixOutFrames = players_[outPlayer]->mixOutFrame();
            // A kimenő elem kategóriájának sablonja saját kiúsztatást adhat (különben az általános).
            if (const MixSettingsCache::Entry &e = mixCache_.get(db_, outRow->item.categoryId); e.templateId > 0) plan.fadeOutMs = e.fadeMs;
            if (inPlayer >= 0 && inRow->item.cueInMs <= 0) {
                const qint64 lead = players_[inPlayer]->leadInFrame();
                if (lead > 0) plan.cueInFrames = lead;           // a szám elején lévő csend kimarad
            }
            if (planTransition_.toEntryId) {
                plan.vtItemId = planTransition_.vtItemId;
                plan.vtOffsetMs = planTransition_.vtOffsetMs;
                plan.vtDuckDb = planTransition_.vtDuckDb;
            }
            limitToCueOut(plan, *outRow, outPlayer);
            return plan;
        }
        // nem zenei átmenet, amelynek a hullámképe még nem készült el: a régi szabály szerint (lent)
    }
    if (planTransition_.toEntryId) {
        const Transition &t = planTransition_;
        plan.mixOutFrames = t.mixOutMs * eter::kRate / 1000;
        plan.fadeOutMs = static_cast<int>(t.fadeOutMs);
        if (t.outEndMs > 0) plan.outEndFrames = t.outEndMs * eter::kRate / 1000;
        plan.curve = curveFromName(t.fadeOutCurve);
        plan.cueInFrames = t.cueInMs * eter::kRate / 1000;
        plan.fadeInMs = static_cast<int>(t.fadeInMs);
        plan.startLevelDb = t.startLevelDb;
        plan.vtItemId = t.vtItemId;
        plan.vtOffsetMs = t.vtOffsetMs;
        plan.vtDuckDb = t.vtDuckDb;
        return plan;
    }
    if (outRow) {
        const Item &it = outRow->item;
        plan.mixOutFrames = it.userMixOutMs > 0 ? it.userMixOutMs * eter::kRate / 1000 : players_[outPlayer]->mixOutFrame();
        if (it.fadeOutMs >= 0) plan.fadeOutMs = static_cast<int>(it.fadeOutMs);
        else if (!it.kind.isEmpty() && it.kind != QLatin1String("music")) plan.nonMusic = true;   // alapból nem halkul
        if (!it.fadeCurve.isEmpty()) plan.curve = curveFromName(it.fadeCurve);
        if (it.cueOutMs > 0 && it.userMixOutMs > 0) plan.outEndFrames = it.cueOutMs * eter::kRate / 1000;
        limitToCueOut(plan, *outRow, outPlayer);
    }
    return plan;
}

// A következő elem legkésőbb a kimenő Cue Out pontjánál indul. Zenénél a kiúsztatás is beleférjen; a nem zenei elem a
// Cue Out-ig teljes hangerővel szól (a végét a hangmotor adja, lásd Source::setEnd).
void MainWindow::limitToCueOut(MixPlan &plan, const Row &outRow, int outPlayer)
{
    const Item &it = outRow.item;
    if (it.cueOutMs <= 0) return;
    const qint64 end = std::min(it.cueOutMs * eter::kRate / 1000, std::max<qint64>(0, players_[outPlayer]->duration()));
    if (end <= 0) return;
    const bool own = it.userMixOutMs > 0 && it.userMixOutMs < it.cueOutMs && plan.mixOutFrames == it.userMixOutMs * eter::kRate / 1000;
    if (own) return;                                    // a saját outro pont a Cue Out előtt: ahogy beállították
    if (plan.nonMusic) {
        if (plan.mixOutFrames < 0 || plan.mixOutFrames > end) plan.mixOutFrames = end;
        return;
    }
    const qint64 fade = qint64(plan.fadeOutMs >= 0 ? plan.fadeOutMs : fadeMs_) * eter::kRate / 1000;
    const qint64 latest = std::max(players_[outPlayer]->cueFrame(), end - fade);
    if (plan.mixOutFrames >= 0 && plan.mixOutFrames <= latest) return;
    plan.mixOutFrames = latest;
    plan.outEndFrames = end;
    plan.fadeOutMs = int((end - latest) * 1000 / eter::kRate);
}

void MainWindow::updateMixPairs()
{
    if (!mixPage_) return;
    QVector<MixPair> pairs;
    int prev = -1, ovl = -1;
    for (int i = 0; i < rows_.size() && pairs.size() < 60; ++i) {
        const Row &r = rows_[i];
        if (r.state != Row::Playing && r.state != Row::Cued && r.state != Row::Pending) continue;
        // A ráfektetett elem nem alkot párt: a két szomszédja közti átmenethez tartozik.
        if (r.overlay && (r.overlayVoice >= 0 || overlayActive(i))) {
            if (r.state == Row::Pending && ovl < 0) ovl = i;
            continue;
        }
        if (prev >= 0) {
            MixPair p;
            if (ovl >= 0) {
                p.ovlEntry = rows_[ovl].id;
                p.ovlItem = rows_[ovl].item;
                p.ovlOffsetMs = overlayStartMs(rows_[ovl], &r);
                p.ovlDuckDb = rows_[ovl].overlayDuckDb;
            }
            p.fromEntry = rows_[prev].id;
            p.toEntry = r.id;
            p.from = rows_[prev].item;
            p.to = r.item;
            p.fromOnAir = rows_[prev].state == Row::Playing;
            p.toOnAir = r.state == Row::Playing;
            p.fromTrans = effTrans(rows_[prev]);
            p.toTrans = effTrans(r);
            p.fromNatural = rows_[prev].natural;
            if (i < startText_.size()) p.startText = startText_[i];
            pairs.push_back(p);
        }
        prev = i;
        ovl = -1;
    }
    mixPage_->setPairs(pairs);
}

// A playlist sorainak elemadatai újra a hangtárból (a sorok betöltéskor másolatot kapnak). A szóló elemnél csak a
// megjelenő adatok frissülnek; a készenlétben álló lejátszó az új kezdőpontra áll.
void MainWindow::refreshRowItems()
{
    QHash<int, Item> fresh;
    for (const Row &row : std::as_const(rows_))
        if (row.item.id > 0 && !fresh.contains(row.item.id)) fresh.insert(row.item.id, db_->item(row.item.id));
    QSet<int> changedItems;
    for (Row &row : rows_) {
        const Item &it = fresh.value(row.item.id);
        if (it.id != row.item.id) continue;                 // közben törölték: marad, ami volt
        const Item old = row.item;
        if (old.title == it.title && old.artist == it.artist && old.cueInMs == it.cueInMs && old.categoryId == it.categoryId
            && old.introMs == it.introMs && old.durationMs == it.durationMs && old.cueOutMs == it.cueOutMs
            && old.userMixOutMs == it.userMixOutMs && old.bpm == it.bpm && old.musicKey == it.musicKey && old.vocal == it.vocal
            && old.energy == it.energy && old.volumeEnv == it.volumeEnv && old.enabled == it.enabled && old.path == it.path
            && old.mixInMs == it.mixInMs && old.fadeOutMs == it.fadeOutMs && old.fadeCurve == it.fadeCurve && old.ending == it.ending
            && old.trans.toString() == it.trans.toString())
            continue;
        if (row.state == Row::Playing) {
            // Ami szól, annak a hangja nem változik: csak a felirata és a jellemzői.
            const QString path = row.item.path;
            const qint64 cueIn = row.item.cueInMs, cueOut = row.item.cueOutMs, dur = row.item.durationMs;
            row.item = it;
            protectRow(row);
            row.item.path = path;
            row.item.cueInMs = cueIn;
            row.item.cueOutMs = cueOut;
            row.item.durationMs = dur;
        } else {
            row.item = it;
            protectRow(row);
        }
        changedItems.insert(it.id);
        if (row.state == Row::Cued && row.player >= 0 && players_[row.player]->rowId == row.id && !players_[row.player]->isPlaying()) {
            PlayerWidget *pl = players_[row.player];
            if (old.cueInMs != it.cueInMs) pl->cueTo(startFrameFor(row, row.player));
            if (old.cueOutMs != it.cueOutMs) pl->setEnd(it.cueOutMs * eter::kRate / 1000);
            if (old.introMs != it.introMs) pl->setIntro(it.introMs * eter::kRate / 1000);
            if (old.volumeEnv != it.volumeEnv)
                engine_.source(playerChannel(row.player)).setEnvelope(env::toSource(env::fromString(it.volumeEnv), eter::kRate));
        }
        if ((row.state == Row::Cued || row.state == Row::Playing) && row.player >= 0 && players_[row.player]->rowId == row.id
            && (old.title != it.title || old.artist != it.artist))
            players_[row.player]->setMeta(playerTitle(it), it.artist);
    }
    if (changedItems.isEmpty()) return;
    ++mixVersion_;                       // a mix tervek újraszámolása (cue-in, mix pont)
    refreshTable();
}

void MainWindow::onMixSaved(const QVector<int> &itemIds)
{
    ++mixVersion_;
    for (Row &row : rows_)
        if (itemIds.contains(row.item.id)) {
            row.item = db_->item(row.item.id);
            protectRow(row);
        }
    // A készenlétben álló lejátszó az új kezdőpontra áll.
    for (int p = 0; p < kPlayers; ++p) {
        if (!players_[p]->isLoaded()) continue;
        const Row *row = rowById(players_[p]->rowId);
        if (!row || !itemIds.contains(row->item.id)) continue;
        players_[p]->setIntro(row->item.introMs * eter::kRate / 1000);
        // A hangerőgörbe akár szólás közben is frissülhet (a Mix editorban vagy az elemszerkesztőben mentve).
        engine_.source(playerChannel(p)).setEnvelope(env::toSource(env::fromString(row->item.volumeEnv), eter::kRate));
        if (!players_[p]->isPlaying()) {
            players_[p]->setEnd(row->item.cueOutMs * eter::kRate / 1000);
            players_[p]->cueTo(startFrameFor(*row, p));
        }
    }
    refreshTable();
}

// Ahol az elem indul: a megadott kezdőpont; ha nincs, és be van kapcsolva az eleji csend levágása, az első hang
// (a hullámkép elkészülte után; addig az eleje).
qint64 MainWindow::startFrameFor(const Row &row, int player) const
{
    if (row.natural) return 0;                          // a teljes fájl, az eleji csenddel
    if (row.item.cueInMs > 0) return row.item.cueInMs * eter::kRate / 1000;
    if (player < 0 || players_[player]->isStream() || db_->setting("auto_trim_lead", "1") != QLatin1String("1")) return 0;
    return std::max<qint64>(0, players_[player]->leadInFrame());
}

void MainWindow::next()
{
    // Védett műsor közben a gomb kérdez: egy véletlen megnyomás ne vágja el.
    if (const int onAir = onAirPlayer(); onAir >= 0)
        if (const Row *r = rowById(players_[onAir]->rowId); r && r->guarded)
            if (const Program *p = programById(r->programId); p && p->set.askNext && p->status == QLatin1String("running")) {
                askProgramNext(p->id);
                return;
            }
    nextNow();
}

void MainWindow::nextNow()
{
    const int onAir = onAirPlayer();
    // A műsor utolsó eleme után a pontos idő szerinti elem jön.
    if (onAir >= 0)
        if (const Row *r = rowById(players_[onAir]->rowId); r && r->programId) {
            const int id = r->programId;
            if (std::none_of(rows_.cbegin(), rows_.cend(), [id](const Row &x) { return x.programId == id && x.live(); })) {
                programHoldRow_ = -1;
                prepareProgramEnd(id, eter::now());
            }
        }
    if (standbyPlayer() < 0) {
        say(TR("Nincs készenlétben álló lejátszó."));
        return;
    }
    endRow_ = fadeGoRow_ = 0;            // a kézi Következő mindkettőt felülírja
    startStandby(onAir, fadeMs_);
}

// Igaz, ha a soron következő elem fix idejű, és még nem jött el az ideje.
// A készenlétben álló fix idejű elem még nem indulhat. Legfeljebb „hard_early_s” (alap: 20) másodperccel korábban indulhat: ennyi
// csend helyett inkább korábban szól.
bool MainWindow::standbyIsEarlyFixed()
{
    const int p = standbyPlayer();
    if (p < 0) return false;
    const Row *row = rowById(players_[p]->rowId);
    if (!row || !row->fixedAt.isValid()) return false;
    // A soft pont az ablaka elejétől indulhat (ha az nagyobb a szokásos néhány másodpercnél).
    const qint64 earlyMs = std::max<qint64>(hardEarlyMs(), softEarlyMs(*row));
    return row->fixedAt > eter::now().addMSecs(earlyMs);
}

// HARD fix pont előtt, amikor a készenlétben álló elem indulna (0.113.0: „Túllógás a HARD pont előtt”).
// Ha az elem a hard pontig nem szólna végig: a közte és a hard pont közti sorok már el sem indulnának, kimaradnak;
// az elem maga marad, ha legalább „hard_keep_pct” %-a elszól (a hard pont kiúsztatja), különben kimarad, és a helyére
// a lista egy beleférő eleme, töltelék, vagy (ha „hard_early_s”-nél kevesebb idő maradt) a korábban induló hard pont
// kerül. Kikapcsolt szabálynál vagy főkapcsolónál a régi viselkedés: csak a néhány másodpercig szóló elem marad ki.
// Igaz, ha a készenlétben álló elem kimaradt.
bool MainWindow::dropShortBeforeFixed()
{
    if (mode_ != Auto) return false;
    const int p = standbyPlayer();
    if (p < 0) return false;
    Row *row = rowById(players_[p]->rowId);
    if (!row || row->fixedAt.isValid() || row->timed || row->guarded) return false;
    const int index = indexOfRow(row->id);
    int fi = -1;
    for (int i = index + 1; i < rows_.size(); ++i) {
        if (rows_[i].overlay || !rows_[i].live()) continue;
        if (rows_[i].fixedAt.isValid()) { fi = i; break; }
    }
    const QDateTime now = eter::now();
    if (fi < 0 || rows_[fi].fixedAt <= now) return false;
    const Row &fixed = rows_[fi];
    if (row->trans.filler && index + 1 <= fi && nextLiveAfter(index) == fi) {
        // Töltelék közvetlenül a fix pont előtt: a hiányt tölti ki, a fix pontnál kiúszik. Ha a pont már indulhat (nincs mit
        // kitölteni, például mert az előző elem tovább szólt), nem indul el.
        const qint64 until = now.msecsTo(fixed.fixedAt);
        if (until > std::max<qint64>({hardEarlyMs(), softEarlyMs(fixed), 1000})) return false;
        elog::info(QStringLiteral("Időzítés"), QStringLiteral("A(z) „%1” töltelék nem kell: a(z) %2 már indulhat").arg(row->item.title, fixed.item.title));
        row->state = Row::Skipped;
        row->player = -1;
        db_->setEntryStatus(row->id, "skipped");
        players_[p]->eject();
        trimHistory();
        persistOrder();
        reconcile();
        refreshTable();
        return true;
    }
    if (fixed.timed != 2 && !fixFades(fixed)) return false;   // soft pont, vagy „megvárja”: nem vág
    const int fixedId = fixed.id;
    const QString fixedTitle = fixed.item.title, fixedTime = fixed.fixedAt.toString(QStringLiteral("HH:mm"));
    const qint64 untilMs = now.msecsTo(fixed.fixedAt);
    const qint64 airMs = rowAirMs(*row);
    if (airMs <= untilMs + 1000) return false;               // belefér
    const qint64 earlyMs = hardEarlyMs();
    // Zárolt elem: nem cserélődik; elindul, és a hard pont kiúsztatja. (Pár másodpercre nem indul el: a pont után szól.)
    if (rowLock(*row) && !neverDrops(*row, adGroupIds()) && untilMs > std::max<qint64>(earlyMs, 1000)) return false;
    const QString title = row->item.title;

    // A sorok a készenlétben álló és a hard pont között: el sem indulnának. A reklámok („Reklám nem marad ki”) nem
    // maradnak ki: a hard pont utánra kerülnek.
    const QSet<int> adGroups = adGroupIds();
    QVector<int> between, adBetween, moved;
    for (int j = index + 1; j < fi; ++j)
        if (rows_[j].live() && !rows_[j].overlay) (adProtected(rows_[j], adGroups) ? adBetween : between) << rows_[j].id;
    const bool standbyAd = adProtected(*row, adGroups);
    auto skipIds = [this](const QVector<int> &ids) {
        for (int id : ids)
            if (Row *r = rowById(id)) {
                if (r->state == Row::Cued && r->player >= 0) players_[r->player]->eject();
                r->state = Row::Skipped;
                r->player = -1;
                db_->setEntryStatus(r->id, "skipped");
            }
    };
    auto titles = [this](const QVector<int> &ids) {
        QStringList t;
        for (int id : ids)
            if (const Row *r = rowById(id)) t << QStringLiteral("„%1”").arg(r->item.title);
        return t.join(QStringLiteral(", "));
    };
    auto dropStandby = [&] {
        // Előbb a sor zárul, utána ürül a lejátszó (különben a lejátszó kiürülése „elveszett” sornak látná).
        row->state = Row::Skipped;
        row->player = -1;
        db_->setEntryStatus(row->id, "skipped");
        players_[p]->eject();
    };
    auto moveAds = [&] {
        QVector<int> ids = moved + adBetween;
        moved.clear();
        adBetween.clear();
        if (ids.isEmpty()) return;
        elog::info(QStringLiteral("Időzítés"), QStringLiteral("Nem maradhat ki, a(z) %1 %2 utánra került: %3")
                                                   .arg(fixedTitle, fixedTime, titles(ids)));
        moveRowsAfterFix(ids, fixedId);
    };
    // A készenlétben álló elem kivétele a hard pont elől: zene kimarad, reklám a hard pont utánra kerül.
    auto removeStandby = [&] {
        if (!standbyAd) {
            dropStandby();
            return;
        }
        row->state = Row::Pending;
        row->player = -1;
        players_[p]->eject();
        moved.prepend(row->id);
    };
    auto finish = [&] {
        moveAds();
        trimHistory();
        persistOrder();
        reconcile();
        refreshTable();
    };

    if (!hardOverrunOn() || !fixAutoEnabled()) {
        // A régi szabály: csak ha a hard pontig már legfeljebb néhány másodperc van.
        if (untilMs > earlyMs) return false;
        if (!standbyAd)
            elog::info(QStringLiteral("Időzítés"), QStringLiteral("„%1” kimaradt: csak %2 mp-ig szólt volna a fix „%3” előtt, az %2 mp-cel korábban indul")
                                                       .arg(title).arg((untilMs + 500) / 1000).arg(fixedTitle));
        removeStandby();
        skipIds(between);
        finish();
        return true;
    }

    const bool firstTime = !overrunDecided_.contains(row->id);
    overrunDecided_.insert(row->id);
    auto info = [&](const QString &msg) {
        if (firstTime) elog::info(QStringLiteral("Időzítés"), msg);
    };
    const int keepPct = hardKeepPct();
    const int pct = int(std::clamp<qint64>(untilMs * 100 / std::max<qint64>(airMs, 1), 0, 100));
    const bool canDrop = standbyAd || ((row->item.kind == QLatin1String("music") || row->trans.drop == 2) && row->scheduled && !row->groupId && !overrunKept_.contains(row->id));
    auto keepStandby = [&](const QString &why) {
        info(why);
        if (!between.isEmpty() || !adBetween.isEmpty()) {
            if (!between.isEmpty()) info(QStringLiteral("Kihagyva a %1 %2 előtt (nem indulna el): %3").arg(fixedTitle, fixedTime, titles(between)));
            skipIds(between);
            finish();
        }
        return false;
    };

    if (!canDrop || (pct >= keepPct && !standbyAd)) {
        if (!canDrop && untilMs <= earlyMs) {
            info(QStringLiteral("„%1” kimaradt: csak %2 mp-ig szólt volna a %3 %4 előtt, az korábban indul")
                     .arg(title).arg((untilMs + 500) / 1000).arg(fixedTitle, fixedTime));
            dropStandby();
            skipIds(between);
            finish();
            return true;
        }
        return keepStandby(QStringLiteral("„%1” marad: %2 szól el belőle (%3 %), a %4 %5-kor kiúsztatja")
                               .arg(title, mmss(untilMs)).arg(pct).arg(fixedTitle, fixedTime));
    }

    // Kimarad. Előbb a listában keres beleférő (vagy elég nagy részben elszóló) elemet a hard pont előtt.
    for (int k = 0; k < between.size(); ++k) {
        const Row *c = rowById(between[k]);
        if (!c || c->fixedAt.isValid() || c->timed) continue;
        const qint64 cAir = rowAirMs(*c);
        const bool fits = cAir > 0 && cAir <= untilMs + 1000;
        const bool enough = c->item.kind == QLatin1String("music") && cAir > 0 && cAir * keepPct / 100 <= untilMs;
        if (!fits && !enough) continue;
        const QVector<int> before = between.mid(0, k), after = between.mid(k + 1);
        info(QStringLiteral("„%1” %8: csak %2 (%3 %) szólna a %4 %5 előtt → helyette „%6” (%7)")
                 .arg(title, mmss(untilMs)).arg(pct).arg(fixedTitle, fixedTime, c->item.title, mmss(cAir),
                      standbyAd ? QStringLiteral("a hard pont utánra kerül") : QStringLiteral("kimaradt")));
        overrunKept_.insert(c->id);
        removeStandby();
        skipIds(before);
        if (!fits) skipIds(after);              // a választott elem is belelóg: utána már semmi nem indulna
        if (!before.isEmpty() || (!fits && !after.isEmpty()))
            info(QStringLiteral("Kihagyva a %1 %2 előtt (nem indulna el): %3").arg(fixedTitle, fixedTime, titles(before + (fits ? QVector<int>() : after))));
        finish();
        return true;
    }
    if (untilMs <= earlyMs) {
        info(QStringLiteral("„%1” %2: csak %3 szólna, a %4 %5 korábban indul")
                 .arg(title, standbyAd ? QStringLiteral("a hard pont utánra kerül") : QStringLiteral("kimaradt"), mmss(untilMs), fixedTitle, fixedTime));
        removeStandby();
        skipIds(between);
        finish();
        return true;
    }
    QSet<int> avoid;
    avoid.insert(row->item.id);
    const Item filler = pickHardFiller(fixedId, untilMs, avoid, airMs);
    if (!filler.id)
        return keepStandby(QStringLiteral("„%1” marad (%2 %, %3), mert a töltelék kategóriájában nincs a %4 mp-et kitöltő elem; a %5 %6-kor kiúsztatja%7")
                               .arg(title).arg(pct).arg(mmss(untilMs)).arg((untilMs + 500) / 1000).arg(fixedTitle, fixedTime,
                                    standbyAd ? QStringLiteral(" (reklám: csend helyett inkább belelóg)") : QString()));
    info(QStringLiteral("„%1” %8: csak %2 (%3 %) szólna a %4 %5 előtt → töltelék „%6” (%7, kiúsztatható)")
             .arg(title, mmss(untilMs)).arg(pct).arg(fixedTitle, fixedTime, filler.title, mmss(filler.airMs()),
                  standbyAd ? QStringLiteral("a hard pont utánra kerül") : QStringLiteral("kimaradt")));
    if (!between.isEmpty()) info(QStringLiteral("Kihagyva a %1 %2 előtt (nem indulna el): %3").arg(fixedTitle, fixedTime, titles(between)));
    removeStandby();
    skipIds(between);
    moveAds();
    trimHistory();
    persistOrder();
    const int at = beforeOverlays(indexOfRow(fixedId));          // a fix elem sweepere elé: az a fix elemen marad
    appendItems({filler.id}, at, 0, {}, QStringLiteral("scheduler"));
    if (at >= 0 && at < rows_.size() && rows_[at].item.id == filler.id) {
        overrunKept_.insert(rows_[at].id);
        markFiller(rows_[at].id);
        setRowAdjust(rows_[at], ClockTrans::In);
    }
    reconcile();
    refreshTable();
    return true;
}

bool MainWindow::adsNeverDrop() const { return db_->setting(QStringLiteral("ads_never_drop"), QStringLiteral("1")) != QLatin1String("0"); }

// Reklámblokkok (csoport, amelyben reklám van): a blokk minden sora (a blokk jingléi is) reklámnak számít.
QSet<int> MainWindow::adGroupIds() const
{
    QSet<int> out;
    if (!adsNeverDrop()) return out;
    out.insert(-1);                                     // jelzi, hogy a szabály be van kapcsolva
    for (const Row &r : rows_)
        if (r.groupId && r.item.kind == QLatin1String("ad")) out.insert(r.groupId);
    return out;
}

bool MainWindow::adProtected(const Row &r, const QSet<int> &adGroups) const
{
    return rowLock(r) || neverDrops(r, adGroups);           // a zárolt elem sem marad ki
}

// Reklám vagy „soha nem marad ki” elem: a hard pont előtt nem csonkul, inkább utána szól. (A zárolt elemet a hard pont kiúsztathatja.)
bool MainWindow::neverDrops(const Row &r, const QSet<int> &adGroups) const
{
    if (r.trans.drop == 1) return true;                 // az óraséma szerint soha nem marad ki
    if (!adGroups.contains(-1)) return false;
    return r.item.kind == QLatin1String("ad") || (r.groupId && adGroups.contains(r.groupId));
}

// Sorok áthelyezése a fix pont (és a hozzá tartozó blokk, ráfektetés) utánra, az eredeti sorrendjükben.
void MainWindow::moveRowsAfterFix(const QVector<int> &ids, int fixRowId)
{
    QVector<int> idx;
    for (int id : ids) {
        const int i = indexOfRow(id);
        if (i >= 0 && !idx.contains(i)) idx << i;
    }
    if (idx.isEmpty()) return;
    std::sort(idx.begin(), idx.end());
    QVector<Row> taken;
    for (int i : std::as_const(idx)) taken << rows_[i];
    for (int k = int(idx.size()) - 1; k >= 0; --k) rows_.removeAt(idx[k]);
    int at = indexOfRow(fixRowId);
    if (at < 0) {
        for (const Row &r : std::as_const(taken)) rows_.push_back(r);
        return;
    }
    const int group = rows_[at].groupId;
    int end = at;
    while (end + 1 < rows_.size() && (rows_[end + 1].overlay || (group && rows_[end + 1].groupId == group))) ++end;
    for (int k = 0; k < taken.size(); ++k) rows_.insert(end + 1 + k, taken[k]);
}

int MainWindow::hardKeepPct() const { return std::clamp(db_->setting(QStringLiteral("hard_keep_pct"), QStringLiteral("70")).toInt(), 50, 100); }
qint64 MainWindow::hardEarlyMs() const { return qint64(std::clamp(db_->setting(QStringLiteral("hard_early_s"), QStringLiteral("20")).toInt(), 0, 60)) * 1000; }
bool MainWindow::hardOverrunOn() const { return db_->setting(QStringLiteral("hard_overrun"), QStringLiteral("1")) != QLatin1String("0"); }

// Töltelék a hard pont elé: a töltelék kategóriájából (vagy a „Kitöltés ebből” szerint) a hátralévő időt legjobban
// kitöltő elem: a legrövidebb, amelyik legalább akkora (a hard pont kiúsztatja), különben a leghosszabb, amely után
// legfeljebb „hard_early_s” csend maradna (ennyivel a hard pont korábban indul). Ha ilyen sincs: üres elem.
// Külön töltelék-kategória nélkül a kimaradónál (insteadMs) hosszabb szám nem jön szóba: abból még kisebb rész szólna el.
Item MainWindow::pickHardFiller(int fixRowId, qint64 remainMs, const QSet<int> &avoid, qint64 insteadMs) const
{
    int cat = db_->setting(QStringLiteral("hard_filler_category"), QStringLiteral("0")).toInt();
    const bool own = cat > 0;
    if (cat <= 0) cat = defaultFillCategory(fixRowId);
    const QVector<Item> pool = fillPool(fixRowId, cat, avoid);
    const qint64 earlyMs = hardEarlyMs();
    int best = -1, shortBest = -1;
    for (int i = 0; i < pool.size(); ++i) {
        const qint64 ms = pool[i].airMs();
        if (!own && insteadMs > 0 && ms > remainMs + 1000 && ms >= insteadMs) continue;
        if (ms >= remainMs) {
            if (best < 0 || ms < pool[best].airMs()) best = i;
        } else if (remainMs - ms <= earlyMs && (shortBest < 0 || ms > pool[shortBest].airMs())) {
            shortBest = i;
        }
    }
    const int pick = best >= 0 ? best : shortBest;
    return pick >= 0 ? pool[pick] : Item();
}

// Az előrejelzés: a hard pontok előtti sorok közül melyik nem indulna el, és mi lesz a belelógó utolsóval
// (a kezdési idők becslése után, a playlist kijelzéséhez). Igaz, ha változott.
bool MainWindow::updateOverrunForecast(const QVector<QDateTime> &at)
{
    QHash<int, OverrunNote> out;
    const QDateTime now = eter::now();
    // A döntések emléke: a playlistből már kikerült sorokét elfelejti.
    if (overrunDecided_.size() + overrunKept_.size() > 300) {
        QSet<int> ids;
        for (const Row &r : rows_) ids.insert(r.id);
        for (QSet<int> *set : {&overrunDecided_, &overrunKept_}) *set = set->intersect(ids);
        fillerCache_.clear();
    }
    const bool on = hardOverrunOn();
    if (on) {
        const bool acts = mode_ == Auto && fixAutoEnabled();
        const int keepPct = hardKeepPct();
        const qint64 earlyMs = hardEarlyMs();
        const qint64 nowMs = QDateTime::currentMSecsSinceEpoch();
        const QSet<int> adGroups = adGroupIds();
        for (int fi = 0; fi < rows_.size(); ++fi) {
            const Row &f = rows_[fi];
            if (!f.live() || f.overlay || !f.fixedAt.isValid() || f.fixedAt <= now) continue;
            if (f.timed != 2 && !fixFades(f)) continue;
            const QString fixLabel = QStringLiteral("%1 %2").arg(f.item.title, f.fixedAt.toString(QStringLiteral("HH:mm")));
            QVector<int> after;                                 // a hard pont előtt el sem induló sorok (visszafelé)
            const QString fixTime = f.fixedAt.toString(QStringLiteral("HH:mm"));
            for (int i = fi - 1; i >= 0; --i) {
                const Row &r = rows_[i];
                if (r.state == Row::Playing || r.state == Row::Played || r.guarded) break;   // a védett műsort a fix pont megvárja
                if (!r.live() || r.overlay || i >= at.size() || !at[i].isValid() || programMiss_.contains(r.id)) continue;
                if (r.fixedAt.isValid()) break;
                const qint64 startTo = at[i].msecsTo(f.fixedAt);
                OverrunNote n;
                n.fixRowId = f.id;
                const bool lockCut = rowLock(r) && !neverDrops(r, adGroups) && startTo > std::max<qint64>(earlyMs, 1000);     // zárolt elem: a hard pont kiúsztatja
                if (adProtected(r, adGroups) && !lockCut && (startTo <= 500 || rowAirMs(r) > startTo + 1000)) {
                    // Reklám: nem marad ki, a hard pont utánra kerül (ha a hard pontig nem szólna végig).
                    n.text = TR("→ %1 után").arg(fixTime);
                    n.tip = !neverDrops(r, adGroups) ? TR("Zárolt: nem marad ki; a %1 előtt már nem indulna el, ezért utána kerül adásba.").arg(fixLabel)
                          : r.item.kind == QLatin1String("ad") || r.groupId
                                ? TR("Reklám: nem marad ki; a %1 előtt már nem szólna végig, ezért utána kerül adásba.").arg(fixLabel)
                                : TR("Soha nem marad ki (óraséma); a %1 előtt már nem szólna végig, ezért utána kerül adásba.").arg(fixLabel);
                    out.insert(r.id, n);
                    if (startTo <= 500) {
                        after.prepend(i);
                        continue;
                    }
                    // A helyére a lista egy beleférő eleme kerül (mint a kimaradó zenénél), ha van.
                    for (int k : after) {
                        const Row &c = rows_[k];
                        if (c.fixedAt.isValid() || c.timed || adProtected(c, adGroups)) continue;
                        const qint64 cAir = rowAirMs(c);
                        if (cAir > 0 && (cAir <= startTo + 1000 || (c.item.kind == QLatin1String("music") && cAir * keepPct / 100 <= startTo))) {
                            OverrunNote a;
                            a.fixRowId = f.id;
                            a.text = TR("helyette szól");
                            a.tip = TR("A %1 utánra kerülő „%2” helyett szól, a %1 előtt.").arg(fixLabel, r.item.title);
                            out.insert(c.id, a);
                            break;
                        }
                    }
                    break;
                }
                if (startTo <= 500) {
                    n.skip = true;
                    n.text = TR("kimarad");
                    n.tip = TR("Kimarad: a %1 előtt nem indulna el.").arg(fixLabel);
                    out.insert(r.id, n);
                    after.prepend(i);
                    continue;
                }
                const qint64 air = rowAirMs(r);
                if (air <= startTo + 1000) break;               // belefér: innen visszafelé mind elfér
                if (r.trans.filler) break;                      // töltelék: épp a hiányt tölti ki
                const int pct = int(std::clamp<qint64>(startTo * 100 / std::max<qint64>(air, 1), 0, 100));
                n.pct = pct;
                const bool canDrop = (r.item.kind == QLatin1String("music") || r.trans.drop == 2) && r.scheduled && !r.groupId && !rowLock(r) && !overrunKept_.contains(r.id);
                // A listából beleférő (vagy elég nagy részben elszóló) elem a helyére, mint induláskor.
                int alt = -1;
                if (canDrop && pct < keepPct)
                    for (int k : after) {
                        const Row &c = rows_[k];
                        if (c.fixedAt.isValid() || c.timed || adProtected(c, adGroups)) continue;
                        const qint64 cAir = rowAirMs(c);
                        if (cAir > 0 && (cAir <= startTo + 1000 || (c.item.kind == QLatin1String("music") && cAir * keepPct / 100 <= startTo))) {
                            alt = k;
                            break;
                        }
                    }
                if (alt >= 0) {
                    n.skip = true;
                    n.text = TR("kimarad");
                    n.tip = TR("Kimarad: csak %1 szólna (%2 %); helyette „%3” szól a %4 előtt.").arg(mmss(startTo)).arg(pct).arg(rows_[alt].item.title, fixLabel);
                    OverrunNote a;
                    a.fixRowId = f.id;
                    const qint64 cAir = rowAirMs(rows_[alt]);
                    a.text = cAir <= startTo + 1000 ? TR("helyette szól") : TR("helyette · %1 % szól").arg(int(startTo * 100 / cAir));
                    a.tip = TR("A kimaradó „%1” helyett szól, a %2 előtt.").arg(r.item.title, fixLabel);
                    out.insert(rows_[alt].id, a);
                } else if (canDrop && pct < keepPct) {
                    n.skip = true;
                    if (startTo <= earlyMs) {
                        n.text = TR("kimarad");
                        n.tip = TR("Kimarad: csak %1 szólna (%2 %); a %3 korábban indul.").arg(mmss(startTo)).arg(pct).arg(fixLabel);
                    } else {
                        // Van-e töltelék: drága (a hangtár végignézése), ezért fix pontonként fél percig megjegyzi.
                        auto c = fillerCache_.value(f.id);
                        if (nowMs - c.first > 30000 || std::llabs(c.second.remainMs - startTo) > 20000) {
                            QSet<int> avoid{r.item.id};
                            const Item it = pickHardFiller(f.id, startTo, avoid, air);
                            c = {nowMs, {startTo, it.title}};
                            fillerCache_.insert(f.id, c);
                        }
                        if (c.second.title.isEmpty()) {
                            n.skip = false;
                            n.text = TR("%1 % szól").arg(pct);
                            n.tip = TR("Csak %1 % szólna (%2), de nincs töltelék: marad, a %3 kiúsztatja.").arg(pct).arg(mmss(startTo)).arg(fixLabel);
                        } else {
                            n.text = TR("kimarad · töltelék");
                            n.tip = TR("Kimarad: csak %1 szólna (%2 %). Helyette töltelék, például „%3”; a %4 kiúsztathatja.")
                                        .arg(mmss(startTo)).arg(pct).arg(c.second.title, fixLabel);
                        }
                    }
                } else {
                    n.text = TR("%1 % szól").arg(pct);
                    n.tip = TR("%1 szól el belőle (%2 %), a %3 kiúsztatja.").arg(mmss(startTo)).arg(pct).arg(fixLabel);
                }
                out.insert(r.id, n);
                break;
            }
        }
        if (!acts)
            for (OverrunNote &n : out) n.tip += QStringLiteral("\n") + TR("Csak előrejelzés: automata módban, bekapcsolt Auto igazítással hagyja ki.");
    }
    bool changed = out.size() != overrun_.size();
    if (!changed)
        for (auto it = out.cbegin(); it != out.cend() && !changed; ++it) {
            const auto o = overrun_.constFind(it.key());
            changed = o == overrun_.cend() || o->skip != it->skip || o->text != it->text || o->tip != it->tip;
        }
    overrun_ = out;
    return changed;
}

QString MainWindow::overrunForecastForTest()
{
    updateStartTimes();
    QStringList out;
    for (const Row &r : rows_) {
        const auto o = overrun_.constFind(r.id);
        out << QStringLiteral("%1%2").arg(r.item.title, o == overrun_.cend() ? QString() : QStringLiteral("{%1%2}").arg(o->skip ? QStringLiteral("~") : QString(), o->text));
    }
    return out.join(QStringLiteral(", "));
}

void MainWindow::stopAll()
{
    waitingForFixed_ = false;
    stoppedByUser_ = true;
    endRow_ = fadeGoRow_ = 0;
    vtPending_.toRowId = -1;
    if (vtPlaying_) endVoiceTrack("stopped");
    for (int v = 0; v < Engine::kOverlayVoices; ++v) endOverlay(v, "stopped");
    for (auto *p : players_) p->stop();
    if (cartPanel_) cartPanel_->stopAll();
    if (emergencyPlaying()) {
        emg_->stop(150);
        emergencyPlayoutEnded();
    }
}

void MainWindow::onPlayerFinished(int player)
{
    stallSince_ = 0;
    endTrial(player);
    bool hold = false, fadeGo = false;
    if (Row *row = rowById(players_[player]->rowId)) {
        if (fadeGoRow_ == row->id) {
            fadeGoRow_ = 0;
            fadeGo = onAirPlayer() < 0 || onAirPlayer() == player;
        }
        if (endRow_ == row->id) {
            endRow_ = 0;
            if (onAirPlayer() < 0 || onAirPlayer() == player) {
                hold = true;
                stoppedByUser_ = true;          // az őrszem se indítsa el
                say(TR("Megállás „%1” után: a következő elem a Következő gombbal indul.").arg(row->item.title), 0);
            }
        }
        if (programHoldRow_ == row->id) {
            programHoldRow_ = -1;
            hold = true;
            stoppedByUser_ = true;
            say(TR("A védett műsor véget ért. A normál műsor a Következő gombbal indul."), 0);
        }
        if (stopAfter_.remove(row->id)) {
            // „Megállás ez után”: egyszeri, a következő elem kézzel indul.
            saveStopAfter();
            if (onAirPlayer() < 0 || onAirPlayer() == player) {
                hold = true;
                stoppedByUser_ = true;          // az őrszem se indítsa el
                elog::info(QStringLiteral("Lejátszás"), QStringLiteral("Megállás „%1” után (a következő kézzel indul)").arg(row->item.title));
                say(TR("Megállás „%1” után: a következő elem a Következő gombbal indul.").arg(row->item.title), 0);
            }
        }
        db_->logEnd(row->logId, players_[player]->finishReason());
        row->logId = 0;
        row->state = Row::Played;
        if (row->startedAt.isValid()) row->playedMs = std::max<qint64>(0, row->startedAt.msecsTo(eter::now()));
        row->player = -1;
        db_->setEntryStatus(row->id, "played");
    }
    players_[player]->eject();
    trimHistory();
    reconcile();
    refreshTable();

    // FADE + GO: a kiúszás végén indul a következő, minden üzemmódban.
    if (fadeGo && onAirPlayer() < 0 && !hold && !emergencyPlaying()) {
        if (standbyPlayer() >= 0) startStandby(-1, 0);
        else say(TR("A playlist a végére ért."), 0);
    } else
    // Automata: ha a mix pontnál nem volt mit indítani, vagy a hullámforma még nem készült el.
    // (Ami még kiúszik vagy a következő alatt tovább szól, az nem tartja vissza.)
    if (mode_ == Auto && onAirPlayer() < 0 && !hold && !emergencyPlaying()) {
        if (standbyPlayer() >= 0 && !standbyIsEarlyFixed()) dropShortBeforeFixed();
        if (standbyIsEarlyFixed()) {
            waitingForFixed_ = true;         // a fix idejű elem nem indul a saját időpontja előtt (legfeljebb 20 mp-cel)
            say(TR("Várakozás a fix idejű elemre."), 0);
        } else if (standbyPlayer() >= 0) startStandby(-1, 0);
        else say(TR("A playlist a végére ért."), 0);
    }
}

void MainWindow::stopPlayerForTest(int p) { players_[p]->stop(); }
void MainWindow::ejectClickForTest(int p) { markEjected(p); players_[p]->eject(); onPlayerEjected(p); }
bool MainWindow::playerLoadedForTest(int p) const { return players_[p]->isLoaded(); }
QString MainWindow::playerStatusForTest(int p) const
{
    const PlayerWidget *w = players_[p];
    return QStringLiteral("%1ms %2 %3").arg(w->position() * 1000 / eter::kRate).arg(w->isPlaying() ? "szól" : "áll", w->isFading() ? "halkul" : "-");
}

// A Kiadás gomb: a lejátszóban várakozó (vagy megállított) sor kihagyódik – a következő a lejátszóba kerül.
// A kiürítés előtt kell lefutnia, különben az „elveszett jelzésű sor” logika visszateszi várakozónak, és ugyanaz töltődik újra.
void MainWindow::markEjected(int player)
{
    for (Row &row : rows_) {
        if (row.player == player && (row.state == Row::Cued || row.state == Row::Playing)) {
            db_->logEnd(row.logId, "stopped");
            row.logId = 0;
            row.state = Row::Skipped;
            row.player = -1;
            db_->setEntryStatus(row.id, "skipped");
        }
    }
}

void MainWindow::onPlayerEjected(int player)
{
    markEjected(player);
    endTrial(player);
    reconcile();
    refreshTable();
}

// Sor, amelynek a lejátszójában már másik elem van (vagy üres): a lejátszás véget ért, csak elveszett a jelzése. Lezárja,
// hogy ne foglalja a lejátszót, és ne induljon újra. Igaz, ha talált ilyet.
bool MainWindow::releaseStaleRows()
{
    bool any = false;
    for (Row &row : rows_) {
        if (row.player < 0 || (row.state != Row::Cued && row.state != Row::Playing)) continue;
        if (players_[row.player]->rowId == row.id && players_[row.player]->isLoaded()) continue;
        any = true;
        // A készenléti sor lejátszójának kiürítése (kihagyás, törlés, igazítás) szokásos: csak a szóló sor elvesztése hiba.
        if (row.state == Row::Playing)
            elog::warning(QStringLiteral("Lejátszás"), QStringLiteral("„%1” már nincs a(z) %2. lejátszóban (szólt): lezárva")
                                                       .arg(row.item.title).arg(row.player + 1));
        if (row.state == Row::Playing) {
            db_->logEnd(row.logId, "finished");
            row.logId = 0;
            row.state = Row::Played;
            db_->setEntryStatus(row.id, "played");
        } else {
            row.state = Row::Pending;
        }
        row.player = -1;
    }
    return any;
}

void MainWindow::syncRowStates()
{
    bool changed = releaseStaleRows();
    for (Row &row : rows_) {
        if (row.player < 0 || (row.state != Row::Cued && row.state != Row::Playing)) continue;
        PlayerWidget *p = players_[row.player];
        // A véget ért (de a tick() által még fel nem dolgozott) elem nem „megállított”: szóló marad, a vége majd lezárja.
        // Ha „készenlétinek” venné, a következő indítás elölről újrajátszaná (kétszer szóló jingle, egy naplósorral).
        if (row.state == Row::Playing && p->endPending()) continue;
        const Row::State s = p->isPlaying() ? Row::Playing : Row::Cued;
        if (s == row.state) continue;
        row.state = s;
        changed = true;
        db_->setEntryStatus(row.id, s == Row::Playing ? "playing" : "pending");
        if (s == Row::Playing) {
            row.startedAt = eter::now().addMSecs(-p->position() * 1000 / eter::kRate);
            row.plannedAt = plannedStart_.value(row.id);
            row.playedMs = -1;
            if (!row.logId && onProgramBus(row.player)) {
                row.logId = db_->logStart(row.item, row.id, row.player + 1, mode_ == Auto ? "auto" : "assist");
                // Diagnosztika: automata módban a tervezetthez (fix elemnél a fix időponthoz) képest mennyit késett.
                if (mode_ == Auto) {
                    const QDateTime planned = plannedStart_.value(row.id);
                    qint64 fixDev = row.fixedAt.isValid() && row.timed != 2 ? row.fixedAt.msecsTo(row.startedAt) : 0;
                    // Soft pontnál csak az ablakon túli eltérés számít (az ablakon belül szabályosan korábban vagy később indul).
                    if (isSoftFix(row) && ((fixDev < 0 && -fixDev <= softEarlyMs(row)) || (fixDev > 0 && fixDev <= softLateMs(row)))) fixDev = 0;
                    const qint64 late = planned.isValid() ? planned.msecsTo(row.startedAt) : 0;
                    const QString title = row.item.artist.isEmpty() ? row.item.title : row.item.artist + QStringLiteral(" – ") + row.item.title;
                    diag::itemStarted(title, late, fixDev);
                }
            }
        } else if (p->position() == p->cueFrame()) {
            // Megállították és az elejére állt: ez a lejátszás lezárult.
            db_->logEnd(row.logId, "stopped");
            row.logId = 0;
            row.startedAt = {};
        }
    }
    if (changed) refreshTable();
}

// --------------------------------------------------------------- playlist

MainWindow::Row *MainWindow::rowById(int id)
{
    for (Row &r : rows_)
        if (r.id == id) return &r;
    return nullptr;
}

int MainWindow::indexOfRow(int id) const
{
    for (int i = 0; i < rows_.size(); ++i)
        if (rows_[i].id == id) return i;
    return rows_.size();
}

int MainWindow::selectedRowId() const
{
    const QTableWidgetItem *item = table_->item(table_->currentRow(), 0);
    return item && item->data(kRowIdRole).isValid() ? item->data(kRowIdRole).toInt() : -1;
}

// A kijelölt elemsorok azonosítói, a lista sorrendjében (a fejlécek, órák és jegyzetek nélkül).
QVector<int> MainWindow::selectedRowIds() const
{
    QVector<int> out;
    if (!table_ || !table_->selectionModel()) return out;
    QList<int> views;
    for (const QModelIndex &ix : table_->selectionModel()->selectedRows(0)) views << ix.row();
    std::sort(views.begin(), views.end());
    for (int v : views)
        if (v >= 0 && v < view_.size() && view_[v].kind == ViewRow::Item && view_[v].row < rows_.size()) out << rows_[view_[v].row].id;
    return out;
}

// A lábléc: több kijelölt sornál a darabszám és az összhossz.
void MainWindow::updateSelectionInfo()
{
    if (!listInfo_) return;
    const QVector<int> ids = selectedRowIds();
    QString text = listInfoBase_;
    if (ids.size() > 1) {
        qint64 frames = 0;
        for (int id : ids)
            if (const Row *r = rowById(id)) frames += runFrames(r->item, r->frames);
        text += QStringLiteral("  ·  ") + TR("%1 sor kijelölve (%2)").arg(ids.size()).arg(formatMs(frames * 1000 / eter::kRate));
    }
    if (listInfo_->text() != text) listInfo_->setText(text);
    updateSelectionBar(ids);
}

// Több sor áthelyezése együtt (a sorrendjük megmarad); a lement és a szóló sorok kimaradnak.
void MainWindow::moveRows(const QVector<int> &movingIds, int to)
{
    const QVector<int> ids = withRequestJingles(movingIds);
    LockGate gate(this, ids, to, forcePlaylistId_, TR("%1 sor áthelyezése").arg(ids.size()), true);
    if (!gate) return;
    PlaylistUndo undo(this, TR("%1 sor áthelyezése").arg(ids.size()));
    takenByHand(ids);
    QVector<Row> moving;
    int skipped = 0;
    int insertAt = to;
    for (int i = rows_.size() - 1; i >= 0; --i) {
        if (!ids.contains(rows_[i].id)) continue;
        if (rows_[i].state != Row::Pending && rows_[i].state != Row::Cued) {
            ++skipped;
            continue;
        }
        moving.prepend(rows_[i]);
        rows_.remove(i);
        if (i < insertAt) --insertAt;
    }
    if (moving.isEmpty()) {
        if (skipped) say(TR("Csak a még várakozó sorok rendezhetők át."));
        return;
    }
    insertAt = std::clamp(insertAt, firstMovable(), int(rows_.size()));
    // A blokkok: két azonos blokkbeli sor közé ejtve a blokk tagjai lesznek, máshova téve kikerülnek belőle.
    const int prev = insertAt > 0 ? rows_[insertAt - 1].groupId : 0;
    const int next = insertAt < rows_.size() ? rows_[insertAt].groupId : 0;
    for (int k = 0; k < moving.size(); ++k) {
        Row row = moving[k];
        const int before = row.groupId;
        if (prev && prev == next) {
            row.groupId = prev;
            row.groupName = rows_[insertAt].groupName;
        } else {
            row.groupId = 0;
            row.groupName.clear();
        }
        if (row.groupId != before) db_->setEntryGroup(row.id, row.groupId, row.groupName);
        if (forcePlaylistId_) {
            row.playlistId = forcePlaylistId_;
            row.playlistKey = forcePlaylistKey_;
        } else if (!rows_.isEmpty()) {
            const Row &neighbour = insertAt + k > 0 ? rows_[std::min<int>(insertAt + k, rows_.size()) - 1] : rows_[0];
            row.playlistId = neighbour.playlistId;
            row.playlistKey = neighbour.playlistKey;
        }
        rows_.insert(insertAt + k, row);
    }
    persistOrder();
    reconcile();
    refreshTable();
    selectRowIds(ids);
    if (skipped) say(TR("%1 lement vagy adásban lévő sor a helyén maradt.").arg(skipped));
}

void MainWindow::selectRowIds(const QVector<int> &ids)
{
    if (ids.isEmpty()) return;
    selectRowId(ids.last());
    QItemSelection sel;
    for (int v = 0; v < view_.size(); ++v)
        if (view_[v].kind == ViewRow::Item && ids.contains(rows_[view_[v].row].id))
            sel.select(table_->model()->index(v, 0), table_->model()->index(v, table_->columnCount() - 1));
    table_->selectionModel()->select(sel, QItemSelectionModel::Select);
    updateSelectionInfo();
}

// Több sor a következők közé, a sorrendjükben.
void MainWindow::markNextRows(const QVector<int> &ids)
{
    PlaylistUndo undo(this, TR("%1 sor következőnek").arg(ids.size()));
    moveRows(ids, firstMovable());
    say(TR("Következőként: %1 sor").arg(ids.size()));
}

int MainWindow::selectedHeaderRowId() const
{
    const QTableWidgetItem *item = table_->item(table_->currentRow(), 0);
    return item && item->data(kHeadIdRole).isValid() ? item->data(kHeadIdRole).toInt() : -1;
}

// A táblázat sorai: az egymást követő, azonos blokkba tartozó sorok fölé fejléc kerül;
// a becsukott blokk tagjai nem látszanak.
void MainWindow::rebuildView()
{
    view_.clear();
    int lastKey = -1;
    auto item = [](int i, int first = 0, int count = 0) {
        ViewRow v;
        v.kind = ViewRow::Item;
        v.row = i;
        v.first = first;
        v.count = count;
        return v;
    };
    auto hour = [&](int i) {
        if (rows_[i].playlistKey == lastKey) return;
        lastKey = rows_[i].playlistKey;
        ViewRow h;
        h.kind = ViewRow::Hour;
        h.first = i;
        h.hourKey = lastKey;
        view_.push_back(h);
    };
    auto wave = [&](int i) {
        if (rows_[i].id != expandedRowId_ || nextPlayableAfter(i) < 0) return;
        ViewRow w;
        w.kind = ViewRow::Wave;
        w.row = i;
        view_.push_back(w);
    };
    for (int i = 0; i < rows_.size();) {
        const int g = rows_[i].groupId;
        if (!g) {
            hour(i);
            if (!rows_[i].note.isEmpty()) {
                ViewRow n;
                n.kind = ViewRow::Note;
                n.first = i;
                n.row = i;
                view_.push_back(n);
            }
            view_.push_back(item(i));
            wave(i);
            ++i;
            continue;
        }
        int n = 1;
        while (i + n < rows_.size() && rows_[i + n].groupId == g) ++n;
        hour(i);
        ViewRow h;
        h.kind = ViewRow::Header;
        h.first = i;
        h.count = n;
        view_.push_back(h);
        if (expanded_.contains(g)) {
            for (int k = 0; k < n; ++k) {
                view_.push_back(item(i + k, i, n));
                wave(i + k);
            }
        }
        lastKey = rows_[i + n - 1].playlistKey;              // a blokk belsejében nincs óraelválasztó
        i += n;
    }
}

// A táblázat egy beszúrási helyéhez tartozó index a sorok között.
int MainWindow::insertIndexForView(int viewRow) const
{
    if (viewRow < 0 || viewRow >= view_.size()) return rows_.size();
    const ViewRow &vr = view_[viewRow];
    if (vr.kind == ViewRow::Item) return vr.row;
    if (vr.kind == ViewRow::Wave) return vr.row + 1;
    return vr.first;
}

void MainWindow::selectRowId(int rowId)
{
    const int index = indexOfRow(rowId);
    int header = -1;
    for (int v = 0; v < view_.size(); ++v) {
        if (view_[v].kind == ViewRow::Item && view_[v].row == index) { table_->setCurrentCell(v, 0); return; }
        if (view_[v].kind == ViewRow::Header && index >= view_[v].first && index < view_[v].first + view_[v].count) header = v;
    }
    if (header >= 0) table_->setCurrentCell(header, 0);
}

void MainWindow::toggleGroup(int groupId)
{
    if (!groupId) return;
    if (expanded_.contains(groupId)) expanded_.remove(groupId);
    else expanded_.insert(groupId);
    refreshTable();
}

void MainWindow::insertSavedPlaylist(int savedPlaylistId, int at)
{
    PlaylistUndo undo(this, TR("mentett playlist beillesztése"));
    QString name;
    for (const SavedPlaylist &p : db_->savedPlaylists())
        if (p.id == savedPlaylistId) name = p.name;
    QVector<int> ids;
    for (const Item &it : db_->savedPlaylistItems(savedPlaylistId)) ids << it.id;
    if (ids.isEmpty()) {
        say(TR("Ez a playlist üres, nincs mit beilleszteni."));
        return;
    }
    appendItems(ids, at, db_->nextGroupId(), name);
    say(TR("„%1” beillesztve a playlistbe blokként (%2 elem). A fejlécére kattintva kinyitható.").arg(name).arg(ids.size()));
}

// A táblázatban áthúzott sor: sima sor vagy egy egész blokk (a fejlécénél fogva).
// ---- jegyzetsor -----------------------------------------------------------------------------------

int MainWindow::selectedNoteRowId() const
{
    const int v = table_->currentRow();
    if (v < 0 || v >= view_.size() || view_[v].kind != ViewRow::Note) return -1;
    if (!table_->selectionModel() || !table_->selectionModel()->isRowSelected(v, QModelIndex())) return -1;
    return view_[v].first >= 0 && view_[v].first < rows_.size() ? rows_[view_[v].first].id : -1;
}

void MainWindow::setRowNote(int rowId, const QString &note)
{
    const int i = indexOfRow(rowId);
    if (i < 0) return;
    rows_[i].note = note;
    db_->setEntryNote(rowId, note);
    refreshTable();
}

// Jegyzet csak önálló (blokkon kívüli) elemre kerülhet: a blokk tagjainak felirata nem látszik.
bool MainWindow::noteTargetOk(int i) const
{
    return i >= 0 && i < rows_.size() && !rows_[i].groupId;
}

void MainWindow::copyNote(bool cut)
{
    const int id = selectedNoteRowId();
    if (id < 0) return;
    const Row *r = rowById(id);
    if (!r || r->note.isEmpty()) return;
    noteClip_ = r->note;
    rowClip_.clear();                    // egyszerre egy dolog van a vágólapon
    QApplication::clipboard()->setText(noteClip_);
    if (cut) {
        PlaylistUndo undo(this, TR("jegyzet kivágása"));
        setRowNote(id, QString());
        say(TR("A jegyzet kivágva; a Ctrl+V egy elemre illeszti."));
    } else {
        say(TR("A jegyzet a vágólapra másolva; a Ctrl+V egy elemre illeszti."));
    }
}

// A jegyzet a kijelölt elemre kerül (ha már van rajta, új sorban hozzáfűződik).
void MainWindow::pasteNote()
{
    if (noteClip_.isEmpty()) {
        say(TR("Nincs másolt jegyzet. Jelölj ki egy jegyzetsort, és másold vagy vágd ki."));
        return;
    }
    int id = selectedNoteRowId();
    if (id < 0) id = selectedRowId();
    const int i = indexOfRow(id);
    if (i < 0) {
        say(TR("A beillesztéshez jelölj ki egy elemet."));
        return;
    }
    if (!noteTargetOk(i)) {
        say(TR("Blokkon belüli elemre nem illeszthető jegyzet; előbb vedd ki a blokkból."));
        return;
    }
    PlaylistUndo undo(this, TR("jegyzet beillesztése"));
    const QString cur = rows_[i].note;
    setRowNote(id, cur.isEmpty() ? noteClip_ : cur + QLatin1Char('\n') + noteClip_);
    selectRowId(id);
}

// Áthúzás: a jegyzet a beszúrási hely alatti első önálló elem elé kerül.
void MainWindow::moveNoteTo(int rowId, int toView)
{
    const int from = indexOfRow(rowId);
    if (from < 0) return;
    int target = -1;
    for (int v = std::max(0, toView); v < view_.size(); ++v) {
        if (view_[v].kind != ViewRow::Item) continue;
        const int r = view_[v].row;
        if (r >= 0 && r < rows_.size() && noteTargetOk(r)) { target = r; break; }
    }
    if (target < 0) {
        say(TR("A jegyzet csak egy önálló elem elé tehető."));
        return;
    }
    if (target == from) return;
    PlaylistUndo undo(this, TR("jegyzet áthelyezése"));
    const QString text = rows_[from].note;
    const int targetId = rows_[target].id;
    const QString cur = rows_[target].note;
    rows_[from].note.clear();
    db_->setEntryNote(rowId, QString());
    rows_[target].note = cur.isEmpty() ? text : cur + QLatin1Char('\n') + text;
    db_->setEntryNote(targetId, rows_[target].note);
    refreshTable();
    for (int v = 0; v < view_.size(); ++v)
        if (view_[v].kind == ViewRow::Note && view_[v].first >= 0 && view_[v].first < rows_.size() && rows_[view_[v].first].id == targetId) {
            table_->setCurrentCell(v, 0);
            table_->selectRow(v);
            break;
        }
}

QString MainWindow::noteTestForTest()
{
    QStringList log;
    auto notes = [this] {
        QStringList n;
        for (const Row &r : rows_) n << (r.note.isEmpty() ? QStringLiteral("-") : r.note);
        return n.join('|');
    };
    auto noteView = [this] {
        for (int v = 0; v < view_.size(); ++v)
            if (view_[v].kind == ViewRow::Note) return v;
        return -1;
    };
    auto itemView = [this](int row) {
        for (int v = 0; v < view_.size(); ++v)
            if (view_[v].kind == ViewRow::Item && view_[v].row == row) return v;
        return -1;
    };
    if (rows_.size() < 4) return QStringLiteral("kevés sor");
    setRowNote(rows_[0].id, QStringLiteral("Első jegyzet"));
    log << "kezdet: " + notes();
    int v = noteView();
    table_->setCurrentCell(v, 0); table_->selectRow(v);
    log << QStringLiteral("kijelölt jegyzet id=%1 (elvárt %2)").arg(selectedNoteRowId()).arg(rows_[0].id);
    copyNote(false);
    log << "másolás után: " + notes() + " vágólap=" + noteClip_;
    copyNote(true);
    log << "kivágás után: " + notes();
    table_->setCurrentCell(itemView(2), 0);
    pasteNote();
    log << "beillesztés a 3. elemre: " + notes();
    pasteNote();
    log << "még egyszer (hozzáfűzés): " + notes();
    v = noteView();
    table_->setCurrentCell(v, 0); table_->selectRow(v);
    onViewRowMoved(v, itemView(3));
    log << "áthúzás a 4. elem elé: " + notes();
    v = noteView();
    table_->setCurrentCell(v, 0); table_->selectRow(v);
    removeSelected();
    log << "törlés után: " + notes();
    return log.join('\n');
}

void MainWindow::onViewRowMoved(int from, int to)
{
    PlaylistUndo undo(this, TR("áthúzás"));
    if (from < 0 || from >= view_.size()) return;
    const ViewRow vr = view_[from];
    if (vr.kind == ViewRow::Note) {
        if (vr.first >= 0 && vr.first < rows_.size()) moveNoteTo(rows_[vr.first].id, to);
        return;
    }
    const int index = insertIndexForView(to);
    // Több kijelölt sor húzása: mind együtt mozog.
    if (vr.kind == ViewRow::Item) {
        const QVector<int> ids = selectedRowIds();
        if (ids.size() > 1 && ids.contains(rows_[vr.row].id)) {
            moveRows(ids, index);
            return;
        }
    }
    const bool ontoHeader = to >= 0 && to < view_.size() && (view_[to].kind == ViewRow::Header || view_[to].kind == ViewRow::Hour
                                                                 || view_[to].kind == ViewRow::Note);
    if (vr.kind == ViewRow::Item) moveRow(vr.row, index, ontoHeader);
    else if (vr.kind == ViewRow::Header) moveBlock(vr.first, vr.count, index);
}

void MainWindow::ungroup(int first, int count)
{
    if (first >= 0 && first < rows_.size() && rows_[first].programId) {
        say(TR("A védett műsor blokkja nem bontható fel. A blokk menüjében a „Védett műsor…” ponttal módosítható."), 10000);
        return;
    }
    QVector<int> ids;
    for (int i = first; i < first + count && i < rows_.size(); ++i) ids << rows_[i].id;
    LockGate gate(this, ids, -1, 0, TR("blokk felbontása"));
    if (!gate) return;
    for (int i = first; i < first + count && i < rows_.size(); ++i) {
        rows_[i].groupId = 0;
        rows_[i].groupName.clear();
        db_->setEntryGroup(rows_[i].id, 0, {});
    }
    refreshTable();
}

// Feliratos szakasz a playlist menüjében: a sorra (csak itt) vagy a hangtárelemre (mindenhol) hat-e a művelet.
static void addMenuHeader(QMenu &menu, const QString &text, const QColor &color)
{
    auto *label = new QLabel(text);
    label->setObjectName(QStringLiteral("menuHeader"));
    theme::rawCss(label);
    label->setStyleSheet(QStringLiteral("QLabel { color: %1; font-size: 11px; font-weight: 700; padding: 6px 14px 2px 14px; }").arg(color.name()));
    auto *a = new QWidgetAction(&menu);
    a->setDefaultWidget(label);
    a->setText(text);
    a->setEnabled(false);
    menu.addAction(a);
}

void MainWindow::playlistContextMenu(const QPoint &pos)
{
    const int v = table_->rowAt(pos.y());
    if (v < 0 || v >= view_.size()) return;
    const ViewRow vr = view_[v];
    // Több kijelölt sor, és a kattintás közéjük esett: a közös műveletek.
    if (vr.kind == ViewRow::Item) {
        const QVector<int> ids = selectedRowIds();
        if (ids.size() > 1 && ids.contains(rows_[vr.row].id)) {
            QMenu menu(this);
            addMenuHeader(menu, TR("A KIJELÖLT SOROK · csak itt"), theme::c("#ffc56b"));
            menu.addAction(TR("Következőnek (sorrendben)"), this, [this, ids] { markNextRows(ids); });
            menu.addAction(TR("Áthelyezés a lista végére"), this, [this, ids] { moveRows(ids, rows_.size()); });
            addClipMenu(menu, rows_[vr.row].id);
            menu.addSeparator();
            {
                int parked = 0, live = 0;
                for (int id : ids)
                    if (const Row *r = rowById(id); r && (r->state == Row::Pending || r->state == Row::Cued)) (r->parked ? parked : live)++;
                if (live) menu.addAction(TR("Kihagyás, a helyén marad (%1 sor)").arg(live), this, [this] { parkSelected(true); });
                if (parked) menu.addAction(TR("Visszaállítás (%1 kihagyott sor)").arg(parked), this, [this] { parkSelected(false); });
            }
            {
                bool locked = false;
                for (int id : ids)
                    if (const Row *r = rowById(id)) locked = locked || r->lock;
                menu.addAction(TR("Zárolás…"), this, [this, ids] { openLockDialog(ids, 0, {}); });
                if (locked) menu.addAction(TR("Zárolás feloldása"), this, [this, ids] { lockRows(ids, 0, {}); });
            }
            QAction *del = menu.addAction(TR("Törlés a playlistből (%1 sor)").arg(ids.size()), this, &MainWindow::removeSelected);
            del->setProperty("danger", true);
            menu.addSeparator();
            addMenuHeader(menu, TR("HANGTÁRELEMEK"), theme::c("#8fc0ff"));
            Access::free(menu.addAction(TR("Előhallgatás (az elsőt)"), this, [this, ids] {
                selectRowId(ids.first());
                lastSelectionInLibrary_ = false;
                if (pflActive_) stopPfl();
                togglePfl();
            }));
            Access::free(menu.addAction(TR("Kijelölés a hangtárban"), this, [this, ids] {
                QVector<int> items;
                for (int id : ids)
                    if (const Row *r = rowById(id)) items << r->item.id;
                library_->selectItems(items);
            }));
            menu.exec(table_->viewport()->mapToGlobal(pos));
            return;
        }
    }
    table_->setCurrentCell(v, 0);
    if (vr.kind == ViewRow::Note) {
        table_->selectRow(v);
        QMenu menu(this);
        menu.addAction(TR("Jegyzet kivágása"), QKeySequence::Cut, this, [this] { copyNote(true); });
        Access::free(menu.addAction(TR("Jegyzet másolása"), QKeySequence::Copy, this, [this] { copyNote(false); }));
        menu.addAction(TR("Jegyzet beillesztése ide (hozzáfűzés)"), QKeySequence::Paste, this, &MainWindow::pasteNote)->setEnabled(!noteClip_.isEmpty());
        menu.addSeparator();
        QAction *del = menu.addAction(TR("Jegyzet törlése"), this, &MainWindow::removeSelected);
        del->setProperty("danger", true);
        menu.exec(table_->viewport()->mapToGlobal(pos));
        return;
    }
    if (vr.kind == ViewRow::Hour && !rowClip_.isEmpty() && vr.first >= 0 && vr.first < rows_.size()) {
        QMenu menu(this);
        menu.addAction(TR("Beillesztés az óra elejére (%1 sor)").arg(rowClip_.size()), this, [this, id = rows_[vr.first].id] { pasteRows(id, false); });
        menu.exec(table_->viewport()->mapToGlobal(pos));
        return;
    }
    if (vr.kind == ViewRow::Hour || vr.kind == ViewRow::Wave) return;
    QMenu menu(this);
    if (vr.kind == ViewRow::Header) {
        const int g = rows_[vr.first].groupId;
        Access::free(menu.addAction(expanded_.contains(g) ? TR("Blokk becsukása") : TR("Blokk kinyitása"), this, [this, g] { toggleGroup(g); }));
        if (const Program *p = programById(rows_[vr.first].programId)) {
            const int id = p->id;
            menu.addAction(TR("Védett műsor…"), this, [this, id] { openProgramDialog(id); });
            menu.addAction(TR("Félretett eredeti műsor…"), this, [this, id] { showProgramAside(id); });
            if (p->status == QLatin1String("running")) menu.addAction(TR("Befejezés most…"), this, [this, id] { askEndProgram(id); });
            else menu.addAction(TR("Műsor kivétele, az eredeti visszaállítása"), this, [this, id] { restoreProgram(id); });
        } else {
            menu.addAction(TR("Blokk felbontása (az elemek maradnak)"), this, [this, vr] { ungroup(vr.first, vr.count); });
            {
                QVector<int> ids;
                for (int i = vr.first; i < vr.first + vr.count && i < rows_.size(); ++i) ids << rows_[i].id;
                const bool locked = std::any_of(ids.cbegin(), ids.cend(), [this](int id) { return rowById(id)->lock != 0; });
                if (locked) menu.addAction(TR("Zárolás feloldása"), this, [this, ids] { lockRows(ids, 0, {}); });
                else menu.addAction(TR("Zárolás…"), this, [this, ids] { openLockDialog(ids, 0, {}); });
            }
            menu.addSeparator();
            addClipMenu(menu, rows_[vr.first].id, rows_[vr.first + vr.count - 1].id);
            menu.addSeparator();
            menu.addAction(TR("Blokk törlése a playlistből"), this, &MainWindow::removeSelected);
        }
    } else {
        addMenuHeader(menu, TR("EZ A SOR · csak itt"), theme::c("#ffc56b"));
        for (int i = 0; i < activePlayers_; ++i)
            menu.addAction(TR("Betöltés a(z) %1 lejátszóba").arg(playerLetter(i)), this, [this, i] { loadRowInto(selectedRowId(), i); });
        addVersionMenu(menu, rows_[vr.row]);
        if (nextPlayableAfter(vr.row) >= 0)
            menu.addAction(rows_[vr.row].id == expandedRowId_ ? TR("Átmenet bezárása") : TR("Átmenet a következővel (lenyitás)"), this,
                           [this, id = rows_[vr.row].id] { toggleMini(id); });
        if (canStopAfter(vr.row)) {
            QAction *a = menu.addAction(TR("Megállás ez után"), this, [this, id = rows_[vr.row].id] { toggleStopAfter(id); });
            a->setCheckable(true);
            a->setChecked(stopAfter_.contains(rows_[vr.row].id));
        }
        {
            // Ráfektetés: az elem az előtte és utána álló elem átmenete fölött szól, a saját csatornáján.
            const Row &row = rows_[vr.row];
            const int id = row.id;
            if (row.overlay && (row.state == Row::Pending || row.state == Row::Cued)) {
                menu.addAction(TR("Ráfektetés megszüntetése (önálló elem)"), this, [this, id] {
                    if (setRowOverlay(id, false)) say(TR("A ráfektetés megszűnt; az elem újra önállóan szól."));
                });
            } else if (row.state == Row::Pending || row.state == Row::Cued) {
                int ai = -1, ci = -1;
                for (int j = vr.row - 1; j >= 0; --j)
                    if (!rows_[j].overlay) { ai = j; break; }
                for (int j = vr.row + 1; j < rows_.size(); ++j) {
                    if (rows_[j].overlay) continue;
                    if (rows_[j].state == Row::Pending || rows_[j].state == Row::Cued || rows_[j].state == Row::Playing) ci = j;
                    break;
                }
                if (ai >= 0 && ci >= 0) {
                    QAction *act = menu.addAction(TR("Ráfektetés az átmenetre (%1 → %2)").arg(rows_[ai].item.title, rows_[ci].item.title), this, [this, id] {
                        if (setRowOverlay(id, true, 0, 0))
                            say(TR("Ráfektetve: a mix pontnál indul. Az időpontját a Mix editorban vagy a lenyitott átmenetnél állíthatod."));
                    });
                    act->setEnabled(rows_[ci].state != Row::Playing);
                }
            }
        }
        if (rows_[vr.row].groupId)
            menu.addAction(TR("Kivétel a blokkból"), this, [this, vr] {
                // A sor a blokkja mögé kerül, hogy a blokk ne szakadjon ketté.
                const int id = rows_[vr.row].id;
                const Row row = rows_[vr.row];
                const bool movable = row.state == Row::Pending || row.state == Row::Cued;
                if (movable && vr.row != vr.first + vr.count - 1) {
                    rows_.remove(vr.row);
                    rows_.insert(vr.first + vr.count - 1, row);
                    persistOrder();
                    reconcile();
                }
                ungroup(indexOfRow(id), 1);
                selectRowId(id);
            });
        menu.addSeparator();
        if (const Row &row = rows_[vr.row]; row.state == Row::Pending || row.state == Row::Cued) {
            if (row.parked && row.trans.adjust == ClockTrans::Out) menu.addAction(TR("Visszaállítás (az igazítás többé nem veszi ki)"), this, [this] { parkSelected(false); });
            else if (row.parked) menu.addAction(TR("Visszaállítás (újra szól)"), this, [this] { parkSelected(false); });
            else menu.addAction(TR("Kihagyás, a helyén marad"), this, [this] { parkSelected(true); });
            if (row.item.kind == QLatin1String("music") && (stretchCfg().on || row.trans.noStretch)) {
                QAction *a = menu.addAction(TR("Nyújtás nélkül"), this, [this, id = row.id, off = !row.trans.noStretch] { setRowNoStretch(id, off); });
                a->setCheckable(true);
                a->setChecked(row.trans.noStretch);
            }
            if (!row.parked && row.state == Row::Pending)
                menu.addAction(TR("Csere másik elemre…"), this, [this, id = row.id, title = row.item.title] {
                    auto *pick = new ItemPickerDialog(db_, this, QStringLiteral("picker_category_swap"));
                    pick->setAttribute(Qt::WA_DeleteOnClose);
                    pick->setWindowTitle(TR("Csere: %1").arg(title));
                    connect(pick, &ItemPickerDialog::picked, this, [this, id](int itemId) {
                        if (!swapRow(id, itemId)) say(TR("Ez a sor már nem cserélhető (szól, betöltve vagy lement)."), 6000);
                    });
                    pick->show();
                });
        }
        if (const Row &row = rows_[vr.row]; (row.state == Row::Pending || row.state == Row::Cued) && !row.programId) {
            menu.addAction(TR("Zárolás…"), this, [this, id = row.id] { openLockDialog({id}, 0, {}); });
            if (row.lock) menu.addAction(TR("Az elem feloldása"), this, [this, id = row.id] { lockRows({id}, 0, {}); });
            if (hourLocks_.contains(row.playlistId)) menu.addAction(TR("Az óra feloldása…"), this, [this, pl = row.playlistId] { askUnlock({pl}); });
        }
        menu.addSeparator();
        addClipMenu(menu, rows_[vr.row].id);
        menu.addSeparator();
        if (!noteClip_.isEmpty() && noteTargetOk(vr.row))
            menu.addAction(TR("Jegyzet beillesztése az elem elé"), QKeySequence::Paste, this, &MainWindow::pasteNote);
        menu.addAction(TR("Törlés a playlistből"), this, &MainWindow::removeSelected);
        menu.addSeparator();
        addMenuHeader(menu, TR("HANGTÁRELEM · minden előfordulására hat"), theme::c("#8fc0ff"));
        const int itemId = rows_[vr.row].item.id;
        const QString f2 = Shortcuts::display(Shortcuts::instance().key(QStringLiteral("item_edit_2")));
        menu.addAction(TR("Hangtárelem szerkesztése… (intro, outro, adatok)") + (f2.isEmpty() ? QString() : QLatin1Char('\t') + f2), this,
                       [this, itemId] { openItemEditor(itemId); });
        Access::free(menu.addAction(TR("Kijelölés a hangtárban"), this, [this, itemId] { library_->selectItems({itemId}); }));
        Access::free(menu.addAction(TR("Előhallgatás"), this, [this, id = rows_[vr.row].id] {
            selectRowId(id);
            lastSelectionInLibrary_ = false;
            if (pflActive_) stopPfl();
            togglePfl();
        }));
    }
    menu.exec(table_->viewport()->mapToGlobal(pos));
}

void MainWindow::moveBlock(int first, int count, int to)
{
    if (first >= 0 && first < rows_.size() && rows_[first].programId) {
        say(TR("A védett műsor nem húzható át: a kezdését a „Védett műsor…” ablakban módosíthatod."), 10000);
        return;
    }
    for (int i = first; i < first + count; ++i) {
        if (rows_[i].state != Row::Pending && rows_[i].state != Row::Cued) {
            say(TR("Az a blokk, amelyből már szólt vagy szól elem, egészben nem helyezhető át; nyisd ki, és a sorait húzd."));
            return;
        }
    }
    to = std::clamp(to, firstMovable(), int(rows_.size()));
    if (to >= first && to <= first + count) return;
    QVector<int> blockIds;
    for (int i = first; i < first + count; ++i) blockIds << rows_[i].id;
    LockGate gate(this, blockIds, to, 0, TR("„%1” áthelyezése").arg(rows_[first].groupName), true);
    if (!gate) return;
    const QVector<Row> block = rows_.mid(first, count);
    rows_.remove(first, count);
    if (to > first) to -= count;
    for (int k = 0; k < count; ++k) {
        Row row = block[k];
        if (!rows_.isEmpty()) {
            const Row &neighbour = to + k > 0 ? rows_[to + k - 1] : rows_[0];
            row.playlistId = neighbour.playlistId;
            row.playlistKey = neighbour.playlistKey;
        }
        rows_.insert(to + k, row);
    }
    persistOrder();
    reconcile();
    refreshTable();
    selectRowId(block.first().id);
}

// Az első hely, ahová még beszúrható vagy áthúzható elem: a már lejátszott és a szóló sorok után.
QString MainWindow::playlistDoubleClickAction()
{
    return QSettings().value(QStringLiteral("playlist/doubleClick"), QStringLiteral("load")).toString();
}

// A sor a következő lesz: közvetlenül az adásban lévő (vagy már lement) elemek mögé kerül.
void MainWindow::markNext(int rowId)
{
    PlaylistUndo undo(this, TR("következőnek jelölés"));
    const int r = indexOfRow(rowId);
    if (r < 0) return;
    if (rows_[r].state != Row::Pending && rows_[r].state != Row::Cued) {
        say(TR("Csak a még várakozó sorok jelölhetők következőnek."));
        return;
    }
    takenByHand({rowId});
    const int to = firstMovable();
    if (r == to) {
        say(TR("Ez már a következő elem."));
        return;
    }
    moveRow(r, to, true);
    selectRowId(rowId);
    say(TR("Következőként: %1").arg(rows_[indexOfRow(rowId)].item.title));
}

int MainWindow::firstMovable() const
{
    for (int i = rows_.size() - 1; i >= 0; --i)
        if (rows_[i].state != Row::Pending && rows_[i].state != Row::Cued) return i + 1;
    return 0;
}

void MainWindow::persistOrder()
{
    // A sorok az órák szerint is sorban maradnak: egy sor nem tartozhat korábbi órához, mint az előtte álló.
    QVector<QPair<int, int>> order;
    int key = 0, playlist = 0;
    for (Row &row : rows_) {
        if (row.playlistKey < key) {
            row.playlistKey = key;
            row.playlistId = playlist;
        } else {
            key = row.playlistKey;
            playlist = row.playlistId;
        }
        order.push_back({row.id, row.playlistId});
    }
    db_->saveOrder(order);
}

bool MainWindow::loadIntoPlayer(Row &row, int player)
{
    if (!decideVersion(row)) return false;
    QString err;
    // Az egyszerű mód küszöbei az elem kategóriájának mix sablonjából (ha van; különben az alapbeállítás).
    {
        const MixSettingsCache::Entry &e = mixCache_.get(db_, row.item.categoryId);
        players_[player]->autoMixDb = e.mixDb;
        players_[player]->autoCueDb = e.cueDb;
    }
    if (!players_[player]->loadFile(row.item.path, &err)) {
        row.state = Row::Failed;
        row.player = -1;
        db_->setEntryStatus(row.id, "skipped");
        // A fájl megvan, de nem nyitható meg: sérült, kikapcsol. (Ha hiányzik, például nem érhető el a hálózati
        // meghajtó, nem kapcsol ki: az lehet átmeneti.)
        if (!row.item.path.contains(QLatin1String("://")) && QFileInfo::exists(row.item.path)) {
            disableBrokenItem(row.item.id, row.item.title, TR("nem tölthető be: %1").arg(err));
        } else {
            sayError(QStringLiteral("Lejátszás"), TR("Nem tölthető be: %1 – %2").arg(row.item.title, err), 9000);
        }
        return false;
    }
    players_[player]->rowId = row.id;
    players_[player]->setMeta(playerTitle(row.item), row.item.artist);
    if (artistInfo_) artistInfo_->requestForPlayer(row.item.id);   // előadói adatok (TheAudioDB), ha még nincsenek
    if (players_[player]->isStream()) players_[player]->setStreamLength(row.item.durationMs);
    engine_.source(playerChannel(player)).setEnvelope(env::toSource(env::fromString(row.item.volumeEnv), eter::kRate));
    players_[player]->setEnd(row.item.cueOutMs * eter::kRate / 1000);
    players_[player]->cueTo(startFrameFor(row, player));
    players_[player]->setIntro(row.item.introMs * eter::kRate / 1000);
    row.state = Row::Cued;
    row.player = player;
    return true;
}

// Sérült hangfájl: az elem kikapcsol (Hangtár → Kikapcsolt elemek), hogy az ütemező ne válassza újra; a hibanaplóba
// és az állapotsorba is bekerül. A playlistben lévő többi sora betöltéskor ugyanígy kimarad.
void MainWindow::disableBrokenItem(int itemId, const QString &title, const QString &reason)
{
    if (itemId <= 0) return;
    elog::warning(QStringLiteral("Hangtár"), QStringLiteral("„%1” kikapcsolva: %2").arg(title, reason));
    sayError(QStringLiteral("Lejátszás"), TR("„%1” kimaradt és kikapcsolva (%2). Hangtár → Kikapcsolt elemek").arg(title, reason), 12000);
    db_->setItemsEnabled({itemId}, false, reason);
}

// A készenlétben álló lejátszókban mindig a sorban következő elemek várnak.
void MainWindow::reconcile()
{
    sweepParked();
    expectVersions();
    QVector<int> idle;
    for (int i = 0; i < activePlayers_; ++i)
        if (!players_[i]->isPlaying() && onProgramBus(i)) idle << i;           // a PGM buszról levett lejátszó a kezelőé
    // Két lejátszónál a C-ben várakozó elem visszakerül a playlistbe (a szóló C végigszól).
    for (int p = activePlayers_; p < kPlayers; ++p) {
        if (players_[p]->isPlaying() || !players_[p]->isLoaded()) continue;
        Row *row = rowById(players_[p]->rowId);
        if (row && row->state == Row::Playing && row->player == p) continue;   // épp véget ért: a tick() zárja
        if (row && row->state == Row::Cued) {
            row->state = Row::Pending;
            row->player = -1;
        }
        players_[p]->eject();
    }

    auto desired = [&] {
        QVector<int> ids;
        for (int i = 0; i < rows_.size(); ++i) {
            if (ids.size() >= idle.size()) break;
            const Row &r = rows_[i];
            // A ráfektetett elem nem kerül lejátszóba: a saját csatornáján szól az átmenet fölött.
            if (r.live() && !overlayActive(i) && (r.player < 0 || onProgramBus(r.player))) ids << r.id;
        }
        return ids;
    };

    QVector<int> want = desired();
    for (int p : idle) {
        if (!players_[p]->isLoaded()) continue;
        Row *row = rowById(players_[p]->rowId);
        if (row && want.contains(row->id)) continue;
        // A lejátszás épp véget ért (a hangszál már leállt), de a 30 ms-os ütem még nem dolgozta fel: ha most
        // kiürítenénk, a „véget ért” jelzés elveszne, a sor „szól” állapotban ragadna, a napló nyitva maradna, és a
        // lejátszó két sorhoz tartozna (megállás, kettős lejátszás). A tick() lezárja és üríti.
        if (row && row->state == Row::Playing && row->player == p) continue;
        if (row && row->state == Row::Cued) {
            row->state = Row::Pending;
            row->player = -1;
        }
        players_[p]->eject();
    }
    for (int guard = 0; guard < 1000; ++guard) {
        want = desired();
        Row *candidate = nullptr;
        for (int id : want) {
            Row *r = rowById(id);
            if (r && r->state == Row::Pending) { candidate = r; break; }
        }
        // A lejátszók körben követik egymást (A → B → C → A): a jelölt az előtte álló elem lejátszója utáni
        // első szabad lejátszóba kerül.
        int prevPlayer = -1;
        if (candidate) {
            for (int j = indexOfRow(candidate->id) - 1; j >= 0 && prevPlayer < 0; --j) {
                const Row &r = rows_[j];
                if ((r.state == Row::Playing || r.state == Row::Cued) && r.player >= 0) prevPlayer = r.player;
            }
        }
        int empty = -1;
        const int n = activePlayers_;
        if (prevPlayer >= n) prevPlayer = -1;
        // Beállított hozzárendelés (Beállítások → Playlist): az elem fajtájához rendelt lejátszó, ha az éppen szabad.
        if (candidate && !playerMap_.isEmpty()) {
            const int pref = playerMap_.value(candidate->item.kind.isEmpty() ? QStringLiteral("music") : candidate->item.kind, -1);
            if (pref >= 0 && pref < n && idle.contains(pref) && !players_[pref]->isLoaded()) empty = pref;
        }
        for (int k = 1; k <= n && empty < 0; ++k) {
            const int p = ((prevPlayer < 0 ? -1 : prevPlayer) + k + n) % n;
            if (idle.contains(p) && !players_[p]->isLoaded()) empty = p;
        }
        if (!candidate || empty < 0) break;
        if (holdForOutage(*candidate)) break;   // kiesett a meghajtó: a sorok várakoznak
        loadIntoPlayer(*candidate, empty);      // hiba esetén a sor „hibás" lesz, és a következő jön
    }
}

void MainWindow::appendItems(const QVector<int> &itemIds, int at, int groupId, const QString &groupName, const QString &source)
{
    if (itemIds.isEmpty()) return;
    const bool byHand = source == QLatin1String("manual");
    PlaylistUndo undo(this, itemIds.size() == 1 ? TR("hozzáadás") : TR("%1 elem hozzáadása").arg(itemIds.size()),
                      source == QLatin1String("manual"));
    int index;
    if (at >= 0) {
        index = std::clamp(at, firstMovable(), int(rows_.size()));
    } else {
        // A végére – de ha az ütemező sorai is ott vannak, akkor azok elé: a legutóbbi kézzel betett
        // elem után, ennek híján a készenlétben álló elemek után.
        index = firstMovable();
        while (index < rows_.size() && rows_[index].state == Row::Cued) ++index;
        for (int i = rows_.size() - 1; i >= index; --i)
            if (!rows_[i].scheduled) { index = i + 1; break; }
    }
    LockGate gate(this, {}, byHand ? index : -1, byHand ? forcePlaylistId_ : 0,
                  itemIds.size() == 1 ? TR("„%1” hozzáadása").arg(db_->item(itemIds.first()).title) : TR("%1 elem hozzáadása").arg(itemIds.size()));
    if (!gate) return;
    const QDateTime now = eter::now();
    int nowKey = 0;
    const int nowPlaylist = db_->playlistFor(now, &nowKey);
    // Blokk belsejébe ejtett elem a blokk tagja lesz, hogy a blokk ne szakadjon ketté.
    QString group = groupName;
    if (!groupId && index > 0 && index < rows_.size() && rows_[index - 1].groupId
        && rows_[index - 1].groupId == rows_[index].groupId) {
        groupId = rows_[index].groupId;
        group = rows_[index].groupName;
    }
    int added = 0;
    db_->beginBatch();
    for (int itemId : itemIds) {
        int playlist = nowPlaylist;
        if (forcePlaylistId_) playlist = forcePlaylistId_;
        else if (index < rows_.size()) playlist = index > 0 ? rows_[index - 1].playlistId : rows_[index].playlistId;
        else if (index > 0 && rows_[index - 1].playlistKey > nowKey) playlist = rows_[index - 1].playlistId;
        const Entry e = db_->addEntry(playlist, itemId, source, -1, groupId, group);
        if (!e.id) continue;
        rows_.insert(index++, makeRow(e));
        ++added;
    }
    if (added) persistOrder();
    db_->endBatch();
    if (!added) return;
    reconcile();
    refreshTable();
}

void MainWindow::moveRow(int from, int to, bool outsideBlock)
{
    if (from < 0 || from >= rows_.size()) return;
    if (const QVector<int> ids = withRequestJingles({rows_[from].id}); ids.size() > 1) {      // kérés a jingle-jével
        if (to != from && to != from + 1) moveRows(ids, to);
        return;
    }
    LockGate gate(this, {rows_[from].id}, to, 0, TR("„%1” áthelyezése").arg(rows_[from].item.title), true);
    if (!gate) return;
    PlaylistUndo undo(this, TR("áthelyezés"));
    if (rows_[from].state != Row::Pending && rows_[from].state != Row::Cued) {
        say(TR("Csak a még várakozó sorok rendezhetők át."));
        return;
    }
    to = std::clamp(to, firstMovable(), int(rows_.size()));
    if (to == from || to == from + 1) return;
    takenByHand({rows_[from].id});
    Row row = rows_[from];
    if (row.trans.filler) {                            // kézzel áthelyezve már nem töltelék: rendes elem
        row.trans.filler = false;
        db_->setEntryTrans(row.id, row.trans);
    }
    rows_.remove(from);
    if (to > from) --to;
    if (!rows_.isEmpty()) {
        const Row &neighbour = to > 0 ? rows_[to - 1] : rows_[0];
        row.playlistId = neighbour.playlistId;
        row.playlistKey = neighbour.playlistKey;
    }
    // Blokk: két azonos blokkbeli sor közé ejtve a sor a blokk tagja lesz; a blokkjából kihúzva kikerül belőle.
    const int prev = to > 0 ? rows_[to - 1].groupId : 0;
    const int next = to < rows_.size() && !outsideBlock ? rows_[to].groupId : 0;
    const int before = row.groupId;
    if (prev && prev == next) {
        row.groupId = prev;
        row.groupName = rows_[to].groupName;
    } else if (!row.groupId || (prev != row.groupId && next != row.groupId)) {
        row.groupId = 0;
        row.groupName.clear();
    }
    if (row.groupId != before) db_->setEntryGroup(row.id, row.groupId, row.groupName);
    rows_.insert(to, row);
    persistOrder();
    reconcile();
    refreshTable();
    selectRowId(row.id);
}

// Kézi betöltés: a sor a várakozók élére kerül, és a kért lejátszóba töltődik.
void MainWindow::openFirstStartWizard()
{
    FirstStartWizard wizard(this, db_, this);
    wizard.exec();
}

void MainWindow::maybeRunFirstStartWizard()
{
    // Fejlesztői forgatókönyveknél és felület nélkül soha (a modális ablak megakasztaná őket).
    if (QGuiApplication::platformName() == QLatin1String("offscreen") || qEnvironmentVariableIsSet("ETER_NO_WIZARD")) return;
    if (!FirstStartWizard::shouldRunAtStart(db_)) return;
    openFirstStartWizard();
}

void MainWindow::afterFirstStartWizard(const QStringList &folders, bool openStream)
{
    if (!folders.isEmpty() && library_) library_->importPaths(folders);
    if (openStream) QTimer::singleShot(0, this, [this] { showStreamPage(); });
}

// A főablak (bármelyik oldallal) címsor és tálca nélkül, a teljes képernyőn; a következő indításkor is így nyílik.
void MainWindow::setFullScreen(bool on)
{
    if (on == isFullScreen()) return;
    QSettings().setValue(QStringLiteral("ui/fullscreen"), on);
    if (on) {
        beforeFull_ = windowState();
        setWindowState(windowState() | Qt::WindowFullScreen);
        say(TR("Teljes képernyő. Kilépés: %1, vagy az Elrendezés menüben.").arg(fullScreenAction_->shortcut().toString(QKeySequence::NativeText)), 6000);
    } else {
        setWindowState((windowState() & ~Qt::WindowFullScreen) | (beforeFull_ & Qt::WindowMaximized));
    }
    fullScreenAction_->setChecked(on);
}

bool MainWindow::presenterMode() const { return presenter_ && presenter_->isVisible(); }

void MainWindow::reloadPresenterSettings()
{
    if (presenter_) presenter_->reloadSettings();
}

bool MainWindow::askPresenterPin()
{
    if (!PresenterView::locked()) return true;
    bool ok = false;
    const QString pin = QInputDialog::getText(this, TR("Teljes nézet"), TR("A teljes nézethez add meg a PIN-kódot:"),
                                              QLineEdit::Password, QString(), &ok);
    if (!ok) return false;
    if (PresenterView::checkPin(pin)) return true;
    elog::warning(QStringLiteral("Műsorvezetői nézet"), TR("Hibás PIN-kód a teljes nézethez"));
    QMessageBox::warning(this, TR("Teljes nézet"), TR("Hibás PIN-kód."));
    return false;
}

void MainWindow::setPresenterMode(bool on)
{
    if (on == presenterMode()) return;
    if (on) {
        if (!presenter_) {
            presenter_ = new PresenterView(this, db_, this);
            Access::tag(presenter_, Access::Play);
            connect(presenter_, &PresenterView::leaveRequested, this, [this] { setPresenterMode(false); });
            addPresenterMicBar();
        }
        presenter_->setGeometry(rect());
        presenter_->reloadSettings();
        presenter_->show();
        presenter_->raise();
        menuBar()->setEnabled(false);
        // A lebegő (kiemelt) panelek külön ablakok: a nézet idejére eltűnnek.
        presenterHiddenDocks_.clear();
        for (QDockWidget *d : findChildren<QDockWidget *>())
            if (d->isFloating() && d->isVisible()) {
                presenterHiddenDocks_ << d;
                d->hide();
            }
    } else {
        if (!askPresenterPin()) return;
        presenter_->hide();
        menuBar()->setEnabled(true);
        for (const QPointer<QDockWidget> &d : std::as_const(presenterHiddenDocks_))
            if (d) d->show();
        presenterHiddenDocks_.clear();
    }
    elog::info(QStringLiteral("Műsorvezetői nézet"), on ? TR("Műsorvezetői nézet bekapcsolva") : TR("Vissza a teljes nézetbe"));
}

PresenterState MainWindow::presenterState()
{
    PresenterState st;
    st.modeKind = modeKind();
    st.modeArmed = armedMode_;
    st.micOn = micOn_;
    st.micOnMs = micOn_ && micSince_ > 0 ? QDateTime::currentMSecsSinceEpoch() - micSince_ : 0;
    st.duckDb = micCfg_.duckDb;
    const int onAir = onAirPlayer(), standby = standbyPlayer();
    int fromIndex = 0;
    if (onAir >= 0) {
        PlayerWidget *p = players_[onAir];
        const Row *r = rowById(p->rowId);
        st.now.valid = true;
        st.now.player = onAir;
        st.now.title = r ? r->item.title : QFileInfo(p->path()).completeBaseName();
        st.now.artist = r ? r->item.artist : QString();
        st.now.posMs = qint64(double(p->position()) / p->tempo()) * 1000 / eter::kRate;      // nyújtásnál a tényleges idő
        st.now.durMs = qint64(double(p->playEnd()) / p->tempo()) * 1000 / eter::kRate;
        if (r && r->item.introMs > 0) st.now.introLeftMs = std::max<qint64>(0, r->item.introMs - st.now.posMs);
        if (standby >= 0) {
            const qint64 mix = planFor(onAir, standby).mixOutFrames;
            if (mix >= 0) {
                st.now.endLeftMs = onAirLeftMs();
                st.now.mixLeftMs = std::max<qint64>(0, (mix - p->position()) * 1000 / eter::kRate);
                st.now.nextPlayer = standby;
            }
        }
        if (r) fromIndex = indexOfRow(r->id) + 1;
    }
    if (standby >= 0) {
        PlayerWidget *p = players_[standby];
        const Row *r = rowById(p->rowId);
        st.next.valid = true;
        st.next.player = standby;
        st.next.title = r ? r->item.title : QFileInfo(p->path()).completeBaseName();
        st.next.artist = r ? r->item.artist : QString();
        st.next.durMs = std::max<qint64>(0, p->playEnd() - p->cueFrame()) * 1000 / eter::kRate;
        st.next.introMs = r ? r->item.introLenMs() : 0;      // a hossza a kezdőponttól
        if (r) fromIndex = std::max(fromIndex, int(indexOfRow(r->id)) + 1);
    }
    // Utána jövő elemek (a jegyzetek is), és a következő fix pont
    for (int i = std::max(0, fromIndex); i < rows_.size(); ++i) {
        const Row &r = rows_[i];
        if (!r.live()) continue;
        if (!r.note.isEmpty() && st.upcoming.size() < 4) {
            PresenterState::Upcoming u;
            u.title = TR("Jegyzet: %1").arg(r.note.simplified());
            u.note = true;
            st.upcoming << u;
        }
        if (st.upcoming.size() < 4) {
            PresenterState::Upcoming u;
            const QDateTime at = plannedStart_.value(r.id);
            u.time = r.fixedAt.isValid() ? r.fixedAt.toString(QStringLiteral("HH:mm")) : at.isValid() ? at.toString(QStringLiteral("HH:mm")) : QString();
            u.title = r.item.artist.isEmpty() ? r.item.title : r.item.artist + QStringLiteral(" – ") + r.item.title;
            const qint64 s = r.item.durationMs / 1000;
            u.length = QStringLiteral("%1:%2").arg(s / 60).arg(s % 60, 2, 10, QLatin1Char('0'));
            st.upcoming << u;
        }
        if (!st.nextFixedAt.isValid() && r.fixedAt.isValid() && r.fixedAt > eter::now()) {
            st.nextFixedAt = r.fixedAt;
            st.nextFixedTitle = r.item.title;
        }
        if (st.upcoming.size() >= 4 && st.nextFixedAt.isValid()) break;
    }
    return st;
}

void MainWindow::setPlayerCount(int n)
{
    n = std::clamp(n, 2, int(kPlayers));
    QSettings().setValue(QStringLiteral("players/count"), n);
    if (n == activePlayers_) return;
    activePlayers_ = n;
    for (int i = 0; i < kPlayers; ++i)
        if (toPlayer_[i]) toPlayer_[i]->setVisible(playerUsable(i));
    if (mixer_) mixer_->setStripHidden(ChannelMixer::C, n < kPlayers);
    elog::info(QStringLiteral("Lejátszás"), n < kPlayers ? TR("Két lejátszó (A, B) használatban") : TR("Három lejátszó (A, B, C) használatban"));
    reconcile();
    refreshTable();
    updatePlayerView();
}

void MainWindow::loadRowInto(int rowId, int player)
{
    Row *found = rowById(rowId);
    if (!found) return;
    if (!playerUsable(player)) {
        say(TR("A(z) %1 lejátszó nincs használatban (Beállítások → Általános és hang → Lejátszók).").arg(playerLetter(player)));
        return;
    }
    if (players_[player]->isPlaying()) {
        say(TR("A(z) %1 lejátszó szól, most nem tölthető bele új elem.").arg(playerLetter(player)));
        return;
    }
    if (found->state == Row::Playing) return;
    if (!onProgramBus(player)) {                              // próba: a playlist sora a helyén marad
        loadTrial(found->item, player);
        return;
    }
    if (found->overlay) {
        // Kézi betöltés: az elem a lejátszón szól, a ráfektetés megszűnik.
        found->overlay = false;
        found->overlayOffsetMs = 0;
        found->overlayDuckDb = 0;
        db_->setEntryOverlay(rowId, false);
        ++mixVersion_;
        say(TR("A ráfektetés megszűnt: „%1” a lejátszóba került.").arg(found->item.title));
    }
    if (found->state == Row::Cued && found->player == player) return;
    if (found->state == Row::Cued && found->player >= 0) players_[found->player]->eject();

    // Ami eddig ebben a lejátszóban várt, visszakerül a várakozók közé.
    for (Row &other : rows_) {
        if (other.player == player && other.state == Row::Cued) {
            other.state = Row::Pending;
            other.player = -1;
        }
    }
    players_[player]->eject();

    Row row = *found;
    row.state = Row::Pending;
    row.player = -1;
    row.startedAt = {};
    rows_.remove(indexOfRow(rowId));
    const int to = firstMovable();
    if (!rows_.isEmpty()) {
        const Row &neighbour = to > 0 ? rows_[to - 1] : rows_[0];
        row.playlistId = neighbour.playlistId;
        row.playlistKey = neighbour.playlistKey;
    }
    rows_.insert(to, row);
    db_->setEntryStatus(rowId, "pending");
    loadIntoPlayer(rows_[to], player);
    persistOrder();
    reconcile();
    refreshTable();
}

// Delete és Shift+Delete: a beállítás (Beállítások → Playlist) dönti el, melyik töröl és melyik hagy ki a helyén.
// Alapértelmezés a régi viselkedés: Delete töröl, Shift+Delete kihagy.
void MainWindow::deleteKey(bool shift)
{
    const bool parkMode = QSettings().value("playlist/deleteMode", "remove").toString() == QLatin1String("park");
    if (parkMode != shift) parkSelected(true);
    else removeSelected();
}

void MainWindow::parkSelected(bool park)
{
    QVector<int> ids = selectedRowIds();
    if (ids.size() <= 1) {
        ids.clear();
        const int v = table_->currentRow();
        if (v < 0 || v >= view_.size()) return;
        if (view_[v].kind == ViewRow::Header) {
            for (int i = view_[v].first; i < view_[v].first + view_[v].count && i < rows_.size(); ++i) ids << rows_[i].id;
        } else if (view_[v].kind == ViewRow::Item && view_[v].row < rows_.size()) {
            ids << rows_[view_[v].row].id;
        } else {
            return;
        }
    }
    parkRows(ids, park);
}

void MainWindow::parkRows(const QVector<int> &parking, bool park)
{
    const QVector<int> ids = withRequestJingles(parking);
    LockGate gate(this, ids, -1, 0, park ? TR("%1 sor kihagyása").arg(ids.size()) : TR("%1 sor visszaállítása").arg(ids.size()));
    if (!gate) return;
    PlaylistUndo undo(this, park ? TR("kihagyás") : TR("visszaállítás"));
    int changed = 0, kept = 0, already = 0;
    for (int id : ids) {
        Row *row = rowById(id);
        if (!row) continue;
        if (row->state != Row::Pending && row->state != Row::Cued) {
            ++kept;
            continue;
        }
        if (row->parked == park) {
            ++already;
            continue;
        }
        if (park && row->state == Row::Cued && row->player >= 0) {
            players_[row->player]->eject();
            row->state = Row::Pending;
            row->player = -1;
        }
        // Amit az igazítás vett ki, és a kezelő visszaállít, azt az igazítás többé nem veszi ki.
        if (row->trans.adjust) setRowAdjust(*row, !park && row->trans.adjust == ClockTrans::Out ? ClockTrans::Keep : ClockTrans::NoAdjust);
        row->parked = park;
        db_->setEntryParked(row->id, park);
        ++changed;
    }
    if (changed) {
        reconcile();
        refreshTable();
    }
    if (!changed && already && park) {
        const bool parkMode = QSettings().value("playlist/deleteMode", "remove").toString() == QLatin1String("park");
        say(TR("A sor már ki van hagyva. Visszaállítás: jobb gomb vagy Ctrl+Z; végleges törlés: %1.")
                .arg(parkMode ? QStringLiteral("Shift+Delete") : QStringLiteral("Delete")));
    } else if (!changed && kept) {
        say(TR("A lement és az adásban lévő sor nem hagyható ki."));
    } else if (park) {
        say(kept ? TR("%1 sor kihagyva, a helyén marad (%2 lement vagy adásban lévő sor nem változott).").arg(changed).arg(kept)
                 : TR("%1 sor kihagyva, a helyén marad (visszaállítás: jobb gomb vagy Ctrl+Z).").arg(changed));
    } else if (changed) {
        say(TR("%1 kihagyott sor visszaállítva.").arg(changed));
    }
}

// Ami már elhaladt (utána lévő sor szól vagy lement), az a kihagyott sorok közül véglegesen kimarad.
void MainWindow::sweepParked()
{
    int last = -1;
    for (int i = rows_.size() - 1; i >= 0; --i)
        if (!rows_[i].parked && rows_[i].state != Row::Pending && rows_[i].state != Row::Cued) { last = i; break; }
    for (int i = 0; i < last; ++i) {
        Row &row = rows_[i];
        if (!row.parked || (row.state != Row::Pending && row.state != Row::Cued)) continue;
        if (row.state == Row::Cued && row.player >= 0) players_[row.player]->eject();
        row.state = Row::Skipped;
        row.player = -1;
        db_->setEntryStatus(row.id, "skipped");
    }
}

void MainWindow::removeSelected()
{
    if (const int noteId = selectedNoteRowId(); noteId >= 0) {
        PlaylistUndo undo(this, TR("jegyzet törlése"));
        setRowNote(noteId, QString());
        say(TR("A jegyzet törölve."));
        return;
    }
    QVector<int> targets = selectedRowIds();
    if (const int cv = table_->currentRow(); targets.size() <= 1 && cv >= 0 && cv < view_.size()) {
        targets.clear();
        if (view_[cv].kind == ViewRow::Header)
            for (int i = view_[cv].first; i < view_[cv].first + view_[cv].count && i < rows_.size(); ++i) targets << rows_[i].id;
        else if (view_[cv].kind == ViewRow::Item) targets << rows_[view_[cv].row].id;
    }
    LockGate gate(this, targets, -1, 0, targets.size() == 1 && rowById(targets.first()) ? TR("„%1” törlése").arg(rowById(targets.first())->item.title) : TR("%1 sor törlése").arg(targets.size()));
    if (!gate) return;
    PlaylistUndo undo(this, TR("törlés"));
    if (const QVector<int> ids = selectedRowIds(); ids.size() > 1) {
        // Több kijelölt sor: a lement és az adásban lévő sorok maradnak.
        int removed = 0, kept = 0;
        for (int id : ids) {
            const int r = indexOfRow(id);
            if (r < 0) continue;
            Row &row = rows_[r];
            if (row.state == Row::Playing || row.state == Row::Played || row.state == Row::Skipped) {
                ++kept;
                continue;
            }
            if (row.state == Row::Cued && row.player >= 0) players_[row.player]->eject();
            { dropTimedEntry(row.id); db_->deleteEntry(row.id); }
            rows_.remove(r);
            ++removed;
        }
        table_->clearSelection();
        reconcile();
        refreshTable();
        say(kept ? TR("%1 sor törölve a playlistből (%2 lement vagy adásban lévő sor maradt).").arg(removed).arg(kept)
                 : TR("%1 sor törölve a playlistből.").arg(removed));
        return;
    }
    const int v = table_->currentRow();
    if (v < 0 || v >= view_.size()) return;
    if (view_[v].kind == ViewRow::Hour || view_[v].kind == ViewRow::Wave || view_[v].kind == ViewRow::Note) return;
    if (view_[v].kind == ViewRow::Header) {
        // Blokkfejléc: a blokk minden sora törlődik, kivéve azt, ami éppen szól.
        QVector<Row> keep;
        int removed = 0;
        for (int i = 0; i < rows_.size(); ++i) {
            const Row &row = rows_[i];
            const bool inBlock = i >= view_[v].first && i < view_[v].first + view_[v].count;
            if (!inBlock || row.state == Row::Playing) {
                keep.push_back(row);
                continue;
            }
            if (row.state == Row::Cued && row.player >= 0) players_[row.player]->eject();
            { dropTimedEntry(row.id); db_->deleteEntry(row.id); }
            ++removed;
        }
        rows_ = keep;
        reconcile();
        refreshTable();
        say(TR("A blokk %1 eleme törölve a playlistből.").arg(removed));
        return;
    }
    const int r = view_[v].row;
    Row &row = rows_[r];
    if (row.state == Row::Playing) {
        say(TR("Az adásban lévő elem nem törölhető."));
        return;
    }
    if (row.state == Row::Cued && row.player >= 0) players_[row.player]->eject();
    { dropTimedEntry(row.id); db_->deleteEntry(row.id); }
    rows_.remove(r);
    reconcile();
    refreshTable();
}

void MainWindow::clearList(bool ask)
{
    int n = 0;
    for (const Row &row : rows_)
        if (row.state != Row::Playing) ++n;
    if (!n) return;
    if (ask && QMessageBox::question(this, TR("Lista ürítése"),
                              TR("Törlöd a playlist %1 elemét? Az adásban lévő elem marad.").arg(n),
                              QMessageBox::Yes | QMessageBox::No, QMessageBox::No) != QMessageBox::Yes)
        return;
    QVector<int> ids;
    if (ask)
        for (const Row &row : std::as_const(rows_)) ids << row.id;
    LockGate gate(this, ids, -1, 0, TR("a lista ürítése"));
    if (!gate) return;
    QVector<Row> keep;
    for (const Row &row : rows_) {
        if (row.state == Row::Playing) {
            keep.push_back(row);
            continue;
        }
        if (row.state == Row::Cued && row.player >= 0) players_[row.player]->eject();
        { dropTimedEntry(row.id); db_->deleteEntry(row.id); }
    }
    rows_ = keep;
    refreshTable();
}

// A zenei folyam szabályainak ellenőrzése a playlistben: melyik zene nem illik az előtte szóló zenéhez (tempó,
// hangnem). Csak a bekapcsolt szabályokat nézi; a sor figyelmeztető jelet kap, a súgóban az ok. Ha a két zene között
// nem zenei elem (jingle, hírek) szól, az átmenetet nem nézi: ott nem hallatszik.
void MainWindow::updateFlowIssues()
{
    flowIssue_.clear();
    const int bpmPct = db_->setting("rule_bpm_jump_pct", "0").toInt();
    const int keyRule = db_->setting("rule_key", "0").toInt();
    const int vocalMax = db_->setting("rule_vocal_max", "0").toInt();
    const int genreMax = db_->setting("rule_genre_max", "0").toInt();
    const Row *prev = nullptr;
    int vType = 0, vRun = 0;
    genres::Run gRun;
    for (const Row &row : rows_) {
        if (row.overlay || row.state == Row::Skipped || row.state == Row::Failed || row.parked) continue;
        if (row.item.kind != QLatin1String("music")) {
            prev = nullptr;
            continue;
        }
        // Azonos ének sorozata (a nem ismert és az instrumentális nem számít, nem is szakítja meg).
        if (vocal::counts(row.item.vocal)) {
            vRun = row.item.vocal == vType ? vRun + 1 : 1;
            vType = row.item.vocal;
            if (vocalMax > 0 && vRun > vocalMax && row.state != Row::Played)
                flowIssue_.insert(row.id, TR("%1. %2 ének egymás után (legfeljebb %3)").arg(vRun).arg(vocal::adjective(vType)).arg(vocalMax));
        }
        if (const int n = gRun.add(Scheduler::genreKeys(row.item)); n > 0) {
            if (genreMax > 0 && n > genreMax && row.state != Row::Played) {
                QString which = row.item.genre.simplified();
                for (const QString &g : genres::split(which))
                    if (g.toLower() == gRun.longest()) which = g;
                const QString text = TR("%1. azonos műfajú szám egymás után (%2, legfeljebb %3)").arg(n).arg(which).arg(genreMax);
                flowIssue_.insert(row.id, flowIssue_.contains(row.id) ? flowIssue_.value(row.id) + QStringLiteral("\n") + text : text);
            }
        }
        if (prev && row.state != Row::Played) {
            QStringList why;
            if (flowIssue_.contains(row.id)) why << flowIssue_.value(row.id);
            const int jump = Scheduler::tempoJumpPct(prev->item.bpm, row.item.bpm);
            if (bpmPct > 0 && jump > bpmPct)
                why << TR("tempóugrás %1 % (%2 → %3 BPM, a szabály: legfeljebb %4 %)")
                           .arg(jump).arg(prev->item.bpm, 0, 'f', 0).arg(row.item.bpm, 0, 'f', 0).arg(bpmPct);
            if (keyRule > 0 && mkey::valid(prev->item.musicKey) && mkey::valid(row.item.musicKey)
                && !mkey::compatible(prev->item.musicKey, row.item.musicKey))
                why << TR("a hangnem nem illik: %1 → %2").arg(mkey::display(prev->item.musicKey), mkey::display(row.item.musicKey));
            if (!why.isEmpty()) flowIssue_.insert(row.id, why.join(QStringLiteral("; ")));
        }
        prev = &row;
    }
}

// A sorok magassága a playlist-nézet szerint: 0 normál, 1 tömör (egysoros), 2 kártya.
int MainWindow::playlistRowHeight(ViewRow::Kind kind) const
{
    // A tömör nézet sorai kicsit nagyobb térközt kapnak (34), a magasságok a betűmérettel arányosak.
    const double s = playlistScale();
    auto scaled = [s](int h) { return int(std::lround(h * s)); };
    switch (kind) {
    case ViewRow::Item: return scaled(playlistView_ == 1 ? 34 : playlistView_ == 2 ? 84 : 48);
    case ViewRow::Header: return scaled(playlistView_ == 1 ? 34 : playlistView_ == 2 ? 56 : 36);
    case ViewRow::Hour: return scaled(playlistView_ == 1 ? 24 : playlistView_ == 2 ? 28 : 24);
    case ViewRow::Note: return scaled(playlistView_ == 1 ? 24 : playlistView_ == 2 ? 34 : 26);
    case ViewRow::Wave: break;
    }
    return 150;
}

void MainWindow::applyRowHeights()
{
    for (int v = 0; v < view_.size() && v < table_->rowCount(); ++v) {
        const int h = playlistRowHeight(view_[v].kind);
        if (table_->rowHeight(v) != h) table_->setRowHeight(v, h);
    }
}

// Nézetváltás: a lista nem töltődik újra, csak a sormagasságok és a rajzolás változnak (a kijelölés megmarad).
int MainWindow::storedPlaylistView()
{
    // Gépenként (a munkatérrel együtt vált); amíg itt senki nem állította, az adatbázisé.
    return std::clamp(QSettings().value(QStringLiteral("ui/playlistView"), db_->setting("playlist_view", "0")).toInt(), 0, 2);
}

void MainWindow::setPlaylistView(int view)
{
    view = std::clamp(view, 0, 2);
    for (int k = 0; k < 3; ++k)
        if (viewBtn_[k]) {
            QSignalBlocker b(viewBtn_[k]);
            viewBtn_[k]->setChecked(k == view);
        }
    if (view == playlistView_) return;
    playlistView_ = view;
    if (QSettings().value(QStringLiteral("ui/playlistView"), -1).toInt() != view) QSettings().setValue(QStringLiteral("ui/playlistView"), view);
    if (db_->setting("playlist_view", "0").toInt() != view) db_->setSetting("playlist_view", QString::number(view));
    const int keep = selectedRowId();
    applyRowHeights();
    table_->viewport()->update();
    if (keep >= 0) selectRowId(keep);
    followPlaying();
}

void MainWindow::refreshTable()
{
    sweepParked();
    if (remoteCtl_) remoteCtl_->stateChanged();
    remoteDaysSoon();
    if (plPage_) plPage_->dayDataChanged();      // a Playlist szerkesztő napi nézete követi az adás-playlistet
    // Az újraépítés közbeni görgetés nem kézi görgetés.
    programmaticScroll_ = true;
    struct Restore { MainWindow *w; ~Restore() { w->programmaticScroll_ = false; w->followPlaying(); w->updateHourBar(); } } restore{this};
    const int selected = selectedRowId();
    const int selectedHead = selectedHeaderRowId();
    const QVector<int> multi = selectedRowIds();
    updateFlowIssues();
    rebuildView();
    updateBlockChecks();
    table_->setRowCount(view_.size());
    applyRowHeights();
    // Melyik sorból visz egyedi mix (és voice track) a következőbe.
    customFrom_.clear();
    vtFrom_.clear();
    {
        const QHash<int, int> pairs = db_->transitionPairs();
        customPairs_ = pairs;
        mixOff_.clear();
        for (auto it = pairs.begin(); it != pairs.end(); ++it) {
            customFrom_.insert(it.value());
            if (db_->transition(it.key()).vtItemId) vtFrom_.insert(it.value());
            if (autoMixMode(rowById(it.value()), rowById(it.key()), true)) mixOff_.insert(it.value());
        }
    }
    qint64 pendingFrames = 0;
    int waiting = 0;
    int selectRow = -1;
    QFont mono(theme::baseFamily());
    mono.setPixelSize(12);
    QFont bold = table_->font();
    bold.setWeight(QFont::DemiBold);
    for (int i = 0; i < rows_.size(); ++i) {
        const Row &row = rows_[i];
        if (row.state != Row::Pending && row.state != Row::Cued) continue;
        ++waiting;
        if (!(row.overlay && overlayActive(i))) pendingFrames += runFrames(row.item, row.frames);     // a ráfektetett elem nem hosszabbít
    }
    const QIcon lockIcon = theme::icon(theme::Icon::Lock, theme::blueSoft, true);
    const QIcon rowShield = programs_.isEmpty() ? QIcon() : theme::icon(theme::Icon::Shield, theme::blueSoft, true);
    auto done = [](const Row &r) { return r.state == Row::Played || r.state == Row::Skipped || r.state == Row::Failed; };
    for (int v = 0; v < view_.size(); ++v) {
        const ViewRow &vr = view_[v];
        if (vr.kind == ViewRow::Hour || vr.kind == ViewRow::Wave || vr.kind == ViewRow::Note) {
            for (int c = 0; c < 6; ++c) {
                auto *item = table_->item(v, c);
                if (!item) {
                    item = new QTableWidgetItem;
                    table_->setItem(v, c, item);
                }
                item->setText(QString());
                // Az óra és az átmenet sora nem jelölhető ki; a jegyzetsor igen (mozgatás, törlés, kivágás, másolás).
                if (vr.kind == ViewRow::Note && vr.first >= 0 && vr.first < rows_.size()) {
                    item->setFlags(Qt::ItemIsEnabled | Qt::ItemIsSelectable | Qt::ItemIsDragEnabled);
                    item->setData(kNoteRowRole, rows_[vr.first].id);
                } else {
                    item->setFlags(Qt::ItemIsEnabled);
                    item->setData(kNoteRowRole, QVariant());
                }
                item->setData(kRowIdRole, QVariant());
                item->setData(kHeadIdRole, QVariant());
            }
            continue;
        }
        if (vr.kind == ViewRow::Header) {
            // Blokk fejléce: név, elemszám, teljes hossz, és hogy hol tart.
            const Row &head = rows_[vr.first];
            const bool open = expanded_.contains(head.groupId);
            qint64 frames = 0;
            int done = 0, playing = -1, cued = -1;
            bool hidesSelected = false, adBlock = false;
            QString nowTitle;
            for (int i = vr.first; i < vr.first + vr.count; ++i) {
                const Row &m = rows_[i];
                frames += runFrames(m.item, m.frames);
                if (m.state == Row::Playing) { playing = m.player; nowTitle = m.item.title; }
                else if (m.state == Row::Cued) { if (cued < 0) cued = m.player; }
                else if (m.state != Row::Pending) ++done;
                if (m.id == selected && !open) hidesSelected = true;
                if (m.item.kind == QLatin1String("ad")) adBlock = true;
            }
            QString status;
            QColor fg = theme::text, bg(head.programId ? "#16283a" : adBlock ? "#2a2112" : "#262b34");
            if (playing >= 0) {
                status = TR("ADÁSBAN · %1/%2").arg(done + 1).arg(vr.count);
                fg = theme::amberSoft;
                bg = theme::c("#3a2c10");
            } else if (done == vr.count) {
                status = TR("lejátszva");
                fg = theme::c("#8a93a0");
                bg = theme::c("#1f2329");
            } else if (cued >= 0) {
                status = TR("KÉSZENLÉT · %1").arg(cued + 1);
                fg = theme::blueSoft;
                bg = theme::c("#14283d");
            } else if (done > 0) {
                status = TR("%1/%2 lejátszva").arg(done).arg(vr.count);
            }
            QString title = QStringLiteral("%1  %2").arg(open ? QStringLiteral("▾") : QStringLiteral("▸"), head.groupName);
            if (!open && !nowTitle.isEmpty()) title += TR("  –  most: %1").arg(nowTitle);
            const QString cells[6] = {QString(), title, TR("%1 elem").arg(vr.count), head.programId ? TR("Védett műsor") : adBlock ? TR("Reklámblokk") : TR("Playlist blokk"),
                                      theme::formatTime(frames), status};
            const QIcon shield = head.programId ? theme::icon(theme::Icon::Shield, theme::blueSoft, true) : QIcon();
            for (int c = 0; c < 6; ++c) {
                auto *item = table_->item(v, c);
                if (!item) {
                    item = new QTableWidgetItem;
                    table_->setItem(v, c, item);
                }
                if (c != 0) item->setText(cells[c]);
                if (c == 1) item->setIcon(shield);
                item->setForeground(fg);
                item->setBackground(bg);
                item->setFont(c == 0 || c == 4 ? mono : bold);
                item->setTextAlignment((c == 4 ? Qt::AlignRight : Qt::AlignLeft) | Qt::AlignVCenter);
                item->setData(kGroupRole, 2);
                item->setData(kChipRole, QVariant());
                item->setData(kRowIdRole, QVariant());
                item->setData(kHeadIdRole, c == 0 ? QVariant(head.id) : QVariant());
                item->setToolTip(open ? TR("Kattints a becsukáshoz · a fejlécnél fogva az egész blokk áthúzható")
                                      : TR("Kattints a kinyitáshoz · a fejlécnél fogva az egész blokk áthúzható"));
            }
            if (head.id == selectedHead || hidesSelected) selectRow = v;
            continue;
        }
        const int r = vr.row;
        const Row &row = rows_[r];
        QString status;
        QColor fg = theme::text, bg = Qt::transparent;
        switch (row.state) {
        case Row::Pending:
            if (row.parked) {
                // Kihagyva, de a helyén maradt: halvány, mint a lement sor (visszaállítható).
                status = row.trans.adjust == ClockTrans::Out ? TR("auto kivette") : TR("kihagyva");
                fg = theme::c("#8a93a0");
            } else if (row.trans.adjust == ClockTrans::In) {
                status = TR("auto betette");
                fg = theme::c("#9fd0ff");
            } else if (row.fixedAt.isValid()) {
                status = TR("FIX %1").arg(row.fixedAt.toString("HH:mm:ss"));
                fg = theme::amberSoft;
            } else if (row.fixedRaw.isValid()) {
                status = TR("FIX KI %1").arg(row.fixedRaw.toString("HH:mm"));
                fg = theme::c("#8a93a0");
            }
            break;
        case Row::Cued:
            status = rowPlayerStatus(row);
            fg = theme::blueSoft;
            bg = theme::c("#14283d");
            break;
        case Row::Playing:
            status = rowPlayerStatus(row);
            fg = theme::amberSoft;
            bg = theme::c("#3a2c10");
            break;
        case Row::Played: status = TR("lejátszva"); fg = theme::c("#8a93a0"); break;
        case Row::Skipped: status = TR("kihagyva"); fg = theme::c("#8a93a0"); break;
        case Row::Failed: status = TR("hibás fájl"); fg = theme::red; break;
        }
        // A nem zenei elemek (szignál, reklám, hírek…) sorát a kategóriájuk színe tölti ki.
        // Az állapotot ilyenkor az Állapot oszlop színe mutatja; a lejátszott sorok halványabbak.
        QColor statusFg = fg, statusBg = bg;
        const QColor cat(row.item.color);
        if (row.item.kind != QLatin1String("music") && !row.item.color.isEmpty() && cat.isValid()) {
            const bool done = row.state == Row::Played || row.state == Row::Skipped || row.state == Row::Failed || row.parked;
            const QColor base = theme::c("#16191e");
            const double a = done ? 0.30 : 1.0;
            bg = QColor(int(base.red() + (cat.red() - base.red()) * a), int(base.green() + (cat.green() - base.green()) * a),
                        int(base.blue() + (cat.blue() - base.blue()) * a));
            fg = done ? theme::readable(theme::c("#aab1bc"), bg, 3.0) : theme::onColor(bg);
            if (row.state == Row::Pending && !row.fixedAt.isValid() && !row.parked) { statusFg = fg; statusBg = bg; }
            else if (statusBg == Qt::transparent || statusBg.alpha() == 0) statusBg = base;
            if (done) { statusFg = fg; statusBg = bg; }
        }
        if (row.live() && programMiss_.contains(row.id)) {
            status = TR("kimarad: védett műsor");
            fg = theme::c("#8a93a0");
        } else if (const auto ov = overrun_.constFind(row.id); ov != overrun_.cend() && row.live()) {
            status = ov->text;
            if (ov->skip) fg = theme::c("#8a93a0");
        }
        const QString cells[6] = {QString(), row.item.title, row.item.artist, row.item.categoryName,
                                  lengthText(row), status};
        for (int c = 0; c < 6; ++c) {
            auto *item = table_->item(v, c);
            if (!item) {
                item = new QTableWidgetItem;
                table_->setItem(v, c, item);
            }
            if (c != 0) item->setText(cells[c]);
            if (c == 1) item->setIcon(done(row) ? QIcon() : row.guarded ? rowShield : rowLock(row) ? lockIcon : QIcon());
            item->setForeground(c == 5 ? statusFg : fg);
            item->setBackground(c == 5 ? statusBg : bg);
            item->setFont(c == 0 || c == 4 ? mono : table_->font());
            item->setTextAlignment((c == 4 ? Qt::AlignRight : Qt::AlignLeft) | Qt::AlignVCenter);
            item->setData(kGroupRole, row.groupId ? 1 : 0);
            item->setData(kRowIdRole, c == 0 ? QVariant(row.id) : QVariant());
            item->setData(kHeadIdRole, QVariant());
            {
                QString tip = row.item.path;
                if (row.item.kind == QLatin1String("music") && (row.item.bpm > 0 || mkey::valid(row.item.musicKey) || row.item.vocal)) {
                    QStringList flow;
                    if (row.item.bpm > 0) flow << TR("%1 BPM").arg(row.item.bpm, 0, 'f', 0);
                    if (mkey::valid(row.item.musicKey)) flow << mkey::both(row.item.musicKey);
                    if (row.item.vocal == vocal::Instrumental) flow << vocal::name(row.item.vocal);
                    else if (row.item.vocal) flow << TR("%1 ének").arg(vocal::name(row.item.vocal));
                    tip += QStringLiteral("\n") + flow.join(QStringLiteral(" · "));
                }
                if (row.startedAt.isValid()) {
                    // Tényleges lejátszási idő, és hogy a tervezetthez képest mennyivel tért el.
                    QString t = TR("Tényleges kezdés: %1").arg(row.startedAt.toString(QStringLiteral("HH:mm:ss")));
                    if (row.plannedAt.isValid()) {
                        const qint64 d = qRound64(row.plannedAt.msecsTo(row.startedAt) / 1000.0);
                        t += TR(" (tervezett: %1, eltérés: %2 mp)").arg(row.plannedAt.toString(QStringLiteral("HH:mm:ss")),
                                                                       (d > 0 ? QStringLiteral("+") : QString()) + QString::number(d));
                    }
                    if (row.playedMs >= 0) t += QStringLiteral("\n") + TR("Vége: %1 · ennyit szólt: %2")
                                                     .arg(row.startedAt.addMSecs(row.playedMs).toString(QStringLiteral("HH:mm:ss")), theme::formatTime(row.playedMs * eter::kRate / 1000));
                    tip += QStringLiteral("\n") + t;
                }
                if (const QString rt = rotTip(row); !rt.isEmpty() && row.live()) tip += QStringLiteral("\n⟳ ") + rt;
                if (const QString st = stretchTip(row); !st.isEmpty()) tip += QStringLiteral("\n") + st;
                if (row.trans.noStretch) tip += QStringLiteral("\n") + TR("Nyújtás nélkül");
                if (row.trans.drop) tip += QStringLiteral("\n") + (row.trans.drop == 1 ? TR("Óraséma: soha nem marad ki") : TR("Óraséma: elsőként marad ki"));
                if (flowIssue_.contains(row.id)) tip += QStringLiteral("\n⚠ ") + flowIssue_.value(row.id);
                if (const auto ov = overrun_.constFind(row.id); ov != overrun_.cend() && row.live()) tip += QStringLiteral("\n⏱ ") + ov->tip;
                item->setToolTip(tip);
            }
            if (c == 3) item->setData(kChipRole, row.item.color.isEmpty() ? QVariant() : QVariant(QColor(row.item.color)));
        }
        if (row.id == selected) selectRow = v;
    }
    for (int v = 0; v < view_.size(); ++v)
        if (view_[v].kind == ViewRow::Item || view_[v].kind == ViewRow::Header)
            for (int c = 0; c < 6; ++c)
                if (auto *item = table_->item(v, c)) item->setFlags(Qt::ItemIsEnabled | Qt::ItemIsSelectable | Qt::ItemIsDragEnabled);
    if (selectRow >= 0) table_->setCurrentCell(selectRow, 0);
    if (multi.size() > 1) {
        // Több kijelölt sor: az újraépítés után is kijelölve maradnak.
        QItemSelection sel;
        for (int v = 0; v < view_.size(); ++v)
            if (view_[v].kind == ViewRow::Item && multi.contains(rows_[view_[v].row].id))
                sel.select(table_->model()->index(v, 0), table_->model()->index(v, table_->columnCount() - 1));
        table_->selectionModel()->select(sel, QItemSelectionModel::Select);
    }
    updateStartTimes();
    updateMixPairs();
    updateMini();
    if (remote_ && remoteStateTimer_ && remote_->clientCount()) remoteStateTimer_->start();
    table_->viewport()->update();
    QString info = rows_.isEmpty()
                       ? TR("Üres lista")
                       : TR("%1 várakozó elem · hátralévő: %2").arg(waiting).arg(formatMs(pendingFrames * 1000 / eter::kRate));
    listInfoBase_ = info;
    updateSelectionInfo();
    if (listHint_) {
        // Automatikus mixnél a lábléc jobb oldala azt mutatja, hány mentett mix nem érvényes most.
        const QString hintText = !autoMix_ ? TR("Elem hozzáadása: húzd ide a hangtárból · a sorok és a blokkok húzással átrendezhetők")
                                 : mixOff_.isEmpty() ? TR("Automatikus mix")
                                                     : TR("Automatikus mix · %1 mentett mix most nem érvényes").arg(mixOff_.size());
        if (listHint_->text() != hintText) {
            listHint_->setText(hintText);
            listHint_->setToolTip(hintText);
            listHint_->setStyleSheet(autoMix_ ? QStringLiteral("color: #ffd58a;") : QString());
        }
    }
    updateMissingUi();
    if (fileCheckTimer_ && !fileCheckTimer_->isActive()) fileCheckTimer_->start();
}

// A becsült kezdéshez: mennyi idő telik el a sor kezdetétől a következő elem kezdetéig, ha a két elem között óraséma
// szerinti átmenet van (lásd applyClockTrans); különben az alapérték (a mix pontig).
qint64 MainWindow::transAdvanceMs(int r, qint64 baseMs) const
{
    const Row &row = rows_[r];
    int n = r + 1;
    while (n < rows_.size() && (rows_[n].overlay || !rows_[n].live())) ++n;
    if (n >= rows_.size()) return baseMs;
    const Row &next = rows_[n];
    const ClockTrans rowT = effTrans(row), nextT = effTrans(next);
    if (rowT.out == QLatin1String("auto") && nextT.in == QLatin1String("auto")) {
        // Rövid elem saját jelölővel, intró nélküli szám előtt: a szám csak a végén indul (transplan::apply, markTail).
        if (!transplan::ownMarkerWins(row.item) || !isMusicKind(next.item.kind) || customFrom_.contains(row.id)
            || db_->setting("sweeper_intro_only", "1") == "0")
            return baseMs;
        const qint64 end = std::max<qint64>(0, (row.item.cueOutMs > 0 ? row.item.cueOutMs : row.item.durationMs) - row.item.cueInMs);
        const qint64 over = transplan::markOverlap(next.item.introMs > 0 ? next.item.introMs - next.item.cueInMs : 0, end - baseMs, 1);
        return over < 0 ? baseMs : std::max(baseMs, end - over);
    }
    const qint64 endMs = std::max<qint64>(0, (row.item.cueOutMs > 0 ? row.item.cueOutMs : row.item.durationMs) - row.item.cueInMs);
    if (rowT.out == QLatin1String("intro")) {
        const qint64 intro = isMusicKind(next.item.kind) ? next.item.introMs - next.item.cueInMs : 0;
        if (intro > 0 && endMs <= intro + 500) return rowT.align == 1 ? 0 : std::max<qint64>(0, endMs - intro);
        return endMs;
    }
    if (rowT.out == QLatin1String("after") || nextT.in == QLatin1String("after")) return endMs;
    if (nextT.in == QLatin1String("outro")) {
        const qint64 nextLen = std::max<qint64>(0, (next.item.cueOutMs > 0 ? next.item.cueOutMs : next.item.durationMs) - next.item.cueInMs);
        return std::max<qint64>(0, endMs - nextLen);
    }
    return baseMs;
}

// A Hossz oszlop: 0 = teljes (cue in – cue out), 1 = tényleges játékidő (cue in – outro kezdete), 2 = mindkettő.
void MainWindow::applyLengthMode()
{
    const QString v = QSettings().value(QStringLiteral("ui/playlistLength"), QStringLiteral("full")).toString();
    lengthMode_ = v == QLatin1String("run") ? 1 : v == QLatin1String("both") ? 2 : 0;
    if (table_) refreshTable();
}

int MainWindow::nextLiveAfter(int index) const
{
    for (int n = index + 1; index >= 0 && n < rows_.size(); ++n)
        if (!rows_[n].overlay && rows_[n].live()) return n;
    return -1;
}

bool MainWindow::fillerBeforeFix(int index) const
{
    if (index < 0 || !rows_[index].trans.filler) return false;
    const int n = nextLiveAfter(index);
    return n >= 0 && rows_[n].fixedAt.isValid() && rows_[n].fixedAt > eter::now();
}

void MainWindow::markFiller(int rowId)
{
    if (Row *r = rowById(rowId)) {
        r->trans.filler = true;
        db_->setEntryTrans(r->id, r->trans);
        if (r->rot == 1) setRowItem(*r, r->item, 0);        // a töltelék hossza számít: ez a változat marad
        updateStartTimes();
    }
}

QString MainWindow::lengthMain(const Row &row, QString *sub) const
{
    if (sub) sub->clear();
    if (row.frames <= 0) return QStringLiteral("?");
    // Nyújtott elemnél a hossz már a tényleges (gyorsabb vagy lassabb) tempó szerinti.
    const QString full = theme::formatTime(qint64(double(runFrames(row.item, row.frames)) / rowTempo(row)));
    if (const auto f = fillerMs_.constFind(row.id); f != fillerMs_.cend() && row.live()) {
        if (sub) *sub = full;
        return theme::formatTime(*f * eter::kRate / 1000);
    }
    if (lengthMode_ == 0) return full;
    if (row.state == Row::Played && row.playedMs >= 0) {      // ami már lement: ennyit szólt valójában
        const QString real = theme::formatTime(row.playedMs * eter::kRate / 1000);
        if (lengthMode_ == 2 && sub && real != full) *sub = full;
        return real;
    }
    // Tényleges játékidő: a kezdőponttól az outro kezdetéig (a mix pontig), vagyis amennyi után a következő indul.
    const double tempo = rowTempo(row);
    const qint64 run = std::min<qint64>(runMs_.value(row.id, qint64(double(rowAirMs(row)) / tempo)), qint64(double(runFrames(row.item, row.frames)) / tempo) * 1000 / eter::kRate);
    const QString runText = theme::formatTime(run * eter::kRate / 1000);
    if (lengthMode_ == 2 && sub && runText != full) *sub = full;
    return runText;
}

QString MainWindow::lengthText(const Row &row) const
{
    QString sub;
    const QString main = lengthMain(row, &sub);
    return sub.isEmpty() ? main : main + QStringLiteral(" / ") + sub;
}

// A „Kezdés" oszlop: a lejátszott és szóló elemeknél a tényleges kezdés,
// a várakozóknál a becsült időpont, ha az elemek megszakítás nélkül követik egymást.
void MainWindow::updateStartTimes()
{
    const QDateTime now = eter::now();
    QDateTime base;
    for (const Row &row : rows_) {
        if (row.state != Row::Playing || row.player < 0) continue;
        PlayerWidget *p = players_[row.player];
        if (leaving(row.player)) continue;        // a kiúszó elem már nem számít
        // Ahol a következő indulni fog: a mix pont, ha ismert, különben a szám vége.
        const qint64 planned = planFor(row.player, standbyPlayer()).mixOutFrames;
        const qint64 end = planned >= 0 ? planned : p->playEnd();
        const qint64 left = std::max<qint64>(0, end - p->position());
        QDateTime t = now.addMSecs(qint64(double(left) / p->tempo()) * 1000 / eter::kRate);
        // A szóló töltelék a fix pontnál kiúszik: addig tart, nem a szám végéig.
        if (const int i = indexOfRow(row.id); fillerBeforeFix(i)) t = std::min(t, rows_[nextLiveAfter(i)].fixedAt);
        if (!base.isValid() || t > base) base = t;
    }
    if (!base.isValid()) base = now;              // semmi sem szól: ha most indulna
    // Kis ingadozás (időzítő pontatlansága) ne ugráltassa a másodperceket.
    if (!chainBase_.isValid() || std::llabs(chainBase_.msecsTo(base)) > 400) chainBase_ = base;

    QDateTime t = chainBase_;
    startText_.resize(rows_.size());
    plannedStart_.clear();
    fillerMs_.clear();
    runMs_.clear();
    stretch_.clear();
    stretchFor_.clear();
    const QSet<int> missBefore = std::exchange(programMiss_, {});
    bool afterProgram = false;                    // az előző élő sor védett műsoré: ami utána fix, megvárja
    int segment = 0;                              // az előző fix pont utáni első sor: eddig nyúlhat vissza a nyújtás
    QVector<qint64> advances(rows_.size(), 0);
    QVector<QDateTime> at(rows_.size());
    QVector<int> overlays;
    QVector<FixInfo> fixes;
    for (int r = 0; r < rows_.size(); ++r) {
        const Row &row = rows_[r];
        QString text;
        if (row.parked && (row.state == Row::Pending || row.state == Row::Cued)) {
            // Kihagyott sor: nem szól, nem tolja el a többit.
            startText_[r] = QStringLiteral("–");
            continue;
        }
        if (row.state == Row::Pending && row.overlay && overlayActive(r)) {
            // A ráfektetett elem nem tolja el a többit: a kezdése a szomszédja kezdetéből jön, lent.
            overlays << r;
            continue;
        }
        if (programMiss_.contains(row.id)) {
            startText_[r] = QStringLiteral("–");       // a műsor miatt kimarad
            continue;
        }
        switch (row.state) {
        case Row::Playing:
        case Row::Played:
            if (row.startedAt.isValid()) text = row.startedAt.toString("HH:mm:ss");
            break;
        case Row::Cued:
        case Row::Pending:
            if (row.fixedAt.isValid() && row.fixedAt > now) {
                // A pontos időre igazításhoz: amikor magától odaérne, és ehhez képest a fix időpont.
                FixInfo f;
                f.rowId = row.id;
                f.fixedAt = row.fixedAt;
                f.arrive = t;
                f.diffMs = t.msecsTo(row.fixedAt);
                f.softMs = softLateMs(row);
                f.softEarlyMs = softEarlyMs(row);
                f.soft = isSoftFix(row);
                f.rawDiffMs = f.diffMs;
                planStretch(r, segment, at, advances, t, f);
                segment = r;
                fixes << f;
            }
            // Automata üzemmódban a fix idejű elem a saját időpontjában indul; a soft pont az ablaka elejétől már
            // indulhat (amikor az előtte szóló elem véget ér).
            if (mode_ == Auto && row.fixedAt.isValid() && row.fixedAt > now)
                t = fixFades(row) && !afterProgram ? row.fixedAt : std::max(t, row.fixedAt.addMSecs(fixFades(row) ? 0 : -std::min<qint64>(softEarlyMs(row), 86400000LL)));
            text = t.toString("HH:mm:ss");
            at[r] = t;
            plannedStart_.insert(row.id, t);
            // A sor a mix pontjáig tölti ki az időt, ha az már ismert; az óraséma szerinti átmenet ezt módosítja.
            {
                qint64 advance = transAdvanceMs(r, rowAirMs(row));
                runMs_.insert(row.id, advance);
                advances[r] = advance;
                if (fillerBeforeFix(r)) {           // csak a hiányt tölti ki, a fix pontnál kiúszik
                    advance = std::clamp<qint64>(t.msecsTo(rows_[nextLiveAfter(r)].fixedAt), 0, std::max<qint64>(advance, 0));
                    fillerMs_.insert(row.id, advance);
                }
                t = t.addMSecs(advance);
            }
            break;
        default:
            text = QStringLiteral("–");
            break;
        }
        startText_[r] = text;
        if (row.state != Row::Playing && !row.live()) continue;
        afterProgram = row.guarded;
        // A műsor utolsó eleme: ami a normál műsorból addigra elmúlik, az kimarad.
        if (row.programId && !programEnding_.contains(row.programId)
            && std::none_of(rows_.cbegin() + r + 1, rows_.cend(), [&row](const Row &x) { return x.programId == row.programId && x.live(); }))
            if (const Program *p = programById(row.programId))
                for (int id : missAfterProgram(r + 1, t, *p)) programMiss_.insert(id);
    }
    fixes_ = fixes;
    if ((updateOverrunForecast(at) || programMiss_ != missBefore) && !overrunRefreshQueued_) {
        // A sorok kijelzése (áthúzás, felirat) változott: a teljes újrarajzolás az eseményhurokban, nem innen.
        overrunRefreshQueued_ = true;
        QTimer::singleShot(0, this, [this] {
            overrunRefreshQueued_ = false;
            refreshTable();
        });
    }
    updateFixBar();
    applyStretch();
    for (int r : overlays) {
        int ai = -1, ci = -1;
        overlayTargets(r, &ai, &ci);
        QDateTime base;
        if (ci >= 0) base = rows_[ci].state == Row::Playing ? rows_[ci].startedAt : at[ci];
        startText_[r] = base.isValid() ? base.addMSecs(overlayStartMs(rows_[r], ci >= 0 ? &rows_[ci] : nullptr)).toString("HH:mm:ss") : QStringLiteral("–");
    }
    // A fejléc a blokk első, még le nem játszott elemének kezdését mutatja.
    for (int v = 0; v < view_.size() && v < table_->rowCount(); ++v) {
        if (view_[v].kind == ViewRow::Hour || view_[v].kind == ViewRow::Wave || view_[v].kind == ViewRow::Note) continue;
        int r = view_[v].row;
        if (view_[v].kind == ViewRow::Header) {
            // Táblázatos nézetben a jelzés a fejléc „elem” cellájában; a késés a becsült kezdéssel változik.
            if (const BlockBadge badge = blockBadge(view_[v].first, view_[v].count); !badge.text.isEmpty())
                if (auto *item = table_->item(v, 2)) {
                    const QString text = TR("%1 elem").arg(view_[v].count) + QStringLiteral(" · ") + badge.text;
                    if (item->text() != text) item->setText(text);
                    item->setBackground(badge.back);
                    item->setForeground(badge.fore);
                    item->setToolTip(badge.length + (badge.expected.isEmpty() ? QString() : QStringLiteral(" · ") + badge.expected));
                }
            r = view_[v].first;
            for (int i = view_[v].first; i < view_[v].first + view_[v].count; ++i)
                if (rows_[i].state == Row::Playing || rows_[i].live()) { r = i; break; }
        }
        if (r >= rows_.size()) continue;
        if (auto *item = table_->item(v, 0))
            if (item->text() != startText_[r]) item->setText(startText_[r]);
        // A töltelék hossza a hiánnyal együtt változik.
        if (view_[v].kind == ViewRow::Item && (rows_[r].trans.filler || lengthMode_))
            if (auto *item = table_->item(v, 4))
                if (const QString len = lengthText(rows_[r]); item->text() != len) item->setText(len);
    }
}

// ----------------------------------------------------------- előhallgatás

ItemEditorDialog *MainWindow::openItemEditor(int itemId)
{
    if (!Access::allow(Access::LibEdit, TR("Elem szerkesztése"))) return nullptr;
    if (itemId <= 0) {
        // A kijelölt elem: amelyik listában utoljára kattintottál.
        Item item;
        if (lastSelectionInLibrary_) item = library_->currentItem();
        if (!item.id)
            if (const Row *row = rowById(selectedRowId())) item = row->item;
        if (!item.id) item = library_->currentItem();
        itemId = item.id;
    }
    if (itemId <= 0) {
        say(TR("A szerkesztéshez jelölj ki egy elemet a hangtárban vagy a playlistben."));
        return nullptr;
    }
    if (itemEditor_ && itemEditor_->itemId() == itemId) {
        itemEditor_->raise();
        itemEditor_->activateWindow();
        return itemEditor_;
    }
    if (itemEditor_) {
        itemEditor_->close();                  // nem mentett módosításnál rákérdez; ha marad, nem nyitunk másikat
        if (itemEditor_ && itemEditor_->isVisible()) return itemEditor_;
    }
    auto *dlg = new ItemEditorDialog(db_, &engine_, itemId, this);
    dlg->setAttribute(Qt::WA_DeleteOnClose);
    itemEditor_ = dlg;
    connect(dlg, &ItemEditorDialog::saved, this, [this](int id) {
        onMixSaved({id});
        if (spotEditor_ && spotEditor_->itemId() == id) spotEditor_->audioChanged();
        say(TR("Az elem adatai és jelölőpontjai elmentve."), 5000);
    });
    connect(dlg, &ItemEditorDialog::nextRequested, this, [this](const QVector<int> &ids) {
        // Gyors, egymás utáni felvitel: a bezárás után a következő elem szerkesztője nyílik.
        editQueue_ = ids + editQueue_;
        QTimer::singleShot(0, this, [this] {
            if (!editQueue_.isEmpty()) openItemEditor(editQueue_.takeFirst());
        });
    });
    connect(dlg, &ItemEditorDialog::analysisRunning, this, [this](bool on) {
        if (analyzer_) analyzer_->setPaused(on || maintenance_ || qEnvironmentVariable("ETER_ANALYZE") == QLatin1String("0"));
    });
    connect(dlg, &ItemEditorDialog::previewStarting, this, [this] {
        stopOtherPreviews(itemEditor_);        // egyszerre csak egy előhallgatás szólhat
    });
    connect(dlg, &QDialog::finished, this, [this] {
        QTimer::singleShot(0, this, [this] {
            if (!editQueue_.isEmpty() && (!itemEditor_ || !itemEditor_->isVisible())) openItemEditor(editQueue_.takeFirst());
        });
    });
    dlg->setModal(false);
    dlg->show();
    dlg->raise();
    dlg->activateWindow();
    return dlg;
}

void MainWindow::togglePfl()
{
    auto &pfl = engine_.source(Engine::Pfl);
    if (pflActive_) {
        stopPfl();
        return;
    }
    stopOtherPreviews(nullptr);
    Item item;
    if (lastSelectionInLibrary_) item = library_->currentItem();
    if (!item.id)
        if (const Row *row = rowById(selectedRowId())) item = row->item;
    if (!item.id) item = library_->currentItem();
    if (!item.id) {
        say(TR("Előhallgatáshoz jelölj ki egy elemet a hangtárban vagy a playlistben."));
        return;
    }
    std::string err;
    if (!pfl.load(item.path.toStdString(), &err)) {
        sayError(QStringLiteral("Előhallgatás"), QString::fromStdString(err), 8000);
        return;
    }
    pfl.setEnvelope(env::toSource(env::fromString(item.volumeEnv), eter::kRate));
    pflActive_ = true;
    pfl.play();
    pflTitle_->setText(item.artist.isEmpty() ? item.title : item.title + QStringLiteral(" – ") + item.artist);
    pflBtn_->setText(TR("Leállítás"));
    pflBtn_->setIcon(theme::icon(theme::Icon::Stop, theme::blueSoft));
    pflBtn_->setProperty("pflOn", true);
    pflBtn_->setProperty("active", true);
    repolish(pflBtn_);
    pflOutput_->setEnabled(false);
}

void MainWindow::stopPfl()
{
    engine_.source(Engine::Pfl).unload();
    pflActive_ = false;
    pflProgress_->setValue(0);
    pflTitle_->setText(TR("Jelölj ki egy elemet az előhallgatáshoz"));
    pflBtn_->setText(TR("Előhallgatás"));
    pflBtn_->setIcon(theme::icon(theme::Icon::Play, theme::text));
    pflBtn_->setProperty("pflOn", false);
    pflBtn_->setProperty("active", false);
    repolish(pflBtn_);
    pflOutput_->setEnabled(true);
}

// ------------------------------------------------------------------ egyéb

void MainWindow::openSettings()
{
    // Nem modális ablak: önállóan mozgatható, és közben az adás is kezelhető marad.
    if (!settings_) {
        settings_ = new SettingsDialog(this);
        settings_->setAttribute(Qt::WA_DeleteOnClose);
        connect(settings_, &QDialog::finished, this, [this] { QTimer::singleShot(0, this, &MainWindow::checkStationGroups); });
    }
    settings_->show();
    settings_->raise();
    settings_->activateWindow();
}

// A MIDI-gombok és a gyorsbillentyűk közös műveletei (next, stop_all, play_a…c, fade_a…c, mic, cart_N, cart_stop).
QString MainWindow::focusNameForTest() const
{
    QWidget *w = QApplication::focusWidget();
    if (!w) return QStringLiteral("-");
    if (w == table_) return QStringLiteral("playlist");
    if (w == library_->searchWidget()) return QStringLiteral("keresés");
    if (w == library_->listWidget()) return QStringLiteral("hangtár-lista");
    return QString::fromLatin1(w->metaObject()->className());
}

void MainWindow::focusPane(int pane)
{
    if (pane == 0 && table_) table_->setFocus(Qt::ShortcutFocusReason);
}

void MainWindow::runControl(const QString &id)
{
    auto playerOf = [](const QString &id) { return int(id.back().toLatin1() - 'a'); };
    if (id == QLatin1String("item_edit_2")) {
        openItemEditor();
    } else if (id == QLatin1String("next")) {
        nextNow();
    } else if (id == QLatin1String("stop_all")) {
        stopAll();
    } else if (id == QLatin1String("fade_go")) {
        fadeAndGo();
    } else if (id == QLatin1String("end_after")) {
        toggleEndAfter();
    } else if (id.startsWith(QLatin1String("play_"))) {
        const int i = playerOf(id);
        if (i < 0 || i >= kPlayers || !players_[i]->isLoaded()) return;   // a nem használt C üres: nem indul
        if (players_[i]->isPlaying()) players_[i]->stop();
        else players_[i]->play();
    } else if (id.startsWith(QLatin1String("fade_"))) {
        const int i = playerOf(id);
        if (i >= 0 && i < kPlayers && players_[i]->isPlaying()) players_[i]->fadeOut(fadeMs_);
    } else if (id == QLatin1String("mic")) {
        toggleMic();
    } else if (id == QLatin1String("emergency_play")) {
        toggleEmergencyProgramme();
    } else if (id == QLatin1String("fix_auto")) {
        setFixAutoEnabled(!fixAutoEnabled(), TR("MIDI / gyorsbillentyű"));
    } else if (id == QLatin1String("view_library") || id == QLatin1String("view_played") || id == QLatin1String("view_cart")) {
        const int view = id == QLatin1String("view_library") ? 0 : id == QLatin1String("view_played") ? 1 : 2;
        showRight(view);
        if (view != 2) library_->focusList();
    } else if (id == QLatin1String("focus_search")) {
        showRight(0);
        library_->focusSearch();
    } else if (id == QLatin1String("focus_playlist")) {
        focusPane(0);
    } else if (id == QLatin1String("focus_next_pane") || id == QLatin1String("focus_prev_pane")) {
        // Körbejárás: playlist → hangtár lista → keresés (csak a hangtár nézetben).
        QVector<QWidget *> panes{table_};
        const bool libVisible = library_->isVisible();
        if (libVisible) {
            if (library_->listWidget()->isVisible()) panes << library_->listWidget();   // üres hangtárnál a lista rejtett
            if (library_->searchVisible()) panes << library_->searchWidget();
        }
        int cur = -1;
        QWidget *fw = QApplication::focusWidget();
        for (int i = 0; i < panes.size() && fw; ++i)
            if (panes[i] == fw || panes[i]->isAncestorOf(fw)) cur = i;
        const int step = id == QLatin1String("focus_next_pane") ? 1 : -1;
        const int n = panes.size();
        QWidget *to = panes[((cur < 0 ? (step > 0 ? -1 : 0) : cur) + step + n) % n];
        to->setFocus(Qt::TabFocusReason);
        say(to == table_ ? TR("Playlist") : to == library_->searchWidget() ? TR("Hangtár keresés") : TR("Hangtár"), 1500);
    } else if (id == QLatin1String("cart_stop")) {
        if (cartPanel_) cartPanel_->stopAll();
    } else if (id.startsWith(QLatin1String("cart_"))) {
        const int slot = id.mid(5).toInt() - 1;
        if (!cartPanel_ || slot < 0 || slot >= CartwallPanel::kSlots) return;
        // Üres gombra nem nyílik a hozzárendelő menü (billentyűről, MIDI-ről váratlan lenne): csak jelzés.
        if (!cartPanel_->hasCart(slot)) {
            say(TR("A cartwall %1. gombja üres.").arg(slot + 1), 4000);
            return;
        }
        cartPanel_->trigger(slot);
    }
}

// MIDI-vezérlés (Beállítások → MIDI): a megtanított gombok és faderek műveletei.
void MainWindow::setupMidi()
{
    midi_ = new MidiControl(this);
    connect(midi_, &MidiControl::buttonPressed, this, &MainWindow::runControl);
    connect(midi_, &MidiControl::faderMoved, this, [this](const QString &id, double v) {
        // A fader teteje 0 dB (a képernyőn a fader +6 dB-ig mehet); legalul −∞. A kimenet (KI) faderének teteje
        // beállításra +6 dB (Beállítások → MIDI).
        static const QHash<QString, int> strips{{QStringLiteral("vol_a"), ChannelMixer::A}, {QStringLiteral("vol_b"), ChannelMixer::B},
                                                {QStringLiteral("vol_c"), ChannelMixer::C}, {QStringLiteral("vol_vt"), ChannelMixer::Vt},
                                                {QStringLiteral("vol_cart"), ChannelMixer::Cart}, {QStringLiteral("vol_out"), ChannelMixer::Out}};
        const auto it = strips.find(id);
        if (it == strips.end() || !mixer_) return;
        const bool boost = *it == ChannelMixer::Out && QSettings().value(QStringLiteral("midi/outBoost"), false).toBool();
        const double pos = std::clamp(v, 0.0, 1.0) * ChannelMixer::posOf(boost ? ChannelMixer::kMaxDb : 0.0);
        mixer_->setDb(*it, ChannelMixer::dbOfPos(pos));
    });
    connect(midi_, &MidiControl::faderStart, this, [this](const QString &id, bool open) {
        faderStartControl(id, open, QSettings().value(QStringLiteral("midi/faderEnds"), true).toBool());
    });
}

// Fader-indítás (MIDI, keverőpult): felhúzva indul, lehúzva megáll. ends: a lehúzás befejezi az elemet (lejátszottnak számít),
// a lejátszó felszabadul, és a következő elem betöltődik; különben csak megáll a kezdőpontra (az elem marad, újra felhúzva
// elölről indul).
void MainWindow::faderStartControl(const QString &id, bool open, bool ends)
{
    if (id == QLatin1String("fstart_mic")) {           // a mikrofon fadere: felhúzva ON AIR, lehúzva ki
        setMic(open, QString());
        return;
    }
    const int i = int(id.back().toLatin1() - 'a');
    if (i < 0 || i >= kPlayers || !players_[i]->isLoaded()) return;
    if (open && !players_[i]->isPlaying()) {
        players_[i]->play();
    } else if (!open && players_[i]->isPlaying()) {
        if (ends) {
            players_[i]->pause();
            if (mode_ == Auto) stoppedByUser_ = true;   // automatában se induljon a következő magától
            onPlayerFinished(i);
        } else {
            players_[i]->stop();
        }
    }
}

void MainWindow::openSettingsPage(const QString &title)
{
    openSettings();
    if (settings_) settings_->showPage(title);
}

InfoWindow *MainWindow::infoWindow(bool create)
{
    if (!info_ && create) {
        info_ = new InfoWindow(db_, artistInfo_, this, true);   // panel (Ablakok → Infó)
        info_->setProviders([this]() -> Item {
                                // Ahol utoljára kijelöltek: a playlist sora vagy a hangtár eleme.
                                if (infoFromList_)
                                    if (const Row *r = rowById(infoRow_)) return r->item;
                                return infoFromList_ || !library_ ? Item{} : library_->currentItem();
                            },
                            [this]() -> Item {
                                // Az adásban lévő elem; ha épp semmi nem szól, a készenlétben lévő.
                                int p = onAirPlayer();
                                if (p < 0)
                                    for (int i = 0; i < kPlayers && p < 0; ++i)
                                        if (players_[i]->rowId >= 0 && rowById(players_[i]->rowId)) p = i;
                                if (p < 0) return {};
                                const Row *r = rowById(players_[p]->rowId);
                                return r ? r->item : Item{};
                            });
        connect(info_, &InfoWindow::settingsRequested, this, [this] { openSettingsPage(TR("Előadói adatok")); });
    }
    return info_;
}

// Az Infó panel (az előadó életrajza, fotója, a szám adatai): be, vagy ha látszik, ki. Fülcsoportban előtérbe hozza.
void MainWindow::toggleInfoWindow()
{
    infoWindow();
    QDockWidget *d = docks_.value(QStringLiteral("info"));
    if (!d) return;
    if (!d->isHidden() && (d->isFloating() || !d->visibleRegion().isEmpty())) {
        d->hide();
        return;
    }
    if (stack_ && stack_->currentIndex() != 0 && !d->isFloating()) showPage(0);
    d->show();
    d->raise();
}

void MainWindow::openLog()
{
    if (!logDialog_) {
        logDialog_ = new LogDialog(db_, this);
        logDialog_->setAttribute(Qt::WA_DeleteOnClose);
    }
    logDialog_->setModal(false);
    logDialog_->show();
    logDialog_->raise();
    logDialog_->activateWindow();
}

void MainWindow::about()
{
    auto *box = new QMessageBox(this);
    box->setAttribute(Qt::WA_DeleteOnClose);
    box->setModal(false);
    box->setWindowTitle(TR("Névjegy"));
    box->setIconPixmap(theme::appIcon().pixmap(64, 64));
    box->setTextFormat(Qt::RichText);
    box->setTextInteractionFlags(Qt::TextBrowserInteraction);        // a webcím és az e-mail-cím kattintható és másolható
    const QString link = QStringLiteral("<a href=\"%1\" style=\"color:%2\">%3</a>");
    const QString color = theme::amber.name();
    box->setText(
        QStringLiteral("<p><span style=\"font-size:x-large\"><b>Éter</b></span><br>%1</p>").arg(TR("rádiós playout · %1").arg(QStringLiteral(ETER_VERSION)))
        + QStringLiteral("<table cellspacing=\"0\" cellpadding=\"2\"><tr><td>%1&nbsp;&nbsp;</td><td>%2</td></tr><tr><td>%3&nbsp;&nbsp;</td><td>%4</td></tr></table>")
              .arg(TR("Weboldal:"), link.arg(QStringLiteral("https://eter.co.hu"), color, QStringLiteral("https://eter.co.hu")),
                   TR("E-mail:"), link.arg(QStringLiteral("mailto:contact@eter.co.hu"), color, QStringLiteral("contact@eter.co.hu")))
        + QStringLiteral("<p>%1</p>").arg(TR("Szabad szoftver: GNU GPL v3 vagy újabb."))
        + QStringLiteral("<p style=\"color:%1\">%2 Qt 6 (LGPL), FFmpeg (LGPL), SoundTouch (LGPL), miniaudio (MIT-0), QR Code generator (MIT), SQLite, IBM Plex (OFL).</p>")
              .arg(theme::muted.name(), TR("Felhasznált könyvtárak:")));
    box->addButton(TR("Bezárás"), QMessageBox::RejectRole);
    box->show();
}

QString MainWindow::playerViewDebug() const
{
    return QStringLiteral("látszik: %1 | %2 | gomb: %3").arg(playerLetter(shownPlayer_), strip_ ? strip_->debugText() : QString(),
                                                             nextBtn_ ? QString(nextBtn_->text()).replace('\n', ' ') : QString());
}

QString MainWindow::rowStatusDebug() const
{
    QStringList parts;
    for (const Row &r : rows_) {
        if (r.state != Row::Playing && r.state != Row::Cued) continue;
        QString chip;
        if (mixOff_.contains(r.id)) chip = QStringLiteral(" [MIX áthúzva]");
        else if (customFrom_.contains(r.id)) chip = QStringLiteral(" [MIX]");
        if (vtFrom_.contains(r.id)) chip += QStringLiteral(" [VT]");
        parts << QStringLiteral("%1: %2%3").arg(r.item.title, rowPlayerStatus(r), chip);
    }
    return parts.join(QStringLiteral(" · ")) + QStringLiteral(" || ") + (listInfo_ ? listInfo_->text() : QString())
           + QStringLiteral(" | ") + (listHint_ ? listHint_->text() : QString());
}

QString MainWindow::debugState() const
{
    static const char *names[] = {"pending", "cued", "playing", "played", "skipped", "failed"};
    QStringList parts;
    for (const Row &r : rows_)
        parts << QStringLiteral("%1=%2%3").arg(r.item.title, names[r.state], r.player >= 0 ? QString::number(r.player + 1) : QString());
    for (int i = 0; i < kPlayers; ++i)
        parts << QStringLiteral("P%1:%2@%3").arg(i + 1).arg(!players_[i]->isLoaded() ? "empty" : players_[i]->isPlaying() ? "playing" : "ready")
                     .arg(players_[i]->position() / double(eter::kRate), 0, 'f', 1);
    return parts.join("  ");
}

// ---------------------------------------------------------------- ütemező

QWidget *MainWindow::makePageWindow(QWidget *page, const QString &title, const QString &key)
{
    const bool mix = page == mixPage_;
    auto *w = new PageWindow(title, key, [this, mix] {
        if (mix && mixPage_) mixPage_->stopPreview();
        (mix ? tabMix_ : tabSched_)->setChecked(false);
    });
    w->setAttribute(Qt::WA_QuitOnClose, false);   // a főablak bezárásakor ezek miatt ne maradjon futva a program
    return w;
}

// Külön ablak kell-e: ha a főablak képernyőjének felbontása (fizikai képpontban, a nagyítástól függetlenül)
// 1920×1080-nál kisebb. ETER_PAGE_WINDOWS=1/0 felülbírálja (fejlesztéshez).
bool MainWindow::separatePageWindows() const
{
    const QString force = qEnvironmentVariable("ETER_PAGE_WINDOWS");
    if (!force.isEmpty()) return force == QLatin1String("1");
    const QScreen *s = screen();
    if (!s) return false;
    const QSize px = s->geometry().size() * s->devicePixelRatio();
    return px.width() < 1920 || px.height() < 1080;
}

int MainWindow::countdownSetting()
{
    return std::clamp(QSettings().value(QStringLiteral("ui/countdownSec"), 10).toInt(), 0, 60);
}

void MainWindow::setCountdownSecs(int secs)
{
    countdownSecs_ = std::clamp(secs, 0, 60);
    QSettings().setValue(QStringLiteral("ui/countdownSec"), countdownSecs_);
    updateCountdown();
}

bool MainWindow::hidePlayersOnPages()
{
    return QSettings().value(QStringLiteral("ui/pages/hidePlayers"), false).toBool();
}

void MainWindow::setHidePlayersOnPages(bool on)
{
    QSettings().setValue(QStringLiteral("ui/pages/hidePlayers"), on);
    if (!docksReady_ || stack_->currentIndex() == 0) return;
    // Másik oldalon állva azonnal: a lejátszó panelek elrejtése, vagy (kikapcsoláskor) visszahozása.
    const QStringList keys{QStringLiteral("player"), QStringLiteral("strip"), QStringLiteral("control"), QStringLiteral("clock"),
                           QStringLiteral("mixer")};
    for (const QString &k : keys) {
        QDockWidget *d = docks_.value(k);
        if (!d) continue;
        if (on && d->isVisible() && !d->isFloating()) {
            liveHidden_ << d;
            d->hide();
        } else if (!on && liveHidden_.removeAll(d)) {
            d->show();
        }
    }
}

void MainWindow::showPage(int page)
{
    if (page == 1 || page == 2) {
        QWidget *p = page == 1 ? static_cast<QWidget *>(schedPage_) : static_cast<QWidget *>(mixPage_);
        QWidget *w = page == 1 ? schedWindow_ : mixWindow_;
        QWidget *h = page == 1 ? schedHost_ : mixHost_;
        if (separatePageWindows()) {
            if (p->parentWidget() != w) w->layout()->addWidget(p);
            p->show();
            if (w->isMinimized()) w->showNormal();
            else w->show();
            w->raise();
            w->activateWindow();
            (page == 1 ? tabSched_ : tabMix_)->setChecked(true);
            return;
        }
        if (w->isVisible()) w->hide();
        if (p->parentWidget() != h) h->layout()->addWidget(p);
        p->show();
    }
    // Az Adás oldalán a dokkolt panelek töltik ki az ablakot; a többi oldalon középen az oldal, és az Adás saját
    // panelei (playlist, hangtár, cartwall, kérések) addig rejtve – a lebegő (önálló) ablakok maradnak.
    const bool wasLive = stack_->currentIndex() == 0 && central_ && !central_->isVisible();
    bool refit = false;
    if (docksReady_) {
        if (page == 0) {
            if (central_) central_->hide();
            const QList<QDockWidget *> back = liveHidden_;
            for (QDockWidget *d : back) d->show();
            liveHidden_.clear();
            // A panelek méretei pontosan úgy, ahogy az Adás oldalról kilépéskor voltak: a középső terület rejtésekor
            // a Qt a felső sor (lejátszó) magasságát a szabad helyhez igazítaná, és a lejátszó megnőne.
            if (!liveState_.isEmpty()) restoreDocks(liveState_, 1);
            for (QDockWidget *d : back)                       // amit közben kapcsoltak be, arról a mentett állapot még nem tud
                if (d->isHidden()) d->show();
            // Ha közben más lett az ablak mérete, a felhasználó által hagyott elrendezésből igazodik az új mérethez.
            if (docking_ && !maxDock_ && !liveState_.isEmpty()) {
                const bool had = !liveRef_.isEmpty();
                dockRef_ = had ? liveRef_ : liveSize_ != size() ? liveState_ : QByteArray();
                dockRefSize_ = had ? liveRefSize_ : liveSize_;
                dockRefVisible_ = liveVisibleDocks();
                if (!dockRef_.isEmpty() && liveSize_ != size()) refit = true;
            }
            liveState_.clear();
        } else {
            if (wasLive || liveState_.isEmpty()) {
                liveRef_ = dockRef_;
                liveRefSize_ = dockRefSize_;
                liveState_ = saveState(1);
                liveSize_ = size();
            }
            QStringList keys{QStringLiteral("playlist"), QStringLiteral("library"), QStringLiteral("cart"), QStringLiteral("requests"),
                             QStringLiteral("info"), QStringLiteral("notes"), QStringLiteral("remotemic")};
            if (hidePlayersOnPages())
                keys << QStringLiteral("player") << QStringLiteral("strip") << QStringLiteral("control") << QStringLiteral("clock")
                     << QStringLiteral("mixer");
            for (const QString &k : std::as_const(keys))
                if (QDockWidget *d = docks_.value(k); d && d->isVisible() && !d->isFloating()) {
                    liveHidden_ << d;
                    d->hide();
                }
            if (central_) central_->show();
        }
    }
    stack_->setCurrentIndex(page);
    if (refit) refitDocks();
    tabLive_->setChecked(page == 0);
    tabPl_->setChecked(page == 3);
    tabEvents_->setChecked(page == 4);
    tabMixdown_->setChecked(page == 5);
    tabStream_->setChecked(page == 6);
    if (tabAds_) tabAds_->setChecked(page == 7);
    tabSystem_->setChecked(page == 8);
    tabProd_->setChecked(page == 9);
    tabLog_->setChecked(page == 1 || page == 3);
    logBar_->setVisible(page == 1 || page == 3);
    if ((page == 1 || page == 3) && page != lastLogPage_) {
        lastLogPage_ = page;
        QSettings().setValue(QStringLiteral("ui/lastLogPage"), page);
    }
    fitTabs();                                       // a kiválasztott lap füle mindig látsszon
    if (page == 7 && adsPage_) adsPage_->reload();
    if (page != 5 && mixdownPage_) mixdownPage_->stopPreview();
    // A főablakba ágyazott oldal füle csak akkor jelölt, ha az látszik; külön ablaknál az ablak nyitottsága számít.
    if (!schedWindow_->isVisible()) tabSched_->setChecked(page == 1);
    if (!mixWindow_->isVisible()) tabMix_->setChecked(page == 2);
    if (page != 2 && mixPage_ && mixPage_->parentWidget() == mixHost_) mixPage_->stopPreview();
}

MainWindow::Row MainWindow::makeRow(const Entry &e) const
{
    Row row;
    row.id = e.id;
    row.playlistId = e.playlistId;
    row.playlistKey = e.playlistKey;
    row.item = e.item;
    row.frames = e.item.durationMs * eter::kRate / 1000;
    row.scheduled = e.source == "scheduler";
    row.timed = timedEntries_.value(e.id, 0);
    row.groupId = e.groupId;
    row.groupName = e.groupName;
    row.overlay = e.overlay;
    row.overlayOffsetMs = e.overlayOffsetMs;
    row.overlayDuckDb = e.overlayDuckDb;
    row.note = e.note;
    row.trans = e.trans;
    row.parked = e.parked;
    row.lock = e.locked;
    row.lockInfo = e.lockInfo;
    row.rot = e.rot;
    protectRow(row);
    if (e.fixedStartS >= 0) {
        row.fixedRaw = eter::keyStart(e.playlistKey).addSecs(e.fixedStartS);
        applyHardTime(row);
    }
    return row;
}

// Generálás után: a memóriabeli sorok összefésülése az adatbázissal.
void MainWindow::syncRowsFromDb()
{
    loadHardTime();
    loadHourLocks();
    QHash<int, Row> old;
    QVector<Row> merged;
    for (const Row &r : rows_) {
        if (r.state == Row::Pending || r.state == Row::Cued) old.insert(r.id, r);
        else merged.push_back(r);            // lejátszott, kihagyott és szóló sorok maradnak elöl
    }
    for (const Entry &e : db_->pendingEntries()) {
        if (old.contains(e.id) && old[e.id].state == Row::Pending) {
            merged.push_back(makeRow(e));    // a várakozó sor mindenestül az adatbázisból: elem, blokk, átmenet, fix idő
        } else if (old.contains(e.id)) {
            Row r = old[e.id];
            r.playlistId = e.playlistId;
            r.playlistKey = e.playlistKey;
            r.note = e.note;                 // a jegyzet máshol (másik gépen, távoli szerkesztőben) is változhatott
            r.trans = e.trans;
            r.lock = e.locked;
            r.lockInfo = e.lockInfo;
            merged.push_back(r);
        } else {
            merged.push_back(makeRow(e));
        }
    }
    rows_ = merged;                          // a törölt sorok lejátszóit a reconcile() üríti ki
}

// Frissítés gomb: a várakozó sorok újraolvasása az adatbázisból (a lejátszók és a már lejátszott sorok érintetlenek).
void MainWindow::refreshPlaylistFromDb()
{
    syncRowsFromDb();
    reconcile();
    refreshTable();
    say(TR("A playlist frissítve."), 3000);
}

// Automata üzemmódban: fix időpontok betartása és az elmúlt óra maradékának elhagyása.
void MainWindow::applySchedule()
{
    if (mode_ != Auto || programHold()) return;          // védett műsor közben a fix pontok megvárják a végét
    const QDateTime now = eter::now();
    const int nowKey = Scheduler::keyOf(now);
    const int first = firstMovable();
    bool changed = false;

    auto skip = [&](Row &row) {
        if (row.state == Row::Cued && row.player >= 0) players_[row.player]->eject();
        row.state = Row::Skipped;
        row.player = -1;
        db_->setEntryStatus(row.id, "skipped");
        changed = true;
    };
    // A [first, end) szakaszból a megadott sorok kihagyva előre kerülnek, `lead` (ha van) közvetlenül utánuk.
    // A `lead` sweepere (közvetlenül előtte álló ráfektetése) vele marad, és vele szól.
    auto regroup = [&](int end, int leadId, auto shouldSkip) {
        QVector<Row> skipped, kept, leadOverlays;
        Row lead;
        bool hasLead = false;
        const int li = leadId >= 0 ? indexOfRow(leadId) : -1;
        const QVector<int> own = li >= 0 ? overlaysOf(li) : QVector<int>();
        for (int i = first; i < end; ++i) {
            Row row = rows_[i];
            if (row.id == leadId) { lead = row; hasLead = true; }
            else if (own.contains(row.id)) leadOverlays.push_back(row);
            else if (shouldSkip(row)) { skip(row); skipped.push_back(row); }
            else kept.push_back(row);
        }
        int at = first;
        for (const Row &r : skipped) rows_[at++] = r;
        for (const Row &r : leadOverlays) rows_[at++] = r;
        if (hasLead) rows_[at++] = lead;
        for (const Row &r : kept) rows_[at++] = r;
    };

    // 1. Esedékes fix idejű elem: a sor elejére kerül, az előtte álló ütemezett elemek kimaradnak.
    int fixedIndex = -1;
    for (int i = first; i < rows_.size(); ++i) {
        const Row &r = rows_[i];
        if (r.fixedAt.isValid() && r.fixedAt <= now && r.fixedAt.secsTo(now) < 120) { fixedIndex = i; break; }
    }
    int fixedId = -1;
    if (fixedIndex >= 0) {
        fixedId = rows_[fixedIndex].id;
        if (fixedIndex > first) {
            // Ami nem maradhat ki (reklám, „soha nem marad ki” elem), és minden kézzel betett sor a fix pont (és a blokkja) után szól.
            const QSet<int> adGroups = adGroupIds();
            auto out = [&](const Row &r) { return r.scheduled && !(r.live() && adProtected(r, adGroups)); };
            QVector<int> kept;
            for (int i = first; i < fixedIndex; ++i)
                if (!out(rows_[i])) kept << rows_[i].id;
            regroup(fixedIndex + 1, fixedId, out);
            for (int o : overlaysOf(fixedIndex)) kept.removeAll(o);          // a fix elem sweepere előtte marad
            if (rows_[indexOfRow(fixedId)].groupId || (indexOfRow(fixedId) + kept.size() + 1 < rows_.size() && rows_[indexOfRow(fixedId) + kept.size() + 1].overlay))
                moveRowsAfterFix(kept, fixedId);
            changed = true;
        }
    }

    // 2. Óraváltás: ha az új órának már van ütemezett anyaga, az előző órák maradéka kimarad. Az időzített vagy kézzel
    //    fixált sor is, ha a fix időpontja egy előző órában már 10 percnél régebben elmúlt (elkésett, értelmét vesztette).
    auto staleFixed = [&](const Row &r) {
        return !r.scheduled && !r.overlay && !r.programId && r.fixedAt.isValid() && r.fixedAt.secsTo(now) > 600 && Scheduler::keyOf(r.fixedAt) < nowKey;
    };
    bool currentHourReady = false;
    for (int i = first; i < rows_.size(); ++i)
        if (rows_[i].scheduled && rows_[i].playlistKey == nowKey) { currentHourReady = true; break; }
    if (currentHourReady) {
        int end = firstMovable();
        bool any = false;
        const QSet<int> adGroups = adGroupIds();             // „Reklám nem marad ki”: az óraváltáskor sem
        while (end < rows_.size() && rows_[end].playlistKey < nowKey) {
            any = any || (((rows_[end].scheduled && !adProtected(rows_[end], adGroups)) || staleFixed(rows_[end])) && rows_[end].id != fixedId);
            ++end;
        }
        if (any) regroup(end, -1, [&](const Row &r) { return ((r.scheduled && !adProtected(r, adGroups)) || staleFixed(r)) && r.id != fixedId; });
    }

    if (changed) {
        trimHistory();
        persistOrder();
        reconcile();
        refreshTable();
    }

    // 3. A fix elem indítása: kiúsztatja, ami szól. („Megvárja" beállításnál a következő váltáskor indul; az „Azonnal
    // indul” időzített esemény mindig kiúsztat.) Ami szól, ha maga is fix vagy időzített elem ugyanerre (vagy későbbi)
    // időre, azt nem vágja le: egy blokk, egymás után szólnak (az időzített esemény, utána az óra fix eleje).
    if (fixedId >= 0) {
        const Row *fixed = rowById(fixedId);
        const int onAir = onAirPlayer();
        bool fade = fixed && (fixed->timed == 2 || fixFades(*fixed));
        if (fixed && onAir >= 0)
            if (const Row *air = rowById(players_[onAir]->rowId))
            {
                if (air->trans.filler) fade = fixed != nullptr;      // a töltelék a soft pontnál is kiúszik
                if (air->fixedAt.isValid() && air->fixedAt >= fixed->fixedAt.addSecs(-1)) fade = false;
            }
        if (fade && fixed->state == Row::Cued && onAir >= 0 && standbyPlayer() == fixed->player)
            startStandby(onAir, fixed->trans.in == QLatin1String("cut") ? 500 : fadeMs_);
    }
    // Ha a fix elemre vártunk (előtte elfogyott a műsor), és már legfeljebb „hard_early_s” mp van hátra, most indul.
    if (fixedId < 0 && waitingForFixed_ && !emergencyPlaying() && onAirPlayer() < 0 && standbyPlayer() >= 0 && !standbyIsEarlyFixed()) {
        waitingForFixed_ = false;
        statusBar()->clearMessage();
        startStandby(-1, 0);
    }
    if (fixedId >= 0 && (waitingForFixed_ || emergencyPlaying()) && onAirPlayer() < 0) {
        const Row *fixed = rowById(fixedId);
        if (fixed && fixed->state == Row::Cued && standbyPlayer() == fixed->player) {
            waitingForFixed_ = false;
            statusBar()->clearMessage();
            startStandby(-1, 0);
        }
    }
}

// Napi generálás: esedékes-e. Az utolsó futás a „generate_last” beállításban („HH:mm|időpont”); a mód vagy az idő átállítása
// után a számítás újrakezdődik, így a már elmúlt mai időpont nem indul el azonnal.
void MainWindow::checkDailyGenerate(const QDateTime &now)
{
    if (playoutHeld_ || !dailyQueue_.isEmpty()) return;
    const QString key = QStringLiteral("generate_last");
    const QString last = db_->setting(key);
    if (!Scheduler::dailyMode(db_) || db_->setting("auto_generate", "1") != "1") {
        if (!last.isEmpty()) db_->setSetting(key, QString());
        return;
    }
    const QTime at = Scheduler::dailyAt(db_);
    const QString mark = at.toString("HH:mm") + QLatin1Char('|');
    if (!last.startsWith(mark)) {
        db_->setSetting(key, mark + QString::number(now.toSecsSinceEpoch()));
        return;
    }
    QDateTime due = eter::at(now.date(), at);
    if (due > now) due = eter::at(now.date().addDays(-1), at);           // a gép akkor nem ment: most pótolja
    if (last.mid(mark.size()).toLongLong() >= due.toSecsSinceEpoch()) return;
    const int days = Scheduler::dailyDays(db_);
    const QDateTime end = eter::dayStart(due.date().addDays(days + 1)), thisHour = eter::hourStart(now);
    for (QDateTime h = eter::dayStart(due.date().addDays(1)); h < end; h = h.addSecs(3600))
        if (h >= thisHour) dailyQueue_ << h;
    dailyTotal_ = {};
    if (dailyQueue_.isEmpty()) db_->setSetting(key, mark + QString::number(now.toSecsSinceEpoch()));
}

void MainWindow::stepDailyGenerate(const QDateTime &now)
{
    if (dailyQueue_.isEmpty()) return;
    if (playoutHeld_ || !Scheduler::dailyMode(db_) || db_->setting("auto_generate", "1") != "1") {
        dailyQueue_.clear();
        return;
    }
    // A szóló elem végén nem dolgozik: a következő pontosan induljon.
    if (const int p = onAirPlayer(); p >= 0 && !players_[p]->isStream()
        && players_[p]->playEnd() - players_[p]->position() < 15 * eter::kRate)
        return;
    for (const Row &r : std::as_const(rows_))                            // közeli fix pont előtt sem
        if (r.live() && r.fixedAt.isValid() && std::llabs(now.secsTo(r.fixedAt)) < 15) return;
    const int n = int(std::min<qsizetype>(6, dailyQueue_.size()));
    const GenerateResult r = scheduler_.generateHours(dailyQueue_.mid(0, n), now, false);
    dailyQueue_.remove(0, n);
    dailyTotal_.hours += r.hours;
    dailyTotal_.entries += r.entries;
    dailyTotal_.alreadyDone += r.alreadyDone;
    dailyTotal_.noClock += r.noClock;
    dailyTotal_.empty += r.empty;
    if (!dailyQueue_.isEmpty()) return;
    db_->setSetting("generate_last", Scheduler::dailyAt(db_).toString("HH:mm") + QLatin1Char('|') + QString::number(now.toSecsSinceEpoch()));
    elog::info(QStringLiteral("Ütemező"), QStringLiteral("napi generálás (%1, %2 nap): %3 új óra (%4 elem), %5 már kész, %6 séma nélkül%7")
                                              .arg(Scheduler::dailyAt(db_).toString("HH:mm")).arg(Scheduler::dailyDays(db_)).arg(dailyTotal_.hours)
                                              .arg(dailyTotal_.entries).arg(dailyTotal_.alreadyDone).arg(dailyTotal_.noClock)
                                              .arg(dailyTotal_.empty ? QStringLiteral(", %1 hely üres maradt").arg(dailyTotal_.empty) : QString()));
    if (dailyTotal_.entries <= 0) return;
    versionsDue_ = true;                                   // a percenkénti ellenőrzés jegyzi fel
    syncRowsFromDb();
    reconcile();
    refreshTable();
    say(TR("Napi generálás kész: %1 órára %2 új elem került a playlistbe.").arg(dailyTotal_.hours).arg(dailyTotal_.entries), 12000);
}

// Percenként: a hiányzó órák playlistjének elkészítése előre.
void MainWindow::autoGenerate()
{
    const QDateTime now = eter::now();
    stepDailyGenerate(now);
    const int minute = now.time().hour() * 60 + now.time().minute();
    if (minute == lastGenerateMinute_) return;
    lastGenerateMinute_ = minute;
    const bool on = db_->setting("auto_generate", "1") == "1";
    const bool hasGrid = db_->hasWeekGrid();
    const bool extOn = ext_.enabled();
    schedStatus_->setText(!hasGrid && !extOn ? TR("Ütemező: nincs beállítva")
                          : on && Scheduler::dailyMode(db_) ? TR("Ütemező: naponta %1").arg(Scheduler::dailyAt(db_).toString("HH:mm"))
                          : on ? TR("Ütemező: automatikus") : TR("Ütemező: kézi generálás"));
    // Óránként egy sor a naplóba: ha a lista elfogy, ebből látszik, miért nem készült új óra.
    const int hourKey = Scheduler::keyOf(now);
    const bool logNow = hourKey != lastGenerateLogHour_;
    lastGenerateLogHour_ = hourKey;
    if (!on || (!hasGrid && !extOn)) {
        if (logNow)
            elog::info(QStringLiteral("Ütemező"), !hasGrid ? QStringLiteral("automatikus generálás: a heti rács üres")
                                                           : QStringLiteral("automatikus generálás kikapcsolva"));
        updateExtStatus();
        return;
    }
    checkDailyGenerate(now);
    // Napi generálásnál itt csak a folyó és a következő óra: a lista akkor se fogyjon el, ha a napi futás elmaradt.
    const int hours = Scheduler::dailyMode(db_) ? 2 : Scheduler::aheadHours(db_, now);
    // Külső playlistek: a már elkészült jövőbeli órák frissítése, ha a fájljuk megváltozott vagy megérkezett.
    const int refreshed = extOn ? ext_.refresh(now, Scheduler::aheadHours(db_, now)) : 0;
    GenerateResult r = scheduler_.generate(now, hours, false);
    // A lista hossza szerint is: ha a hátralévő elemek kevesebb ideig szólnak, mint az „Előre” órák (például az
    // Asszisztált módban a lejátszás az óra elé szaladt: rövidített átmenetek, léptetés), a lista utolsó órája
    // utáni órák is elkészülnek, hogy a lista ne fogyjon el.
    int topUp = 0;
    if (topUpBlockedHour_ != hourKey) {
        const qint64 need = qint64(hours) * 3600 * 1000;
        QDateTime next = eter::hourStart(now).addSecs(qint64(hours) * 3600);
        for (int round = 0; round < 3; ++round) {
            qint64 remain = 0;
            int lastKey = 0;
            for (const Entry &e : db_->pendingEntries()) {
                if (!e.overlay) remain += e.item.airMs();
                lastKey = std::max(lastKey, e.playlistKey);
            }
            if (remain >= need) break;
            if (lastKey) {
                const QDateTime after = eter::keyStart(lastKey).addSecs(3600);
                if (after > next) next = after;
            }
            // Annyi még el nem készült óra, amennyi a hiányzó időhöz kell; a séma nélküli és a már kész (például
            // már lejátszott) órák kimaradnak.
            const int missing = std::clamp(int((need - remain + 3599999) / 3600000), 1, 48);
            QVector<QDateTime> list;
            const QVector<ExtFile> extFiles = extOn ? ext_.scan() : QVector<ExtFile>{};
            for (int i = 0; i < 72 && list.size() < missing; ++i, next = next.addSecs(3600)) {
                if (!db_->clockAt(next) && !ext_.fileFor(next, extFiles)) continue;
                if (db_->reservedHours(next.date()).contains(eter::slotOf(next))) continue;
                if (db_->lockedHours(next.date()).contains(eter::slotOf(next))) continue;
                const int pl = db_->playlistFor(next);
                if (db_->playlistGenerated(pl) && db_->playlistEntryCount(pl) > 0) continue;
                list << next;
            }
            const GenerateResult more = list.isEmpty() ? GenerateResult{} : scheduler_.generateHours(list, now, false);
            r.hours += more.hours;
            r.entries += more.entries;
            r.empty += more.empty;
            r.external += more.external;
            r.fallback += more.fallback;
            topUp += more.hours;
            if (more.entries == 0) {
                topUpBlockedHour_ = hourKey;   // nem jutott elem: ebben az órában nem próbálja újra percenként
                break;
            }
        }
    }
    if (r.entries > 0) versionsDue_ = true;
    if (logNow || r.entries > 0)
        elog::info(QStringLiteral("Ütemező"),
                   QStringLiteral("automatikus generálás, előre %1 óra: %2 új óra (%3 elem), %4 már kész, %5 séma nélkül%6%7%8%9")
                       .arg(hours).arg(r.hours).arg(r.entries).arg(r.alreadyDone).arg(r.noClock)
                       .arg(r.external || r.fallback ? QStringLiteral(", külső playlist: %1 óra, tartalék: %2").arg(r.external).arg(r.fallback) : QString())
                       .arg(topUp ? QStringLiteral(", ebből %1 óra a lista hossza miatt").arg(topUp) : QString())
                       .arg(r.refilled ? QStringLiteral(", %1 kiürített óra újra").arg(r.refilled) : QString())
                       .arg(r.empty ? QStringLiteral(", %1 hely üres maradt").arg(r.empty) : QString()));
    if (r.entries > 0 || refreshed > 0) {
        syncRowsFromDb();
        reconcile();
        refreshTable();
        if (r.entries > 0) say(TR("Ütemező: %1 órára %2 új elem került a playlistbe.").arg(r.hours).arg(r.entries));
    }
    if (versionsDue_) {
        versionsDue_ = false;
        noteFirstVersions();
    }
    ext_.takeReports();
    updateExtStatus();
}

// Az állapotsor jelzése: a legutóbb beolvasott óra, vagy narancsban a hiányzó (tartalékból készült) óra.
void MainWindow::updateExtStatus()
{
    if (!extStatus_) return;
    if (!ext_.enabled()) {
        extStatus_->hide();
        return;
    }
    const int nowKey = Scheduler::keyOf(eter::now());
    QMap<int, const ExtReport *> last;
    for (const ExtReport &r : ext_.recent()) last.insert(r.key, &r);
    int loaded = 0, missing = 0;
    QStringList tip;
    for (auto it = last.cbegin(); it != last.cend(); ++it) {
        const ExtReport &r = **it;
        const QString hh = eter::keyHourName(r.key);
        if (r.fallback || !r.error.isEmpty()) {
            if (it.key() >= nowKey && !missing) missing = it.key();
            tip << QStringLiteral("%1 · %2").arg(hh, r.error);
        } else {
            if (it.key() >= nowKey) loaded = std::max(loaded, it.key());
            tip << QStringLiteral("%1 · %2 · %3").arg(hh, r.file, TR("%1 elem").arg(r.total - r.missing))
                       + (r.missing ? TR(", %1 hiányzik").arg(r.missing) : QString()) + r.checkText();
        }
    }
    if (!loaded)
        for (int k : last.keys())
            if (k <= nowKey && !last[k]->fallback && last[k]->error.isEmpty()) loaded = k;
    QString text;
    if (missing)
        text = TR("Külső playlist: %1:00 hiányzik → tartalék").arg(missing % 100, 2, 10, QLatin1Char('0'));
    else if (loaded)
        text = TR("Külső playlist: %1:00 betöltve").arg(loaded % 100, 2, 10, QLatin1Char('0'));
    else
        text = TR("Külső playlist: figyeli a mappát");
    extStatus_->setText(text);
    extStatus_->setStyleSheet(missing ? QStringLiteral("QToolButton { color: %1; }").arg(theme::hex("#f5a524")) : QString());
    theme::rawCss(extStatus_);
    extStatus_->setToolTip((tip.mid(std::max<qsizetype>(0, tip.size() - 12))).join(QLatin1Char('\n')) +
                           QStringLiteral("\n\n") + TR("Kattintás: Beállítások → Külső playlistek"));
    extStatus_->show();
}

bool MainWindow::eventFilter(QObject *obj, QEvent *ev)
{
    // Az Óra panel: széles panelen az állomásazonosító az óra mellett, keskenyen alatta.
    if (obj == clockPanel_ && ev->type() == QEvent::Resize && clockTop_) {
        const auto dir = clockPanel_->width() >= 380 ? QBoxLayout::LeftToRight : QBoxLayout::TopToBottom;
        if (clockTop_->direction() != dir) clockTop_->setDirection(dir);
    }
    if (stationName_ && obj == stationName_ && ev->type() == QEvent::MouseButtonDblClick) {
        QTimer::singleShot(0, this, [this] { openSettingsPage(TR("Állomások")); });
        return true;
    }
    // A fülsor mérete vagy tartalma változott (fülek, STREAM jelző, profil): a kapcsolók vagy a menügomb.
    if (tabsLayout_ && obj == tabsLayout_->parentWidget() && (ev->type() == QEvent::Resize || ev->type() == QEvent::LayoutRequest))
        queueFit();
    // Súgó-szövegek (tooltip) kikapcsolva: minden tooltip-esemény elnyelődik (Beállítások → Megjelenés).
    if (ev->type() == QEvent::ToolTip && !tooltipsOn_) return true;
    // A playlisthez nyúltak (görgetés, kattintás, húzás, billentyű): az elgörgetett lista ettől számítva tér vissza a szóló elemhez.
    switch (ev->type()) {
    case QEvent::Wheel: case QEvent::MouseButtonPress: case QEvent::MouseButtonRelease: case QEvent::MouseMove: case QEvent::KeyPress:
    case QEvent::DragMove: case QEvent::TouchUpdate:
        if (auto *w = qobject_cast<QWidget *>(obj); w && table_ && (w == table_ || table_->isAncestorOf(w))) listTouched_.start();
        break;
    default: break;
    }
    // Itt a panelek még a régi méretűek (a Qt az átméretezést csak ezután osztja el).
    if (obj == this && ev->type() == QEvent::Resize) windowResizing(static_cast<QResizeEvent *>(ev)->oldSize());
    if (obj == this && ev->type() == QEvent::MouseButtonPress) forgetDockRef();   // az ablak maga csak az elválasztókat kapja: a felhasználó méretez
    if (obj == this && ev->type() == QEvent::Resize && presenter_ && presenter_->isVisible()) presenter_->setGeometry(rect());
    // Zárolt műsorvezetői nézetben a gyorsbillentyűk nem működnek (beállítások, playlist), csak a nézetváltás és a mikrofon.
    if (ev->type() == QEvent::Shortcut && presenterMode() && PresenterView::locked()) {
        const QKeySequence k = static_cast<QShortcutEvent *>(ev)->key();
        auto is = [&k](QAction *a) { return a && a->shortcuts().contains(k); };
        if (!is(presenterAction_) && !is(emergencyAction_)) return true;
    }
    // A kijelölési sáv a panel szélességéhez igazodik (keskeny dokkban a ritkábbak a „Több” menübe kerülnek).
    if (obj == selBar_ && ev->type() == QEvent::Resize && selBar_->isVisible() && selBar_->parentWidget() && selBar_->parentWidget()->width() != selBarWidth_)
        QTimer::singleShot(0, this, [this] { updateSelectionBar(selectedRowIds()); });
    // A Mikrofon billentyűje előbbre való a menük gyorsbillentyűinél (ha a felhasználó ugyanazt választotta).
    if (ev->type() == QEvent::ShortcutOverride && micKeyMatches(static_cast<QKeyEvent *>(ev))) {
        ev->accept();
        return true;
    }
    if ((ev->type() == QEvent::KeyPress || ev->type() == QEvent::KeyRelease)
        && micKeyEvent(static_cast<QKeyEvent *>(ev), ev->type() == QEvent::KeyPress))
        return true;
    if (ev->type() == QEvent::KeyPress) {
        auto *k = static_cast<QKeyEvent *>(ev);
        // A Következő egyedülálló jobb oldali módosítóra (alap: jobb Ctrl); más billentyűnél a menüpont gyorsbillentyűje.
        static const QString kNext = QStringLiteral("next");
        const QString nextKey = Shortcuts::instance().key(kNext);
        if (!k->isAutoRepeat() && Shortcuts::isSolo(nextKey) && Shortcuts::matches(k, nextKey)
            && !(k->modifiers() & (nextKey == QLatin1String("RightShift") ? (Qt::ControlModifier | Qt::AltModifier | Qt::MetaModifier)
                                   : nextKey == QLatin1String("RightAlt") ? (Qt::ShiftModifier | Qt::ControlModifier | Qt::MetaModifier)
                                                                          : (Qt::ShiftModifier | Qt::AltModifier | Qt::MetaModifier)))) {
            // Csak a főablakban (és a belőle kiemelt paneleken), nem a párbeszédablakokban.
            QWidget *active = QApplication::activeWindow();
            bool ours = active == this;
            for (QWidget *w = active; !ours && w; w = w->parentWidget())
                if (qobject_cast<QDialog *>(w)) break;
                else if (w == this) ours = true;
            if (ours && !QApplication::activePopupWidget() && !QApplication::activeModalWidget()) {
                if (!Access::allow(Access::Play, TR("Következő"))) return true;
                next();
                return true;
            }
        }
    }
    return QMainWindow::eventFilter(obj, ev);
}

// „Beolvasás most” (Beállítások → Külső playlistek): a megváltozott órák frissítése és a hiányzók elkészítése.
QVector<ExtReport> MainWindow::runExternalNow()
{
    const QDateTime now = eter::now();
    const int hours = Scheduler::aheadHours(db_, now);
    ext_.takeReports();
    const int refreshed = ext_.refresh(now, hours);
    const GenerateResult r = scheduler_.generate(now, hours, false);
    if (r.entries > 0 || refreshed > 0) {
        syncRowsFromDb();
        reconcile();
        refreshTable();
    }
    const QVector<ExtReport> reports = ext_.takeReports();
    updateExtStatus();
    return reports;
}

QVector<ExtReport> MainWindow::importExternalFile(const QString &path, QString *error)
{
    ext_.takeReports();
    const int hours = ext_.importFile(path, eter::now(), error);
    if (hours > 0) {
        syncRowsFromDb();
        reconcile();
        refreshTable();
    }
    const QVector<ExtReport> reports = ext_.takeReports();
    updateExtStatus();
    return reports;
}

void MainWindow::showExternalReport(QWidget *parent, const QVector<ExtReport> &reports)
{
    auto *dlg = new QDialog(parent);
    dlg->setAttribute(Qt::WA_DeleteOnClose);
    dlg->setObjectName("externalReport");
    dlg->setWindowTitle(TR("Külső playlistek beolvasása"));
    dlg->setMinimumWidth(640);
    auto *v = new QVBoxLayout(dlg);
    v->setContentsMargins(18, 16, 18, 14);
    v->setSpacing(10);
    QStringList rows, missing;
    for (const ExtReport &r : reports) {
        const QString hh = eter::keyHourName(r.key);
        QString text;
        if (r.fallback) {
            text = r.error;
        } else if (!r.error.isEmpty() && r.total == r.missing) {
            text = TR("nem olvasható be: %1").arg(r.error);
        } else {
            QStringList parts{TR("%1 elem").arg(r.total - r.missing)};
            if (r.fromLibrary) parts << TR("%1 a hangtárból").arg(r.fromLibrary);
            if (r.added) parts << TR("%1 új (beolvasva, elemzés folyamatban)").arg(r.added);
            if (r.missing) parts << TR("%1 hiányzó fájl kimaradt").arg(r.missing);
            text = parts.join(QStringLiteral(", "));
        }
        const bool warn = r.fallback || r.missing || !r.error.isEmpty();
        rows << QStringLiteral("<tr><td style='padding-right:14px; font-family:monospace'>%1</td><td style='padding-right:14px'>%2</td>"
                               "<td style='color:%3'>%4</td></tr>")
                    .arg(r.file.toHtmlEscaped(), hh, warn ? theme::hex("#f5a524") : theme::hex("#e8eaed"), text.toHtmlEscaped());
        missing += r.missingPaths;
    }
    auto *summary = new QLabel(rows.isEmpty() ? TR("Nincs teendő: minden óra naprakész, vagy nincs illeszkedő fájl a mappában.")
                                              : QStringLiteral("<table>%1</table>").arg(rows.join(QString())));
    summary->setWordWrap(true);
    summary->setTextInteractionFlags(Qt::TextSelectableByMouse);
    v->addWidget(summary);
    if (!missing.isEmpty()) {
        auto *head = new QLabel(TR("%1 fájl nem található, kimaradt:").arg(missing.size()));
        head->setStyleSheet(QStringLiteral("QLabel { color: %1; font-weight: 600; }").arg(theme::hex("#f5a524")));
        theme::rawCss(head);
        v->addWidget(head);
        auto *list = new QPlainTextEdit(missing.join(QLatin1Char('\n')));
        list->setReadOnly(true);
        list->setMaximumHeight(140);
        v->addWidget(list);
    }
    auto *buttons = new QHBoxLayout;
    buttons->addStretch(1);
    auto *ok = new QPushButton(TR("Rendben"));
    ok->setProperty("accent", true);
    ok->setDefault(true);
    buttons->addWidget(ok);
    v->addLayout(buttons);
    connect(ok, &QPushButton::clicked, dlg, &QDialog::accept);
    dlg->show();
}

// A lejátszott és kihagyott sorokból csak a legutóbbi néhány marad a listában; a többit a napló őrzi.
void MainWindow::trimHistory()
{
    const int keep = keepPlayed_;
    int done = 0;
    for (const Row &r : rows_)
        if (r.state == Row::Played || r.state == Row::Skipped || r.state == Row::Failed) ++done;
    for (int i = 0; i < rows_.size() && done > keep;) {
        const Row::State s = rows_[i].state;
        if (s == Row::Played || s == Row::Skipped || s == Row::Failed) {
            { dropTimedEntry(rows_[i].id); db_->deleteEntry(rows_[i].id); }
            rows_.remove(i);
            --done;
        } else {
            ++i;
        }
    }
}

// ------------------------------------------------------- távoli szerkesztés

void MainWindow::configureRemote()
{
    QSettings s;
    const bool enabled = s.value("remote/enabled", false).toBool();
    const quint16 port = quint16(s.value("remote/port", remote::kDefaultPort).toUInt());
    const QVector<remote::User> users = remote::loadUsers();
    remoteError_.clear();
    remoteLiveUsers_ = false;
    for (const remote::User &u : users) remoteLiveUsers_ = remoteLiveUsers_ || (enabled && u.perms.contains(QStringLiteral("live")));
    if (remoteCtl_) emit remoteCtl_->statusChanged();        // a „Távoli élő” gomb láthatósága
    if (!enabled || users.isEmpty()) {
        if (remote_) remote_->stop();
        return;
    }
    if (!remote_) {
        remote_ = new remote::Server(this);
        setupRemoteSync();
        connect(remote_, &remote::Server::authenticated, this, [this](remote::Connection *c) {
            if (c->role == QLatin1String("onair")) {
                // A tartalék vette át az adást, és most újra elérte ezt a gépet.
                say(TR("A TARTALÉK PLAYOUT VAN ADÁSBAN (%1). Itt ne indíts adást: a tartalékon a Visszaadás gomb adja vissza.").arg(c->peer()), 0);
                auto *box = new QMessageBox(QMessageBox::Warning, TR("Tartalék playout adásban"),
                                            TR("A tartalék playout (%1) vette át az adást, amíg ez a gép nem volt elérhető.\n\n"
                                               "Itt ne indíts adást. Ha ez a gép újra rendben van, a tartalékon a „Visszaadás” gombbal "
                                               "kerül ide vissza az adás, pontosan onnan, ahol a tartalék tart.").arg(c->peer()),
                                            QMessageBox::Ok, this);
                box->setAttribute(Qt::WA_DeleteOnClose);
                box->setModal(false);
                box->show();
                c->send(remoteState());
                return;
            }
            if (c->role == QLatin1String("backup")) {
                say(TR("Tartalék playout csatlakozott: %1").arg(c->peer()), 8000);
                {
                    QByteArray blob;
                    const QJsonObject snap = remoteSnapshot(&blob);
                    sendPrefs(c);                        // a beállítások előbb: a másolás indulásakor már érvényben vannak
                    c->send(snap, blob);
                }
                c->send(remoteState());
                return;
            }
            if (c->role == QLatin1String("sender")) {
                QJsonArray cats;
                for (const Category &cat : db_->itemCategories()) cats.push_back(remote::categoryToJson(cat));
                c->send(QJsonObject{{"t", "categories"}, {"categories", cats}});
                return;
            }
            say(TR("Távoli szerkesztő csatlakozott: %1").arg(c->user.isEmpty() ? c->peer() : c->user + QStringLiteral(" · ") + c->peer()), 8000);
            c->send(remoteState());                      // a táblák másolatát a szerkesztő kéri („copy”)
        });
        connect(remote_, &remote::Server::request, this, [this](remote::Connection *c, const QJsonObject &m, const QByteArray &blob) {
            if (m.value("t").toString() != QLatin1String("op") || remoteSyncOp(m, c)) return;
            QJsonObject reply{{"t", "ack"}, {"id", m.value("id").toInt()}};
            const QString err = applyRemoteOp(m, c, &reply, blob);
            reply.insert("ok", err.isEmpty());
            reply.insert("error", err);
            c->send(reply);
            if (!m.value("op").toString().startsWith(QLatin1String("upload"))) remoteStateTimer_->start();
        });
        connect(remote_, &remote::Server::clientsChanged, this, [this](int n) {
            if (remoteSync_) remoteSync_->setActive(remote_->count(remote::Server::Editors) > 0);
            if (remoteStateTimer_ && n) remoteStateTimer_->start();          // a többiek lássák, ki van még itt
            if (schedStatus_) schedStatus_->setToolTip(n ? TR("Távoli szerkesztők: %1").arg(n) : QString());
            // A bontott kapcsolatok félkész feltöltései törlődnek (a kapcsolat a következő körben szűnik meg).
            QTimer::singleShot(0, this, [this] {
                for (auto it = uploads_.begin(); it != uploads_.end();) {
                    if (!it->conn) {
                        if (it->file) it->file->remove();
                        it = uploads_.erase(it);
                    } else {
                        ++it;
                    }
                }
            });
        });
    }
    if (remote_->running() && remote_->port() == port) {
        remote_->setUsers(users);                          // új jelszavak: a meglévő kapcsolatok maradnak
        return;
    }
    if (!remote_->start(port, users, &remoteError_))
        sayError(QStringLiteral("Távoli kapcsolat"), TR("A távoli szerkesztés nem indult el a(z) %1-es porton: %2").arg(port).arg(remoteError_), 12000);
}

QString MainWindow::remoteStatus() const
{
    if (!remote_ || !remote_->running())
        return remoteError_.isEmpty() ? TR("kikapcsolva") : TR("hiba: %1").arg(remoteError_);
    QStringList ips;
    for (const QHostAddress &a : QNetworkInterface::allAddresses())
        if (a.protocol() == QAbstractSocket::IPv4Protocol && !a.isLoopback()) ips << a.toString();
    const QStringList who = remote_->connectedUsers();
    return TR("fut · cím: %1 · port: %2 · kapcsolatok: %3")
        .arg(ips.isEmpty() ? QStringLiteral("127.0.0.1") : ips.join(QStringLiteral(", ")))
        .arg(remote_->port())
        .arg(who.isEmpty() ? QStringLiteral("0") : who.join(QStringLiteral(", ")));
}

QJsonObject MainWindow::remoteState() const
{
    static const char *names[] = {"pending", "cued", "playing", "played", "skipped", "failed"};
    QJsonArray rows;
    QVector<int> ids;
    // A lejátszottakból csak az utolsó néhány (a szerkesztőnek elég a közelmúlt).
    int firstLive = 0;
    while (firstLive < rows_.size()
           && (rows_[firstLive].state == Row::Played || rows_[firstLive].state == Row::Skipped || rows_[firstLive].state == Row::Failed))
        ++firstLive;
    for (int i = std::max(0, firstLive - 8); i < rows_.size() && rows.size() < 600; ++i) {
        const Row &r = rows_[i];
        QJsonObject o{{"id", r.id}, {"pl", r.playlistId}, {"key", r.playlistKey}, {"item", r.item.id}, {"state", names[r.state]}, {"parked", r.parked},
                      {"player", r.player}, {"start", i < startText_.size() ? startText_[i] : QString()},
                      {"src", r.scheduled ? "scheduler" : "manual"}};
        if (r.fixedAt.isValid()) o.insert("fixed", eter::iso(r.fixedAt));
        if (r.groupId) {
            o.insert("group", r.groupId);
            o.insert("groupName", r.groupName);
        }
        if (rowMissing(r)) o.insert("missing", true);
        if (const double tempo = rowTempo(r); tempo != 1.0) o.insert("tempo", tempo);
        if (r.state == Row::Playing && r.player >= 0 && leaving(r.player)) o.insert("leaving", true);
        if (r.state == Row::Cued && r.player >= 0 && standbyPlayer() != r.player) o.insert("loaded", true);
        if (r.state == Row::Playing && r.player >= 0) {
            // A tartalékoknak: hol tart az elem (az átvételnél innen folytatja).
            o.insert("pos", players_[r.player]->position() * 1000 / eter::kRate);
            o.insert("dur", players_[r.player]->playEnd() * 1000 / eter::kRate);
        }
        if (r.overlay) o.insert("ovl", QJsonObject{{"offset", r.overlayOffsetMs}, {"duck", r.overlayDuckDb}, {"voice", r.overlayVoice}});
        if (const ClockTrans t = effTrans(r); !t.isAuto()) o.insert("trans", t.toString());
        rows.push_back(o);
        ids << r.id;
    }
    QJsonArray trs;
    for (const Transition &t : const_cast<Database *>(db_)->transitionsFor(ids)) trs.push_back(remote::transitionToJson(t));
    QJsonArray others;
    if (remote_)
        for (const QString &u : remote_->connectedUsers(remote::Server::Editors)) others.push_back(u);
    return QJsonObject{{"t", "state"}, {"editors", others}, {"now", eter::iso(eter::now(), true)}, {"tz", QString::fromLatin1(eter::effectiveZone())}, {"dst", eter::shiftRules().toString()}, {"mode", mode_ == Auto ? "auto" : "assist"}, {"modeKind", modeKind()},
                       {"mix", autoMix_ ? "auto" : "editor"}, {"rows", rows}, {"transitions", trs}, {"players", kPlayers},
                       {"live", remoteCtl_ && remoteCtl_->live()}, {"liveSince", remoteLiveSince_.toString(QStringLiteral("HH:mm"))}, {"fixAuto", fixAutoEnabled()}};
}

QString MainWindow::applyRemoteOp(const QJsonObject &m, remote::Connection *c, QJsonObject *reply, const QByteArray &blob)
{
    const QString op = m.value("op").toString();
    // Jogosultság: melyik művelethez mi kell.
    {
        QString need;
        if (op == QLatin1String("move")) need = QStringLiteral("order");
        else if (op == QLatin1String("remove")) need = QStringLiteral("delete");
        else if (op == QLatin1String("insert")) need = QStringLiteral("insert");
        else if (op.startsWith(QLatin1String("upload"))) need = QStringLiteral("upload");
        else if (op == QLatin1String("handback")) need = QStringLiteral("backup");
        else need = QStringLiteral("mix");
        if (c && !c->perms.contains(need)) return TR("Ehhez nincs jogod (%1).").arg(remote::permName(need));
    }
    if (op.startsWith(QLatin1String("upload"))) return applyUpload(m, c, reply, blob);
    if (op == QLatin1String("handback")) {
        if (c && !c->perms.contains(QStringLiteral("backup"))) return TR("Ehhez nincs jogod (%1).").arg(remote::permName("backup"));
        return applyHandback(m);
    }
    auto waitingRow = [this](int id) -> Row * {
        Row *r = rowById(id);
        return r && (r->state == Row::Pending || r->state == Row::Cued) ? r : nullptr;
    };
    auto knownRow = [this](int id) {
        const Row *r = rowById(id);
        return r && r->state != Row::Played && r->state != Row::Skipped && r->state != Row::Failed;
    };
    QString what;
    if (op == QLatin1String("saveTransition")) {
        const Transition t = remote::transitionFromJson(m);
        if (!knownRow(t.toEntryId) || !knownRow(t.fromEntryId)) return TR("Az átmenet sorai már nincsenek a playlistben.");
        if (rowById(t.toEntryId)->state == Row::Playing) return TR("Az adásban lévő elem átmenete már nem módosítható.");
        db_->saveTransition(t);
        onMixSaved({rowById(t.fromEntryId)->item.id, rowById(t.toEntryId)->item.id});
        what = TR("egyedi mix: %1 → %2").arg(rowById(t.fromEntryId)->item.title, rowById(t.toEntryId)->item.title);
    } else if (op == QLatin1String("deleteTransition")) {
        const int to = m.value("to").toInt();
        if (!knownRow(to)) return TR("A sor már nincs a playlistben.");
        db_->deleteTransition(to);
        onMixSaved({rowById(to)->item.id});
        what = TR("átmenet automatikusra");
    } else if (op == QLatin1String("overlay")) {
        const int id = m.value("entry").toInt();
        if (!rowById(id)) return TR("A sor már nincs a playlistben.");
        if (!setRowOverlay(id, m.value("on").toBool(), m.value("offset").toInteger(), m.value("duck").toDouble()))
            return TR("Ez az elem most nem fektethető rá (csak várakozó elem, két elem között).");
        what = m.value("on").toBool() ? TR("ráfektetés: %1").arg(rowById(id)->item.title) : TR("ráfektetés megszüntetve");
    } else if (op == QLatin1String("move")) {
        const int id = m.value("entry").toInt(), before = m.value("before").toInt();
        if (!waitingRow(id)) return TR("Csak a még várakozó sorok rendezhetők át.");
        const int from = indexOfRow(id);
        const int to = before > 0 && rowById(before) ? indexOfRow(before) : rows_.size();
        if (to < firstMovable()) return TR("Az adásban lévő elem elé nem tehető sor.");
        if (const QString bad = lockProblem({id}, to, 0, true); !bad.isEmpty()) return bad + TR(": a stúdióban oldható fel.");
        moveRow(from, to, true);
        what = TR("sorrend: %1").arg(rowById(id) ? rowById(id)->item.title : QString());
    } else if (op == QLatin1String("insert")) {
        // Elemek a hangtárból a playlistbe: a megadott sor elé, vagy (0) a kézzel betett elemek végére.
        QVector<int> ids;
        for (const QJsonValue &v : m.value("items").toArray())
            if (db_->item(v.toInt()).id) ids << v.toInt();
        if (ids.isEmpty()) return TR("Az elem már nincs a hangtárban.");
        if (ids.size() > 200) return TR("Egyszerre legfeljebb 200 elem szúrható be.");
        const int before = m.value("before").toInt();
        int at = -1;
        if (before > 0) {
            if (!rowById(before)) return TR("A sor már nincs a playlistben.");
            at = indexOfRow(before);
            if (at < firstMovable()) return TR("Az adásban lévő elem elé nem tehető sor.");
        }
        if (const QString bad = lockProblem({}, at < 0 ? firstMovable() : at, 0, false); !bad.isEmpty()) return bad + TR(": a stúdióban oldható fel.");
        appendItems(ids, at);
        what = ids.size() == 1 ? TR("beszúrva: %1").arg(db_->item(ids.first()).title) : TR("%1 elem beszúrva").arg(ids.size());
    } else if (op == QLatin1String("remove")) {
        Row *r = waitingRow(m.value("entry").toInt());
        if (!r) return TR("Csak a még várakozó sor törölhető.");
        if (const QString bad = lockProblem({r->id}, -1, 0, false); !bad.isEmpty()) return bad + TR(": a stúdióban oldható fel.");
        what = TR("törölve: %1").arg(r->item.title);
        const int id = r->id;
        if (r->state == Row::Cued && r->player >= 0) {
            const int p = r->player;
            r->state = Row::Pending;
            r->player = -1;
            players_[p]->eject();
        }
        { dropTimedEntry(id); db_->deleteEntry(id); }
        rows_.remove(indexOfRow(id));
        reconcile();
        refreshTable();
    } else {
        return TR("Ismeretlen művelet: %1").arg(op);
    }
    noteRemote(c, TR("Vezérlőterem"), what);
    return {};
}

// ------------------------------------------------------ visszaszámláló

// Az adásban lévő (nem kiúszó) elem utolsó 10 másodperce. A cél az elem tényleges vége (a beállított végpont,
// ha van); automata üzemmódban a következő elem indulása, ha az korábbi.
void MainWindow::configureLogger()
{
    QSettings st;
    ProgramLogger::Config c;
    c.enabled = st.value("logger/enabled", false).toBool();
    c.folder = paths::dir(paths::Logger);
    c.source = st.value("logger/source").toString();
    c.fallback = st.value("logger/fallback", true).toBool();
    c.kbps = st.value("logger/kbps", 128).toInt();
    c.keepDays = st.value("logger/days", 30).toInt();
    c.weekly = st.value("logger/weekly", false).toBool();
    c.hours = ProgramLogger::Config::parseHours(st.value("logger/hours").toString());
    logger_->configure(c);
    // A bemenet megnyitása/bezárása (a motor számolja a használókat: a stream és a beszédfelvétel mellett is megy).
    if (!loggerInput_.isNull()) {
        engine_.closeInput(loggerInput_.toStdString());
        loggerInput_ = QString();
    }
    loggerLost_ = false;
    if (loggerWantsInput()) {
        const QString dev = c.source.mid(3);
        std::string err;
        if (engine_.openInput(dev.toStdString(), &err)) {
            loggerInput_ = dev.isNull() ? QStringLiteral("") : dev;
            loggerSeen_.start();
        } else {
            loggerLost_ = true;
            loggerRetry_.start();
            loggerSilence_.start();
            sayWarning(QStringLiteral("Adásrögzítés"), TR("Az adásrögzítés bemenete nem nyitható meg (%1): %2")
                                                          .arg(dev.isEmpty() ? TR("alapértelmezett bemenet") : dev, QString::fromStdString(err)), 10000);
        }
    }
    updateProgramTap();
}

void MainWindow::applyStoragePaths()
{
    paths::forget();
    configureLogger();
    configureTalk();
    artistInfo_->reload();
    cartPanel_->reloadFiles();
    checkStoragePaths();
}

void MainWindow::watchStoragePaths()
{
    auto *t = new QTimer(this);
    connect(t, &QTimer::timeout, this, [this] {
        QStringList dirs;
        for (int k = 0; k < paths::KindCount; ++k)
            if (k != paths::Logs && paths::customized(paths::Kind(k))) dirs << paths::configured(paths::Kind(k));
        if (dirs.isEmpty() && lostStorage_.isEmpty()) return;
        if (storageProbing_) return;     // az előző még fut (lassú hálózat)
        QThread *th = QThread::create([dirs] {
            for (const QString &d : dirs) paths::probe(d);
        });
        storageProbing_ = true;
        connect(th, &QThread::finished, this, [this] {
            storageProbing_ = false;
            checkStoragePaths();
        });
        connect(th, &QThread::finished, th, &QObject::deleteLater);
        th->start();
    });
    t->start(15000);
    checkStoragePaths();
}

void MainWindow::checkStoragePaths()
{
    QStringList lost, lines;
    for (int i = 0; i < paths::KindCount; ++i) {
        const auto k = paths::Kind(i);
        if (!paths::fallingBack(k)) continue;
        lost << paths::configured(k);
        lines << QDir::toNativeSeparators(paths::configured(k)) + QStringLiteral(" → ") + QDir::toNativeSeparators(paths::builtIn(k));
    }
    // A logger és a beszédfelvétel a mappáját indításkor kapja meg: ha változott, átállítjuk.
    if (logger_ && logger_->config().folder != paths::dir(paths::Logger)) configureLogger();
    if (talkFolder_ != paths::dir(paths::Talk)) configureTalk();
    if (lost == lostStorage_) return;
    const bool worse = lost.size() > lostStorage_.size();
    lostStorage_ = lost;
    if (!storageStatus_) {
        storageStatus_ = new QLabel;
        storageStatus_->setObjectName("storageStatus");
        storageStatus_->setStyleSheet(QStringLiteral("color: #ffb020; font-weight: 600;"));
        statusBar()->addPermanentWidget(storageStatus_);
    }
    storageStatus_->setVisible(!lost.isEmpty());
    storageStatus_->setText(TR("⚠ Mappa nem elérhető"));
    storageStatus_->setToolTip(TR("Nem elérhető mappa; addig ide ment a program:") + QLatin1Char('\n') + lines.join(QLatin1Char('\n')));
    if (worse) say(TR("Nem elérhető mappa; addig a megszokott helyre ment a program (Beállítások → Tárhely és mappák)."), 15000);
}

// A program hangja (fő kimenet) a rögzítésnek és a streamnek kell; ha egyik sem kéri, a gyűjtése kikapcsol.
void MainWindow::updateProgramTap()
{
    // A loggernek a fő kimenet akkor kell, ha arról rögzít, vagy a bemenete kiesett és arra vált.
    const bool want = (logger_ && logger_->config().enabled && (!loggerWantsInput() || (loggerLost_ && logger_->config().fallback))) || (talk_ && talk_->config().enabled && !talk_->config().source.startsWith(QLatin1String("in:"))) || (streams_ && streams_->wantsProgram());
    if (want != engine_.programTap()) engine_.setProgramTap(want);
    for (int b : {int(Engine::Aud), int(Engine::AuxBus)}) engine_.setBusTap(Engine::Bus(b), busesOn_ && streams_ && streams_->wantsBus(b));
}

// A stream enkóderek hangkártya-bemenetei: ami kell, megnyílik; ami már nem kell, bezárul.
void MainWindow::syncStreamInputs()
{
    if (!streams_) return;
    const QSet<QString> want = streams_->inputDevices();
    QSet<QString> gone = streamInputs_;
    gone.subtract(want);
    QSet<QString> added = want;
    added.subtract(streamInputs_);
    for (const QString &d : gone) {
        engine_.closeInput(d.toStdString());
        streamInputs_.remove(d);
    }
    for (const QString &d : added) {
        std::string err;
        if (engine_.openInput(d.toStdString(), &err)) streamInputs_.insert(d);
        else sayWarning(QStringLiteral("Stream"), TR("A stream bemenete nem nyitható meg (%1): %2")
                                                      .arg(d.isEmpty() ? TR("alapértelmezett bemenet") : d, QString::fromStdString(err)), 10000);
    }
}

void MainWindow::updateStreamBadge()
{
    if (!streamBadge_ || !streams_) return;
    const int total = streams_->encoders().size(), active = streams_->activeCount(), onAir = streams_->onAirCount();
    streamBadge_->setVisible(total > 0);
    if (!total) return;
    QString text, bg, border, fg, dot;
    if (streams_->anyError() || !streams_->downNames().isEmpty()) {
        text = TR("STREAM HIBA");
        bg = "#2e1514"; border = "#8a3a35"; fg = "#ffb3ac"; dot = "#ff8f85";
    } else if (active == 0) {
        text = TR("STREAM KI");
        bg = "#1f232a"; border = "#30353e"; fg = "#c9ced6"; dot = "#6b7380";
    } else if (onAir < active) {
        text = QStringLiteral("STREAM %1/%2").arg(onAir).arg(active);
        bg = "#2d2210"; border = "#8a6417"; fg = "#ffd28a"; dot = "#f5a524";
    } else {
        text = QStringLiteral("STREAM %1/%2").arg(onAir).arg(active);
        bg = "#13261c"; border = "#2f7a52"; fg = "#8ff0bb"; dot = "#45d483";
    }
    streamBadge_->setText(QStringLiteral("● ") + text);
    streamBadge_->setToolTip(active ? TR("Stream: %1 enkóderből %2 ad. Kattintásra a Stream fül.").arg(active).arg(onAir)
                                    : TR("Egyik stream enkóder sem fut. Kattintásra a Stream fül."));
    streamBadge_->setStyleSheet(QStringLiteral("QToolButton#streamBadge { background: %1; border: 1px solid %2; color: %3; border-radius: 10px; "
                                               "padding: 2px 10px; font-size: 11px; font-weight: 600; letter-spacing: 1px; }")
                                    .arg(theme::hex(bg.toLatin1().constData()), theme::hex(border.toLatin1().constData()),
                                         theme::hex(fg.toLatin1().constData())));
    theme::rawCss(streamBadge_);
    Q_UNUSED(dot);
}

void MainWindow::showStreamPage()
{
    showPage(6);
}

void MainWindow::pumpLogger()
{
    // A program hangja a rögzítésnek és a stream enkódereknek; a bemeneteket eszközönként egyszer olvassuk, és
    // mindenkinek továbbadjuk, aki kéri (stream, beszédfelvétel, adásrögzítés), hogy ne vegyék el egymás elől a hangot.
    const bool logging = logger_ && logger_->config().enabled;
    const bool logInput = logging && loggerWantsInput();
    const bool logProgram = logging && (!logInput || (loggerLost_ && logger_->config().fallback));
    const bool streamProgram = streams_ && streams_->wantsProgram();
    const bool talking = talk_ && talk_->config().enabled;
    const bool talkInput = talking && talk_->config().source.startsWith(QLatin1String("in:"));
    const bool talkProgram = talking && !talkInput;
    // A beszédfelvétel feltétele: leállt a lejátszás, és/vagy be van kapcsolva a mikrofon (F8, MIDI, gomb).
    bool gate = false, startNow = false;
    if (talking) {
        const auto &tc = talk_->config();
        gate = (tc.onStop && !anyPlaying()) || (tc.onMic && micLocal_);
        startNow = tc.onMic && micLocal_ && !talkPrevMic_;
        talkPrevMic_ = micLocal_;
    }
    if (logProgram || streamProgram || talkProgram) {
        if (tapBuf_.empty()) tapBuf_.resize(size_t(eter::kRate) * 2);   // 1 mp
        for (int guard = 0; guard < 20; ++guard) {
            const int n = engine_.readProgram(tapBuf_.data(), eter::kRate);
            if (n <= 0) break;
            if (logProgram) logger_->feed(tapBuf_.data(), n);
            if (talkProgram) talk_->feed(tapBuf_.data(), n, gate, startNow), startNow = false;
            if (streamProgram) streams_->feedProgram(tapBuf_.data(), n);
        }
    }
    if (busesOn_ && streams_)
        for (int b : {int(Engine::Aud), int(Engine::AuxBus)}) {
            if (!streams_->wantsBus(b)) continue;
            if (inBuf_.empty()) inBuf_.resize(size_t(eter::kRate) * 2);
            for (int guard = 0; guard < 20; ++guard) {
                const int n = engine_.readBus(Engine::Bus(b), inBuf_.data(), eter::kRate);
                if (n <= 0) break;
                streams_->feedBus(b, inBuf_.data(), n);
            }
        }
    QSet<QString> devices = streamInputs_;
    if (talkInput && !talkInput_.isNull()) devices.insert(talkInput_);
    if (!loggerInput_.isNull()) devices.insert(loggerInput_);
    if (!loggerProbe_.isNull()) devices.insert(loggerProbe_);
    for (const QString &d : std::as_const(devices)) {
        if (inBuf_.empty()) inBuf_.resize(size_t(eter::kRate) * 2);
        for (int guard = 0; guard < 20; ++guard) {
            const int n = engine_.readInput(d.toStdString(), inBuf_.data(), eter::kRate);
            if (n <= 0) break;
            QPair<float, float> &peak = inputPeaks_[d];
            for (int i = 0; i < n; ++i) {
                peak.first = std::max(peak.first, std::fabs(inBuf_[size_t(i) * 2]));
                peak.second = std::max(peak.second, std::fabs(inBuf_[size_t(i) * 2 + 1]));
            }
            if (talkInput && !talkInput_.isNull() && talkInput_ == d) talk_->feed(inBuf_.data(), n, gate, startNow), startNow = false;
            if (streamInputs_.contains(d)) streams_->feedInput(d, inBuf_.data(), n);
            if (!loggerInput_.isNull() && loggerInput_ == d) {
                loggerSeen_.start();
                if (loggerLost_) {                  // visszajött
                    loggerLost_ = false;
                    elog::info(QStringLiteral("Adásrögzítés"), TR("Az adásrögzítés bemenete visszajött."));
                    say(TR("Az adásrögzítés bemenete visszajött."), 8000);
                    updateProgramTap();
                }
                if (logInput) logger_->feed(inBuf_.data(), n);
            }
        }
    }
    if (logInput) watchLoggerInput();
    if (!logging) {
        if (loggerStatus_ && loggerStatus_->isVisible()) loggerStatus_->hide();
        return;
    }
    if (clockDivider_ == 0 && loggerStatus_) {
        const QString err = logger_->lastError();
        loggerStatus_->setVisible(true);
        const auto &cfg = logger_->config();
        const QDateTime now = eter::now();
        if (err.isEmpty() && !cfg.activeAt(now)) {
            // Heti időrenden kívül: szürke jelzés a következő sáv kezdetével.
            const QDateTime next = cfg.nextStart(now);
            loggerStatus_->setText(next.isValid() ? TR("○ Rögzítés: %1").arg(loggerWhen(next)) : TR("○ Rögzítés: nincs megadott óra"));
            loggerStatus_->setStyleSheet(QStringLiteral("color: #9aa3af; font-weight: 600;"));
            loggerStatus_->setToolTip(next.isValid() ? TR("Heti időrend szerint rögzít. Következő sáv: %1–%2.")
                                                           .arg(loggerWhen(next), cfg.slotEnd(next).toString(QStringLiteral("HH:mm")))
                                                     : TR("Heti időrend szerint rögzít, de egy óra sincs kijelölve."));
        } else {
            const QString dev = cfg.source.mid(3).isEmpty() ? TR("alapértelmezett bemenet") : cfg.source.mid(3);
            const bool lost = err.isEmpty() && logInput && loggerLost_;
            loggerStatus_->setText(!err.isEmpty() ? TR("● Rögzítés: hiba")
                                   : lost ? (cfg.fallback ? TR("● Rögzítés: a bemenet kiesett, most a program kimenete") : TR("● Rögzítés: a bemenet kiesett (csend)"))
                                   : logInput ? TR("● Rögzítés · %1").arg(dev) : TR("● Rögzítés"));
            loggerStatus_->setStyleSheet(err.isEmpty() && !lost ? QStringLiteral("color: #ff6b6b; font-weight: 600;")
                                                       : QStringLiteral("color: #ffb020; font-weight: 600;"));
            QString tip = err.isEmpty() ? logger_->currentFile() : err;
            if (err.isEmpty() && cfg.weekly) tip += QLatin1Char('\n') + TR("Heti időrend szerint; ez a sáv %1-kor ér véget.").arg(cfg.slotEnd(now).toString(QStringLiteral("HH:mm")));
            loggerStatus_->setToolTip(tip);
        }
    }
}

// Szól-e most bármelyik lejátszó (zenei vagy sem).
bool MainWindow::anyPlaying() const
{
    for (const Row &r : rows_)
        if (r.state == Row::Playing) return true;
    return false;
}

// Szól-e most zenei elem: egy lejátszó játszik, és a sor kategóriája zenei típusú (jingle, azonosító, reklám, voice track nem az).
bool MainWindow::musicPlaying() const
{
    for (const Row &r : rows_)
        if (r.state == Row::Playing && r.overlayVoice < 0 && (r.item.kind.isEmpty() || r.item.kind == QLatin1String("music"))) return true;
    return false;
}

void MainWindow::configureTalk()
{
    if (!talk_) talk_ = std::make_unique<TalkRecorder>();
    QSettings st;
    TalkRecorder::Config c;
    c.enabled = st.value("talk/enabled", false).toBool();                      // alapból kikapcsolva
    // A régi „talk/trigger” (0: nincs zene, 1: mikrofon, 2: mindkettő) átvétele, amíg az új beállítás nincs elmentve.
    const int oldTrig = std::clamp(st.value("talk/trigger", 2).toInt(), 0, 2);
    c.onStop = st.value("talk/onStop", oldTrig != 1).toBool();
    c.onMic = st.value("talk/onMic", oldTrig != 0).toBool();
    c.source = st.value("talk/source").toString();
    c.folder = paths::dir(paths::Talk);
    talkFolder_ = c.folder;
    c.kbps = st.value("talk/kbps", 128).toInt();
    c.keepDays = st.value("talk/days", 30).toInt();
    talk_->configure(c);
    // A hangkártya-bemenet megnyitása/bezárása (a motor számolja a használókat, a stream bemenete mellett is).
    const QString wantIn = c.enabled && c.source.startsWith(QLatin1String("in:")) ? c.source.mid(3) : QString();
    const bool wantOpen = c.enabled && c.source.startsWith(QLatin1String("in:"));
    if (!talkInput_.isNull()) {
        engine_.closeInput(talkInput_.toStdString());
        talkInput_ = QString();
    }
    if (wantOpen) {
        std::string err;
        if (engine_.openInput(wantIn.toStdString(), &err)) talkInput_ = wantIn.isNull() ? QStringLiteral("") : wantIn;
        else sayWarning(QStringLiteral("Beszédfelvétel"), TR("A beszédfelvétel bemenete nem nyitható meg (%1): %2")
                                                              .arg(wantIn.isEmpty() ? TR("alapértelmezett bemenet") : wantIn, QString::fromStdString(err)), 10000);
    }
    updateProgramTap();
}

QString MainWindow::talkStatus() const
{
    if (!talk_ || !talk_->config().enabled) return TR("kikapcsolva");
    const QString err = talk_->lastError();
    if (!err.isEmpty()) return TR("hiba: %1").arg(err);
    if (talk_->recording()) return TR("rögzít: %1").arg(QDir::toNativeSeparators(talk_->currentFile()));
    return TR("vár a beszédre · %1 felvétel az indulás óta").arg(talk_->segmentsToday());
}

QString MainWindow::loggerStatus() const
{
    if (!logger_ || !logger_->config().enabled) return TR("kikapcsolva");
    const QString err = logger_->lastError();
    if (!err.isEmpty()) return TR("hiba: %1").arg(err);
    const auto &cfg = logger_->config();
    const QDateTime now = eter::now();
    if (!cfg.activeAt(now)) {
        const QDateTime next = cfg.nextStart(now);
        return next.isValid() ? TR("nem rögzít (heti időrend) · következő: %1").arg(loggerWhen(next))
                              : TR("nem rögzít: a heti időrendben nincs kijelölt óra");
    }
    const QString f = logger_->currentFile();
    QString note;
    if (loggerWantsInput() && loggerLost_)
        note = QStringLiteral(" · ") + (cfg.fallback ? TR("a bemenet kiesett, most a program kimenetét rögzíti") : TR("a bemenet kiesett, csendet rögzít"));
    return (f.isEmpty() ? TR("indul…") : TR("rögzít: %1").arg(QDir::toNativeSeparators(f))) + note;
}

bool MainWindow::loggerWantsInput() const
{
    return logger_ && logger_->config().enabled && logger_->config().source.startsWith(QLatin1String("in:"));
}

// A bemenet figyelése: ha 1,5 másodpercig nem jön hang, kiesettnek számít, és 10 másodpercenként újra próbáljuk.
void MainWindow::watchLoggerInput()
{
    const auto &cfg = logger_->config();
    const QString dev = cfg.source.mid(3);
    if (!loggerLost_ && !loggerInput_.isNull() && loggerSeen_.elapsed() > 1500) {
        loggerLost_ = true;
        loggerRetry_.start();
        loggerSilence_.start();
        updateProgramTap();
        sayWarning(QStringLiteral("Adásrögzítés"), TR("Az adásrögzítés bemenete nem ad jelet (%1).").arg(dev.isEmpty() ? TR("alapértelmezett bemenet") : dev), 10000);
    }
    if (!loggerLost_) return;
    // Tartalék nélkül csend kerül a fájlba, hogy az óránkénti fájlok időben maradjanak.
    if (!cfg.fallback) {
        const int frames = int(std::min<qint64>(loggerSilence_.elapsed(), 1000) * eter::kRate / 1000);
        if (frames >= eter::kRate / 10) {
            const std::vector<float> silence(size_t(frames) * 2, 0.f);
            logger_->feed(silence.data(), frames);
            loggerSilence_.start();
        }
    }
    if (loggerRetry_.elapsed() < 10000) return;
    loggerRetry_.start();
    std::string err;
    if (!loggerInput_.isNull()) engine_.restartInput(loggerInput_.toStdString(), &err);
    else if (engine_.openInput(dev.toStdString(), &err)) {
        loggerInput_ = dev.isNull() ? QStringLiteral("") : dev;
        loggerSeen_.start();
    }
}

bool MainWindow::setLoggerProbe(const QString &device, QString *err)
{
    if (!loggerProbe_.isNull() && loggerProbe_ == device && !device.isNull()) return true;
    if (!loggerProbe_.isNull()) engine_.closeInput(loggerProbe_.toStdString());
    loggerProbe_ = QString();
    if (device.isNull()) return true;
    std::string e;
    if (!engine_.openInput(device.toStdString(), &e)) {
        if (err) *err = QString::fromStdString(e);
        return false;
    }
    loggerProbe_ = device;
    return true;
}

QStringList MainWindow::streamsUsingInput(const QString &device) const
{
    QStringList out;
    if (streams_)
        for (const stream::Encoder *e : streams_->encoders())
            if (e->config().inputSource() && e->config().inputDevice() == device) out << e->config().name;
    return out;
}

// „Hétfő 06:00” (ma: „ma 06:00”, holnap: „holnap 06:00”)
QString MainWindow::loggerWhen(const QDateTime &t)
{
    static const char *kDays[] = {"Hétfő", "Kedd", "Szerda", "Csütörtök", "Péntek", "Szombat", "Vasárnap"};
    const QDate today = eter::now().date();
    const QString day = t.date() == today ? TR("ma") : t.date() == today.addDays(1) ? TR("holnap") : i18n::text(kDays[t.date().dayOfWeek() - 1]);
    return day + QLatin1Char(' ') + t.toString(QStringLiteral("HH:mm"));
}

// Mennyi van hátra az adásban lévő elemből (automata módban a következő indulásáig); −1: nem szól semmi, vagy nem tudni.
qint64 MainWindow::onAirLeftMs()
{
    const int onAir = onAirPlayer();
    if (onAir < 0) return -1;
    PlayerWidget *p = players_[onAir];
    qint64 end = p->playEnd();
    if (outFade_[onAir].rowId >= 0 && outFade_[onAir].rowId == p->rowId) end = std::min(end, outFade_[onAir].endFrame);
    if (mode_ == Auto) {
        const int standby = standbyPlayer();
        if (standby >= 0 && !standbyIsEarlyFixed()) {
            const qint64 mix = planFor(onAir, standby).mixOutFrames;
            if (mix > 0) end = std::min(end, mix);
        }
    }
    // Töltelék: a fix pontnál kiúszik.
    if (const int i = indexOfRow(p->rowId); fillerBeforeFix(i))
        end = std::min<qint64>(end, p->position() + std::max<qint64>(0, eter::now().msecsTo(rows_[nextLiveAfter(i)].fixedAt)) * eter::kRate / 1000);
    if (end <= 0) return -1;
    return qint64(double(std::max<qint64>(0, end - p->position())) / p->tempo()) * 1000 / eter::kRate;
}

void MainWindow::updateCountdown()
{
    if (!countdown_) return;
    const int onAir = onAirPlayer();
    const qint64 leftMs = onAirLeftMs();
    for (int i = 0; i < kPlayers; ++i) players_[i]->setEndWarning(i == onAir ? theme::endWarnPhase(leftMs) : 0);
    if (onAir < 0 || countdownSecs_ <= 0 || leftMs > countdownSecs_ * 1000LL || leftMs <= 0) {
        countdown_->showCount(0, 0, {});
        return;
    }
    const int secs = int((leftMs + 999) / 1000);           // (beállítás szerint) 10 … 1
    const double frac = (leftMs % 1000) / 1000.0;
    const Row *row = rowById(players_[onAir]->rowId);
    QString title = row ? row->item.title : QString();
    if (row && !row->item.artist.isEmpty()) title += QStringLiteral(" – ") + row->item.artist;
    countdown_->showCount(secs, frac == 0 ? 1.0 : frac, TR("%1 LEJÁTSZÓ · %2").arg(playerLetter(onAir), title));
}

QString MainWindow::countdownText() const
{
    return countdown_ && countdown_->isVisible() ? countdown_->property("debugText").toString() : QString();
}

// Parancskereső (Ctrl+K): a menük műveletei, az oldalak, a cartwall gombjai és a hangtár számai egy mezőből.
QuickVtDialog *MainWindow::openQuickVt()
{
    if (quickVt_) {
        quickVt_->setHasSelection(selectedRowId() >= 0);
        quickVt_->raise();
        quickVt_->activateWindow();
        return quickVt_;
    }
    auto *dlg = new QuickVtDialog(db_, &engine_, selectedRowId() >= 0, this);
    dlg->setAttribute(Qt::WA_DeleteOnClose);
    quickVt_ = dlg;
    connect(dlg, &QuickVtDialog::saved, this, &MainWindow::placeQuickVt);
    connect(table_, &QTableWidget::itemSelectionChanged, dlg, [this, dlg] { dlg->setHasSelection(selectedRowId() >= 0); });
    dlg->show();
    return dlg;
}

// A gyors voice track helye a playlistben (QuickVtDialog::Place).
void MainWindow::placeQuickVt(int itemId, int place)
{
    const Item it = db_->item(itemId);
    const QString title = it.title;
    int at = -1;
    switch (place) {
    case QuickVtDialog::AfterOnAir: at = firstMovable(); break;
    case QuickVtDialog::AfterSelected: {
        const int sel = selectedRowId();
        at = sel >= 0 && indexOfRow(sel) < rows_.size() ? indexOfRow(sel) + 1 : firstMovable();
        break;
    }
    case QuickVtDialog::AtEnd: at = rows_.size(); break;
    default:
        say(TR("„%1” bekerült a hangtárba (voice track).").arg(title));
        elog::info(QStringLiteral("Voice track"), QStringLiteral("Gyors voice track a hangtárba: „%1”").arg(title));
        return;
    }
    appendItems({itemId}, at, 0, QString(), QStringLiteral("manual"));
    say(TR("„%1” beillesztve a playlistbe.").arg(title));
    elog::info(QStringLiteral("Voice track"), QStringLiteral("Gyors voice track a playlistbe: „%1”, %2. sor").arg(title).arg(std::min<int>(at, rows_.size() - 1) + 1));
}

CommandPalette *MainWindow::openCommandPalette()
{
    QVector<CommandPalette::Entry> fixed;
    auto clean = [](QString t) { return t.remove(QLatin1Char('&')).trimmed(); };
    // Oldalak
    const QVector<QPair<int, QString>> pages = {{0, TR("Vezérlőterem")}, {1, TR("Ütemező")}, {2, TR("Mix editor")}, {3, TR("Playlist szerkesztő")},
                                                {4, TR("Időzítések")}, {5, TR("Mixdown")}, {6, TR("Stream")}, {7, TR("Reklám")}, {8, TR("Rendszer")}};
    for (const auto &pg : pages) {
        CommandPalette::Entry e;
        e.section = CommandPalette::Actions;
        e.title = TR("Oldal: %1").arg(pg.second);
        e.key = QStringLiteral("page:%1").arg(pg.first);
        e.run = [this, page = pg.first](int) { showPage(page); };
        fixed.push_back(e);
    }
    // A menük műveletei (a menü nevével, a gyorsbillentyűvel; a kapcsolóknál az állapottal).
    std::function<void(QMenu *, const QString &)> walk = [&](QMenu *menu, const QString &path) {
        emit menu->aboutToShow();   // a menet közben töltött menük (Ablakok) is teljesek legyenek
        for (QAction *a : menu->actions()) {
            if (a->isSeparator() || !a->isVisible() || a == paletteAction_) continue;
            QString text = a->text();
            QString hint = a->shortcut().toString(QKeySequence::NativeText);
            if (const qsizetype tab = text.indexOf(QLatin1Char('\t')); tab >= 0) {
                if (hint.isEmpty()) hint = text.mid(tab + 1);
                text = text.left(tab);
            }
            text = clean(text);
            if (text.isEmpty()) continue;
            if (a->menu()) {
                walk(a->menu(), path + QStringLiteral(" › ") + text);
                continue;
            }
            if (!a->isEnabled()) continue;
            CommandPalette::Entry e;
            e.section = CommandPalette::Actions;
            e.title = a->isCheckable() ? QStringLiteral("%1 (%2)").arg(text, a->isChecked() ? TR("be") : TR("ki")) : text;
            e.detail = path;
            e.hint = hint;
            e.key = QStringLiteral("act:") + path + QLatin1Char('/') + text;
            QPointer<QAction> ptr(a);
            e.run = [ptr](int) { Access::run(ptr); };
            fixed.push_back(e);
        }
    };
    for (QAction *top : menuBar()->actions())
        if (top->menu()) walk(top->menu(), clean(top->text()));
    // Cartwall gombok (minden fal).
    if (cartPanel_) {
        QHash<int, QString> itemTitles;
        for (const Cartwall &w : CartwallPanel::visibleWalls(db_))
            for (const Cart &c : db_->carts(w.id)) {
                if (c.slot < 0) continue;
                QString label = c.label;
                if (label.isEmpty() && c.itemId) label = db_->item(c.itemId).title;
                if (label.isEmpty()) label = QFileInfo(c.path).completeBaseName();
                CommandPalette::Entry e;
                e.section = CommandPalette::Carts;
                e.title = label;
                e.detail = TR("%1 · %2. gomb").arg(w.name).arg(c.slot + 1);
                e.hint = TR("Enter: lejátszás");
                e.key = QStringLiteral("cart:%1:%2").arg(w.id).arg(c.slot);
                e.run = [this, wall = w.id, slot = c.slot](int) {
                    if (!Access::allow(Access::Play, TR("Cartwall"))) return;
                    cartPanel_->selectWall(wall);
                    cartPanel_->trigger(slot);
                };
                fixed.push_back(e);
            }
    }
    // Számok a hangtárból: a keresés minden leütésre, a megnyitáskor betöltött listában.
    auto items = std::make_shared<QVector<Item>>(db_->items());
    auto folded = std::make_shared<QVector<QString>>();
    folded->reserve(items->size());
    for (const Item &it : *items) folded->push_back(CommandPalette::fold(it.title + QLatin1Char(' ') + it.artist));
    auto search = [this, items, folded](const QStringList &words, int limit) {
        QVector<QPair<int, int>> hits;   // pontszám, index
        for (int i = 0; i < items->size(); ++i) {
            const QString &hay = (*folded)[i];
            bool ok = true;
            for (const QString &w : words)
                if (!hay.contains(w)) {
                    ok = false;
                    break;
                }
            if (!ok) continue;
            const int score = hay.startsWith(words.first()) ? 0 : 1;
            hits.push_back({score, i});
        }
        std::stable_sort(hits.begin(), hits.end(), [](const auto &a, const auto &b) { return a.first < b.first; });
        QVector<CommandPalette::Entry> out;
        for (int k = 0; k < std::min<int>(limit, hits.size()); ++k) {
            const Item &it = (*items)[hits[k].second];
            CommandPalette::Entry e;
            e.section = CommandPalette::Items;
            e.title = it.title;
            e.detail = QStringLiteral("%1 · %2").arg(it.artist.isEmpty() ? it.categoryName : it.artist, formatMs(it.durationMs));
            e.hint = TR("Enter: végére · Alt+Enter: következőnek · Ctrl+Enter: előhallgatás");
            e.run = [this, id = it.id, title = it.title](int mod) {
                if (mod == 2) {
                    library_->selectItems({id});
                    lastSelectionInLibrary_ = true;
                    if (pflActive_) stopPfl();
                    togglePfl();
                    return;
                }
                if (!Access::allow(Access::Playlist, title)) return;
                if (mod == 1) {
                    appendItems({id}, firstMovable());
                    say(TR("Következőként: %1").arg(title));
                } else {
                    appendItems({id});
                    say(TR("A playlist végére: %1").arg(title));
                }
            };
            out.push_back(e);
        }
        return out;
    };
    auto *pal = new CommandPalette(fixed, search, this);
    pal->show();
    pal->raise();
    pal->activateWindow();
    return pal;
}

// ---------------------------------------------------------------------------------------------------------------
// Visszavonás a playlistben

QVector<MainWindow::UndoRow> MainWindow::undoSnapshot() const
{
    QVector<UndoRow> out;
    for (int i = firstMovable(); i < rows_.size(); ++i) {
        const Row &r = rows_[i];
        if (r.state != Row::Pending && r.state != Row::Cued) continue;
        UndoRow u;
        u.entryId = r.id;
        u.itemId = ownItem(r);
        u.playlistId = r.playlistId;
        u.playlistKey = r.playlistKey;
        u.groupId = r.groupId;
        u.groupName = r.groupName;
        if (r.fixedRaw.isValid()) {
            u.fixedStartS = int(eter::keyStart(r.playlistKey).secsTo(r.fixedRaw));
        }
        u.overlay = r.overlay;
        u.overlayOffsetMs = r.overlayOffsetMs;
        u.overlayDuckDb = r.overlayDuckDb;
        u.note = r.note;
        u.trans = r.trans;
        u.scheduled = r.scheduled;
        u.parked = r.parked;
        u.lock = r.lock;
        u.lockInfo = r.lockInfo;
        u.rot = r.rot;
        out.push_back(u);
    }
    return out;
}

void MainWindow::beginUndo(const QString &label)
{
    if (undoBusy_++ > 0) return;
    pendingUndo_ = UndoStep{undoWho_, label, undoSnapshot(), {}};
}

void MainWindow::endUndo()
{
    if (--undoBusy_ > 0) return;
    pendingUndo_.after = undoSnapshot();
    auto same = [](const QVector<UndoRow> &a, const QVector<UndoRow> &b) {
        if (a.size() != b.size()) return false;
        for (int i = 0; i < a.size(); ++i)
            if (a[i].entryId != b[i].entryId || a[i].groupId != b[i].groupId || a[i].parked != b[i].parked) return false;
        return true;
    };
    if (same(pendingUndo_.before, pendingUndo_.after)) return;
    undo_.push_back(pendingUndo_);
    while (undo_.size() > 30) undo_.removeFirst();
    redo_.clear();
    updateUndoActions();
}

void MainWindow::updateUndoActions()
{
    if (!undoAction_) return;
    undoAction_->setEnabled(!undo_.isEmpty());
    undoAction_->setText(undo_.isEmpty() ? TR("Visszavonás") : TR("Visszavonás: %1").arg(undo_.last().label));
    redoAction_->setEnabled(!redo_.isEmpty());
    redoAction_->setText(redo_.isEmpty() ? TR("Újra") : TR("Újra: %1").arg(redo_.last().label));
}

void MainWindow::undoPlaylist()
{
    if (undo_.isEmpty()) {
        say(TR("Nincs mit visszavonni."));
        return;
    }
    const UndoStep step = undo_.takeLast();
    applyUndo(step, true);
    redo_.push_back(step);
    updateUndoActions();
    say(TR("Visszavonva: %1").arg(step.label));
}

void MainWindow::redoPlaylist()
{
    if (redo_.isEmpty()) {
        say(TR("Nincs mit újra végrehajtani."));
        return;
    }
    const UndoStep step = redo_.takeLast();
    applyUndo(step, false);
    undo_.push_back(step);
    updateUndoActions();
    say(TR("Újra végrehajtva: %1").arg(step.label));
}

void MainWindow::applyUndo(const UndoStep &step, bool undo)
{
    const QVector<UndoRow> &target = undo ? step.before : step.after;
    const QVector<UndoRow> &source = undo ? step.after : step.before;
    auto resolve = [this](int id) {
        for (int guard = 0; undoRemap_.contains(id) && guard < 64; ++guard) id = undoRemap_.value(id);
        return id;
    };
    QSet<int> targetIds, sourceIds;
    for (const UndoRow &u : target) targetIds.insert(resolve(u.entryId));
    for (const UndoRow &u : source) sourceIds.insert(resolve(u.entryId));
    auto movable = [](const Row &r) { return r.state == Row::Pending || r.state == Row::Cued; };
    int skipped = 0;
    // 1. Ami a lépéssel került be, az kikerül (ha még vár).
    for (int i = rows_.size() - 1; i >= 0; --i) {
        if (!sourceIds.contains(rows_[i].id) || targetIds.contains(rows_[i].id)) continue;
        if (!movable(rows_[i])) {
            ++skipped;
            continue;
        }
        { dropTimedEntry(rows_[i].id); db_->deleteEntry(rows_[i].id); }
        rows_.remove(i);
    }
    // 2. Ami a lépéssel kikerült, az visszakerül (új sorként, a régi azonosító megjegyezve). Csak az, amit maga a
    // lépés vett ki: ami azóta máshogy tűnt el (lement és kikerült a listából, az ütemező újragenerálta), az nem.
    // Ami a lépés közben „kihagyva” lett (igazítás a fix ponthoz), újra várakozik.
    for (Row &r : rows_)
        if (r.state == Row::Skipped && !r.startedAt.isValid() && targetIds.contains(r.id)) {
            r.state = Row::Pending;
            db_->setEntryStatus(r.id, QStringLiteral("pending"));
        }
    QHash<int, int> present;
    for (int i = 0; i < rows_.size(); ++i) present.insert(rows_[i].id, i);
    for (const UndoRow &u : target) {
        const int id = resolve(u.entryId);
        if (present.contains(id) || sourceIds.contains(id)) continue;
        if (!db_->item(u.itemId).id) {
            ++skipped;
            continue;
        }
        const Entry e = db_->addEntry(u.playlistId, u.itemId, u.scheduled ? QStringLiteral("scheduler") : QStringLiteral("manual"),
                                      u.fixedStartS, u.groupId, u.groupName);
        if (!e.id) {
            ++skipped;
            continue;
        }
        if (u.overlay) db_->setEntryOverlay(e.id, true, u.overlayOffsetMs, u.overlayDuckDb);
        if (!u.trans.isPlain()) db_->setEntryTrans(e.id, u.trans);
        if (!u.note.isEmpty()) db_->setEntryNote(e.id, u.note);
        if (u.parked) db_->setEntryParked(e.id, true);
        if (u.lock) db_->setEntriesLocked({e.id}, u.lock, u.lockInfo);
        Row row = makeRow(e);
        if (row.rot != u.rot) setRowItem(row, row.item, u.rot);
        row.lock = u.lock;
        row.lockInfo = u.lockInfo;
        row.parked = u.parked;
        row.overlay = u.overlay;
        row.overlayOffsetMs = u.overlayOffsetMs;
        row.overlayDuckDb = u.overlayDuckDb;
        row.trans = u.trans;
        row.note = u.note;
        applyHardTime(row);
        undoRemap_.insert(u.entryId, e.id);
        if (id != u.entryId) undoRemap_.insert(id, e.id);
        rows_.push_back(row);
        present.insert(e.id, rows_.size() - 1);
    }
    // 3. A célállapot sorai a helyükre: azokat a helyeket, ahol most a célállapot sorai állnak, a célállapot
    // sorrendjében töltjük ki (ami azóta máshonnan került be, az a helyén marad).
    QHash<int, const UndoRow *> byId, fromStep;
    for (const UndoRow &u : source) fromStep.insert(resolve(u.entryId), &u);
    QVector<int> order;
    for (const UndoRow &u : target) {
        const int id = resolve(u.entryId);
        byId.insert(id, &u);
        order.push_back(id);
    }
    QVector<int> places;
    QHash<int, Row> taken;
    for (int i = firstMovable(); i < rows_.size(); ++i)
        if (byId.contains(rows_[i].id) && movable(rows_[i])) {
            places.push_back(i);
            taken.insert(rows_[i].id, rows_[i]);
        }
    int k = 0;
    for (int id : order) {
        if (!taken.contains(id) || k >= places.size()) continue;
        Row row = taken.value(id);
        const UndoRow *u = byId.value(id);
        row.playlistId = u->playlistId;
        row.playlistKey = u->playlistKey;
        if (row.groupId != u->groupId || row.groupName != u->groupName) {
            row.groupId = u->groupId;
            row.groupName = u->groupName;
            db_->setEntryGroup(row.id, u->groupId, u->groupName);
        }
        if (row.note != u->note) {
            row.note = u->note;
            db_->setEntryNote(row.id, u->note);
        }
        // Csak azt állítja vissza, amit maga a lépés változtatott: amit közben az igazítás vett ki, az nem jön vissza egy másik lépéssel.
        const UndoRow *w = fromStep.value(id);
        if (row.parked != u->parked && (!w || w->parked != u->parked)) {
            row.parked = u->parked;
            db_->setEntryParked(row.id, u->parked);
            setRowAdjust(row, u->trans.adjust);
        } else if (w && w->trans.adjust != u->trans.adjust && !row.parked) {
            setRowAdjust(row, u->trans.adjust);
        }
        rows_[places[k++]] = row;
    }
    persistOrder();
    reconcile();
    refreshTable();
    if (skipped) say(TR("%1 sor nem állítható vissza (azóta lement, adásban van, vagy az elem törlődött).").arg(skipped), 6000);
}

// ---------------------------------------------------------------------------------------------------------------
// Kijelölési sáv: két vagy több kijelölt sornál a playlist fejléce alatt.

namespace {
enum class SelIcon { Next, End, Listen, Trash };
QIcon selIcon(SelIcon kind, const QColor &color)
{
    const qreal dpr = 2.0;
    QPixmap pm(QSize(16, 16) * dpr);
    pm.setDevicePixelRatio(dpr);
    pm.fill(Qt::transparent);
    QPainter p(&pm);
    p.setRenderHint(QPainter::Antialiasing);
    p.setPen(QPen(color, 1.6, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    QPainterPath path;
    switch (kind) {
    case SelIcon::Next:
        path.moveTo(3, 8); path.lineTo(11, 8);
        path.moveTo(8, 4); path.lineTo(12, 8); path.lineTo(8, 12);
        path.moveTo(13.5, 3); path.lineTo(13.5, 13);
        break;
    case SelIcon::End:
        path.moveTo(8, 2); path.lineTo(8, 11);
        path.moveTo(4, 7.5); path.lineTo(8, 11.5); path.lineTo(12, 7.5);
        path.moveTo(3, 14); path.lineTo(13, 14);
        break;
    case SelIcon::Listen:
        path.moveTo(2, 10); path.lineTo(2, 6); path.lineTo(5, 6); path.lineTo(9, 3); path.lineTo(9, 13); path.lineTo(5, 10);
        path.closeSubpath();
        path.moveTo(11.5, 5.5); path.quadTo(13.5, 8, 11.5, 10.5);
        break;
    case SelIcon::Trash:
        path.moveTo(3, 4); path.lineTo(13, 4);
        path.moveTo(6, 4); path.lineTo(6, 2.5); path.lineTo(10, 2.5); path.lineTo(10, 4);
        path.moveTo(4.5, 4); path.lineTo(5.2, 13.5); path.lineTo(10.8, 13.5); path.lineTo(11.5, 4);
        break;
    }
    p.drawPath(path);
    return QIcon(pm);
}
} // namespace

QWidget *MainWindow::buildSelectionBar()
{
    selBar_ = new QFrame;
    selBar_->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);   // a sáv nem szélesítheti a playlist paneljét
    selBar_->setObjectName("selectionBar");
    selBar_->setAttribute(Qt::WA_StyledBackground);
    theme::rawCss(selBar_);
    selBar_->setStyleSheet(QStringLiteral("#selectionBar { background: %1; border-bottom: 1px solid %2; }"
                                          "#selectionBar QLabel#selCount { color: %3; font-weight: 600; }"
                                          "#selectionBar QLabel#selTotal { color: %4; }"
                                          "#selectionBar QLabel#selKept { color: %5; }")
                               .arg(theme::c("#2a210c").name(), theme::c("#5a4417").name(), theme::c("#ffd88a").name(),
                                    theme::c("#e0c48a").name(), theme::c("#c9ae74").name()));
    auto *h = new QHBoxLayout(selBar_);
    h->setContentsMargins(12, 5, 6, 5);
    h->setSpacing(6);
    selCount_ = new QLabel;
    selCount_->setObjectName("selCount");
    selTotal_ = new QLabel;
    selTotal_->setObjectName("selTotal");
    QFont mono(theme::baseFamily());
    mono.setPixelSize(12);
    selTotal_->setFont(mono);
    selKept_ = new QLabel;
    selKept_->setObjectName("selKept");
    h->addWidget(selCount_);
    h->addWidget(selTotal_);
    h->addWidget(selKept_);
    h->addStretch(1);
    auto mk = [&](const QString &text, const QString &tip) {
        auto *b = new QPushButton(text);
        b->setFocusPolicy(Qt::NoFocus);
        b->setToolTip(tip);
        h->addWidget(b);
        return b;
    };
    const QColor fg = theme::c("#e8eaed"), red = theme::c("#ff8a84");
    selNext_ = mk(TR("Következőnek"), TR("A kijelölt sorok az adásban lévő elem után kerülnek, a mostani sorrendjükben"));
    selNext_->setIcon(selIcon(SelIcon::Next, fg));
    selEnd_ = mk(TR("A végére"), TR("A kijelölt sorok a lista végére kerülnek"));
    selEnd_->setIcon(selIcon(SelIcon::End, fg));
    selListen_ = mk(TR("Előhallgatás"), TR("Az első kijelölt sor előhallgatása"));
    selListen_->setIcon(selIcon(SelIcon::Listen, fg));
    selLib_ = mk(TR("Hangtárban"), TR("A kijelölt sorok elemeinek kijelölése a hangtárban"));
    selDel_ = mk(TR("Törlés"), TR("A kijelölt sorok törlése a playlistből (Delete); a lement és az adásban lévő marad"));
    selDel_->setIcon(selIcon(SelIcon::Trash, red));
    selDel_->setObjectName("danger");
    selMore_ = mk(TR("Több"), TR("További műveletek a kijelölt sorokkal"));
    auto *more = new QMenu(selMore_);
    more->addAction(selIcon(SelIcon::End, fg), TR("A lista végére"), this, [this] { moveRows(selectedRowIds(), rows_.size()); });
    more->addAction(selIcon(SelIcon::Listen, fg), TR("Előhallgatás (az elsőt)"), this, [this] { selListen_->click(); });
    more->addAction(TR("Kijelölés a hangtárban"), this, [this] { selLib_->click(); });
    selMore_->setMenu(more);
    auto *close = new QToolButton;
    close->setText(QStringLiteral("✕"));
    close->setAutoRaise(true);
    close->setFocusPolicy(Qt::NoFocus);
    close->setToolTip(TR("Kijelölés megszüntetése (Esc)"));
    close->setAccessibleName(TR("Kijelölés megszüntetése"));
    h->addWidget(close);

    connect(selNext_, &QPushButton::clicked, this, [this] { markNextRows(selectedRowIds()); });
    connect(selEnd_, &QPushButton::clicked, this, [this] { moveRows(selectedRowIds(), rows_.size()); });
    connect(selListen_, &QPushButton::clicked, this, [this] {
        const QVector<int> ids = selectedRowIds();
        if (ids.isEmpty()) return;
        selectRowId(ids.first());
        lastSelectionInLibrary_ = false;
        if (pflActive_) stopPfl();
        togglePfl();
    });
    connect(selLib_, &QPushButton::clicked, this, [this] {
        QVector<int> items;
        for (int id : selectedRowIds())
            if (const Row *r = rowById(id)) items << r->item.id;
        library_->selectItems(items);
    });
    connect(selDel_, &QPushButton::clicked, this, &MainWindow::removeSelected);
    connect(close, &QToolButton::clicked, this, [this] { table_->clearSelection(); });
    selBar_->installEventFilter(this);
    selBar_->hide();
    return selBar_;
}

void MainWindow::updateSelectionBar(const QVector<int> &ids)
{
    if (!selBar_) return;
    if (ids.size() < 2) {
        selBar_->hide();
        return;
    }
    qint64 frames = 0;
    int kept = 0;
    for (int id : ids)
        if (const Row *r = rowById(id)) {
            frames += runFrames(r->item, r->frames);
            if (r->state != Row::Pending && r->state != Row::Cued) ++kept;
        }
    // Ami elfér: minden gomb felirattal; ha nem, a „marad a helyén” megjegyzés nélkül; ha úgy sem, a két leggyakoribb
    // ikonként, a többi a „Több” menüben (keskeny dokk).
    const int avail = selBar_->parentWidget() ? selBar_->parentWidget()->width() : 10000;
    selBarWidth_ = avail;                              // ugyanekkora szélességnél nem számol újra (különben oda-vissza méretezne)
    selTotal_->setText(formatMs(frames * 1000 / eter::kRate));
    selKept_->setText(kept ? TR("· %1 lement vagy adásban lévő a helyén marad").arg(kept) : QString());
    auto apply = [&](int mode) {   // 0 teljes, 1 megjegyzés nélkül, 2 keskeny
        const bool narrow = mode == 2;
        selCount_->setText(narrow ? TR("%1 kijelölve").arg(ids.size()) : TR("%1 sor kijelölve").arg(ids.size()));
        selKept_->setVisible(kept && mode == 0);
        for (QPushButton *b : {selEnd_, selListen_, selLib_}) b->setVisible(!narrow);
        selMore_->setVisible(narrow);
        selNext_->setText(narrow ? QString() : TR("Következőnek"));
        selDel_->setText(narrow ? QString() : TR("Törlés"));
        selBar_->layout()->invalidate();
        return selBar_->layout()->sizeHint().width() <= avail;
    };
    if (!apply(0) && !apply(1)) apply(2);
    selBar_->show();
}

void MainWindow::selectAllPending()
{
    // Ctrl+A: csak a várakozó sorok (a lement, az adásban lévő, a fejlécek és az óraelválasztók nem).
    table_->clearSelection();
    QItemSelection sel;
    int first = -1;
    for (int v = 0; v < view_.size(); ++v) {
        if (view_[v].kind != ViewRow::Item || view_[v].row >= rows_.size()) continue;
        const Row &r = rows_[view_[v].row];
        if (r.state != Row::Pending && r.state != Row::Cued) continue;
        sel.select(table_->model()->index(v, 0), table_->model()->index(v, table_->columnCount() - 1));
        if (first < 0) first = v;
    }
    if (first < 0) return;
    table_->selectionModel()->select(sel, QItemSelectionModel::Select);
    table_->selectionModel()->setCurrentIndex(table_->model()->index(first, 0), QItemSelectionModel::NoUpdate);
    updateSelectionInfo();
}
