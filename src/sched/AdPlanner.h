// Reklám-ütemező: egy órára a kampányok heti rácsa és az óra blokkhelyei szerint összeállítja a reklámblokkokat.
// A playlist generálása (Scheduler) hívja óránként; a blokkok a blokkhely percéhez legközelebbi két elem közé kerülnek,
// csoportként („REKLÁMBLOKK hh:mm”), a blokk-intró és -zárás jingle közé.
#pragma once
#include "core/CartRotation.h"
#include "db/Database.h"

#include <QHash>
#include <QSet>
#include <QVector>

struct AdBlockPlan {
    int minute = 0;                         // a blokkhely az órán belül
    int group = 0;                          // blokkcsoport (AdGroup): csak a saját csoportja kampányai kerülhetnek bele
    struct Spot { int itemId = 0, campaignId = 0; qint64 ms = 0; bool fill = false; };    // fill: töltelék (campaignId = 0)
    QVector<Spot> spots;
    qint64 lengthMs() const { qint64 s = 0; for (const Spot &x : spots) s += x.ms; return s; }
};

// A töltőforrások (AdGroup::fillSources): kategória és az, hogy egy blokkba legfeljebb hány elem kerülhet belőle (0 = nincs határ).
struct AdFill {
    int categoryId = 0, maxPerBlock = 0;
    static QVector<AdFill> parse(const QString &s);
    static QString write(const QVector<AdFill> &l);
};

struct AdSettings {
    int maxBlockS = 180, maxSpots = 6;
    int introItem = 0, outroItem = 0;
    bool onePerClient = true, onePerSector = true, carry = true, hardFixed = false;
    int maxDelayMin = 0;   // késve induló reklám: ennyi perc után kimarad (csak abban az időpontban); 0 = nincs határ
    static AdSettings load(Database *db);
    void save(Database *db) const;
};

class AdPlanner {
public:
    explicit AdPlanner(Database *db);
    // Az óra blokkjai (üres: nincs reklám). unavailable: ezek a spotok nem kerülnek be (például hiányzó fájl).
    // A kampányok minimális távolsága óráról órára öröklődik (egy generálás alatt).
    // keepEmpty: az üres blokkhelyek is szerepelnek (a sorrendjük a blokkhelyek sorrendje: ezekre hivatkoznak az
    // órasémák reklámblokk elemei).
    QVector<AdBlockPlan> planHour(const QDateTime &hour, const QSet<int> &unavailable, bool keepEmpty = false, bool withSpots = true);
    int unplaced() const { return unplaced_; }   // ennyi kért adás nem fért el (nincs blokkhely, távolság, hossz)
    void commitRotation();                       // a spotok forgatásának állása az adatbázisba
    const AdSettings &settings() const { return set_; }
    const AdGroup &group(int id) const;          // a csoport beállításai (ismeretlen: az alapcsoporté)
    static int nthOf(const QVector<AdBlockPlan> &blocks, int group, int n);      // a csoport n. (1…) blokkjának indexe; −1: nincs

private:
    Database *db_;
    AdSettings set_;
    QVector<AdGroup> groups_;
    QVector<AdCampaign> camps_;
    QHash<int, int> rot_;
    QHash<int, Item> items_;
    cartrot::Rotations rotations_;
    // Kategóriából válogató kampányok: a kategória elemei, és hogy mikor szóltak, illetve mikorra vannak már betervezve.
    QHash<int, QVector<int>> pools_;     // kategória → elemek
    QHash<int, QVector<qint64>> uses_;   // elem → időpontok (unix mp)
    QVector<int> dayparts_;
    QVector<int> poolOrder(const AdCampaign &c, const QDateTime &at) const;      // előbb a véletlenül választott, utána a tartalékok
    void addFill(QVector<AdBlockPlan> &blocks, const QDateTime &hour, const QSet<int> &unavailable);
    QHash<int, int> slotUse_;            // blokkhely (perc) → eddig kapott adások (a helyek váltakozó használatához)
    int unplaced_ = 0;
};
