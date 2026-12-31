// A főablak: a távoli szerkesztők Naplója. A generált napok (a még nem lejátszott sorok) elküldése, és a szerkesztők kérései:
// sorok és órák áthelyezése, generálás, az Ütemező beállításai, adásnapló, visszavonás. Az órasémák, a heti rács, a mentett
// playlistek és az időzítések a táblák másolatával mennek át (net/RemoteSync).
#include "MainWindow.h"
#include "PlaylistEditorPage.h"
#include "SchedulerPage.h"
#include "core/ErrorLog.h"
#include "db/Database.h"
#include "i18n.h"
#include "net/Remote.h"
#include "net/RemoteSync.h"

#include <QDateTime>
#include <QHashFunctions>
#include <QPushButton>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTimer>

namespace {
int dayOf(const QDate &d) { return d.toString(QStringLiteral("yyyyMMdd")).toInt(); }
QDate dateOf(int day) { return QDate::fromString(QString::number(day), QStringLiteral("yyyyMMdd")); }
// Az időpont másodpercben a nap elejétől (a playout órája szerint; a szerkesztő gépének időzónája nem számít). Lehet negatív: ami
// rövid órák miatt már előző nap sorra kerülne. Nincs időpont: kNoTime.
constexpr qint64 kNoTime = -1000000000;
qint64 secsIn(const QDate &day, const QDateTime &t) { return t.isValid() ? eter::dayStart(day).secsTo(t) : kNoTime; }
}

void MainWindow::remoteDaysSoon()
{
    if (!remote_ || !remote_->count(remote::Server::Schedulers)) return;
    if (!remoteDaysTimer_) {
        remoteDaysTimer_ = new QTimer(this);
        remoteDaysTimer_->setSingleShot(true);
        remoteDaysTimer_->setInterval(400);
        connect(remoteDaysTimer_, &QTimer::timeout, this, [this] { sendRemoteDays(false); });
    }
    if (!remoteDaysTimer_->isActive()) remoteDaysTimer_->start();
}

// Naponként egy üzenet, és csak az a nap megy, amelyik változott. A távolabbi napoknál a kezdések tolódása ritkábban.
void MainWindow::sendRemoteDays(bool all)
{
    if (!remote_ || !remote_->count(remote::Server::Schedulers)) return;
    if (all) sentDays_.clear();
    const QDate today = eter::now().date();
    const int first = dayOf(today) * 100;
    struct Day { QVector<Database::MirrorHour> hours; size_t h = 0, t = 0; };
    QMap<int, Day> days;
    for (const Database::MirrorHour &x : db_->hoursFrom(first)) {
        Day &d = days[x.key / 100];
        d.hours << x;
        d.h = qHashMulti(d.h, x.id, x.key, x.clockId, x.generated);
    }
    for (const Row &r : std::as_const(rows_)) {
        if (r.playlistKey < first || r.parked) continue;
        if (r.state != Row::Pending && r.state != Row::Cued && r.state != Row::Playing) continue;
        Day &d = days[r.playlistKey / 100];
        d.h = qHashMulti(d.h, r.id, r.playlistKey, r.item.id, int(r.state), r.player, r.scheduled, r.fixedAt.isValid() ? r.fixedAt.toSecsSinceEpoch() : 0, r.frames);
        const QDateTime at = r.state == Row::Playing && r.startedAt.isValid() ? r.startedAt : plannedStart_.value(r.id);
        d.t = qHashMulti(d.t, at.isValid() ? at.toSecsSinceEpoch() / 5 : 0);
    }
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    bool later = false;
    for (auto it = days.constBegin(); it != days.constEnd(); ++it) {
        const QDate date = dateOf(it.key());
        const bool known = sentDays_.contains(it.key());
        SentDay &s = sentDays_[it.key()];
        if (known && s.rows == it->h) {
            if (s.times == it->t) continue;
            if (today.daysTo(date) > 1 && now - s.at < 30000) {
                later = true;
                continue;
            }
        }
        s = {it->h, it->t, now};
        QJsonArray hours, rows;
        for (const Database::MirrorHour &x : it->hours) hours.push_back(QJsonArray{x.key % 100, x.id, x.generated, x.clockId});
        for (const DayRow &r : dayOps_->rows(date))
            rows.push_back(QJsonArray{r.entryId, r.playlistId, r.hour, r.item.id, r.lenMs, secsIn(date, r.start), r.lock,
                                      r.player.isNull() ? -1 : int(r.player.unicode()) - 'A', r.manual, secsIn(date, r.fixedAt)});
        remote_->broadcast(QJsonObject{{"t", "day"}, {"day", it.key()}, {"hours", hours}, {"rows", rows}}, remote::Server::Schedulers);
    }
    for (int day : sentDays_.keys())
        if (!days.contains(day)) {
            sentDays_.remove(day);
            remote_->broadcast(QJsonObject{{"t", "day"}, {"day", day}, {"hours", QJsonArray()}, {"rows", QJsonArray()}}, remote::Server::Schedulers);
        }
    if (later) QTimer::singleShot(30000, this, [this] { remoteDaysSoon(); });
}

