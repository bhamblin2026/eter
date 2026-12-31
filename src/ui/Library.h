// Hangtár panel és a hozzá tartozó ablakok: importálás, kategóriák, adásnapló.
#pragma once
#include <QCollator>
#include <QCollatorSortKey>
#include <atomic>
#include <memory>
#include "db/Database.h"
#include "core/ListImport.h"

#include <QAbstractTableModel>
#include <QDialog>
#include <QFrame>
#include <QPointer>
#include <QSet>
#include <functional>

class QCheckBox;
class QComboBox;
class QLabel;
class QLineEdit;
class QListWidget;
class QProgressBar;
class QPushButton;
class QTableView;
class QTableWidget;
class QTimer;
class QVBoxLayout;

inline const char *kItemsMime = "application/x-eter-items";
QStringList audioExtensions();
QByteArray encodeIds(const QVector<int> &ids);
QVector<int> decodeIds(const QByteArray &data);
QString formatMs(qint64 ms);
QColor readableOn(const QColor &background);
QIcon swatchIcon(const QColor &color);
// A színválasztó: a beépített színek, alattuk „Egyéni szín…” (színpaletta). A választott szín a currentData()
// (#rrggbb); az egyéni színt a lista az „Egyéni szín…” elé teszi.
void fillColorCombo(QComboBox *combo);
void setComboColor(QComboBox *combo, const QString &hex);   // a beépített vagy egy egyéni szín kiválasztása
QVector<QPair<QString, QString>> paletteColors();   // név, #rrggbb
QColor pickCustomColor(QWidget *parent, const QColor &current, const QString &title);   // színpaletta; érvénytelen: mégse

// Hangtár-karbantartás (LibraryTools.cpp)
// Az előadó + cím összevetéshez: kisbetűs, ékezet és írásjel nélkül, a zárójeles toldások („(Radio Edit)”) és a
// „feat.” rész nélkül.
QString duplicateKey(const QString &artist, const QString &title);
struct DuplicateOptions {
    bool byName = true;          // előadó + cím (toldások nélkül)
    bool byFile = true;          // azonos fájl más helyen (méret + hossz)
    bool sameLength = false;     // a név szerinti egyezéshez a hossz is (±3 mp)
};
QVector<QVector<int>> findDuplicateGroups(const QVector<Item> &items, const DuplicateOptions &o);   // elemindexek
// Javítások a tömeges „Adatok javítása” menühöz; igaz, ha változott.
bool fixSpaces(QString &title, QString &artist);
bool fixCapitals(QString &title, QString &artist);
bool fixSplitArtist(QString &title, QString &artist);   // „Előadó - Cím” a címben, üres előadóval
QString changeCase(const QString &s, int kind);          // 0 NAGY, 1 kicsi, 2 Minden Szó, 3 Mondat eleje

class LibraryModel : public QAbstractTableModel {
    Q_OBJECT
public:
    explicit LibraryModel(Database *db, QObject *parent = nullptr);
    void reload();
    void setFilter(int categoryId, const QString &text);
    // Több kategória együtt (a fa egy típus-csomópontja: a típus minden kategóriája); üres halmaz: minden kategória.
    void setFilter(const QSet<int> &categoryIds, const QString &text);
    const Item *itemAt(int row) const;
    int totalCount() const;                  // a nézetbe tartozó elemek (bekapcsolt, ill. kikapcsolt) száma
    void refreshItems(const QHash<int, Item> &fresh);   // sok elem egyszerre (külső változás), újratöltés nélkül
    void refreshItem(int itemId);            // egy elem adatai újra a db-ből (háttérelemzés), helyben
    void markPlayed(int itemId, qint64 at);  // adásba ment: helyben frissül (nem tölti újra a hangtárat)
    // Kikapcsolt elemek nézete: csak a kikapcsoltak látszanak (a normál nézetben csak a bekapcsoltak).
    void setDisabledView(bool on);
    bool disabledView() const { return disabledView_; }
    // Beépített szűrők (LibraryTools.cpp): "" minden elem, nointro, introsuggest, introcheck, old90, never, missing, nobpmkey,
    // noartist, short, long, dup, recent7.
    static QStringList smartKeys();
    static QString smartName(const QString &key);
    void setSmart(const QString &key);
    QString smart() const { return smart_; }
    bool smartMatch(const QString &key, const Item &it) const;
    int smartCount(const QString &key) const;
    bool duplicatesKnown() const { return !dupDirty_; }
    // Minden beépített szűrő száma egy menetben, gyorsítótárazva (−1: nem ismert, például a hiányzó fájl ellenőrzés előtt).
    QHash<QString, int> smartCounts() const;   // a duplikátumok száma olcsón megvan (a fa csak ekkor írja ki)
    void setMissing(const QSet<int> &ids, bool known);
    bool missingKnown() const { return missingKnown_; }
    const QVector<Item> &allItems() const { return all_; }

