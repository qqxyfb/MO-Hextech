#pragma once
#include <string>

namespace ProductionRef {
// Input is a case-normalized type reference, without an INI/Rule field suffix.
inline bool current(const std::string& value) {
    return value.starts_with("$production(") && value.size()>13 &&
        value.find(')',12)==value.size()-1 && value.find('(',12)==std::string::npos;
}
inline std::string root(const std::string& value) {
    return current(value)?value.substr(12,value.size()-13):value;
}
}
