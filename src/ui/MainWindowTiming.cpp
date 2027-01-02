// A főablak: pontos időre igazítás. A fix idejű elemek (például az óra eleji hírek) előtt kiszámolja, mennyit késik
// vagy siet hozzájuk a playlist, és kitöltést vagy rövidítést javasol, beállítástól függően végre is hajtja.
#include "core/StationTime.h"
#include "MainWindow.h"
#include "PlaylistEditorPage.h"
#include "net/Webhooks.h"
#include "stream/StreamManager.h"
#include "ui/StreamPage.h"
#include "PlayerWidget.h"
#include "core/ArtistSplit.h"
#include "core/MusicKey.h"
#include "sched/Scheduler.h"
#include "Widgets.h"
#include "i18n.h"
#include "Theme.h"

#include <QSettings>
#include <QCheckBox>
#include "SchedulerPage.h"
#include "TimedEventsPage.h"
#include "core/ErrorLog.h"
#include <QComboBox>
#include <QDialog>
#include <QElapsedTimer>
#include <QSqlQuery>
#include <QFrame>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QPushButton>
#include <QFile>
#include <QEventLoop>
#include <QKeySequence>
#include <QTimer>
#include <QLocale>
#include <QJsonObject>
#include <QJsonDocument>
#include <QJsonArray>
#include <QTimeEdit>
#include <random>
#include <QRandomGenerator>
#include <QStatusBar>
#include <QTableWidget>
#include <QVBoxLayout>
#include <algorithm>
#include <limits>

namespace {
QString mmssText(qint64 ms)
{
    ms = std::llabs(ms);
    const qint64 s = (ms + 500) / 1000;
    return QStringLiteral("%1:%2").arg(s / 60).arg(s % 60, 2, 10, QLatin1Char('0'));
}
}

static QString diffText(qint64 d)
{
    if (std::llabs(d) < 1500) return TR("pontosan érkezik");
    return d > 0 ? TR("%1 hiányzik").arg(mmssText(d)) : TR("%1-vel túllóg").arg(mmssText(d));
}

qint64 MainWindow::rowAirMs(const Row &r)
{
    // Ugyanígy számol a kezdési idők becslése is: a mix pontig, ennek híján a teljes hossz.
    // A kezdőponttól: a jelölőpontok a fájl elejétől mért helyek.
    const qint64 fileMs = r.frames * 1000 / eter::kRate;
    const qint64 end = r.item.mixOutMs > 0 ? (r.item.cueOutMs > 0 ? std::min(r.item.mixOutMs, r.item.cueOutMs) : r.item.mixOutMs)
                       : r.item.cueOutMs > 0 ? (fileMs > 0 ? std::min(r.item.cueOutMs, fileMs) : r.item.cueOutMs) : fileMs;
    return std::max<qint64>(0, end - r.item.cueInMs);
}

const MainWindow::FixInfo *MainWindow::nextFix() const
{
    return fixes_.isEmpty() ? nullptr : &fixes_.first();
}

void MainWindow::updateFixBar()
{
    if (!fixBar_) return;
    const FixInfo *f = nextFix();
    const QDateTime now = eter::now();
    const Row *row = f ? const_cast<MainWindow *>(this)->rowById(f->rowId) : nullptr;
    if (!f || !row || now.secsTo(f->fixedAt) > 90 * 60) {
        fixBar_->hide();
        return;
    }
    const bool fade = db_->setting("fixed_time_policy", "fade") == QLatin1String("fade");
    // Egyetlen, fix magasságú sor: „Következő fix 08:00:00 eltérés 0:44 túl · 08:30:00 eltérés 2:00 alatt”.
    // A cím és a részletek a súgó-szövegben vannak, hogy a hosszú cím ne méretezze át a playlistet.
    auto part = [&](const FixInfo &fx, bool &ok, QString &color) {
        QString t = QStringLiteral("<b>%1</b> ").arg(fx.fixedAt.toString("HH:mm:ss"));
        if (fx.soft) t += TR("soft ");
        ok = std::llabs(fx.diffMs) < 5000 || fx.inWindow();
        if (ok && fx.inWindow() && std::llabs(fx.diffMs) >= 5000)
            t += TR("<span style=\"color:#7ee2a8\"><b>%1 %2</b>, az ablakon belül (%3)</span>")
                     .arg(mmssText(fx.diffMs), fx.diffMs > 0 ? TR("korábban") : TR("később"), softWindowText(fx.softEarlyMs, fx.softMs));
        else if (ok) t += TR("<span style=\"color:#7ee2a8\"><b>pontos</b></span>");
        else if (fx.diffMs > 0) {
            t += TR("eltérés <span style=\"color:#ffb4ae\"><b>%1 alatt</b></span>").arg(mmssText(fx.diffMs));
            color = QStringLiteral("#3a1d1f");
        } else {
            t += TR("eltérés <span style=\"color:#ffd27a\"><b>%1 túl</b></span>").arg(mmssText(fx.diffMs));
            color = QStringLiteral("#33291a");
        }
        return t;
    };
    QString color = QStringLiteral("#1b2e24");
    bool action = false;
    bool ok = true;
    QString text = TR("Következő fix") + QLatin1Char(' ') + part(*f, ok, color);
    action = !ok;
    QString tip = QStringLiteral("%1 · %2").arg(f->fixedAt.toString("HH:mm:ss"), row->item.title);
    if (!ok) {
        if (f->diffMs > 0) tip += QLatin1Char('\n') + (mode_ == Auto ? TR("Előtte csend lenne.") : TR("Előtte elfogy a műsor."));
        else tip += QLatin1Char('\n') + (fade ? TR("Az előtte szóló elem ki lesz úsztatva.") : TR("A fix elem ennyit késik."));
    }
    if (fixes_.size() > 1) {
        const FixInfo &f2 = fixes_.at(1);
        if (const Row *r2 = const_cast<MainWindow *>(this)->rowById(f2.rowId); r2 && now.secsTo(f2.fixedAt) <= 90 * 60) {
            bool ok2 = true;
            QString c2;
            text += QStringLiteral(" <span style=\"color:#9aa3af\">·</span> ") + part(f2, ok2, c2);
            tip += QStringLiteral("\n%1 · %2").arg(f2.fixedAt.toString("HH:mm:ss"), r2->item.title);
        }
    }
    // Időnyújtás: ennyivel lett pontosabb; kézi módban csak javaslat.
    if (f->stretchSongs > 0) {
        const qint64 left = f->diffMs - f->stretchMs;     // kézi módban a diffMs a nyújtás nélküli eltérés
        const QString sum = QStringLiteral("%1%2").arg(f->stretchMs < 0 ? QStringLiteral("−") : QStringLiteral("+"), mmssText(f->stretchMs));
        text += QStringLiteral(" <span style=\"color:#9aa3af\">·</span> <span style=\"color:#8fe3ff\">%1</span>")
                    .arg(mode_ == Auto ? TR("időnyújtással: %1 zene, összesen %2").arg(f->stretchSongs).arg(sum) : std::llabs(left) < 1000 ? TR("időnyújtással pontos lenne (%1)").arg(sum)
                                                 : TR("időnyújtással %1 maradna (%2)").arg(mmssText(left), sum));
        tip += QLatin1Char('\n') + (mode_ == Auto ? TR("A fix pont előtti zenék kissé gyorsabban vagy lassabban szólnak, változatlan hangmagassággal.")
                                                 : TR("Az időnyújtást a program csak Automata módban alkalmazza."));
    }
    // Túllógás a HARD pont előtt: hány sor marad ki előreláthatóan, és mennyi szól a belelógó utolsóból.
    {
        int skips = 0, pct = -1;
        for (const OverrunNote &n : overrun_) {
            if (n.fixRowId != f->rowId) continue;
            if (n.skip) ++skips;
            else if (n.pct >= 0) pct = n.pct;
        }
        if (skips || pct >= 0) {
            QStringList bits;
            if (skips) bits << TR("%1 sor kimarad").arg(skips);
            if (pct >= 0) bits << TR("az utolsó %1 %-a szól").arg(pct);
            text += QStringLiteral(" <span style=\"color:#9aa3af\">·</span> <span style=\"color:#ffd27a\">%1</span>").arg(bits.join(QStringLiteral(", ")));
            tip += QLatin1Char('\n') + TR("Túllógás a hard pont előtt: a végső döntés akkor születik, amikor az elem indulna.");
        }
    }
    // A főkapcsoló kikapcsolva: a sáv jelzi, és egy gombbal visszakapcsolható.
    const bool autoOn = fixAutoEnabled();
    if (!autoOn) {
        text += QStringLiteral(" <span style=\"color:#9aa3af\">·</span> ")
                + TR("<span style=\"color:#ffb3a5\"><b>automatikus igazítás KI</b></span>");
        tip += QLatin1Char('\n') + TR("Az automatikus igazítás ki van kapcsolva: a program semmit nem szúr be és nem vesz ki, csak jelzi az eltérést.");
    }
    if (fixOnBtn_) fixOnBtn_->setVisible(!autoOn);
    // Automata módban: mit tesz magától a program (vagy miért nem) – csak a súgó-szövegben.
    if (action && mode_ == Auto && autoOn && f->soft) {
        const QString softHow = db_->setting("soft_adjust", "shorten");
        tip += QLatin1Char('\n') + (softHow == QLatin1String("none") ? TR("soft pont: magától nem igazít")
                                    : softHow == QLatin1String("shorten") ? (f->diffMs < 0 ? TR("soft pont: magától kivesz egy zenét")
                                                                                          : TR("soft pont: csak rövidít, hiánynál a kitöltés dönt"))
                                    : TR("soft pont: úgy igazít, mint a hard pontoknál"));
    } else if (action && mode_ == Auto && autoOn) {
        const QString how = db_->setting("fix_adjust", "manual");
        const bool gapFill = db_->setting("fix_gap_fill", "0") == QLatin1String("1");
        const qint64 secs = now.secsTo(f->fixedAt);
        QString note;
        if (how == QLatin1String("manual") && (!gapFill || f->diffMs < 0)) note = TR("magától nem igazít");
        else if (f->diffMs < 0 && how != QLatin1String("both")) note = TR("a túllógást magától nem javítja");
        else if (secs > 30 * 60 && !(f->diffMs > 0 && now.secsTo(f->arrive) < 180))
            note = TR("magától igazít %1-tól").arg(f->fixedAt.addSecs(-30 * 60).toString(QStringLiteral("HH:mm")));
        else note = TR("magától igazít");
        tip += QLatin1Char('\n') + note;
    }
    fixText_->setToolTip(tip);
    fixText_->setText(theme::css(text));
    fixBtn_->setVisible(action);
    if (!autoOn && color == QStringLiteral("#1b2e24")) color = QStringLiteral("#2b1612");
    fixBar_->setStyleSheet(QStringLiteral("#fixBar { background: %1; border-bottom: 1px solid #0f1114; }").arg(color));
    fixBar_->show();
}

QString MainWindow::fixBarTextForTest() const { return fixText_ ? fixText_->text() : QString(); }

int MainWindow::defaultFillCategory(int fixRowId) const
{
    // A fix pont előtti zene órájának sémája: annak saját beállítása, ha van, különben az általános.
    const int at = indexOfRow(fixRowId);
    int clockId = 0;
    {
        const Row *fixRow = const_cast<MainWindow *>(this)->rowById(fixRowId);
        QDateTime t = fixRow && fixRow->fixedAt.isValid() ? fixRow->fixedAt : plannedStart_.value(fixRowId, eter::now());
        t = t.addSecs(-1);
        clockId = const_cast<Database *>(db_)->clockAt(t);
    }
    QString setting = clockId ? db_->setting(QStringLiteral("fix_fill_category_clock_%1").arg(clockId), QString()) : QString();
    if (setting.isEmpty()) setting = db_->setting("fix_fill_category", "0");
    const int chosen = setting.toInt();
    if (chosen > 0) return chosen;
    if (chosen < 0 && clockId) {
        // A séma „Kitöltés a következő fix pontig” sorának kategóriája (az első ilyen sor).
        for (const ClockSlot &s : const_cast<Database *>(db_)->clockSlots(clockId))
            if (s.type == QLatin1String("fill") && s.categoryId > 0) return s.categoryId;
    }
    // A fix pont előtti utolsó zenei elem kategóriája.
    for (int i = at - 1; i >= 0; --i)
        if (rows_[i].item.kind == QLatin1String("music")) return rows_[i].item.categoryId;
    for (const Category &c : db_->itemCategories())
        if (c.kind == QLatin1String("music")) return c.id;
    return 0;
}

// Az eltérés „ára”: a csend (hiány) rosszabb, mint az ugyanakkora túllógás, amit a fix időpontban a kiúsztatás
// elintéz; a tűrésen túli túllógás meredeken drágul (az a hallgató számára hirtelen vágás).
qint64 MainWindow::adjustCost(qint64 d) const
{
    const qint64 tol = std::clamp(db_->setting("fill_tolerance_s", "15").toLongLong(), 0LL, 120LL) * 1000;
    const bool fade = db_->setting("fixed_time_policy", "fade") == QLatin1String("fade");
    const qint64 over = fade ? std::max<qint64>(tol, 3000) : 2000;
    if (d >= 0) return d <= 1500 ? d : 1500 + (d - 1500) * 3;
    const qint64 o = -d;
    return o <= over ? o : over + (o - over) * 4;
}

bool MainWindow::adjustAcceptable(qint64 d) const
{
    const qint64 tol = std::clamp(db_->setting("fill_tolerance_s", "15").toLongLong(), 0LL, 120LL) * 1000;
    const bool fade = db_->setting("fixed_time_policy", "fade") == QLatin1String("fade");
    const qint64 over = fade ? std::max<qint64>(tol, 3000) : 2000;
    // Néhány másodperc csend még elmegy (a fix elem úgyis a saját idejében indul), a túllógás a tűrésig.
    return d <= std::min<qint64>(std::max<qint64>(tol / 3, 2000), 5000) && -d <= over;
}

