#pragma once
#include <TechnoClass.h>
#include <TargetClass.h>
#include <map>
#include <set>

namespace DirectControl {
struct Options {
    bool lock=false, camera=false, drive=false, aim=false, automatic=false;
};
inline std::map<TechnoTypeClass*,Options> types;
inline bool selectionDirty=true;
inline bool follow=true, hasLocks=false;
constexpr unsigned tag=0x53440000u;
enum : unsigned { Up=1, Left=2, Down=4, Right=8, Fire=16, Active=32, Aim=64, Directions=15 };
struct Input {
    DWORD unit=0, target=0;
    unsigned flags=0;
    CellStruct cell{-1,-1};
    bool operator==(const Input&) const=default;
};
struct Control {
    Input input;
    // One mouse press can leave the hull and its mounts turning for different lengths of time.
    Input click;
    unsigned pressedAt=0;
    std::set<DWORD> turning;
    unsigned moving=0;
    DWORD attacking=0;
    CellStruct ground{-1,-1};
    bool started=false;
};
inline std::map<int,Control> states; // synchronized, indexed by house
inline std::map<DWORD,DirStruct> facing; // desired directions for this simulation frame
inline TechnoClass* resolve(DWORD id) {
    if(!id) return nullptr;
    TargetClass ref;
    ref.m_RTTI=static_cast<unsigned char>(AbstractType::Abstract);
    ref.m_ID=id;
    return ref.As_Techno();
}
const Options* eligible(TechnoClass* unit,HouseClass* house);
void receive(int sender,const Input& input);
bool controlling();
void localFrame();
bool mountedAim(FootClass* child,TechnoClass* parent);
}
