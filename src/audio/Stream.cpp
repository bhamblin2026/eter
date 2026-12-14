#include "Stream.h"

#include <cctype>
#include <mutex>

namespace eter {

static std::mutex gMtx;
static StreamFactory gFactory;

bool isStreamUrl(const std::string &p)
{
    auto starts = [&](const char *s) {
        const size_t n = std::char_traits<char>::length(s);
        if (p.size() < n) return false;
        for (size_t i = 0; i < n; ++i)
            if (std::tolower(static_cast<unsigned char>(p[i])) != s[i]) return false;
        return true;
    };
    return starts("http://") || starts("https://") || starts("line:");
}

bool isLineUrl(const std::string &p)
{
    return p.size() >= 5 && std::tolower(static_cast<unsigned char>(p[0])) == 'l' && std::tolower(static_cast<unsigned char>(p[1])) == 'i'
           && std::tolower(static_cast<unsigned char>(p[2])) == 'n' && std::tolower(static_cast<unsigned char>(p[3])) == 'e' && p[4] == ':';
}

// „line:<eszköz>|2”: ugyanarra a bemenetre több hangtárelem is lehet (más címmel, hosszal); a „|szám” nem része a névnek.
std::string lineDevice(const std::string &p)
{
    if (!isLineUrl(p)) return {};
    std::string d = p.substr(5);
    const size_t bar = d.rfind('|');
    if (bar != std::string::npos && bar + 1 < d.size() && d.find_first_not_of("0123456789", bar + 1) == std::string::npos) d.resize(bar);
    return d;
}

void setStreamFactory(StreamFactory f)
{
    std::lock_guard<std::mutex> lk(gMtx);
    gFactory = std::move(f);
}

std::shared_ptr<StreamInput> openStreamInput(const std::string &url)
{
    StreamFactory f;
    {
        std::lock_guard<std::mutex> lk(gMtx);
        f = gFactory;
    }
    return f ? f(url) : nullptr;
}

} // namespace eter
