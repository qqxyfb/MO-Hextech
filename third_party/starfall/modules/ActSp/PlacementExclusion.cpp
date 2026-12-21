#include "PlacementExclusion.h"
#include "../../src/MountedAsset.h"
#include "PlacementRotations.h"
#include "../../src/ConfigText.h"
#include <BuildingClass.h>
#include <DisplayClass.h>
#include <HouseClass.h>
#include <MapClass.h>
#include <Surface.h>
#include <TacticalClass.h>
#include <CCFileClass.h>
#include <FileSystem.h>
#include <bitset>
#include <memory>
#include <charconv>
#include <map>
#include <set>

namespace PlacementExclusion {
namespace {
enum Relation {Self=1,Allies=2,Enemies=4,Neutral=8,All=15};
struct Rule {
    int radius=0,mask=0;
    std::string image;
    std::vector<BuildingTypeClass*> types;
};
using XY=std::pair<int,int>;
struct Shape {
    std::vector<CellStruct> cells;

};
std::map<BuildingTypeClass*,Rule> rules;
constexpr char defaultImage[]="sfexcl.shp";
struct Image {
    std::unique_ptr<SHPReference> external;
    std::vector<unsigned char> packed;
};
std::map<std::string,Image> images;
std::map<std::pair<BuildingTypeClass*,int>,Shape> shapes;
const Rule* lookup(BuildingTypeClass* type) {
    if(rules.empty() || !type) return nullptr;
    auto it=rules.find(type);
    if(it==rules.end()) it=rules.find(PlacementRotations::rotationParent(type));
    return it==rules.end() || !it->second.radius || !it->second.mask?nullptr:&it->second;
}
// Dilate the exact foundation once. The simulation and the preview
// use the same integer disk, including cells exactly on its boundary.
const Shape& shape(BuildingTypeClass* type,int radius) {
    auto [it,added]=shapes.try_emplace(std::make_pair(type,radius));
    auto& result=it->second;
    if(!added) return result;
    std::map<int,std::vector<XY>> rows;
    constexpr CellStruct end{0x7FFF,0x7FFF};
    int width=radius;
    for(int dy=0;dy<=radius;++dy) {
        while(width*width+dy*dy>radius*radius) --width;
        for(auto p=type->GetFoundationData(true);p && *p!=end;++p) {
            rows[p->Y+dy].emplace_back(p->X-width,p->X+width);
            if(dy) rows[p->Y-dy].emplace_back(p->X-width,p->X+width);
        }
    }

    for(auto& [y,spans]:rows) {
        std::sort(spans.begin(),spans.end());
        int last=INT_MIN;
        for(auto [left,right]:spans) {
            for(int x=std::max(left,last+1);x<=right;++x) result.cells.push_back({short(x),short(y)});
            last=std::max(last,right);
        }
    }
    return result;
}
bool matches(const Rule& rule,HouseClass* house,BuildingClass* b) {
    if(!b || !b->IsAlive || !b->IsOnMap || b->InLimbo || !b->Owner || b->Health<=0) return false;
    if(rule.mask!=All) {
        if(!house) return false;
        int relation=b->Owner==house?Self:b->Owner->IsNeutral()?Neutral:house->IsAlliedWith(b->Owner)?Allies:Enemies;
        if(!(rule.mask&relation)) return false;
    }
    for(auto type:rule.types) if(PlacementRotations::matches(b->Type,type)) return true;
    return false;
}
CellClass* tile(int x,int y) {
    if(x<0 || x>=512 || y<0 || y>=512) return nullptr;
    return MapClass::Instance.TryGetCellAt(CellStruct{short(x),short(y)});
}
}
void clear() {rules.clear();shapes.clear();images.clear();}
void configure(BuildingTypeClass* type,const std::string& range,const std::string& types,const std::string& houses,const std::string& image) {
    auto invalid=[&](const char* key,const std::string& value) {
        ConfigText::configLog(std::string("[")+type->ID+"] invalid Placement.Exclusion"+key+"="+value);
    };
    Rule rule;
    rule.image=image.empty()?defaultImage:ConfigText::lower(image);
    auto [last,err]=std::from_chars(range.data(),range.data()+range.size(),rule.radius);
    if(err!=std::errc{} || last!=range.data()+range.size() || rule.radius<0 || rule.radius>64)
        return invalid("Range",range);
    if(!rule.radius) {rules[type]={};return;}
    for(const auto& id:ConfigText::split(types)) {
        auto b=BuildingTypeClass::Find(id.c_str());
        if(!b) return invalid("Types",types);
        rule.types.push_back(b);
    }
    if(rule.types.empty()) rule.types.push_back(type);
    for(const auto& name:ConfigText::split(houses)) {
        if(name=="all") rule.mask|=All;
        else if(name=="self") rule.mask|=Self;
        else if(name=="allies") rule.mask|=Allies;
        else if(name=="enemies") rule.mask|=Enemies;
        else if(name=="neutral") rule.mask|=Neutral;
        else if(name!="none") return invalid("Houses",houses);
    }
    rules[type]=std::move(rule);
}
bool blocked(BuildingTypeClass* type,HouseClass* house,CellStruct anchor) {
    auto rule=lookup(type);
    if(!rule) return false;
    for(auto offset:shape(type,rule->radius).cells) {
        auto cell=tile(anchor.X+offset.X,anchor.Y+offset.Y);
        if(cell && matches(*rule,house,cell->GetBuilding())) return true;
    }
    return false;
}
// HouseClass tests both preplanned nodes and alternative AI sites here.
DEFINE_HOOK(0x50B760,ActSp_ExclusionAISite,5) {
    auto at=R->Stack<const CellStruct*>(8);
    if(!at || !blocked(R->Stack<BuildingTypeClass*>(4),R->ECX<HouseClass*>(),*at)) return 0;
    R->EAX(0);
    return 0x50B77B;
}
// Revalidate the construction yard's chosen location before kick-out.
// Report an invalid node, leaving unrelated deployment and map loads alone.
DEFINE_HOOK(0x45EE70,ActSp_ExclusionAICommit,5) {
    if(R->Stack<DWORD>(0)!=0x445215) return 0;
    auto at=R->Stack<const CellStruct*>(4);
    if(!at || !blocked(R->ECX<BuildingTypeClass*>(),R->Stack<HouseClass*>(8),*at)) return 0;
    R->EAX(1);
    return 0x45F017;
}

namespace {
SHPStruct* exclusionImage(const std::string& name) {
    if(name.empty()) return nullptr;
    auto [it,first]=images.try_emplace(name);
    if(first && name.ends_with(".shp")) {
        CCFileClass file(name.c_str());
        if(file.Exists()) it->second.external=std::make_unique<SHPReference>(name.c_str());
        else if(name==defaultImage) {
            auto bytes=Resources::builtinBytes(403,1024*1024);
            if(Resources::validPackedGlyph(bytes)) it->second.packed=std::move(bytes);
        }
    }
    auto& cached=it->second;
    if(!cached.packed.empty()) return reinterpret_cast<SHPFile*>(cached.packed.data());
    auto image=cached.external?cached.external->GetData():nullptr;
    if(image && image->Type==0 && image->Frames>0 && image->Width>0 && image->Height>0) return image;
    if(first) ConfigText::configLog("Placement.ExclusionSHP="+name+" unavailable");
    return nullptr;
}
// Blend once per pixel even where several exclusion disks overlap. The
// screen-space pattern remains continuous across adjoining isometric cells.
void stripes(const std::vector<Point2D>& centers,int w,int h) {
    auto surface=DSurface::Temp;
    if(surface->GetBytesPerPixel()!=2 || w<=0 || h<=0) return;
    const auto clip=DSurface::ViewBounds;
    const int pitch=surface->GetPitch();
    auto pixels=static_cast<BYTE*>(surface->Lock(0,0));
    if(!pixels) return;
    const int red=RGBClass(228,48,48).ToInt(),gray=RGBClass(95,99,106).ToInt();
    const int mask=RGBClass(255,255,255).ToInt()==65535?0xF7DE:0x7BDE;
    for(auto pt:centers) {
        const int top=std::max(clip.Y,pt.Y-h),bottom=std::min(clip.Y+clip.Height,pt.Y+h);
        for(int y=top;y<bottom;++y) {
            int half=w*(2*h-std::abs(2*(y-pt.Y)+1))/(2*h);
            auto row=reinterpret_cast<WORD*>(pixels+y*pitch);
            int right=std::min(clip.X+clip.Width,pt.X+half);
            for(int x=std::max(clip.X,pt.X-half);x<right;++x) {
                const int color=((x+y)&15)<8?red:gray;
                row[x]=WORD(((row[x]&mask)+(color&mask))>>1);
            }
        }
    }
    surface->Unlock();
}
}
void draw() {
    if(rules.empty()) return;
    auto& display=DisplayClass::Instance;
    if(!display.CurrentBuilding || !display.CurrentFoundation_Data || !DSurface::Temp) return;
    auto type=abstract_cast<BuildingTypeClass*>(display.CurrentBuildingType);
    auto rule=lookup(type);
    auto owner=HouseClass::CurrentPlayer;
    if(!rule || !owner) return;
    const auto anchor=display.CurrentFoundation_CenterCell+display.CurrentFoundation_TopLeftOffset;
    auto tactical=TacticalClass::Instance;
    int w=Unsorted::CellWidthInPixels/2,h=Unsorted::CellHeightInPixels/2;
    std::bitset<512*512> marked;
    std::vector<Point2D> centers;
    const int reach=rule->radius+12;
    std::set<BuildingClass*> seen;
    for(int y=-reach;y<reach+type->GetFoundationHeight(true);++y)
    for(int x=-reach;x<reach+type->GetFoundationWidth();++x) {
        auto cell=tile(anchor.X+x,anchor.Y+y);
        auto b=cell?cell->GetBuilding():nullptr;
        if(!b || seen.contains(b) || cell->IsShrouded() || cell->IsFogged()) continue;
        seen.insert(b);
        if(!matches(*rule,owner,b) || b->Type->InvisibleInGame ||
           (b->CloakState!=CloakState::Uncloaked && !owner->IsAlliedWith(b->Owner))) continue;
        auto origin=b->GetMapCoords();
        for(auto offset:shape(b->Type,rule->radius).cells) {
            int cx=origin.X+offset.X,cy=origin.Y+offset.Y;
            auto area=tile(cx,cy);
            if(!area || marked.test(cy*512+cx) || area->IsShrouded() || area->GetBuilding()) continue;
            marked.set(cy*512+cx);
            auto [center,visible]=tactical->CoordsToClient(area->GetCoordsWithBridge());
            if(visible) centers.push_back(center);
        }
    }
    if(centers.empty()) return;
    auto image=exclusionImage(rule->image);
    const bool useDefault=rule->image==defaultImage || !image;
    if(!image && rule->image!=defaultImage) image=exclusionImage(defaultImage);
    BlitterFlags flags=BlitterFlags::Centered;
    if(useDefault) flags=flags|BlitterFlags::TransLucent50;
    if(!image) stripes(centers,w,h);
    else {w=(image->Width+1)/2;h=(image->Height+1)/2;}
    for(auto pt:centers) {
        if(image) DSurface::Temp->DrawSHP(FileSystem::UNITx_PAL,image,0,&pt,&DSurface::ViewBounds,
            flags,0,0,ZGradient::Ground,1000,0,nullptr,0,0,0);
        tactical->RegisterDirtyArea({pt.X-w,pt.Y-h,w*2,h*2},false);
    }
}
}
