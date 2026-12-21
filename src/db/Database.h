// SQLite adatbázis: hangtár, kategóriák, playlist, adásnapló.
#pragma once
#include "PlaylistRepair.h"
#include "PlaylistVersion.h"
#include "BroadcastReport.h"
#include "sched/ScheduleTiming.h"

#include <QDate>
#include <QDateTime>
#include <QHash>
#include <QSet>
#include <QJsonObject>
#include <QObject>
#include <functional>
#include <QString>
#include <QStringList>
#include <algorithm>
#include <QVector>

struct Category {
    int id = 0;
    QString kind, name, color;
    int itemCount = 0;
};

// Az óraséma elemének átmenete (Ütemező → Óraséma → Átmenet), a playlist sorában is: hogyan jön az elem az előző
// után (in), és hogyan jön utána a következő (out). Tárolva egy szövegként: „in:out:igazítás:halkítás”.
//   in:  auto (az automatikus mix), after (egymás után, átfedés nélkül), outro (az előző szám végére fekszik, az alatta
//        kiúszik), cut (a mix pontnál indul, az előzőt ½ mp alatt kiúsztatja)
//   out: auto, after (a következő a hallható vége után), intro (a következő szám alatta indul: az elem a szám intrójára
//        fekszik; csak megjelölt intrónál, különben egymás után)
//   align (intro): 0 = az elem vége az intró végére esik, 1 = a számmal együtt indul; duck: alatta a zene (dB).
struct ClockTrans {
    QString in = QStringLiteral("auto"), out = QStringLiteral("auto");
    int align = 0;
    double duckDb = -6;
    QString fixedMode;              // fix időpontú elemnél: "" = az általános szabály, "hard" = az időben kiúsztat, "soft" = megvárja a szólót
    bool isAuto() const { return in == QLatin1String("auto") && out == QLatin1String("auto"); }
    QString toString() const
    {
        if (isAuto() && fixedMode.isEmpty()) return QStringLiteral("");
        return QStringLiteral("%1:%2:%3:%4:%5").arg(in, out).arg(align).arg(duckDb).arg(fixedMode);
    }
    static ClockTrans fromString(const QString &s)
    {
        ClockTrans t;
        const QStringList p = s.split(QLatin1Char(':'));
        if (p.size() >= 2) {
            t.in = p[0].isEmpty() ? QStringLiteral("auto") : p[0];
            t.out = p[1].isEmpty() ? QStringLiteral("auto") : p[1];
        }
        if (p.size() >= 3) t.align = p[2].toInt();
        if (p.size() >= 4) t.duckDb = std::clamp(p[3].toDouble(), -30.0, 0.0);
        if (p.size() >= 5 && (p[4] == QLatin1String("hard") || p[4] == QLatin1String("soft"))) t.fixedMode = p[4];
        return t;
    }
};

struct Item {
    int id = 0;
    int categoryId = 0;             // a fő kategória (ez látszik a hangtárban, ez szól a mix sablonnál)
    QVector<int> extraCategories;   // további kategóriák (25. séma): az ütemező és a szűrők ezekben is megtalálják
    bool inCategory(int c) const { return c && (categoryId == c || extraCategories.contains(c)); }
    QString categoryName, kind, color;
    QString title, artist, path;
    qint64 durationMs = 0;
    qint64 lastPlayedAt = 0;        // Unix idő, 0 = még nem szólt
    qint64 mixOutMs = 0;            // ahol a következő elem indul; 0 = még nem ismert
    qint64 userMixOutMs = 0;        // a Mix editorban a számhoz mentett mix pont; 0 = nincs
    qint64 cueInMs = 0;             // innen indul a lejátszás
    qint64 fadeOutMs = -1;          // a számhoz mentett kiúsztatás; −1 = alapértelmezett
    QString fadeCurve;              // "linear", "log", "scurve" vagy üres
    qint64 introMs = 0;             // az intro vége (az ének kezdete); 0 = nincs megadva
    qint64 cueOutMs = 0;            // a számhoz mentett vég (itt hallgat el); 0 = nincs megadva
    qint64 mixInMs = 0;             // ez a pont illeszkedik az előző elem outro kezdetéhez (a kezdőpont után); 0 = a kezdőpont
    int energy = 0;                 // 1 nagyon nyugodt … 5 nagyon pörgős; 0 = nincs megadva
    double bpm = 0;                 // tempó; 0 = nem ismert
    int musicKey = 0;               // hangnem 1..24 (core/MusicKey.h); 0 = nem ismert
    int analysisVer = 0;            // a háttérelemzés verziója, amellyel már megnézte
    int vocal = 0;                  // ének (core/Vocal.h); 0 = nem ismert
    QString genre;                  // műfaj (szabad szöveg); üres = nincs megadva
    int dayparts = 0;               // napszakok bitmaszkja (lásd daypartOf); 0 = bármikor szólhat
    QString volumeEnv;              // hangerőgörbe (core/VolumeEnvelope.h: "ms:dB;…"); üres = változatlan hangerő
    qint64 autoIntroMs = -1;        // az intró-felismerés javaslata; −1 = nem nézte, 0 = nem talált
    qint64 addedAt = 0;             // mikor került a hangtárba (unix mp)
    int playCount = 0;
    qint64 fileSize = 0;
    bool enabled = true;            // kikapcsolt elem: az ütemező és a kitöltés nem választja (Hangtár → Kikapcsolt elemek)
    QString disabledReason;
    qint64 disabledAt = 0;          // unix mp
    ClockTrans trans;               // kilépés a következő elemre (például a következő szám intrójára); auto = a kategória szerint
    // Ennyi ideig tölti ki az adást: a mix pontig, ennek híján a teljes hossz egy becsült átfedéssel.
    eter::timing::RecordingTiming timing(bool estimateOverlap = true) const
    {
        return eter::timing::recording(durationMs, cueInMs, cueOutMs, mixOutMs, estimateOverlap);
    }
    qint64 airMs() const { return timing().advance; }
};

