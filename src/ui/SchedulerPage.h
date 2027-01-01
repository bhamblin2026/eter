// Ütemező munkaterület: heti rács, órasémák szerkesztése, szabályok, generálás.
#pragma once
#include "sched/Scheduler.h"

#include <QDialog>
#include <QPointer>
#include <QWidget>
#include <functional>

class QCheckBox;
class QComboBox;
class QLabel;
class QLineEdit;
class QPushButton;
class QSpinBox;
class QTableWidget;
class QTimeEdit;
class QTableView;
class LibraryModel;

// Az óraséma egy sorának kiírt alakja (a stúdió táblázata és a böngészős Ütemezés oldal ugyanezt mutatja).
struct SlotText { QString timing, kind, source, estimate, trans, start; };

class SchedulerPage : public QWidget {
    Q_OBJECT
public:
    SchedulerPage(Database *db, Scheduler *scheduler, QWidget *parent = nullptr);
    void generateNow();             // mostantól a beállított óraszámra (újra) generál
    void generateDialog();          // a „Playlistek generálása” gomb: melyik napok, melyik órák
    QString generateInfo() const;   // a legutóbbi generálás összegzése (fejlesztéshez)
    void refreshAll() { avgReady_ = false; reloadGrid(); reloadClocks(); }   // kívülről változott adatok után
    void reloadRules();             // a szabályok ablakának minden értéke (a beállításokat máshol írták át)
    // Távoli szerkesztő: a generálás a playouton fut. Üres hours: mostantól a beállított óraszámra. Hamis: nem sikerült (már jelezte).
    using Generator = std::function<bool(const QVector<QDateTime> &hours, bool replace, GenerateResult *result, FlowStats *flow)>;
    void setGenerator(Generator g) { generator_ = std::move(g); }
    void rowRenumbered(const QString &table, int before, int now);
    QVector<SlotText> slotTexts(const QVector<ClockSlot> &list, qint64 *totalMs);
    void externalChange();          // a rácsot vagy egy sémát kívülről (böngészőből) módosították: a kijelölés megmarad
    QString generateForWeb(const QVector<QDateTime> &hours, bool replace);   // a megadott órák; az összegzés szövegét adja
    void refreshFixSettings();      // a fix pontok igazításának beállításai kívülről változtak

signals:
    void generated(const GenerateResult &result);
    void message(const QString &text);
    void fixAutoFollowChanged();              // „az üzemmódot követi” át lett állítva
    void fixAutoToggled(bool on);             // a fix pontok automatikus igazításának főkapcsolója

protected:
    bool eventFilter(QObject *o, QEvent *e) override;

private:
    QWidget *buildGridPanel();
    QWidget *buildClockPanel();
    void reloadGrid();
    void reloadGridList();
    Generator generator_;
    void reportGenerated(const GenerateResult &r, int firstKey, const FlowStats *flow = nullptr);                // a heti rácsok listája (előbeállítások)
    void editPeriods();                   // időszakok: mikor melyik rács érvényes
    int editGrid_ = 1;                    // a szerkesztett heti rács
    class QComboBox *gridSel_ = nullptr;
    QLabel *gridState_ = nullptr;
    QPushButton *gridActive_ = nullptr, *gridDelete_ = nullptr;
    void fillAssignMenu(class QMenu *menu);
    void reloadClocks(int selectId = 0);
    void reloadSlots(int selectSlotId = 0);
    void showSlot();
    void applySlot();
    void assignSelection(int clockId);
    int currentClockId() const;
    int currentSlotRow() const;
    QVector<int> selectedSlotRows() const;    // a kijelölt sorok, növekvő sorrendben
    void copySlots();
    void pasteSlots();                        // a kijelölt sorok után (másik órasémába is)
    void duplicateSlots();
    void deleteSlots();
    void insertSlots(const QVector<ClockSlot> &list, int at);
    void slotMenu(const QPoint &globalPos);
    static QVector<ClockSlot> slotClip_;      // a másolt sorok
    void pickItem();
    void moveSlot(int delta);
    void moveSlotsTo(QVector<int> rows, int to);
    void moveSlotTo(int from, int to);     // húzással: a sor a „to” helyre kerül (a többi előtt)

    Database *db_;
    Scheduler *scheduler_;
    QTableWidget *grid_;
    QPushButton *assign_;
    QLabel *genInfo_;

