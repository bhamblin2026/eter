// Weboldal: a „Most szól” és a „Következő számok” küldése a WordPress-oldalra, és a látogatók számkérései.
// A kérés a most szóló elem után kerül a playlistbe; ha már vannak kérések a sorban, az utolsó alá. Ha nincs kérés,
// a playlist a szokásos módon megy tovább. Jóváhagyásos módban a kérés először a Kérések ablakba kerül.
#include "core/Station.h"
#include "core/StationTime.h"
#include "MainWindow.h"
#include "RequestsPanel.h"
#include "DockPanels.h"
#include <QDockWidget>
#include <QStackedWidget>
#include "Widgets.h"

#include "audio/Engine.h"
#include "i18n.h"
#include "net/WebSync.h"
#include "sched/Scheduler.h"
#include "PlayerWidget.h"
#include "Theme.h"

#include <QStyle>

#include <QDateTime>
#include <QFile>
#include <QSettings>
#include <QStandardPaths>
#include "core/ErrorLog.h"
#include <QDialog>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QPushButton>
#include <QTableWidget>
#include <QTimer>
#include <QToolButton>
#include <QVBoxLayout>

#include <algorithm>

namespace {
bool musicKind(const QString &kind) { return kind.isEmpty() || kind == QLatin1String("music"); }
}

void MainWindow::initWeb()
{
    web_ = new WebSync(db_, this);
    connect(web_, &WebSync::requestsArrived, this, [this](const QVector<WebSync::Incoming> &list) {
        QVector<std::pair<int, int>> v;
        for (const WebSync::Incoming &i : list) v.push_back({i.remoteId, i.itemId});
        onWebRequests(v);
    });
    for (const WebRequest &r : db_->webRequests({QStringLiteral("queued")}))
        if (r.entryId) requestEntries_.insert(r.entryId);
    for (const QString &p : QSettings().value(QStringLiteral("web/beforeRows")).toStringList())
        if (const int jingle = p.section(QLatin1Char(':'), 0, 0).toInt()) requestJingles_.insert(jingle, p.section(QLatin1Char(':'), 1, 1).toInt());
    requestTimer_ = new QTimer(this);
    requestTimer_->setInterval(1000);
    connect(requestTimer_, &QTimer::timeout, this, [this] {
        tidyRequestJingles();
        checkRequests();
        releaseHeldRequests();
        updateWeb();
        if (++tempVtTick_ % 5 == 0) cleanupTempVoiceTracks();
    });
    requestTimer_->start();
    configureWeb();
}

void MainWindow::configureWeb()
{
    if (!web_) return;
    web_->configure(WebSync::loadConfig());
    updateWeb();
    updateRequestsButton();
}

// Az adásban lévő és a következő elemek a weboldalnak (csak ha változtak, akkor megy ki soron kívül).
void MainWindow::updateWeb()
{
    if (!web_ || !web_->config().enabled) return;
    const WebSync::Config &c = web_->config();
    auto track = [this](const Row &row, qint64 startMs) {
        WebSync::Track t;
        t.title = row.item.title;
        t.artist = row.item.artist;
        t.startMs = startMs;
        t.durationMs = row.frames > 0 ? row.frames * 1000 / eter::kRate : row.item.durationMs;
        t.request = requestEntries_.contains(row.id);
        return t;
    };
    int from = firstMovable();
    const int onAir = onAirPlayer();
    if (onAir >= 0) {
        if (const Row *row = rowById(players_[onAir]->rowId)) {
            from = std::max(from, indexOfRow(row->id) + 1);
            if (!c.musicOnly || musicKind(row->item.kind)) {
                const qint64 start = row->startedAt.isValid()
                                         ? row->startedAt.toMSecsSinceEpoch()
                                         : QDateTime::currentMSecsSinceEpoch() - players_[onAir]->position() * 1000 / eter::kRate;
                webNow_ = track(*row, start);
                webHasNow_ = true;
            }
            // nem zenei elem (jingle, hírek): az előző zene címe marad
        }
    } else if (std::none_of(std::begin(players_), std::end(players_), [](PlayerWidget *p) { return p->isPlaying(); })) {
        webHasNow_ = false;
    }
    QVector<WebSync::Track> next;
    for (int i = std::max(0, from); i < rows_.size() && next.size() < c.nextCount; ++i) {
        const Row &row = rows_[i];
        if (row.overlay || !row.live()) continue;          // a kihagyott (kézzel vagy az igazítással kivett) sor nem szól: ki sem megy
        if (c.musicOnly && !musicKind(row.item.kind)) continue;
        const QDateTime at = plannedStart_.value(row.id);
        next << track(row, at.isValid() ? at.toMSecsSinceEpoch() : 0);
    }
    web_->setOnAir(std::any_of(std::begin(players_), std::end(players_), [](PlayerWidget *p) { return p->isPlaying(); }));
    web_->setTracks(webNow_, webHasNow_, next);
}