struct AnalysisJob {
    int id = 0;
    QString path;
    bool needBpm = false, needKey = false;
    bool needIntro = false;
    double bpm = 0;                 // a már ismert tempó (az intró végének ütemhez igazításához)
};

// Számkérés a weboldalról (Beállítások → Weboldal).
struct WebRequest {
    int id = 0;
    int remoteId = 0;               // az azonosítója a weboldalon
    int itemId = 0;
    QString title, artist;
    qint64 requestedAt = 0;         // unix mp
    QString status;                 // pending, queued, played, rejected, invalid, removed
    int entryId = 0;                // a playlist sora, amíg benne van
};


struct Entry {
    int id = 0;
    int playlistId = 0;
    int playlistKey = 0;            // ÉÉÉÉHHNNÓÓ – a sorrend ellenőrzéséhez
    QString source = "manual";      // "manual" vagy "scheduler"
    int fixedStartS = -1;           // fix kezdés az órán belül (mp), −1 = nincs
    int groupId = 0;                // kézzel készített playlist blokkja; 0 = nem tartozik blokkhoz
    QString groupName;
    bool overlay = false;           // az előtte és utána szóló elem átmenetére van ráfektetve
    qint64 overlayOffsetMs = 0;     // a kezdése a két elem közti mix ponthoz képest (negatív: előtte)
    ClockTrans trans;               // az óraséma szerinti átmenet (Ütemező → Óraséma → Átmenet)
    double overlayDuckDb = 0;       // ennyivel halkul alatta a zene
    QString note;                   // felirat a sor előtt (az órasémák „Jegyzet” eleme); üres = nincs
    bool parked = false;            // kihagyva, de a helyén marad (Delete / Shift+Delete); nem szól, nem számít az időbe
    Item item;
};

// Heti rács (előbeállítás). Az 1-es mindig megvan; az üres név a kijelzésben „Alap”.
struct WeekGrid {
    int id = 0;
    QString name;
    int position = 0;
};

// Időszak, amíg egy heti rács érvényes (yearly: minden évben, csak a hónap és a nap számít; átnyúlhat az év végén).
struct WeekGridPeriod {
    int id = 0;
    int gridId = 0;
    QDate from, to;
    bool yearly = false;
    bool contains(const QDate &d) const
    {
        if (!yearly) return d >= from && d <= to;
        const int md = d.month() * 100 + d.day(), a = from.month() * 100 + from.day(), b = to.month() * 100 + to.day();
        return a <= b ? (md >= a && md <= b) : (md >= a || md <= b);
    }
};

// Kézzel készített, elmentett playlist (a Playlist szerkesztőből).
struct SavedPlaylist {
    int id = 0;
    int categoryId = 0;
    QString name, categoryName, color;
    int count = 0;
    qint64 durationMs = 0;
};

// Egyedi mix két szomszédos playlist-sor között.
struct Transition {
    int toEntryId = 0, fromEntryId = 0;   // toEntryId == 0: nincs ilyen
    qint64 mixOutMs = 0;
    qint64 outEndMs = 0;                  // a kimenő elem itt hallgat el (a saját idejében); 0 = a mix pont + kiúsztatás
    qint64 fadeOutMs = 0;                 // a vég előtti kiúsztatás hossza
    QString fadeOutCurve = "scurve";
    qint64 cueInMs = 0;
    qint64 fadeInMs = 0;
    double startLevelDb = 0;
    int vtItemId = 0;                     // voice track az átmenet fölött; 0 = nincs
    qint64 vtOffsetMs = 0;                // a kezdése a mix ponthoz képest (negatív: előtte)
    double vtDuckDb = -9;                 // ennyivel halkul alatta a zene
};