    int rowCount(const QModelIndex & = {}) const override { return int(rows_.size()); }
    int columnCount(const QModelIndex & = {}) const override { return 12; }
    QVariant data(const QModelIndex &index, int role) const override;
    QVariant headerData(int section, Qt::Orientation o, int role) const override;
    void sort(int column, Qt::SortOrder order) override;
    Qt::ItemFlags flags(const QModelIndex &index) const override;
    QStringList mimeTypes() const override { return {QString::fromLatin1(kItemsMime)}; }
    QMimeData *mimeData(const QModelIndexList &indexes) const override;

private:
    void apply();
    // A rendezés lustán, az első adatlekéréskor fut (a sorok száma a szűrésből már ismert): így az indulás és a
    // gyors egymás utáni szűrő-/rendezésváltások csak az utolsó állapotot rendezik. A szöveges oszlopok rendezési
    // kulcsai (QCollatorSortKey) elemenként egyszer készülnek; ezek összevetése gyors (nagy hangtárnál a lényeg).
    void ensureSorted() const;
    int compareRows(int a, int b) const;          // a rendezés szerinti összevetés (all_ indexek)
    void repositionRows(const QSet<int> &itemIdx);
    // Egy elem változása után a sorrend frissítése (a kijelölés és az aktuális sor az elemmel együtt mozog).
    void resortRows();
    bool sortUsesPlayInfo() const;
    bool sortKeyChanged(const Item &a, const Item &b) const;   // a változás érinti-e a mostani rendezést   // a rendezés a lejátszás idejétől függ (Utoljára szólt oszlop)
    const QVector<QCollatorSortKey> &keysFor(int field) const;   // 0 cím, 1 előadó, 2 kategória, 3 műfaj
    Database *db_;
    QVector<Item> all_;
    QHash<int, QString> catNames_;   // a további kategóriák nevei (súgó)
    mutable QVector<int> rows_;      // indexek az all_ tömbbe
    mutable bool sortDirty_ = false;
    mutable QCollator collator_;
    mutable QVector<QCollatorSortKey> keys_[4];
    QSet<int> categoryIds_;
    QString text_;
    QString smart_;
    QSet<int> missing_, dupIds_;
    bool missingKnown_ = false;
    bool dupDirty_ = true;
    quint64 rev_ = 0;                   // a hangtár (vagy a nézet) minden változásakor nő
    mutable quint64 countsRev_ = quint64(-1);
    mutable QHash<QString, int> counts_;
    bool disabledView_ = false;
    void computeDuplicates();
    int sortColumn_ = 1;
    Qt::SortOrder sortOrder_ = Qt::AscendingOrder;
};

class LibraryPanel : public QFrame {
    Q_OBJECT
public:
    using Done = std::function<void(const QVector<int> &itemIds)>;

