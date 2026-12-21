// A főablak: pontos időre igazítás. A fix idejű elemek (például az óra eleji hírek) előtt kiszámolja, mennyit késik
// vagy siet hozzájuk a playlist, és kitöltést vagy rövidítést javasol, beállítástól függően végre is hajtja.
#include "MainWindow.h"
#include "PlayerWidget.h"
#include "core/ArtistSplit.h"
#include "core/MusicKey.h"
#include "sched/Scheduler.h"
#include "sched/PrecisionFill.h"
#include "sched/PlaylistDiagnostics.h"
#include "sched/PreflightHistory.h"
#include <QJsonDocument>
#include <QUuid>
#include "sched/ScheduleClock.h"
#include "Widgets.h"
#include "i18n.h"
#include "Theme.h"

#include <QCheckBox>
#include "SchedulerPage.h"
#include "core/ErrorLog.h"
#include <QComboBox>
#include <QDialog>
#include <QElapsedTimer>
#include <QFileInfo>
#include <QFormLayout>
#include <QDialogButtonBox>
#include <QMessageBox>
#include <QSpinBox>
#include <QSqlQuery>
#include <QFrame>
#include <QHBoxLayout>
#include <QInputDialog>
#include <cstdlib>
#include <QHeaderView>
#include <QLabel>
#include <QPushButton>
#include <QRandomGenerator>
#include <QRegularExpression>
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

