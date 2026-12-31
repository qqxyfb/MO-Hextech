#pragma once

// Test-only stand-in for YRpp. The isolated target includes Starfall's real
// UnitHealth.h with this directory first on its include path.
#include "hex/core/CardSession.h"
#include <vector>

using DWORD = std::uint32_t;
struct HouseClass { int ArrayIndex; };
struct TechnoTypeClass {
    const char* ID;
    int Strength;
    hex::Category category;
};
struct TechnoClass {
    inline static std::vector<TechnoClass*> Array;
    DWORD UniqueID;
    HouseClass* Owner;
    TechnoTypeClass* type;
    int Health;
    int EstimatedHealth = Health;
    bool IsAlive = true, IsOnMap = true, InLimbo = false, controlled = false;
    TechnoClass* Transporter = nullptr;
    unsigned redraws = 0;
    TechnoTypeClass* GetTechnoType() { return type; }
    void MarkForRedraw() { ++redraws; }
};