QVector<Item> MainWindow::fillPool(int fixRowId, int categoryId, const QSet<int> &avoidItems) const
{
    const int at = indexOfRow(fixRowId);
    const QDateTime now = eter::now();
    // Beszúrható elemek a kategóriából: nem hiányzik a fájljuk, az előadójuk nem szól közvetlenül a fix pont előtt,
    // és a fix időponthoz képest a szám-ismétlési időn belül nem szólnak (se a naplóban, se a playlistben máshol).
    // A playlist többi része nem zárja ki őket: 24 órányi előre generált listában egy kis hangtár minden száma
    // szerepel valahol, de egy hat órával későbbi ismétlés nem akadály. Ha így kevés a jelölt, az ismétlési időt
    // fokozatosan rövidíti (felére, majd fél órára).
    QVector<Item> pool;
    if (at < 0) return pool;
    if (categoryId > 0) {
        const qint64 titleGap = db_->setting("title_separation_min", "240").toLongLong() * 60;
        const Row *fixRow = const_cast<MainWindow *>(this)->rowById(fixRowId);
        const qint64 fixS = (fixRow && fixRow->fixedAt.isValid() ? fixRow->fixedAt : now).toSecsSinceEpoch();
        QHash<int, QVector<qint64>> times;   // elem → mikor szól (mp)
        QSet<QString> nearArtists;
        const QString seps = db_->setting("artist_separators", artists::defaultSeparators());
        const QString groups = db_->setting("artist_groups", "");
        for (int i = 0; i < rows_.size(); ++i) {
            const Row &r = rows_[i];
            if (r.state == Row::Playing) times[r.item.id] << (r.startedAt.isValid() ? r.startedAt : now).toSecsSinceEpoch();
            else if (r.state == Row::Played && r.startedAt.isValid()) times[r.item.id] << r.startedAt.toSecsSinceEpoch();
            else if ((r.state == Row::Pending || r.state == Row::Cued) && !(r.parked && r.trans.adjust == ClockTrans::Out))
                times[r.item.id] << plannedStart_.value(r.id, fixRow ? fixRow->fixedAt : now).toSecsSinceEpoch();
            if (i < at && i >= at - 4)
                for (const QString &a : artists::split(r.item.artist, seps, groups)) nearArtists.insert(a);
        }
        struct Cand { Item item; qint64 nearest; };
        QVector<Cand> all;
        const QDateTime fixT = eter::local(fixS);
        const QSet<int> branch = const_cast<Database *>(db_)->categoryBranch(categoryId);   // az alkategóriákkal együtt
        for (const Item &it : const_cast<Database *>(db_)->items()) {
            if (!it.inAnyCategory(branch) || !it.enabled || !it.validAt(fixT) || it.airMs() <= 0 || missingItems_.contains(it.id) || avoidItems.contains(it.id)) continue;
            if (const qint64 t = removedByHand_.value(it.id); t && QDateTime::currentMSecsSinceEpoch() - t < 2 * 3600 * 1000LL) continue;
            if (const QStringList names = artists::split(it.artist, seps, groups);
                std::any_of(names.begin(), names.end(), [&](const QString &a) { return nearArtists.contains(a); }))
                continue;
            qint64 nearest = std::numeric_limits<qint64>::max();
            for (qint64 t : times.value(it.id)) nearest = std::min(nearest, std::llabs(t - fixS));
            if (it.lastPlayedAt > 0) nearest = std::min(nearest, std::llabs(fixS - it.lastPlayedAt));
            if (it.restHours > 0 && nearest < it.restHours * 3600LL) continue;          // saját rotáció
            all.push_back({it, nearest});
        }
        for (qint64 gap : {titleGap, titleGap / 2, qint64(1800)}) {
            pool.clear();
            for (const Cand &c : all)
                if (c.nearest >= gap) pool << c.item;
            if (pool.size() >= 8) break;
        }
        // A fix ponttól legtávolabb szólók előnyben (órás pontossággal; azon belül a fix pontból számolt, állandó sorrendben).
        QHash<int, qint64> dist;
        for (const Cand &c : all) dist.insert(c.item.id, std::min<qint64>(c.nearest, 48 * 3600) / 3600);
        // Ismételhető: ugyanahhoz a fix ponthoz ugyanabból a hangtárból mindig ugyanaz a sorrend (és így a javaslat).
        std::sort(pool.begin(), pool.end(), [](const Item &a, const Item &b) { return a.id < b.id; });
        std::mt19937 order(quint32(fixS / 60) * 2654435761u + quint32(categoryId));
        std::shuffle(pool.begin(), pool.end(), order);
        std::stable_sort(pool.begin(), pool.end(), [&](const Item &a, const Item &b) { return dist.value(a.id) > dist.value(b.id); });
        if (pool.size() > 120) pool.resize(120);
    }
    return pool;
}

void MainWindow::musicAround(int fixIndex, QVector<int> *before, int *after) const
{
    if (before) {
        before->clear();
        for (int i = 0; i < fixIndex && i < rows_.size(); ++i) {
            const Row &r = rows_[i];
            if (r.overlay || r.item.kind != QLatin1String("music") || (r.parked && r.trans.adjust == ClockTrans::Out)) continue;
            if (r.state == Row::Played || r.state == Row::Skipped || r.state == Row::Failed) {
                before->clear();                     // csak a legutóbbi lejátszottól számít (az még szól vagy szólt)
                before->push_back(i);
                continue;
            }
            before->push_back(i);
        }
    }
    if (after) {
        *after = -1;
        for (int i = fixIndex; i < rows_.size(); ++i) {
            const Row &r = rows_[i];
            if (r.overlay || r.item.kind != QLatin1String("music")) continue;
            if (r.state == Row::Pending || r.state == Row::Cued) { *after = i; break; }
        }
    }
}

MainWindow::AdjustPlan MainWindow::planAdjust(int fixRowId, qint64 diffMs, int categoryId, bool allowRemove,
                                              const QSet<int> &avoidItems, int swapBudget) const
{
    const bool automatic = swapBudget >= 0;
    AdjustPlan best;
    best.afterMs = diffMs;
    best.cost = adjustCost(diffMs);
    const int at = indexOfRow(fixRowId);
    if (at < 0) return best;

    struct Removable { int rowId; qint64 ms; qint64 cost; bool own; };   // own: az automatika tette be
    QVector<Removable> removable;
    // Hiánynál csak pontos cserére (a kivett szám helyett olyan, amelyik végigszól): töltelékért nem marad ki szám.
    if (allowRemove)
        for (int i : removableBeforeFix(at))
            removable.push_back({rows_[i].id, rowAirMs(rows_[i]), 4000, rows_[i].trans.adjust == ClockTrans::In});
    // „Elsőként marad ki” elem mellett a többi kivétele drágább: csak akkor kerül rájuk sor, ha az előbbiek nem elegek.
    const bool anyFirst = std::any_of(removable.begin(), removable.end(), [&](const Removable &m) {
        const int i = indexOfRow(m.rowId);
        return i >= 0 && rows_[i].trans.drop == 2;
    });
    if (anyFirst)
        for (Removable &m : removable) m.cost = rows_[indexOfRow(m.rowId)].trans.drop == 2 ? 1000 : 20000;

    const QVector<Item> pool = fillPool(fixRowId, categoryId, avoidItems);
    const int n = int(pool.size()), n3 = std::min(n, 40);
    // Az eltérés ára a beállítások egyszeri kiolvasásával: a lenti keresés akár több százezer lehetőséget próbál végig
    // (szerver módban minden beállítás-olvasás hálózati út volt, és ez percekre megállította a felületet).
    const qint64 costTol = std::clamp(db_->setting("fill_tolerance_s", "15").toLongLong(), 0LL, 120LL) * 1000;
    const qint64 costOver = db_->setting("fixed_time_policy", "fade") == QLatin1String("fade") ? std::max<qint64>(costTol, 3000) : 2000;
    const qint64 earlyMs = hardEarlyMs();
    const qint64 acceptEarly = std::min<qint64>(std::max<qint64>(costTol / 3, 2000), 5000);   // mint az adjustAcceptable
    const int keepPct = hardKeepPct();
    auto costOf = [costOver](qint64 d) -> qint64 {
        if (d >= 0) return d <= 1500 ? d : 1500 + (d - 1500) * 3;
        const qint64 o = -d;
        return o <= costOver ? o : costOver + (o - costOver) * 4;
    };
    const QString seps = db_->setting("artist_separators", artists::defaultSeparators());
    const QString groups = db_->setting("artist_groups", "");
    QVector<QStringList> poolArtists;
    for (const Item &it : pool) poolArtists << artists::split(it.artist, seps, groups);
    auto distinct = [&](int a, int b) { return !artists::shareAny(poolArtists[a], poolArtists[b]); };

    // A zenei folyam szabályai (tempó, hangnem, energia): a kivétel és a beszúrás által keletkező új szomszédságokra.
    // Tervenként a legrosszabb új átmenet szintje számít (0: illik, 1: csak a tempó, 2: az sem); a változatlan
    // átmenetek nem (azok minden tervnél ugyanazok).
    const FlowRules flow = FlowRules::load(const_cast<Database *>(db_));
    QVector<int> seq;
    int rightIdx = -1;
    musicAround(at, &seq, &rightIdx);
    const Item *right = rightIdx >= 0 ? &rows_[rightIdx].item : nullptr;
    // A tiers szerint külön-külön a legjobb terv; a végén az illő (0) jön előbb, ha időben is elfogadható.
    AdjustPlan bestT[3];
    for (AdjustPlan &p : bestT) {
        p.afterMs = diffMs;
        p.cost = std::numeric_limits<qint64>::max();
    }
    bestT[0].cost = best.cost;                       // a „semmi” terv: nincs új átmenet
    bestT[0].tier = 0;

    // Minden kivétel-változat (semmi, egy vagy két sor) mellé a legjobb 0–3 beszúrt elem. Költség: az eltérés ára,
    // plusz minden változtatás egy kicsit (a kevesebb beavatkozás jobb), és a frissebb elemek egy hajszállal.
    auto evaluate = [&](const QVector<int> &removeIdx) {
        qint64 gap = diffMs;
        for (int k : removeIdx) gap += removable[k].ms;
        qint64 base = 0;
        for (int k : removeIdx) base += removable[k].cost;
        // A kivétel után megmaradó zenei sorrend: az új szomszédságok szintje, és az utolsó megmaradó zene.
        QSet<int> removedIds;
        for (int k : removeIdx) removedIds.insert(removable[k].rowId);
        int removeTier = 0;
        const Item *last = nullptr;
        bool lastIsOriginal = true;                  // az utolsó megmaradó az eredeti utolsó (a jobb szomszéd előtt)
        int prevKept = -1;
        bool skipped = false;
        for (int idx : seq) {
            if (removedIds.contains(rows_[idx].id)) {
                skipped = true;
                continue;
            }
            if (prevKept >= 0 && skipped && flow.active())
                removeTier = std::max(removeTier, flow.tier(&rows_[prevKept].item, &rows_[idx].item));
            prevKept = idx;
            skipped = false;
        }
        if (prevKept >= 0) last = &rows_[prevKept].item;
        lastIsOriginal = !skipped;
        auto take = [&](std::initializer_list<int> add) {
            qint64 sum = 0, rank = 0;
            for (int i : add) { sum += pool[i].airMs(); rank += i; }
            const qint64 d = gap - sum;
            if (automatic) {
                // Ütemezett dal helyére fix pontonként összesen legfeljebb kettő cserélődik (a saját betett elemei nem számítanak):
                // különben a többszöri újraszámolás a fél órát lecserélné. Hiánynál csak olyan kivétel, amellyel az idő rendbe jön.
                int songs = 0;
                for (int k : removeIdx) songs += !removable[k].own;
                if (add.size() && songs > swapBudget) return;
                // (Annyi hiány, amennyivel a hard pont korábban indulhat, még rendben van.)
                if (diffMs >= 0 && songs > 0 && !(d <= std::max(acceptEarly, earlyMs) && -d <= costOver)) return;
            }
            // Ha az utolsó betett elem túllóg: töltelékként csak a hiányt tölti ki, a fix pontnál kiúszik. Ez jobb, mint még
            // egy számot kivenni, de a pontosan illő szám jobb nála.
            const qint64 trim = add.size() && d < 0 ? -d : 0;
            // Kivéve, ha a nagyobb része nem szólna el (például 2 perces számból 7 mp): az csak végszükség, a csend helyett.
            bool poor = false;
            qint64 cost = costOf(d);
            if (trim > costOver) {
                const qint64 len = pool[*(add.end() - 1)].airMs();
                poor = (len - trim) * 100 < len * keepPct;
                if (poor && (len - trim <= earlyMs || (diffMs >= 0 && !removeIdx.isEmpty()))) return;   // a fix pont ennyivel korábban is indulhat
                cost = poor ? 60000 + trim / 100 : 3000 + trim / 100;
                if (!poor && diffMs >= 0 && !removeIdx.isEmpty()) return;
            }
            const qint64 c = cost + base + 1500 * qint64(add.size()) + rank * 20;
            int tier = removeTier;
            if (flow.active()) {
                const Item *p = last;
                for (int i : add) {
                    tier = std::max(tier, flow.tier(p, &pool[i]));
                    p = &pool[i];
                }
                if (add.size() || !lastIsOriginal) tier = std::max(tier, flow.tier(p, right));
            }
            AdjustPlan &b = bestT[tier];
            if (c >= b.cost) return;
            b.cost = c;
            b.tier = tier;
            b.afterMs = trim > costOver ? 0 : d;
            b.trimMs = trim;
            b.poor = poor;
            b.remove.clear();
            for (int k : removeIdx) b.remove << removable[k].rowId;
            b.add.clear();
            for (int i : add) b.add << pool[i];
        };
        take({});
        if (gap <= 0) return;   // semmi sem fér be
        for (int a = 0; a < n; ++a) take({a});
        for (int a = 0; a < n; ++a)
            for (int b = a + 1; b < n; ++b) {
                if (pool[a].airMs() >= gap || pool[a].airMs() + pool[b].airMs() > gap + 120000 || !distinct(a, b)) continue;
                take({a, b});
                if (a < n3 && b < n3)
                    for (int c = b + 1; c < n3; ++c)
                        if (distinct(a, c) && distinct(b, c)) take({a, b, c});
            }
    };
    evaluate({});
    for (int i = 0; i < removable.size(); ++i) {
        evaluate({i});
        for (int j = i + 1; j < removable.size(); ++j) evaluate({i, j});
    }
    // Előbb az, ami tempóban és hangnemben is illik; ha ilyen nem ad elfogadható időt, ami a tempóban illik; csak
    // ha az sem, bármi, ami időben belefér. Ha egyik sem elfogadható, a legjobb javulást hozó, illőbb előnyben.
    for (int t = 0; t < 3; ++t)
        if (bestT[t].cost != std::numeric_limits<qint64>::max() && bestT[t].changes() && !bestT[t].poor && adjustAcceptable(bestT[t].afterMs)) return bestT[t];
    for (int t = 0; t < 3; ++t)
        if (bestT[t].cost != std::numeric_limits<qint64>::max() && bestT[t].changes() && bestT[t].cost + 5000 < adjustCost(diffMs))
            return bestT[t];
    return best;
}

void MainWindow::setRowAdjust(Row &r, int adjust)
{
    if (r.trans.adjust == adjust) return;
    r.trans.adjust = adjust;
    db_->setEntryTrans(r.id, r.trans);
}

void MainWindow::takenByHand(const QVector<int> &ids)
{
    for (int id : ids)
        if (Row *r = rowById(id); r && r->trans.adjust == ClockTrans::In) setRowAdjust(*r, ClockTrans::NoAdjust);
}

