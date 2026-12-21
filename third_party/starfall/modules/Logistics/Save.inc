// Included next to the other scenario streams in Savegame.inc.
constexpr wchar_t logisticsStream[]=L"Starfall.Logistics";
bool saveLogistics(IStorage* storage) {
    Writer w;
    w.word(5);w.word(static_cast<DWORD>(Logistics::stations.size()));
    for(auto& [id,s]:Logistics::stations) {
        w.word(id);w.word(static_cast<DWORD>(s.bins.size()));
        for(auto& [item,bin]:s.bins) {w.str(item);w.word(bin.stock);w.word(bin.ordering);}
        w.word(s.workerHouse);w.word(static_cast<DWORD>(s.workers.size()));
        for(auto slot:s.workers) {w.word(slot.id);w.word(slot.ready);}
    }
    w.word(static_cast<DWORD>(Logistics::trips.size()));
    for(auto& [id,t]:Logistics::trips) {
        w.word(id);w.word(t.home);w.word(t.source);w.word(t.berth);w.word(t.departing);
        w.str(t.item);w.word(t.units);w.word(t.loaded);w.word(t.blocked);w.word(t.bestDistance);w.word(t.avoid);w.word(t.retry);
        w.word(t.collected);w.word(t.harvestCell);w.word(t.harvestDue);
        w.word(t.artCell);w.word(t.artStart);w.word(t.waitCell);
    }
    IStream* stream=nullptr;
    if(FAILED(storage->CreateStream(logisticsStream,STGM_CREATE|STGM_WRITE|STGM_SHARE_EXCLUSIVE,0,0,&stream))) return false;
    ULONG written=0,size=static_cast<ULONG>(w.bytes.size());
    bool ok=SUCCEEDED(stream->Write(w.bytes.data(),size,&written)) && written==size && SUCCEEDED(stream->Commit(STGC_DEFAULT));
    stream->Release();return ok;
}
bool loadLogistics(IStorage* storage) {
    IStream* stream=nullptr;
    auto hr=storage->OpenStream(logisticsStream,nullptr,STGM_READ|STGM_SHARE_EXCLUSIVE,0,&stream);
    if(hr==STG_E_FILENOTFOUND) {Logistics::stations.clear();Logistics::trips.clear();Logistics::restoreHarvesters();return true;}
    if(FAILED(hr)) return false;
    STATSTG stat{};ULONG got=0;
    bool ok=SUCCEEDED(stream->Stat(&stat,STATFLAG_NONAME)) && stat.cbSize.QuadPart<=64*1024*1024;
    vector<BYTE> bytes(ok?stat.cbSize.LowPart:0);
    ok=ok && SUCCEEDED(stream->Read(bytes.data(),static_cast<ULONG>(bytes.size()),&got)) && got==bytes.size();
    stream->Release();
    Reader r{bytes};auto version=r.word();
    if(!ok || (version<1 || version>5)) return false;
    decltype(Logistics::stations) stations;
    decltype(Logistics::trips) trips;
    std::set<int> roster;
    for(auto n=r.word();n && r.ok;--n) {
        auto [it,created]=stations.try_emplace(r.word());
        if(!created) return false;
        for(auto k=r.word();k && r.ok;--k) {
            auto item=r.str(100);int stock=int(r.word());auto ordering=r.word();
            if(item.empty() || stock<0 || stock>1000000 || ordering>1 ||
               !it->second.bins.emplace(item,Logistics::Bin{stock,ordering!=0}).second) return false;
        }
        if(version>=3) {
            it->second.workerHouse=int(r.word());
            auto slots=r.word();
            if(slots>1000000 || slots>(bytes.size()-r.pos)/8) return false;
            for(unsigned j=0;j<slots;++j) {
                int id=int(r.word());auto ready=r.word();
                if(id<0 || (id && (ready || !roster.insert(id).second))) return false;
                it->second.workers.push_back({id,ready});
            }
        }
    }
    for(auto n=r.word();n && r.ok;--n) {
        auto [it,created]=trips.try_emplace(r.word());
        if(!created) return false;
        auto& t=it->second;
        t.home=r.word();t.source=r.word();t.berth=r.word();t.departing=r.word();
        t.item=r.str(100);t.units=r.word();auto loaded=r.word();t.loaded=loaded!=0;
        t.blocked=r.word();t.bestDistance=r.word();t.avoid=r.word();t.retry=r.word();
        if(version>=2) {
            t.collected=r.word();t.harvestCell=r.word();t.harvestDue=r.word();
            if(t.collected<0 || t.harvestCell< -1 || t.harvestCell>=512*512 ||
               (t.harvestCell>=0 && (t.loaded || !t.source || t.collected>=t.units)) ||
               (t.harvestCell<0 && (t.harvestDue || t.collected))) return false;
        }
        if(version>=4) {
            t.artCell=int(r.word());t.artStart=r.word();
            if(t.artCell< -1 || t.artCell>=512*512) return false;
        } else if(t.harvestCell>=0) {
            t.artCell=t.harvestCell;t.artStart=Unsorted::CurrentFrame;
        }
        if(version>=5) {
            t.waitCell=int(r.word());
            if(t.waitCell< -1 || t.waitCell>=512*512 || (t.waitCell>=0 && (!t.home || !t.loaded))) return false;
        }
        if(loaded>1 || t.units<0 || t.units>1000000 || (t.units>0)!=!t.item.empty() ||
           (t.loaded && (!t.units || t.source)) || (t.units && !t.loaded && (!t.home || !t.source))) return false;
    }
    if(!r.ok || r.pos!=bytes.size()) return false;
    Logistics::stations.swap(stations);Logistics::trips.swap(trips);Logistics::restoreHarvesters();return true;
}
