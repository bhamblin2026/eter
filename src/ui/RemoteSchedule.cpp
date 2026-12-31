// A távoli szerkesztő Napló lapja: a stúdió Playlist szerkesztője, Ütemezője és Időzítések lapja a playout adatainak másolatán.
// Az órasémák, a heti rács, a mentett playlistek, az időzítések és az Ütemező beállításai a másolattal mennek át
// (net/RemoteSync); a generált napok sorait a playout küldi, a rajtuk végzett műveletek és a generálás ott futnak le.
#include "RemoteEditor.h"
#include "Library.h"
#include "PlaylistEditorPage.h"
#include "SchedulerPage.h"
#include "TimedEventsPage.h"
#include "Theme.h"
#include "Widgets.h"
#include "i18n.h"

#include <QApplication>
#include <QButtonGroup>
#include <QDialog>
#include <QDialogButtonBox>
#include <QEventLoop>
#include <QFrame>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QJsonArray>
#include <QLabel>
#include <QPushButton>
#include <QScrollArea>
#include <QShortcut>
#include <QStackedWidget>
#include <QTableWidget>
#include <QTimer>
#include <QToolButton>
#include <QVBoxLayout>

QWidget *RemoteEditorWindow::buildSchedule()
{
    schedHost_ = new QWidget;
    auto *v = new QVBoxLayout(schedHost_);
    v->setContentsMargins(0, 0, 0, 0);
    v->setSpacing(6);
    auto *top = new QHBoxLayout;
    auto *seg = new QFrame;
    seg->setObjectName("segment");
    auto *sl = new QHBoxLayout(seg);
    sl->setContentsMargins(2, 2, 2, 2);
    sl->setSpacing(2);
    schedTabs_ = new QButtonGroup(this);
    const QString names[] = {TR("Playlist szerkesztő"), TR("Ütemező"), TR("Időzítések")};
    for (int i = 0; i < 3; ++i) {
        auto *b = new QToolButton;
        b->setText(names[i]);
        b->setCheckable(true);
        schedTabs_->addButton(b, i);
        sl->addWidget(b);
    }
    top->addWidget(seg);
    top->addSpacing(12);
    genBar_ = new QLabel(TR("A generálás a playout gépen fut…"));
    genBar_->setStyleSheet(QStringLiteral("color: %1; font-weight: 600;").arg(theme::amber.name()));
    genBar_->hide();
    top->addWidget(genBar_);
    top->addStretch(1);
    undoBtn_ = new QPushButton(TR("Visszavonás"));
    undoBtn_->setToolTip(TR("A generált napokon végzett legutóbbi lépésed visszavonása (Ctrl+Z). A stúdió és a többi szerkesztő lépését nem vonja vissza."));
    undoBtn_->setEnabled(false);
    top->addWidget(undoBtn_);
    v->addLayout(top);
    schedStack_ = new QStackedWidget;
    v->addWidget(schedStack_, 1);
    connect(undoBtn_, &QPushButton::clicked, this, &RemoteEditorWindow::undoDay);
    auto *z = new QShortcut(QKeySequence::Undo, schedHost_);
    z->setContext(Qt::WidgetWithChildrenShortcut);
    connect(z, &QShortcut::activated, this, [this] { if (undoBtn_->isEnabled()) undoDay(); });
    connect(schedTabs_, &QButtonGroup::idClicked, this, &RemoteEditorWindow::showSchedule);
    connect(mirror_, &remsync::Mirror::rowRenumbered, this, [this](const QString &table, int before, int now) {
        if (!plPage_) return;
        plPage_->rowRenumbered(table, before, now);
        schedPage_->rowRenumbered(table, before, now);
        eventsPage_->rowRenumbered(table, before, now);
    });
    connect(mirror_, &remsync::Mirror::settingsChanged, this, [this] {
        if (!schedPage_) return;
        schedPage_->reloadRules();
        schedPage_->refreshAll();
        plPage_->dayDataChanged();
    });
    return schedHost_;
}

