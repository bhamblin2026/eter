// A hangfájl címkéinek átvétele a hangtár elemébe (csak olvassa a fájlt; a címkét nem írja vissza).
#pragma once
#include <QString>
#include <QStringList>

class Database;
namespace eter { struct FileTags; }

namespace tagsync {

struct Fields {
    bool title = true, artist = true, album = true, year = true, genre = true, bpm = true, key = true;
    static Fields load();                   // QSettings library/tag_fields (bitmaszk), alapból mind
    void save() const;
    int mask() const;
    static Fields fromMask(int m);
};

bool overwriteSaved();                      // QSettings library/tag_overwrite
bool autoSaved();                           // QSettings library/tag_autoreread
void saveOptions(const Fields &f, bool overwrite, bool autoReread);

// A címkék átvétele az elembe. overwrite=false: csak az üres mezőket tölti (a cím akkor számít üresnek, ha a fájlnévből
// származik). Visszaadja a megváltozott mezők nevét (üres: nem változott semmi).
QStringList apply(Database *db, int itemId, const eter::FileTags &tags, const Fields &fields, bool overwrite);

} // namespace tagsync
