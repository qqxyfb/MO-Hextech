#include "../../../src/Starfall.cpp"
#include <TerrainClass.h>

namespace PorterTest {
void check(bool ok,const char* message) {
    std::ofstream("infantry-freight.log",std::ios::app)<<(ok?"PASS ":"FAIL ")<<message<<"\n";
    if(!ok) TerminateProcess(GetCurrentProcess(),2);
}
InfantryClass* worker(int id) {
    TargetClass target;
    target.m_ID=id;target.m_RTTI=static_cast<unsigned char>(AbstractType::Abstract);
    return target.As_Infantry();
}
}
DEFINE_HOOK(0x55B4EB,CheckPorters,5) {
    using namespace PorterTest;
    int frame=Unsorted::CurrentFrame;
    if(frame<24) return 0;
    static bool load=GetFileAttributesA("reload.flag")!=INVALID_FILE_ATTRIBUTES;
    static int stage=0,first=0,second=0,due=0,dead=0,deathFrame=0;
    auto& map=MapClass::Instance;
    auto b=map.GetCellAt(CellStruct{53,72})->GetBuilding();
    auto supplier=map.GetCellAt(CellStruct{65,72})->GetBuilding();
    if(frame>2200) {
        for(auto& [id,t]:Logistics::trips) {
            auto u=worker(id);auto cell=u?u->GetMapCoords():CellStruct{};
            std::ofstream("infantry-freight.log",std::ios::app)<<id<<" at "<<cell.X<<","<<cell.Y<<" home "<<t.home<<" src "<<t.source<<" cargo "<<t.units<<" partial "<<t.collected<<" stage "<<stage<<"\n";
        }
        check(false,"worker delivery timed out");
    }
    if(stage==4) {
        if(!Logistics::trips.contains(first) && !Logistics::trips.contains(second)) {
            check(worker(first) && worker(second),"released workers when home was removed");
            TerminateProcess(GetCurrentProcess(),0);
        }
        return 0;
    }
    if(!b || !supplier || !Logistics::stations.contains(b->UniqueID)) return 0;
    auto& station=Logistics::stations.at(b->UniqueID);
    auto& slots=station.workers;
    if(slots.size()!=2) return 0;
    static std::map<int,std::set<int>> shovelFrames;
    for(auto slot:slots) {
        auto u=worker(slot.id);
        auto trip=Logistics::trips.find(slot.id);
        if(!u || trip==Logistics::trips.end()) continue;
        if(trip->second.harvestCell>=0) {
            TargetClass src;src.m_RTTI=static_cast<unsigned char>(AbstractType::Abstract);src.m_ID=trip->second.source;
            auto source=src.As_Terrain();
            if(!source || u->PrimaryFacing.Current().GetFacing<8>()!=u->GetTargetDirection(source).GetFacing<8>()) {
                std::ofstream("infantry-freight.log",std::ios::app)<<"frame "<<frame<<" heading "<<u->PrimaryFacing.Current().Raw
                    <<" source "<<(source?int(u->GetTargetDirection(source).Raw):-1)<<" desired "<<u->PrimaryFacing.Desired().Raw<<"\n";
                check(false,"porter faces the terrain while shoveling");
            }
            const auto& art=u->Type->Sequence->GetSequence(Sequence::Shovel);
            int drawn=reinterpret_cast<int(__thiscall*)(InfantryClass*)>(0x518D80)(u);
            if(drawn<art.StartFrame ||
               drawn>=art.StartFrame+7*art.FacingMultiplier+art.CountFrames) check(false,"rendered the native shovel sequence");
            shovelFrames[slot.id].insert(art.FacingMultiplier>0?(drawn-art.StartFrame)%art.FacingMultiplier:drawn-art.StartFrame);
        } else if(trip->second.loaded && u->SequenceAnim==Sequence::Shovel) check(false,"finished shoveling on return");
    }
    if(!load && stage==0 && slots[0].id && slots[1].id) {
        first=slots[0].id;second=slots[1].id;
        check(first!=second && worker(first) && worker(second) && !worker(first)->GetCell()->GetBuilding() && !worker(second)->GetCell()->GetBuilding(),"two attached workers outside the building");
        stage=1;
    }
    if(!load && stage==1) for(auto slot:slots) {
        auto& t=Logistics::trips.at(slot.id);
        if(t.collected==1 && t.harvestCell>=0) {
            check(shovelFrames[slot.id].size()>=2,"shovel drawing advances during collection");
            check(Logistics::cargoCount(slot.id,"timber")==1 && !Logistics::changeCargo(worker(slot.id),"tools",1),
                "reserved pieces do not count and a porter carries one item type");
            check(Logistics::changeCargo(worker(slot.id),"timber",-1) && Logistics::changeCargo(b,"timber",1),
                "consume one partially harvested piece and generate one at home");
            std::ofstream("porter-checkpoint.txt")<<first<<" "<<second<<" "<<slot.id<<" "<<t.harvestDue;
            check(ScenarioClass::SaveGame("Saved Games\\InfantryFreight.sav",L"Infantry freight"),"saved infantry during harvesting");
            TerminateProcess(GetCurrentProcess(),0);
        }
    }
    if(load && !stage) {
        int picking=0;
        std::ifstream("porter-checkpoint.txt")>>first>>second>>picking>>due;
        auto t=Logistics::trips.at(picking);
        check(slots[0].id==first && slots[1].id==second && t.collected==0 && t.harvestCell>=0 && int(t.harvestDue)==due &&
              Logistics::cargoCount(b->UniqueID,"timber")==1,"restored the edited cargo, workforce and next harvest time");
        stage=1;
    }
    if(load && stage==1 && station.bins.at("Timber").stock==4 && station.bins.at("Tools").stock==2) {
        check(!map.GetCellAt(CellStruct{60,74})->GetTerrain(false) && !Logistics::stations.at(supplier->UniqueID).bins.at("Tools").stock &&
              !b->Type->NumberOfDocks && !supplier->Type->NumberOfDocks && !b->ContainsLink(worker(first)) && !b->ContainsLink(worker(second)),
              "delivered from tree and supply building without docks");
        dead=first;deathFrame=frame;worker(first)->UnInit();stage=2;
    } else if(stage==2 && slots[0].id && slots[0].id!=dead) {
        first=slots[0].id;
        check(frame>=deathFrame+60 && worker(first) && slots[1].id==second,"lost worker replaced after delay");
        check(b->SetOwningHouse(HouseClass::FindNeutral(),false),"transferred the warehouse");
        stage=3;
    } else if(stage==3 && worker(first)->Owner==b->Owner && worker(second)->Owner==b->Owner) {
        check(slots[0].id==first && slots[1].id==second,"original workers follow captured home");
        b->UnInit();stage=4;
    }
    return 0;
}
