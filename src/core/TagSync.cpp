#include "TagSync.h"

#include "audio/FileTags.h"
#include "core/MusicKey.h"
#include "db/Database.h"
#include "i18n.h"

#include <QFileInfo>
#include <QSettings>

namespace tagsync {

int Fields::mask() const
{
    return (title ? 1 : 0) | (artist ? 2 : 0) | (album ? 4 : 0) | (year ? 8 : 0) | (genre ? 16 : 0) | (bpm ? 32 : 0) | (key ? 64 : 0);
}

Fields Fields::fromMask(int m)
{
    Fields f;
    f.title = m & 1;
    f.artist = m & 2;
    f.album = m & 4;
    f.year = m & 8;
    f.genre = m & 16;
    f.bpm = m & 32;
    f.key = m & 64;
    return f;
}

Fields Fields::load() { return fromMask(QSettings().value("library/tag_fields", 127).toInt()); }
void Fields::save() const { QSettings().setValue("library/tag_fields", mask()); }
bool overwriteSaved() { return QSettings().value("library/tag_overwrite", false).toBool(); }
bool autoSaved() { return QSettings().value("library/tag_autoreread", false).toBool(); }

void saveOptions(const Fields &f, bool overwrite, bool autoReread)
{
    f.save();
    QSettings s;
    s.setValue("library/tag_overwrite", overwrite);
    s.setValue("library/tag_autoreread", autoReread);
}

QStringList apply(Database *db, int id, const eter::FileTags &t, const Fields &f, bool overwrite)
{
    QStringList changed;
    if (!db || !id || !t.ok) return changed;
    const Item it = db->item(id);
    if (!it.id) return changed;
    QString album;
    int year = 0;
    db->itemExtra(id, &album, &year);

    QString newTitle = it.title, newArtist = it.artist, newAlbum = album;
    int newYear = year;
    const QString fTitle = QString::fromStdString(t.title).trimmed();
    const QString fArtist = QString::fromStdString(t.artist).trimmed();
    const QString fAlbum = QString::fromStdString(t.album).trimmed();
    // A fájlnévből képzett cím (címke nélküli fájl) üresnek számít.
    const QString base = QFileInfo(it.path).completeBaseName();
    const bool titleFromName = it.title.isEmpty() || it.title == base || (base.contains(QStringLiteral(" - ")) && it.title == base.section(QStringLiteral(" - "), 1).trimmed());
    if (f.title && !fTitle.isEmpty() && fTitle != it.title && (overwrite || titleFromName)) { newTitle = fTitle; changed << TR("Cím"); }
    if (f.artist && !fArtist.isEmpty() && fArtist != it.artist && (overwrite || it.artist.isEmpty())) { newArtist = fArtist; changed << TR("Előadó"); }
    if (f.album && !fAlbum.isEmpty() && fAlbum != album && (overwrite || album.isEmpty())) { newAlbum = fAlbum; changed << TR("Album"); }
    if (f.year && t.year > 0 && t.year != year && (overwrite || year == 0)) { newYear = t.year; changed << TR("Év"); }
    if (newTitle != it.title || newArtist != it.artist || newAlbum != album || newYear != year)
        db->updateItemDetails(id, it.categoryId, newTitle, newArtist, newAlbum, newYear);

    const QString fGenre = QString::fromStdString(t.genre).simplified().left(80);
    if (f.genre && !fGenre.isEmpty() && fGenre != it.genre && (overwrite || it.genre.isEmpty())) {
        db->setItemGenre({id}, fGenre);
        changed << TR("Műfaj");
    }
    const double bpm = mkey::parseBpm(QString::fromStdString(t.bpm));
    if (f.bpm && bpm > 0 && qAbs(bpm - it.bpm) > 0.05 && (overwrite || it.bpm <= 0)) {
        db->setItemFlow({id}, -1, bpm, -1);
        changed << TR("BPM");
    }
    const int key = mkey::parse(QString::fromStdString(t.key));
    if (f.key && key > 0 && key != it.musicKey && (overwrite || it.musicKey == 0)) {
        db->setItemKey({id}, key);
        changed << TR("Hangnem");
    }
    return changed;
}

} // namespace tagsync
