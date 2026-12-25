#include "core/Station.h"
#include "core/StationTime.h"
#include "i18n.h"
#include "SettingsTransfer.h"

#include "core/Secrets.h"
#include <QBuffer>
#include <QCheckBox>
#include <QCoreApplication>
#include <QDataStream>
#include <QDateTime>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDir>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QHash>
#include <QJsonArray>
#include <QJsonDocument>
#include <QListWidget>
#include <QSaveFile>
#include "core/ErrorLog.h"
#include <algorithm>
#include <QLabel>
#include <QMessageBox>
#include <QPushButton>
#include <QRegularExpression>
#include <QSettings>
#include <QStandardPaths>
#include <QVBoxLayout>

namespace settingsx {

namespace {

struct Group {
    const char *id;
    const char *name;
    QStringList prefixes;
};

const QVector<Group> &table()
{
    static const QVector<Group> t = {
        {"ui", QT_TRANSLATE_NOOP("", "Felület, elrendezések és panelek"),
         {"ui", "window", "playlist", "library", "editor", "palette", "text", "application"}},
        {"audio", QT_TRANSLATE_NOOP("", "Hangeszközök, keverő, mikrofon"), {"audio", "mixer", "mix", "decoder", "mic"}},
        {"midi", QT_TRANSLATE_NOOP("", "MIDI vezérlők, keverőpult és hozzárendelések"), {"midi", "console"}},
        {"webhooks", QT_TRANSLATE_NOOP("", "Webhookok"), {"webhooks"}},
        {"output", QT_TRANSLATE_NOOP("", "Stream, adásrögzítés, mentés, mixdown"), {"stream", "logger", "backup", "mixdown"}},
        {"net", QT_TRANSLATE_NOOP("", "Kapcsolatok (távoli elérés, SQL szerver, weboldal, most szól, frissítés)"),
         {"remote", "remoteEditor", "sql", "web", "nowplaying", "update", "database"}},
        {"analysis", QT_TRANSLATE_NOOP("", "Háttérelemzés"), {"analysis"}},
        {"other", QT_TRANSLATE_NOOP("", "Egyéb"), {}},
    };
    return t;
}

// A QSettings értéke JSON-ként: a szöveg, szám, logikai érték és szöveglista maga; minden más (ablakállapot,
// méret, bájtsor) QDataStream-mel kódolva, base64-ben.
QJsonValue toJson(const QVariant &v)
{
    switch (v.typeId()) {
    case QMetaType::QString: return v.toString();
    case QMetaType::Bool: return v.toBool();
    case QMetaType::Int:
    case QMetaType::LongLong:
    case QMetaType::UInt: return double(v.toLongLong());
    case QMetaType::Double: return v.toDouble();
    case QMetaType::QStringList: return QJsonArray::fromStringList(v.toStringList());
    default: break;
    }
    QByteArray raw;
    QDataStream out(&raw, QIODevice::WriteOnly);
    out.setVersion(QDataStream::Qt_6_0);
    out << v;
    return QJsonObject{{"$qvariant", QString::fromLatin1(raw.toBase64())}};
}

QVariant fromJson(const QJsonValue &j)
{
    if (j.isObject() && j.toObject().contains("$qvariant")) {
        QByteArray raw = QByteArray::fromBase64(j.toObject().value("$qvariant").toString().toLatin1());
        QDataStream in(&raw, QIODevice::ReadOnly);
        in.setVersion(QDataStream::Qt_6_0);
        QVariant v;
        in >> v;
        return v;
    }
    if (j.isArray()) {
        QStringList l;
        for (const QJsonValue &x : j.toArray()) l << x.toString();
        return l;
    }
    if (j.isDouble()) {
        const double d = j.toDouble();
        if (d == double(qint64(d))) return QVariant(qint64(d));
        return d;
    }
    return j.toVariant();
}

} // namespace

QJsonValue valueToJson(const QVariant &v) { return toJson(v); }
QVariant valueFromJson(const QJsonValue &v) { return fromJson(v); }

QStringList groups()
{
    QStringList out;
    for (const Group &g : table()) out << QString::fromLatin1(g.id);
    return out;
}

QString groupName(const QString &group)
{
    for (const Group &g : table())
        if (group == QLatin1String(g.id)) return i18n::text(g.name);
    return group;
}

QString groupOf(const QString &key)
{
    const QString prefix = key.section(QLatin1Char('/'), 0, 0);
    for (const Group &g : table())
        if (g.prefixes.contains(prefix)) return QString::fromLatin1(g.id);
    return QStringLiteral("other");
}

bool isSecret(const QString &key)
{
    if (secrets::isPlainSecret(key)) return true;
    static const QRegularExpression re(QStringLiteral("pass|token|secret|apikey|api_key|credential"),
                                       QRegularExpression::CaseInsensitiveOption);
    return re.match(key.section(QLatin1Char('/'), -1)).hasMatch();
}

QJsonObject exportSettings(const QStringList &groups, bool withSecrets, int *count)
{
    QSettings s;
    QJsonObject values;
    for (const QString &key : s.allKeys()) {
        if (!groups.contains(groupOf(key))) continue;
        if (!withSecrets && isSecret(key)) continue;
        // A fájlba a jelszavak vagy kibontva kerülnek (külön kérésre: másik gépen is használható), vagy sehogy.
        values.insert(key, toJson(secrets::convert(key, s.value(key), withSecrets ? secrets::Mode::Reveal : secrets::Mode::Strip)));
    }
    if (count) *count = int(values.size());
    return QJsonObject{{"format", "eter-settings"},
                       {"version", 1},
                       {"app", QCoreApplication::applicationVersion()},
                       {"exported", eter::isoWall(eter::wallNow())},
                       {"secrets", withSecrets},
                       {"settings", values}};
}

QHash<QString, int> countByGroup(const QJsonObject &doc)
{
    QHash<QString, int> n;
    const QJsonObject values = doc.value("settings").toObject();
    for (auto it = values.begin(); it != values.end(); ++it) ++n[groupOf(it.key())];
    return n;
}

int importSettings(const QJsonObject &doc, const QStringList &groups)
{
    QSettings s;
    int n = 0;
    const QJsonObject values = doc.value("settings").toObject();
    for (auto it = values.begin(); it != values.end(); ++it) {
        if (!groups.contains(groupOf(it.key()))) continue;
        const QVariant v = secrets::merge(it.key(), fromJson(it.value()), s.value(it.key()));
        s.setValue(it.key(), secrets::convert(it.key(), v, secrets::Mode::Protect));
        ++n;
    }
    s.sync();
    return n;
}

// Közös ablak: csoportonként egy jelölőnégyzet (a darabszámmal).
static QStringList chooseGroups(QWidget *parent, const QString &title, const QString &text, const QHash<QString, int> &counts,
                                QCheckBox **secretsBox, const QString &okText)
{
    QDialog dlg(parent);
    dlg.setWindowTitle(title);
    auto *v = new QVBoxLayout(&dlg);
    auto *lead = new QLabel(text);
    lead->setWordWrap(true);
    v->addWidget(lead);
    QHash<QString, QCheckBox *> boxes;
    for (const QString &g : groups()) {
        const int n = counts.value(g);
        if (n == 0) continue;
        auto *c = new QCheckBox(QStringLiteral("%1  (%2)").arg(groupName(g)).arg(n));
        c->setChecked(true);
        boxes.insert(g, c);
        v->addWidget(c);
    }
    if (secretsBox) {
        *secretsBox = new QCheckBox(TR("Jelszavak és tokenek is (a fájlt ilyenkor bizalmasan kezeld)"));
        (*secretsBox)->setParent(&dlg);
        v->addSpacing(6);
        v->addWidget(*secretsBox);
    }
    auto *bb = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    bb->button(QDialogButtonBox::Ok)->setText(okText);
    QObject::connect(bb, &QDialogButtonBox::accepted, &dlg, &QDialog::accept);
    QObject::connect(bb, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);
    v->addWidget(bb);
    if (dlg.exec() != QDialog::Accepted) return {};
    QStringList out;
    for (auto it = boxes.begin(); it != boxes.end(); ++it)
        if (it.value()->isChecked()) out << it.key();
    if (secretsBox) *secretsBox = (*secretsBox)->isChecked() ? *secretsBox : nullptr;
    return out;
}

void exportDialog(QWidget *parent)
{
    QSettings s;
    QHash<QString, int> counts;
    for (const QString &key : s.allKeys()) ++counts[groupOf(key)];
    QCheckBox *secrets = nullptr;
    const QStringList chosen = chooseGroups(parent, TR("Beállítások exportálása"),
                                            TR("Ezen a gépen tárolt beállítások mentése egy fájlba (például új gépre költözéshez). "
                                               "A hangtár, a playlistek és az ütemező az adatbázisban vannak, azok nem ide tartoznak."),
                                            counts, &secrets, TR("Mentés…"));
    if (chosen.isEmpty()) return;
    const QString def = QDir(QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation))
                            .filePath(QStringLiteral("eter-beallitasok-%1.json").arg(eter::today().toString("yyyy-MM-dd")));
    const QString path = QFileDialog::getSaveFileName(parent, TR("Beállítások exportálása"), def, TR("Éter beállítások (*.json)"));
    if (path.isEmpty()) return;
    int n = 0;
    const QJsonObject doc = exportSettings(chosen, secrets != nullptr, &n);
    QFile f(path);
    if (!f.open(QIODevice::WriteOnly | QIODevice::Truncate) || f.write(QJsonDocument(doc).toJson()) < 0) {
        QMessageBox::warning(parent, TR("Beállítások exportálása"), TR("A fájl nem írható: %1").arg(f.errorString()));
        return;
    }
    QMessageBox::information(parent, TR("Beállítások exportálása"),
                             TR("%1 beállítás elmentve ide:\n%2").arg(n).arg(QDir::toNativeSeparators(path)));
}

