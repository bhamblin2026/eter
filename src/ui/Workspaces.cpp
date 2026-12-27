#include "ui/Workspaces.h"

#include "core/ErrorLog.h"
#include "db/Database.h"
#include "db/ServerSync.h"
#include "i18n.h"
#include "ui/SettingsTransfer.h"

#include <QCryptographicHash>
#include <QDateTime>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QSaveFile>
#include <QSettings>
#include <QUuid>

namespace {

const char *const kPlaylistView = "ui/playlistView";     // gépenként, ha már van; különben az adatbázis playlist_view értéke
const QString kStation = QStringLiteral("station");

struct Group {
    const char *id;
    const char *name;
    QStringList keys;          // „/” vagy „*” végű: minden, ami így kezdődik; különben a pontos kulcs
};
const QVector<Group> &table()
{
    static const QVector<Group> t = {
        {"tabs", QT_TRANSLATE_NOOP("", "Lapok és sorrendjük"), {"ui/tabOrder", "ui/hiddenTabs", "ui/pages/hidePlayers"}},
        {"panels", QT_TRANSLATE_NOOP("", "Panelek elrendezése"),
         {"ui/dock/", "ui/layouts/", "ui/clean", "ui/cleanPrevLocked", "ui/playerStrip", "production/split"}},
        {"profile", QT_TRANSLATE_NOOP("", "Felületprofil"), {"uiCustom/"}},
        {"view", QT_TRANSLATE_NOOP("", "Playlist-nézet és oszlopok"),
         {kPlaylistView, "ui/playlistLength", "ui/columns/", "ui/columnsPinned/", "ui/columnHidden/", "ui/columnOrder/", "ui/columnSort/", "library/treeSplit",
          "library/treeVisible", "library/treeBranch", "library/treeClosed", "library/savedFilters"}},
        {"scheme", QT_TRANSLATE_NOOP("", "Színséma"),
         {"ui/scheme", "ui/schemes", "ui/color/", "ui/accent", "ui/player0", "ui/player1", "ui/player2", "ui/meter*", "ui/autoContrast", "ui/progress/", "ui/endWarn/", "ui/compactControls"}},
        {"states", QT_TRANSLATE_NOOP("", "Üzemi (állapot-) színek"), {"ui/state/", "ui/playedColor", "ui/list/"}},
        {"font", QT_TRANSLATE_NOOP("", "Betűméret"), {"ui/fontPx", "ui/libraryFontPx", "ui/cartFontPx", "playlist/fontFamily", "playlist/fontPx"}},
        {"keys", QT_TRANSLATE_NOOP("", "Gyorsbillentyűk"), {"shortcuts/", "mic/key", "remotectl/killKey"}},
    };
    return t;
}

QString dataKey(const QString &sid) { return QStringLiteral("ws_data_") + sid; }

QByteArray pack(const QJsonObject &o) { return qCompress(QJsonDocument(o).toJson(QJsonDocument::Compact), 9).toBase64(); }
QJsonObject unpack(const QByteArray &b)
{
    if (b.isEmpty()) return {};
    return QJsonDocument::fromJson(qUncompress(QByteArray::fromBase64(b))).object();
}

// Az ini-fájlból visszaolvasott érték típusa eltérhet (szám helyett szöveg): az összehasonlítás a szöveges alakkal.
QString digest(const QJsonValue &v)
{
    QByteArray raw;
    if (v.isObject()) raw = QJsonDocument(v.toObject()).toJson(QJsonDocument::Compact);
    else if (v.isArray()) {
        QStringList l;
        for (const QJsonValue &x : v.toArray()) l << x.toString();
        raw = l.join(QLatin1Char(',')).toUtf8();
    } else raw = v.toVariant().toString().toUtf8();
    return QString::fromLatin1(QCryptographicHash::hash(raw, QCryptographicHash::Sha1).toHex().left(12));
}

// Amit a program magától is ír (egy lap első megnyitása, ablakméret): az új kulcs még nem a felhasználó módosítása.
bool quietKey(const QString &k)
{
    return k.startsWith(QLatin1String("ui/columns")) || k.startsWith(QLatin1String("library/tree")) || k == QLatin1String("production/split");
}
bool dockGeometry(const QString &k) { return k == QLatin1String("ui/dock/state") || k == QLatin1String("ui/dock/size") || k == QLatin1String("library/treeClosed")
           || k == QLatin1String("ui/playerStrip"); }       // a sáv láthatósága a panelek között is benne van

} // namespace

