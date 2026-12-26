// 通用状态 / 区域场 / 光环系统（P1）
// 所有数值均为基点倍率：slow/firepower/vulnerable/damage。
// 同类来源取最强值，状态/场/光环之间相乘；到期帧由核心帧号驱动，保证双端一致。
struct StatusEntry { int seat=0; hex::Id kind; int valueBP=10000; hex::Frame expire=0; };
struct FieldEntry {
    int seat=0; hex::Id kind; CellStruct cell{}; int radius=0;
    int valueBP=10000; hex::Frame expire=0; bool friendly=false;
};
struct UnitEffectMods {
    int speedBP=10000, firepowerBP=10000, damageTakenBP=10000, damageDealtBP=10000;
};
std::map<std::pair<hex::Key,hex::Id>,StatusEntry> gStatuses;
std::vector<FieldEntry> gFields;
std::map<hex::Key,UnitEffectMods> gEffectMods;
int gStatusLogs=0;
unsigned gCryoSeats=0;
std::map<hex::Key,hex::runtime::CryoShot> gCryoShots;
std::vector<hex::runtime::CryoField> gCryoFields;

static std::optional<hex::runtime::CryoShot> cryoSource(void* ptr) {
    if(!gCryoSeats || !ptr || gState!=State::Active || !gDriver || !gCatalog) return {};
    auto* source=static_cast<TechnoClass*>(ptr);
    if(!source->Owner) return {};
    const int seat=seatOf(source->Owner);
    if(seat<0 || !(gCryoSeats&(1u<<seat))) return {};
    auto* type=source->GetTechnoType();
    if(!type) return {};
    const auto owner=hex::House(seat);
    const auto cloud=hex::runtime::cryoFor(*gCatalog,gDriver->current().view(owner),type->ID,
        hex::productTraits(categoryOf(type),productTags(seat,type)));
    if(!cloud.active()) return {};
    const std::string_view model=type->ID;
    return hex::runtime::CryoShot{owner,cloud,model=="GACRYO",source->UniqueID,
        model=="BEAG" || model=="BLZZ" || model=="VENTREX"};
}
static void addCryo(const hex::runtime::CryoShot& shot,const void* coords) {
    if(!coords || gState!=State::Active || !gDriver || shot.seat>=gHouses.size()) return;
    const auto& pos=*static_cast<const CoordStruct*>(coords);
    if(pos.X<0 || pos.Y<0 || pos.X>=512*256 || pos.Y>=512*256) return;
    const auto cell=CellClass::Coord2Cell(pos);
    const auto frame=gDriver->current().frame();
    for(auto it=gCryoFields.rbegin();it!=gCryoFields.rend();++it) {
        if(shot.mine && it->shot.mine && shot.mineId==it->shot.mineId) return;
        if(it->shot.seat==shot.seat && it->x==cell.X && it->y==cell.Y &&
           it->expire==frame+1+shot.cloud.duration) {
            if(shot.mine) it->shot=shot;
            return;
        }
    }
    gCryoFields.emplace_back(shot,cell.X,cell.Y,frame);
    if(gStatusLogs<60) {
        ++gStatusLogs;
        log("cryo house="+std::to_string(shot.seat)+" cell="+std::to_string(cell.X)+","+
            std::to_string(cell.Y)+" speedBP="+std::to_string(shot.cloud.speedBP)+
            " until="+std::to_string(gCryoFields.back().expire));
    }
}

