#include "../../../src/Starfall.cpp"
#include "../../../modules/ActSp/GroundDocks.h"

namespace FreightTest {
constexpr CellStruct source{65,72},home{53,72};
void check(bool ok,const char* label) {
    std::ofstream("logistics.log",std::ios::app)<<(ok?"PASS ":"FAIL ")<<label<<"\n";
    if(!ok) TerminateProcess(GetCurrentProcess(),2);
}
void checkBuildingRow(BuildingClass* building,int parts) {
    auto tactical=TacticalClass::Instance;
    auto camera=tactical->TacticalPos;
    auto origin=building->GetCoords();
    tactical->TacticalPos=TacticalClass::CoordsToScreen(origin)-Point2D{200,150};
    check(building->Select(),"selected the warehouse");
    auto center=tactical->CoordsToClient(origin).first;
    RectangleStruct row{center.X-20,center.Y+8,40,4};
    DSurface::Temp->FillRect(&row,0);
    Logistics::draw();
    for(int i=0;i<10;++i) {
        Point2D pixel{row.X+4*i+1,row.Y+1};
        auto expected=i<parts?Drawing::RGB_To_Int(0,255,0):i<parts+2?Drawing::RGB_To_Int(255,188,48):Drawing::RGB_To_Int(64,64,64);
        check(DSurface::Temp->GetPixel(&pixel)==expected,"building cargo pip matches actual stock");
    }
    building->Deselect();
    tactical->TacticalPos=camera;
}
}
DEFINE_HOOK(0x55B4EB,CheckLogistics,5) {
    using namespace FreightTest;
    int frame=Unsorted::CurrentFrame;
    static bool reload=GetFileAttributesA("reload.flag")!=INVALID_FILE_ATTRIBUTES;
    static int stage=0,blockerId=0,released=-1;
    if(frame<24) return 0;
    auto owner=HouseClass::CurrentPlayer;
    auto b=MapClass::Instance.GetCellAt(home)->GetBuilding();
    auto s=MapClass::Instance.GetCellAt(source)->GetBuilding();
    if(!b || !s) {check(false,"stations remain on map");return 0;}
    if(frame==24 && !reload) check(b->Owner==owner && s->Owner==owner,"map transfers both stations to player one");
    if(frame>2600) {
        for(auto [id,t]:Logistics::trips) std::ofstream("logistics.log",std::ios::app)<<id<<" home="<<t.home<<" src="<<t.source<<" berth="<<t.berth<<" load="<<t.loaded<<" units="<<t.units<<" blocked="<<t.blocked<<"\n";
        check(false,"timed out");return 0;
    }
    if(!Logistics::stations.contains(b->UniqueID)) return 0;
    auto& stock=Logistics::stations.at(b->UniqueID).bins.at("Parts").stock;
    int supply=Logistics::stations.at(s->UniqueID).bins.at("Parts").stock;
    int cargo=0,booked=0;std::vector<int> lots;
    for(auto [id,t]:Logistics::trips) if(t.home==int(b->UniqueID) && t.units) {
        lots.push_back(t.units);booked+=t.units;if(t.loaded) cargo+=t.units;
    }
    if(!reload && !stage && booked) {
        std::sort(lots.begin(),lots.end());
        check(lots==std::vector<int>{2,4},"six requested as four plus two");stage=1;
        checkBuildingRow(b,0);
        auto blocker=GroundDocks::spawn(b,UnitTypeClass::Find("MTNK"));
        check(blocker!=nullptr,"placed a blocking vehicle on the delivery berth");
        blockerId=blocker->UniqueID;
    }
    if(!reload && stage && cargo && !stock) {
        int arrived=0;std::set<int> spots;
        for(auto truck:UnitClass::Array) {
            auto it=Logistics::trips.find(truck->UniqueID);
            if(it==Logistics::trips.end() || it->second.waitCell<0) continue;
            auto at=truck->GetMapCoords();
            if(it->second.waitCell==at.Y*512+at.X) {++arrived;spots.insert(it->second.waitCell);}
        }
        if(arrived!=2) return 0;
        check(spots.size()==2,"two loaded trucks approached separate waiting cells while the berth was occupied");
        std::ofstream("queue-blocker.txt")<<blockerId;
        check(cargo+supply==12,"stock debited on pickup");
        check(ScenarioClass::SaveGame("Saved Games\\Logistics.sav",L"Logistics"),"saved in transit");
        TerminateProcess(GetCurrentProcess(),0);
    }
    if(reload && !stage) {
        check(cargo>0 && supply+cargo+stock==12 && booked+stock==6,"restored shipment and reservations");stage=1;
    }
    if(reload && stage==1 && released<0 && frame%15==4) {
        std::ifstream("queue-blocker.txt")>>blockerId;
        TargetClass obj;obj.m_ID=blockerId;obj.m_RTTI=static_cast<unsigned char>(AbstractType::Abstract);
        auto blocker=obj.As_Unit();check(blocker!=nullptr,"restored the blocking vehicle");
        grantToUnit(b,PassiveGrant{{"freezedepot"},30});
        tickStates();
        blocker->UnInit();released=frame+30;
    }
    if(reload && released>=0 && frame==released-10) {
        check(Stasis::frozen(b) && !b->GetNthLink(0) && !stock && cargo==6 && booked==6,
            "frozen depot preserves cargo and pauses docking");
    }
    if(reload && released>=0 && frame==released+2) {
        check(b->GetNthLink(0)!=nullptr && b->GetNthLink(0)->UniqueID!=blockerId,
            "waiting truck claimed the freed berth before the next dispatch pass");
    }
    if(reload && stage==1 && stock==6 && !booked) {
        check(supply==6,"delivered exactly six");
        checkBuildingRow(b,6);
        stock=0;stage=2;
    }
    if(reload && stage==2 && booked==6 && !cargo) {
        for(auto u:UnitClass::Array) {
            auto it=Logistics::trips.find(u->UniqueID);
            if(it!=Logistics::trips.end() && it->second.units==4) {
                u->UnInit();stage=3;break;
            }
        }
    }
    if(reload && stage==3 && stock==6 && !booked) {
        check(supply==0,"surviving carrier fulfilled released reservation");
        TerminateProcess(GetCurrentProcess(),0);
    }
    return 0;
}
