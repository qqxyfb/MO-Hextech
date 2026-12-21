constexpr wchar_t orderStreamName[]=L"Starfall.UnitOrders";
bool saveUnitOrders(IStorage* storage) {
    Writer w;
    w.word(7);w.word(static_cast<DWORD>(UnitOrders::orders.size()));
    for(const auto& [id,o]:UnitOrders::orders) {
        w.word(id);w.str(o.id);w.word(o.owner);w.word(o.center.X);w.word(o.center.Y);w.word(o.radius);
        w.word(o.target?o.target->UniqueID:0);w.word(o.nextScan);w.word(o.fired);w.word(o.missile);
        w.word(o.lastCell.X);w.word(o.lastCell.Y);w.word(o.lastMoved);
    }
    w.word(static_cast<DWORD>(FixedWing::flights.size()));
    for(const auto& [id,route]:FixedWing::flights) {
        w.word(id);w.word(route.center.X);w.word(route.center.Y);w.word(route.leg);w.word(route.target);
    }
    w.word(static_cast<DWORD>(Stun::timers.size()));
    for(const auto& [id,time]:Stun::timers) {
        w.word(id);w.word(time.start);w.word(time.duration);
    }
    w.word(static_cast<DWORD>(ForceMove::scriptTilts.size()));
    for(const auto& [id,tilt]:ForceMove::scriptTilts) {
        w.word(id);w.real(tilt.pitch);w.real(tilt.roll);
    }
    w.word(static_cast<DWORD>(Training::queues.size()));
    for(const auto& [host,queue]:Training::queues) {
        w.word(host);w.word(static_cast<DWORD>(queue.size()));
        for(const auto& t:queue) {
            w.word(t.unit);w.word(t.house);w.word(static_cast<DWORD>(t.phase));
            w.word(t.door.X);w.word(t.door.Y);w.word(t.last.X);w.word(t.last.Y);w.word(t.since);
        }
    }
    IStream* stream=nullptr;
    if(FAILED(storage->CreateStream(orderStreamName,STGM_CREATE|STGM_WRITE|STGM_SHARE_EXCLUSIVE,0,0,&stream))) return false;
    ULONG written=0;
    auto size=static_cast<ULONG>(w.bytes.size());
    bool ok=SUCCEEDED(stream->Write(w.bytes.data(),size,&written)) && written==size && SUCCEEDED(stream->Commit(STGC_DEFAULT));
    stream->Release();return ok;
}
bool loadUnitOrders(IStorage* storage) {
    IStream* stream=nullptr;
    HRESULT hr=storage->OpenStream(orderStreamName,nullptr,STGM_READ|STGM_SHARE_EXCLUSIVE,0,&stream);
    if(hr==STG_E_FILENOTFOUND) {Training::queues.clear();UnitOrders::orders.clear();FixedWing::flights.clear();Stun::timers.clear();ForceMove::scriptTilts.clear();return true;}
    if(FAILED(hr)) return false;
    STATSTG stat{};ULONG got=0;
    bool ok=SUCCEEDED(stream->Stat(&stat,STATFLAG_NONAME)) && stat.cbSize.QuadPart<=16*1024*1024;
    vector<BYTE> bytes(ok?stat.cbSize.LowPart:0);
    ok=ok && SUCCEEDED(stream->Read(bytes.data(),static_cast<ULONG>(bytes.size()),&got)) && got==bytes.size();
    stream->Release();
    Reader r{bytes};
    const auto version=r.word();
    if(!ok || version<1 || version>7) return false;
    auto count=r.word();
    Objects objects;
    if(count) for(auto unit:TechnoClass::Array) if(alive(unit)) objects.emplace(unit->UniqueID,unit);
    decltype(UnitOrders::orders) restored;
    for(;count && r.ok;--count) {
        DWORD id=r.word();
        UnitOrders::Order o;
        o.id=r.str();o.owner=static_cast<int>(r.word());
        auto x=r.word(),y=r.word();o.radius=static_cast<int>(r.word());
        auto target=r.word();o.nextScan=r.word();auto fired=r.word(),missile=r.word();
        if(version>=2) {
            auto lastX=r.word(),lastY=r.word();o.lastMoved=r.word();
            if(lastX>=512 || lastY>=512) return false;
            o.lastCell={static_cast<short>(lastX),static_cast<short>(lastY)};
        }
        if(!r.ok || !id || o.id.empty() || x>=512 || y>=512 || o.radius<1 || o.radius>128 || fired>1 || missile>1) return false;
        o.center={static_cast<short>(x),static_cast<short>(y)};
        o.unit=findLive(objects,id);o.target=findLive(objects,target);o.fired=fired && o.target;o.missile=missile!=0;
        if(o.unit && !restored.emplace(id,std::move(o)).second) return false;
    }
    decltype(FixedWing::flights) flights;
    if(version>=3) for(auto n=r.word();n && r.ok;--n) {
        auto id=r.word(),x=r.word(),y=r.word(),leg=r.word(),target=r.word();
        if(!id || x>=512 || y>=512 || leg>=8 ||
           !flights.emplace(id,FixedWing::Flight{{short(x),short(y)},leg,target}).second) return false;
    }
    decltype(Stun::timers) stuns;
    if(version>=4) for(auto n=r.word();n && r.ok;--n) {
        auto id=r.word(),start=r.word(),duration=r.word();
        if(!id || !duration || duration>INT_MAX ||
           !stuns.emplace(id,GrantTime{start,static_cast<int>(duration)}).second) return false;
    }
    decltype(ForceMove::scriptTilts) tilts;
    if(version>=5) for(auto n=r.word();n && r.ok;--n) {
        auto id=r.word();
        ForceMove::ScriptTilt tilt{r.real(),r.real()};
        if(!id || std::abs(tilt.pitch)>180 || std::abs(tilt.roll)>180 ||
           !tilts.emplace(id,tilt).second) return false;
    }
    decltype(Training::queues) training;
    std::set<DWORD> trainees;
    if(version>=6) for(auto n=r.word();n && r.ok;--n) {
        auto host=r.word(),size=r.word();
        if(!host || training.contains(host) || size>65536) return false;
        auto& queue=training[host];
        for(;size && r.ok;--size) {
            auto unit=r.word(),house=r.word(),phase=r.word();
            auto dx=r.word(),dy=r.word(),lx=r.word(),ly=r.word(),since=r.word();
            if(!unit || house>127 || phase>(version>=7?3u:2u) || dx>=512 || dy>=512 || lx>=512 || ly>=512 || !trainees.insert(unit).second) return false;
            queue.push_back({unit,int(house),static_cast<Training::Phase>(phase),{short(dx),short(dy)},{short(lx),short(ly)},since});
        }
    }
    if(!r.ok || r.pos!=bytes.size()) return false;
    training.swap(Training::queues);
    ForceMove::scriptTilts.swap(tilts);
    Stun::timers.swap(stuns);
    FixedWing::flights.swap(flights);
    UnitOrders::orders.swap(restored);return true;
}
