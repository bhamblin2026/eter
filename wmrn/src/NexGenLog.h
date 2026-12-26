#pragma once
#include <optional>
#include <string_view>
namespace wmrn {
enum class Kind { Song, Cut, Rotator };
enum class Profile { NaturalLog, NaturalMusic };
struct LogRef { Kind kind; int number; int cut; };
// Interchange only. Do not infer a cut from an Eter version.
constexpr std::optional<LogRef> parseLog(std::string_view event, std::string_view key, Profile profile) {
    auto digits=[](std::string_view s){
        int n=0;
        for(char c:s){if(c<'0'||c>'9')return -1; n=n*10+c-'0';}
        return n;
    };
    if(key.size()!=6 && key.size()!=10)return {};
    int n=digits(key.substr(0,6));
    if(n<=0)return {};
    if(event=="03" && key.size()==6 && profile==Profile::NaturalMusic)
        return LogRef{Kind::Song,n,-1};
    if(event!="04" || key.size()!=10 || key[6]!='-')return {};
    int c=digits(key.substr(7));
    if(c<0 || (profile==Profile::NaturalLog && c>150))return {};
    if(!c && profile!=Profile::NaturalLog)return {};
    return LogRef{c?Kind::Cut:Kind::Rotator,n,c};
}
}