// Az első másolat után épülnek fel (a lapok a beállításokat a felépülésükkor olvassák), utána a jelzésekre frissülnek.
void RemoteEditorWindow::setupSchedule()
{
    if (!client_->can(QStringLiteral("schedule"))) return;
    dayLogs_.clear();
    days_.clear();
    send(QStringLiteral("days"), {});
    if (plPage_) {
        schedPage_->reloadRules();
        schedPage_->refreshAll();
        return;
    }
    plPage_ = new PlaylistEditorPage(db_);
    schedPage_ = new SchedulerPage(db_, nullptr);
    eventsPage_ = new TimedEventsPage(db_);
    if (auto *own = eventsPage_->findChild<QWidget *>(QStringLiteral("timedAutoStart"))) own->hide();   // a stúdiógép saját beállítása
    for (QWidget *p : {static_cast<QWidget *>(plPage_), static_cast<QWidget *>(schedPage_), static_cast<QWidget *>(eventsPage_)}) {
        // Keskeny kijelzőn görgethető: az ablak nem nő a képernyőnél nagyobbra.
        auto *s = new QScrollArea;
        s->setFrameShape(QFrame::NoFrame);
        s->setWidgetResizable(true);
        s->setWidget(p);
        schedStack_->addWidget(s);
    }
    auto tell = [this](const QString &t) { say(t); };
    connect(plPage_, &PlaylistEditorPage::message, this, tell);
    connect(schedPage_, &SchedulerPage::message, this, tell);
    connect(eventsPage_, &TimedEventsPage::message, this, tell);

    plPage_->setRemoteMode([this](const QStringList &paths, std::function<void(const QVector<int> &)> done) { uploadPaths(paths, -1, std::move(done)); });
    LibraryPanel *lib = plPage_->library();
    lib->setRemoteEdit(client_->can(QStringLiteral("library")));
    connect(lib, &LibraryPanel::filesDropped, this, [this](const QStringList &paths) { uploadPaths(paths, -1); });
    connect(lib, &LibraryPanel::previewRequested, this, [this, lib] { previewFrom(lib); });
    connect(lib, &LibraryPanel::deleteRequested, this, &RemoteEditorWindow::confirmErase);
    connect(plPage_, &PlaylistEditorPage::editRequested, this, [this](int id) {
        if (client_->can(QStringLiteral("library"))) openEditorFor(id);
    });
    connect(plPage_, &PlaylistEditorPage::insertRequested, this, [this](int id) {
        if (!online_) return;
        mirror_->whenRowSynced(QStringLiteral("saved_playlists"), id, [this](int now) { dayOp(QStringLiteral("insertSaved"), QJsonObject{{"playlist", now}}); });
    });
    connect(schedPage_, &SchedulerPage::fixAutoToggled, this, [this](bool on) { db_->setSetting(QStringLiteral("fix_auto_enabled"), on ? QStringLiteral("1") : QStringLiteral("0")); });

    auto keyOf = [this](int playlistId) { return db_->playlistKeyOf(playlistId); };
    DayBackend b;
    b.rows = [this](const QDate &date) {
        QVector<DayRow> out;
        // A nap elejétől számolt másodpercek a playout órája szerint.
        auto at = [&](qint64 s) {
            return s <= -1000000000 ? QDateTime() : eter::dayStart(date).addSecs(s);
        };
        for (const QJsonValue &v : days_.value(date.toString(QStringLiteral("yyyyMMdd")).toInt()).value("rows").toArray()) {
            const QJsonArray a = v.toArray();
            DayRow d;
            d.entryId = a[0].toInt();
            d.playlistId = a[1].toInt();
            d.hour = a[2].toInt();
            d.item = db_->item(a[3].toInt());
            if (!d.item.id) d.item.id = a[3].toInt();
            d.lenMs = a[4].toInteger();
            d.start = at(a[5].toInteger());
            d.lock = a[6].toInt();
            if (a[7].toInt() >= 0) d.player = QChar('A' + a[7].toInt());
            d.manual = a[8].toBool();
            d.fixedAt = at(a[9].toInteger());
            out.push_back(d);
        }
        return out;
    };
    b.move = [this, keyOf](const QVector<int> &ids, int before, int playlistId) {
        QJsonArray a;
        for (int id : ids) a.push_back(id);
        dayOp(QStringLiteral("dayMove"), QJsonObject{{"ids", a}, {"before", before}, {"key", keyOf(playlistId)}});
    };
    b.insert = [this, keyOf](const QVector<int> &items, int before, int playlistId) {
        // Az itt felvett, még fel nem töltött elem előbb átmegy a playoutra.
        auto got = std::make_shared<QVector<int>>(items);
        auto left = std::make_shared<int>(int(items.size()));
        for (int i = 0; i < items.size(); ++i)
            mirror_->whenSynced(items[i], [this, got, left, i, before, key = keyOf(playlistId)](int now) {
                (*got)[i] = now;
                if (--*left > 0) return;
                QJsonArray a;
                for (int id : std::as_const(*got)) a.push_back(id);
                dayOp(QStringLiteral("dayInsert"), QJsonObject{{"items", a}, {"before", before}, {"key", key}});
            });
    };
    b.remove = [this](const QVector<int> &ids) {
        QJsonArray a;
        for (int id : ids) a.push_back(id);
        dayOp(QStringLiteral("dayRemove"), QJsonObject{{"ids", a}});
    };
    b.copyHour = [this, keyOf](int playlistId) {
        QJsonObject r;
        return ask(QStringLiteral("hourCopy"), QJsonObject{{"key", keyOf(playlistId)}}, &r) ? r.value("n").toInt() : -1;
    };
    b.pasteHour = [this, keyOf](int playlistId, bool replace) {
        QJsonObject r;
        return ask(QStringLiteral("hourPaste"), QJsonObject{{"key", keyOf(playlistId)}, {"replace", replace}}, &r) ? r.value("n").toInt() : -1;
    };
    b.clearHour = [this, keyOf](int playlistId) {
        QJsonObject r;
        return ask(QStringLiteral("hourClear"), QJsonObject{{"key", keyOf(playlistId)}}, &r) ? r.value("n").toInt() : -1;
    };
    // A playouton generál. Előtte minden itteni módosításnak át kell érnie: a friss órasémákkal készüljön.
    auto generate = [this](const QVector<QDateTime> &hours, bool replace, GenerateResult *g, FlowStats *f) {
        if (asking_ || !waitSynced(20000)) {
            if (!asking_) say(TR("Van még módosítás, amely nem ért át a playoutra (vagy döntésre vár). Generálni utána lehet."), 10000);
            return false;
        }
        QJsonArray a;
        for (const QDateTime &h : hours) a.push_back(Scheduler::keyOf(h));
        genBar_->show();
        QJsonObject r;
        QPointer<RemoteEditorWindow> alive(this);
        const bool ok = ask(QStringLiteral("generate"), QJsonObject{{"hours", a}, {"replace", replace}}, &r, 180000);
        if (!alive) return false;
        genBar_->hide();
        if (!ok) return false;
        const QJsonArray x = r.value("result").toArray(), y = r.value("flow").toArray(), z = r.value("relaxed").toArray();
        int *into[] = {&g->hours, &g->entries, &g->relaxed, &g->empty, &g->noClock, &g->alreadyDone, &g->refilled, &g->external, &g->fallback, &g->adBlocks,
                       &g->adUnplaced, &g->expired, &g->crowded};
        for (int i = 0; i < int(std::size(into)); ++i) *into[i] = x[i].toInt();
        for (int i = 0; i < 5; ++i) g->relaxedBy[i] = z[i].toInt();
        int *flow[] = {&f->transitions, &f->tempoKnown, &f->tempoOk, &f->keyKnown, &f->keyOk, &f->vocalKnown, &f->vocalOk, &f->genreKnown, &f->genreOk};
        for (int i = 0; i < int(std::size(flow)); ++i) *flow[i] = y[i].toInt();
        return true;
    };
    b.generate = [generate](const QVector<QDateTime> &hours, bool replace) {
        GenerateResult g;
        FlowStats f;
        return generate(hours, replace, &g, &f) ? PlaylistEditorPage::generatedText(g) : QString();
    };
    b.log = [this](const QDate &date) {
        const int day = date.toString(QStringLiteral("yyyyMMdd")).toInt();
        const qint64 now = QDateTime::currentMSecsSinceEpoch();
        auto &have = dayLogs_[day];
        // Kérjük, és a válaszra frissül a nap. A mai nap naplója fél percig, a lezárt napoké tíz percig friss.
        if (online_ && now - have.second > (date == eter::now().date() ? 30000 : 600000)) {
            have.second = now;
            send(QStringLiteral("log"), QJsonObject{{"day", day}}, [this, date, day](const QJsonObject &r) {
                QVector<LogRow> rows;
                const qint64 base = eter::dayStart(date).toSecsSinceEpoch();
                for (const QJsonValue &v : r.value("rows").toArray()) {
                    const QJsonArray a = v.toArray();
                    LogRow l;
                    l.startedAt = base + a[0].toInteger();
                    l.endedAt = a[1].toInteger() >= 0 ? l.startedAt + a[1].toInteger() : 0;
                    l.kind = a[2].toString();
                    l.title = a[3].toString();
                    l.artist = a[4].toString();
                    l.endReason = a[5].toString();
                    rows << l;
                }
                if (!r.value("ok").toBool()) return;
                dayLogs_[day].first = rows;
                QTimer::singleShot(0, this, [this] { plPage_->dayLogArrived(); });
            });
        }
        return have.first;
    };
    plPage_->setDayBackend(b);
    schedPage_->setGenerator(generate);
    plPage_->setRemoteOnline(online_);
    showSchedule(0);
}

