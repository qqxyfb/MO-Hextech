#include "HarvestArt.h"
#include "Flight.h"
#include "Logistics.h"
#include "../../src/PassiveRules.h"
#include "../../src/ConfigText.h"
#include <AnimTypeClass.h>
#include <FileSystem.h>
#include <HouseClass.h>
#include <InfantryClass.h>
#include <Surface.h>
#include <TacticalClass.h>
#include <TargetClass.h>
#include <UnitClass.h>
#include <Unsorted.h>
#include <array>
#include <cmath>

namespace Logistics::HarvestArt {
namespace {
struct Style {AnimTypeClass* anim=nullptr;CoordStruct offset{128,0,0};};
std::map<UnitTypeClass*,Style> styles;
std::set<int> active;
SHPFile* oreSheet=nullptr;
std::array<Point2D,8> oreCenters{};

// OREGATH is drawn about a harvester's center. Each directional strip
// already contains a different screen-space displacement from that center.
Point2D oreCenter(SHPFile* image,int strip,int frames) {
    if(oreSheet!=image) {
        for(int i=0;i<8;++i) {
            int left=image->Width,top=image->Height,right=0,bottom=0;
            for(int j=0;j<frames;++j) {
                const auto& h=image->GetFrameHeader(i*frames+j);
                if(h.Width<=0 || h.Height<=0) continue;
                left=std::min(left,int(h.Left));top=std::min(top,int(h.Top));
                right=std::max(right,h.Left+h.Width);bottom=std::max(bottom,h.Top+h.Height);
            }
            oreCenters[i]=right>left && bottom>top ?
                Point2D{(left+right)/2-image->Width/2,(top+bottom)/2-image->Height/2}:Point2D{};
        }
        oreSheet=image;
    }
    return oreCenters[strip];
}

bool present(const Trip& t) {
    return t.artCell>=0 && (t.harvestCell>=0 || (t.loaded && uint32_t(Unsorted::CurrentFrame)-t.artStart<15));
}
bool atWork(FootClass* u,const Trip& t) {
    if(!present(t) || !u || !u->IsAlive || !u->IsOnMap || u->InLimbo || u->Transporter || u->Absorbed ||
       u->CurrentMission!=Mission::Sleep || (u->IsInAir() && !Flight::settled(u))) return false;
    auto at=u->GetMapCoords();
    return t.artCell==at.Y*512+at.X;
}
FootClass* resolve(int id) {
    TargetClass target;target.m_RTTI=static_cast<unsigned char>(AbstractType::Abstract);
    target.m_ID=id;return target.As_Foot();
}
bool visible(UnitClass* unit) {
    auto cell=unit->GetCell();
    auto viewer=HouseClass::CurrentPlayer;
    if(!viewer || !cell || cell->IsShrouded() || cell->IsFogged() || unit->InWhichLayer()==Layer::Underground ||
       unit->VisualCharacter(false,nullptr)==VisualType::Hidden) return false;
    if(viewer->IsObserver() || unit->Owner==viewer) return true;
    return !unit->Disguised && (unit->CloakState==CloakState::Uncloaked || unit->IsClearlyVisibleTo(viewer));
}
}
void configure(UnitTypeClass* type) {
    Style style;
    auto name=PassiveRules::readLiteral(type->ID,"Logistics.HarvestAnim");
    auto key=ConfigText::lower(name);
    if(key=="none") return;
    if(!key.empty() && key!="oregath") {
        style.anim=AnimTypeClass::Find(name.c_str());
        if(!style.anim) {ConfigText::configLog(std::string("[")+type->ID+"] unknown Logistics.HarvestAnim: "+name);return;}
    }
    auto flh=PassiveRules::readLiteral(type->ID,"Logistics.HarvestAnim.FLH");
    if(!flh.empty() && !PassiveRules::mountOffset(flh,style.offset)) {
        ConfigText::configLog(std::string("[")+type->ID+"] invalid Logistics.HarvestAnim.FLH: "+flh);return;
    }
    styles[type]=style;
}
void clear() {active.clear();resetRules();}
void resetRules() {styles.clear();oreSheet=nullptr;}
void restore() {
    active.clear();
    for(auto& [id,t]:trips) if(t.artCell>=0) active.insert(id);
}
void begin(FootClass* u,Trip& t) {
    if(u->WhatAmI()==AbstractType::Infantry) {
        auto worker=static_cast<InfantryClass*>(u);
        if(!worker->Type->Sequence) return;
        const auto& seq=worker->Type->Sequence->GetSequence(Sequence::Shovel);
        if(seq.StartFrame<0 || seq.CountFrames<=0) return;
    } else if(u->WhatAmI()!=AbstractType::Unit || !styles.contains(static_cast<UnitClass*>(u)->Type)) return;
    auto at=u->GetMapCoords();
    t.artCell=at.Y*512+at.X;t.artStart=Unsorted::CurrentFrame;
    active.insert(u->UniqueID);u->MarkForRedraw();
}
void tick() {
    for(auto it=active.begin();it!=active.end();) {
        auto trip=trips.find(*it);
        auto u=resolve(*it);
        if(trip==trips.end() || !atWork(u,trip->second)) {
            if(trip!=trips.end()) trip->second.artCell=-1;
            if(u && u->IsAlive && u->IsOnMap && !u->InLimbo) u->MarkForRedraw();
            it=active.erase(it);
        } else {u->MarkForRedraw();++it;}
    }
}
bool any() {return !active.empty();}
int shovelFrame(InfantryClass* worker,int frameCount,unsigned ticksPerFrame) {
    if(active.empty() || frameCount<=0) return -1;
    auto it=trips.find(worker->UniqueID);
    if(it==trips.end() || !atWork(worker,it->second)) return -1;
    return ((uint32_t(Unsorted::CurrentFrame)-it->second.artStart)/ticksPerFrame)%frameCount;
}
void draw() {
    if(styles.empty() || active.empty() || !DSurface::Temp || !TacticalClass::Instance || !FileSystem::ANIM_PAL) return;
    auto bounds=DSurface::ViewBounds;
    for(int id:active) {
        auto u=resolve(id);
        auto trip=trips.find(id);
        if(!u || u->WhatAmI()!=AbstractType::Unit || trip==trips.end() || !atWork(u,trip->second)) continue;
        auto truck=static_cast<UnitClass*>(u);
        auto style=styles.find(truck->Type);
        if(style==styles.end() || !visible(truck)) continue;
        auto anim=style->second.anim;
        auto shp=anim?anim->GetImage():FileSystem::OREGATH_SHP;
        auto image=shp?shp->GetData():nullptr;
        if(!image || image->Frames<=0) continue;
        auto face=truck->PrimaryFacing.Current();
        auto flh=style->second.offset;
        if(!truck->Locomotor) continue;
        auto hull=truck->Locomotor->Draw_Matrix(nullptr);
        hull.Translate(float(flh.X),float(flh.Y),float(flh.Z));
        auto offset=hull.GetTranslation();
        auto at=truck->GetRenderCoords()+CoordStruct{int(std::lround(offset.X)),-int(std::lround(offset.Y)),int(std::lround(offset.Z))};
        auto [point,inView]=TacticalClass::Instance->CoordsToClient(at);
        if(!inView) continue;
        unsigned age=uint32_t(Unsorted::CurrentFrame)-trip->second.artStart;
        int frame=0;
        if(anim) {
            int first=std::clamp(anim->Start,0,int(image->Frames)-1);
            int end=anim->End>first?std::min(anim->End,int(image->Frames)):image->Frames;
            frame=first+(uint64_t(age)*std::max(1,anim->Rate)/900)%(end-first);
        } else {
            int perFacing=image->Frames/8;
            if(!perFacing) continue;
            // The first hull facing projects northeast. OREGATH starts at
            // screen north and its strips run counterclockwise.
            int strip=7-int(face.GetFacing<8>());
            point-=oreCenter(image,strip,perFacing);
            frame=strip*perFacing+age%perFacing;
        }
        DSurface::Temp->DrawSHP(FileSystem::ANIM_PAL,image,frame,&point,&bounds,
            BlitterFlags::Centered|BlitterFlags::Flat|BlitterFlags::Alpha,0,truck->GetZAdjustment()-2,
            ZGradient::Ground,1000,0,nullptr,0,0,0);
        TacticalClass::Instance->RegisterDirtyArea({point.X-image->Width/2,point.Y-image->Height/2,image->Width,image->Height},false);
    }
}
}
