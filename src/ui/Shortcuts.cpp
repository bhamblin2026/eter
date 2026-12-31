#include "Shortcuts.h"
#include "i18n.h"

#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QKeyEvent>
#include <QKeySequence>
#include <QSettings>

Shortcuts &Shortcuts::instance()
{
    static Shortcuts s;
    return s;
}

QVector<Shortcuts::Def> Shortcuts::defs()
{
    const QString play = TR("Lejátszás"), list = TR("Playlist"), cart = TR("Cartwall"), lib = TR("Hangtár és adatbázis"),
                  tools = TR("Eszközök és ablakok"), pres = TR("Műsorvezetői nézet"), remote = TR("Távoli vezérlés");
    QVector<Def> d{
        {QStringLiteral("next"), play, TR("Következő"), QStringLiteral("RightCtrl"), SoloModifier},
        {QStringLiteral("mic"), play, TR("Mikrofon be / ki"), QStringLiteral("F8"), SoloModifier},
        {QStringLiteral("stop_all"), play, TR("Mindent megállít"), QStringLiteral("Ctrl+."), 0},
        {QStringLiteral("fade_go"), play, TR("FADE + GO: kiúsztatás, majd a következő"), QString(), 0},
        {QStringLiteral("end_after"), play, TR("END: megállás a szóló elem után"), QString(), 0},
        {QStringLiteral("mode"), play, TR("Üzemmódváltás: Manuális ↔ Automata (vagy Live Assist)"), QStringLiteral("F9"), 0},
        {QStringLiteral("pfl"), play, TR("Előhallgatás indítása / leállítása"), QStringLiteral("Ctrl+P"), 0},
        {QStringLiteral("fix_auto"), play, TR("Fix pontok automatikus igazítása: be / ki"), QString(), 0},
        {QStringLiteral("emergency_play"), play, TR("Vészhelyzeti műsor: indítás / vissza"), QString(), 0},
        {QStringLiteral("play_a"), play, TR("A lejátszó: indítás / leállítás"), QString(), 0},
        {QStringLiteral("play_b"), play, TR("B lejátszó: indítás / leállítás"), QString(), 0},
        {QStringLiteral("play_c"), play, TR("C lejátszó: indítás / leállítás"), QString(), 0},
        {QStringLiteral("fade_a"), play, TR("A lejátszó: kiúsztatás"), QString(), 0},
        {QStringLiteral("fade_b"), play, TR("B lejátszó: kiúsztatás"), QString(), 0},
        {QStringLiteral("fade_c"), play, TR("C lejátszó: kiúsztatás"), QString(), 0},
        {QStringLiteral("hard_time"), play, TR("HARD pontok be / ki"), QString(), 0},
        {QStringLiteral("fix_prev"), list, TR("Előző fix pont"), QStringLiteral("Ctrl+Shift+Up"), 0},
        {QStringLiteral("fix_next"), list, TR("Következő fix pont"), QStringLiteral("Ctrl+Shift+Down"), 0},
        {QStringLiteral("home"), list, TR("Vissza az adásban lévő elemhez (⌂ Adásban)"), QStringLiteral("Home"), 0},
        {QStringLiteral("delete"), list, TR("Kijelölt sorok törlése"), QStringLiteral("Del"), 0},
        {QStringLiteral("quick_vt"), list, TR("Gyors voice track"), QStringLiteral("Ctrl+R"), 0},
        {QStringLiteral("load_number"), list, TR("Betöltés szám szerint"), QStringLiteral("Ctrl+G"), 0},
        {QStringLiteral("undo"), list, TR("Visszavonás"), QStringLiteral("Ctrl+Z"), 0},
        {QStringLiteral("redo"), list, TR("Újra"), QStringLiteral("Ctrl+Shift+Z"), 0},
    };
    for (int i = 1; i <= 16; ++i)
        d.push_back({QStringLiteral("cart_%1").arg(i), cart, TR("%1. gomb (a látható falon)").arg(i),
                     i <= 9 ? QString::number(i) : QString(), 0});
    d.push_back({QStringLiteral("cart_stop"), cart, TR("Minden cart leállítása"), QString(), 0});
    const QString nav = TR("Navigáció");
    d += QVector<Def>{
        {QStringLiteral("view_library"), nav, TR("Hangtár fül"), QStringLiteral("Alt+1"), 0},
        {QStringLiteral("view_cart"), nav, TR("Cartwall fül"), QStringLiteral("Alt+2"), 0},
        {QStringLiteral("view_played"), nav, TR("Lejátszott elemek fül"), QStringLiteral("Alt+3"), 0},
        {QStringLiteral("focus_search"), nav, TR("Ugrás a hangtár keresőjére"), QStringLiteral("Ctrl+F"), 0},
        {QStringLiteral("focus_playlist"), nav, TR("Ugrás a playlistre"), QStringLiteral("Alt+P"), 0},
        {QStringLiteral("focus_next_pane"), nav, TR("Következő panel (playlist → hangtár → keresés)"), QStringLiteral("F6"), 0},
        {QStringLiteral("focus_prev_pane"), nav, TR("Előző panel"), QStringLiteral("Shift+F6"), 0},
        {QStringLiteral("import_files"), lib, TR("Fájlok importálása…"), QStringLiteral("Ctrl+O"), 0},
        {QStringLiteral("import_folder"), lib, TR("Mappa importálása…"), QStringLiteral("Ctrl+Shift+O"), 0},
        {QStringLiteral("item_edit"), lib, TR("Elem szerkesztése… (adatok, intro, outro)"), QStringLiteral("Ctrl+E"), 0},
        {QStringLiteral("item_edit_2"), lib, TR("Elem szerkesztése (másik billentyű)"), QStringLiteral("F2"), 0},
        {QStringLiteral("categories"), lib, TR("Kategóriák…"), QString(), 0},
        {QStringLiteral("log"), lib, TR("Adásnapló…"), QStringLiteral("Ctrl+L"), 0},
        {QStringLiteral("missing_playlist"), lib, TR("Hiányzó fájlok a playlistben…"), QString(), 0},
        {QStringLiteral("missing_library"), lib, TR("Hiányzó fájlok keresése a hangtárban…"), QString(), 0},
        {QStringLiteral("palette"), tools, TR("Parancskereső…"), QStringLiteral("Ctrl+K"), 0},
        {QStringLiteral("settings"), tools, TR("Beállítások…"), QStringLiteral("Ctrl+,"), 0},
        {QStringLiteral("info"), tools, TR("Infó panel"), QStringLiteral("Ctrl+I"), 0},
        {QStringLiteral("fullscreen"), tools, TR("Teljes képernyő be / ki"), QStringLiteral("Ctrl+F11"), 0},
        {QStringLiteral("layout_lock"), tools, TR("Elrendezés zárolása"), QStringLiteral("Ctrl+Shift+L"), 0},
        {QStringLiteral("ui_profile"), tools, TR("Felületprofil váltása (Teljes, Egyszerű, saját)"), QStringLiteral("Ctrl+Shift+U"), 0},
        {QStringLiteral("user_switch"), tools, TR("Felhasználóváltás…"), QStringLiteral("Ctrl+Shift+F"), 0},
        {QStringLiteral("stream_encoder"), tools, TR("Stream enkóder…"), QStringLiteral("Ctrl+Shift+S"), 0},
        {QStringLiteral("streams_start"), tools, TR("Minden stream indítása"), QString(), 0},
        {QStringLiteral("streams_stop"), tools, TR("Minden stream leállítása"), QString(), 0},
        {QStringLiteral("settings_export"), tools, TR("Beállítások exportálása…"), QString(), 0},
        {QStringLiteral("settings_import"), tools, TR("Beállítások importálása…"), QString(), 0},
        {QStringLiteral("settings_restore"), tools, TR("Beállítások visszaállítása mentésből…"), QString(), 0},
        {QStringLiteral("wizard"), tools, TR("Első beállítás varázsló…"), QString(), 0},
        {QStringLiteral("remote_editor"), tools, TR("Távoli szerkesztő…"), QString(), 0},
        {QStringLiteral("backup_restart"), tools, TR("Újraindítás tartalék playoutként…"), QString(), 0},
        {QStringLiteral("quit"), tools, TR("Kilépés"), QStringLiteral("Ctrl+Q"), 0},
        {QStringLiteral("presenter"), pres, TR("Műsorvezetői nézet be / ki"), QStringLiteral("F11"), 0},
        {QStringLiteral("presenter_exit"), pres, TR("Kilépés a zárolt műsorvezetői nézetből"), QStringLiteral("Ctrl+Shift+F12"),
         Required | Emergency},
        {QStringLiteral("remote_kill"), remote, TR("Távoli vezérlés letiltása most"), QStringLiteral("Ctrl+Shift+F12"), Emergency},
    };
    return d;
}

