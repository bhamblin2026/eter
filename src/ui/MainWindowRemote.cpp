// Távoli vezérlés böngészőből: a főablak oldala (a parancsok végrehajtása, a feltöltött állapot, az állapotsor
// „Távoli élő” kapcsolója és a távoli megállítás visszaszámlálása). A protokoll és az ellenőrzések: net/RemoteControl.
#include "i18n.h"
#include "CartwallPanel.h"
#include "PlayerWidget.h"
#include "Shortcuts.h"
#include "CommandPalette.h"
#include "MainWindow.h"
#include "Theme.h"
#include "audio/Source.h"
#include "core/ErrorLog.h"
#include "db/Database.h"
#include "net/RemoteControl.h"
#include "stream/StreamManager.h"
#include "sched/ScheduleClock.h"

#include <QAction>
#include <QApplication>
#include <QDialog>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QJsonArray>
#include <QLabel>
#include <QMenuBar>
#include <QPushButton>
#include <QStatusBar>
#include <QSysInfo>
#include <QTimer>
#include <QVBoxLayout>
#include <algorithm>

using remotectl::Result;

namespace {

// A távoli Megállítás: hangjelzés és 5 mp-es visszaszámlálás a stúdióban, közben visszavonható.
class RemoteStopDialog : public QDialog {
public:
    RemoteStopDialog(const QString &device, QWidget *parent) : QDialog(parent, Qt::Dialog | Qt::WindowStaysOnTopHint)
    {
        setObjectName("remoteStopDialog");
        setWindowTitle(TR("Távoli megállítás"));
        setAttribute(Qt::WA_DeleteOnClose);
        auto *v = new QVBoxLayout(this);
        v->setContentsMargins(22, 18, 22, 16);
        auto *head = new QLabel(TR("Távoli megállítás: %1").arg(device));
        QFont f = head->font();
        f.setPixelSize(18);
        f.setBold(true);
        head->setFont(f);
        text_ = new QLabel;
        auto *cancel = new QPushButton(TR("Mégse – nem állítom meg"));
        cancel->setObjectName("primary");
        cancel->setMinimumHeight(44);
        v->addWidget(head);
        v->addWidget(text_);
        v->addWidget(cancel);
        theme::rawCss(this);
        setStyleSheet(QStringLiteral("#remoteStopDialog { background: %1; border: 2px solid %2; } QLabel { color: %3; }")
                          .arg(theme::c("#2a1414").name(), theme::c("#d9443a").name(), theme::c("#ffd0cc").name()));
        connect(cancel, &QPushButton::clicked, this, &QDialog::reject);
        auto *t = new QTimer(this);
        connect(t, &QTimer::timeout, this, [this, t] {
            if (--left_ <= 0) {
                t->stop();
                accept();
                return;
            }
            QApplication::beep();
            update();
        });
        t->start(1000);
        QApplication::beep();
        update();
    }

private:
    void update() { text_->setText(TR("Minden lejátszó leáll %1 mp múlva.").arg(left_)); }
    QLabel *text_;
    int left_ = 5;
};

} // namespace

