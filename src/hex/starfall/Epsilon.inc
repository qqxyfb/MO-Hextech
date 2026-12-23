// Epsilon effects share the same seat cache, health pool and native callbacks
// as the other three factions. Do not consult the local player for simulation.
static const hex::Params& ep(const char* card) {return gCatalog->at(card).base;}
static std::string_view epModel(TechnoClass* u) {
    return u && u->GetTechnoType()?std::string_view(u->GetTechnoType()->ID):std::string_view{};
}
static int epDistance(CellStruct a,CellStruct b) {int x=a.X-b.X,y=a.Y-b.Y;return x*x+y*y;}
static bool epGround(TechnoClass* u) {
    return !u->IsInAir() && (u->WhatAmI()==AbstractType::Infantry || u->WhatAmI()==AbstractType::Unit);
}
static bool epOrdinary(TechnoClass* u) {
    return epGround(u) && !hex::runtime::hero(epModel(u)) && !hex::runtime::epic(epModel(u)) &&
        !u->GetTechnoType()->Naval && !hex::runtime::logistics(epModel(u),false);
}
static bool epCombat(TechnoClass* u) {
    return epGround(u) && u->IsArmed() && !hex::runtime::logistics(epModel(u),false);
}
static bool epBeast(std::string_view id) {return id=="BRUTE" || id=="SAVG";}
static bool epCloaked(TechnoClass* u) {
    return u->CloakState==CloakState::Cloaked || u->CloakState==CloakState::Cloaking;
}
static void epHeal(TechnoClass* u,int percent,int cap=100) {
    auto hp=UnitHealth::read(u);
    healBy(u,std::min(hp.maximum*percent/100,hp.maximum*cap/100-hp.current));
}
static void epShield(TechnoClass* u,hex::epsilon::Layer layer,int percent,hex::Frame duration=0,int count=5) {
    auto& shields=gUnitMods[u->UniqueID].epsilon.shields;
    const auto now=gDriver->current().frame();
    shields.expire(now);
    shields.grant(layer,UnitHealth::read(u).maximum*percent/100,duration?now+duration:0,count);
}
static bool epsilonGrindBlocked(TechnoClass* u,TechnoClass* dest) {
    return dest && epModel(dest)=="YAGRND" && dest->Owner==u->Owner && !u->IsMindControlled() &&
        !u->MindControlledByHouse && !u->MindControlledByAUnit;
}
static void epRage(TechnoClass* u,bool half,bool native=false) {
    auto& m=gUnitMods[u->UniqueID].epsilon;
    const auto now=gDriver->current().frame();
    const bool resonance=alliedFor(u->Owner).has("HX_E_MIND_08");
    const int duration=(resonance?ep("HX_E_MIND_08").v2:900)/(half?2:1);
    if(native) m.grounded=now+900;
    m.rage=std::max(m.rage,now+duration);
    if(!native) cardFlash(u->GetMapCoords(),"MADNESS",duration);
    if(resonance && (!native || u->IsMindControlled() || epBeast(epModel(u))))
        epShield(u,hex::epsilon::Rage,ep("HX_E_MIND_08").v1,ep("HX_E_MIND_08").v2);
}
static void epBlast(int h,CellStruct cell,hex::Key source,const char* wh,int damage) {
    epsilonWorld.blasts.push_back({h,cell,source,wh,damage});
}
static void epWaveFx(TechnoClass* origin,CellStruct cell,WeaponTypeClass* gun) {
    if(!gun) return;
    CoordStruct point{};
    if(origin && usable(origin)) point=origin->GetCenterCoords();
    else if(auto* ground=MapClass::Instance.TryGetCellAt(cell)) point=ground->GetCoordsWithBridge();
    else return;
    for(auto* anim:gun->Anim) if(anim) GameCreate<AnimClass>(anim,point);
    for(auto sound:gun->Report)
        if(sound>=0 && sound<VocClass::Array.Count) VocClass::PlayAt(sound,point);
}
static void epWave(TechnoClass* u,CellStruct center,bool death) {
    auto& a=alliedFor(u->Owner);
    const int h=seatOf(u->Owner);
    if(h<0) return;
    const bool echo=a.has("HX_E_MIND_03"),stun=a.has("HX_E_MIND_06");
    if(!echo && (!stun || death)) return;
    auto* gun=WeaponTypeClass::Find("PsiWave");
    if(!gun || !gun->Warhead) return;
    // Snapshot all origins and locations before the first pulse can kill another controller.
    struct WaveCenter { TechnoClass* origin; CellStruct cell; };
    std::vector<WaveCenter> centers{{nullptr,center}};
    if(echo && u->CaptureManager) for(auto* node:u->CaptureManager->ControlNodes)
        if(node && usable(node->Unit)) centers.push_back({node->Unit,node->Unit->GetMapCoords()});
    for(size_t i=0;i<centers.size();++i) {
        const auto cell=centers[i].cell;
        if(stun) for(auto* v:UnitClass::Array)
            if(usable(v) && opponents(gHouses[h],v->Owner) && epDistance(cell,v->GetMapCoords())<=gun->Warhead->CellSpread*gun->Warhead->CellSpread)
                sovietEMP(v,ep("HX_E_MIND_06").v1);
        if(!death && !i) continue; // Already delivered with the native deploy weapon.
        const int damage=i?gun->Damage*ep("HX_E_MIND_03").v1/100:gun->Damage;
        if(auto* ground=MapClass::Instance.TryGetCellAt(cell)) {
            const auto point=ground->GetCoordsWithBridge();
            MapClass::DamageArea(point,damage,nullptr,gun->Warhead,false,gHouses[h]);
            if(auto* anim=MapClass::SelectDamageAnimation(damage,gun->Warhead,ground->LandType,point))
                GameCreate<AnimClass>(anim,point);
        }
        epWaveFx(centers[i].origin,cell,gun);
    }
}
static void epsilonCloneExit(BuildingClass* b,TechnoClass* u) {
    if(epModel(b)!="NACLON" || !u || u->WhatAmI()!=AbstractType::Infantry) return;
    auto& m=gUnitMods[u->UniqueID].epsilon;
    if(m.clone) return;
    // Yurix is a hero and is not cloned by the vat under normal rules. The
    // hero-cloning card creates paid copies through epsilonWorld.copies only.
    if(epModel(u)=="YURIX" && !m.copy) {
        m.clone=true;m.expire=gDriver->current().frame();return;
    }
    m.clone=true;
    const auto& a=alliedFor(b->Owner);
    if(a.has("HX_E_GENE_08")) epShield(u,hex::epsilon::Clone,ep("HX_E_GENE_08").v1);
    if(a.has("HX_E_GENE_09")) {
        // KineticBarrierWH has CellSpread=3; direct damage keeps its native
        // AttachEffect on the exiting infantry without affecting nearby units.
        if(auto* wh=WarheadTypeClass::Find("KineticBarrierWH")) {
            int damage=1;
            u->ReceiveDamage(&damage,0,wh,nullptr,false,false,b->Owner);
        }
    }
}
#include "EpsilonNative.inc"
#include "EpsilonCombat.inc"
#include "EpsilonPowers.inc"
#include "EpsilonEvents.inc"
#include "EpsilonUnits.inc"