Shortcuts::Def Shortcuts::def(const QString &id)
{
    for (const Def &d : defs())
        if (d.id == id) return d;
    return {};
}

QString Shortcuts::settingsKey(const QString &id)
{
    if (id == QLatin1String("mic")) return QStringLiteral("mic/key");
    if (id == QLatin1String("remote_kill")) return QStringLiteral("remotectl/killKey");
    return QStringLiteral("shortcuts/") + id;
}

QString Shortcuts::key(const QString &id) const
{
    QSettings s;
    const QString k = settingsKey(id);
    if (s.contains(k)) return normalize(s.value(k).toString());
    return def(id).def;
}

bool Shortcuts::isDefault(const QString &id) const { return normalize(key(id)) == normalize(def(id).def); }

void Shortcuts::setKey(const QString &id, const QString &key)
{
    const Def d = def(id);
    if (d.id.isEmpty()) return;
    QString k = normalize(key);
    if (isSolo(k) && !(d.flags & SoloModifier)) return;
    if (k.isEmpty() && (d.flags & Required)) return;
    QSettings s;
    if (k == normalize(d.def)) s.remove(settingsKey(id));
    else s.setValue(settingsKey(id), k);
    // A régi kulcsok alapértéke: a mikrofonnál F8, a távoli letiltásnál Ctrl+Shift+F12 (eltávolítva is az).
    emit changed();
}

