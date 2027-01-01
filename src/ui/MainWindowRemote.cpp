// Távoli vezérlés böngészőből: a főablak oldala (a parancsok végrehajtása, a feltöltött állapot, az állapotsor
// „Távoli élő” kapcsolója és a távoli megállítás visszaszámlálása). A protokoll és az ellenőrzések: net/RemoteControl.
#include "i18n.h"
#include "stream/StreamManager.h"
#include "audio/ProgramLogger.h"
#include "CartwallPanel.h"
#include "PlayerWidget.h"
#include "CommandPalette.h"
#include "MainWindow.h"
#include "EmergencyPlayout.h"
#include "core/RemoteLog.h"
#include "Theme.h"
#include "audio/Source.h"
#include "core/ErrorLog.h"
#include "db/Database.h"
#include "net/RemoteMic.h"
#include "net/RemoteControl.h"

#include <numeric>
#include <memory>
#include <QThread>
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
    remoteCtl_->query = [this](const QString &what, const QJsonObject &args) { return remoteQuery(what, args); };
    connect(db_, &Database::itemsChanged, this, [this] { remoteLibStale_ = true; });
    // A webes felület a program színsémáját követi (a gyári sémánál változatlan).
    remoteCtl_->styleFilter = [](const QByteArray &css) { return theme::mapColors(QString::fromUtf8(css)).toUtf8(); };

    // Állapotsor: hány eszköz, az utolsó távoli parancs, és a stúdió engedélye az élő parancsokhoz.
    remoteCtlStatus_ = new QLabel;
    remoteCtlStatus_->setObjectName("small");
    remoteLiveBtn_ = new QPushButton;
    remoteLiveBtn_->setObjectName("remoteLive");
    remoteLiveBtn_->setCheckable(true);
    remoteLiveBtn_->setFocusPolicy(Qt::NoFocus);
    remoteLiveBtn_->setToolTip(TR("Távoli élő: a párosított böngészők és a távoli szerkesztők élő parancsai (Következő, üzemmód, cartwall, megállítás) "
                                  "csak ennek bekapcsolt állapotában működnek. Indításkor mindig ki van kapcsolva."));
    statusBar()->addPermanentWidget(remoteCtlStatus_);
    statusBar()->addPermanentWidget(remoteLiveBtn_);
    connect(remoteLiveBtn_, &QPushButton::toggled, remoteCtl_, &RemoteControl::setLive);
    auto refresh = [this] {
        const bool on = remoteCtl_->config().enabled || (remoteMic_ && remoteMic_->config().enabled);
        remoteCtlStatus_->setVisible(remoteCtl_->config().enabled);
        remoteLiveBtn_->setVisible(on || remoteLiveUsers_);
        if (!on && !remoteLiveUsers_ && remoteCtl_->live()) {        // nincs kinek: ne maradjon bekapcsolva
            remoteCtl_->setLive(false);
            return;
        }
        remoteLiveBtn_->blockSignals(true);
        remoteLiveBtn_->setChecked(remoteCtl_->live());
        remoteLiveBtn_->blockSignals(false);
        remoteLiveBtn_->setText(remoteCtl_->live() ? TR("Távoli élő: BE") : TR("Távoli élő: KI"));
        QString text = remoteCtl_->running() ? TR("Távoli: %1 eszköz").arg(remoteCtl_->activeDevices()) : TR("Távoli: nem fut");
        if (!remoteLastCmd_.isEmpty()) text += QStringLiteral(" · ") + remoteLastCmd_;
        remoteCtlStatus_->setText(text);
        remoteCtlStatus_->setToolTip(remoteCtl_->statusText());
        if (remoteKill_) remoteKill_->setEnabled(on || remoteLiveUsers_);
    };
    connect(remoteCtl_, &RemoteControl::statusChanged, this, refresh);
    connect(remoteCtl_, &RemoteControl::liveChanged, this, refresh);
    connect(remoteCtl_, &RemoteControl::liveChanged, this, [this](bool on) {
        remoteLiveSince_ = on ? eter::now() : QDateTime();
        if (remote_ && remoteStateTimer_) remoteStateTimer_->start();          // a szerkesztők azonnal lássák
    });
    connect(remoteCtl_, &RemoteControl::commandDone, this, [this, refresh](const QString &dev, const QString &what, bool ok) {
        remoteLastCmd_ = QStringLiteral("%1: %2 · %3").arg(dev, what, eter::wallNow().time().toString("HH:mm:ss"));
        if (!ok) remoteLastCmd_.prepend(QStringLiteral("✕ "));
        refresh();
        say(TR("Távoli parancs – %1: %2").arg(dev, what), 6000);
        if (ok && what != TR("keresés")) rmtlog::add(dev, TR("böngésző"), TR("Távvezérlő"), what);
    });
    refresh();
}

