#pragma once
#include "RecorderDialog.h"
#include "SpotEditor.h"
#include "core/SmartMixConfig.h"
#include "core/Unattended.h"
#include "net/WebSync.h"
#include "net/RemoteControl.h"
#include "net/RemoteVt.h"
#include "audio/SmartMix.h"
#include "audio/Engine.h"
#include "db/Database.h"
#include "RequestsPanel.h"
#include "sched/Scheduler.h"
#include "sched/ExternalPlaylist.h"

#include <QColor>
#include <QDateTime>
#include <QElapsedTimer>
#include <QJsonArray>
#include <QMainWindow>
#include <QPointer>
#include <QThread>
#include <QHash>
#include <QSet>
#include <QVector>
#include <atomic>
#include <memory>
#include <thread>

class QAction;
class QComboBox;
class QDialog;
class QFrame;
class QLabel;
class QProgressBar;
class QPushButton;
namespace plbar { class HourBar; }
class QTimer;
class QToolButton;
class PlayerWidget;
class MeterWidget;
class SettingsDialog;
class InfoWindow;
class LibraryPanel;
class PlaylistTable;
class SchedulerPage;
class MixEditorPage;
class PlaylistEditorPage;
class CartwallPanel;
class ItemEditorDialog;
class TimedEventsPage;
class MiniMix;
class CountdownOverlay;
class QDockWidget;
class QToolButton;
class FileCheck;
class ProgramLogger;
namespace remote { class Server; class Connection; class Client; }
namespace remsync { class Source; }
class QJsonObject;
class QPainter;
class QStyleOptionViewItem;
class QStackedWidget;

struct DayPlan;               // core/DayPlan.h
class MainWindow : public QMainWindow {
    Q_OBJECT
public:
    enum Mode { Assist, Auto };

    MainWindow(Database *db, const QString &backendOverride = {}, QWidget *parent = nullptr);
    ~MainWindow() override;

    // A Beállítások ablak is ezeket használja.
    eter::Engine *engine() { return &engine_; }
    bool restartAudioNow();                                // a hangeszközök újraindítása kézzel
    QStringList deviceNames();
    // ch: az Engine csatornái (Player1, Player2, Player3, Pfl), illetve kCartRoute a cartwall.
    // A cartwallnál a "@player1" azt jelenti, hogy az A lejátszó kimenetét követi.
    static constexpr int kCartRoute = 3;
    static constexpr int kPlayers = 3;
    static eter::Engine::Channel playerChannel(int i)
    {
        return i == 0 ? eter::Engine::Player1 : i == 1 ? eter::Engine::Player2 : eter::Engine::Player3;
    }
    static QString playerLetter(int i) { return QString(QChar('A' + i)); }
    static QColor playerColor(int i);
    // Átmenetek: automatikus mix (zenék között) vagy a Mix editorban mentett beállítások.
    bool autoMix() const { return autoMix_; }
    void reloadMixSettings();   // az automatikus mix beállításai megváltoztak (Beállítások)
    class ChannelMixer *mixer() const { return mixer_; }
    class MixdownPage *mixdownPage() const { return mixdownPage_; }
    class StreamManager *streams() const { return streams_; }
    void showStreamPage();
    void applyMixerGains();
    void setAutoMix(bool on);
    QString routeOf(int ch) const { return ch == kCartRoute ? cartRoute_ : routes_[ch]; }
    QString backendSetting() const { return backend_; }
    // Kiegyenlítés a kimeneten (eszközönként; 0 = ki, 1 enyhe, 2 közepes, 3 erős). A beállítás a gépen marad.
    int outputPreset(const QString &device) const;
    bool previewShared() const;           // az előhallgatás az adás egyik kimenetén szól
    int previewPreset() const;
    void setPreviewPreset(int preset);
    void setOutputPreset(const QString &device, int preset);
    // Hangszínszabályzó kimenetenként; preview: a külön előhallgató kimeneté.
    stream::EqConfig outputEq(const QString &device, bool preview = false) const;
    void setOutputEq(const QString &device, const stream::EqConfig &cfg, bool preview = false);
    QString outputDeviceOf(int ch) const;      // az a kimeneti eszköz, amelyiken a csatorna szól
    void applyOutputProcessing();
    bool channelBusy(int ch);
    bool anythingPlaying();
    bool changeRoute(int ch, const QString &deviceName);
    bool changeBackend(const QString &backend);
    void refreshDeviceLists();

    // Elemek hozzáadása a playlisthez; at < 0: a végére.
    void appendItems(const QVector<int> &itemIds, int at = -1, int groupId = 0, const QString &groupName = {},
                     const QString &source = QStringLiteral("manual"));
    // Mentett playlist beillesztése blokként; at < 0: a végére.
    void insertSavedPlaylist(int savedPlaylistId, int at = -1);
    void toggleGroup(int groupId);
    PlaylistEditorPage *playlistPage() { return plPage_; }
    CartwallPanel *cartwall() { return cartPanel_; }
    // A hangtárelem szerkesztője; itemId <= 0: a kijelölt elem.
    ItemEditorDialog *openItemEditor(int itemId = 0);
    class CommandPalette *openCommandPalette();          // Ctrl+K
    class QuickVtDialog *openQuickVt();                  // Ctrl+R: gyors voice track
    void placeQuickVt(int itemId, int place);
    void cleanupTempVoiceTracksForTest() { cleanupTempVoiceTracks(); }
    void showRight(int view);         // 0: hangtár, 1: lejátszott elemek, 2: cartwall
    // A főablak lapjainak (füleinek) elrejtése (Beállítások → Lapok)
    static QVector<std::pair<QString, QString>> tabList();
    static QStringList hiddenTabs();
    static void setHiddenTabs(const QStringList &keys);
    void applyTabVisibility();
    // Munkaterek: sorrend, elférés (MainWindowSystem.cpp)
    static QStringList defaultTabOrder();
    static QStringList tabOrder();
    void applyTabOrder();
    QToolButton *tabButton(const QString &key) const;
    bool tabWanted(const QString &key) const;
    bool tabWantedKey(const char *key) const { return tabWanted(QLatin1String(key)); }
    void fitTabs();
    void openTabMoreMenu();
    // Vészhelyzet, állomásállapot, Rendszer oldal
    QString emergencyReason() const;
    void updateEmergency();
    void setEmergencyManual(bool on);
    void openEmergencyMenu();
    void syncEmergencyUi();
    bool emergencyOn() const { return emergencyOn_; }
    void setOffAir(bool on);
    QVector<struct SystemLine> systemStatus();
    QVector<struct SystemLine> systemDevices();
    void buildSystemPage();
    void sys123Test(const QString &dir);          // fejlesztéshez
    // Produkció (MainWindowProduction.cpp)
    void buildProductionPage();
    void updateProductionOutput();
    void openEditorFor(int itemId);               // reklámnál a Reklámszerkesztő, másnál az elemszerkesztő
    class SpotEditor *openSpotEditor(int itemId);
    class RecorderDialog *openRecorder(int targetId, int categoryId);
    void newSpot(bool withFile);
    void newSpotVersion(int srcId, int how);      // 0 hangfájlból, 1 felvétellel, 2 hang nélkül
    bool attachAudio(int id, const QString &path);
    void deleteItems(const QVector<int> &ids);
    void stopOtherPreviews(QObject *keep);
    void setupLoudness();
    void stopLoudness();
    void rebuildItemGains();
    class LoudnessScanner *loudness() const { return loudness_; }
    // Törlés, csomag, küldés, monitor (MainWindowTransfer.cpp)
    struct MonitorConfig {
        bool on = false;                          // külön monitor-kimenet
        QString device, input;                    // üres: az alapértelmezett
        int mode = 0;                             // 0 adás, 1 előhallgatás, 2 bemenet (mikrofon)
        double db = 0;
        bool muteOnMic = true;
        bool phones = false;                      // a fejhallgatóban (az előhallgatás kimenetén) az adás is, ha nincs előhallgatás
        double phonesDb = 0;
    };
    static MonitorConfig monitorConfig();
    static void setMonitorConfig(const MonitorConfig &c);
    QString applyMonitor();                       // az eszközök megnyitása; a hiba szövege (üres: rendben)
    void applyMonitorLevel();                     // csak a hangerő és a némítás
    QString monitorError() const { return monitorError_; }
    bool programOn(const QString &device) const;  // ezen a kimeneten az adás is szól
    void setupTransfer();
    void eraseExpired(bool force = false);
    void savePackage(const QVector<int> &ids);
    void readPackage(const QString &file);
    void sendItems(const QVector<int> &ids);
    void xfer125Test(const QString &dir, const QStringList &files);   // fejlesztéshez
    void prod124Test(const QString &dir, const QStringList &files);   // fejlesztéshez