// A kiválasztott csoportok előkészítése a következő indításra (közös: fájlból és az automatikus mentésből).
static bool stageImport(QWidget *parent, const QJsonObject &doc, const QString &title)
{
    const QStringList chosen = chooseGroups(parent, title,
                                            TR("A fájlban lévő beállítások (%1, Éter %2) felülírják az itteni megfelelőiket. "
                                               "Melyek kerüljenek be?")
                                                .arg(QDateTime::fromString(doc.value("exported").toString(), Qt::ISODate).toString("yyyy-MM-dd HH:mm"),
                                                     doc.value("app").toString()),
                                            countByGroup(doc), nullptr, TR("Importálás"));
    if (chosen.isEmpty()) return false;
    // A futó program kilépéskor visszaírná a saját állapotát (ablakok, elrendezés), ezért a betöltés a következő
    // indításkor történik, mielőtt bármi beolvasná a beállításokat.
    QJsonObject pending = doc;
    QJsonObject values;
    int n = 0;
    const QJsonObject all = doc.value("settings").toObject();
    for (auto it = all.begin(); it != all.end(); ++it)
        if (chosen.contains(groupOf(it.key()))) {
            values.insert(it.key(), it.value());
            ++n;
        }
    pending.insert("settings", values);
    QDir().mkpath(QFileInfo(pendingPath()).absolutePath());
    QFile out(pendingPath());
    if (!out.open(QIODevice::WriteOnly | QIODevice::Truncate) || out.write(QJsonDocument(pending).toJson()) < 0) {
        QMessageBox::warning(parent, title, TR("A fájl nem írható: %1").arg(out.errorString()));
        return false;
    }
    QMessageBox::information(parent, title,
                             TR("%1 beállítás az Éter következő indításakor töltődik be. Lépj ki, és indítsd újra a programot.").arg(n));
    return n > 0;
}

