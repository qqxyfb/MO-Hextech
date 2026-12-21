void checkShieldGrid(BulletClass* probe) {
    using namespace ProjectileShield;
    const auto saved=active;
    std::vector<Provider> providers;
    std::vector<UnitClass*> units;
    auto type=UnitTypeClass::Find("MTNK");
    for(int y=0;y<10 && units.size()<40;++y) for(int x=0;x<8 && units.size()<40;++x) {
        CellStruct pos{short(49+4*x),short(62+3*y)};
        if(!MapClass::Instance.IsWithinUsableArea(pos,false) || cell(pos)->FirstObject) continue;
        auto u=static_cast<UnitClass*>(type->CreateObject(guard->Owner));
        if(!u->Unlimbo(cell(pos)->GetCoords(),DirType::North)) {u->UnInit();continue;}
        units.push_back(u);
        providers.push_back({u,{1.5,0,1,false}});
    }
    check(units.size()==40,"placed shield grid fixtures");
    // Two differently configured spheres on the same unit share a contact point.
    providers.push_back({units.front(),{8,0,0.8,true}});
    providers.push_back({units.front(),{8,0,0.25,true}});
    using Segment=std::pair<CoordStruct,CoordStruct>;
    std::vector<Segment> shots;
    for(auto u:units) {
        const auto p=u->GetCoords();
        shots.emplace_back(p+CoordStruct{-2100,0,0},p+CoordStruct{0,0,0});
        shots.emplace_back(p+CoordStruct{1600,1400,0},p+CoordStruct{-500,-400,100});
        shots.emplace_back(p+CoordStruct{0,0,2400},p);
    }
    const auto p=units.front()->GetCoords();
    shots.emplace_back(p+CoordStruct{-256,2048,0},p+CoordStruct{256,2048,0});
    shots.emplace_back(CoordStruct{INT_MIN,INT_MIN,0},CoordStruct{INT_MAX,INT_MAX,0});
    ProjectileShield::clear();
    active=providers;
    ShieldGrid sample;
    auto linear=[&](auto visit){for(const auto& item:active) visit(item);};
    size_t candidates=0;
    for(size_t i=0;i<shots.size();++i) {
        auto [from,to]=shots[i];
        sample.visit(from,to,[&](const Provider&){++candidates;});
        auto h=first(probe,from,to);
        const auto expected=intersectShields(gun,gun->Owner,false,from,to,linear);
        if(h.guard!=expected.guard || h.fraction!=expected.fraction || h.point!=expected.point ||
           h.multiplier!=expected.multiplier) check(false,"shield grid agrees with linear intersections");
    }
    auto overlap=first(probe,shots.front().first,shots.front().second);
    check(overlap.guard==units.front() && overlap.multiplier==0.25 &&
        candidates<shots.size()*providers.size(),"shield grid agrees with linear intersections");
    std::ofstream("blocker.log",std::ios::app)<<"shield candidates "<<candidates<<" of "<<shots.size()*providers.size()
        <<" across "<<shots.size()<<" queries and "<<providers.size()<<" shields\n";
    // Force the production grid warm, then cross several sectors in the same frame.
    auto mover=units.front();
    auto destination=cell({90,76})->GetCoords();
    auto entry=destination+CoordStruct{2049,0,0};
    check(!first(probe,entry,destination).guard,"empty destination before shield relocation");
    mover->SetLocation(destination);
    auto hit=first(probe,entry,destination);
    check(hit.guard==mover && hit.multiplier==0.25,"relocated shield is indexed in same frame");
    check(!first(probe,p+CoordStruct{-2049,0,0},p+CoordStruct{-2047,0,0}).guard,"old shield sector cleared");
    forget(mover);
    check(!first(probe,entry,destination).guard,"removed shield disappears from warm grid");
    mover->SetLocation(p);
    for(size_t count:{4u,12u,24u,32u,42u}) {
        ProjectileShield::clear();
        active.assign(providers.begin(),providers.begin()+count);
        auto bench=[&](bool indexed) {
            uint64_t checksum=0;
            auto start=std::chrono::steady_clock::now();
            for(int frame=0;frame<80;++frame) {
                sample.invalidate();
                for(const auto& [from,to]:shots) {
                    auto h=intersectShields(gun,gun->Owner,false,from,to,[&](auto visit){
                        if(indexed) sample.visit(from,to,visit);
                        else linear(visit);
                    });
                    if(h.guard) checksum+=h.guard->UniqueID;
                }
            }
            const auto elapsed=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-start).count();
            std::ofstream("blocker.log",std::ios::app)<<"shield bench "<<count<<" "<<(indexed?"grid":"linear")
                <<" queries "<<shots.size()*80<<" ms "<<elapsed<<"\n";
            return checksum;
        };
        auto baseline=bench(false);
        check(bench(true)==baseline,"shield workload checksum");
    }
    ProjectileShield::clear();
    active=saved;
    for(auto u:units) u->UnInit();
}
