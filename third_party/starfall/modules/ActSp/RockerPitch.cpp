#include "RockerPitch.h"
#include "../../src/ConfigText.h"
#include "../../src/PassiveRules.h"
#include <UnitClass.h>
#include <WeaponTypeClass.h>
#include <Unsorted.h>
#include <charconv>
#include <cmath>
#include <numbers>
#include <unordered_map>

namespace ActSp::RockerPitch {
namespace {
constexpr unsigned recoveryFrames=10;
struct Kick { unsigned start; Recoil recoil; };
struct Settings {float angle,travel;};
std::unordered_map<WeaponTypeClass*,Settings> settings;
std::unordered_map<unsigned,Kick> kicks;
}
void reset() {
    settings.clear();
    kicks.clear();
}
void bind(WeaponTypeClass* weapon,const std::string& value,const std::string& travel) {
    settings.erase(weapon);
    auto parse=[&](const std::string& text,const char* key,float maximum) {
        if(text.empty()) return 0.f;
        float number=0;
        const auto end=text.data()+text.size();
        auto result=std::from_chars(text.data(),end,number);
        if(result.ec!=std::errc{} || result.ptr!=end || !std::isfinite(number) || number<0 || number>maximum) {
            ConfigText::configLog(std::string("[")+weapon->ID+"] "+key+"="+text+" (expected 0.."+std::to_string(int(maximum))+")");
            return 0.f;
        }
        return number;
    };
    float pitch=parse(value,"RockerPitch",1);
    float distance=parse(travel,"RockerPitch.TurretTravel",256);
    if(pitch || distance) settings[weapon]={std::min(pitch,0.5f)*(std::numbers::pi_v<float>/2),distance};
}
void readRules() {
    reset();
    for(auto weapon:WeaponTypeClass::Array) {
        auto value=PassiveRules::read(weapon->ID,"RockerPitch");
        auto travel=PassiveRules::read(weapon->ID,"RockerPitch.TurretTravel");
        if(!value.empty() || !travel.empty()) RockerPitch::bind(weapon,value,travel);
    }
}
void onShot(TechnoClass* firer,WeaponTypeClass* weapon,AbstractClass* target) {
    if(settings.empty() || !firer || firer->WhatAmI()!=AbstractType::Unit) return;
    auto it=settings.find(weapon);
    if(it==settings.end() || !static_cast<UnitClass*>(firer)->Type->Voxel) return;
    const auto angle=it->second.angle;
    const auto travel=it->second.travel && firer->HasTurret()?it->second.travel:0.f;
    if(!angle && !travel) return;
    // Freeze the shot direction in map space. During recovery neither turret
    // tracking nor target movement should swing the kick around the hull.
    double x=0,y=0;
    if(target && target!=firer) {
        const auto from=firer->GetCenterCoords(),to=target->GetCenterCoords();
        x=double(to.X)-from.X;y=double(to.Y)-from.Y;
    }
    if(double length=std::hypot(x,y);length>0) {
        x/=length;y/=length;
    } else {
        const auto heading=(firer->HasTurret()?firer->SecondaryFacing:firer->PrimaryFacing).Current().GetRadian<65536>();
        x=std::cos(heading);y=-std::sin(heading);
    }
    kicks[firer->UniqueID]={unsigned(Unsorted::CurrentFrame),{angle,travel,x,y}};
    firer->MarkForRedraw();
}
void expire() {
    if(kicks.empty()) return;
    std::erase_if(kicks,[](const auto& entry) {
        return unsigned(Unsorted::CurrentFrame)-entry.second.start>=recoveryFrames;
    });
}
Recoil current(UnitClass* vehicle) {
    if(kicks.empty()) return {};
    auto it=kicks.find(vehicle->UniqueID);
    if(it==kicks.end()) return {};
    auto age=unsigned(Unsorted::CurrentFrame)-it->second.start;
    if(age>=recoveryFrames) return {};
    float t=float(age)/recoveryFrames;
    auto result=it->second.recoil;
    const float scale=1-t*t*(3-2*t);
    result.angle*=scale;
    result.travel*=scale;
    if(result.travel && !vehicle->HasTurret()) result.travel=0;
    return result;
}
}
