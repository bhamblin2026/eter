// Playlist szerkesztő: egyéni playlist összeállítása a hangtárból, mentése playlist típusú
// kategóriába, és beillesztése a fő playlistbe.
#pragma once
#include "db/Database.h"
#include "sched/Scheduler.h"

#include <QDateTime>
#include <QPointer>
#include <QWidget>

#include <functional>

class QComboBox;
class QDialog;
class QLabel;
class QLineEdit;
class QListWidget;
class QPushButton;
class LibraryPanel;
class PlaylistTable;
class QSplitter;
class QTimer;

// A generált napok szerkesztéséhez: az adás-playlist egy sora (a főablak adja, a még nem lejátszottakat).
struct DayRow {
    int entryId = 0, playlistId = 0, hour = 0;
    Item item;
    qint64 lenMs = 0;
    QDateTime start;            // becsült (vagy tényleges) kezdés
    int lock = 0;               // 0: szerkeszthető, 1: szól, 2: betöltve (készenlét)
    QChar player;               // a lejátszó betűje, ha szól vagy betöltve
    bool manual = false;        // kézzel tették be (nem az ütemező)
    QDateTime fixedAt;          // fix kezdési idő, ha van
    int programId = 0;          // védett műsor eleme
    int held = 0;               // 1: zárolt elem, 2: zárolt sorrend
    QString heldInfo;           // ki, mikor, miért
};

// Védett műsor a napban: egy blokk, több órán át.
struct DayProgram {
    int id = 0;
    QString name;
    QDateTime start, end;
    int aside = 0;              // ennyi sor van félretéve az eredeti műsorból
    bool running = false;
};

// A főablak műveletei: a szerkesztő ezeken át módosítja az adás-playlistet, így a kettő mindig egyezik.
// before: az a sor, amely elé kerül; 0 = az óra (playlistId) végére.
struct DayBackend {
    std::function<QVector<DayRow>(const QDate &)> rows;
    std::function<void(const QVector<int> &entryIds, int before, int playlistId)> move;
    std::function<void(const QVector<int> &itemIds, int before, int playlistId)> insert;
    std::function<void(const QVector<int> &entryIds)> remove;
    std::function<QString(const QVector<QDateTime> &hours, bool replace)> generate;
    std::function<int(int playlistId)> copyHour;                   // a másolt elemek száma
    std::function<int(int playlistId, bool replace)> pasteHour;    // a beillesztett elemek száma
    std::function<int(int playlistId)> clearHour;                  // a törölt elemek száma
    // Távoli szerkesztő: az adásnapló a playoutról jön (üres: a helyi adatbázisból).
    std::function<QVector<LogRow>(const QDate &)> log;
    // Védett műsorok és foglalt órák (a távoli szerkesztőben nincsenek).
    std::function<QVector<DayProgram>(const QDate &)> programs;
    std::function<void(int id, const QDate &)> programEdit;        // 0: új
    std::function<void(int id)> programAside, programRestore, programEnd;
    std::function<void(int playlistId, bool on)> reserve;          // szándékosan üres óra
    // Zárolás, változatok, log beolvasása (a távoli szerkesztőben nincsenek).
    std::function<void(const QVector<int> &, bool on)> lockHours, lockRows;     // playlistId-k; sorok
    std::function<void(const QDate &, bool on)> lockDay;
    std::function<void(const QDate &)> versions, importLog;
};

class PlaylistEditorPage : public QWidget {
    Q_OBJECT
public:
    PlaylistEditorPage(Database *db, QWidget *parent = nullptr);

    // Fejlesztői ellenőrzéshez és a főablaknak
    void newPlaylist();
    void addItems(const QVector<int> &itemIds, int at = -1);
    void setName(const QString &name);
    bool save();
    int currentId() const { return id_; }
    static QString generatedText(const GenerateResult &r);   // a generálás összegzése egy sorban
    // Távoli szerkesztő: a hangtár a playouté; a húzott fájlok feltöltésre mennek (done: az új elemek).
    using Uploader = std::function<void(const QStringList &paths, std::function<void(const QVector<int> &ids)> done)>;
    void setRemoteMode(Uploader up);
    void setRemoteOnline(bool on) { online_ = on; updateState(); refreshDay(); }   // kapcsolat nélkül a napok nem szerkeszthetők
    LibraryPanel *library() const { return library_; }
    void rowRenumbered(const QString &table, int before, int now);
    bool saveForTest() { return save(); }
    void openForTest(int id) { open(id); }
    int itemCount() const { return items_.size(); }
    bool dirty() const { return dirty_; }