void RemoteEditorWindow::showSchedule(int sub)
{
    if (!plPage_ || sub < 0 || sub > 2) return;
    schedTabs_->button(sub)->setChecked(true);
    schedStack_->setCurrentIndex(sub);
}

// ---- a generált napok

void RemoteEditorWindow::scheduleMessage(const QJsonObject &m)
{
    const int day = m.value("day").toInt();
    if (m.value("rows").toArray().isEmpty() && m.value("hours").toArray().isEmpty()) days_.remove(day);
    else days_.insert(day, m);
    if (mirror_->ready()) restoreHours();
    if (plPage_) plPage_->dayDataChanged();
}

// Az órák adatai (elkészült-e, melyik sémából) a helyi táblában: a lapok innen olvassák.
void RemoteEditorWindow::restoreHours()
{
    QVector<Database::MirrorHour> hours;
    for (auto it = days_.constBegin(); it != days_.constEnd(); ++it)
        for (const QJsonValue &v : it->value("hours").toArray()) {
            const QJsonArray a = v.toArray();
            hours.push_back({a[1].toInt(), it.key() * 100 + a[0].toInt(), a[3].toInt(), a[2].toBool()});
        }
    if (!hours.isEmpty()) db_->mirrorHours(hours);
}

void RemoteEditorWindow::dayOp(const QString &op, const QJsonObject &args)
{
    send(op, args, [this, op](const QJsonObject &r) {
        if (!r.value("ok").toBool()) return;               // a hibát az onMessage kiírja
        if (op == QLatin1String("insertSaved")) say(TR("A playlist bekerült a playout playlistjébe."));
        undoBtn_->setEnabled(++dayUndo_ > 0);
    });
}

void RemoteEditorWindow::undoDay()
{
    send(QStringLiteral("undo"), {}, [this](const QJsonObject &r) {
        dayUndo_ = r.value("ok").toBool() ? std::max(0, dayUndo_ - 1) : 0;
        undoBtn_->setEnabled(dayUndo_ > 0);
        if (r.value("ok").toBool()) say(TR("Visszavonva: %1").arg(r.value("label").toString()));
    });
}

bool RemoteEditorWindow::waitSynced(int timeoutMs)
{
    if (!online_) return false;
    asking_ = true;
    mirror_->flushSoon();
    QEventLoop loop;
    QTimer poll, limit;
    connect(&poll, &QTimer::timeout, &loop, [&] { if (mirror_->idle() || !schedConflicts_.isEmpty()) loop.quit(); });
    limit.setSingleShot(true);
    connect(&limit, &QTimer::timeout, &loop, &QEventLoop::quit);
    connect(this, &RemoteEditorWindow::connectionLost, &loop, &QEventLoop::quit);
    connect(this, &QObject::destroyed, &loop, &QEventLoop::quit);
    poll.start(50);
    limit.start(timeoutMs);
    if (!mirror_->idle() && schedConflicts_.isEmpty()) loop.exec();
    asking_ = false;
    return online_ && mirror_->idle();
}