bool importDialog(QWidget *parent)
{
    const QString path = QFileDialog::getOpenFileName(parent, TR("Beállítások importálása"),
                                                      QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation),
                                                      TR("Éter beállítások (*.json)"));
    if (path.isEmpty()) return false;
    QFile f(path);
    const QJsonObject doc = f.open(QIODevice::ReadOnly) ? QJsonDocument::fromJson(f.readAll()).object() : QJsonObject();
    if (doc.value("format").toString() != QLatin1String("eter-settings")) {
        QMessageBox::warning(parent, TR("Beállítások importálása"), TR("Ez nem az Éterből exportált beállításfájl."));
        return false;
    }
    return stageImport(parent, doc, TR("Beállítások importálása"));
}

QString pendingPath()
{
    return QDir(QStandardPaths::writableLocation(QStandardPaths::AppConfigLocation)).filePath(QStringLiteral("pending-settings.json"));
}

int applyPending()
{
    QFile f(pendingPath());
    if (!f.exists() || !f.open(QIODevice::ReadOnly)) return 0;
    const QJsonObject doc = QJsonDocument::fromJson(f.readAll()).object();
    f.close();
    f.remove();
    if (doc.value("format").toString() != QLatin1String("eter-settings")) return 0;
    return importSettings(doc, groups());
}