    // Generált napok (az adás-playlist napjai)
    void setDayBackend(const DayBackend &b) { day_ = b; }
    void dayLogArrived() { if (dayMode_ && isVisible()) refreshDay(); }   // távoli szerkesztő: megjött a kért nap adásnaplója
    void dayDataChanged();                   // az adás-playlist változott: frissítés (összevonva)
    void showDay(const QDate &date);         // a „Generált napok” nézet a megadott nappal
    bool dayMode() const { return dayMode_; }
    QStringList dayLinesForTest() const;     // fejlesztéshez: a középső lista sorai szövegként
    void dayDropForTest(int fromTableRow, int toTableRow);
    void dayInsertForTest(const QVector<int> &itemIds, int toTableRow);
    void dayRemoveForTest(int tableRow);
    void dayGenerateMissingForTest();
    void dayHourForTest(const QString &op, int hour);
    void goToDayForTest(const QDate &d) { goToDay(d); }
    int duplicatesForTest() const { return int(dupRows_.size()); }

protected:
    void showEvent(class QShowEvent *) override;

signals:
    void insertRequested(int savedPlaylistId);
    void editRequested(int itemId);
    void message(const QString &text);

public:
    bool hasUnsaved() const { return dirty_ && !items_.isEmpty(); }

private:
    void reloadSaved();
    void reloadCategories();
    void open(int id);
    void refreshTable();
    void updateState();
    void removeSelected();
    void moveRow(int from, int to);
    void deleteCurrent();
    bool confirmDiscard();
    // Generált napok
    void buildDayView();
    void setDayMode(bool on);
    void refreshDay();
    void updateShiftBar();
    class QLabel *shiftBar_ = nullptr;
    struct DayCell {
        enum Kind { Header, Row, Empty, Log, Program, Aside, Reserved, LockNote } kind = Row;   // Program, Aside: entryId = a műsor
        int hour = 0, entryId = 0, lock = 0;
    };
    struct Target { int before = 0, hour = 0; };
    Target targetFor(int tableRow) const;
    QVector<int> daySelectedRows(int current) const;           // a kijelölt sorok; ha a mostani nincs köztük, csak az
    void dayContextMenu(const QPoint &pos);
    int playlistOf(int hour);
    void dayMove(int from, int to);
    void dayInsert(const QVector<int> &itemIds, int toTableRow);
    void dayInsertAfterSelection(const QVector<int> &itemIds);
    void dayRemoveSelected();
    void dayGenerate(const QVector<int> &hours, bool replace);
    int firstDayHour() const;
    bool editableTarget(const Target &t);
    void dayCopyHour(int hour);
    void dayPasteHour(int hour, bool replace);
    void dayClearHour(int hour);
    void goToDay(const QDate &d);
    void nextDuplicate();
    void scrollToFirstContent();             // az első óra, amelyben van elem (az üres éjszakai órák fölé)                // a nap első szerkeszthető órája (ma: a mostani)

    Database *db_;
    QComboBox *filter_, *category_;
    QListWidget *saved_;
    QLineEdit *name_;
    PlaylistTable *table_;
    QLabel *info_, *title_, *hint_;
    QPushButton *save_, *insert_, *remove_, *delete_;
    LibraryPanel *library_;
    QVector<Item> items_;
    int id_ = 0;                 // a szerkesztett mentett playlist; 0 = még nincs elmentve
    bool dirty_ = false;
    bool loading_ = false;
    bool remote_ = false, online_ = true;
    Uploader upload_;
    QPushButton *cats_ = nullptr;
    QVector<int> openIds_;       // a megnyitott playlist elemei a megnyitáskor: ebből látszik, ha közben máshol átírták
    void addPaths(const QStringList &paths, std::function<void(const QVector<int> &)> done);

    DayBackend day_;
    bool dayMode_ = false;
    QDate dayDate_;
    QSplitter *split_ = nullptr;
    QWidget *left_ = nullptr, *mid_ = nullptr, *dayLeft_ = nullptr, *dayMid_ = nullptr;
    class QToolButton *segSaved_ = nullptr, *segDays_ = nullptr;
    QPushButton *genMissing_ = nullptr, *programBtn_ = nullptr, *importBtn_ = nullptr, *versionsBtn_ = nullptr, *dayLockBtn_ = nullptr;
    QLabel *dayTitle_ = nullptr, *dayDate2_ = nullptr, *dayInfo_ = nullptr;
    QListWidget *hourList_ = nullptr;
    PlaylistTable *dayTable_ = nullptr;
    QVector<DayCell> dayView_;
    class QDateEdit *dayPick_ = nullptr;
    QPushButton *showPast_ = nullptr, *dupBtn_ = nullptr;
    QLabel *dayLive_ = nullptr;
    QString hourClipText_;                   // a másolt óra („2026.12.22 13:00 · 14 elem”); üres = nincs
    QVector<int> dupRows_;                   // az ismétlődő vagy ütköző sorok (táblázatsor)
    int dupAt_ = -1;
    QSet<int> collapsed_;                    // becsukott órák
    QTimer *dayTimer_ = nullptr;
    QString daySig_;                         // a legutóbb kirajzolt nap ujjlenyomata (felesleges újraépítés ellen)
    QString daySignature() const;
};
