namespace ActSp::Decoys {
struct Spec { int duration=30, chance=75, radius=0; };
struct Launcher { unsigned ready=0; bool right=true; std::set<DWORD> active; };
struct Flare {
    DWORD owner;
    int remaining;
    DWORD batch;
    std::set<DWORD> followers;
};
struct Batch {
    CoordStruct center;
    int house, radius, chance;
    std::set<DWORD> active, tried;
};
struct Chase { DWORD flare; CoordStruct last; };
std::unordered_map<WeaponTypeClass*,Spec> weapons;
std::map<DWORD,Launcher> launchers;
std::map<DWORD,Flare> flares;
std::map<DWORD,Chase> chases;
std::unordered_map<DWORD,BulletClass*> liveBullets;
std::map<DWORD,Batch> batches;
std::map<std::pair<int,int>,std::set<DWORD>> zones;
std::set<DWORD> wideZones;
std::unordered_map<DWORD,DWORD> shotTargets;
std::map<DWORD,std::map<DWORD,BulletClass*>> incoming;
bool pendingMapBind=false;

// Index fixed fields in eight-cell buckets; unusually large fields occupy one entry.
template<class F> void indexZone(const Batch& batch,F update) {
    auto bucket=[](int center,int delta) {
        return int(std::clamp<long long>(static_cast<long long>(center)+delta,0,512*256-1))/(8*256);
    };
    int x0=bucket(batch.center.X,-batch.radius),x1=bucket(batch.center.X,batch.radius);
    int y0=bucket(batch.center.Y,-batch.radius),y1=bucket(batch.center.Y,batch.radius);
    if((x1-x0+1)*(y1-y0+1)>64) {update(wideZones);return;}
    for(int y=y0;y<=y1;++y) for(int x=x0;x<=x1;++x) {
        auto key=std::make_pair(x,y);
        auto& ids=zones[key];update(ids);
        if(ids.empty()) zones.erase(key);
    }
}
void dropThreat(DWORD id) {
    auto entry=shotTargets.find(id);
    if(entry==shotTargets.end()) return;
    auto group=incoming.find(entry->second);
    group->second.erase(id);
    if(group->second.empty()) incoming.erase(group);
    shotTargets.erase(entry);
}
void track(BulletClass* b,DWORD target) {
    auto found=shotTargets.find(b->UniqueID);
    if(found!=shotTargets.end() && found->second==target) return;
    dropThreat(b->UniqueID);
    shotTargets.emplace(b->UniqueID,target);
    incoming[target].emplace(b->UniqueID,b);
}

bool enabled() {return !weapons.empty();}
bool isLauncher(WeaponTypeClass* weapon) {return enabled() && weapons.contains(weapon);}
bool isFlare(DWORD id) {return !flares.empty() && flares.contains(id);}
void forgetUnit(DWORD id) {
    launchers.erase(id);
    if(auto group=incoming.find(id);group!=incoming.end()) {
        for(auto [shot,b]:group->second) shotTargets.erase(shot);
        incoming.erase(group);
    }
}
void reset() {weapons.clear();launchers.clear();flares.clear();chases.clear();liveBullets.clear();batches.clear();zones.clear();wideZones.clear();incoming.clear();shotTargets.clear();pendingMapBind=false;}

bool integer(std::string value,int min,int max,int& result) {
    value=trim(value);
    auto [end,error]=std::from_chars(value.data(),value.data()+value.size(),result);
    return error==std::errc{} && end==value.data()+value.size() && result>=min && result<=max;
}
void bind(WeaponTypeClass* weapon,const std::optional<string>& flag,const std::optional<string>& life,
          const std::optional<string>& probability,const std::optional<string>& radius) {
    weapons.erase(weapon);
    if(!flag) return;
    const auto key=lower(trim(*flag));
    if(key=="no" || key=="false" || key=="0") return;
    Spec s;
    s.radius=weapon->Range;
    if(radius) {
        const auto value=trim(*radius);
        double cells=0;
        auto [end,err]=std::from_chars(value.data(),value.data()+value.size(),cells);
        if(err!=std::errc{} || end!=value.data()+value.size() || !std::isfinite(cells) ||
           cells<=0 || cells>INT_MAX/256.) {
            configLog(string("[")+weapon->ID+"] invalid Decoy.Range");return;
        }
        s.radius=std::max(1,int(std::round(cells*256)));
    }
    auto chance=trim(probability.value_or("75%"));
    if(chance.ends_with('%')) chance.pop_back();
    if((key!="yes" && key!="true" && key!="1") || (life && !integer(*life,1,1000000,s.duration)) ||
       !integer(chance,0,100,s.chance) || !weapon->Projectile || !weapon->Warhead || weapon->Range<=0) {
        configLog(string("[")+weapon->ID+"] invalid Decoy settings, projectile, warhead or range");
        return;
    }
    weapons.emplace(weapon,s);
}
void readRules() {
    weapons.clear();
    for(auto weapon:WeaponTypeClass::Array) {
        if(auto it=EquipmentRecipes::designs.find(weapon->ID);it!=EquipmentRecipes::designs.end()) {
            EquipmentRecipes::bindDecoy(weapon,it->second.effective);
            continue;
        }
        auto flag=TypeRecipes::configuredField(weapon,"Decoy");
        if(flag) ActSp::Decoys::bind(weapon,flag,TypeRecipes::configuredField(weapon,"Decoy.Duration"),
                      TypeRecipes::configuredField(weapon,"Decoy.Chance"),TypeRecipes::configuredField(weapon,"Decoy.Range"));
    }
}
BulletClass* byId(DWORD id) {
    auto found=liveBullets.find(id);
    return found==liveBullets.end()?nullptr:found->second;
}
void finish(DWORD id,CoordStruct last) {
    auto it=flares.find(id);
    if(it==flares.end()) return;
    if(auto owner=launchers.find(it->second.owner);owner!=launchers.end()) owner->second.active.erase(id);
    if(auto batch=batches.find(it->second.batch);batch!=batches.end()) {
        batch->second.active.erase(id);
        if(batch->second.active.empty()) {
            indexZone(batch->second,[&](auto& ids){ids.erase(batch->first);});
            batches.erase(batch);
        }
    }
    for(auto missile:it->second.followers) {
        auto chase=chases.find(missile);
        if(chase==chases.end() || chase->second.flare!=id) continue;
        chase->second={0,last};
        if(auto b=byId(missile)) {
            b->SetTarget(MapClass::Instance.TryGetCellAt(last));
            b->TargetCoords=last;
        }
    }
    flares.erase(it);
}
void forgetBullet(BulletClass* bullet) {
    liveBullets.erase(bullet->UniqueID);
    dropThreat(bullet->UniqueID);
    if(auto c=chases.find(bullet->UniqueID);c!=chases.end()) {
        if(auto f=flares.find(c->second.flare);f!=flares.end()) f->second.followers.erase(bullet->UniqueID);
        chases.erase(c);
    }
    if(isFlare(bullet->UniqueID)) finish(bullet->UniqueID,bullet->Location);
}
TechnoClass* guidedTarget(BulletClass* b) {
    if(!b->Target || !b->IsHoming() || b->Type->Inviso ||
       (b->Target->AbstractFlags&AbstractFlags::Techno)==AbstractFlags::None) return nullptr;
    auto gun=b->WeaponType;
    if(gun && (gun->IsLaser || gun->DiskLaser || gun->IsElectricBolt || gun->IsRadBeam || gun->IsRailgun ||
               gun->IsSonic || gun->IsMagBeam || gun->LimboLaunch)) return nullptr;
    auto unit=static_cast<TechnoClass*>(b->Target);
    auto house=EntityWalls::firingHouse(b);
    if(!house || !alive(unit) || !unit->Owner || house==unit->Owner || house->IsAlliedWith(unit->Owner) ||
       unit->InLimbo || !unit->IsOnMap) return nullptr;
    return unit;
}
bool covers(const Batch& batch,TechnoClass* target) {
    auto house=HouseClass::Array.GetItemOrDefault(batch.house);
    return house && target->Owner && (house==target->Owner || house->IsAlliedWith(target->Owner)) &&
        batch.center.DistanceFrom(target->GetCoords())<=batch.radius;
}
bool divert(Batch& batch,BulletClass* b) {
    auto source=EntityWalls::firingHouse(b);
    auto provider=HouseClass::Array.GetItemOrDefault(batch.house);
    if(!source || !provider || source==provider || source->IsAlliedWith(provider) ||
       !batch.tried.insert(b->UniqueID).second || batch.chance==0 || batch.active.empty()) return false;
    const int count=int(batch.active.size());
    if(batch.chance<100) {
        const auto success=1.-std::pow(1.-batch.chance/100.,count);
        if(scriptTimers.range(0,999999,Game::Seed)>=int(std::round(success*1000000))) return false;
    }
    auto choice=batch.active.begin();
    if(count>1) std::advance(choice,scriptTimers.range(0,count-1,Game::Seed));
    auto flare=byId(*choice);
    if(!flare) return false;
    b->SetTarget(flare);b->TargetCoords=flare->Location;
    b->CourseLock=false;b->CourseLockCounter=0;
    liveBullets.emplace(b->UniqueID,b);
    chases.emplace(b->UniqueID,Chase{*choice,flare->Location});
    flares.at(*choice).followers.insert(b->UniqueID);
    dropThreat(b->UniqueID);
    return true;
}
void onLaunch(BulletClass* b) {
    if(!enabled() && batches.empty()) return;
    auto target=guidedTarget(b);
    if(!target) return;
    track(b,target->UniqueID);
    if(batches.empty()) return;
    const auto pos=target->GetCoords();
    auto bucket=zones.find({pos.X/(8*256),pos.Y/(8*256)});
    auto tryZones=[&](const auto& ids) {
        for(auto id:ids) {
            auto& batch=batches.at(id);
            if(covers(batch,target) && divert(batch,b)) return true;
        }
        return false;
    };
    if(bucket!=zones.end() && tryZones(bucket->second)) return;
    tryZones(wideZones);
}
void protectIncoming(Batch& batch) {
    // Only targets with incoming missiles participate. Diverting a missile
    // removes it from this index, so finish gathering before changing targets.
    std::vector<BulletClass*> candidates;
    for(const auto& [id,group]:incoming) {
        for(auto [shot,b]:group) {
            if(!b->Target || b->Target->UniqueID!=id) continue;
            auto target=static_cast<TechnoClass*>(b->Target);
            if(!covers(batch,target)) break;
            if(guidedTarget(b)==target) candidates.push_back(b);
        }
    }
    for(auto b:candidates) divert(batch,b);
}
void launch(TechnoClass* unit,WeaponTypeClass* weapon,const Spec& s,Launcher& state) {
    auto origin=unit->GetFLH(1,CoordStruct::Empty);
    auto cell=MapClass::Instance.TryGetCellAt(origin);
    if(!cell) return;
    origin.Z=std::max(origin.Z,MapClass::Instance.GetCellFloorHeight(origin)+24);
    const double heading=unit->PrimaryFacing.Current().Raw*(Math::TwoPi/65536.);
    const double dx=std::sin(heading),dy=-std::cos(heading);
    double forward=-14;
    if((unit->AbstractFlags&AbstractFlags::Foot)!=AbstractFlags::None)
        forward+=std::clamp(static_cast<FootClass*>(unit)->GetCurrentSpeed(),0,256)*0.35;
    const int count=std::max(1,weapon->Burst);
    const int lastPair=(count-1)/2;
    DWORD batchId=0;
    int launched=0;
    for(;launched<count;++launched) {
        auto flare=weapon->Projectile->CreateBullet(cell,unit,0,weapon->Warhead,1,weapon->Bright);
        if(!flare) break;
        // Later pairs leave on progressively narrower, more rearward paths.
        const double spread=lastPair?double(launched/2)/lastPair:0.;
        const double side=(state.right?1:-1)*(22-12*spread);
        const double aft=forward-12*spread;
        const BulletVelocity velocity{dx*aft-dy*side,dy*aft+dx*side,5};
        flare->SetWeaponType(weapon);
        if(!launched) batchId=flare->UniqueID;
        flares.emplace(flare->UniqueID,Flare{unit->UniqueID,s.duration,batchId});
        if(!flare->MoveTo(origin,velocity)) {
            flares.erase(flare->UniqueID);flare->UnInit();break;
        }
        liveBullets.emplace(flare->UniqueID,flare);
        flare->Velocity=velocity;
        if(!launched) batches.emplace(batchId,Batch{unit->GetCoords(),unit->Owner->ArrayIndex,s.radius,s.chance});
        batches.at(batchId).active.insert(flare->UniqueID);
        state.active.insert(flare->UniqueID);
        state.right=!state.right;
    }
    if(!launched) return;
    state.ready=unsigned(Unsorted::CurrentFrame)+std::max(1,weapon->ROF);
    auto& batch=batches.at(batchId);
    indexZone(batch,[&](auto& ids){ids.insert(batchId);});
    protectIncoming(batch);
    playWeaponReport(weapon,unit,origin);
}
void detect(BulletClass* b) {
    auto unit=guidedTarget(b);
    if(!unit) {if(!shotTargets.empty()) dropThreat(b->UniqueID);return;}
    track(b,unit->UniqueID);
    auto mount=unit->GetWeapon(1);
    auto weapon=mount?mount->WeaponType:nullptr;
    auto spec=weapons.find(weapon);
    if(spec!=weapons.end() && b->Location.DistanceFrom(unit->GetCoords())<=weapon->Range && !unit->Deactivated && !unit->IsCrashing &&
       !unit->IsImmobilized && !unit->IsUnderEMP() && !actionLocked(unit) && !ForceMove::locked(unit)) {
        auto rule=slotRule(unit->UniqueID,1);
        if(!rule || !rule->disabled) {
            auto& state=launchers[unit->UniqueID];
            if(int(unsigned(Unsorted::CurrentFrame)-state.ready)>=0) launch(unit,weapon,spec->second,state);
        }
    }

}
void travel(BulletClass* b,const CoordStruct& next) {
    b->Mark(MarkType::Up);b->SetLocation(next);b->Mark(MarkType::Down);
    b->LastMapCoords=CellClass::Coord2Cell(next);
}
DWORD move(BulletClass* b) {
    if(!enabled() && flares.empty() && chases.empty()) return 0;
    if(auto it=flares.find(b->UniqueID);it!=flares.end()) {
        const auto pos=b->Location;
        auto& v=b->Velocity;
        CoordStruct next{pos.X+int(std::round(v.X)),pos.Y+int(std::round(v.Y)),pos.Z+int(std::round(v.Z))};
        if(!MapClass::Instance.TryGetCellAt(next) || !MapClass::Instance.IsWithinUsableArea(CellClass::Coord2Cell(next),false)) {
            finish(b->UniqueID,pos);return 0x467FAF;
        }
        const int ground=MapClass::Instance.GetCellFloorHeight(next);
        next.Z=std::max(next.Z,ground);
        travel(b,next);
        v.X*=0.94;v.Y*=0.94;v.Z=std::max(-12.,v.Z-0.8);
        if(--it->second.remaining<=0 || next.Z==ground) {finish(b->UniqueID,next);return 0x467FAF;}
        return 0x467FEE;
    }
    if(auto it=chases.find(b->UniqueID);it!=chases.end()) {
        if(it->second.flare) {
            auto flare=byId(it->second.flare);
            if(!flare) return 0;
            const auto aim=flare->Location;
            it->second.last=aim;
            const double step=std::hypot(b->Velocity.X,b->Velocity.Y,b->Velocity.Z);
            if(b->Location.DistanceFrom(aim)>std::max(32.,step)) return 0; // Keep native homing.
            // Detonate at the lure, with the original missile's attribution and warhead.
            b->SetTarget(MapClass::Instance.TryGetCellAt(aim));
            b->TargetCoords=aim;b->Detonate(aim);return 0x467FAF;
        }
        // A cell loses the altitude of an expired flare. Preserve its exact final point.
        auto aim=it->second.last,pos=b->Location;
        const double distance=pos.DistanceFrom(aim);
        const double limit=std::max(1,b->Speed);
        const double current=b->Velocity.Magnitude();
        // This path skips native homing, including its per-frame acceleration.
        const double speed=b->Type->Acceleration>0
            ? std::clamp(current+b->Type->Acceleration,1.,limit)
            : (current<=1. ? limit : current);
        auto next=aim;
        if(distance>speed) {
            const double k=speed/distance;
            b->Velocity={(aim.X-pos.X)*k,(aim.Y-pos.Y)*k,(aim.Z-pos.Z)*k};
            next={pos.X+int(std::round(b->Velocity.X)),pos.Y+int(std::round(b->Velocity.Y)),
                  pos.Z+int(std::round(b->Velocity.Z))};
        }
        auto hit=EntityWalls::scriptedImpact(b,next);
        if(hit.id && EntityWalls::applyScriptedImpact(b,hit)) return 0x467FAF;
        travel(b,next);
        if(next==aim) {b->TargetCoords=aim;b->Detonate(aim);return 0x467FAF;}
        return 0x467FEE;
    }
    detect(b);
    return 0;
}
}