// Hová kerül a következő kérés: a most szóló elem után (a megkezdett blokk és a ráfektetett elemek után), és a már
// sorban álló kérések alá. A kérést elejétől végéig le kell játszani: ha onnan indulva nem ér véget a következő fix
// idejű elem előtt, a fix elem (és blokkja) alá kerül; ha ott sem, még lejjebb.
int MainWindow::requestInsertIndex(const Item &item, bool *moved, qint64 extraMs) const
{
    if (moved) *moved = false;
    auto skipRequests = [this](int i) {
        while (i < rows_.size() && (requestEntries_.contains(rows_[i].id) || requestJingles_.contains(rows_[i].id) || rows_[i].overlay)) {
            if (requestJingles_.contains(rows_[i].id)) { ++i; continue; }        // egy korábbi kérés jingle-je: a száma is jön utána
            if (rows_[i].overlay && !(i > 0 && requestEntries_.contains(rows_[i - 1].id))) break;
            ++i;
        }
        return i;
    };
    // A zenén kívüli elemeket (jingle, azonosító, reklám…) átugorjuk: a kérés nem kerülhet közéjük, és nem tolhatja hátrébb őket
    // (például a fix elem után közvetlenül következő jinglet). Fix idejű sort nem ugrunk át.
    auto hopNonMusic = [this, &skipRequests](int i) {
        for (;;) {
            const int before = i;
            while (i < rows_.size()) {
                const Row &r = rows_[i];
                const bool music = r.item.kind.isEmpty() || r.item.kind == QLatin1String("music");
                if (music || r.fixedAt.isValid() || r.parked || r.overlay || requestEntries_.contains(r.id)) break;
                if (r.state != Row::Pending && r.state != Row::Cued) break;
                ++i;
            }
            i = skipRequests(i);
            if (i == before) return i;
        }
    };
    int i = firstMovable();
    // A most szóló blokk végéig (egy reklámblokk ne szakadjon ketté).
    if (i > 0)
        while (i < rows_.size() && rows_[i - 1].groupId && rows_[i].groupId == rows_[i - 1].groupId) ++i;
    i = hopNonMusic(skipRequests(i));

    const QDateTime now = eter::now();
    const qint64 need = item.airMs() + extraMs;              // az elé tett jingle-lel együtt
    // Mikor ér a j. sorhoz a lánc: az előtte lévő (nem kihagyott) sor kezdése + a kitöltött ideje.
    auto arriveAt = [&](int j) {
        for (int p = j - 1; p >= 0; --p) {
            const Row &r = rows_[p];
            if (r.parked || r.overlay) continue;
            QDateTime start;
            if (r.state == Row::Playing && r.startedAt.isValid()) start = r.startedAt;
            else start = plannedStart_.value(r.id);
            if (!start.isValid()) continue;
            return start.addMSecs(rowAirMs(r));
        }
        return now;
    };
    for (int guard = 0; guard < 64; ++guard) {
        // Zárolt órába és zárolt sorrend közé nem kerül kérés.
        while (i > 0 && i < rows_.size() && ((rowLock(rows_[i]) == 3 && (rowLock(rows_[i - 1]) == 3 || !rows_[i - 1].live())) || (rows_[i].lock == 2 && rows_[i - 1].lock == 2)
                                             || (rowLock(rows_[i - 1]) == 3 && rows_[i].playlistId == rows_[i - 1].playlistId))) {
            ++i;
            if (moved) *moved = true;
        }
        int j = -1;
        for (int k = i; k < rows_.size(); ++k) {
            const Row &r = rows_[k];
            if (r.fixedAt.isValid() && r.fixedAt > now && !r.parked && (r.state == Row::Pending || r.state == Row::Cued)) { j = k; break; }
        }
        if (j < 0) break;                                   // nincs több fix pont: bárhová elfér
        // A kérés a saját helyén (i) kezdődik; elég, ha ő maga véget ér a fix pont előtt. A mögötte álló, ütemező által
        // betett számokat a fix ponthoz igazítás veszi ki, a kérést nem (az kézzel betett elem).
        if (arriveAt(i).addMSecs(need) <= rows_[j].fixedAt) break;    // a fix pont előtt végig elszól
        // Nem fér el: a fix elem és a hozzá tartozó blokk (csoport, ráfektetett elemek) alá.
        i = j + 1;
        while (i < rows_.size() && ((rows_[j].groupId && rows_[i].groupId == rows_[j].groupId) || rows_[i].overlay)) ++i;
        i = hopNonMusic(skipRequests(i));
        if (moved) *moved = true;
    }
    return i;
}

