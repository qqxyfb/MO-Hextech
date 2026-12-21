#include "../../../src/Starfall.cpp"
#include <TerrainClass.h>

namespace TerrainFreightTest {
void check(bool ok,const char* message) {
    std::ofstream("terrain-freight.log",std::ios::app)<<(ok?"PASS ":"FAIL ")<<message<<"\n";
    if(!ok) TerminateProcess(GetCurrentProcess(),2);
}
constexpr CellStruct grove{60,74},second{65,74},home{53,72};
void checkMiningArt(UnitClass* truck) {
    auto tactical=TacticalClass::Instance;
    auto surface=DSurface::Temp;
    auto originalCamera=tactical->TacticalPos;
    FacingClass originalFacing(truck->PrimaryFacing);
    auto origin=truck->GetRenderCoords();
    tactical->TacticalPos=TacticalClass::CoordsToScreen(origin)-Point2D{180,140};
    auto bounds=DSurface::ViewBounds;
    auto& trip=Logistics::trips.at(truck->UniqueID);
    auto savedStart=trip.artStart;
    const Point2D center{180,140};
    // Screen-space directions of the actual HTK hull as drawn in these eight facings.
    const Point2D noses[]={{15,-7},{21,0},{15,7},{0,11},{-15,7},{-21,0},{-15,-7},{0,-11}};
    for(int dir=0;dir<8;++dir) {
        DirStruct face;face.SetFacing<8>(dir);truck->PrimaryFacing.SetCurrent(face);
        surface->FillRect(&bounds,0x4208);ZBuffer::Instance->Fill(0xFFFF);ABuffer::Instance->Fill(0x7F);
        trip.artStart=uint32_t(Unsorted::CurrentFrame)-6;
        Logistics::HarvestArt::draw();
        int count=0,sx=0,sy=0;
        for(int y=-55;y<55;++y) for(int x=-64;x<64;++x) {
            Point2D pixel{center.X+x,center.Y+y};
            if(surface->GetPixel(&pixel)!=0x4208) {++count;sx+=x;sy+=y;}
        }
        check(count>0,"the gathering graphic has visible pixels");
        auto dx=sx/double(count),dy=sy/double(count);
        auto expected=noses[dir];
        std::ofstream("position.txt",std::ios::app)<<dir<<" centroid "<<dx<<","<<dy<<" nose "<<expected.X<<","<<expected.Y<<"\n";
        check(std::hypot(dx-expected.X,dy-expected.Y)<7.0,"visible ore particles align with the vehicle nose");
        if(GetEnvironmentVariableA("STARFALL_TEST_FREIGHT_IMAGES",nullptr,0)) {
            surface->FillRect(&bounds,0x4208);ZBuffer::Instance->Fill(0xFFFF);ABuffer::Instance->Fill(0x7F);
            truck->DrawIfVisible(&bounds,true,0);
            Logistics::HarvestArt::draw();
            std::ofstream dest("truck-"+std::to_string(dir)+".ppm",std::ios::binary);
            dest<<"P6\n128 112\n255\n";
            for(int y=center.Y-56;y<center.Y+56;++y) for(int x=center.X-64;x<center.X+64;++x) {
                Point2D p{x,y};RGBClass color(surface->GetPixel(&p),true);
                dest.put(char(color.Red));dest.put(char(color.Green));dest.put(char(color.Blue));
            }
        }
    }
    trip.artStart=savedStart;truck->PrimaryFacing=originalFacing;tactical->TacticalPos=originalCamera;
}
}
DEFINE_HOOK(0x55B4EB,CheckTerrainFreight,5) {
    using namespace TerrainFreightTest;
    auto frame=Unsorted::CurrentFrame;
    if(frame<24) return 0;
    static bool load=GetFileAttributesA("reload.flag")!=INVALID_FILE_ATTRIBUTES;
    static int stage=0,salvaged=0;
    auto& map=MapClass::Instance;
    auto b=map.GetCellAt(home)->GetBuilding();
    auto first=map.GetCellAt(grove)->GetTerrain(false);
    auto other=map.GetCellAt(second)->GetTerrain(false);
    if(frame>2300) {
        for(auto [id,t]:Logistics::trips)
            std::ofstream("terrain-freight.log",std::ios::app)<<id<<" home "<<t.home<<" source "<<t.source<<" units "<<t.units<<" loaded "<<t.loaded<<"\n";
        check(false,"terrain route timed out");
    }
    if(!b || !Logistics::stations.contains(b->UniqueID)) return 0;
    int stock=Logistics::stations.at(b->UniqueID).bins.at("Timber").stock;
    int left=first && Logistics::stations.contains(first->UniqueID)?Logistics::stations.at(first->UniqueID).bins.at("Timber").stock:0;
    int loaded=0,assigned=0,visits=0;
    static std::map<int,std::pair<int,int>> nextPiece;
    static int checkpointTruck=0,checkpointDue=0;
    if(load && !stage) {
        std::ifstream checkpoint("freight-progress.txt");
        check(bool(checkpoint>>checkpointTruck>>checkpointDue),"read harvest checkpoint");
        const auto& t=Logistics::trips.at(checkpointTruck);
        check(t.collected==1 && t.harvestCell>=0 && int(t.harvestDue)==checkpointDue,"restored partial cargo and exact next harvest frame");
    }
    for(auto& [id,t]:Logistics::trips) {
        static bool checkedArt=false;
        if(!load && !checkedArt && t.harvestCell>=0) {
            for(auto truck:UnitClass::Array) if(int(truck->UniqueID)==id) {
                check(first && truck->PrimaryFacing.Current()==truck->GetTargetDirection(first),"truck faces terrain before harvesting");
                checkMiningArt(truck);
            }
            checkedArt=true;
        }
        int cargo=t.loaded?t.units:t.collected;
        loaded+=cargo;
        if(!t.loaded && first && t.source==int(first->UniqueID)) {assigned+=t.units-t.collected;++visits;}
        if(auto previous=nextPiece.find(id);previous!=nextPiece.end()) {
            const auto [before,due]=previous->second;
            if(frame>=due || cargo!=before) {
                check(frame==due && cargo==before+1,"one item at the configured frame");
                nextPiece.erase(previous);
            }
        }
        if(t.harvestCell>=0 && !nextPiece.contains(id)) {
            if(!load || stage) check(int(t.harvestDue)-frame==23,"collection interval is exactly 23 frames");
            nextPiece[id]={cargo,int(t.harvestDue)};
        }
        if(!load && stage && t.collected==1 && int(t.harvestDue)-frame==17) {
            checkpointTruck=id;checkpointDue=int(t.harvestDue);
        }
    }
    if(!load && !stage && visits==2) {
        check(assigned==6 && left==6,"reserved six across two trucks");stage=1;
    }
    if(!load && stage && checkpointTruck && loaded>0 && left>0 && left<6) {
        std::ofstream("freight-progress.txt")<<checkpointTruck<<" "<<checkpointDue;
        check(stock+loaded+left==6,"pickup debits the source on arrival");
        check(ScenarioClass::SaveGame("Saved Games\\TerrainFreight.sav",L"Terrain freight"),"saved partially harvested terrain");
        TerminateProcess(GetCurrentProcess(),0);
    }
    if(load && !stage) {
        check(left>0 && left<6 && assigned==left && loaded>0 && stock+loaded+left==6,"restored remaining stock and shipment");
        stage=1;
    }
    if(load && stage==1 && stock==8) {
        check(!first && other && other->Type==TerrainTypeClass::Find("TREE03"),"original removed and alternate terrain placed");
        check(loaded==0 && !assigned,"delivered all eight once");
        TechnoClass* holder=b;
        UnitClass* truck=nullptr;
        for(auto u:UnitClass::Array) if(Logistics::trips.contains(u->UniqueID)) {truck=u;break;}
        check(truck!=nullptr,"has a carrier for cargo actions");
        Objects objects{{b->UniqueID,b},{truck->UniqueID,truck}};
        auto event=eventSnapshot("onfire",b,truck,b,truck,0);
        auto cast=[&](const char* id) {
            check(skills.contains(id),"cargo passive registered");
            auto& skill=skills.at(id);
            return meetsEventFormula(skill,event,holder) && applyResults(skill,event,holder,objects);
        };
        check(!cast("unloadtestcargo"),"target formula rejects an empty truck");
        check(cast("loadtestcargo") && Logistics::cargoCount(b->UniqueID,"timber")==6 &&
            Logistics::cargoCount(truck->UniqueID,"timber")==2,"consume building stock and generate on the target");
        check(!cast("cargofailure") && Logistics::cargoCount(b->UniqueID,"timber")==6 &&
            Logistics::cargoCount(truck->UniqueID,"timber")==2,"insufficient stock stops the reward chain");
        check(!Logistics::changeCargo(truck,"timber",3) && Logistics::cargoCount(truck->UniqueID,"timber")==2,
            "truck refuses a batch exceeding its free space");
        check(cast("unloadtestcargo") && Logistics::cargoCount(b->UniqueID,"timber")==8 &&
            Logistics::cargoCount(truck->UniqueID,"timber")==0,"consume target cargo and refill the warehouse");
        check(!Logistics::changeCargo(b,"timber",1),"full building refuses generated cargo");
        check(cast("emptytestwarehouse") && Logistics::cargoCount(b->UniqueID,"timber")==0,"action formula empties warehouse");
        check(SpawnSite::terrain(TerrainTypeClass::Find("TREE01"),map.GetCellAt(grove)->GetCoords(),0),"planted another source");
        stage=2;
    } else if(load && stage==2 && first && left>0 && loaded>0) {
        salvaged=stock+loaded;
        nextPiece.clear();
        first->Disappear(true);first->UnInit();
        stage=3;
    } else if(load && stage==3 && !loaded && stock==salvaged) {
        check(stock>0 && stock<6 && !assigned,"lost terrain releases reservations and delivers only collected cargo");
        TerminateProcess(GetCurrentProcess(),0);
    }
    return 0;
}