bool MainWindow::remoteScheduleOp(const QJsonObject &m, remote::Connection *c)
{
    const QString op = m.value("op").toString();
    static const QStringList ops{QStringLiteral("days"), QStringLiteral("dayMove"), QStringLiteral("dayInsert"), QStringLiteral("dayRemove"), QStringLiteral("hourCopy"),
                                 QStringLiteral("hourPaste"), QStringLiteral("hourClear"), QStringLiteral("generate"), QStringLiteral("log"), QStringLiteral("insertSaved"),
                                 QStringLiteral("undo")};
    if (!ops.contains(op)) return false;
    auto ack = [&](const QString &err, QJsonObject extra = {}) {
        extra.insert("t", "ack");
        extra.insert("id", m.value("id").toInt());
        extra.insert("ok", err.isEmpty());
        extra.insert("error", err);
        c->send(extra);
        return true;
    };
    if (!c->perms.contains(QStringLiteral("schedule"))) return ack(TR("Ehhez nincs jogod (%1).").arg(remote::permName(QStringLiteral("schedule"))));
    const QString who = c->user.isEmpty() ? c->peer() : c->user;
    // A módosítás után előbb az új napok, utána a válasz: mire a szerkesztő továbblép, már a friss sorokat látja.
    auto done = [&](const QString &what, QJsonObject extra = {}) {
        sendRemoteDays(false);
        if (!what.isEmpty()) {
            noteRemote(c, remote::permName(QStringLiteral("schedule")), what);
        }
        return ack({}, std::move(extra));
    };
    undoWho_ = who + QLatin1Char('|') + c->peer();
    const QString me = undoWho_;
    struct Reset { QString &s; ~Reset() { s.clear(); } } reset{undoWho_};

    const int key = m.value("key").toInt();
    const QDate date = dateOf(key / 100);
    const QDateTime now = eter::now();
    auto hourProblem = [&]() -> QString {
        if (!date.isValid() || !eter::slotExists(date, key % 100)) return TR("Érvénytelen óra.");
        if (key < Scheduler::keyOf(now)) return TR("A lement óra nem szerkeszthető.");
        if (now.date().daysTo(date) > 366) return TR("Érvénytelen óra.");
        return {};
    };
    auto hourName = [&] { return date.toString(Qt::ISODate) + QLatin1Char(' ') + eter::keyHourName(key); };
    // Csak a még várakozó sorok; a szólót és a betöltöttet a szerkesztő sem mozgathatja.
    auto waiting = [&](QVector<int> *ids) {
        for (const QJsonValue &v : m.value("ids").toArray())
            if (const Row *r = rowById(v.toInt()); r && r->state == Row::Pending && !ids->contains(r->id)) *ids << r->id;
        return !ids->isEmpty();
    };

    // Zárolt rész távolról nem módosítható: a feloldás a stúdióban történik.
    auto lockedBy = [&](const QVector<int> &ids, bool target, bool moving) -> QString {
        const int before = m.value("before").toInt();
        const QString bad = lockProblem(ids, target && before ? indexOfRow(before) : -1, target ? db_->playlistFor(date, key % 100) : 0, moving);
        return bad.isEmpty() ? bad : bad + TR(": a stúdióban oldható fel.");
    };

    if (op == QLatin1String("days")) {
        sendRemoteDays(true);
        return ack({});
    }
    if (op == QLatin1String("dayMove") || op == QLatin1String("dayInsert") || op == QLatin1String("hourPaste") || op == QLatin1String("hourClear"))
        if (const QString bad = hourProblem(); !bad.isEmpty()) return ack(bad);
    if (op == QLatin1String("dayMove")) {
        QVector<int> ids;
        if (!waiting(&ids)) return ack(TR("Csak a még várakozó sorok rendezhetők át."));
        const QString title = rowById(ids.first())->item.title;
        if (const QString bad = lockedBy(ids, true, true); !bad.isEmpty()) return ack(bad);
        dayOps_->move(ids, m.value("before").toInt(), db_->playlistFor(date, key % 100));
        return done(TR("sorrend: %1 (%2)").arg(title, hourName()));
    }
    if (op == QLatin1String("dayInsert")) {
        QVector<int> items;
        for (const QJsonValue &v : m.value("items").toArray())
            if (db_->item(v.toInt()).id) items << v.toInt();
        if (items.isEmpty()) return ack(TR("Az elem már nincs a hangtárban."));
        if (items.size() > 200) return ack(TR("Egyszerre legfeljebb 200 elem szúrható be."));
        if (const QString bad = lockedBy({}, true, false); !bad.isEmpty()) return ack(bad);
        dayOps_->insert(items, m.value("before").toInt(), db_->playlistFor(date, key % 100));
        return done(items.size() == 1 ? TR("beszúrva: %1").arg(db_->item(items.first()).title) : TR("%1 elem beszúrva").arg(items.size()));
    }
    if (op == QLatin1String("dayRemove")) {
        QVector<int> ids;
        if (!waiting(&ids)) return ack(TR("Csak a még várakozó sor törölhető."));
        const QString title = rowById(ids.first())->item.title;
        if (const QString bad = lockedBy(ids, false, false); !bad.isEmpty()) return ack(bad);
        dayOps_->remove(ids);
        return done(TR("törölve: %1").arg(title));
    }
    if (op == QLatin1String("hourCopy") || op == QLatin1String("hourPaste")) {
        if (op == QLatin1String("hourPaste"))
            if (const QString bad = lockedBy({}, true, false); !bad.isEmpty()) return ack(bad);
        // A másolt óra szerkesztőnként külön: a stúdióét nem írja felül.
        std::swap(hourClip_, remoteClips_[me]);
        const bool copy = op == QLatin1String("hourCopy");
        const int n = !date.isValid() ? 0 : copy ? dayOps_->copyHour(db_->playlistFor(date, key % 100)) : dayOps_->pasteHour(db_->playlistFor(date, key % 100), m.value("replace").toBool());
        std::swap(hourClip_, remoteClips_[me]);
        return done(copy ? QString() : TR("óra beillesztve: %1").arg(hourName()), QJsonObject{{"n", n}});
    }
    if (op == QLatin1String("hourClear")) {
        if (const QString bad = lockedBy({}, true, false); !bad.isEmpty()) return ack(bad);
        const int n = dayOps_->clearHour(db_->playlistFor(date, key % 100));
        return done(TR("óra törölve: %1").arg(hourName()), QJsonObject{{"n", n}});
    }
    if (op == QLatin1String("undo")) {
        if (undo_.isEmpty() || undo_.last().who != me) return ack(TR("A legutóbbi lépést nem te tetted; a stúdió és a többi szerkesztő lépését nem vonhatod vissza."));
        const QString label = undo_.last().label;
        undoPlaylist();
        return done(TR("visszavonva: %1").arg(label), QJsonObject{{"label", label}});
    }
    if (op == QLatin1String("insertSaved")) {
        const int id = m.value("playlist").toInt();
        QString name;
        for (const SavedPlaylist &p : db_->savedPlaylists())
            if (p.id == id) name = p.name;
        if (name.isEmpty() || db_->savedPlaylistItems(id).isEmpty()) return ack(TR("Ez a playlist üres, nincs mit beilleszteni."));
        if (const QString bad = lockProblem({}, firstMovable(), 0, false); !bad.isEmpty()) return ack(bad + TR(": a stúdióban oldható fel."));
        insertSavedPlaylist(id);
        return done(TR("playlist beillesztve: %1").arg(name));
    }
    if (op == QLatin1String("generate")) {
        if (!db_->hasWeekGrid() && !ExternalPlaylists(db_).enabled()) return ack(TR("A heti rács üres: előbb rendelj sémát legalább egy órához."));
        QVector<QDateTime> hours;
        const QJsonArray asked = m.value("hours").toArray();
        if (asked.size() > 24 * 100) return ack(TR("Érvénytelen óra."));
        for (const QJsonValue &v : asked) {
            const QDate d = dateOf(v.toInt() / 100);
            if (d.isValid() && eter::slotExists(d, v.toInt() % 100) && now.date().daysTo(d) <= 100) hours << eter::keyStart(v.toInt());
        }
        if (hours.isEmpty() && !asked.isEmpty()) return ack(TR("Érvénytelen óra."));
        const bool replace = m.value("replace").toBool();
        const GenerateResult r = hours.isEmpty() ? scheduler_.generate(now, Scheduler::aheadHours(db_, now), replace)
                                                 : scheduler_.generateHours(hours, now, replace);
        syncRowsFromDb();
        reconcile();
        refreshTable();
        int from = Scheduler::keyOf(now);
        if (!hours.isEmpty()) from = std::max(from, Scheduler::keyOf(*std::min_element(hours.begin(), hours.end())));
        QVector<Entry> made;
        for (const Entry &e : db_->pendingEntries())
            if (e.playlistKey >= from) made << e;
        const FlowStats f = Scheduler::flowStats(made, db_->setting("rule_bpm_jump_pct", "0").toInt(), db_->setting("rule_key", "0").toInt(),
                                                 db_->setting("rule_vocal_max", "0").toInt(), db_->setting("rule_genre_max", "0").toInt());
        QJsonArray relaxed;
        for (int x : r.relaxedBy) relaxed.push_back(x);
        return done(TR("%1 órára %2 elem készült").arg(r.hours).arg(r.entries),
                    QJsonObject{{"result", QJsonArray{r.hours, r.entries, r.relaxed, r.empty, r.noClock, r.alreadyDone, r.refilled, r.external, r.fallback, r.adBlocks,
                                                      r.adUnplaced, r.expired, r.crowded}},
                                {"relaxed", relaxed},
                                {"flow", QJsonArray{f.transitions, f.tempoKnown, f.tempoOk, f.keyKnown, f.keyOk, f.vocalKnown, f.vocalOk, f.genreKnown, f.genreOk}}});
    }
    if (op == QLatin1String("log")) {
        const QDate d = dateOf(m.value("day").toInt());
        if (!d.isValid()) return ack(TR("Érvénytelen nap."));
        QJsonArray rows;
        for (const LogRow &l : db_->logBetween(eter::dayStart(d).toSecsSinceEpoch(), eter::dayStart(d.addDays(1)).toSecsSinceEpoch()))
            rows.push_back(QJsonArray{secsIn(d, eter::local(l.startedAt)), l.endedAt > 0 ? l.endedAt - l.startedAt : -1, l.kind, l.title, l.artist, l.endReason});
        return ack({}, QJsonObject{{"rows", rows}});
    }
    return false;
}