bool MainWindow::queueRequest(const WebRequest &r)
{
    bool moved = false;
    const WebSync::Config &cfg = web_->config();
    const Item song = db_->item(r.itemId);
    const Item jingle = pickRequestJingle();
    // Ráfektetve csak akkor, ha a szám intrója alatt elfér: az énekbe nem beszél bele. Különben önállóan, a szám előtt.
    const bool over = jingle.id && cfg.beforeOver && Scheduler::sweeperFits(jingle, song);
    int at = requestInsertIndex(song, &moved, jingle.id && !over ? jingle.airMs() : 0);
    bool withJingle = jingle.id != 0;
    if (withJingle && cfg.beforeFirstOnly) {
        int p = at - 1;
        while (p >= 0 && (rows_[p].parked || rows_[p].overlay)) --p;
        if (p >= 0 && requestEntries_.contains(rows_[p].id) && (rows_[p].live() || rows_[p].state == Row::Playing)) withJingle = false;
    }
    const int before = rows_.size();
    ++lockPass_;                                             // a kérés helye már a zárolt részeken kívül van
    int jingleRow = 0;
    if (withJingle) {
        QSet<int> had;
        for (const Row &x : std::as_const(rows_)) had.insert(x.id);
        appendItems({jingle.id, r.itemId}, at, 0, {}, QStringLiteral("manual"));
        for (int i = 0; i < rows_.size() && !jingleRow; ++i)
            if (!had.contains(rows_[i].id) && rows_[i].item.id == jingle.id) {
                jingleRow = rows_[i].id;
                at = i + 1;
            }
    } else {
        appendItems({r.itemId}, at, 0, {}, QStringLiteral("manual"));
    }
    --lockPass_;
    if (rows_.size() == before) return false;
    int idx = std::clamp(at, firstMovable(), int(rows_.size()) - 1);
    if (rows_[idx].item.id != r.itemId) {
        // biztos, ami biztos: az új sor a legnagyobb azonosítójú ilyen elem
        idx = -1;
        for (int i = 0; i < rows_.size(); ++i)
            if (rows_[i].item.id == r.itemId && (idx < 0 || rows_[i].id > rows_[idx].id)) idx = i;
        if (idx < 0) return false;
    }
    const int entry = rows_[idx].id;
    const QString title = rows_[idx].item.title;
    requestEntries_.insert(entry);
    if (jingleRow) {
        requestJingles_.insert(jingleRow, entry);
        saveRequestJingles();
        if (over) setRowOverlay(jingleRow, true, 0, cfg.beforeDuckDb);
    }
    db_->setWebRequestStatus(r.id, QStringLiteral("queued"), entry);
    web_->ack(r.remoteId, QStringLiteral("queued"));
    refreshTable();
    updateWeb();
    if (moved) say(TR("A kérés nem fér el a következő fix idejű elem előtt, ezért az alá került: %1").arg(title), 9000);
    return true;
}