    // A fő lejátszó alatti A/B/C sáv (a három lejátszó állapota és a voice track) ki- és bekapcsolása; megmarad.
    void setPlayerStripVisible(bool on);
    static bool playerStripVisible();
    // Dokkolható panelek (Ablakok menü): alaphelyzet, zárolás, mentett elrendezések.
    void resetLayout();
    void showPage(int page);              // 0 Adás, 1 Ütemező, 2 Mix editor, 3 Playlist szerkesztő, 4 Időzítések, 5 Mixdown, 6 Stream, 7 Reklám
    void setLayoutLocked(bool on);
    // Önálló (dokkolható) panelek ki- és bekapcsolása; kikapcsolva minden panel fixen az eredeti elrendezésben.
    void setDockingEnabled(bool on);
    // A többi fülön a lejátszó panelek (lejátszó, sáv, adásvezérlés, óra, keverő) is elrejtődnek (Beállítások → Megjelenés).
    static bool hidePlayersOnPages();
    static QString playlistDoubleClickAction();   // a playlist dupla kattintása: load, next, edit, preview, transition, none
    // A szám végi visszaszámláló (a lejátszó alján): ennyi másodperccel a vége előtt jelenik meg; 0 = soha.
    static int countdownSetting();
    void setCountdownSecs(int secs);
    int countdownSecs_ = countdownSetting();
    void setHidePlayersOnPages(bool on);
    bool dockingEnabled() const { return docking_; }
    static bool dockingSetting();
    bool layoutLocked() const { return layoutLocked_; }
    // Letisztult főablak (Elrendezés menü, Beállítások → Megjelenés): a menüsor a ☰ gomb alatt, a fejléc egy sor,
    // az Átmenetek és az Üzemmód az Adásvezérlésben, tömör keverő, zárolva címsor nélküli panelek, jobb szélső sáv a
    // Számkérések, Jegyzetek és Infó panelhez. Kikapcsolva a klasszikus főablak.
    void setFullScreen(bool on);
    qint64 onAirLeftMs();
    void sys122Test(const QString &dir, const QStringList &files);   // fejlesztéshez
    void log121Test(const QString &dir, const QStringList &files);   // fejlesztéshez
    QVector<int> editQueue_;                             // a „Mentés és új elem” után sorban szerkesztendő elemek
    void applyNexGenLayout();                            // az óra bal felül, mellette a lejátszó (a NexGen elrendezése szerint)
    void setCleanUi(bool on, bool fromUser = true);   // fromUser: zárolás és méretek az alaphoz (induláskor nem)
    bool cleanUi() const { return cleanUi_; }
    static bool cleanUiSetting();
    QDockWidget *dock(const QString &key) const { return docks_.value(key); }
    // Fejlesztői tesztekhez: a playlist újratöltése az adatbázisból, és ürítése kérdés nélkül.
    void reloadPlaylistForTest() { syncRowsFromDb(); reconcile(); refreshTable(); }
    void setAutoMixForTest(bool on) { autoMix_ = on; }
    void clearListForTest() { clearList(false); }
    QString noteTestForTest();      // jegyzetsor: kijelölés, kivágás, beillesztés, áthúzás, törlés
    void refreshTableForTest() { updateStartTimes(); }
    void parkSelectedForTest(bool park) { parkSelected(park); }
    QString adjustReportForTest();   // a pontos időre igazítás terve a következő fix pontra (MainWindowTiming.cpp)
    QStringList rowSummaryForTest() const
    {
        QStringList out;
        const char *st[] = {"vár", "kész", "SZÓL", "lejátszva", "kihagyva", "hiba"};
        for (const Row &r : rows_)
            out << QStringLiteral("%1[%2%3%4]").arg(r.item.title, QString::fromUtf8(st[std::clamp(int(r.state), 0, 5)]),
                                                 r.fixedAt.isValid() ? " FIX " + r.fixedAt.toString("HH:mm:ss") : QString(),
                                                 QString(r.timed ? QStringLiteral(" IDŐZ") : QString()) + (r.parked ? QStringLiteral(" ~") : QString()));
        return out;
    }
    int requestIndexForTest(int itemId, bool *moved) const { return requestInsertIndex(db_->item(itemId), moved); }
    int rowCountForTest() const { return int(rows_.size()); }
    int rowPlayerForTest(int index) const { return index >= 0 && index < rows_.size() ? rows_[index].player : -2; }
    int rowStateForTest(int index) const { return index >= 0 && index < rows_.size() ? int(rows_[index].state) : -1; }
    void loadRowIntoForTest(int index, int player) { if (index >= 0 && index < rows_.size()) loadRowInto(rows_[index].id, player); }
    void ejectClickForTest(int p);
    void runControlForTest(const QString &id) { runControl(id); }
    QString focusNameForTest() const;
    void stopPlayerForTest(int p);
    QString rowTitleForTest(int i) const { return i >= 0 && i < rows_.size() ? rows_[i].item.title : QString(); }
    bool playerLoadedForTest(int p) const;
    QString playerStatusForTest(int p) const;   // „pozíció ms, szól, halkul”
    int rowIdForTest(int index) const { return index >= 0 && index < rows_.size() ? rows_[index].id : -1; }
    void setTooltipsEnabled(bool on) { tooltipsOn_ = on; }
    void setModeKind(int kind);           // 0 Manuális, 1 Live Assist, 2 Automata
    int modeKind() const { return mode_ == Assist ? 0 : semi_ ? 1 : 2; }
    static QString modeName(int kind);    // a mód felirata, mindenhol ez (főablak, műsorvezetői nézet, napló)
    // Kézi módváltás (gomb, menü, gyorsbillentyű): ha a védelem szerint most kockázatos, az első nyomás csak rákérdez, a
    // váltáshoz 5 mp-en belül még egyszer kell. Igaz, ha váltott. A program saját váltásai a setModeKind-et hívják.
    bool requestModeKind(int kind, const QString &source, QWidget *anchor = nullptr);
    bool modeGuardAsks(QString *why = nullptr);   // rákérdezne-e most (Beállítások → Megjelenés → Üzemmódváltás)
    void toggleStopAfterForTest(int rowId) { toggleStopAfter(rowId); }
    bool stopAfterForTest(int rowId) const { return stopAfter_.contains(rowId); }
    void setPlaylistViewForTest(int view) { setPlaylistView(view); }
    void toggleMiniForTest(int rowId) { toggleMini(rowId); }
    QString startTimesForTest() const { return startText_.mid(0, 9).join(' '); }
    QString playersForTest();
    void reconcileForTest() { reconcile(); }
    void dropOnAirForTest();
    qint64 onAirLeftMsForTest() const;      // az adásban lévő elemből hátralévő idő (ms), −1: semmi sem szól        // a szóló lejátszók: cím, pozíció (mp), kiúszik-e (MainWindow.cpp)
    // Külső playlistek: a beállítások lapja ezen keresztül éri el; „Beolvasás most” (a jelentés sorai).
    ExternalPlaylists *externalPlaylists() { return &ext_; }
    QVector<ExtReport> runExternalNow();
    QVector<ExtReport> importExternalFile(const QString &path, QString *error);
    static void showExternalReport(QWidget *parent, const QVector<ExtReport> &reports);
    bool saveNamedLayout(const QString &name);
    bool loadNamedLayout(const QString &name);
    static QStringList namedLayouts();
    PlaylistTable *playlistTable() { return table_; }
    TimedEventsPage *eventsPage() { return eventsPage_; }
    bool following() const { return follow_; }
    void expandStandbyTransition();       // fejlesztői ellenőrzéshez: a készenlétben álló sor átmenetének lenyitása
    bool miniOpen() const;
    class MiniMixCanvas *miniCanvas();
    void setMode(Mode mode);
    SchedulerPage *schedulerPage() { return schedPage_; }
    MixEditorPage *mixPage() { return mixPage_; }
    void runScheduleRules() { applySchedule(); }
    void moveRow(int from, int to, bool outsideBlock = false);   // outsideBlock: a blokk fejléce elé ejtve
    LibraryPanel *library() { return library_; }
    QString debugState() const;         // fejlesztői ellenőrzéshez
    QString playerViewDebug() const;    // a látható lejátszó, a sáv és a Következő gomb (fejlesztéshez)
    QString rowStatusDebug() const;     // a sorok állapotfelirata (fejlesztéshez)

public slots:
    void next();                         // a Következő gomb: védett műsor közben kérdez
    void nextNow();                      // kérdés nélkül (pult, MIDI, távvezérlés)
    void toggleEndAfter();               // END: a szóló elem végigszól, utána a lejátszás megáll (minden üzemmódban); újra: visszavonás
    void fadeAndGo();                    // FADE + GO: a szóló elem kiúszik, és amikor elhalkult, indul a következő
    bool endArmed() const;
    bool fadingToNext() const { return fadeGoRow_ != 0; }

signals:
    void devicesChanged();

protected:
    void changeEvent(QEvent *e) override;   // stílusváltás (Beállítások → Megjelenés): a lejátszók színei
    void closeEvent(QCloseEvent *) override;
    void showEvent(QShowEvent *) override;
    bool eventFilter(QObject *obj, QEvent *ev) override;

public:
    class QMenu *createPopupMenu() override;   // jobb gomb a panelek fejlécén / a fülsoron

private:
    struct Row {
        int id = 0;                       // playlist_entries.id
        int playlistId = 0, playlistKey = 0;
        Item item;
        qint64 frames = 0;
        enum State { Pending, Cued, Playing, Played, Skipped, Failed } state = Pending;
        int player = -1;
        QDateTime startedAt;              // mikor került ténylegesen adásba
        QDateTime plannedAt;              // az induláskor becsült (tervezett) kezdés
        qint64 playedMs = -1;             // a lejátszott sor: ennyit szólt valójában
        int logId = 0;
        bool scheduled = false;           // az ütemező tette be
        int timed = 0;                    // időzített esemény: 1 = „Következőként”, 2 = „Azonnal indul”; 0 = nem az
        QDateTime fixedAt;                // fix kezdési időpont, ha van (kikapcsolt HARD időszakban üres)
        QDateTime fixedRaw;               // a playlistben megadott fix időpont
        int groupId = 0;                  // kézzel készített playlist blokkja; 0 = nincs
        QString groupName;
        // Ráfektetés: az elem nem a lejátszókon szól, hanem az előtte és utána álló elem átmenete fölött,
        // egy külön csatornán; a kezdése a két elem közti mix ponthoz képest.
        bool overlay = false;
        qint64 overlayOffsetMs = 0;
        double overlayDuckDb = 0;
        int overlayVoice = -1;            // szóló ráfektetett elem csatornája (0 vagy 1), különben −1
        QString note;                     // felirat a sor fölött (az órasémák „Jegyzet” eleme)
        ClockTrans trans;                 // az óraséma szerinti átmenet (belépés, kilépés)
        bool parked = false;              // kihagyva, de a helyén marad: nem szól, nem számít az időbe (Pending marad)
        int lock = 0;                     // 1: zárolt elem, 2: zárolt sorrend (az óra zárolása: rowLock())
        QString lockInfo;                 // ki, mikor, miért (JSON)
        int programId = 0;                // védett műsor eleme (programs.id)
        bool guarded = false;             // a műsor védett: fix pont, időzítés és az igazítás nem bántja
        int rot = 0;                      // cart-rotáció (Entry::rot)
        int rotCart = 0, rotOwn = 0;      // a sor saját száma és eleme, amíg a tartalék szám eleme áll benne
        int cartNo() const { return rotCart ? rotCart : item.cartNo; }
        bool natural = false;             // természetes lejátszás: a teljes fájl, csenddel, áttűnés nélkül
        bool live() const { return (state == Pending || state == Cued) && !parked; }
    };
    // A táblázat egy sora: playlist-sor, vagy egy blokk fejléce (row < 0; first/count: a blokk sorai).
    // Item: playlist-sor (row); Header: blokk fejléce (first, count); Hour: óraelválasztó (first: az óra első sora);
    // Wave: a fölötte lévő sor (row) lenyitott mini mix editora; Note: felirat az alatta lévő sor (first) előtt.
    struct ViewRow {
        enum Kind { Item, Header, Hour, Wave, Note };
        int row = -1, first = 0, count = 0;
        Kind kind = Item;
        int hourKey = 0;
    };
    QVector<ViewRow> view_;
    QSet<int> expanded_;                  // a kinyitott blokkok
    QVector<QString> startText_;          // a sorok „Kezdés" szövege
    void rebuildView();
    int insertIndexForView(int viewRow) const;
    int selectedHeaderRowId() const;      // a kijelölt blokkfejléc első sorának azonosítója, vagy −1
    // Reklámblokk-jelzés a fejlécen (MainWindowBlocks.cpp).
    struct BlockCheck { int adGroup = 0, state = 0; qint64 lengthMs = 0, goalMs = 0, diffMs = 0, due = 0; };
    struct BlockBadge { QString text, length, expected; QColor back, fore; };    // üres text: nincs jelzés
    QHash<int, BlockCheck> blockChecks_;  // playlist-csoport → állapot
    void updateBlockChecks();
    void jumpToBlock(int groupId);
    BlockBadge blockBadge(int first, int count) const;
    void selectRowId(int rowId);
    void onViewRowMoved(int from, int to);
    void moveBlock(int first, int count, int to);
    void ungroup(int first, int count);   // a sorok kikerülnek a blokkból (a playlistben maradnak)
    void playlistContextMenu(const QPoint &pos);
    qint64 lastToggleMs_ = 0;
    Row makeRow(const Entry &e) const;
    void syncRowsFromDb();
    void refreshPlaylistFromDb();         // a Frissítés gomb: a playlist újraolvasása az adatbázisból
    void applySchedule();
    void autoGenerate();
    void trimHistory();

    // Egy átmenet érvényes beállításai adáshoz: egyedi mix, a számok alapértelmezése vagy automatikus.
    struct MixPlan {
        qint64 mixOutFrames = -1;         // −1: még nem ismert (mix in pontnál ez a következő elem indulása: a kimenő mix pontja előtt)
        qint64 fadeStartFrames = -1;      // ≥ 0: a kimenő elem csak itt kezd halkulni (a Mix in miatt a következő korábban indult)
        int fadeOutMs = -1;               // −1: az általános kiúsztatás
        qint64 outEndFrames = -1;         // a kimenő elem beállított vége; −1: a mix ponttól úszik ki
        eter::FadeCurve curve = eter::FadeCurve::Quadratic;
        qint64 cueInFrames = -1;          // −1: a szám saját kezdőpontja
        int fadeInMs = 0;
        double startLevelDb = 0;
        int vtItemId = 0;                 // voice track az átmenet fölött
        qint64 vtOffsetMs = 0;
        double vtDuckDb = -9;
        bool saved = false;               // erre a párra mentett átmenet tartozik (Mix editor)
        bool nonMusic = false;            // nem zenei elem saját beállítás nélkül: a mix pontnál nem halkul
    };
    // A kimenő elem időzített vége: a mix pont után tovább szól, és a beállított végpontján úszik ki.
    struct OutFade { int rowId = -1; qint64 startFrame = 0; qint64 endFrame = 0; int fadeMs = 0;
                     eter::FadeCurve curve = eter::FadeCurve::Quadratic; };
    OutFade outFade_[kPlayers];
    int handedOver_[kPlayers] = {-1, -1, -1};   // ennek a sornak már elindult a következője (tovább szólhat)
    bool leaving(int player) const;
    bool soundingOn(int player) const;   // átadva, de teljes hangerővel szól tovább       // kiúszik, vagy már elindult utána a következő
    void runOutFades();
    void runVoiceTrack();
    void startVoiceTrack(int itemId, double duckDb);
    void endVoiceTrack(const QString &reason);
    MixPlan planFor(int outPlayer, int inPlayer);
    void limitToCueOut(MixPlan &plan, const Row &outRow, int outPlayer);
    void extendEndForPlan(int player, const MixPlan &plan);
    QString rowPlayerStatus(const Row &row) const;   // „ADÁSBAN · B”, „KIÚSZIK · A”, „KÉSZENLÉT · C”
    int autoMixMode(const Row *from, const Row *to, bool hasSaved) const;
    MixPlan planForBase(int outPlayer, int inPlayer);
    void applyMixIn(MixPlan &plan, int outPlayer, int inPlayer);
    void applyClockTrans(MixPlan &plan, int outPlayer, int inPlayer);
    ClockTrans effTrans(const Row &row) const;   // a sor érvényes átmenete (óraséma, elem, kategória)
    void reloadCatTrans();
    QHash<int, ClockTrans> catTrans_;            // a kategóriák alapértelmezett kilépése (csak a nem automatikusak)
    qint64 audibleEndFrame(int player);
    qint64 transAdvanceMs(int row, qint64 baseMs) const;
    void guardDeadAir(const float *playerPeak, float otherPeak);
    bool deadAirOn_ = true;
    int deadAirMs_ = 3000;
    qint64 deadSince_ = 0;
    bool autoMixApplies(const Row *from, const Row *to) const;   // automatikus mix érvényes erre a párra
    QSet<int> mixOff_;                    // ezekből a sorokból a mentett mix most nem érvényes (automatikus mix)
    bool tooltipsOn_ = true;
    QSet<int> stopAfter_;                 // „Megállás ez után”: ezek után a következő elem nem indul magától
    int endRow_ = 0, fadeGoRow_ = 0;      // END, illetve FADE + GO alatt álló szóló sor
    class QPushButton *endBtn_ = nullptr, *fadeGoBtn_ = nullptr;
    bool holdAfter(int player) const;     // a lejátszó szóló eleme után megáll a lejátszás
    bool fixFades(const Row &r) const;
    // Soft fix pont (az óra szlotja SOFT-ra állítva): nem vágja el a szólót, és ± ablakon belül érkezhet. Az ablakon
    // belül nincs kitöltés, rövidítés vagy csere, és a pont az ablak elejétől már indulhat (korábban is).
    bool isSoftFix(const Row &r) const;
    qint64 softLateMs(const Row &r) const;     // ennyivel később érkezhet a lista (ablakon túl: rövidítés)
    qint64 softEarlyMs(const Row &r) const;    // ennyivel korábban indulhat a pont (kSoftAnyMs: bármennyivel, soha nem vár)
    void refreshSoftGeneral() const;
    static QString softWindowText(qint64 earlyMs, qint64 lateMs);
    static constexpr qint64 kSoftAnyMs = 7LL * 86400000;
    mutable int softLateGen_ = -1, softEarlyGen_ = -1;
    mutable qint64 softWindowAt_ = 0;
public:
    // A fix pontok automatikus igazításának főkapcsolója (tartós, az adatbázisban: szerver módban minden gépen ugyanaz).
    bool fixAutoEnabled() const;
    QString overrunForecastForTest();
    void setFixAutoEnabled(bool on, const QString &source);
    QString fixAutoTestReport();
    QString diagSummary();                // a hibajelentés összegzéséhez: hang, adatbázis, üzemmód          // fejlesztéshez: a főkapcsoló minden útvonala (ETER_FIXAUTO_TEST)
private:
    QPushButton *fixAutoBtn_ = nullptr;
    QPushButton *fixOnBtn_ = nullptr;
    plbar::HourBar *hourBar_ = nullptr;          // 0–23 órasáv a playlist felett
    int hourPicked_ = 0;                         // a sávon választott óra, amíg kézzel el nem görgetnek
    void updateHourBar();
    void jumpToHour(int key);
    QAction *fixAutoAction_ = nullptr;
    int fixSyncTick_ = 0;
    void syncFixAutoUi();
    void toggleStopAfter(int rowId);
    void saveStopAfter();
    bool canStopAfter(int index) const;
    void updateMixPairs();
    void onMixSaved(const QVector<int> &itemIds);

