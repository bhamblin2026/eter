// A távoli szerkesztő élő vezérlése, a műsort érintő beállítások lapja, és az élő playlist nézetei (normál, tömör, kártya).
#include "core/StationTime.h"
#include "RemoteEditor.h"
#include "PlaylistTable.h"
#include "SettingsProgram.h"
#include "MainWindow.h"
#include "MixEditorPage.h"
#include "Theme.h"
#include "Widgets.h"
#include "i18n.h"

#include <QButtonGroup>
#include <QCheckBox>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QJsonArray>
#include <QLabel>
#include <QMenu>
#include <QMessageBox>
#include <QPainter>
#include <QPainterPath>
#include <QPushButton>
#include <QScrollArea>
#include <QSettings>
#include <QStackedWidget>
#include <QStyledItemDelegate>
#include <QTimer>
#include <QToolButton>
#include <QVBoxLayout>

// ---- élő vezérlés

QWidget *RemoteEditorWindow::buildLive()
{
    liveBar_ = new QFrame;
    liveBar_->setObjectName("liveBar");
    auto *h = new QHBoxLayout(liveBar_);
    h->setContentsMargins(12, 2, 12, 8);
    h->setSpacing(8);
    liveState_ = new QLabel;
    liveState_->setMinimumWidth(200);
    h->addWidget(liveState_);
    auto add = [&](const QString &text, const QString &name, const QString &tip) {
        auto *b = new QPushButton(text);
        b->setObjectName(name);
        b->setToolTip(tip);
        b->setFocusPolicy(Qt::NoFocus);              // a szóköz vagy az Enter ne indítson élő parancsot
        h->addWidget(b);
        return b;
    };
    auto *next = add(TR("Következő"), QStringLiteral("liveNext"), TR("A következő elem indítása a stúdióban"));
    auto *fade = add(TR("Kiúsztatás"), QStringLiteral("liveFade"), TR("Az adásban lévő elem kiúsztatása"));
    auto *seg = new QFrame;
    seg->setObjectName("segment");
    auto *sl = new QHBoxLayout(seg);
    sl->setContentsMargins(2, 2, 2, 2);
    sl->setSpacing(2);
    static const char *kinds[] = {"manual", "assist", "auto"};
    for (int k = 0; k < 3; ++k) {
        auto *b = new QToolButton;
        b->setText(MainWindow::modeName(k));
        b->setCheckable(true);
        b->setFocusPolicy(Qt::NoFocus);
        b->setToolTip(TR("Üzemmód a stúdióban: %1").arg(MainWindow::modeName(k)));
        connect(b, &QToolButton::clicked, this, [this, k] {
            showLiveMode();                          // a gomb a playout állapotát mutatja: akkor vált, ha ott is váltott
            liveCommand(QStringLiteral("mode"), QJsonObject{{"kind", QLatin1String(kinds[k])}});
        });
        liveMode_[k] = b;
        sl->addWidget(b);
    }
    h->addWidget(seg);
    auto *carts = add(TR("Cartwall"), QStringLiteral("liveCarts"), TR("A stúdió cartwalljának gombjai"));
    auto *menu = new QMenu(carts);
    carts->setMenu(menu);
    connect(menu, &QMenu::aboutToShow, this, [this, menu] {
        // A legutóbb kapott gombok azonnal; a friss lista a következő nyitásra.
        menu->clear();
        if (liveCarts_.isEmpty()) menu->addAction(TR("Nincs cartwall gomb."))->setEnabled(false);
        for (const QJsonValue &w : std::as_const(liveCarts_)) {
            QMenu *m = liveCarts_.size() == 1 ? menu : menu->addMenu(w["name"].toString());
            for (const QJsonValue &s : w["cartSlots"].toArray()) {
                QPixmap pm(12, 12);
                pm.fill(QColor(s["color"].toString()).isValid() ? QColor(s["color"].toString()) : theme::blue);
                m->addAction(QIcon(pm), s["label"].toString().replace(QLatin1Char('&'), QStringLiteral("&&")), this, [this, wall = w["id"].toInt(), slot = s["s"].toInt()] {
                    liveCommand(QStringLiteral("cart"), QJsonObject{{"wall", wall}, {"slot", slot}});
                });
            }
        }
        loadLiveCarts();
    });
    h->addStretch(1);
    auto *vt = add(QStringLiteral("● ") + TR("Voice track…"), QStringLiteral("liveVt"), TR("Voice track felvétele két elem közé a Mix editorban (az élő vezérlés engedélye nem kell hozzá)"));
    auto *stop = add(TR("Megállítás"), QStringLiteral("liveStop"), TR("Minden lejátszó leáll a stúdióban, 5 mp múlva; addig a stúdióban visszavonható"));
    stop->setProperty("danger", true);
    connect(next, &QPushButton::clicked, this, [this] { liveCommand(QStringLiteral("next"), {}, onAirRow()); });
    connect(fade, &QPushButton::clicked, this, [this] {
        for (const Row &r : std::as_const(rows_))
            if (r.entry.id == onAirRow() && r.player >= 0) {
                liveCommand(QStringLiteral("fade"), QJsonObject{{"player", QString(QChar('A' + r.player))}}, r.entry.id);
                return;
            }
        say(TR("Most nem szól semmi."));
    });
    connect(vt, &QPushButton::clicked, this, [this] { showPage(Mix); });
    connect(stop, &QPushButton::clicked, this, [this] {
        if (QMessageBox::question(this, TR("Megállítás"), TR("Leállítod az adást a stúdióban? Minden lejátszó megáll 5 mp múlva; addig a stúdióban visszavonható."),
                                  QMessageBox::Yes | QMessageBox::No, QMessageBox::No) == QMessageBox::Yes)
            liveCommand(QStringLiteral("stop"), {});
    });
    liveButtons_ = {next, fade, carts, stop, liveMode_[0], liveMode_[1], liveMode_[2]};
    connect(now_, &RemoteNowPanel::command, this, [this](int player, const QString &cmd) {
        for (const Row &r : std::as_const(rows_))
            if (r.player == player && (r.state == QLatin1String("playing") || r.state == QLatin1String("cued"))) {
                liveCommand(cmd, QJsonObject{{"player", QString(QChar('A' + player))}}, r.entry.id);
                return;
            }
    });
    updateLive();
    return liveBar_;
}

