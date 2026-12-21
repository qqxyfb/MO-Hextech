#pragma once
#include <optional>
#include <string>
class TechnoTypeClass;

namespace ArtSp::VisibleCloak {
void reset();
void readGlobal(const std::string& visible,const std::string& opacity);
void bind(TechnoTypeClass* type,const std::optional<std::string>& visible);
}
