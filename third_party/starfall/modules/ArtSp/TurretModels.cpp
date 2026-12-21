#include "TurretModels.h"
#include "../../src/ConfigText.h"
#include <UnitTypeClass.h>
#include <FileSystem.h>
#include <Unsorted.h>
#include <map>
#include <utility>

namespace ArtSp::TurretModels {
namespace {
using std::string;

void dispose(VoxelStruct& pair) {
    GameDelete(pair.HVA);GameDelete(pair.VXL);pair={};
}
bool same(const VoxelStruct& a,const VoxelStruct& b) {
    return a.VXL==b.VXL && a.HVA==b.HVA;
}
struct Part {
    string name;
    VoxelStruct original{},installed{};

    bool matches(const VoxelStruct& slot) const {return name.empty() || same(installed,slot);}
    void install(VoxelStruct& slot) {
        if(!name.empty()) original=std::exchange(slot,installed);
    }
    void restore(VoxelStruct* slot) {
        if(name.empty()) return;
        // A native art reload may already have disposed of the replacement.
        // Only displace pointers that are still installed in this live slot.
        if(slot && slot->VXL==installed.VXL) std::swap(slot->VXL,original.VXL);
        if(slot && slot->HVA==installed.HVA) std::swap(slot->HVA,original.HVA);
        dispose(original);
    }
};
struct Binding {
    string typeId;
    Part turret,barrel;
    void restore(UnitTypeClass* live) {
        if(live && typeId!=live->ID) live=nullptr;
        turret.restore(live?&live->TurretVoxel:nullptr);
        barrel.restore(live?&live->BarrelVoxel:nullptr);
    }
};
std::map<UnitTypeClass*,Binding> bindings;

string load(Part& part,bool allowNone) {
    if(part.name.empty() || (allowNone && part.name=="none")) return {};
    if(part.name=="none" || part.name.find_first_of("/\\:")!=string::npos ||
       part.name.ends_with(".vxl") || part.name.ends_with(".hva"))
        return "expected a model basename, got "+part.name;
    const auto voxelName=part.name+".vxl",hvaName=part.name+".hva";
    CCFileClass voxelFile(voxelName.c_str()),hvaFile(hvaName.c_str());
    if(!voxelFile.Exists()) return "missing "+voxelName;
    if(!hvaFile.Exists()) return "missing "+hvaName;
    auto& pair=part.installed;
    pair.VXL=GameCreate<VoxLib>(&voxelFile,false);
    if(!pair.VXL || pair.VXL->Initialized || !pair.VXL->CountHeaders ||
       pair.VXL->CountHeaders!=pair.VXL->CountTailers || !pair.VXL->HeaderData || !pair.VXL->TailerData)
        return "invalid "+voxelName;
    // HVA stores a 16-byte name, two counts, section names, then 3x4 matrices.
    struct Header {char name[16];uint32_t frames,layers;};
    Header header{};
    if(!hvaFile.Open(FileAccessMode::Read)) return "cannot open "+hvaName;
    const int bytes=hvaFile.GetFileSize();
    bool headerOk=hvaFile.Read(header);
    hvaFile.Close();
    const uint64_t namesEnd=sizeof(header)+uint64_t{16}*header.layers;
    if(!headerOk || header.layers!=pair.VXL->CountHeaders || !header.frames || bytes<0 ||
       namesEnd>static_cast<uint64_t>(bytes) || header.frames>(bytes-namesEnd)/(48ull*header.layers))
        return "invalid or mismatched "+hvaName;
    pair.HVA=GameCreate<MotLib>(&hvaFile);
    if(!pair.HVA || pair.HVA->LoadedFailed || !pair.HVA->Matrixes || pair.HVA->FrameCount<=0 ||
       pair.HVA->LayerCount!=static_cast<int>(pair.VXL->CountHeaders))
        return "invalid or mismatched "+hvaName;
    // ObjectTypeClass::LoadVoxel scales the HVA translations by the first VXL limb.
    pair.HVA->Scale(pair.VXL->leaSectionTailer(0,0)->HVAMultiplier);
    return {};
}
void invalidate(UnitTypeClass* type) {
    if(type->VoxelTurretWeaponCache.Count() || type->VoxelTurretBarrelCache.Count() || type->VoxelShadowCache.Count())
        Game::DestroyVoxelCaches();
}
bool ordinaryVoxel(UnitTypeClass* type) {
    return type->Voxel && !type->HasMultipleTurrets() && !type->IsChargeTurret &&
        !type->Gunner && !type->IsGattling && !type->NoSpawnAlt;
}
}
std::optional<std::string> modelName(UnitTypeClass* type,bool barrel) {
    if(!ordinaryVoxel(type)) return std::nullopt;
    if(!type->Turret || (!type->TurretVoxel.VXL && !type->TurretVoxel.HVA)) return "none";
    if(!type->TurretVoxel.VXL || !type->TurretVoxel.HVA) return std::nullopt;
    const auto& slot=barrel?type->BarrelVoxel:type->TurretVoxel;
    if(barrel && !slot.VXL && !slot.HVA) return "none";
    if(!slot.VXL || !slot.HVA) return std::nullopt;
    auto found=bindings.find(type);
    if(found!=bindings.end() && found->second.typeId==type->ID) {
        const auto& part=barrel?found->second.barrel:found->second.turret;
        if(!part.name.empty() && part.matches(slot)) return part.name;
    }
    return std::string(type->ImageFile[0]?type->ImageFile:type->ID)+(barrel?"BARL":"TUR");
}
void configure(UnitTypeClass* type,const string& turret,const string& barrel) {
    auto previous=bindings.find(type);
    if(previous==bindings.end() && turret.empty() && barrel.empty()) return;
    const bool supported=ordinaryVoxel(type) && type->Turret;
    if(previous!=bindings.end()) {
        auto& old=previous->second;
        if(supported && old.typeId==type->ID && old.turret.name==turret && old.barrel.name==barrel && old.turret.matches(type->TurretVoxel) &&
           old.barrel.matches(type->BarrelVoxel)) return;
        invalidate(type);
        old.restore(type);bindings.erase(previous);
    }
    if(turret.empty() && barrel.empty()) return;
    if(!supported) {
        ConfigText::configLog(string("ArtSp: [")+type->ID+"] TurretModel/BarrelModel requires a single-turret VXL vehicle");
        return;
    }
    Binding binding{type->ID,{turret},{barrel}};
    string error=load(binding.turret,false);
    if(error.empty()) error=load(binding.barrel,true);
    if(!error.empty()) {
        dispose(binding.turret.installed);dispose(binding.barrel.installed);
        ConfigText::configLog(string("ArtSp: [")+type->ID+"] "+error+"; using native turret and barrel");
        return;
    }
    invalidate(type);
    binding.turret.install(type->TurretVoxel);binding.barrel.install(type->BarrelVoxel);
    bindings.emplace(type,std::move(binding));
}
void reset() {
    if(bindings.empty()) return;
    for(auto type:UnitTypeClass::Array) {
        auto found=bindings.find(type);
        if(found==bindings.end()) continue;
        invalidate(type);
        found->second.restore(type);bindings.erase(found);
    }
    // Only the saved originals remain ours when the engine has destroyed a type.
    for(auto& [type,binding]:bindings) binding.restore(nullptr);
    bindings.clear();
}
}