// ---------------- Automatikus mentés ----------------

bool autoEnabled() { return QSettings().value("autosave/enabled", true).toBool(); }
void setAutoEnabled(bool on) { QSettings().setValue("autosave/enabled", on); }
QString autoInterval()
{
    const QString v = QSettings().value("autosave/interval", "daily").toString();
    return v == QLatin1String("hourly") || v == QLatin1String("weekly") ? v : QStringLiteral("daily");
}
void setAutoInterval(const QString &v) { QSettings().setValue("autosave/interval", v); }
qint64 autoIntervalSecs()
{
    const QString v = autoInterval();
    return v == QLatin1String("hourly") ? 55 * 60 : v == QLatin1String("weekly") ? 7 * 24 * 3600 - 3600 : 23 * 3600;
}
int autoKeep() { return std::clamp(QSettings().value("autosave/keep", 14).toInt(), 5, 100); }
void setAutoKeep(int n) { QSettings().setValue("autosave/keep", std::clamp(n, 5, 100)); }
QString autoDir()
{
    const QString custom = QSettings().value("autosave/dir").toString().trimmed();
    if (!custom.isEmpty()) return custom;
    return station::dataDir() + QStringLiteral("/settings-backups");
}
void setAutoDir(const QString &dir) { QSettings().setValue("autosave/dir", dir.trimmed()); }
QDateTime autoLast() { return QSettings().value("autosave/lastSave").toDateTime(); }

QVector<AutoBackup> autoBackups()
{
    QVector<AutoBackup> out;
    const QDir dir(autoDir());
    for (const QFileInfo &fi : dir.entryInfoList({QStringLiteral("eter-settings-*.json")}, QDir::Files, QDir::Name | QDir::Reversed)) {
        QFile f(fi.absoluteFilePath());
        if (!f.open(QIODevice::ReadOnly)) continue;
        const QJsonObject doc = QJsonDocument::fromJson(f.readAll()).object();
        if (doc.value("format").toString() != QLatin1String("eter-settings")) continue;
        AutoBackup b;
        b.path = fi.absoluteFilePath();
        b.time = QDateTime::fromString(doc.value("exported").toString(), Qt::ISODate);
        if (!b.time.isValid()) b.time = fi.lastModified();
        b.app = doc.value("app").toString();
        b.count = int(doc.value("settings").toObject().size());
        out.push_back(b);
    }
    return out;
}

