// A felület testreszabása: a főablak bármely megjelölt eleme (panelcím, gomb, fül, állapotsor-rész) elrejthető, a gombok
// ikonja, felirata és megjelenése (ikon és felirat / csak ikon / csak felirat) cserélhető. A beállítások profilokban
// vannak: „Teljes” (minden látszik), „Egyszerű” (csak a műsorvezetéshez kellő elemek) és tetszőleges sajátok.
//
// Az elemeket a létrehozó kód jelöli meg (uic::tag), a kezelő az első megjelenéskor (Polish esemény) veszi fel őket, így
// a később létrejövő elemek (például egy újabb lejátszó) is a profil szerint jelennek meg. A rejtést egy eseményszűrő
// tartja érvényben: ha a program maga megjelenítené az elemet, a profil szerint rejtve marad, és amikor a profil újra
// megjeleníti, a program akkori szándéka (látható vagy rejtett) áll vissza.
#pragma once

#include <QHash>
#include <QIcon>
#include <QObject>
#include <QPointer>
#include <QSet>
#include <QStringList>
#include <QVariantMap>
#include <QVector>

class QWidget;
class QPainter;

namespace uic {

enum Flag {
    SimpleHidden = 1,   // az „Egyszerű” profilban gyárilag rejtve
    Textual = 2,        // a felirata állandó: átírható, és lehet „csak ikon” / „csak felirat”
    IconOnly = 4,       // mindig csak ikon (a playlist eszközsora): az ikon cserélhető, a gyári visszaállítható
};

// Megjelölés (a csoport és a felirat a testreszabó listájához; ugyanaz a kulcs több elemen is lehet, például minden
// lejátszó CUE gombján).
void tag(QWidget *w, const char *key, const QString &label, const QString &group, int flags = 0);

// Csoportnevek (a lista ebben a sorrendben).
QString groupHeader();
QString groupDockTitles();
QString groupPlayer();
QString groupControl();
QString groupPlaylist();
QString groupLibrary();
QString groupStatus();

// Beépített ikonok (rajzolva, a téma színével).
QStringList builtinIcons();
QString builtinIconName(const QString &id);   // a választóban mutatott név
QIcon builtinIcon(const QString &id, const QColor &color = QColor());

struct Entry {
    QString key, label, group;
    int flags = 0;
    bool button = false;    // QAbstractButton (ikon cserélhető)
};

class Manager : public QObject {
    Q_OBJECT
public:
    static Manager &instance();
    void install(QWidget *mainWindow);
    void reload();                                // a beállítások kívülről változtak (munkatér betöltése)

    // A felvett elemek a lista sorrendjében (csoportonként).
    QVector<Entry> entries() const;

    // Profilok: azonosító (full, simple, u1, u2…) és név.
    QStringList profiles() const;
    QString profileName(const QString &id) const;
    QString current() const { return current_; }
    void setCurrent(const QString &id);
    QString createProfile(const QString &name, const QString &copyFrom);
    void renameProfile(const QString &id, const QString &name);
    void deleteProfile(const QString &id);
    void resetProfile(const QString &id);         // gyári állapot (Teljes: minden látszik; Egyszerű: alapértelmezés)
    void cycleProfile();

    bool isHidden(const QString &key) const;
    void setHidden(const QString &key, bool hidden);
    QString icon(const QString &key) const;       // "" (eredeti), "none", "builtin:<id>", "file:<útvonal>"
    void setIcon(const QString &key, const QString &spec);
    int style(const QString &key) const;          // 0: ikon és felirat, 1: csak ikon, 2: csak felirat
    void setStyle(const QString &key, int style);
    QString text(const QString &key) const;       // "" = az eredeti
    void setText(const QString &key, const QString &text);
    QString defaultText(const QString &key) const;
    QIcon defaultIcon(const QString &key) const;
    QString storeIconFile(const QString &path);   // a saját kép a profilok mappájába másolva

    bool exportProfile(const QString &id, const QString &path, QString *err) const;
    QString importProfile(const QString &path, QString *err);   // az új profil azonosítója

    bool editMode() const { return edit_; }
    void setEditMode(bool on);
    // A szerkesztő mód kattintásai: ezen a panelen nem (ott a lista van).
    void setEditorPanel(QWidget *w) { editorPanel_ = w; }
    QList<QWidget *> widgetsOf(const QString &key) const;
    void adopt(QWidget *w);                       // már kifényesített, utólag megjelölt elem
    void reapply(QWidget *w) { applyWidget(w); }  // a program újraállította az ikonját (például állapotváltáskor)
    QString keyOf(QWidget *w) const;              // a megjelölt őse is

signals:
    void changed();
    void profileChanged();
    void editModeChanged(bool on);
    void itemClicked(const QString &key, bool rightButton);

protected:
    bool eventFilter(QObject *o, QEvent *e) override;

private:
    Manager();
    struct WState {
        bool appVisible = true;   // a program szándéka
        bool forced = false;      // a profil miatt rejtve
        bool seen = false;
    };
    struct Prof {
        QString name;
        QSet<QString> hidden, shown;   // kifejezetten rejtett / megjelenített (a többi a profil gyári állapota szerint)
        QVariantMap icons, styles, texts;
    };
    void registerWidget(QWidget *w);
    void applyKey(const QString &key);
    void applyWidget(QWidget *w);
    void applyAll();
    void load();
    void save(const QString &id) const;
    Prof &prof(const QString &id);
    const Prof *profC(const QString &id) const;
    QSet<QString> hiddenOf(const QString &id) const;

    QPointer<QWidget> main_;
    QPointer<QWidget> editorPanel_;
    QHash<QString, QList<QPointer<QWidget>>> widgets_;
    QVector<Entry> entries_;
    QHash<QString, int> entryIndex_;
    QHash<QWidget *, WState> state_;
    QHash<QString, QString> defText_;
    QHash<QString, QIcon> defIcon_;
    QHash<QWidget *, QString> defTip_;
    QHash<QString, Prof> profiles_;
    QStringList order_;
    QString current_ = QStringLiteral("full");
    bool edit_ = false;
    int forcing_ = 0;
};

} // namespace uic
