// Távoli szerkesztő: egy másik gépen futó playout szerkesztése a hálózaton át, a program saját lapjaival. A playout
// tábláinak másolatán dolgozik (net/RemoteSync), a hangfájlokat a kapcsolaton át kapja (net/AudioFetcher); az élő playlist
// műveletei azonnal a playouthoz mennek, és ott hajtódnak végre.
#pragma once
#include "db/Database.h"
#include "net/Remote.h"
#include "net/RemoteSync.h"

#include <QDialog>
#include <QElapsedTimer>
#include <QHash>
#include <QJsonArray>
#include <QJsonObject>
#include <QMainWindow>
#include <QStyleOptionViewItem>
#include <QToolButton>
#include <QPointer>
#include <functional>
#include <memory>

class QButtonGroup;
class QCheckBox;
class QComboBox;
class QFrame;
class QLabel;
class QLineEdit;
class QProgressBar;
class QPushButton;
class QRadioButton;
class QSpinBox;
class QStackedWidget;
class QTimer;
class AudioFetcher;
class ItemEditorDialog;
class MixEditorPage;
class LibraryPanel;
class ProductionPage;
class QFile;
class PlaylistTable;
class RecorderDialog;
class SpotEditor;
class SchedulerPage;
class PlaylistEditorPage;
class TimedEventsPage;
class AdsPage;
class RequestsPanel;
namespace eter { class Engine; }

struct RemoteTarget {
    QString name;                        // az állomás neve (a playout küldi)
    QString host;
    quint16 port = remote::kDefaultPort;
    QString user, password;              // üres felhasználó: az alap jelszó
    QByteArray salt, key;                // megjegyzett belépés: a jelszó helyett a belőle képzett kulcs
    bool remember = false;
    QString pathFrom, pathTo;            // közös mappa: a hangfájlok mappája a playout gépen, és ugyanez ezen a gépen
    int cacheMb = 5120;                  // a letöltött hangfájlok legnagyobb összmérete
    static QVector<RemoteTarget> saved();
    void save() const;
    static void forget(const QString &host, quint16 port, const QString &user);
};

class RemoteConnectDialog : public QDialog {
    Q_OBJECT
public:
    explicit RemoteConnectDialog(QWidget *parent = nullptr);
    RemoteTarget target() const;

private:
    void load(int index);
    void updateState();
    QVector<RemoteTarget> saved_;
    QComboBox *station_;
    QLineEdit *host_, *user_, *password_, *from_, *to_;
    QSpinBox *port_, *cache_;
    QCheckBox *remember_;
    QRadioButton *viaNet_, *viaFolder_;
    QLabel *finger_;
    QWidget *folderBox_;
};

// Mi szól a stúdióban: a lejátszók, a szóló elem és a hátralévő ideje (a playout állapota szerint, két üzenet közt számolva).
class RemoteNowPanel : public QWidget {
    Q_OBJECT
public:
    explicit RemoteNowPanel(QWidget *parent = nullptr);
    struct Slot { QString state, title; qint64 posMs = 0, durMs = 0; bool leaving = false, loaded = false; };
    void setPlayers(const QHash<int, Slot> &players);
    void setOnline(bool on);
    void setControls(bool visible, bool enabled);      // élő vezérlés: a lejátszók gombjai
signals:
    void command(int player, const QString &cmd);      // play, fade, cue
private:
    void tick();
    void updateButtons();
    struct Box { QFrame *frame; QLabel *letter, *state, *title, *time; QToolButton *play, *fade, *cue; };
    bool controls_ = false;
    Box box_[3];
    QHash<int, Slot> players_;
    QLabel *title_, *left_;
    QProgressBar *bar_;
    QTimer *timer_;
    QElapsedTimer since_;
    int main_ = -1;
};