// A 0.131.0-ig készült automatikus mentésekben benne maradtak a listákban tárolt jelszavak (stream, weboldal, távoli elérés):
// egyszer végigmegy rajtuk, és kiveszi őket.
void cleanOldBackups()
{
    if (QSettings().value("autosave/cleaned", false).toBool()) return;
    int n = 0;
    bool ok = true;
    const QDir dir(autoDir());
    for (const QFileInfo &fi : dir.entryInfoList({QStringLiteral("eter-settings-*.json")}, QDir::Files)) {
        QFile f(fi.absoluteFilePath());
        if (!f.open(QIODevice::ReadOnly)) { ok = false; continue; }
        QJsonObject doc = QJsonDocument::fromJson(f.readAll()).object();
        f.close();
        if (doc.value("format").toString() != QLatin1String("eter-settings") || doc.value("secrets").toBool()) continue;
        const QJsonObject before = doc.value("settings").toObject();
        QJsonObject values;
        for (auto it = before.begin(); it != before.end(); ++it)
            if (!isSecret(it.key())) values.insert(it.key(), secrets::keys().contains(it.key()) ? toJson(secrets::convert(it.key(), fromJson(it.value()), secrets::Mode::Strip)) : it.value());
        if (values == before) continue;
        doc.insert("settings", values);
        QSaveFile out(fi.absoluteFilePath());
        if (out.open(QIODevice::WriteOnly) && out.write(QJsonDocument(doc).toJson()) > 0 && out.commit()) ++n;
        else ok = false;
    }
    if (ok) QSettings().setValue("autosave/cleaned", true);
    if (n) elog::info(QStringLiteral("Beállítások"), TR("A régi automatikus mentésekből kikerültek a jelszavak: %1 fájl.").arg(n));
}

namespace {
// Az összehasonlításnál nem számít az ablak mérete/helye és a mentés saját nyilvántartása: ezek miatt ne készüljön új fájl.
bool volatileKey(const QString &key)
{
    const QString k = key.toLower();
    return k.startsWith(QLatin1String("autosave/")) || k.startsWith(QLatin1String("update/")) || k.startsWith(QLatin1String("quickvt/temp"))
           || k.endsWith(QLatin1String("geometry")) || k.endsWith(QLatin1String("/pos")) || k.endsWith(QLatin1String("/size"));
}
QJsonObject stable(const QJsonObject &settings)
{
    QJsonObject o;
    for (auto it = settings.begin(); it != settings.end(); ++it)
        if (!volatileKey(it.key())) o.insert(it.key(), it.value());
    return o;
}
} // namespace

bool autoSaveNow(QString *file, QString *err, bool *unchanged)
{
    if (unchanged) *unchanged = false;
    QSettings().sync();
    QJsonObject doc = exportSettings(groups(), false);
    QJsonObject values = doc.value("settings").toObject();
    for (const QString &k : values.keys())
        if (k.toLower().startsWith(QLatin1String("autosave/"))) values.remove(k);      // a mentés saját nyilvántartása nem kerül bele
    doc.insert("settings", values);
    const QVector<AutoBackup> have = autoBackups();
    if (!have.isEmpty()) {
        QFile f(have.first().path);
        if (f.open(QIODevice::ReadOnly)) {
            const QJsonObject last = QJsonDocument::fromJson(f.readAll()).object().value("settings").toObject();
            if (stable(last) == stable(values)) {
                if (unchanged) *unchanged = true;
                if (file) *file = have.first().path;
                QSettings().setValue("autosave/lastSave", eter::wallNow());
                return true;
            }
        }
    }
    const QDir dir(autoDir());
    if (!QDir().mkpath(dir.absolutePath())) {
        if (err) *err = TR("A mappa nem hozható létre: %1").arg(QDir::toNativeSeparators(dir.absolutePath()));
        return false;
    }
    const QString path = dir.filePath(QStringLiteral("eter-settings-%1.json").arg(eter::wallNow().toString("yyyyMMdd-HHmmss-zzz")));
    QSaveFile out(path);
    if (!out.open(QIODevice::WriteOnly) || out.write(QJsonDocument(doc).toJson()) < 0 || !out.commit()) {
        if (err) *err = out.errorString();
        return false;
    }
    // A régebbiek forognak.
    const QVector<AutoBackup> all = autoBackups();
    for (int i = autoKeep(); i < all.size(); ++i) QFile::remove(all[i].path);
    QSettings().setValue("autosave/lastSave", eter::wallNow());
    if (file) *file = path;
    return true;
}

