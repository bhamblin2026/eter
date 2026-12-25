// A gépen tárolt beállítások (elrendezések, MIDI, webhookok, hangeszközök, kapcsolatok …) mentése egy fájlba és
// visszatöltése, például új gépre költözéshez. A hangtár és az adás adatai az adatbázisban vannak, azok nem ide tartoznak.
#pragma once
#include <QDateTime>
#include <QHash>
#include <QJsonObject>
#include <QVariant>
#include <QStringList>
#include <QVector>

class QWidget;

namespace settingsx {

QJsonValue valueToJson(const QVariant &v);             // egy beállítás JSON-ként (bájtsor is), és vissza
QVariant valueFromJson(const QJsonValue &v);

QStringList groups();                                  // a csoportok azonosítói (a megjelenítés sorrendjében)
QString groupName(const QString &group);
QString groupOf(const QString &key);                   // melyik csoportba tartozik egy kulcs
bool isSecret(const QString &key);                     // jelszó, token: csak külön kérésre kerül a fájlba

QJsonObject exportSettings(const QStringList &groups, bool secrets, int *count = nullptr);
// A fájl beállításai közül a megadott csoportokat beírja; hány kulcs lett.
void cleanOldBackups();                                 // a régi automatikus mentésekből kiveszi a jelszavakat
int importSettings(const QJsonObject &doc, const QStringList &groups);
QHash<QString, int> countByGroup(const QJsonObject &doc);

void exportDialog(QWidget *parent);
bool importDialog(QWidget *parent);                    // igaz, ha a következő indításra előkészített valamit
QString pendingPath();

// ---- Automatikus mentés: a gépen tárolt beállítások (jelszavak és tokenek nélkül) időnként egy mappába kerülnek, a régebbiek
// forognak. Új gépen vagy elveszett beállításoknál a mentésből vissza lehet állítani (a következő indításkor lép életbe).
struct AutoBackup {
    QString path;
    QDateTime time;
    QString app;
    int count = 0;
};
bool autoEnabled();
void setAutoEnabled(bool on);
QString autoInterval();                                // "hourly" | "daily" (alap) | "weekly"
void setAutoInterval(const QString &v);
qint64 autoIntervalSecs();
int autoKeep();                                        // ennyi mentést őriz (5–100, alap 14)
void setAutoKeep(int n);
QString autoDir();                                     // alap: az adatmappa „settings-backups” almappája (a konfiguráció törlését túléli)
void setAutoDir(const QString &dir);                   // üres: alapértelmezett
QDateTime autoLast();
QVector<AutoBackup> autoBackups();                     // legújabb elöl
// Mentés most. A „unchanged” igaz, ha nem változott semmi az utolsó mentés óta (új fájl nem készül).
bool autoSaveNow(QString *file = nullptr, QString *err = nullptr, bool *unchanged = nullptr);
bool autoSaveIfDue(bool onExit = false);               // időzítőből és kilépéskor
bool restoreDialog(QWidget *parent);                   // választás a mentések közül; igaz, ha előkészített valamit
bool offerRestoreAtStart(QWidget *parent);             // üres/új beállításoknál, ha van mentés: felajánlja a visszaállítást
int applyPending();                                    // induláskor: a függőben lévő importálás betöltése; hány kulcs

} // namespace settingsx
