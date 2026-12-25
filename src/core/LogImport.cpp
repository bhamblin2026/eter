#include "LogImport.h"

#include "i18n.h"

#include <QDateTime>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QRegularExpression>
#include <QSet>

namespace logimp {

QString fieldName(int f)
{
    switch (f) {
    case Start: return TR("Kezdés");
    case Fix: return TR("Fix pont");
    case File: return TR("Fájl");
    case Artist: return TR("Előadó");
    case Title: return TR("Cím");
    case Category: return TR("Kategória");
    case Length: return TR("Hossz");
    case Trans: return TR("Átmenet");
    case Never: return TR("Soha nem marad ki");
    case Stretch: return TR("Időnyújtás");
    case Lock: return TR("Zárolás");
    case Note: return TR("Jegyzet");
    case Program: return TR("Védett műsor neve");
    default: return TR("— kihagy —");
    }
}

// Kisbetűs, ékezet és írásjel nélküli alak.
static QString fold(const QString &s)
{
    QString out;
    for (const QChar c : s.toLower().normalized(QString::NormalizationForm_D))
        if (c.isLetterOrNumber()) out += c;
    return out;
}

static int fieldOf(const QString &header)
{
    static const QHash<QString, int> m = {
        {"start", Start}, {"starttime", Start}, {"time", Start}, {"airtime", Start}, {"kezdes", Start}, {"idopont", Start}, {"ido", Start}, {"beginn", Start},
        {"startzeit", Start}, {"zeit", Start}, {"begin", Start}, {"tijd", Start}, {"starttijd", Start}, {"hora", Start}, {"inicio", Start},
        {"fix", Fix}, {"fixed", Fix}, {"fixpont", Fix}, {"fixedtime", Fix}, {"timing", Fix}, {"fixzeit", Fix}, {"vast", Fix}, {"fixo", Fix}, {"sync", Fix},
        {"file", File}, {"filename", File}, {"path", File}, {"filepath", File}, {"fullpath", File}, {"location", File}, {"fajl", File}, {"fajlnev", File},
        {"utvonal", File}, {"datei", File}, {"dateiname", File}, {"pfad", File}, {"bestand", File}, {"arquivo", File}, {"ficheiro", File}, {"fajlutvonala", File},
        {"artist", Artist}, {"performer", Artist}, {"eloado", Artist}, {"interpret", Artist}, {"kunstler", Artist}, {"artiest", Artist}, {"artista", Artist},
        {"title", Title}, {"cim", Title}, {"titel", Title}, {"songtitle", Title}, {"track", Title}, {"trackname", Title}, {"titulo", Title},
        {"category", Category}, {"kategoria", Category}, {"kategorie", Category}, {"categorie", Category}, {"categoria", Category},
        {"length", Length}, {"duration", Length}, {"hossz", Length}, {"dauer", Length}, {"lange", Length}, {"duur", Length}, {"duracao", Length},
        {"transition", Trans}, {"atmenet", Trans}, {"ubergang", Trans}, {"overgang", Trans}, {"transicao", Trans},
        {"neverdrop", Never}, {"never", Never}, {"keep", Never}, {"sohanemmaradki", Never}, {"niemalsweglassen", Never}, {"nooitweglaten", Never}, {"nuncaomitir", Never},
        {"stretch", Stretch}, {"timestretch", Stretch}, {"idonyujtas", Stretch}, {"zeitdehnung", Stretch}, {"tijdrek", Stretch},
        {"lock", Lock}, {"locked", Lock}, {"zarolas", Lock}, {"zarolt", Lock}, {"sperre", Lock}, {"gesperrt", Lock}, {"vergrendeld", Lock}, {"bloqueio", Lock},
        {"note", Note}, {"notes", Note}, {"comment", Note}, {"jegyzet", Note}, {"megjegyzes", Note}, {"notiz", Note}, {"notitie", Note}, {"nota", Note},
        {"program", Program}, {"programme", Program}, {"protectedprogramme", Program}, {"vedettmusor", Program}, {"vedettmusorneve", Program}, {"musor", Program},
    };
    return m.value(fold(header), None);
}

static QString jsonText(const QJsonValue &v)
{
    if (v.isBool()) return v.toBool() ? QStringLiteral("yes") : QString();
    if (v.isDouble()) return QString::number(v.toDouble(), 'g', 12);
    return v.toString();
}

static void collectJson(const QJsonValue &v, QVector<QJsonObject> *out, int depth = 0)
{
    if (depth > 6) return;
    if (v.isArray()) {
        for (const QJsonValue &x : v.toArray()) collectJson(x, out, depth + 1);
        return;
    }
    if (!v.isObject()) return;
    const QJsonObject o = v.toObject();
    bool nested = false;                      // óránként vagy naponként csoportosított sorok: a belső tömb a lényeg
    for (auto it = o.begin(); it != o.end(); ++it)
        if (it.value().isArray() && !it.value().toArray().isEmpty() && (it.value().toArray().first().isObject() || it.value().toArray().first().isArray())) {
            collectJson(it.value(), out, depth + 1);
            nested = true;
        }
    if (!nested) out->push_back(o);
}

Table parse(const QByteArray &data, const QString &fileName, QString *err)
{
    const QByteArray head = data.left(200).trimmed();
    const bool bom = head.startsWith("\xEF\xBB\xBF");
    const QByteArray body = bom ? data.mid(data.indexOf('\xBF') + 1).trimmed() : data.trimmed();
    if (QFileInfo(fileName).suffix().toLower() == QLatin1String("json") || body.startsWith('{') || (body.startsWith('[') && body.contains('{'))) {
        Table t;
        t.format = QStringLiteral("json");
        t.encoding = QStringLiteral("UTF-8");
        QJsonParseError e;
        const QJsonDocument doc = QJsonDocument::fromJson(body, &e);
        if (doc.isNull()) {
            if (err) *err = TR("A JSON fájl hibás a(z) %1. bájtnál: %2").arg(e.offset).arg(e.errorString());
            return t;
        }
        QVector<QJsonObject> objs;
        collectJson(doc.isArray() ? QJsonValue(doc.array()) : QJsonValue(doc.object()), &objs);
        QStringList keys;
        for (const QJsonObject &o : std::as_const(objs))
            for (const QString &k : o.keys())
                if (!keys.contains(k) && keys.size() < 60) keys << k;
        t.header = keys;
        t.hasHeader = true;
        for (const QJsonObject &o : std::as_const(objs)) {
            QStringList row;
            for (const QString &k : std::as_const(keys)) row << jsonText(o.value(k));
            t.rows.push_back(row);
        }
        return t;
    }
    Table t = listimp::parse(data, fileName);
    // A hangtár-lista felismerője nem ismeri a log minden oszlopnevét.
    if (t.format == QLatin1String("csv") && !t.hasHeader && !t.rows.isEmpty()) {
        int known = 0;
        for (const QString &c : std::as_const(t.rows.first())) known += fieldOf(c) != None;
        if (known >= 2) {
            const int cols = int(t.header.size());
            t.header = t.rows.takeFirst();
            while (t.header.size() < cols) t.header << QString();
            t.hasHeader = true;
        }
    }
    return t;
}

static bool pathLike(const QString &s)
{
    static const QRegularExpression ext(QStringLiteral(R"(\.(mp3|flac|wav|ogg|oga|opus|m4a|aac|wma|aif|aiff|mp2|mp4)$)"), QRegularExpression::CaseInsensitiveOption);
    return ext.match(s.trimmed()).hasMatch();
}

QVector<int> autoMap(const Table &t)
{
    QVector<int> map(t.header.size(), None);
    if (t.format == QLatin1String("m3u") || t.format == QLatin1String("txt")) {
        static const int f[] = {File, Artist, Title, Length, Category};
        for (int i = 0; i < map.size() && i < 5; ++i) map[i] = f[i];
        return map;
    }
    QSet<int> used;
    if (t.hasHeader)
        for (int i = 0; i < map.size(); ++i) {
            const int f = fieldOf(t.header[i]);
            if (f != None && !used.contains(f)) {
                map[i] = f;
                used << f;
            }
        }
    // Fejléc nélkül (vagy ismeretlen névvel): a tartalom alapján.
    auto guess = [&](int field, auto test) {
        if (used.contains(field)) return;
        for (int i = 0; i < map.size(); ++i) {
            if (map[i] != None) continue;
            int hits = 0, n = 0;
            for (int r = 0; r < std::min<int>(int(t.rows.size()), 40); ++r) {
                const QString s = t.rows[r].value(i).trimmed();
                if (s.isEmpty()) continue;
                ++n;
                hits += test(s);
            }
            if (n && hits * 10 >= n * 7) {
                map[i] = field;
                used << field;
                return;
            }
        }
    };
    guess(File, pathLike);
    guess(Start, [](const QString &s) { return s.count(QLatin1Char(':')) >= 1 && parseClock(s) >= 0; });
    return map;
}

int parseClock(const QString &text, QDate *date)
{
    static const QRegularExpression re(QStringLiteral(R"(^(?:(\d{4})[-./ ]+(\d{1,2})[-./ ]+(\d{1,2})\.?[T ]+)?(\d{1,2}):(\d{2})(?::(\d{2})(?:[.,:]\d+)?)?\s*([aApP][mM])?(?:Z|[+-]\d{2}:?\d{2})?$)"));
    const auto m = re.match(text.trimmed());
    if (!m.hasMatch()) return -1;
    int h = m.captured(4).toInt();
    const int mi = m.captured(5).toInt(), s = m.captured(6).toInt();
    const QString ap = m.captured(7).toLower();
    if (!ap.isEmpty()) {
        if (h < 1 || h > 12) return -1;
        h = h % 12 + (ap == QLatin1String("pm") ? 12 : 0);
    }
    if (h > 23 || mi > 59 || s > 59) return -1;
    if (date && !m.captured(1).isEmpty()) *date = QDate(m.captured(1).toInt(), m.captured(2).toInt(), m.captured(3).toInt());
    return h * 3600 + mi * 60 + s;
}

static bool yes(const QString &s)
{
    static const QSet<QString> no{QString(), QStringLiteral("0"), QStringLiteral("n"), QStringLiteral("no"), QStringLiteral("nem"), QStringLiteral("false"), QStringLiteral("off"),
                                  QStringLiteral("ki"), QStringLiteral("nein"), QStringLiteral("nee"), QStringLiteral("nao"), QStringLiteral("none"), QStringLiteral("nincs")};
    return !no.contains(fold(s));
}

QVector<Rec> records(const Table &t, const QVector<int> &map)
{
    static const QSet<QString> breaks{QStringLiteral("reklamblokk"), QStringLiteral("adbreak"), QStringLiteral("adblock"), QStringLiteral("commercialbreak"), QStringLiteral("spotbreak"),
                                      QStringLiteral("werbeblock"), QStringLiteral("reclameblok"), QStringLiteral("blocopublicitario"), QStringLiteral("blocodepublicidade")};
    QVector<Rec> out;
    for (int i = 0; i < t.rows.size(); ++i) {
        const QStringList &c = t.rows[i];
        Rec r;
        r.line = i + 1;
        bool any = false;
        for (int k = 0; k < map.size() && k < c.size(); ++k) {
            const QString v = c[k].trimmed();
            if (v.isEmpty() || map[k] == None) continue;
            any = true;
            const QString f = fold(v);
            switch (map[k]) {
            case Start: r.startS = parseClock(v, &r.date); break;
            case Fix:
                if (const int at = parseClock(v); at >= 0) {
                    r.fix = true;
                    r.fixS = at;
                } else {
                    r.fix = yes(v);
                    if (f == QLatin1String("hard") || f == QLatin1String("soft")) r.fixMode = f;
                }
                break;
            case File: r.file = v; break;
            case Artist: r.artist = v; break;
            case Title: r.title = v; break;
            case Category: r.category = v; break;
            case Length: r.lenMs = listimp::parseTimeMs(v, false); break;
            case Trans: {
                const QStringList p = v.toLower().split(QLatin1Char(':'));
                static const QSet<QString> ins{QStringLiteral("auto"), QStringLiteral("after"), QStringLiteral("outro"), QStringLiteral("cut")},
                    outs{QStringLiteral("auto"), QStringLiteral("after"), QStringLiteral("intro")};
                if (ins.contains(p.value(0).trimmed())) r.in = p.value(0).trimmed();
                if (outs.contains(p.value(1).trimmed())) r.out = p.value(1).trimmed();
                else if (p.size() == 1 && p.first().trimmed() == QLatin1String("intro")) r.out = QStringLiteral("intro");
                break;
            }
            case Never: r.never = yes(v); break;
            case Stretch: r.noStretch = !yes(v); break;       // a „nem” kapcsolja ki az elemnél
            case Lock:
                r.lock = f == QLatin1String("2") || f.startsWith(QLatin1String("order")) || f.startsWith(QLatin1String("sorrend")) || f.startsWith(QLatin1String("reihenfolge"))
                                 || f.startsWith(QLatin1String("volgorde")) || f.startsWith(QLatin1String("ordem"))
                             ? 2
                             : yes(v) ? 1 : 0;
                break;
            case Note: r.note = v; break;
            case Program: r.program = v; break;
            default: break;
            }
        }
        if (!any) continue;
        r.ad = r.file.isEmpty() ? breaks.contains(fold(r.title)) || (r.title.isEmpty() && breaks.contains(fold(r.category))) : breaks.contains(fold(r.file));
        // Csak időpont vagy jegyzet: nincs mit lejátszani.
        if (r.file.isEmpty() && r.title.isEmpty() && !r.ad) continue;
        out.push_back(r);
    }
    return out;
}

QJsonObject formatOf(const QString &name, const Table &t, const QVector<int> &map)
{
    QJsonArray cols;
    for (int i = 0; i < map.size(); ++i)
        if (map[i] != None) cols.push_back(QJsonObject{{"col", i}, {"name", t.hasHeader ? t.header.value(i) : QString()}, {"field", map[i]}});
    return {{"name", name}, {"cols", cols}};
}

QVector<int> applyFormat(const QJsonObject &f, const Table &t)
{
    QVector<int> map(t.header.size(), None);
    for (const QJsonValue &v : f.value("cols").toArray()) {
        const QJsonObject c = v.toObject();
        const QString name = c.value("name").toString();
        const int field = std::clamp(c.value("field").toInt(), 0, FieldCount - 1);
        int at = c.value("col").toInt();
        if (!name.isEmpty() && t.hasHeader)                  // előbb a neve szerint: az oszlopok sorrendje változhat
            for (int i = 0; i < t.header.size(); ++i)
                if (fold(t.header[i]) == fold(name)) {
                    at = i;
                    break;
                }
        if (at >= 0 && at < map.size()) map[at] = field;
    }
    return map;
}

} // namespace logimp