class RemoteEditorWindow : public QMainWindow {
    Q_OBJECT
public:
    enum Page { Control, Production, Mix, Schedule, Ads, Requests, Settings };
    RemoteEditorWindow(Database *mirror, eter::Engine *engine, QWidget *parent = nullptr);
    ~RemoteEditorWindow() override;
    void connectTo(const RemoteTarget &t);
    void showPage(int page);
    MixEditorPage *mixPage() const { return mix_; }
    PlaylistTable *table() const { return table_; }
    remote::Client *client() const { return client_; }
    remsync::Mirror *mirror() const { return mirror_; }
    AudioFetcher *fetcher() const { return fetcher_; }
    ProductionPage *production() const { return prod_; }
    // A sorokon végezhető műveletek (a helyi menü és a teszt is ezeket hívja).
    void requestMove(int entryId, int beforeEntryId);
    void requestRemove(int entryId);
    void requestOverlay(int entryId, bool on);
    void requestInsert(const QVector<int> &itemIds, int beforeEntryId);
    void requestErase(const QVector<int> &itemIds, bool trash);
    // Hangfájl feltöltése a playout hangtárába (vt: voice trackként). A done az új elem azonosítójával hívódik (0: hiba).
    void uploadFile(const QString &localPath, int categoryId, bool vt, const QString &title, std::function<void(int)> done);
    LibraryPanel *library() const { return library_; }
    QString debugState() const;
    bool busyUploading() const { return !uploads_.isEmpty(); }
    // Produkció (RemoteProduction.cpp)
    void openEditorFor(int itemId);
    SpotEditor *openSpotEditor(int itemId);
    ItemEditorDialog *openItemEditor(int itemId);
    void newSpot(bool withFile);
    void newSpotVersion(int srcId, int how);
    RecorderDialog *openRecorder(int targetId, int categoryId);
    bool attachAudio(int id, const QString &path);
    void measure(const QVector<int> &ids);
    void sync126Test(const QString &dir, const QStringList &files);   // fejlesztői ellenőrzés
    // Napló (RemoteSchedule.cpp)
    PlaylistEditorPage *playlistEditor() const { return plPage_; }
    SchedulerPage *scheduler() const { return schedPage_; }
    TimedEventsPage *timedEvents() const { return eventsPage_; }
    // Élő vezérlés, beállítások, nézetek (RemoteLive.cpp)
    void liveCommand(const QString &cmd, const QJsonObject &args, int row = -1);
    void setPlaylistView(int view);                    // 0: normál, 1: tömör, 2: kártya
    bool paintRow(QPainter *p, const QStyleOptionViewItem &o, const QModelIndex &at) const;
    int onAirRow() const;
    void sync129Test(const QString &dir);
    AdsPage *ads() const { return adsPage_; }
    RequestsPanel *requests() const { return requests_; }
    void showSchedule(int sub);                        // 0: Playlist szerkesztő, 1: Ütemező, 2: Időzítések
    int conflictCount() const { return int(schedConflicts_.size()); }
    void answerConflict(bool mine);
    void undoDay();
    QString conflictText(bool mine) const;             // az első ütközés egyik oldala, soronként
    void sync128Test(const QString &dir);
    void sync127Test(const QString &dir);              // fejlesztői ellenőrzés
    // Ütközéskor kérdez; a teszt előre megadja a választ (0: kérdez, 1: az övé, 2: az enyém).
    int conflictAnswer = 0;

signals:
    void connectionLost();
    void stateApplied();                               // új állapot érkezett és megjelent
    void opAnswered(int id, bool ok, const QString &error);

protected:
    void closeEvent(QCloseEvent *e) override;

private:
    struct Row {
        Entry entry;
        QString state;                                 // pending, cued, playing, played, skipped, failed
        int player = -1;
        bool leaving = false, loaded = false;
        double tempo = 1.0;               // időnyújtás
        qint64 posMs = 0, durMs = 0;
        QString start;
        bool missing = false;                          // a fájl a playout gépen nem érhető el
        int voice = -1;                                // szóló ráfektetett elem csatornája
    };
    QWidget *buildControl();
    void onMessage(const QJsonObject &m, const QByteArray &blob);
    void applyState(const QJsonObject &m);
    void copyArrived();
    void rebuildTable();
    void rebuildPairs();
    void rebuildGains();
    bool overlayActive(int index) const;
    bool live(int index) const;
    QString mapPath(int id, const QString &path) const;
public:
    static QString localFolder(const QString &input, QString *problem = nullptr);
    static QString mapWith(const QString &path, const QString &pathFrom, const QString &localRoot);
    QString warningText() const;
private:
    void setOnline(bool on, const QString &text);
    void updateBanner();
    void contextMenu(const QPoint &pos);
    void openConnectDialog();
    int send(const QString &op, const QJsonObject &args, std::function<void(const QJsonObject &ack)> onAck = {}, const QByteArray &blob = {});
    void applyPerms();
    int chooseUploadCategory();                        // 0: mégse
    void uploadPaths(const QStringList &paths, int beforeEntryId, std::function<void(const QVector<int> &)> done = {});
    void nextUpload();
    void previewLibraryItem();
    void say(const QString &text, int ms = 8000);
    void setupProduction();
    void confirmErase(const QVector<int> &ids);
    void stopOtherPreviews(QObject *keep);
    // Előbb letölti a hangot. Ha nem sikerül, szól; anyway: ilyenkor is folytatja (az adatok hang nélkül is szerkeszthetők).
    void withAudio(int itemId, std::function<void()> then, bool anyway = false);
    QString placeText(const Item &it) const;
    void askConflict(const remsync::Mirror::Conflict &c);
    void changedElsewhere(const QSet<int> &ids);
    // Napló
    QWidget *buildSchedule();
    void setupSchedule();                              // az első másolat után: a lapok a playout beállításait olvassák
    void scheduleMessage(const QJsonObject &m);        // egy nap sorai
    void restoreHours();
    void updateConflicts();
    void compareConflict();
    // Reklám és Kérések (RemoteAds.cpp)
    void buildAdsAndRequests();
    void setupAds();
    void refreshAdData();
    void requestsMessage(const QJsonObject &m);
    QJsonArray adData(const QString &op, const QJsonObject &args);
    // Kérés, amelynek a válaszát megvárjuk (az ablak közben él). Hamis: nem sikerült, a hibát már jelezte.
    bool ask(const QString &op, const QJsonObject &args, QJsonObject *reply, int timeoutMs = 20000);
    void dayOp(const QString &op, const QJsonObject &args);
    bool waitSynced(int timeoutMs);
    void previewFrom(const LibraryPanel *panel);