    void buildUi();
    void buildMenus();
    QWidget *buildDeck();
    QWidget *buildPlaylistPanel();
    // Dokkolható panelek
    void setupDocks();
    void applyDefaultLayout();
    void applyDockCorners();
    bool restoreDocks(const QByteArray &state, int version);
    void toggleMaximize(QDockWidget *d);
    QByteArray liveLayoutState();         // az Adás elrendezése (akkor is, ha most más oldal látszik)
    QStringList liveVisibleDocks();       // a látható panelek (ugyanígy)
    void applyVisibleDocks(const QStringList &keys);
    QStringList maxVisible_;
    void fillWindowsMenu();
    void fillLayoutMenu(class QMenu *m);
    void fillPanelsMenu(class QMenu *m);
    class QAction *lockAction_ = nullptr;
    QHash<QString, QDockWidget *> docks_;
    QStringList dockOrder_;
    QList<QDockWidget *> liveHidden_;     // más oldalra váltáskor elrejtett Adás-panelek
    QByteArray liveRef_;                  // a dockRef_ a kilépéskor
    QSize liveRefSize_;
    QSize liveSize_;                      // az ablak mérete ugyanakkor
    QByteArray liveState_;                // az Adás elrendezése, amíg más oldal látszik
    // A panelek elrendezése abban a méretben, ahogy a felhasználó hagyta: az ablak átméretezése után ebből áll vissza.
    void windowResizing(const QSize &oldSize);
    void refitDocks();
    void forgetDockRef() { if (!refitting_) dockRef_.clear(); }
    QByteArray dockRef_;
    QStringList dockRefVisible_;
    QSize dockRefSize_;
    QTimer *dockRefTimer_ = nullptr;
    bool refitting_ = false;
    QByteArray maxState_;                 // a teljes méretre váltás előtti elrendezés
    QDockWidget *maxDock_ = nullptr;
    bool layoutLocked_ = false;
    bool docking_ = true;
    class QAction *dockingAction_ = nullptr;
    void applyDockFeatures();
    bool docksReady_ = false;
    bool layoutReapplied_ = false;        // az első megjelenés után még egyszer visszatöltve (a végleges ablakméretre)
    QByteArray savedDockState_;           // a legutóbb mentett elrendezés (csak változáskor ír)
    void saveDockLayout();                // az elrendezés mentése (időnként, kilépéskor, a rendszer leállásakor)
    QWidget *central_ = nullptr;
    QWidget *playlistPanel_ = nullptr;
    QWidget *ctlPanel_ = nullptr, *clockPanel_ = nullptr, *mixerPanel_ = nullptr;
    class QMenu *windowsMenu_ = nullptr;
    QToolButton *layoutBtn_ = nullptr;
    bool cleanUi_ = false;
    QToolButton *burgerBtn_ = nullptr, *cleanLayoutBtn_ = nullptr, *cleanPresenterBtn_ = nullptr, *gearBtn_ = nullptr;
    QToolButton *mixerToggle_ = nullptr;
    class QLabel *brandLabel_ = nullptr, *mixLabel_ = nullptr, *modeLabel_ = nullptr;
    class QBoxLayout *switchesLayout_ = nullptr, *mixSwLayout_ = nullptr, *modeSwLayout_ = nullptr;
    class QHBoxLayout *tabsLayout_ = nullptr;
    class QVBoxLayout *ctlLayout_ = nullptr;
    QWidget *switchesBox_ = nullptr;
    class QToolBar *rail_ = nullptr;
    QPushButton *plDel_ = nullptr, *plClear_ = nullptr, *plMore_ = nullptr;
    QList<class QShortcut *> altShortcuts_;
    void buildBurgerMenu(class QMenu *m);
    void updateDbStatus();
    void placeSwitches();
    void fitSwitches();                                    // a fejlécben: kapcsolók, vagy ha nem férnek el, egy menügomb
    void openSwitchMenu();
    class QToolButton *switchMenuBtn_ = nullptr;           // „Live Assist ▾”: üzemmód és átmenetek egy menüben
    QWidget *buildPflBar();

    void startAudio();
    // A hangkimenet őre (MainWindowAudio.cpp)
    void audioGuardTick();
    void routeToDefault();
    void restoreLostRoutes();
    void reapplyAudioExtras();
    bool programOutputDead(qint64 ms) const;               // az adás egyik kimenete sem él, vagy ennyi ideje nem hívta a rendszer
    QMap<int, QString> lostRoutes_;                        // kiesett kimenetek, amelyek helyett az alapértelmezett szól
    QSet<QString> lostSeen_;
    qint64 audioCheckMs_ = 0, audioDeadSince_ = 0, audioAliveSince_ = 0, audioNextTry_ = 0, audioLostMs_ = 0;
    int audioTries_ = 0;
    void tick();
public:
    void updateClock();
private:
    void updateShiftInfo(const QDateTime &now);     // óraátállítás jelzése az Óra panelen és az állapotsorban
public:
    void stationTimeChanged();                      // más időzóna: a lista és az ütemezés újraszámolása
private:
    QSet<int> shiftFollowers_;                      // a tavaszi átállítás miatt eltolt, sorban következő események
    QLabel *clockNote_ = nullptr, *shiftStatus_ = nullptr;
    eter::Shift shiftNext_;
    void stopAll();
    void openSettings();

    void openLog();
    void about();

    Row *rowById(int id);
    int indexOfRow(int id) const;
    int selectedRowId() const;
    int firstMovable() const;
    void refreshTable();
    void updateFlowIssues();
    QHash<int, QString> flowIssue_;       // playlist-sor → miért nem illik az előző zenéhez (tempó, hangnem)
    void updateStartTimes();
    void persistOrder();
    void reconcile();
    bool loadIntoPlayer(Row &row, int player);
    void onPlayerFinished(int player);
    void onPlayerEjected(int player);
    void syncRowStates();
    void removeSelected();
    // Jegyzetsor: az alatta álló elem felirata; mozgatható, törölhető, kivágható, másolható.
    int selectedNoteRowId() const;                       // a kijelölt jegyzetsor elemének azonosítója, vagy -1
    void copyNote(bool cut);
    void pasteNote();
    void setRowNote(int rowId, const QString &note);
    bool noteTargetOk(int rowIndex) const;
    void moveNoteTo(int rowId, int toView);
    QString noteClip_;
    void deleteKey(bool shift);           // Delete / Shift+Delete: a beállítás szerint törlés vagy kihagyás
    void parkSelected(bool park);         // kihagyás a helyén (park) vagy visszaállítás
    void parkRows(const QVector<int> &ids, bool park);
    void sweepParked();                   // a már elhaladt kihagyott sorok lezárása
    void clearList(bool ask = true);
    void startStandby(int fadeOutPlayer, int fadeMs);
    int standbyPlayer() const;
    int onAirPlayer() const;              // az adásban lévő (nem kiúszó) lejátszó; több közül a későbbi elem
    bool standbyIsEarlyFixed();
    void togglePfl();
    void stopPfl();
    void say(const QString &msg, int ms = 6000);
    // Hiba vagy figyelmeztetés: az állapotsoron és a hibanaplóban is (area: „Hang”, „Lejátszás”, …).
    void sayError(const QString &area, const QString &msg, int ms = 10000);
    void sayWarning(const QString &area, const QString &msg, int ms = 10000);

    Database *db_;
    eter::Engine engine_;
    QString backend_;
    QString routes_[eter::Engine::ChannelCount];
    QString cartRoute_ = QStringLiteral("@player1");
    bool applyCartRoute(std::string *err = nullptr);
    Mode mode_ = Assist;
    int fadeMs_ = 2500;

    PlayerWidget *players_[kPlayers] = {nullptr, nullptr, nullptr};
    QStackedWidget *playerStack_ = nullptr;   // a főablakban egyszerre egy lejátszó látszik
    class PlayerStrip *strip_ = nullptr;
    class QAction *stripAction_ = nullptr;      // az A/B/C állapota és a voice track
    int shownPlayer_ = 0;
    int pinnedPlayer_ = -1, pinnedOnAir_ = -2;               // a sávon kiválasztott lejátszó (egy ideig az látszik)
    qint64 pinnedAt_ = 0;
    void updatePlayerView();
    QPushButton *toPlayer_[kPlayers] = {nullptr, nullptr, nullptr};
    int activePlayers_ = kPlayers;
    class PresenterView *presenter_ = nullptr;
    QAction *presenterAction_ = nullptr;
    // Testreszabható gyorsbillentyűk (Shortcuts.h): a műveletek, amelyekre a beállított billentyű kerül.
    QAction *emergencyAction_ = nullptr;
    QHash<QString, QPointer<QAction>> scActions_;   // a menük újraépülhetnek: a törölt művelet kimarad
    void bindShortcut(const QString &id, QAction *a);
    void setupControlShortcuts();   // A/B/C indítás, kiúsztatás, cartwall gombok (menüpont nélküli műveletek)
    QList<QPointer<QDockWidget>> presenterHiddenDocks_;   // a nézet idejére elrejtett lebegő panelek
    bool askPresenterPin();
    bool autoMix_ = true;
    eter::SmartMixSettings smart_;
    mutable MixSettingsCache mixCache_;   // kategóriánként a mix sablon szerinti beállítások
    const eter::SmartMixSettings &smartFor(const Row *outRow) const
    {
        return outRow ? mixCache_.get(db_, outRow->item.categoryId).smart : smart_;
    }
    class ChannelMixer *mixer_ = nullptr;
    class MixdownPage *mixdownPage_ = nullptr;
    float vtPeak_[2] = {0.f, 0.f}, ovlPeak_[2] = {0.f, 0.f};   // a voice track és a ráfektetett elemek csúcsa (a mixerhez)
    QToolButton *mixAuto_ = nullptr, *mixEditor_ = nullptr;
    int vtItemShown_ = 0;
    QString vtTitle_;
    double vtDuckDbShown_ = 0;
    QVector<Row> rows_;

    PlaylistTable *table_ = nullptr;
    LibraryPanel *library_ = nullptr;
    QAction *paletteAction_ = nullptr;