void MainWindow::storeFixOverride() const
{
    if (fixAutoOverride_ < 0) QSettings().remove(QStringLiteral("ui/fixAutoOverride"));
    else QSettings().setValue(QStringLiteral("ui/fixAutoOverride"), QStringLiteral("%1:%2").arg(modeKind()).arg(fixAutoOverride_));
}

void MainWindow::fixAutoSwitched(bool was)
{
    autoFixed_.clear();                                    // visszakapcsolva az aktuális listából, tiszta lappal indul
    if (was && !fixAutoEnabled()) releaseAutoAdjust();
}

// Az igazítás kikapcsolása: a hatása is megszűnik. Amit kivett, visszajön a helyére; amit betett, kikerül. Nem nyúl ahhoz, ami
// szól vagy lement, ami zárolt, és amihez azóta kézzel nyúltak (annak már nincs nyoma). Egy lépésben visszavonható.
void MainWindow::releaseAutoAdjust()
{
    if (playoutHeld_) return;                              // a lejátszó gép dolga
    const QDateTime now = eter::now();
    // Pár másodpercen belül induló elem: már nem cserélődik ki alatta a lejátszó.
    int soonId = 0;
    if (onAirPlayer() >= 0)
        for (const Row &r : std::as_const(rows_))
            if (r.state == Row::Cued && r.live() && !r.overlay) {
                if (const QDateTime t = plannedStart_.value(r.id); t.isValid() && now.msecsTo(t) < 10000) soonId = r.id;
                break;
            }
    QVector<int> back, out, late;
    bool afterSoon = !soonId;
    for (int i = 0; i < rows_.size(); ++i) {
        const Row &r = rows_[i];
        if (r.state != Row::Pending && r.state != Row::Cued) continue;
        if (r.id == soonId) {
            afterSoon = true;
            if (r.trans.adjust != ClockTrans::Out) continue;
        }
        if (rowLock(r) || r.programId) continue;
        if (r.trans.adjust == ClockTrans::Out && r.parked) {
            back << r.id;
            if (!afterSoon) late << r.id;
        } else if (r.trans.adjust == ClockTrans::In) {
            out << r.id;
        }
    }
    if (back.isEmpty() && out.isEmpty()) return;
    {
        PlaylistUndo undo(this, TR("az igazítás visszavétele"));
        Database::Batch batch(db_);
        for (int id : std::as_const(back)) {
            Row *r = rowById(id);
            r->parked = false;
            db_->setEntryParked(id, false);
            setRowAdjust(*r, ClockTrans::NoAdjust);
        }
        for (int id : std::as_const(out)) {
            const int i = indexOfRow(id);
            if (rows_[i].state == Row::Cued && rows_[i].player >= 0) players_[rows_[i].player]->eject();
            dropTimedEntry(id);
            db_->deleteEntry(id);
            rows_.remove(i);
        }
        if (!late.isEmpty()) moveRowsAfterFix(late, soonId);
        persistOrder();
    }
    reconcile();
    refreshTable();
    const QString msg = TR("Az igazítás visszavéve: %1 elem visszakerült, %2 kitöltő kikerült. Visszavonás: Ctrl+Z.").arg(back.size()).arg(out.size());
    elog::info(QStringLiteral("Pontos idő"), msg);
    say(msg, 12000);
}

void MainWindow::applyAdjust(int fixRowId, const AdjustPlan &plan, bool automatic)
{
    // A kivett elemek nem törlődnek: kézi igazításnál „kihagyva” állapotú sorként maradnak a listában, az automatikusnál a
    // helyükön parkolnak (szürkítve, nem számítanak az időbe), és a kikapcsolásakor visszajönnek.
    // Egy tranzakció: a csere vagy egészben megtörténik, vagy sehogy (és egy lemezírás a sok kis módosítás helyett).
    Database::Batch batch(db_);
    bool skippedAny = false;
    // A kivett szám sweepere (ráfektetése) vele együtt marad ki, és vele jön vissza: másik számra nem kerülhet.
    QVector<int> remove = plan.remove;
    for (int id : plan.remove)
        if (const int i = indexOfRow(id); i >= 0 && !rows_[i].overlay)
            for (int o : overlaysOf(i))
                if (!remove.contains(o)) remove << o;
    for (int id : std::as_const(remove)) {
        Row *r = nullptr;
        for (Row &x : rows_)
            if (x.id == id) { r = &x; break; }
        if (!r || (r->state != Row::Pending && r->state != Row::Cued)) continue;
        const int pl = r->player;
        const bool cued = r->state == Row::Cued && pl >= 0;
        r->state = automatic ? Row::Pending : Row::Skipped;
        r->player = -1;
        if (automatic) {
            r->parked = true;
            db_->setEntryParked(r->id, true);
            if (r->trans.adjust != ClockTrans::In) setRowAdjust(*r, ClockTrans::Out);
        } else {
            db_->setEntryStatus(r->id, "skipped");
        }
        if (cued) players_[pl]->eject();   // előbb a sor zárul, utána ürül a lejátszó
        skippedAny = true;
    }
    if (skippedAny) {
        dropOrphanJingles(fixRowId, QSet<int>(remove.begin(), remove.end()), automatic);
        // Amit maga az igazítás tett be, és most kivesz, annak nincs hová visszajönnie: törlődik.
        if (automatic)
            for (int id : std::as_const(remove))
                if (const int i = indexOfRow(id); i >= 0 && rows_[i].parked && rows_[i].trans.adjust == ClockTrans::In) {
                    db_->deleteEntry(id);
                    rows_.remove(i);
                }
        persistOrder();
    }
    if (skippedAny) {
        reconcile();
        refreshTable();
    }
    QVector<int> ids;
    for (const Item &it : plan.add) ids << it.id;
    const int at = indexOfRow(fixRowId);
    if (!ids.isEmpty() && at >= 0) {
        // A fix ponthoz tartozó sweeper elé: a sweeper a fix elemen marad.
        appendItems(ids, beforeOverlays(at), 0, {}, QStringLiteral("scheduler"));
        // Ha az utolsó túllógna a fix ponton: töltelék, csak a hiányt tölti ki.
        const int fix = beforeOverlays(indexOfRow(fixRowId));
        if (automatic)
            for (int i = std::max(0, fix - int(ids.size())); i < fix; ++i)
                if (ids.contains(rows_[i].item.id) && rows_[i].live() && rows_[i].scheduled) setRowAdjust(rows_[i], ClockTrans::In);
        if (plan.trimMs > 0 && fix > 0 && rows_[fix - 1].item.id == ids.last()) markFiller(rows_[fix - 1].id);
    }
}

int MainWindow::autoRemovedSongs(int fixRowId) const
{
    int n = 0;
    for (int i = indexOfRow(fixRowId) - 1; i >= 0; --i) {
        const Row &r = rows_[i];
        if (r.programId || (r.fixedAt.isValid() && !r.overlay)) break;       // az előző fix pontig
        if (r.item.kind == QLatin1String("music") && !r.overlay && r.trans.adjust == ClockTrans::Out
            && (r.parked || r.state == Row::Skipped))
            ++n;
    }
    return n;
}

// Ha az automatika korábban kivett számokat, és most hiány van (a lista közben megváltozott), előbb azokat veszi vissza –
// a saját betett elemei helyére is –, és nem a hangtárból tölt ki a kivett számok mellett (0.166.1).
bool MainWindow::restoreAdjusted(int fixRowId, qint64 diffMs)
{
    const int fi = indexOfRow(fixRowId);
    if (fi < 0 || diffMs <= 0) return false;
    struct Back { QVector<int> ids; qint64 ms = 0; };   // egy kivett szám a vele kimaradt jingljeivel
    QVector<Back> back;
    QVector<std::pair<int, qint64>> own;               // az automatika betett, még nem szóló elemei
    for (int i = fi - 1; i >= 0; --i) {
        const Row &r = rows_[i];
        if (r.state == Row::Playing || r.state == Row::Played || r.programId || (r.fixedAt.isValid() && !r.overlay)) break;
        if (r.state != Row::Pending && r.state != Row::Cued) continue;
        if (r.overlay || rowLock(r) || r.item.kind != QLatin1String("music")) continue;
        if (r.trans.adjust == ClockTrans::In && !r.parked) {
            if (own.size() < 6) own.push_back({r.id, r.trans.filler ? fillerMs_.value(r.id, rowAirMs(r)) : rowAirMs(r)});
        } else if (r.trans.adjust == ClockTrans::Out && r.parked && back.size() < 8) {
            Back b;
            b.ids << r.id;
            b.ms = rowAirMs(r);
            for (int k = i - 1; k >= 0; --k) {                // az előtte kimaradt jinglik (és ráfektetés) vele jönnek
                const Row &j = rows_[k];
                if (j.item.kind != QLatin1String("jingle") || !j.parked || j.trans.adjust != ClockTrans::Out) break;
                b.ids << j.id;
                if (!j.overlay) b.ms += rowAirMs(j);
            }
            back.push_back(b);
        }
    }
    if (back.isEmpty()) return false;
    const qint64 tol = std::clamp(db_->setting("fill_tolerance_s", "15").toLongLong(), 0LL, 120LL) * 1000;
    const qint64 over = db_->setting("fixed_time_policy", "fade") == QLatin1String("fade") ? std::max<qint64>(tol, 3000) : 2000;
    const qint64 now = adjustCost(diffMs);
    qint64 bestCost = now - 5000, bestAfter = diffMs;
    int bestBack = 0, bestOwn = 0;
    for (int b = 1; b < (1 << back.size()); ++b) {
        qint64 afterBack = diffMs;
        for (int k = 0; k < back.size(); ++k)
            if (b & (1 << k)) afterBack -= back[k].ms;
        for (int o = 0; o < (1 << own.size()); ++o) {
            qint64 after = afterBack;
            int changes = 0;
            for (int k = 0; k < own.size(); ++k)
                if (o & (1 << k)) after += own[k].second, ++changes;
            if (-after > over) continue;
            const qint64 cost = adjustCost(after) + 1500 * qint64(changes);
            if (cost < bestCost) {
                bestCost = cost;
                bestAfter = after;
                bestBack = b;
                bestOwn = o;
            }
        }
    }
    if (!bestBack) return false;
    // Pár másodpercen belül induló elem: alatta már nem cserélődik a lejátszó.
    if (onAirPlayer() >= 0)
        for (const Row &r : std::as_const(rows_))
            if (r.state == Row::Cued && r.live() && !r.overlay) {
                if (const QDateTime t = plannedStart_.value(r.id); t.isValid() && eter::now().msecsTo(t) < 10000) return false;
                break;
            }
    QStringList titles;
    {
        Database::Batch batch(db_);
        for (int k = 0; k < back.size(); ++k) {
            if (!(bestBack & (1 << k))) continue;
            for (int id : std::as_const(back[k].ids)) {
                Row *r = rowById(id);
                if (!r || !r->parked) continue;
                r->parked = false;
                db_->setEntryParked(id, false);
                setRowAdjust(*r, ClockTrans::NoAdjust);
                if (r->item.kind == QLatin1String("music")) titles.prepend(r->item.title);
            }
        }
    }
    AdjustPlan out;
    for (int k = 0; k < own.size(); ++k)
        if (bestOwn & (1 << k)) out.remove << own[k].first;
    if (!out.remove.isEmpty()) applyAdjust(fixRowId, out, true);
    reconcile();
    refreshTable();
    const QString msg = TR("Pontos idő: %1 helyett %2. A korábban kivett számok visszakerültek: %3.")
                            .arg(diffText(diffMs), diffText(bestAfter), titles.join(QStringLiteral(", ")));
    elog::info(QStringLiteral("Pontos idő"), msg);
    say(msg, 20000);
    return true;
}

// A töltelék csak közvetlenül a fix pont előtt töltelék: ha közé került valami (beszúrás), kimarad, és ha még van hiány,
// a kitöltés újat keres. Igaz, ha volt ilyen.
bool MainWindow::dropMisplacedFillers(int fixIndex)
{
    AdjustPlan p;
    for (int i = fixIndex - 1; i >= 0; --i) {
        const Row &r = rows_[i];
        if (r.state == Row::Playing || r.state == Row::Played || r.programId) break;
        if (!r.live() || !r.trans.filler) continue;
        const int n = nextLiveAfter(i);
        if (n >= 0 && n < fixIndex && !rows_[n].trans.filler) p.remove << r.id;
    }
    if (p.remove.isEmpty()) return false;
    applyAdjust(rows_[fixIndex].id, p, true);
    return true;
}

// A kivett zenék körül maradt jinglik (sweeper, drop, ID, ráfektetés) se szóljanak egymás után: ami a kivett szám
// előtt vagy után állt, és most nem zene elé kerülne (vagy jingle után jönne), az is kimarad. Ami szólnia kell, az
// marad: reklám, hírek, voice track, egyéb, fix idejű vagy időzített elem, blokk (kézi playlist, reklámblokk) része.
void MainWindow::dropOrphanJingles(int fixRowId, const QSet<int> &removed, bool automatic)
{
    const int fixIdx = indexOfRow(fixRowId);
    if (fixIdx < 0 || removed.isEmpty()) return;
    auto isMusic = [](const Row &r) { return r.item.kind == QLatin1String("music"); };
    auto droppable = [&](const Row &r) {
        return r.item.kind == QLatin1String("jingle") && r.live() && r.groupId == 0 && !r.fixedAt.isValid() && r.timed == 0
               && r.trans.drop != 1 && r.trans.adjust != ClockTrans::Keep && !rowLock(r) && r.id != fixRowId;
    };
    // Jelöltek: a kivett zene melletti, zenét nem tartalmazó szakasz jinglijei (a kivett sorok és a már korábban
    // kihagyottak átugorva).
    QSet<int> cand;
    const QVector<int> fixOwn = overlaysOf(fixIdx);     // a fix elem sweepere a fix elemmel szól, akármi maradt ki előtte
    for (int i = 0; i < fixIdx; ++i) {
        if (!removed.contains(rows_[i].id)) continue;
        for (int dir : {-1, 1})
            for (int k = i + dir; k >= 0 && k < fixIdx; k += dir) {
                const Row &r = rows_[k];
                if (removed.contains(r.id) || r.state == Row::Skipped || r.parked) continue;
                if (fixOwn.contains(r.id)) continue;
                if (droppable(r)) { cand.insert(k); continue; }
                break;              // zene, védett elem, vagy ami már szól / lement
            }
    }
    if (cand.isEmpty()) return;
    auto active = [&](const Row &r) { return (r.live() || r.state == Row::Playing) && !removed.contains(r.id); };
    QSet<int> drop;
    QStringList titles;
    for (bool changed = true; changed;) {
        changed = false;
        for (int i : std::as_const(cand)) {
            if (drop.contains(i)) continue;
            const Row *prev = nullptr, *next = nullptr;
            for (int k = i - 1; k >= 0; --k)
                if (!drop.contains(k) && active(rows_[k])) { prev = &rows_[k]; break; }
            for (int k = i + 1; k <= fixIdx && k < rows_.size(); ++k)
                if (!drop.contains(k) && (active(rows_[k]) || k == fixIdx)) { next = &rows_[k]; break; }
            const Row &r = rows_[i];
            bool out;
            if (r.overlay) out = !(prev && isMusic(*prev)) || !(next && isMusic(*next));   // ráfektetés: két zene közé kell
            else out = !(next && isMusic(*next)) || (prev && prev->item.kind == QLatin1String("jingle") && !prev->overlay);
            if (out) {
                drop.insert(i);
                changed = true;
            }
        }
    }
    for (int i : std::as_const(drop)) {
        Row &r = rows_[i];
        const int pl = r.player;
        const bool cued = r.state == Row::Cued && pl >= 0;
        r.state = automatic ? Row::Pending : Row::Skipped;
        r.player = -1;
        if (automatic) {
            r.parked = true;
            db_->setEntryParked(r.id, true);
            setRowAdjust(r, ClockTrans::Out);
        } else {
            db_->setEntryStatus(r.id, "skipped");
        }
        if (cued) players_[pl]->eject();
        titles << r.item.title;
    }
    if (!titles.isEmpty())
        elog::info(QStringLiteral("Pontos idő"), TR("A kivett számok körül maradt jinglik is kimaradnak: %1").arg(titles.join(QStringLiteral(", "))));
}


