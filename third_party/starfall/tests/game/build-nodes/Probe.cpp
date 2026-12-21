#include "../../../src/Starfall.cpp"
#include <DisplayClass.h>
#include <FactoryClass.h>
#include "../../../src/MountedAsset.h"

namespace {
void check(bool ok,const char* name) {
    std::ofstream("build-nodes.log",std::ios::app)<<(ok?"PASS ":"FAIL ")<<name<<'\n';
    if(!ok) TerminateProcess(GetCurrentProcess(),2);
}
}
DEFINE_HOOK(0x55B4EB,ActSp_TestBuildNodes,5) {
    if(Unsorted::CurrentFrame!=28) return 0;
    auto house=HouseClass::CurrentPlayer;
    auto type=BuildingTypeClass::Find("GAPILL");
    CellStruct site{69,68},nodeCell{67,68};
    auto pos=MapClass::Instance.GetCellAt(nodeCell)->GetCoords();
    auto preview=[&](BuildingTypeClass* product){
        return DisplayClass::Instance.PassesProximityCheck(product,house->ArrayIndex,product->GetFoundationData(false),&site);
    };
    check(!preview(type),"isolated site");
    auto tank=static_cast<UnitClass*>(UnitTypeClass::Find("AMCV")->CreateObject(house));
    check(tank->Unlimbo(pos,DirType::North) && preview(type),"grounded node");
    check(!preview(BuildingTypeClass::Find("ATESLA")),"building whitelist");
    check(tank->Limbo() && !preview(type),"removed node");
    auto air=static_cast<UnitClass*>(UnitTypeClass::Find("ZEP")->CreateObject(house));
    check(air->Unlimbo(pos,DirType::North),"placed Kirov");
    air->SetHeight(768);
    check(air->IsInAir() && preview(type),"airborne Kirov node");
    CellStruct blockedCell{72,68};
    auto plant=BuildingTypeClass::Find("GAPOWR");
    auto foe=HouseClass::FindByPlayerAt(HouseClass::PlayerAtB);
    auto aiSite=[](HouseClass* owner,BuildingTypeClass* t,CellStruct at) {
        return reinterpret_cast<bool(__thiscall*)(HouseClass*,BuildingTypeClass*,CellStruct*)>(0x50B760)(owner,t,&at);
    };
    {
        check(foe && foe!=house,"other house fixture");
        auto cell=MapClass::Instance.GetCellAt(site);
        auto spacer=cell->BaseSpacerOfHouses;
        cell->BaseSpacerOfHouses|=1u<<house->ArrayIndex;
        check(aiSite(house,type,site),"unrestricted AI fixture");
        check(type->CanPlaceHere(&site,house),"unrestricted foundation fixture");
        check(BuildingSpawn::createAt(BuildingTypeClass::Find("GAPOWR"),house,blockedCell),"prohibit fixture");
        check(!preview(type) && !type->CanPlaceHere(&site,house),"exclusion vetoes preview and foundation");
        check(!aiSite(house,type,site),"AI rejects excluded site");
        cell->BaseSpacerOfHouses=spacer;
        check(!PlacementExclusion::blocked(type,foe,site) && PlacementExclusion::blocked(type,house,site),"self filter uses issuing house");
        check(PlacementExclusion::blocked(type,house,{68,68}) && !PlacementExclusion::blocked(type,house,{67,68}),"inclusive four cell limit");
        check(PlacementExclusion::blocked(type,house,{70,65}) && !PlacementExclusion::blocked(type,house,{69,65}),"diagonal disk boundary");
        auto w=plant->GetFoundationWidth();
        check(w>1 && PlacementExclusion::blocked(plant,foe,{short(69-w),68}) &&
            !PlacementExclusion::blocked(plant,foe,{short(68-w),68}),"nearest foundation default same type all houses");
        check(!PlacementExclusion::blocked(BuildingTypeClass::Find("GACNST"),house,site),"unconfigured building unaffected");
        auto blocker=MapClass::Instance.GetCellAt(blockedCell)->GetBuilding();
        auto& view=DisplayClass::Instance;
        auto tactical=TacticalClass::Instance;
        auto ground=MapClass::Instance.GetCellAt(site);
        auto pos0=tactical->TacticalPos;
        auto prev=view.CurrentBuilding;auto prevType=view.CurrentBuildingType;
        auto center0=view.CurrentFoundation_CenterCell,offset0=view.CurrentFoundation_TopLeftOffset;
        auto data0=view.CurrentFoundation_Data;
        ground->Unshroud();MapClass::Instance.GetCellAt(blockedCell)->Unshroud();
        tactical->TacticalPos=tactical->CoordsToScreen(ground->GetCoords())-Point2D{200,160};
        view.CurrentBuilding=blocker;view.CurrentBuildingType=type;
        view.CurrentFoundation_CenterCell=site;view.CurrentFoundation_TopLeftOffset={0,0};
        view.CurrentFoundation_Data=type->GetFoundationData(false);
        auto sample=[&]() {
            auto surface=DSurface::Temp;
            RectangleStruct rect{165,140,70,40};
            surface->FillRect(&rect,0);
            PlacementExclusion::draw();
            std::set<int> colors;
            for(int x=188;x<212;++x) for(int y=156;y<164;++y) {
                Point2D point{x,y};
                if(auto pixel=surface->GetPixel(&point)) colors.insert(pixel);
            }
            return colors;
        };
        auto colors=sample();
        check(colors.size()==2,"default red and gray fill pixels");
        PlacementExclusion::configure(type,"4","GAPOWR,NAPOWR","Self","missing-exclusion.shp");
        check(sample()==colors,"missing SHP falls back to stripes");
        PlacementExclusion::configure(type,"4","GAPOWR,NAPOWR","Self","piff.shp");
        auto custom=sample();
        check(!custom.empty() && custom!=colors,"native SHP replaces stripes");
        // Override the default by filename alone, as a mod would at startup.
        PlacementExclusion::clear();
        auto tile=Resources::builtinBytes(403,1024*1024);
        check(Resources::validPackedGlyph(tile),"default tile present in Starfall.mix");
        auto header=reinterpret_cast<const SHPFile*>(tile.data())->GetFrameHeader(0);
        size_t row=header.Offset;
        for(int y=0;y<header.Height;++y) {
            const auto end=row+tile[row]+256u*tile[row+1];
            for(size_t i=row+2;i<end;) {
                if(tile[i]) tile[i++]=50;
                else i+=2;
            }
            row=end;
        }
        std::ofstream("sfexcl.shp",std::ios::binary).write(reinterpret_cast<const char*>(tile.data()),tile.size());
        PlacementExclusion::configure(type,"4","GAPOWR,NAPOWR","Self","");
        check(sample().size()==1,"same-name loose exclusion tile overrides the pack");
        view.CurrentBuilding=prev;view.CurrentBuildingType=prevType;
        view.CurrentFoundation_CenterCell=center0;view.CurrentFoundation_TopLeftOffset=offset0;
        view.CurrentFoundation_Data=data0;tactical->TacticalPos=pos0;
        check(blocker->Limbo() && preview(type),"node works after exclusion removed");
    }
    auto yardType=BuildingTypeClass::Find("GACNST");
    check(BuildingSpawn::createAt(yardType,house,{59,65}),"yard");
    auto yard=MapClass::Instance.GetCellAt(CellStruct{59,65})->GetBuilding();
    auto factory=YRMemory::AllocateChecked(sizeof(FactoryClass));
    auto queue=reinterpret_cast<FactoryClass*(__thiscall*)(void*)>(0x4C98B0)(factory);
    queue->Owner=house;
    auto product=static_cast<BuildingClass*>(type->CreateObject(house));
    queue->SetObject(product);
    house->SetPrimaryFactory(queue,AbstractType::BuildingType,false,BuildCat::Combat);
    yard->Factory=queue;
    auto place=[&] {
        reinterpret_cast<bool(__thiscall*)(HouseClass*,AbstractType,int,bool,const CellStruct*)>(0x4FB0E0)(
            house,AbstractType::BuildingType,type->ArrayIndex,false,&site);
    };
    check(BuildingSpawn::createAt(plant,house,blockedCell),"new blocker before commit");
    place();
    check(!MapClass::Instance.GetCellAt(site)->GetBuilding() && queue->Object==product,"exclusion rejects stale paid order");
    check(MapClass::Instance.GetCellAt(blockedCell)->GetBuilding()->Limbo(),"removed late blocker");
    check(air->Limbo() && !preview(type),"Kirov left");
    place();
    check(!MapClass::Instance.GetCellAt(site)->GetBuilding() && queue->Object==product,"stale placement rejected");
    check(tank->Unlimbo(pos,DirType::North),"returned ground node");
    place();
    check(MapClass::Instance.GetCellAt(site)->GetBuilding()==product,"paid placement");
    TerminateProcess(GetCurrentProcess(),0);
    return 0;
}