const Workspaces::Space *Workspaces::User::space(const QString &sid) const
{
    for (const Space &s : spaces)
        if (s.id == sid) return &s;
    return nullptr;
}

Workspaces::User *Workspaces::Index::user(const QString &uid)
{
    for (User &u : users)
        if (u.id == uid) return &u;
    return nullptr;
}

Workspaces &Workspaces::instance()
{
    static Workspaces *w = new Workspaces;
    return *w;
}

QStringList Workspaces::groups()
{
    QStringList out;
    for (const Group &g : table()) out << QLatin1String(g.id);
    return out;
}

QString Workspaces::groupName(const QString &group)
{
    for (const Group &g : table())
        if (group == QLatin1String(g.id)) return i18n::text(g.name);
    return group;
}

QString Workspaces::groupOfKey(const QString &key)
{
    for (const Group &g : table())
        for (const QString &k : g.keys)
            if (k.endsWith(QLatin1Char('*')) ? key.startsWith(QStringView(k).chopped(1)) : k.endsWith(QLatin1Char('/')) ? key.startsWith(k) : key == k) return QLatin1String(g.id);
    return {};
}

QString Workspaces::initialsOf(const QString &name)
{
    QString out;
    for (const QString &w : name.split(QLatin1Char(' '), Qt::SkipEmptyParts))
        if (out.size() < 2) out += w.at(0).toUpper();
    if (out.size() == 1 && name.trimmed().size() > 1) out += name.trimmed().at(1).toUpper();
    return out;
}

QStringList Workspaces::palette()
{
    return {"#5cb0ff", "#45d483", "#ffb3ab", "#c9a7ff", "#ffd166", "#5fd6d6", "#ff9e64", "#c3cad4"};
}

QString Workspaces::newId() { return QUuid::createUuid().toString(QUuid::Id128).left(12); }

Workspaces::Index Workspaces::index(bool fresh)
{
    Index ix;
    ix.stationGroups = {QStringLiteral("states"), QStringLiteral("keys")};
    if (!db_) return ix;
    const QString key = QStringLiteral("ws_index");
    const QJsonObject o = QJsonDocument::fromJson((fresh ? db_->sharedSetting(key) : db_->setting(key)).toUtf8()).object();
    ix.enabled = o.value("enabled").toBool();
    if (o.contains("station")) {
        ix.stationGroups.clear();
        for (const QJsonValue &v : o.value("station").toArray()) ix.stationGroups << v.toString();
    }
    for (const QJsonValue &v : o.value("users").toArray()) {
        const QJsonObject u = v.toObject();
        User x{u.value("id").toString(), u.value("name").toString(), u.value("ini").toString(), u.value("color").toString(),
               u.value("pin").toString(), u.value("start").toString(), {}};
        for (const QJsonValue &s : u.value("spaces").toArray()) x.spaces.push_back({s.toObject().value("id").toString(), s.toObject().value("name").toString()});
        if (!x.id.isEmpty()) ix.users.push_back(x);
    }
    return ix;
}

bool Workspaces::change(const std::function<void(Index &)> &fn, QString *err)
{
    if (!db_) return false;
    // Friss olvasás nélkül (például megszakadt kapcsolatnál) nem írunk: az üres index a felhasználókat törölné.
    bool ok = false;
    db_->sharedSetting(QStringLiteral("ws_index"), &ok);
    if (!ok) {
        if (err) *err = TR("Az adatbázis most nem érhető el.");
        return false;
    }
    Index ix = index(true);
    fn(ix);
    QJsonArray users;
    for (const User &u : std::as_const(ix.users)) {
        QJsonArray spaces;
        for (const Space &s : u.spaces) spaces.append(QJsonObject{{"id", s.id}, {"name", s.name}});
        users.append(QJsonObject{{"id", u.id}, {"name", u.name}, {"ini", u.initials}, {"color", u.color}, {"pin", u.pin}, {"start", u.start}, {"spaces", spaces}});
    }
    const QJsonObject o{{"enabled", ix.enabled}, {"station", QJsonArray::fromStringList(ix.stationGroups)}, {"users", users}};
    if (!db_->setSharedSetting(QStringLiteral("ws_index"), QString::fromUtf8(QJsonDocument(o).toJson(QJsonDocument::Compact)), err)) return false;
    emit changed();
    return true;
}