QString MainWindow::adjustReportForTest()
{
    updateStartTimes();
    const FixInfo *f = nextFix();
    if (!f) return QStringLiteral("nincs fix pont");
    const AdjustPlan p = planAdjust(f->rowId, f->diffMs, defaultFillCategory(f->rowId), true);
    QStringList add;
    for (const Item &it : p.add) add << QStringLiteral("%1 (%2 BPM, %3, %4)").arg(it.title).arg(it.bpm).arg(mkey::camelot(it.musicKey)).arg(mmssText(it.airMs()));
    QStringList rem;
    for (int id : p.remove)
        if (const Row *r = rowById(id)) rem << r->item.title;
    return QStringLiteral("eltérés %1 → %2; szint %3; bekerül: %4; kimarad: %5")
        .arg(diffText(f->diffMs), diffText(p.afterMs)).arg(p.tier).arg(add.join(", "), rem.join(", "));
}

QString MainWindow::applyAdjustForTest()
{
    updateStartTimes();
    const FixInfo *f = nextFix();
    if (!f) return QStringLiteral("nincs fix pont");
    const int rowId = f->rowId;
    const AdjustPlan p = planAdjust(rowId, f->diffMs, defaultFillCategory(rowId), true);
    auto changes = [] { QSqlQuery q(QStringLiteral("SELECT total_changes()")); return q.next() ? q.value(0).toLongLong() : -1LL; };
    const qint64 before = changes();
    QElapsedTimer et;
    et.start();
    applyAdjust(rowId, p);
    const qint64 applyMs = et.elapsed();
    const qint64 written = changes() - before;
    QStringList out;
    for (const Row &r : rows_) out << QStringLiteral("%1[%2]").arg(r.item.title).arg(int(r.state));
    return QStringLiteral("alkalmazás %1 ms, %2 sor írva; kimarad terv: %3 db; sorok: %4").arg(applyMs).arg(written).arg(p.remove.size()).arg(out.join(", "));
}

void MainWindow::autoAdjustFixes()
{
    if (mode_ != Auto || !fixAutoEnabled()) return;   // a főkapcsoló kikapcsolva: csak jelzi az eltérést
    const QString how = db_->setting("fix_adjust", "manual");
    const QString softHow = db_->setting("soft_adjust", "shorten");   // none, shorten, hard
    const bool gapFill = db_->setting("fix_gap_fill", "0") == QLatin1String("1");
    if (how == QLatin1String("manual") && !gapFill && softHow != QLatin1String("shorten")) return;
    // „Csak a maradékra”: a kitöltés és a csere a nyújtás nélküli eltérésből indul ki, a nyújtás a végén simít. „Előbb nyújt”: ami
    // nyújtással pontos, ahhoz nem nyúl.
    QVector<FixInfo> fixes = fixes_;
    if (!stretchCfg().first)
        for (FixInfo &x : fixes) x.diffMs = x.rawDiffMs;
    const FixInfo *f = fixes.isEmpty() ? nullptr : &fixes.first();
    if (!f) return;
    // A soft pont az ablakán belül rendben van; azon túl a hiány az ablak elejéig számít (addig korábban is indulhat).
    auto acceptable = [this](const FixInfo &g) {
        if (g.soft) return g.inWindow() || adjustAcceptable(g.diffMs);
        return adjustAcceptable(g.diffMs);
    };
    // Egymás után álló fix elemek közt (például negyedóránként egy azonosító) a következő fix pont előtti hiány már akkor
    // látszik, amikor az előző fix elem még csak vár: ezt is előre tölti, hogy a fix elem lejátszása után ne maradjon csend.
    for (const FixInfo &g : fixes) {
        if (g.diffMs > 0 && eter::now().secsTo(g.arrive) < 180 && !acceptable(g)) { f = &g; break; }
    }
    const qint64 secs = eter::now().secsTo(f->fixedAt);
    // Elég közel, hogy a becslés pontos legyen, de legyen idő. Kivétel: ha a lista hamarabb elfogy (a fix pont előtt
    // csend lenne, és a szóló elemek nem érnek el odáig), akkor már most kitölt, nem várja ki a 30 percet.
    const bool runningOut = f->diffMs > 0 && eter::now().secsTo(f->arrive) < 180;
    if ((secs > 30 * 60 && !runningOut) || secs < 45) return;
    const int rowId = f->rowId;
    const qint64 diff = f->diffMs;
    const qint64 softMs = f->softMs;                  // később ennyit érkezhet
    const qint64 softEarly = f->softEarlyMs;          // korábban ennyivel indulhat
    if (const int fi = indexOfRow(rowId); fi > 0 && dropMisplacedFillers(fi)) return;
    if (!f->soft && how != QLatin1String("manual") && std::llabs(diff) < 1500 && replacePoorFiller(rowId, how)) return;
    if (acceptable(*f)) return;
    // A soft pont igazítása: „mint a hard pontok” (a fenti beállítás), „csak rövidítés” vagy semmi.
    const bool soft = f->soft;
    const QString effHow = !soft ? how
                         : softHow == QLatin1String("hard") ? how
                         : softHow == QLatin1String("shorten") ? QStringLiteral("shorten") : QStringLiteral("manual");
    const qint64 nowMs = QDateTime::currentMSecsSinceEpoch();
    AutoFixState &st = autoFixed_[rowId];
    // A fix pont előtti, még szóló vagy várakozó sorok lenyomata: ha változott (törlés, beszúrás, átrendezés, a
    // következő szám elindult), 3 mp múlva azonnal újra próbál, nem várja ki a két percet.
    size_t sig = 0;
    for (const Row &r : rows_) {
        if (r.id == rowId) break;
        if (r.live() || r.state == Row::Playing)
            sig = sig * 1000003u + size_t(r.id) * 7u + size_t(r.state);
    }
    if (sig != st.sig) {
        st.sig = sig;
        st.sigAt = nowMs;
        st.lastTry = st.lastGapTry = 0;
    }
    if (nowMs - st.sigAt < 3000) return;   // a kézi szerkesztés még tarthat
    // Hiány: előbb a saját korábbi kivételeit veszi vissza, és csak utána tölt ki a hangtárból.
    if (diff > (soft ? softEarly : 0) && (effHow != QLatin1String("manual") || gapFill) && st.applied < 20
        && restoreAdjusted(rowId, diff)) {
        ++st.applied;
        return;
    }
    if (effHow == QLatin1String("shorten")) {
        // Soft pont, ablakon túli késés: egyetlen zene kimarad (az, amelyik nélkül a legközelebb ér oda).
        if (diff < -softMs && st.applied < 20 && (st.lastTry == 0 || nowMs - st.lastTry >= 120000)) {
            st.lastTry = nowMs;
            const AdjustPlan plan = planSoftShorten(rowId, diff, softEarly, softMs);
            if (plan.changes()) {
                ++st.applied;
                QStringList out;
                for (int id : plan.remove)
                    if (const Row *r = rowById(id)) out << r->item.title;
                applyAdjust(rowId, plan, true);
                say(TR("Soft fix pont: %1 helyett %2 (ablak: %3). Kimarad: %4.")
                        .arg(diffText(diff), diffText(plan.afterMs), softWindowText(softEarly, softMs), out.join(QStringLiteral(", "))),
                    20000);
                return;
            }
            const QString msg = TR("Soft fix pont: %1, de nincs kivehető ütemezett zene.").arg(diffText(diff));
            elog::writeKeyed(elog::Warning, QStringLiteral("Pontos idő"), msg, QStringLiteral("fix:%1").arg(rowId), 15 * 60000);
        }
    } else if (effHow != QLatin1String("manual")) {
        // Ha most nincs jobb megoldás, két perc múlva (vagy a playlist változásakor) újra megnézi. Biztonsági korlát:
        // fix pontonként legfeljebb 20 végrehajtott igazítás.
        if (st.applied < 20 && (st.lastTry == 0 || nowMs - st.lastTry >= 120000)) {
            st.lastTry = nowMs;
            const AdjustPlan plan = planAdjust(rowId, diff, defaultFillCategory(rowId), effHow == QLatin1String("both"), {},
                                               std::max(0, 2 - autoRemovedSongs(rowId)));
            if (plan.changes() && plan.cost + 5000 < adjustCost(diff)) {
                ++st.applied;
                QStringList out, in;
                for (int id : plan.remove)
                    if (const Row *r = rowById(id)) out << r->item.title;
                for (const Item &it : plan.add) in << it.title;
                applyAdjust(rowId, plan, true);
                QString msg = TR("Pontos idő: %1 helyett %2.").arg(diffText(diff), diffText(plan.afterMs));
                if (!out.isEmpty()) msg += TR(" Kimarad: %1.").arg(out.join(QStringLiteral(", ")));
                if (!in.isEmpty()) msg += TR(" Bekerül: %1.").arg(in.join(QStringLiteral(", ")));
                if (plan.tier == 1) msg += TR(" (A hangnem vagy az energia nem illik: illőbb, időben megfelelő szám nem volt.)");
                else if (plan.tier == 2) msg += TR(" (A tempó sem illik: illőbb, időben megfelelő szám nem volt.)");
                say(msg, 20000);
                return;
            }
            if (!gapFill || diff < 0) {
                // A becslés percenként változik: fix pontonként negyedóránként egy bejegyzés elég a naplóba.
                const QString msg = TR("Pontos idő: a fix pontig %1, de nincs jobb megoldás a hangtárból.").arg(diffText(diff));
                elog::writeKeyed(elog::Warning, QStringLiteral("Pontos idő"), msg, QStringLiteral("fix:%1").arg(rowId), 15 * 60000);
                say(msg, 15000);
            }
        }
    }
    // Hiány (csend lenne a fix pont előtt): egy szám, amely kitölti; kicsit túllóghat, azt a fix időpontban a
    // kiúsztatás elintézi. Percenként legfeljebb egyszer (ha egy szám nem elég, a következő körben jön még egy).
    // Soft pontnál csak az ablakon túli hiánynál; akkor a pont idejéig tölt ki.
    if (gapFill && diff > (soft ? softEarly : 0)) {
        if (st.lastGapTry && nowMs - st.lastGapTry < 60000) return;
        st.lastGapTry = nowMs;
        // Egy körben több számot is betesz (a hiány nagy lehet, például két fix elem közt negyedóra), hogy a fix elem
        // elérésekor ne hiányozzon még a lista.
        qint64 left = diff;
        QSet<int> used;
        // Ennyivel a hard pont magától is korábban indul: ennyi hiányért nem kerül be egy csonkán szóló szám.
        const qint64 enough = std::max<qint64>(5000, soft ? 0 : hardEarlyMs());
        for (int n = 0; n < 8 && left > enough && st.applied < 20; ++n) {
            int picked = 0;
            if (!gapFillOne(rowId, left, &left, used, &picked)) break;
            used.insert(picked);
            ++st.applied;
        }
    }
}

QVector<int> MainWindow::removableBeforeFix(int at) const
{
    // Kivehető sorok: a fix pont előtt, zene, az ütemező tette be (a kézzel betett elemhez nem nyúlunk), nem blokk
    // része, nem ráfektetés szomszédja, és legalább másfél perc múlva indulna (a betöltött lejátszó még cserélhető).
    // Az óraséma „elsőként marad ki” elemei előre kerülnek (bármilyen fajtájúak), a „soha nem marad ki” elemek nem.
    QVector<int> first, out;
    const QDateTime now = eter::now();
    for (int i = at - 1; i >= 0; --i) {
        const Row &r = rows_[i];
        if (r.state == Row::Playing || r.state == Row::Played || r.programId) break;   // a védett műsor előtti rész már nem segít
        if (!r.live() || r.trans.adjust == ClockTrans::Keep) continue;      // parkol, vagy a kezelő visszaállította
        if (r.trans.filler) continue;             // a töltelék nem számít az időbe: a kivétele nem segítene
        const bool dropFirst = r.trans.drop == 2;
        if (r.fixedAt.isValid() || r.overlay || r.groupId || !r.scheduled || r.trans.drop == 1
            || (r.item.kind != QLatin1String("music") && !dropFirst)) continue;
        if (rowLock(r)) continue;                 // zárolt elem, sorrend vagy óra
        if (i + 1 < rows_.size() && rows_[i + 1].overlay) continue;
        if (i > 0 && rows_[i - 1].overlay) continue;
        const QDateTime start = plannedStart_.value(r.id);
        if (!start.isValid() || now.msecsTo(start) < 90000) continue;
        if (dropFirst) {
            if (first.size() < 6) first.push_back(i);
        } else if (out.size() < 6) {
            out.push_back(i);
        }
    }
    return first + out;
}

MainWindow::AdjustPlan MainWindow::planSoftShorten(int fixRowId, qint64 diffMs, qint64 earlyMs, qint64 lateMs) const
{
    AdjustPlan best;
    best.afterMs = diffMs;
    const int at = indexOfRow(fixRowId);
    if (at < 0 || diffMs >= -lateMs) return best;
    // Egy zene: az ablakba eső eredmények közül a célhoz legközelebbi; ha egyik sem esik bele, a legnagyobb javulás
    // (de nem úgy, hogy az ablak korai szélén túli hiány, azaz csend legyen belőle).
    int pick = -1;
    qint64 pickAfter = 0;
    bool pickIn = false;
    for (int i : removableBeforeFix(at)) {
        const qint64 after = diffMs + rowAirMs(rows_[i]);
        if (after > earlyMs) continue;
        const bool in = after >= -lateMs;
        // „Elsőként marad ki” elem (a lista elején vannak): ha az egyikük az ablakba hozza, más nem marad ki.
        if (pickIn && rows_[pick].trans.drop == 2 && rows_[i].trans.drop != 2) break;
        if (pick < 0 || (in && !pickIn) || (in == pickIn && std::llabs(after) < std::llabs(pickAfter))) {
            pick = i;
            pickAfter = after;
            pickIn = in;
        }
    }
    if (pick < 0 || std::llabs(pickAfter) + 30000 > std::llabs(diffMs)) return best;   // nem hoz érdemi javulást
    best.remove << rows_[pick].id;
    best.afterMs = pickAfter;
    return best;
}