qint64 MainWindow::rowAirMs(const Row &r)
{
    // Ugyanígy számol a kezdési idők becslése is: a mix pontig, ennek híján a teljes hossz.
    return r.item.airMs();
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
    const bool fade = row->timed == 2 || fixFades(*row);
    // Egyetlen, fix magasságú sor: „Következő fix 08:00:00 eltérés 0:44 túl · 08:30:00 eltérés 2:00 alatt”.
    // A cím és a részletek a súgó-szövegben vannak, hogy a hosszú cím ne méretezze át a playlistet.
    auto part = [&](const FixInfo &fx, bool &ok, QString &color) {
        QString t = QStringLiteral("<b>%1</b> ").arg(fx.fixedAt.toString("HH:mm:ss"));
        ok = !fx.protectionConflict && !fx.fixedConflict && std::llabs(fx.diffMs) < 5000;
        if (fx.protectionConflict) {
            color = QStringLiteral("#3a1d1f");
            return t + TR("Védett felvétel ütközik a fix kezdéssel");
        }
        if (fx.fixedConflict) {
            color = QStringLiteral("#3a1d1f");
            return t + TR("A fix kezdések ütköznek");
        }
        if (ok) t += TR("<span style=\"color:#7ee2a8\"><b>pontos</b></span>");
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
    if (f->protectionConflict) {
        tip += QLatin1Char('\n') + TR("A fix időpont nem szakíthatja meg a védett felvételt. Ellenőrizd a lejátszási sorrendet.");
    } else if (f->fixedConflict) {
        tip += QLatin1Char('\n') + TR("Az előző fix elem befejezése után indul.");
    } else if (!ok) {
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
    // Automata módban: mit tesz magától a program (vagy miért nem) – csak a súgó-szövegben.
    if (action && mode_ == Auto) {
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
    fixBar_->setStyleSheet(QStringLiteral("#fixBar { background: %1; border-bottom: 1px solid #0f1114; }").arg(color));
    fixBar_->show();
}

int MainWindow::defaultFillCategory(int fixRowId) const
{
    // A fix pont előtti zene órájának sémája: annak saját beállítása, ha van, különben az általános.
    const int at = indexOfRow(fixRowId);
    int clockId = 0;
    {
        const Row *fixRow = const_cast<MainWindow *>(this)->rowById(fixRowId);
        QDateTime t = fixRow && fixRow->fixedAt.isValid() ? fixRow->fixedAt : plannedStart_.value(fixRowId, eter::now());
        t = t.addSecs(-1);
        clockId = const_cast<Database *>(db_)->clockAt(t.date(), t.time().hour());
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
            else if (r.state == Row::Pending || r.state == Row::Cued)
                times[r.item.id] << plannedStart_.value(r.id, fixRow ? fixRow->fixedAt : now).toSecsSinceEpoch();
            if (i < at && i >= at - 4)
                for (const QString &a : artists::split(r.item.artist, seps, groups)) nearArtists.insert(a);
        }
        struct Cand { Item item; qint64 nearest; };
        QVector<Cand> all;
        for (const Item &it : const_cast<Database *>(db_)->items()) {
            if (!it.inCategory(categoryId) || !it.enabled || it.airMs() <= 0 || missingItems_.contains(it.id)
                || avoidItems.contains(it.id) || scheduleProtectedItems_.contains(it.id)) continue;
            if (const qint64 t = removedByHand_.value(it.id); t && QDateTime::currentMSecsSinceEpoch() - t < 2 * 3600 * 1000LL) continue;
            if (const QStringList names = artists::split(it.artist, seps, groups);
                std::any_of(names.begin(), names.end(), [&](const QString &a) { return nearArtists.contains(a); }))
                continue;
            qint64 nearest = std::numeric_limits<qint64>::max();
            for (qint64 t : times.value(it.id)) nearest = std::min(nearest, std::llabs(t - fixS));
            if (it.lastPlayedAt > 0) nearest = std::min(nearest, std::llabs(fixS - it.lastPlayedAt));
            all.push_back({it, nearest});
        }
        for (qint64 gap : {titleGap, titleGap / 2, qint64(1800)}) {
            pool.clear();
            for (const Cand &c : all)
                if (c.nearest >= gap) pool << c.item;
            if (pool.size() >= 8) break;
        }
        // A fix ponttól legtávolabb szólók előnyben (órás pontossággal; azon belül véletlenszerűen).
        QHash<int, qint64> dist;
        for (const Cand &c : all) dist.insert(c.item.id, std::min<qint64>(c.nearest, 48 * 3600) / 3600);
        std::shuffle(pool.begin(), pool.end(), *QRandomGenerator::global());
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
            if (r.overlay || r.item.kind != QLatin1String("music")) continue;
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
                                              const QSet<int> &avoidItems) const
{
    AdjustPlan best;
    best.afterMs = diffMs;
    best.cost = adjustCost(diffMs);
    const int at = indexOfRow(fixRowId);
    if (at < 0) return best;
    const QDateTime now = eter::now();

    // Kivehető sorok: a fix pont előtt, zene, az ütemező tette be (a kézzel betett elemhez nem nyúlunk), nem blokk
    // része, nem ráfektetés szomszédja, és legalább másfél perc múlva indulna (a betöltött lejátszó még cserélhető).
    struct Removable { int rowId; qint64 ms; };
    QVector<Removable> removable;
    if (allowRemove) {
        for (int i = at - 1; i >= 0 && removable.size() < 6; --i) {
            const Row &r = rows_[i];
            if (r.state == Row::Playing || r.state == Row::Played || r.state == Row::Cued || r.player >= 0) break;
            if (r.state != Row::Pending) continue;
            if (r.fixedAt.isValid() || r.overlay || r.groupId || !r.scheduled || r.item.kind != QLatin1String("music")
                || scheduleProtectedItems_.contains(r.item.id)) continue;
            if (i + 1 < rows_.size() && rows_[i + 1].overlay) continue;
            if (i > 0 && rows_[i - 1].overlay) continue;
            const QDateTime start = plannedStart_.value(r.id);
            if (!start.isValid() || now.msecsTo(start) < 90000) continue;
            removable.push_back({r.id, rowAirMs(r)});
        }
    }

    const QVector<Item> pool = fillPool(fixRowId, categoryId, avoidItems);
    const int n = int(pool.size()), n3 = std::min(n, 40);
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
        const qint64 base = 4000 * removeIdx.size();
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
            const qint64 c = adjustCost(d) + base + 1500 * qint64(add.size()) + rank * 20;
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
            b.afterMs = d;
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
                if (pool[a].airMs() + pool[b].airMs() > gap + 120000 || !distinct(a, b)) continue;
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
        if (bestT[t].cost != std::numeric_limits<qint64>::max() && bestT[t].changes() && adjustAcceptable(bestT[t].afterMs)) return bestT[t];
    for (int t = 0; t < 3; ++t)
        if (bestT[t].cost != std::numeric_limits<qint64>::max() && bestT[t].changes() && bestT[t].cost + 5000 < adjustCost(diffMs))
            return bestT[t];
    return best;
}

void MainWindow::applyAdjust(int fixRowId, const AdjustPlan &plan)
{
    // A kivett elemek nem törlődnek: „kihagyva” állapotú sorként a listában maradnak (szürkítve, nem számítanak az időbe).
    const int anchor = indexOfRow(fixRowId);
    if (anchor < 0 || rows_[anchor].state != Row::Pending || rows_[anchor].player >= 0) return;
    for (int i = anchor; i < rows_.size(); ++i)
        if (rows_[i].state == Row::Cued || rows_[i].player >= 0) return;
    int first = firstMovable();
    for (int i = first; i < anchor; ++i)
        if (rows_[i].state == Row::Cued || rows_[i].player >= 0) first = i + 1;
    for (int id : plan.remove) {
        const int i = indexOfRow(id);
        if (i < first || rows_[i].state != Row::Pending || rows_[i].player >= 0
            || scheduleProtectedItems_.contains(rows_[i].item.id)) return;
    }
    QSet<int> skipped;
    Database::PlaylistMutation mutation(*db_, QStringLiteral("precision-fill"), TR("Óra időzítésének igazítása"),
                                          property("wmrnOperator").toString());
    if (!mutation.ready()) return;
    for (int id : plan.remove) {
        Row *r = nullptr;
        for (Row &x : rows_)
            if (x.id == id) { r = &x; break; }
        if (!r) continue;
        r->state = Row::Skipped;
        r->player = -1;
        db_->setEntryStatus(r->id, "skipped");
        skipped.insert(id);
    }
    if (!skipped.isEmpty()) {
        dropOrphanJingles(fixRowId, skipped);
        persistOrder();
    }
    QVector<int> ids;
    for (const Item &it : plan.add) ids << it.id;
    const int at = indexOfRow(fixRowId);
    if (!ids.isEmpty() && at >= 0) appendItems(ids, at, 0, {}, QStringLiteral("scheduler"));
    if (!mutation.commit()) {
        refreshPlaylistFromDb();
        sayWarning(QStringLiteral("Playlist"), TR("A lista módosítása nem menthető; a változások visszavonva."), 9000);
        return;
    }
    if (!skipped.isEmpty()) {
        reconcile();
        refreshTable();
    }
}

// A kivett zenék körül maradt jinglik (sweeper, drop, ID, ráfektetés) se szóljanak egymás után: ami a kivett szám
// előtt vagy után állt, és most nem zene elé kerülne (vagy jingle után jönne), az is kimarad. Ami szólnia kell, az
// marad: reklám, hírek, voice track, egyéb, fix idejű vagy időzített elem, blokk (kézi playlist, reklámblokk) része.
void MainWindow::dropOrphanJingles(int fixRowId, const QSet<int> &removed)
{
    const int fixIdx = indexOfRow(fixRowId);
    if (fixIdx < 0 || removed.isEmpty()) return;
    auto isMusic = [](const Row &r) { return r.item.kind == QLatin1String("music"); };
    auto droppable = [&](const Row &r) {
        return r.item.kind == QLatin1String("jingle") && r.live() && r.groupId == 0 && !r.fixedAt.isValid() && r.timed == 0
               && r.id != fixRowId && r.state == Row::Pending && r.player < 0 && !scheduleProtectedItems_.contains(r.item.id);
    };
    // Jelöltek: a kivett zene melletti, zenét nem tartalmazó szakasz jinglijei (a kivett sorok és a már korábban
    // kihagyottak átugorva).
    QSet<int> cand;
    for (int i = 0; i < fixIdx; ++i) {
        if (!removed.contains(rows_[i].id)) continue;
        for (int dir : {-1, 1})
            for (int k = i + dir; k >= 0 && k < fixIdx; k += dir) {
                const Row &r = rows_[k];
                if (removed.contains(r.id) || r.state == Row::Skipped || r.parked) continue;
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
        r.state = Row::Skipped;
        r.player = -1;
        db_->setEntryStatus(r.id, "skipped");
        if (cued) players_[pl]->eject();
        titles << r.item.title;
    }
    if (!titles.isEmpty())
        elog::info(QStringLiteral("Pontos idő"), TR("A kivett számok körül maradt jinglik is kimaradnak: %1").arg(titles.join(QStringLiteral(", "))));
}

static QString diffText(qint64 d)
{
    if (std::llabs(d) < 1500) return TR("pontosan érkezik");
    return d > 0 ? TR("%1 hiányzik").arg(mmssText(d)) : TR("%1-vel túllóg").arg(mmssText(d));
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
    if (mode_ != Auto || recoveryHold_) return;
    const QString how = db_->setting("fix_adjust", "manual");
    const bool gapFill = db_->setting("fix_gap_fill", "0") == QLatin1String("1");
    if (how == QLatin1String("manual") && !gapFill) return;
    const FixInfo *f = nextFix();
    if (!f) return;
    // Egymás után álló fix elemek közt (például negyedóránként egy azonosító) a következő fix pont előtti hiány már akkor
    // látszik, amikor az előző fix elem még csak vár: ezt is előre tölti, hogy a fix elem lejátszása után ne maradjon csend.
    for (const FixInfo &g : fixes_) {
        if (!g.protectionConflict && !g.fixedConflict && g.diffMs > 0 && eter::now().secsTo(g.arrive) < 180 && !adjustAcceptable(g.diffMs)) { f = &g; break; }
    }
    if (f->protectionConflict || f->fixedConflict) return;
    const qint64 secs = eter::now().secsTo(f->fixedAt);
    // Elég közel, hogy a becslés pontos legyen, de legyen idő. Kivétel: ha a lista hamarabb elfogy (a fix pont előtt
    // csend lenne, és a szóló elemek nem érnek el odáig), akkor már most kitölt, nem várja ki a 30 percet.
    const bool runningOut = f->diffMs > 0 && eter::now().secsTo(f->arrive) < 180;
    if ((secs > 30 * 60 && !runningOut) || secs < 45) return;
    const int rowId = f->rowId;
    const qint64 diff = f->diffMs;
    if (adjustAcceptable(diff)) return;
    const qint64 nowMs = QDateTime::currentMSecsSinceEpoch();
    AutoFixState &st = autoFixed_[rowId];
    // A fix pont előtti, még szóló vagy várakozó sorok lenyomata: ha változott (törlés, beszúrás, átrendezés, a
    // következő szám elindult), 3 mp múlva azonnal újra próbál, nem várja ki a két percet.
    size_t sig = 0;
    for (const Row &r : rows_) {
        if (r.id == rowId) break;
        if (r.state == Row::Pending || r.state == Row::Cued || r.state == Row::Playing)
            sig = sig * 1000003u + size_t(r.id) * 7u + size_t(r.state);
    }
    if (sig != st.sig) {
        st.sig = sig;
        st.sigAt = nowMs;
        st.lastTry = st.lastGapTry = 0;
    }
    if (nowMs - st.sigAt < 3000) return;   // a kézi szerkesztés még tarthat
    if (how != QLatin1String("manual")) {
        // Ha most nincs jobb megoldás, két perc múlva (vagy a playlist változásakor) újra megnézi. Biztonsági korlát:
        // fix pontonként legfeljebb 20 végrehajtott igazítás.
        if (st.applied < 20 && (st.lastTry == 0 || nowMs - st.lastTry >= 120000)) {
            st.lastTry = nowMs;
            const AdjustPlan plan = planAdjust(rowId, diff, defaultFillCategory(rowId), how == QLatin1String("both"));
            if (plan.changes() && plan.cost + 5000 < adjustCost(diff)) {
                ++st.applied;
                QStringList out, in;
                for (int id : plan.remove)
                    if (const Row *r = rowById(id)) out << r->item.title;
                for (const Item &it : plan.add) in << it.title;
                applyAdjust(rowId, plan);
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
    if (gapFill && diff > 0) {
        if (st.lastGapTry && nowMs - st.lastGapTry < 60000) return;
        st.lastGapTry = nowMs;
        // Egy körben több számot is betesz (a hiány nagy lehet, például két fix elem közt negyedóra), hogy a fix elem
        // elérésekor ne hiányozzon még a lista.
        qint64 left = diff;
        QSet<int> used;
        for (int n = 0; n < 8 && left > 5000 && st.applied < 20; ++n) {
            int picked = 0;
            if (!gapFillOne(rowId, left, &left, used, &picked)) break;
            used.insert(picked);
            ++st.applied;
        }
    }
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
    appendItems({it.id}, at, 0, {}, QStringLiteral("scheduler"));
    if (left) *left = std::max<qint64>(0, gapMs - it.airMs());
    if (picked) *picked = it.id;
    say(over >= 0 ? TR("Kitöltés: %1 hiányzott, bekerült „%2” (%3); %4-vel túllóg, a fix időpontban kiúszik.")
                        .arg(mmssText(gapMs), it.title, mmssText(it.airMs()), mmssText(over))
                  : TR("Kitöltés: %1 hiányzott, bekerült „%2” (%3); még %4 hiányzik.")
                        .arg(mmssText(gapMs), it.title, mmssText(it.airMs()), mmssText(-over)),
        20000);
    return true;
}

QVector<int> MainWindow::rowsPastFix(int fixRowId, const QDateTime &fixedAt) const
{
    QVector<int> out;
    const int at = indexOfRow(fixRowId);
    if (at < 0 || !fixedAt.isValid()) return out;
    const QDateTime limit = fixedAt.addSecs(-30);
    for (int i = at - 1; i >= 0; --i) {
        const Row &r = rows_[i];
        if (r.state == Row::Playing || r.state == Row::Played) break;
        if (r.state != Row::Pending && r.state != Row::Cued) continue;
        const QDateTime start = plannedStart_.value(r.id);
        if (!start.isValid() || start < limit) break;    // innen visszafelé már mind elfér a fix pont előtt
        if (!scheduleProtectedItems_.contains(r.item.id)) out.prepend(r.id);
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

void MainWindow::openFixDialog()
{
    if (fixDialog_) fixDialog_->close();
    const FixInfo *f0 = nextFix();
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
    if (f.protectionConflict)
        info->setText(info->text() + QStringLiteral("<br>") + TR("Védett felvétel ütközik a fix kezdéssel"));
    v->addWidget(info);
    auto *catRow = new QHBoxLayout;
    auto *cat = new QComboBox;
    for (const Category &c : db_->itemCategories()) cat->addItem(c.name, c.id);
    cat->setCurrentIndex(std::max(0, cat->findData(defaultFillCategory(f.rowId))));
    auto *allowRemove = new QCheckBox(TR("Elemet ki is vehet (cserélhet)"));
    allowRemove->setChecked(true);
    allowRemove->setToolTip(TR("Az ütemező által betett, még el nem indult zenéket kiveheti, és jobban illő számokat tehet a helyükre"));
    auto *again = new QPushButton(TR("Másik javaslat"));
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
        for (const Item &it : plan->add) addRow(TR("+ bekerül"), theme::c("#9be8b8"), it, it.airMs());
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
    connect(again, &QPushButton::clicked, dlg, [plan, avoid, refill] {
        for (const Item &it : plan->add) avoid->insert(it.id);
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
        applyAdjust(rowId, *plan);
        dlg->close();
    });
    connect(skipAll, &QPushButton::clicked, dlg, [this, dlg, rowId, fixedAt = f.fixedAt] {
        if (indexOfRow(rowId) < 0) return;
        AdjustPlan p;
        p.remove = rowsPastFix(rowId, fixedAt);
        if (p.remove.isEmpty()) return;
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
        out << QStringLiteral("%1 %2 érkezés %3 eltérés %4%5").arg(f.fixedAt.toString("HH:mm:ss"), r ? r->item.title : QString(),
                                                                  f.arrive.toString("HH:mm:ss"), f.diffMs >= 0 ? "−" : "+",
                                                                  mmssText(f.diffMs));
    }
    return out.join(QStringLiteral(" | "));
}

namespace {
QString playlistIssueText(eter::timing::PlaylistIssue issue)
{
    using eter::timing::PlaylistIssue;
    switch (issue) {
    case PlaylistIssue::MissingMedia: return TR("Hiányzó vagy olvashatatlan hangfájl");
    case PlaylistIssue::Disabled: return TR("Letiltott felvétel");
    case PlaylistIssue::InvalidDuration: return TR("Érvénytelen műsoridő");
    case PlaylistIssue::PossibleRepeat: return TR("Lehetséges nem tervezett ismétlés");
    case PlaylistIssue::CommittedRepeat: return TR("Ismétlés két fix időpontban");
    case PlaylistIssue::InvalidCue: return TR("Érvénytelen be- vagy kilépési pont");
    case PlaylistIssue::MarkerConflict: return TR("Ütköző fix időpont");
    case PlaylistIssue::ProtectedConflict: return TR("A fix időpont védett műsorral ütközik");
    case PlaylistIssue::ProgrammingGap: return TR("Műsor nélküli időszak");
    }
    return {};
}
QString repairResultText(RepairResult result)
{
    switch (result) {
    case RepairResult::Stale: return TR("A lista megváltozott; készíts új előnézetet.");
    case RepairResult::AlreadyApplied: return TR("Ezt a javaslatot már alkalmazták.");
    case RepairResult::ActiveRepair: return TR("Ebben az órában már van visszaállítható javítás.");
    case RepairResult::Ineligible: return TR("A felvétel, a sor vagy a fix időpont már nem módosítható.");
    case RepairResult::InvalidProposal: return TR("A javítási javaslat érvénytelen.");
    case RepairResult::StorageFailure: return TR("Az adatbázis nem mentette a javítást.");
    case RepairResult::Applied: return {};
    }
    return {};
}
} // namespace

struct MainWindow::HourCorrectionPlan {
    struct Boundary { int entry; QString label; bool conflict; };
    using Milliseconds = eter::timing::Milliseconds;
    int playlist = 0;
    int daypart = 0;
    Milliseconds separation = 0;
    bool dense = false, safe = true;
    QHash<int, QString> titles, fillerTitles;
    QHash<int, RepairAddition> media;
    std::vector<eter::timing::DiagnosticRow> diagnostics;
    std::vector<Boundary> boundaries;
    std::vector<eter::timing::TimingWindowInput> windows;
    std::vector<eter::timing::TimingWindowProposal> plans;
    QVector<PlaylistRepairWindow> edits, independentParking;
    QStringList independentLabels;
};

MainWindow::HourCorrectionPlan MainWindow::buildHourCorrection(int hourKey, int categoryId, int toleranceMs, int maximumImaging)
{
    using namespace eter::timing;
    const auto slot = storedHour(hourKey, eter::now().timeZone());
    if (!slot.isValid()) return {};
    const auto hourEnd = slot.toMSecsSinceEpoch() + hourMs;
    updateStartTimes();
    const auto current = eter::now().toMSecsSinceEpoch();
    HourCorrectionPlan hour;
    CorrectionInput settings;
    settings.start = std::max<Milliseconds>(current, slot.toMSecsSinceEpoch());
    settings.tolerance = toleranceMs;
    settings.maxImaging = maximumImaging;
    settings.separation = std::clamp<qint64>(db_->setting("title_separation_min", "240").toLongLong(), 0, 10080) * 60'000;
    settings.allowFill = settings.allowLongerReplacement = categoryId > 0;
    settings.preserveDeadline = true;
    hour.separation = settings.separation;
    hour.daypart = Scheduler::daypartOf(slot.time().hour(), Scheduler::daypartStarts(db_));

    int first = -1, last = -1, lastCommitted = -1;
    QHash<int, std::vector<Milliseconds>> starts;
    for (int i = 0; i < rows_.size(); ++i) {
        const Row &row = rows_[i];
        if (row.state == Row::Playing || row.state == Row::Cued || row.player >= 0) lastCommitted = i;
        const QDateTime at = row.startedAt.isValid() ? row.startedAt : plannedStart_.value(row.id);
        if (at.isValid() && (row.live() || row.state == Row::Played || row.state == Row::Playing))
            starts[row.item.id].push_back(at.toMSecsSinceEpoch());
        if (row.playlistKey != hourKey) continue;
        hour.playlist = row.playlistId;
        hour.titles.insert(row.id, row.item.title);
        const QFileInfo media(row.item.path);
        const bool local = !row.item.path.contains(QLatin1String("://"));
        hour.diagnostics.push_back({row.id, row.item.id, row.item.durationMs, at.isValid() ? at.toMSecsSinceEpoch() : 0,
            missingItems_.contains(row.item.id) || (local && (!media.isFile() || !media.isReadable())),
            row.item.enabled, row.fixedAt.isValid(), row.parked});
        if (!row.live() || overlayActive(i)) continue;
        if (first < 0) first = i;
        last = i;
    }
    if (first < 0 || current >= hourEnd) return hour;

    const auto isImaging = [](const Row &r) { return r.item.kind == QLatin1String("jingle"); };
    const auto adjacentImaging = [&](int from, int step) {
        int count = 0;
        for (int i = from; i >= 0 && i < rows_.size(); i += step) {
            const Row &r = rows_[i];
            if (!(r.live() || r.state == Row::Playing) || overlayActive(i)) continue;
            if (!isImaging(r)) break;
            ++count;
        }
        return count;
    };
    std::vector<FillerCandidate> candidates;
    if (categoryId > 0) {
        for (const Item &item : db_->items()) {
            if (!item.enabled || !item.inCategory(categoryId) || item.airMs() <= 0 || missingItems_.contains(item.id)
                || scheduleProtectedItems_.contains(item.id) || item.path.contains(QLatin1String("://"))
                || !item.trans.isAuto() || catTrans_.contains(item.categoryId)) continue;
            const QFileInfo media(item.path);
            if (!media.isFile() || !media.isReadable()) continue;
            FillerCandidate candidate{item.id, item.airMs(), true, !item.dayparts || (item.dayparts & (1 << hour.daypart)),
                item.kind == QLatin1String("jingle"), false, int(item.categoryId == categoryId), starts.value(item.id)};
            if (item.lastPlayedAt > 0) candidate.otherStarts.push_back(item.lastPlayedAt * 1000);
            candidates.push_back(std::move(candidate));
            hour.fillerTitles.insert(item.id, item.title);
            hour.media.insert(item.id, {item.id, item.airMs(), item.path, media.size(),
                media.lastModified().toMSecsSinceEpoch(), item.lastPlayedAt});
        }
    }
    QDateTime start = plannedStart_.value(rows_[first].id);
    if (rows_[first].fixedAt.isValid())
        for (const auto &fix : fixes_)
            if (fix.rowId == rows_[first].id && fix.arrive.isValid()) { start = fix.arrive; break; }
    if (start.isValid()) settings.start = std::max(settings.start, Milliseconds(start.toMSecsSinceEpoch()));

    CorrectionInput window = settings;
    window.imagingBefore = adjacentImaging(first - 1, -1);
    int previous = first - 1;
    const auto finishWindow = [&](int anchor, const QString &label, Milliseconds boundary, Milliseconds following,
                                  bool imaging, bool conflict) {
        window.boundary = boundary;
        if (previous >= first && (!effTrans(rows_[previous]).isAuto() || customFrom_.contains(rows_[previous].id)))
            window.allowFill = false;
        hour.windows.push_back({std::move(window), following, imaging});
        hour.boundaries.push_back({anchor, label, conflict});
        window = settings;
        window.start = 0;
    };
    for (int i = first; i <= last; ++i) {
        const Row &row = rows_[i];
        if (row.playlistKey != hourKey || !row.live() || overlayActive(i)) continue;
        if (row.fixedAt.isValid()) {
            window.imagingAfter = adjacentImaging(i, 1);
            if (i <= lastCommitted || !effTrans(row).isAuto() || customPairs_.contains(row.id) || row.overlay
                || (i > 0 && rows_[i - 1].overlay)
                || (i > first && row.groupId && row.groupId == rows_[i - 1].groupId))
                window.allowFill = false;
            const bool conflict = std::any_of(fixes_.cbegin(), fixes_.cend(), [&row](const FixInfo &f) {
                return f.rowId == row.id && (f.protectionConflict || f.fixedConflict);
            });
            const QString mode = row.timed == 2 || fixFades(row) ? QStringLiteral("HARD") : QStringLiteral("SOFT");
            finishWindow(row.id, row.fixedAt.toString("HH:mm:ss") + QStringLiteral(" · ") + mode
                + QStringLiteral(" · ") + row.item.title, row.fixedAt.toMSecsSinceEpoch(),
                transAdvanceMs(i, rowAirMs(row)), isImaging(row), conflict);
            window.imagingBefore = adjacentImaging(i, -1);
        } else {
            const bool stable = effTrans(row).isAuto() && !customFrom_.contains(row.id) && !customPairs_.contains(row.id)
                && (i == 0 || (!rows_[i - 1].overlay && effTrans(rows_[i - 1]).isAuto()))
                && (i + 1 == rows_.size() || (!rows_[i + 1].overlay && effTrans(rows_[i + 1]).isAuto()));
            const bool filler = row.item.inCategory(categoryId);
            const bool movable = i > lastCommitted && row.state == Row::Pending && row.scheduled && !row.groupId
                && !row.overlay && !row.timed && row.note.isEmpty() && stable
                && (filler || isImaging(row) || row.item.kind == QLatin1String("music"));
            window.rows.push_back({row.id, transAdvanceMs(i, rowAirMs(row)), isImaging(row), movable, filler,
                                   scheduleProtectedItems_.contains(row.item.id), false, isImaging(row) ? 0 : 1});
        }
        previous = i;
    }
    window.imagingAfter = adjacentImaging(last + 1, 1);
    if (last < lastCommitted || (last + 1 < rows_.size() && customPairs_.contains(rows_[last + 1].id)))
        window.allowFill = false;
    finishWindow(0, TR("Óra vége"), hourEnd, 0, false, false);
    if (hour.windows.size() > 32) {
        hour.dense = true;
        return hour;
    }
    hour.plans = proposeWindows(hour.windows, candidates);
    Milliseconds movement = 0;
    for (std::size_t i = 0; i < hour.plans.size(); ++i) {
        const auto &result = hour.plans[i];
        if (result.proposedBoundaryStart > result.originalBoundaryStart) hour.safe = false;
        for (const CorrectionRow &row : hour.windows[i].correction.rows)
            if (std::find(result.correction.parkEntries.begin(), result.correction.parkEntries.end(), row.entryId)
                != result.correction.parkEntries.end()) movement += row.duration;
        for (int id : result.correction.addItems) movement += hour.media.value(id).duration;
    }
    for (std::size_t i = 0; i < hour.plans.size(); ++i) {
        const auto &plan = hour.plans[i].correction;
        if (plan.parkEntries.empty() && plan.addItems.empty()) continue;
        PlaylistRepairWindow edit;
        edit.beforeEntry = hour.boundaries[i].entry;
        for (const int id : plan.parkEntries) edit.park << id;
        Milliseconds addDuration = 0;
        for (const int id : plan.addItems) addDuration += hour.media.value(id).duration;
        Milliseconds start = hour.plans[i].proposedStart + plan.proposedDuration - addDuration;
        for (const int id : plan.addItems) {
            const auto addition = hour.media.value(id);
            for (const auto other : starts.value(id))
                if (std::abs(start - other) < hour.separation + movement) hour.safe = false;
            if (addition.lastPlayed && std::abs(start - addition.lastPlayed * 1000) < hour.separation)
                hour.safe = false;
            edit.add << addition;
            start += addition.duration;
        }
        if (edit.add.isEmpty() && hour.plans[i].originalStart == hour.plans[i].proposedStart) {
            hour.independentParking << edit;
            hour.independentLabels << QStringLiteral("%1. %2").arg(i + 1).arg(hour.boundaries[i].label);
        }
        hour.edits << edit;
    }
    return hour;
}

QJsonObject MainWindow::remoteCorrectionPreview(int hourKey, const QString &device)
{
    using namespace eter::timing;
    const auto slot = storedHour(hourKey, eter::now().timeZone());
    if (!slot.isValid() || slot.addMSecs(hourMs) <= eter::now()) return {};
    const int playlist = db_->existingPlaylistForHour(hourKey);
    if (playlist <= 0) return {};
    const auto revision = db_->playlistRevision(playlist);
    const int category = db_->setting("fix_fill_category").toInt();
    const auto hour = buildHourCorrection(hourKey, category, 2000, 2);
    if (hour.playlist != playlist || revision.isEmpty() || db_->playlistRevision(playlist) != revision) return {};
    QJsonArray windows;
    for (std::size_t i = 0; i < hour.plans.size(); ++i) {
        const auto &window = hour.plans[i];
        const auto &p = window.correction;
        QJsonArray park, fill;
        for (int id : p.parkEntries) park.append(hour.titles.value(id));
        for (int id : p.addItems) fill.append(hour.fillerTitles.value(id));
        windows.append(QJsonObject{{"boundary", hour.boundaries[i].label},
            {"beforeMs", qint64(p.originalDuration)}, {"afterMs", qint64(p.proposedDuration)},
            {"beforeGapMs", qint64(p.originalDiscrepancy)}, {"afterGapMs", qint64(p.proposedDiscrepancy)},
            {"conflict", hour.boundaries[i].conflict || window.proposedBoundaryStart > hour.windows[i].correction.boundary},
            {"status", int(p.status)}, {"park", park}, {"fill", fill}});
    }
    QJsonArray findings;
    for (const auto &finding : diagnosePlaylist(hour.diagnostics, hour.separation)) {
        if (findings.size() >= 32) break;
        findings.append(QJsonObject{{"entry", hour.titles.value(finding.entryId)}, {"message", playlistIssueText(finding.issue)}});
    }
    remoteCorrectionDrafts_.remove(device);
    QString proposal;
    if (!presenterMode() && slot > eter::now() && playlistHourUncommitted(hourKey) && hour.safe && !hour.edits.isEmpty() &&
        db_->parkingRepairEntries(playlist).isEmpty() && db_->repairAddedEntries(playlist).isEmpty()) {
        if (remoteCorrectionDrafts_.size() >= 32) remoteCorrectionDrafts_.clear();
        proposal = QUuid::createUuid().toString(QUuid::WithoutBraces);
        RemoteCorrectionDraft draft{{playlist, category, hour.daypart, revision, proposal, hour.edits, {}},
                                    hourKey, hour.separation, {}};
        draft.age.start();
        remoteCorrectionDrafts_.insert(device, draft);
    }
    return QJsonObject{{"hour", hourKey}, {"safe", hour.safe}, {"dense", hour.dense},
                       {"windows", windows}, {"findings", findings}, {"proposal", proposal}};
}

remotectl::Result MainWindow::applyRemoteCorrection(const remotectl::Device &device, const QJsonObject &args)
{
    const auto stale = [] {
        return remotectl::Result{false, TR("Megváltozott a lista, a hangfájl vagy az időzítés; készíts új előnézetet."), {}};
    };
    const auto id = args.value("proposal").toString();
    const int hour = args.value("hour").toInt();
    const auto pending = remoteCorrectionDrafts_.constFind(device.id);
    if (presenterMode() || pending == remoteCorrectionDrafts_.cend() || pending->repair.id != id ||
        pending->hourKey != hour) return stale();
    auto draft = remoteCorrectionDrafts_.take(device.id);
    auto &repair = draft.repair;
    const auto slot = eter::timing::storedHour(hour, eter::now().timeZone());
    if (draft.age.hasExpired(120000) || !slot.isValid() || slot <= eter::now() ||
        !playlistHourUncommitted(hour) || db_->playlistRevision(repair.playlist) != repair.revision ||
        db_->setting("fix_fill_category").toInt() != repair.category) return stale();

    syncRowsFromDb();
    const auto fresh = buildHourCorrection(hour, repair.category, 2000, 2);
    if (!playlistHourUncommitted(hour) || !fresh.safe || fresh.playlist != repair.playlist ||
        fresh.daypart != repair.daypart || fresh.separation != draft.separation || fresh.edits != repair.windows)
        return stale();
    repair.author = device.name;
    const auto result = db_->applyPlaylistRepair(repair);
    if (result == RepairResult::Applied) refreshPlaylistFromDb();
    return {result == RepairResult::Applied, result == RepairResult::Applied ?
        TR("A playlist javítása elkészült.") : repairResultText(result), {}};

}

void MainWindow::previewHourCorrection(int hourKey)
{
    QDialog options(this);
    options.setWindowTitle(TR("Óraigazítás előnézete…"));
    auto *form = new QFormLayout(&options);
    auto *categories = new QComboBox;
    categories->addItem(TR("Kitöltés nélkül"), 0);
    for (const Category &category : db_->itemCategories()) categories->addItem(category.name, category.id);
    categories->setCurrentIndex(std::max(0, categories->findData(db_->setting("fix_fill_category").toInt())));
    form->addRow(TR("Kitöltő kategória"), categories);
    auto *tolerance = new QSpinBox;
    tolerance->setRange(0, 300);
    tolerance->setValue(2);
    form->addRow(TR("Tűrés (mp)"), tolerance);
    auto *imagingLimit = new QSpinBox;
    imagingLimit->setRange(0, 10);
    imagingLimit->setValue(2);
    form->addRow(TR("Egymást követő szignálok felső határa"), imagingLimit);
    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    form->addRow(buttons);
    connect(buttons, &QDialogButtonBox::accepted, &options, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, &options, &QDialog::reject);
    if (options.exec() != QDialog::Accepted) return;

    using namespace eter::timing;
    const int categoryId = categories->currentData().toInt();
    const auto calculate = [&] {
        return buildHourCorrection(hourKey, categoryId, tolerance->value() * 1000, imagingLimit->value());
    };
    const HourCorrectionPlan original = calculate();
    if (!original.playlist) {
        say(TR("Nincs előnézhető sor ebben az órában."), 6000);
        return;
    }
    const QByteArray revision = db_->playlistRevision(original.playlist);
    const QString proposalId = QUuid::createUuid().toString(QUuid::WithoutBraces);
    const auto sec = [](Milliseconds value) { return QString::number(value / 1000.0, 'f', 1); };
    QStringList summary{TR("Javaslat azonosítója: %1").arg(proposalId)}, before, after, issues;
    if (original.dense) summary << TR("Túl sok fix időpont van az előnézethez.");
    for (std::size_t i = 0; i < original.plans.size(); ++i) {
        const auto &result = original.plans[i];
        const auto &plan = result.correction;
        const auto &boundary = original.boundaries[i];
        summary << QString() << boundary.label
                << TR("Sorban lévő műsor: %1 → %2 mp").arg(sec(plan.originalDuration), sec(plan.proposedDuration))
                << TR("Eltérés (pozitív = szabad idő): %1 → %2 mp")
                       .arg(sec(plan.originalDiscrepancy), sec(plan.proposedDiscrepancy));
        if (boundary.conflict || result.proposedBoundaryStart > original.windows[i].correction.boundary)
            summary << TR("Ütközés: a műsor folytatása késlelteti a következő időpontot.");
        for (const CorrectionRow &row : original.windows[i].correction.rows) {
            before << original.titles.value(row.entryId);
            if (std::find(plan.parkEntries.begin(), plan.parkEntries.end(), row.entryId) != plan.parkEntries.end())
                after << TR("Parkolás, mozgatható műsor: %1").arg(original.titles.value(row.entryId));
            else
                after << original.titles.value(row.entryId);
        }
        for (int id : plan.addItems) after << TR("Kitöltés hozzáadása: %1").arg(original.fillerTitles.value(id));
        before << boundary.label;
        after << boundary.label;
        switch (plan.status) {
        case CorrectionStatus::WithinTolerance: break;
        case CorrectionStatus::BestEffort: summary << TR("A megengedett módosítások csökkentik az eltérést."); break;
        case CorrectionStatus::NoEligibleChange: summary << TR("Az elérhető kitöltés és parkolás nem javít az eltérésen."); break;
        case CorrectionStatus::SearchLimited: summary << TR("A korlátozott keresés nem talált tűrésen belüli javaslatot."); break;
        }
    }
    for (const auto &finding : diagnosePlaylist(original.diagnostics, original.separation))
        issues << QStringLiteral("%1 · %2").arg(original.titles.value(finding.entryId), playlistIssueText(finding.issue));
    if (!issues.isEmpty()) summary << TR("Diagnosztikai észrevételek: %1").arg(issues.size());
    if (!original.safe) summary << TR("A javaslat késleltethet egy időpontot vagy sértheti az ismétlési távolságot.");
    const bool editable = !presenterMode() && !revision.isEmpty() && db_->parkingRepairEntries(original.playlist).isEmpty()
        && db_->repairAddedEntries(original.playlist).isEmpty();
    const bool canApply = editable && original.safe && !original.edits.isEmpty();
    const bool canParkWindow = editable && !original.independentParking.isEmpty() && (!canApply || original.edits.size() > 1);
    QMessageBox preview(QMessageBox::Information, TR("Óraigazítás előnézete…"),
                        summary.join(QLatin1Char('\n')), QMessageBox::Close, this);
    preview.setTextFormat(Qt::PlainText);
    if (!before.isEmpty() || !issues.isEmpty()) {
        QString detail = issues.join(QLatin1Char('\n'));
        if (!before.isEmpty())
            detail += QStringLiteral("\n\n") + TR("Eredeti sorrend") + QStringLiteral("\n") + before.join(QLatin1Char('\n'))
                + QStringLiteral("\n\n") + TR("Javasolt sorrend") + QStringLiteral("\n") + after.join(QLatin1Char('\n'));
        preview.setDetailedText(detail);
    }
    auto *accept = canApply ? preview.addButton(TR("Javítás alkalmazása"), QMessageBox::ActionRole) : nullptr;
    auto *singleWindow = canParkWindow ? preview.addButton(TR("Parkolás elfogadása"), QMessageBox::ActionRole) : nullptr;
    preview.setDefaultButton(QMessageBox::Close);
    preview.exec();
    const bool full = accept && preview.clickedButton() == accept;
    if ((!full && (!singleWindow || preview.clickedButton() != singleWindow)) || presenterMode()) return;
    QVector<PlaylistRepairWindow> approved = original.edits;
    if (!full) {
        bool selected = false;
        const auto label = QInputDialog::getItem(this, TR("Parkolás elfogadása"), TR("Időablak"),
            original.independentLabels, 0, false, &selected);
        const auto i = original.independentLabels.indexOf(label);
        if (!selected || i < 0 || presenterMode()) return;
        approved = {original.independentParking[i]};
    }

    // Re-read pending rows and re-run the identical planner after operator approval.
    syncRowsFromDb();
    reconcile();
    refreshTable();
    const HourCorrectionPlan fresh = calculate();
    const bool matches = full ? fresh.safe && fresh.edits == approved
                              : fresh.independentParking.contains(approved.front());
    if (!matches || fresh.playlist != original.playlist || fresh.daypart != original.daypart
        || fresh.separation != original.separation || db_->playlistRevision(original.playlist) != revision) {
        sayWarning(QStringLiteral("Playlist"), TR("Megváltozott a lista, a hangfájl vagy az időzítés; készíts új előnézetet."), 9000);
        return;
    }
    const auto result = db_->applyPlaylistRepair({original.playlist, categoryId, fresh.daypart, revision, proposalId, approved, property("wmrnOperator").toString()});
    if (result == RepairResult::Applied) refreshPlaylistFromDb();
    else sayWarning(QStringLiteral("Playlist"), repairResultText(result), 9000);
}

void MainWindow::restoreHourParking(int hourKey)
{
    const auto end = eter::timing::storedHour(hourKey).addMSecs(eter::timing::hourMs);
    if (!end.isValid() || end <= eter::now() || presenterMode()) {
        say(TR("Csak az aktuális vagy egy későbbi óra állítható vissza."), 6000);
        return;
    }
    int playlist = 0;
    for (const Row &row : rows_)
        if (row.playlistKey == hourKey) { playlist = row.playlistId; break; }
    const auto parked = playlist ? db_->parkingRepairEntries(playlist) : QVector<int>{};
    const auto added = playlist ? db_->repairAddedEntries(playlist) : QVector<int>{};
    if (parked.isEmpty() && added.isEmpty()) {
        say(TR("Ebben az órában nincs visszaállítható parkolási javítás."), 6000);
        return;
    }
    const auto revision = db_->playlistRevision(playlist);
    if (QMessageBox::question(this, TR("A parkolt elemek visszaállítása…"),
        TR("Visszaállítod a korábbi sorrendet? Parkolt: %1, hozzáadott: %2.").arg(parked.size()).arg(added.size()),
        QMessageBox::Yes | QMessageBox::No, QMessageBox::No) != QMessageBox::Yes) return;
    int committed = -1;
    for (int i = 0; i < rows_.size(); ++i)
        if (rows_[i].state == Row::Playing || rows_[i].state == Row::Cued || rows_[i].player >= 0) committed = i;
    const auto restorable = [&](int id, bool expectedParked) {
        const int i = indexOfRow(id);
        if (i <= committed) return false;
        const Row &row = rows_[i];
        return row.playlistId == playlist && row.state == Row::Pending && row.parked == expectedParked
            && !row.timed && !row.fixedAt.isValid() && !scheduleProtectedItems_.contains(row.item.id)
            && (!expectedParked || (row.item.enabled && !missingItems_.contains(row.item.id)
                                     && QFileInfo(row.item.path).isReadable()));
    };
    if (end <= eter::now() || presenterMode()
        || !std::all_of(parked.cbegin(), parked.cend(), [&](int id) { return restorable(id, true); })
        || !std::all_of(added.cbegin(), added.cend(), [&](int id) { return restorable(id, false); })) {
        sayWarning(QStringLiteral("Playlist"), TR("A lista megváltozott; a visszaállítás megszakadt."), 9000);
        return;
    }
    auto result = db_->restorePlaylistRepair(playlist, revision, property("wmrnOperator").toString());
    if (result == RepairResult::InvalidProposal && added.isEmpty() && !parked.isEmpty()) {
        result = db_->applyParkingRepair(playlist, revision, parked, {}, true) ? RepairResult::Applied : RepairResult::Stale;
    }
    if (result == RepairResult::Applied) refreshPlaylistFromDb();
    else sayWarning(QStringLiteral("Playlist"), repairResultText(result), 9000);
}

namespace {

QString preflightSeverity(eter::timing::FindingSeverity level)
{
    using eter::timing::FindingSeverity;
    switch (level) {
    case FindingSeverity::Information: return TR("Információ");
    case FindingSeverity::Warning: return TR("Figyelmeztetés");
    case FindingSeverity::Critical: return TR("Kritikus");
    case FindingSeverity::Blocking: return TR("Blokkoló");
    }
    return {};
}

QString preflightAction(eter::timing::PlaylistIssue issue)
{
    using I = eter::timing::PlaylistIssue;
    switch (issue) {
    case I::MissingMedia: return TR("Ellenőrizd a hangfájl helyét.");
    case I::Disabled: return TR("Ellenőrizd a felvétel engedélyezését.");
    case I::InvalidDuration:
    case I::InvalidCue: return TR("Ellenőrizd a felvétel hosszát és belépési pontjait.");
    case I::MarkerConflict:
    case I::ProtectedConflict: return TR("Tekintsd át a fix időpontot és a védett műsort.");
    case I::ProgrammingGap: return TR("Tekintsd át az óra kitöltési javaslatát.");
    default: return TR("Ellenőrizd az ismétlési szabályt.");
    }
}

QString preflightDescription(const QJsonObject &o)
{
    return QStringList{o.value("severity").toString(), o.value("title").toString(),
                       o.value("message").toString(), o.value("action").toString()}.filter(QRegularExpression(".+"))
        .join(QStringLiteral(" · "));
}

} // namespace

QJsonArray MainWindow::collectBroadcastPreflight(qint64 now, qint64 horizon, bool probeFiles, bool *complete)
{
    using namespace eter::timing;
    const auto separation = std::clamp<qint64>(db_->setting("title_separation_min", "240").toLongLong(), 0, 10080) * 60'000;

    std::vector<DiagnosticRow> diagnostics;
    QHash<int, QJsonObject> context;
    if (complete) *complete = true;
    QHash<int, QPair<bool, bool>> conflicts;
    for (const auto &fix : fixes_)
        conflicts.insert(fix.rowId, {fix.fixedConflict || fix.diffMs < -5000, fix.protectionConflict});
    for (int i = 0; i < rows_.size(); ++i) {
        const Row &row = rows_[i];
        const bool active = row.state == Row::Playing && row.player >= 0 && !leaving(row.player);
        if (!row.live() && !(horizon && active)) continue;
        const auto at = active ? eter::now() : plannedStart_.value(row.id, row.fixedAt);
        if (horizon && at.isValid() && at.toMSecsSinceEpoch() >= horizon) continue;
        if (diagnostics.size() >= 1500) {
            if (complete) *complete = false;
            break;
        }
        const QFileInfo file(row.item.path);
        const bool local = !row.item.path.contains(QLatin1String("://"));
        if (complete && local && !active && !row.item.path.isEmpty() &&
            !preflightMediaChecked_.contains(row.item.path)) *complete = false;
        const bool missing = row.item.path.isEmpty() || (local && (probeFiles ?
            !file.isFile() || !file.isReadable() : missing_.contains(row.item.path)));
        const auto flags = conflicts.value(row.id);
        Milliseconds advance = overlayActive(i) ? 0 : transAdvanceMs(i, rowAirMs(row));
        if (active)
            advance = std::max<qint64>(0, players_[row.player]->duration() - players_[row.player]->position()) * 1000 / eter::kRate;
        diagnostics.push_back({row.id, row.item.id, row.item.durationMs, at.isValid() ? at.toMSecsSinceEpoch() : 0,
            missing,
            row.item.enabled, row.fixedAt.isValid(), row.parked, row.item.cueInMs, row.item.cueOutMs,
            advance, flags.first, flags.second});
        context.insert(row.id, QJsonObject{{"entry", row.id}, {"item", row.item.id}, {"title", row.item.title},
            {"hour", row.playlistKey}, {"at", at.isValid() ? at.toMSecsSinceEpoch() : 0}});
        if (!horizon) break;
    }

    auto findings = preflightPlaylist(std::move(diagnostics), now, horizon, separation);
    if (context.isEmpty() && !horizon) findings.push_back({0, PlaylistIssue::ProgrammingGap});
    QJsonArray result;
    for (const auto &finding : findings) {
        auto item = context.value(finding.entryId);
        if (!finding.entryId) {
            const auto date = eter::now();
            item.insert("hour", Scheduler::keyOf(eter::timing::hourSlot(date)));
            item.insert("at", now);
        }
        const QString id = QStringLiteral("%1:%2:%3:%4").arg(item.value("hour").toInt()).arg(finding.entryId)
            .arg(item.value("item").toInt()).arg(int(finding.issue));
        item.insert("id", id);
        item.insert("rank", int(severity(finding.issue)));
        item.insert("severity", preflightSeverity(severity(finding.issue)));
        item.insert("message", playlistIssueText(finding.issue));
        item.insert("action", preflightAction(finding.issue));
        result.append(item);
    }
    return result;
}

bool MainWindow::savePreflightJournal(const QJsonObject &journal)
{
    if (!db_->setSetting("preflight_journal_v1", QString::fromUtf8(QJsonDocument(journal).toJson(QJsonDocument::Compact))))
        return false;
    preflightJournal_ = journal;
    return true;
}

void MainWindow::refreshBroadcastPreflight(bool force)
{
    if (presenterMode()) return;
    const auto now = eter::now().toMSecsSinceEpoch();
    const int minutes = std::clamp(db_->setting("preflight_window_minutes", "60").toInt(), 15, 1440);
    const QString input = db_->playlistMutationStamp() + QLatin1Char(':') + QString::number(minutes);
    if (!force && input == preflightInput_ && preflightScanAge_.isValid() && preflightScanAge_.elapsed() < 120000)
        return;
    if (!preflightScanAge_.isValid())
        preflightJournal_ = QJsonDocument::fromJson(db_->setting("preflight_journal_v1").toUtf8()).object();
    preflightScanAge_.restart();
    preflightInput_ = input;
    const qint64 until = now + minutes * 60000LL;
    bool complete = false;
    const auto observed = collectBroadcastPreflight(now, until, false, &complete);
    if (!complete) return;

    auto records = preflightJournal_.value("records").toObject();
    auto readHistory = [](const QJsonObject &v) {
        return eter::timing::PreflightHistory{v.value("first").toInteger(), v.value("last").toInteger(),
            v.value("resolved").toInteger(), v.value("acknowledged").toInteger(), v.value("occurrences").toInt()};
    };
    auto writeHistory = [](QJsonObject &value, const eter::timing::PreflightHistory &h) {
        value.insert("first", qint64(h.first));
        value.insert("last", qint64(h.last));
        value.insert("resolved", qint64(h.resolved));
        value.insert("acknowledged", qint64(h.acknowledged));
        value.insert("occurrences", h.occurrences);
    };
    QSet<QString> current;
    for (const auto v : observed) {
        auto item = v.toObject();
        const QString id = item.value("id").toString();
        current.insert(id);
        auto h = readHistory(records.value(id).toObject());
        h.observe(now);
        writeHistory(item, h);
        item.insert("visible", true);
        records.insert(id, item);
    }
    for (const auto &id : records.keys()) {
        if (current.contains(id)) continue;
        auto item = records.value(id).toObject();
        auto h = readHistory(item);
        if (h.last < now - 7 * 86400000LL) {
            records.remove(id);
            continue;
        }
        const auto at = item.value("at").toInteger();
        h.closeIfCovered(at >= now && at < until, now);
        writeHistory(item, h);
        item.insert("visible", false);
        records.insert(id, item);
    }
    if (records.size() > 512) {
        auto keys = records.keys();
        std::stable_sort(keys.begin(), keys.end(), [&](const QString &a, const QString &b) {
            const auto av = records.value(a).toObject(), bv = records.value(b).toObject();
            return qMakePair(av.value("visible").toBool(), av.value("last").toInteger()) <
                   qMakePair(bv.value("visible").toBool(), bv.value("last").toInteger());
        });
        for (int i = 0; i < keys.size() - 512; ++i) records.remove(keys[i]);
    }
    if (!savePreflightJournal(QJsonObject{{"scan", now}, {"minutes", minutes}, {"records", records},
                                           {"count", current.size()}}))
        preflightInput_.clear();
}

QJsonObject MainWindow::broadcastPreflightState() const
{
    const auto scan = preflightJournal_.value("scan").toInteger();
    if (!scan || std::llabs(eter::now().toMSecsSinceEpoch() - scan) > 240000) return {};
    QVector<QJsonObject> active;
    const auto records = preflightJournal_.value("records").toObject();
    for (const auto &value : records) {
        const auto item = value.toObject();
        if (item.value("visible").toBool()) active.append(item);
    }
    std::stable_sort(active.begin(), active.end(), [](const auto &a, const auto &b) {
        return a.value("rank").toInt() > b.value("rank").toInt();
    });
    QJsonArray issues;
    for (const auto &item : active) {
        if (issues.size() >= 30) break;
        issues.append(item);
    }
    return QJsonObject{{"scan", scan}, {"minutes", preflightJournal_.value("minutes")},
                       {"count", preflightJournal_.value("count")}, {"issues", issues}};
}

void MainWindow::showBroadcastPreflight()
{
    using namespace eter::timing;
    const QStringList labels{TR("Következő felvétel"), TR("Következő 15 perc"), TR("Következő óra"),
                             TR("Következő 6 óra"), TR("Következő 24 óra"), TR("Következő 7 nap")};
    const std::array<Milliseconds, 6> ranges{0, 15 * 60'000, hourMs, 6 * hourMs, 24 * hourMs, 168 * hourMs};
    bool accepted = false;
    const auto choice = QInputDialog::getItem(this, TR("Adás előtti ellenőrzés…"), TR("Ellenőrzési időszak"),
                                               labels, 1, false, &accepted);
    const auto index = labels.indexOf(choice);
    if (!accepted || index < 0) return;
    updateStartTimes();
    const Milliseconds now = eter::now().toMSecsSinceEpoch();
    const Milliseconds horizon = ranges[index] ? now + ranges[index] : 0;
    const auto findings = collectBroadcastPreflight(now, horizon, true);
    QStringList details;
    for (const auto &finding : findings) details << preflightDescription(finding.toObject());
    QMessageBox dialog(QMessageBox::Information, TR("Adás előtti ellenőrzés…"),
        TR("Diagnosztikai észrevételek: %1").arg(details.size()), QMessageBox::Close, this);
    dialog.setTextFormat(Qt::PlainText);
    if (!details.isEmpty()) dialog.setDetailedText(details.join(QLatin1Char('\n')));
    auto *monitor = index >= 1 && index <= 4 ? dialog.addButton(TR("Időszak figyelése"), QMessageBox::ActionRole) : nullptr;
    auto *acknowledge = dialog.addButton(TR("Hiba nyugtázása…"), QMessageBox::ActionRole);
    dialog.exec();
    if (monitor && dialog.clickedButton() == monitor) {
        if (db_->setSetting("preflight_window_minutes", QString::number(ranges[index] / 60000))) refreshBroadcastPreflight(true);
    } else if (dialog.clickedButton() == acknowledge) {
        refreshBroadcastPreflight(true);
        if (broadcastPreflightState().isEmpty()) return;
        QStringList choices, ids;
        QVector<int> occurrences;
        const auto current = preflightJournal_.value("records").toObject();
        for (const auto &value : current) {
            const auto item = value.toObject();
            if (!item.value("visible").toBool() || item.value("acknowledged").toInteger()) continue;
            const auto id = item.value("id").toString();
            ids << id;
            occurrences << item.value("occurrences").toInt();
            choices << preflightDescription(item) + QStringLiteral(" [%1]").arg(id);
        }
        if (choices.isEmpty()) return;
        const QString choice = QInputDialog::getItem(this, TR("Hiba nyugtázása…"), TR("Adás előtti ellenőrzés…"),
            choices, 0, false, &accepted);
        const int selected = choices.indexOf(choice);
        if (!accepted || selected < 0) return;
        auto journal = preflightJournal_;
        auto records = journal.value("records").toObject();
        auto item = records.value(ids[selected]).toObject();
        if (!item.value("visible").toBool() || item.value("occurrences").toInt() != occurrences[selected]) return;
        item.insert("acknowledged", eter::now().toMSecsSinceEpoch());
        records.insert(ids[selected], item);
        journal.insert("records", records);
        savePreflightJournal(journal);
    }
}