bool RemoteEditorWindow::ask(const QString &op, const QJsonObject &args, QJsonObject *reply, int timeoutMs)
{
    if (asking_) {
        say(TR("Az előző kérés még fut a playouton."));
        return false;
    }
    if (!online_) {
        say(TR("Nincs kapcsolat a playouttal – a módosítás nem ment át."));
        return false;
    }
    asking_ = true;
    struct Answer { bool here = false; QJsonObject r; QEventLoop *loop = nullptr; };
    auto a = std::make_shared<Answer>();
    QEventLoop loop;
    a->loop = &loop;
    QTimer limit;
    limit.setSingleShot(true);
    connect(&limit, &QTimer::timeout, &loop, &QEventLoop::quit);
    connect(this, &RemoteEditorWindow::connectionLost, &loop, &QEventLoop::quit);
    connect(this, &QObject::destroyed, &loop, &QEventLoop::quit);
    QPointer<RemoteEditorWindow> alive(this);
    send(op, args, [a](const QJsonObject &r) {
        a->here = true;
        a->r = r;
        if (a->loop) a->loop->quit();
    });
    QApplication::setOverrideCursor(Qt::BusyCursor);
    limit.start(timeoutMs);
    if (!a->here) loop.exec();
    QApplication::restoreOverrideCursor();
    a->loop = nullptr;
    if (!alive) return false;
    asking_ = false;
    if (!a->here) {
        say(TR("A playout nem válaszolt. Nézd meg a generált napokon, végrehajtotta-e."), 10000);
        return false;
    }
    const bool ok = a->r.value("ok").toBool();
    if (ok) {
        *reply = a->r;
        if (op == QLatin1String("hourPaste") || op == QLatin1String("hourClear")) undoBtn_->setEnabled((dayUndo_ += a->r.value("n").toInt() > 0) > 0);
        if (op == QLatin1String("generate")) undoBtn_->setEnabled((dayUndo_ = 0));      // az újragenerált órák lépései már nem értelmezhetők
    }
    return ok;
}

// ---- ütközések

void RemoteEditorWindow::updateConflicts()
{
    conflictBar_->setVisible(!schedConflicts_.isEmpty());
    if (schedConflicts_.isEmpty()) return;
    const auto &c = schedConflicts_.first();
    QString t = TR("„%1”: ezt közben a stúdióban (vagy egy másik szerkesztőben) is módosították. A te változatod még nem került be.").arg(c.title);
    if (schedConflicts_.size() > 1) t += QLatin1Char(' ') + TR("(és még %1 ütközés)").arg(schedConflicts_.size() - 1);
    conflictText_->setText(t);
}

void RemoteEditorWindow::answerConflict(bool mine)
{
    if (schedConflicts_.isEmpty()) return;
    const auto c = schedConflicts_.takeFirst();
    updateConflicts();
    mirror_->resolve(c, mine);
}