    // Távoli vezérlés böngészőből (MainWindowRemote.cpp)
    void setupRemoteControl();
    void addRemoteKillAction(class QMenu *menu);
    remotectl::Result remoteExecute(const remotectl::Device &dev, const QString &cmd, const QJsonObject &args);
    RemoteControl *remoteCtl_ = nullptr;
    // Távoli mikrofonok (MainWindowRemoteMic.cpp)
    void setupRemoteMic();
    // Cart-számok (MainWindowNumbers.cpp)
    bool numbersInList_ = false, numbersOnPlayers_ = false;
    QPointer<class NumbersDialog> numbers_;
    QPointer<QDialog> loadNumber_;
    QString listTitle(const Item &it) const;
    void refreshRowNumbers();
    QString playerTitle(const Item &it) const;
    Item itemByNumber(const QString &text) const;
public:
    void applyNumberFormat();
    static QString who() { return lockWho(); }
    void openNumbers();
    void openLoadByNumber();
    QSet<int> missingItems() const { return missingItems_; }
private:
    // Cart-rotáció (MainWindowRotation.cpp)
    QSet<int> noVersion_;                              // rotáló sorok, amelyeknek a kezdésükkor nem lesz érvényes változata
    QPointer<class CartDialog> cartDlg_;
    void setRowItem(Row &row, const Item &it, int rot);
    void expectVersions();
    bool decideVersion(Row &row);
    QString rotChip(const Row &row) const;
    QString rotTip(const Row &row) const;
    int ownItem(const Row &row) const;
    void pinTyped(const QString &text, int rowId);
    void fixVersion(int rowId, int itemId);
    void rotateRow(int rowId);
    void addVersionMenu(QMenu &menu, const Row &row);
public:
    void openCart(int cartNo);
    int fixedRowsOf(int cartNo, bool rotate);
    void previewItem(int itemId);                      // másodszorra leállítja
private:
    // Voice track a böngészőből (MainWindowVt.cpp)
    RemoteVt *remoteVt_ = nullptr;
    QPointer<class VtInboxDialog> vtInbox_;
    QPushButton *vtInboxBtn_ = nullptr;
    void setupRemoteVt();
    void updateVtButton();
    bool vtGap(const Row &a, const Row &b) const;
    QVector<int> vtRows(int key) const;
    QJsonArray vtHours();
    QJsonObject vtHour(int key);
    bool vtAdjacent(const RemoteVt::Take &t, QString *why) const;
    bool placeTake(RemoteVt::Take &t, bool byHand, QString *why);
    bool vtAsRecorded(int fromItem, int toItem, int vtItem) const;
public:
    RemoteVt *remoteVt() const { return remoteVt_; }
    void openVtInbox();
    bool approveTake(const QString &id, QString *why);
    void previewTake(const QString &id);
private:
    void updateRemoteMicDock();
    void addPresenterMicBar();
    QJsonObject remoteMicInfo();
    class RemoteMic *remoteMic_ = nullptr;
    class RemoteMicPanel *remoteMicPanel_ = nullptr;
    class QToolBar *remoteMicTb_ = nullptr;
    class RemoteMicBar *remoteMicBar_ = nullptr;
    int remoteMicWasOn_ = -1;           // −1: még nem indult
    QLabel *remoteCtlStatus_ = nullptr;
    QPushButton *remoteLiveBtn_ = nullptr;
    QAction *remoteKill_ = nullptr;
    QString remoteLastCmd_;
    QJsonArray remoteCarts_;
    QHash<int, QString> remoteCatColors_;     // kategória → szín a böngészős lapnak
    QElapsedTimer remoteCartsAge_;
    QPointer<QDialog> remoteStop_;
public:
    RemoteControl *remoteControl() const { return remoteCtl_; }
    RemoteMic *remoteMic() const { return remoteMic_; }
    eter::Engine &engineForTest() { return engine_; }
    void reconfigureRemoteMic();
    QString remoteMicTest(const QString &what);         // fejlesztéshez
    void reconfigureRemoteControl();
    QJsonObject remoteRow(int i) const;
    QJsonObject remoteSchedQuery(const QString &what, const QJsonObject &args);                                   // MainWindowWebSchedule.cpp
    remotectl::Result remoteSchedOp(const remotectl::Device &dev, const QString &cmd, const QJsonObject &args);
    QJsonObject remoteLogQuery(const QString &what, const QJsonObject &args);     // a böngészős Napló és Riportok
    remotectl::Result remoteLogOp(const remotectl::Device &dev, const QString &cmd, const QJsonObject &args);
    QJsonObject remoteQuery(const QString &what, const QJsonObject &args);
    void buildRemoteLib();
    std::shared_ptr<struct RemoteLib> remoteLib_;
    bool remoteLibBusy_ = false, remoteLibStale_ = true;
    QJsonObject remoteControlState();
private:
    // Kijelölési sáv (két vagy több kijelölt playlist-sornál)
    QWidget *buildSelectionBar();
    void updateSelectionBar(const QVector<int> &ids);
    QFrame *selBar_ = nullptr;
    int selBarWidth_ = -1;
    QLabel *selCount_ = nullptr, *selTotal_ = nullptr, *selKept_ = nullptr;
    QPushButton *selNext_ = nullptr, *selEnd_ = nullptr, *selListen_ = nullptr, *selLib_ = nullptr, *selDel_ = nullptr,
                *selMore_ = nullptr;
public:
    void selectAllPending();              // Ctrl+A a playlistben (fejlesztői ellenőrzéshez is)
    void devAdExpireTest(int campaignId); // fejlesztéshez: a késve induló reklámok kihagyása (ETER_ADEXP_TEST)
private:

    // Visszavonás a playlistben (Szerkesztés → Visszavonás, Ctrl+Z): a kézi módosítások előtti és utáni állapot a
    // még várakozó sorokról. A visszavonás csak ezekhez nyúl: ami azóta lement vagy adásban van, az marad.
    struct UndoRow {
        int entryId = 0, itemId = 0, playlistId = 0, playlistKey = 0, groupId = 0;
        QString groupName;
        int fixedStartS = -1;
        bool overlay = false;
        qint64 overlayOffsetMs = 0;
        double overlayDuckDb = 0;
        QString note;
        ClockTrans trans;
        bool scheduled = false;
        bool parked = false;
        int lock = 0;
        QString lockInfo;
        int rot = 0;
    };
    struct UndoStep {
        QString who;                       // a távoli szerkesztő, aki a lépést tette (üres: a stúdió)
        QString label;
        QVector<UndoRow> before, after;
    };
    QVector<UndoStep> undo_, redo_;
    QVector<UndoRow> hourClip_;
    // A playlist sorainak vágólapja (Ctrl+C, X, V); a sorok közti mentett átmenettel együtt. entryId: a sor akkori azonosítója.
    struct ClipRow {
        UndoRow row;
        Transition mix;                   // az előtte álló másolt sorból ide vezető mentett átmenet (toEntryId = 0: nincs)
        int mixFrom = -1;                 // annak helye a vágólapon
        bool block = false;               // a teljes blokk a vágólapon van: beillesztve is blokk marad
    };
    QVector<ClipRow> rowClip_;
    bool rowClipCut_ = false;             // kivágás utáni első beillesztés: áthelyezés (a fix idő és az ütemezett jelleg marad)
    void copyRows(bool cut);
    void pasteRows(int rowId, bool after);  // rowId: ehhez a sorhoz képest (−1: a kijelölt sor, ennek híján a lista vége)
    void addClipMenu(class QMenu &menu, int firstRowId, int lastRowId = -1);
    QHash<QString, QVector<UndoRow>> remoteClips_;   // a távoli szerkesztők másolt órája (mindenkinek külön)
    QString undoWho_;
    // HARD pontok be- és kikapcsolása időrend szerint
    struct HardEvent { int timeS = 0, days = 127; bool on = true; };
    QVector<HardEvent> hardEvents_;
    int hardManual_ = -1;
    qint64 hardManualAt_ = 0;
    QString hardSig_;                     // a legutóbb betöltött beállítás (másik gép is átállíthatja)
    QAction *hardAction_ = nullptr;
    void loadHardTime();
    bool hardActiveAt(const QDateTime &t) const;
    void applyHardTime(Row &r) const;
    void hardTimeChanged();
    void setHardTimeManual(bool on);
    void openHardTimeDialog();
    bool swapRow(int rowId, int itemId);
    int copyHour(int playlistId);
    int clearHour(int playlistId);
    int pasteHour(int playlistId, bool replace);
    UndoStep pendingUndo_;
    int undoBusy_ = 0;
    QHash<int, int> undoRemap_;            // visszaállított sor: a régi azonosító → az új
    QAction *undoAction_ = nullptr, *redoAction_ = nullptr;
    QVector<UndoRow> undoSnapshot() const;
    void beginUndo(const QString &label);
    void endUndo();
    void applyUndo(const UndoStep &step, bool undo);
    void updateUndoActions();
    friend struct PlaylistUndo;
    friend struct LockGate;
    friend class Access;
public:
    void undoPlaylist();
    void redoPlaylist();
    int undoCount() const { return int(undo_.size()); }   // fejlesztői ellenőrzéshez
private:
    QLabel *listInfo_ = nullptr, *listHint_ = nullptr;
    class StudioClock *studio_ = nullptr;
    class QFrame *station_ = nullptr;
    class QLabel *stationName_ = nullptr, *stationStatus_ = nullptr;
    class QBoxLayout *clockTop_ = nullptr;
    class QWidget *dateRowW_ = nullptr;
    QString stationText_;
    class AirProgress *airProgress_ = nullptr;
    int stationState_ = -1;
    void updateStationId();
    QLabel *clock_ = nullptr, *date_ = nullptr, *toHour_ = nullptr, *masterDb_ = nullptr;
    MeterWidget *master_ = nullptr;
    QPushButton *nextBtn_ = nullptr, *pflBtn_ = nullptr;
    QToolButton *modeAuto_ = nullptr, *modeAssist_ = nullptr, *modeSemi_ = nullptr;
    bool semi_ = false;                   // Auto módban: a „Megállás ez után” jelölőt tiszteletben tartja (Live Assist)
    int armedMode_ = -1;                  // rákérdezés alatt álló módváltás (−1: nincs)
    qint64 armedAt_ = 0;
    QTimer *armTimer_ = nullptr;
    int loggedMode_ = -1;                 // az utoljára jelzett mód (−1: induláskor nem jelez)
    QString modeSource_;                  // honnan jött a váltás (a naplóhoz)
    void disarmMode();
    void updateModeButtons();
    class QAction *fullScreenAction_ = nullptr;
    Qt::WindowStates beforeFull_;
    QAction *autoAction_ = nullptr;
    QLabel *pflTitle_ = nullptr;
    QProgressBar *pflProgress_ = nullptr;
    QComboBox *pflOutput_ = nullptr;
    QLabel *audioStatus_ = nullptr, *dbStatus_ = nullptr;
    QTimer *timer_ = nullptr;
    bool pflActive_ = false;
    bool lastSelectionInLibrary_ = false;
    int clockDivider_ = 0;
    QDateTime chainBase_;                 // a várakozó elemek becsült kezdésének alapja
    QPointer<SettingsDialog> settings_;
    InfoWindow *info_ = nullptr;
    class MidiControl *midi_ = nullptr;
    void setupMidi();
    void faderStartControl(const QString &id, bool open, bool ends);
    class ConsoleControl *console_ = nullptr;       // keverőpult, Ember+ (MainWindowConsole.cpp)
    QPushButton *consoleBtn_ = nullptr;
    void setupConsole();
    QVariant consoleState(const QString &state);
    class QAction *infoAction_ = nullptr;
    QPointer<QDialog> logDialog_;
    QPointer<ItemEditorDialog> itemEditor_;
    QString monitorError_;
    QPointer<SpotEditor> spotEditor_;
    QPointer<RecorderDialog> recorder_;
    class ProductionPage *prodPage_ = nullptr;
    class LoudnessScanner *loudness_ = nullptr;
    QTimer *gainTimer_ = nullptr;
    QPointer<class QuickVtDialog> quickVt_;
    Scheduler scheduler_;
    ExternalPlaylists ext_;          // külső playlistek (figyelt mappa)
    SchedulerPage *schedPage_ = nullptr;
    QStackedWidget *stack_ = nullptr;
    QWidget *schedWindow_ = nullptr, *mixWindow_ = nullptr;   // az Ütemező és a Mix editor külön ablaka
    QWidget *schedHost_ = nullptr, *mixHost_ = nullptr;       // a helyük a főablakban (nagy képernyőn)
    bool separatePageWindows() const;
    QWidget *makePageWindow(QWidget *page, const QString &title, const QString &key);
    class AdsPage *adsPage_ = nullptr;
    QToolButton *tabAds_ = nullptr;
    QToolButton *tabProd_ = nullptr;
    QToolButton *tabLog_ = nullptr, *tabSystem_ = nullptr, *tabMore_ = nullptr;
    QWidget *logBar_ = nullptr;                          // a Napló két oldalának váltója
    int lastLogPage_ = 3;
    QVector<QToolButton *> tabsOver_;                    // a sávba ki nem férő lapok (⋯ menü)
    bool fittingTabs_ = false;
    bool fitQueued_ = false;                               // egy igazítás már vár a sorára
    QElapsedTimer fitBurst_;                               // a fülsor gyors egymásutáni változásai (végtelen kör ellen)
    int fitChanges_ = 0;
    void queueFit();
    bool fitSettling(bool changed);
    void ownToolBarLines();
    class SystemPage *systemPage_ = nullptr;
    QPushButton *emergencyBtn_ = nullptr;
    QAction *offAirAction_ = nullptr;
    bool emergencyManual_ = false, emergencyOn_ = false, emergencyAck_ = false, emergencyFlash_ = false, offAirManual_ = false;
    int emergencyTick_ = 0;
    QString emergencyWhy_;
    qint64 lastSoundMs_ = 0;
    qint64 soundCheckedMs_ = 0;           // a hangszint utolsó mérése: a csend eddig ítélhető meg (a fő szál elakadása nem csend)
    QElapsedTimer upTime_ = [] { QElapsedTimer t; t.start(); return t; }();
    QToolButton *tabLive_ = nullptr, *tabSched_ = nullptr, *tabMix_ = nullptr, *tabEvents_ = nullptr, *tabMixdown_ = nullptr;
    TimedEventsPage *eventsPage_ = nullptr;
    QVector<TimedEvent> events_;
    void runTimedEvents();
    void fireTimedEvent(const TimedEvent &e, const QDateTime &at);
    Item pickTimedItem(const TimedEvent &e, const QDateTime &at);
    QHash<int, int> timedEntries_;     // időzített eseményből bekerült bejegyzések: 1 = következőként, 2 = azonnal
    void saveTimedEntries();
    void dropTimedEntry(int entryId);
    void markEjected(int player);
    QSet<int> timedStarted_;           // Asszisztált mód: már elindított „Azonnal indul” sorok
    int pendingStartRowId_ = -1;          // időzítve indítandó sor, amint készenlétbe kerül
    QDateTime pendingStartUntil_;
    // A playlist követi az adásban lévő elemet, amíg kézzel el nem görgetik róla.
    bool follow_ = true, programmaticScroll_ = false;
    int followedRowId_ = -1;
    QElapsedTimer listTouched_;            // mikor nyúltak utoljára a playlisthez
    void returnToPlaying();                // egy ideje senki nem nyúlt az elgörgetett listához: vissza a szóló elemhez
    int followTargetView() const;          // az adásban lévő (ennek híján a készenlétben álló) elem sora a táblázatban
    bool followTargetVisible() const;
    void followPlaying();
    void markNext(int rowId);
    // Több kijelölt sor (Ctrl / Shift + kattintás)
    QVector<int> selectedRowIds() const;
    void selectRowIds(const QVector<int> &ids);
    void moveRows(const QVector<int> &ids, int to);
    void markNextRows(const QVector<int> &ids);
    void updateSelectionInfo();
    QString listInfoBase_;
    void jumpToPlaying();
    // Lenyitható mini mix editor: a sor és a következő elem átmenete.
    int expandedRowId_ = -1;
    QPointer<MiniMix> mini_;
    int miniView_ = -1;
    int nextPlayableAfter(int index) const;
    void toggleMini(int rowId);
    void updateMini();
    void placeMini();                                      // a mini szerkesztő a lenyitott sor helyére
    QSet<int> customFrom_, vtFrom_;       // azok a sorok, amelyekből egyedi mix (illetve voice track) visz a következőbe
    QHash<int, int> customPairs_;         // kézzel beállított átmenetek: a bejövő sor → a kimenő sor
    // Asszisztált módban a kézzel beállított átmenet (Mix editor, mini mix editor) a mix pontnál magától indítja a
    // következő elemet (Beállítások → Automatikus mix; alapból ki). A többi elem továbbra is a műsorvezetőre vár.
    bool assistAutoTrans_ = false;
    bool assistAutoGo(int fromRowId) const { return assistAutoTrans_ && mode_ != Auto && customFrom_.contains(fromRowId); }
public:
    void paintPlaylistRow(QPainter *p, const QStyleOptionViewItem &opt, int v) const;
    void paintPlaylistRowAt(QPainter *p, const QStyleOptionViewItem &opt, int v) const;   // a fenti, már méretezett rajzolása
    double playlistScale() const { return plPx_ / 13.0; }
    QString plFont_;                                   // a playlist betűcsaládja (üres: az alkalmazásé)
    int plPx_ = 13;                                    // a playlist betűmérete (px); a sormagasságok ezzel arányosak
    int playlistView() const { return playlistView_; }
    void setPlaylistView(int view);               // 0: normál, 1: tömör, 2: kártya
private:
    int playlistView_ = 0;
    QPushButton *viewBtn_[3] = {nullptr, nullptr, nullptr};
    int playlistRowHeight(ViewRow::Kind kind) const;
    void applyRowHeights();
public:
    // A playlist betűtípusa és mérete (Beállítások → Megjelenés, gépenként): azonnal érvényesül.
    void applyPlaylistFont();
    void applyListFonts();                                 // a hangtár és a cartwall betűmérete
    static QString playlistFontFamily();
    static int playlistFontPx();
private:
    MixEditorPage *mixPage_ = nullptr;
    PlaylistEditorPage *plPage_ = nullptr;
    CartwallPanel *cartPanel_ = nullptr;
    QStackedWidget *rightStack_ = nullptr;
    class ServerSync *sync_ = nullptr;
    class ArtistInfoService *artistInfo_ = nullptr;
    QLabel *sqlStatus_ = nullptr;
    class ServerMonitor *dbMonitor_ = nullptr;
    void setupUiCustom();
    // Felhasználónkénti munkaterek (MainWindowUsers.cpp)
public:
    static constexpr int kDockVersion = 1;                // a mentett panelelrendezés változata
    void notify(const QString &t) { say(t, 5000); }
    void startWorkspaces();                               // a főablak megjelenése után
    void flushWorkspaceState();                           // a panelek mostani állapota a beállításokba
    void applyWorkspaceLive(bool keepModified = false);                           // a beállítások kívülről változtak: a felület újra
    void updateUserButton();
    void openUserSwitch(const QString &uid = {});
    bool saveWorkspace(bool asNew);
    bool switchWorkspace(const QString &uid, const QString &sid);   // uid üres: az állomás munkatere
    void checkStationGroups();                            // az állomás közös beállításait itt átírták: mindenkinek, vagy vissza
    bool workspaceModified();
private:
    void fillUserMenu(class QMenu *m);
    void watchDockGeometry();
    int storedPlaylistView();
    bool transitionNear();
    bool loadWorkspace(const QString &uid, const QString &sid);
    int wsSwitchToken_ = 0;                               // egy újabb váltás a várakozót leváltja
    class QToolButton *userBtn_ = nullptr;
    QPointer<class QDialog> userDialog_;
    QByteArray wsDock_;                                   // a panelek állapota a betöltéskor (azonos ablakmérettel)
    QSize wsDockSize_;
    bool wsReady_ = false, wsSettling_ = false, wsKeepModified_ = false;
    QList<QPointer<QToolButton>> uiProfileBtns_;
    QToolButton *cleanUiProfileBtn_ = nullptr;
    QDockWidget *uiCustomDock_ = nullptr;
    QWidget *uiOverlay_ = nullptr;
    QFrame *dbBar_ = nullptr;
    QWidget *dbBarTb_ = nullptr;
    QLabel *dbBarText_ = nullptr;
    QPushButton *dbBarBtn_ = nullptr;
    bool dbOnline_ = true;
    bool dbWriter_ = true;
    bool dbLostWriter_ = false;      // egy másik gép vette át (nem a felhasználó indult olvasóként)
    QString dbWriterName_, dbError_;
    qint64 dbMs_ = 0, dbWriterAge_ = 0;
    bool dbBackupRunning_ = false;
    bool playoutHeld_ = false;       // csak olvasó gép: manuális mód, időzítések nélkül
    void holdPlayout();
    void expireLateAds();
    int adMaxDelayMin_ = 0;
    qint64 adDelayReadAt_ = 0;
    QHash<int, qint64> adDue_;       // playlist-sor → a reklámblokk tervezett kezdete (0: nem reklám)
    QSet<int> extDuringLoad_;
    bool extCatsDuringLoad_ = false;
    QVector<QPointer<QThread>> dbThreads_;   // futó háttérszálak (mentés, betöltés): kilépéskor megvárja        // a háttérben töltés közben részlegesen átvett elemek (a betöltés után újra)
    // Külső változások gyűjtése (nagy hangtár: egy sorozatnyi szkript-írás egyszer frissít), háttérben töltés.
    QSet<QString> extTables_;
    QSet<int> extIds_;
    bool extAll_ = false, extLoading_ = false, extReloadAgain_ = false;
    class QTimer *extTimer_ = nullptr;
    qint64 extFirstMs_ = 0;
    void flushExternalChanges();
    void reloadItemsInBackground();
    void updateDbUi();
    QToolButton *tabSettings_ = nullptr;
    QToolButton *tabPl_ = nullptr;
    // Stream enkóderek (Stream fül; Eszközök → Stream enkóder…) és a fülsor STREAM jelzője.
    class StreamManager *streams_ = nullptr;
    class StreamPage *streamPage_ = nullptr;
    QToolButton *tabStream_ = nullptr, *streamBadge_ = nullptr;
    QSet<QString> streamInputs_;                       // a megnyitott hangkártya-bemenetek
    std::vector<float> inBuf_;
    void syncStreamInputs();
    void updateProgramTap();
    void updateStreamBadge();
    int mixVersion_ = 0, planVersion_ = -1, planFrom_ = -2, planTo_ = -2;
    Transition planTransition_;
    bool vtPlaying_ = false;
    int vtLogId_ = 0;
    int vtDoneTo_ = -1;                   // ehhez a bejövő sorhoz a voice track már elindult
    struct { int toRowId = -1; int player = -1; qint64 startFrame = 0; int itemId = 0; double duckDb = -9; } vtPending_;
    double vtDuckGain_ = 1.0;
    // Ráfektetett elemek
    struct OverlayVoice { int rowId = -1; int logId = 0; double duckGain = 1.0; };
    OverlayVoice ovl_[eter::Engine::kOverlayVoices];
    // A ráfektetett elem kezdete a bejövő elem kezdetéhez képest. Az ütemező sweepere „az intró végére” beállításnál úgy indul, hogy az intró végén
    // (az ének kezdetén) érjen véget; kézzel megadott eltolásnál az marad.
    qint64 overlayStartMs(const Row &ovl, const Row *next) const;
    // A ráfektetett elem (sweeper) a közvetlenül utána álló számhoz tartozik. Beszúrásnál a hely a hozzá tartozó ráfektetések elé kerül,
    // hogy ne kerüljön közéjük más szám; kivételnél a ráfektetés is kimarad.
    int beforeOverlays(int index) const;
    QVector<int> overlaysOf(int index) const;
    bool overlayTargets(int index, int *a, int *c) const;   // aktív ráfektetés: az előtte (a) és utána (c) álló elem
    bool overlayActive(int index) const { return overlayTargets(index, nullptr, nullptr); }
    void runOverlays();
    bool startOverlay(Row &row);
    void endOverlay(int voice, const QString &reason);
    void applyDuck();
public:
    // A sor ráfektetése az előtte és utána álló elem átmenetére (vagy a ráfektetés megszüntetése).
    bool setRowOverlay(int rowId, bool on, qint64 offsetMs = 0, double duckDb = 0);
    void loadRowInto(int rowId, int player);           // kézi betöltés egy lejátszóba
    // Távoli szerkesztés: a beállítások szerint elindítja vagy leállítja a szolgáltatást.
    void configureRemote();
    QString remoteStatus() const;
    QJsonObject remoteState() const;                   // a playlist élő állapota a szerkesztőknek
    void setupRemoteSync();                            // a távoli szerkesztők adatbázis-másolata (MainWindowSync.cpp)
    bool remoteSyncOp(const QJsonObject &m, remote::Connection *c);
    // Távoli Napló (MainWindowSchedule.cpp): a generált napok a szerkesztőknek, és a műveleteik
    bool remoteScheduleOp(const QJsonObject &m, remote::Connection *c);
    QString applyRemoteSettings(const QJsonObject &m, remote::Connection *c);
    // Távoli Reklám és Kérések (MainWindowAds.cpp), és a módosítások naplója
    bool remoteAdsOp(const QJsonObject &m, remote::Connection *c);
    bool remoteLiveOp(const QJsonObject &m, remote::Connection *c);      // MainWindowLive.cpp
public:
    void setRemoteLiveForTest(bool on);
    void stretchTest(const QString &dir);
    void dstTest(const QString &dir);               // fejlesztéshez: őszi és tavaszi óraátállítás (ETER_DST_TEST)
private:
    bool remoteLiveUsers_ = false;                                       // van „Élő vezérlés” jogú távoli szerkesztő
    QDateTime remoteLiveSince_;
    void noteRemote(remote::Connection *c, const QString &area, const QString &what);
    void remoteRequestsSoon();
    QJsonObject remoteRequests() const;
    QVector<RequestsPanel::Request> requestList(RequestsPanel::State *state) const;
    void openRemoteLog();
    QTimer *remoteRequestsTimer_ = nullptr;
    void remoteDaysSoon();
    void sendRemoteDays(bool all);
    std::unique_ptr<struct DayBackend> dayOps_;
    QTimer *remoteDaysTimer_ = nullptr;
    struct SentDay { size_t rows = 0, times = 0; qint64 at = 0; };
    QHash<int, SentDay> sentDays_;   // igaz: ez a kérés oda tartozott
    remsync::Source *remoteSync_ = nullptr;
    // Üres: sikerült; különben a hiba szövege. c: a kérő kapcsolat (a jogai miatt); reply: a válasz további mezői.
    QString applyRemoteOp(const QJsonObject &m, remote::Connection *c = nullptr, QJsonObject *reply = nullptr, const QByteArray &blob = {});
    QString applyUpload(const QJsonObject &m, remote::Connection *c, QJsonObject *reply, const QByteArray &blob = {});
public:
    static QString uploadFolder();
private:
private:
    CountdownOverlay *countdown_ = nullptr;
    void updateCountdown();
public:
    QString countdownText() const;                     // fejlesztéshez: a visszaszámláló állapota
private:
    // Hiányzó fájlok: a várakozó elemek (és voice trackjeik) fájljainak ellenőrzése háttérszálon.
    FileCheck *fileCheck_ = nullptr;
    QSet<QString> missing_;                            // a playlist elérhetetlen fájljai
    QSet<int> missingItems_;                           // hangtárelemek elérhetetlen fájllal (az ütemező kihagyja őket)
    QTimer *fileCheckTimer_ = nullptr, *fileRecheckTimer_ = nullptr;
    QPushButton *missingBtn_ = nullptr;
    QPointer<QDialog> missingDialog_;
    QSet<int> warnedMissing_;                          // ezekre a sorokra már szólt
    void requestFileCheck();
    int missingInPlaylist() const;
    void showMigrationReport();
    // Figyelt mappák (Beállítások → Figyelt mappák): a bennük lévő elemek fájljának változása az adatbázisba kerül.
    class FolderWatch *folderWatch_ = nullptr;
    class QFileSystemWatcher *watchFs_ = nullptr;
    QTimer *watchTimer_ = nullptr, *watchSoon_ = nullptr;
    QStringList watchFolders_;
    void scanWatchedFolders();
    void onWatchChanges(const QVector<struct WatchChange> &changes);
public:
    void reloadWatchedFolders();         // a beállítás változott
    static QStringList watchedFolders();
    void scanWatchedFoldersNow() { scanWatchedFolders(); }
    QString playerPathForTest(int p) const;
private:
    void onFilesChecked(const QStringList &checked, const QSet<QString> &missing);
    void updateMissingUi();
    bool rowMissing(const Row &r) const;
    void removeRows(const QVector<int> &rowIds);
public:
    void showMissingFiles();
    void scanLibraryFiles();
    QStringList missingTitles() const;                 // fejlesztéshez: a hiányzó fájlú várakozó sorok
    void checkFilesNow() { requestFileCheck(); }
private:
    // Pontos időre igazítás: a fix idejű elemekhez képest mennyit késik vagy siet a playlist.
    struct FixInfo {
        int rowId = 0;
        QDateTime fixedAt, arrive;                     // a fix időpont, és amikor a sor magától odaérne
        qint64 diffMs = 0;                             // > 0: ennyi hiányzik (csend lenne); < 0: ennyivel túllóg
        qint64 softMs = 0;                             // soft pontnál: ennyivel később érkezhet (ms), különben 0
        qint64 softEarlyMs = 0;                        // soft pontnál: ennyivel korábban indulhat (kSoftAnyMs: bármennyivel)
        bool soft = false;                             // soft fix pont (az ablaka 0 is lehet)
        qint64 rawDiffMs = 0;                          // az eltérés időnyújtás nélkül
        qint64 stretchMs = 0;                          // időnyújtás: összesen ennyivel hosszabb (> 0) vagy rövidebb (< 0)
        int stretchSongs = 0;                          // ennyi zenén elosztva; kézi módban csak javaslat
        bool inWindow() const { return soft && (diffMs >= 0 ? diffMs <= softEarlyMs : -diffMs <= softMs) && (softMs > 0 || softEarlyMs > 0); }
    };
    QVector<FixInfo> fixes_;
    // Töltelék (trans.filler): a fix pont előtti hiányt tölti ki, ott kiúszik. A becsült tényleges ideje (sor → ms).
    QHash<int, qint64> fillerMs_;
    QHash<int, qint64> runMs_;                             // sor → ennyi után indul a következő (tényleges játékidő)
    int lengthMode_ = 0;                                   // a Hossz oszlop: 0 = teljes, 1 = tényleges, 2 = mindkettő
    bool fixAutoFollows() const;                           // az Auto igazítás az üzemmódot követi
    int fixAutoOverride_ = -1;                             // ekkor a kézi átkapcsolás a következő módváltásig; −1 = nincs
    int nextLiveAfter(int index) const;                    // a következő még várakozó, nem ráfektetett sor; −1 = nincs
    bool fillerBeforeFix(int index) const;                 // töltelék, és közvetlenül utána a jövőbeli fix pont jön
    void markFiller(int rowId);
    // Időnyújtás (MainWindowStretch.cpp)
    struct StretchCfg { bool on = false; double limit = 0.03; int songs = 3; bool first = false; } stretchCfg_;
    qint64 stretchCfgAt_ = 0;
    const StretchCfg &stretchCfg();
    QHash<int, double> stretch_;                           // sor → tervezett tempó (1,02 = 2 %-kal gyorsabb)
    QHash<int, int> stretchFor_;                           // sor → melyik fix pontért
    QSet<int> catNoStretch_;                               // kategóriák, amelyekben tiltva van (a szülőtől örökölve is)
    int stretchLogged_ = 0;
    bool canStretch(const Row &r) const;
    void planStretch(int fixIndex, int from, QVector<QDateTime> &at, const QVector<qint64> &advance, QDateTime &t, FixInfo &f);
    void applyStretch();
    double rowTempo(const Row &r) const;
    QString stretchText(const Row &r) const;
    QString stretchTip(const Row &r) const;
    void setRowNoStretch(int rowId, bool off);
    QString fixBarTextForTest() const;
    bool dropMisplacedFillers(int fixIndex);
    QString lengthText(const Row &row) const;              // a Hossz oszlop szövege
    QString lengthMain(const Row &row, QString *sub) const;   // külön: ami elöl áll, és (sub) alatta a teljes hossz
    // Túllógásnál: a fix pont előtti, még el nem indult sorok közül azok, amelyek a fix időpontig már nem férnek el
    // (a becsült kezdésük a fix időpont előtti fél percnél későbbi). „Kihagyás a fix pontig” gomb.
    QVector<int> rowsPastFix(int fixRowId, const QDateTime &fixedAt) const;
    QFrame *fixBar_ = nullptr;
    QLabel *fixText_ = nullptr;
    QPushButton *fixBtn_ = nullptr;
    // Fix pontonként az automatikus igazítás állapota: hányszor igazított, mikor próbálta utoljára, és a fix pont
    // előtti sorok „lenyomata” – ha a playlist megváltozik (pl. kézzel törölnek belőle), azonnal újra megnézi.
    QHash<int, qint64> removedByHand_;   // elem → mikor vették ki kézzel a playlistből (a kitöltés ne tegye vissza)
    void cleanupTempVoiceTracks();       // az egyszer használatos gyors voice trackek törlése lejátszás után
    int tempVtTick_ = 0;
    bool autoRemoving_ = false;          // az automatikus igazítás töröl (nem kézi)
    struct AutoFixState { int applied = 0; qint64 lastTry = 0, lastGapTry = 0, lastPoorTry = 0; size_t sig = 0; qint64 sigAt = 0; };
    QHash<int, AutoFixState> autoFixed_;
    QPointer<QDialog> fixDialog_;
    void updateFixBar();
    void autoAdjustFixes();
    bool replacePoorFiller(int fixRowId, const QString &how);     // csonka töltelék a fix pont előtt: pontosabb csere, vagy kikerül
public:
    QString applyAdjustForTest();
    // ETER_FIXFILL_TEST: az igazítás ismételt lefuttatása után a fix pont előtti elem: mennyi szól el belőle, és mennyi a hossza (ms).
    std::pair<qint64, qint64> fixFillForTest(int fixItemId);
    // ETER_AUTOSWAP_TEST: ugyanígy lefuttatja az igazítást, és visszaadja a fix pont előtti, adásba kerülő sorokat (sor, elem) és az eltérést (ms).
    std::pair<QVector<std::pair<int, int>>, qint64> autoSwapForTest(int fixItemId);
    void clearPlaylistForTest();
    void dropOrphanJingles(int fixRowId, const QSet<int> &removed, bool automatic = false);
    QString skipUntilFixForTest();
private:
    const FixInfo *nextFix() const;
    static qint64 rowAirMs(const Row &r);
public:
    // Igazítás a fix ponthoz: kimaradó sorok (a fix pont előtt, az ütemező tette be őket) és helyettük vagy
    // mellettük beszúrt elemek, hogy a fix elem a lehető legpontosabban érkezzen.
    struct AdjustPlan {
        QVector<int> remove;                           // playlist-sorok
        QVector<Item> add;                             // a fix elem elé
        qint64 afterMs = 0;                            // az eltérés utána (> 0: hiány, < 0: túllógás)
        qint64 trimMs = 0;                             // > 0: az utolsó betett elem töltelék, ennyivel rövidebben szól
        qint64 cost = 0;
        bool poor = false;                             // a töltelék nagy része nem szólna el: csak végszükségben
        int tier = 0;                                  // a zenei folyam: 0 = illik, 1 = csak a tempó, 2 = az sem
        bool changes() const { return !remove.isEmpty() || !add.isEmpty(); }
    };
    AdjustPlan planAdjust(int fixRowId, qint64 diffMs, int categoryId, bool allowRemove, const QSet<int> &avoidItems = {}, int swapBudget = -1) const;
    int autoRemovedSongs(int fixRowId) const;   // ennyi ütemezett dalt vett már ki az automatika a fix pont előtt
    // Hiánynál előbb az automatika saját kivételeit veszi vissza (a betett elemei helyére is). Igaz, ha visszavett valamit.
    bool restoreAdjusted(int fixRowId, qint64 diffMs);
    // Soft pont az ablakán túl késve: egyetlen ütemezett zene kivétele, amely nélkül a legközelebb ér a célhoz.
    AdjustPlan planSoftShorten(int fixRowId, qint64 diffMs, qint64 earlyMs, qint64 lateMs) const;
    QVector<int> removableBeforeFix(int fixIndex) const;   // a kivehető (ütemezett, még messze lévő) zenei sorok
    QString softAdjustReportForTest();
    qint64 adjustCost(qint64 diffMs) const;
    // A fix pont körüli zenei szomszédok: az előtte álló zenei sorok indexei (az első aktívtól), és az utána következő
    // első zenei sor indexe (−1, ha nincs). A ráfektetett elemek nem számítanak.
    void musicAround(int fixIndex, QVector<int> *before, int *after) const;            // mennyire rossz egy eltérés (a tervek összevetéséhez)
    bool adjustAcceptable(qint64 diffMs) const;        // a tűrésen belül van-e
    // automatic: az igazítás magától dolgozik – amit kivesz, az a helyén parkol, és mindkettő nyomot hagy (ClockTrans::adjust).
    void applyAdjust(int fixRowId, const AdjustPlan &plan, bool automatic = false);
    void setRowAdjust(Row &r, int adjust);                 // a nyom a sorban és az adatbázisban
    void takenByHand(const QVector<int> &ids);             // kézzel nyúltak hozzá: innen a kezelőé, a kikapcsolás nem bántja
    void fixAutoSwitched(bool was);                        // a kapcsoló vagy az üzemmód változása után
    void releaseAutoAdjust();                              // kikapcsoláskor: a kivett sorok vissza, a betett kitöltők ki
    void storeFixOverride() const;
    QVector<Item> fillPool(int fixRowId, int categoryId, const QSet<int> &avoidItems = {}) const;   // beszúrható számok
    bool gapFillOne(int fixRowId, qint64 gapMs, qint64 *left = nullptr, const QSet<int> &avoid = {}, int *picked = nullptr);       // hiány: egy szám, amely kitölti (kicsit túllóghat)
    QHash<int, QDateTime> plannedStart_;
    int forcePlaylistId_ = 0, forcePlaylistKey_ = 0;   // a Playlist szerkesztő napi nézete: ebbe az órába kerüljön               // a várakozó sorok becsült kezdése
    int defaultFillCategory(int fixRowId) const;
    void openFixDialog(int fixRowId = 0);
    void jumpFix(int dir);
    QString fixDebug() const;                          // fejlesztéshez
    void removeRowsForTest(const QVector<int> &rowIds) { removeRows(rowIds); }   // fejlesztéshez (kézi törlés)
    QString deleteBeforeFixForTest()   // fejlesztéshez: a következő fix pont előtti sor törlése, a címét adja vissza
    {
        const FixInfo *f = nextFix();
        const int at = f ? indexOfRow(f->rowId) : -1;
        if (at < 1) return {};
        const QString title = rows_[at - 1].item.title;
        removeRows({rows_[at - 1].id});
        return title;
    }
private:
    // Adásrögzítés (logger)
    std::unique_ptr<ProgramLogger> logger_;
    QString talkInput_;                                  // a beszédfelvétel megnyitott hangkártya-bemenete (null: nincs)
    bool talkPrevMic_ = false;
    std::unique_ptr<class TalkRecorder> talk_;           // a beszéd automatikus felvétele (alapból kikapcsolva)
    int keepPlayed_ = 30;                                // ennyi lejátszott elem marad a playlistben
    QHash<QString, int> playerMap_;                      // elemfajta → lejátszó (üres: ki van kapcsolva)
    bool musicPlaying() const;                           // szól-e most zenei elem (a beszédfelvétel feltételéhez)
    class NowPlaying *nowPlaying_ = nullptr;
    class LibraryAnalyzer *analyzer_ = nullptr;
    qint64 nowIdleSince_ = 0;              // mióta nem szól semmi (a rövid szünetek nem számítanak)
    void updateNowPlaying();
    QLabel *loggerStatus_ = nullptr;
    std::vector<float> tapBuf_;
    void pumpLogger();
public:
    void configureLogger();                            // a beállítások szerint indítja vagy leállítja
    void applyStoragePaths();                          // mappaváltás után (Beállítások → Tárhely és mappák)
    void checkStoragePaths();                          // nem elérhető mappa jelzése; visszatéréskor újra oda ment
    void watchStoragePaths();                          // időzített ellenőrzés (a próba külön szálon fut)
    // Adásrögzítés hangkártya-bemenetről.
    QString loggerInput_;                              // a megnyitott bemenet (null: nincs megnyitva)
    QString loggerProbe_;                              // a beállítási lap szintmérőjéhez megnyitott bemenet (null: nincs)
    bool loggerLost_ = false;                          // a rögzítés bemenete nem ad jelet
    QElapsedTimer loggerSeen_, loggerRetry_, loggerSilence_;
    QHash<QString, QPair<float, float>> inputPeaks_;   // a beolvasott bemenetek csúcsa (bal, jobb)
    bool loggerWantsInput() const;
    void watchLoggerInput();
public:
    bool loggerInputLost() const { return loggerLost_; }
    // A beállítási lap szintmérője: a bemenet megnyitása (null: bezárás) és a csúcsszint az utolsó olvasás óta.
    bool setLoggerProbe(const QString &device, QString *err = nullptr);
    QPair<float, float> takeInputPeak(const QString &device) { return inputPeaks_.take(device); }
    QStringList streamsUsingInput(const QString &device) const;
private:
    QStringList lostStorage_;
    QString talkFolder_;
    bool storageProbing_ = false;
    QLabel *storageStatus_ = nullptr;
public:
    QString loggerStatus() const;
    static QString loggerWhen(const QDateTime &t);
    ProgramLogger *logger() const { return logger_.get(); }
    void applyClockStyle();                              // az Óra panel kinézete (Beállítások → Óra: clock/…)
    void applyStationStyle();                            // az állomásazonosító (Beállítások → Állomás és rendszer)
    void applyLengthMode();                              // a playlist Hossz oszlopa (Beállítások → Megjelenés)
    void applyControlSize();                             // alacsony lejátszógombok (Beállítások → Megjelenés)
    void refreshPlaylistView() { refreshTable(); }       // a playlist újrarajzolása (például a lejátszott sorok színe)
    static QString formatDateLong(const QDate &d);       // a dátum a beállított formátumban (ui/dateFormat)
    void configureTalk();                                // a beszédfelvétel beállításainak (talk/…) betöltése
    QString talkStatus() const;
    bool anyPlaying() const;
    // „Most szól” kiírás (fájl, Icecast): a beállítások mentése után újraolvassa őket.
    void configureNowPlaying();
    // Adatbázis exportálása (konzisztens másolat) és importálása (ellenőrzés, biztonsági mentés, újraindítás).
    bool exportDatabase(QWidget *parent);
    void importDatabase(QWidget *parent);
    QString databaseSummary() const;
    Database *database() const { return db_; }
    // Külső SQL szerver (fő tároló, helyi tartalékkal): a háttérszál, és az állapota az állapotsorban.
    void setServerSync(class ServerSync *sync);
    class ServerSync *serverSync() const { return sync_; }
    // Külső szerver mód (MainWindowServer.cpp): figyelő, kiesés és visszatérés, csak olvasó mód, napi mentés.
    void startServerMode(bool writer);
    // A felület testreszabása (MainWindowUiCustom.cpp).
    void openUiCustomizer();
    void closeUiCustomizer();
    void applyExternalChanges(const QStringList &tables, const QList<int> &itemIds = {}, bool allItems = true);
    bool serverWriter() const { return dbWriter_; }
    void takeOverServer();
    void serverBackupNow(bool manual);
    class ArtistInfoService *artistInfo() const { return artistInfo_; }
    void openSettingsPage(const QString &title);   // a Beállítások egy lapja (a fül felirata)
    void toggleInfoWindow();
    class MidiControl *midiControl() const { return midi_; }
    class ConsoleControl *console() const { return console_; }
    PlayerWidget *playerWidget(int i) const { return i >= 0 && i < kPlayers ? players_[i] : nullptr; }   // fejlesztéshez
    // A használt lejátszók száma (2: A, B; 3: A, B, C). Gépenkénti beállítás (players/count), alapból 3.
    // Két lejátszónál a C nem kap elemet, és eltűnik a felületről, amint elhallgatott.
    int playerCount() const { return activePlayers_; }
    void setPlayerCount(int n);
    bool playerUsable(int i) const { return i >= 0 && i < activePlayers_; }
    // Első beállítás varázsló (FirstStartWizard): új telepítéskor magától, különben az Eszközök menüből.
    void openFirstStartWizard();
    void maybeRunFirstStartWizard();
    void afterFirstStartWizard(const QStringList &folders, bool openStream);
    // Műsorvezetői nézet (PresenterView): F11, Ablakok menü, a menüsor jobb oldali gombja.
    void setPresenterMode(bool on);
    bool presenterMode() const;
    struct PresenterState presenterState();
    void reloadPresenterSettings();
    class PresenterView *presenterView() const { return presenter_; }
    InfoWindow *infoWindow(bool create = true);
    void refreshPlayersArtistInfo();     // a lejátszók előadói adatai újra (be- vagy kikapcsolás után)
    // A program indulásakor: ha importálásra váró fájl van, az lép az adatbázis helyére. Üres: rendben (vagy nem volt).
    static QString applyPendingImport(const QString &dbPath);
    // A párbeszédablakok nélküli lépések (a tesztek is ezeket hívják).
    bool exportDatabaseTo(const QString &target, QString *err = nullptr);
    bool stageDatabaseImport(const QString &source, QString *err = nullptr, QString *backupPath = nullptr);
    void relaunch(const QStringList &args);
    QString nowPlayingStatus() const;
    class NowPlaying *nowPlaying() const { return nowPlaying_; }
    class LibraryAnalyzer *analyzer() const { return analyzer_; }