// A kérés elé kerülő elem a beállítás szerint. id == 0: nincs beállítva, vagy most nincs használható (a kérés anélkül megy be).
Item MainWindow::pickRequestJingle()
{
    const WebSync::Config &c = web_->config();
    Item it;
    if (c.before == WebSync::Config::OneItem) it = db_->item(c.beforeItem);
    else if (c.before == WebSync::Config::FromCategory) it = scheduler_.pickFrom(c.beforeCategory, eter::now());
    else return {};
    if (!it.id || missingItems_.contains(it.id)) {
        elog::warning(QStringLiteral("Számkérés"), QStringLiteral("A kérés elé beállított jingle most nem használható (törölt elem, hiányzó fájl vagy üres kategória): a kért szám nélküle kerül be."));
        return {};
    }
    return it;
}

void MainWindow::saveRequestJingles() const
{
    QStringList l;
    for (auto it = requestJingles_.cbegin(); it != requestJingles_.cend(); ++it) l << QStringLiteral("%1:%2").arg(it.key()).arg(it.value());
    QSettings().setValue(QStringLiteral("web/beforeRows"), l);
}

// A kért számmal együtt a jingle-je is mozog, marad ki és törlődik (fordítva nem: a jingle egyedül is kivehető).
QVector<int> MainWindow::withRequestJingles(const QVector<int> &ids) const
{
    if (requestJingles_.isEmpty()) return ids;
    QVector<int> out;
    for (int id : ids) {
        for (auto it = requestJingles_.cbegin(); it != requestJingles_.cend(); ++it)
            if (it.value() == id && !ids.contains(it.key())) {
                const int i = indexOfRow(it.key());
                if (i >= 0 && (rows_[i].state == Row::Pending || rows_[i].state == Row::Cued)) out << it.key();
            }
        out << id;
    }
    return out;
}

// Más úton eltűnt vagy kimaradt kérés (óra törlése, hiányzó fájl): a jingle-je se szóljon magában.
void MainWindow::tidyRequestJingles()
{
    if (requestJingles_.isEmpty()) return;
    QVector<int> orphans;
    bool changed = false;
    for (auto it = requestJingles_.begin(); it != requestJingles_.end();) {
        const Row *j = rowById(it.key());
        const Row *s = rowById(it.value());
        const bool waits = j && (j->state == Row::Pending || j->state == Row::Cued);
        const bool gone = !s || s->state == Row::Skipped || s->state == Row::Failed;
        if (waits && !gone) { ++it; continue; }
        // Az elhangzott jingle párja addig marad meg, amíg a száma le nem ment.
        if (j && !waits && s && !gone && s->state != Row::Played) { ++it; continue; }
        if (waits && gone) orphans << it.key();
        it = requestJingles_.erase(it);
        changed = true;
    }
    if (!orphans.isEmpty()) {
        ++lockPass_;
        autoRemoving_ = true;
        removeRows(orphans);
        autoRemoving_ = false;
        --lockPass_;
    }
    if (changed) saveRequestJingles();
}

void MainWindow::onWebRequests(const QVector<std::pair<int, int>> &remoteAndItem)
{
    if (!web_) return;
    const bool approve = web_->config().approve;
    for (const auto &[remote, itemId] : remoteAndItem) {
        const WebRequest known = db_->webRequestByRemote(remote);
        if (known.id) {                                    // a weboldal nem kapta meg a nyugtát: újra
            web_->ack(remote, known.status == QLatin1String("hold") ? QStringLiteral("pending") : known.status);
            continue;
        }
        const Item it = db_->item(itemId);
        WebRequest r;
        r.remoteId = remote;
        r.itemId = itemId;
        r.title = it.title;
        r.artist = it.artist;
        r.requestedAt = QDateTime::currentSecsSinceEpoch();
        if (!it.id || !web_->requestable(itemId) || missingItems_.contains(itemId)) r.status = QStringLiteral("invalid");
        else if (!web_->requestsOpen()) r.status = QStringLiteral("rejected");
        else r.status = QStringLiteral("pending");
        noteRequestArrival();
        // Magától a playlistbe kerülő kérés: a védelem szerint azonnal bekerül, tartva vár (a puffer megtelt), vagy
        // riasztásnál jóváhagyásra vár (a műsorvezető dönt).
        bool hold = false;
        if (r.status == QLatin1String("pending") && !approve) {
            if (requestAlert_) {
                // marad „jóváhagyásra vár”
            } else if (web_->config().throttle) {
                const qint64 now = QDateTime::currentSecsSinceEpoch();
                const int recent = std::count_if(autoQueuedAt_.begin(), autoQueuedAt_.end(), [&](qint64 t) { return t > now - web_->config().holdSecs; });
                if (recent >= web_->config().batch || heldRequestCount() > 0) hold = true;   // a sorrend megmarad
            }
        }
        if (hold) r.status = QStringLiteral("hold");
        r.id = db_->addWebRequest(r);
        if (!r.id) continue;
        if (hold) {
            web_->ack(remote, QStringLiteral("pending"));      // a weboldal felé: az Éter megkapta, vár
        } else if (r.status == QLatin1String("pending") && !approve && !requestAlert_) {
            autoQueuedAt_.push_back(QDateTime::currentSecsSinceEpoch());
            if (!queueRequest(r)) {
                db_->setWebRequestStatus(r.id, QStringLiteral("invalid"));
                web_->ack(remote, QStringLiteral("invalid"));
                continue;
            }
            say(TR("Számkérés a weboldalról: %1").arg(it.artist.isEmpty() ? it.title : it.artist + QStringLiteral(" – ") + it.title), 9000);
        } else if (!hold) {
            web_->ack(remote, r.status);
            if (r.status == QLatin1String("pending"))
                say(TR("Számkérés jóváhagyásra vár: %1").arg(it.artist.isEmpty() ? it.title : it.artist + QStringLiteral(" – ") + it.title), 9000);
        }
    }
    updateRequestsButton();
    refreshRequestsDialog();
}