    explicit LibraryPanel(Database *db, QWidget *parent = nullptr);
    ~LibraryPanel() override { if (tempoCancel_) tempoCancel_->store(true); if (trimCancel_) trimCancel_->store(true); }
    void setFooter(QWidget *footer);
    bool replaceAudio(int id, const QString &path);                 // másik hangfájl ugyanahhoz az elemhez
    QVector<int> copyItems(const QVector<int> &ids, int categoryId); // önálló másolat (új fájl, új elem)
    void reloadView();                          // az oszlopok sorrendje, a rendezés és a fa a beállításokból (munkatér betöltése)
    void applyFont();                           // a lista saját betűmérete (ui/libraryFontPx)
    QVector<int> selectedItemIds() const;
    void selectItems(const QVector<int> &ids);   // a megadott elemek kijelölése (szükség esetén a szűrő törlésével)
    Item currentItem() const;
    bool hasFocusInTable() const;

    void chooseFiles();
    void chooseFolder();
    // Fájlok és mappák beolvasása; kategóriát az importáló ablakban kell választani.
    void importPaths(const QStringList &paths, Done done = {});
    void chooseList();                                   // Importálás → Lista (CSV, TXT, M3U)…
    void importList(const QVector<listimp::Record> &records, bool updateExisting);
    void openCategories();
    void editStream(int itemId);          // élő stream felvétele (0) vagy módosítása
    void editLine(int itemId);            // vonalbemenet (hangkártya-bemenet) felvétele (0) vagy módosítása
public:
    // A hangkártya-bemenetek listája a vonalbemenet-elemhez (a főablak adja; nélküle csak az alapértelmezett).
    void setInputDeviceProvider(std::function<QStringList()> f) { inputDevices_ = std::move(f); }
    std::function<QStringList()> inputDevices_;
    void setView(int view);               // 0: hangtár, 1: lejátszott elemek
    // Távoli szerkesztő: a hangtár csak olvasható (nincs import, törlés, szerkesztés); a ráejtett fájlok feltöltésre mennek.
    void setRemoteMode(bool on);
    void setRemoteEdit(bool on) { remoteEdit_ = on; }   // a távoli szerkesztőben is szerkeszthető és törölhető (joggal)
    bool remoteEdit_ = false;
    void setInfoOpen(bool open);          // az „Infó” gomb kiemelése, amíg az ablak nyitva van

signals:
    void infoRequested();                 // a fejléc „Infó” gombja (az Infó ablak megnyitása vagy bezárása)
    void viewRequested(int view);         // a fejléc legördülője: 0 hangtár, 1 lejátszott elemek, 2 cartwall
    void filesDropped(const QStringList &paths);       // csak távoli módban
    void addToPlaylist(const QVector<int> &itemIds);
    void previewRequested();
    void editRequested(int itemId);
    void spotEditorRequested(int itemId);
    void cartRequested(int cartNo);
    void deleteRequested(const QVector<int> &ids);
    void packageRequested(const QVector<int> &ids);
    void sendRequested(const QVector<int> &ids);
    void scheduleRequested(int itemId);
    void selectionTouched();
    void message(const QString &text);

protected:
    bool eventFilter(QObject *, QEvent *) override;
    void resizeEvent(QResizeEvent *) override;

public:
    void trimSilence(const QVector<int> &ids);   // csend levágása a kijelölt elemeken (háttérben)
protected:
    void showEvent(class QShowEvent *e) override;

private:
    bool reloadPending_ = false;   // rejtve maradt le egy hangtár-frissítés
    void reloadFromDb();
    void reloadCategories();
    void contextMenu(const QPoint &pos);
    void deleteSelected();
    void setEnergy(const QVector<int> &ids, int energy);
    void editDayparts(const QVector<int> &ids);
    void estimateTempo(const QVector<int> &ids, bool key = false);
    std::shared_ptr<std::atomic<bool>> tempoCancel_;
    std::shared_ptr<std::atomic<bool>> trimCancel_;

