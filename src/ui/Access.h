// Belépés és jogok a stúdió gépén.
//
// Alapból ki van kapcsolva, ilyenkor semmit sem korlátoz. Bekapcsolva a kezelőfelület műveleteit szűri: egy esemény-
// szűrő nézi, hogy a kattintott vagy billentyűzött elem melyik területhez tartozik (tag), és van-e hozzá joga a
// bejelentkezettnek. Az automata adás, az időzítések, a MIDI, a keverőpult és a távoli eszközök nem mennek át rajta: az
// adás belépés nélkül is megy, a távoli eszközöknek saját jogaik vannak. A véletlen és a jogosulatlan kezelés ellen véd; aki a gép
// fájljaihoz hozzáfér, az ellen nem.
//
// A beállítás az állomás adatbázisában, a settings tábla „access” kulcsában van. A napló a gépen, egy fájlban.
#pragma once
#include <QDateTime>
#include <QHash>
#include <QObject>
#include <QPointer>
#include <QVector>
#include <functional>

class Database;
class MainWindow;
class QAction;
class QWidget;

class Access : public QObject {
    Q_OBJECT
public:
    enum Perm { Free = -1, Play = 0, Playlist, Unlock, LibEdit, LibDelete, Schedule, Ads, Mode, Emergency, System, PermCount };
    enum Right { No, Ask, Yes };
    struct Role {
        QString id, name, rights;                  // rights: jogonként egy betű (y, a, n)
        Right right(int perm) const;
    };
    struct Account { QString role, pass; };        // pass: a jelszó kivonata
    struct Config {
        bool login = false;
        int idleMin = 30;                          // 0: nem léptet ki
        QVector<Role> roles;
        QHash<QString, Account> accounts;          // a munkaterek felhasználói szerint
        const Role *role(const QString &id) const;
        const Role *roleOf(const QString &uid) const;
        int admins() const;                        // jelszóval rendelkező rendszergazdák
    };
    struct Event { qint64 at = 0; QString who, what; };

    static Access &instance();
    void start(Database *db, MainWindow *main);    // a főablak elkészülte után
    static QString permName(int perm);
    static QString roleName(const Role &r);
    static QVector<Role> builtinRoles();

    Config config() const { return cfg_; }
    bool change(const std::function<void(Config &)> &fn, QString *err);
    void refresh();                                // friss olvasás (másik gép módosítása)
    bool required() const { return on_; }

    QString userId() const { return user_; }
    QString userName() const;                      // üres: senki nincs bejelentkezve
    Right right(int perm) const;
    // Jelszó ellenőrzése; öt hibás próba után fél percig nem fogad el újat.
    bool verify(const QString &uid, const QString &password, QString *err);
    void login(const QString &uid, bool stay);
    void logout(const QString &why);
    bool resume();                                 // „Maradjak bejelentkezve” az előző indulásból

    // Szabad-e: megkérdezi, akitől kell (megerősítés, vagy más jelszava). confirmed: a művelet úgyis kérdez.
    static bool allow(int perm, const QString &what, bool confirmed = false);
    static void run(QAction *a);                   // művelet indítása nem menüből (parancskereső)

    static void tag(QObject *o, int perm);
    static void free(QObject *o) { tag(o, Free); }
    static void tagDouble(QWidget *view, int perm);   // a lista dupla kattintása más jog, mint a területe
    static void tagClick(QWidget *view);              // a lista egyszerű kattintása is módosít

    static void log(const QString &who, const QString &what);
    static QVector<Event> history();               // a legújabb elöl
    static bool passwordOk(const QString &p, QString *err);
    static QString recoveryFile();

signals:
    void changed();                                // belépés, kilépés, beállítás

protected:
    bool eventFilter(QObject *o, QEvent *e) override;

private:
    struct Scope {                                 // amíg él, az engedélyezett művelet a párbeszédablakaival együtt szabad
        explicit Scope(int p);
        ~Scope();
    };
    Access() = default;
    bool ask(int perm, const QString &what, bool confirmed);
    int areaOf(QObject *o, bool *found = nullptr) const;
    bool open(int perm) const;
    bool blocks(QWidget *w, QEvent *e, int *perm) const;
    void guarded(int perm, const QString &what, const std::function<void()> &fn);
    void parse(const QString &json);
    void apply();
    static QString labelOf(QObject *o);

    Database *db_ = nullptr;
    QPointer<MainWindow> main_;
    Config cfg_;
    QString raw_;
    bool on_ = false, installed_ = false, stay_ = false, asking_ = false;
    QString user_;
    qint64 lastInput_ = 0, blockedUntil_ = 0;
    int failures_ = 0;
    QVector<int> scopes_;
    QPointer<QWidget> pressed_;
    friend struct Scope;
};
