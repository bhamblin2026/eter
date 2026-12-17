#include "ListImport.h"

#include "core/MusicKey.h"
#include "i18n.h"
#include "sched/ExternalPlaylist.h"

#include <QDateTime>
#include <QDir>
#include <QFileInfo>
#include <QHash>
#include <QRegularExpression>
#include <QSet>
#include <QTimeZone>

namespace listimp {

QString fieldName(int f)
{
    switch (f) {
    case Path: return TR("Fájl útvonala");
    case Artist: return TR("Előadó");
    case Title: return TR("Cím");
    case Album: return TR("Album");
    case Year: return TR("Év");
    case Category: return TR("Kategória");
    case CueIn: return TR("Kezdőpont (cue)");
    case Intro: return TR("Intro vége");
    case MixPoint: return TR("Mix pont (a következő indul)");
    case Duration: return TR("Hossz");
    case Bpm: return TR("BPM");
    case Key: return TR("Hangnem");
    case Energy: return TR("Energia");
    case Vocal: return TR("Ének (férfi/női…)");
    case LastPlayed: return TR("Utoljára szólt");
    case Genre: return TR("Műfaj");
    default: return TR("— kihagy —");
    }
}

static QString norm(const QString &s)
{
    QString out;
    for (const QChar c : s.toLower())
        if (c.isLetterOrNumber()) out += c;
    return out;
}

// RFC 4180 szerinti szétszedés: idézőjeles mezők, bennük elválasztó és „""”.
static QVector<QStringList> splitCsv(const QString &text, QChar delim)
{
    QVector<QStringList> rows;
    QStringList row;
    QString cell;
    bool quoted = false, any = false;
    const int n = text.size();
    for (int i = 0; i < n; ++i) {
        const QChar c = text[i];
        if (quoted) {
            if (c == '"') {
                if (i + 1 < n && text[i + 1] == '"') { cell += '"'; ++i; }
                else quoted = false;
            } else cell += c;
        } else if (c == '"' && cell.isEmpty()) {
            quoted = true;
            any = true;
        } else if (c == delim) {
            row << cell;
            cell.clear();
            any = true;
        } else if (c == '\n' || c == '\r') {
            if (c == '\r' && i + 1 < n && text[i + 1] == '\n') ++i;
            if (any || !cell.isEmpty()) { row << cell; rows << row; }
            row.clear();
            cell.clear();
            any = false;
        } else {
            cell += c;
            any = true;
        }
    }
    if (any || !cell.isEmpty()) { row << cell; rows << row; }
    return rows;
}

static QChar guessDelimiter(const QString &text)
{
    const QString head = text.left(6000);
    QChar best = ',';
    int bestScore = -1;
    for (const QChar d : {QChar(','), QChar(';'), QChar('\t'), QChar('|')}) {
        const QVector<QStringList> r = splitCsv(head, d);
        if (r.isEmpty()) continue;
        // Az egymás utáni sorok mezőszáma egyezzen; a több mező a jobb.
        const int w = r[0].size();
        int same = 0;
        for (int i = 1; i < std::min<int>(r.size(), 8); ++i) same += r[i].size() == w;
        const int score = w > 1 ? w * 100 + same : 0;
        if (score > bestScore) { bestScore = score; best = d; }
    }
    return best;
}

static const QHash<QString, int> &nameMap()
{
    static const QHash<QString, int> m = {
        {"filename", Path}, {"file", Path}, {"path", Path}, {"filepath", Path}, {"fullpath", Path}, {"location", Path},
        {"utvonal", Path}, {"fajl", Path}, {"fajlnev", Path}, {"dateiname", Path}, {"pfad", Path}, {"bestand", Path},
        {"artist", Artist}, {"eloado", Artist}, {"performer", Artist}, {"kunstler", Artist}, {"artiest", Artist}, {"interpret", Artist},
        {"title", Title}, {"cim", Title}, {"titel", Title}, {"songtitle", Title}, {"trackname", Title},
        {"album", Album}, {"year", Year}, {"ev", Year}, {"jahr", Year}, {"jaar", Year},
        {"category", Category}, {"kategoria", Category}, {"kategorie", Category}, {"categorie", Category},
        {"cue", CueIn}, {"cuein", CueIn}, {"cuestart", CueIn}, {"start", CueIn}, {"kezdopont", CueIn},
        {"intro", Intro},
        {"segue", MixPoint}, {"mix", MixPoint}, {"mixpoint", MixPoint}, {"mixout", MixPoint}, {"mixpont", MixPoint}, {"crossfade", MixPoint},
        {"duration", Duration}, {"length", Duration}, {"hossz", Duration}, {"time", Duration}, {"dauer", Duration}, {"duur", Duration},
        {"bpm", Bpm},
        {"key", Key}, {"musickey", Key}, {"initialkey", Key}, {"hangnem", Key},
        {"energy", Energy}, {"energia", Energy},
        {"gender", Vocal}, {"vocal", Vocal}, {"voice", Vocal}, {"enek", Vocal},
        {"genre", Genre}, {"mufaj", Genre}, {"stilus", Genre}, {"style", Genre}, {"genres", Genre},
        {"lastscheduled", LastPlayed}, {"lastplayed", LastPlayed}, {"utoljaraszolt", LastPlayed}, {"lastplay", LastPlayed},
    };
    return m;
}

static bool looksLikePath(const QString &s)
{
    static const QRegularExpression ext(R"(\.(mp3|flac|wav|ogg|oga|opus|m4a|aac|wma|aif|aiff|mp2|mp4)$)",
                                        QRegularExpression::CaseInsensitiveOption);
    return ext.match(s.trimmed()).hasMatch() || s.contains(QStringLiteral("://"));
}

Table parse(const QByteArray &data, const QString &fileName)
{
    Table t;
    QString enc;
    const QString text = ext::decode(data, QStringLiteral("auto"), &enc);
    t.encoding = enc;
    const QString suffix = QFileInfo(fileName).suffix().toLower();
    const bool m3u = suffix == QLatin1String("m3u") || suffix == QLatin1String("m3u8") || text.startsWith(QLatin1String("#EXTM3U"));

    // Lista-e: minden nem üres, nem megjegyzés sor útvonalnak látszik (a TXT lehet táblázat is).
    bool pathLines = true;
    int seen = 0;
    for (const QString &l : text.split('\n')) {
        const QString s = l.trimmed();
        if (s.isEmpty() || s.startsWith('#')) continue;
        if (!looksLikePath(s)) { pathLines = false; break; }
        if (++seen > 30) break;
    }
    if (m3u || (suffix != QLatin1String("csv") && pathLines && seen > 0)) {
        const ext::Parsed p = ext::parse(data, QStringLiteral("auto"));
        t.format = m3u ? QStringLiteral("m3u") : QStringLiteral("txt");
        t.header = {fieldName(Path), fieldName(Artist), fieldName(Title), fieldName(Duration), fieldName(Category)};
        for (const ext::Line &l : p.lines) {
            QString secs;
            if (l.durationMs > 0) secs = QString::number(l.durationMs / 1000.0, 'f', 1);
            t.rows.push_back({l.path, l.artist, l.title, secs, l.category});
        }
        return t;
    }

    t.format = QStringLiteral("csv");
    t.delimiter = guessDelimiter(text);
    QVector<QStringList> rows = splitCsv(text, t.delimiter);
    if (rows.isEmpty()) return t;
    int known = 0;
    for (const QString &c : rows[0]) known += nameMap().contains(norm(c));
    t.hasHeader = known >= 2 || (known >= 1 && !looksLikePath(rows[0].value(0)));
    int cols = 0;
    for (const QStringList &r : rows) cols = std::max<int>(cols, r.size());
    if (t.hasHeader) {
        t.header = rows.takeFirst();
        while (t.header.size() < cols) t.header << QString();
    } else {
        for (int i = 0; i < cols; ++i) t.header << TR("%1. oszlop").arg(i + 1);
    }
    t.rows = rows;
    return t;
}

QVector<int> autoMap(const Table &t)
{
    QVector<int> map(t.header.size(), None);
    if (t.format != QLatin1String("csv")) {
        for (int i = 0; i < map.size(); ++i) map[i] = i == 0 ? Path : i == 1 ? Artist : i == 2 ? Title : i == 3 ? Duration : Category;
        return map;
    }
    QSet<int> used;
    if (t.hasHeader) {
        for (int i = 0; i < map.size(); ++i) {
            const int f = nameMap().value(norm(t.header[i]), None);
            if (f != None && !used.contains(f)) { map[i] = f; used << f; }
        }
    }
    if (!used.contains(Path)) {
        // Az az oszlop az útvonal, amelynek az értékei hangfájlnak látszanak.
        for (int i = 0; i < map.size() && !used.contains(Path); ++i) {
            if (map[i] != None) continue;
            int hits = 0, n = 0;
            for (const QStringList &r : t.rows) {
                if (++n > 20) break;
                hits += looksLikePath(r.value(i));
            }
            if (n && hits * 2 >= n) { map[i] = Path; used << Path; }
        }
    }
    return map;
}

bool looksLikeSpl(const Table &t)
{
    QSet<QString> h;
    for (const QString &c : t.header) h << norm(c);
    return t.hasHeader && h.contains("cue") && h.contains("intro") && h.contains("segue");
}

qint64 parseTimeMs(const QString &in, bool millis)
{
    QString s = in.trimmed();
    if (s.isEmpty()) return -1;
    s.replace(',', '.');
    if (s.contains(':')) {
        const QStringList parts = s.split(':');
        if (parts.size() > 3) return -1;
        double total = 0;
        for (const QString &p : parts) {
            bool ok = false;
            const double v = p.trimmed().toDouble(&ok);
            if (!ok || v < 0) return -1;
            total = total * 60 + v;
        }
        return qint64(total * 1000 + 0.5);
    }
    bool ok = false;
    const double v = s.toDouble(&ok);
    if (!ok || v < 0) return -1;
    return qint64(millis ? v + 0.5 : v * 1000 + 0.5);
}

int parseEnergy(const QString &in)
{
    const QString s = in.trimmed();
    if (s.isEmpty()) return 0;
    bool ok = false;
    const double v = s.toDouble(&ok);
    if (ok) return v < 1 ? 0 : std::min(5, int(v + 0.5));
    const QString n = norm(s);
    if (n == "verylow") return 1;
    if (n == "low" || n == "alacsony" || n == "nyugodt") return 2;
    if (n == "medium" || n == "mid" || n == "kozepes") return 3;
    if (n == "high" || n == "magas" || n == "porgos") return 4;
    if (n == "veryhigh") return 5;
    return 0;
}

int parseVocal(const QString &in)
{
    const QString n = norm(in);
    if (n.isEmpty()) return 0;
    if (n == "male" || n == "m" || n == "ferfi" || n == "man") return 1;
    if (n == "female" || n == "f" || n == "noi" || n == "woman" || n == "vrouw") return 2;
    if (n == "group" || n == "band" || n == "egyuttes" || n == "duo") return 3;
    if (n == "mixed" || n == "vegyes") return 4;
    if (n == "instrumental" || n == "instrumentalis" || n == "none") return 5;
    return 0;
}

qint64 parseDateTime(const QString &in)
{
    const QString s = in.trimmed();
    if (s.isEmpty()) return 0;
    static const QRegularExpression re(R"(^(\d{1,4})[/.\-](\d{1,2})[/.\-](\d{1,4})\.?(?:[ T]+(\d{1,2}):(\d{2})(?::(\d{2}))?)?)");
    const QRegularExpressionMatch m = re.match(s);
    if (!m.hasMatch()) return 0;
    const int a = m.captured(1).toInt(), b = m.captured(2).toInt(), c = m.captured(3).toInt();
    int y, mo, d;
    if (m.captured(1).size() == 4) { y = a; mo = b; d = c; }        // év-hó-nap
    else { d = a; mo = b; y = c; if (y < 100) y += 2000; }          // nap/hó/év (a StationPlaylist így írja)
    const QDate date(y, mo, d);
    if (!date.isValid()) return 0;
    const QDateTime dt(date, QTime(m.captured(4).toInt(), m.captured(5).toInt(), m.captured(6).toInt()));
    return dt.isValid() ? dt.toSecsSinceEpoch() : 0;
}

QString mapPath(const QString &path, const QString &from, const QString &to)
{
    const QString p = path.trimmed();
    if (p.isEmpty() || p.contains(QStringLiteral("://"))) return p;
    auto slash = [](QString x) { x.replace('\\', '/'); return x; };
    QString f = slash(from.trimmed()), t = slash(to.trimmed());
    while (f.size() > 1 && f.endsWith('/')) f.chop(1);
    while (t.size() > 1 && t.endsWith('/')) t.chop(1);
    const QString q = slash(p);
    if (!f.isEmpty()) {
        const Qt::CaseSensitivity cs = (f.size() > 1 && f[1] == ':') ? Qt::CaseInsensitive : Qt::CaseSensitive;
        if (q.startsWith(f, cs) && (q.size() == f.size() || q[f.size()] == '/'))
            return QDir::cleanPath(t + q.mid(f.size()));
    }
    return q;
}

QVector<Record> records(const Table &t, const Options &o)
{
    QVector<Record> out;
    auto col = [&](int f) { return o.map.indexOf(f); };
    const int cPath = col(Path), cArtist = col(Artist), cTitle = col(Title), cAlbum = col(Album), cYear = col(Year),
              cCat = col(Category), cCue = col(CueIn), cIntro = col(Intro), cMix = col(MixPoint), cDur = col(Duration),
              cBpm = col(Bpm), cKey = col(Key), cEn = col(Energy), cVoc = col(Vocal), cLast = col(LastPlayed), cGenre = col(Genre);
    for (int i = 0; i < t.rows.size(); ++i) {
        const QStringList &r = t.rows[i];
        auto at = [&](int c) { return c >= 0 ? r.value(c).trimmed() : QString(); };
        Record rec;
        rec.row = i;
        rec.path = mapPath(at(cPath), o.pathFrom, o.pathTo);
        if (rec.path.isEmpty()) continue;
        rec.artist = at(cArtist);
        rec.title = at(cTitle);
        rec.album = at(cAlbum);
        rec.category = at(cCat);
        rec.genre = at(cGenre).simplified().left(80);
        rec.year = at(cYear).left(4).toInt();
        rec.cueMs = parseTimeMs(at(cCue), o.millis);
        rec.introMs = parseTimeMs(at(cIntro), o.millis);
        rec.mixMs = parseTimeMs(at(cMix), o.millis);
        rec.durationMs = parseTimeMs(at(cDur), o.millis);
        if (o.introFromCue && rec.introMs > 0) rec.introMs += std::max<qint64>(0, rec.cueMs);
        QString bpm = at(cBpm);
        bpm.replace(',', '.');
        rec.bpm = bpm.toDouble();
        rec.key = cKey >= 0 ? mkey::parse(at(cKey)) : 0;
        rec.energy = parseEnergy(at(cEn));
        rec.vocal = parseVocal(at(cVoc));
        rec.lastPlayed = parseDateTime(at(cLast));
        out << rec;
    }
    return out;
}

} // namespace listimp