int RemoteEditorWindow::onAirRow() const
{
    int id = 0;
    for (const Row &r : rows_)
        if (r.state == QLatin1String("playing") && r.player >= 0 && !r.leaving) id = r.entry.id;
    return id;
}

// row: arra az elemre szól, amelyik itt látszik; ha közben más került a helyére, a playout nem hajtja végre (−1: nem számít).
void RemoteEditorWindow::liveCommand(const QString &cmd, const QJsonObject &args, int row)
{
    QJsonObject o{{"cmd", cmd}, {"args", args}, {"at", eter::iso(eter::now(), true)}};
    if (row >= 0) o.insert("row", row);
    send(QStringLiteral("live"), o, [this, cmd, args](const QJsonObject &r) {
        if (!r.value("ok").toBool()) return;                 // a hibát az onMessage kiírja
        if (const QString why = r.value("confirm").toString(); !why.isEmpty()) {
            QTimer::singleShot(0, this, [this, why, cmd, args] {       // a válasz feldolgozása után
                if (QMessageBox::question(this, TR("Üzemmód váltása"), TR("Biztosan váltasz? A stúdióban most: %1.").arg(why), QMessageBox::Yes | QMessageBox::No,
                                          QMessageBox::No)
                    != QMessageBox::Yes)
                    return;
                QJsonObject again = args;
                again.insert("confirm", true);
                liveCommand(cmd, again);
            });
            return;
        }
        say(TR("A stúdióban: %1").arg(r.value("msg").toString()));
    });
}

void RemoteEditorWindow::loadLiveCarts()
{
    if (!online_ || !client_->can(QStringLiteral("live"))) return;
    send(QStringLiteral("carts"), {}, [this](const QJsonObject &r) { if (r.value("ok").toBool()) liveCarts_ = r.value("walls").toArray(); });
}

