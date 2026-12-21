#include "VisibleCloak.h"
#include "../../src/ConfigText.h"
#include "../../src/VisualScale.h"
#include <FootClass.h>
#include <HouseClass.h>
#include <CellClass.h>
#include <Surface.h>
#include <Unsorted.h>
#include <unordered_set>
#include <vector>

namespace ArtSp::VisibleCloak {
namespace {
bool defaultVisible=false;
constexpr int DefaultOpacity=60;
int opacity=DefaultOpacity;
std::unordered_set<TechnoTypeClass*> enabled;
TechnoClass* drawing=nullptr;
std::vector<WORD> background;

bool switchValue(const std::string& raw,bool fallback,const char* section) {
    auto value=ConfigText::lower(ConfigText::trim(raw));
    if(value.empty()) return fallback;
    if(value=="yes" || value=="true" || value=="1") return true;
    if(value=="no" || value=="false" || value=="0") return false;
    ConfigText::configLog(std::string("ArtSp: [")+section+"] invalid Cloak.Visible="+raw);
    return fallback;
}
bool eligible(TechnoClass* unit) {
    if(unit->CloakState!=CloakState::Cloaked || !unit->IsAlive || !unit->IsOnMap ||
        unit->InLimbo || unit->Transporter || !unit->Owner) return false;
    auto type=unit->GetTechnoType();
    if(!enabled.contains(type) || type->Invisible) return false;
    auto viewer=HouseClass::CurrentPlayer;
    if(!viewer || viewer->IsObserver() || viewer==unit->Owner || viewer->IsAlliedWith(unit->Owner) ||
        unit->InWhichLayer()==Layer::Underground) return false;
    auto cell=unit->GetCell();
    return cell && !cell->IsShrouded() && !cell->IsFogged() &&
        unit->VisualCharacter(false,nullptr)==VisualType::Hidden;
}
WORD mix(WORD back,WORD front) {
    auto channel=[&](int shift,int bits) {
        const unsigned mask=255u>>bits;
        unsigned a=(back>>shift)&mask,b=(front>>shift)&mask;
        return ((a*(100-opacity)+b*opacity+50)/100)<<shift;
    };
    return static_cast<WORD>(channel(Drawing::RedShiftLeft,Drawing::RedShiftRight) |
        channel(Drawing::GreenShiftLeft,Drawing::GreenShiftRight) |
        channel(Drawing::BlueShiftLeft,Drawing::BlueShiftRight));
}
bool draw(TechnoClass* unit,Point2D point,RectangleStruct clip) {
    auto surface=DSurface::Temp;
    if(!surface || surface->GetBytesPerPixel()!=2) return false;
    RectangleStruct bounds{};
    unit->GetRenderDimensions(&bounds);
    const auto& view=DSurface::ViewBounds;
    bounds.X+=view.X; bounds.Y+=view.Y;
    if(unit->GetTechnoType()->Voxel) {
        // A voxel-only vehicle has no SHP frame bounds. Its body and turret
        // share a 256-pixel native raster centered on the projected origin.
        const int half=128*std::max(100,VisualScale::percent(unit->UniqueID))/100+2;
        bounds={clip.X+point.X-half,clip.Y+point.Y-half,2*half,2*half};
    } else if(unit->WhatAmI()==AbstractType::Infantry) {
        // The infantry redraw rectangle can omit the sides and feet of the
        // current facing. Include the SHP canvas around the projected origin.
        if(auto image=unit->GetImage()) {
            const int scale=std::max(100,VisualScale::percent(unit->UniqueID));
            const auto radius=[scale](int span,int limit) {
                return static_cast<int>(std::min<int64_t>((int64_t(span)*scale+199)/200+1,limit));
            };
            const int dx=radius(image->Width,surface->Width),dy=radius(image->Height,surface->Height);
            const int cx=clip.X+point.X,cy=clip.Y+point.Y;
            const int left=std::min(bounds.X,cx-dx),top=std::min(bounds.Y,cy-dy);
            bounds={left,top,std::max(bounds.X+bounds.Width,cx+dx+1)-left,
                std::max(bounds.Y+bounds.Height,cy+dy+1)-top};
        }
    }
    const int x=std::max({0,bounds.X,clip.X}),y=std::max({0,bounds.Y,clip.Y});
    const int width=std::min({surface->Width,bounds.X+bounds.Width,clip.X+clip.Width})-x;
    const int height=std::min({surface->Height,bounds.Y+bounds.Height,clip.Y+clip.Height})-y;
    if(width<=0 || height<=0) return false;
    RectangleStruct area{x,y,width,height};
    point.X+=clip.X-x; point.Y+=clip.Y-y;
    if(opacity<100) {
        background.resize(static_cast<size_t>(width)*height);
        auto pixels=static_cast<const BYTE*>(surface->Lock(x,y));
        if(!pixels) return false;
        const auto pitch=surface->GetPitch();
        for(int row=0;row<height;++row) memcpy(background.data()+row*width,pixels+row*pitch,width*sizeof(WORD));
        surface->Unlock();
    }
    const bool shadows=Game::bDrawShadow;
    Game::bDrawShadow=false;
    drawing=unit;
    unit->DrawIt(&point,&area);
    drawing=nullptr;
    Game::bDrawShadow=shadows;
    if(opacity<100) {
        auto pixels=static_cast<BYTE*>(surface->Lock(x,y));
        if(pixels) {
            const auto pitch=surface->GetPitch();
            for(int row=0;row<height;++row) {
                auto out=reinterpret_cast<WORD*>(pixels+row*pitch);
                auto before=background.data()+row*width;
                for(int col=0;col<width;++col) if(out[col]!=before[col]) out[col]=mix(before[col],out[col]);
            }
            surface->Unlock();
        }
    }
    return true;
}
}
void reset() {
    enabled.clear(); defaultVisible=false; opacity=DefaultOpacity;
}
void readGlobal(const std::string& visible,const std::string& raw) {
    reset();
    defaultVisible=switchValue(visible,false,"AudioVisual");
    if(raw.empty()) return;
    int n=ConfigText::number(ConfigText::trim(raw),true);
    if(n>=0 && n<=100) opacity=n;
    else ConfigText::configLog("ArtSp: [AudioVisual] invalid Cloak.Opacity="+raw+" (expected 0..100%)");
}
void bind(TechnoTypeClass* type,const std::optional<std::string>& visible) {
    if(opacity && switchValue(visible.value_or(""),defaultVisible,type->ID)) enabled.insert(type);
    else enabled.erase(type);
}
// Normal world drawing has already projected the object and clipped the dirty rectangle.
DEFINE_HOOK(0x5F4CFD, SF_VisibleCloakBody, 6) {
    if(enabled.empty() || drawing) return 0;
    auto object=R->ECX<ObjectClass*>();
    if((object->AbstractFlags&AbstractFlags::Foot)==AbstractFlags::None) return 0;
    auto unit=static_cast<FootClass*>(object);
    if(!eligible(unit) || !draw(unit,*R->Stack<Point2D*>(0),*R->Stack<RectangleStruct*>(4))) return 0;
    R->ESP(R->ESP()+8);
    return 0x5F4D03;
}
// Override the hidden result only for the native body renderers, never hit testing or extras.
DEFINE_HOOK(0x4DA519, SF_VisibleCloakBodyStyle, 5) {
    if(!drawing || drawing!=R->ESI<TechnoClass*>()) return 0;
    switch(R->Stack<DWORD>(0x10)) {
    case 0x73CF3D: case 0x73B21F: case 0x705E27: case 0x70665E:
        R->EAX(static_cast<unsigned>(VisualType::Shadowy));
        R->ESP(R->ESP()+8);
        return 0x4DA51E;
    }
    return 0;
}
// DrawIt also registers its projected position for the mouse and drag-selection lists.
DEFINE_HOOK(0x6D9EF0, SF_VisibleCloakSkipSelection, 6) {
    if(!drawing || drawing!=R->Stack<TechnoClass*>(4)) return 0;
    R->AL(0);
    return 0x6D9F78;
}
}
