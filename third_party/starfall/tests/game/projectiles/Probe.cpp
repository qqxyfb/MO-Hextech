#include "../../../src/Starfall.cpp"

namespace {
bool samplingVoxel=false;
const BYTE* scaledPixels=nullptr;
int rasterWidth=0;
int explosionWidth(AnimClass* anim) {
    auto surface=DSurface::Temp;
    Point2D pos{220,200};
    RectangleStruct area{40,20,360,360};
    surface->FillRect(&area,0x39E7);
    anim->DrawIt(&pos,&area);
    const int pitch=surface->GetPitch();
    const BYTE* pixels=static_cast<const BYTE*>(surface->Lock(area.X,area.Y));
    if(!pixels) return 0;
    int left=area.Width,right=-1;
    for(int y=0;y<area.Height;++y) {
        auto row=reinterpret_cast<const WORD*>(pixels+y*pitch);
        for(int x=0;x<area.Width;++x) if(row[x]!=0x39E7) {left=std::min(left,x);right=std::max(right,x);}
    }
    surface->Unlock();
    return std::max(0,right-left+1);
}
}
// Runs after the production frame hook in the isolated test DLL.
DEFINE_HOOK(0x4AF2A7,SF_TestIndexedVoxelSurface,6) {
    if(samplingVoxel && R->Stack<DWORD>(0x20)==0x46B24D) {
        auto src=R->Stack<Surface*>(0x24);
        rasterWidth=src->GetWidth();
        scaledPixels=static_cast<const BYTE*>(src->Lock(0,0));
        src->Unlock();
    }
    return 0;
}
DEFINE_HOOK(0x55B4EB, SF_IntegrationTestFrame, 5) {
    static const bool enabled=GetFileAttributesA("Starfall.test")!=INVALID_FILE_ATTRIBUTES;
    if(!enabled) return 0;
    const int f=Unsorted::CurrentFrame;
    if(GetFileAttributesA("reload.flag")==INVALID_FILE_ATTRIBUTES && (f==25 || f==26 || f==27)) {
        UnitClass* shooter=nullptr,* victim=nullptr,* control=nullptr;
        for(auto u:UnitClass::Array) {
            if(!shooter && !_stricmp(u->Type->ID,"MTNK")) shooter=u;
            if(!victim && !_stricmp(u->Type->ID,"TTNK")) victim=u;
            if(!control && !_stricmp(u->Type->ID,"HTNK")) control=u;
        }
        if(!shooter || !victim || !control) return 0;
        std::ofstream log("probe.log",std::ios::app);
        if(f==25) {
            auto hp=shooter->Health;
            shooter->Health=shooter->Type->Strength/2;
            tickStates();
            if(VisualScale::percent(shooter->UniqueID)==150 && std::abs(projectileState[shooter->UniqueID]-0.75)<0.01)
                log<<"PASS independent health scale formulas\n";
            shooter->Health=hp;
            tickStates();
            capture("onkill",shooter,victim,shooter,victim,0);
            dispatch();
            log<<"shooter "<<shooter->UniqueID<<" state "<<projectileState[shooter->UniqueID]<<" base "<<projectileBase[shooter->UniqueID]<<" unit model "<<VisualScale::percent(shooter->UniqueID)<<"\n";
        }
        if(f==26) {
            auto wh=WarheadTypeClass::Find("AP");
            float orig=wh->CellSpread;
            wh->CellSpread=1;
            auto at=victim->GetCoords(); at.X+=480;
            auto cell=MapClass::Instance.GetCellAt(at);
            auto bt=WeaponTypeClass::Find("105mm")->Projectile;
            for(auto u:{control,shooter}) {
                auto b=bt->CreateBullet(cell,u,100,wh,10,false);
                b->SetLocation(at);
                int hp=victim->Health;
                if(u==shooter) {projectileBase.erase(shooter->UniqueID);projectileState.erase(shooter->UniqueID);}
                auto it=VisualScale::projectiles.find(b->UniqueID);
                log<<"created "<<(it==VisualScale::projectiles.end()?100:it->second)<<" at distance "<<victim->GetCoords().DistanceFrom(at)<<"\n";
                b->Detonate(at);
                log<<"explosions after impact "<<VisualScale::explosions.size()<<"\n";
                log<<"damage "<<hp-victim->Health<<" restored "<<wh->CellSpread<<" stack "<<spreadScopes.size()<<"\n";
                b->UnInit();
            }
            wh->CellSpread=orig;
            projectileBase[shooter->UniqueID]=200;

        }
        if(f==27) {
            auto wh=WarheadTypeClass::Find("AP");
            bool shp=false,vxl=false;
            for(auto t:BulletTypeClass::Array) {
                if(!t->Voxel && _stricmp(t->ID,"Cannon")) continue;
                if(t->Inviso || (t->Voxel?(vxl || !t->MainVoxel.VXL):(shp || !t->Image))) continue;
                auto b=t->CreateBullet(victim,shooter,1,wh,8,false);
                b->SetWeaponType(WeaponTypeClass::Find("105mm"));
                auto at=shooter->GetCoords();at.Z+=300;
                b->MoveTo(at,{2,1,0});
                Point2D pos{200,150};
                RectangleStruct bounds=DSurface::ViewBounds;
                log<<"draw "<<t->ID<<" voxel "<<t->Voxel<<"\n"<<std::flush;
                b->DrawIt(&pos,&bounds);
                if(t->Voxel) {
                    CCINIClass::INI_Rules->WriteString(t->ID,"Voxel.FastScale","yes");
                    VisualScale::clearSprites();
                    auto sample=[&](int percent) {
                        VisualScale::projectiles[b->UniqueID]=percent;
                        scaledPixels=nullptr;samplingVoxel=true;
                        b->DrawIt(&pos,&bounds);
                        samplingVoxel=false;
                        return std::pair{scaledPixels,rasterWidth};
                    };
                    const auto first=sample(148),large=sample(300);
                    b->Velocity={2,1.01,0};
                    const auto nearby=sample(152);
                    if(first.first && first==nearby && large.second>first.second &&
                       large.first!=first.first && VisualScale::projectiles.at(b->UniqueID)==152)
                        log<<"PASS bucketed VXL raster reused across scale and heading\n";
                    VisualScale::projectiles[b->UniqueID]=300;
                    auto bench=[&](const char* mode) {
                        CCINIClass::INI_Rules->WriteString(t->ID,"Voxel.FastScale",mode);
                        VisualScale::clearSprites();
                        b->DrawIt(&pos,&bounds);
                        LARGE_INTEGER begin,end,freq;
                        QueryPerformanceFrequency(&freq);
                        QueryPerformanceCounter(&begin);
                        for(int i=0;i<512;++i) b->DrawIt(&pos,&bounds);
                        QueryPerformanceCounter(&end);
                        return (end.QuadPart-begin.QuadPart)*1.e6/freq.QuadPart/512;
                    };
                    double exact[5],fast[5];
                    for(int i=0;i<5;++i) {
                        if(i%2) {fast[i]=bench("yes");exact[i]=bench("no");}
                        else {exact[i]=bench("no");fast[i]=bench("yes");}
                    }
                    std::sort(exact,exact+5);std::sort(fast,fast+5);
                    log<<"voxel 300% repeated pose us/draw exact "<<exact[2]<<" fast "<<fast[2]<<"\n";
                }
                if(t->Voxel) vxl=true;else shp=true;
            }
            grantToUnit(control,PassiveGrant{{"probemodelchange","probeshotchange"},-1});
            capture("onpromote",control,nullptr,control,control,0);
            dispatch();
            log<<"saved "<<ScenarioClass::SaveGame("Saved Games\\ProjectileScale.sav",L"ProjectileScale")<<"\n";
        }
    }
    static bool boot=true;
    if(boot) {std::ofstream("probe.log",std::ios::app)<<"boot "<<f<<" base "<<projectileBase.size()<<" shots "<<VisualScale::projectiles.size()<<"\n";boot=false;}
    if(f==28) {
        std::ofstream log("probe.log",std::ios::app);
        for(auto u:UnitClass::Array) {
            auto body=VisualScale::base.find(u->UniqueID);
            auto shot=projectileBase.find(u->UniqueID);
            if(body!=VisualScale::base.end() && shot!=projectileBase.end() &&
               std::abs(body->second-101.5)<0.00001 && std::abs(shot->second-97.75)<0.00001)
                log<<"PASS fractional permanent body and shot scales\n";
        }
        for(auto anim:AnimClass::Array) {
            auto saved=VisualScale::explosions.extract(anim->UniqueID);
            if(saved.empty()) continue;
            int native=explosionWidth(anim);
            VisualScale::explosions.insert(std::move(saved));
            int scaled=explosionWidth(anim);
            log<<"explosion widths "<<native<<" "<<scaled<<"\n";
            if(native>0 && std::abs(native*3-scaled)<=2) {log<<"PASS triple explosion width\n";break;}
        }
        for(auto b:BulletClass::Array) if(VisualScale::projectiles.contains(b->UniqueID))
            log<<"live "<<b->Type->ID<<" "<<VisualScale::projectiles.at(b->UniqueID)<<"\n";
    }
    if(f>=150) {
        std::ofstream("probe.log",std::ios::app)<<"completed "<<f<<"\n";
        TerminateProcess(GetCurrentProcess(),0);
    }
    return 0;
}
