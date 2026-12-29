#include "core/StationTime.h"
#include "core/ItemPackage.h"
#include "audio/Decoder.h"
#include "i18n.h"
#include "net/Remote.h"
#include "ui/SpotEditor.h"

#include <QColor>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QStorageInfo>
#include <QtEndian>
#include <array>

namespace itempack {

static const char kIndexName[] = "eter-package.json";

QString safeFileName(const QString &raw)
{
    QString name = raw;
    name = QFileInfo(name.replace(QLatin1Char('\\'), QLatin1Char('/'))).fileName();
    static const QString bad = QStringLiteral("<>:\"/\\|?*");
    QString out;
    for (const QChar ch : name) out += (ch.unicode() < 32 || bad.contains(ch)) ? QChar('_') : ch;
    out = out.trimmed();
    while (out.startsWith(QLatin1Char('.'))) out.remove(0, 1);
    return out.right(180);
}

QString freePath(const QString &dir, const QString &name)
{
    const QDir d(dir);
    QString path = d.filePath(name);
    for (int n = 2; QFileInfo::exists(path) && n < 10000; ++n)
        path = d.filePath(QStringLiteral("%1 (%2).%3").arg(QFileInfo(name).completeBaseName()).arg(n).arg(QFileInfo(name).suffix()));
    return path;
}

QJsonObject describe(Database *db, const Item &it)
{
    QJsonObject o = remote::itemToJson(it);
    o.remove(QStringLiteral("path"));                       // a másik gépen semmit nem jelent
    o.insert(QStringLiteral("name"), QFileInfo(it.path).fileName());
    o.insert(QStringLiteral("trans"), it.trans.toString());
    for (const Category &c : db->itemCategories())
        if (c.id == it.categoryId) {
            o.insert(QStringLiteral("catPath"), c.label());
            o.insert(QStringLiteral("catKind"), c.kind);
            o.insert(QStringLiteral("catColor"), c.color);
        }
    return o;
}

static int categoryFor(Database *db, const QJsonObject &d, QString *err)
{
    QString kind = d.value("catKind").toString();
    static const QStringList kinds{"music", "jingle", "ad", "news", "other"};
    if (!kinds.contains(kind)) kind = QStringLiteral("other");
    const QString path = d.value("catPath").toString().simplified();
    const QVector<Category> all = db->itemCategories();
    for (const Category &c : all)
        if (c.kind == kind && c.label().simplified().compare(path, Qt::CaseInsensitive) == 0) return c.id;
    // A hiányzó ág elkészül.
    int parent = 0;
    QString sofar;
    const QStringList parts = path.split(QStringLiteral(" › "), Qt::SkipEmptyParts);
    for (const QString &p : parts.isEmpty() ? QStringList{TR("Átvett elemek")} : parts) {
        sofar += (sofar.isEmpty() ? QString() : QStringLiteral(" › ")) + p;
        int found = 0;
        for (const Category &c : all)
            if (c.kind == kind && c.label().compare(sofar, Qt::CaseInsensitive) == 0) found = c.id;
        if (!found) found = db->addCategory(p.left(80), kind, QColor::isValidColorName(d.value("catColor").toString()) ? d.value("catColor").toString() : QStringLiteral("#8a93a3"), err, parent);
        if (!found) return 0;
        parent = found;
    }
    return parent;
}

int findSame(Database *db, const QJsonObject &d)
{
    const Item in = remote::itemFromJson(d);
    if (in.cartNo > 0) {
        for (const Item &it : db->itemVersions(in.cartNo))
            if (it.version == in.version && it.title.compare(in.title, Qt::CaseInsensitive) == 0) return it.id;
        return 0;
    }
    const QString kind = d.value("catKind").toString();
    for (const Item &it : db->items())
        if (it.cartNo <= 0 && it.kind == kind && it.title.compare(in.title, Qt::CaseInsensitive) == 0 && it.artist.compare(in.artist, Qt::CaseInsensitive) == 0) return it.id;
    return 0;
}

// Ami a hanghoz tartozik: jelölők, hangerőgörbe, mért hangosság.
static void applyAudio(Database *db, int id, const Item &s)
{
    db->setItemMarkers(id, s.cueInMs, s.introMs, s.userMixOutMs);
    if (s.fadeOutMs >= 0 || !s.fadeCurve.isEmpty()) db->setItemMixDefaults(id, s.userMixOutMs, s.fadeOutMs, s.fadeCurve, s.cueOutMs);
    db->setItemEnds(id, s.cueOutMs, s.mixInMs);
    db->setItemHook(id, s.hookInMs, s.hookOutMs);
    db->setItemVolumeEnvelope(id, s.volumeEnv);
    if (s.measured()) db->setItemLoudness(id, s.lufs, s.peakDb);
    db->setItemGain(id, s.gainDb, s.gainManual);
}

static void applyData(Database *db, int id, const Item &s, const QString &trans)
{
    db->setItemTitleArtist(id, s.title, s.artist);
    db->setItemNotes(id, s.comment, s.ending, s.restHours);
    db->setItemValidity(id, s.validFrom, s.validUntil, s.validFromMin, s.validUntilMin);
    db->setItemFlow({id}, s.energy, s.bpm, s.dayparts);
    db->setItemKey({id}, s.musicKey);
    db->setItemVocal({id}, s.vocal);
    db->setItemGenre({id}, s.genre);
    if (!trans.isEmpty()) db->setItemTrans({id}, ClockTrans::fromString(trans));
}

Outcome receive(Database *db, const QJsonObject &d, const QString &filePath, int categoryId, Conflict conflict, int *itemId, QString *err)
{
    if (itemId) *itemId = 0;
    Item in = remote::itemFromJson(d);
    if (in.title.trimmed().isEmpty()) in.title = QFileInfo(filePath).completeBaseName();
    qint64 ms = 0;
    if (!filePath.isEmpty()) {
        eter::Decoder dec;
        if (dec.open(filePath.toStdString())) ms = dec.durationFrames() * 1000 / eter::kRate;
        if (ms <= 0) {
            if (err) *err = TR("Nem hangfájl, vagy nem olvasható: %1").arg(QFileInfo(filePath).fileName());
            return Failed;
        }
    }
    const QString trans = d.value("trans").toString();
    const int same = findSame(db, d);
    if (same && conflict == Skip) {
        if (itemId) *itemId = same;
        return Skipped;
    }
    if (same && conflict == ReplaceAudio && !filePath.isEmpty()) {
        const Item old = db->item(same);
        const QFileInfo fi(filePath);
        Database::Batch batch(db);
        if (!db->refreshItemFile(same, filePath, fi.size(), fi.lastModified().toSecsSinceEpoch(), ms, old.durationMs, err)) return Failed;
        applyAudio(db, same, in);
        if (old.noAudio()) db->setItemsEnabled({same}, true);
        db->touchItems({same});
        if (itemId) *itemId = same;
        return Replaced;
    }
    if (same && conflict == ReplaceAudio) {                       // hang nélkül nincs mit cserélni
        if (itemId) *itemId = same;
        return Skipped;
    }
    int id = 0;
    const bool version = same && in.cartNo > 0;
    if (version) {
        id = spots::newVersion(db, same, filePath, err);           // a következő sorszám, ugyanabban a kampányban
        if (!id) return Failed;
    }
    Database::Batch batch(db);
    if (!version) {
        if (categoryId <= 0) categoryId = categoryFor(db, d, err);
        if (categoryId <= 0) return Failed;
        if (filePath.isEmpty()) {
            id = db->addEmptyItem(in.title, categoryId, err);
        } else {
            Item n;
            n.categoryId = categoryId;
            n.path = filePath;
            n.title = in.title;
            n.artist = in.artist;
            n.durationMs = ms;
            id = db->addItem(n, err);
        }
        if (!id) return Failed;
    }
    Item spot = in;
    spot.id = id;
    if (version) {
        const Item made = db->item(id);
        spot.cartNo = made.cartNo;
        spot.version = made.version;
    } else if (in.cartNo > 0 && db->cartOwner(in.cartNo, in.version, id)) {
        spot.cartNo = db->nextCartNo(db->item(id).kind, db->item(id).categoryId);                             // a szám itt egy másik elemé: a következő szabadot kapja
        spot.version = in.version > 0 ? 1 : 0;
    }
    if (in.cartNo <= 0) {                                             // szám nélkül jött: marad, amit itt magától kapott
        spot.cartNo = db->item(id).cartNo;
        spot.version = db->item(id).version;
    }
    db->setItemSpot(spot);
    applyData(db, id, in, trans);
    if (!filePath.isEmpty()) applyAudio(db, id, in);
    if (itemId) *itemId = id;
    return version ? Versioned : Added;
}

// ------------------------------------------------------------- ZIP (tárolt)

namespace {
constexpr qint64 kMaxPart = 3900000000ll;                            // a ZIP 32 bites határa alatt

quint32 crcOf(quint32 crc, const char *p, qint64 n)
{
    static const auto table = [] {
        std::array<quint32, 256> t{};
        for (quint32 i = 0; i < 256; ++i) {
            quint32 c = i;
            for (int k = 0; k < 8; ++k) c = c & 1 ? 0xEDB88320u ^ (c >> 1) : c >> 1;
            t[i] = c;
        }
        return t;
    }();
    crc = ~crc;
    for (qint64 i = 0; i < n; ++i) crc = table[(crc ^ quint8(p[i])) & 0xFF] ^ (crc >> 8);
    return ~crc;
}
void u16(QByteArray &b, quint16 v) { char c[2]; qToLittleEndian(v, c); b.append(c, 2); }
void u32(QByteArray &b, quint32 v) { char c[4]; qToLittleEndian(v, c); b.append(c, 4); }
quint16 r16(const char *p) { return qFromLittleEndian<quint16>(p); }
quint32 r32(const char *p) { return qFromLittleEndian<quint32>(p); }

struct ZipEntry { QByteArray name; quint32 crc = 0, size = 0, offset = 0; };

class ZipWriter {
public:
    explicit ZipWriter(const QString &path) : f_(path) {}
    bool open()
    {
        const QDateTime t = eter::wallNow();
        time_ = quint16(t.time().hour() << 11 | t.time().minute() << 5 | t.time().second() / 2);
        date_ = quint16((t.date().year() - 1980) << 9 | t.date().month() << 5 | t.date().day());
        return f_.open(QIODevice::ReadWrite | QIODevice::Truncate);
    }
    bool add(const QByteArray &name, const QByteArray &data)
    {
        begin(name);
        return chunk(data) && end();
    }
    void begin(const QByteArray &name)
    {
        cur_ = {name, 0, 0, quint32(f_.pos())};
        f_.write(local(cur_));
    }
    bool chunk(const QByteArray &d)
    {
        cur_.crc = crcOf(cur_.crc, d.constData(), d.size());
        cur_.size += quint32(d.size());
        return f_.write(d) == d.size();
    }
    bool end()
    {
        const qint64 at = f_.pos();
        // A méret és az ellenőrző összeg utólag kerül a fejlécbe.
        bool ok = f_.seek(cur_.offset) && f_.write(local(cur_)) > 0 && f_.seek(at);
        all_ << cur_;
        return ok;
    }
    void dropLast() { f_.resize(cur_.offset); f_.seek(cur_.offset); }
    qint64 size() const { return f_.pos(); }
    bool finish()
    {
        const quint32 at = quint32(f_.pos());
        QByteArray dir;
        for (const ZipEntry &e : all_) {
            dir += "PK\x01\x02";
            u16(dir, 20); u16(dir, 20); u16(dir, 0x0800); u16(dir, 0); u16(dir, time_); u16(dir, date_);
            u32(dir, e.crc); u32(dir, e.size); u32(dir, e.size); u16(dir, quint16(e.name.size()));
            u16(dir, 0); u16(dir, 0); u16(dir, 0); u16(dir, 0); u32(dir, 0); u32(dir, e.offset);
            dir += e.name;
        }
        const quint32 len = quint32(dir.size());
        dir += "PK\x05\x06";
        u16(dir, 0); u16(dir, 0); u16(dir, quint16(all_.size())); u16(dir, quint16(all_.size())); u32(dir, len); u32(dir, at); u16(dir, 0);
        const bool ok = f_.write(dir) == dir.size() && f_.flush();
        f_.close();
        return ok;
    }
    void abandon() { f_.close(); f_.remove(); }

private:
    QByteArray local(const ZipEntry &e) const
    {
        QByteArray h("PK\x03\x04");
        u16(h, 20); u16(h, 0x0800); u16(h, 0); u16(h, time_); u16(h, date_);
        u32(h, e.crc); u32(h, e.size); u32(h, e.size); u16(h, quint16(e.name.size())); u16(h, 0);
        return h + e.name;
    }
    QFile f_;
    quint16 time_ = 0, date_ = 0;
    ZipEntry cur_;
    QVector<ZipEntry> all_;
};

// A központi könyvtár: név → adatok eleje, hossza, összege. Csak a tárolt (nem tömörített) bejegyzések olvashatók.
struct Stored { qint64 offset = 0; quint32 size = 0, crc = 0; bool packed = false; };
bool readDirectory(QFile &f, QHash<QString, Stored> *out)
{
    const qint64 total = f.size(), tail = std::min<qint64>(total, 66000);
    f.seek(total - tail);
    const QByteArray t = f.read(tail);
    const qsizetype e = t.lastIndexOf("PK\x05\x06");
    if (e < 0 || t.size() - e < 22) return false;
    const int n = r16(t.constData() + e + 10);
    const quint32 len = r32(t.constData() + e + 12), at = r32(t.constData() + e + 16);
    if (qint64(at) + len > total || len > 64 * 1024 * 1024 || !f.seek(at)) return false;
    const QByteArray dir = f.read(len);
    qsizetype p = 0;
    for (int i = 0; i < n; ++i) {
        if (p + 46 > dir.size() || r32(dir.constData() + p) != 0x02014b50u) return false;
        const char *d = dir.constData() + p;
        const int nl = r16(d + 28), xl = r16(d + 30), cl = r16(d + 32);
        if (p + 46 + nl > dir.size()) return false;
        Stored s;
        s.crc = r32(d + 16);
        s.size = r32(d + 24);
        s.packed = r16(d + 10) != 0;
        const QString name = QString::fromUtf8(d + 46, nl);
        const qint64 head = r32(d + 42);
        if (!f.seek(head)) return false;
        const QByteArray h = f.read(30);
        if (h.size() != 30 || r32(h.constData()) != 0x04034b50u) return false;
        s.offset = head + 30 + r16(h.constData() + 26) + r16(h.constData() + 28);
        if (s.offset + (s.packed ? 0 : qint64(s.size)) > total) return false;
        out->insert(name, s);
        p += 46 + nl + xl + cl;
    }
    return true;
}
}

QJsonObject Worker::readIndex(const QString &path, QString *err)
{
    QFile f(path);
    QHash<QString, Stored> dir;
    if (!f.open(QIODevice::ReadOnly) || !readDirectory(f, &dir) || !dir.contains(QLatin1String(kIndexName))) {
        if (err) *err = TR("Ez nem Éter-csomag, vagy sérült: %1").arg(QFileInfo(path).fileName());
        return {};
    }
    const Stored s = dir.value(QLatin1String(kIndexName));
    if (s.packed || s.size > 64u * 1024 * 1024) {
        if (err) *err = TR("A csomagot egy másik program újratömörítette. Az eredeti fájlt add meg.");
        return {};
    }
    f.seek(s.offset);
    const QByteArray data = f.read(s.size);
    const QJsonObject o = QJsonDocument::fromJson(data).object();
    if (crcOf(0, data.constData(), data.size()) != s.crc || o.value("format").toString() != QLatin1String("eter-package")) {
        if (err) *err = TR("Ez nem Éter-csomag, vagy sérült: %1").arg(QFileInfo(path).fileName());
        return {};
    }
    if (o.value("version").toInt() > 1) {
        if (err) *err = TR("Ezt a csomagot egy újabb Éter készítette (%1). Frissítsd ezt a gépet.").arg(o.value("app").toString());
        return {};
    }
    return o;
}

// ------------------------------------------------------------- munkaszál

Worker::~Worker()
{
    cancel_ = true;
    if (thread_.joinable()) thread_.join();
}

void Worker::start(std::function<void()> f)
{
    if (thread_.joinable()) thread_.join();
    cancel_ = false;
    running_ = true;
    thread_ = std::thread([this, f = std::move(f)] {
        f();
        running_ = false;
    });
}

void Worker::write(const QString &path, const QVector<Entry> &entries, const QString &version)
{
    start([this, path, entries, version] {
        qint64 all = 0, done = 0;
        for (const Entry &e : entries) all += e.path.isEmpty() ? 0 : QFileInfo(e.path).size();
        QStringList files, problems;
        auto fail = [&](const QString &why) {
            running_ = false;
            emit failed(why);
        };
        if (const QStorageInfo st(QFileInfo(path).absolutePath()); st.isValid() && st.bytesAvailable() < all + 1000000)
            return fail(TR("Nincs elég hely a lemezen: %1 GB kell.").arg(double(all) / 1e9, 0, 'f', 1));
        QString base = path;
        const QString ext = QStringLiteral(".eter.zip");
        if (base.endsWith(ext, Qt::CaseInsensitive)) base.chop(ext.size());
        std::unique_ptr<ZipWriter> zip;
        QString file, tmp;
        QJsonArray index;
        auto close = [&]() -> bool {
            const QJsonObject o{{"format", "eter-package"}, {"version", 1}, {"app", version}, {"created", eter::wallNow().toString(Qt::ISODate)}, {"items", index}};
            const bool ok = zip->add(kIndexName, QJsonDocument(o).toJson(QJsonDocument::Compact)) && zip->finish();
            zip.reset();
            index = {};
            // A kész csomag kapja meg a végleges nevet: félbemaradt mentés nem ír felül jó csomagot.
            if (ok) QFile::remove(file);
            if (!ok || !QFile::rename(tmp, file)) return false;
            files << file;
            return true;
        };
        auto open = [&]() -> bool {
            file = files.isEmpty() ? base + ext : QStringLiteral("%1-%2%3").arg(base).arg(files.size() + 1).arg(ext);
            tmp = file + QStringLiteral(".part");
            zip = std::make_unique<ZipWriter>(tmp);
            return zip->open();
        };
        for (int i = 0; i < entries.size(); ++i) {
            const Entry &e = entries[i];
            const QString title = e.data.value("title").toString();
            const qint64 size = e.path.isEmpty() ? 0 : QFileInfo(e.path).size();
            emit progress(i, int(entries.size()), title, done, all);
            if (size > kMaxPart) {
                problems << TR("%1: a fájl túl nagy (legfeljebb 3,9 GB)").arg(title);
                continue;
            }
            if (zip && zip->size() + size > kMaxPart && !close()) return fail(TR("A csomag nem írható: %1").arg(QDir::toNativeSeparators(file)));
            if (!zip && !open()) return fail(TR("A csomag nem írható: %1").arg(QDir::toNativeSeparators(file)));
            QJsonObject d = e.data;
            if (!e.path.isEmpty()) {
                QFile in(e.path);
                if (!in.open(QIODevice::ReadOnly)) {
                    problems << TR("%1: a fájl nem olvasható").arg(title);
                    continue;
                }
                const QString name = QStringLiteral("audio/%1 %2").arg(i + 1, 4, 10, QLatin1Char('0')).arg(safeFileName(QFileInfo(e.path).fileName()));
                zip->begin(name.toUtf8());
                qint64 got = 0;
                while (!in.atEnd()) {
                    if (cancel_) {
                        zip->abandon();
                        return fail({});
                    }
                    const QByteArray b = in.read(4 << 20);
                    if (b.isEmpty()) break;
                    if (!zip->chunk(b)) {
                        zip->abandon();
                        return fail(TR("A csomag nem írható: %1").arg(QDir::toNativeSeparators(file)));
                    }
                    got += b.size();
                    emit progress(i, int(entries.size()), title, done + got, all);
                }
                if (got != size) {                                    // olvasás közben megszakadt (hálózati mappa)
                    zip->dropLast();
                    problems << TR("%1: a fájl nem olvasható").arg(title);
                    continue;
                }
                if (!zip->end()) return fail(TR("A csomag nem írható: %1").arg(QDir::toNativeSeparators(file)));
                done += got;
                d.insert(QStringLiteral("file"), name);
            }
            index.append(d);
        }
        if (zip && index.isEmpty()) zip->abandon();
        else if (zip && !close()) return fail(TR("A csomag nem írható: %1").arg(QDir::toNativeSeparators(file)));
        running_ = false;
        emit written(files, problems);
    });
}

void Worker::extract(const QString &path, const QString &audioDir)
{
    start([this, path, audioDir] {
        auto fail = [&](const QString &why) {
            running_ = false;
            emit failed(why);
        };
        QString err;
        const QJsonArray items = readIndex(path, &err).value("items").toArray();
        if (!err.isEmpty()) return fail(err);
        QFile f(path);
        QHash<QString, Stored> dir;
        if (!f.open(QIODevice::ReadOnly) || !readDirectory(f, &dir)) return fail(TR("Ez nem Éter-csomag, vagy sérült: %1").arg(QFileInfo(path).fileName()));
        if (!QDir().mkpath(audioDir)) return fail(TR("A mappa nem hozható létre: %1").arg(QDir::toNativeSeparators(audioDir)));
        QVector<Entry> out;
        QStringList problems;
        qint64 done = 0;
        const qint64 all = f.size();
        for (int i = 0; i < items.size(); ++i) {
            Entry e;
            e.data = items[i].toObject();
            const QString title = e.data.value("title").toString(), name = e.data.value("file").toString();
            emit progress(i, int(items.size()), title, done, all);
            if (!name.isEmpty()) {
                const Stored s = dir.value(name);
                QString plain = safeFileName(e.data.value("name").toString());
                if (plain.isEmpty()) plain = safeFileName(name);
                if (!dir.contains(name) || s.packed || !f.seek(s.offset)) {
                    problems << TR("%1: a hangja hiányzik a csomagból").arg(title);
                    continue;
                }
                e.path = freePath(audioDir, plain);
                QFile o(e.path);
                bool ok = o.open(QIODevice::WriteOnly);
                quint32 crc = 0;
                for (qint64 left = s.size; ok && left > 0;) {
                    if (cancel_) {
                        o.remove();
                        for (const Entry &x : out) QFile::remove(x.path);
                        return fail({});
                    }
                    const QByteArray b = f.read(std::min<qint64>(left, 4 << 20));
                    ok = !b.isEmpty() && o.write(b) == b.size();
                    crc = crcOf(crc, b.constData(), b.size());
                    left -= b.size();
                    done += b.size();
                    emit progress(i, int(items.size()), title, done, all);
                }
                ok = ok && o.flush();
                o.close();
                if (!ok || crc != s.crc) {
                    o.remove();
                    problems << (ok ? TR("%1: a hangja sérült a csomagban").arg(title) : TR("%1: a fájl nem írható ide: %2").arg(title, QDir::toNativeSeparators(audioDir)));
                    continue;
                }
            }
            out << e;
        }
        running_ = false;
        emit extracted(out, problems);
    });
}

} // namespace itempack