// A gyakori beállítások neve, ahogy a lapokon szerepel (a módosítások naplójához).
static QString settingLabel(const QString &key)
{
    static const QHash<QString, const char *> h{
        {QStringLiteral("artist_separation_min"), "Előadó újra"}, {QStringLiteral("title_separation_min"), "Szám újra"}, {QStringLiteral("artist_separators"), "Előadók elválasztói"},
        {QStringLiteral("rule_slow_max"), "Lassú egymás után"}, {QStringLiteral("rule_jingle_max"), "Jingle egymás után"}, {QStringLiteral("rule_energy_jump"), "Energiaugrás"},
        {QStringLiteral("rule_bpm_jump_pct"), "Tempóváltás"}, {QStringLiteral("rule_key"), "Hangnem"}, {QStringLiteral("rule_vocal_max"), "Azonos ének egymás után"},
        {QStringLiteral("rule_genre_max"), "Azonos műfaj egymás után"}, {QStringLiteral("fixed_time_policy"), "Fix időpontkor"}, {QStringLiteral("fix_adjust"), "Fix pontok igazítása"},
        {QStringLiteral("fix_fill_category"), "Kitöltés ebből"}, {QStringLiteral("fill_tolerance_s"), "Kitöltés pontossága"}, {QStringLiteral("fix_auto_follow"), "Az igazítás kapcsolása"},
        {QStringLiteral("stretch_on"), "Időnyújtás"}, {QStringLiteral("stretch_pct"), "Nyújtás legfeljebb"}, {QStringLiteral("stretch_songs"), "Nyújtás elosztása"}, {QStringLiteral("stretch_use"), "Mire használja"},
        {QStringLiteral("auto_generate"), "Automatikus generálás"}, {QStringLiteral("generate_mode"), "Mikor generáljon"},
        {QStringLiteral("generate_at"), "Generálás ideje"}, {QStringLiteral("generate_days"), "Napok száma"}, {QStringLiteral("ad_block_max_s"), "Blokk max. hossza"}, {QStringLiteral("ad_block_max_n"), "Max. spot / blokk"},
        {QStringLiteral("ad_block_intro"), "Blokk-intró"}, {QStringLiteral("ad_block_outro"), "Blokk-zárás"}, {QStringLiteral("ad_sectors"), "Ágazatok"}, {QStringLiteral("ad_group0_name"), "Blokkcsoport"}, {QStringLiteral("sweeper_align"), "Sweeper helye"}, {QStringLiteral("hook_fade_ms"), "Hook kiúszása"},
        {QStringLiteral("ad_one_per_client"), "Egy megrendelő egy blokkban csak egyszer"}, {QStringLiteral("ad_one_per_sector"), "Egy ágazat egy blokkban csak egyszer"},
        {QStringLiteral("ad_max_delay_min"), "Késve induló spot legfeljebb"},
        {QStringLiteral("smart_mix"), "Okos mix bekapcsolva"}, {QStringLiteral("auto_mix_threshold_db"), "Mix pont küszöbe"}, {QStringLiteral("auto_cue_threshold_db"), "Kezdőpont küszöbe"},
        {QStringLiteral("default_fade_out_ms"), "Alapértelmezett kiúsztatás"}, {QStringLiteral("auto_trim_lead"), "Az eleji csend levágása minden elemnél"},
        {QStringLiteral("cue_out_music_db"), "Cue out küszöb – zene"}, {QStringLiteral("cue_out_jingle_db"), "Cue out küszöb – jingle és más nem zenei elem"},
        {QStringLiteral("dead_air_ms"), "Csendvédelem ennyi néma idő után"}, {QStringLiteral("assist_auto_transitions"), "A kézzel beállított átmenet manuális módban is magától indul"},
        {QStringLiteral("remove_played"), "A lejátszott elemek automatikusan eltűnnek a playlistből"}, {QStringLiteral("keep_played"), "Ennyi lejátszott elem maradjon látható"},
        {QStringLiteral("smart_end_depth_db"), "Hallható vég: a szám szintje alatt"},
        {QStringLiteral("smart_fade_depth_db"), "Lecsengő végnél a következő indul, ha a kimenő ennyit halkult"},
        {QStringLiteral("smart_intro_max_ms"), "Lágy intrónál legfeljebb ennyivel korábban indul"},
        {QStringLiteral("smart_tight_ms"), "Hirtelen vég, erős kezdés: átfedés"},
        {QStringLiteral("smart_max_overlap_ms"), "Leghosszabb átfedés"},
        {QStringLiteral("smart_flow"), "Tempó és hangnem figyelése"},
        {QStringLiteral("smart_tempo_tol_pct"), "Egyezőnek számító tempóeltérés"},
        {QStringLiteral("smart_clash_overlap_ms"), "Ütköző tempónál vagy hangnemnél az átfedés legfeljebb"},
        {QStringLiteral("smart_all_items"), "Automatikus mix a nem zenei elemeknél is (jingle, reklám, hírek, voice track)"},
        {QStringLiteral("smart_saved_wins"), "A Mix editorban mentett átmenet és az elem saját mix pontja ilyenkor is érvényes"},
        {QStringLiteral("smart_hidden_track"), "Rejtett szám felismerése"},
        {QStringLiteral("smart_segue_gap_ms"), "Szünet nem zenei elemnél"},
        {QStringLiteral("smart_hidden_silence_ms"), "Rejtett szám előtti csend legalább"},
        {QStringLiteral("dead_air_guard"), "Csendvédelem: ha a szóló elem hosszabb ideig néma, induljon a következő"},
        {QStringLiteral("cue_out_tail_ms"), "Lecsengés a küszöb után"},
        {QStringLiteral("cue_out_trim"), "A Csend levágása a cue outot is beállítja (ahol még nincs megadva)"},
        {QStringLiteral("cue_out_import"), "A háttérelemzés is beállítja a cue outot a zenéknél (ahol még nincs megadva)"},
        {QStringLiteral("player_map"), "Elemfajta szerinti lejátszó használata"}};
    return h.contains(key) ? i18n::text(h[key]) : key;
}