// Egy oldal sorai olvashatóan.
QString RemoteEditorWindow::conflictText(bool mine) const
{
    if (schedConflicts_.isEmpty()) return {};
    const auto &c = schedConflicts_.first();
    QHash<int, QString> clocks, grids, lists;
    for (const Clock &x : db_->clocks()) clocks.insert(x.id, x.name);
    for (const WeekGrid &x : db_->weekGrids()) grids.insert(x.id, Database::gridDisplayName(x));
    for (const SavedPlaylist &x : db_->savedPlaylists()) lists.insert(x.id, x.name);
    static const char *days[] = {"Hétfő", "Kedd", "Szerda", "Csütörtök", "Péntek", "Szombat", "Vasárnap"};
    QStringList out;
    QVector<QPair<QString, qint64>> all{{c.table, c.key}};
    all += c.also;
    for (const auto &k : std::as_const(all)) {
        const auto s = mirror_->sides(k.first, k.second);
        const QStringList cols = mine ? s.mineCols : s.theirCols;
        const QJsonArray rows = mine ? s.mine : s.theirs;
        if (k.first == QLatin1String("week_grid")) {
            // Csak azok az órák, amelyeket mindkét helyen átírtak.
            for (const auto &f : c.fields) {
                const QStringList p = f.column.split(QLatin1Char('/'));
                if (p.size() != 3) continue;
                const int id = (mine ? f.mine : f.theirs).toInt();
                out << QStringLiteral("%1 %2:00 – %3").arg(TR(days[std::clamp(p[1].toInt(), 0, 6)]))
                           .arg(p[2].toInt(), 2, 10, QLatin1Char('0')).arg(id ? clocks.value(id, TR("(ismeretlen séma)")) : TR("(üres)"));
            }
            continue;
        }
        if (rows.isEmpty()) {
            if (k.first != QLatin1String("clock_injects") && k.first != QLatin1String("clock_slot_weights")) out << TR("(törölve)");
            continue;
        }
        for (const QJsonValue &v : rows) {
            QHash<QString, QJsonValue> r;
            for (int i = 0; i < cols.size(); ++i) r.insert(cols[i], v.toArray()[i]);
            auto num = [&](const char *n) { return r.value(QLatin1String(n)).toInt(); };
            auto txt = [&](const char *n) { return r.value(QLatin1String(n)).toString(); };
            auto time = [](int s) { return QTime(0, 0).addSecs(s).toString(QStringLiteral("HH:mm:ss")); };
            const QString cat = num("category_id") ? db_->categoryPath(num("category_id")) : QString();
            const QString item = num("item_id") ? db_->item(num("item_id")).title : QString();
            QStringList p;
            if (k.first == QLatin1String("clock_slots")) {
                p << QStringLiteral("%1.").arg(num("position"));
                if (!r.value(QStringLiteral("fixed_offset_s")).isNull()) p << TR("fix %1").arg(QTime(0, 0).addSecs(num("fixed_offset_s")).toString(QStringLiteral("mm:ss")));
                p << (!item.isEmpty() ? item : !cat.isEmpty() ? cat : num("hook_count") > 0 ? TR("Hook-ajánló") : txt("slot_type") == QLatin1String("note") ? txt("note_text") : txt("slot_type") == QLatin1String("ads") ? TR("Reklámblokk") : TR("Kitöltés"));
                if (num("item_count") > 1) p << QStringLiteral("×%1").arg(num("item_count"));
            } else if (k.first == QLatin1String("clock_slot_weights")) {
                p << QStringLiteral("   ") + TR("arány: %1 %2%").arg(cat).arg(num("percent"));
            } else if (k.first == QLatin1String("clock_injects")) {
                p << TR("beszórás: %1").arg(cat);
            } else if (k.first == QLatin1String("saved_playlist_items")) {
                p << QStringLiteral("%1. %2").arg(num("position")).arg(item);
            } else if (k.first == QLatin1String("timed_events")) {
                p << time(num("time_s")) << (!item.isEmpty() ? item : !cat.isEmpty() ? TR("Véletlen: %1").arg(cat) : lists.value(num("saved_playlist_id"))) << (txt("on_date").isEmpty() ? TR("hetente") : txt("on_date"))
                  << TimedEventsPage::actionText(txt("action")) << (num("enabled") ? TR("bekapcsolva") : TR("kikapcsolva"));
            } else if (k.first == QLatin1String("ad_campaign_spots")) {
                p << TR("reklám: %1").arg(item);
            } else if (k.first == QLatin1String("ad_campaigns")) {
                int week = 0;
                for (const QChar &x : txt("grid")) week += x.digitValue();
                if (!cat.isEmpty()) out << TR("Véletlen: %1").arg(cat);
                out << TR("név: %1").arg(txt("name")) << TR("megrendelő: %1").arg(txt("client")) << QStringLiteral("%1 – %2").arg(txt("start_date"), txt("end_date"))
                    << TR("hetente %1 adás").arg(week) << (num("enabled") ? TR("bekapcsolva") : TR("szünetel"));
                continue;
            } else if (k.first == QLatin1String("week_grid_periods")) {
                p << grids.value(num("grid_id"));
                for (int i = 0; i < cols.size(); ++i)
                    if (r.value(cols[i]).isString()) p << r.value(cols[i]).toString();
            } else {
                p << TR("név: %1").arg(txt("name"));
                if (r.contains(QStringLiteral("color"))) p << TR("szín: %1").arg(txt("color"));
                if (!cat.isEmpty()) p << cat;
            }
            out << p.join(QStringLiteral("  "));
        }
    }
    return out.join(QLatin1Char('\n'));
}

void RemoteEditorWindow::compareConflict()
{
    if (schedConflicts_.isEmpty()) return;
    QDialog dlg(this);
    dlg.setWindowTitle(TR("Összehasonlítás: %1").arg(schedConflicts_.first().title));
    dlg.resize(900, 520);
    auto *v = new QVBoxLayout(&dlg);
    const QStringList mine = conflictText(true).split(QLatin1Char('\n')), theirs = conflictText(false).split(QLatin1Char('\n'));
    auto *t = new QTableWidget(int(std::max(mine.size(), theirs.size())), 2);
    t->setHorizontalHeaderLabels({TR("A stúdióban most"), TR("A te változatod")});
    t->horizontalHeader()->setSectionResizeMode(QHeaderView::Stretch);
    t->verticalHeader()->hide();
    t->setEditTriggers(QAbstractItemView::NoEditTriggers);
    t->setSelectionMode(QAbstractItemView::NoSelection);
    for (int i = 0; i < t->rowCount(); ++i) {
        const QString a = theirs.value(i), b = mine.value(i);
        t->setItem(i, 0, new QTableWidgetItem(a));
        t->setItem(i, 1, new QTableWidgetItem(b));
        if (a != b)
            for (int c = 0; c < 2; ++c) t->item(i, c)->setBackground(theme::c("#3a2c10"));
    }
    v->addWidget(t, 1);
    auto *bb = new QDialogButtonBox;
    auto *keep = bb->addButton(TR("Az övé marad"), QDialogButtonBox::ActionRole);
    auto *put = bb->addButton(TR("Az enyém kerüljön be"), QDialogButtonBox::ActionRole);
    auto *later = bb->addButton(TR("Később döntök"), QDialogButtonBox::RejectRole);
    v->addWidget(bb);
    int choice = 0;
    connect(keep, &QPushButton::clicked, &dlg, [&] { choice = 1; dlg.accept(); });
    connect(put, &QPushButton::clicked, &dlg, [&] { choice = 2; dlg.accept(); });
    connect(later, &QPushButton::clicked, &dlg, &QDialog::reject);
    if (const QString shot = qEnvironmentVariable("ETER_COMPARE_SHOT"); !shot.isEmpty())
        QTimer::singleShot(400, &dlg, [&dlg, shot] { dlg.grab().save(shot); dlg.reject(); });
    dlg.exec();
    if (choice) answerConflict(choice == 2);
}