// A playlistbe tett kérések sorsa: lejátszva, vagy kivették a playlistből.
void MainWindow::checkRequests()
{
    if (requestEntries_.isEmpty()) return;
    bool changed = false;
    for (const WebRequest &r : db_->webRequests({QStringLiteral("queued")})) {
        const Row *row = r.entryId ? rowById(r.entryId) : nullptr;
        QString status;
        if (!row) status = QStringLiteral("removed");
        else if (row->state == Row::Playing || row->state == Row::Played) status = QStringLiteral("played");
        else if (row->state == Row::Skipped || row->state == Row::Failed) status = QStringLiteral("removed");
        if (status.isEmpty()) continue;
        db_->setWebRequestStatus(r.id, status);
        if (web_) web_->ack(r.remoteId, status);
        if (!row) requestEntries_.remove(r.entryId);
        changed = true;
    }
    // A lejátszott sorok jelölése marad, amíg a playlistben vannak.
    for (auto it = requestEntries_.begin(); it != requestEntries_.end();)
        it = rowById(*it) ? std::next(it) : requestEntries_.erase(it);
    if (changed) refreshRequestsDialog();
}

int MainWindow::heldRequestCount() const
{
    return db_->webRequests({QStringLiteral("hold")}).size();
}

// Egy kérés érkezett: ha egy percen belül alertCount darab jött, riasztás: a kéréseket addig nem dolgozzuk fel, amíg a
// műsorvezető nem avatkozik be (a beérkezők jóváhagyásra várnak).
void MainWindow::noteRequestArrival()
{
    const qint64 now = QDateTime::currentSecsSinceEpoch();
    arrivalTimes_.push_back(now);
    while (!arrivalTimes_.isEmpty() && arrivalTimes_.first() <= now - 60) arrivalTimes_.removeFirst();
    if (!requestAlert_ && web_ && web_->config().throttle && arrivalTimes_.size() >= web_->config().alertCount) {
        requestAlert_ = true;
        elog::warning(QStringLiteral("Számkérés"), QStringLiteral("Riasztás: %1 kérés egy percen belül; a feldolgozás áll, amíg a műsorvezető nem törli a riasztást.").arg(arrivalTimes_.size()));
        say(TR("RIASZTÁS: túl sok számkérés érkezett egyszerre – a feldolgozás leállt (Kérések panel)."), 20000);
        updateRequestsButton();
    }
}

void MainWindow::clearRequestAlert()
{
    if (!requestAlert_) return;
    requestAlert_ = false;
    arrivalTimes_.clear();
    elog::info(QStringLiteral("Számkérés"), QStringLiteral("A riasztást a műsorvezető törölte; a kérések feldolgozása folytatódik."));
    updateRequestsButton();
    refreshRequestsDialog();
}