void RemoteEditorWindow::showLiveMode()
{
    const int kind = lastState_.value("modeKind").toInt(-1);
    for (int k = 0; k < 3; ++k) liveMode_[k]->setChecked(online_ && k == kind);
}

void RemoteEditorWindow::updateLive()
{
    if (!liveBar_) return;
    const bool may = client_->can(QStringLiteral("live"));
    const bool on = online_ && may && lastState_.value("live").toBool();
    liveBar_->setVisible(may);
    now_->setControls(may, on);
    for (QWidget *w : std::as_const(liveButtons_)) w->setEnabled(on);
    if (may && online_ && on != liveWasOn_) say(on ? TR("A stúdióban bekapcsolták a Távoli élőt.") : TR("A stúdióban a Távoli élő ki van kapcsolva."));
    liveWasOn_ = on;
    showLiveMode();
    liveState_->setText(on ? QStringLiteral("<b>%1</b><br><small>%2</small>").arg(TR("Távoli élő: BE"), TR("a stúdióban engedélyezték %1-kor").arg(lastState_.value("liveSince").toString()))
                           : QStringLiteral("<b>%1</b><br><small>%2</small>").arg(TR("Távoli élő: KI"), TR("a stúdióban kell bekapcsolni")));
    liveState_->setStyleSheet(QStringLiteral("color: %1;").arg(on ? theme::green.name() : QStringLiteral("#8a93a0")));
}

// ---- beállítások

QWidget *RemoteEditorWindow::buildSettings()
{
    settingsHost_ = new QWidget;
    auto *v = new QVBoxLayout(settingsHost_);
    v->setContentsMargins(0, 0, 0, 0);
    v->setSpacing(6);
    auto *top = new QHBoxLayout;
    auto *seg = new QFrame;
    seg->setObjectName("segment");
    auto *sl = new QHBoxLayout(seg);
    sl->setContentsMargins(2, 2, 2, 2);
    sl->setSpacing(2);
    settingsTabs_ = new QButtonGroup(this);
    const QString names[] = {TR("Automatikus mix"), TR("Playlist")};
    for (int i = 0; i < 2; ++i) {
        auto *b = new QToolButton;
        b->setText(names[i]);
        b->setCheckable(true);
        b->setChecked(i == 0);
        settingsTabs_->addButton(b, i);
        sl->addWidget(b);
    }
    top->addWidget(seg);
    top->addSpacing(12);
    auto *hint = new QLabel(TR("A playout műsort érintő beállításai. A hangeszközök, a hálózat és a jelszavak csak a stúdió gépén állíthatók."));
    hint->setObjectName("small");
    hint->setWordWrap(true);
    top->addWidget(hint, 1);
    v->addLayout(top);
    settingsChangedBar_ = new QFrame;
    settingsChangedBar_->setObjectName("conflictBar");
    settingsChangedBar_->setStyleSheet(QStringLiteral("#conflictBar { background: #3a2c10; border: 1px solid #f5a524; border-radius: 4px; } #conflictBar QLabel { color: #ffd58a; }"));
    auto *cl = new QHBoxLayout(settingsChangedBar_);
    cl->setContentsMargins(12, 6, 8, 6);
    cl->addWidget(new QLabel(TR("Ezeket a beállításokat közben máshol módosították. A lap még a régi értékeket mutatja.")), 1);
    auto *again = new QPushButton(TR("Frissítés"));
    cl->addWidget(again);
    settingsChangedBar_->hide();
    v->addWidget(settingsChangedBar_);
    settingsStack_ = new QStackedWidget;
    v->addWidget(settingsStack_, 1);
    connect(again, &QPushButton::clicked, this, &RemoteEditorWindow::fillSettings);
    connect(settingsTabs_, &QButtonGroup::idClicked, settingsStack_, &QStackedWidget::setCurrentIndex);
    connect(mirror_, &remsync::Mirror::programSettingsChanged, this, [this] {
        mix_->reloadSmartMix();
        if (!settingsStack_->count()) return;
        // Akinek épp nyitva van a lap, annak a félbehagyott módosítása nem vész el: ő dönt a frissítésről.
        if (stack_->currentWidget() == settingsHost_) settingsChangedBar_->show();
        else fillSettings();
    });
    return settingsHost_;
}