QString Workspaces::userId() const { return QSettings().value(QStringLiteral("workspace/user")).toString(); }
QString Workspaces::spaceId() const { return QSettings().value(QStringLiteral("workspace/space")).toString(); }
bool Workspaces::stationActive() const { return spaceId() == kStation; }
QString Workspaces::startMode() const { return QSettings().value(QStringLiteral("workspace/start"), QStringLiteral("last")).toString(); }
void Workspaces::setStartMode(const QString &m)
{
    QSettings().setValue(QStringLiteral("workspace/start"), m);
    announce();
}

QStringList Workspaces::userGroups()
{
    QStringList out = groups();
    for (const QString &g : index().stationGroups) out.removeAll(g);
    return out;
}

QJsonObject Workspaces::capture(const QStringList &groups) const
{
    QSettings s;
    QJsonObject out;
    for (const QString &k : s.allKeys())
        if (groups.contains(groupOfKey(k))) out.insert(k, settingsx::valueToJson(s.value(k)));
    if (db_ && groups.contains(QStringLiteral("view")) && !out.contains(QLatin1String(kPlaylistView))) out.insert(QLatin1String(kPlaylistView), db_->setting(QStringLiteral("playlist_view"), QStringLiteral("0")));
    return out;
}

void Workspaces::write(const QJsonObject &values, const QStringList &groups)
{
    QSettings s;
    for (const QString &k : s.allKeys())
        if (groups.contains(groupOfKey(k)) && !values.contains(k)) s.remove(k);
    for (auto it = values.begin(); it != values.end(); ++it) {
        if (!groups.contains(groupOfKey(it.key()))) continue;
        s.setValue(it.key(), settingsx::valueFromJson(it.value()));
    }
    s.sync();
}

bool Workspaces::save(const QString &sid, const QJsonObject &values, QString *err)
{
    if (!db_ || sid.isEmpty()) return false;
    const QString rev = newId();
    const QByteArray data = pack(QJsonObject{{"rev", rev}, {"values", values}});
    if (data.size() > 60000) {          // a szerver szövegmezője 64 KB
        if (err) *err = TR("A munkatér túl nagy a mentéshez (sok mentett elrendezés vagy színséma). Törölj közülük.");
        return false;
    }
    if (!db_->setSharedSetting(dataKey(sid), QString::fromLatin1(data), err)) return false;
    if (sid == spaceId()) QSettings().setValue(QStringLiteral("workspace/rev"), rev);
    if (sid == kStation) QSettings().setValue(QStringLiteral("workspace/stationRev"), rev);
    return true;
}

QJsonObject Workspaces::load(const QString &sid, bool *ok, QString *err)
{
    bool read = false;
    const QString raw = db_ ? db_->sharedSetting(dataKey(sid), &read) : QString();
    const QJsonObject o = unpack(raw.toLatin1());
    const bool good = read && !o.isEmpty();
    if (ok) *ok = good;
    if (!good && err) *err = read ? TR("A munkatér nem található az adatbázisban.") : TR("Az adatbázis most nem érhető el.");
    return o;
}

bool Workspaces::mergeStation(const QStringList &groups, QString *err)
{
    bool ok = false;
    QJsonObject values = load(kStation, &ok, err).value("values").toObject();
    if (!ok) return false;
    for (const QString &k : values.keys())
        if (groups.contains(groupOfKey(k))) values.remove(k);
    const QJsonObject now = capture(groups);
    for (auto it = now.begin(); it != now.end(); ++it) values.insert(it.key(), it.value());
    return save(kStation, values, err);
}

void Workspaces::removeSpace(const QString &sid)
{
    if (db_ && !sid.isEmpty() && sid != kStation) db_->removeSharedSetting(dataKey(sid));
}