struct Clock {
    int id = 0;
    QString name, color;
};

struct ClockSlot {
    int id = 0;
    int clockId = 0;
    int position = 0;
    QString type = "category";      // "category", "item", "fill", "note", "ads" (reklámblokk: a count a blokkhely sorszáma az órában)
    int categoryId = 0;
    int itemId = 0;
    int count = 1;
    int fixedOffsetS = -1;          // −1 = folytatólagos
    int energyMin = 0, energyMax = 0;   // a választható elemek energiája; 0 = nincs korlát
    bool backtime = false;          // „ads”: a blokk a következő fix pontnál (vagy az óra végén) ér véget (visszaidőzítés)
    bool upToFit = false;           // „category”: legfeljebb count darab, de csak amennyi a következő fix pontig elfér
    QString note;                   // "note": a playlistben megjelenő felirat (nem szól, nem foglal időt)
    int sweeperCategoryId = 0;      // sweeper az ide vezető átmenetre ebből a kategóriából; 0 = nincs
    double sweeperDuckDb = -6;      // ennyivel halkul alatta a zene
    ClockTrans trans;               // az elem átmenete (belépés, kilépés)
    QString label;                  // megjelenítéshez: kategória vagy elem neve
    QString kind, color;
    // Súlyozott kategóriaválasztás: (kategória, százalék) párok; üres = csak a categoryId kategóriából választ.
    QVector<QPair<int, int>> weights;
};

// Beszórás az óraséma szintjén: a zenei nyílások elemét `percent` százalék eséllyel a kategória egy eleme váltja.
struct ClockInject {
    int id = 0, clockId = 0, categoryId = 0;
    int percent = 10;
    QString fromMd, toMd;           // „HH-NN” időablak (évente ismétlődik); üres = mindig él
    QString label, color;           // megjelenítéshez: a kategória neve és színe
    bool activeOn(const QDate &day) const;
};

// Reklámkampány: érvényesség, heti rács (nap × óra adásszám), a spotjai (forgatva) és a blokkon belüli helye.
struct AdCampaign {
    int id = 0;
    QString name, client, color = QStringLiteral("#f5a524");
    QString sector;                 // ágazat (pénzügy, bank…): ugyanaz az ágazat nem kerül egy blokkba
    QDate startDate, endDate;
    int minGapMin = 20;             // két adása között legalább ennyi perc
    int position = 0;               // a blokkon belül: 0 bárhol, 1 első, 2 utolsó
    bool enabled = true;
    QByteArray grid;                // 7 × 24 adásszám (0–9), hétfő 0 órától
    int rot = 0;                    // a spotok forgatásának állása
    QVector<int> spots;             // hangtárelemek, sorrendben
    int at(int weekday0, int hour) const       // weekday0: 0 hétfő … 6 vasárnap
    {
        const int i = weekday0 * 24 + hour;
        return i >= 0 && i < grid.size() ? std::clamp(grid[i] - '0', 0, 9) : 0;
    }
    void set(int weekday0, int hour, int n)
    {
        if (grid.size() != 168) grid = QByteArray(168, '0');
        grid[weekday0 * 24 + hour] = char('0' + std::clamp(n, 0, 9));
    }
    int weekTotal() const { int s = 0; for (int d = 0; d < 7; ++d) for (int h = 0; h < 24; ++h) s += at(d, h); return s; }
    bool activeOn(const QDate &d) const { return enabled && d.isValid() && d >= startDate && d <= endDate; }
    int totalOrdered() const        // a kampány teljes időszakára
    {
        int s = 0;
        for (QDate d = startDate; d.isValid() && d <= endDate; d = d.addDays(1))
            for (int h = 0; h < 24; ++h) s += at(d.dayOfWeek() - 1, h);
        return s;
    }
};

// Cartwall: színes, névvel ellátott gombfal; a gombjai (cartok) azonnal indítható hangok.
struct Cartwall {
    int id = 0;
    QString name, color;
    int cols = 4, rows = 4;         // a rács mérete (oszlop × sor), legfeljebb 8 × 8
};