void RemoteEditorWindow::fillSettings()
{
    settingsChangedBar_->hide();
    if (!client_->can(QStringLiteral("settings"))) return;
    const int at = std::max(0, settingsTabs_->checkedId());
    while (settingsStack_->count()) {
        QWidget *w = settingsStack_->widget(0);
        settingsStack_->removeWidget(w);
        w->deleteLater();
    }
    const ProgramSettings host{db_, std::clamp(lastState_.value("players").toInt(3), 1, 8), [this] {
                                   mix_->reloadSmartMix();
                                   mirror_->flushSoon();
                               }};
    for (int i = 0; i < 2; ++i) {
        auto *s = new QScrollArea;
        s->setWidgetResizable(true);
        s->setFrameShape(QFrame::NoFrame);
        auto *page = new QWidget;
        page->setObjectName("settingsPage");
        page->setMaximumWidth(900);
        auto *l = new QVBoxLayout(page);
        l->setContentsMargins(14, 14, 14, 10);
        l->setSpacing(10);
        // A lap a saját vezérlőinek gazdája: az újraépítéskor a kapcsolataik is megszűnnek.
        if (i == 0) buildMixSettings(page, l, host);
        else buildPlaylistSettings(page, l, host);
        s->setWidget(page);
        settingsStack_->addWidget(s);
    }
    settingsStack_->setCurrentIndex(at);
}

// ---- a playlist nézetei

// A normál (kétsoros) és a kártya nézet rajza; a tömör nézet a táblázat saját sorai.
class RemoteRowDelegate : public QStyledItemDelegate {
public:
    RemoteRowDelegate(RemoteEditorWindow *w, QObject *parent) : QStyledItemDelegate(parent), w_(w) {}
    void paint(QPainter *p, const QStyleOptionViewItem &o, const QModelIndex &i) const override
    {
        if (!w_->paintRow(p, o, i)) QStyledItemDelegate::paint(p, o, i);
    }
private:
    RemoteEditorWindow *w_;
};

QWidget *RemoteEditorWindow::buildViewSwitch()
{
    auto *seg = new QFrame;
    seg->setObjectName("segment");
    auto *l = new QHBoxLayout(seg);
    l->setContentsMargins(2, 2, 2, 2);
    l->setSpacing(2);
    const QString names[3] = {TR("Normál"), TR("Tömör"), TR("Kártya")};
    for (int k = 0; k < 3; ++k) {
        auto *b = new QToolButton;
        b->setText(names[k]);
        b->setCheckable(true);
        b->setFocusPolicy(Qt::NoFocus);
        b->setAccessibleName(TR("Playlist-nézet: %1").arg(names[k]));
        connect(b, &QToolButton::clicked, this, [this, k] { setPlaylistView(k); });
        viewBtn_[k] = b;
        l->addWidget(b);
    }
    return seg;
}

void RemoteEditorWindow::setPlaylistView(int view)
{
    playlistView_ = std::clamp(view, 0, 2);
    QSettings().setValue(QStringLiteral("remote/playlistView"), playlistView_);
    for (int k = 0; k < 3; ++k) viewBtn_[k]->setChecked(k == playlistView_);
    if (!rowDelegate_) table_->setItemDelegate(rowDelegate_ = new RemoteRowDelegate(this, table_));
    const bool card = playlistView_ == 2;
    for (int c : {0, 2, 3}) table_->setColumnHidden(c, card);
    table_->horizontalHeader()->setVisible(!card);
    const int h = card ? 72 : playlistView_ == 0 ? 48 : 30;
    table_->verticalHeader()->setDefaultSectionSize(h);
    for (int r = 0; r < table_->rowCount(); ++r) table_->setRowHeight(r, h);
    table_->viewport()->update();
    if (table_->currentRow() >= 0) table_->scrollTo(table_->currentIndex());
}