    Database *db_;
    eter::Engine *engine_;
    remote::Client *client_;
    remsync::Mirror *mirror_;
    AudioFetcher *fetcher_;
    RemoteTarget target_;
    QJsonObject lastState_;
    QVector<Row> rows_;
    QHash<int, QString> pendingOps_;                   // elküldött, még meg nem válaszolt kérések
    QHash<int, std::function<void(const QJsonObject &)>> callbacks_;
    struct UploadJob {
        QString local, title;
        int categoryId = 0;
        bool vt = false, fileOnly = false;             // fileOnly: csak a fájl, az elem adatai külön mennek
        std::function<void(int)> done;
        std::function<void(const QString &path, const QString &err)> fileDone;
        std::shared_ptr<QFile> file;
        qint64 size = 0, sent = 0;
        int token = 0;
    };
    QVector<UploadJob> uploads_;                       // az első fut, a többi vár
    LibraryPanel *library_ = nullptr;
    bool libPreview_ = false;
    int previewWaits_ = 0;                             // a hangtárból ez szólal meg, amint letöltődött
    QHash<int, int> downloading_;                      // elem → %

    QStackedWidget *stack_ = nullptr;
    QButtonGroup *tabs_ = nullptr;
    QWidget *schedHost_ = nullptr;
    QStackedWidget *schedStack_ = nullptr;
    QButtonGroup *schedTabs_ = nullptr;
    QPushButton *undoBtn_ = nullptr;
    QFrame *conflictBar_ = nullptr;
    QLabel *conflictText_ = nullptr, *genBar_ = nullptr;
    PlaylistEditorPage *plPage_ = nullptr;
    SchedulerPage *schedPage_ = nullptr;
    TimedEventsPage *eventsPage_ = nullptr;
    QWidget *buildLive();
    QWidget *buildSettings();
    QWidget *buildViewSwitch();
    void updateLive();
    void showLiveMode();
    void loadLiveCarts();
    void fillSettings();
    QFrame *liveBar_ = nullptr, *settingsChangedBar_ = nullptr;
    QLabel *liveState_ = nullptr;
    bool liveWasOn_ = false;
    QToolButton *liveMode_[3] = {}, *viewBtn_[3] = {};
    QVector<QWidget *> liveButtons_;
    QJsonArray liveCarts_;
    QWidget *settingsHost_ = nullptr;
    QStackedWidget *settingsStack_ = nullptr;
    QButtonGroup *settingsTabs_ = nullptr;
    int playlistView_ = 1;
    class QAbstractItemDelegate *rowDelegate_ = nullptr;
    QElapsedTimer stateAge_;                           // mikor jött az utolsó állapot (a haladás ebből megy tovább)
    QWidget *adsHost_ = nullptr;
    AdsPage *adsPage_ = nullptr;
    RequestsPanel *requests_ = nullptr;
    int waitingRequests_ = 0;
    struct AdAnswer { QJsonArray rows; qint64 at = 0; };
    QHash<QString, AdAnswer> adAnswers_;
    bool adRefresh_ = false;
    QVector<remsync::Mirror::Conflict> schedConflicts_;
    QHash<int, QJsonObject> days_;                     // a generált napok a playoutról (ÉÉÉÉHHNN)
    QHash<int, QPair<QVector<LogRow>, qint64>> dayLogs_;   // adásnapló naponként, és mikor kértük
    int dayUndo_ = 0;                                  // ennyi saját lépés vonható vissza
    bool asking_ = false;
    PlaylistTable *table_ = nullptr;
    MixEditorPage *mix_ = nullptr;
    ProductionPage *prod_ = nullptr;
    RemoteNowPanel *now_ = nullptr;
    QPointer<SpotEditor> spotEditor_;
    QPointer<ItemEditorDialog> itemEditor_;
    QPointer<RecorderDialog> recorder_;
    QFrame *bannerBar_ = nullptr;
    QLabel *banner_, *others_, *pending_, *status_, *mode_, *clock_, *warning_ = nullptr;
    QString localRoot_, pathProblem_, bannerText_, station_;
    QPushButton *reconnect_, *retryNow_;
    QTimer *retry_, *clockTimer_;
    qint64 clockOffset_ = 0;                           // a playout órája ehhez a géphez képest (ezredmásodperc)
    QByteArray zoneTold_;
    bool online_ = false, everConnected_ = false, copyShown_ = false;
    QString identityWas_, identityNow_;
};
