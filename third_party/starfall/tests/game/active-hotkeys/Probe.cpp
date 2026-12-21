#include "../../../src/Starfall.cpp"
#include "../WindowMouse.h"
#include <WWMouseClass.h>
#include <TacticalClass.h>

namespace {
void check(bool ok,const char* label) {
    std::ofstream("hotkeys.log",std::ios::app)<<(ok?"PASS ":"FAIL ")<<label<<std::endl;
    if(!ok) TerminateProcess(GetCurrentProcess(),2);
}
bool press(unsigned key) {
    auto keyboard=WWKeyboardClass::Instance;
    int tail=keyboard->Tail;
    auto proc=reinterpret_cast<WNDPROC>(0x7775C0);
    proc(Game::hWnd,WM_KEYDOWN,key,1);
    proc(Game::hWnd,WM_KEYUP,key,0xC0000001);
    return keyboard->Tail==tail;
}
}
DEFINE_HOOK(0x55B4EB,SF_ActiveKeysTest,5) {
    int frame=Unsorted::CurrentFrame;
    static FootClass *a=nullptr,*b=nullptr;
    static string mode;
    auto h=HouseClass::CurrentPlayer;
    auto& orders=EventClass::OutList;
    auto queued=[&](int start,const char* expected,int count=1) {
        std::ofstream("hotkeys.log",std::ios::app)<<"expected "<<expected<<" events "<<orders.Count-start
            <<" first "<<(orders.Count>start?int(orders[start].Place.RTTIType):-1)<<" selected "<<ObjectClass::CurrentObjects.Count<<std::endl;
        if(orders.Count!=start+count) return false;
        for(int i=start;i<orders.Count;++i) {
            auto tag=unsigned(orders[i].Place.RTTIType);
            if(orders[i].Type!=EventType::Place || (tag>>16)!=0x5346 ||
               ActiveSkills::specs.at(tag&0xffff).id!=expected) return false;
        }
        return true;
    };
    if(frame==35) {
        std::ifstream("hotkeys.mode")>>mode;
        MapClass::Instance.Reveal(h);
        auto make=[&](short x) {
            auto at=MapClass::Instance.GetCellAt(CellStruct{x,62})->GetCoordsWithBridge();
            return spawnUnit(TechnoTypeClass::Find("MTNK"),h,at);
        };
        a=make(55);b=make(57);
        check(a && b && !skills.contains("broken") && ActiveSkills::specs.size()==7,"valid slots only");
        check(grantToUnit(a,PassiveGrant{{"zulu","alpha","blast","circle","dash","friend","reserve"},-1})
            && grantToUnit(b,PassiveGrant{{"zulu"},-1}),"bind skills");
        MapClass::UnselectAll();a->Select();
        if(mode!="direct") b->Select();
    }
    if(frame==44) {
        if(mode=="direct") {
            check(!press('E'),"priority off retains native key");
            check(press('F'),"start direct control");
            return 0;
        }
        auto at=b->GetCenterCoords();
        auto view=DSurface::ViewBounds;
        TacticalClass::Instance->TacticalPos=TacticalClass::CoordsToScreen(at)-Point2D{view.Width/2,view.Height/2};
        auto point=TacticalClass::Instance->CoordsToClient(at).first+Point2D{0,DSurface::ViewBounds.Y};
        auto& mouse=WWMouseClass::Instance->XY1;
        int before=orders.Count;
        if(mode=="quick") {
            mouse={-1,-1};
            check(press(VK_F7) && orders.Count==before,"invalid pointer has no order");
            mouse=point;
            for(auto [key,name]:std::array<std::pair<unsigned,const char*>,4>{{
                {VK_F7,"blast"},{'T',"circle"},{'G',"dash"},{'V',"friend"}}}) {
                before=orders.Count;
                check(press(key) && queued(before,name),name);
            }
            check(true,"quick point area direction and unit");
        } else {
            check(press('Q') && press('Q') && press('Q') && press(VK_ESCAPE) && orders.Count==before,
                  "repeated press and escape cancel");
            check(press('Q'),"target key captured");
            check(WindowMouse::button(point,1),"target mouse down");
            check(WindowMouse::button(point,4),"target mouse up");
            check(queued(before,"blast"),"normal targeted cast");
            before=orders.Count;
            check(press('E') && queued(before,"zulu",2) && orders[before].Place.HeapID!=orders[before+1].Place.HeapID,
                  "reserved slots and merged cast");
            before=orders.Count;
            check(press('R') && queued(before,"alpha"),"duplicate slot follows registration order");
            before=orders.Count;
            check(press(VK_TAB) && press('Q') && queued(before,"reserve") && press(VK_TAB),"page and overflow");
        }
    }
    if(frame==55) {
        int before=orders.Count;
        if(mode=="direct") {
            check(press('E') && queued(before,"zulu"),"skill enabled during direct control");
        } else if(mode=="normal") {
            check(press('E') && orders.Count==before,"cooldown consumes key");
            for(auto& spec:ActiveSkills::specs) if(spec.id=="zulu")
                check(ActiveSkills::remaining(a,spec)>0 && ActiveSkills::remaining(b,spec)>0,"synchronized cast executed");
        }
        TerminateProcess(GetCurrentProcess(),0);
    }
    return 0;
}