bool RemoteEditorWindow::paintRow(QPainter *p, const QStyleOptionViewItem &o, const QModelIndex &at) const
{
    if (playlistView_ == 1 || at.row() >= rows_.size() || at.column() != 1) return false;
    const Row &r = rows_[at.row()];
    const Item &it = r.entry.item;
    const bool selected = o.state & QStyle::State_Selected, dim = !live(at.row()), playing = r.state == QLatin1String("playing");
    QColor cat(it.color);
    if (!cat.isValid()) cat = theme::c("#8a93a0");
    const QColor bg = at.data(Qt::BackgroundRole).value<QBrush>().color(), fg = at.data(Qt::ForegroundRole).value<QBrush>().color();
    const QString title = (overlayActive(at.row()) ? QStringLiteral("↳ ") : QString()) + it.title;
    QStringList sub;
    if (!it.artist.isEmpty()) sub << it.artist;
    if (!it.categoryName.isEmpty()) sub << it.categoryName;
    QFont big = table_->font(), small = table_->font();
    big.setWeight(QFont::DemiBold);
    small.setPixelSize(12);
    const QColor subColor = theme::c("#9aa3af");
    p->save();
    p->setRenderHint(QPainter::Antialiasing);
    if (playlistView_ == 0) {
        const QRect b = o.rect;
        if (bg.alpha()) p->fillRect(b, bg);
        if (selected) p->fillRect(b, o.palette.color(QPalette::Highlight));
        if (dim) p->setOpacity(0.6);
        p->fillRect(QRect(b.left(), b.top() + 6, 4, b.height() - 12), cat);
        const QRect t = b.adjusted(12, 5, -8, -5);
        p->setFont(big);
        p->setPen(fg);
        p->drawText(QRect(t.left(), t.top(), t.width(), t.height() / 2 + 1), Qt::AlignLeft | Qt::AlignVCenter, QFontMetrics(big).elidedText(title, Qt::ElideRight, t.width()));
        p->setFont(small);
        p->setPen(subColor);
        p->drawText(QRect(t.left(), t.center().y() + 1, t.width(), t.height() / 2), Qt::AlignLeft | Qt::AlignVCenter,
                    QFontMetrics(small).elidedText(sub.join(QStringLiteral(" · ")), Qt::ElideRight, t.width()));
        p->restore();
        return true;
    }
    // Kártya: balra a kezdés, jobbra a lekerekített kártya, alján a haladás.
    p->setFont(small);
    p->setPen(playing ? theme::amberSoft : theme::c("#c3c8d0"));
    p->drawText(QRect(o.rect.left() + 8, o.rect.top(), 66, o.rect.height()), Qt::AlignLeft | Qt::AlignVCenter, r.start);
    const QRect card = o.rect.adjusted(78, 4, -8, -4);
    QPainterPath path;
    path.addRoundedRect(card, 6, 6);
    p->setClipPath(path);
    if (dim) p->setOpacity(0.6);
    p->fillRect(card, bg.alpha() ? bg : theme::c("#23272f"));
    p->fillRect(QRect(card.left(), card.top(), 6, card.height()), cat);
    if (playing && r.durMs > 0) {
        const qint64 pos = r.posMs + stateAge_.elapsed();
        p->fillRect(QRect(card.left(), card.bottom() - 4, card.width(), 5), QColor(0, 0, 0, 90));
        p->fillRect(QRect(card.left(), card.bottom() - 4, int(card.width() * std::clamp(double(pos) / double(r.durMs), 0.0, 1.0)), 5), theme::amber);
    }
    p->setClipping(false);
    const QString status = table_->item(at.row(), 3) ? table_->item(at.row(), 3)->text() : QString();
    const QString length = table_->item(at.row(), 2) ? table_->item(at.row(), 2)->text() : QString();
    const QRect inner = card.adjusted(18, 8, -14, -10);
    const int side = std::max(QFontMetrics(small).horizontalAdvance(status), 60) + 6;
    big.setPixelSize(17);
    p->setFont(big);
    p->setPen(theme::c(QColor(Qt::white)));
    p->drawText(QRect(inner.right() - side, inner.top(), side, inner.height() / 2), Qt::AlignRight | Qt::AlignVCenter, length);
    const int w = inner.width() - side - 10;
    p->setPen(playing ? theme::amberSoft : theme::text);
    p->drawText(QRect(inner.left(), inner.top(), w, inner.height() / 2), Qt::AlignLeft | Qt::AlignVCenter, QFontMetrics(big).elidedText(title, Qt::ElideRight, w));
    p->setFont(small);
    p->setPen(fg);
    p->drawText(QRect(inner.right() - side, inner.center().y(), side, inner.height() / 2), Qt::AlignRight | Qt::AlignVCenter, status);
    p->setPen(theme::c("#c3c8d0"));
    p->drawText(QRect(inner.left(), inner.center().y(), w, inner.height() / 2), Qt::AlignLeft | Qt::AlignVCenter,
                QFontMetrics(small).elidedText(sub.join(QStringLiteral(" · ")), Qt::ElideRight, w));
    if (selected || playing) {
        p->setPen(QPen(selected ? theme::c(QColor(255, 255, 255, 170)) : QColor(245, 165, 36, 150), 1));
        p->setBrush(Qt::NoBrush);
        p->drawPath(path);
    }
    p->restore();
    return true;
}