struct Cart {
    int slot = -1;                  // a gomb helye a falon, 0-tól
    int itemId = 0;                 // hangtárelem; 0 = tallózott fájl
    QString path, label;
    qint64 durationMs = 0;
    QString color;                  // a gomb saját színe; üres: a fal színe
    int spanW = 1, spanH = 1;       // a gomb mérete rácshelyekben (széles: 2 × 1, magas: 1 × 2, nagy: 2 × 2)
};

// Időzített esemény: egy hangtárelem vagy egy mentett playlist adott időpontban bekerül a playlistbe,
// vagy azonnal elindul. Egyszeri (adott napon) vagy hetente ismétlődő (a kijelölt napokon).
struct TimedEvent {
    int id = 0;
    bool enabled = true;
    int itemId = 0;                 // hangtárelem, vagy …
    int playlistId = 0;             // … mentett playlist (a kettő közül pontosan az egyik)
    QString action = "next";        // "next": következőként, "end": a playlist végére, "start": azonnal indul
    int timeS = 0;                  // a nap ennyiedik másodperce
    QDate date;                     // egyszeri esemény napja; érvénytelen: hetente ismétlődik
    int weekdays = 0;               // ismétlődő esemény napjai: 1. bit hétfő … 7. bit vasárnap
    qint64 lastFiredAt = 0;         // a legutóbbi teljesült alkalom (Unix idő), hogy ne fusson kétszer
    QString label;                  // megjelenítéshez: az elem címe vagy a playlist neve
};

// A rendszeróra; fejlesztői teszthez eltolható.
namespace eter {
QDateTime now();
void setClockOffsetMs(qint64 ms);
}

struct LogRow {
    qint64 startedAt = 0, endedAt = 0;
    QString kind, title, artist, mode, endReason;
    int player = 0;
    int itemId = 0;                 // 0: az elem azóta törölve
};

// A típusok (kind) felirata a felületen
QString kindLabel(const QString &kind);
QStringList kindKeys();

class Database : public QObject {
    Q_OBJECT
public:
    explicit Database(QObject *parent = nullptr);
    ~Database() override;

    static constexpr int kSchemaVersion = 33;   // a legújabb séma (PRAGMA user_version)
    bool open(const QString &path, QString *err = nullptr);
    QString path() const { return path_; }

    QString setting(const QString &key, const QString &fallback = {});
    bool setSetting(const QString &key, const QString &value);

    // Kategóriák
    QVector<Category> categories();
    QVector<Category> itemCategories();              // a hangtár kategóriái (a playlist típusúak nélkül)
    QVector<Category> playlistCategories();          // csak a playlist típusúak
    int addCategory(const QString &name, const QString &kind, const QString &color, QString *err = nullptr);
    bool updateCategory(int id, const QString &name, const QString &kind, const QString &color, QString *err = nullptr);
    bool deleteCategory(int id, QString *err = nullptr);

