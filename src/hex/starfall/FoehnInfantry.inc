// Production, pods and active skills run outside every game array walk.
// Do not kill the original soldier or run InfDeathAnim for an equipment change.
static const char* foehnForm(std::string_view id,bool reverse) {
    constexpr const char* forms[][2]={{"KNIGHT","KINGS"},{"COVE","RAIL"},{"HUNTR","DEVI"},
        {"SYNC","SYNC_N"},{"CLAIR","DUPL"},{"ZORB","ZORB_N"},{"BANE","BANE_N"}};
    for(auto& pair:forms) if(id==pair[reverse]) return pair[!reverse];
    return nullptr;
}
// Match the door of the delivered recruit, including secondary barracks.
static BuildingClass* foehnBarracks(HouseClass* owner,TechnoClass* recruit,hex::Key preferred=0) {
    BuildingClass* best=nullptr;
    for(auto* b:owner->Buildings) {
        if(!operational(b) || b->Deactivated || b->Type->Factory!=AbstractType::InfantryType) continue;
        if(b->UniqueID==preferred) return b;
        if(!best || (recruit?b->DistanceFrom(recruit)<best->DistanceFrom(recruit):
                     b->IsPrimaryFactory && !best->IsPrimaryFactory)) best=b;
    }
    return best;
}
static void foehnRecruits(HouseClass* owner,FoehnHouse& state,hex::Frame now) {
    if(state.recruits.empty()) return;
    auto& order=state.recruits.front();
    if(now<order.due) return;
    order.due=now+8;
    auto* door=foehnBarracks(owner,nullptr,order.factory);
    auto* type=InfantryTypeClass::Find(order.model.c_str());
    if(!door || !type) return;
    auto* copy=static_cast<InfantryClass*>(type->CreateObject(owner));
    if(!copy) return;
    // Busy doors keep their queue. Never drop the clone on a nearby cell.
    if(door->KickOutUnit(copy,CellStruct::Empty)!=KickOutResult::Succeeded) {
        copy->UnInit();return;
    }
    // Use the regular delivery and completion path, with no payment or clone recursion.
    gOrders[copy->UniqueID].observe(0,now);
    if(copy->Veterancy.Veterancy<order.rank.Veterancy) copy->Veterancy=order.rank;
    if(!copy->Destination && door->ArchiveTarget) {
        copy->SetDestination(door->ArchiveTarget,true);
        copy->QueueMission(Mission::Move,true);
    }
    state.recruits.erase(state.recruits.begin());
}
static bool changeable(TechnoClass* t) {
    return usable(t) && t->WhatAmI()==AbstractType::Infantry && !t->Transporter &&
        (!t->IsInAir() || std::string_view(t->GetTechnoType()->ID)=="ZORB_N") && !t->HasParachute && !t->IsBeingWarpedOut() && !t->IsMindControlled() &&
        !t->IsIronCurtained() && !t->IsImmobilized && !t->TemporalTargetingMe;
}
static TechnoClass* foehnChange(TechnoClass* t,const char* model) {
    if(!model || !changeable(t)) return t;
    auto* type=InfantryTypeClass::Find(model);
    if(!type) return t;
    auto* foot=static_cast<InfantryClass*>(t);
    auto* destination=foot->Destination;
    auto* rally=foot->ArchiveTarget;
    if(destination==t) destination=nullptr;
    if(rally==t) rally=nullptr;
    auto* owner=t->Owner;
    auto* fresh=static_cast<InfantryClass*>(type->CreateObject(owner));
    if(!fresh) return t;
    const auto hp=UnitHealth::read(t);
    // Secure an actual free place first. Failure leaves the original alone.
    auto place=[&](CellStruct cell) {
        auto* ground=MapClass::Instance.TryGetCellAt(cell);
        return ground && fresh->Unlimbo(ground->GetCoordsWithBridge(),DirType::North);
    };
    if(!fresh->Unlimbo(t->GetCenterCoords(),DirType::North) && !place(t->GetMapCoords()) && !nearby(t->GetMapCoords(),2,[&](CellStruct xy){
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
    if(rally) fresh->SetArchiveTarget(rally);
    if(destination || rally) {
        fresh->SetDestination(destination?destination:rally,true);
        fresh->QueueMission(Mission::Move,true);
    } else fresh->QueueMission(Mission::Guard,false);
    fresh->MarkForRedraw();
    return fresh;
}
// The skill slot is sorted by card ID, including any other acquired actives.
static void requestReverse(CellStruct cell) {
    if(!gDriver || gLocal>=gHouses.size() || gPanel.pending || !inBounds(cell.X,cell.Y)) return;
    const auto& state=gDriver->current().view(gLocal);
    unsigned slot=1;
    bool owned=false;
    for(const auto& grant:state.grants) {
        if(grant.card=="HX_F_V1P_02") owned=true;
        else if(grant.card<"HX_F_V1P_02" && !gCatalog->at(grant.card).activeSkill.empty()) ++slot;
    }
    if(!owned) return;
    hex::Intent cast{gLocal,state.lastSequence+1,hex::Operation::Activate,0,0,slot};
    cast.targetX=cell.X;cast.targetY=cell.Y;
    gPanel.pending=cast;
}
static bool reverseInfantry(TechnoClass* u,HouseClass* owner) {
    return usable(u) && u->Owner==owner && u->WhatAmI()==AbstractType::Infantry &&
        !u->Transporter && !u->HasParachute && !u->TemporalTargetingMe &&
        !u->IsMindControlled() && foehnForm(u->GetTechnoType()->ID,true);
}
static std::vector<hex::Key> reverseTargets(int h,int x,int y) {
    std::vector<hex::Key> ids;
    if(!inBounds(x,y)) return ids;
    // Use the live type after in-place conversions, as in foehnFacts. The
    // stricter replacement/landing checks only apply to the respawn fallback.
    for(auto* u:TechnoClass::Array) {
        if(!reverseInfantry(u,gHouses[h])) continue;
        const auto cell=CellClass::Coord2Cell(u->GetCoords());
        if(hex::foehn::syncRadius(int(cell.X)-x,int(cell.Y)-y)) ids.push_back(u->UniqueID);
    }
    std::sort(ids.begin(),ids.end());
    return ids;
}
// Append a dedicated support power. Keep the original forward sync and its
// Ares extension untouched. Both routes submit the same synchronized intent.
static void prepareReverseSync() {
    constexpr auto id="HXReverseSync";
    if(!gCatalog->all().count("HX_F_V1P_02") || gCatalog->at("HX_F_V1P_02").deferred) return;
    auto* type=SuperWeaponTypeClass::Find(id);
    if(!type) {
        for(auto* house:gHouses) if(house->Supers.Count!=SuperWeaponTypeClass::Array.Count) return;
        auto* ini=GameCreate<CCINIClass>();
        auto put=[&](const char* k,const char* v){ini->WriteString(id,k,v);};
        put("Name","Reverse Sync");put("Type","EMPulse");put("Action","Custom");
        put("EMPulse.PulseBall","NANOFIRE");put("Money.Amount","0");put("SW.Deferment","0");
        put("SidebarPCX","fsncicon.pcx");put("Cursor","Sync");put("NoCursor","NoCanDo");
        put("RechargeTime","1");put("Range","2.5");put("LineMultiplier","1");
        put("ShowTimer","no");put("IsPowered","no");put("SW.RequiresTarget","land");
        put("SW.FireIntoShroud","no");put("SW.RangeMaximum","384");put("SW.CreateRadarEvent","no");
        put("SW.Inhibitors","CACEAS,FAINHI,FAINHIB,RACC,COON,FAJAMM");
        put("EVA.Detected","none");put("EVA.Activated","none");put("EVA.Ready","EVA_NanofiberSyncReady");
        put("DisableableFromShell","no");put("FlashSidebarTabFrames","0");
        put("SW.AITargeting","IronCurtain");put("SW.AIRequiresTarget","land");
        put("SW.Group","1");put("EMPulse.Cannons","FANANO");
        // Use the game allocator and pass this explicitly. With MSVC /EHsc
        // a YRpp JMP_THIS constructor can pop the EH cookie instead of this.
        using ConstructType=SuperWeaponTypeClass* (__thiscall*)(void*,const char*);
        type=reinterpret_cast<ConstructType>(0x6CE5B0)(
            YRMemory::AllocateChecked(sizeof(SuperWeaponTypeClass)),id);
        type->LoadFromINI(ini);
        GameDelete(ini);
    }
    log("ReverseSync: initializing house powers");
    type->UIName=L"反向同步";
    if(auto* sync=SuperWeaponTypeClass::Find("NanofiberSyncSpecial")) {
        type->Action=sync->Action;
        type->Range=sync->Range;
        type->LineMultiplier=sync->LineMultiplier;
    }
    for(auto* house:HouseClass::Array) if(house && house->Supers.Count==type->ArrayIndex) {
        using ConstructPower=SuperClass* (__thiscall*)(void*,SuperWeaponTypeClass*,HouseClass*);
        auto* power=reinterpret_cast<ConstructPower>(0x6CAF90)(
            YRMemory::AllocateChecked(sizeof(SuperClass)),type,house);
        if(house->Supers.Count==type->ArrayIndex) house->Supers.AddItem(power);
    }
    log("ReverseSync: house powers ready");
}
static void reverseSidebar(int h,FoehnHouse& state,const AlliedSeat& cards,hex::Frame now) {
    auto* owner=gHouses[h];
    auto* type=SuperWeaponTypeClass::Find("HXReverseSync");
    if(!type) return;
    auto* sw=owner->Supers.GetItemOrDefault(type->ArrayIndex);
    if(!sw || sw->Type!=type) return;
    if(!cards.has("HX_F_V1P_02")) {
        if(state.reverseGranted && sw->IsPresent) sw->Lose();
        state.reverseGranted=false;return;
    }
    if(!sw->IsPresent) {
        if(!sw->Grant(true,false,false)) return;
        sw->SetRechargeTime(900);
        if(owner->IsCurrentPlayer()) SidebarClass::Instance.AddCameo(AbstractType::Special,type->ArrayIndex);
    }
    state.reverseGranted=true;
    if(sw->IsSuspended) sw->SetOnHold(false);
    const auto& cd=gDriver->current().view(hex::House(h)).skillReady;
    auto it=cd.find("HX_F_V1P_02");
    int left=it==cd.end()?0:std::max(0,int(it->second-now));
    if(sw->IsReady!=(left==0)) {
        sw->SetCharge(left?0:100);sw->SetReadiness(!left);
        if(owner->IsCurrentPlayer()) SidebarClass::Instance.RepaintSidebar(1);
    }
    if(sw->RechargeTimer.GetTimeLeft()!=left) sw->RechargeTimer.Start(left);
}
static void reverseSquad(int h,int x,int y) {
    auto ids=reverseTargets(h,x,y);
    if(!ids.empty()) if(auto* cell=MapClass::Instance.TryGetCellAt(CellStruct{short(x),short(y)}))
        if(auto* fx=AnimTypeClass::Find("NANOFIRE")) GameCreate<AnimClass>(fx,cell->GetCoordsWithBridge());
    int converted=0;
    for(auto id:ids) if(auto* t=findLive(id)) {
        const auto pos=t->GetCenterCoords();
        auto* model=foehnForm(t->GetTechnoType()->ID,true);
        auto* type=model?InfantryTypeClass::Find(model):nullptr;
        if(!type) continue;
        if(!Research::Detail::Runtime::transformUnit(t,type) && foehnChange(t,model)==t) continue;
        ++converted;
        if(auto* fx=AnimTypeClass::Find("NANOANIM")) GameCreate<AnimClass>(fx,pos);
    }
    log("ReverseSync converted="+std::to_string(converted));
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
        if(upgrade) {
            auto point=u->GetCenterCoords();
            auto* replacement=foehnChange(u,std::string_view(u->GetTechnoType()->ID)=="KNIGHT"?"HUNTR":"RAIL");
            if(replacement==u) {
                gUnitMods[key].foehn.pod=true;
                u->Scatter(point,true,true);
                continue;
            }
            u=replacement;
            // Free the landing zone for the next native three-pod wave.
            u->Scatter(point,true,true);
        }
        if(shield) gUnitMods[u->UniqueID].foehn.shields.grant(hex::foehn::Landing,UnitHealth::read(u).maximum,50);
    }
}