// ---- Fejlesztői ellenőrzés (ETER_SYNC129_TEST: mappa; ETER_SYNC129_ROLE: a = a teljes forgatókönyv, c = jog nélkül)

#include <QApplication>
#include <QStatusBar>
#include <QDoubleSpinBox>
#include <QEventLoop>
#include <QFile>
#include <QSpinBox>

void RemoteEditorWindow::sync129Test(const QString &dir)
{
    const QString role = qEnvironmentVariable("ETER_SYNC129_ROLE", "a");
    auto p = [&](const QString &t) { std::printf("[%s] %s\n", qPrintable(role), qPrintable(t)); std::fflush(stdout); };
    auto wait = [](int ms) { QEventLoop l; QTimer::singleShot(ms, &l, &QEventLoop::quit); l.exec(); };
    auto until = [&](const std::function<bool()> &f, int ms) { for (int t = 0; t < ms && !f(); t += 50) wait(50); return f(); };
    auto state = [&](const char *w) {
        QStringList l;
        for (const Row &r : std::as_const(rows_))
            if (r.player >= 0) l << QStringLiteral("%1=%2%3 „%4”").arg(QChar('A' + r.player)).arg(r.state, r.leaving ? QStringLiteral("(úszik)") : QString(), r.entry.item.title);
        p(QStringLiteral("%1: mód %2, élő %3 | %4 | %5").arg(QString::fromUtf8(w)).arg(lastState_.value("modeKind").toInt()).arg(lastState_.value("live").toBool()).arg(l.join(QStringLiteral(", ")), status_->text()));
    };
    connect(this, &RemoteEditorWindow::opAnswered, this, [p](int, bool ok, const QString &e) { if (!ok) p(QStringLiteral("hiba: ") + e); });
    connect(mirror_, &remsync::Mirror::refused, this, [p](const QString &w) { p(QStringLiteral("elutasítva: ") + w); });
    if (!until([&] { return mirror_->synced() && !rows_.isEmpty(); }, 60000)) {
        p(QStringLiteral("NINCS MÁSOLAT"));
        return;
    }
    wait(600);
    p(QStringLiteral("jogok: %1; sáv: %2, Beállítások lap: %3").arg(client_->perms().join(QLatin1Char(','))).arg(liveBar_->isVisibleTo(this)).arg(tabs_->button(Settings)->isVisibleTo(this)));
    if (role == QLatin1String("c")) {
        for (const char *cmd : {"next", "stop", "mode"}) liveCommand(QLatin1String(cmd), QJsonObject{{"kind", "manual"}});
        send(QStringLiteral("carts"), {});
        db_->setSetting("smart_mix", "0");
        wait(1500);
        return;
    }
    state("kezdetben");
    p(QStringLiteral("gombok élnek: %1").arg(liveButtons_.first()->isEnabled()));
    liveCommand(QStringLiteral("next"), {}, onAirRow());
    wait(600);
    { QFile f(dir + QStringLiteral("/elo")); f.open(QIODevice::WriteOnly); }
    p(QStringLiteral("élő bekapcsolva: %1; gombok élnek: %2; %3").arg(until([&] { return lastState_.value("live").toBool(); }, 4000)).arg(liveButtons_.first()->isEnabled())
          .arg(liveState_->text()));
    grab().save(dir + QStringLiteral("/elo.png"));
    if (!onAirRow()) emit now_->command(0, QStringLiteral("play"));
    wait(1500);
    state("indítás után");
    findChild<QPushButton *>(QStringLiteral("liveNext"))->click();
    wait(1500);
    state("Következő után");
    liveCommand(QStringLiteral("next"), {}, 999999);         // közben más szól
    wait(400);
    QJsonObject late{{"cmd", "next"}, {"at", eter::iso(eter::now().addSecs(-20), true)}};
    send(QStringLiteral("live"), late);
    wait(400);
    findChild<QPushButton *>(QStringLiteral("liveFade"))->click();
    wait(700);
    state("Kiúsztatás után");
    wait(3000);
    state("kicsit később");
    // CUE, cartwall gomb, módváltás kérdéssel, megállítás és visszavonása
    QJsonArray add;
    for (const Item &it : db_->items()) if (it.title.startsWith(QStringLiteral("song")) && add.size() < 4) { add.append(it.id); add.append(it.id); }
    send(QStringLiteral("insert"), QJsonObject{{"items", add}, {"before", 0}});
    wait(1500);
    state("új elemek után");
    auto on = [&](const char *want) { for (const Row &r : std::as_const(rows_)) if (r.player >= 0 && r.state == QLatin1String(want)) return r.player; return -1; };
    if (on("cued") >= 0) { emit now_->command(on("cued"), QStringLiteral("cue")); wait(500); p(QStringLiteral("CUE: ") + statusBar()->currentMessage()); }
    if (on("cued") >= 0) { emit now_->command(on("cued"), QStringLiteral("play")); wait(800); }
    state("▶ után");
    setPlaylistView(2);
    wait(300);
    grab().save(dir + QStringLiteral("/kartya-elo.png"));
    setPlaylistView(0);
    wait(200);
    grab().save(dir + QStringLiteral("/normal-elo.png"));
    setPlaylistView(1);
    if (on("playing") >= 0) { emit now_->command(on("playing"), QStringLiteral("cue")); wait(500); }
    liveCommand(QStringLiteral("cart"), QJsonObject{{"wall", liveCarts_.isEmpty() ? 1 : liveCarts_.first()["id"].toInt()}, {"slot", 0}});
    wait(500);
    p(QStringLiteral("cart: ") + statusBar()->currentMessage());
    liveCommand(QStringLiteral("cart"), QJsonObject{{"wall", 1}, {"slot", 77}});
    wait(400);
    // Átmenet közben a módváltás kérdez: először Nem, aztán Igen.
    findChild<QPushButton *>(QStringLiteral("liveNext"))->click();
    wait(500);
    for (auto b : {QMessageBox::No, QMessageBox::Yes}) {
        bool asked = false;
        QTimer t;
        connect(&t, &QTimer::timeout, this, [&] {
            if (auto *q = qobject_cast<QMessageBox *>(QApplication::activeModalWidget())) {
                if (!asked) p(QStringLiteral("kérdés: ") + q->text());
                asked = true;
                q->button(b)->click();
            }
        });
        t.start(50);
        liveMode_[2]->click();
        wait(900);
        t.stop();
        p(QStringLiteral("kérdezett: %1, mód: %2, gombok: %3%4%5").arg(asked).arg(lastState_.value("modeKind").toInt()).arg(liveMode_[0]->isChecked()).arg(liveMode_[1]->isChecked()).arg(liveMode_[2]->isChecked()));
    }
    { QFile f(dir + QStringLiteral("/visszavon")); f.open(QIODevice::WriteOnly); }
    liveCommand(QStringLiteral("stop"), {});
    wait(6500);
    state("visszavont megállítás után");
    liveCommand(QStringLiteral("mode"), QJsonObject{{"kind", "auto"}, {"confirm", true}});
    wait(700);
    state("automata");
    liveCommand(QStringLiteral("mode"), QJsonObject{{"kind", "manual"}, {"confirm", true}});
    wait(700);
    state("manuális");
    p(QStringLiteral("cartwall gombok: %1").arg(liveCarts_.size()));
    liveCommand(QStringLiteral("torol"), {});
    liveCommand(QStringLiteral("play"), QJsonObject{{"player", "ZZ"}});
    wait(500);
    // ---- nézetek
    for (int v = 0; v < 3; ++v) {
        setPlaylistView(v);
        wait(300);
        grab().save(dir + QStringLiteral("/nezet-%1.png").arg(v));
    }
    setPlaylistView(1);
    // ---- beállítások
    showPage(Settings);
    wait(500);
    grab().save(dir + QStringLiteral("/beallitas.png"));
    const auto spins = settingsStack_->widget(0)->findChildren<QDoubleSpinBox *>();
    p(QStringLiteral("mix mezők: %1").arg(spins.size()));
    if (auto *q = settingsStack_->widget(0)->findChild<QDoubleSpinBox *>(QStringLiteral("cueOutMusic"))) q->setValue(-55);
    settingsStack_->widget(0)->findChild<QCheckBox *>(QStringLiteral("smartMixOn"))->setChecked(false);
    settingsStack_->widget(0)->findChild<QPushButton *>(QStringLiteral("smartMixApply"))->click();
    settingsStack_->widget(1)->findChild<QCheckBox *>(QStringLiteral("removePlayed"))->setChecked(true);
    settingsStack_->widget(1)->findChild<QSpinBox *>()->setValue(4);
    p(QStringLiteral("beállítások átmentek: %1").arg(until([&] { return mirror_->pending() == 0; }, 8000)));
    // Mix sablon távolról: új sablon, módosítás, törlés.
    qputenv("ETER_TEMPLATE_NAME", "Távoli sablon");
    const auto btn = [&](const QString &t) { for (auto *b : settingsStack_->widget(0)->findChildren<QPushButton *>()) if (b->text() == t) return b; return static_cast<QPushButton *>(nullptr); };
    if (auto *b = btn(TR("Mentés új sablonként…"))) b->click();
    else p(QStringLiteral("NINCS sablon gomb"));
    p(QStringLiteral("sablon átment: %1, %2 bájt").arg(until([&] { return mirror_->pending() == 0; }, 8000)).arg(db_->setting("mix_templates", "").size()));
    // Rossz érték és nem erre való kulcs közvetlenül.
    send(QStringLiteral("settings"), QJsonObject{{"set", QJsonObject{{"dead_air_ms", "abc"}}}});
    send(QStringLiteral("settings"), QJsonObject{{"set", QJsonObject{{"station_name", "Más"}}}});
    { QFile f(dir + QStringLiteral("/studio")); f.open(QIODevice::WriteOnly); }
    wait(2500);
    p(QStringLiteral("stúdió módosította: sáv %1, smart_max_overlap_ms=%2").arg(settingsChangedBar_->isVisibleTo(settingsHost_)).arg(db_->setting("smart_max_overlap_ms", "-")));
    fillSettings();
    // ---- megállítás, közben a stúdió kikapcsolja
    showPage(Control);
    liveCommand(QStringLiteral("stop"), {});
    wait(6500);
    state("megállítás után");
    QFile::remove(dir + QStringLiteral("/elo"));
    wait(900);
    p(QStringLiteral("élő kikapcsolva: gombok élnek: %1").arg(liveButtons_.first()->isEnabled()));
    liveCommand(QStringLiteral("next"), {}, onAirRow());
    wait(600);
}