// A tartva várakozó kérések bekerülnek a playlistbe, amint a puffer (batch kérés holdSecs másodpercenként) enged.
void MainWindow::releaseHeldRequests()
{
    if (!web_ || requestAlert_) return;
    const QVector<WebRequest> held = db_->webRequests({QStringLiteral("hold")});
    if (held.isEmpty()) return;
    const WebSync::Config &c = web_->config();
    const qint64 now = QDateTime::currentSecsSinceEpoch();
    while (!autoQueuedAt_.isEmpty() && autoQueuedAt_.first() <= now - c.holdSecs) autoQueuedAt_.removeFirst();
    bool changed = false;
    int room = c.throttle ? c.batch - int(autoQueuedAt_.size()) : int(held.size());
    for (const WebRequest &r : held) {
        if (!c.enabled || !c.requests || c.approve || !web_->requestsOpen()) {
            // a beállítás vagy az óra közben megváltozott: a kérés nem várhat tovább
            const QString st = c.approve ? QStringLiteral("pending") : QStringLiteral("rejected");
            db_->setWebRequestStatus(r.id, st);
            web_->ack(r.remoteId, st);
            changed = true;
            continue;
        }
        if (room <= 0) break;
        --room;
        autoQueuedAt_.push_back(now);
        if (!queueRequest(r)) {
            db_->setWebRequestStatus(r.id, QStringLiteral("invalid"));
            web_->ack(r.remoteId, QStringLiteral("invalid"));
        } else {
            say(TR("Számkérés a weboldalról: %1").arg(r.artist.isEmpty() ? r.title : r.artist + QStringLiteral(" – ") + r.title), 9000);
        }
        changed = true;
    }
    if (changed) {
        updateRequestsButton();
        refreshRequestsDialog();
    }
}

int MainWindow::pendingRequestCount() const
{
    return db_->webRequests({QStringLiteral("pending")}).size();
}

void MainWindow::approveRequest(int requestId)
{
    for (const WebRequest &r : db_->webRequests({QStringLiteral("pending"), QStringLiteral("hold")})) {
        if (r.id != requestId) continue;
        if (!queueRequest(r)) {
            db_->setWebRequestStatus(r.id, QStringLiteral("invalid"));
            if (web_) web_->ack(r.remoteId, QStringLiteral("invalid"));
        }
    }
    updateRequestsButton();
    refreshRequestsDialog();
}

void MainWindow::rejectRequest(int requestId)
{
    for (const WebRequest &r : db_->webRequests({QStringLiteral("pending"), QStringLiteral("hold")})) {
        if (r.id != requestId) continue;
        db_->setWebRequestStatus(r.id, QStringLiteral("rejected"));
        if (web_) web_->ack(r.remoteId, QStringLiteral("rejected"));
    }
    updateRequestsButton();
    refreshRequestsDialog();
}

void MainWindow::updateRequestsButton()
{
    if (!requestsBtn_ || !web_) return;
    const WebSync::Config &c = web_->config();
    const int pending = pendingRequestCount();
    requestsBtn_->setVisible((c.enabled && c.requests) || pending > 0 || requestAlert_);
    requestsBtn_->setText(requestAlert_ ? TR("Kérések – RIASZTÁS (%1)").arg(pending) : pending > 0 ? TR("Kérések (%1)").arg(pending) : TR("Kérések"));
    requestsBtn_->setProperty("pending", pending > 0);
    if (DockTitleBar *t = dockTitle(docks_.value(QStringLiteral("requests"))))
        t->setExtra(pending > 0 ? TR("%1 ÚJ").arg(pending) : QString(), theme::hex("#5cb0ff"));
    requestsBtn_->style()->unpolish(requestsBtn_);
    requestsBtn_->style()->polish(requestsBtn_);
    requestsBtn_->setToolTip(c.approve ? TR("A weboldalról érkezett számkérések; jóváhagyás után kerülnek a playlistbe")
                                       : TR("A weboldalról érkezett számkérések (magától a playlistbe kerülnek)"));
}