void MainWindow::addRemoteKillAction(QMenu *menu)
{
    remoteKill_ = menu->addAction(TR("Távoli vezérlés letiltása most"), this, [this] {
        remoteCtl_->disableAll();
        remoteCtl_->setLive(false);
        say(TR("Minden távoli vezérlés letiltva."), 8000);
    });
    remoteKill_->setShortcutContext(Qt::ApplicationShortcut);
    bindShortcut(QStringLiteral("remote_kill"), remoteKill_);
    remoteKill_->setEnabled(RemoteControl::loadConfig().enabled);
}

void MainWindow::reconfigureRemoteControl()
{
    remoteCtl_->configure();
    if (remoteMic_->config().enabled) remoteMic_->configure();       // az engedélyezett hálózatok közösek
    applyShortcuts();
}

// Egy playlist-sor a böngészőnek.
QJsonObject MainWindow::remoteRow(int i) const
{
    static const char *names[] = {"pending", "cued", "playing", "played", "skipped", "skipped"};
    auto letter = [](int p) { return p >= 0 && p < 3 ? QString(QLatin1Char(char('A' + p))) : QString(); };
    const Row &r = rows_[i];
    // A hossz, ameddig szól: a kezdőponttól a végpontig.
    const qint64 fileMs = r.frames * 1000 / eter::kRate;
    const qint64 endMs = r.item.cueOutMs > 0 && (fileMs <= 0 || r.item.cueOutMs < fileMs) ? r.item.cueOutMs : fileMs;
    QJsonObject o{{"id", r.id}, {"start", i < startText_.size() ? startText_[i] : QString()},
                  {"lenMs", double(std::max<qint64>(0, endMs - r.item.cueInMs))}, {"title", r.item.title}, {"artist", r.item.artist},
                  {"cat", r.item.categoryName}, {"st", QLatin1String(r.parked ? "skipped" : names[r.state])}, {"player", letter(r.player)}};
    if (r.fixedAt.isValid()) o.insert("fixed", r.fixedAt.toString("HH:mm"));
    // Túllógás a HARD pont előtt: előre jelzett kihagyás (ovrSkip) vagy a belelógó elem része (a felirat a program nyelvén).
    if (const auto ov = overrun_.constFind(r.id); ov != overrun_.cend() && r.live()) {
        o.insert("ovr", ov->text);
        if (ov->skip) o.insert("ovrSkip", true);
    }
    if (const QString c = remoteCatColors_.value(r.item.categoryId); !c.isEmpty()) o.insert("cc", c);
    return o;
}

// A hangtár kereshető kivonata a böngészős hangtárhoz. Nagy hangtárnál a felépítése fél másodperc is lehet, ezért külön
// szálon készül; amíg nincs kész, a böngésző újra kérdez.
struct RemoteLib {
    struct E {
        int id, cat;
        QVector<int> extra;
        QString title, artist, hay, keyTitle, keyArtist;
        qint64 lenMs;
    };
    QVector<E> all;
    QVector<int> byTitle, byArtist, byNew;
};

