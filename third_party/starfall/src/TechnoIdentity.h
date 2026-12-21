#pragma once
#include <map>
#include <string>
#include <string_view>
#include <vector>

namespace TechnoIdentity {
// Folded INI identifiers, in order from the direct parent to the root.
inline std::map<std::string,std::vector<std::string>,std::less<>> ancestors;
inline bool matches(std::string_view actual,std::string_view required) {
    if(actual==required) return true;
    if(ancestors.empty()) return false;
    auto it=ancestors.find(actual);
    if(it!=ancestors.end()) for(const auto& parent:it->second) if(parent==required) return true;
    return false;
}
}
