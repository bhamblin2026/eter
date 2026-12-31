// Ütemező: az órasémákból és a heti rácsból óránkénti playlisteket készít.
#pragma once
#include "core/Genres.h"
#include "db/Database.h"

#include <QSet>

#include <algorithm>
#include <functional>

struct GenerateResult {
    int hours = 0;          // ennyi órához készült playlist
    int entries = 0;        // ennyi elem került be
    int relaxed = 0;        // ennyi helyen kellett lazítani valamelyik szabályon
    // Melyik szabályon (a legszigorúbb lazítás szerint): 1 a zenei folyam (lassú számok, energiaugrás, tempó,
    // hangnem, ének), 2 a hely energiasávja, 3 az ismétlés (előadó, szám), 4 a napszak.
    int relaxedBy[5] = {0, 0, 0, 0, 0};
    int empty = 0;          // ennyi helyre nem jutott elem (üres kategória)
    int noClock = 0;        // ennyi órához nincs séma a heti rácsban
    int alreadyDone = 0;    // ennyi óra már elkészült (marad)
    int refilled = 0;       // ennyi már generált, de azóta kiürített jövőbeli óra készült el újra
    int external = 0;       // ennyi óra készült külső playlistből (figyelt mappa)
    int fallback = 0;       // ennyi „Külső” óra készült a tartalék sémából (nem volt fájl)
    int adBlocks = 0;       // ennyi reklámblokk készült
    int adUnplaced = 0;     // ennyi kért reklámadás nem fért el (nincs blokkhely, távolság, blokkhossz)
    int expired = 0;        // ennyi konkrét elem maradt ki, mert lejárt vagy még nem érvényes
    int sweepersSkipped = 0;    // ennyi sweeper maradt ki, mert nem fért a szám intrójára
    int crowded = 0;        // ennyi jingle maradt ki a halmozódás elleni szabály miatt
    void noteRelaxed(int level)
    {
        ++relaxed;
        ++relaxedBy[std::clamp(level, 0, 4)];
    }
};

// A generált sorrend ellenőrzése: hány egymást követő zene közti átmenet illik a tempó- és a hangnem-szabályhoz.
struct FlowStats {
    int transitions = 0;
    int tempoKnown = 0, tempoOk = 0;   // ahol mindkét tempó ismert / és a szabályon belül van
    int keyKnown = 0, keyOk = 0;       // ahol mindkét hangnem ismert / és illik (Camelot)
    int vocalKnown = 0, vocalOk = 0;   // számító (férfi, női, együttes, vegyes) énekű szám / és nem lépi túl a sorozatot
    int genreKnown = 0, genreOk = 0;   // megadott műfajú szám / és nem lépi túl az azonos műfaj sorozatát
};

// A zenei folyam szabályai két egymást követő zene között (az ütemező beállításaiból), a pontos időre igazításhoz is.
// tier(): 0 = minden szabálynak megfelel (tempó, hangnem, energia), 1 = a tempó illik, a hangnem vagy az energia nem,
// 2 = a tempó sem. Ismeretlen tempó, hangnem vagy energia mindenhez illik; a kikapcsolt szabály nem számít.
struct FlowRules {
    int bpmJumpPct = 0, keyRule = 0, energyJump = 0;
    static FlowRules load(Database *db);
    bool active() const { return bpmJumpPct > 0 || keyRule > 0 || energyJump > 0; }
    int tier(const Item *a, const Item *b) const;
};

class Scheduler {
public:
    explicit Scheduler(Database *db) : db_(db) {}

    // `from` órájától `hours` órányit generál. replace: a már meglévő ütemezett sorokat újra elkészíti.
    // Az automatikus generálás módja: folyamatosan (mindig „generate_ahead_hours” óra előre), vagy naponta egyszer
    // („generate_at”) a következő „generate_days” teljes napra. aheadHours: a folyó órától ennyi óra tartozik a tervbe.
    static bool dailyMode(Database *db);
    static QTime dailyAt(Database *db);
    static int dailyDays(Database *db);
    static int aheadHours(Database *db, const QDateTime &now);
    GenerateResult generate(const QDateTime &from, int hours, bool replace);
    // A megadott órákat generálja (a már elmúltakat kihagyja). replace: ezeknek az óráknak a meglévő ütemezett sorait
    // újra elkészíti; különben a már elkészült órák maradnak.
    GenerateResult generateHours(QVector<QDateTime> hours, const QDateTime &now, bool replace);