QString MainWindow::softAdjustReportForTest()
{
    updateStartTimes();
    const FixInfo *f = nextFix();
    if (!f) return QStringLiteral("nincs fix pont");
    QString out = QStringLiteral("soft=%1 korábban=%2s később=%3s eltérés=%4s ablakban=%5").arg(f->soft).arg(f->softEarlyMs / 1000)
                      .arg(f->softMs / 1000).arg(f->diffMs / 1000).arg(f->inWindow());
    const AdjustPlan p = planSoftShorten(f->rowId, f->diffMs, f->softEarlyMs, f->softMs);
    QStringList rem;
    for (int id : p.remove)
        if (const Row *r = const_cast<MainWindow *>(this)->rowById(id)) rem << r->item.title;
    return out + QStringLiteral("; kimarad: %1; utána %2s").arg(rem.join(", ")).arg(p.afterMs / 1000);
}

// A fix pont előtti töltelék, amelyből csak egy töredék szólna el (a lista azóta változott, vagy a generáláskor került be): ha a
// hangtárból a hiány végigszóló számmal kitölthető (engedélyezve: egy másik szám cseréjével), az kerül a helyére; ha a hiány
// olyan rövid, hogy a hard pont addig korábban indulhat, a töltelék kikerül.
bool MainWindow::replacePoorFiller(int fixRowId, const QString &how)
{
    const int fi = indexOfRow(fixRowId);
    int at = fi - 1;
    while (at >= 0 && (rows_[at].overlay || rows_[at].state == Row::Skipped || rows_[at].parked)) --at;
    if (at < 0 || !rows_[at].live() || !rows_[at].trans.filler || rows_[at].timed || rows_[at].programId) return false;
    const Row filler = rows_[at];
    const auto ms = fillerMs_.constFind(filler.id);
    if (ms == fillerMs_.cend() || *ms * 100 >= rowAirMs(filler) * hardKeepPct()) return false;
    const qint64 nowMs = QDateTime::currentMSecsSinceEpoch(), gap = *ms;
    AutoFixState &st = autoFixed_[fixRowId];
    if (st.applied >= 20 || (st.lastPoorTry && nowMs - st.lastPoorTry < 60000)) return false;
    st.lastPoorTry = nowMs;
    AdjustPlan plan = planAdjust(fixRowId, gap, defaultFillCategory(fixRowId), how == QLatin1String("both"), {filler.item.id},
                                 std::max(0, 2 - autoRemovedSongs(fixRowId)));
    const bool better = plan.changes() && !plan.poor && !plan.remove.contains(filler.id) && adjustAcceptable(plan.afterMs);
    if (!better) {
        if (gap > std::max<qint64>(5000, hardEarlyMs())) return false;       // jobb híján marad: a csendnél jobb
        plan = {};
    }
    plan.remove.prepend(filler.id);
    ++st.applied;
    elog::info(QStringLiteral("Pontos idő"), better ? QStringLiteral("„%1” töltelékből csak %2 szólt volna: pontosabb kitöltés került a helyére").arg(filler.item.title, mmssText(gap))
                                                     : QStringLiteral("„%1” töltelékből csak %2 szólt volna: kimarad, a fix pont korábban indul").arg(filler.item.title, mmssText(gap)));
    applyAdjust(fixRowId, plan, true);
    return true;
}

bool MainWindow::gapFillOne(int fixRowId, qint64 gapMs, qint64 *left, const QSet<int> &avoid, int *picked)
{
    const qint64 maxOver = std::clamp(db_->setting("fix_gap_over_s", "20").toLongLong(), 0LL, 600LL) * 1000;
    const QVector<Item> pool = fillPool(fixRowId, defaultFillCategory(fixRowId), avoid);
    // A zenei folyam: a beszúrt szám az előtte szóló és a fix pont utáni zenéhez illeszkedjen (tempó, hangnem,
    // energia). Előbb az illők között keres; ha ott nincs a hiányt jól kitöltő, a tempóban illők, végül bármi.
    const FlowRules flow = FlowRules::load(db_);
    QVector<int> tiers(pool.size(), 0);
    if (flow.active()) {
        QVector<int> seq;
        int rightIdx = -1;
        musicAround(indexOfRow(fixRowId), &seq, &rightIdx);
        const Item *left = seq.isEmpty() ? nullptr : &rows_[seq.last()].item;
        const Item *right = rightIdx >= 0 ? &rows_[rightIdx].item : nullptr;
        for (int i = 0; i < pool.size(); ++i) tiers[i] = std::max(flow.tier(left, &pool[i]), flow.tier(&pool[i], right));
    }
    // A legjobb: legalább akkora, mint a hiány, és legfeljebb maxOver-rel hosszabb – ezek közül a legkisebb
    // túllógású. Ha ilyen nincs: a legkisebb túllógású (a csendnél jobb, a fix időpontban kiúszik); ha minden szám
    // rövidebb a hiánynál: a leghosszabb (a maradékot a következő kör tölti ki).
    int best = -1, over = -1, longest = -1;
    int maxTier = 0;
    for (; maxTier < 3; ++maxTier) {
        bool found = false;
        for (int i = 0; i < pool.size() && !found; ++i)
            found = tiers[i] <= maxTier && pool[i].airMs() >= gapMs && pool[i].airMs() - gapMs <= maxOver;
        if (found) break;
    }
    for (int i = 0; i < pool.size(); ++i) {
        if (maxTier < 3 && tiers[i] > maxTier) continue;   // van a tűrésen belüli illőbb: csak azok közül
        const qint64 ms = pool[i].airMs();
        if (ms >= gapMs) {
            const bool within = ms - gapMs <= maxOver;
            const bool bestWithin = best >= 0 && pool[best].airMs() - gapMs <= maxOver;
            // A tűrésen belül a sorrend (a fix ponttól legtávolabb szóló) számít, azon kívül a kisebb túllógás.
            if (best < 0 || (within && !bestWithin) || (!within && !bestWithin && ms < pool[best].airMs())) best = i;
        } else if (longest < 0 || ms > pool[longest].airMs()) {
            longest = i;
        }
    }
    const int pick = best >= 0 ? best : longest;
    if (pick < 0) {
        const QString msg = TR("Pontos idő: %1 hiányzik, de a kitöltés kategóriájában nincs beszúrható szám.").arg(mmssText(gapMs));
        elog::writeKeyed(elog::Warning, QStringLiteral("Pontos idő"), msg, QStringLiteral("fill:%1").arg(fixRowId), 15 * 60000);
        say(msg, 15000);
        return false;
    }
    const Item it = pool[pick];
    over = int(it.airMs() - gapMs);
    const int at = indexOfRow(fixRowId);
    if (at < 0) return false;
    appendItems({it.id}, beforeOverlays(at), 0, {}, QStringLiteral("scheduler"));         // a fix elem sweepere elé
    if (const int fix = beforeOverlays(indexOfRow(fixRowId)); fix > 0 && rows_[fix - 1].item.id == it.id) setRowAdjust(rows_[fix - 1], ClockTrans::In);
    if (left) *left = std::max<qint64>(0, gapMs - it.airMs());
    if (picked) *picked = it.id;
    // Csak a hiányt tölti ki: a fix pontnál kiúszik, és az időszámításban sem számít többet.
    if (over > 0)
        if (const int fix = beforeOverlays(indexOfRow(fixRowId)); fix > 0 && rows_[fix - 1].item.id == it.id) markFiller(rows_[fix - 1].id);
    say(over >= 0 ? TR("Kitöltés: %1 hiányzott, bekerült „%2” (%3); csak a hiányt tölti ki, a fix időpontban kiúszik.")
                        .arg(mmssText(gapMs), it.title, mmssText(it.airMs()))
                  : TR("Kitöltés: %1 hiányzott, bekerült „%2” (%3); még %4 hiányzik.")
                        .arg(mmssText(gapMs), it.title, mmssText(it.airMs()), mmssText(-over)),
        20000);
    return true;
}

void MainWindow::clearPlaylistForTest()
{
    const QVector<Row> old = std::exchange(rows_, {});
    for (PlayerWidget *p : players_)
        if (p && p->rowId >= 0) p->eject();
    for (const Row &r : old) db_->deleteEntry(r.id);
    autoFixed_.clear();
}

std::pair<qint64, qint64> MainWindow::fixFillForTest(int fixItemId)
{
    for (int n = 0; n < 14; ++n) {
        updateStartTimes();
        for (AutoFixState &s : autoFixed_) s.sigAt -= 5000, s.lastTry = s.lastGapTry = s.lastPoorTry = 0;
        autoAdjustFixes();
    }
    updateStartTimes();
    int fix = -1;
    for (int i = 0; i < rows_.size() && fix < 0; ++i)
        if (rows_[i].item.id == fixItemId) fix = i;
    for (int i = fix - 1; i >= 0; --i) {
        const Row &r = rows_[i];
        if (r.overlay || r.parked || (!r.live() && r.state != Row::Playing)) continue;
        return {plannedStart_.value(r.id).msecsTo(rows_[fix].fixedAt), rowAirMs(r)};
    }
    return {-1, -1};
}

std::pair<QVector<std::pair<int, int>>, qint64> MainWindow::autoSwapForTest(int fixItemId)
{
    fixFillForTest(fixItemId);
    QVector<std::pair<int, int>> rows;
    for (const Row &r : std::as_const(rows_)) {
        if (r.item.id == fixItemId) break;
        if (!r.parked && r.live()) rows.push_back({r.id, r.item.id});
    }
    return {rows, fixes_.isEmpty() ? 0 : fixes_.first().diffMs};
}

QVector<int> MainWindow::rowsPastFix(int fixRowId, const QDateTime &fixedAt) const
{
    QVector<int> out;
    const int at = indexOfRow(fixRowId);
    if (at < 0 || !fixedAt.isValid()) return out;
    const QDateTime limit = fixedAt.addSecs(-30);
    const QSet<int> adGroups = adGroupIds();          // „Reklám nem marad ki”: a reklámot nem hagyja ki
    const QVector<int> own = overlaysOf(at);            // a fix elem sweepere vele szól
    for (int i = at - 1; i >= 0; --i) {
        const Row &r = rows_[i];
        if (own.contains(r.id)) continue;
        if (r.state == Row::Playing || r.state == Row::Played || r.guarded) break;
        if (r.state != Row::Pending && r.state != Row::Cued) continue;
        const QDateTime start = plannedStart_.value(r.id);
        if (!start.isValid() || start < limit) break;    // innen visszafelé már mind elfér a fix pont előtt
        if (adProtected(r, adGroups)) continue;
        out.prepend(r.id);
    }
    return out;
}

QString MainWindow::skipUntilFixForTest()
{
    updateStartTimes();
    const FixInfo *f = nextFix();
    if (!f) return QStringLiteral("nincs fix pont");
    AdjustPlan p;
    p.remove = rowsPastFix(f->rowId, f->fixedAt);
    applyAdjust(f->rowId, p);
    updateStartTimes();
    QStringList out;
    for (const Row &r : rows_) out << QStringLiteral("%1[%2]").arg(r.item.title).arg(int(r.state));
    const FixInfo *g = nextFix();
    return QStringLiteral("kihagyva %1 db; utána %2; sorok: %3").arg(p.remove.size())
        .arg(g ? diffText(g->diffMs) : QStringLiteral("-")).arg(out.join(", "));
}

