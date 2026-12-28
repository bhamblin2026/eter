#include "Secrets.h"
#include "ErrorLog.h"
#include "i18n.h"
#include <QCryptographicHash>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMutex>
#include <QRegularExpression>
#include <QSettings>
#include <QStandardPaths>
#include <QThread>
#include <sodium.h>
#ifdef Q_OS_WIN
#include <windows.h>
#include <dpapi.h>
#endif

namespace secrets {

namespace {

const QString kPrefix = QStringLiteral("eter1:");
const QString kPin = QStringLiteral("presenter/pin");

struct ListSecret {
    QStringList fields;      // a titkos mezők
    QStringList id;          // miről ismerhető fel ugyanaz a sor
};
const QHash<QString, ListSecret> &lists()
{
    static const QHash<QString, ListSecret> t{
        {QStringLiteral("stream/encoders"), {{QStringLiteral("password")}, {QStringLiteral("id")}}},
        {QStringLiteral("remote/users"), {{QStringLiteral("key")}, {QStringLiteral("name")}}},
        {QStringLiteral("remoteEditor/stations"), {{QStringLiteral("key")}, {QStringLiteral("host"), QStringLiteral("port"), QStringLiteral("user")}}},
        {QStringLiteral("webhooks/list"), {{QStringLiteral("url"), QStringLiteral("headers")}, {QStringLiteral("id")}}},
    };
    return t;
}
const QStringList &singles()
{
    static const QStringList t{QStringLiteral("sql/password"), QStringLiteral("nowplaying/icecastPassword"), QStringLiteral("web/key"),
                               QStringLiteral("backup/key"), QStringLiteral("remote/key"), QStringLiteral("discogs/token")};
    return t;
}

QMutex g_mutex;
QByteArray g_key;            // a mester kulcs, ha már betöltődött

QString keyPath()
{
    return QDir(QStandardPaths::writableLocation(QStandardPaths::AppDataLocation)).filePath(QStringLiteral("secret.key"));
}

#ifdef Q_OS_WIN
QByteArray dpapi(const QByteArray &in, bool wrap)
{
    DATA_BLOB src{DWORD(in.size()), reinterpret_cast<BYTE *>(const_cast<char *>(in.constData()))}, dst{0, nullptr};
    const BOOL ok = wrap ? CryptProtectData(&src, L"Eter", nullptr, nullptr, nullptr, CRYPTPROTECT_UI_FORBIDDEN, &dst)
                         : CryptUnprotectData(&src, nullptr, nullptr, nullptr, nullptr, CRYPTPROTECT_UI_FORBIDDEN, &dst);
    if (!ok) return {};
    const QByteArray out(reinterpret_cast<const char *>(dst.pbData), qsizetype(dst.cbData));
    SecureZeroMemory(dst.pbData, dst.cbData);
    LocalFree(dst.pbData);
    return out;
}
#endif

bool readKey()
{
    QFile f(keyPath());
    if (!f.open(QIODevice::ReadOnly)) return false;
    QByteArray raw = QByteArray::fromBase64(f.readAll().trimmed());
#ifdef Q_OS_WIN
    raw = dpapi(raw, false);
#endif
    if (raw.size() != crypto_secretbox_KEYBYTES) return false;
    g_key = raw;
    return true;
}

// A mester kulcs (a g_mutex alatt). create: ha még nincs, készít egyet.
bool loadKey(bool create)
{
    if (!g_key.isEmpty()) return true;
    if (sodium_init() < 0) return false;
    if (readKey()) return true;
    if (!create) return false;
    if (QFile::exists(keyPath())) {
        // Egy másik, épp induló Éter is írhatja: vár egy kicsit.
        for (int i = 0; i < 10; ++i) {
            QThread::msleep(30);
            if (readKey()) return true;
        }
        // Sérült, vagy más felhasználóé: félreteszi (nem törli), és újat készít.
        if (!QFile::rename(keyPath(), keyPath() + QStringLiteral(".") + QString::number(QDateTime::currentSecsSinceEpoch()))) return false;
    }
    QByteArray key(crypto_secretbox_KEYBYTES, 0);
    randombytes_buf(key.data(), size_t(key.size()));
    QByteArray file = key;
#ifdef Q_OS_WIN
    file = dpapi(key, true);
    if (file.isEmpty()) return false;
#endif
    QDir().mkpath(QFileInfo(keyPath()).absolutePath());
    QFile out(keyPath());
    const QFileDevice::Permissions own = QFileDevice::ReadOwner | QFileDevice::WriteOwner;
    if (!out.open(QIODevice::WriteOnly | QIODevice::NewOnly, own)) return readKey();       // közben más létrehozta
    const QByteArray text = file.toBase64();
    const bool ok = out.write(text) == text.size() && out.flush();
    out.close();
    if (!ok || !readKey() || g_key != key) {
        QFile::remove(keyPath());
        g_key.clear();
        return false;
    }
    return true;
}

QString seal(const QString &plain)
{
    const QByteArray m = plain.toUtf8();
    QByteArray box(crypto_secretbox_NONCEBYTES + crypto_secretbox_MACBYTES + m.size(), 0);
    auto *p = reinterpret_cast<unsigned char *>(box.data());
    randombytes_buf(p, crypto_secretbox_NONCEBYTES);
    crypto_secretbox_easy(p + crypto_secretbox_NONCEBYTES, reinterpret_cast<const unsigned char *>(m.constData()), size_t(m.size()), p,
                          reinterpret_cast<const unsigned char *>(g_key.constData()));
    return kPrefix + QString::fromLatin1(box.toBase64());
}

bool open(const QString &stored, QString *plain)
{
    const QByteArray box = QByteArray::fromBase64(stored.mid(kPrefix.size()).toLatin1());
    const qsizetype head = crypto_secretbox_NONCEBYTES + crypto_secretbox_MACBYTES;
    if (box.size() < head) return false;
    QByteArray m(box.size() - head, 0);
    auto *p = reinterpret_cast<const unsigned char *>(box.constData());
    if (crypto_secretbox_open_easy(reinterpret_cast<unsigned char *>(m.data()), p + crypto_secretbox_NONCEBYTES,
                                   size_t(box.size() - crypto_secretbox_NONCEBYTES), p, reinterpret_cast<const unsigned char *>(g_key.constData())) != 0)
        return false;
    *plain = QString::fromUtf8(m);
    return true;
}

// A listák bájtsorként vannak a beállításokban; a típus megmarad.
QVariant pack(const QJsonArray &a, const QVariant &like)
{
    const QByteArray raw = QJsonDocument(a).toJson(QJsonDocument::Compact);
    return like.typeId() == QMetaType::QString ? QVariant(QString::fromUtf8(raw)) : QVariant(raw);
}

QString identity(const QJsonObject &o, const QStringList &id)
{
    QStringList l;
    for (const QString &k : id) l << o.value(k).toVariant().toString().toLower();
    return l.join(QLatin1Char('\n'));
}

// Webhookcím: csak akkor titok, ha token jellegű része van (Discord, Slack), vagy jelszó áll benne.
bool urlHasSecret(const QString &url)
{
    static const QRegularExpression re(QStringLiteral("[A-Za-z0-9_\\-]{20,}|//[^/]*:[^/]*@|[?&][^=]*(key|token|pass|secret)[^=]*="),
                                       QRegularExpression::CaseInsensitiveOption);
    return re.match(url).hasMatch();
}

} // namespace

QString protect(const QString &plain)
{
    if (plain.isEmpty()) return plain;
    QMutexLocker lock(&g_mutex);
    QString out, back;
    if (loadKey(true)) {
        out = seal(plain);
        if (open(out, &back) && back == plain) return out;
    }
    lock.unlock();
    elog::writeKeyed(elog::Warning, QStringLiteral("Beállítások"), TR("A jelszavak titkosításához szükséges kulcs nem hozható létre: %1").arg(QDir::toNativeSeparators(keyPath())),
                     QStringLiteral("secrets:key"), 60 * 60000);
    return plain;
}

QString reveal(const QString &stored, bool *ok)
{
    if (ok) *ok = true;
    if (!stored.startsWith(kPrefix)) return stored;
    QMutexLocker lock(&g_mutex);
    QString plain;
    if (loadKey(false) && open(stored, &plain)) return plain;
    if (ok) *ok = false;
    return {};
}

QStringList keys() { return singles() + lists().keys() + QStringList{kPin}; }
bool isPlainSecret(const QString &key) { return singles().contains(key) || key == kPin; }

QVariant convert(const QString &key, const QVariant &value, Mode mode)
{
    if (singles().contains(key)) {
        const QString s = value.toString();
        const QString r = mode == Mode::Protect ? (s.startsWith(kPrefix) ? s : protect(s)) : mode == Mode::Reveal ? reveal(s) : QString();
        return value.typeId() == QMetaType::QByteArray ? QVariant(r.toUtf8()) : QVariant(r);
    }
    const auto l = lists().constFind(key);
    if (l == lists().cend()) return value;
    QJsonParseError err;
    const QJsonDocument doc = QJsonDocument::fromJson(value.toByteArray(), &err);
    if (!doc.isArray()) return value;
    QJsonArray out;
    for (const QJsonValue &v : doc.array()) {
        QJsonObject o = v.toObject();
        for (const QString &f : l->fields) {
            const QString s = o.value(f).toString();
            if (s.isEmpty()) continue;
            if (mode == Mode::Protect) { if (!s.startsWith(kPrefix)) o.insert(f, protect(s)); }
            else if (mode == Mode::Reveal) o.insert(f, reveal(s));
            else if (f != QLatin1String("url") || urlHasSecret(reveal(s))) o.remove(f);
            else o.insert(f, reveal(s));
        }
        out << o;
    }
    return pack(out, value);
}

QVariant merge(const QString &key, const QVariant &incoming, const QVariant &current)
{
    const auto l = lists().constFind(key);
    if (l == lists().cend()) return incoming;
    const QJsonDocument doc = QJsonDocument::fromJson(incoming.toByteArray());
    if (!doc.isArray()) return incoming;
    QHash<QString, QJsonObject> have;
    for (const QJsonValue &v : QJsonDocument::fromJson(current.toByteArray()).array()) have.insert(identity(v.toObject(), l->id), v.toObject());
    QJsonArray out;
    for (const QJsonValue &v : doc.array()) {
        QJsonObject o = v.toObject();
        const QJsonObject old = have.value(identity(o, l->id));
        for (const QString &f : l->fields)
            if (!o.contains(f) && old.contains(f)) o.insert(f, old.value(f));
        // Cím nélkül a webhook nem hívható: kikapcsolva marad, amíg a címet újra meg nem adják.
        if (key == QLatin1String("webhooks/list") && o.value(QStringLiteral("url")).toString().isEmpty()) o.insert(QStringLiteral("enabled"), false);
        out << o;
    }
    return pack(out, incoming);
}

QStringList plainValues()
{
    const QSettings s;
    QStringList out;
    for (const QString &k : singles()) out << reveal(s.value(k).toString());
    for (auto it = lists().cbegin(); it != lists().cend(); ++it)
        for (const QJsonValue &v : QJsonDocument::fromJson(s.value(it.key()).toByteArray()).array())
            for (const QString &f : it->fields) out << reveal(v.toObject().value(f).toString());
    out.removeAll(QString());
    out.removeDuplicates();
    return out;
}

void migrate()
{
    QSettings s;
    QStringList lost;
    int moved = 0;
    for (const QString &k : singles() + lists().keys()) {
        if (!s.contains(k)) continue;
        const QVariant v = s.value(k), w = convert(k, v, Mode::Protect);
        if (w.toByteArray() != v.toByteArray()) {
            // Csak akkor írja át, ha amit beír, ugyanazt adja vissza.
            if (convert(k, w, Mode::Reveal).toByteArray() != convert(k, v, Mode::Reveal).toByteArray()) continue;
            s.setValue(k, w);
            ++moved;
        }
        bool ok = true;
        if (singles().contains(k)) reveal(v.toString(), &ok);
        else
            for (const QJsonValue &x : QJsonDocument::fromJson(v.toByteArray()).array())
                for (const QString &f : lists().value(k).fields) {
                    bool one = true;
                    reveal(x.toObject().value(f).toString(), &one);
                    ok = ok && one;
                }
        if (!ok) lost << k;
    }
    // A régi PIN (só nélküli SHA-256): erre kerül rá az Argon2id, így a PIN-t nem kell újra megadni.
    const QString pin = s.value(kPin).toString();
    if (pin.size() == 64 && !pin.startsWith(QLatin1Char('$')) && sodium_init() >= 0) {
        char h[crypto_pwhash_STRBYTES];
        const QByteArray b = pin.toLatin1();
        if (crypto_pwhash_str(h, b.constData(), size_t(b.size()), crypto_pwhash_OPSLIMIT_INTERACTIVE, crypto_pwhash_MEMLIMIT_INTERACTIVE) == 0) {
            s.setValue(kPin, QString::fromLatin1(h));
            ++moved;
        }
    }
    if (moved) {
        s.sync();
        elog::info(QStringLiteral("Beállítások"), TR("A tárolt jelszavak titkosítva: %1 beállítás.").arg(moved));
    }
    if (!lost.isEmpty())
        elog::error(QStringLiteral("Beállítások"), TR("Ezek a tárolt jelszavak ezen a gépen nem olvashatók, add meg őket újra: %1").arg(lost.join(QStringLiteral(", "))));
}

static QByteArray pinDigest(const QString &pin)
{
    return QCryptographicHash::hash(("eter-presenter:" + pin).toUtf8(), QCryptographicHash::Sha256).toHex();
}

QString hashPin(const QString &pin)
{
    if (pin.isEmpty() || sodium_init() < 0) return {};
    char h[crypto_pwhash_STRBYTES];
    const QByteArray b = pinDigest(pin);
    if (crypto_pwhash_str(h, b.constData(), size_t(b.size()), crypto_pwhash_OPSLIMIT_INTERACTIVE, crypto_pwhash_MEMLIMIT_INTERACTIVE) != 0) return QString::fromLatin1(b);
    return QString::fromLatin1(h);
}

bool checkPin(const QString &pin, const QString &stored)
{
    if (stored.isEmpty() || sodium_init() < 0) return false;
    const QByteArray b = pinDigest(pin), st = stored.toLatin1();
    if (!st.startsWith('$')) return st == b;
    return crypto_pwhash_str_verify(st.constData(), b.constData(), size_t(b.size())) == 0;
}

} // namespace secrets
