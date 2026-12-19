// Production, pods and active skills run outside every game array walk.
// Do not kill the original soldier or run InfDeathAnim for an equipment change.
static const char* foehnForm(std::string_view id,bool reverse) {
    constexpr const char* forms[][2]={{"KNIGHT","KINGS"},{"COVE","RAIL"},{"HUNTR","DEVI"},
        {"SYNC","SYNC_N"},{"CLAIR","DUPL"},{"ZORB","ZORB_N"},{"BANE","BANE_N"}};
    for(auto& pair:forms) if(id==pair[reverse]) return pair[!reverse];
    return nullptr;
}
static bool changeable(TechnoClass* t) {
    return usable(t) && t->WhatAmI()==AbstractType::Infantry && !t->Transporter &&
        !t->IsInAir() && !t->HasParachute && !t->IsBeingWarpedOut() && !t->IsMindControlled() &&
        !t->IsIronCurtained() && !t->IsImmobilized && !t->TemporalTargetingMe;
}
static TechnoClass* foehnChange(TechnoClass* t,const char* model) {
    if(!model || !changeable(t)) return t;
    auto* type=InfantryTypeClass::Find(model);
    if(!type) return t;
    auto* owner=t->Owner;
    auto* fresh=static_cast<InfantryClass*>(type->CreateObject(owner));
    if(!fresh) return t;
    const auto hp=UnitHealth::read(t);
    // Secure an actual free place first. Failure leaves the original alone.
    auto place=[&](CellStruct cell) {
        auto* ground=MapClass::Instance.TryGetCellAt(cell);
        return ground && fresh->Unlimbo(ground->GetCoordsWithBridge(),DirType::North);
    };
    if(!place(t->GetMapCoords()) && !nearby(t->GetMapCoords(),2,[&](CellStruct xy){
        return freeCell(xy,type->SpeedType,type->MovementZone) && place(xy);
    })) {
        fresh->UnInit();return t;
    }
    if(!t->Limbo()) {fresh->UnInit();return t;}
    fresh->Health=std::clamp(int(std::int64_t(type->Strength)*hp.current/std::max(1,hp.maximum)),1,type->Strength);
    fresh->EstimatedHealth=fresh->Health;
    fresh->Veterancy=t->Veterancy;
    fresh->RearmTimer=t->RearmTimer;
    fresh->ReloadTimer=t->ReloadTimer;
    fresh->EMPLockRemaining=t->EMPLockRemaining;
    fresh->Berzerk=t->Berzerk;fresh->BerzerkDurationLeft=t->BerzerkDurationLeft;
    const hex::Key old=t->UniqueID,next=fresh->UniqueID;
    auto& mods=gUnitMods[next];
    mods.foehn=gUnitMods[old].foehn;
    mods.frozenUntil=gUnitMods[old].frozenUntil;
    mods.rootedUntil=gUnitMods[old].rootedUntil;
    mods.noHeal=gUnitMods[old].noHeal;
    for(auto it=gStatuses.begin();it!=gStatuses.end();) {
        if(it->first.first!=old) {++it;continue;}
        auto entry=gStatuses.extract(it++);
        entry.key().first=next;
        gStatuses.insert(std::move(entry));
    }
    t->UnInit();
    fresh->QueueMission(Mission::Guard,false);
    fresh->MarkForRedraw();
    return fresh;
}
static std::vector<hex::Key> reverseTargets(int h,int x,int y) {
    std::vector<hex::Key> ids;
    if(!inBounds(x,y)) return ids;
    for(auto* u:InfantryClass::Array) {
        if(!changeable(u) || u->Owner!=gHouses[h] || !foehnForm(u->Type->ID,true)) continue;
        auto cell=u->GetMapCoords();
        int dx=x-cell.X,dy=y-cell.Y;
        if(4*(dx*dx+dy*dy)<=25) ids.push_back(u->UniqueID);
    }
    std::sort(ids.begin(),ids.end());
    return ids;
}
static void reverseSquad(int h,int x,int y) {
    for(auto id:reverseTargets(h,x,y)) if(auto* t=findLive(id))
        foehnChange(t,foehnForm(t->GetTechnoType()->ID,true));
}
static void foehnLanding(int h,const AlliedSeat& a,hex::Frame now) {
    const bool upgrade=a.has("HX_FC_V1P_06"),shield=a.has("HX_FC_V1R_07");
    if(!upgrade && !shield) return;
    std::vector<hex::Key> landed;
    for(auto* t:InfantryClass::Array) {
        if(!t || !t->IsAlive || t->Owner!=gHouses[h] || !t->Type || !t->Locomotor) continue;
        const std::string_view id=t->Type->ID;
        if(id!="KNIGHT" && id!="COVE") continue;
        auto& m=gUnitMods[t->UniqueID].foehn;
        if(locomotion_cast<DropPodLocomotionClass*>(t->Locomotor)) {
            if(closeTo(t,"FADROP",12)) m.pod=true;
        } else if(m.pod && changeable(t)) {
            m.pod=false;
            landed.push_back(t->UniqueID);
        }
    }
    for(auto key:landed) if(auto* u=findLive(key)) {
        if(upgrade) u=foehnChange(u,std::string_view(u->GetTechnoType()->ID)=="KNIGHT"?"HUNTR":"RAIL");
        if(shield) gUnitMods[u->UniqueID].foehn.shields.grant(hex::foehn::Landing,UnitHealth::read(u).maximum,50);
    }
}