    // Weboldal: „Most szól”, „Következő számok” és számkérés (Beállítások → Weboldal). MainWindowRequests.cpp
    void configureWeb();
    class WebSync *webSync() const { return web_; }
    // Webhookok (Beállítások → Webhookok) és a Mikrofon (ON AIR) gomb. MainWindowMic.cpp
    class Webhooks *webhooks() const { return webhooks_; }
    // Frissítés-kezelő (MainWindowUpdateCheck.cpp)
    class UpdateCheck *updateCheck() const { return update_; }
    void showUpdateDialog();
    bool micOn() const { return micOn_; }
    void setMic(bool on, const QString &reason = QString());
    void toggleMic();                    // ha bármi él (a távoli mikrofon is), mindent zár
    void reloadMicSettings();
    void applyShortcuts();   // a beállított billentyűk a műveletekre (a Gyorsbillentyűk oldal változásakor is)
    void focusPane(int pane);
    void runControl(const QString &id);   // MIDI-gomb vagy gyorsbillentyű: next, play_a, fade_b, cart_3…
    void openRequestsDialog();
    void approveRequest(int requestId);            // web_requests.id
    void rejectRequest(int requestId);
    int pendingRequestCount() const;
    bool requestAlert() const { return requestAlert_; }
    int heldRequestCount() const;
    void clearRequestAlertForTest() { clearRequestAlert(); }
    void releaseHeldForTest() { releaseHeldRequests(); }
    void ageAutoQueuedForTest(int secs) { for (qint64 &t : autoQueuedAt_) t -= secs; }
    bool isRequestRow(int entryId) const { return requestEntries_.contains(entryId); }
    // fejlesztéshez: a weboldalról érkezett kérések feldolgozása hálózat nélkül
    void injectRequestsForTest(const QVector<std::pair<int, int>> &remoteAndItem);
private:
    void setupUpdates();
    class UpdateCheck *update_ = nullptr;
    QToolButton *updateBtn_ = nullptr;
    void setupMic();
    void updateMicView();
    void fireTrackHooks();
    bool micKeyEvent(class QKeyEvent *k, bool press);
    bool micKeyMatches(const class QKeyEvent *k) const;
    class Webhooks *webhooks_ = nullptr;
    int hookRowId_ = -1;                           // a webhookoknak legutóbb jelzett adásban lévő sor (0: szünet)
    qint64 hookIdleSince_ = 0;
    QPushButton *micBtn_ = nullptr;
    QLabel *micBadge_ = nullptr;                   // „ON AIR · 0:42” az óra alatt
    void updateMicState(const QString &reason);      // a stúdió és a távoli mikrofonok együtt
    bool micOn_ = false, micLocal_ = false;
    qint64 micSince_ = 0;
    int micLogId_ = 0;
    float micGain_ = 1.f, micTarget_ = 1.f;        // a lejátszók halkítása, amíg a mikrofon be van kapcsolva
    QTimer *micRamp_ = nullptr, *micAutoOff_ = nullptr;
    struct MicConfig { bool button = true; QString key = QStringLiteral("F8"); bool ptt = false; double duckDb = -12;
                       int rampMs = 400; int autoOffMin = 10; bool log = true; } micCfg_;
    class WebSync *web_ = nullptr;
    WebSync::Track webNow_;
    bool webHasNow_ = false;
    QSet<int> requestEntries_;                     // a kérésként betett playlist-sorok
    QToolButton *requestsBtn_ = nullptr;
    QPointer<QWidget> requestsDlg_;      // a Számkérések panel tartalma
    QTimer *requestTimer_ = nullptr;
    // Kérésáradat elleni védelem
    QList<qint64> autoQueuedAt_;                   // mikor kerültek be magától kérések a playlistbe (unix mp)
    QList<qint64> arrivalTimes_;                   // mikor érkeztek kérések (unix mp, az utolsó percből)
    bool requestAlert_ = false;                    // riasztás: a kérések feldolgozása áll, amíg a műsorvezető nem törli
    void releaseHeldRequests();
    void noteRequestArrival();
    void clearRequestAlert();
    void initWeb();
    void updateWeb();
    void onWebRequests(const QVector<std::pair<int, int>> &remoteAndItem);
    bool queueRequest(const WebRequest &r);
    int requestInsertIndex(const Item &item, bool *moved = nullptr, qint64 extraMs = 0) const;
    bool infoFromList_ = false;                          // az Infó panel „Kijelölt” módja: a playlist vagy a hangtár kijelölése az utolsó
    int infoRow_ = -1;
    // Hook-ajánló (MainWindowHooks.cpp)
    struct HookWork;
    QString hookDir() const;
    QVector<const Row *> hookSongs(int row, const HookPromo &h, const QSet<int> &taken) const;
    void hookTick();
    void renderHook(const HookWork &work);
    void hookRendered(const HookWork &w, bool ok, qint64 ms, const QString &err);
    void cleanHookFiles();
    qint64 hookNextMs_ = 0;
    bool hookBusy_ = false;                              // egyszerre egy készül
    QHash<int, QString> hookWant_;                       // elem → a legutóbb látott sorrend
    QHash<int, QPair<QString, qint64>> hookFailed_;      // elem → (sorrend, mikor próbálja újra)
    QSet<int> hookParked_;                               // sorok, amelyeket ajánlható szám híján tett félre
    std::shared_ptr<std::atomic<bool>> hookStop_ = std::make_shared<std::atomic<bool>>(false);
    std::thread hookThread_;
    // A kérés elé tett jingle vagy sweeper (Beállítások → Weboldal): a sora → a kért szám sora. Együtt mozog, marad ki és törlődik vele.
    QHash<int, int> requestJingles_;
    Item pickRequestJingle();
    QVector<int> withRequestJingles(const QVector<int> &ids) const;
    void tidyRequestJingles();
    void saveRequestJingles() const;
    void checkRequests();
    void updateRequestsButton();
    void refreshRequestsDialog();

