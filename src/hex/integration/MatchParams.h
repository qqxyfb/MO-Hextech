#pragma once
#include <algorithm>
#include <cerrno>
#include <cctype>
#include <cstdlib>
#include <istream>
#include <limits>
#include <string>

namespace hex {
// Lobby match parameters written by native panel controls into spawn.ini [Settings].
// Defaults match original gameplay (test mode off per Q3=B). Pure deterministic parser.
struct MatchParams {
    unsigned extraTimeCards = 0;
    unsigned buyRounds = 1;
    unsigned initialRerolls = 2;
    bool testMode = false;
    bool allowPause = false;
};

namespace detail {
inline std::string mpTrimLower(std::string s) {
    while(!s.empty() && std::isspace(static_cast<unsigned char>(s.front()))) s.erase(s.begin());
    while(!s.empty() && std::isspace(static_cast<unsigned char>(s.back()))) s.pop_back();
    std::transform(s.begin(),s.end(),s.begin(),[](unsigned char c){return char(std::tolower(c));});
    return s;
}
inline bool mpParseInt(const std::string& raw,int& out) {
    std::string s=detail::mpTrimLower(raw);
    if(s.empty()) return false;
    char* end=nullptr;
    errno=0;
    const long v=std::strtol(s.c_str(),&end,10);
    if(errno!=0 || !end || *end!='\0' || end==s.c_str() || v<std::numeric_limits<int>::min() || v>std::numeric_limits<int>::max())
        return false;
    out=static_cast<int>(v);
    return true;
}
inline bool mpParseBool(const std::string& raw,bool& out) {
    const std::string s=detail::mpTrimLower(raw);
    if(s=="1" || s=="yes" || s=="true" || s=="on") { out=true; return true; }
    if(s=="0" || s=="no" || s=="false" || s=="off") { out=false; return true; }
    return false;
}
} // namespace detail

inline MatchParams parseMatchParamsFromSpawn(std::istream& in) {
    MatchParams p;
    std::string section,line;
    while(std::getline(in,line)) {
        const auto semi=line.find(';');
        if(semi!=std::string::npos) line.erase(semi);
        std::string trimmed=detail::mpTrimLower(line);
        if(trimmed.empty()) continue;
        if(trimmed.front()=='[' && trimmed.back()==']') {
            section=trimmed.substr(1,trimmed.size()-2);
            continue;
        }
        if(section!="settings") continue;
        const auto eq=line.find('=');
        if(eq==std::string::npos) continue;
        const std::string key=detail::mpTrimLower(line.substr(0,eq));
        const std::string value=line.substr(eq+1);
        int v=0;
        if(key=="hexextratimecards") {
            if(detail::mpParseInt(value,v)) p.extraTimeCards=static_cast<unsigned>(std::clamp(v,0,9));
        } else if(key=="hexbuyrounds") {
            if(detail::mpParseInt(value,v)) p.buyRounds=static_cast<unsigned>(std::clamp(v,0,4));
        } else if(key=="hexrerollcount") {
            if(detail::mpParseInt(value,v)) p.initialRerolls=static_cast<unsigned>(std::clamp(v,0,10));
        } else if(key=="hextestmode") {
            bool b=false;
            if(detail::mpParseBool(value,b)) p.testMode=b;
        } else if(key=="hexallowpause") {
            bool b=false;
            p.allowPause=detail::mpParseBool(value,b) && b;
        }
    }
    return p;
}
} // namespace hex