    // Mielőtt egy újragenerálás kicserélné az órákat (a változat mentéséhez): a megadott órák, vagy fromKey-től minden.
    std::function<void(const QVector<int> &keys, int fromKey)> beforeReplace;

    // Ezek az elemek nem kerülnek be (például mert a fájljuk nem érhető el).
    void setUnavailable(const QSet<int> &itemIds) { unavailable_ = itemIds; }
    // Külső playlistek (figyelt mappa): a „Külső playlist” sémájú és a séma nélküli órák ebből készülnek.
    void setExternal(class ExternalPlaylists *ext) { ext_ = ext; }
    // A sweeper ráfektethető-e a következő szám elejére: van intrója, és a sweeper belefér (½ mp tűréssel).
    static qint64 hookEstimateMs(int count, int lenS, const Item &intro, const Item &sfx, const Item &outro, int fadeMs);   // a hook-ajánló becsült hossza
    // „Az intró végére”: ennyivel a szám kezdete után indul a sweeper, hogy az intró végén érjen véget (0: nincs intrója, vagy nem fér bele).
    static qint64 sweeperIntroEndMs(const Item &sweeper, const Item &next);
    static bool sweeperFits(const Item &sweeper, const Item &next);
    // Szigorúan: a következő elem zene, és a sweeper teljes hosszában elfér az intrója alatt („különben kimarad” mód).
    static bool sweeperInside(const Item &sweeper, const Item &next);
    // Egy elem a kategóriából (az alkategóriáival) a megadott időpontra, a generálás szabályai szerint: érvényes, elérhető, az
    // ismétlési szabályokat tartja; a legrégebben szólt harmadból véletlenszerűen. id == 0: nincs választható elem.
    Item pickFrom(int categoryId, const QDateTime &at, bool *relaxed = nullptr);

    // Napszakok: 0 éjjel, 1 reggel, 2 napközben, 3 délután, 4 este. A kezdő órák az adatbázis beállításában
    // (daypart_starts, alapból „0,6,10,15,19”).
    static constexpr int kDayparts = 5;
    static QVector<int> daypartStarts(Database *db);
    static int daypartOf(int hour, const QVector<int> &starts);
    static QString daypartName(int part);
    static QString energyName(int energy);             // 0: „nincs megadva”, 1 … 5

    // Két egymást követő szám tempóeltérése százalékban (a fél- és dupla tempó egyezik); −1, ha valamelyik ismeretlen.
    static int tempoJumpPct(double fromBpm, double toBpm);
    static FlowStats flowStats(const QVector<Entry> &entries, int bpmPct, int keyRule, int vocalMax = 0, int genreMax = 0);
    // A műfaj összehasonlításhoz: kisbetűs, egyszerűsített szöveg; üres = nincs megadva (nem számít a szabályba).
    static QStringList genreKeys(const Item &it) { return genres::keys(it.genre); }

    static int keyOf(const QDateTime &t) { return eter::keyOf(t); }

private:
    // Zárolt sorok az újragenerált órában: a régi időpontjuk közelébe kerülnek vissza, és annyi új zene marad ki, amennyi a hosszuk.
    struct Held { int entry = 0; qint64 atMs = 0; int cluster = 0; };
    void noteLocks(const QVector<int> &keys, int fromKey);
    void settleLocks(int key);
    QHash<int, QVector<Held>> held_;           // óra → a zárolt sorai (a törlés előtt)

    Database *db_;
    class ExternalPlaylists *ext_ = nullptr;
    QSet<int> unavailable_;
};