    remote::Server *remote_ = nullptr;
    // Feltöltések a szerkesztőkből: azonosító → a készülő fájl
    struct Upload {
        QPointer<remote::Connection> conn;
        std::shared_ptr<class QFile> file;
        QString path, name, title;
        qint64 size = 0, received = 0;
        int categoryId = 0;
        bool voiceTrack = false, fileOnly = false;
        QJsonObject pack;                             // másik Éter küldte: az elem minden adata
        int conflict = 0;                             // itempack::Conflict
    };
    QHash<int, Upload> uploads_;
    int nextUpload_ = 1;
    // Tartalék playout: a fő gép oldalán az adatbázis-másolat küldése, a tartalék oldalán az átvétel és a visszaadás.
    QTimer *snapshotTimer_ = nullptr;
    QJsonObject remoteSnapshot(QByteArray *blob);
    void sendSnapshot();
    void sendPrefs(remote::Connection *c = nullptr);   // a tartalékoknak; c nélkül mindnek, ha változott
    QByteArray sentPrefs_;
    QString applyHandback(const QJsonObject &m);
    remote::Client *origin_ = nullptr;                // tartalékként adásban: a fő playout figyelése
    QFrame *handbackBar_ = nullptr;
    QLabel *handbackText_ = nullptr;
    QString originHost_;
    QStringList relaunchArgs_;
public:
    // A tartalék átveszi az adást: a megadott sor a megadott helyről szól (ha még tart), automata üzemmódban.
    void takeOver(int entryId, qint64 positionMs);
    // A fő playout figyelése az átvétel után; ha újra elérhető, a Visszaadás gomb visszaadja neki az adást.
    void watchOrigin(const QString &host, quint16 port, const QString &user, const QByteArray &salt, const QByteArray &key,
                     const QStringList &relaunchArgs);
    void handBack();
private:
    QTimer *remoteStateTimer_ = nullptr, *remoteLibTimer_ = nullptr;
    int remoteTick_ = 0;
    QString remoteError_;
    QLabel *schedStatus_ = nullptr;
    class QToolButton *extStatus_ = nullptr;   // „Külső playlist: 15:00 betöltve”
    void updateExtStatus();
    // Védett műsorok (MainWindowProgram.cpp)
public:
    struct ProgramSpec {
        QString name;
        QDateTime start;
        QVector<int> items;
        GuardSettings set;
    };
    int insertProgram(ProgramSpec spec, QString *err);       // a műsor azonosítója, 0: hiba
    bool restoreProgram(int id);                             // a tervezett műsor kivétele, az eredeti visszaállítása
    void endProgramNow(int id);                              // befejezés, vissza a normál műsorra
    void resumeProgram(int id, const QString &how);          // újraindítás után: clock, pos, start, next, normal
    void openProgramDialog(int id, const QDate &date = {});  // 0: új
    void askEndProgram(int id);
    void showProgramAside(int id);
    static qint64 programItemMs(const Item &it, bool natural);
    // Az újraindítás utáni folytatás helye; idx < 0: a műsor addigra véget ért.
    struct ProgramPoint { int idx = -1; qint64 posMs = 0; QString title; };
    ProgramPoint programPoint(const Program &p, const QString &how, const QDateTime &at) const;
    const Program *programById(int id) const;
private:
    QVector<Program> programs_;                              // a tervezettek és a futó
    QHash<int, qint64> programSaved_;                        // műsor → a haladás legutóbbi mentése (ms)
    QHash<int, int> programCur_;                             // műsor → a legutóbb mentett szóló sor
    QSet<int> programEnding_;                                // a műsor utáni rész már elő van készítve
    QSet<int> programMiss_;                                  // a műsor miatt kimaradó sorok (előrejelzés)
    int programHoldRow_ = -1;                                // e sor után megáll („megáll, és a kezelőre vár”)
    int programResume_ = 0;                                  // újraindítás után erre a műsorra vár a döntés
    QPointer<QDialog> programAsk_;
    QFrame *programBar_ = nullptr;
    class ProgramProgress *programLine_ = nullptr;
    QLabel *programTitle_ = nullptr, *programInfo_ = nullptr, *programNext_ = nullptr;
    QPushButton *programEndBtn_ = nullptr, *programMissBtn_ = nullptr;
    QWidget *buildProgramBar();
    void updateProgramBar();
    void loadPrograms();
    void protectRow(Row &r) const;
    void applyReservations();
    bool programHold() const;                                // a fix pontok és az időzítések most várnak
    const Program *programAt(const QDateTime &t) const;      // védett műsor, amelybe ez az időpont esik
    void programTick();
    void saveProgramProgress(Program &p, bool items);
    QVector<int> missAfterProgram(int from, const QDateTime &end, const Program &p) const;
    void prepareProgramEnd(int id, const QDateTime &end, bool normal = false);
    void closeProgram(int id);
    void addProgramMissed(Program &p, const QDateTime &at, const QString &title, bool event);
    QStringList programMissedLines(const Program &p) const;
    QString programAfterText(const Program &p) const;
    void askProgramNext(int id);
    void checkProgramResume();
    void askProgramResume(int id);
    void fireProgramEvent(const TimedEvent &e, const QDateTime &at);
    int lastGenerateMinute_ = -1;
    // Napi generálás: a hátralévő órák kis adagokban készülnek (hogy az átmenetek közben ne akadjon meg semmi).
    QVector<QDateTime> dailyQueue_;
    GenerateResult dailyTotal_;
    void checkDailyGenerate(const QDateTime &now);
    void stepDailyGenerate(const QDateTime &now);
    int lastGenerateLogHour_ = -1;   // óránként egy naplósor az automatikus generálásról
    int topUpBlockedHour_ = -1;      // a lista hossza szerinti pótlás ebben az órában nem talált elemet
    bool waitingForFixed_ = false;
    // Őrszem (automata mód): ha semmi sem szól, és nem a kezelő állította meg, néhány másodperc múlva indul a következő.
    qint64 stallSince_ = 0;
    bool stoppedByUser_ = false;          // Mindent leállít / távoli megállítás: az őrszem nem indít
    bool hadPlayback_ = false;            // ebben a futásban szólt már valami (indításkor az őrszem nem indít)
    void guardStall(float otherPeak);
    bool releaseStaleRows();              // a lejátszóját már elvesztett sorok lezárása
    QTimer *rowItemsTimer_ = nullptr;
    void refreshRowItems();               // a hangtárban módosított elemek a playlist soraiban
    qint64 startFrameFor(const Row &row, int player) const;   // a kezdőpont (megadott, vagy az eleji csend után)
    bool dropShortBeforeFixed();               // a hard pont előtti túllógás döntése a készenlétben álló elem indulásakor
    // Túllógás a HARD pont előtt (Ütemező → Szabályok): előrejelzés a playlistben és a döntés induláskor.
    struct OverrunNote {
        int fixRowId = 0;
        bool skip = false;                     // kimarad (áthúzva)
        int pct = -1;                          // a belelógó utolsó elemből ennyi % szól, különben −1
        QString text, tip;
    };
    struct FillerGuess { qint64 remainMs = 0; QString title; };
    QHash<int, OverrunNote> overrun_;          // sor → előrejelzés
    QHash<int, QPair<qint64, FillerGuess>> fillerCache_;   // fix pont → (mikor, töltelék-tipp)
    QSet<int> overrunKept_;                    // ezek a sorok maradnak (választott elem, töltelék)
    QSet<int> overrunDecided_;                 // már naplózott döntés
    bool overrunRefreshQueued_ = false;
    bool updateOverrunForecast(const QVector<QDateTime> &at);
    Item pickHardFiller(int fixRowId, qint64 remainMs, const QSet<int> &avoid, qint64 insteadMs = 0) const;
    int hardKeepPct() const;
    qint64 hardEarlyMs() const;                // ennyivel korábban indulhat a hard fix elem (csend helyett)
    bool hardOverrunOn() const;
    bool adsNeverDrop() const;                 // „Reklám nem marad ki” (Ütemező → Szabályok)
    QSet<int> adGroupIds() const;              // a reklámblokkok csoportjai (−1 is benne: a szabály be van kapcsolva)
    bool adProtected(const Row &r, const QSet<int> &adGroups) const;
    bool neverDrops(const Row &r, const QSet<int> &adGroups) const;
    void moveRowsAfterFix(const QVector<int> &ids, int fixRowId);
    void disableBrokenItem(int itemId, const QString &title, const QString &reason);

