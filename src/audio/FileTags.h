// A hangfájl címkéinek (ID3, Vorbis, MP4 stb.) és beágyazott borítójának olvasása – csak olvasás, a fájlhoz nem nyúl.
// Az FFmpeg a címkéket egységes kulcsokkal adja (title, artist, album, date, genre, track, composer, TBPM, TKEY,
// REPLAYGAIN_TRACK_GAIN, …); a teljes lista (`all`) a fájl sorrendjében megvan, a gyakoriakat a mezők is adják.
#pragma once
#include <string>
#include <utility>
#include <vector>

namespace eter {

struct FileTags {
    bool ok = false;
    std::string error;
    std::string format;         // a konténer neve (mp3, flac, mov,mp4,… )
    std::vector<std::pair<std::string, std::string>> all;
    std::string title, artist, album, albumArtist, genre, bpm, key;
    int year = 0;               // a date / year / TDRC elejéről; 0 = nincs
    std::vector<unsigned char> cover;   // a beágyazott borító bájtjai (JPEG vagy PNG); üres = nincs
    std::string coverFormat;            // "jpeg", "png" …

    // Az első nem üres érték a megadott kulcsok közül (kis- és nagybetűre nem érzékeny); üres, ha egyik sincs.
    std::string get(std::initializer_list<const char *> keys) const;
};

// A címkék olvasása (a hangot nem dekódolja). wantCover=false: a borító bájtjait nem másolja.
bool readFileTags(const std::string &path, FileTags &out, bool wantCover = true);

} // namespace eter