    // Hangtár-karbantartás (LibraryTools.cpp): szűrők, mentett keresések, tömeges műveletek, duplikátumok.
    QWidget *makeFilterButton();
    QWidget *makeToolBars();
    void showFilterMenu();
    void applySmart(const QString &key);
    void saveCurrentFilter();
    void updateFilterBar();
    void updateBulkBar();
    void fixData(int mode);              // 0 szóközök, 1 nagy kezdőbetűk, 2 „Előadó - Cím” szétválasztása, 3 csere,
                                         // 4–7 kis- és nagybetűk (changeCase), a library/caseTarget mezőin
    void checkMissing();
    void refilterNow();
    class QToolButton *filterBtn_ = nullptr;
    class QFrame *filterBar_ = nullptr, *bulkBar_ = nullptr;
    QLabel *filterLabel_ = nullptr, *bulkLabel_ = nullptr;
    QPushButton *bulkIntro_ = nullptr;
    class FileCheck *fileCheck_ = nullptr;
    int missingProgress_ = -1;           // a hiányzó fájlok keresése: hány %-nál tart (−1: nem fut)
    // A kategóriafa (LibraryTree.cpp): balra típusok → kategóriák elemszámmal, a karbantartó szűrők, a mentett
    // keresések és a kikapcsolt elemek. Keskeny panelen (vagy ha elrejtették) a fejléc gombja alól nyílik le.
    class LibraryTree *tree_ = nullptr;
    class QSplitter *split_ = nullptr;
    class QToolButton *treeBtn_ = nullptr, *crumbBtn_ = nullptr;
    QFrame *treePopup_ = nullptr;
    QTimer *treeTimer_ = nullptr;
    QVector<Category> cats_;             // a hangtár kategóriái (a playlist típusúak nélkül)
    int selCat_ = 0;                     // a fában kijelölt kategória (0: nincs)
    QString selKind_;                    // a fában kijelölt típus (üres: nincs)
    bool treeWanted_ = true, narrow_ = false, treeRebuilding_ = false;
    QList<int> splitSizes_;
    QWidget *buildTree(QWidget *right);  // a fa és a jobb oldal közös elválasztóval
    void reloadTree();                   // számok, mentett keresések; a kijelölés és a kinyitott ágak megmaradnak
    void scheduleTreeReload();
    void treeNodeActivated(class QTreeWidgetItem *node);
    void treeContextMenu(const QPoint &pos);
    void selectTreeNode();               // a fa kijelölése a mostani szűrő szerint (szűrés nélkül)
    void updateTreeVisibility();
    void applyColumnOrder();
    std::function<void()> showColumns_;         // a beállítás szerint látható oszlopok
    void reloadTreeSettings();
    void updateCrumb();
    void showTreePopup();
    void saveTreeOpen();
    QSet<int> filterCategories() const;
    QString filterName() const;          // „Zene › Pop”
    void applySaved(const class QJsonObject &o);
    void dropOnCategory(const QVector<int> &ids, int categoryId, bool move);
    void newCategory(const QString &kind);
public:
    void openDuplicates();
    void selectCategoryNode(int categoryId, const QString &kind = {});   // fejlesztői ellenőrzéshez is
    void dropForTest(const QVector<int> &ids, int categoryId, bool move) { dropOnCategory(ids, categoryId, move); }
    class QTreeWidget *treeWidget() const;
    // Billentyűzetes navigáció: a lista és a keresőmező fókuszba állítása; a körbejáráshoz a célok.
    void focusList();
    void focusSearch();
    QWidget *listWidget() const;
    QWidget *searchWidget() const;
    bool searchVisible() const;
    void showDisabledForTest() { setDisabledView(true); }
    void setSmartFilter(const QString &key) { applySmart(key); }   // fejlesztői ellenőrzéshez is
private:

    Database *db_;
    LibraryModel *model_;
    QTableView *view_;
    QLineEdit *search_;
    QLabel *empty_;
    QVBoxLayout *layout_;
    QPointer<QDialog> importDialog_, categoriesDialog_;
    QPushButton *importBtn_ = nullptr, *catBtn_ = nullptr, *infoBtn_ = nullptr;
    bool remote_ = false;
    // A fejléc legördülője: Adatbázis vagy Lejátszott elemek (az adásnapló, a legfrissebb felül).
    class ViewTabs *viewMode_ = nullptr;
    QLabel *remoteTitle_ = nullptr;             // távoli szerkesztő: a fülek helyén
    class QTableWidget *log_ = nullptr;
    QTimer *logTimer_ = nullptr;
    QVector<LogRow> logRows_;
    void setLogMode(bool on);
    bool logMode_ = false;
    QLabel *disabledHint_ = nullptr;
    void setDisabledView(bool on);
    void setItemsEnabled(const QVector<int> &ids, bool on);
    void reloadLog();
    bool logMode() const;
};

// Importálás a hangtárba. A fájlok keresése és a címkék olvasása háttérszálon megy (hálózati meghajtón egy nagy mappa
// átnézése percekig is tarthat): közben a program, az adás és ez az ablak is kezelhető. Az adatbázisba a fő szál ír.
class ImportDialog : public QDialog {
    Q_OBJECT
public:
    ImportDialog(Database *db, const QStringList &paths, QWidget *parent);
    ~ImportDialog() override;

signals:
    void imported(const QVector<int> &itemIds, int added, int existing, int failed);
    void categoriesRequested();

private:
    void rescan();
    void reloadCategories(int selectId = 0);
    void start();
    void step();
    void scanDone(int gen, const QStringList &files, bool cancelled);
    void finish();

    std::shared_ptr<struct ImportScanJob> scan_;     // a futó keresés (háttérszál)
    std::shared_ptr<struct ImportReadJob> read_;     // a futó címkeolvasás (háttérszál)
    int scanGen_ = 0;
    bool scanning_ = false;
    QTimer *scanTimer_ = nullptr;

    Database *db_;
    QStringList paths_, files_;
    QLabel *summary_;
    QCheckBox *recursive_;
    QComboBox *category_;
    QProgressBar *progress_;
    QPushButton *go_, *cancel_, *manage_;
    QTimer *timer_;
    QVector<int> ids_;
    int index_ = 0, added_ = 0, existing_ = 0, failed_ = 0, categoryId_ = 0;
    bool running_ = false;
};

// Duplikátumok keresése és összevonása (Hangtár → Szűrő → Duplikátumok…).
class DuplicatesDialog : public QDialog {
    Q_OBJECT
public:
    DuplicatesDialog(Database *db, QWidget *parent);
    int groupCount() const;              // fejlesztői ellenőrzéshez
    void mergeNow();                     // kérdés nélkül (fejlesztői ellenőrzéshez)

signals:
    void message(const QString &text);

private:
    void search();
    void merge(bool ask);
    void updateButton();
    Database *db_;
    QVector<Item> items_;
    class QTreeWidget *tree_;
    QCheckBox *byName_, *byFile_, *sameLength_;
    QLabel *summary_;
    QPushButton *merge_;
};

class CategoriesDialog : public QDialog {
    Q_OBJECT
public:
    CategoriesDialog(Database *db, QWidget *parent);

private:
    void reload(int selectId = 0);
    void showCurrent();
    void save();
    void remove();

    Database *db_;
    class QTreeWidget *tree_;
    QLineEdit *name_;
    QComboBox *kind_, *color_, *parent_;
    QComboBox *mixTpl_ = nullptr;     // a kategória mix sablonja (Beállítások → Automatikus mix → Sablon)
    class QCheckBox *noStretch_ = nullptr;     // időnyújtás tiltva a kategóriában
    class TransOutEdit *transOut_ = nullptr;   // a kategória elemeinek kilépése a következő elemre
    void fillTemplates(int select, int parentId = 0);
    void fillParents(int id, const QString &kind, int select);
    QLabel *info_, *path_;
    QPushButton *save_, *delete_, *addSub_;
    int editingId_ = 0, newParent_ = 0;
};

class LogDialog : public QDialog {
    Q_OBJECT
public:
    LogDialog(Database *db, QWidget *parent);

private:
    void reload();
    void exportCsv();
    Database *db_;
    QTableWidget *table_;
    QVector<LogRow> rows_;
};