    // Hangbuszok (MainWindowBuses.cpp)
public:
    bool setBusConfig(const struct BusConfig &c);            // hamis: most szól valami
    void setBusLevel(int bus, double db);
    bool mayLeaveProgram(int src);                           // a PGM-ről levehető-e (kérdez, ha a forrás szól)
    void toggleBus(int strip, int bus);
    bool busesOn() const { return busesOn_; }
    QString busError() const { return busError_; }
private:
    bool busesOn_ = false;
    QString busError_;
    float busPeak_[4] = {};
    class BusMeters *busMeters_ = nullptr;
    void loadRoutes();
    void openRoutes();
    QStringList applyBuses();
    void syncBusButtons();
    void storeBusSend(int src);
    void ensureProgramBus();
    bool onProgramBus(int player) const;                     // a lejátszó az adásba szól-e
    void playerBusChanged(int player, bool on);
    void feedBusMeters(float *otherPeak);
    // Próba: a PGM-ről levett lejátszóba töltött elem; nincs sora a playlistben.
    Item trial_[3];
    int trialLog_[3] = {};                                   // ha közben az adásba kapcsolták
    void loadTrial(const Item &it, int player);
    void endTrial(int player);
    void syncTrial();
    // Belépés, jogok, állomások (MainWindowAccess.cpp)
public:
    void setupAccess();
    QAction *emergencyMarkAction_ = nullptr, *hardDialogAction_ = nullptr;
    bool switchStation(const QString &id);                   // megerősítés után újraindul; hamis: szól valami, vagy nincs jog
    // Vészhelyzeti műsor (MainWindowEmergency.cpp)
public:
    class EmergencyPlayout *emergencyPlayout() const { return emg_; }
    bool emergencyPlaying() const;
    bool startEmergencyProgramme(int cause, int listId, bool byHand);
    bool backToNormal(bool byHand);                          // hamis: nincs mit indítani
    void askEmergencyProgramme(int listId);
    void toggleEmergencyProgramme();                         // kérdés nélkül (MIDI, távvezérlő)
    int manualEmergencyList() const;
    void emergencySettingsChanged();
    void openEmergencyHistory();
    bool previewEmergency(int listId);
    bool previewActive() const { return pflActive_; }
private:
    class EmergencyPlayout *emg_ = nullptr;
    QTimer *emgSync_ = nullptr;
    int emgCause_ = -1, emgOffer_ = -1, emgLogId_ = 0;       // emgOffer_: most ez a baj, de nem szól a vészhelyzeti műsor
    qint64 emgStartedMs_ = 0, emgSince_ = 0, emgReadyMs_ = 0, emgTickMs_ = 0, emgTried_ = 0, emgStreamsMs_ = 0;
    QString emgWho_;
    QSet<int> emgFading_;                                    // az indításkor kiúszó sorok: nem ezek a normál műsor visszatérése
    bool outage_ = false;                                    // a playlist fájljai nem érhetők el
    qint64 outageProbe_ = 0, outageAsk_ = 0;
    QFrame *emgBar_ = nullptr;
    QLabel *emgTitle_ = nullptr, *emgInfo_ = nullptr;
    QPushButton *emgAckBtn_ = nullptr, *emgOtherBtn_ = nullptr, *emgBackBtn_ = nullptr;
    void startEmergencyPlayout();
    void emergencyPlayoutTick();
    void emergencyPlayoutEnded();
    int emergencyCause();
    bool standbyWaitsForFix();
    QString emergencyCauseText() const;
    void fillEmergencyMenu(QMenu *m);
    QWidget *buildEmergencyBar();
    void updateEmergencyBar();
    bool fileReachable(const Row &r);
    bool holdForOutage(const Row &candidate);

    // Kilépés adás közben és az induláskor megnyíló munkatér (MainWindowStart.cpp)
public:
    enum QuitAnswer { QuitCancel, QuitMinimize, QuitCloseOthers, QuitNow };
    int askQuitOnAir();
    void minimizeAll();                                      // minden ablak kis méretre, az adás megy tovább
    QList<QWidget *> otherWindows() const;                   // a főablakon kívül nyitott ablakok és kiemelt panelek
    void closeOtherWindows();
    void openStartSpace();                                   // induláskor, a beállítás szerint
    void askStartSpace();
    // Indulás az óra közepén: a playlist a becsült helyen folytatódik (nem az óra első, még le nem játszott elemével).
    struct StartPoint {
        int rowId = 0;               // ettől az elemtől; 0: nincs teendő (a következő elem jó helyen van)
        QVector<int> skip;           // ami kimaradna
        QVector<int> keep;           // előtte áll, de nem maradhat ki: az első elem (blokk) után szól
        int ads = 0, keptAds = 0;    // ebből reklám
        qint64 lateMs = 0;           // ennyivel volna későbbi a műsor ugrás nélkül
    };
    StartPoint startPoint() const;
    void checkStartPoint();
    // Karbantartási mód (MainWindowUnattended.cpp)
    QWidget *buildMaintenanceBar();
    void updateMaintenanceBar();
    void updateAirProgress();             // MainWindowProgress.cpp
    void setMaintenance(bool on);
    bool maintenance_ = unattended::last().maintenance;
    QFrame *maintBar_ = nullptr;
    QLabel *maintTitle_ = nullptr, *maintInfo_ = nullptr;
    QAction *maintAction_ = nullptr;
    void askStartPoint(const StartPoint &at);
    void applyStartPoint();
    bool startAsk_ = false;          // a kérdés alatt automata módban sem indul magától a lejátszás
    QPointer<QDialog> startPointDialog_;
    void goToSpace(const QString &key, const QString &layout);
    void rememberStartSpace();
    QVector<std::pair<QString, QString>> startSpaces();      // választható munkaterek: kulcs, felirat
    static QStringList namedLayoutList() { return namedLayouts(); }
private:
    QPointer<QDialog> startDialog_;

    // Zárolás, a napok változatai, log beolvasása (MainWindowLocks.cpp)
public:
    struct PlanResult {
        int hours = 0, added = 0, kept = 0, removed = 0, lost = 0, programs = 0;
        QStringList notes;
        QString text() const;
    };
    static QString lockWho();                                // a mostani felhasználó, ennek híján a gép neve
    void lockRows(const QVector<int> &rowIds, int level, const QString &note);      // 0: feloldás, 1: elem, 2: sorrend
    void lockHours(const QVector<int> &playlistIds, bool on, const QString &note);
    void openLockDialog(const QVector<int> &rowIds, int playlistId, const QDate &date);
    void askUnlock(const QVector<int> &playlistIds);
    QVector<int> dayPlaylists(const QDate &date);
    DayPlan captureDay(const QDate &date);
    int saveDayVersion(const QDate &date, const QString &kind, const QString &label);
    PlanResult applyDayPlan(const DayPlan &plan, const QSet<int> &want, bool import);
    QString restoreVersion(int versionId, const QSet<int> &want);
    QString installImport(const DayPlan &plan, const QSet<int> &want, const QString &fileName);
    void openVersionsDialog(const QDate &date);
    void openLogImport(const QDate &date, const QString &path = {});
private:
    QHash<int, QString> hourLocks_;                          // zárolt óra (playlistId) → ki, mikor, miért
    int lockPass_ = 0;                                       // a program saját művelete, vagy a kezelő már jóváhagyta
    int lockAnswer_ = 0;                                     // teszthez: 0 kérdez, 1 módosít, 2 felold, −1 nem
    QSet<QDate> firstSaved_;
    bool versionsDue_ = true;                                // új óra készült: az első teljes változat mentése
    int rowLock(const Row &r) const;                         // 0, 1: elem, 2: sorrend, 3: az egész óra
    static QString lockInfoJson(const QString &note);
    void loadHourLocks();
    void lockChanged();
    void dropUndo();
    QString lockProblem(const QVector<int> &rowIds, int at, int playlistId, bool moving) const;   // üres: szabad módosítani
    bool passLock(const QVector<int> &rowIds, int at, int playlistId, const QString &what, bool moving, QPair<int, int> *between, QString *betweenInfo);
    void beforeRegenerate(const QVector<int> &keys, int fromKey);
    void noteFirstVersions();
};

// Kézi módosítás kapuja: ha zárolt részt érint, megkérdezi a kezelőt; az élettartama alatt a beágyazott műveletek már szabadok.
// at: a beszúrás helye (−1: nincs), playlistId: a cél óra (0: a szomszéd sor szerint), moving: áthelyezés (az önálló zárolt elem szabadon mozog).
struct LockGate {
    MainWindow *w;
    bool ok = false;
    QPair<int, int> between{0, 0};
    QString betweenInfo;
    LockGate(MainWindow *win, const QVector<int> &rowIds, int at, int playlistId, const QString &what, bool moving = false);
    ~LockGate();
    explicit operator bool() const { return ok; }
};

// Egy kézi playlist-módosítás határai a visszavonáshoz (egymásba ágyazva csak a legkülső számít).
struct PlaylistUndo {
    MainWindow *w;
    bool on;
    PlaylistUndo(MainWindow *win, const QString &label, bool enabled = true) : w(win), on(enabled)
    {
        if (on) w->beginUndo(label);
    }
    ~PlaylistUndo()
    {
        if (on) w->endUndo();
    }
};