bool autoSaveIfDue(bool onExit)
{
    if (!autoEnabled()) return false;
    const QDateTime last = autoLast();
    // Kilépéskor legalább egy óra teljen el az előző mentés óta (különben minden kisebb futás új fájlt hozna).
    const qint64 need = onExit ? 3600 : autoIntervalSecs();
    if (last.isValid() && last.secsTo(eter::wallNow()) < need) return false;
    QString err;
    if (!autoSaveNow(nullptr, &err)) {
        elog::warning(QStringLiteral("Beállítások"), TR("Az automatikus beállítás-mentés nem sikerült: %1").arg(err));
        return false;
    }
    return true;
}

bool restoreDialog(QWidget *parent)
{
    const QVector<AutoBackup> list = autoBackups();
    if (list.isEmpty()) {
        QMessageBox::information(parent, TR("Beállítások visszaállítása"),
                                 TR("Még nincs automatikus mentés ebben a mappában:\n%1").arg(QDir::toNativeSeparators(autoDir())));
        return false;
    }
    QDialog dlg(parent);
    dlg.setWindowTitle(TR("Beállítások visszaállítása mentésből"));
    dlg.resize(460, 340);
    auto *v = new QVBoxLayout(&dlg);
    auto *lead = new QLabel(TR("Válaszd ki, melyik automatikus mentés beállításait töltsd vissza. A következő ablakban a csoportokat is megadhatod."));
    lead->setWordWrap(true);
    v->addWidget(lead);
    auto *lw = new QListWidget;
    lw->setAccessibleName(TR("Az automatikus mentések"));
    for (const AutoBackup &b : list) {
        auto *it = new QListWidgetItem(TR("%1  ·  Éter %2  ·  %3 beállítás")
                                           .arg(i18n::locale().toString(b.time, QLocale::ShortFormat), b.app, QString::number(b.count)));
        it->setData(Qt::UserRole, b.path);
        lw->addItem(it);
    }
    lw->setCurrentRow(0);
    v->addWidget(lw, 1);
    auto *bb = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    bb->button(QDialogButtonBox::Ok)->setText(TR("Tovább"));
    QObject::connect(bb, &QDialogButtonBox::accepted, &dlg, &QDialog::accept);
    QObject::connect(bb, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);
    QObject::connect(lw, &QListWidget::itemDoubleClicked, &dlg, &QDialog::accept);
    v->addWidget(bb);
    if (dlg.exec() != QDialog::Accepted || !lw->currentItem()) return false;
    QFile f(lw->currentItem()->data(Qt::UserRole).toString());
    const QJsonObject doc = f.open(QIODevice::ReadOnly) ? QJsonDocument::fromJson(f.readAll()).object() : QJsonObject();
    if (doc.value("format").toString() != QLatin1String("eter-settings")) {
        QMessageBox::warning(parent, TR("Beállítások visszaállítása"), TR("A mentés nem olvasható."));
        return false;
    }
    return stageImport(parent, doc, TR("Beállítások visszaállítása"));
}

bool offerRestoreAtStart(QWidget *parent)
{
    // Ha a program még sosem mentett (új gép, vagy elveszett/törölt beállítások), de van mentés a mappában, felajánljuk.
    if (!autoEnabled() || QSettings().contains("autosave/lastSave")) return false;
    if (autoBackups().isEmpty()) return false;
    if (QMessageBox::question(parent, TR("Beállítások visszaállítása"),
                              TR("Úgy tűnik, az Éter beállításai nincsenek meg ezen a gépen, de van róluk automatikus mentés. "
                                 "Visszaállítsd valamelyiket?")) != QMessageBox::Yes) {
        QSettings().setValue("autosave/lastSave", eter::wallNow());   // ne kérdezze újra
        return false;
    }
    return restoreDialog(parent);
}

} // namespace settingsx