bool Workspaces::activate(const QString &uid, const QString &sid, QString *err)
{
    const QString id = uid.isEmpty() ? kStation : sid;
    bool ok = false, okSt = false;
    const QJsonObject station = load(kStation, &okSt, err);
    const QJsonObject own = id == kStation ? station : load(id, &ok, err);
    if (!okSt || (id != kStation && !ok)) return false;
    QSettings s;
    if (!hasLocalBackup()) s.setValue(QStringLiteral("workspace/local"), pack(capture(groups())));
    const QStringList st = index().stationGroups;
    write(own.value("values").toObject(), id == kStation ? groups() : userGroups());
    if (id != kStation) write(station.value("values").toObject(), st);
    s.setValue(QStringLiteral("workspace/rev"), own.value("rev").toString());
    s.setValue(QStringLiteral("workspace/stationRev"), station.value("rev").toString());
    setActive(uid, id);
    return true;
}

void Workspaces::setActive(const QString &uid, const QString &sid)
{
    QSettings s;
    s.setValue(QStringLiteral("workspace/user"), uid);
    s.setValue(QStringLiteral("workspace/space"), sid);
    rebase();
    announce();
    emit changed();
}

bool Workspaces::applyGroups(const QString &sid, const QStringList &groups, QString *err)
{
    bool ok = false;
    const QJsonObject o = load(sid, &ok, err);
    if (ok) write(o.value("values").toObject(), groups);
    return ok;
}

bool Workspaces::prepareStartup()
{
    const Index ix = index(true);
    if (!ix.enabled || !adopted()) return false;
    QSettings s;
    const bool station = stationActive() || startMode() == QLatin1String("station");
    const User *u = ix.user(userId());
    QString err;
    bool ok = false;
    if (station || !u || !u->space(spaceId())) {
        // A felhasználót vagy a munkaterét egy másik gépen törölték: a kezdő munkatere, vagy az állomásé.
        if (!station && u && u->space(u->start)) ok = activate(u->id, u->start, &err);
        else {
            const QString rev = load(kStation, &ok).value("rev").toString();
            if (!ok || (stationActive() && rev == s.value(QStringLiteral("workspace/rev")).toString() && !modified(true))) return false;
            ok = activate({}, {}, &err);
        }
    } else {
        const QString rev = load(u->id.isEmpty() ? kStation : spaceId(), &ok).value("rev").toString();
        if (!ok) return false;
        if (rev != s.value(QStringLiteral("workspace/rev")).toString() && !modified()) return activate(u->id, spaceId(), &err);
        const QString stRev = load(kStation, &ok).value("rev").toString();
        if (!ok || stRev == s.value(QStringLiteral("workspace/stationRev")).toString()) return false;
        // Az állomás közös beállításai változtak: a felhasználó többi (akár mentetlen) beállítása marad.
        ok = applyGroups(kStation, ix.stationGroups, &err);
        if (ok) {
            s.setValue(QStringLiteral("workspace/stationRev"), stRev);
            rebaseGroups(ix.stationGroups);
        }
    }
    if (!ok && !err.isEmpty()) elog::warning(QStringLiteral("Munkaterek"), err);
    return ok;
}

void Workspaces::rebaseGroups(const QStringList &groups)
{
    QSettings s;
    QJsonObject base = unpack(s.value(QStringLiteral("workspace/base")).toByteArray());
    const QJsonObject now = capture(groups);
    for (const QString &k : base.keys())
        if (groups.contains(groupOfKey(k))) base.remove(k);
    for (auto it = now.begin(); it != now.end(); ++it) base.insert(it.key(), digest(it.value()));
    s.setValue(QStringLiteral("workspace/base"), pack(base));
}

void Workspaces::rebase()
{
    QJsonObject base;
    const QJsonObject now = capture(groups());
    for (auto it = now.begin(); it != now.end(); ++it) base.insert(it.key(), digest(it.value()));
    QSettings s;
    s.setValue(QStringLiteral("workspace/base"), pack(base));
    s.setValue(QStringLiteral("workspace/dockModified"), false);
}