// Az Ütemező és a Reklám lap beállításai: mindegyik a maga jogával.
QString MainWindow::applyRemoteSettings(const QJsonObject &m, remote::Connection *c)
{
    const QString who = c->user.isEmpty() ? c->peer() : c->user;
    const QJsonObject set = m.value("set").toObject();
    bool follow = false, grids = false, any = false, ads = false;
    for (auto it = set.begin(); it != set.end(); ++it) {
        const QString v = it->toString();
        const QString right = remsync::settingRight(it.key());
        if (!right.isEmpty() && !c->perms.contains(right)) return TR("Ehhez nincs jogod (%1).").arg(remote::permName(right));
        if (right.isEmpty() || !it->isString() || v.size() > 20000) return TR("Ez távolról nem módosítható.");
    }
    // A mix és a lejátszók beállításai számok (a sablonok kivételével).
    for (auto it = set.begin(); it != set.end(); ++it) {
        if (remsync::settingRight(it.key()) != QLatin1String("settings")) continue;
        bool ok = true;
        const double v = it.key() == QLatin1String("mix_templates") ? 0 : it->toString().toDouble(&ok);
        if (!ok || std::abs(v) > 1000000) return TR("Ez távolról nem módosítható.");
        if (it.key() == QLatin1String("mix_templates") && !QJsonDocument::fromJson(it->toString().toUtf8()).isArray()) return TR("Ez távolról nem módosítható.");
    }
    bool program = false;
    for (auto it = set.begin(); it != set.end(); ++it) {
        const QString v = it->toString();
        if (it.key() == QLatin1String("fix_auto_enabled")) {
            noteRemote(c, remote::permName(QStringLiteral("schedule")), v != QLatin1String("0") ? TR("automatikus igazítás be") : TR("automatikus igazítás ki"));
            setFixAutoEnabled(v != QLatin1String("0"), TR("távoli szerkesztő: %1").arg(who));
            continue;
        }
        if (db_->setting(it.key(), QStringLiteral("\x01")) == v) continue;
        if (it.key() == QLatin1String("active_week_grid")) {
            bool there = false;
            for (const WeekGrid &g : db_->weekGrids()) there = there || QString::number(g.id) == v;
            if (!there) continue;
            grids = true;
        }
        follow = follow || it.key() == QLatin1String("fix_auto_follow");
        db_->setSetting(it.key(), v);
        const QString right = remsync::settingRight(it.key());
        if (right == QLatin1String("settings")) {
            program = true;
            const bool blob = it.key() == QLatin1String("mix_templates") || it.key().startsWith(QLatin1String("mix_template_cat_"));
            noteRemote(c, remote::permName(right), blob ? TR("mix sablonok módosítva") : TR("beállítás: %1 = %2").arg(settingLabel(it.key()), v));
            continue;
        }
        const bool ad = right == QLatin1String("ads");
        (ad ? ads : any) = true;
        if (!it.key().startsWith(QLatin1String("ad_places_own_")))        // a blokkhelyek módosítása már benne van
            noteRemote(c, remote::permName(ad ? QStringLiteral("ads") : QStringLiteral("schedule")), TR("beállítás: %1 = %2").arg(settingLabel(it.key()), v.simplified().left(80)));
    }
    if (follow) {
        fixAutoOverride_ = -1;
        storeFixOverride();
        fixAutoSwitched(fixAutoBtn_ && fixAutoBtn_->isChecked());
        syncFixAutoUi();
    }
    if (grids) emit db_->weekGridsChanged();
    if (any) {
        if (schedPage_) schedPage_->reloadRules();
        updateFixBar();
    }
    if (ads) emit db_->adsChanged();
    if (program) reloadMixSettings();
    remoteSync_->pollSoon();
    return {};
}