void MainWindow::buildRemoteLib()
{
    if (remoteLibBusy_) return;
    remoteLibBusy_ = true;
    remoteLibStale_ = false;
    auto out = std::make_shared<RemoteLib>();
    const QVector<Item> items = db_->items();
    QThread *t = QThread::create([out, items] {
        out->all.reserve(items.size());
        for (const Item &it : items) {
            if (!it.enabled) continue;                      // kikapcsolt elem: távolról nem adható hozzá
            const QString ft = CommandPalette::fold(it.title), fa = CommandPalette::fold(it.artist);
            out->all.push_back({it.id, it.categoryId, it.extraCategories, it.title, it.artist, ft + QLatin1Char(' ') + fa, ft, fa, it.airEndMs()});
        }
        const auto &a = out->all;
        QVector<int> idx(a.size());
        std::iota(idx.begin(), idx.end(), 0);
        out->byTitle = out->byArtist = out->byNew = idx;
        std::sort(out->byTitle.begin(), out->byTitle.end(), [&a](int x, int y) { return a[x].keyTitle != a[y].keyTitle ? a[x].keyTitle < a[y].keyTitle : a[x].id < a[y].id; });
        std::sort(out->byArtist.begin(), out->byArtist.end(), [&a](int x, int y) {
            return a[x].keyArtist != a[y].keyArtist ? a[x].keyArtist < a[y].keyArtist : a[x].keyTitle != a[y].keyTitle ? a[x].keyTitle < a[y].keyTitle : a[x].id < a[y].id;
        });
        std::sort(out->byNew.begin(), out->byNew.end(), [&a](int x, int y) { return a[x].id > a[y].id; });
    });
    connect(t, &QThread::finished, this, [this, out] {
        remoteLib_ = out;
        remoteLibBusy_ = false;
    });
    connect(t, &QThread::finished, t, &QObject::deleteLater);
    t->start(QThread::LowPriority);
}

// A böngésző lekérdezései: „rows” a playlist egy szakasza (az állapotbeli lista elejétől számolva), „lib” a hangtár egy
// oldala, „cats” a kategóriafa.
QJsonObject MainWindow::remoteQuery(const QString &what, const QJsonObject &args)
{
    if (what == QLatin1String("rows")) {
        int first = 0;
        while (first < rows_.size() && (rows_[first].state == Row::Played || rows_[first].state == Row::Skipped || rows_[first].state == Row::Failed)) ++first;
        first = std::max(0, first - 3);
        QJsonArray rows;
        for (int i = first + args.value("from").toInt(); i < rows_.size() && rows.size() < 100; ++i) rows.append(remoteRow(i));
        return {{"from", args.value("from")}, {"rows", rows}, {"n", int(rows_.size()) - first}};
    }
    if (what == QLatin1String("hours") || what == QLatin1String("hour") || what == QLatin1String("report") || what == QLatin1String("ads")) return remoteLogQuery(what, args);
    if (what == QLatin1String("grid") || what == QLatin1String("clock")) return remoteSchedQuery(what, args);
    if (what == QLatin1String("cats")) {
        QJsonArray out;
        for (const Category &c : db_->categories()) out.append(QJsonObject{{"id", c.id}, {"name", c.label()}, {"n", c.branchCount}, {"color", c.color}});
        return {{"cats", out}};
    }
    if (!remoteLib_ || remoteLibStale_) buildRemoteLib();
    if (!remoteLib_) return {{"busy", true}};
    const RemoteLib &lib = *remoteLib_;
    const QStringList words = CommandPalette::fold(args.value("q").toString()).split(QLatin1Char(' '), Qt::SkipEmptyParts);
    const int cat = args.value("cat").toInt(), from = args.value("from").toInt();
    const QSet<int> branch = cat ? db_->categoryBranch(cat) : QSet<int>();
    const QString sort = args.value("sort").toString();
    const QVector<int> &order = sort == QLatin1String("artist") ? lib.byArtist : sort == QLatin1String("new") ? lib.byNew : lib.byTitle;
    QJsonArray items;
    int total = 0;
    for (int k : order) {
        const RemoteLib::E &e = lib.all[k];
        if (cat && !branch.contains(e.cat) && std::none_of(e.extra.begin(), e.extra.end(), [&](int c) { return branch.contains(c); })) continue;
        if (!std::all_of(words.begin(), words.end(), [&](const QString &w) { return e.hay.contains(w); })) continue;
        if (total++ < from || items.size() >= 50) continue;
        QJsonObject o{{"id", e.id}, {"title", e.title}, {"artist", e.artist}, {"lenMs", double(e.lenMs)}};
        if (const QString c = remoteCatColors_.value(e.cat); !c.isEmpty()) o.insert("cc", c);
        items.append(o);
    }
    return {{"from", from}, {"items", items}, {"n", total}};
}