    QComboBox *clock_;
    QLineEdit *clockName_;
    QComboBox *clockColor_;
    QTableWidget *slotTable_;
    QLabel *total_;
    QLabel *overflow_ = nullptr;          // figyelmeztetés: a darabszámos elemek nem férnek a fix pontok közé
    class QPushButton *overflowFix_ = nullptr;
    QVector<int> overflowSlots_;          // ezek a sorok csordulnak túl
    class QCheckBox *slotUpToFit_ = nullptr;
    class QComboBox *slotDrop_ = nullptr;         // kihagyható-e a fix pontokhoz igazításkor
    class QLabel *slotDropLabel_ = nullptr;
    class QCheckBox *slotOwnOnly_ = nullptr;      // csak a kategória saját elemei (az alkategóriák nélkül)
    QPushButton *slotWeights_ = nullptr, *injectBtn_ = nullptr;   // arányok a nyíláson; beszórás az órasémán
    void editWeights();
    void editInjects();
    void fixOverflow();
    QVector<ClockSlot> slots_;
    QHash<int, int> categoryCount_;                // ugyanígy: bekapcsolt elemek száma (−azonosító: a saját elemeié)
    QHash<int, qint64> categoryAvgMs_;             // mint az ütemező készlete: kategória az egész ágával; −azonosító: csak a saját elemei
    bool avgReady_ = false;
    qint64 slotAvgMs(const ClockSlot &s) const;    // a sor egy elemének becsült hossza

    QWidget *slotForm_;
    QComboBox *slotType_, *slotCategory_;
    QLabel *slotCategoryLabel_, *slotItemLabel_, *slotCountLabel_;
    QPushButton *slotPick_;
    QSpinBox *slotCount_;
    QComboBox *slotEnergyMin_, *slotEnergyMax_;
    QLabel *slotEnergyLabel_, *slotEnergyDash_;
    QCheckBox *slotFixed_;
    QTimeEdit *slotTime_;
    QComboBox *slotFixMode_;
    QComboBox *slotSoftWin_ = nullptr;   // SOFT szlotnál: később (perc, vagy az általános)
    QComboBox *slotSoftEarly_ = nullptr; // SOFT szlotnál: korábban (perc, bármennyivel, vagy az általános)   // SOFT szlotnál a saját ablak (± perc), vagy az általános
    QLabel *slotHint_;
    QLabel *slotAdLabel_ = nullptr;                 // „Reklámblokk” elem: a blokkhely sorszáma és a visszaidőzítés
    QSpinBox *slotAdBlock_ = nullptr;
    QComboBox *slotAdGroup_ = nullptr;               // melyik blokkcsoport helye (csak ha van több csoport)
    QCheckBox *slotBack_ = nullptr;
    class QLineEdit *slotNote_ = nullptr;           // „Jegyzet”: a felirat
    // „Hook-ajánló”: számok, a részlet hossza, csak a megjelöltek; nyitó jingle, effekt, záró jingle (elem vagy kategória).
    QWidget *slotHookBox_ = nullptr;
    QSpinBox *slotHookCount_ = nullptr, *slotHookLen_ = nullptr;
    QCheckBox *slotHookMarked_ = nullptr;
    QComboBox *slotHookPick_ = nullptr;
    QSpinBox *slotHookWindow_ = nullptr, *slotHookSkip_ = nullptr;
    QWidget *slotHookWindowBox_ = nullptr;
    QCheckBox *slotHookUnique_ = nullptr;
    class QDoubleSpinBox *slotHookFade_ = nullptr;      // a hookok kiúszása (minden hook-ajánlóra: settings hook_fade_ms)
    QComboBox *slotHookSrc_[3] = {};
    void pickHookItem(int which);
    QComboBox *slotSweeper_ = nullptr;              // sweeper az ide vezető átmenetre
    class QDoubleSpinBox *slotSweeperDuck_ = nullptr;
    QLabel *slotSweeperLabel_ = nullptr, *slotSweeperDuckLabel_ = nullptr;
    // Az elem átmenete (belépés, kilépés): lásd ClockTrans.
    QWidget *slotTransBox_ = nullptr;
    class QButtonGroup *slotTransIn_ = nullptr, *slotTransOut_ = nullptr;
    QComboBox *slotTransAlign_ = nullptr;
    class QDoubleSpinBox *slotTransDuck_ = nullptr;
    QLabel *slotTransAlignLabel_ = nullptr, *slotTransDuckLabel_ = nullptr, *slotTransHint_ = nullptr;
    bool loading_ = false;

    QSpinBox *artistGap_, *titleGap_, *ahead_;
    std::function<void()> refreshStretch_, refreshGen_;
    QComboBox *policy_, *fixAdjust_, *fixCategory_;
    void reloadFixCategories();
    void reloadClockFill();               // a kijelölt séma saját „Kitöltés ebből” beállítása
    QComboBox *clockFill_ = nullptr;
    QCheckBox *autoGen_;
    QPointer<QDialog> picker_;
};

// Egy elem kiválasztása a hangtárból (órasémába tett konkrét elemhez).
class ItemPickerDialog : public QDialog {
    Q_OBJECT
public:
    // rememberKey: ezen a beállításon jegyzi meg a legutóbb választott kategóriát (üres: nem jegyzi meg)
    ItemPickerDialog(Database *db, QWidget *parent, const QString &rememberKey = {});
signals:
    void picked(int itemId);
private:
    LibraryModel *model_;
    QTableView *view_;
};
