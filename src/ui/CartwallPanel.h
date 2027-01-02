// Cartwall: színes gombfalak azonnal indítható hangokkal. Az Adás oldalon a playlist helyén nyílik meg.
#pragma once
#include "audio/Engine.h"
#include "db/Database.h"

#include <QFrame>
#include <QPointer>
#include <QVector>

class QDialog;
class QGridLayout;
class QHBoxLayout;
class QLabel;
class QPushButton;
class QToolButton;

// Egy cart gombja.
class CartButton : public QWidget {
    Q_OBJECT
public:
    explicit CartButton(int slot, QWidget *parent = nullptr);
    void setCart(const Cart &cart, const QColor &wallColor);   // cart.slot < 0: üres
    void setPlaying(bool playing, qint64 posMs);
    bool playing() const { return playing_; }
    int slot() const { return slot_; }
    void setMissing(bool on);                  // a hangfájl nem érhető el
    bool missing() const { return missing_; }

signals:
    void triggered(int slot);
    void menuRequested(int slot, const QPoint &globalPos);
    void itemsDropped(int slot, const QVector<int> &itemIds);
    void pathsDropped(int slot, const QStringList &paths);

protected:
    void paintEvent(QPaintEvent *) override;
    void mousePressEvent(QMouseEvent *) override;
    void mouseReleaseEvent(QMouseEvent *) override;
    void enterEvent(QEnterEvent *) override;
    void leaveEvent(QEvent *) override;
    void dragEnterEvent(QDragEnterEvent *) override;
    void dragLeaveEvent(QDragLeaveEvent *) override;
    void dropEvent(QDropEvent *) override;

private:
    int slot_;
    Cart cart_;
    QColor color_;
    bool missing_ = false;
    bool playing_ = false, hover_ = false, pressed_ = false, dropping_ = false;
    qint64 posMs_ = 0;
};

class CartwallPanel : public QFrame {
    Q_OBJECT
public:
    // A rács falanként állítható (legfeljebb 8 × 8); a gombok olvasási sorrendben töltik ki a helyeket, a nagyobb
    // (2 × 1, 1 × 2, 2 × 2) gomb több helyet foglal, és a következőket tovább tolja. Ami nem fér el, rejtve marad.
    static constexpr int kMaxColumns = 8, kMaxRows = 8, kSlots = kMaxColumns * kMaxRows;
    struct Place {
        bool placed = false;
        int row = 0, col = 0, w = 1, h = 1;
    };
    // A gombok helye egy fal rácsában (cartsBySlot: helyenként egy gomb, slot < 0 az üres); a többi nézet is ezt
    // használja (például a műsorvezetői nézet gyorsgombjai), hogy a rácsból kilógó gomb ott se jelenjen meg.
    static QVector<Place> placement(const QVector<Cart> &cartsBySlot, int cols, int rows);

    CartwallPanel(Database *db, eter::Engine *engine, QWidget *parent = nullptr);
    void setHeaderWidget(QWidget *w);          // a Playlist / Cartwall váltó helye
    void tick(float *peakL, float *peakR);     // a főablak 30 ms-os időzítője hívja
    void stopAll(int fadeMs = 150);
    bool anyPlaying() const;

    // A főablaknak és fejlesztői ellenőrzéshez
    int currentWall() const { return wallId_; }
    bool hasCart(int slot) const { return slot >= 0 && slot < kSlots && carts_[slot].slot >= 0; }   // a gomb nem üres
    void selectWall(int wallId);
    int addWall(const QString &name, const QString &color, const QString &owner = {});
    void copyWall(int fromId, int toId);                   // rács és gombok
    void setWallOwner(int wallId, const QString &owner);   // üres: közös
    // Felhasználónkénti falak: a közös falakat mindenki látja, a sajátot csak a gazdája.
    static QString currentUser();                          // üres: nincs felhasználó (vagy ki vannak kapcsolva)
    static QVector<Cartwall> visibleWalls(Database *db);   // elöl a közösek, utánuk a sajátok
    void setWallColor(int wallId, const QString &color);
    void setWallGrid(int wallId, int cols, int rows);
    void setCartColor(int slot, const QString &color);     // üres: a fal színe
    void setCartSpan(int slot, int w, int h);
    void setCartLoop(int slot, bool on);
    void assignItems(int slot, const QVector<int> &itemIds);
    void assignPaths(int slot, const QStringList &paths);
    void trigger(int slot);
    struct Sounding { int wall, slot; qint64 leftMs; bool loop = false; };
    QVector<Sounding> sounding() const;        // ami most szól (minden falon), a hátralévő idővel
    // Feltöltés kategóriából. order: "title", "artist", "new" (a legújabb elöl); follow: a fal követi a kategóriát.
    void fillFromCategory(int wallId, int categoryId, const QString &order, bool follow);
    void sortWall(int wallId, bool byCategory);
    void checkFiles();                         // a gombok hangfájljainak megléte, háttérszálon
    void reloadFiles() { reloadCarts(); }      // mappaváltás után a gombok útvonalai újra
    // Lejátszási mód falanként: Mix (több cart szólhat egyszerre) vagy Exkluzív (az új leállítja a fal szólóját).
    bool exclusive(int wallId) const;
    void setExclusive(int wallId, bool on);
    QString debugState() const;

signals:
    void message(const QString &text);
    void started(int slot, const QString &label);          // egy gomb elindult (webhook)
    void wallsChanged();                                   // más falak látszanak (felhasználóváltás, új, törölt)

private:
    struct Voice { int wallId = -1; int slot = -1; qint64 inMs = 0; };

    void reloadWalls();
    void userChanged();
    static bool isAdmin();
    static QString userLabel(const QString &uid);
    QString currentKey() const;                // a kiválasztott fal beállításkulcsa (felhasználónként)
    QString shownFor_;                         // melyik felhasználónak épült fel a fülsor
    void reloadCarts();
    void layoutGrid();
    void gridDialog(int wallId);
    void assign(int slot, const QVector<Cart> &carts);
    void cartMenu(int slot, const QPoint &globalPos);
    void wallMenu(int wallId, const QPoint &globalPos);
    void fillDialog(int wallId);
    void refillFollowing();                    // a kategóriát követő falak frissítése (a hangtár változott)
    bool fillWall(int wallId, int categoryId, const QString &order);
    QString fillSetting(int wallId) const { return QStringLiteral("cartwall_fill_%1").arg(wallId); }
    int checkGeneration_ = 0;
    bool filling_ = false;
    void pickFromLibrary(int slot);
    void browse(int slot);
    void renameWall(int wallId);
    void newWall();
    int voiceOf(int wallId, int slot) const;
    eter::Source &source(int voice) { return engine_->source(static_cast<eter::Engine::Channel>(eter::Engine::Cart1 + voice)); }

    Database *db_;
    eter::Engine *engine_;
    QHBoxLayout *header_, *tabs_;
    QVector<CartButton *> buttons_;
    QGridLayout *grid_ = nullptr;
    QVector<bool> placed_;                     // a gomb elfér-e a rácsban (látszik)
    int cols_ = 4, rows_ = 4;
    QVector<QToolButton *> wallButtons_;
    QVector<Cartwall> walls_;
    QVector<Cart> carts_;                      // kSlots elem; slot < 0: üres
    QLabel *info_;
    QPushButton *stop_;
    QToolButton *modeMix_ = nullptr, *modeEx_ = nullptr;
    int wallId_ = 0;
    Voice voices_[eter::Engine::kCartVoices];
    QPointer<QDialog> dialog_;
};
