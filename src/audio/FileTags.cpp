#include "FileTags.h"

#include <algorithm>
#include <cctype>
#include <cstring>

extern "C" {
#include <libavcodec/avcodec.h>
#include <libavformat/avformat.h>
#include <libavutil/dict.h>
}

namespace eter {

static std::string lower(std::string s)
{
    std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return s;
}

static std::string trimmed(const std::string &s)
{
    size_t a = 0, b = s.size();
    while (a < b && std::isspace(static_cast<unsigned char>(s[a]))) ++a;
    while (b > a && std::isspace(static_cast<unsigned char>(s[b - 1]))) --b;
    return s.substr(a, b - a);
}

std::string FileTags::get(std::initializer_list<const char *> keys) const
{
    for (const char *k : keys) {
        const std::string want = lower(k);
        for (const auto &kv : all)
            if (!kv.second.empty() && lower(kv.first) == want) return trimmed(kv.second);
    }
    return {};
}

static void addAll(FileTags &t, const AVDictionary *d)
{
    if (!d) return;
    const AVDictionaryEntry *e = nullptr;
    while ((e = av_dict_iterate(d, e))) {
        if (!e->key || !e->value || !*e->value) continue;
        const std::string k = e->key;
        bool dup = false;
        for (const auto &kv : t.all)
            if (lower(kv.first) == lower(k) && kv.second == e->value) dup = true;
        if (!dup) t.all.emplace_back(k, e->value);
    }
}

bool readFileTags(const std::string &path, FileTags &out, bool wantCover)
{
    out = FileTags();
    AVFormatContext *fmt = nullptr;
    const int r = avformat_open_input(&fmt, path.c_str(), nullptr, nullptr);
    if (r < 0) {
        char buf[AV_ERROR_MAX_STRING_SIZE] = {0};
        av_strerror(r, buf, sizeof buf);
        out.error = buf;
        return false;
    }
    out.format = fmt->iformat && fmt->iformat->name ? fmt->iformat->name : "";
    addAll(out, fmt->metadata);
    for (unsigned i = 0; i < fmt->nb_streams; ++i) {
        const AVStream *st = fmt->streams[i];
        if (st->disposition & AV_DISPOSITION_ATTACHED_PIC) {
            if (wantCover && out.cover.empty() && st->attached_pic.data && st->attached_pic.size > 0) {
                out.cover.assign(st->attached_pic.data, st->attached_pic.data + st->attached_pic.size);
                const AVCodecDescriptor *d = avcodec_descriptor_get(st->codecpar->codec_id);
                out.coverFormat = d && d->name ? (std::strcmp(d->name, "mjpeg") == 0 ? "jpeg" : d->name) : "";
            }
            continue;       // a borító-folyam saját címkéi (filename, mimetype) nem a számé
        }
        addAll(out, st->metadata);
    }
    avformat_close_input(&fmt);

    out.title = out.get({"title"});
    out.artist = out.get({"artist"});
    out.album = out.get({"album"});
    out.albumArtist = out.get({"album_artist", "albumartist"});
    out.genre = out.get({"genre"});
    out.bpm = out.get({"TBPM", "BPM"});
    out.key = out.get({"TKEY", "INITIALKEY", "KEY"});
    const std::string date = out.get({"date", "year", "TDRC", "TYER", "originaldate"});
    if (date.size() >= 4 && std::isdigit(static_cast<unsigned char>(date[0])) && std::isdigit(static_cast<unsigned char>(date[1])) &&
        std::isdigit(static_cast<unsigned char>(date[2])) && std::isdigit(static_cast<unsigned char>(date[3])))
        out.year = std::stoi(date.substr(0, 4));
    out.ok = true;
    return true;
}

} // namespace eter
