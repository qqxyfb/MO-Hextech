constexpr wchar_t decoyStreamName[]=L"ActSp.Decoys";
bool saveDecoys(IStorage* storage) {
    using namespace ActSp::Decoys;
    Writer w;
    w.word(2);w.word(DWORD(launchers.size()));
    for(const auto& [id,s]:launchers) {w.word(id);w.word(s.ready);w.word(s.right);}
    w.word(DWORD(batches.size()));
    for(const auto& [id,b]:batches) {
        w.word(id);w.word(b.center.X);w.word(b.center.Y);w.word(b.center.Z);
        w.word(b.house);w.word(b.radius);w.word(b.chance);w.word(DWORD(b.tried.size()));
        for(auto shot:b.tried) w.word(shot);
    }
    w.word(DWORD(flares.size()));
    for(const auto& [id,f]:flares) {
        w.word(id);w.word(f.owner);w.word(f.remaining);w.word(f.batch);
    }
    w.word(DWORD(chases.size()));
    for(const auto& [id,c]:chases) {
        w.word(id);w.word(c.flare);w.word(c.last.X);w.word(c.last.Y);w.word(c.last.Z);
    }
    IStream* stream=nullptr;
    if(w.bytes.size()>64*1024*1024 || FAILED(storage->CreateStream(decoyStreamName,STGM_CREATE|STGM_WRITE|STGM_SHARE_EXCLUSIVE,0,0,&stream))) return false;
    ULONG bytes=0,size=ULONG(w.bytes.size());
    bool ok=SUCCEEDED(stream->Write(w.bytes.data(),size,&bytes)) && bytes==size && SUCCEEDED(stream->Commit(STGC_DEFAULT));
    stream->Release();return ok;
}
bool loadDecoys(IStorage* storage) {
    using namespace ActSp::Decoys;
    IStream* stream=nullptr;
    auto hr=storage->OpenStream(decoyStreamName,nullptr,STGM_READ|STGM_SHARE_EXCLUSIVE,0,&stream);
    if(hr==STG_E_FILENOTFOUND) return true;
    if(FAILED(hr)) return false;
    STATSTG stat{};ULONG got=0;
    bool ok=SUCCEEDED(stream->Stat(&stat,STATFLAG_NONAME)) && stat.cbSize.QuadPart<=64*1024*1024;
    vector<BYTE> bytes(ok?stat.cbSize.LowPart:0);
    ok=ok && SUCCEEDED(stream->Read(bytes.data(),ULONG(bytes.size()),&got)) && got==bytes.size();
    stream->Release();
    Reader r{bytes};
    const auto version=r.word();
    if(!ok || (version!=1 && version!=2)) return false;
    decltype(batches) fields;
    auto readBatch=[&](DWORD id,Batch b) {
        if(!id || b.radius<=0 || b.chance<0 || b.chance>100) return false;
        for(auto n=r.word();r.ok && n--;) {auto shot=r.word();if(!shot || !b.tried.insert(shot).second) return false;}
        return r.ok && fields.emplace(id,std::move(b)).second;
    };
    decltype(launchers) units;decltype(flares) shots;decltype(chases) following;
    for(auto n=r.word();r.ok && n--;) {
        auto id=r.word(),readyFrame=r.word(),side=r.word();
        if(!id || side>1 || !units.emplace(id,Launcher{readyFrame,side!=0}).second) return false;
    }
    if(version==2) for(auto n=r.word();r.ok && n--;) {
        auto id=r.word();
        Batch b{{int(r.word()),int(r.word()),int(r.word())},int(r.word()),int(r.word()),int(r.word())};
        if(!readBatch(id,std::move(b))) return false;
    }
    for(auto n=r.word();r.ok && n--;) {
        auto id=r.word();
        Flare f{r.word(),int(r.word()),version==1?id:r.word()};
        if(!id || !f.owner || f.remaining<1 || f.remaining>1000000) return false;
        if(version==1 && !readBatch(id,Batch{{},-1,int(r.word()),int(r.word())})) return false;
        auto field=fields.find(f.batch);
        if(field==fields.end()) return false;
        field->second.active.insert(id);
        if(auto unit=units.find(f.owner);unit!=units.end()) unit->second.active.insert(id);
        if(!shots.emplace(id,std::move(f)).second) return false;
    }
    for(auto n=r.word();r.ok && n--;) {
        auto id=r.word();
        Chase c{r.word(),{int(r.word()),int(r.word()),int(r.word())}};
        if(!id || (c.flare && (!shots.contains(c.flare) || !fields.at(shots.at(c.flare).batch).tried.contains(id))) ||
           !following.emplace(id,c).second) return false;
        if(c.flare) shots.at(c.flare).followers.insert(id);
    }
    if(!r.ok || r.pos!=bytes.size()) return false;
    decltype(liveBullets) live;
    if(!shots.empty() || !following.empty()) for(auto b:BulletClass::Array)
        if(shots.contains(b->UniqueID) || following.contains(b->UniqueID)) live.emplace(b->UniqueID,b);
    if(live.size()!=shots.size()+following.size()) return false;
    for(auto& [id,b]:fields) {
        if(b.active.empty()) return false;
        if(version==1) {
            auto flare=live.at(id);
            b.center=flare->SourceCoords;
            auto owner=EntityWalls::firingHouse(flare);
            b.house=owner?owner->ArrayIndex:-1;
        }
    }
    launchers.swap(units);flares.swap(shots);chases.swap(following);liveBullets.swap(live);batches.swap(fields);
    zones.clear();wideZones.clear();incoming.clear();shotTargets.clear();
    for(const auto& [id,b]:batches) indexZone(b,[&](auto& ids){ids.insert(id);});
    if(enabled() || !batches.empty()) for(auto b:BulletClass::Array)
        if(!liveBullets.contains(b->UniqueID)) if(auto target=guidedTarget(b)) track(b,target->UniqueID);
    return true;
}
