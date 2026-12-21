#include "../../../src/Starfall.cpp"
#include "../../../modules/Logistics/Flight.h"
#include <TerrainClass.h>

namespace AirFreightTest {
void check(bool ok,const char* text) {
    std::ofstream("air-freight.log",std::ios::app)<<(ok?"PASS ":"FAIL ")<<text<<"\n";
    if(!ok) TerminateProcess(GetCurrentProcess(),2);
}
}
DEFINE_HOOK(0x55B4EB,CheckAirFreight,5) {
    using namespace AirFreightTest;
    int frame=Unsorted::CurrentFrame;
    if(frame<30) return 0;
    static bool load=GetFileAttributesA("reload.flag")!=INVALID_FILE_ATTRIBUTES;
    static bool airborne=false,landed=false,hovered=false,restored=false;
    auto home=MapClass::Instance.GetCellAt(CellStruct{53,72})->GetBuilding();
    auto source=MapClass::Instance.GetCellAt(CellStruct{65,72})->GetBuilding();
    if(!home || !source || !Logistics::stations.contains(home->UniqueID)) {
        if(frame>75) check(false,"registered air freight depots");
        return 0;
    }
    auto& bins=Logistics::stations.at(home->UniqueID).bins;
    int timber=bins.at("Timber").stock,tools=bins.at("Tools").stock;
    int supply=Logistics::stations.at(source->UniqueID).bins.at("Tools").stock;
    int flying=0,onBoard=0;
    for(auto unit:UnitClass::Array) {
        auto it=Logistics::trips.find(unit->UniqueID);
        if(it==Logistics::trips.end()) continue;
        const auto& trip=it->second;
        auto jet=Logistics::Flight::motor(unit);
        if(!jet) check(false,"jumpjet locomotor present");
        auto at=unit->GetMapCoords();
        if(unit->IsInAir()) airborne=true;
        if(trip.loaded && unit->IsInAir()) ++flying;
        if(trip.item=="Tools" && trip.loaded) onBoard+=trip.units;
        if(frame%90==0) std::ofstream("air-freight.log",std::ios::app)<<frame<<" "<<unit->Type->ID<<" "<<at.X<<","<<at.Y<<" alt "<<unit->GetHeight()<<" state "<<int(jet->State)<<" mission "<<int(unit->CurrentMission)<<" goal "<<jet->DestinationCoords.X/256<<","<<jet->DestinationCoords.Y/256<<" berth "<<trip.berth<<" wait "<<trip.waitCell<<" item "<<trip.item<<" "<<trip.collected<<"/"<<trip.units<<" load "<<trip.loaded<<" stock "<<timber<<","<<tools<<"\n";
        if(trip.harvestCell>=0) {
            auto tree=MapClass::Instance.GetCellAt(CellStruct{60,74})->GetTerrain(false);
            if(!tree || jet->LocomotionFacing.Current().GetFacing<8>()!=unit->GetTargetDirection(tree).GetFacing<8>())
                check(false,"air carrier faces the source throughout harvest");
            if(unit->Type->BalloonHover && jet->State==JumpjetLocomotionClass::Hovering && unit->IsInAir()) hovered=true;
            if(!unit->Type->BalloonHover && jet->State==JumpjetLocomotionClass::Grounded && !unit->IsInAir()) landed=true;
        }
    }
    if(frame>60 && Logistics::trips.size()!=2) check(false,"registered both Jumpjet vehicles");
    if(load && !restored) {
        check(timber==4 && tools+onBoard+supply==4 && onBoard>0,"restored flight cargo and inventory");
        restored=true;
    }
    if(!load && timber==4 && onBoard && flying) {
        check(airborne && landed && hovered,"landed and hovering vehicles collected from terrain");
        check(ScenarioClass::SaveGame("Saved Games\\AirFreight.sav",L"Air freight"),"saved during the return flight");
        TerminateProcess(GetCurrentProcess(),0);
    }
    if(load && timber==4 && tools==4) {
        check(!supply && !onBoard,"delivered both cargo types once");
        TerminateProcess(GetCurrentProcess(),0);
    }
    if(frame>2200) check(false,"air freight finished within time");
    return 0;
}
