// Cart- és változatszámok: a szám alakja, a tartományok, a szabad szám keresése és a foglaltság.
//
// A szám az elemé (items.cart_no, items.version). Hogy egy pár csak egyszer fordulhasson elő, azt a cart_numbers tábla
// kulcsa őrzi: minden kiosztott számnak ott is van sora, így két gép egyszerre sem adhatja ki ugyanazt. A törölt elem száma
// ott marad (item_id NULL), és egy ideig nem adható ki; a kézzel lefoglalt számnak ott a jegyzete.
// A beállítás (alak, tartományok, szabályok) az állomás adatbázisában, a settings tábla „numbering” kulcsában van.
#pragma once
#include <QString>
#include <QStringList>
#include <QVector>
#include <functional>

class Database;
struct Item;

namespace cartno {

constexpr int kMaxNumber = 9999999, kMaxVersion = 999;

struct Range {
    QString name;
    int from = 0, to = 0;
    QStringList kinds;              // típusok (music, ad …)
    QVector<int> categories;        // vagy egyes kategóriák: ezek erősebbek a típusnál
    bool automatic = false;         // az új elem magától kap számot
    bool blocked = false;           // nem adható ki
    int size() const { return to - from + 1; }
    bool has(int no) const { return no >= from && no <= to; }
};
struct Config {
    int digits = 0, versionDigits = 0;   // ennyi jegyre, vezető nullákkal; 0: nullák nélkül
    bool holdDeleted = true;
    int holdDays = 90;
    bool warnOutside = true;             // tartományon kívüli kézi számnál rákérdez
    QVector<Range> ranges;
    QString toJson() const;
    static Config fromJson(const QString &json);
    const Range *rangeOf(int no) const;                           // a számot tartalmazó tartomány (a tiltott elöl)
    const Range *rangeFor(const QString &kind, int category) const;
};
Config config(Database *db);
void setConfig(Database *db, const Config &c);
void applyFormat(const Config &c);                                // az Item::number() alakja

QString format(int no, int version);
QString listed(const Item &it);                                   // a cím a playlistekben: számmal, ha ez a gép úgy kéri
bool parse(const QString &text, int *no, int *version);           // „1204”, „1204-2”, „0001204-002”; version −1: nincs megadva
bool matches(int no, int version, const QString &word);           // a kereső szava ráillik-e (előtagként is)

// A következő szabad szám az elem tartományából; 0: a tartomány betelt (vagy nincs automatikus tartománya, ha onlyAutomatic).
int nextFree(Database *db, const QString &kind, int category, bool onlyAutomatic = false);

struct Check {
    enum Level { Fine, Ask, Refuse } level = Fine;                // Ask: rákérdezve adható
    QString text;
};
Check check(Database *db, int no, int version, int itemId);

// A cart_numbers sorai és az elemek összevetése: a hiányzó sorok pótlása, a felszabadultak lezárása. Induláskor, a számok
// ablakának megnyitásakor és külső vagy távoli írás után.
void reconcile(Database *db);

struct Claim { int no = 0, version = 0, itemId = 0; QString title, note, who; qint64 releasedAt = 0; };
QVector<Claim> claims(Database *db, int from, int to);
bool reserve(Database *db, int from, int to, const QString &note, const QString &who, QString *err);
void release(Database *db, int from, int to);                     // foglalás vagy törölt elem számának elengedése

struct Change { int item = 0, no0 = 0, v0 = 0, no1 = 0, v1 = 0; };
struct History { int id = 0; qint64 at = 0; QString who, label; int count = 0; bool undone = false; };
// Több elem számozása egy lépésben; a foglaltakat kihagyja (a visszaadott szám: ennyi változott).
int apply(Database *db, const QVector<Change> &changes, const QString &label, const QString &who);
QVector<History> history(Database *db);
int undo(Database *db, int historyId, int *skipped);              // ami közben mást kapott, azt nem bántja

// Számozási terv: kik mit kapnának.
struct Plan {
    struct Row { int item = 0; QString range; int no = 0, version = 0; enum From { Next, File, Same, Taken, NoRange, Full } from = Next; };
    QVector<Row> rows;
    int given = 0, taken = 0, left = 0;
};
Plan plan(Database *db, const QVector<Item> &items, bool fromFileName, bool sameTitleIsVersion);
}
