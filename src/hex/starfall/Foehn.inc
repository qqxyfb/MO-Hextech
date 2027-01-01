static bool freeCell(CellStruct,SpeedType,MovementZone);
template<class Accept> static bool nearby(CellStruct,int,Accept);
static bool foehnCombat(TechnoClass* u) {
    return u->WhatAmI()!=AbstractType::Building && u->IsArmed() &&
        std::string_view(u->GetTechnoType()->ID)!="NMIN";
}
#include "FoehnWeapons.inc"
static int foehnRange(const TechnoClass* u,std::string_view id,int range,const AlliedSeat& a,
                      const WeaponTypeClass* weapon=nullptr,int air=-1) {
    if(id=="FASWPR" && a.has("HX_FL_V1C_06")) {
        const auto& sweep=foehnHouses[seatOf(u->Owner)].sweep;
        if(auto it=sweep.find(u->UniqueID);it!=sweep.end() && it->second.range)
            return 768+(a.has("HX_F_V1C_15") && goldRange(u,id,range)?256:0);
    }
    if(id=="TARCHIA" && a.has("HX_FC_V1P_11")) {
        if(!range) return 1;
        if(guideTarget(u,u->Target))
            return std::max(0,256*256-range);
    }
    if(id=="COVE" && a.has("HX_F_V1C_03"))
        return 384+(a.has("HX_F_V1R_18")?512:0);
    if((id=="SHRAY" && a.has("HX_FH_V1C_07")) || (id=="CONF" && a.has("HX_FH_V1C_09"))) return 384;
    // Range queries can precede Target assignment. Resolve the actual mount
    // from the unmodified range (including elite/map overrides).
    auto mount=[&](int slot) {
        if(!range) return true;
        auto* gun=u->GetTechnoType()->GetWeapon(slot,u->Veterancy.IsElite()).WeaponType;
        return gun && (weapon?gun==weapon:gun->Range==range);
    };
    const int gold=a.has("HX_F_V1C_15") && goldRange(u,id,weapon?weapon->Range:range)?256:0;
    if(id=="KNIGHT" && u->Transporter && u->Transporter->Owner==u->Owner && a.has("HX_F_V1R_03") && u->Transporter->GetTechnoType() &&
       std::string_view(u->Transporter->GetTechnoType()->ID)=="JACKAL") return 0;
    if(id=="KNIGHT" && a.has("HX_F_V1C_02") && (air<0?mount(1):air==1)) return 512;
    if(id=="HURR" && a.has("HX_FC_V1C_06") && mount(0)) return 512;
    if(id=="BANE" || id=="BANE_N") {
        // BANE uses slot 0 for aircraft AND armor, slot 1 for infantry.
        // InRange supplies an explicit target. Pursuit queries can precede it.
        const bool primary=mount(0);
        const bool airborne=air>=0?air!=0:primary && u->Target && u->Target->IsInAir();
        const bool aa=id=="BANE" && primary && a.has("HX_FL_V1C_03");
        if(airborne) return gold+(aa?512:0);
        if(a.has("HX_FL_V1R_03") && (primary || (id=="BANE" && mount(1)))) {
            auto it=gUnitMods.find(u->UniqueID);
            if(!range || (it!=gUnitMods.end() && it->second.foehn.together)) return gold+512;
        }
        if(aa && air<0 && !u->Target) return gold+512;
    }
    if((id=="KINGS" || id=="COVE") && a.has("HX_F_V1R_18")) return gold+512;
    return gold;
}
#include "FoehnEvents.inc"
#include "FoehnInfantry.inc"
#include "FoehnSupport.inc"
// One CellClass refresh cannot invalidate the engine's zone connections.
// Mirror Ares' two map updates once per changed set, including card removal.
static void refreshGateCells(HouseClass* owner,FoehnHouse& state,bool open) {
    auto& previous=state.openGates;
    open=open && owner->FirestormActive;
    if(!open && previous.empty()) return;
    auto& map=MapClass::Instance;
    std::vector<CellStruct> current;
    if(open) for(auto* b:owner->Buildings) {
        if(!operational(b) || std::string_view(b->Type->ID)!="FABTRC") continue;
        current.push_back(b->GetMapCoords());
    }
    // Other obstacles can legitimately leave a refreshed cell impassable.
    // Never rebuild the entire map each frame for such a cell.
    if(current==previous) return;
    DynamicVectorClass<CellStruct> changed;
    for(auto pos:previous) changed.AddItem(pos);
    for(auto pos:current) changed.AddUnique(pos);
    previous=std::move(current);
    for(auto pos:changed) if(auto* cell=map.TryGetCellAt(pos))
        reinterpret_cast<void(__thiscall*)(CellClass*)>(0x483C80)(cell);
    map.Update_Pathfinding_1();
    map.Update_Pathfinding_2(changed);
}
// 静滞场动画置 IsInert 屏蔽 Ares 自动武器伤害，由 stasisZones 按 5 秒/1.5 格/仅敌方步兵结算。
static void foehnStasisField(HouseClass* owner,CellStruct base) {
    static constexpr const char* anims[]={"STUNN1","STUNN2","STUNN3"};
    static constexpr int offsets[5][2]={{0,0},{1,0},{-1,0},{0,1},{0,-1}};
    for(int i=0;i<5;++i) {
        auto* cell=MapClass::Instance.TryGetCellAt(CellStruct{short(base.X+offsets[i][0]),short(base.Y+offsets[i][1])});
        if(!cell) continue;
        auto* type=AnimTypeClass::Find(anims[i%3]);
        if(!type) continue;
        if(auto* anim=GameCreate<AnimClass>(type,cell->GetCoordsWithBridge())) {
            anim->Owner=owner;
            anim->IsInert=true;
        }
    }
    if(auto* center=MapClass::Instance.TryGetCellAt(base)) {
        const auto pos=center->GetCoordsWithBridge();
        if(auto* gun=WeaponTypeClass::Find("BuzzardMinesStun"))
            for(auto snd:gun->Report) if(snd>=0 && snd<VocClass::Array.Count) {
                VocClass::PlayAt(snd,pos);
                break;
            }
    }
    const int h=seatOf(owner);
    if(h>=0 && h<8 && gDriver)
        foehnHouses[h].stasisZones.push_back({base,gDriver->current().frame()+5*hex::TicksPerSecond});
}
// 焚风解锁的盟军/苏军军犬与三英雄：沿用原生英雄许可方式，按席位授予工厂路由与侧栏图标。
static void foehnLicenses(int h) {
    if(h<0 || h>=int(gHouses.size())) return;
    auto* owner=gHouses[h];
    if(!owner || !owner->Type || owner->Type->SideIndex!=3) return;
    auto& st=foehnHouses[h];
    int bits=0,bit=1;
    for(auto* id:{"ADOG","DOG","YUNRU","RHAD","TANY"}) {
        auto* type=gameCards.licenseModel(id);
        if(type && cardLicense(h,type)) {
            bits|=bit;
            if(!(st.licenses&bit)) {
                if(auto* factory=BuildingTypeClass::Find("FABARR"))
                    type->OwnerFlags|=factory->OwnerFlags;
                if(owner->IsCurrentPlayer()) {
                    const auto kind=type->WhatAmI();
                    const int index=kind==AbstractType::UnitType?UnitTypeClass::Array.FindItemIndex(static_cast<UnitTypeClass*>(type)):
                        InfantryTypeClass::Array.FindItemIndex(static_cast<InfantryTypeClass*>(type));
                    if(index>=0 && SidebarClass::Instance.AddCameo(kind,index)) SidebarClass::Instance.RepaintSidebar(1);
                }
            }
        }
        bit<<=1;
    }
    if(bits!=st.licenses) {st.licenses=bits;owner->RecheckTechTree=true;}
}
// Let Ares render SPINLOOP with its custom palette, translucency and
// ping-pong timing. Create on synchronized endpoint changes, never in Draw.
static void updateRouteGas(FoehnHouse& state,HouseClass* owner,bool changed,hex::Frame now) {
    if(!changed && (state.routeAnims.empty() || now%300)) return;
    if(!state.routeAnims.empty()) {
        std::vector<AnimClass*> retired;
        for(auto* fx:AnimClass::Array) if(fx && state.routeAnims.count(fx->UniqueID)) {
            if(changed) retired.push_back(fx);
            else fx->RemainingIterations=255;
        }
        for(auto* fx:retired) fx->UnInit();
    }
    if(!changed) return;
    state.routeAnims.clear();
    if(!state.route) return;
    auto* gas=AnimTypeClass::Find("SPINLOOP");
    if(!gas) return;
    hex::foehn::routeGas(state.start.X,state.start.Y,state.finish.X,state.finish.Y,[&](int x,int y){
        auto* cell=MapClass::Instance.TryGetCellAt(CellStruct{short(x),short(y)});
        if(cell) if(auto* fx=GameCreate<AnimClass>(gas,cell->GetCoordsWithBridge(),0,255)) {
            fx->Owner=owner;
            state.routeAnims.insert(fx->UniqueID);
        }
    });
}
static void foehnTick(hex::Frame now) {
    resolveCutterLocks(now);
    for(int h=0;h<int(gHouses.size());++h) {
        resolveTempest(h,foehnHouses[h].tempest,now);
        trackZephyrDelivery(h,foehnHouses[h],now);
        auto* owner=gHouses[h];
        if(!owner->Type || owner->Type->SideIndex!=3) continue;
        auto& state=foehnHouses[h];
        const auto& cards=alliedSeats[h];
        foehnLicenses(h);
        if(cards.has("HX_FL_V1P_09")) {
            std::vector<hex::Key> captured;
            for(auto* u:UnitClass::Array) if(usable(u) && u->OriginallyOwnedByHouse==owner && u->MindControlledBy &&
               std::string_view(u->Type->ID)=="PROME") captured.push_back(u->UniqueID);
            for(auto key:captured) if(auto* t=findLive(key); t && t->MindControlledBy && t->MindControlledBy->CaptureManager)
                t->MindControlledBy->CaptureManager->FreeUnit(t);
        }
        if(!cards.has("HX_FH_V1C_06")) {
            state.diverDue=false;state.diverReserved=0;
        }
        if(state.diverReserved) {
            bool exists=false;
            for(auto* u:UnitClass::Array) if(u && u->Owner==owner && u->IsAlive &&
                u->UniqueID==state.diverReserved) {exists=true;break;}
            if(!exists) state.diverReserved=0;
        }
        if(cards.has("HX_FL_V1R_02")) repairCloud(owner,now);
        foehnEvents(h,state,cards,now);
        refreshGateCells(owner,state,cards.has("HX_F_V1R_17"));
        foehnLanding(h,cards,now);
        foehnRecruits(owner,state,now);
        foehnTracker(h,state,cards,now);
        if(cards.has("HX_F_V1P_09")) foehnGroundFire(owner,now);
        reverseSidebar(h,state,cards,now);
        if(cards.has("HX_FC_V1P_11") || state.beaconGranted) {
            if(auto* type=SuperWeaponTypeClass::Find("ZephyrBeaconSpecial")) {
                auto* power=owner->Supers.GetItemOrDefault(type->ArrayIndex);
                if(power && cards.has("HX_FC_V1P_11") && !power->IsPresent && power->Grant(true,false,false)) {
                    if(owner->IsCurrentPlayer()) SidebarClass::Instance.AddCameo(AbstractType::Special,type->ArrayIndex);
                    if(!state.beaconGranted) {power->SetCharge(100);power->SetReadiness(true);}
                    else {power->SetCharge(0);power->SetReadiness(false);power->RechargeTimer.Start(4950);}
                    if(owner->IsCurrentPlayer()) SidebarClass::Instance.RepaintSidebar(1);
                    state.beaconGranted=true;
                }
                if(power && state.beaconGranted && !cards.has("HX_FC_V1P_11")) {
                    power->Lose();state.beaconGranted=false;
                }
            }
        }
        state.moving.clear();
        state.stationary.clear();
        if(cards.has("HX_FC_V1R_08")) for(auto* u:TechnoClass::Array) {
            if(!usable(u) || u->Owner!=owner || u->Deactivated) continue;
            const std::string_view id=u->GetTechnoType()->ID;
            if(id!="ORCIN" && id!="FAORCI") continue;
            auto& m=gUnitMods[u->UniqueID].foehn;
            const auto pos=u->GetCenterCoords();
            if(!m.lastMove) m.lastMove=now;
            else if(m.px!=pos.X || m.py!=pos.Y) {
                state.moving.push_back(u->GetMapCoords());
                m.lastMove=now;
            }
            if(now-m.lastMove>=30) state.stationary.push_back(u->GetMapCoords());
            m.px=pos.X;m.py=pos.Y;
        }
        // Wait for Ares to eject the actual preloaded drone before filling
        // missing seats. Once counted, a later combat loss never gets replaced.
        for(auto it=state.ejections.begin();it!=state.ejections.end();) {
            auto& e=it->second;
            if(now<=e.start) {++it;continue;}
            if(e.drone) {
                auto* survivor=findLive(e.drone);
                if(survivor && survivor->Owner==owner) {
                    if(e.inherit) survivor->Veterancy=e.rank;
                    --e.count;
                } else if(now<e.start+3) {++it;continue;}
                e.drone=0;
            }
            auto* drone=UnitTypeClass::Find("DRACOD");
            while(drone && e.count>0 && now<=e.start+150) {
                if(!nearby(e.cell,12,[&](CellStruct pos) {
                    if(!freeCell(pos,drone->SpeedType,drone->MovementZone)) return false;
                    auto* u=static_cast<FootClass*>(drone->CreateObject(owner));
                    if(!u) return false;
                    if(e.inherit) u->Veterancy=e.rank;
                    if(!u->Unlimbo(MapClass::Instance.TryGetCellAt(pos)->GetCoordsWithBridge(),DirType::North)) {
                        u->UnInit();return false;
                    }
                    u->QueueMission(Mission::Guard,false);
                    return true;
                })) break;
                --e.count;
            }
            if(!e.count || now>e.start+150) it=state.ejections.erase(it);
            else ++it;
        }
        const bool rally=cards.has("HX_F_V1R_06");
        int count=0;
        std::vector<BuildingClass*> towers;
        for(auto* b:owner->Buildings)
            if(operational(b) && std::string_view(b->Type->ID)=="FASPIN") towers.push_back(b);
        std::sort(towers.begin(),towers.end(),[](auto* x,auto* y){return x->UniqueID<y->UniqueID;});
        const bool hadRoute=state.route;
        const auto oldStart=state.start,oldFinish=state.finish;
        state.route=false;
        if(state.freeSpin && (state.spinSpent || !cards.has("HX_F_V1P_04"))) {
            for(auto* sw:owner->Supers) if(sw && sw->Type && sw->IsPresent &&
               std::string_view(sw->Type->ID)=="SpinbladeSpecial") {
                sw->SetCharge(state.spinLeft?0:100);
                sw->RechargeTimer.Start(state.spinLeft);
                sw->SetReadiness(!state.spinLeft);
                if(owner->IsCurrentPlayer()) SidebarClass::Instance.RepaintSidebar(1);
            }
            state.freeSpin=state.spinSpent=false;
            state.spinCast=-1;
        }
        if(cards.has("HX_F_V1P_04")) {
            std::erase_if(state.endpoints,[&](auto key){
                return std::none_of(towers.begin(),towers.end(),[key](auto* t){return t->UniqueID==key;});
            });
            int points=0;
            for(auto* t:towers) if(state.endpoints.count(t->UniqueID) && !t->Deactivated) {
                if(!points++) state.start=t->GetMapCoords();
                else {state.finish=t->GetMapCoords();state.route=true;}
            }
            if(!state.spinGiven && !towers.empty()) for(auto* sw:owner->Supers) {
                if(!sw || !sw->Type || !sw->IsPresent || sw->IsSuspended || std::string_view(sw->Type->ID)!="SpinbladeSpecial") continue;
                state.spinLeft=sw->IsReady?0:std::max(0,sw->RechargeTimer.GetTimeLeft());
                state.freeSpin=state.spinGiven=true;
                sw->RechargeTimer.Start(0);sw->SetCharge(100);sw->SetReadiness(true);
                if(owner->IsCurrentPlayer()) SidebarClass::Instance.RepaintSidebar(1);
                break;
            }
        } else state.endpoints.clear();
        updateRouteGas(state,owner,hadRoute!=state.route ||
            (state.route && (oldStart!=state.start || oldFinish!=state.finish)),now);
        for(auto* b:towers) {
            bool fresh=state.towers.insert(b->UniqueID).second;
            if(!rally || (state.rallied?(!fresh || now<state.nextTower || state.spinCast<0 || now-state.spinCast>150):count>=2)) continue;
            for(auto id:{"KNIGHT","COVE"}) state.gifts.push_back({b->GetMapCoords(),now+150,id});
            if(state.rallied) {state.nextTower=now+1350;state.spinCast=-1;}
            ++count;
        }
        state.rallied|=rally;
        std::erase_if(state.gifts,[&](const auto& gift) {
            return now>gift.end || giftUnit(owner,InfantryTypeClass::Find(gift.id.c_str()),gift.cell,nullptr);
        });
    }
}
static void foehnProduced(TechnoClass* u,int h,std::string_view id) {
    const auto& cards=alliedSeats[h];
    // A missing BuildLimit is INT_MAX. Zero prohibits normal construction.
    if(u->WhatAmI()==AbstractType::Infantry && cards.has("HX_F_V1P_03")) {
        const auto factory=gUnitMods[u->UniqueID].foehn.barracks;
        auto* original=factory?foehnForm(id,true):nullptr;
        auto* paid=original?InfantryTypeClass::Find(original):static_cast<InfantryTypeClass*>(u->GetTechnoType());
        auto* synced=paid?foehnForm(paid->ID,false):nullptr;
        if(synced && paid->BuildLimit==INT_MAX) {
            auto* door=foehnBarracks(u->Owner,u,factory);
            foehnHouses[h].recruits.push_back({door?door->UniqueID:0,
                cards.has("HX_F_V1P_02")?std::string(synced):std::string(paid->ID),
                gDriver->current().frame()+8,u->Veterancy});
        }
    }
    if(id=="DIVER" && cards.has("HX_FH_V1C_06")) {
        auto& state=foehnHouses[h];
        if(u->UniqueID==state.diverReserved) {
            state.diverReserved=0;state.diverDue=false;
        } else state.diverDue=true;
    }
    if(id!="GHTNK") return;
    if(cards.has("HX_FL_V1P_03")) {
        // Only exchange an intact factory manifest. Build the entire new
        // roster first so a missing type cannot leave a half-loaded vehicle.
        auto* host=static_cast<FootClass*>(u);
        if(host->Passengers.NumPassengers!=3) return;
        auto* rider=host->Passengers.FirstPassenger;
        for(int i=0;i<3;++i) {
            if(!rider || rider->Transporter!=host || !rider->GetTechnoType() ||
               std::string_view(rider->GetTechnoType()->ID)!="KNIGHT") return;
            rider=static_cast<FootClass*>(rider->NextObject);
        }
        std::vector<FootClass*> team;
        for(auto model:{"HUNTR","KINGS","RAIL","BANE","BANE_N"}) {
            auto* type=InfantryTypeClass::Find(model);
            auto* p=type?static_cast<FootClass*>(type->CreateObject(u->Owner)):nullptr;
            if(!p) {for(auto* entry:team) entry->UnInit();return;}
            team.push_back(p);
        }
        for(int i=0;i<3;++i) {
            auto* p=host->Passengers.FirstPassenger;
            host->RemovePassenger(p);
            p->NextObject=nullptr;
            p->Transporter=nullptr;
            p->UnInit();
        }
        for(auto* p:team) {
            p->SetLocation(host->GetCenterCoords());
            host->EnterAsPassenger(p);
            p->Transporter=host;
        }
        return;
    }
    if(!cards.has("HX_FL_V1R_04")) return;
    auto* type=InfantryTypeClass::Find("KNIGHT");
    if(!type) return;
    auto* host=static_cast<FootClass*>(u);
    for(int i=0;i<2 && host->Passengers.NumPassengers<5;++i) {
        auto* p=static_cast<FootClass*>(type->CreateObject(u->Owner));
        if(!p) break;
        p->SetLocation(u->GetCenterCoords());
        host->EnterAsPassenger(p);
        p->Transporter=host;
    }
}
// Both Eureka modes share a one-round magazine. Native EmptyReload can
// be scheduled after the shot callback, independently of the ROF timer.
static WeaponTypeClass* eurekaCannon() {
    auto* deployed=UnitTypeClass::Find("AHVYBOT2B");
    auto* gun=deployed?deployed->GetWeapon(0,false).WeaponType:nullptr;
    if(!gun) gun=WeaponTypeClass::Find("FTankCannon");
    return gun && gun->Warhead && gun->Projectile?gun:nullptr;
}
static int eurekaInterval(const TechnoTypeClass* type,const AlliedSeat& cards) {
    const bool cannon=cards.has("HX_FC_V1P_10"),fuse=cards.has("HX_FC_V1R_09");
    if(!cannon && !fuse) return 0;
    auto* original=type->GetWeapon(0,false).WeaponType;
    return original?std::max(1,original->ROF/(cannon && fuse?4:2)):0;
}
static void eurekaTimers(TechnoClass* u,const AlliedSeat& cards) {
    auto* type=u->GetTechnoType();
    const int delay=eurekaInterval(type,cards);
    if(!delay) return;
    if(u->RearmTimer.GetTimeLeft()>delay) u->RearmTimer.Start(delay);
    if(u->Ammo==0 && u->ReloadTimer.GetTimeLeft()>delay) u->ReloadTimer.Start(delay);
}
static void foehnUnit(TechnoClass* u,int h,std::string_view id,hex::Stats& stats,UnitMods& mods,hex::Frame now) {
    using namespace hex::foehn;
    const auto& a=alliedSeats[h];
    auto& m=mods.foehn;
    if(id=="EUREKA") eurekaTimers(u,a);
    if(id=="URAGAN" && a.has("HX_FL_V1P_11")) stats.healthBP=std::min(stats.healthBP,20000);
    if(m.seat>=0 && m.seat!=h) m={};
    m.seat=h;
    m.inCorridor=false;
    m.knightAura=m.coveAura=0;
    m.shields.expire(now);
    if(!a.has("HX_FH_V1P_01")) {m.arena=0;m.shields.layers[Arena]={};}
    if(!a.has("HX_F_V1R_15")) m.shields.layers[Hunter]={};
    if(a.cards.empty()) return;
    const auto kind=u->WhatAmI();
    if(u->Transporter) m.spin=0;
    if(kind==AbstractType::Infantry && u->Transporter && u->Transporter->Owner==u->Owner && u->Transporter->GetTechnoType()) {
        const std::string_view car=u->Transporter->GetTechnoType()->ID;
        m.vehicle=car=="JACKAL" || car=="GHTNK"?u->Transporter->UniqueID:0;
        m.gharial=car=="GHTNK";
        m.ambushUntil=m.exitUntil=0;
        if(car=="JACKAL" && a.has("HX_F_V1C_07")) stats.firepowerBP+=2500;
        return;
    }
    if(!usable(u)) return;
    foehnFields(u,h,id,m,stats,now);
    if((id=="KINGS" || id=="RAIL") && a.has("HX_F_V1C_28")) stats.firepowerBP+=500;
    if((id=="KNIGHT" || id=="RAIL") && a.has("HX_F_V1R_18")) stats.speedBP+=3000;
    if(a.has("HX_F_V1P_11") && (id=="KNIGHT" || id=="KINGS" || id=="COVE" || id=="RAIL")) {
        const bool knight=id=="KNIGHT" || id=="KINGS";
        int layers=0;
        for(auto* other:TechnoClass::Array) {
            if(!usable(other) || other==u || other->Owner!=u->Owner || other->Transporter) continue;
            const std::string_view model=other->GetTechnoType()->ID;
            const bool match=knight?(model=="KNIGHT" || model=="KINGS"):(model=="COVE" || model=="RAIL");
            if(match && around(u->GetMapCoords(),other->GetMapCoords(),6)) ++layers;
        }
        layers=std::min(layers,10);
        if(knight) m.knightAura=layers;
        else {m.coveAura=layers;stats.firepowerBP+=layers*500;}
    }
    auto maxHP=[&]{return UnitHealth::read(u).maximum;};
    if(m.vehicle) {
        auto* car=findLive(m.vehicle);
        if(car && car->Owner==u->Owner && around(u->GetMapCoords(),car->GetMapCoords(),3)) {
            if(m.gharial) {
                if(!m.exited && a.has("HX_FL_V1C_04")) m.shields.grant(Gharial,maxHP(),25,now+180);
                m.exited=true;
            } else {
                if(a.has("HX_F_V1C_07")) m.exitUntil=now+180;
                if(a.has("HX_FH_V1R_02") && foehnCombat(u)) {
                    auto& timer=gUnitMods[car->UniqueID].foehn.pulseReady;
                    if(now>=timer) {
                        timer=now+375;
                        m.shields.grant(Jackal,maxHP(),25,now+150);
                        for(auto* other:UnitClass::Array) {
                            if(!usable(other) || !opponents(u->Owner,other->Owner) || other->IsInAir() ||
                               other->IsIronCurtained() || other->Type->ImmuneToPsionics || other->Type->Organic ||
                               hex::runtime::epic(other->Type->ID) || !around(car->GetMapCoords(),other->GetMapCoords(),3)) continue;
                            gUnitMods[other->UniqueID].foehn.silenced=now+45;
                        }
                    }
                }
                if(a.has("HX_FH_V1C_02") && (id=="COVE" || id=="RAIL")) m.ambushUntil=now+150;
            }
        }
        m.vehicle=0;
    }
    if(m.exitUntil>now && a.has("HX_F_V1C_07")) stats.firepowerBP+=2500;
    if(id=="SWPR" && a.has("HX_FL_V1C_06")) {
        auto it=foehnHouses[h].sweep.find(u->UniqueID);
        if(it!=foehnHouses[h].sweep.end() && it->second.boost>now) stats.speedBP+=5000;
    }
    if(id=="GHTNK" && a.has("HX_FL_V1C_04") && u->Passengers.NumPassengers>0) stats.speedBP+=2500;
    if(id=="JACKAL" && a.has("HX_FH_V1C_02")) {
        int left=u->Passengers.NumPassengers;
        for(auto* p=u->Passengers.FirstPassenger;p && left-->0;p=static_cast<FootClass*>(p->NextObject)) {
            if(!p->GetTechnoType()) continue;
            const std::string_view rider=p->GetTechnoType()->ID;
            if(rider=="COVE" || rider=="RAIL") {stats.speedBP+=2500;break;}
        }
    }
    auto within=[&](int radius,auto matches) {
        for(auto* other:TechnoClass::Array) if(other!=u && usable(other) && other->Owner==u->Owner &&
           matches(std::string_view(other->GetTechnoType()->ID)) && around(u->GetMapCoords(),other->GetMapCoords(),radius))
            return true;
        return false;
    };
    if(turret(id) && a.has("HX_F_V1C_22") && within(5,[&](auto t){return t!=id && turret(t);})) stats.firepowerBP+=2000;
    if(id=="SIBFIN" || id=="SICALI") {
        m.together=a.has("HX_FH_V1C_04") && within(6,[&](auto t){return t==(id=="SIBFIN"?"SICALI":"SIBFIN");});
        if(now<m.hasteUntil && a.has("HX_FH_V1R_04")) mods.haste+=100;
    }
    if(id=="BANE" || id=="BANE_N") m.together=a.has("HX_FL_V1R_03") && within(5,[](auto t){return t=="ROACH" || t=="PROME";});
    if(id=="ROACH" && a.has("HX_FL_V1C_01")) {
        const auto hp=UnitHealth::read(u);
        auto* sys=u->DamageParticleSystem;
        if(hp.current*5<hp.maximum*4 && hp.current*2>hp.maximum && !sys) {
            if(auto* type=ParticleSystemTypeClass::Find("FoehnRepairSys")) {
                auto at=u->GetCenterCoords();
                sys=GameCreate<ParticleSystemClass>(type,at,nullptr,u,at,u->Owner);
                if(sys) {u->DamageParticleSystem=sys;m.earlyRepair=sys->UniqueID;}
            }
        } else if(sys && sys->UniqueID==m.earlyRepair && hp.current*5>=hp.maximum*4) {
            sys->TimeToDie=true;
            u->DamageParticleSystem=nullptr;
            m.earlyRepair=0;
        }
    }
    if(id=="TARCHIA" && a.has("HX_FC_V1C_05")) {
        auto* type=u->GetTechnoType();
        int diff=u->GattlingValue-m.charge;
        const int limit=u->Veterancy.IsElite()?type->EliteStage[1]:type->WeaponStage[1];
        if(u->Target && u->Ammo>0 && diff>0 && u->GattlingValue<limit && !u->IsUnderEMP() && !u->Deactivated)
            u->GattlingRateUp(std::min(diff,limit-u->GattlingValue));
        m.charge=u->GattlingValue;
    }
    if(id=="PROME" && a.has("HX_FL_V1P_09")) {
        auto* foot=static_cast<FootClass*>(u);
        foot->ParalysisTimer.Stop();
        if(!u->WarpingOut && !u->TemporalTargetingMe && !u->Transporter) u->IsImmobilized=false;
        if(u->EMPLockRemaining) {u->EMPLockRemaining=0;if(u->Deactivated) u->Reactivate();}
        u->Berzerk=false;u->BerzerkDurationLeft=0;
        m.silenced=0;mods.immune=now+2;
        mods.rootedUntil=mods.frozenUntil=mods.glacialEnd=mods.domeUntil=0;
        stats.speedBP=std::max(stats.speedBP,10000);
    }
    if(id=="PROME" || id=="FAAVAL" || id=="TERA") {
        auto* type=u->GetTechnoType();
        const bool rocket=id=="TERA" && a.has("HX_F_V1C_14");
        const bool quick=id=="PROME" && a.has("HX_FL_V1R_05");
        const bool opening=(id=="FAAVAL" && a.has("HX_FL_V1P_05")) || (id=="PROME" && a.has("HX_FL_V1P_10"));
        if(rocket && (!u->Target || u->Target->UniqueID!=m.rocketTarget)) m.rocketTarget=0;
        if(!u->Target && m.lastAttack>=0 && now-m.lastAttack>=150) m.firstShot=true;
        const int step=u->GattlingValue-m.charge;
        // Only advance while the native firing sequence is actually winding
        // up. Stop at the first stage boundary. Leave ammo and recovery native.
        if(type->IsGattling && (quick || opening || rocket) && u->Target && !u->Deactivated &&
           !u->IsUnderEMP() && u->CurrentGattlingStage==0 && step>0 && u->Ammo!=0) {
            const int limit=u->Veterancy.IsElite()?type->EliteStage[0]:type->WeaponStage[0];
            const int extra=opening && m.firstShot && u->RearmTimer.GetTimeLeft()<=0?limit:
                step*((quick?2:1)*(opening || (rocket && !m.rocketTarget)?2:1)-1);
            if(extra>0 && u->GattlingValue<limit) u->GattlingRateUp(std::min(limit-u->GattlingValue,extra));
        }
        m.charge=u->GattlingValue;
    }
    if(id=="CYCL" && a.has("HX_FH_V1R_01")) {
        auto* target=u->Target;
        auto dist=target?u->DistanceFrom(target):0;
        if(target && target->UniqueID==m.target && dist<m.distance) stats.speedBP+=3500;
        bool melee=target && dist<=896;
        if(melee && !m.melee && now>=m.meleeReady) {
            m.shields.grant(Cyclops,maxHP(),15,now+90);
            m.meleeReady=now+225;
        }
        m.melee=melee;m.distance=int(dist);m.target=target?target->UniqueID:0;
    }
    if(now<m.speedUntil) {
        if(id=="WASP" && a.has("HX_FH_V1R_09")) {stats.speedBP+=3000;mods.arrows.speedUp=true;}
        if((id=="MEGA" || id=="CYCL") && a.has("HX_FH_V1P_02")) {stats.speedBP+=3500;mods.arrows.speedUp=true;}
    }
    auto& track=foehnHouses[h];
    if(track.route && !u->Transporter && !u->IsInAir() && kind!=AbstractType::Building && !u->GetTechnoType()->Naval) {
        auto cell=u->GetMapCoords();
        m.inCorridor=corridor(cell.X,cell.Y,track.start.X,track.start.Y,track.finish.X,track.finish.Y);
        if(m.inCorridor) {
            stats.speedBP+=4500;
            mods.arrows.speedUp=mods.arrows.armorUp=true;
        }
    }
    const bool jam=a.has("HX_FH_V1R_08"),wide=a.has("HX_FH_V1P_05");
    if((jam || wide) && foehnCombat(u) && closeTo(u,"FAJAMM",jammerRange(9,wide))) {
        int add=(jam?2500:0)+(wide?1500:0);
        stats.firepowerBP+=add;stats.speedBP+=add;
        mods.arrows.speedUp=true;
    }
    if(a.has("HX_F_V1R_07") && (kind==AbstractType::Infantry ||
       (kind==AbstractType::Unit && !u->IsInAir() && foehnCombat(u) && !u->GetTechnoType()->Naval))) {
        bool inside=closeTo(u,"FASPIN",6);
        if(inside && !m.inside && now>=m.towerReady) {
            m.shields.grant(Tower,maxHP(),30,now+225);
            m.towerReady=now+525;
        }
        m.inside=inside;
    }
    m.guarded=false;
    if(a.has("HX_FC_V1R_08") && (kind==AbstractType::Unit || kind==AbstractType::Infantry) &&
       !u->IsInAir() && !u->GetTechnoType()->Naval) {
        auto covered=[&](const auto& cells) {
            return std::any_of(cells.begin(),cells.end(),[&](auto pos){return around(pos,u->GetMapCoords(),6);});
        };
        if(covered(foehnHouses[h].moving)) {stats.speedBP+=3500;mods.arrows.speedUp=true;}
        m.guarded=covered(foehnHouses[h].stationary);
        if(m.guarded) mods.arrows.armorUp=true;
    }
    if(aircraft(id)) {
        if(m.airRepairLock>now+600 && u->IsInAir()) healBy(u,1);
        if(a.has("HX_FC_V1C_03")) {
            const auto pos=u->GetCenterCoords();
            if(u->IsInAir() && m.flight.sample(pos.X-m.px,pos.Y-m.py)) {stats.speedBP+=2500;mods.arrows.speedUp=true;}
            if(!u->IsInAir()) m.flight={};
            m.px=pos.X;m.py=pos.Y;
        }
        bool repair=false;
        if(m.paid && id!="DRACOD" && a.has("HX_F_V1R_12")) {
            const auto hp=UnitHealth::read(u);
            if(hp.current*2<hp.maximum && now>=m.repairReady) {
                m.repairReady=now+675;m.repairUntil=now+90;
            }
            if(now<m.repairUntil) stats.speedBP+=5000;
            repair=m.repairUntil && now<=m.repairUntil && m.repairUntil-now<90 && (m.repairUntil-now)%15==0;
        }
        if(id=="HURR" && a.has("HX_FC_V1P_03") && u->IsInAir() && !u->Deactivated && now>=m.airRepair) {
            m.airRepair=now+672;
            if(auto* fx=AnimTypeClass::Find("COMARING"))
                if(auto* ring=GameCreate<AnimClass>(fx,u->GetCenterCoords())) {
                    ring->Owner=u->Owner;ring->SetOwnerObject(u);
                }
            for(auto* t:TechnoClass::Array) {
                if(t==u || !usable(t) || t->Owner!=u->Owner || !t->IsInAir() ||
                   !aircraft(t->GetTechnoType()->ID) || !around(u->GetMapCoords(),t->GetMapCoords(),7)) continue;
                auto& end=gUnitMods[t->UniqueID].foehn.airRepairLock;
                if(end>now) continue;
                end=now+672;
                // COMARING runs for 72 ticks, followed by the native 600-tick delay.
            }
        }
        if(u->IsInAir() && a.has("HX_FC_V1R_05") &&
           within(7,[](auto t){return t=="HURR";})) {
            if(a.has("HX_FC_V1R_05") && (id=="BUZZ" || id=="COND" || id=="VIPER" || id=="DRACOD")) stats.firepowerBP+=2500;

        }
        if(repair) healBy(u,std::max(1,maxHP()/20));
    }
}
static void foehnKill(TechnoClass* k,TechnoClass* v) {
    using namespace hex::foehn;
    if(!v->GetTechnoType() || !gDriver) return;
    if(std::string_view(v->GetTechnoType()->ID)=="DRACO") {
        const int seat=seatOf(v->Owner);
        const auto& cards=alliedFor(v->Owner);
        const bool inherit=cards.has("HX_FC_V1C_01"),pair=cards.has("HX_FC_V1P_01");
        if(seat>=0 && (inherit || pair)) {
            auto* p=v->Passengers.FirstPassenger;
            const hex::Key native=p && p->GetTechnoType() && std::string_view(p->GetTechnoType()->ID)=="DRACOD"?p->UniqueID:0;
            foehnHouses[seat].ejections.emplace(v->UniqueID,FoehnHouse::Ejection{
                native,v->GetMapCoords(),gDriver->current().frame(),v->Veterancy,pair?2:1,inherit});
        }
    }
    const std::string_view carrier=v->GetTechnoType()->ID;
    if((carrier=="MAD" || carrier=="MADAI") && alliedFor(v->Owner).has("HX_FH_V1P_08") &&
       !gUnitMods[v->UniqueID].foehn.madFired)
        foehnHouses[seatOf(v->Owner)].detonations.push_back(v->GetCenterCoords());
    if(!usable(k) || k->Berzerk) return;
    auto now=gDriver->current().frame();
    if(std::string_view(v->GetTechnoType()->ID)=="DRACO" && alliedFor(v->Owner).has("HX_FC_V1R_01")) {
        const int owner=seatOf(v->Owner);
        if(owner>=0) gUnitMods[k->UniqueID].foehn.marks[owner]=now+300;
    }
    const std::string_view victim=v->GetTechnoType()->ID;
    if(victim=="D_KNIGHT" || victim=="D_COVE") {
        if(alliedFor(v->Owner).has("HX_F_V1C_19"))
            foehnHouses[seatOf(v->Owner)].reveal.push_back({v->GetCenterCoords(),now+120});
        return;
    }
    if(seatOf(k->Owner)<0) return;
    if(const std::string_view killer=k->GetTechnoType()->ID; killer=="BUZZ" || killer=="COND") {
        const auto& cards=alliedFor(k->Owner);
        const auto kind=v->WhatAmI();
        if(cards.has("HX_F_V1R_19") && kind==AbstractType::Infantry) {
            if(auto* type=AnimTypeClass::Find("HUNTHEAL")) {
                auto* cell=MapClass::Instance.TryGetCellAt(v->GetMapCoords());
                if(auto* anim=GameCreate<AnimClass>(type,cell?cell->GetCoordsWithBridge():v->GetCenterCoords()))
                    anim->Owner=k->Owner;
            }
        }
        if(cards.has("HX_F_V1P_13") && kind!=AbstractType::Building)
            foehnStasisField(k->Owner,v->GetMapCoords());
    }
    if(!foehnCombat(v)) return;
    const auto& a=alliedFor(k->Owner);
    const std::string_view id=k->GetTechnoType()->ID;
    auto& shields=gUnitMods[k->UniqueID].foehn.shields;
    if((id=="KNIGHT" || id=="KINGS") && a.has("HX_F_V1C_02"))
        shields.grant(Knight,UnitHealth::read(k).maximum,10);
    if((id=="HUNTR" || id=="DEVI") && a.has("HX_F_V1R_15"))
        shields.grant(Hunter,UnitHealth::read(k).maximum,50);
    int jam=int(a.has("HX_FH_V1R_08"))+int(a.has("HX_FH_V1P_05"));
    if(jam && closeTo(k,"FAJAMM",jammerRange(9,a.has("HX_FH_V1P_05")))) shields.grant(Jammer,UnitHealth::read(k).maximum,10*jam);
    if((id=="SICALI" || id=="SIBFIN") && a.has("HX_FH_V1R_04")) {
        for(auto* t:TechnoClass::Array) if(usable(t) && t->Owner==k->Owner &&
           std::string_view(t->GetTechnoType()->ID)==(id=="SICALI"?"SIBFIN":"SICALI")) {
            auto& m=gUnitMods[t->UniqueID].foehn;
            if(now<m.twinReady) continue;
            m.twinReady=now+180;m.hasteUntil=now+120;
            healBy(t,UnitHealth::read(t).maximum/4);
        }
    }
}
static void startSlash(TechnoClass* u,AbstractClass* target) {
    if(!target) return;
    auto& m=gUnitMods[u->UniqueID].foehn;
    m.slashStart=gDriver->current().frame();
    m.slashCell=CellClass::Coord2Cell(target->GetCenterCoords());
    m.slashTarget=target->UniqueID;
}
// Megaslash -> Cuttering -> BLADEEXP2A -> BLADEEXP2 (MegaslashWH).
// The parallel airburst uses CutteringB. All positive ticks share one swing.
static int slashDamage(TechnoClass* from,TechnoClass* to,int amount) {
    const auto now=gDriver->current().frame();
    if(!usable(from) || std::string_view(from->GetTechnoType()->ID)!="MEGA") {
        from=nullptr;
        int best=0;
        for(auto* t:UnitClass::Array) {
            if(!usable(t) || std::string_view(t->Type->ID)!="MEGA" ||
               t->Owner==to->Owner || t->Owner->IsAlliedWith(to->Owner)) continue;
            auto it=gUnitMods.find(t->UniqueID);
            if(it==gUnitMods.end()) continue;
            const auto& swing=it->second.foehn;
            if(swing.slashStart<0 || now-swing.slashStart>=50) continue;
            const int score=swing.slashTarget==to->UniqueID?3:
                swing.slashCell==to->GetMapCoords()?2:around(swing.slashCell,to->GetMapCoords(),1)?1:0;
            if(score>best) {best=score;from=t;}
            else if(score==best) from=nullptr;
        }
    }
    if(!from || from->Owner==to->Owner || from->Owner->IsAlliedWith(to->Owner)) return amount;
    const auto& a=alliedFor(from->Owner);
    if(a.cards.empty()) return amount;
    using namespace hex::foehn;
    auto& m=gUnitMods[from->UniqueID].foehn;
    if(!a.has("HX_FH_V1C_05")) m.slash.next=0;
    if(m.slashStart<0 || now-m.slashStart>=50) startSlash(from,to);
    if(m.slash.hit(m.slashStart)) {
        if(a.has("HX_FH_V1R_05")) m.shields.grant(Mega,UnitHealth::read(from).maximum,25);
        if(a.has("HX_FH_V1P_02")) for(auto* u:TechnoClass::Array) {
            if(!usable(u) || u->Owner!=from->Owner || !around(from->GetMapCoords(),u->GetMapCoords(),5)) continue;
            const std::string_view model=u->GetTechnoType()->ID;
            if(model=="MEGA" || model=="CYCL") gUnitMods[u->UniqueID].foehn.speedUntil=now+90;
        }
    }
    return a.has("HX_FH_V1C_05")?amount*(100+m.slash.bonus)/100:amount;
}
static int foehnDamage(TechnoClass* from,TechnoClass* to,int amount,WarheadTypeClass* wh) {
    using namespace hex::foehn;
    const auto now=gDriver->current().frame();
    auto& victim=gUnitMods[to->UniqueID].foehn;
    const std::string_view target=to->GetTechnoType()->ID;
    const auto& defend=alliedFor(to->Owner);
    if((target=="KNIGHT" || target=="KINGS") && defend.has("HX_F_V1P_11") && victim.knightAura>0)
        amount=std::max(1,amount*(100-5*victim.knightAura)/100);
    if((victim.exitUntil>now && defend.has("HX_F_V1C_07")) ||
       (victim.together && (target=="SIBFIN" || target=="SICALI") && defend.has("HX_FH_V1C_04")))
        amount=std::max(1,amount*3/4);
    if(victim.inCorridor && defend.has("HX_F_V1P_04")) amount=std::max(1,amount*3/4);
    if(victim.retreat>now && defend.has("HX_F_V1R_08")) amount=std::max(1,amount*3/4);
    if(to->WhatAmI()==AbstractType::Building && defend.has("HX_FL_V1C_07")) {
        int sources=0;
        for(auto* b:to->Owner->Buildings) if(b!=to && operational(b) && !b->Deactivated &&
            std::string_view(b->Type->ID)=="FACOAT" && b->DistanceFrom(to)<=1459) ++sources;
        if(sources>1) {
            auto* coat=WarheadTypeClass::Find("StructureBuffWH");
            if(coat && MapClass::GetTotalDamage(10000,coat,to->GetTechnoType()->Armor,0)>0)
                amount=std::max(1,amount*3/(2+sources));
        }
    }
    if(victim.guarded && defend.has("HX_FC_V1R_08")) amount=std::max(1,amount*7/10);
    if(!from || !from->Owner || !from->GetTechnoType()) return amount;
    const auto& a=alliedFor(from->Owner);
    if(a.cards.empty()) return amount;
    const std::string_view id=from->GetTechnoType()->ID;
    const std::string_view warhead=wh?wh->ID:"";
    if((id=="D_KNIGHT" || id=="D_COVE") && a.has("HX_F_V1C_19")) return 0;
    if(!opponents(from->Owner,to->Owner)) {
        if((id=="MAD" || id=="MADAI") && a.has("HX_FH_V1P_08") && madWarhead(warhead) &&
           (from->Owner==to->Owner || from->Owner->IsAlliedWith(to->Owner))) return 0;
        if(id=="URAGAN" && a.has("HX_FL_V1R_09") && (warhead=="Uragan1WH" || warhead=="Uragan2WH") &&
           (from->Owner==to->Owner || from->Owner->IsAlliedWith(to->Owner))) return 0;
        return amount;
    }
    const int h=seatOf(from->Owner);
    if(h<0) return amount;
    auto& m=gUnitMods[from->UniqueID].foehn;
    if((id=="ROADR" || id=="ROADR2") && a.has("HX_FC_V1P_12") && to->WhatAmI()==AbstractType::Unit)
        sovietEMP(to,30);
    if(to->WhatAmI()==AbstractType::Building) {
        if(victim.recon[h]>now && a.has("HX_F_V1C_26")) amount=amount*135/100;
        if(id=="BANE_N" && a.has("HX_FL_V1C_03")) amount=amount*5/4;
    }
    if(a.has("HX_FL_V1P_04") && to->WhatAmI()==AbstractType::Infantry) {
        if(id=="BANE" && warhead=="SpiderWebWH") amount+=50;
        if(id=="BANE_N" && warhead=="GodsbaneFragWH") {
            int bp=MapClass::GetTotalDamage(10000,wh,to->GetTechnoType()->Armor,0);
            if(bp>0 && bp<10000) amount=int(std::int64_t(amount)*10000/bp);
        }
    }
    if(a.has("HX_FL_V1R_08") && (warhead=="MadMineWH" || warhead=="MadMine2WH" || warhead=="BoidBlitzWH"))
        amount=amount*5/4;
    if(id=="CYCL" && a.has("HX_FH_V1P_03") && m.slowReady<=now && from->DistanceFrom(to)<=896 &&
       to->WhatAmI()!=AbstractType::Building) {
        addStatus(to,h,"slow",6000,60);m.slowReady=now+120;
    }
    if(id=="SHRAY" && a.has("HX_FH_V1R_07") && to->WhatAmI()!=AbstractType::Building)
        addStatus(to,h,"slow",7000,90);
    if(id=="WASP" && a.has("HX_FH_V1R_09") && to->WhatAmI()==AbstractType::Unit)
        m.speedUntil=now+75;
    if(a.has("HX_FC_V1R_01")) {
        if(id=="DRACOD") victim.marks[h]=std::max(victim.marks[h],now+120);
        if((id=="BUZZ" || id=="COND" || id=="VIPER") && victim.marks[h]>now) amount=amount*14/10;
    }
    return amount;
}