    // Hangtár
    int itemIdByPath(const QString &path);              // 0 = nincs
    QHash<QString, int> itemPathIds();                  // minden elem fájlútja → azonosító (az importáláshoz)
    int addItem(const Item &item, QString *err = nullptr);
    // A teljes hangtár. Gyorsítótárból jön, amíg az adatbázis nem változott (az SQLite total_changes() ennél a
    // kapcsolatnál, a data_version a más kapcsolatok változásainál nő): nagy hangtárnál az indulás és az oldalak így
    // nem olvassák be többször ugyanazt.
    QVector<Item> items();
    // A gyorsítótár elengedése: a hangtár saját példánya így helyben módosítható, másolat nélkül (különben egy
    // nagy hangtár kétszer lenne a memóriában). A következő items() újra beolvas.
    void dropItemsCache();
    Item item(int id);
    int itemCount();
    void setItemsCategory(const QVector<int> &ids, int categoryId);
    // További kategóriák (egy fájl több kategóriában): hozzáadás / elvétel; a fő kategóriát nem érinti.
    void addItemsToCategory(const QVector<int> &ids, int categoryId);
    void removeItemsFromCategory(const QVector<int> &ids, int categoryId);
    void setItemExtraCategories(int id, const QVector<int> &categoryIds);
    QHash<int, int> extraCategoryCounts();          // kategória → hány elem van benne további kategóriaként
    // Az elem szerkesztőjéhez: album és év (ezek nincsenek az Item-ben), az adatok és a jelölőpontok mentése.
    void itemExtra(int id, QString *album, int *year);
    void updateItemDetails(int id, int categoryId, const QString &title, const QString &artist, const QString &album, int year);
    // Figyelt mappák (core/FolderWatch): az elemek ezekben a mappákban (id, útvonal, méret, módosítási idő, hossz).
    QVector<struct WatchedFile> filesUnder(const QStringList &folders);
    // A fájl megváltozott (vagy újabbra cserélődött): új útvonal, méret, idő és hossz. A fájl végéhez kötött jelölők
    // (kézi mix pont, végpont) a hossz változásával együtt mozdulnak, a programé (automatikus mix pont, hullámkép,
    // elemzés) újra elkészül.
    bool refreshItemFile(int id, const QString &path, qint64 size, qint64 mtime, qint64 durationMs, qint64 oldDurationMs,
                         QString *err = nullptr);
    bool updateStream(int id, const QString &url, qint64 durationMs, QString *err = nullptr);   // élő stream elem
    // Energia, tempó és napszakok (az ütemező szabályaihoz); negatív érték: az a mező marad.
    void setItemFlow(const QVector<int> &ids, int energy, double bpm, int dayparts);
    void setItemKey(const QVector<int> &ids, int key);   // 0 = nincs megadva
    void setItemVocal(const QVector<int> &ids, int vocal);   // core/Vocal.h; 0 = nem ismert
    void setItemGenre(const QVector<int> &ids, const QString &genre);   // üres = nincs megadva
    QStringList genres();                                    // a hangtárban használt műfajok (ábécében)
    void setItemTrans(const QVector<int> &ids, const ClockTrans &trans);   // kilépés a következő elemre; auto = a kategória szerint
    // Online adatok gyorsítótára (TheAudioDB). found: 1 megvan, 0 nincs ilyen; fetchedAt: unix mp.
    struct OnlineMeta {
        bool known = false, found = false;
        QString data;
        qint64 fetchedAt = 0;
    };
    OnlineMeta onlineMeta(const QString &key);
    void setOnlineMeta(const QString &key, bool found, const QString &data);
    QHash<QString, qint64> onlineMetaTimes(const QString &prefix, bool found);   // kulcs → mikor kérdeztük
    void clearOnlineMeta();
    // Az album és az év, csak ha még üres (a kézzel vagy a címkéből kapott adatot nem írja felül).
    void fillAlbumYear(int itemId, const QString &album, int year);
    QHash<int, QPair<QString, int>> albumYears();             // elem → (album, év); üres/0 = nincs
    // Háttérelemzés (tempó, hangnem): a még meg nem nézett zenék, a számlálók és az eredmény mentése.
    // intro: az intró-felismerés is be van kapcsolva (Beállítások → Elemzés).
    QVector<AnalysisJob> analysisJobs(int version, int limit, bool intro = false);
    void analysisCounts(int version, int *pending, int *total, bool intro = false);
    void setItemAnalysis(int itemId, int version, double bpm, int key);
    void resetAnalysis();
    void resetAnalysis(const QVector<int> &ids);          // a kijelöltek újraelemzése (a hangtár tömeges műveletei)
    // Intró-javaslat (0 = nem talált); apply: be is írja intróként, ha ott még nincs semmi.
    void setItemAutoIntro(int itemId, qint64 ms, bool apply);
    int acceptAutoIntros(const QVector<int> &ids);        // a javaslatok elfogadása, ahol még nincs intró; hány lett
    // introMs: 0 = nincs; outroMs (az outro kezdete, vagyis a mix pont): 0 = automatikus.
    void setItemMarkers(int id, qint64 cueInMs, qint64 introMs, qint64 outroMs);
    void setItemEnds(int id, qint64 cueOutMs, qint64 mixInMs);   // 0 = nincs megadva
    void setItemLastPlayed(int id, qint64 unixSecs);      // csak előre viszi (átköltözéskor a régi rendszer adata)
    bool deleteItem(int id, QString *err = nullptr);
    // Duplikátumok összevonása: a removeIds elemek minden hivatkozása a keepId-re kerül, utána törlődnek a hangtárból
    // (a fájlok maradnak). Hány elemet vont össze.
    int mergeItems(int keepId, const QVector<int> &removeIds, QString *err = nullptr);
    // Az elem adatainak tömeges javítása: a cím (üres: marad) és az előadó.
    void setItemTitleArtist(int id, const QString &title, const QString &artist);
    void setItemDuration(int id, qint64 ms);
    void setItemAutoMix(int id, qint64 mixOutMs);
    void beginBatch();
    void endBatch();
    void notifyItemsChanged();
    void notifyItemAnalyzed(int itemId) { emit itemAnalyzed(itemId); }
    // Elemek ki- és visszakapcsolása (reason: miért; visszakapcsoláskor nem számít). Jelzi az itemsChanged-et.
    void setItemsEnabled(const QVector<int> &ids, bool enabled, const QString &reason = QString());

