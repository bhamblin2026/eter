// Playlist szerkesztő: egyéni playlist összeállítása a hangtárból, mentése playlist típusú
// kategóriába, és beillesztése a fő playlistbe.
#pragma once
#include "db/Database.h"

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
};

// A főablak műveletei: a szerkesztő ezeken át módosítja az adás-playlistet, így a kettő mindig egyezik.
// before: az a sor, amely elé kerül; 0 = az óra (playlistId) végére.
struct DayBackend {
    std::function<QVector<DayRow>(const QDate &)> rows;
    std::function<void(const QVector<int> &entryIds, int before, int playlistId)> move;
    std::function<void(const QVector<int> &itemIds, int before, int playlistId)> insert;
    std::function<void(const QVector<int> &entryIds)> remove;
    std::function<QString(const QVector<QDateTime> &hours, bool replace)> generate;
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
    int itemCount() const { return items_.size(); }
    bool dirty() const { return dirty_; }

    // Generált napok (az adás-playlist napjai)
    void setDayBackend(const DayBackend &b) { day_ = b; }
    void dayDataChanged();                   // az adás-playlist változott: frissítés (összevonva)
    void showDay(const QDate &date);         // a „Generált napok” nézet a megadott nappal
    bool dayMode() const { return dayMode_; }
    QStringList dayLinesForTest() const;     // fejlesztéshez: a középső lista sorai szövegként
    void dayDropForTest(int fromTableRow, int toTableRow);
    void dayInsertForTest(const QVector<int> &itemIds, int toTableRow);
    void dayRemoveForTest(int tableRow);
    void dayGenerateMissingForTest();

protected:
    void showEvent(class QShowEvent *) override;

signals:
    void insertRequested(int savedPlaylistId);
    void editRequested(int itemId);
    void message(const QString &text);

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
    struct DayCell {
        enum Kind { Header, Row, Empty } kind = Row;
        int hour = 0, entryId = 0, lock = 0;
    };
    struct Target { int before = 0, hour = 0; };
    Target targetFor(int tableRow) const;
    int playlistOf(int hour);
    void dayMove(int from, int to);
    void dayInsert(const QVector<int> &itemIds, int toTableRow);
    void dayInsertAfterSelection(const QVector<int> &itemIds);
    void dayRemoveSelected();
    void dayGenerate(const QVector<int> &hours, bool replace);
    int firstDayHour() const;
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

    DayBackend day_;
    bool dayMode_ = false;
    QDate dayDate_;
    QSplitter *split_ = nullptr;
    QWidget *left_ = nullptr, *mid_ = nullptr, *dayLeft_ = nullptr, *dayMid_ = nullptr;
    class QToolButton *segSaved_ = nullptr, *segDays_ = nullptr;
    QPushButton *genMissing_ = nullptr;
    QLabel *dayTitle_ = nullptr, *dayDate2_ = nullptr, *dayInfo_ = nullptr;
    QListWidget *hourList_ = nullptr;
    PlaylistTable *dayTable_ = nullptr;
    QVector<DayCell> dayView_;
    QSet<int> collapsed_;                    // becsukott órák
    QTimer *dayTimer_ = nullptr;
    QString daySig_;                         // a legutóbb kirajzolt nap ujjlenyomata (felesleges újraépítés ellen)
    QString daySignature() const;
};