void Shortcuts::reset(const QString &id)
{
    QSettings().remove(settingsKey(id));
    emit changed();
}

void Shortcuts::resetAll()
{
    QSettings s;
    for (const Def &d : defs()) s.remove(settingsKey(d.id));
    emit changed();
}

QString Shortcuts::conflict(const QString &id, const QString &key) const
{
    const QString k = normalize(key);
    if (k.isEmpty()) return {};
    const int myFlags = def(id).flags;
    for (const Def &d : defs()) {
        if (d.id == id || normalize(this->key(d.id)) != k) continue;
        if ((myFlags & Emergency) && (d.flags & Emergency)) continue;
        return d.id;
    }
    return {};
}

bool Shortcuts::isSolo(const QString &key)
{
    return key == QLatin1String("RightCtrl") || key == QLatin1String("RightShift") || key == QLatin1String("RightAlt");
}

QString Shortcuts::normalize(const QString &key)
{
    const QString k = key.trimmed();
    if (k.isEmpty()) return {};
    for (const char *solo : {"RightCtrl", "RightShift", "RightAlt"})
        if (k.compare(QLatin1String(solo), Qt::CaseInsensitive) == 0) return QString::fromLatin1(solo);
    const QKeySequence seq = QKeySequence::fromString(k, QKeySequence::PortableText);
    if (seq.isEmpty()) return {};
    return QKeySequence(seq[0]).toString(QKeySequence::PortableText);   // csak az első billentyű számít
}

QString Shortcuts::display(const QString &key)
{
    if (key == QLatin1String("RightCtrl")) return TR("Jobb Ctrl");
    if (key == QLatin1String("RightShift")) return TR("Jobb Shift");
    if (key == QLatin1String("RightAlt")) return TR("Jobb Alt (AltGr)");
    if (key.isEmpty()) return {};
    return QKeySequence::fromString(key, QKeySequence::PortableText).toString(QKeySequence::NativeText);
}