void MainWindow::setupRemoteControl()
{
    remoteCtl_ = new RemoteControl(this);
    remoteCtl_->execute = [this](const remotectl::Device &d, const QString &cmd, const QJsonObject &args) {
        if (cmd != QLatin1String("add") && cmd != QLatin1String("move") && cmd != QLatin1String("remove") &&
            cmd != QLatin1String("park") && cmd != QLatin1String("restore"))
            return remoteExecute(d, cmd, args);
        const QString label = cmd == QLatin1String("add") ? TR("Távoli beszúrás") :
            cmd == QLatin1String("move") ? TR("Távoli sorrendmódosítás") :
            cmd == QLatin1String("park") ? TR("Felvételek parkolása") :
            cmd == QLatin1String("restore") ? TR("Parkolt elemek visszaállítása") : TR("Távoli törlés");
        beginUndo(label, d.id, d.name);
        const Result result = undoMutation_ && undoMutation_->ready() ? remoteExecute(d, cmd, args) : Result{};
        if (endUndo()) return result;
        return Result{false, TR("A lista módosítása nem menthető; a változások visszavonva."), {}};
    };
    remoteCtl_->buildState = [this] { return remoteControlState(); };
    remoteCtl_->controlRevision = [this] { return remoteControlRevision(); };
    // A webes felület a program színsémáját követi (a gyári sémánál változatlan).
    remoteCtl_->styleFilter = [](const QByteArray &css) { return theme::mapColors(QString::fromUtf8(css)).toUtf8(); };

    // Állapotsor: hány eszköz, az utolsó távoli parancs, és a stúdió engedélye az élő parancsokhoz.
    remoteCtlStatus_ = new QLabel;
    remoteCtlStatus_->setObjectName("small");
    remoteLiveBtn_ = new QPushButton;
    remoteLiveBtn_->setObjectName("remoteLive");
    remoteLiveBtn_->setCheckable(true);
    remoteLiveBtn_->setFocusPolicy(Qt::NoFocus);
    remoteLiveBtn_->setToolTip(TR("Távoli élő: a párosított böngészők élő parancsai (Következő, automata, cartwall, megállítás) "
                                  "csak ennek bekapcsolt állapotában működnek. Indításkor mindig ki van kapcsolva."));
    statusBar()->addPermanentWidget(remoteCtlStatus_);
    statusBar()->addPermanentWidget(remoteLiveBtn_);
    connect(remoteLiveBtn_, &QPushButton::toggled, remoteCtl_, &RemoteControl::setLive);
    auto refresh = [this] {
        const bool on = remoteCtl_->config().enabled;
        remoteCtlStatus_->setVisible(on);
        remoteLiveBtn_->setVisible(on);
        remoteLiveBtn_->blockSignals(true);
        remoteLiveBtn_->setChecked(remoteCtl_->live());
        remoteLiveBtn_->blockSignals(false);
        remoteLiveBtn_->setText(remoteCtl_->live() ? TR("Távoli élő: BE") : TR("Távoli élő: KI"));
        QString text = remoteCtl_->running() ? TR("Távoli: %1 eszköz").arg(remoteCtl_->activeDevices()) : TR("Távoli: nem fut");
        if (!remoteLastCmd_.isEmpty()) text += QStringLiteral(" · ") + remoteLastCmd_;
        remoteCtlStatus_->setText(text);
        remoteCtlStatus_->setToolTip(remoteCtl_->statusText());
        if (remoteKill_) remoteKill_->setEnabled(on);
    };
    connect(remoteCtl_, &RemoteControl::statusChanged, this, refresh);
    connect(remoteCtl_, &RemoteControl::liveChanged, this, refresh);
    connect(remoteCtl_, &RemoteControl::commandDone, this, [this, refresh](const QString &dev, const QString &what, bool ok) {
        remoteLastCmd_ = QStringLiteral("%1: %2 · %3").arg(dev, what, QTime::currentTime().toString("HH:mm:ss"));
        if (!ok) remoteLastCmd_.prepend(QStringLiteral("✕ "));
        refresh();
        say(TR("Távoli parancs – %1: %2").arg(dev, what), 6000);
    });
    refresh();
}

void MainWindow::addRemoteKillAction(QMenu *menu)
{
    remoteKill_ = menu->addAction(TR("Távoli vezérlés letiltása most"), this, [this] {
        remoteCtl_->disableAll();
        say(TR("Minden távoli vezérlés letiltva."), 8000);
    });
    remoteKill_->setShortcutContext(Qt::ApplicationShortcut);
    bindShortcut(QStringLiteral("remote_kill"), remoteKill_);
    remoteKill_->setEnabled(RemoteControl::loadConfig().enabled);
}

void MainWindow::reconfigureRemoteControl()
{
    remoteCtl_->configure();
    applyShortcuts();
}

int MainWindow::remoteQueueBoundary() const
{
    int boundary = firstMovable();
    for (int i = boundary; i < rows_.size(); ++i)
        if (rows_[i].state == Row::Cued || rows_[i].player >= 0) boundary = i + 1;
    return boundary;
}

QString MainWindow::remoteControlRevision() const
{
    QStringList parts{db_->playlistMutationStamp(), QString::number(int(mode_)), QString::number(semi_)};
    for (const auto *player : players_) {
        parts << QString::number(player->rowId) << QString::number(player->isPlaying());
    }
    return parts.join(QLatin1Char(':'));
}