    // Számkérések a weboldalról
    int addWebRequest(const WebRequest &r);     // 0: már megvan (ugyanaz a távoli azonosító)
    WebRequest webRequestByRemote(int remoteId);
    QVector<WebRequest> webRequests(const QStringList &statuses = {});
    void setWebRequestStatus(int id, const QString &status, int entryId = -1);

    // Playlist
    int playlistFor(const QDate &date, int hour, int *key = nullptr);
    Entry addEntry(int playlistId, int itemId, const QString &source = "manual", int fixedStartS = -1,
                   int groupId = 0, const QString &groupName = {});
    int nextGroupId();
    void setEntryGroup(int entryId, int groupId, const QString &groupName);
    void setEntryOverlay(int entryId, bool on, qint64 offsetMs = 0, double duckDb = 0);
    void setEntryTrans(int entryId, const ClockTrans &t);
    void setEntryNote(int entryId, const QString &note);

    // Cartwall
    QVector<Cartwall> cartwalls();
    int addCartwall(const QString &name, const QString &color);
    void updateCartwall(int id, const QString &name, const QString &color);
    void setCartwallGrid(int id, int cols, int rows);
    void deleteCartwall(int id);
    QVector<Cart> carts(int wallId);
    void setCart(int wallId, const Cart &cart);
    void clearCart(int wallId, int slot);

    // Időzített események
    QVector<TimedEvent> timedEvents();
    int saveTimedEvent(const TimedEvent &e);            // id == 0: új; visszaadja az azonosítót
    void deleteTimedEvent(int id);
    void markEventFired(int id, qint64 occurrence, bool disable);
    QVector<Entry> queueFixedEvent(const TimedEvent &event, const QDateTime &at, const QVector<int> &items,
                                   int groupId, const QString &label);

    // Mentett playlistek
    QVector<SavedPlaylist> savedPlaylists();
    QVector<Item> savedPlaylistItems(int playlistId);
    // id == 0: új; visszaadja az azonosítót, hiba esetén 0-t.
    int saveSavedPlaylist(int id, int categoryId, const QString &name, const QVector<int> &itemIds, QString *err = nullptr);
    void deleteSavedPlaylist(int id);
    bool playlistGenerated(int playlistId);
    int playlistEntryCount(int playlistId);   // az óra elemei (bármilyen állapotban)
    void markGenerated(int playlistId, int clockId);
    // A megadott órától kezdve törli az ütemező még várakozó sorait (újrageneráláshoz).
    bool replaceablePlaylist(int playlist);
    bool deleteSchedulerEntriesAt(int key);
    std::function<bool(int)> playlistReplacementLocked;
    // A megadott óra előtti, le nem játszott ütemezett sorok törlése.
    void purgeSchedulerEntriesBefore(int beforeKey, const QSet<int> &retained = {});

