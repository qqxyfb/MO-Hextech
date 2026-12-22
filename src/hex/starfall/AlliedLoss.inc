struct AlliedSpawn {
    int seat;
    CellStruct cell;
    hex::Id model;
    bool veteran,elite,boost;
};
struct RecallField {int seat; CellStruct cell; hex::Frame until;};
static std::vector<AlliedSpawn> pendingAllied;
static std::vector<RecallField> recalls;
static void alliedLoss(TechnoClass* u,int seat) {
    const auto& a=alliedSeats[seat];
    const std::string_view id=u->GetTechnoType()->ID;
    const auto cell=u->GetMapCoords();
    if(!inBounds(cell.X,cell.Y)) return;
    if(u->WhatAmI()!=AbstractType::Building && !u->IsInAir()) {
        unsigned spread=0;
        for(const auto& field:gCryoFields) {
            int h=field.shot.seat;
            if(alliedSeats[h].has("HX_PA_CRYO_20") && field.contains(gDriver->current().frame(),cell.X,cell.Y,
               opponents(gHouses[h],u->Owner),true)) spread|=1u<<h;
        }
        for(unsigned h=0;h<gHouses.size();++h) if(spread&(1u<<h))
            gCryoFields.emplace_back(hex::runtime::CryoShot{hex::House(h),gCatalog->at("HX_PA_CRYO_20").cryo},
                cell.X,cell.Y,gDriver->current().frame());
    }
    if(id=="GACPIL" && a.has("HX_EU_DEF_02"))
        pendingAllied.push_back({seat,cell,"GAPILL",false,false,false});
    if(id=="JUMPJET") {
        bool ace=a.has("HX_A_AIR_21"),elite=ace || a.has("HX_A_AIR_11");
        if(elite || (a.has("HX_A_AIR_03") && ScenarioClass::Instance->Random.RandomRanged(0,1)))
            pendingAllied.push_back({seat,cell,ace?"GGI":"E1",u->Veterancy.IsVeteran(),elite || u->Veterancy.IsElite(),a.has("HX_A_AIR_11")});
    }
    if(u->WhatAmI()!=AbstractType::Unit) return;
    if(a.has("HX_A_CHR_14")) {
        RecallField field{seat,cell,gDriver->current().frame()+225};
        log("recall field seat="+std::to_string(seat)+" id="+std::to_string(u->UniqueID));
        recalls.push_back(std::move(field));
    }
    auto* carrier=static_cast<FootClass*>(u);
    const bool open=u->GetTechnoType()->OpenTopped || assaultTransport(u);
    int extra=0;
    if(isIFV(id)) extra=a.has("HX_A_IFV_20")?100:(a.has("HX_A_IFV_01")?35:0)+(a.has("HX_A_IFV_10")?25:0);
    if(id=="DRIL" && a.has("HX_E_STL_12")) extra=100;
    if(id=="BFRT" && (a.has("HX_PA_ARM_01") || a.has("HX_PA_ARM_20"))) extra=100;
    if((hex::soviet::apc(id) && a.has("HX_S_APC_02")) ||
       (id=="CNTR" && a.has("HX_CN_CENT_01")) ||
       ((id=="ARMA" || id=="ARMAW") && a.has("HX_CN_ARMOR_01")) ||
       (id=="APOC" && a.has("HX_LC_CATA_02"))) extra=100;
    if(!extra) return;
    // Native survivor rolls still apply to riders we leave on board.
    int native=(id=="TENGU"?70:50)+(u->Veterancy.IsElite()?(id=="TENGU"?20:30):u->Veterancy.IsVeteran()?(id=="TENGU"?10:15):0);
    for(int n=u->Passengers.NumPassengers;n>0;--n) {
        auto* p=u->Passengers.FirstPassenger;
        if(!p || p->Transporter!=carrier) break;
        if(extra<100-native && !hex::runtime::passengerRescue(native,extra,ScenarioClass::Instance->Random.RandomRanged(1,100-native))) break;
        carrier->RemovePassenger(p);
        p->NextObject=nullptr;
        if(open) {carrier->ExitedOpenTopped(p);LogicClass::Instance.RemoveObject(p);}
        p->Transporter=nullptr;
        if(nearby(cell,8,[&](CellStruct pos) {
            auto* type=p->GetTechnoType();
            if(!freeCell(pos,type->SpeedType,type->MovementZone)) return false;
            return p->Unlimbo(MapClass::Instance.TryGetCellAt(pos)->GetCoordsWithBridge(),DirType::North);
        })) {p->QueueMission(Mission::Guard,false);continue;}
        carrier->EnterAsPassenger(p);p->Transporter=carrier;
        if(open) carrier->EnteredOpenTopped(p);
        break;
    }
}
static void processAllied(hex::Frame now) {
    auto pending=std::move(pendingAllied);
    pendingAllied.clear();
    for(auto& drop:pending) {
        auto* type=TechnoTypeClass::Find(drop.model.c_str());
        auto* cell=MapClass::Instance.TryGetCellAt(drop.cell);
        if(!type || !cell) continue;
        auto* u=static_cast<TechnoClass*>(type->CreateObject(gHouses[drop.seat]));
        if(!u) continue;
        auto point=cell->GetCoordsWithBridge();
        if(drop.model=="DESOR") {
            // Same ground placement as surviving passengers, never a parachute.
            if(!nearby(drop.cell,8,[&](CellStruct pos) {
                if(pos==drop.cell || !freeCell(pos,type->SpeedType,type->MovementZone)) return false;
                return u->Unlimbo(MapClass::Instance.TryGetCellAt(pos)->GetCoordsWithBridge(),DirType::North);
            })) {u->UnInit();continue;}
            u->QueueMission(Mission::Guard,false);
            u->Scatter(point,true,true);
        } else if(drop.model=="GAPILL") {
            if(!u->Unlimbo(point,DirType::North)) {u->UnInit();continue;}
        } else {
            point.Z+=512;
            if(!u->SpawnParachuted(point)) {
                u->UnInit();
                u=nullptr;
                nearby(drop.cell,8,[&](CellStruct pos) {
                    if(!freeCell(pos,type->SpeedType,type->MovementZone)) return false;
                    auto* candidate=static_cast<TechnoClass*>(type->CreateObject(gHouses[drop.seat]));
                    if(!candidate) return false;
                    if(!candidate->Unlimbo(MapClass::Instance.TryGetCellAt(pos)->GetCoordsWithBridge(),DirType::North)) {
                        candidate->UnInit();return false;
                    }
                    u=candidate;
                    return true;
                });
                if(!u) {log("ejection failed "+drop.model);continue;}
            }
            cardFlash(u->GetMapCoords(),"VETERAN");
        }
        if(drop.elite) u->Veterancy.SetElite();
        else if(drop.veteran) u->Veterancy.SetVeteran();
        if(drop.boost) gUnitMods[u->UniqueID].landingBoost=true;
    }
    for(auto it=recalls.begin();it!=recalls.end();) {
        bool used=now>=it->until;
        auto* owner=gHouses[it->seat];
        if(!used) for(auto* t:TechnoClass::Array) {
            if(!usable(t) || t->WhatAmI()==AbstractType::Building || !around(it->cell,t->GetMapCoords(),2)) continue;
            const auto hp=UnitHealth::read(t);
            const auto state=gUnitMods.find(t->UniqueID);
            const bool locked=state!=gUnitMods.end() && (state->second.frozenUntil>now ||
                state->second.rootedUntil>now || state->second.glacialEnd>now || state->second.domeUntil>now);
            if(!locked && !t->MindControlledBy && !t->EMPLockRemaining && hp.current>=hp.maximum) continue;
            auto* original=t->MindControlledBy && t->OriginallyOwnedByHouse?t->OriginallyOwnedByHouse:t->Owner;
            if(original!=owner && !owner->IsAlliedWith(original)) continue;
            if(t->MindControlledBy && t->MindControlledBy->CaptureManager)
                t->MindControlledBy->CaptureManager->FreeUnit(t);
            if(t->EMPLockRemaining) {t->EMPLockRemaining=0;if(t->Deactivated) t->Reactivate();}
            if(locked) {
                auto& m=state->second;
                m.frozenUntil=m.rootedUntil=m.glacialEnd=m.domeUntil=0;
            }
            healBy(t,std::max(1,hp.maximum/4));
            cardFlash(it->cell,"BCKWRP");
            cardFlash(t->GetMapCoords(),"BCKWRPFX",32);
            log("recall consumed target="+std::to_string(t->UniqueID));
            used=true;break;
        }
        if(used) it=recalls.erase(it);else ++it;
    }
}