void MainWindow::openRequestsDialog()
{
    // A számkérések panel (Ablakok menü): ha még nincs, elkészül; ha van, előre kerül.
    if (requestsDlg_) {
        if (QDockWidget *d = docks_.value(QStringLiteral("requests"))) {
            if (stack_ && stack_->currentIndex() != 0 && !d->isFloating()) showPage(0);
            d->show();
            d->raise();
        }
        return;
    }
    auto *dlg = new RequestsPanel;
    connect(dlg, &RequestsPanel::approved, this, [this](const QVector<int> &ids) { for (int id : ids) approveRequest(id); });
    connect(dlg, &RequestsPanel::rejected, this, [this](const QVector<int> &ids) { for (int id : ids) rejectRequest(id); });
    connect(dlg, &RequestsPanel::alertCleared, this, &MainWindow::clearRequestAlert);
    requestsDlg_ = dlg;
    refreshRequestsDialog();
}

// Elöl a jóváhagyásra várók, utánuk a legutóbbiak (legfeljebb 50).
QVector<RequestsPanel::Request> MainWindow::requestList(RequestsPanel::State *state) const
{
    const QVector<WebRequest> all = db_->webRequests();
    QVector<RequestsPanel::Request> list;
    auto add = [&](const WebRequest &r) { list.push_back({r.id, eter::local(r.requestedAt).toString(QStringLiteral("HH:mm")), r.artist, r.title, r.status}); };
    for (const WebRequest &r : all)
        if (RequestsPanel::waits(r.status)) add(r);
    const int pending = int(list.size());
    for (int i = int(all.size()) - 1; i >= 0 && list.size() < pending + 50; --i)
        if (!RequestsPanel::waits(all[i].status)) add(all[i]);
    const WebSync::Config c = web_ ? web_->config() : WebSync::Config();
    *state = {c.enabled && c.requests, c.approve, web_ && web_->requestsOpen(), requestAlert_};
    return list;
}

void MainWindow::refreshRequestsDialog()
{
    remoteRequestsSoon();
    auto *panel = qobject_cast<RequestsPanel *>(requestsDlg_.data());
    if (!panel) return;
    RequestsPanel::State state;
    const auto list = requestList(&state);
    panel->setData(list, state);
}

void MainWindow::injectRequestsForTest(const QVector<std::pair<int, int>> &remoteAndItem)
{
    onWebRequests(remoteAndItem);
}

// Az „Törlés az első lejátszás után” jelölésű gyors voice trackek (QuickVtDialog): ha már lejátszódott, és sehol nem vár
// vagy szól, a playlistekből, a hangtárból és a lemezről is törlődik. Lejátszatlan vagy még sorban álló elemhez nem nyúl.
void MainWindow::cleanupTempVoiceTracks()
{
    QStringList temp = QSettings().value("quickvt/temp").toStringList();
    if (temp.isEmpty()) return;
    const QString vtDir = station::dataDir() + QStringLiteral("/voicetracks/");
    QStringList left;
    bool changed = false;
    for (const QString &s : temp) {
        const int id = s.toInt();
        const Item it = id > 0 ? db_->item(id) : Item();
        if (!it.id) { changed = true; continue; }                    // már nincs a hangtárban
        bool open = false, played = it.lastPlayedAt > 0;
        for (const Row &r : rows_) {
            if (r.item.id != id) continue;
            if (r.state == Row::Played) played = true;
            else if (r.state != Row::Skipped && r.state != Row::Failed) open = true;
        }
        if (!played || open || db_->openEntriesForItem(id) > 0) { left << s; continue; }
        // A lejátszott sorok a playlistből is kikerülnek (a hangtári elem törléséhez nem hivatkozhat rá sor).
        QVector<int> gone;
        for (const Row &r : rows_)
            if (r.item.id == id) gone << r.id;
        if (!gone.isEmpty()) {
            autoRemoving_ = true;
            removeRows(gone);
            autoRemoving_ = false;
        }
        db_->deleteDoneEntriesForItem(id);
        QString err;
        if (!db_->deleteItem(id, &err)) { left << s; continue; }
        if (it.path.startsWith(vtDir)) QFile::remove(it.path);       // csak a saját felvétel-mappából törlünk fájlt
        elog::info(QStringLiteral("Voice track"), QStringLiteral("Egyszer használatos gyors voice track törölve: „%1”").arg(it.title));
        changed = true;
    }
    if (left.size() != temp.size() || changed) {
        QSettings().setValue("quickvt/temp", left);
        db_->notifyItemsChanged();
    }
}