    // Ütemező: órasémák és heti rács
    QVector<Clock> clocks();
    int addClock(const QString &name, const QString &color, QString *err = nullptr);
    bool updateClock(int id, const QString &name, const QString &color, QString *err = nullptr);
    void deleteClock(int id);
    int duplicateClock(int id, const QString &newName);
    QVector<ClockSlot> clockSlots(int clockId);
    int addSlot(const ClockSlot &slot);
    void updateSlot(const ClockSlot &slot);
    void deleteSlot(int slotId);
    QVector<QPair<int, int>> slotWeights(int slotId);
    void setSlotWeights(int slotId, const QVector<QPair<int, int>> &weights);
    // Reklám (lásd AdCampaign, sched/AdPlanner): kampányok, blokkhelyek, a playlist reklámsorai és az adásigazolás.
    QVector<AdCampaign> adCampaigns();
    int saveAdCampaign(const AdCampaign &c);             // új (id 0) vagy módosítás; az azonosító (0: hiba)
    void deleteAdCampaign(int id);
    void setAdCampaignRot(int id, int rot);
    // Blokkhelyek: weekday 0 = minden nap, 1–7 = hétfő–vasárnap saját beállítása; óránként a percek.
    QHash<int, QVector<int>> adPlaces(int weekday);      // óra → percek (rendezve)
    bool adPlacesOwn(int weekday);                       // van-e saját beállítása a napnak
    void setAdPlaces(int weekday, const QHash<int, QVector<int>> &places, bool own = true);
    QVector<int> adPlacesAt(const QDate &day, int hour); // az adott napra érvényes percek
    void markAdEntry(int entryId, int campaignId);
    QHash<int, int> adEntryCampaigns(const QVector<int> &entryIds);   // sor → kampány
    QHash<int, int> adPlayedCounts(qint64 from, qint64 to);           // kampány → adásba ment spotok (az időszakban)
    struct AdPlay { qint64 at = 0; int campaignId = 0; QString campaign, client, title; qint64 durationMs = 0; };
    QVector<AdPlay> adPlays(qint64 from, qint64 to);
    // Ütemezett riport: a playlist reklámsorai (élő) és a korábbi napoké (a tisztításkor az ad_schedule_hist-be mentve).
    struct AdScheduled { QDate date; int hour = 0; int campaignId = 0; QString block, campaign, client, title, status; };
    QVector<AdScheduled> adScheduled(const QDate &from, const QDate &to);
    struct AdBlockInfo { int hour = 0; QString name; int spots = 0; qint64 ms = 0; };
    QVector<AdBlockInfo> adBlocksOn(const QDate &day);   // a nap playlistjében lévő reklámblokkok
    QVector<ClockInject> clockInjects(int clockId);
    void setClockInjects(int clockId, const QVector<ClockInject> &rules);
    void reorderSlots(int clockId, const QVector<int> &slotIds);
    QHash<int, int> weekGrid();                          // az aktív rács (ma érvényes): nap*100+óra → séma
    QHash<int, int> weekGrid(int gridId);
    int clockAt(const QDate &date, int hour);
    bool hasWeekGrid();                                  // van-e bármelyik rácsban beosztott óra            // az adott órára érvényes rács sémája; 0 = nincs
    // Heti rácsok: kézzel választott aktív rács (active_week_grid), amit egy időszak felülírhat.
    QVector<WeekGrid> weekGrids();
    int addWeekGrid(const QString &name, int copyFrom = 0);
    void renameWeekGrid(int id, const QString &name);
    bool deleteWeekGrid(int id);                         // az utolsó rács nem törölhető
    int activeWeekGrid();                                // a kézzel választott (alapból az 1-es)
    void setActiveWeekGrid(int id);
    int gridFor(const QDate &date);                      // az adott napon érvényes rács
    QVector<WeekGridPeriod> weekGridPeriods();
    int addWeekGridPeriod(const WeekGridPeriod &p);
    void updateWeekGridPeriod(const WeekGridPeriod &p);
    void deleteWeekGridPeriod(int id);
    static QString gridDisplayName(const WeekGrid &g);
    void setGrid(int weekday, int hour, int clockId);    // az aktív rácsba; clockId 0 = törlés
    void setGrid(int gridId, int weekday, int hour, int clockId);
    void setEntryStatus(int entryId, const QString &status);
    void setEntryParked(int entryId, bool parked);   // kihagyva, de a helyén marad
    void deleteEntry(int entryId);
    int openEntriesForItem(int itemId);          // hány playlist-sor vár még erre az elemre vagy szól éppen (nem lejátszott, nem kihagyott)
    void deleteDoneEntriesForItem(int itemId);   // az elem lejátszott és kihagyott sorai a playlistekből
    // The outer owner commits queue edits and their history together. Nested callers share its origin and snapshots.
    class PlaylistMutation {
    public:
        PlaylistMutation(Database &db, const QString &source, const QString &description, const QString &author = {});
        ~PlaylistMutation();
        PlaylistMutation(const PlaylistMutation &) = delete;
        PlaylistMutation &operator=(const PlaylistMutation &) = delete;
        bool ready() const;
        bool commit();
    private:
        friend class Database;
        Database &db_;
        PlaylistMutation *owner_;
        QString source_, description_, author_;
        QHash<int, QVector<PlaylistVersionRow>> before_;
        bool *previousFailure_ = nullptr;
        bool active_ = false, failed_ = false, itemsChanged_ = false;
    };
    QString playlistMutationStamp() const;
    bool hasPlaylistMutation() const { return playlistMutation_ != nullptr; }
    void saveOrder(const QVector<QPair<int, int>> &entryAndPlaylist);
    int existingPlaylistForHour(int hourKey);
    QVector<PlaylistVersionRow> playlistVersionRows(int playlist, bool *ok = nullptr);
    QVector<PlaylistVersion> playlistVersions(int playlist);
    PlaylistVersion playlistVersion(int playlist, const QString &id);
    bool recordPlaylistChange(int playlist, const QVector<PlaylistVersionRow> &before,
                              const QVector<PlaylistVersionRow> &after, const QString &source,
                              const QString &description, const QString &author = {}, bool inTransaction = false);
    bool pinPlaylistVersion(int playlist, const QString &id, bool pin);
    RepairResult restorePlaylistVersion(int playlist, const QString &id, const QByteArray &revision,
                                       const QString &author);
    QVector<AsPlayedEvidence> reconciliationEvidence(int playlist);
    void linkAsPlayedRecovery(int log, const QString &relationship);
    RepairResult reconcileCompletedEntries(int playlist, const QVector<int> &entries,
                                           const QByteArray &revision, const QString &author);
    QByteArray playlistRevision(int playlist);
    struct InterruptedQueue {
        int activeItem = 0;
        int nextEntry = 0;
        int playlist = 0;
        int hourKey = 0;
        bool ambiguous = false;
    };
    InterruptedQueue assessInterruptedQueue();
    void appendRecoveryIncident(QJsonObject incident);
    bool hasInterruptedPlayout();
    bool reopenInterruptedEntry(int entry, int item, int playlist, const QByteArray &revision, qint64 lastPositionAt);
    RepairResult applyPlaylistRepair(const PlaylistRepair &repair);
    RepairResult restorePlaylistRepair(int playlist, const QByteArray &revision, const QString &author = {});
    QVector<int> repairAddedEntries(int playlist);
    QVector<int> parkingRepairEntries(int playlist);
    bool applyParkingRepair(int playlist, const QByteArray &revision, const QVector<int> &entries,
                            const QString &proposal, bool restore = false);
    QVector<Entry> pendingEntries();
    bool itemInPlaylist(int itemId);