QStringList Workspaces::modifiedGroups() const
{
    QSettings s;
    const QJsonObject base = unpack(s.value(QStringLiteral("workspace/base")).toByteArray()), now = capture(groups());
    QStringList out;
    auto mark = [&](const QString &k) {
        const QString g = groupOfKey(k);
        if (!g.isEmpty() && !out.contains(g)) out << g;
    };
    if (base.isEmpty()) return out;
    for (auto it = now.begin(); it != now.end(); ++it) {
        if (dockGeometry(it.key())) continue;
        if (!base.contains(it.key())) {
            if (!quietKey(it.key())) mark(it.key());
        } else if (base.value(it.key()).toString() != digest(it.value())) mark(it.key());
    }
    for (const QString &k : base.keys())
        if (!now.contains(k) && !dockGeometry(k) && !quietKey(k)) mark(k);
    if (s.value(QStringLiteral("workspace/dockModified")).toBool()) mark(QStringLiteral("ui/dock/state"));
    return out;
}

bool Workspaces::modified(bool withStation)
{
    if (!adopted()) return false;
    const QStringList st = withStation || stationActive() ? QStringList() : index().stationGroups;
    for (const QString &g : modifiedGroups())
        if (!st.contains(g)) return true;
    return false;
}

void Workspaces::setDockModified(bool on)
{
    QSettings s;
    if (s.value(QStringLiteral("workspace/dockModified")).toBool() != on) s.setValue(QStringLiteral("workspace/dockModified"), on);
}

bool Workspaces::hasLocalBackup() const { return QSettings().contains(QStringLiteral("workspace/local")); }

bool Workspaces::restoreLocal()
{
    QSettings s;
    const QJsonObject o = unpack(s.value(QStringLiteral("workspace/local")).toByteArray());
    if (o.isEmpty()) return false;
    write(o, groups());
    s.remove(QStringLiteral("workspace/local"));
    s.remove(QStringLiteral("workspace/user"));
    s.remove(QStringLiteral("workspace/space"));
    announce();
    emit changed();
    return true;
}

QVector<Workspaces::Machine> Workspaces::machines()
{
    QVector<Machine> out;
    if (!db_) return out;
    const QHash<QString, QString> all = db_->sharedSettings(QStringLiteral("ws_machine_"));
    for (auto it = all.begin(); it != all.end(); ++it) {
        const QJsonObject o = QJsonDocument::fromJson(it.value().toUtf8()).object();
        out.push_back({it.key().mid(11), o.value("name").toString(), o.value("user").toString(), o.value("start").toString(), qint64(o.value("at").toDouble())});
    }
    std::sort(out.begin(), out.end(), [](const Machine &a, const Machine &b) { return a.name.localeAwareCompare(b.name) < 0; });
    return out;
}

void Workspaces::announce(bool leaving)
{
    if (!db_ || !enabled()) return;
    const QJsonObject o{{"name", sqlsrv::clientName()}, {"user", leaving ? QString() : stationActive() ? kStation : userId()},
                        {"start", startMode()}, {"at", double(QDateTime::currentMSecsSinceEpoch())}};
    db_->setSharedSetting(QStringLiteral("ws_machine_") + sqlsrv::clientId(), QString::fromUtf8(QJsonDocument(o).toJson(QJsonDocument::Compact)), nullptr);
}

bool Workspaces::exportSpace(const QString &sid, const QString &name, const QString &path, QString *err)
{
    bool ok = false;
    const QJsonObject o = load(sid, &ok, err);
    if (!ok) return false;
    QSaveFile f(path);
    if (f.open(QIODevice::WriteOnly)) f.write(QJsonDocument(QJsonObject{{"format", "eter-workspace"}, {"name", name}, {"values", o.value("values")}}).toJson());
    if (f.commit()) return true;
    if (err) *err = f.errorString();
    return false;
}

QJsonObject Workspaces::importFile(const QString &path, QString *name, QString *err)
{
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) {
        if (err) *err = f.errorString();
        return {};
    }
    const QJsonObject o = QJsonDocument::fromJson(f.readAll()).object();
    if (o.value("format").toString() != QLatin1String("eter-workspace")) {
        if (err) *err = TR("Ez nem az Éter munkatér-fájlja.");
        return {};
    }
    if (name) *name = o.value("name").toString();
    const QJsonObject in = o.value("values").toObject();
    QJsonObject out;
    for (auto it = in.begin(); it != in.end(); ++it)
        if (!groupOfKey(it.key()).isEmpty()) out.insert(it.key(), it.value());
    return out;
}