// Az egyedülálló jobb oldali módosítók felismerése (a Qt csak „Control” néven adja; a natív kód dönt).
static bool isRightModifier(const QKeyEvent *e, Qt::Key which)
{
    if (e->key() != which) return false;
#if defined(Q_OS_WIN)
    if (which == Qt::Key_Control) return (e->nativeScanCode() & 0x1FF) == 0x11D || e->nativeVirtualKey() == 0xA3;   // VK_RCONTROL
    if (which == Qt::Key_Shift) return (e->nativeScanCode() & 0x1FF) == 0x36 || e->nativeVirtualKey() == 0xA1;      // VK_RSHIFT
    if (which == Qt::Key_Alt || which == Qt::Key_AltGr)
        return (e->nativeScanCode() & 0x1FF) == 0x138 || e->nativeVirtualKey() == 0xA5;                                  // VK_RMENU
    return false;
#elif defined(Q_OS_MACOS)
    if (which == Qt::Key_Control) return e->nativeVirtualKey() == 0x3E;
    if (which == Qt::Key_Shift) return e->nativeVirtualKey() == 0x3C;
    if (which == Qt::Key_Alt) return e->nativeVirtualKey() == 0x3D;
    return false;
#else
    if (which == Qt::Key_Control) return e->nativeVirtualKey() == 0xFFE4 || e->nativeScanCode() == 105;   // XK_Control_R
    if (which == Qt::Key_Shift) return e->nativeVirtualKey() == 0xFFE2 || e->nativeScanCode() == 62;      // XK_Shift_R
    if (which == Qt::Key_Alt || which == Qt::Key_AltGr)
        return e->nativeVirtualKey() == 0xFFEA || e->nativeVirtualKey() == 0xFE03 || e->nativeScanCode() == 108;   // Alt_R / ISO_Level3
    return false;
#endif
}

bool Shortcuts::matches(const QKeyEvent *e, const QString &key)
{
    if (key.isEmpty() || !e) return false;
    if (key == QLatin1String("RightCtrl")) return isRightModifier(e, Qt::Key_Control);
    if (key == QLatin1String("RightShift")) return isRightModifier(e, Qt::Key_Shift);
    if (key == QLatin1String("RightAlt")) return isRightModifier(e, Qt::Key_Alt) || isRightModifier(e, Qt::Key_AltGr);
    const QKeySequence seq = QKeySequence::fromString(key, QKeySequence::PortableText);
    if (seq.isEmpty()) return false;
    const QKeyCombination combo(e->modifiers() & ~Qt::KeypadModifier, Qt::Key(e->key()));
    return seq[0].toCombined() == combo.toCombined();
}

QString Shortcuts::fromEvent(const QKeyEvent *e)
{
    const int k = e->key();
    if (k == Qt::Key_Control || k == Qt::Key_Shift || k == Qt::Key_Alt || k == Qt::Key_AltGr || k == Qt::Key_Meta || k == 0
        || k == Qt::Key_unknown)
        return {};
    Qt::KeyboardModifiers mods = e->modifiers() & ~Qt::KeypadModifier;
    // Shift+szám a legtöbb kiosztáson írásjelet ad (Shift+1 = „!”): az írásjel önmagában a billentyű.
    if ((mods & Qt::ShiftModifier) && k < 0x80 && !QChar(k).isLetter() && k != Qt::Key_Space) mods &= ~Qt::ShiftModifier;
    return QKeySequence(QKeyCombination(mods, Qt::Key(k))).toString(QKeySequence::PortableText);
}

bool Shortcuts::exportTo(const QString &path, QString *error) const
{
    QJsonObject keys;
    for (const Def &d : defs()) keys.insert(d.id, key(d.id));
    QJsonObject root{{QStringLiteral("format"), QStringLiteral("eter-shortcuts")}, {QStringLiteral("version"), 1},
                     {QStringLiteral("keys"), keys}};
    QFile f(path);
    if (!f.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        if (error) *error = f.errorString();
        return false;
    }
    f.write(QJsonDocument(root).toJson());
    return true;
}

bool Shortcuts::importFrom(const QString &path, QString *error)
{
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) {
        if (error) *error = f.errorString();
        return false;
    }
    const QJsonObject root = QJsonDocument::fromJson(f.readAll()).object();
    if (root.value(QStringLiteral("format")).toString() != QLatin1String("eter-shortcuts")) {
        if (error) *error = TR("Ez nem az Éter gyorsbillentyű-fájlja.");
        return false;
    }
    const QJsonObject keys = root.value(QStringLiteral("keys")).toObject();
    QSettings s;
    for (const Def &d : defs()) {
        if (!keys.contains(d.id)) continue;
        QString k = normalize(keys.value(d.id).toString());
        if (isSolo(k) && !(d.flags & SoloModifier)) continue;
        if (k.isEmpty() && (d.flags & Required)) continue;
        if (k == normalize(d.def)) s.remove(settingsKey(d.id));
        else s.setValue(settingsKey(d.id), k);
    }
    emit changed();
    return true;
}