// A böngészőnek feltöltött állapot: ami most szól, a playlist környéke, a cartwall gombjai.
QJsonObject MainWindow::remoteControlState()
{
    static const char *names[] = {"pending", "cued", "playing", "played", "skipped", "skipped"};
    auto letter = [](int p) { return p >= 0 && p < 3 ? QString(QLatin1Char(char('A' + p))) : QString(); };
    QJsonObject st;
    st.insert("station", QSysInfo::machineHostName());
    st.insert("auto", mode_ == Auto);
    st.insert("modeKind", modeKind());
    st.insert("stationNextKey", Shortcuts::display(Shortcuts::instance().key(QStringLiteral("next"))));
    const auto stationTime = eter::now();
    st.insert("studioTime", stationTime.toMSecsSinceEpoch());
    st.insert("studioOffset", stationTime.offsetFromUtc());
    st.insert("sampleTs", QDateTime::currentMSecsSinceEpoch());
    const auto variance = hourVarianceMs_.constFind(Scheduler::keyOf(eter::timing::hourSlot(stationTime)));
    if (variance != hourVarianceMs_.cend()) st.insert("hourVarianceMs", *variance);
    const int active = onAirPlayer();
    const int standby = standbyPlayer();
    st.insert("activeDeck", letter(active));
    st.insert("standbyDeck", letter(standby));
    const FixInfo *marker = nullptr;
    for (const auto &fix : fixes_)
        if (fix.fixedAt.isValid() && fix.fixedAt >= stationTime && (!marker || fix.fixedAt < marker->fixedAt))
            marker = &fix;
    if (marker) {
        st.insert("markerAt", marker->fixedAt.toMSecsSinceEpoch());
        st.insert("markerVarianceMs", marker->diffMs);
    }
    QJsonArray decks;
    QJsonValue now;
    for (int i = 0; i < kPlayers; ++i) {
        const auto *player = players_[i];
        QJsonObject deck{{"player", letter(i)}, {"playing", player->isPlaying()},
                         {"loaded", player->isLoaded()}, {"id", player->rowId}};
        if (const Row *row = rowById(player->rowId); row && player->isLoaded()) {
            const qint64 cue = player->cueFrame();
            const qint64 end = audibleEndFrame(i);
            deck.insert("title", row->item.title);
            deck.insert("artist", row->item.artist);
            deck.insert("protected", scheduleProtectedItems_.contains(row->item.id));
            deck.insert("cueMs", cue * 1000 / eter::kRate);
            deck.insert("durMs", std::max<qint64>(0, end - cue) * 1000 / eter::kRate);
            deck.insert("posMs", std::max<qint64>(0, player->position() - cue) * 1000 / eter::kRate);
            deck.insert("fileDurMs", player->duration() * 1000 / eter::kRate);
            if (player->mixOutFrame() > cue && mode_ == Auto && !customFrom_.contains(row->id) &&
                !scheduleProtectedItems_.contains(row->item.id))
                deck.insert("transitionMs", (player->mixOutFrame() - cue) * 1000 / eter::kRate);
            if (player->isPlaying()) {
                deck.insert("left", std::clamp(double(remoteDeckPeak_[i][0]), 0.0, 1.0));
                deck.insert("right", std::clamp(double(remoteDeckPeak_[i][1]), 0.0, 1.0));
            }
            QJsonArray peaks;
            for (const int amplitude : player->remotePeaks()) peaks.append(amplitude);
            if (!peaks.isEmpty()) deck.insert("peaks", peaks);
        }
        if (i == active) now = deck;
        decks.append(deck);
    }
    st.insert("decks", decks);
    st.insert("now", now);
    int conflicts = 0;
    for (const auto &fix : fixes_)
        if (fix.protectionConflict || fix.fixedConflict) ++conflicts;
    QJsonObject engineering{{"playing", anythingPlaying()}, {"recoveryHold", recoveryHold_}, {"markerConflicts", conflicts}};
    if (streams_) {
        engineering.insert("encodersActive", streams_->activeCount());
        engineering.insert("encodersConnected", streams_->onAirCount());
    }
    st.insert("engineering", engineering);
    st.insert("preflight", broadcastPreflightState());
    int firstLive = 0;
    while (firstLive < rows_.size()
           && (rows_[firstLive].state == Row::Played || rows_[firstLive].state == Row::Skipped || rows_[firstLive].state == Row::Failed))
        ++firstLive;
    QJsonArray rows;
    const int boundary = remoteQueueBoundary();
    for (int i = std::max(0, firstLive - 12); i < rows_.size() && rows.size() < 150; ++i) {
        const Row &r = rows_[i];
        const bool protectedItem = scheduleProtectedItems_.contains(r.item.id);
        QJsonObject o{{"id", r.id}, {"start", i < startText_.size() ? startText_[i] : QString()},
                      {"hour", r.playlistKey}, {"lenMs", rowAirMs(r)}, {"title", r.item.title},
                      {"artist", r.item.artist}, {"cat", r.item.categoryName}, {"color", r.item.color},
                      {"st", QLatin1String(r.parked ? "skipped" : names[r.state])}, {"player", letter(r.player)},
                      {"protected", protectedItem}, {"parked", r.parked}};
        const bool mutableRow = i >= boundary && r.state == Row::Pending && r.player < 0 &&
                                !protectedItem && !r.fixedAt.isValid() && !r.timed;
        o.insert("editable", mutableRow && !r.parked);
        o.insert("restorable", mutableRow && r.parked && r.item.enabled && !missingItems_.contains(r.item.id));
        if (r.fixedAt.isValid()) o.insert("fixed", r.fixedAt.toString("HH:mm:ss"));
        rows.append(o);
    }
    st.insert("playlist", rows);
    // A cartwall ritkán változik: félpercenként olvassuk újra.
    if (!remoteCartsAge_.isValid() || remoteCartsAge_.elapsed() > 30000) {
        QJsonArray walls;
        for (const Cartwall &w : db_->cartwalls()) {
            QJsonArray cartSlots;
            const QVector<Cart> carts = db_->carts(w.id);
            // Csak a fal rácsában látható gombok (mint a cartwallon), a gomb (vagy a fal) színével.
            QVector<Cart> bySlot(CartwallPanel::kSlots);
            for (const Cart &c : carts)
                if (c.slot >= 0 && c.slot < CartwallPanel::kSlots) bySlot[c.slot] = c;
            const QVector<CartwallPanel::Place> place = CartwallPanel::placement(bySlot, w.cols, w.rows);
            for (const Cart &c : carts) {
                if (c.slot < 0 || c.slot >= CartwallPanel::kSlots || !place[c.slot].placed) continue;
                QString label = c.label;
                if (label.isEmpty() && c.itemId) label = db_->item(c.itemId).title;
                if (label.isEmpty()) label = QFileInfo(c.path).completeBaseName();
                cartSlots.append(QJsonObject{{"s", c.slot}, {"label", label.left(40)}, {"color", c.color.isEmpty() ? w.color : c.color}});
            }
            walls.append(QJsonObject{{"id", w.id}, {"name", w.name}, {"cartSlots", cartSlots}});
            if (walls.size() >= 12) break;
        }
        remoteCarts_ = walls;
        remoteCartsAge_.restart();
    }
    st.insert("carts", remoteCarts_);
    return st;
}