void MainWindow::openFixDialog(int fixRowId)
{
    if (fixDialog_) fixDialog_->close();
    const FixInfo *f0 = nextFix();
    int fixPos = 0;
    for (int i = 0; fixRowId && i < fixes_.size(); ++i)
        if (fixes_[i].rowId == fixRowId) { f0 = &fixes_[i]; fixPos = i; }
    if (!f0) return;
    const FixInfo f = *f0;
    const Row *fixRow = rowById(f.rowId);
    if (!fixRow) return;

    auto *dlg = new QDialog(this);
    dlg->setAttribute(Qt::WA_DeleteOnClose);
    dlg->setWindowTitle(TR("Igazítás a fix időponthoz"));
    dlg->resize(760, 440);
    auto *v = new QVBoxLayout(dlg);
    auto *info = new QLabel;
    info->setWordWrap(true);
    info->setTextFormat(Qt::RichText);
    info->setText(TR("<b>%1</b> – %2: a playlist magától <b>%3</b>-kor érne ide, azaz %4.")
                      .arg(f.fixedAt.toString("HH:mm:ss"), fixRow->item.title.toHtmlEscaped(), f.arrive.toString("HH:mm:ss"),
                           diffText(f.diffMs)));
    // Léptetés a fix pontok között: a párbeszéd a választott pontra nyílik újra, és a playlist is odaáll.
    auto *nav = new QHBoxLayout;
    auto *navPrev = new QPushButton(TR("‹ Előző fix pont"));
    navPrev->setObjectName("fixPrev");
    auto *navNext = new QPushButton(TR("Következő fix pont ›"));
    navNext->setObjectName("fixNext");
    navPrev->setEnabled(fixPos > 0);
    navNext->setEnabled(fixPos + 1 < fixes_.size());
    auto *navPos = new QLabel(QStringLiteral("%1 / %2").arg(fixPos + 1).arg(fixes_.size()));
    navPos->setAlignment(Qt::AlignCenter);
    nav->addWidget(navPrev);
    nav->addWidget(navPos, 1);
    nav->addWidget(navNext);
    auto step = [this, dlg](int target) {
        const QRect geo = dlg->geometry();
        QTimer::singleShot(0, this, [this, target, geo] {
            selectRowId(target);
            openFixDialog(target);
            if (fixDialog_) fixDialog_->setGeometry(geo);
        });
    };
    if (fixPos > 0) connect(navPrev, &QPushButton::clicked, dlg, [step, id = fixes_[fixPos - 1].rowId] { step(id); });
    if (fixPos + 1 < fixes_.size()) connect(navNext, &QPushButton::clicked, dlg, [step, id = fixes_[fixPos + 1].rowId] { step(id); });
    v->addLayout(nav);
    v->addWidget(info);
    auto *catRow = new QHBoxLayout;
    auto *cat = new QComboBox;
    for (const Category &c : db_->itemCategories()) cat->addItem(c.label(), c.id);
    cat->setCurrentIndex(std::max(0, cat->findData(defaultFillCategory(f.rowId))));
    auto *allowRemove = new QCheckBox(TR("Elemet ki is vehet (cserélhet)"));
    allowRemove->setChecked(true);
    allowRemove->setToolTip(TR("Az ütemező által betett, még el nem indult zenéket kiveheti, és jobban illő számokat tehet a helyükre"));
    auto *again = new QPushButton(TR("Másik javaslat"));
    again->setToolTip(TR("A mostani elemek nélküli következő legjobb javaslat. A sorrend állandó: ugyanabból a helyzetből mindig ugyanazok a javaslatok jönnek."));
    auto *firstAgain = new QPushButton(TR("Első javaslat"));
    firstAgain->setObjectName("fixFirstPlan");
    firstAgain->setEnabled(false);
    // Nagy túllógás: ami a fix időpontig már nem fér el, egy lépésben „kihagyva” állapotba kerül (visszaállítható).
    const QVector<int> past = f.diffMs < 0 ? rowsPastFix(f.rowId, f.fixedAt) : QVector<int>();
    auto *skipAll = new QPushButton(TR("Kihagyás a fix pontig (%1 elem)").arg(past.size()));
    skipAll->setObjectName("fixSkipAll");
    skipAll->setToolTip(TR("Azok a sorok, amelyek a fix időpontig már nem kezdődnének el, „kihagyva” állapotba kerülnek: a "
                           "listában maradnak, szürkítve, és visszaállíthatók. Ráfektetett elemek, jinglék és kézzel betett "
                           "sorok is, ha a fix pont után kezdődnének."));
    skipAll->setVisible(!past.isEmpty());
    catRow->addWidget(new QLabel(TR("Kitöltés ebből")));
    catRow->addWidget(cat, 1);
    catRow->addWidget(allowRemove);
    catRow->addWidget(again);
    catRow->addWidget(firstAgain);
    v->addLayout(catRow);
    auto *table = new QTableWidget(0, 4);
    table->setHorizontalHeaderLabels({QString(), TR("Cím"), TR("Előadó"), TR("Hossz")});
    table->verticalHeader()->hide();
    table->setSelectionMode(QAbstractItemView::NoSelection);
    table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    table->horizontalHeader()->setStretchLastSection(true);
    table->setColumnWidth(0, 110);
    table->setColumnWidth(1, 300);
    table->setColumnWidth(2, 200);
    makeColumnsResizable(table, QStringLiteral("timing"));
    v->addWidget(table, 1);
    auto *sum = new QLabel;
    sum->setWordWrap(true);
    v->addWidget(sum);
    auto *buttons = new QHBoxLayout;
    auto *apply = new QPushButton(TR("Igazítás"));
    apply->setProperty("accent", true);
    auto *close = new QPushButton(TR("Bezárás"));
    connect(close, &QPushButton::clicked, dlg, &QDialog::close);
    const int rowId = f.rowId;
    auto plan = std::make_shared<AdjustPlan>();
    auto avoid = std::make_shared<QSet<int>>();
    auto refill = [this, table, cat, allowRemove, sum, plan, avoid, apply, rowId, diff = f.diffMs] {
        *plan = planAdjust(rowId, diff, cat->currentData().toInt(), allowRemove->isChecked(), *avoid);
        table->setRowCount(0);
        auto addRow = [table](const QString &what, const QColor &color, const Item &it, qint64 ms) {
            const int t = table->rowCount();
            table->insertRow(t);
            auto *w = new QTableWidgetItem(what);
            w->setForeground(color);
            table->setItem(t, 0, w);
            table->setItem(t, 1, new QTableWidgetItem(it.title));
            table->setItem(t, 2, new QTableWidgetItem(it.artist));
            table->setItem(t, 3, new QTableWidgetItem(mmssText(ms)));
        };
        for (int id : plan->remove)
            if (const Row *r = rowById(id)) addRow(TR("− kimarad"), theme::c("#ffb4ae"), r->item, rowAirMs(*r));
        for (const Item &it : plan->add) {
            addRow(TR("+ bekerül"), theme::c("#9be8b8"), it, it.airMs());
            if (plan->trimMs > 0 && it.id == plan->add.last().id)      // töltelék: ennyi szól belőle
                table->item(table->rowCount() - 1, 3)->setText(mmssText(it.airMs() - plan->trimMs) + QStringLiteral(" / ") + mmssText(it.airMs()));
        }
        if (!plan->changes())
            sum->setText(diff < 0 ? TR("Nincs kivehető szám a fix pont előtt: csak az ütemező által betett, ráfektetés nélküli, "
                                       "legalább másfél perc múlva induló zenét vesz ki, és legfeljebb kettőt. Nagy túllógásnál "
                                       "használd a „Kihagyás a fix pontig” gombot.")
                                  : TR("Nincs jobb megoldás: a hangtárban nincs ide illő elem."));
        else sum->setText(TR("Utána: %1.").arg(diffText(plan->afterMs))
                          + (plan->afterMs < -1500 && db_->setting("fixed_time_policy", "fade") == QLatin1String("fade")
                                 ? TR(" A fix időpontban az éppen szóló elem kiúszik.") : QString()));
        apply->setEnabled(plan->changes());
    };
    connect(cat, &QComboBox::activated, dlg, refill);
    connect(allowRemove, &QCheckBox::toggled, dlg, refill);
    connect(again, &QPushButton::clicked, dlg, [plan, avoid, refill, firstAgain] {
        for (const Item &it : plan->add) avoid->insert(it.id);
        firstAgain->setEnabled(!avoid->isEmpty());
        refill();
    });
    connect(firstAgain, &QPushButton::clicked, dlg, [avoid, refill, firstAgain] {
        avoid->clear();
        firstAgain->setEnabled(false);
        refill();
    });
    // Ha az automatikus igazítás ki van kapcsolva: innen egy lépésben bekapcsolható.
    QCheckBox *autoOn = nullptr;
    if (db_->setting("fix_adjust", "manual") == QLatin1String("manual")) {
        autoOn = new QCheckBox(TR("Ezután magától igazítson (Automata módban, a fix pont előtt legfeljebb 30 perccel)"));
        autoOn->setObjectName("fixAutoOn");
        autoOn->setToolTip(TR("Bekapcsolja: Ütemező → Fix pontok igazítása, és a „Hiány esetén egy dallal kitölti” beállítást. "
                              "A „kivehet (cserélhet)” jelölés szerint a túllógást is javítja."));
        buttons->addWidget(autoOn);
    }
    connect(apply, &QPushButton::clicked, dlg, [this, dlg, plan, rowId, autoOn, allowRemove] {
        if (autoOn && autoOn->isChecked()) {
            db_->setSetting("fix_adjust", allowRemove->isChecked() ? "both" : "fill");
            db_->setSetting("fix_gap_fill", "1");
            if (schedPage_) schedPage_->refreshFixSettings();
            updateFixBar();
        }
        if (!plan->changes() || indexOfRow(rowId) < 0) return;
        {
            PlaylistUndo undo(this, TR("igazítás a fix ponthoz"));
            applyAdjust(rowId, *plan);
        }
        say(TR("Igazítva a fix ponthoz. Visszavonás: %1").arg(undoAction_ ? undoAction_->shortcut().toString(QKeySequence::NativeText) : QString()), 6000);
        dlg->close();
    });
    connect(skipAll, &QPushButton::clicked, dlg, [this, dlg, rowId, fixedAt = f.fixedAt] {
        if (indexOfRow(rowId) < 0) return;
        AdjustPlan p;
        p.remove = rowsPastFix(rowId, fixedAt);
        if (p.remove.isEmpty()) return;
        PlaylistUndo undo(this, TR("kihagyás a fix pontig"));
        applyAdjust(rowId, p);
        say(TR("%1 elem kihagyva a fix pontig; a listában maradnak, visszaállíthatók.").arg(p.remove.size()), 8000);
        dlg->close();
    });
    buttons->addStretch(1);
    buttons->addWidget(skipAll);
    buttons->addWidget(apply);
    buttons->addWidget(close);
    v->addLayout(buttons);
    refill();
    fixDialog_ = dlg;
    dlg->show();
}

QString MainWindow::fixDebug() const
{
    QStringList out;
    for (const FixInfo &f : fixes_) {
        const Row *r = const_cast<MainWindow *>(this)->rowById(f.rowId);
        out << QStringLiteral("%1 %2 érkezés %3 eltérés %4%5%6").arg(f.fixedAt.toString("HH:mm:ss"), r ? r->item.title : QString(),
                                                                  f.arrive.toString("HH:mm:ss"), f.diffMs >= 0 ? "−" : "+",
                                                                  mmssText(f.diffMs),
                                                                  f.soft ? QStringLiteral(" soft−%1/+%2%3").arg(f.softEarlyMs >= kSoftAnyMs ? 99 : f.softEarlyMs / 60000).arg(f.softMs / 60000).arg(f.inWindow() ? " ablakban" : "")
                                                                               : QString());
    }
    return out.join(QStringLiteral(" | "));
}

// ---- HARD pontok be- és kikapcsolása időrend szerint („Hard Time ON / OFF”)
// Kikapcsolt időszakban a HARD (és az általános szabály szerint pontos) fix elem egyszerűen a sorára szól: nem szakít meg
// semmit, és a program nem igazít hozzá. A soft pontokra és az időzített eseményekre nem vonatkozik.

void MainWindow::loadHardTime()
{
    hardEvents_.clear();
    hardSig_ = db_->setting(QStringLiteral("hard_time_events")) + db_->setting(QStringLiteral("hard_time_manual"));
    for (const QJsonValue &v : QJsonDocument::fromJson(db_->setting(QStringLiteral("hard_time_events")).toUtf8()).array()) {
        const QJsonObject o = v.toObject();
        hardEvents_.push_back({o.value("t").toInt(), o.value("days").toInt(), o.value("on").toBool()});
    }
    const QStringList m = db_->setting(QStringLiteral("hard_time_manual")).split(QLatin1Char(':'));   // „0:Unix idő” vagy „1:Unix idő”
    hardManual_ = m.size() == 2 ? m[0].toInt() : -1;
    hardManualAt_ = m.size() == 2 ? m[1].toLongLong() : 0;
}

bool MainWindow::hardActiveAt(const QDateTime &t) const
{
    qint64 last = 0;
    bool on = true;
    for (int back = 0; back <= 7 && !last; ++back) {
        const QDate d = t.date().addDays(-back);
        for (const HardEvent &e : hardEvents_) {
            if (!(e.days & (1 << (d.dayOfWeek() - 1)))) continue;
            const QDateTime at = eter::at(d, QTime(0, 0).addSecs(e.timeS));
            if (at > t || at.toSecsSinceEpoch() < last) continue;
            last = at.toSecsSinceEpoch();
            on = e.on;
        }
    }
    // A kézi kapcsolás a következő időzített váltásig él.
    if (hardManual_ >= 0 && t.toSecsSinceEpoch() >= hardManualAt_ && hardManualAt_ >= last) on = hardManual_ == 1;
    return on;
}

void MainWindow::applyHardTime(Row &r) const
{
    if (!r.fixedRaw.isValid()) return;
    r.fixedAt = r.timed || r.programId || r.trans.fixedMode == QLatin1String("soft") || hardActiveAt(r.fixedRaw) ? r.fixedRaw : QDateTime();
}

void MainWindow::hardTimeChanged()
{
    loadHardTime();
    int off = 0;
    for (Row &r : rows_) {
        if (r.state != Row::Pending && r.state != Row::Cued) continue;
        applyHardTime(r);
        if (r.fixedRaw.isValid() && !r.fixedAt.isValid()) ++off;
    }
    autoFixed_.clear();
    if (hardAction_) {
        const QSignalBlocker b(hardAction_);
        hardAction_->setChecked(hardActiveAt(eter::now()));
    }
    updateStartTimes();
    refreshTable();
    remoteDaysSoon();
    if (plPage_) plPage_->dayDataChanged();
    say(off ? TR("HARD pontok: %1 fix idejű elem most nem pontos időben, hanem a sorára szól.").arg(off) : TR("HARD pontok: mind a pontos idejében szól."), 8000);
}

void MainWindow::setHardTimeManual(bool on)
{
    db_->setSetting(QStringLiteral("hard_time_manual"), QStringLiteral("%1:%2").arg(on ? 1 : 0).arg(eter::now().toSecsSinceEpoch()));
    elog::info(QStringLiteral("Pontos idő"), on ? TR("A HARD pontok bekapcsolva.") : TR("A HARD pontok kikapcsolva."));
    hardTimeChanged();
}

void MainWindow::openHardTimeDialog()
{
    QDialog dlg(this);
    dlg.setObjectName("hardTimeDialog");
    dlg.setWindowTitle(TR("HARD pontok be- és kikapcsolása"));
    dlg.resize(620, 360);
    auto *v = new QVBoxLayout(&dlg);
    auto *info = new QLabel(TR("A megadott időponttól a következő váltásig érvényes. Kikapcsolva a HARD fix elem a sorára szól: nem szakítja meg az előtte "
                               "szólót, és a program nem igazít hozzá. A soft pontokra és az Időzítések elemeire nem vonatkozik."));
    info->setWordWrap(true);
    v->addWidget(info);
    auto *table = new QTableWidget(0, 9);
    QStringList head{TR("Időpont"), TR("Váltás")};
    for (int d = 1; d <= 7; ++d) head << QLocale().dayName(d, QLocale::ShortFormat);
    table->setHorizontalHeaderLabels(head);
    table->verticalHeader()->hide();
    table->setSelectionBehavior(QAbstractItemView::SelectRows);
    for (int c = 2; c < 9; ++c) table->setColumnWidth(c, 46);
    table->setColumnWidth(0, 100);
    table->setColumnWidth(1, 130);
    v->addWidget(table, 1);
    auto addRow = [table](const HardEvent &e) {
        const int r = table->rowCount();
        table->insertRow(r);
        auto *time = new QTimeEdit(QTime(0, 0).addSecs(e.timeS));
        time->setDisplayFormat(QStringLiteral("HH:mm:ss"));
        table->setCellWidget(r, 0, time);
        auto *onOff = new QComboBox;
        onOff->addItem(TR("HARD be"), true);
        onOff->addItem(TR("HARD ki"), false);
        onOff->setCurrentIndex(e.on ? 0 : 1);
        table->setCellWidget(r, 1, onOff);
        for (int d = 0; d < 7; ++d) {
            auto *it = new QTableWidgetItem;
            it->setFlags(Qt::ItemIsEnabled | Qt::ItemIsUserCheckable | Qt::ItemIsSelectable);
            it->setCheckState(e.days & (1 << d) ? Qt::Checked : Qt::Unchecked);
            table->setItem(r, 2 + d, it);
        }
    };
    for (const HardEvent &e : std::as_const(hardEvents_)) addRow(e);
    auto *buttons = new QHBoxLayout;
    auto *add = new QPushButton(TR("Új váltás"));
    auto *del = new QPushButton(TR("Törlés"));
    auto *ok = new QPushButton(TR("Mentés"));
    ok->setProperty("accent", true);
    auto *cancel = new QPushButton(TR("Mégse"));
    buttons->addWidget(add);
    buttons->addWidget(del);
    buttons->addStretch(1);
    buttons->addWidget(ok);
    buttons->addWidget(cancel);
    v->addLayout(buttons);
    connect(add, &QPushButton::clicked, &dlg, [addRow, table] { addRow({table->rowCount() % 2 ? 6 * 3600 : 22 * 3600, 127, table->rowCount() % 2 == 1}); });
    connect(del, &QPushButton::clicked, &dlg, [table] { if (table->currentRow() >= 0) table->removeRow(table->currentRow()); });
    connect(cancel, &QPushButton::clicked, &dlg, &QDialog::reject);
    connect(ok, &QPushButton::clicked, &dlg, &QDialog::accept);
    if (dlg.exec() != QDialog::Accepted) return;
    QJsonArray a;
    for (int r = 0; r < table->rowCount(); ++r) {
        int days = 0;
        for (int d = 0; d < 7; ++d)
            if (table->item(r, 2 + d)->checkState() == Qt::Checked) days |= 1 << d;
        if (!days) continue;
        a.append(QJsonObject{{"t", QTime(0, 0).secsTo(qobject_cast<QTimeEdit *>(table->cellWidget(r, 0))->time())}, {"days", days},
                             {"on", qobject_cast<QComboBox *>(table->cellWidget(r, 1))->currentData().toBool()}});
    }
    db_->setSetting(QStringLiteral("hard_time_events"), QString::fromUtf8(QJsonDocument(a).toJson(QJsonDocument::Compact)));
    hardTimeChanged();
}

