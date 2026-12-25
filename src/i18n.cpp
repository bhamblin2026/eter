#include "i18n.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <QStandardPaths>

#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

struct I18nPair { const char *hu; const char *en; };
extern const I18nPair kEnglish[];
extern const int kEnglishCount;
extern const I18nPair kGerman[];
extern const int kGermanCount;
extern const I18nPair kDutch[];
extern const int kDutchCount;
extern const I18nPair kPortuguese[]; extern const I18nPair kFrench[];
extern const int kPortugueseCount; extern const int kFrenchCount;

namespace i18n {

static QString current = QStringLiteral("hu");
static std::unordered_map<std::string_view, QString> &table()
{
    static std::unordered_map<std::string_view, QString> t;
    return t;
}

// Külső fordítófájlok: translations/<kód>.json. A fájl az i18n/*.json alakját követi (magyar szöveg → fordítás, C-escape-pel),
// és „@language” (a nyelv neve) meg „@locale” (pl. es_ES) kulcsot is tartalmazhat. Ami a beépített nyelvek egyikének a kódját
// viseli (en, de, nl, pt, fr), az felülírja a beépített fordítást; más kód új nyelvet ad. Ami hiányzik, angolul jelenik meg.
struct ExtLang { QString code, name, locale, path; };
static std::vector<ExtLang> &extLangs()
{
    static std::vector<ExtLang> v;
    return v;
}
static bool extScanned = false;
static std::unordered_map<std::string, QString> &overlay()
{
    static std::unordered_map<std::string, QString> t;
    return t;
}

static bool builtinCode(const QString &c)
{
    return c == QLatin1String("en") || c == QLatin1String("de") || c == QLatin1String("nl") || c == QLatin1String("pt") || c == QLatin1String("fr") || c == QLatin1String("hu");
}

// A forrásbeli C-escape feloldása (\n, \t, \", \\), hogy a kulcs egyezzen a futásidőbeli szöveggel.
static QString unescapeC(const QString &s)
{
    if (!s.contains(QLatin1Char('\\'))) return s;
    QString out;
    out.reserve(s.size());
    for (int i = 0; i < s.size(); ++i) {
        const QChar c = s[i];
        if (c != QLatin1Char('\\') || i + 1 >= s.size()) { out += c; continue; }
        const QChar n = s[++i];
        if (n == QLatin1Char('n')) out += QLatin1Char('\n');
        else if (n == QLatin1Char('t')) out += QLatin1Char('\t');
        else if (n == QLatin1Char('r')) out += QLatin1Char('\r');
        else if (n == QLatin1Char('"') || n == QLatin1Char('\'') || n == QLatin1Char('\\')) out += n;
        else { out += QLatin1Char('\\'); out += n; }
    }
    return out;
}

QString userTranslationsDir()
{
    return QStandardPaths::writableLocation(QStandardPaths::AppDataLocation) + QStringLiteral("/translations");
}

static QStringList translationDirs()
{
    QStringList d;
    const QString app = QCoreApplication::applicationDirPath();
    d << app + QStringLiteral("/translations") << app + QStringLiteral("/../share/eter/translations") << userTranslationsDir();
    const QString env = qEnvironmentVariable("ETER_TRANSLATIONS");
    if (!env.isEmpty()) d << env;
    return d;    // a későbbi mappa felülír: a felhasználóé erősebb a telepítésnél
}

static void scanExternal()
{
    if (extScanned) return;
    extScanned = true;
    static const QRegularExpression codeRe(QStringLiteral("^[A-Za-z]{2,3}([_-][A-Za-z0-9]{2,8})?$"));
    for (const QString &dir : translationDirs()) {
        const QDir d(dir);
        for (const QFileInfo &fi : d.entryInfoList({QStringLiteral("*.json")}, QDir::Files, QDir::Name)) {
            const QString code = fi.completeBaseName();
            if (code == QLatin1String("hu") || !codeRe.match(code).hasMatch()) continue;
            QFile f(fi.absoluteFilePath());
            if (!f.open(QIODevice::ReadOnly)) continue;
            const QJsonDocument doc = QJsonDocument::fromJson(f.readAll());
            if (!doc.isObject()) continue;
            ExtLang e;
            e.code = code;
            e.name = doc.object().value(QStringLiteral("@language")).toString();
            e.locale = doc.object().value(QStringLiteral("@locale")).toString();
            e.path = fi.absoluteFilePath();
            auto &v = extLangs();
            bool replaced = false;
            for (auto &x : v)
                if (x.code == code) { x = e; replaced = true; }
            if (!replaced) v.push_back(e);
        }
    }
}

static const ExtLang *extFor(const QString &code)
{
    scanExternal();
    for (const auto &e : extLangs())
        if (e.code == code) return &e;
    return nullptr;
}

QStringList languages()
{
    scanExternal();
    QStringList l{QStringLiteral("en"), QStringLiteral("de"), QStringLiteral("nl"), QStringLiteral("pt"), QStringLiteral("fr")};
    for (const auto &e : extLangs())
        if (!builtinCode(e.code) && !l.contains(e.code)) l << e.code;
    l << QStringLiteral("hu");
    return l;
}

QString languageName(const QString &code)
{
    if (code == QLatin1String("en")) return QStringLiteral("English");
    if (code == QLatin1String("de")) return QStringLiteral("Deutsch");
    if (code == QLatin1String("nl")) return QStringLiteral("Nederlands");
    if (code == QLatin1String("pt")) return QStringLiteral("Português (Brasil)");
    if (code == QLatin1String("fr")) return QStringLiteral("Français");
    if (code == QLatin1String("hu")) return QStringLiteral("Magyar");
    if (const ExtLang *e = extFor(code)) return e->name.isEmpty() ? code : e->name;
    return code;
}

void setLanguage(const QString &code)
{
    current = languages().contains(code) ? code : QStringLiteral("en");
    auto &t = table();
    t.clear();
    overlay().clear();
    if (current != QLatin1String("hu")) {
        // A német, a holland, a portugál és a francia tábla az angolra épül: ami még nincs lefordítva, az angolul jelenik meg.
        t.reserve(static_cast<size_t>(kEnglishCount) * 2);
        auto fill = [&t](const I18nPair *pairs, int n) {
            for (int i = 0; i < n; ++i) t.insert_or_assign(pairs[i].hu, QString::fromUtf8(pairs[i].en));
        };
        fill(kEnglish, kEnglishCount);
        if (current == QLatin1String("de")) fill(kGerman, kGermanCount);
        if (current == QLatin1String("nl")) fill(kDutch, kDutchCount);
        if (current == QLatin1String("pt")) fill(kPortuguese, kPortugueseCount);
        if (current == QLatin1String("fr")) fill(kFrench, kFrenchCount);
        // A külső fájl felülírja a beépítettet.
        if (const ExtLang *e = extFor(current)) {
            QFile f(e->path);
            if (f.open(QIODevice::ReadOnly)) {
                const QJsonObject o = QJsonDocument::fromJson(f.readAll()).object();
                auto &ov = overlay();
                ov.reserve(static_cast<size_t>(o.size()));
                for (auto it = o.begin(); it != o.end(); ++it) {
                    if (it.key().startsWith(QLatin1Char('@')) || !it.value().isString() || it.value().toString().isEmpty()) continue;
                    ov.insert_or_assign(unescapeC(it.key()).toStdString(), unescapeC(it.value().toString()));
                }
            }
        }
    }
    QLocale::setDefault(locale());
}

QString language() { return current; }

QString text(const char *hungarian)
{
    const auto &ov = overlay();
    if (!ov.empty()) {
        const auto it = ov.find(std::string(hungarian));
        if (it != ov.end()) return it->second;
    }
    const auto &t = table();
    if (!t.empty()) {
        const auto it = t.find(std::string_view(hungarian));
        if (it != t.end()) return it->second;
    }
    return QString::fromUtf8(hungarian);
}

std::string textStd(const char *hungarian) { return text(hungarian).toStdString(); }

QLocale locale()
{
    if (current == QLatin1String("hu")) return QLocale(QLocale::Hungarian, QLocale::Hungary);
    if (current == QLatin1String("de")) return QLocale(QLocale::German, QLocale::Germany);
    if (current == QLatin1String("nl")) return QLocale(QLocale::Dutch, QLocale::Netherlands);
    if (current == QLatin1String("pt")) return QLocale(QLocale::Portuguese, QLocale::Brazil);
    if (current == QLatin1String("fr")) return QLocale(QLocale::French, QLocale::France);
    if (const ExtLang *e = extFor(current)) {
        const QLocale l(e->locale.isEmpty() ? e->code : e->locale);
        if (l.language() != QLocale::C) return l;
    }
    return QLocale(QLocale::English, QLocale::UnitedKingdom);
}

} // namespace i18n