// Egy ellenőrzött parancs végrehajtása (a jogot, az időt, a sorszámot és az argumentumok alakját a RemoteControl már
// ellenőrizte; itt az számít, hogy a hivatkozott sor, elem, cartwall gomb létezik-e, és változtatható-e).
Result MainWindow::remoteExecute(const remotectl::Device &dev, const QString &cmd, const QJsonObject &args)
{
    if (cmd == QLatin1String("report-hour")) {
        const auto result = remoteBroadcastReport(args.value("hour").toInt());
        return result.isEmpty() ? Result{false, TR("Nincs előnézhető sor ebben az órában."), {}}
                                : Result{true, {}, QJsonArray{result}};
    }
    if (cmd == QLatin1String("schedule-hour")) {
        const int hour = args.value("hour").toInt();
        const auto slot = eter::timing::storedHour(hour, eter::now().timeZone());
        if (!slot.isValid()) return {false, TR("Nincs előnézhető sor ebben az órában."), {}};
        const int playlist = db_->existingPlaylistForHour(hour);
        bool ok = true;
        const auto saved = playlist ? db_->playlistVersionRows(playlist, &ok) : QVector<PlaylistVersionRow>{};
        if (!ok) return {false, TR("A verzió vagy az aktuális lista nem ellenőrizhető."), {}};
        QJsonArray rows;
        for (const auto &row : saved) {
            if (rows.size() >= 120) break;
            const auto item = db_->item(row.item);
            rows.append(QJsonObject{{"title", item.title.left(140)}, {"category", item.categoryName.left(80)},
                {"durationMs", item.airMs()}, {"fixed", row.fixed}, {"parked", row.parked},
                {"protected", scheduleProtectedItems_.contains(row.item)}});
        }
        return {true, {}, QJsonArray{QJsonObject{{"hour", hour}, {"count", saved.size()}, {"rows", rows},
                                               {"generated", playlist && db_->playlistGenerated(playlist)}}}};
    }
    if (cmd == QLatin1String("version-list") || cmd == QLatin1String("version-compare") ||
        cmd == QLatin1String("version-restore")) return remotePlaylistVersion(dev, cmd, args);
    if (cmd == QLatin1String("correction-preview")) {
        const auto result = remoteCorrectionPreview(args.value("hour").toInt(), dev.id);
        return result.isEmpty() ? Result{false, TR("Nincs előnézhető sor ebben az órában."), {}}
                                : Result{true, {}, QJsonArray{result}};
    }
    if (cmd == QLatin1String("correction-apply")) return applyRemoteCorrection(dev, args);
    const int boundary = remoteQueueBoundary();
    auto editable = [this, boundary](int id, bool parked) {
        const int index = indexOfRow(id);
        if (index < boundary) return false;
        const auto &row = rows_[index];
        return row.state == Row::Pending && row.player < 0 && row.parked == parked &&
               !row.fixedAt.isValid() && !row.timed && !scheduleProtectedItems_.contains(row.item.id) &&
               (!parked || (row.item.enabled && !missingItems_.contains(row.item.id)));
    };
    auto movable = [&](int id) { return editable(id, false); };
    auto rowIds = [&](const QJsonValue &v) {
        QVector<int> ids;
        for (const QJsonValue &x : v.toArray()) ids << x.toInt();
        return ids;
    };
    if (cmd == QLatin1String("search")) {
        const QStringList words = CommandPalette::fold(args.value("q").toString()).split(QLatin1Char(' '), Qt::SkipEmptyParts);
        QJsonArray items;
        for (const Item &it : db_->items()) {
            if (!it.enabled) continue;                  // kikapcsolt elem: távolról nem adható hozzá
            const QString hay = CommandPalette::fold(it.title + QLatin1Char(' ') + it.artist);
            bool ok = !words.isEmpty();
            for (const QString &w : words)
                if (!hay.contains(w)) {
                    ok = false;
                    break;
                }
            if (!ok) continue;
            items.append(QJsonObject{{"id", it.id}, {"title", it.title}, {"artist", it.artist}, {"lenMs", double(it.durationMs)}});
            if (items.size() >= 30) break;
        }
        return Result{true, TR("keresés"), items};
    }
    if (cmd == QLatin1String("add")) {
        const Item it = db_->item(args.value("item").toInt());
        if (!it.id || !it.enabled) return Result{false, TR("nincs ilyen elem a hangtárban"), {}};
        const bool next = args.value("where").toString() == QLatin1String("next");
        int insert = boundary;
        if (!next)
            for (int i = rows_.size() - 1; i >= boundary; --i)
                if (!rows_[i].scheduled) { insert = i + 1; break; }
        appendItems({it.id}, insert);
        return Result{true, (next ? TR("következőnek: %1") : TR("a playlist végére: %1")).arg(it.title), {}};
    }
    if (cmd == QLatin1String("move")) {
        const auto ids = rowIds(args.value("rows"));
        if (std::any_of(ids.cbegin(), ids.cend(), [&](int id) { return !movable(id); })) return Result{false, TR("a sorok már nem mozdíthatók (lementek vagy adásban vannak)"), {}};
        const QJsonValue w = args.value("where");
        if (w == QLatin1String("next")) moveRows(ids, boundary);
        else if (w == QLatin1String("end")) moveRows(ids, rows_.size());
        else {
            const int to = indexOfRow(w.toInt());
            if (to < 0 || !movable(w.toInt())) return Result{false, TR("a célhely már nem létezik"), {}};
            moveRows(ids, to);
        }
        return Result{true, TR("%1 sor áthelyezve").arg(ids.size()), {}};
    }
    if (cmd == QLatin1String("remove")) {
        const auto ids = rowIds(args.value("rows"));
        if (std::any_of(ids.cbegin(), ids.cend(), [&](int id) { return !movable(id); }))
            return Result{false, TR("a sorok már nem törölhetők (lementek vagy adásban vannak)"), {}};
        for (const int id : ids) {
            db_->deleteEntry(id);
            rows_.remove(indexOfRow(id));
        }
        reconcile();
        refreshTable();
        return Result{true, TR("%1 sor törölve").arg(ids.size()), {}};
    }
    if (cmd == QLatin1String("park") || cmd == QLatin1String("restore")) {
        const auto ids = rowIds(args.value("rows"));
        const bool restore = cmd == QLatin1String("restore");
        if (std::any_of(ids.cbegin(), ids.cend(), [&](int id) { return !editable(id, restore); }))
            return Result{false, TR("A felvétel, a sor vagy a fix időpont már nem módosítható."), {}};
        parkRows(ids, !restore);
        return Result{true, restore ? TR("Parkolt elemek visszaállítása") : TR("Felvételek parkolása"), {}};
    }
    if (cmd == QLatin1String("undo")) {
        if (undo_.isEmpty() || undo_.last().remoteDevice != dev.id ||
            undo_.last().remoteRevision != remoteControlRevision())
            return Result{false, TR("nincs mit visszavonni"), {}};
        return undoLastEdit(dev.name) ? Result{true, TR("visszavonás"), {}}
            : Result{false, TR("A lista módosítása nem menthető; a változások visszavonva."), {}};
    }
    if (cmd == QLatin1String("next")) {
        next();
        return Result{true, TR("Következő"), {}};
    }
    if (cmd == QLatin1String("mode")) {
        const int kind = args.value("kind").toInt();
        setModeKind(kind);
        return Result{true, kind == 0 ? TR("Manuális") : kind == 1 ? TR("Élő asszisztált") : TR("Automata"), {}};
    }
    if (cmd == QLatin1String("auto")) {
        const bool on = args.value("on").toBool();
        setMode(on ? Auto : Assist);
        return Result{true, on ? TR("automata be") : TR("automata ki"), {}};
    }
    if (cmd == QLatin1String("cart")) {
        const int wall = args.value("wall").toInt(), slot = args.value("slot").toInt();
        bool found = false;
        QString label;
        for (const Cartwall &w : db_->cartwalls())
            if (w.id == wall)
                for (const Cart &c : db_->carts(w.id))
                    if (c.slot == slot) {
                        found = true;
                        label = c.label;
                    }
        if (!found || !cartPanel_) return Result{false, TR("nincs ilyen cartwall gomb"), {}};
        cartPanel_->selectWall(wall);
        cartPanel_->trigger(slot);
        return Result{true, TR("cartwall: %1").arg(label.isEmpty() ? QString::number(slot + 1) : label), {}};
    }
    if (cmd == QLatin1String("stop")) {
        if (remoteStop_) return Result{false, TR("a megállítás már folyamatban"), {}};
        auto *dlg = new RemoteStopDialog(dev.name, this);
        remoteStop_ = dlg;
        connect(dlg, &QDialog::finished, this, [this, name = dev.name](int result) {
            if (result == QDialog::Accepted) {
                stopAll();
                elog::warning(QStringLiteral("Távoli vezérlés"), TR("%1: minden lejátszó megállítva.").arg(name));
            } else {
                elog::info(QStringLiteral("Távoli vezérlés"), TR("%1: a megállítást a stúdióban visszavonták.").arg(name));
                say(TR("A távoli megállítás visszavonva."), 6000);
            }
        });
        dlg->show();
        dlg->raise();
        return Result{true, TR("megállítás 5 mp múlva (a stúdióban visszavonható)"), {}};
    }
    return Result{false, TR("ismeretlen parancs"), {}};
}
