// Egy cart-szám több változata: melyik szóljon.
//
// Számonként kapcsolható be (cart_rotation tábla); nélküle minden sor a saját elemét játssza, mint eddig. A rotáló sor
// (playlist_entries.rot = 1) addig csak a várható változatot mutatja, amíg be nem töltődik egy lejátszóba: akkor dől el, az
// akkor érvényes dátum, napszak és meglévő fájl szerint (rot = 2), és az állapot egyet lép. A várható sorrend ugyanabból az
// állapotból, ugyanazzal a szabállyal számolódik előre, ezért megegyezik azzal, ami szólni fog, ha közben semmi nem változik.
#pragma once
#include "db/Database.h"

#include <QHash>
#include <QSet>
#include <QVector>

namespace cartrot {

enum Mode { Off, Order, Random, Weighted };
enum Fallback { Skip, OtherCart, LastValid };

struct Settings {
    Mode mode = Off;
    bool noRepeat = false;                 // véletlen és súlyozott: ugyanaz ne kétszer egymás után, ha van más
    Fallback fallback = Skip;
    int other = 0;                         // OtherCart: ennek a számnak a változata szól helyette
    bool on() const { return mode != Off; }
};
struct State {
    int last = -1;                         // a legutóbb választott változat
    quint32 seed = 0, count = 0;           // véletlen: a számláló szerinti húzás előre is ugyanaz
    QHash<int, int> credit;                // súlyozott: változatonként a felgyűlt jogosultság
    QString toJson() const;
    static State fromJson(const QString &json);
};
struct Cart {
    int no = 0;
    Settings set;
    State state;
    QVector<Item> versions;                // sorrendben
};

// Minden rotáló szám, egy művelet idejére beolvasva.
class Rotations {
public:
    Rotations() = default;
    explicit Rotations(Database *db, const QSet<int> &missing = {});
    bool isEmpty() const { return carts_.isEmpty(); }
    const Cart *cartOf(const Item &it) const { return it.cartNo > 0 ? cart(it.cartNo) : nullptr; }
    const Cart *cart(int no) const { const auto i = carts_.constFind(no); return i == carts_.cend() ? nullptr : &*i; }
    // A választás a megadott időpontra; lépteti a (helyi) állapotot. Item(): egyik sem szólhat, és nincs tartalék.
    Item next(int cartNo, const QDateTime &at, bool *fallback = nullptr);
    Item peek(int cartNo, const QDateTime &at) const;     // a következő változat léptetés és tartalék nélkül
    // Előre tervezéshez: a már várakozó rotáló sorok a sorrendjükben elviszik a maguk változatát.
    void setWaiting(const QVector<Entry> &pending);
    void advanceTo(int playlistKey);                      // az addig az óráig (azt is beleértve) várakozó sorok után áll
    bool usable(const Item &it, const QDateTime &at) const;
    bool anyUsable(int cartNo, const QDateTime &at, bool ignoreMissing = false) const;
    static Rotations trial(Database *db, int cartNo, const Settings &s, const QVector<Item> &versions, const QSet<int> &missing);   // mentetlen beállítással
    void commit(Database *db, int cartNo) const;           // a helyi állapot az adatbázisba

private:
    Item pick(Cart &c, const QDateTime &at) const;
    QHash<int, Cart> carts_;
    QSet<int> missing_;
    QVector<int> dayparts_;
    QVector<QPair<int, int>> waiting_;                     // (óra, szám), sorrendben
};

Settings settings(Database *db, int cartNo);
void save(Database *db, int cartNo, const Settings &s);
bool any(Database *db);                                     // van-e egyáltalán rotáló szám (gyors)
void moved(Database *db, const QHash<int, int> &numbers);   // átszámozás után: régi szám → új szám
QString modeName(Mode m);
}