    // Mix
    Transition transition(int toEntryId);
    void saveTransition(const Transition &t);
    void deleteTransition(int toEntryId);
    QHash<int, int> transitionPairs();                   // bejövő sor → kimenő sor
    QVector<Transition> transitionsFor(const QVector<int> &toEntryIds);

    // Távoli szerkesztő: a playout adatainak helyi tükre (a playout azonosítóival).
    struct MirrorRow {
        Entry entry;
        QString status;                                  // pending, playing, played, skipped
    };
    bool mirrorLibrary(const QVector<Category> &categories, const QVector<Item> &items);
    bool mirrorUpsertItem(const Item &item, const Category &category);
    bool mirrorState(const QVector<MirrorRow> &rows, const QVector<Transition> &transitions);
    // Ha be van állítva, a Mix editor mentései (átmenet, a számok jelölői) ide is jelzik magukat:
    // a távoli szerkesztő így küldi tovább őket a playoutnak.
    std::function<void(const QString &op, const QJsonObject &args)> remoteHook;
    void setItemMixDefaults(int itemId, qint64 mixOutMs, qint64 fadeOutMs, const QString &curve, qint64 cueOutMs);
    void clearItemMixDefaults(int itemId);
    void setItemCueIn(int itemId, qint64 cueInMs);
    void setItemIntro(int itemId, qint64 introMs);
    void setItemVolumeEnvelope(int itemId, const QString &envelope);   // üres: törlés
    int voiceTrackCategory();            // az első voice track típusú kategória; ha nincs, létrehozza

    // Adásnapló
    void setLocalPlayMetrics(int log, qint64 scheduled, const QString &basis, const QString &source,
                             int encoderEnabled, int encoderConnected);
    void finishLocalPlay(int log, const QString &reason, qint64 localDurationMs);
    bool recordBroadcastOutcome(int entry, const QString &kind, const QString &relationship = {});
    QVector<BroadcastReportRow> broadcastReport(int playlist, const QDateTime &hour);
    int logStart(const Item &item, int entryId, int player, const QString &mode);
    void logEnd(int logId, const QString &reason);
    int logMic(const QString &title, const QString &mode);
    QVector<LogRow> log(int limit);
    struct TopRow { int itemId = 0; QString title, artist; int plays = 0; };
    // A legtöbbet játszott zenék a megadott időpont (unix mp) óta, a játszások száma szerint csökkenően.
    QVector<TopRow> topPlayed(qint64 since, int limit);

signals:
    void categoriesChanged();
    void itemsChanged();
    void itemAnalyzed(int itemId);            // a háttérelemzés kitöltötte az elem tempóját, hangnemét vagy intróját (csak a sora frissül)
    void itemPlayed(int itemId, qint64 at);   // adásba ment (unix mp): csak a „Legutóbb adásban” és a lejátszásszám változott
    void itemsMerged(const QHash<int, int> &removedToKept);   // duplikátumok összevonása után
    void clocksChanged();
    void savedPlaylistsChanged();
    void timedEventsChanged();
    void weekGridsChanged();

private:
    bool createSchema(QString *err);
    bool trackPlaylistMutation(int playlist);
    bool trackEntryMutation(int entry);
    void writeTransition(const Transition &t);
    PlaylistMutation *playlistMutation_ = nullptr;
    QString playlistMutationSession_;
    quint64 playlistMutationSequence_ = 0;
    void housekeeping();
    bool initPlaylistHistory(QString *err);
    QString path_;
    QVector<Item> itemsCache_;
    qint64 itemsCacheChanges_ = -1, itemsCacheVersion_ = -1;
};
