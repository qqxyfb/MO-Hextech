#include "../../../src/Starfall.cpp"
#include "../WindowMouse.h"
#include <TacticalClass.h>
#include <WWMouseClass.h>
#include "../../../modules/ActSp/DirectControlKeys.h"

namespace {
void check(bool ok,const char* label) {
    std::ofstream("control.log",std::ios::app)<<(ok?"PASS ":"FAIL ")<<label<<std::endl;
    if(!ok) TerminateProcess(GetCurrentProcess(),2);
}
void key(unsigned k,bool down) {
    auto keyboard=WWKeyboardClass::Instance;
    auto tail=keyboard->Tail;
    reinterpret_cast<WNDPROC>(0x7775C0)(Game::hWnd,down?WM_KEYDOWN:WM_KEYUP,k,down?1:0xC0000001);
    check(tail==keyboard->Tail,"no native key leaked");
}
TechnoClass* make(const char* id,CellStruct cell) {
    auto u=spawnUnit(TechnoTypeClass::Find(id),HouseClass::CurrentPlayer,MapClass::Instance.GetCellAt(cell)->GetCoordsWithBridge());
    check(u!=nullptr,id);
    return u;
}
}
DEFINE_HOOK(0x55B4EB,SF_DirectControlTest,5) {
    static const bool load=GetFileAttributesA("reload.flag")!=INVALID_FILE_ATTRIBUTES;
    static TechnoClass* hero=nullptr;
    static TechnoClass* infantry=nullptr;
    static CoordStruct start{};
    const int frame=Unsorted::CurrentFrame;
    auto h=HouseClass::CurrentPlayer;
    auto state=[&] {
        auto it=DirectControl::states.find(h->ArrayIndex);
        return it==DirectControl::states.end()?DirectControl::Input{}:it->second.input;
    };
    if(!load && frame==30) {
        using B=DirectControl::Bindings;
        std::istringstream swap("[Hotkey]\nDirectControl.Fire=0\n[STARFALL]\nDirectControl.Up=S\nDirectControl.Down=w ; swap\n");
        auto swapped=B::read(swap);
        check(swapped.codes[B::MoveUp]=='S' && swapped.codes[B::MoveDown]=='W' && swapped.codes[B::Shoot]==VK_LBUTTON,
            "bindings allow swaps and ignore native section");
        std::istringstream invalid("[Starfall]\nDirectControl.Up=F\nDirectControl.Down=BadKey\nDirectControl.Fire=MouseMiddle\n");
        auto fallback=B::read(invalid);
        check(fallback.codes[B::MoveUp]=='W' && fallback.codes[B::MoveDown]=='S' && fallback.codes[B::Shoot]==VK_MBUTTON &&
            B::parse("f12")==VK_F12 && B::parse("0")=='0' && B::parse("ctrl")==VK_CONTROL &&
            B::parse("shift")==VK_SHIFT && B::parse("alt")==VK_MENU,"invalid and conflicting bindings fall back individually");
        hero=make("APOC",{55,62});
        start=hero->Location;
    }
    if(!load && frame==42) {
        auto p=TacticalClass::Instance->CoordsToClient(hero->GetRenderCoords()).first;
        auto view=DSurface::ViewBounds;
        check(state().unit==hero->UniqueID && hero->IsSelected && ObjectClass::CurrentObjects.Count==1 &&
            std::abs(p.X-view.Width/2)<=2 && std::abs(p.Y-view.Height/2)<=2,"lock and camera");
        MapClass::UnselectAll();
        key(VK_UP,true);
    }
    if(!load && frame==110) {
        auto input=state();
        check(hero->IsSelected && (input.flags&DirectControl::Up) && hero->Location.X<start.X &&
              hero->Location.Y<start.Y,"movement and order ownership");
        DirectControl::receive(h->ArrayIndex,{hero->UniqueID+12345,0,0});
        check(state().unit==hero->UniqueID,"stale release ignored");
        key(VK_UP,false);
    }
    static bool sawTurn=false,sawShot=false,dragged=false,checkedHover=false;
    if(!load && frame==145) {
        Point2D p{DSurface::ViewBounds.Width/2+150,DSurface::ViewBounds.Height/2};
        auto pos=TacticalClass::Instance->ClientToCoords(p);
        auto cell=MapClass::Instance.GetCellAt(CellClass::Coord2Cell(pos));
        hero->SecondaryFacing.SetCurrent(DirStruct(hero->GetTargetDirection(cell).Raw+29000));
        check(WindowMouse::button(p,16) && WindowMouse::button(p,64),"aim consumes both mouse edges");
    }
    if(!load && frame>145 && frame<225) {
        auto it=DirectControl::states.find(h->ArrayIndex);
        if(it!=DirectControl::states.end() && !dragged && (it->second.input.flags&DirectControl::Fire)) {
            const auto firstCell=it->second.click.cell;
            auto drag=it->second.input;
            drag.cell=hero->GetMapCoords();
            DirectControl::receive(h->ArrayIndex,drag);
            DirectControl::tick();
            check(it->second.click.cell==firstCell && firstCell!=drag.cell && it->second.turning.contains(hero->UniqueID),
                "drag cannot replace a turning first shot");
            dragged=true;
        }
        if(it!=DirectControl::states.end() && !(it->second.input.flags&DirectControl::Fire) &&
            it->second.turning.contains(hero->UniqueID)) sawTurn=true;
        if(sawTurn && !checkedHover) {
            DirectControl::receive(h->ArrayIndex,{hero->UniqueID,0,DirectControl::Active});
            check(it->second.turning.contains(hero->UniqueID) && !(state().flags&DirectControl::Aim),
                "accepted tap survives cursor leaving the map");
            checkedHover=true;
        }
        if(sawTurn && hero->RearmTimer.GetTimeLeft()>0) sawShot=true;
    }
    if(!load && frame==225) {
        check(sawTurn && sawShot,"single tap waits for turret after release");
        check(!(state().flags&DirectControl::Directions) && !static_cast<FootClass*>(hero)->Destination &&
            ScenarioClass::SaveGame("Saved Games\\DirectControl.sav",L"DirectControl"),"stop and save");
        TerminateProcess(GetCurrentProcess(),0);
    }
    if(load && frame==235) {
        auto input=state();hero=DirectControl::resolve(input.unit);
        check(hero && hero->IsSelected && !(input.flags&(DirectControl::Directions|DirectControl::Fire)),"restored without keys");
        WWMouseClass::Instance->XY1={DSurface::ViewBounds.Width/2+150,DSurface::ViewBounds.Height/2};
        key(VK_SPACE,true);key(VK_SPACE,false);
    }
    if(load && frame==242) {
        check(DirectControl::states.at(h->ArrayIndex).pressedAt>=235 && !(state().flags&DirectControl::Fire),
              "keyboard fire uses local bindings after load");
        hero->UnInit();
    }
    if(load && frame==245) {
        check(!state().unit,"release destroyed hero");
        infantry=make("E1",{49,61});MapClass::UnselectAll();infantry->Select();
        key('H',true);key('H',false);
    }
    if(load && frame==255) {
        check(state().unit==infantry->UniqueID,"lost lock and manual switch");
        key(VK_ESCAPE,true);key(VK_ESCAPE,false);
    }
    if(load && frame==265) {
        check(!state().unit,"release to normal control");
        TerminateProcess(GetCurrentProcess(),0);
    }
    if(frame>275) check(false,"test timed out");
    return 0;
}
