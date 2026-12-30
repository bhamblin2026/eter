#include "RemoteSync.h"
#include "Remote.h"
#include "core/ErrorLog.h"
#include "audio/Decoder.h"
#include "db/Database.h"
#include "db/Dialect.h"
#include "core/CartNumbers.h"
#include "i18n.h"

#include <QApplication>
#include <QCryptographicHash>
#include <QDateTime>
#include <QDir>
#include <QFileInfo>
#include <QJsonDocument>
#include <QMap>
#include <QRegularExpression>
#include <QSqlError>
#include <QSqlQuery>
#include <QTimer>
#include <QUuid>
#include <algorithm>
#include <cmath>

QStringList audioExtensions();         // ui/Library.cpp

namespace remsync {

const QVector<Table> &tables()
{
    static const QVector<Table> l{
        {QStringLiteral("categories"), QStringLiteral("id"), true, QStringLiteral("library")},
        {QStringLiteral("items"), QStringLiteral("id"), true, QStringLiteral("library")},
        {QStringLiteral("item_categories"), QStringLiteral("item_id"), false, QStringLiteral("library")},
        {QStringLiteral("ad_groups"), QStringLiteral("id"), true, QStringLiteral("ads"), true},
        {QStringLiteral("ad_campaigns"), QStringLiteral("id"), true, QStringLiteral("ads"), true},
        {QStringLiteral("ad_campaign_spots"), QStringLiteral("campaign_id"), false, QStringLiteral("library")},
        // Napló: órasémák, heti rácsok, mentett playlistek, időzítések
        {QStringLiteral("ad_places"), QStringLiteral("weekday"), false, QStringLiteral("ads"), false, false, {QStringLiteral("hour"), QStringLiteral("minute")}},
        {QStringLiteral("clocks"), QStringLiteral("id"), true, QStringLiteral("schedule"), true},
        {QStringLiteral("clock_slots"), QStringLiteral("clock_id"), false, QStringLiteral("schedule"), false, true},
        {QStringLiteral("clock_slot_weights"), QStringLiteral("slot_id"), false, QStringLiteral("schedule")},
        {QStringLiteral("clock_injects"), QStringLiteral("clock_id"), false, QStringLiteral("schedule"), false, true},
        {QStringLiteral("week_grids"), QStringLiteral("id"), true, QStringLiteral("schedule"), true},
        {QStringLiteral("week_grid"), QStringLiteral("grid_id"), false, QStringLiteral("schedule"), false, false, {QStringLiteral("weekday"), QStringLiteral("hour")}},
        {QStringLiteral("week_grid_periods"), QStringLiteral("id"), true, QStringLiteral("schedule"), true},
        {QStringLiteral("saved_playlists"), QStringLiteral("id"), true, QStringLiteral("schedule"), true},
        {QStringLiteral("saved_playlist_items"), QStringLiteral("playlist_id"), false, QStringLiteral("schedule")},
        {QStringLiteral("timed_events"), QStringLiteral("id"), true, QStringLiteral("schedule"), true},
    };
    return l;
}
bool tableAllowed(const Table &t, const QStringList &perms)
{
    return perms.contains(t.perm) || (t.name == QLatin1String("ad_campaign_spots") && perms.contains(QStringLiteral("ads")));
}
bool barConflict(const QString &name)
{
    if (name == QLatin1String("ad_campaign_spots")) return true;
    for (const Table &t : tables())
        if (t.name == name) return t.perm != QLatin1String("library");
    return false;
}
QString reference(const QString &column)
{
    static const QHash<QString, QString> h{
        {QStringLiteral("category_id"), QStringLiteral("categories")}, {QStringLiteral("parent_id"), QStringLiteral("categories")},
        {QStringLiteral("sweeper_category_id"), QStringLiteral("categories")},
        {QStringLiteral("hook_intro_category_id"), QStringLiteral("categories")}, {QStringLiteral("hook_intro_item"), QStringLiteral("items")},
        {QStringLiteral("hook_sfx_category_id"), QStringLiteral("categories")}, {QStringLiteral("hook_sfx_item"), QStringLiteral("items")},
        {QStringLiteral("hook_outro_category_id"), QStringLiteral("categories")}, {QStringLiteral("hook_outro_item"), QStringLiteral("items")}, {QStringLiteral("item_id"), QStringLiteral("items")},
        {QStringLiteral("clock_id"), QStringLiteral("clocks")}, {QStringLiteral("slot_id"), QStringLiteral("clock_slots")},
        {QStringLiteral("grid_id"), QStringLiteral("week_grids")}, {QStringLiteral("playlist_id"), QStringLiteral("saved_playlists")},
        {QStringLiteral("saved_playlist_id"), QStringLiteral("saved_playlists")}, {QStringLiteral("campaign_id"), QStringLiteral("ad_campaigns")},
        {QStringLiteral("ad_group_id"), QStringLiteral("ad_groups")}, {QStringLiteral("ad_intro_item"), QStringLiteral("items")}, {QStringLiteral("ad_outro_item"), QStringLiteral("items")}};
    return h.value(column);
}
// Az ütemezés táblái (a hangtárén kívüliek): itt a szerkesztőben új sor ideiglenes azonosítót kap.
static const QStringList &localIdTables()
{
    static const QStringList l{QStringLiteral("clocks"), QStringLiteral("clock_slots"), QStringLiteral("clock_injects"), QStringLiteral("week_grids"),
                               QStringLiteral("week_grid_periods"), QStringLiteral("saved_playlists"), QStringLiteral("timed_events"), QStringLiteral("ad_campaigns"), QStringLiteral("ad_groups")};
    return l;
}
const Table *table(const QString &name)
{
    for (const Table &t : tables())
        if (t.name == name) return &t;
    return nullptr;
}

const QSet<QString> &mixColumns()
{
    static const QSet<QString> s{QStringLiteral("cue_in_ms"), QStringLiteral("intro_ms"), QStringLiteral("mix_out_ms"), QStringLiteral("cue_out_ms"),
                                 QStringLiteral("mix_in_ms"), QStringLiteral("fade_out_ms"), QStringLiteral("fade_curve"), QStringLiteral("volume_env"),
                                 QStringLiteral("music_key"), QStringLiteral("vocal"), QStringLiteral("genre"), QStringLiteral("trans"), QStringLiteral("comment"),
                                 QStringLiteral("ending"), QStringLiteral("rest_h"), QStringLiteral("valid_from"), QStringLiteral("valid_until"),
                                 QStringLiteral("modified_at"), QStringLiteral("hook_in_ms"), QStringLiteral("hook_out_ms")};
    return s;
}

// Ezeket a playout vezeti: a szerkesztőből nem jöhetnek.
static const QSet<QString> &ownedColumns()
{
    static const QSet<QString> s{QStringLiteral("id"), QStringLiteral("play_count"), QStringLiteral("request_count"), QStringLiteral("last_played_at"), QStringLiteral("added_at"),
                                 QStringLiteral("file_size"), QStringLiteral("file_mtime"), QStringLiteral("rot")};
    return s;
}
// Ezek eltérése nem ütközés (minden mentés átírja).
// A háttérelemzés eredménye: ezt a playout számolja, a szerkesztőből csak új hanggal együtt jöhet (nullázva).
static bool analysed(const QString &col) { return col == QLatin1String("auto_mix_out_ms") || col == QLatin1String("auto_intro_ms") || col == QLatin1String("auto_intro_conf") || col == QLatin1String("analysis_ver"); }
static QString sqlProblem(const QSqlQuery &q, const QString &tbl)
{
    elog::warning(QStringLiteral("Távoli kapcsolat"), QStringLiteral("%1: %2 (%3)").arg(tbl, q.lastError().text(), q.lastQuery().left(200)));
    return TR("A playout nem tudta elmenteni: %1").arg(q.lastError().databaseText());
}
static bool harmless(const QString &col)
{
    return col == QLatin1String("modified_at") || col == QLatin1String("disabled_at") || col == QLatin1String("updated_at") || col == QLatin1String("created_at")
           || col == QLatin1String("last_fired_at");
}

static const QStringList &scheduleKeys()
{
    static const QStringList l = [] {
        QStringList k;
        for (const char *x : {"artist_separation_min", "title_separation_min", "artist_separators", "artist_groups", "rule_slow_max", "rule_jingle_max", "rule_energy_jump",
                              "rule_bpm_jump_pct", "rule_key", "rule_vocal_max", "rule_genre_max", "fixed_time_policy", "fix_adjust", "fix_fill_category", "fill_tolerance_s",
                              "fix_gap_fill", "fix_gap_over_s", "fix_auto_enabled", "fix_auto_follow", "stretch_on", "stretch_pct", "stretch_songs", "stretch_use", "hard_overrun", "hard_keep_pct", "hard_filler_category", "hard_early_s",
                              "ads_never_drop", "soft_window_min", "soft_early_min", "soft_late_min", "soft_adjust", "auto_generate", "generate_ahead_hours", "generate_mode", "generate_at", "generate_days", "sweeper_intro_only", "sweeper_align", "hook_fade_ms",
                              "daypart_starts", "active_week_grid"})
            k << QLatin1String(x);
        return k;
    }();
    return l;
}
static const QStringList &adKeys()
{
    static const QStringList l = [] {
        QStringList k;
        for (const char *x : {"ad_block_max_s", "ad_block_max_n", "ad_block_intro", "ad_block_outro", "ad_one_per_client", "ad_one_per_sector", "ad_carry", "ad_block_hard",
                              "ad_max_delay_min", "ad_sectors", "ad_group0_name"})
            k << QLatin1String(x);
        for (int d = 1; d <= 7; ++d) k << QStringLiteral("ad_places_own_%1").arg(d);
        return k;
    }();
    return l;
}
static const QStringList &programKeys()
{
    static const QStringList l = [] {
        QStringList k;
        for (const char *x : {"auto_mix_threshold_db", "auto_cue_threshold_db", "default_fade_out_ms", "smart_mix", "smart_end_depth_db", "smart_fade_depth_db",
                              "smart_max_overlap_ms", "smart_intro_max_ms", "smart_tight_ms", "smart_flow", "smart_tempo_tol_pct", "smart_clash_overlap_ms",
                              "smart_all_items", "smart_segue_gap_ms", "smart_saved_wins", "smart_hidden_track", "smart_hidden_silence_ms", "mix_templates",
                              "cue_out_import", "cue_out_jingle_db", "cue_out_music_db", "cue_out_tail_ms", "cue_out_trim", "auto_trim_lead", "dead_air_guard",
                              "dead_air_ms", "assist_auto_transitions", "remove_played", "keep_played", "player_map"})
            k << QLatin1String(x);
        for (const QString &kind : kindKeys()) k << QStringLiteral("player_map_") + kind;
        return k;
    }();
    return l;
}
QString settingRight(const QString &key)
{
    if (programKeys().contains(key)) return QStringLiteral("settings");
    if (const QString c = QStringLiteral("mix_template_cat_"); key.startsWith(c)) {
        bool ok = false;
        key.mid(c.size()).toInt(&ok);
        return ok ? QStringLiteral("settings") : QString();
    }
    if (adKeys().contains(key)) return QStringLiteral("ads");
    if (scheduleKeys().contains(key)) return QStringLiteral("schedule");
    const QString p = QStringLiteral("fix_fill_category_clock_");
    bool number = false;
    if (key.startsWith(p)) key.mid(p.size()).toInt(&number);
    return number ? QStringLiteral("schedule") : QString();
}

QStringList settingKeys(Database *db)
{
    QStringList out = scheduleKeys() + adKeys() + programKeys();
    // Csak olvasásra: ezek az Ütemező becsléseihez kellenek.
    out << QStringLiteral("numbering");                      // a számok alakja és tartományai (csak olvasásra)
    out << QStringLiteral("ext_enabled") << QStringLiteral("ext_dir") << QStringLiteral("ext_fallback_clock") << QStringLiteral("ext_clock_id");
    for (const Clock &c : db->clocks()) out << QStringLiteral("fix_fill_category_clock_%1").arg(c.id);
    for (const Category &c : db->categories()) out << QStringLiteral("mix_template_cat_%1").arg(c.id);
    return out;
}

// ---- közös segédek

static QString quoted(const QString &c) { return dialect::isServer() ? QLatin1Char('`') + c + QLatin1Char('`') : QLatin1Char('"') + c + QLatin1Char('"'); }
static QString quotedList(const QStringList &cols)
{
    QStringList q;
    for (const QString &c : cols) q << quoted(c);
    return q.join(QStringLiteral(", "));
}

static QStringList readColumns(const QString &table)
{
    QStringList out;
    QSqlQuery q;
    if (dialect::isServer()) {
        q.prepare(QStringLiteral("SELECT column_name FROM information_schema.columns WHERE table_schema = DATABASE() AND table_name = ? "
                                 "AND (generation_expression IS NULL OR generation_expression = '') AND column_name <> 'eter_mod' ORDER BY ordinal_position"));
        q.addBindValue(table);
        q.exec();
    } else {
        q.exec(QStringLiteral("SELECT name FROM pragma_table_xinfo('%1') WHERE hidden = 0").arg(table));
    }
    while (q.next()) out << q.value(0).toString();
    return out;
}
static const QStringList &sourceColumns(const QString &table)
{
    static QHash<QString, QStringList> h;
    auto it = h.find(table);
    if (it == h.end() || it->isEmpty()) it = h.insert(table, readColumns(table));
    return *it;
}

static QJsonValue toJson(const QVariant &v)
{
    if (v.isNull() || !v.isValid()) return QJsonValue(QJsonValue::Null);
    switch (v.metaType().id()) {
    case QMetaType::Bool: case QMetaType::Char: case QMetaType::SChar: case QMetaType::UChar: case QMetaType::Short: case QMetaType::UShort:
    case QMetaType::Int: case QMetaType::UInt: case QMetaType::Long: case QMetaType::ULong: case QMetaType::LongLong: case QMetaType::ULongLong:
        return v.toLongLong();
    case QMetaType::Double: case QMetaType::Float: return v.toDouble();
    case QMetaType::QByteArray: return QString::fromUtf8(v.toByteArray());
    default: return v.toString();
    }
}
static QVariant fromJson(const QJsonValue &j)
{
    if (j.isNull() || j.isUndefined()) return QVariant();
    if (j.isDouble()) {
        const double d = j.toDouble();
        return d == std::floor(d) && std::abs(d) < 9e15 ? QVariant(j.toInteger()) : QVariant(d);
    }
    if (j.isBool()) return j.toBool() ? 1 : 0;
    return j.toString();
}
static bool same(const QJsonValue &a, const QJsonValue &b)
{
    if (a.isDouble() && b.isDouble()) return std::abs(a.toDouble() - b.toDouble()) <= 1e-6 * std::max(1.0, std::abs(a.toDouble()));
    const bool na = a.isNull() || a.isUndefined(), nb = b.isNull() || b.isUndefined();
    if (na || nb) return na && nb;
    return a == b;
}
static bool sameRows(const QJsonArray &a, const QJsonArray &b)
{
    if (a.size() != b.size()) return false;
    // A csoport sorainak sorrendje nem számít.
    QVector<bool> used(b.size(), false);
    for (const QJsonValue &x : a) {
        const QJsonArray ra = x.toArray();
        bool found = false;
        for (int j = 0; j < b.size() && !found; ++j) {
            const QJsonArray rb = b[j].toArray();
            if (used[j] || ra.size() != rb.size()) continue;
            bool eq = true;
            for (int i = 0; i < ra.size() && eq; ++i) eq = same(ra[i], rb[i]);
            if (eq) used[j] = found = true;
        }
        if (!found) return false;
    }
    return true;
}
static QJsonObject rowObject(const QStringList &cols, const QJsonArray &row)
{
    QJsonObject o;
    for (int i = 0; i < cols.size() && i < row.size(); ++i) o.insert(cols[i], row[i]);
    return o;
}
static QStringList stringList(const QJsonValue &v)
{
    QStringList out;
    for (const QJsonValue &x : v.toArray()) out << x.toString();
    return out;
}

// A hangtár gyorsítótárának és a felületnek a frissítése, miután a sorokat közvetlenül írtuk.
// structural: lett új vagy eltűnt elem (a lista sorai változnak, nem csak az adataik).
static void refreshAfter(Database *db, const QSet<QString> &tbls, const QSet<int> &items, bool structural)
{
    if (!items.isEmpty()) cartno::reconcile(db);              // a számok kulcsai a frissen írt elemekhez (és a szám alakja)
    if (tbls.contains(QStringLiteral("categories"))) {
        const QVector<Item> renamed = db->refreshCachedCategoryNames();
        if (!renamed.isEmpty()) db->notifyItemsUpdated(renamed);
    }
    if (!items.isEmpty()) {
        const Database::ItemDelta d = db->applyExternalItems(items);
        QVector<Item> updated = d.updatedItems;
        if (d.full) {
            db->dropItemsCache();                          // nincs érvényes gyorsítótár: a következő kérés olvas újra
            if (items.size() > 500) structural = true;
            else
                for (int id : items)
                    if (const Item it = db->item(id); it.id) updated << it;
        }
        structural = structural || !d.inserted.isEmpty() || !d.removed.isEmpty();
        if (structural) db->notifyItemsChanged();
        else if (!updated.isEmpty()) db->notifyItemsUpdated(updated);
        if (structural) emit db->categoriesChanged();      // az elemszámok
    } else if (tbls.contains(QStringLiteral("categories"))) {
        emit db->categoriesChanged();
    }
    auto has = [&](std::initializer_list<const char *> names) {
        for (const char *n : names)
            if (tbls.contains(QLatin1String(n))) return true;
        return false;
    };
    const bool grids = has({"week_grids", "week_grid", "week_grid_periods"});
    if (grids) emit db->weekGridsChanged();
    if (grids || has({"clocks", "clock_slots", "clock_slot_weights", "clock_injects", "ad_places"})) emit db->clocksChanged();
    if (has({"saved_playlists", "saved_playlist_items"})) emit db->savedPlaylistsChanged();
    if (has({"timed_events"})) emit db->timedEventsChanged();
    if (has({"ad_campaigns", "ad_campaign_spots", "ad_places", "ad_groups"})) emit db->adsChanged();
}

QString titleFor(Database *db, const QString &tbl, qint64 key, const QJsonArray &rows, const QStringList &c)
{
    auto clock = [db](qint64 id) {
        for (const Clock &x : db->clocks())
            if (x.id == id) return TR("Óraséma: %1").arg(x.name);
        return QString();
    };
    if (tbl == QLatin1String("items") || tbl == QLatin1String("item_categories")) return db->item(int(key)).title;
    if (tbl == QLatin1String("ad_campaign_spots")) {
        for (const AdCampaign &a : db->adCampaigns())
            if (a.id == key) return TR("Kampány: %1").arg(a.name);
        return {};
    }
    if (tbl == QLatin1String("ad_places")) return TR("Blokkhelyek: %1").arg(key ? i18n::locale().dayName(int(std::clamp<qint64>(key, 1, 7))) : TR("Minden nap"));
    const QString name = rows.isEmpty() ? QString() : rowObject(c, rows[0].toArray()).value("name").toString();
    if (tbl == QLatin1String("ad_groups")) return TR("Blokkcsoport: %1").arg(name);
    if (tbl == QLatin1String("ad_campaigns")) return TR("Kampány: %1").arg(name);
    if (tbl == QLatin1String("categories")) return TR("Kategória: %1").arg(name);
    if (tbl == QLatin1String("clocks")) return TR("Óraséma: %1").arg(name);
    if (tbl == QLatin1String("clock_slots") || tbl == QLatin1String("clock_injects")) return clock(key);
    if (tbl == QLatin1String("clock_slot_weights")) {
        QSqlQuery q(QStringLiteral("SELECT clock_id FROM clock_slots WHERE id = %1").arg(key));
        return q.next() ? clock(q.value(0).toLongLong()) : QString();
    }
    if (tbl == QLatin1String("week_grid") || tbl == QLatin1String("week_grids")) {
        for (const WeekGrid &g : db->weekGrids())
            if (g.id == key) return TR("Heti rács: %1").arg(Database::gridDisplayName(g));
        return TR("Heti rács: %1").arg(name);
    }
    if (tbl == QLatin1String("week_grid_periods")) return TR("A heti rácsok időszakai");
    if (tbl == QLatin1String("saved_playlists")) return TR("Mentett playlist: %1").arg(name);
    if (tbl == QLatin1String("saved_playlist_items")) {
        for (const SavedPlaylist &p : db->savedPlaylists())
            if (p.id == key) return TR("Mentett playlist: %1").arg(p.name);
        return {};
    }
    if (tbl == QLatin1String("timed_events")) {
        const int s = rows.isEmpty() ? 0 : rowObject(c, rows[0].toArray()).value("time_s").toInt();
        return TR("Időzítés: %1").arg(QTime(0, 0).addSecs(s).toString(QStringLiteral("HH:mm:ss")));
    }
    return {};
}

QString fieldLabel(const QString &col)
{
    static const QHash<QString, const char *> names{
        {QStringLiteral("title"), "Cím"}, {QStringLiteral("artist"), "Előadó"}, {QStringLiteral("album"), "Album"}, {QStringLiteral("year"), "Év"},
        {QStringLiteral("category_id"), "Kategória"}, {QStringLiteral("client"), "Ügyfél"}, {QStringLiteral("talent"), "Bemondó"},
        {QStringLiteral("out_cue"), "Kimenő szöveg"}, {QStringLiteral("comment"), "Megjegyzés"}, {QStringLiteral("valid_from"), "Kezdet"},
        {QStringLiteral("valid_until"), "Vége"}, {QStringLiteral("cart_no"), "Szám"}, {QStringLiteral("genre"), "Műfaj"},
        {QStringLiteral("name"), "Név"}, {QStringLiteral("start_date"), "Kezdet"}, {QStringLiteral("end_date"), "Vége"}, {QStringLiteral("sector"), "Ágazat"},
        {QStringLiteral("gain_db"), "Hangerő"}, {QStringLiteral("item_id"), "Elem"}, {QStringLiteral("on_date"), "Dátum"}};
    return names.contains(col) ? i18n::text(names[col]) : QString();
}

// Mi változott egy sorban vagy csoportban, röviden (a módosítások naplójához).
static QString changeText(Database *db, const Table &t, const QStringList &cols, const QJsonArray &before, const QJsonArray &after)
{
    if (sameRows(before, after)) return {};
    if (!t.single) {
        static const QHash<QString, const char *> names{
            {QStringLiteral("item_categories"), "további kategóriái módosultak"}, {QStringLiteral("ad_campaign_spots"), "reklámjai módosultak"}, {QStringLiteral("ad_places"), "módosultak"},
            {QStringLiteral("clock_slots"), "sorai módosultak"}, {QStringLiteral("clock_slot_weights"), "arányai módosultak"}, {QStringLiteral("clock_injects"), "beszórása módosult"},
            {QStringLiteral("week_grid"), "beosztása módosult"}, {QStringLiteral("saved_playlist_items"), "elemei módosultak"}};
        return names.contains(t.name) ? i18n::text(names[t.name]) : QString();
    }
    if (before.isEmpty()) return TR("új");
    if (after.isEmpty()) return TR("törölve");
    const QJsonObject a = rowObject(cols, before[0].toArray()), b = rowObject(cols, after[0].toArray());
    QStringList parts;
    bool more = false;
    for (const QString &x : cols) {
        if (harmless(x) || ownedColumns().contains(x) || analysed(x) || same(a.value(x), b.value(x))) continue;
        if (x == QLatin1String("enabled") && parts.size() < 4) {
            parts << (b.value(x).toInt() ? TR("bekapcsolva") : TR("kikapcsolva"));
            continue;
        }
        if (x == QLatin1String("grid") && parts.size() < 4) {
            auto week = [](const QJsonValue &v) { int n = 0; for (const QChar &d : v.toString()) n += std::max(0, d.digitValue()); return n; };
            parts << TR("heti rács módosult (%1 → %2 adás)").arg(week(a.value(x))).arg(week(b.value(x)));
            continue;
        }
        const QString label = fieldLabel(x);
        if (label.isEmpty() || parts.size() >= 4) {
            more = true;
            continue;
        }
        auto text = [&](const QJsonValue &v) {
            const QString s = x == QLatin1String("category_id") ? db->categoryPath(v.toInt()) : x == QLatin1String("item_id") ? db->item(v.toInt()).title : fromJson(v).toString();
            return s.isEmpty() ? TR("(üres)") : s.left(60);
        };
        parts << QStringLiteral("%1: „%2” → „%3”").arg(label, text(a.value(x)), text(b.value(x)));
    }
    if (parts.isEmpty()) return more ? TR("adatai módosultak") : QString();
    if (more) parts << TR("és más adatok");
    return parts.join(QStringLiteral(", "));
}

// ================================================================= a playout oldala

Source::Source(Database *db, QObject *parent) : QObject(parent), db_(db), timer_(new QTimer(this)), copyTimer_(new QTimer(this))
{
    connect(timer_, &QTimer::timeout, this, &Source::poll);
    copyTimer_->setInterval(4);
    connect(copyTimer_, &QTimer::timeout, this, &Source::copyStep);
}
Source::~Source() { if (triggers_) removeTriggers(); }

void Source::setActive(bool on)
{
    if (on == active_) return;
    active_ = on;
    dirty_.clear();
    if (!on) {
        timer_->stop();
        copyTimer_->stop();
        copies_.clear();
        if (triggers_) removeTriggers();
        return;
    }
    lastSettings_ = settings();
    lastMissing_ = missingNow();
    lastFull_.clear();
    if (dialect::isServer()) {
        logSeen_ = db_->changeLogMax();
        modSeen_ = db_->serverModStamp();
        writesSeen_ = dialect::itemWriteCount();
        knownItems_.clear();
        if (!modSeen_.isEmpty()) {
            QSqlQuery q(QStringLiteral("SELECT id FROM items"));
            while (q.next()) knownItems_.insert(q.value(0).toLongLong());
        }
        timer_->setInterval(1000);
    } else {
        triggers_ = installTriggers();
        timer_->setInterval(250);
    }
    timer_->start();
}

// Ideiglenes triggerek a fő kapcsolaton: az adatbázisfájlba nem kerül semmi.
bool Source::installTriggers()
{
    QSqlQuery q;
    q.exec(QStringLiteral("CREATE TEMP TABLE IF NOT EXISTS _rmt_log (tbl TEXT NOT NULL, k INTEGER NOT NULL)"));
    q.exec(QStringLiteral("DELETE FROM temp._rmt_log"));
    bool ok = true;
    for (const Table &t : tables()) {
        const QString ins = QStringLiteral("INSERT INTO _rmt_log (tbl, k) VALUES ('%1', %2.\"%3\");");
        const QString n = ins.arg(t.name, QStringLiteral("NEW"), t.key), o = ins.arg(t.name, QStringLiteral("OLD"), t.key);
        ok = ok && q.exec(QStringLiteral("CREATE TEMP TRIGGER IF NOT EXISTS _rmt_%1_i AFTER INSERT ON main.\"%1\" BEGIN %2 END").arg(t.name, n));
        ok = ok && q.exec(QStringLiteral("CREATE TEMP TRIGGER IF NOT EXISTS _rmt_%1_u AFTER UPDATE ON main.\"%1\" BEGIN %2 %3 END").arg(t.name, n, o));
        ok = ok && q.exec(QStringLiteral("CREATE TEMP TRIGGER IF NOT EXISTS _rmt_%1_d AFTER DELETE ON main.\"%1\" BEGIN %2 END").arg(t.name, o));
    }
    if (!ok) elog::error(QStringLiteral("Távoli kapcsolat"), QStringLiteral("A változások figyelése nem indult el: %1").arg(q.lastError().text()));
    return ok;
}

void Source::removeTriggers()
{
    triggers_ = false;
    if (!QSqlDatabase::contains() || !QSqlDatabase::database(QLatin1String(QSqlDatabase::defaultConnection), false).isOpen()) return;
    QSqlQuery q;
    for (const Table &t : tables())
        for (const char *e : {"i", "u", "d"}) q.exec(QStringLiteral("DROP TRIGGER IF EXISTS temp._rmt_%1_%2").arg(t.name, QLatin1String(e)));
    q.exec(QStringLiteral("DROP TABLE IF EXISTS temp._rmt_log"));
}

QJsonObject Source::settings() const
{
    QJsonObject o;
    static const QString none = QStringLiteral("\x01");
    for (const QString &k : settingKeys(db_)) {
        const QString v = db_->setting(k, none);
        o.insert(k, v == none ? QJsonValue(QJsonValue::Null) : QJsonValue(v));     // null: nincs beállítva, az alapérték érvényes
    }
    return o;
}

QJsonArray Source::missingNow() const
{
    QList<int> ids;
    if (missing_) {
        const QSet<int> m = missing_();
        ids = QList<int>(m.begin(), m.end());
    }
    std::sort(ids.begin(), ids.end());
    QJsonArray a;
    for (int id : ids) a.push_back(id);
    return a;
}

void Source::noteExternal(const QStringList &tbls, const QList<int> &itemIds, bool allItems)
{
    if (!active_) return;
    for (const QString &t : tbls) {
        if (!table(t)) continue;
        QSet<qint64> &s = dirty_[t];
        const bool big = t == QLatin1String("items") || t == QLatin1String("item_categories");
        if (big && !allItems) {
            for (int id : itemIds) s.insert(id);
        } else {
            s.insert(-1);                              // az egész tábla
        }
    }
}

void Source::pollSoon()
{
    if (active_) QTimer::singleShot(0, this, &Source::poll);
}

void Source::poll()
{
    if (!active_) return;
    if (dialect::isServer() && dialect::offline()) return;
    QSqlQuery q;
    q.setForwardOnly(true);
    if (!dialect::isServer()) {
        if (triggers_ && q.exec(QStringLiteral("SELECT DISTINCT tbl, k FROM temp._rmt_log"))) {
            bool any = false;
            while (q.next()) {
                dirty_[q.value(0).toString()].insert(q.value(1).toLongLong());
                any = true;
            }
            q.finish();
            if (any) q.exec(QStringLiteral("DELETE FROM temp._rmt_log"));
        }
    } else if (modSeen_.isEmpty()) {
        q.prepare(QStringLiteral("SELECT id, tbl, row_id FROM change_log WHERE id > ? ORDER BY id LIMIT 50000"));
        q.addBindValue(logSeen_);
        if (q.exec())
            while (q.next()) {
                logSeen_ = q.value(0).toLongLong();
                const QString t = q.value(1).toString();
                if (table(t)) dirty_[t].insert(q.value(2).isNull() ? -1 : q.value(2).toLongLong());
            }
    } else if (const qint64 w = dialect::itemWriteCount(); w != writesSeen_) {
        // Trigger nélküli szerver: a módosítás időbélyege szerint; a törlés az azonosítók listájából látszik.
        writesSeen_ = w;
        const QString now = db_->serverModStamp();
        for (const char *t : {"items", "item_categories"}) {
            q.prepare(QStringLiteral("SELECT DISTINCT %1 FROM %2 WHERE eter_mod >= ?").arg(QLatin1String(qstrcmp(t, "items") ? "item_id" : "id"), QLatin1String(t)));
            q.addBindValue(modSeen_);
            if (q.exec())
                while (q.next()) {
                    dirty_[QStringLiteral("items")].insert(q.value(0).toLongLong());
                    dirty_[QStringLiteral("item_categories")].insert(q.value(0).toLongLong());
                }
        }
        QSet<qint64> ids;
        if (q.exec(QStringLiteral("SELECT id FROM items"))) {
            while (q.next()) ids.insert(q.value(0).toLongLong());
            for (qint64 id : std::as_const(knownItems_))
                if (!ids.contains(id)) dirty_[QStringLiteral("items")].insert(id);
            knownItems_ = ids;
        }
        dirty_[QStringLiteral("categories")].insert(-1);
        if (!now.isEmpty()) modSeen_ = now;
    }
    const QHash<QString, QSet<qint64>> keys = std::exchange(dirty_, {});
    if (!keys.isEmpty()) sendKeys(keys);
    smallDue_ = smallDue_ || !keys.isEmpty() || !modSeen_.isEmpty();
    // A beállítások és a hiányzó fájlok ritkábban.
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    if (now - lastSlow_ < 2000) return;
    lastSlow_ = now;
    // Szerver mód: a kis táblák tartalma (csak a változott megy el). Trigger nélkül mindig, triggerrel egy változás után: ami egy
    // törléssel együtt törlődött, az a változásnaplóban nincs benne.
    if (dialect::isServer() && std::exchange(smallDue_, false)) {
        QHash<QString, QSet<qint64>> small;
        for (const Table &t : tables())
            if (t.name != QLatin1String("items") && t.name != QLatin1String("item_categories")) small[t.name].insert(-1);
        sendKeys(small);
    }
    QJsonObject msg{{"t", "db"}};
    if (const QJsonObject s = settings(); s != lastSettings_) msg.insert("settings", lastSettings_ = s);
    if (const QJsonArray m = missingNow(); m != lastMissing_) msg.insert("missing", lastMissing_ = m);
    if (msg.size() > 1) emit changed(msg);
}

void Source::sendKeys(const QHash<QString, QSet<qint64>> &keys)
{
    qsizetype n = 0;
    for (const QSet<qint64> &s : keys) n += s.size();
    const bool allItems = keys.value(QStringLiteral("items")).contains(-1) || keys.value(QStringLiteral("item_categories")).contains(-1);
    if (allItems || n > 20000) {
        emit changed(QJsonObject{{"t", "recopy"}});
        return;
    }
    for (const Table &t : tables()) {
        QSet<qint64> want = keys.value(t.name);
        if (want.isEmpty()) continue;
        const QStringList &cols = sourceColumns(t.name);
        const int kc = int(cols.indexOf(t.key));
        QSqlQuery q;
        q.setForwardOnly(true);
        if (want.contains(-1)) {                       // kis tábla: az egész
            QJsonArray rows;
            if (!q.exec(QStringLiteral("SELECT %1 FROM %2").arg(quotedList(cols), quoted(t.name)))) continue;
            while (q.next()) {
                QJsonArray r;
                for (int i = 0; i < cols.size(); ++i) r.push_back(toJson(q.value(i)));
                rows.push_back(r);
            }
            const QByteArray sum = QCryptographicHash::hash(QJsonDocument(rows).toJson(QJsonDocument::Compact), QCryptographicHash::Md5);
            if (lastFull_.value(t.name) == sum) continue;
            lastFull_.insert(t.name, sum);
            emit changed(QJsonObject{{"t", "db"}, {"full", QJsonObject{{"tbl", t.name}, {"cols", QJsonArray::fromStringList(cols)}, {"rows", rows}}}});
            continue;
        }
        const QList<qint64> list(want.begin(), want.end());
        for (qsizetype k = 0; k < list.size(); k += 400) {
            QStringList part;
            QHash<qint64, QJsonArray> got;
            for (qsizetype j = k; j < std::min<qsizetype>(k + 400, list.size()); ++j) {
                part << QString::number(list[j]);
                got.insert(list[j], {});
            }
            if (!q.exec(QStringLiteral("SELECT %1 FROM %2 WHERE %3 IN (%4)").arg(quotedList(cols), quoted(t.name), quoted(t.key), part.join(QLatin1Char(','))))) {
                noteExternal({t.name}, {}, true);      // most nem olvasható: később újra
                break;
            }
            while (q.next()) {
                QJsonArray r;
                for (int i = 0; i < cols.size(); ++i) r.push_back(toJson(q.value(i)));
                got[q.value(kc).toLongLong()].push_back(r);
            }
            QJsonArray changes;
            for (auto it = got.constBegin(); it != got.constEnd(); ++it)
                changes.push_back(QJsonObject{{"tbl", t.name}, {"k", it.key()}, {"rows", *it}});
            emit changed(QJsonObject{{"t", "db"}, {"cols", QJsonObject{{t.name, QJsonArray::fromStringList(cols)}}}, {"changes", changes}});
        }
    }
}

QJsonArray Source::rowsOf(const Table &t, qint64 key, bool *ok)
{
    const QStringList &cols = sourceColumns(t.name);
    QSqlQuery q;
    q.prepare(QStringLiteral("SELECT %1 FROM %2 WHERE %3 = ?").arg(quotedList(cols), quoted(t.name), quoted(t.key)));
    q.addBindValue(key);
    QJsonArray rows;
    const bool fine = q.exec();
    if (ok) *ok = fine;
    while (fine && q.next()) {
        QJsonArray r;
        for (int i = 0; i < cols.size(); ++i) r.push_back(toJson(q.value(i)));
        rows.push_back(r);
    }
    return rows;
}

QJsonObject Source::change(const QString &tbl, qint64 key)
{
    const Table *t = table(tbl);
    if (!t) return {};
    return QJsonObject{{"tbl", tbl}, {"k", key}, {"cols", QJsonArray::fromStringList(sourceColumns(tbl))}, {"rows", rowsOf(*t, key)}};
}

// ---- teljes másolat, darabokban (a felület és az adás nem áll meg alatta)

void Source::copyTo(remote::Connection *c)
{
    for (qsizetype i = copies_.size() - 1; i >= 0; --i)
        if (copies_[i].c == c) copies_.removeAt(i);
    copies_.push_back({c, 0, 0, true});
    copyTimer_->start();
}

void Source::copyStep()
{
    bool wait = true;
    for (qsizetype i = copies_.size() - 1; i >= 0; --i) {
        Copy &cp = copies_[i];
        if (!cp.c) {
            copies_.removeAt(i);
            continue;
        }
        if (cp.c->waiting() > 4 * 1024 * 1024) continue;       // a hálózat diktálja az iramot
        wait = false;
        const Table &t = tables()[cp.table];
        const QStringList &cols = sourceColumns(t.name);
        const int kc = int(cols.indexOf(t.key));
        for (int limit = 1500;; limit *= 4) {
            QSqlQuery q;
            q.setForwardOnly(true);
            q.prepare(QStringLiteral("SELECT %1 FROM %2 %3 ORDER BY %4 LIMIT %5")
                          .arg(quotedList(cols), quoted(t.name), cp.first ? QString() : QStringLiteral("WHERE %1 > ?").arg(quoted(t.key)), quoted(t.key)).arg(limit));
            if (!cp.first) q.addBindValue(cp.last);
            if (!q.exec()) {                                   // például megszakadt az adatbázis: a szerkesztő újra kéri
                cp.c->close();
                copies_.removeAt(i);
                break;
            }
            QJsonArray rows;
            QVector<qint64> keys;
            while (q.next()) {
                QJsonArray r;
                for (int c = 0; c < cols.size(); ++c) r.push_back(toJson(q.value(c)));
                rows.push_back(r);
                keys << q.value(kc).toLongLong();
            }
            const bool end = rows.size() < limit;
            if (!end && !t.single) {                            // a csoport ne szakadjon ketté
                const qint64 lastKey = keys.last();
                if (keys.first() == lastKey) continue;
                while (!keys.isEmpty() && keys.last() == lastKey) {
                    keys.removeLast();
                    rows.removeLast();
                }
            }
            if (!rows.isEmpty())
                cp.c->send(QJsonObject{{"t", "table"}, {"name", t.name}, {"cols", QJsonArray::fromStringList(cols)}, {"rows", rows}});
            if (!end) {
                cp.last = keys.last();
                cp.first = false;
            } else if (++cp.table < tables().size()) {
                cp.last = 0;
                cp.first = true;
            } else {
                cp.c->send(QJsonObject{{"t", "copied"}, {"settings", settings()}, {"missing", missingNow()}});
                copies_.removeAt(i);
            }
            break;
        }
    }
    if (copies_.isEmpty()) copyTimer_->stop();
    else copyTimer_->setInterval(wait ? 40 : 4);
}

// ---- a szerkesztő módosításai

QString Source::apply(const QJsonObject &m, const QStringList &perms, QJsonArray *results, QVector<int> *items, QVector<int> *newAudio)
{
    const QString uid = m.value("uid").toString();
    if (!uid.isEmpty() && recent_.contains(uid)) {             // a válasz elveszett, a köteg már átjött
        *results = recent_.value(uid);
        return {};
    }
    if (dialect::isServer() && (dialect::offline() || dialect::readOnly())) return TR("A playout adatbázisa most nem írható.");
    QVector<QJsonObject> list;
    for (const QJsonValue &v : m.value("changes").toArray()) list << v.toObject();
    if (list.size() > 5000) return TR("Túl sok módosítás egyszerre.");
    auto rank = [](const QJsonObject &o) {
        // A törlések a végén, fordított sorrendben: addigra a rájuk mutató sorok már mást mutatnak.
        for (int i = 0; i < tables().size(); ++i)
            if (tables()[i].name == o.value("tbl").toString()) return o.value("del").toBool() ? 1000 - i : i;
        return 99;
    };
    std::stable_sort(list.begin(), list.end(), [&](const QJsonObject &a, const QJsonObject &b) { return rank(a) < rank(b); });
    QSqlDatabase db = QSqlDatabase::database();
    if (!db.transaction()) return TR("A playout adatbázisa most nem írható.");
    QHash<QString, QHash<qint64, qint64>> map;
    QSet<QString> touched;
    QVector<int> mine, audio;
    QJsonArray out;
    bool structural = false;
    struct Done { const Table *t; qint64 key; QJsonArray before, after; };
    QVector<Done> done;
    for (const QJsonObject &c : std::as_const(list)) {
        QSqlQuery sp;
        sp.exec(QStringLiteral("SAVEPOINT eter_rmt"));
        const Table *nt = table(c.value("tbl").toString());
        QJsonArray before;
        if (nt && !c.value("new").toBool()) {
            const qint64 k = c.value("k").toInteger();
            before = rowsOf(*nt, nt->single ? k : map.value(reference(nt->key)).value(k, k));
        }
        QJsonObject r = applyOne(c, perms, map, &mine, &audio, &touched);
        if (nt && r.value("st").toString() == QLatin1String("ok")) done.push_back({nt, r.value("id").toInteger(), before, r.value("rows").toArray()});
        structural = structural || (c.value("new").toBool() && c.value("tbl").toString() == QLatin1String("items"));
        if (r.value("st").toString() == QLatin1String("ok")) {
            sp.exec(QStringLiteral("RELEASE SAVEPOINT eter_rmt"));
        } else {
            sp.exec(QStringLiteral("ROLLBACK TO SAVEPOINT eter_rmt"));
            if (const Table *t = table(r.value("tbl").toString())) r.insert("rows", rowsOf(*t, r.value("id").toInteger()));
        }
        out.push_back(r);
    }
    if (!db.commit()) {
        db.rollback();
        return TR("A playout adatbázisa most nem írható.");
    }
    *results = out;
    if (!uid.isEmpty()) {
        recent_.insert(uid, out);
        recentOrder_ << uid;
        while (recentOrder_.size() > 100) recent_.remove(recentOrder_.takeFirst());
    }
    if (!touched.isEmpty()) refreshAfter(db_, touched, QSet<int>(mine.begin(), mine.end()), structural);
    // A naplóhoz: ugyanannak a dolognak a módosításai egy sorban.
    for (const Done &d : std::as_const(done)) {
        const QStringList &cols = sourceColumns(d.t->name);
        const QString what = changeText(db_, *d.t, cols, d.before, d.after);
        if (what.isEmpty()) continue;
        const QString title = titleFor(db_, d.t->name, d.key, d.after.isEmpty() ? d.before : d.after, cols);
        const QString right = d.t->name == QLatin1String("ad_campaign_spots") ? QStringLiteral("ads") : d.t->perm;
        bool joined = false;
        for (Note &n : notes_)
            if (n.right == right && n.title == title && !title.isEmpty()) {
                if (!n.fresh && !n.what.contains(what)) n.what += QStringLiteral(", ") + what;
                joined = true;
            }
        if (!joined) notes_.push_back({right, title, what, d.t->single && d.before.isEmpty()});
    }
    if (items) *items = mine;
    if (newAudio) *newAudio = audio;
    pollSoon();
    return {};
}

QJsonObject Source::applyOne(const QJsonObject &c, const QStringList &perms, QHash<QString, QHash<qint64, qint64>> &map,
                             QVector<int> *items, QVector<int> *newAudio, QSet<QString> *touched)
{
    const QString tbl = c.value("tbl").toString();
    const qint64 askedKey = c.value("k").toInteger();
    const Table *t = table(tbl);
    qint64 key = askedKey;
    auto answer = [&](const char *st, const QString &why = {}) {
        QJsonObject o{{"tbl", tbl}, {"k", askedKey}, {"st", QLatin1String(st)}, {"id", key}};
        if (!why.isEmpty()) o.insert("error", why);
        if (t) {
            o.insert("cols", QJsonArray::fromStringList(sourceColumns(tbl)));
            o.insert("rows", rowsOf(*t, key));
        }
        return o;
    };
    if (!t || t->perm.isEmpty()) return answer("error", TR("Ez távolról nem módosítható."));
    const bool allowed = tableAllowed(*t, perms);
    bool lost = false;                                        // olyan sorra mutat, amelyik nem került be: az ő hibáját már jelezzük
    auto mapped = [&map, &lost](const QString &col, const QJsonValue &v) -> QJsonValue {
        const QString ref = reference(col);
        if (ref.isEmpty() || !v.isDouble()) return v;
        const qint64 id = map.value(ref).value(v.toInteger(), v.toInteger());
        lost = lost || id >= kLocalIds;
        return id;
    };
    const QStringList &have = sourceColumns(tbl);
    const bool isItem = tbl == QLatin1String("items");

    if (!t->single) {
        // Csoport (az elem további kategóriái, a kampány reklámjai): az egész csoport cserélődik.
        if (!allowed) return answer("error", TR("Ehhez nincs jogod (%1).").arg(remote::permName(t->perm)));
        key = map.value(reference(t->key)).value(askedKey, askedKey);
        if (key >= kLocalIds) return answer("held");
        const QStringList cols = stringList(c.value("cols"));
        for (const QString &x : cols)
            if (!have.contains(x)) return answer("error", TR("Ez távolról nem módosítható."));
        QVector<int> at;
        for (const QString &x : cols) at << int(have.indexOf(x));
        QJsonArray now;                                       // a mostani sorok, a kért oszlopokkal
        for (const QJsonValue &r : rowsOf(*t, key)) {
            QJsonArray p;
            for (int i : at) p.push_back(r.toArray()[i]);
            now.push_back(p);
        }
        QJsonArray want;
        for (const QJsonValue &r : c.value("rows").toArray()) {
            QJsonArray p;
            const QJsonArray ra = r.toArray();
            for (int i = 0; i < cols.size(); ++i) p.push_back(cols[i] == t->key ? QJsonValue(key) : mapped(cols[i], ra[i]));
            want.push_back(p);
        }
        if (lost) return answer("held");
        if (sameRows(now, want)) return answer("ok");
        const bool force = c.value("force").toBool();
        if (!t->merge.isEmpty()) {
            // Soronként: csak az itt módosított sorok számítanak; amit közben a stúdióban máshol írtak át, az marad.
            auto byKey = [&](const QJsonArray &rows) {
                QMap<QString, QJsonArray> h;
                for (const QJsonValue &r : rows) {
                    QStringList k;
                    for (const QString &x : t->merge) k << QString::number(r.toArray()[cols.indexOf(x)].toInteger());
                    h.insert(k.join(QLatin1Char('/')), r.toArray());
                }
                return h;
            };
            auto eq = [](const QMap<QString, QJsonArray> &a, const QMap<QString, QJsonArray> &b, const QString &k) {
                return a.contains(k) == b.contains(k) && (!a.contains(k) || sameRows(QJsonArray{QJsonValue(a[k])}, QJsonArray{QJsonValue(b[k])}));
            };
            const auto base = byKey(c.value("baseRows").toArray()), here = byKey(now), theirs = byKey(want);
            QMap<QString, QJsonArray> made = here;
            for (const QString &k : (base.keys() + theirs.keys())) {
                if (eq(base, theirs, k)) continue;
                if (!force && !eq(here, base, k) && !eq(here, theirs, k)) return answer("conflict");
                if (theirs.contains(k)) made[k] = theirs[k];
                else made.remove(k);
            }
            want = {};
            for (const QJsonArray &r : std::as_const(made)) want.push_back(r);
        } else if (!force && !sameRows(now, c.value("baseRows").toArray())) {
            return answer("conflict");
        }
        if (t->ownIds) {
            // A megmaradó sorok az azonosítójukkal együtt maradnak (a rájuk mutató arányok miatt), az újak itt kapnak azonosítót.
            const int ic = int(cols.indexOf(QStringLiteral("id"))), pc = int(cols.indexOf(QStringLiteral("position")));
            if (ic < 0) return answer("error", TR("Ez távolról nem módosítható."));
            QSet<qint64> had, stay;
            for (const QJsonValue &r : std::as_const(now)) had.insert(r.toArray()[ic].toInteger());
            for (const QJsonValue &r : std::as_const(want))
                if (had.contains(r.toArray()[ic].toInteger())) stay.insert(r.toArray()[ic].toInteger());
            QSqlQuery q;
            bool ok = true;
            for (qint64 id : std::as_const(had))
                if (!stay.contains(id)) ok = ok && q.exec(QStringLiteral("DELETE FROM %1 WHERE id = %2").arg(quoted(tbl)).arg(id));
            if (pc >= 0) ok = ok && q.exec(QStringLiteral("UPDATE %1 SET position = -id WHERE %2 = %3").arg(quoted(tbl), quoted(t->key)).arg(key));
            QStringList sets, ph;
            for (const QString &x : cols) {
                sets << quoted(x) + QStringLiteral(" = ?");
                if (x != QLatin1String("id")) ph << QStringLiteral("?");
            }
            QStringList fields = cols;
            fields.removeAll(QStringLiteral("id"));
            QJsonObject ids;
            for (const QJsonValue &v : std::as_const(want)) {
                if (!ok) break;
                const QJsonArray r = v.toArray();
                const qint64 id = r[ic].toInteger();
                const bool old = stay.contains(id);
                q.prepare(old ? QStringLiteral("UPDATE %1 SET %2 WHERE id = %3").arg(quoted(tbl), sets.join(QLatin1Char(','))).arg(id)
                              : QStringLiteral("INSERT INTO %1 (%2) VALUES (%3)").arg(quoted(tbl), quotedList(fields), ph.join(QLatin1Char(','))));
                for (int i = 0; i < cols.size(); ++i)
                    if (old || i != ic) q.addBindValue(fromJson(r[i]));
                ok = q.exec();
                if (ok && !old) {
                    const qint64 made = q.lastInsertId().toLongLong();
                    ids.insert(QString::number(id), made);
                    map[tbl].insert(id, made);
                }
            }
            if (!ok) return answer("error", sqlProblem(q, tbl));
            touched->insert(tbl);
            QJsonObject a = answer("ok");
            a.insert("ids", ids);
            return a;
        }
        QSqlQuery q;
        q.prepare(QStringLiteral("DELETE FROM %1 WHERE %2 = ?").arg(quoted(tbl), quoted(t->key)));
        q.addBindValue(key);
        bool ok = q.exec();
        QStringList ph;
        for (int i = 0; i < cols.size(); ++i) ph << QStringLiteral("?");
        for (const QJsonValue &r : std::as_const(want)) {
            if (!ok) break;
            q.prepare(QStringLiteral("INSERT INTO %1 (%2) VALUES (%3)").arg(quoted(tbl), quotedList(cols), ph.join(QLatin1Char(','))));
            for (const QJsonValue &v : r.toArray()) q.addBindValue(fromJson(v));
            ok = q.exec();
        }
        if (!ok) return answer("error", sqlProblem(q, tbl));
        touched->insert(tbl);
        if (tbl == QLatin1String("item_categories")) items->push_back(int(key));
        return answer("ok");
    }

    if (c.value("del").toBool()) {
        if (!allowed || !t->deletable) return answer("error", allowed ? TR("Ez távolról nem módosítható.") : TR("Ehhez nincs jogod (%1).").arg(remote::permName(t->perm)));
        const QJsonArray rows = rowsOf(*t, key);
        if (rows.isEmpty()) return answer("ok");
        const QJsonObject is = rowObject(have, rows[0].toArray()), base = c.value("base").toObject();
        if (!c.value("force").toBool())
            for (auto it = base.begin(); it != base.end(); ++it)
                if (!harmless(it.key()) && !ownedColumns().contains(it.key()) && have.contains(it.key()) && !same(is.value(it.key()), *it)) return answer("conflict");
        QSqlQuery q;
        if (tbl == QLatin1String("week_grids") && q.exec(QStringLiteral("SELECT COUNT(*) FROM week_grids")) && q.next() && q.value(0).toInt() <= 1)
            return answer("error", TR("Az utolsó heti rács nem törölhető."));
        bool ok = true;
        if (tbl == QLatin1String("clocks"))
            for (const char *x : {"week_grid", "grid_overrides"}) ok = ok && q.exec(QStringLiteral("DELETE FROM %1 WHERE clock_id = %2").arg(QLatin1String(x)).arg(key));
        ok = ok && q.exec(QStringLiteral("DELETE FROM %1 WHERE %2 = %3").arg(quoted(tbl), quoted(t->key)).arg(key));
        if (!ok) return answer("error", sqlProblem(q, tbl));
        touched->insert(tbl);
        if (tbl == QLatin1String("saved_playlists")) touched->insert(QStringLiteral("timed_events"));
        return answer("ok");
    }

    const bool fresh = c.value("new").toBool();
    QJsonObject set = c.value(fresh ? "row" : "set").toObject();
    for (auto it = set.begin(); it != set.end();) {
        if (ownedColumns().contains(it.key())) {
            it = set.erase(it);
            continue;
        }
        if (!have.contains(it.key()) || (it->isString() && it->toString().size() > 100000)) return answer("error", TR("Ez távolról nem módosítható."));
        if (!allowed && (fresh || !isItem || !perms.contains(QStringLiteral("mix")) || !mixColumns().contains(it.key())))
            return answer("error", TR("Ehhez nincs jogod (%1).").arg(remote::permName(t->perm)));
        *it = mapped(it.key(), *it);
        ++it;
    }
    if (lost) return answer("held");
    auto failure = [&](const QSqlQuery &q) {
        const QString why = q.lastError().text();
        if (why.contains(QLatin1String("unique"), Qt::CaseInsensitive) || why.contains(QLatin1String("duplicate"), Qt::CaseInsensitive)) {
            if (tbl == QLatin1String("clocks")) return TR("Ilyen nevű óraséma már van.");
            if (tbl == QLatin1String("saved_playlists")) return TR("Ilyen nevű playlist már van ebben a kategóriában.");
        }
        return why;
    };
    const QJsonArray nowRows = rowsOf(*t, key);
    const QJsonObject now = nowRows.isEmpty() ? QJsonObject() : rowObject(have, nowRows[0].toArray());
    QSqlQuery q;

    // Az új hang: csak a feltöltési mappába érkezett hangfájl lehet (más fájlra a szerkesztő nem mutathat).
    bool audio = false;
    if (isItem && set.contains(QStringLiteral("file_path")) && (fresh || !same(set.value("file_path"), now.value("file_path")))) {
        const QString path = set.value("file_path").toString();
        q.prepare(QStringLiteral("SELECT id FROM items WHERE file_path = ?"));
        q.addBindValue(path);
        if (q.exec() && q.next() && q.value(0).toLongLong() != (fresh ? 0 : key)) {
            if (!fresh) return answer("error", TR("Ez a fájl már egy másik elemé a hangtárban: %1").arg(QFileInfo(path).fileName()));
            key = q.value(0).toLongLong();                     // ez az elem egy korábbi, válasz nélkül maradt kérésből már megvan
            map[tbl].insert(askedKey, key);
            return answer("ok");
        }
        if (path.startsWith(QLatin1String(Item::kNoAudio))) {
            if (!fresh) return answer("error", TR("Ez távolról nem módosítható."));
        } else {
            const QFileInfo fi(path);
            const QString dir = QFileInfo(uploadFolder_ ? uploadFolder_() : QString()).canonicalFilePath();
            if (dir.isEmpty() || !fi.isFile() || !fi.canonicalFilePath().startsWith(dir + QLatin1Char('/')) || !audioExtensions().contains(fi.suffix().toLower()))
                return answer("error", TR("A hangfájl nincs a playouton."));
            set.insert(QStringLiteral("file_size"), fi.size());
            set.insert(QStringLiteral("file_mtime"), fi.lastModified().toSecsSinceEpoch());
            audio = true;
        }
    }
    // Szám és változat: egy pár csak egy elemé.
    if (isItem && (set.contains(QStringLiteral("cart_no")) || set.contains(QStringLiteral("version")))) {
        const qint64 no = (set.contains(QStringLiteral("cart_no")) ? set : now).value("cart_no").toInteger();
        const qint64 ver = (set.contains(QStringLiteral("version")) ? set : now).value("version").toInteger();
        q.prepare(QStringLiteral("SELECT id, version FROM items WHERE cart_no = ? AND id <> ?"));
        q.addBindValue(no);
        q.addBindValue(fresh ? 0 : key);
        qint64 top = 0;
        bool taken = false;
        if (no > 0 && q.exec())
            while (q.next()) {
                top = std::max(top, q.value(1).toLongLong());
                taken = taken || q.value(1).toLongLong() == ver;
            }
        if (taken && !fresh) return answer("error", TR("A(z) %1 szám közben foglalt lett a playouton.").arg(ver > 0 ? QStringLiteral("%1-%2").arg(no).arg(ver) : QString::number(no)));
        if (taken) {
            // Azonos című elem: a szám új változata; más elemnél a következő szabad szám.
            q.prepare(QStringLiteral("SELECT title FROM items WHERE cart_no = ? ORDER BY version LIMIT 1"));
            q.addBindValue(no);
            const bool same = q.exec() && q.next() && q.value(0).toString().compare(set.value("title").toString(), Qt::CaseInsensitive) == 0;
            const int category = set.value("category_id").toInt();
            QString kind;
            q.prepare(QStringLiteral("SELECT kind FROM categories WHERE id = ?"));
            q.addBindValue(category);
            if (q.exec() && q.next()) kind = q.value(0).toString();
            const int next = same ? 0 : db_->nextCartNo(kind, category);
            if (next) set.insert(QStringLiteral("cart_no"), next);
            else set.insert(QStringLiteral("version"), top + 1);
        }
    }

    if (!audio && !fresh)
        for (const char *x : {"auto_mix_out_ms", "auto_intro_ms", "auto_intro_conf", "analysis_ver"}) set.remove(QLatin1String(x));
    QStringList cols = set.keys();
    if (fresh) {
        if (nowRows.isEmpty() && key > 0 && key < kLocalIds) {
            cols.prepend(QStringLiteral("id"));
            set.insert(QStringLiteral("id"), key);
        }
        QStringList ph;
        for (int i = 0; i < cols.size(); ++i) ph << QStringLiteral("?");
        auto insert = [&] {
            q.prepare(QStringLiteral("INSERT INTO %1 (%2) VALUES (%3)").arg(quoted(tbl), quotedList(cols), ph.join(QLatin1Char(','))));
            for (const QString &x : std::as_const(cols)) q.addBindValue(fromJson(set.value(x)));
            return q.exec();
        };
        bool made = insert();
        // Ugyanazt a nevet közben a stúdióban is felvették: az új sor sorszámot kap, a tartalma nem vész el.
        if (!made && (tbl == QLatin1String("clocks") || tbl == QLatin1String("saved_playlists"))) {
            const QString name = set.value("name").toString();
            for (int n = 2; n <= 30 && !made; ++n) {
                set.insert(QStringLiteral("name"), QStringLiteral("%1 (%2)").arg(name).arg(n));
                made = insert();
            }
        }
        if (!made) {
            const QString why = failure(q);
            key = askedKey;
            return answer("error", why);
        }
        if (!cols.contains(QStringLiteral("id"))) key = q.lastInsertId().toLongLong();
        map[tbl].insert(askedKey, key);
    } else {
        if (nowRows.isEmpty()) return answer("error", isItem ? TR("Az elem már nincs a hangtárban.") : TR("A playouton közben törölték."));
        const QJsonObject base = c.value("base").toObject();
        if (!c.value("force").toBool())
            for (const QString &x : std::as_const(cols))
                if (!harmless(x) && base.contains(x) && !same(now.value(x), base.value(x)) && !same(now.value(x), set.value(x))) return answer("conflict");
        QStringList parts;
        for (const QString &x : std::as_const(cols)) parts << quoted(x) + QStringLiteral(" = ?");
        if (parts.isEmpty()) return answer("ok");
        q.prepare(QStringLiteral("UPDATE %1 SET %2 WHERE %3 = ?").arg(quoted(tbl), parts.join(QStringLiteral(", ")), quoted(t->key)));
        for (const QString &x : std::as_const(cols)) q.addBindValue(fromJson(set.value(x)));
        q.addBindValue(key);
        if (!q.exec()) return answer("error", failure(q));
    }
    touched->insert(tbl);
    if (isItem) {
        items->push_back(int(key));
        if (audio) newAudio->push_back(int(key));
    }
    return answer("ok");
}

// ================================================================= a szerkesztő oldala

Mirror::Mirror(Database *db, remote::Client *client, QObject *parent) : QObject(parent), db_(db), client_(client), timer_(new QTimer(this))
{
    timer_->setSingleShot(true);
    timer_->setInterval(150);
    connect(timer_, &QTimer::timeout, this, &Mirror::flush);
    auto later = [this] { flushSoon(); };
    connect(db_, &Database::itemsChanged, this, later);
    connect(db_, &Database::itemsUpdated, this, later);
    connect(db_, &Database::itemAnalyzed, this, later);
    connect(db_, &Database::categoriesChanged, this, later);
    connect(db_, &Database::clocksChanged, this, later);
    connect(db_, &Database::weekGridsChanged, this, later);
    connect(db_, &Database::savedPlaylistsChanged, this, later);
    connect(db_, &Database::timedEventsChanged, this, later);
    connect(db_, &Database::adsChanged, this, later);
    // Van írás, amelyik nem jelez: a rendszeres nézés azt is elküldi.
    auto *tick = new QTimer(this);
    connect(tick, &QTimer::timeout, this, [this] { if (!timer_->isActive()) flush(); });
    tick->start(500);
    db_->settingHook = [this](const QString &key, const QString &value) {
        if (takingSettings_ || !copied_ || settingRight(key).isEmpty()) return;
        settings_.insert(key, value);
        countPending();
        flushSoon();
    };
}

bool Mirror::prepare(QString *err)
{
    QSqlQuery q;
    // A hivatkozásokat a playout ellenőrzi; itt a sorok tetszőleges sorrendben érkezhetnek.
    bool ok = q.exec(QStringLiteral("PRAGMA foreign_keys = OFF"));
    ok = ok && q.exec(QStringLiteral("CREATE TEMP TABLE _rmt_dirty (tbl TEXT NOT NULL, k INTEGER NOT NULL, old TEXT NOT NULL, PRIMARY KEY (tbl, k))"));
    ok = ok && q.exec(QStringLiteral("CREATE TEMP TABLE _rmt_guard (v INTEGER NOT NULL)")) && q.exec(QStringLiteral("INSERT INTO _rmt_guard VALUES (1)"));
    // A figyelés az első másolat után indul (addig a lapok alapértékei nem számítanak módosításnak). Az ütemezés tábláiban az
    // itt felvett sorok magas, ideiglenes azonosítót kapnak: így nem eshetnek egybe a stúdióban közben felvettekkel.
    for (const QString &t : localIdTables()) {
        QStringList make;
        ok = ok && q.exec(QStringLiteral("SELECT sql FROM sqlite_master WHERE tbl_name = '%1' AND sql IS NOT NULL ORDER BY type = 'table' DESC").arg(t));
        while (ok && q.next()) make << q.value(0).toString();
        if (!ok || make.isEmpty()) return false;
        make[0].replace(QRegularExpression(QStringLiteral("INTEGER\\s+PRIMARY\\s+KEY(?!\\s+AUTOINCREMENT)"), QRegularExpression::CaseInsensitiveOption),
                        QStringLiteral("INTEGER PRIMARY KEY AUTOINCREMENT"));
        ok = q.exec(QStringLiteral("DROP TABLE main.\"%1\"").arg(t));
        for (const QString &m : std::as_const(make)) ok = ok && q.exec(m);
        ok = ok && q.exec(QStringLiteral("INSERT INTO sqlite_sequence (name, seq) VALUES ('%1', %2)").arg(t).arg(kLocalIds));
    }
    for (const Table &t : tables()) {
        const QStringList cols = readColumns(t.name);
        cols_.insert(t.name, cols);
        const QString off = QStringLiteral("(SELECT v FROM _rmt_guard) = 0");
        const QString rows = QStringLiteral("(SELECT json_group_array(json_array(%1)) FROM \"%2\" WHERE \"%3\" = %4.\"%3\")");
        const QString note = QStringLiteral("INSERT INTO _rmt_dirty (tbl, k, old) SELECT '%1', %2.\"%3\", %4 WHERE NOT EXISTS (SELECT 1 FROM _rmt_dirty WHERE tbl = '%1' AND k = %2.\"%3\");");
        const QString all = quotedList(cols);
        const QString oldRows = rows.arg(all, t.name, t.key, QStringLiteral("OLD")), newRows = rows.arg(all, t.name, t.key, QStringLiteral("NEW"));
        // Az első módosítás előtti tartalom marad meg: ebből látszik, mi változott, és hogy a playouton is változott-e közben.
        const QString n = QStringLiteral("NEW"), o = QStringLiteral("OLD");
        ok = ok && q.exec(QStringLiteral("CREATE TEMP TRIGGER _rmtm_%1_i %2 INSERT ON main.\"%1\" WHEN %3 BEGIN %4 END")
                              .arg(t.name, t.single ? QStringLiteral("AFTER") : QStringLiteral("BEFORE"), off, note.arg(t.name, n, t.key, t.single ? QStringLiteral("'[]'") : newRows)));
        ok = ok && q.exec(QStringLiteral("CREATE TEMP TRIGGER _rmtm_%1_u BEFORE UPDATE ON main.\"%1\" WHEN %2 BEGIN %3 %4 END")
                              .arg(t.name, off, note.arg(t.name, o, t.key, oldRows), t.single ? QString() : note.arg(t.name, n, t.key, newRows)));
        ok = ok && q.exec(QStringLiteral("CREATE TEMP TRIGGER _rmtm_%1_d BEFORE DELETE ON main.\"%1\" WHEN %2 BEGIN %3 END").arg(t.name, off, note.arg(t.name, o, t.key, oldRows)));
    }
    // A saját írások elemei a hangtár gyorsítótárához (-1: kategória is változott, ott a teljes újraolvasás kell).
    ok = ok && q.exec(QStringLiteral("CREATE TEMP TABLE _rmt_touch (k INTEGER NOT NULL)"));
    const char *watch[][2] = {{"items", "id"}, {"item_categories", "item_id"}, {"categories", nullptr}};
    for (const auto &w : watch)
        for (const char *ev : {"INSERT", "UPDATE", "DELETE"}) {
            const QString k = w[1] ? QStringLiteral("%1.%2").arg(QLatin1String(qstrcmp(ev, "DELETE") ? "NEW" : "OLD"), QLatin1String(w[1])) : QStringLiteral("-1");
            ok = ok && q.exec(QStringLiteral("CREATE TEMP TRIGGER _rmtt_%1_%2 AFTER %2 ON main.%1 WHEN (SELECT v FROM _rmt_guard) = 0 BEGIN INSERT INTO _rmt_touch (k) VALUES (%3); END")
                                  .arg(QLatin1String(w[0]), QLatin1String(ev), k));
        }
    if (ok)
        db_->ownItemWrites = [](QSet<int> *ids) {
            QSqlQuery t(QStringLiteral("SELECT DISTINCT k FROM temp._rmt_touch"));
            bool known = true;
            while (t.next()) {
                if (t.value(0).toInt() < 0) known = false;
                else ids->insert(t.value(0).toInt());
            }
            t.finish();
            t.exec(QStringLiteral("DELETE FROM temp._rmt_touch"));
            return known;
        };
    if (!ok && err) *err = q.lastError().text();
    return ok;
}

void Mirror::guard(bool on)
{
    QSqlQuery q;
    q.exec(QStringLiteral("UPDATE temp._rmt_guard SET v = %1").arg(on ? 1 : 0));
}

QJsonArray Mirror::localRows(const Table &t, qint64 key) const
{
    QSqlQuery q;
    q.prepare(QStringLiteral("SELECT json_group_array(json_array(%1)) FROM %2 WHERE %3 = ?").arg(quotedList(cols(t.name)), quoted(t.name), quoted(t.key)));
    q.addBindValue(key);
    if (!q.exec() || !q.next()) return {};
    return QJsonDocument::fromJson(q.value(0).toString().toUtf8()).array();
}

QVector<Mirror::Pending> Mirror::dirtyRows() const
{
    QVector<Pending> out;
    QSqlQuery q(QStringLiteral("SELECT tbl, k, old FROM temp._rmt_dirty"));
    while (q.next()) out.push_back({q.value(0).toString(), q.value(1).toLongLong(), QJsonDocument::fromJson(q.value(2).toString().toUtf8()).array(), {}});
    for (Pending &p : out)
        if (const Table *t = table(p.tbl)) p.rows = localRows(*t, p.k);
    return out;
}

void Mirror::setDirty(const Table &t, qint64 key, const QJsonArray &base)
{
    QSqlQuery q;
    q.prepare(QStringLiteral("INSERT OR REPLACE INTO temp._rmt_dirty (tbl, k, old) VALUES (?, ?, ?)"));
    q.addBindValue(t.name);
    q.addBindValue(key);
    q.addBindValue(QString::fromUtf8(QJsonDocument(base).toJson(QJsonDocument::Compact)));
    q.exec();
}
void Mirror::clearDirty(const QString &tbl, qint64 key)
{
    QSqlQuery q;
    q.prepare(QStringLiteral("DELETE FROM temp._rmt_dirty WHERE tbl = ? AND k = ?"));
    q.addBindValue(tbl);
    q.addBindValue(key);
    q.exec();
}
bool Mirror::isDirty(const QString &tbl, qint64 key) const
{
    QSqlQuery q;
    q.prepare(QStringLiteral("SELECT 1 FROM temp._rmt_dirty WHERE tbl = ? AND k = ?"));
    q.addBindValue(tbl);
    q.addBindValue(key);
    return q.exec() && q.next();
}

int Mirror::pending()
{
    QSqlQuery q(QStringLiteral("SELECT COUNT(*) FROM temp._rmt_dirty"));
    return (q.next() ? q.value(0).toInt() : 0) + int(batch_.changes.size()) + int(conflicts_.size()) + int(settings_.size()) + int(settingsSent_.size());
}
bool Mirror::idle() { return pending() == 0; }
void Mirror::countPending()
{
    const int n = pending();
    if (n != lastPending_) emit pendingChanged(lastPending_ = n);
}

// Ugyanazt a nevet itt és a playouton is felvették: a táblában a név egyedi, ezért az itteni, még át nem ment sor kap sorszámot.
void Mirror::clearName(const Table &t, qint64 key, const QStringList &from, QJsonArray *rows)
{
    const bool lists = t.name == QLatin1String("saved_playlists");
    const int nc = int(from.indexOf(QStringLiteral("name"))), cc = lists ? int(from.indexOf(QStringLiteral("category_id"))) : -1;
    if ((!lists && t.name != QLatin1String("clocks")) || nc < 0 || (lists && cc < 0) || rows->isEmpty()) return;
    QJsonArray row = (*rows)[0].toArray();
    auto holder = [&](const QString &name) -> qint64 {
        QSqlQuery q;
        q.prepare(QStringLiteral("SELECT id FROM %1 WHERE name = ? AND id <> ?").arg(quoted(t.name)) + (lists ? QStringLiteral(" AND category_id = ?") : QString()));
        q.addBindValue(name);
        q.addBindValue(key);
        if (lists) q.addBindValue(row[cc].toInteger());
        return q.exec() && q.next() ? q.value(0).toLongLong() : 0;
    };
    const QString name = row[nc].toString();
    const qint64 other = holder(name);
    if (!other || (key < kLocalIds && other < kLocalIds)) return;
    QString spare;
    for (int n = 2; spare.isEmpty() || holder(spare); ++n) spare = QStringLiteral("%1 (%2)").arg(name).arg(n);
    if (key >= kLocalIds) {
        row[nc] = spare;
        (*rows)[0] = row;
        return;
    }
    QSqlQuery q;
    q.prepare(QStringLiteral("UPDATE %1 SET name = ? WHERE id = ?").arg(quoted(t.name)));
    q.addBindValue(spare);
    q.addBindValue(other);
    q.exec();
}

// Egy kulcs sorainak cseréje (a figyelő triggerek nélkül).
bool Mirror::putRows(const Table &t, qint64 key, const QStringList &from, const QJsonArray &given, bool map)
{
    QJsonArray rows = given;
    clearName(t, key, from, &rows);
    const QStringList &own = cols(t.name);
    QStringList use;
    QVector<int> at;
    for (int i = 0; i < from.size(); ++i)
        if (own.contains(from[i])) {
            use << from[i];
            at << i;
        }
    QSqlQuery q;
    q.prepare(QStringLiteral("DELETE FROM %1 WHERE %2 = ?").arg(quoted(t.name), quoted(t.key)));
    q.addBindValue(key);
    bool ok = q.exec();
    if (rows.isEmpty()) return ok;
    QStringList ph;
    for (int i = 0; i < use.size(); ++i) ph << QStringLiteral("?");
    q.prepare(QStringLiteral("INSERT OR REPLACE INTO %1 (%2) VALUES (%3)").arg(quoted(t.name), quotedList(use), ph.join(QLatin1Char(','))));
    const int pc = t.name == QLatin1String("items") ? int(use.indexOf(QStringLiteral("file_path"))) : -1;
    for (const QJsonValue &r : rows) {
        const QJsonArray ra = r.toArray();
        for (int i = 0; i < use.size(); ++i) {
            QVariant v = fromJson(ra[at[i]]);
            if (i == pc && map) {
                remotePath_.insert(int(key), v.toString());
                v = mapPath_ ? mapPath_(int(key), v.toString()) : v.toString();
            }
            q.addBindValue(v);
        }
        ok = q.exec() && ok;
        if (!ok) elog::warning(QStringLiteral("Távoli kapcsolat"), QStringLiteral("A másolat sora nem írható (%1/%2): %3").arg(t.name).arg(key).arg(q.lastError().text()));
    }
    return ok;
}

void Mirror::afterWrite(const QSet<QString> &tbls, const QSet<int> &itemIds, bool structural)
{
    refreshAfter(db_, tbls, itemIds, structural);
    countPending();
    emit applied();
}

void Mirror::takeSettings(const QJsonObject &m)
{
    if (m.contains(QStringLiteral("missing"))) {
        missing_.clear();
        for (const QJsonValue &v : m.value("missing").toArray()) missing_.insert(v.toInt());
    }
    const QJsonObject s = m.value("settings").toObject();
    if (s.isEmpty()) return;
    takingSettings_ = true;
    bool any = false, program = false;
    QSqlQuery q;
    for (auto it = s.begin(); it != s.end(); ++it) {
        if (settings_.contains(it.key()) || settingsSent_.contains(it.key())) continue;      // itt is átállították: az megy át
        static const QString none = QStringLiteral("\x01");
        const QString was = db_->setting(it.key(), none);
        if (it->isNull()) {
            if (was == none) continue;
            q.prepare(QStringLiteral("DELETE FROM settings WHERE key = ?"));
            q.addBindValue(it.key());
            q.exec();
        } else if (was != it->toString()) {
            db_->setSetting(it.key(), it->toString());
        } else {
            continue;
        }
        any = true;
        program = program || settingRight(it.key()) == QLatin1String("settings");
    }
    takingSettings_ = false;
    if (!any) return;
    db_->clearSettingsCache();
    cartno::applyFormat(cartno::config(db_));
    if (program) emit programSettingsChanged();
    emit settingsChanged();
}

// ---- kapcsolat

void Mirror::online()
{
    online_ = true;
    synced_ = false;
    buffered_.clear();
    // A válasz nélkül maradt köteg előbb: a playout tudja, átvette-e már.
    if (!batch_.changes.isEmpty()) {
        batch_.op = client_->sendOp(QStringLiteral("db"), QJsonObject{{"uid", batch_.uid}, {"changes", batch_.changes}});
        return;
    }
    sendCopyRequest();
}

void Mirror::offline()
{
    online_ = synced_ = copying_ = false;
    buffered_.clear();
    uploading_.clear();
    for (auto it = settingsSent_.constBegin(); it != settingsSent_.constEnd(); ++it)        // a válasz nélkül maradtak újra mennek
        if (!settings_.contains(it.key())) settings_.insert(it.key(), it->toString());
    settingsSent_ = {};
    settingsOp_ = 0;
    lateAck_ = {};
    parked_.clear();
}

void Mirror::sendCopyRequest()
{
    copying_ = true;
    copyRows_ = 0;
    buffered_.clear();
    QSqlQuery q;
    for (const Table &t : tables()) {
        q.exec(QStringLiteral("DROP TABLE IF EXISTS temp._in_%1").arg(t.name));
        q.exec(QStringLiteral("CREATE TEMP TABLE _in_%1 AS SELECT * FROM main.\"%1\" WHERE 0").arg(t.name));
    }
    client_->sendOp(QStringLiteral("copy"), {});
}

void Mirror::onMessage(const QJsonObject &m)
{
    const QString t = m.value("t").toString();
    if (t == QLatin1String("ack")) {
        if (batch_.op && m.value("id").toInt() == batch_.op) onAck(m);
        else if (settingsOp_ && m.value("id").toInt() == settingsOp_) {
            settingsOp_ = 0;
            settingsSent_ = {};
            if (!m.value("ok").toBool()) emit refused(m.value("error").toString());
            countPending();
            flushSoon();
        }
        return;
    }
    if (t == QLatin1String("table")) return stage(m);
    if (t == QLatin1String("copied")) return finishCopy(m);
    if (t == QLatin1String("recopy")) {
        if (!online_) return;
        if (batch_.changes.isEmpty()) sendCopyRequest();
        else QTimer::singleShot(1000, this, [this, m] { onMessage(m); });
        return;
    }
    if (t != QLatin1String("db")) return;
    if (copying_ || !copied_) {
        buffered_ << m;
        return;
    }
    if (m.contains(QStringLiteral("full"))) {
        // Egy kis tábla egészében: a kulcsai szerint, a nálunk még meglévő, ott már törölt kulcsokkal együtt.
        const QJsonObject f = m.value("full").toObject();
        const Table *tb = table(f.value("tbl").toString());
        if (!tb) return;
        const QStringList c = stringList(f.value("cols"));
        const int kc = int(c.indexOf(tb->key));
        if (kc < 0) return;
        QHash<qint64, QJsonArray> groups;
        QSqlQuery q(QStringLiteral("SELECT DISTINCT %1 FROM %2").arg(quoted(tb->key), quoted(tb->name)));
        while (q.next()) groups.insert(q.value(0).toLongLong(), {});
        for (const QJsonValue &r : f.value("rows").toArray()) groups[r.toArray()[kc].toInteger()].push_back(r);
        QJsonArray changes;
        for (auto it = groups.constBegin(); it != groups.constEnd(); ++it)
            changes.push_back(QJsonObject{{"tbl", tb->name}, {"k", it.key()}, {"cols", f.value("cols")}, {"rows", *it}});
        applyRows(changes);
    }
    if (m.contains(QStringLiteral("changes"))) {
        const QJsonObject c = m.value("cols").toObject();
        QJsonArray changes;
        for (const QJsonValue &v : m.value("changes").toArray()) {
            QJsonObject o = v.toObject();
            if (!o.contains(QStringLiteral("cols"))) o.insert(QStringLiteral("cols"), c.value(o.value("tbl").toString()));
            changes.push_back(o);
        }
        applyRows(changes, true);
    }
    if (m.contains(QStringLiteral("settings")) || m.contains(QStringLiteral("missing"))) {
        takeSettings(m);
        emit applied();
    }
}

void Mirror::applyRows(const QJsonArray &changes, bool elsewhere)
{
    QSet<int> others;
    QSet<QString> tbls;
    QSet<int> ids;
    bool structural = false;
    QSqlDatabase db = QSqlDatabase::database();
    db.transaction();
    guard(true);
    for (const QJsonValue &v : changes) {
        const QJsonObject o = v.toObject();
        const Table *t = table(o.value("tbl").toString());
        if (!t) continue;
        const qint64 k = o.value("k").toInteger();
        const QString kt = keyText(t->name, k);
        bool busy = conflicts_.contains(kt) || isDirty(t->name, k);
        for (const QJsonValue &c : std::as_const(batch_.changes))
            busy = busy || (c["k"].toInteger() == k && c["tbl"].toString() == t->name);
        if (busy) {                                    // itt is módosult: a válasz hozza a végleges sort
            deferred_.insert(kt, o);
            continue;
        }
        const QStringList c = stringList(o.value("cols"));
        const QJsonArray rows = o.value("rows").toArray();
        if (t->name == QLatin1String("items")) {
            const QJsonArray was = localRows(*t, k);
            structural = structural || was.isEmpty() != rows.isEmpty();
            if (elsewhere && !was.isEmpty() && !rows.isEmpty()) {
                const QJsonObject a = rowObject(cols(t->name), was[0].toArray()), b = rowObject(c, rows[0].toArray());
                for (const QString &x : c)
                    if (!ownedColumns().contains(x) && !analysed(x) && !harmless(x) && x != QLatin1String("file_path") && x != QLatin1String("lufs")
                        && x != QLatin1String("peak_db") && x != QLatin1String("gain_db") && !same(a.value(x), b.value(x))) {
                        others.insert(int(k));
                        break;
                    }
            }
        }
        // Az ütemezés sorainál a változatlan tartalom (a saját mentésünk visszaigazolása) nem frissít semmit.
        if (barConflict(t->name) && c == cols(t->name) && sameRows(localRows(*t, k), rows)) continue;
        putRows(*t, k, c, rows, true);
        tbls.insert(t->name);
        if (t->name == QLatin1String("items") || t->name == QLatin1String("item_categories")) ids.insert(int(k));
    }
    guard(false);
    db.commit();
    if (!tbls.isEmpty()) afterWrite(tbls, ids, structural);
    if (!others.isEmpty()) emit changedElsewhere(others);
}

// ---- teljes másolat

void Mirror::stage(const QJsonObject &m)
{
    if (!copying_) return;
    const Table *t = table(m.value("name").toString());
    if (!t) return;
    const QStringList from = stringList(m.value("cols"));
    const QStringList &own = cols(t->name);
    QStringList use, ph;
    QVector<int> at;
    for (int i = 0; i < from.size(); ++i)
        if (own.contains(from[i])) {
            use << from[i];
            ph << QStringLiteral("?");
            at << i;
        }
    const bool items = t->name == QLatin1String("items");
    const int pc = items ? int(use.indexOf(QStringLiteral("file_path"))) : -1, idc = items ? int(from.indexOf(QStringLiteral("id"))) : -1;
    QSqlDatabase db = QSqlDatabase::database();
    db.transaction();
    QSqlQuery q;
    q.prepare(QStringLiteral("INSERT INTO temp._in_%1 (%2) VALUES (%3)").arg(t->name, quotedList(use), ph.join(QLatin1Char(','))));
    for (const QJsonValue &r : m.value("rows").toArray()) {
        const QJsonArray ra = r.toArray();
        for (int i = 0; i < use.size(); ++i) q.addBindValue(fromJson(ra[at[i]]));
        if (pc >= 0) remotePath_.insert(ra[idc].toInt(), ra[at[pc]].toString());
        q.exec();
        ++copyRows_;
    }
    db.commit();
    emit copyProgress(copyRows_);
}

void Mirror::finishCopy(const QJsonObject &m)
{
    if (!copying_) return;
    // Ami itt módosult, és még nem ment át: a friss másolatra kerül vissza.
    for (auto it = conflicts_.constBegin(); it != conflicts_.constEnd(); ++it)      // az eldöntetlen ütközés is újra megy
        if (const Table *t = table(it.key().section(QLatin1Char('/'), 0, 0))) setDirty(*t, it.key().section(QLatin1Char('/'), 1).toLongLong(), it->base);
    const QVector<Pending> mine = dirtyRows();
    QSqlDatabase db = QSqlDatabase::database();
    db.transaction();
    guard(true);
    QSqlQuery q;
    bool ok = true;
    for (const Table &t : tables()) {
        const QString c = quotedList(cols(t.name));
        ok = ok && q.exec(QStringLiteral("DELETE FROM main.\"%1\"").arg(t.name));
        if (t.name == QLatin1String("items") && mapPath_) {
            // A hangfájlok helye ezen a gépen.
            q.exec(QStringLiteral("CREATE INDEX temp._in_items_id ON _in_items (id)"));
            QSqlQuery u;
            u.prepare(QStringLiteral("UPDATE temp._in_items SET file_path = ? WHERE id = ?"));
            QVector<QPair<int, QString>> paths;
            q.exec(QStringLiteral("SELECT id, file_path FROM temp._in_items"));
            while (q.next()) paths.push_back({q.value(0).toInt(), q.value(1).toString()});
            for (const auto &p : std::as_const(paths)) {
                u.addBindValue(mapPath_(p.first, p.second));
                u.addBindValue(p.first);
                u.exec();
            }
        }
        ok = ok && q.exec(QStringLiteral("INSERT OR IGNORE INTO main.\"%1\" (%2) SELECT %2 FROM temp._in_%1").arg(t.name, c));
        q.exec(QStringLiteral("DROP TABLE temp._in_%1").arg(t.name));
    }
    if (!ok) elog::error(QStringLiteral("Távoli kapcsolat"), QStringLiteral("A másolat nem tölthető be: %1").arg(q.lastError().text()));
    q.exec(QStringLiteral("DELETE FROM temp._rmt_dirty"));
    QHash<qint64, qint64> itemMoved;                       // az itt felvett elemek új azonosítója, ha a régi közben foglalt lett
    for (const Table &t : tables())
        for (Pending p : mine) {
            if (p.tbl != t.name) continue;
            const QStringList &c = cols(t.name);
            const QJsonArray fresh = localRows(t, p.k);
            if (!t.single) {
                // A csoport kulcsa és hivatkozásai az új azonosítókkal.
                const qint64 k = t.key == QLatin1String("item_id") ? itemMoved.value(p.k, p.k) : p.k;
                const int ic = int(c.indexOf(QStringLiteral("item_id")));
                QJsonArray rows;
                for (const QJsonValue &v : std::as_const(p.rows)) {
                    QJsonArray r = v.toArray();
                    if (ic >= 0 && r[ic].isDouble()) r[ic] = itemMoved.value(r[ic].toInteger(), r[ic].toInteger());
                    rows.push_back(r);
                }
                putRows(t, k, c, rows, false);
                setDirty(t, k, p.base);
                continue;
            }
            if (p.rows.isEmpty()) {
                if (t.deletable && !p.base.isEmpty() && !fresh.isEmpty()) {       // itt törölték
                    putRows(t, p.k, c, {}, false);
                    setDirty(t, p.k, p.base);
                }
                continue;
            }
            if (p.base.isEmpty()) {
                // Itt felvett sor: ha a playouton közben másé lett az azonosító, másikat kap.
                if (!fresh.isEmpty()) {
                    q.exec(QStringLiteral("SELECT COALESCE(MAX(id), 0) + 1 FROM %1").arg(quoted(t.name)));
                    qint64 id = q.next() ? q.value(0).toLongLong() : 0;
                    for (const Pending &o : mine)
                        if (o.tbl == t.name) id = std::max(id, o.k + 1);
                    for (qint64 x : std::as_const(itemMoved)) id = std::max(id, x + 1);
                    QJsonArray row = p.rows[0].toArray();
                    row[c.indexOf(QStringLiteral("id"))] = id;
                    putRows(t, id, c, QJsonArray{row}, false);
                    setDirty(t, id, {});
                    if (t.name == QLatin1String("items")) itemMoved.insert(p.k, id);
                    continue;
                }
                putRows(t, p.k, c, p.rows, false);
                setDirty(t, p.k, {});
                continue;
            }
            if (fresh.isEmpty()) {
                emit refused(TR("Egy itt módosított elemet közben a stúdióban töröltek: %1").arg(barConflict(t.name) ? titleFor(db_, t.name, p.k, p.rows, c)
                                                                                                    : p.rows[0].toArray()[std::max<qsizetype>(0, c.indexOf(QStringLiteral("title")))].toString()));
                continue;
            }
            // Csak a módosított oszlopok kerülnek vissza; az összevetés alapja a módosítás előtti érték.
            QJsonArray row = fresh[0].toArray(), base = row;
            const QJsonArray was = p.base[0].toArray(), now = p.rows[0].toArray();
            for (int i = 0; i < c.size(); ++i)
                if (!same(was[i], now[i])) {
                    row[i] = now[i];
                    base[i] = was[i];
                }
            putRows(t, p.k, c, QJsonArray{row}, false);
            setDirty(t, p.k, QJsonArray{base});
        }
    for (auto mv = itemMoved.constBegin(); mv != itemMoved.constEnd(); ++mv)
        if (const QString was = keyText(QStringLiteral("items"), mv.key()); waiting_.contains(was)) waiting_.insert(keyText(QStringLiteral("items"), *mv), waiting_.take(was));
    guard(false);
    db.commit();
    copying_ = false;
    copied_ = synced_ = true;
    deferred_.clear();
    conflicts_.clear();
    takeSettings(m);
    db_->refreshCachedCategoryNames();
    db_->dropItemsCache();
    for (auto mv = itemMoved.constBegin(); mv != itemMoved.constEnd(); ++mv) emit itemRenumbered(int(mv.key()), int(*mv));
    emit db_->categoriesChanged();
    db_->notifyItemsChanged();
    refreshAfter(db_, {QStringLiteral("week_grids"), QStringLiteral("saved_playlists"), QStringLiteral("timed_events"), QStringLiteral("ad_campaigns")}, {}, false);
    const QVector<QJsonObject> late = std::exchange(buffered_, {});
    for (const QJsonObject &b : late) onMessage(b);
    emit copied();
    countPending();
    flushSoon();
}

// ---- a módosítások elküldése

void Mirror::flushSoon()
{
    if (!timer_->isActive()) timer_->start();
}

void Mirror::flush()
{
    if (!copied_) return;
    countPending();
    if (!online_ || !synced_ || copying_ || !batch_.changes.isEmpty()) return;
    const QVector<Pending> mine = dirtyRows();
    if (mine.isEmpty()) {
        sendSettings();
        return;
    }
    QSet<qint64> held;                                 // új elemek, amelyek a hangjuk feltöltésére várnak
    QJsonArray changes, unblocked;
    QHash<QString, QJsonArray> bases;
    for (const Table &t : tables())
        for (const Pending &p : mine) {
            if (p.tbl != t.name) continue;
            const QString kt = keyText(p.tbl, p.k);
            if (conflicts_.contains(kt) || parked_.contains(kt)) continue;
            const QStringList &c = cols(t.name);
            if (sameRows(p.base, p.rows)) {            // visszaállt az eredeti
                clearDirty(p.tbl, p.k);
                if (deferred_.contains(kt)) unblocked.push_back(deferred_.take(kt));
                continue;
            }
            QJsonObject o{{"tbl", p.tbl}, {"k", p.k}};
            if (force_.contains(kt)) o.insert("force", true);
            if (t.name != QLatin1String("items") && !held.isEmpty()) {
                const int ic = int(c.indexOf(QStringLiteral("item_id")));
                bool wait = false;
                for (const QJsonValue &r : p.rows) wait = wait || (ic >= 0 && held.contains(r.toArray()[ic].toInteger()));
                if (wait) continue;
            }
            if (!t.single) {
                // Akié a csoport, azt itt közben törölték: a sorai vele mennek.
                if (const Table *owner = table(reference(t.key)); owner && owner->deletable && localRows(*owner, p.k).isEmpty()) {
                    clearDirty(p.tbl, p.k);
                    continue;
                }
                o.insert("cols", QJsonArray::fromStringList(c));
                o.insert("rows", p.rows);
                o.insert("baseRows", p.base);
            } else if (p.rows.isEmpty()) {
                if (!t.deletable) {
                    clearDirty(p.tbl, p.k);            // itt törölt sor: a törlés külön kérés a playouton
                    continue;
                }
                o.insert("del", true);
                o.insert("base", rowObject(c, p.base[0].toArray()));
            } else {
                const QJsonObject now = rowObject(c, p.rows[0].toArray());
                QJsonObject set, base;
                if (p.base.isEmpty()) {
                    set = now;
                } else {
                    const QJsonObject was = rowObject(c, p.base[0].toArray());
                    for (const QString &x : c)
                        if (!ownedColumns().contains(x) && !same(was.value(x), now.value(x))) {
                            set.insert(x, now.value(x));
                            base.insert(x, was.value(x));
                        }
                    if (!set.contains(QStringLiteral("file_path")))
                        for (const QString &x : c)
                            if (analysed(x)) {
                                set.remove(x);
                                base.remove(x);
                            }
                    if (set.isEmpty() || (set.size() == 1 && set.contains(QStringLiteral("modified_at")))) {
                        clearDirty(p.tbl, p.k);
                        if (deferred_.contains(kt)) unblocked.push_back(deferred_.take(kt));
                        continue;
                    }
                }
                const QString local = set.value("file_path").toString();
                if (!local.isEmpty() && !local.startsWith(QLatin1String(Item::kNoAudio)) && !local.contains(QLatin1String("://"))) {
                    if (!uploaded_.contains(local)) {
                        if (p.base.isEmpty()) held.insert(p.k);
                        if (uploading_.isEmpty() && upload_) {
                            uploading_ = local;
                            upload_(local, now.value("title").toString(), [this, local, k = p.k, isNew = p.base.isEmpty()](const QString &path, const QString &err) {
                                if (uploading_ == local) uploading_.clear();
                                if (!path.isEmpty()) uploaded_.insert(local, path);
                                else if (online_) {
                                    // A playout nem fogadta el: az elem (vagy a hangcsere) nem mehet át.
                                    emit refused(TR("A hangfájl feltöltése nem sikerült (%1): %2").arg(QFileInfo(local).fileName(), err));
                                    guard(true);
                                    QSqlQuery q;
                                    if (isNew) {
                                        q.exec(QStringLiteral("DELETE FROM items WHERE id = %1").arg(k));
                                        clearDirty(QStringLiteral("items"), k);
                                    } else {
                                        q.prepare(QStringLiteral("UPDATE items SET file_path = ? WHERE id = ?"));
                                        q.addBindValue(mapPath_ ? mapPath_(int(k), remotePath_.value(int(k))) : remotePath_.value(int(k)));
                                        q.addBindValue(k);
                                        q.exec();
                                    }
                                    guard(false);
                                    afterWrite({QStringLiteral("items")}, {int(k)}, true);
                                }
                                flushSoon();
                            });
                        }
                        continue;
                    }
                    set.insert(QStringLiteral("file_path"), uploaded_.value(local));
                    if (base.contains(QStringLiteral("file_path"))) base.insert(QStringLiteral("file_path"), remotePath_.value(int(p.k)));
                    sentAudio_.insert(int(p.k), local);
                }
                if (p.base.isEmpty()) {
                    o.insert("new", true);
                    o.insert("row", set);
                } else {
                    o.insert("set", set);
                    o.insert("base", base);
                }
            }
            bases.insert(kt, p.base);
            changes.push_back(o);
            if (changes.size() >= 500) break;
        }
    if (!unblocked.isEmpty()) applyRows(unblocked);
    if (changes.isEmpty()) return;
    batch_ = {};
    batch_.uid = QUuid::createUuid().toString(QUuid::WithoutBraces);
    batch_.changes = changes;
    batch_.base = bases;
    // Innen egy újabb helyi módosítás már az elküldött tartalomhoz képest számít.
    for (const QJsonValue &c : std::as_const(changes)) clearDirty(c["tbl"].toString(), c["k"].toInteger());
    batch_.op = client_->sendOp(QStringLiteral("db"), QJsonObject{{"uid", batch_.uid}, {"changes", batch_.changes}});
    countPending();
}

void Mirror::onAck(const QJsonObject &m)
{
    if (QApplication::activeModalWidget()) {
        // Egy nyitott párbeszéd az átszámozandó sorokkal dolgozhat: a válasz a bezárásáig vár.
        bool moves = false;
        for (const QJsonValue &v : m.value("results").toArray())
            moves = moves || !v["ids"].toObject().isEmpty() || (v["k"].toInteger() >= kLocalIds && v["id"].toInteger() != v["k"].toInteger());
        if (moves) {
            lateAck_ = m;
            QTimer::singleShot(200, this, [this] {
                if (const QJsonObject late = std::exchange(lateAck_, {}); !late.isEmpty()) onAck(late);
            });
            return;
        }
    }
    batch_.op = 0;
    if (!m.value("ok").toBool() && !m.contains(QStringLiteral("results"))) {
        // Most nem írható a playout adatbázisa: ugyanez a köteg később újra.
        emit refused(m.value("error").toString());
        QTimer::singleShot(5000, this, [this] {
            if (online_ && !batch_.changes.isEmpty() && !batch_.op)
                batch_.op = client_->sendOp(QStringLiteral("db"), QJsonObject{{"uid", batch_.uid}, {"changes", batch_.changes}});
        });
        return;
    }
    const Batch b = std::exchange(batch_, {});
    QVector<QPair<int, int>> renamed;
    QVector<Conflict> asks;
    QStringList errors;
    QVector<int> done;
    QStringList synced;
    bool again = false;
    QJsonArray rows;
    struct Audio { int id; QString local; qint64 size, mtime; };
    QVector<Audio> audio;
    for (const QJsonValue &v : m.value("results").toArray()) {
        const QJsonObject r = v.toObject();
        const Table *t = table(r.value("tbl").toString());
        if (!t) continue;
        const qint64 k = r.value("k").toInteger(), id = r.value("id").toInteger(k);
        const QString kt = keyText(t->name, k), st = r.value("st").toString();
        deferred_.remove(kt);
        force_.remove(kt);
        const QStringList c = stringList(r.value("cols"));
        if (st == QLatin1String("conflict")) {
            conflicts_.insert(kt, {b.base.value(kt), c, r.value("rows").toArray()});
            const QJsonArray base = b.base.value(kt), mineRows = localRows(*t, k), theirRows = r.value("rows").toArray();
            Conflict ask{t->name, k, titleFor(db_, t->name, k, base, cols(t->name)), {}, {}};
            if (!t->merge.isEmpty()) {
                // Melyik sorokat írták át mindketten (a heti rács órái).
                const QStringList &own = cols(t->name);
                const int vc = int(own.indexOf(QStringLiteral("clock_id"))), tc = int(c.indexOf(QStringLiteral("clock_id")));
                auto byKey = [&](const QJsonArray &rows, const QStringList &names, int value) {
                    QMap<QString, int> h;
                    for (const QJsonValue &x : rows) {
                        QStringList q;
                        for (const QString &n : t->merge) q << QString::number(x.toArray()[names.indexOf(n)].toInteger());
                        h.insert(q.join(QLatin1Char('/')), x.toArray()[value].toInt());
                    }
                    return h;
                };
                const auto was = byKey(base, own, vc), here = byKey(mineRows, own, vc), there = byKey(theirRows, c, tc);
                QStringList keys = was.keys() + here.keys() + there.keys();
                keys.removeDuplicates();
                for (const QString &x : std::as_const(keys))
                    if (here.value(x) != was.value(x) && there.value(x) != was.value(x) && here.value(x) != there.value(x))
                        ask.fields.push_back({QStringLiteral("grid/") + x, here.value(x), there.value(x)});
            }
            if (t->single && !base.isEmpty() && !mineRows.isEmpty() && !theirRows.isEmpty()) {
                const QStringList &own = cols(t->name);
                const QJsonObject was = rowObject(own, base[0].toArray()), here = rowObject(own, mineRows[0].toArray()), there = rowObject(c, theirRows[0].toArray());
                for (const QString &x : own)
                    if (!harmless(x) && !analysed(x) && !ownedColumns().contains(x) && x != QLatin1String("file_path") && !same(was.value(x), here.value(x))
                        && !same(was.value(x), there.value(x)) && !same(here.value(x), there.value(x)))
                        ask.fields.push_back({x, fromJson(here.value(x)), fromJson(there.value(x))});
            }
            // Az óraséma sorai, arányai és beszórása egy kérdés.
            bool joined = false;
            for (Conflict &x : asks)
                if (!joined && !ask.title.isEmpty() && x.title == ask.title && barConflict(t->name)) {
                    x.also.push_back({t->name, k});
                    joined = true;
                }
            if (!joined) asks.push_back(ask);
            continue;
        }
        if (st == QLatin1String("held") && !(conflicts_.isEmpty())) {
            setDirty(*t, k, b.base.value(kt));
            parked_.insert(kt);
            continue;
        }
        if (st == QLatin1String("held")) {
            clearDirty(t->name, k);
        } else if (st == QLatin1String("error")) {
            if (t->deletable && localRows(*t, k).isEmpty()) again = true;       // a törlést nem fogadta el: a hozzá tartozó sorok is kellenek vissza
            if (!r.value("error").toString().isEmpty()) errors << r.value("error").toString();
            clearDirty(t->name, k);
        } else if (id != k && t->single) {
            renumber(*t, k, id);
            if (t->name == QLatin1String("items")) renamed.push_back({int(k), int(id)});
            else emit rowRenumbered(t->name, int(k), int(id));
        }
        if (const QJsonObject ids = r.value("ids").toObject(); !ids.isEmpty()) {
            // A csoport új sorai végleges azonosítót kaptak.
            guard(true);
            QSqlQuery q;
            for (auto it = ids.begin(); it != ids.end(); ++it) {
                q.exec(QStringLiteral("UPDATE OR REPLACE %1 SET id = %2 WHERE id = %3").arg(quoted(t->name)).arg(it->toInteger()).arg(it.key()));
                rereference(t->name, it.key().toLongLong(), it->toInteger());
            }
            guard(false);
            for (auto it = ids.begin(); it != ids.end(); ++it) emit rowRenumbered(t->name, it.key().toInt(), it->toInt());
        }
        if (st == QLatin1String("ok") && t->single && t->name != QLatin1String("items")) synced << keyText(t->name, id);
        if (t->name == QLatin1String("items")) {
            const QString local = sentAudio_.take(int(k));
            if (st == QLatin1String("ok")) {
                done << int(id);
                if (!local.isEmpty() && !r.value("rows").toArray().isEmpty()) {
                    const QJsonObject o = rowObject(c, r.value("rows").toArray()[0].toArray());
                    remotePath_.insert(int(id), o.value("file_path").toString());
                    audio.push_back({int(id), local, o.value("file_size").toInteger(), o.value("file_mtime").toInteger()});
                }
            }
        }
        if (!isDirty(t->name, id)) rows.push_back(QJsonObject{{"tbl", t->name}, {"k", id}, {"cols", r.value("cols")}, {"rows", r.value("rows")}});
    }
    for (const Audio &a : std::as_const(audio)) emit audioStored(a.id, a.local, a.size, a.mtime);   // előbb a helyi tárba, hogy a sor már oda mutasson
    if (!rows.isEmpty()) applyRows(rows);
    for (const auto &p : std::as_const(renamed)) emit itemRenumbered(p.first, p.second);
    for (int id : std::as_const(done)) synced << keyText(QStringLiteral("items"), id);
    for (const QString &k : std::as_const(synced))
        for (const auto &f : waiting_.take(k)) f(k.section(QLatin1Char('/'), 1).toInt());
    if (!errors.isEmpty()) {
        errors.removeDuplicates();
        emit refused(errors.join(QStringLiteral(" · ")));
    }
    countPending();
    for (const Conflict &c : std::as_const(asks)) emit conflict(c);
    if (online_ && !copying_ && (!synced_ || again)) sendCopyRequest();       // újracsatlakozás után a köteg volt az első
    else flushSoon();
}

// A playout más azonosítót adott az itt felvett sornak: az itteni sor és a rá hivatkozók átírása.
void Mirror::renumber(const Table &t, qint64 before, qint64 now)
{
    guard(true);
    QSqlQuery q;
    if (!localRows(t, now).isEmpty()) {
        // Az új azonosítón itt egy másik, még el nem küldött sor áll: az odébb kerül.
        q.exec(QStringLiteral("SELECT MAX(id) + 1 FROM %1").arg(quoted(t.name)));
        const qint64 spare = q.next() ? std::max(q.value(0).toLongLong(), now + 1) : now + 1;
        if (isDirty(t.name, now)) {
            renumber(t, now, spare);
            guard(true);
            if (t.name == QLatin1String("items")) emit itemRenumbered(int(now), int(spare));
        }
    }
    q.exec(QStringLiteral("DELETE FROM %1 WHERE id = %2").arg(quoted(t.name)).arg(now));
    q.exec(QStringLiteral("UPDATE %1 SET id = %2 WHERE id = %3").arg(quoted(t.name)).arg(now).arg(before));
    rereference(t.name, before, now);
    if (t.name == QLatin1String("items")) remotePath_.remove(int(before));
    if (const QString was = keyText(t.name, before); waiting_.contains(was)) waiting_.insert(keyText(t.name, now), waiting_.take(was));
    guard(false);
    if (t.perm == QLatin1String("library"))
        refreshAfter(db_, {t.name}, t.name == QLatin1String("items") ? QSet<int>{int(before), int(now)} : QSet<int>(), true);
}

void Mirror::rereference(const QString &tbl, qint64 before, qint64 now)
{
    QSqlQuery q;
    for (const Table &t : tables()) {
        const QStringList &c = cols(t.name);
        QVector<int> at;                               // ezekben az oszlopokban állhat a régi azonosító
        for (int i = 0; i < c.size(); ++i) {
            if (reference(c[i]) == tbl) {
                q.exec(QStringLiteral("UPDATE OR REPLACE %1 SET %2 = %3 WHERE %2 = %4").arg(quoted(t.name), quoted(c[i])).arg(now).arg(before));
                at << i;
            } else if (t.name == tbl && c[i] == QLatin1String("id")) {
                at << i;
            }
        }
        if (at.isEmpty()) continue;
        if (reference(t.key) == tbl || (t.name == tbl && t.single))
            q.exec(QStringLiteral("UPDATE OR REPLACE temp._rmt_dirty SET k = %1 WHERE tbl = '%2' AND k = %3").arg(now).arg(t.name).arg(before));
        // A várakozó módosítások alapja is a végleges azonosítóval.
        QVector<QPair<qint64, QString>> fixed;
        q.exec(QStringLiteral("SELECT k, old FROM temp._rmt_dirty WHERE tbl = '%1'").arg(t.name));
        while (q.next()) {
            QJsonArray rows = QJsonDocument::fromJson(q.value(1).toString().toUtf8()).array();
            bool any = false;
            for (int r = 0; r < rows.size(); ++r) {
                QJsonArray row = rows[r].toArray();
                for (int i : std::as_const(at))
                    if (row[i].isDouble() && row[i].toInteger() == before) {
                        row[i] = now;
                        any = true;
                    }
                rows[r] = row;
            }
            if (any) fixed.push_back({q.value(0).toLongLong(), QString::fromUtf8(QJsonDocument(rows).toJson(QJsonDocument::Compact))});
        }
        for (const auto &f : std::as_const(fixed)) {
            q.prepare(QStringLiteral("UPDATE temp._rmt_dirty SET old = ? WHERE tbl = ? AND k = ?"));
            q.addBindValue(f.second);
            q.addBindValue(t.name);
            q.addBindValue(f.first);
            q.exec();
        }
    }
    // A beállítások, amelyek órasémára vagy rácsra mutatnak.
    auto move = [&](const QString &from, const QString &to, const QString &value) {
        takingSettings_ = true;
        db_->setSetting(to, value);
        takingSettings_ = false;
        if (settings_.contains(from)) {
            settings_.remove(from);
            settings_.insert(to, value);
        }
    };
    const QString b = QString::number(before), n = QString::number(now);
    if (tbl == QLatin1String("items"))
        for (const char *k : {"ad_block_intro", "ad_block_outro"})
            if (db_->setting(QLatin1String(k)) == b) move(QLatin1String(k), QLatin1String(k), n);
    if (tbl == QLatin1String("clocks")) {
        const QString p = QStringLiteral("fix_fill_category_clock_");
        if (const QString v = db_->setting(p + b); !v.isEmpty()) move(p + b, p + n, v);
    } else if (tbl == QLatin1String("week_grids") && db_->setting(QStringLiteral("active_week_grid")) == b) {
        move(QStringLiteral("active_week_grid"), QStringLiteral("active_week_grid"), n);
    }
}

// A beállítások a sorok után: addigra az új órasémák és rácsok végleges azonosítója is ismert.
void Mirror::sendSettings()
{
    if (settings_.isEmpty() || settingsOp_) return;
    for (auto it = settings_.constBegin(); it != settings_.constEnd(); ++it) settingsSent_.insert(it.key(), *it);
    settings_.clear();
    settingsOp_ = client_->sendOp(QStringLiteral("settings"), QJsonObject{{"set", settingsSent_}});
    countPending();
}

Mirror::Sides Mirror::sides(const QString &tbl, qint64 key) const
{
    const Table *t = table(tbl);
    if (!t) return {};
    const Held h = conflicts_.value(keyText(tbl, key));
    return {cols(tbl), h.cols, localRows(*t, key), h.theirs};
}

void Mirror::resolve(const Conflict &c, bool mine)
{
    resolveOne(c.table, c.key, mine);
    for (const auto &a : c.also) resolveOne(a.first, a.second, mine);
}

void Mirror::resolveOne(const QString &tbl, qint64 key, bool mine)
{
    const Table *t = table(tbl);
    const QString kt = keyText(tbl, key);
    if (!t || !conflicts_.contains(kt)) return;
    const Held h = conflicts_.take(kt);
    const QJsonObject theirs{{"tbl", tbl}, {"k", key}, {"cols", QJsonArray::fromStringList(h.cols)}, {"rows", h.theirs}};
    const QJsonObject last = deferred_.take(kt);           // közben újabb sor is jöhetett
    parked_.clear();
    const bool gone = !mine && t->single && localRows(*t, key).isEmpty();
    if (mine) {
        // A módosításaink a mostani sorra; a köteg most már összevetés nélkül megy.
        setDirty(*t, key, h.base);
        force_.insert(kt);
    } else {
        clearDirty(tbl, key);
        applyRows(QJsonArray{last.isEmpty() ? theirs : last});
        if (gone && t->deletable && online_ && !copying_ && batch_.changes.isEmpty()) sendCopyRequest();   // az itt törölt sor visszajött: a hozzá tartozók is kellenek
    }
    countPending();
    flushSoon();
}

void Mirror::setLocalPath(int id, const QString &path)
{
    guard(true);
    QSqlQuery q;
    q.prepare(QStringLiteral("UPDATE items SET file_path = ? WHERE id = ?"));
    q.addBindValue(path);
    q.addBindValue(id);
    q.exec();
    guard(false);
    refreshAfter(db_, {QStringLiteral("items")}, {id}, false);
}

void Mirror::whenRowSynced(const QString &tbl, int id, std::function<void(int)> f)
{
    bool waits = isDirty(tbl, id);
    for (const QJsonValue &c : std::as_const(batch_.changes)) waits = waits || (c["tbl"].toString() == tbl && c["k"].toInteger() == id);
    if (waits || !online_) {
        waiting_[keyText(tbl, id)].push_back(std::move(f));
        flushSoon();
        return;
    }
    f(id);
}

} // namespace remsync
