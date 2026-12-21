#pragma once
#include <map>
#include <string>
#include <string_view>

namespace GlobalVariables {
using Values=std::map<std::string,int,std::less<>>;
inline Values values;
inline bool validName(std::string_view name) {
    return !name.empty() && name.size()<=127 &&
        name.find_first_not_of("abcdefghijklmnopqrstuvwxyz0123456789_")==name.npos;
}
inline int value(std::string_view name) {
    auto it=values.find(name);
    return it==values.end()?0:it->second;
}
}
