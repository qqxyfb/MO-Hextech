#pragma once
#include <string>
#include <optional>

class UnitTypeClass;

namespace ArtSp::TurretModels {
void configure(UnitTypeClass* type,const std::string& turret,const std::string& barrel);
std::optional<std::string> modelName(UnitTypeClass* type,bool barrel);
void reset();
}