// A playlistben az előző vagy a következő fix pontra áll (a kijelölt sorhoz képest).
void MainWindow::jumpFix(int dir)
{
    if (fixes_.isEmpty()) {
        say(TR("Nincs fix pont a playlistben."), 4000);
        return;
    }
    const int cur = indexOfRow(selectedRowId());
    int target = -1;
    for (const FixInfo &f : std::as_const(fixes_)) {
        const int i = indexOfRow(f.rowId);
        if (dir > 0 && i > cur) { target = i; break; }
        if (dir < 0 && i < cur) target = i;
    }
    if (target < 0) {
        say(dir > 0 ? TR("Nincs több fix pont.") : TR("Nincs korábbi fix pont."), 4000);
        return;
    }
    selectRowId(rows_[target].id);
    for (const FixInfo &f : std::as_const(fixes_))
        if (f.rowId == rows_[target].id) say(QStringLiteral("%1 · %2 · %3").arg(f.fixedAt.toString(QStringLiteral("HH:mm:ss")), rows_[target].item.title, diffText(f.diffMs)), 6000);
}

// Biztonságos csere: az eredeti a helyén marad kihagyva („parkolva”), az új elem a helyére áll, a fix idejével, az
// átmenetével és a jegyzetével. Egy tranzakció, egy lépésben visszavonható.
bool MainWindow::swapRow(int rowId, int itemId)
{
    const int i = indexOfRow(rowId);
    if (i < 0 || itemId <= 0 || rows_[i].state != Row::Pending || rows_[i].parked) return false;
    LockGate gate(this, {rowId}, -1, 0, TR("„%1” cseréje").arg(rows_[i].item.title));
    if (!gate) return true;                                  // a kezelő meggondolta magát: nem hiba
    {
        PlaylistUndo undo(this, TR("csere"));
        Database::Batch batch(db_);
        setRowAdjust(rows_[i], ClockTrans::NoAdjust);
        const Row old = rows_[i];
        int fixedS = -1;
        if (old.fixedRaw.isValid()) {
            fixedS = int(eter::keyStart(old.playlistKey).secsTo(old.fixedRaw));
        }
        const Entry e = db_->addEntry(old.playlistId, itemId, old.scheduled ? QStringLiteral("scheduler") : QStringLiteral("manual"), fixedS, old.groupId, old.groupName);
        if (!e.id) return false;
        if (!old.trans.isPlain()) db_->setEntryTrans(e.id, old.trans);
        if (!old.note.isEmpty()) {
            db_->setEntryNote(e.id, old.note);
            db_->setEntryNote(old.id, QString());
            rows_[i].note.clear();
        }
        if (old.overlay) db_->setEntryOverlay(e.id, true, old.overlayOffsetMs, old.overlayDuckDb);
        if (old.timed) timedEntries_.insert(e.id, old.timed);
        Row row = makeRow(e);
        row.trans = old.trans;
        row.note = old.note;
        row.overlay = old.overlay;
        row.overlayOffsetMs = old.overlayOffsetMs;
        row.overlayDuckDb = old.overlayDuckDb;
        applyHardTime(row);
        rows_[i].parked = true;
        db_->setEntryParked(old.id, true);
        rows_.insert(i, row);
        if (old.timed) saveTimedEntries();
        persistOrder();
        say(TR("„%1” helyett „%2” szól; az eredeti kihagyva a listában maradt.").arg(old.item.title, row.item.title), 8000);
    }
    reconcile();
    refreshTable();
    return true;
}

// ---- Óra másolása, beillesztése, törlése (Playlist szerkesztő → Generált napok)
int MainWindow::copyHour(int playlistId)
{
    hourClip_.clear();
    // Kampány reklámja nem másolódik: a teljesítés számolása és a kampány rácsa szerint a reklámtervező teszi be.
    QSet<int> ads;
    for (const Row &r : std::as_const(rows_))
        if (r.groupId && r.item.kind == QLatin1String("ad")) ads.insert(r.groupId);
    for (const Row &r : std::as_const(rows_)) {
        if (r.playlistId != playlistId || (!r.live() && r.state != Row::Playing)) continue;
        if (r.timed || r.programId || (r.groupId && ads.contains(r.groupId))) continue;
        UndoRow u;
        u.itemId = ownItem(r);
        u.groupId = r.groupId;
        u.groupName = r.groupName;
        if (r.fixedRaw.isValid()) {
            u.fixedStartS = int(eter::keyStart(r.playlistKey).secsTo(r.fixedRaw));
        }
        u.overlay = r.overlay;
        u.overlayOffsetMs = r.overlayOffsetMs;
        u.overlayDuckDb = r.overlayDuckDb;
        u.note = r.note;
        u.trans = r.trans.withoutAdjust();
        u.scheduled = r.scheduled;
        u.rot = r.rot;
        hourClip_.push_back(u);
    }
    return int(hourClip_.size());
}

int MainWindow::clearHour(int playlistId)
{
    QVector<int> ids;
    for (const Row &r : std::as_const(rows_))
        if (r.playlistId == playlistId && r.state == Row::Pending && !r.programId) ids << r.id;
    if (ids.isEmpty()) return 0;
    LockGate gate(this, ids, -1, playlistId, TR("óra törlése"));
    if (!gate) return -1;
    PlaylistUndo undo(this, TR("óra törlése"));
    Database::Batch batch(db_);
    autoRemoving_ = true;                     // nem „kézzel kivett szám”: a kitöltés később választhatja
    removeRows(ids);
    autoRemoving_ = false;
    return int(ids.size());
}

int MainWindow::pasteHour(int playlistId, bool replace)
{
    if (hourClip_.isEmpty()) return 0;
    LockGate gate(this, {}, -1, playlistId, TR("óra beillesztése"));
    if (!gate) return -1;
    PlaylistUndo undo(this, TR("óra beillesztése"));
    Database::Batch batch(db_);
    if (replace) clearHour(playlistId);
    const int key = db_->playlistKeyOf(playlistId);
    int at = int(rows_.size());
    while (at > 0 && rows_[at - 1].playlistKey > key) --at;
    at = std::max(at, firstMovable());
    QHash<int, int> groups;
    int n = 0;
    for (const UndoRow &u : std::as_const(hourClip_)) {
        if (!db_->item(u.itemId).id) continue;
        int gid = 0;
        if (u.groupId) {
            if (!groups.contains(u.groupId)) groups.insert(u.groupId, db_->nextGroupId());
            gid = groups.value(u.groupId);
        }
        const Entry e = db_->addEntry(playlistId, u.itemId, u.scheduled ? QStringLiteral("scheduler") : QStringLiteral("manual"), u.fixedStartS, gid, u.groupName);
        if (!e.id) continue;
        if (u.overlay) db_->setEntryOverlay(e.id, true, u.overlayOffsetMs, u.overlayDuckDb);
        if (!u.trans.isPlain()) db_->setEntryTrans(e.id, u.trans);
        if (!u.note.isEmpty()) db_->setEntryNote(e.id, u.note);
        Row row = makeRow(e);
        if (!u.rot && row.rot) setRowItem(row, row.item, 0);
        row.overlay = u.overlay;
        row.overlayOffsetMs = u.overlayOffsetMs;
        row.overlayDuckDb = u.overlayDuckDb;
        row.trans = u.trans;
        row.note = u.note;
        applyHardTime(row);
        rows_.insert(at++, row);
        ++n;
    }
    // Kész órának számít: az automatikus generálás ne tegyen mellé egy másik órát.
    if (n && !db_->playlistGenerated(playlistId))
        db_->markGenerated(playlistId, db_->clockAt(eter::keyStart(key)));
    persistOrder();
    reconcile();
    refreshTable();
    return n;
}

void MainWindow::log121Test(const QString &dir, const QStringList &files)
{
    auto p = [](const QString &t) { std::printf("%s\n", qPrintable(t)); std::fflush(stdout); };
    auto wait = [](int ms) { QEventLoop l; QTimer::singleShot(ms, &l, &QEventLoop::quit); l.exec(); };
    const QDate tomorrow = eter::now().date().addDays(1);
    const int music = db_->addCategory(QStringLiteral("T-Zene"), QStringLiteral("music"), QStringLiteral("#5cb0ff"));
    const int jing = db_->addCategory(QStringLiteral("T-Promó"), QStringLiteral("jingle"), QStringLiteral("#f5a524"));
    QVector<int> ms, js;
    for (int i = 0; i < 30; ++i) {
        Item it;
        it.categoryId = i < 24 ? music : jing;
        it.path = dir + QStringLiteral("/f%1.wav").arg(i);
        QFile::copy(files.value(0), it.path);
        it.title = (i < 24 ? QStringLiteral("Dal %1") : QStringLiteral("Promó %1")).arg(i);
        it.artist = QStringLiteral("Előadó %1").arg(i);
        it.durationMs = i < 24 ? 180000 + i * 3700 : 15000;
        const int id = db_->addItem(it);
        (i < 24 ? ms : js) << id;
    }
    db_->notifyItemsChanged();
    // Óraséma: négy zene, három promó egymás után, zene.
    auto dump = [&](int hour) {
        QStringList out;
        for (const Row &r : rows_)
            if (r.playlistKey == tomorrow.toString("yyyyMMdd").toInt() * 100 + hour)
                out << r.item.title + (r.parked ? "[parkolt]" : r.state == Row::Skipped ? "[kihagyva]" : "") + (r.fixedAt.isValid() ? r.fixedAt.toString("'@'HH:mm") : r.fixedRaw.isValid() ? "@KI" : "");
        return QStringLiteral("%1 óra (%2): ").arg(hour).arg(out.size()) + out.join(QStringLiteral(", "));
    };
    const int p10 = db_->playlistFor(tomorrow, 10), p12 = db_->playlistFor(tomorrow, 12);
    auto add = [&](int pl, int item, int fixed) {
        const Entry e = db_->addEntry(pl, item, QStringLiteral("scheduler"), fixed);
        return e.id;
    };
    add(p10, ms[0], 0); add(p10, ms[1], -1); add(p10, js[0], -1); const int fix30 = add(p10, ms[2], 1800); add(p10, ms[1], -1);
    syncRowsFromDb(); reconcile(); updateStartTimes(); refreshTable();
    p(QStringLiteral("kiinduló ") + dump(10));
    plPage_->showDay(tomorrow);
    p(QStringLiteral("ismétlődés: %1").arg(plPage_->duplicatesForTest()));
    plPage_->dayHourForTest(QStringLiteral("copy"), 10);
    plPage_->dayHourForTest(QStringLiteral("paste"), 12);
    p(QStringLiteral("beillesztve ") + dump(12) + QStringLiteral("; generált: %1").arg(db_->playlistGenerated(p12)));
    plPage_->dayHourForTest(QStringLiteral("replace"), 12);
    p(QStringLiteral("cserélve ") + dump(12));
    showPage(3); wait(400); grab().save(dir + "/nap.png");
    plPage_->dayHourForTest(QStringLiteral("clear"), 12);
    p(QStringLiteral("törölve ") + dump(12));
    undoPlaylist();
    p(QStringLiteral("visszavonva ") + dump(12));
    // HARD ki holnap 9-től 11-ig
    db_->setSetting("hard_time_events", QString::fromUtf8(QJsonDocument(QJsonArray{QJsonObject{{"t", 9 * 3600}, {"days", 127}, {"on", false}}, QJsonObject{{"t", 11 * 3600}, {"days", 127}, {"on", true}}}).toJson(QJsonDocument::Compact)));
    hardTimeChanged();
    p(QStringLiteral("HARD ki 9–11: ") + dump(10) + " | " + dump(12) + QStringLiteral(" | fix pont: %1").arg(fixes_.size()));
    showPage(0); wait(300); grab().save(dir + "/hardki.png");
    db_->setSetting("hard_time_events", ""); hardTimeChanged();
    p(QStringLiteral("HARD vissza: ") + dump(10) + QStringLiteral(" | fix pont: %1").arg(fixes_.size()));
    // léptetés
    selectRowId(rows_.first().id); QStringList at;
    for (int k = 0; k < 3; ++k) { jumpFix(1); const Row *r = rowById(selectedRowId()); at << (r ? r->fixedRaw.toString("HH:mm") : QString("?")); }
    jumpFix(-1); { const Row *r = rowById(selectedRowId()); at << (r ? r->fixedRaw.toString("HH:mm") : QString("?")); }
    p(QStringLiteral("léptetés: ") + at.join(' '));
    openFixDialog(fix30); wait(300);
    if (fixDialog_) { fixDialog_->grab().save(dir + "/fix.png"); fixDialog_->close(); }
    // ismételhető javaslat és visszavonás
    auto planText = [&] {
        const FixInfo *f = nullptr;
        for (const FixInfo &x : fixes_) if (x.rowId == fix30) f = &x;
        if (!f) return QStringLiteral("nincs");
        QStringList t;
        for (const Item &it : planAdjust(fix30, f->diffMs, music, true).add) t << it.title;
        return diffText(f->diffMs) + " → " + t.join('+');
    };
    const QString a = planText(), b = planText(), c = planText();
    p(QStringLiteral("javaslat háromszor: %1 | egyezik: %2").arg(a).arg(a == b && b == c));
    {
        AdjustPlan pl; pl.remove << rows_[1].id; pl.add << db_->item(ms[9]);
        const QString before = dump(10);
        { PlaylistUndo u(this, "igazítás"); applyAdjust(fix30, pl); }
        const QString mid = dump(10);
        undoPlaylist();
        p(QStringLiteral("igazítás: %1\n  visszavonva: %2 | azonos: %3").arg(mid, dump(10)).arg(before == dump(10)));
    }
    // csere
    swapRow(fix30, ms[20]);
    p(QStringLiteral("csere: ") + dump(10));
    undoPlaylist();
    p(QStringLiteral("csere vissza: ") + dump(10));
    // ütemező: lejárat és halmozódás
    for (int i = 0; i < 20; ++i) db_->setItemValidity(ms[i], 0, Item::dayKey(eter::now().date()));
    Clock ck; ck.name = QStringLiteral("T"); ck.id = db_->addClock(ck.name, QStringLiteral("#5cb0ff"));
    QVector<ClockSlot> sl;
    for (int k = 0; k < 6; ++k) { ClockSlot s; s.type = "category"; s.categoryId = k >= 1 && k <= 4 ? jing : music; s.kind = k >= 1 && k <= 4 ? "jingle" : "music"; s.count = 1; sl << s; }
    { ClockSlot s; s.type = "item"; s.itemId = ms[0]; sl << s; }
    for (ClockSlot &s : sl) { s.clockId = ck.id; db_->addSlot(s); }
    for (int d = 0; d < 7; ++d) for (int h = 0; h < 24; ++h) db_->setGrid(d, h, ck.id);
    for (int rule : {0, 2}) {
        db_->setSetting("rule_jingle_max", QString::number(rule));
        const GenerateResult g = scheduler_.generateHours({eter::at(tomorrow, QTime(15, 0))}, eter::now(), true);
        syncRowsFromDb();
        p(QStringLiteral("jingle legfeljebb %1: ").arg(rule) + dump(15) + QStringLiteral(" | halmozódás %1, lejárt %2").arg(g.crowded).arg(g.expired));
    }
    // múlt
    db_->setSetting("teszt", "1");
    const qint64 y = eter::at(tomorrow.addDays(-2), QTime(8, 0)).toSecsSinceEpoch();
    QSqlQuery q;
    for (int k = 0; k < 5; ++k)
        q.exec(QStringLiteral("INSERT INTO play_log (started_at, ended_at, item_id, kind, title, artist, player, mode, end_reason) VALUES (%1, %2, %3, 'music', 'Múlt %4', 'X', 1, 'auto', 'finished')").arg(y + k * 200).arg(y + k * 200 + 195).arg(ms[k]).arg(k));
    plPage_->goToDayForTest(tomorrow.addDays(-2));
    showPage(3); wait(400); grab().save(dir + "/mult.png");
    p(QStringLiteral("tegnap:\n  ") + plPage_->dayLinesForTest().join(QStringLiteral("\n  ")));
}

