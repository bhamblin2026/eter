// Távoli vezérlés böngészőből: a főablak oldala (a parancsok végrehajtása, a feltöltött állapot, az állapotsor
// „Távoli élő” kapcsolója és a távoli megállítás visszaszámlálása). A protokoll és az ellenőrzések: net/RemoteControl.
#include "i18n.h"
#include "CartwallPanel.h"
#include "PlayerWidget.h"
#include "CommandPalette.h"
#include "MainWindow.h"
#include "Theme.h"
#include "audio/Source.h"
#include "core/ErrorLog.h"
#include "db/Database.h"
#include "net/RemoteControl.h"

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
        return remoteExecute(d, cmd, args);
    };
    remoteCtl_->buildState = [this] { return remoteControlState(); };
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

// A böngészőnek feltöltött állapot: ami most szól, a playlist környéke, a cartwall gombjai.
QJsonObject MainWindow::remoteControlState()
{
    static const char *names[] = {"pending", "cued", "playing", "played", "skipped", "skipped"};
    auto letter = [](int p) { return p >= 0 && p < 3 ? QString(QLatin1Char(char('A' + p))) : QString(); };
    QJsonObject st;
    st.insert("station", QSysInfo::machineHostName());
    st.insert("auto", mode_ == Auto);
    st.insert("fixAuto", fixAutoEnabled());
    int firstLive = 0;
    while (firstLive < rows_.size()
           && (rows_[firstLive].state == Row::Played || rows_[firstLive].state == Row::Skipped || rows_[firstLive].state == Row::Failed))
        ++firstLive;
    QJsonArray rows;
    QJsonValue now;
    for (int i = std::max(0, firstLive - 3); i < rows_.size() && rows.size() < 60; ++i) {
        const Row &r = rows_[i];
        QJsonObject o{{"id", r.id}, {"start", i < startText_.size() ? startText_[i] : QString()},
                      {"lenMs", double(r.frames * 1000 / eter::kRate)}, {"title", r.item.title}, {"artist", r.item.artist},
                      {"cat", r.item.categoryName}, {"st", QLatin1String(r.parked ? "skipped" : names[r.state])}, {"player", letter(r.player)}};
        if (r.fixedAt.isValid()) o.insert("fixed", r.fixedAt.toString("HH:mm"));
        // Túllógás a HARD pont előtt: előre jelzett kihagyás (ovrSkip) vagy a belelógó elem része (a felirat a program nyelvén).
        if (const auto ov = overrun_.constFind(r.id); ov != overrun_.cend() && r.live()) {
            o.insert("ovr", ov->text);
            if (ov->skip) o.insert("ovrSkip", true);
        }
        rows.append(o);
        if (r.state == Row::Playing && r.player >= 0 && now.isNull() && !leaving(r.player)) {
            const qint64 pos = players_[r.player]->position() * 1000 / eter::kRate;
            const qint64 dur = players_[r.player]->duration() * 1000 / eter::kRate;
            QJsonObject n{{"title", r.item.title}, {"artist", r.item.artist}, {"player", letter(r.player)},
                          {"durMs", double(dur)}, {"posMs", double(pos)}};
            if (r.item.mixOutMs > 0) n.insert("mixOutMs", double(std::max<qint64>(0, r.item.mixOutMs - pos)));
            now = n;
        }
    }
    st.insert("now", now);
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
    auto movable = [this](int id) {
        const Row *r = rowById(id);
        return r && (r->state == Row::Pending || r->state == Row::Cued);
    };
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
        if (!it.id) return Result{false, TR("nincs ilyen elem a hangtárban"), {}};
        const bool next = args.value("where").toString() == QLatin1String("next");
        appendItems({it.id}, next ? firstMovable() : -1);
        return Result{true, (next ? TR("következőnek: %1") : TR("a playlist végére: %1")).arg(it.title), {}};
    }
    if (cmd == QLatin1String("move")) {
        QVector<int> ids;
        for (int id : rowIds(args.value("rows")))
            if (movable(id)) ids << id;
        if (ids.isEmpty()) return Result{false, TR("a sorok már nem mozdíthatók (lementek vagy adásban vannak)"), {}};
        const QJsonValue w = args.value("where");
        if (w == QLatin1String("next")) markNextRows(ids);
        else if (w == QLatin1String("end")) moveRows(ids, rows_.size());
        else {
            const int to = indexOfRow(w.toInt());
            if (to < 0 || !movable(w.toInt())) return Result{false, TR("a célhely már nem létezik"), {}};
            moveRows(ids, to);
        }
        return Result{true, TR("%1 sor áthelyezve").arg(ids.size()), {}};
    }
    if (cmd == QLatin1String("remove")) {
        PlaylistUndo undo(this, TR("távoli törlés"));
        int removed = 0;
        for (int id : rowIds(args.value("rows"))) {
            const int r = indexOfRow(id);
            if (r < 0 || !movable(id)) continue;
            Row &row = rows_[r];
            if (row.state == Row::Cued && row.player >= 0) players_[row.player]->eject();
            db_->deleteEntry(row.id);
            rows_.remove(r);
            ++removed;
        }
        if (!removed) return Result{false, TR("a sorok már nem törölhetők (lementek vagy adásban vannak)"), {}};
        reconcile();
        refreshTable();
        return Result{true, TR("%1 sor törölve").arg(removed), {}};
    }
    if (cmd == QLatin1String("undo")) {
        if (!undoCount()) return Result{false, TR("nincs mit visszavonni"), {}};
        undoPlaylist();
        return Result{true, TR("visszavonás"), {}};
    }
    if (cmd == QLatin1String("next")) {
        next();
        return Result{true, TR("Következő"), {}};
    }
    if (cmd == QLatin1String("auto")) {
        const bool on = args.value("on").toBool();
        setMode(on ? Auto : Assist);
        return Result{true, on ? TR("automata be") : TR("automata ki"), {}};
    }
    if (cmd == QLatin1String("fixauto")) {
        const bool on = args.value("on").toBool();
        setFixAutoEnabled(on, TR("távvezérlés: %1").arg(dev.name));
        return Result{true, on ? TR("automatikus igazítás be") : TR("automatikus igazítás ki"), {}};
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

QString MainWindow::fixAutoTestReport()
{
    QStringList out;
    auto state = [&](const char *what) {
        out << QStringLiteral("%1: be=%2 gomb=%3 menü=%4 távoli=%5").arg(QString::fromUtf8(what)).arg(fixAutoEnabled())
                   .arg(fixAutoBtn_ ? fixAutoBtn_->text() : QStringLiteral("-")).arg(fixAutoAction_ && fixAutoAction_->isChecked())
                   .arg(remoteControlState().value("fixAuto").toBool());
    };
    state("kezdetben");
    if (fixAutoBtn_) fixAutoBtn_->click();
    state("gomb után");
    runControl(QStringLiteral("fix_auto"));
    state("MIDI után");
    remotectl::Device dev;
    dev.name = QStringLiteral("Teszt telefon");
    const remotectl::Result r = remoteExecute(dev, QStringLiteral("fixauto"), QJsonObject{{"on", false}});
    out << QStringLiteral("távoli parancs: %1 %2").arg(r.ok).arg(r.msg);
    state("távoli KI után");
    if (fixAutoAction_) fixAutoAction_->trigger();
    state("menü után");
    return out.join(QLatin1Char('\n'));
}
