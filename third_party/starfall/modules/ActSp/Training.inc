namespace Training {
struct Recipe {
    int frames=90;
    BuildingAnimSlot animation=BuildingAnimSlot::None;
    bool allInfantry=false,allVehicles=false;
    std::set<TechnoTypeClass*> types;
    ConfigFormula condition;
    Skill results{};
};
enum class Phase : DWORD { Waiting, Approaching, Inside, Entering };
struct Ticket {
    DWORD unit;
    int house;
    Phase phase=Phase::Waiting;
    CellStruct door{},last{};
    unsigned since=0;
};
std::map<BuildingTypeClass*,Recipe> rules;
std::map<DWORD,vector<Ticket>> queues;

TargetClass ref(DWORD id) {
    TargetClass r;
    r.m_RTTI=static_cast<BYTE>(AbstractType::Abstract);r.m_ID=id;
    return r;
}
void read() {
    rules.clear();
    for(auto b:BuildingTypeClass::Array) {
        const auto flag=readRaw(b->ID,"Training.Enabled","no");
        if(includes({"no","false","0"},lower(flag))) continue;
        if(!includes({"yes","true","1"},lower(flag))) {invalidField(b->ID,"Training.Enabled="+flag);continue;}
        Recipe recipe;
        recipe.frames=number(readRaw(b->ID,"Training.Duration","90"));
        const auto anim=PassiveRules::read(b->ID,"Training.BuildingAnim","none");
        recipe.animation=buildingAnimationSlot(anim);
        if(anim!="none" && recipe.animation==BuildingAnimSlot::None) {invalidField(b->ID,"Training.BuildingAnim="+anim);continue;}
        bool valid=recipe.frames>=0;
        const auto entries=split(readRaw(b->ID,"Training.UnitTypes"));
        recipe.allInfantry=recipe.allVehicles=entries.empty();
        for(const auto& id:entries) {
            if(id=="@infantry") {recipe.allInfantry=true;continue;}
            if(id=="@vehicle") {recipe.allVehicles=true;continue;}
            auto type=TechnoTypeClass::Find(id.c_str());
            if(!type || (type->WhatAmI()!=AbstractType::UnitType && type->WhatAmI()!=AbstractType::InfantryType)) valid=false;
            else recipe.types.insert(type);
        }
        auto formula=lower(readRaw(b->ID,"Training.Condition.Formula"));
        if(!formula.empty()) valid&=recipe.condition.compile(b->ID,"Training.Condition.Formula",formula,false,true);
        recipe.results.id="@training:"+lower(b->ID);
        recipe.results.trigger="ontraining";
        const auto actions=readRaw(b->ID,"Training.Actions");
        if(!valid || !readActionList(recipe.results,actions,"Training.Actions") || !validActionReferences(recipe.results)) {
            invalidField(b->ID,"Training.UnitTypes, Duration, Condition.Formula or Actions");
            continue;
        }
        rules.emplace(b,std::move(recipe));
    }
}
bool allowed(FootClass* u,BuildingClass* b) {
    if(!alive(u) || !alive(b) || !u->Owner || u->Owner!=b->Owner || !u->IsOnMap || u->InLimbo ||
       !b->IsOnMap || b->InLimbo || b->CurrentMission==Mission::Selling || b->CurrentMission==Mission::Construction ||
       (u->WhatAmI()!=AbstractType::Infantry && u->WhatAmI()!=AbstractType::Unit) ||
       u->IsInAir() || u->IsFallingDown || u->Deactivated || u->IsUnderEMP() || u->IsAttackedByLocomotor || u->TubeIndex>=0 || u->Transporter || u->BunkerLinkedItem || u->Absorbed || u->IsImmobilized ||
       u->IsBeingWarpedOut() || u->IsSinking || u->IsCrashing || u->ParasiteEatingMe || !u->Locomotor ||
       u->GetTechnoType()->Speed<=0 || UnitMount::mounted(u)) return false;
    const auto speed=u->GetTechnoType()->SpeedType;
    if(speed<SpeedType::Foot || speed==SpeedType::Winged || speed==SpeedType::Float || speed==SpeedType::FloatBeach) return false;
    auto it=rules.find(b->Type);
    if(it==rules.end()) return false;
    const auto& recipe=it->second;
    const bool categoryAllowed=u->WhatAmI()==AbstractType::Infantry?recipe.allInfantry:recipe.allVehicles;
    return categoryAllowed || recipe.types.contains(u->GetTechnoType());
}
int removable(TechnoClass* u,const string& id) {
    if(!ownsDirectPassive(u,id)) return 0;
    int extra=manualStackCount(u->UniqueID,id);
    if(linkedPassive(u->UniqueID,id) || suppliedStacks(u->UniqueID,id,researchLayers(u,id))) return extra;
    vector<string> given;researchSkills(u,&given);
    return includes(given,id)?extra:extra+1;
}
int removableById(int id,const string& key) {
    auto unit=ref(id).As_Techno();
    return alive(unit)?removable(unit,key):0;
}
const Skill* resultsFor(const string& id) {
    if(!id.starts_with("@training:")) return nullptr;
    auto type=BuildingTypeClass::Find(id.c_str()+10);
    const auto found=rules.find(type);
    return found==rules.end()?nullptr:&found->second.results;
}
bool run(const Recipe& recipe,FootClass* u,BuildingClass* b,bool commit) {
    if(!recipe.condition.expression.empty() &&
       stateFormulaValue(recipe.condition,u,b,UnitHealth::read(u),"",false,removableById).value_or(0)==0) return false;
    if(!commit) return true;
    auto event=eventSnapshot("ontraining",u,b,u,b,0);
    TechnoClass* holder=u;
    Objects objects;
    for(auto unit:TechnoClass::Array) if(alive(unit)) objects.emplace(unit->UniqueID,unit);
    auto previous=activeObjects;
    activeObjects=&objects;
    const bool changed=applyResults(recipe.results,event,holder,objects,0);
    activeObjects=previous;
    return changed;
}

bool order(EventClass& e) {
    if(rules.empty() && queues.empty()) return false;
    if(e.Type!=EventType::MegaMission && e.Type!=EventType::MegaMissionF && e.Type!=EventType::Idle &&
       e.Type!=EventType::Scatter && e.Type!=EventType::Deploy) return false;
    auto u=e.MegaMission.Whom.As_Foot();
    if(!u || !u->Owner || u->Owner->ArrayIndex!=e.HouseIndex) return false;
    const auto& m=e.MegaMission;
    auto b=e.Type==EventType::MegaMission && m.Mission==int(Mission::Enter) &&
        m.Target.m_ID==m.Destination.m_ID && m.Target.m_RTTI==m.Destination.m_RTTI?e.MegaMission.Target.As_Building():nullptr;
    bool requested=b && rules.contains(b->Type);
    for(auto& [id,q]:queues) {
        auto it=std::find_if(q.begin(),q.end(),[&](const Ticket& t){return t.unit==u->UniqueID;});
        if(it==q.end()) continue;
        if(it->phase==Phase::Inside || it->phase==Phase::Entering || (requested && id==b->UniqueID)) return true;
        q.erase(it);break;
    }
    if(requested && allowed(u,b)) {
        UnitOrders::cancel(u);
        u->SetTarget(nullptr);u->SetDestination(nullptr,true);u->ForceMission(Mission::Guard);
        queues[b->UniqueID].push_back({u->UniqueID,e.HouseIndex});
    }
    return requested;
}
bool clearCell(CellClass* c,FootClass* u) {
    if(!c || c->GetBuilding()) return false;
    if(!u->InLimbo && u->GetCell()==c) return true;
    auto t=u->GetTechnoType();
    return !c->GetContent() && c->IsClearToMove(t->SpeedType,false,false,-1,t->MovementZone,-1,c->ContainsBridge());
}
CellClass* door(FootClass* u,BuildingClass* b,CellStruct preferred,bool front=false) {
    CellClass* best=nullptr;
    int64_t bestDistance=INT64_MAX;
    const auto pos=b->GetMapCoords();
    const auto center=CellClass::Coord2Cell(b->GetCenterCoords());
    for(auto f=b->Type->GetFoundationData(true);f && *f!=CellStruct{0x7fff,0x7fff};++f)
        for(auto delta:{CellStruct{0,1},CellStruct{1,0},CellStruct{0,-1},CellStruct{-1,0}}) {
            CellStruct at=pos+*f+delta;
            int x=at.X-preferred.X,y=at.Y-preferred.Y;
            int64_t d=x*x+y*y;
            if(front) {
                int cx=at.X-center.X,cy=at.Y-center.Y;
                d+=int64_t(cx*cx+cy*cy)<<20;
                if(delta.X<0 || delta.Y<0) d+=int64_t(1)<<50;
            }
            if(d>=bestDistance || !MapClass::Instance.IsWithinUsableArea(at,false)) continue;
            auto c=MapClass::Instance.TryGetCellAt(at);
            if(clearCell(c,u)) {best=c;bestDistance=d;}
        }
    return best;
}
CellClass* interior(BuildingClass* b,CellStruct outside) {
    // Select one occupied foundation cell sharing an edge with the approach cell.
    const auto center=CellClass::Coord2Cell(b->GetCenterCoords());
    CellClass* best=nullptr;
    int nearest=INT_MAX;
    for(auto delta:{CellStruct{0,-1},CellStruct{-1,0},CellStruct{0,1},CellStruct{1,0}}) {
        auto cell=MapClass::Instance.TryGetCellAt(outside+delta);
        if(!cell || cell->GetBuilding()!=b) continue;
        int x=cell->MapCoords.X-center.X,y=cell->MapCoords.Y-center.Y,d=x*x+y*y;
        if(d<nearest) {nearest=d;best=cell;}
    }
    return best;
}
bool entryCell(const FootClass* u,const CellClass* c) {
    if(queues.empty() || !c) return false;
    auto b=c->GetBuilding();
    if(!b || u->Owner!=b->Owner) return false;
    auto found=queues.find(b->UniqueID);
    if(found==queues.end() || found->second.empty()) return false;
    const auto& t=found->second.front();
    return t.phase==Phase::Entering && t.unit==u->UniqueID && t.last==c->MapCoords;
}
// Returns true once the entry can be removed and the next trainee may approach.
bool advance(DWORD host,Ticket& t,unsigned now) {
    auto u=ref(t.unit).As_Foot();
    if(!alive(u)) return true;
    auto b=ref(host).As_Building();
    bool valid=alive(b) && b->IsOnMap && !b->InLimbo && b->CurrentMission!=Mission::Selling &&
        b->Owner && b->Owner==u->Owner && b->Owner->ArrayIndex==t.house && rules.contains(b->Type);
    if(t.phase==Phase::Inside) {
        if(!u->InLimbo) return true;
        if(valid && now-t.since<unsigned(rules.at(b->Type).frames)) return false;
        auto rally=valid?GuardPoints::station(b,CellStruct::Empty):CellStruct::Empty;
        auto exit=alive(b)?door(u,b,rally==CellStruct::Empty?t.door:rally):nullptr;
        if(!exit) for(int radius=0;!exit && radius<=(valid?0:3);++radius)
            for(int y=-radius;!exit && y<=radius;++y) for(int x=-radius;!exit && x<=radius;++x) {
                if(std::max(std::abs(x),std::abs(y))!=radius) continue;
                auto c=MapClass::Instance.TryGetCellAt(t.door+CellStruct{short(x),short(y)});
                if(clearCell(c,u)) exit=c;
            }
        if(!exit) return false;
        u->OnBridge=exit->ContainsBridge();
        if(!u->Unlimbo(exit->GetCoordsWithBridge(),DirType::North)) return false;
        auto destination=rally==CellStruct::Empty?nullptr:MapClass::Instance.TryGetCellAt(rally);
        u->QueueMission(destination?Mission::Move:Mission::Guard,true);
        if(destination) u->SetDestination(destination,true);
        if(valid) run(rules.at(b->Type),u,b,true);
        return true;
    }
    if(t.phase==Phase::Entering) {
        if(u->InLimbo) return true;
        const auto p=u->Location;
        const auto goal=CellClass::Cell2Coord(t.last);
        const int remaining=(goal.X-p.X)*(t.last.X-t.door.X)+(goal.Y-p.Y)*(t.last.Y-t.door.Y);
        if(u->GetMapCoords()==t.last && (remaining<=64 || !valid)) {
            // Native movement carries the model across the foundation edge before hiding it.
            // A drive track left mid-step can move the graduate back under the building after Unlimbo.
            if(!FootMovement::interruptTravel(u)) {
                if(valid && now-t.since<180) return false;
                u->SetDestination(nullptr,true);u->QueueMission(Mission::Guard,true);return true;
            }
            if(!u->Limbo()) return true;
            t.phase=Phase::Inside;t.since=now;
            if(valid) buildingAnimation(b,rules.at(b->Type).animation,true);
            return false;
        }
        if(valid && now-t.since<180) return false;
        u->SetDestination(nullptr,true);u->QueueMission(Mission::Guard,true);return true;
    }
    if(!valid || !allowed(u,b)) return true;
    if(t.phase==Phase::Waiting) {
        if(t.since && now-t.since<12) return false;
        if(!run(rules.at(b->Type),u,b,false)) return true;
        auto c=door(u,b,u->GetMapCoords(),true);
        if(!c) {t.since=now;return false;}
        t.door=c->MapCoords;t.phase=Phase::Approaching;t.last=u->GetMapCoords();t.since=now;
        if(t.last!=t.door) {u->QueueMission(Mission::Move,true);u->SetDestination(c,true);}
    }
    auto at=u->GetMapCoords();
    if(at!=t.door) {
        if(at!=t.last) {t.last=at;t.since=now;}
        if(now-t.since<180) return false;
        u->SetDestination(nullptr,true);u->QueueMission(Mission::Guard,true);return true;
    }
    if(!run(rules.at(b->Type),u,b,false)) return true;
    auto inside=interior(b,t.door);
    if(!inside) return true;
    t.phase=Phase::Entering;t.last=inside->MapCoords;t.since=now;
    u->QueueMission(Mission::Move,true);
    u->SetDestination(inside,true);
    u->Locomotor->Move_To(inside->GetCoordsWithBridge());
    return false;
}
void tick() {
    for(auto it=queues.begin();it!=queues.end();) {
        auto& q=it->second;
        if(!q.empty() && advance(it->first,q.front(),Unsorted::CurrentFrame)) q.erase(q.begin());
        if(q.empty()) it=queues.erase(it);else ++it;
    }
}
}
