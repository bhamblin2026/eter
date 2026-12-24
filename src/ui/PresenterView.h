// Műsorvezetői nézet (Ablakok → Műsorvezetői nézet, F11): a főablak helyett egyetlen, nagy betűs képernyő annak, aki
// csak műsort vezet: mi szól és mennyi van hátra, mi jön (indítógombbal), a következő fix pont, a mikrofon, a jegyzetek
// és néhány gyorsgomb a cartwallból. A lejátszás logikája ugyanaz marad (a háttérben a teljes főablak fut), a nézetben
// semmit nem lehet szerkeszteni vagy beállítani. Zárolt módban a teljes nézetbe csak PIN-kóddal lehet visszaváltani.
// A beállítások gépenként tárolódnak (presenter/…).
#pragma once
#include <QDateTime>
#include <QVector>
#include <QWidget>

class Database;
class MainWindow;
class QLabel;
class QPushButton;
class QGridLayout;

// A nézet adatai: a főablak állítja össze (MainWindow::presenterState), a nézet 100 ms-onként kéri le.
struct PresenterState {
    int modeKind = 2;                 // 0 Manuális, 1 Live Assist, 2 Automata
    int modeArmed = -1;               // rákérdezés alatt álló mód (−1: nincs)
    QString nextFixedTitle;         // üres: nincs fix pont a playlistben
    QDateTime nextFixedAt;
    struct Now {
        bool valid = false;
        int player = 0;
        QString artist, title;
        qint64 posMs = 0, durMs = 0;
        qint64 introLeftMs = -1;    // az intróból hátralévő idő (-1: nincs intró, vagy vége)
        qint64 endLeftMs = -1;      // a végéig (automata módban a következő indulásáig): a vége-figyelmeztetéshez
        qint64 mixLeftMs = -1;      // a következő elem indulásáig (-1: nincs)
        int nextPlayer = -1;
    } now;
    struct Next {
        bool valid = false;
        int player = 0;
        QString artist, title;
        qint64 durMs = 0, introMs = 0;   // introMs: az intró hossza a kezdőponttól
    } next;
    struct Upcoming {
        QString time, title, length;
        bool note = false;
    };
    QVector<Upcoming> upcoming;
    bool micOn = false;
    qint64 micOnMs = 0;
    double duckDb = 0;
};

class PresenterView : public QWidget {
    Q_OBJECT
public:
    PresenterView(MainWindow *main, Database *db, QWidget *parent = nullptr);
    void reloadSettings();          // a Beállítások → Műsorvezetői nézet változott
    void refresh();
    static bool locked();           // zárolt mód (PIN-kód a teljes nézethez)
    static bool checkPin(const QString &pin);
    static void setPin(const QString &pin);
    static bool hasPin();

signals:
    void leaveRequested();          // „Teljes nézet” (zárolt módban a főablak kéri a PIN-t)

private:
    void buildCarts();
    MainWindow *main_;
    Database *db_;
    QLabel *clock_, *fixedCaption_, *fixed_;
    QWidget *mode_ = nullptr;                      // Manuális / Live Assist / Automata (mint a főablakban)
    class QToolButton *modeBtns_[3] = {};                // modeKind szerint
    QWidget *nowCard_, *nextCard_, *upcomingCard_, *notesCard_, *cartsCard_;
    QLabel *nowBadge_, *nowArtist_, *nowTitle_, *nowLeft_, *nowInfo_, *nowChip_, *duckChip_;
    class PresenterBar *bar_;
    QLabel *nextBadge_, *nextTitle_, *nextInfo_;
    QPushButton *startNext_, *mic_, *leave_;
    QVector<QLabel *> upRows_;
    QLabel *notes_;
    QGridLayout *cartGrid_;
    QVector<QPushButton *> cartButtons_;
    QVector<int> cartSlots_;
    int cartWall_ = 0;
    double scale_ = 1.0;
    qint64 notesAt_ = 0;
};