void MainWindow::sys122Test(const QString &dir, const QStringList &files)
{
    auto p = [](const QString &t) { std::printf("%s\n", qPrintable(t)); std::fflush(stdout); };
    auto wait = [](int ms) { QEventLoop l; QTimer::singleShot(ms, &l, &QEventLoop::quit); l.exec(); };
    p(QStringLiteral("frissítési jelentés:\n") + db_->lastMigrationReport());
    // Külön előhallgatás
    QStringList devs = deviceNames();
    p(QStringLiteral("kimenetek: ") + devs.join(QStringLiteral(" | ")) + QStringLiteral("; közös az adással: %1").arg(previewShared()));
    if (!devs.isEmpty()) {
        changeRoute(eter::Engine::Pfl, devs.first());
        for (int preset : {0, 4}) {
            setPreviewPreset(preset);
            QString err; std::string e2;
            eter::Source &src = engine_.source(eter::Engine::Pfl);
            src.load(files.value(0).toStdString(), &e2);
            src.play();
            wait(6000);
            const auto m = engine_.outputProcMeters(devs.first().toStdString());
            const auto a = engine_.outputProcMeters(std::string());
            p(QStringLiteral("előhallgatás készlet %1: közös=%2 feldolgoz=%3 LUFS=%4 erősítés=%5; adás kimenete feldolgoz=%6").arg(preset).arg(previewShared()).arg(m.active).arg(m.lufs).arg(m.gainDb).arg(a.active));
            src.stop();
        }
    }
    // Stream: nem létező szerver, 1 mp, egyre ritkábban, legfeljebb 3 próba; értesítés 2 mp után; webhook a helyi szerverre
    QVector<Webhooks::Hook> hooks;
    for (auto ev : {Webhooks::StreamDown, Webhooks::StreamUp}) {
        Webhooks::Hook h = Webhooks::newHook(ev);
        h.url = QStringLiteral("http://127.0.0.1:8799/hook");
        h.bodyType = Webhooks::Text;
        h.body = QStringLiteral("%event% | %stream% | %reason%");
        hooks << h;
    }
    webhooks_->setHooks(hooks);
    streams_->setNotifySec(2);
    stream::Encoder *enc = streams_->add();
    stream::Config c = enc->config();
    c.name = QStringLiteral("Próba"); c.host = QStringLiteral("127.0.0.1"); c.port = 8798; c.retrySec = 1; c.retryGrow = true; c.retryMax = 3;
    streams_->update(c);
    connect(streams_, &StreamManager::encoderDown, this, [p](const QString &n, const QString &r) { p(QStringLiteral("KIESETT: %1 – %2").arg(n, r)); });
    connect(streams_, &StreamManager::encoderUp, this, [p](const QString &n) { p(QStringLiteral("ÚJRA AD: %1").arg(n)); });
    enc->start();
    wait(12000);
    p(QStringLiteral("állapot: %1; napló:\n  ").arg(stream::stateLabel(enc->state())) + enc->events().join(QStringLiteral("\n  ")));
    for (const Webhooks::LogEntry &e : webhooks_->log()) p(QStringLiteral("webhook: %1 %2 %3 ok=%4").arg(e.name, e.what, e.result).arg(e.ok));
    if (auto *sp = findChild<StreamPage *>()) sp->selectEncoder(c.id);
    showStreamPage(); resize(1400, 1100); wait(500); grab().save(dir + QStringLiteral("/stream.png"));
}

// Fejlesztéshez (ETER_DST_TEST: a hangfájlok mappája; ETER_DST_SPRING, ETER_DST_RULES, ETER_DST_TZ, ETER_DST_SHOT): az átállítás éjszakája.
void MainWindow::dstTest(const QString &dir)
{
    auto p = [](const QString &t) { std::printf("%s\n", qPrintable(t)); std::fflush(stdout); };
    auto wait = [](int ms) { QEventLoop l; QTimer::singleShot(ms, &l, &QEventLoop::quit); l.exec(); };
    const bool spring = qEnvironmentVariableIsSet("ETER_DST_SPRING");
    db_->setSetting("station_tz", qEnvironmentVariable("ETER_DST_TZ", QStringLiteral("Europe/Budapest")));
    db_->setSetting("dst_rules", qEnvironmentVariable("ETER_DST_RULES"));
    db_->applyStationTime();
    const QDate d = spring ? QDate(2027, 3, 28) : QDate(2027, 10, 31);
    auto jump = [&](const QDateTime &t) { eter::setClockOffsetMs(t.toMSecsSinceEpoch() - QDateTime::currentMSecsSinceEpoch()); updateClock(); };
    jump(eter::at(d, QTime(0, 40)));
    stationTimeChanged();
    const int music = db_->addCategory(QStringLiteral("Zene"), "music", "#5cb0ff"), news = db_->addCategory(QStringLiteral("Hírek"), "news", "#ff0000"),
              ad = db_->addCategory(QStringLiteral("Spot"), "ad", "#00ff00");
    auto add = [&](int cat, const QString &title, const QString &file, qint64 ms) {
        Item it;
        it.categoryId = cat; it.path = dir + file; it.title = title; it.artist = title; it.durationMs = ms;
        return db_->addItem(it);
    };
    for (int i = 0; i < 60; ++i) add(music, QStringLiteral("Szám %1").arg(i), QStringLiteral("/s%1.wav").arg(i % 6 + 1), 200000);
    const int n = add(news, QStringLiteral("HÍREK"), QStringLiteral("/h1.wav"), 20000), a = add(ad, QStringLiteral("SPOT"), QStringLiteral("/h2.wav"), 20000);
    const int ev = add(news, QStringLiteral("ESEMÉNY"), QStringLiteral("/h3.wav"), 20000), ev2 = add(news, QStringLiteral("ESEMÉNY2"), QStringLiteral("/h4.wav"), 20000);
    const int clock = db_->addClock(QStringLiteral("Óra"), "#f5a524");
    ClockSlot s;
    s.clockId = clock; s.type = "item"; s.itemId = n; s.fixedOffsetS = 0;
    db_->addSlot(s);
    s = {}; s.clockId = clock; s.type = "fill"; s.categoryId = music;
    db_->addSlot(s);
    for (int w = 0; w < 7; ++w) for (int h = 0; h < 24; ++h) db_->setGrid(w, h, clock);
    QHash<int, QVector<int>> places;
    for (int h = 0; h < 24; ++h) places[h] = {20, 40};
    db_->setAdPlaces(0, places);
    AdCampaign c;
    c.name = QStringLiteral("K"); c.client = QStringLiteral("C"); c.startDate = d.addDays(-2); c.endDate = d.addDays(2); c.spots = {a};
    for (int h = 1; h < 5; ++h) c.set(6, h, h == 2 ? 2 : 1);
    db_->saveAdCampaign(c);
    for (int k : {ev, ev2}) {
        TimedEvent e;
        e.weekdays = 0x7f; e.itemId = k; e.timeS = 9000 + (k == ev2 ? 600 : 0); e.action = QStringLiteral("next");
        db_->saveTimedEvent(e);
    }
    events_ = db_->timedEvents();
    db_->setSetting("generate_ahead_hours", "6");
    db_->setSetting("artist_separation_min", "0");
    db_->setSetting("title_separation_min", "0");
    db_->notifyItemsChanged();
    p(QStringLiteral("most: %1 | zóna %2 | eltér a géptől %3").arg(eter::iso(eter::now()), QString::fromLatin1(eter::effectiveZone())).arg(eter::differsFromComputer(eter::now())));
    for (const TimedEvent &e : std::as_const(events_)) {
        QStringList l;
        QDateTime t = eter::now();
        for (int i = 0; i < 3; ++i) { t = TimedEventsPage::nextOccurrence(e, t); l << TimedEventsPage::occurrenceText(e, t, QStringLiteral("MM-dd HH:mm")); }
        p(QStringLiteral("%1: %2").arg(e.label, l.join(QStringLiteral(" | "))));
    }
    const GenerateResult g = scheduler_.generate(eter::now(), 6, true);
    syncRowsFromDb(); reconcile(); refreshTable(); updateStartTimes();
    p(QStringLiteral("generálva: %1 óra, %2 elem, %3 reklámblokk").arg(g.hours).arg(g.entries).arg(g.adBlocks));
    auto hours = [&] {
        QMap<int, QVector<const Row *>> m;
        for (const Row &r : std::as_const(rows_)) if (r.state == Row::Pending || r.state == Row::Cued || r.state == Row::Playing) m[r.playlistKey] << &r;
        for (auto it = m.cbegin(); it != m.cend(); ++it) {
            int ads = 0, nw = 0, evs = 0; qint64 ms = 0;
            for (const Row *r : *it) { ads += r->item.id == a; nw += r->item.id == n; evs += r->item.id == ev || r->item.id == ev2; ms += r->item.airMs(); }
            const QDateTime at = plannedStart_.value(it->first()->id);
            p(QStringLiteral("  %1 (%2): %3 elem, %4 perc, hírek %5, spot %6, esemény %7, kezdés %8").arg(eter::keyHourName(it.key())).arg(it.key()).arg(it->size()).arg(ms / 60000).arg(nw).arg(ads).arg(evs)
                  .arg(at.toString("HH:mm:ss") + eter::foldMark(at)));
        }
    };
    hours();
    if (const QString shot = qEnvironmentVariable("ETER_DST_SHOT"); !shot.isEmpty()) {
        jump(spring ? eter::at(d, QTime(0, 41)) : eter::at(d, QTime(2, 41, 17)));
        showPage(3);
        for (auto *b : plPage_->findChildren<QAbstractButton *>()) if (b->text() == TR("Generált napok")) b->click();
        plPage_->goToDayForTest(d);
        wait(600);
        grab().save(shot + QStringLiteral("-nap.png"));
        showPage(4);
        wait(300);
        grab().save(shot + QStringLiteral("-idozites.png"));
        return;
    }
    // Lejátszás az átállításon át, Automata módban.
    auto onAir = [&] {
        QStringList l;
        for (const Row &r : std::as_const(rows_)) if (r.state == Row::Playing) l << QStringLiteral("%1 [%2]").arg(r.item.title, eter::keyHourName(r.playlistKey));
        const QDateTime t = eter::now();
        p(QStringLiteral("%1%2  szól: %3  | %4 | %5").arg(t.toString("HH:mm:ss"), eter::foldMark(t), l.join(QStringLiteral(", ")), clockNote_->text(), shiftStatus_->isHidden() ? QString() : shiftStatus_->text()));
    };
    setModeKind(2);
    next();
    wait(1200);
    onAir();
    QVector<QDateTime> stops{eter::at(d, QTime(1, 59, 57))};
    if (spring) stops << eter::at(d, QTime(3, 59, 57));
    else stops << eter::at(d, QTime(2, 29, 57)) << eter::at(d, QTime(2, 59, 57)) << eter::at(d, QTime(2, 29, 57), true) << eter::at(d, QTime(2, 59, 57), true);
    for (const QDateTime &t : std::as_const(stops)) {
        // Mintha addig rendben lement volna minden: a korábbi órák sorai lejátszva.
        for (const Entry &e : db_->pendingEntries())
            if (e.playlistKey <= eter::keyOf(t)) db_->setEntryStatus(e.id, QStringLiteral("played"));
        syncRowsFromDb();
        reconcile();
        jump(t);
        for (int k = 0; k < 4; ++k) { tick(); autoGenerate(); wait(500); }
        onAir();
        wait(4500);
        onAir();
        if (spring && t.time().hour() == 1) for (int k = 0; k < 16; ++k) { wait(5000); onAir(); p(QStringLiteral("      ") + playersForTest()); if (k == 3 || k == 8 || k == 0) for (const Row &r : std::as_const(rows_)) if (r.item.kind != QLatin1String("music")) p(QStringLiteral("        #%1 %2 k%3 st%4 fix %5").arg(r.id).arg(r.item.title).arg(r.playlistKey).arg(int(r.state)).arg(r.fixedAt.toString("HH:mm"))); }
    }
    hours();
}
