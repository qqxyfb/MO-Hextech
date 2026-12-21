#pragma once
#include <UnitTypeClass.h>
#include <map>

// Only actual runtime registrations are gated by the production license check.
namespace RegisteredTypes {
struct KeyLess {
    bool operator()(const std::string& a,const std::string& b) const { return _stricmp(a.c_str(),b.c_str())<0; }
};
using Fields=std::map<std::string,std::string,KeyLess>;
struct Design {
    TechnoTypeClass* base;
    Fields overrides;
    Fields effective;
};
inline std::map<const TechnoTypeClass*,Design> types;
inline bool contains(const TechnoTypeClass* type) {
    return !types.empty() && types.contains(type);
}
}