static bool strongerBPKind(const hex::Id& kind) {
    return kind=="slow" || kind=="damage";
}
static int mergeBP(const hex::Id& kind,int a,int b) {
    if(a<=10000 && b<=10000) return std::min(a,b);
    return strongerBPKind(kind) ? std::min(a,b) : std::max(a,b);
}
static void applyEffectMod(UnitEffectMods& mods,const hex::Id& kind,int bp) {
    if(bp==10000 || bp<1) return;
    if(kind=="slow") mods.speedBP=int(std::int64_t(mods.speedBP)*bp/10000);
    else if(kind=="firepower") mods.firepowerBP=int(std::int64_t(mods.firepowerBP)*bp/10000);
    else if(kind=="vulnerable") mods.damageTakenBP=int(std::int64_t(mods.damageTakenBP)*bp/10000);
    else if(kind=="damage") mods.damageDealtBP=int(std::int64_t(mods.damageDealtBP)*bp/10000);
}
static const UnitEffectMods& effectModsFor(hex::Key id) {
    static const UnitEffectMods neutral;
    auto it=gEffectMods.find(id);
    return it==gEffectMods.end()?neutral:it->second;
}
static void addStatus(TechnoClass* target,int seat,const hex::Id& kind,int valueBP,int duration) {
    if(target && kind=="slow" && target->WhatAmI()==AbstractType::Infantry && target->Owner) {
        int h=seatOf(target->Owner);
        if(h>=0 && h<int(gHouses.size())) for(auto& g:gDriver->current().view(hex::House(h)).grants)
            if(g.card=="HX_A_INF_20") {duration=(duration+1)/2;break;}
    }
    if(!target || !gDriver || kind.empty() || duration<=0 || valueBP<1) return;
    const auto key=std::make_pair(target->UniqueID,kind);
    const auto expire=gDriver->current().frame()+duration;
    auto it=gStatuses.find(key);
    if(it==gStatuses.end()) gStatuses[key]=StatusEntry{seat,kind,valueBP,expire};
    else {
        it->second.valueBP=mergeBP(kind,it->second.valueBP,valueBP);
        it->second.expire=std::max(it->second.expire,expire);
    }
    if(gStatusLogs<60) {
        ++gStatusLogs;
        log("status add unit="+std::to_string(target->UniqueID)+" kind="+kind+
            " bp="+std::to_string(valueBP)+" until="+std::to_string(expire));
    }
}
static void addField(int seat,const hex::Id& kind,CellStruct cell,int radius,
                     int valueBP,int duration,bool friendly) {
    if(!gDriver || kind.empty() || radius<=0 || duration<=0 || valueBP<1) return;
    FieldEntry f;
    f.seat=seat; f.kind=kind; f.cell=cell; f.radius=radius; f.valueBP=valueBP;
    f.expire=gDriver->current().frame()+duration; f.friendly=friendly;
    gFields.push_back(f);
    if(gFields.size()>256) gFields.erase(gFields.begin());
    if(gStatusLogs<60) {
        ++gStatusLogs;
        log("field add house="+std::to_string(seat)+" kind="+kind+
            " cell="+std::to_string(cell.X)+","+std::to_string(cell.Y)+
            " radius="+std::to_string(radius)+" bp="+std::to_string(valueBP)+
            " friendly="+std::to_string(friendly)+" until="+std::to_string(f.expire));
    }
}
static void onHitEffects(TechnoClass* attacker,TechnoClass* victim) {
    if(!gDriver || !gCatalog || gState!=State::Active || !attacker || !victim ||
       !attacker->Owner || !victim->Owner) return;
    auto* at=attacker->GetTechnoType();
    auto* vt=victim->GetTechnoType();
    if(!at || !vt) return;
    const int attackerSeat=seatOf(attacker->Owner);
    const int victimSeat=seatOf(victim->Owner);
    if(attackerSeat<0 || victimSeat<0) return;
    const auto attCat=categoryOf(at), vicCat=categoryOf(vt);
    const auto attTraits=hex::productTraits(attCat,productTags(attackerSeat,at));
    const auto vicTraits=hex::productTraits(vicCat,productTags(victimSeat,vt));
    for(const auto& g:gDriver->current().view(hex::House(attackerSeat)).grants) {
        if(!gCatalog->all().count(g.card)) continue;
        const auto& card=gCatalog->at(g.card);
        if(card.onHitStatus.empty() && card.onHitFieldKind.empty()) continue;
        if(!card.source.matches(at->ID,attTraits) || !card.target.matches(vt->ID,vicTraits)) continue;
        if(!card.onHitStatus.empty())
            addStatus(victim,attackerSeat,card.onHitStatus,card.onHitStatusValueBP,card.onHitStatusDuration);
        if(!card.onHitFieldKind.empty()) {
            const auto cell=victim->GetMapCoords();
            if(cell.X>=0 && cell.Y>=0 && cell.X<=511 && cell.Y<=511)
                addField(attackerSeat,card.onHitFieldKind,cell,card.onHitFieldRadius,
                         card.onHitFieldValueBP,card.onHitFieldDuration,card.onHitFieldFriendly);
        }
    }
}
struct StatusUnitInfo {
    TechnoClass* unit=nullptr; int seat=-1; CellStruct cell{};
    hex::Category category=hex::Category::Other; hex::Id model; std::vector<hex::Id> traits;
};
static void applyStatusFields(hex::Frame now,bool hasAuras) {
    gEffectMods.clear();
    for(auto it=gStatuses.begin();it!=gStatuses.end();)
        if(it->second.expire<=now) it=gStatuses.erase(it); else ++it;
    gFields.erase(std::remove_if(gFields.begin(),gFields.end(),[now](const FieldEntry& f){return f.expire<=now;}),gFields.end());
    gCryoFields.erase(std::remove_if(gCryoFields.begin(),gCryoFields.end(),
        [now](const auto& f){return f.expire<=now;}),gCryoFields.end());
    if(!hasAuras && gStatuses.empty() && gFields.empty() && gCryoFields.empty()) return;
    std::vector<StatusUnitInfo> units;
    std::set<hex::Key> alive;
    for(auto* unit:TechnoClass::Array) {
        if(!unit || !unit->IsAlive || !unit->Owner || !unit->GetTechnoType()) continue;
        const int seat=seatOf(unit->Owner);
        if(seat<0) continue;
        auto* type=unit->GetTechnoType();
        const auto cell=unit->GetMapCoords();
        if(cell.X<0 || cell.Y<0 || cell.X>511 || cell.Y>511) continue;
        if(!gStatuses.empty()) alive.insert(unit->UniqueID);
        if(!hasAuras && gFields.empty() && gCryoFields.empty()) continue;
        const auto category=categoryOf(type);
        StatusUnitInfo u;
        u.unit=unit; u.seat=seat; u.cell=cell; u.category=category;
        if(hasAuras) {
            u.model=type->ID;
            u.traits=hex::productTraits(category,productTags(seat,type));
        }
        units.push_back(std::move(u));
    }
    for(auto it=gStatuses.begin();it!=gStatuses.end();)
        if(!alive.count(it->first.first)) it=gStatuses.erase(it); else ++it;
    // A blast affects occupants of the area starting on the next simulation frame.
    if(!gCryoFields.empty()) for(const auto& u:units) {
        const auto* unit=u.unit;
        const bool mobile=unit->IsOnMap && !unit->InLimbo && unit->Health>0 &&
            (unit->AbstractFlags & AbstractFlags::Foot)!=AbstractFlags::None;
        if(!mobile) continue;
        if(unit->IsInAir()) continue;
        hex::runtime::CryoMods mods;
        for(const auto& field:gCryoFields) {
            auto* owner=gHouses[field.shot.seat];
            const bool enemy=owner!=unit->Owner && !owner->IsAlliedWith(unit->Owner) &&
                !unit->Owner->IsAlliedWith(owner);
            if(field.contains(now,u.cell.X,u.cell.Y,enemy,mobile)) {
                mods.include(field.shot.cloud,u.category==hex::Category::Infantry);
                for(const auto& g:gDriver->current().view(field.shot.seat).grants)
                    mods.takenBP=std::max(mods.takenBP,hex::runtime::cloudVulnerability(
                        g.card=="HX_PA_CRYO_01",g.card=="HX_PA_CRYO_10",g.card=="HX_PA_CRYO_20"));
            }
        }
        if(mods.speedBP==10000 && mods.takenBP==10000) continue;
        auto& out=gEffectMods[unit->UniqueID];
        out.speedBP=mods.speedBP;
        out.damageTakenBP=mods.takenBP;
    }
    // 状态：每个单位每种 kind 取最强值
    for(const auto& [key,st]:gStatuses)
        applyEffectMod(gEffectMods[key.first],st.kind,st.valueBP);
    // 区域场：同类叠加取最强，再应用到范围内单位
    std::map<hex::Key,std::map<hex::Id,int>> fieldMods;
    static const bool useSpatialFields=[] {
        char v[8]{};
        return !(GetEnvironmentVariableA("HEX_SPATIAL",v,sizeof(v))==1 && v[0]=='0');
    }();
    auto applyFieldToUnit=[&](const FieldEntry& f,const StatusUnitInfo& u,HouseClass* owner) {
        const int dx=int(u.cell.X)-int(f.cell.X), dy=int(u.cell.Y)-int(f.cell.Y);
        if(dx*dx+dy*dy>f.radius*f.radius) return;
        const bool allied=owner->IsAlliedWith(u.unit->Owner);
        if(f.friendly ? !allied : allied) return;
        auto& byKind=fieldMods[u.unit->UniqueID];
        auto it=byKind.find(f.kind);
        if(it==byKind.end()) byKind[f.kind]=f.valueBP;
        else it->second=mergeBP(f.kind,it->second,f.valueBP);
    };
    if(useSpatialFields && !gFields.empty()) {
        hex::runtime::SpatialIndex targets(units.size(),gFields.size(),[&](size_t i) {
            return std::pair{units[i].cell.X,units[i].cell.Y};
        });
        for(const auto& f:gFields) {
            auto* owner=gHouses[f.seat];
            if(!owner) continue;
            targets.visit(f.cell.X,f.cell.Y,f.radius,[&](size_t i) {
                applyFieldToUnit(f,units[i],owner);
                return true;
            });
        }
    } else {
        for(const auto& f:gFields) {
            auto* owner=gHouses[f.seat];
            if(!owner) continue;
            for(const auto& u:units) applyFieldToUnit(f,u,owner);
        }
    }
    for(const auto& [id,byKind]:fieldMods)
        for(const auto& [kind,bp]:byKind) applyEffectMod(gEffectMods[id],kind,bp);
    if(!hasAuras) return;
    // 光环：每张卡按来源选择器找发射单位，按目标选择器找受影响单位，同类取最强
    std::map<hex::Key,std::map<hex::Id,int>> auraMods;
    for(size_t h=0;h<gHouses.size() && h<8;++h) {
        auto* owner=gHouses[h];
        if(!owner) continue;
        for(const auto& g:gDriver->current().view(hex::House(h)).grants) {
            if(!gCatalog || !gCatalog->all().count(g.card)) continue;
            const auto& card=gCatalog->at(g.card);
            if(card.auraRadius<=0) continue;
            std::vector<const StatusUnitInfo*> emitters;
            for(const auto& u:units)
                if(u.seat==int(h) && card.auraSource.matches(u.model,u.traits)) emitters.push_back(&u);
            if(emitters.empty()) continue;
            for(const auto& u:units) {
                const bool allied=owner->IsAlliedWith(u.unit->Owner);
                if(card.auraEnemy ? allied : !allied) continue;
                if(!card.auraTarget.matches(u.model,u.traits)) continue;
                int layers=0;
                for(const auto* e:emitters) {
                    const int dx=int(u.cell.X)-int(e->cell.X), dy=int(u.cell.Y)-int(e->cell.Y);
                    if(dx*dx+dy*dy<=card.auraRadius*card.auraRadius) {if(++layers>=(card.id=="HX_PA_ROB_21"?2:1)) break;}
                }
                if(!layers) continue;
                auto& byKind=auraMods[u.unit->UniqueID];
                auto add=[&](const hex::Id& kind,int bp) {
                    if(bp==10000) return;
                    auto it=byKind.find(kind);
                    if(it==byKind.end()) byKind[kind]=bp;
                    else it->second=mergeBP(kind,it->second,bp);
                };
                add("slow",card.auraSpeedBP);
                add("firepower",card.auraFirepowerBP);
                add("vulnerable",layers==2?card.auraDamageTakenBP*card.auraDamageTakenBP/10000:card.auraDamageTakenBP);
                add("damage",card.auraDamageDealtBP);
            }
        }
    }
    for(const auto& [id,byKind]:auraMods)
        for(const auto& [kind,bp]:byKind) applyEffectMod(gEffectMods[id],kind,bp);
}