// ---- Fejlesztői ellenőrzés (ETER_SYNC127_TEST: mappa; ETER_SYNC127_ROLE: a = a teljes forgatókönyv, b = a „másik” szerkesztő,
// c = jog nélkül, d = rossz hálózat, shot = képek)

#include <QFile>
#include <QStatusBar>

void RemoteEditorWindow::sync127Test(const QString &dir)
{
    const QString role = qEnvironmentVariable("ETER_SYNC127_ROLE", "a");
    auto p = [&](const QString &t) { std::printf("[%s] %s\n", qPrintable(role), qPrintable(t)); std::fflush(stdout); };
    auto wait = [](int ms) { QEventLoop l; QTimer::singleShot(ms, &l, &QEventLoop::quit); l.exec(); };
    auto until = [&](const std::function<bool()> &f, int ms) { for (int t = 0; t < ms && !f(); t += 50) wait(50); return f(); };
    auto touch = [&](const char *n) { QFile f(dir + QLatin1Char('/') + QLatin1String(n)); f.open(QIODevice::WriteOnly); };
    auto seen = [&](const char *n) { return QFile::exists(dir + QLatin1Char('/') + QLatin1String(n)); };
    auto flushed = [&](const char *what) { const bool ok = until([&] { return mirror_->pending() == 0; }, 15000); p(QStringLiteral("%1: átment=%2").arg(QString::fromUtf8(what)).arg(ok)); };
    auto clockId = [&](const QString &n) { for (const Clock &c : db_->clocks()) if (c.name == n) return c.id; return 0; };
    auto dump = [&](const char *when) {
        p(QStringLiteral("== %1").arg(QString::fromUtf8(when)));
        for (const Clock &c : db_->clocks()) {
            QStringList l;
            for (const ClockSlot &s : db_->clockSlots(c.id)) {
                l << QStringLiteral("%1:%2×%3").arg(s.id >= remsync::kLocalIds ? QStringLiteral("ideigl") : QStringLiteral("ok"), s.type).arg(s.count);
                for (const auto &w : db_->slotWeights(s.id)) l.last() += QStringLiteral("(%1%)").arg(w.second);
            }
            p(QStringLiteral("  séma %1 „%2” %3 | beszórás %4").arg(c.id).arg(c.name, l.join(QLatin1Char(' '))).arg(db_->clockInjects(c.id).size()));
        }
        for (const WeekGrid &g : db_->weekGrids()) {
            const auto m = db_->weekGrid(g.id);
            p(QStringLiteral("  rács %1 „%2” %3 óra, H0=%4 H1=%5 H2=%6 H3=%7").arg(g.id).arg(g.name).arg(m.size()).arg(m.value(0)).arg(m.value(1)).arg(m.value(2)).arg(m.value(3)));
        }
        for (const SavedPlaylist &x : db_->savedPlaylists()) p(QStringLiteral("  mentett %1 „%2” %3 elem").arg(x.id).arg(x.name).arg(x.count));
        for (const TimedEvent &e : db_->timedEvents()) p(QStringLiteral("  időzítés %1 %2 mp elem=%3 playlist=%4 (%5)").arg(e.id).arg(e.timeS).arg(e.itemId).arg(e.playlistId).arg(e.label));
        p(QStringLiteral("  előadó újra %1, időszakok %2, aktív rács %3").arg(db_->setting("artist_separation_min", "-")).arg(db_->weekGridPeriods().size()).arg(db_->setting("active_week_grid", "-")));
        for (const Clock &c : db_->clocks())
            if (const QString v = db_->setting(QStringLiteral("fix_fill_category_clock_%1").arg(c.id)); !v.isEmpty()) p(QStringLiteral("  séma %1 kitöltése: %2").arg(c.id).arg(v));
    };
    connect(mirror_, &remsync::Mirror::refused, this, [p](const QString &w) { p(QStringLiteral("elutasítva: ") + w); });
    connect(mirror_, &remsync::Mirror::rowRenumbered, this, [p](const QString &t, int a, int b) { p(QStringLiteral("  új azonosító: %1 %2 → %3").arg(t).arg(a).arg(b)); });
    connect(mirror_, &remsync::Mirror::conflict, this, [p](const remsync::Mirror::Conflict &c) {
        QStringList f, o;
        for (const auto &x : c.fields) f << QStringLiteral("%1: itt %2, ott %3").arg(x.column, x.mine.toString(), x.theirs.toString());
        for (const auto &x : c.also) o << x.first;
        p(QStringLiteral("ütközés: %1 „%2” [%3] + %4").arg(c.table, c.title, f.join(QStringLiteral("; ")), o.join(QLatin1Char(','))));
    });
    connect(this, &RemoteEditorWindow::opAnswered, this, [p](int, bool ok, const QString &e) { if (!ok) p(QStringLiteral("hiba: ") + e); });
    if (!until([&] { return mirror_->synced(); }, 60000)) {
        p(QStringLiteral("NINCS MÁSOLAT"));
        return;
    }
    wait(500);
    p(QStringLiteral("jogok: %1; Napló lap: %2; vár: %3").arg(client_->perms().join(QLatin1Char(','))).arg(tabs_->button(Schedule)->isVisibleTo(this)).arg(mirror_->pending()));
    int cat = 0;
    for (const Category &c : db_->itemCategories()) cat = c.branchCount > 10 ? c.id : cat;
    auto drop = [&] {
        client_->disconnectFromHost();
        emit client_->lost(QStringLiteral("próba"));
        retry_->stop();
    };
    auto back = [&] {
        client_->setKeyCache(target_.salt, target_.key);
        client_->connectTo(target_.host, target_.port, target_.user, target_.password);
        until([&] { return mirror_->synced(); }, 15000);
    };
    auto slot = [&](int clock, int count) {
        ClockSlot s;
        s.clockId = clock;
        s.type = "category";
        s.categoryId = cat;
        s.count = count;
        return db_->addSlot(s);
    };
    if (role == QLatin1String("c")) {
        const int id = db_->addClock(QStringLiteral("Tiltott"), "#ff0000");
        db_->setSetting("artist_separation_min", "1");
        p(QStringLiteral("itt felvett séma: %1").arg(id));
        flushed("jog nélkül");
        wait(500);
        for (const char *op : {"generate", "hourClear", "dayMove", "log", "settings", "insertSaved", "days"}) send(QLatin1String(op), QJsonObject{{"key", 2026122410}, {"set", QJsonObject{{"rule_key", "2"}}}});
        wait(800);
        dump("jog nélkül");
        return;
    }
    if (role == QLatin1String("d")) {
        // Rossz hálózat: a végén minden pontosan egyszer legyen meg.
        connect(client_, &remote::Client::lost, this, [p](const QString &) { p(QStringLiteral("megszakadt")); });
        const int base = db_->addClock(QStringLiteral("Alap"), "#5cb0ff");
        int baseId = base;
        connect(mirror_, &remsync::Mirror::rowRenumbered, this, [&](const QString &t, int a, int b) { if (t == QLatin1String("clocks") && a == baseId) baseId = b; });
        for (int i = 0; i < 30; ++i) {
            slot(baseId, i + 1);
            if (i % 5 == 0) {
                const int k = db_->addClock(QStringLiteral("Séma %1").arg(i), "#5cb0ff");
                const int s = slot(k, 1);
                db_->setSlotWeights(s, {{cat, 60}});
                db_->setGrid(1, 1, i % 24, k);
                emit db_->weekGridsChanged();
            }
            db_->setSetting("title_separation_min", QString::number(100 + i));
            wait(350);
        }
        const bool ok = until([&] { return online_ && mirror_->synced() && mirror_->pending() == 0; }, 60000);
        p(QStringLiteral("minden átment=%1").arg(ok));
        dump("végén");
        return;
    }
    if (role == QLatin1String("b")) {
        touch("b-kesz");
        until([&] { return seen("a-1"); }, 60000);
        wait(1200);
        dump("péter látja");
        p(QStringLiteral("generált napok: %1").arg(days_.size()));
        // Kapcsolat nélkül ugyanazokat módosítja, mint közben Anna.
        drop();
        const int r = clockId(QStringLiteral("Reggel"));
        const QVector<ClockSlot> had = db_->clockSlots(r);
        ClockSlot s = had.value(0);
        s.count = 5;
        db_->updateSlot(s);
        const int extra = slot(r, 9);
        db_->setSlotWeights(extra, {{cat, 55}});
        const int mine = db_->addClock(QStringLiteral("Új séma"), "#00ff00");
        slot(mine, 4);
        db_->setGrid(1, 0, 0, mine);
        db_->setGrid(1, 0, 1, mine);
        emit db_->weekGridsChanged();
        p(QStringLiteral("kapcsolat nélkül vár: %1").arg(mirror_->pending()));
        touch("b-levalt");
        until([&] { return seen("a-2"); }, 30000);
        back();
        until([&] { return conflictCount() > 0; }, 8000);
        wait(800);
        p(QStringLiteral("ütközések a sávban: %1; %2").arg(conflictCount()).arg(conflictText_->text()));
        showPage(Schedule);
        showSchedule(1);
        wait(300);
        grab().save(dir + QStringLiteral("/utkozes.png"));
        while (conflictCount()) {
            p(QStringLiteral("  enyém:\n%1\n  övé:\n%2").arg(conflictText(true), conflictText(false)));
            const bool grid = schedConflicts_.first().table == QLatin1String("week_grid");
            if (!grid) {
                qputenv("ETER_COMPARE_SHOT", (dir + QStringLiteral("/osszevetes.png")).toUtf8());
                compareConflict();
            }
            answerConflict(!grid);                     // a séma az enyém, a rács az övé
        }
        flushed("döntés után");
        wait(1500);
        dump("péter végén");
        touch("b-2");
        until([&] { return seen("a-3"); }, 60000);
        wait(3500);
        dump("péter a törlések után");
        return;
    }
    const bool shots = role == QLatin1String("shot");
    until([&] { return shots || seen("b-kesz"); }, 20000);
    showPage(Schedule);
    // ---- órasémák, rács, mentett playlist, időzítés, beállítások
    const int r = db_->addClock(QStringLiteral("Reggel"), "#5cb0ff");
    const int s1 = slot(r, 2), s2 = slot(r, 3);
    db_->setSlotWeights(s1, {{cat, 70}});
    ClockInject inj;
    inj.clockId = r;
    inj.categoryId = cat;
    inj.percent = 20;
    db_->setClockInjects(r, {inj});
    db_->setSetting(QStringLiteral("fix_fill_category_clock_%1").arg(r), QString::number(cat));
    for (int d = 0; d < 7; ++d)
        for (int h = 0; h < 24; ++h) db_->setGrid(1, d, h, r);
    const int g2 = db_->addWeekGrid(QStringLiteral("Ünnep"), 1);
    WeekGridPeriod per;
    per.gridId = g2;
    per.from = QDate(2027, 4, 1);
    per.to = QDate(2027, 4, 5);
    db_->addWeekGridPeriod(per);
    db_->setSetting("artist_separation_min", "45");
    emit db_->clocksChanged();
    emit db_->weekGridsChanged();
    schedPage_->refreshAll();
    p(QStringLiteral("itt felvéve: séma %1, sorok %2 %3, rács %4").arg(r).arg(s1).arg(s2).arg(g2));
    int plCat = db_->playlistCategories().isEmpty() ? 0 : db_->playlistCategories().first().id;
    if (!plCat && client_->can(QStringLiteral("library"))) plCat = db_->addCategory(QStringLiteral("Playlistek"), QStringLiteral("playlist"), "#9bc53d");
    QVector<int> songs;
    for (const Item &i : db_->items()) if (i.categoryId == cat && songs.size() < 5) songs << i.id;
    plPage_->newPlaylist();
    plPage_->addItems(songs);
    plPage_->setName(QStringLiteral("Esti válogatás"));
    p(QStringLiteral("mentés: %1, azonosító %2").arg(plPage_->saveForTest()).arg(plPage_->currentId()));
    TimedEvent e;
    e.playlistId = plPage_->currentId();
    e.timeS = 20 * 3600;
    e.weekdays = 127;
    db_->saveTimedEvent(e);
    flushed("Napló");
    p(QStringLiteral("a szerkesztő playlistje: %1").arg(plPage_->currentId()));
    wait(700);
    dump("anna");
    // ---- generálás a playouton
    const QDate day = eter::now().date().addDays(1);
    showSchedule(0);
    plPage_->showDay(day);
    wait(300);
    connect(plPage_, &PlaylistEditorPage::message, this, [p](const QString &m) { p(QStringLiteral("üzenet: ") + m); });
    schedPage_->generateNow();
    p(QStringLiteral("generálás: %1").arg(schedPage_->generateInfo()));
    wait(700);
    auto lines = [&](const char *w, int n = 9) {
        const QStringList l = plPage_->dayLinesForTest();
        p(QStringLiteral("-- %1 (%2 sor)").arg(QString::fromUtf8(w)).arg(l.size()));
        for (const QString &x : l.mid(0, n)) p(QStringLiteral("   ") + x);
    };
    lines("holnap", 14);
    if (shots) {
        resize(1466, 900);
        wait(800);
        grab().save(dir + QStringLiteral("/naplo-napok.png"));
        showSchedule(1);
        wait(500);
        grab().save(dir + QStringLiteral("/naplo-utemezo.png"));
        showSchedule(2);
        wait(500);
        grab().save(dir + QStringLiteral("/naplo-idozites.png"));
        return;
    }
    plPage_->dayDropForTest(1, 4);
    wait(1200);
    lines("áthelyezés után", 6);
    plPage_->dayInsertForTest({songs[0]}, 2);
    wait(1200);
    lines("beszúrás után", 6);
    plPage_->dayRemoveForTest(1);
    wait(1200);
    lines("törlés után", 6);
    p(QStringLiteral("visszavonható: %1").arg(dayUndo_));
    undoDay();
    wait(1200);
    lines("visszavonás után", 6);
    plPage_->dayHourForTest(QStringLiteral("copy"), 0);
    plPage_->dayHourForTest(QStringLiteral("clear"), 1);
    wait(900);
    plPage_->dayHourForTest(QStringLiteral("paste"), 1);
    wait(900);
    lines("óra törlése és beillesztése", 14);
    emit plPage_->insertRequested(plPage_->currentId());
    wait(800);
    p(QStringLiteral("állapotsor: %1").arg(statusBar()->currentMessage()));
    plPage_->goToDayForTest(eter::now().date().addDays(-1));
    wait(800);
    lines("tegnap", 3);
    plPage_->goToDayForTest(eter::now().date());
    wait(500);
    lines("ma", 8);
    touch("a-1");
    // ---- Péter kapcsolat nélkül ugyanazt módosítja
    until([&] { return seen("b-levalt"); }, 30000);
    const int rr = clockId(QStringLiteral("Reggel"));
    ClockSlot x = db_->clockSlots(rr).value(0);
    x.count = 8;
    db_->updateSlot(x);
    const int uj = db_->addClock(QStringLiteral("Új séma"), "#ff00ff");
    slot(uj, 6);
    db_->setGrid(1, 0, 0, uj);
    db_->setGrid(1, 0, 2, uj);
    emit db_->weekGridsChanged();
    flushed("Anna módosítása");
    touch("studio");
    until([&] { return seen("studio-kesz"); }, 8000);
    wait(1200);
    dump("anna a stúdió módosítása után");
    touch("a-2");
    until([&] { return seen("b-2"); }, 60000);
    wait(800);
    dump("anna Péter döntése után");
    // ---- törlések
    db_->deleteClock(clockId(QStringLiteral("Új séma")));
    emit db_->weekGridsChanged();
    db_->deleteWeekGrid(db_->weekGrids().last().id);
    db_->deleteSavedPlaylist(plPage_->currentId());
    flushed("törlések");
    wait(2800);
    dump("anna végén");
    touch("a-3");
    wait(500);
}