// A böngészőnek feltöltött állapot: ami most szól, a playlist környéke, a cartwall gombjai.
QJsonObject MainWindow::remoteControlState()
{
    static const char *names[] = {"pending", "cued", "playing", "played", "skipped", "skipped"};
    auto letter = [](int p) { return p >= 0 && p < 3 ? QString(QLatin1Char(char('A' + p))) : QString(); };
    QJsonObject st;
    const QString stationId = db_->setting(QStringLiteral("station_name")).trimmed();
    st.insert("station", stationId.isEmpty() ? QSysInfo::machineHostName() : stationId);
    // Az állomás állapota: óraidőzítés, a lejátszók, stream, rögzítés, adatbázis, hiányzó fájlok.
    {
        const QDateTime t = eter::now();
        QJsonObject h{{"leftMs", double(3600000 - (t.time().minute() * 60000 + t.time().second() * 1000 + t.time().msec()))}};
        if (!fixes_.isEmpty()) {
            const FixInfo &f = fixes_.first();
            const Row *r = rowById(f.rowId);
            h.insert("fix", QJsonObject{{"at", f.fixedAt.toString(QStringLiteral("HH:mm:ss"))}, {"inMs", double(t.msecsTo(f.fixedAt))},
                                        {"title", r ? r->item.title : QString()}, {"diffMs", double(f.diffMs)}, {"soft", f.soft},
                                        {"ok", f.soft ? f.inWindow() : adjustAcceptable(f.diffMs)}});
        }
        st.insert("hour", h);
        st.insert("dayMs", double(t.time().msecsSinceStartOfDay()));
        QJsonArray pls;
        for (int i = 0; i < activePlayers_ && i < kPlayers; ++i) {
            const Row *r = players_[i]->isLoaded() ? rowById(players_[i]->rowId) : nullptr;
            const double tempo = players_[i]->tempo();
            auto ms = [tempo](qint64 frames) { return double(qint64(double(std::max<qint64>(0, frames)) / tempo) * 1000 / eter::kRate); };
            QJsonObject o{{"p", letter(i)}, {"title", r ? r->item.title : QString()}, {"artist", r ? r->item.artist : QString()},
                                   {"st", QLatin1String(!players_[i]->isLoaded() ? "empty" : players_[i]->isPlaying() ? (leaving(i) ? "leaving" : "playing")
                                                        : players_[i]->atCue() ? "ready" : "paused")}};
            if (players_[i]->isLoaded()) {
                // A hossz a végpontig (Cue Out), a pozíció a fájl elejétől; a cue: ahonnan indul.
                o.insert("posMs", ms(players_[i]->position()));
                o.insert("durMs", ms(players_[i]->playEnd()));
                o.insert("cueMs", ms(players_[i]->cueFrame()));
                if (r && i == onAirPlayer() && standbyPlayer() >= 0)
                    if (const qint64 mix = planFor(i, standbyPlayer()).mixOutFrames; mix > 0) o.insert("mixMs", ms(mix));
            }
            pls.append(o);
        }
        st.insert("players", pls);
        QJsonObject health{{"missing", missingInPlaylist()}, {"db", !db_->isServer() || dbOnline_}};
        if (streams_ && !streams_->encoders().isEmpty())
            health.insert("stream", QJsonObject{{"on", streams_->onAirCount()}, {"active", streams_->activeCount()}, {"error", streams_->anyError() || !streams_->downNames().isEmpty()}});
        if (logger_ && logger_->activeNow()) health.insert("rec", logger_->running());
        if (emergencyOn_) health.insert("emergency", emergencyWhy_);
        st.insert("state", QLatin1String(emergencyOn_ ? "emergency" : playoutHeld_ ? "offair" : anythingPlaying() ? "onair" : "idle"));
        st.insert("health", health);
    }
    st.insert("auto", mode_ == Auto);
    static const char *kinds[] = {"manual", "assist", "auto"};
    st.insert("mode", QLatin1String(kinds[modeKind()]));
    st.insert("modeGuard", modeGuardAsks());          // a böngésző is rákérdez a módváltásra
    st.insert("fixAuto", fixAutoEnabled());
    st.insert("endArmed", endArmed());
    if (EmergencyPlayout::enabled() && manualEmergencyList()) {
        QJsonObject o{{"on", emergencyPlaying()}};
        if (emergencyPlaying())
            if (const auto *t = emg_->current()) {
                o.insert("title", t->title);
                o.insert("artist", t->artist);
            }
        st.insert("emg", o);
    }
    int firstLive = 0;
    while (firstLive < rows_.size()
           && (rows_[firstLive].state == Row::Played || rows_[firstLive].state == Row::Skipped || rows_[firstLive].state == Row::Failed))
        ++firstLive;
    QJsonArray rows;
    QJsonValue now;
    const int from = std::max(0, firstLive - 3);
    // A lista többi része kérésre jön (remoteQuery): az állapotban csak a darabszám, a hossz és egy változásjelző van.
    {
        int waiting = 0;
        qint64 waitMs = 0;
        size_t rev = size_t(from);
        for (int i = from; i < rows_.size(); ++i) {
            const Row &r = rows_[i];
            rev = qHashMulti(rev, r.id, int(r.state), r.parked);
            if ((r.state == Row::Pending || r.state == Row::Cued) && !r.parked) {
                ++waiting;
                if (!r.overlay) waitMs += rowAirMs(r);
            }
        }
        st.insert("pl", QJsonObject{{"n", int(rows_.size()) - from}, {"wait", waiting}, {"waitMs", double(waitMs)}, {"rev", QString::number(quint64(rev), 36)}});
    }
    for (int i = from; i < rows_.size() && rows.size() < 60; ++i) {
        const Row &r = rows_[i];
        const QJsonObject o = remoteRow(i);
        rows.append(o);
        if (r.state == Row::Playing && r.player >= 0 && now.isNull() && !leaving(r.player)) {
            const double tempo = players_[r.player]->tempo();       // nyújtásnál a tényleges idő
            const qint64 pos = qint64(double(players_[r.player]->position()) / tempo) * 1000 / eter::kRate;
            const qint64 dur = qint64(double(players_[r.player]->playEnd()) / tempo) * 1000 / eter::kRate;
            QJsonObject n{{"title", r.item.title}, {"artist", r.item.artist}, {"player", letter(r.player)},
                          {"durMs", double(dur)}, {"posMs", double(pos)}};
            if (r.item.mixOutMs > 0) n.insert("mixOutMs", double(std::max<qint64>(0, qint64(double(r.item.mixOutMs) / tempo) - pos)));
            n.insert("endMs", double(onAirLeftMs()));      // automata módban a következő indulásáig
            now = n;
        }
    }
    st.insert("now", now);
    const theme::EndWarn &ew = theme::endWarn();
    st.insert("warn", QJsonObject{{"s", ew.secs}, {"p", ew.periodMs}, {"c", ew.color.name()}, {"t", theme::onColor(ew.color).name()}});
    st.insert("playlist", rows);
    // A cartwall ritkán változik: félpercenként olvassuk újra.
    if (!remoteCartsAge_.isValid() || remoteCartsAge_.elapsed() > 30000) {
        remoteCatColors_.clear();
        for (const Category &c : db_->categories())
            if (const QColor col(c.color); col.isValid()) remoteCatColors_.insert(c.id, col.name());
        QJsonArray walls;
        for (const Cartwall &w : CartwallPanel::visibleWalls(db_)) {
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
    if (cartPanel_) {
        QJsonArray on;
        for (const CartwallPanel::Sounding &c : cartPanel_->sounding()) on.append(QJsonObject{{"w", c.wall}, {"s", c.slot}, {"leftMs", double(c.leftMs)}, {"loop", c.loop}});
        st.insert("cartsOn", on);
    }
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
    if (cmd == QLatin1String("dins") || cmd == QLatin1String("dmove") || cmd == QLatin1String("ddel") || cmd == QLatin1String("dswap") || cmd == QLatin1String("dundo"))
        return remoteLogOp(dev, cmd, args);
    if (cmd.startsWith(QLatin1Char('s')) && cmd != QLatin1String("search") && cmd != QLatin1String("stop")) return remoteSchedOp(dev, cmd, args);
    if (cmd == QLatin1String("micair")) return remoteMic_->selfAir(dev, args.value("on").toBool());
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
        if (args.value("where").isDouble()) {                    // egy adott sor elé
            const int to = indexOfRow(args.value("where").toInt());
            if (to < 0 || !movable(args.value("where").toInt())) return Result{false, TR("a célhely már nem létezik"), {}};
            if (const QString bad = lockProblem({}, to, 0, false); !bad.isEmpty()) return Result{false, bad + TR(": a stúdióban oldható fel."), {}};
            appendItems({it.id}, to);
            return Result{true, TR("beszúrva: %1").arg(it.title), {}};
        }
        if (const QString bad = lockProblem({}, next ? firstMovable() : std::max(firstMovable(), 0), 0, false); !bad.isEmpty()) return Result{false, bad + TR(": a stúdióban oldható fel."), {}};
        appendItems({it.id}, next ? firstMovable() : -1);
        return Result{true, (next ? TR("következőnek: %1") : TR("a playlist végére: %1")).arg(it.title), {}};
    }
    if (cmd == QLatin1String("move")) {
        QVector<int> ids;
        for (int id : rowIds(args.value("rows")))
            if (movable(id)) ids << id;
        if (ids.isEmpty()) return Result{false, TR("a sorok már nem mozdíthatók (lementek vagy adásban vannak)"), {}};
        const QJsonValue w = args.value("where");
        if (const QString bad = lockProblem(ids, w == QLatin1String("next") ? firstMovable() : w == QLatin1String("end") ? int(rows_.size()) : indexOfRow(w.toInt()), 0, true); !bad.isEmpty())
            return Result{false, bad + TR(": a stúdióban oldható fel."), {}};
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
        if (const QString bad = lockProblem(rowIds(args.value("rows")), -1, 0, false); !bad.isEmpty()) return Result{false, bad + TR(": a stúdióban oldható fel."), {}};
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
        nextNow();
        return Result{true, TR("Következő"), {}};
    }
    if (cmd == QLatin1String("fadego")) {
        fadeAndGo();
        return Result{true, TR("FADE + GO"), {}};
    }
    if (cmd == QLatin1String("end")) {
        toggleEndAfter();
        return Result{true, endArmed() ? TR("END: be") : TR("END: ki"), {}};
    }
    // Külön parancsok egy lejátszóra, mint a stúdióban a gombjai: indítás, kiúsztatás, vissza a kezdőpontra (CUE).
    if (cmd == QLatin1String("play") || cmd == QLatin1String("fade") || cmd == QLatin1String("cue")) {
        const QString letterArg = args.value("player").toString();
        const int i = letterArg.isEmpty() ? -1 : letterArg.at(0).unicode() - 'A';
        if (i < 0 || i >= kPlayers || !players_[i]->isLoaded()) return Result{false, TR("a(z) %1 lejátszó üres").arg(letterArg), {}};
        const bool playing = players_[i]->isPlaying();
        if (cmd == QLatin1String("play")) {
            if (playing) return Result{false, TR("a(z) %1 lejátszó már szól").arg(letterArg), {}};
            players_[i]->play();
            return Result{true, TR("%1: lejátszás").arg(letterArg), {}};
        }
        if (cmd == QLatin1String("fade")) {
            if (!playing) return Result{false, TR("a(z) %1 lejátszó nem szól").arg(letterArg), {}};
            players_[i]->fadeOut(fadeMs_);
            return Result{true, TR("%1: kiúsztatás").arg(letterArg), {}};
        }
        if (playing) return Result{false, TR("a(z) %1 lejátszó szól: előbb úsztasd ki").arg(letterArg), {}};
        players_[i]->heldByUser = true;
        players_[i]->stop();                             // vissza a kezdőpontra, készenlétbe
        return Result{true, TR("%1: a kezdőponton").arg(letterArg), {}};
    }
    if (cmd == QLatin1String("auto")) {
        const bool on = args.value("on").toBool();
        modeSource_ = TR("távvezérlés: %1").arg(dev.name);
        setMode(on ? Auto : Assist);
        modeSource_.clear();
        return Result{true, on ? TR("automata be") : TR("automata ki"), {}};
    }
    if (cmd == QLatin1String("mode")) {
        const QString k = args.value("kind").toString();
        const int kind = k == QLatin1String("manual") ? 0 : k == QLatin1String("assist") ? 1 : 2;
        QString why;
        if (kind != modeKind() && !args.value("confirm").toBool() && modeGuardAsks(&why))
            return Result{false, TR("a módváltást meg kell erősíteni: %1").arg(why), {}};
        modeSource_ = TR("távvezérlés: %1").arg(dev.name);
        setModeKind(kind);
        modeSource_.clear();
        return Result{true, TR("üzemmód: %1").arg(modeName(kind)), {}};
    }
    if (cmd == QLatin1String("emergency")) {
        const bool on = args.value("on").toBool();
        if (on == emergencyPlaying()) return Result{false, on ? TR("a vészhelyzeti műsor már szól") : TR("nem szól vészhelyzeti műsor"), {}};
        if (!on) return backToNormal(true) ? Result{true, TR("vissza a normál műsorra"), {}} : Result{false, TR("a normál műsorban most nincs lejátszható elem"), {}};
        if (!EmergencyPlayout::enabled() || !startEmergencyProgramme(EmergencyPlayout::Manual, manualEmergencyList(), true)) return Result{false, TR("a vészhelyzeti műsor nem indult el"), {}};
        return Result{true, TR("vészhelyzeti műsor: %1").arg(emg_->listName()), {}};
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
        for (const Cartwall &w : CartwallPanel::visibleWalls(db_))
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
    if (cmd == QLatin1String("cartstop")) {
        if (!cartPanel_ || !cartPanel_->anyPlaying()) return Result{false, TR("a cartwallon nem szól semmi"), {}};
        cartPanel_->stopAll(150);
        return Result{true, TR("cartwall: mind leállítva"), {}};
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
                   .arg(fixAutoBtn_ ? fixAutoBtn_->accessibleName() : QStringLiteral("-")).arg(fixAutoAction_ && fixAutoAction_->isChecked())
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
