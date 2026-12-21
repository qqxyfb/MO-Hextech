#include "../../../src/Starfall.cpp"
#include <TacticalClass.h>
namespace {
vector<CoordStruct> eventSounds,stateSounds;
void check(bool ok,const char* label) {
    std::ofstream("animations.log",std::ios::app)<<(ok?"PASS ":"FAIL ")<<label<<"\n";
    if(!ok) TerminateProcess(GetCurrentProcess(),2);
}
// Count rendered pixels that change toward the requested channel within the same frame.
vector<WORD> renderBody(TechnoClass* unit,AnimClass* component=nullptr) {
    auto surface=DSurface::Temp;
    Point2D pos{200,180};RectangleStruct bounds=DSurface::ViewBounds,area{120,100,160,160};
    // The backing depth surface is scrolled independently of screen coordinates.
    // Clearing only the sample rectangle can leave the first building draw's
    // depth values in place and suppress every pixel of the second draw.
    ZBuffer::Instance->Fill(0xFFFF);
    ABuffer::Instance->Fill(127); // Neutral light for the off-screen sample.
    surface->FillRect(&area,0x39E7);
    if(unit->WhatAmI()==AbstractType::Building) {
        auto tactical=TacticalClass::Instance;
        auto previous=tactical->TacticalPos;
        tactical->TacticalPos=tactical->CoordsToScreen(unit->GetRenderCoords())-pos;
        auto building=static_cast<BuildingClass*>(unit);
        if(component) component->DrawIt(&pos,&bounds);
        else {
            building->DrawBehind(&pos,&bounds);
            building->Draw(pos,bounds);
            building->DrawIt(&pos,&bounds);
            for(auto anim:building->Anims) if(anim) anim->DrawIt(&pos,&bounds);
        }
        tactical->TacticalPos=previous;
    } else unit->DrawIt(&pos,&bounds);
    const int pitch=surface->GetPitch();
    const auto base=static_cast<const BYTE*>(surface->Lock(area.X,area.Y));
    check(base!=nullptr,"read rendered body");
    vector<WORD> pixels;
    for(int y=0;y<area.Height;++y) {
        auto row=reinterpret_cast<const WORD*>(base+y*pitch);
        pixels.insert(pixels.end(),row,row+area.Width);
    }
    surface->Unlock();return pixels;
}
void verifyTintPixels(TechnoClass* unit,const char* label) {
    const auto base=renderBody(unit);
    grantToUnit(unit,PassiveGrant{{"zerotint"},-1});tickStates();
    check(renderBody(unit)==base,"zero strength preserves original pixels");
    removeHeldPassive(unit,"zerotint");
    const int masks[]={Drawing::RGB_To_Int(255,0,0),Drawing::RGB_To_Int(0,255,0),Drawing::RGB_To_Int(0,0,255)};
    const int shifts[]={Drawing::RedShiftLeft,Drawing::GreenShiftLeft,Drawing::BlueShiftLeft};
    for(auto color:{ColorStruct{0,0,0},ColorStruct{255,255,255},ColorStruct{32,176,88}}) {
        auto& sample=skills.at("sampletint");sample.tint=color;
        grantToUnit(unit,PassiveGrant{{"sampletint"},-1});
        sample.tintStrength=100;tickStates();const auto solid=renderBody(unit);
        sample.tintStrength=50;tickStates();const auto half=renderBody(unit);
        const int target=Drawing::RGB_To_Int(color);
        int body=0, matched=0;
        for(size_t i=0;i<base.size();++i) {
            if(base[i]==0x39E7 && solid[i]==0x39E7) continue;
            ++body;
            if(solid[i]!=target) continue;
            int expected=0;
            for(int k=0;k<3;++k) {
                const int a=(base[i]&masks[k])>>shifts[k], b=(target&masks[k])>>shifts[k];
                expected|=((a+b+1)/2)<<shifts[k];
            }
            if(half[i]==expected) ++matched;
        }
        std::ofstream("animations.log",std::ios::app)<<label<<" target "<<target<<" matched "<<matched<<"/"<<body<<"\n";
        check(body>8 && matched*2>body,"body pixels match RGB interpolation at half and full strength");
        removeHeldPassive(unit,"sampletint");tickStates();
        check(renderBody(unit)==base,"removing tint restores original pixels");
    }
    grantToUnit(unit,PassiveGrant{{"tintonly"},-1});tickStates();
    check(passiveTints.at(unit->UniqueID).strength==50,label);
}
int animWidth(AnimClass* anim) {
    auto surface=DSurface::Temp;
    Point2D pos{220,200};RectangleStruct area{40,20,360,360};
    surface->FillRect(&area,0x39E7);anim->DrawIt(&pos,&area);
    const int pitch=surface->GetPitch();
    auto pixels=static_cast<const BYTE*>(surface->Lock(area.X,area.Y));
    if(!pixels) return 0;
    int left=area.Width,right=-1;
    for(int y=0;y<area.Height;++y) {
        auto row=reinterpret_cast<const WORD*>(pixels+y*pitch);
        for(int x=0;x<area.Width;++x) if(row[x]!=0x39E7) {left=std::min(left,x);right=std::max(right,x);}
    }
    surface->Unlock();return std::max(0,right-left+1);
}
}
static int evaCalls=0;
DEFINE_HOOK(0x752480,SF_TestAudioEVA,5) {
    if(R->ECX<int>()==VoxClass::FindIndex("EVA_InsufficientFunds")) ++evaCalls;
    return 0;
}
DEFINE_HOOK(0x7509E0,SF_TestPassiveSound,5) {
    const int index=R->ECX<int>();
    if(index>=0 && index==VocClass::FindIndex("HornetTakeoff")) eventSounds.push_back(*R->EDX<CoordStruct*>());
    if(index>=0 && index==VocClass::FindIndex("HornetLanding")) stateSounds.push_back(*R->EDX<CoordStruct*>());
    return 0;
}
DEFINE_HOOK(0x55B4EB,SF_TestPassiveAnimations,5) {
    if(GetFileAttributesA("Starfall.test")==INVALID_FILE_ATTRIBUTES) return 0;
    int frame=Unsorted::CurrentFrame;
    bool loading=GetFileAttributesA("reload.flag")!=INVALID_FILE_ATTRIBUTES;
    if(loading && frame<=37) return 0;
    if(frame!=20 && frame!=21 && frame!=36 && frame!=37 && frame!=40) return 0;
    auto house=HouseClass::FindByPlayerAt(HouseClass::PlayerAtA);
    UnitClass* unit=nullptr;DWORD saved=0;
    if(frame!=20) {std::ifstream("animation.id")>>saved;}
    for(auto u:UnitClass::Array) if(u->Owner==house && !_stricmp(u->Type->ID,"MTNK") && (!saved || u->UniqueID==saved)) {unit=u;break;}
    check(unit!=nullptr,"unit");auto id=unit->UniqueID;
    auto has=[&](const char* skill){return attachedAnims.contains({id,skill});};
    if(frame==20) {
        std::ofstream("animation.id")<<id;
        check(skills.contains("animconditional") && skills.contains("animalways") && skills.contains("animevent") &&
            skills.contains("animonly") && !skills.contains("animinvalid"),"configuration");
        grantToUnit(unit,PassiveGrant{{"animconditional","animalways","animevent","animonly"},-1});
        grantToUnit(unit,PassiveGrant{{"soundevent","soundstate"},-1});
        check(skills.contains("evaevent") && skills.contains("evaaction") && skills.contains("silentforothers") &&
            skills.contains("evastate") && !skills.contains("badaudience") && !skills.contains("badaudiopair") &&
            !skills.contains("evabad"),"audio configuration");
        auto foe=HouseClass::FindByPlayerAt(HouseClass::PlayerAtB);
        check(foe && house==HouseClass::CurrentPlayer && VoxClass::FindIndex("EVA_InsufficientFunds")>=0,"audio fixture");
        auto savedAllies=foe->Allies;
        auto event=eventSnapshot("onkill",unit,unit,unit,unit,0);
        Objects live;live.emplace(id,unit);
        auto sound=[&](const char* skill){return apply(skills.at(skill).actions.front(),event,unit,live,0);};
        eventSounds.clear();evaCalls=0;
        event.owner=foe->ArrayIndex;
        check(sound("silentforothers") && sound("evaaction") && eventSounds.empty() && !evaCalls,
            "enemy audio skipped without failing actions");
        foe->Allies.Add(house);
        check(sound("silentforothers") && sound("evaaction") && eventSounds.empty() && evaCalls==1,"ally hears only allied EVA");
        foe->Allies=savedAllies;
        event.owner=house->ArrayIndex;
        check(sound("silentforothers") && sound("evaaction") && eventSounds.size()==1 && evaCalls==2,"self hears sound and EVA");
        check(!hearsAudio(AudioAudience::Self,nullptr,house) && !hearsAudio(AudioAudience::Allies,nullptr,house) &&
            hearsAudio(AudioAudience::All,nullptr,house) && hearsAudio(AudioAudience::All,foe,house),"unowned and global audio");
        grantToUnit(unit,PassiveGrant{{"evaevent","evastate"},-1});
        eventSounds.clear();stateSounds.clear();evaCalls=0;
        auto kill=[&]{capture("onkill",unit,unit,unit,unit,0);dispatch();};
        kill();
        check(eventSounds.empty(),"sound waits for event count");
        check(evaCalls==1 && counts.at(id).at("evaevent").next==frame+45,"EVA only event and cooldown");
        kill();kill();kill();
        check(eventSounds.size()==1 && eventSounds.front()==unit->GetCenterCoords() &&
            counts.at(id).at("soundevent").next==frame+45,"sound-only event position and cooldown");
        check(skills.contains("tintonly") && skills.contains("woundedtint") && !skills.contains("badtint"),"tint configuration");
        check(skills.contains("softtint") && skills.contains("zerotint") &&
            skills.at("zerotint").tintStrength==0 && skills.at("softtint").tintStrength==30 && !skills.contains("badstrength") && !skills.contains("missingcolor"),"tint strength validation");
        verifyTintPixels(unit,"voxel body tint");
        auto gi=static_cast<InfantryClass*>(InfantryTypeClass::Find("E1")->CreateObject(house));
        CellStruct cell{48,70};
        check(gi && gi->Unlimbo(MapClass::Instance.GetCellAt(cell)->GetCoordsWithBridge(),DirType::North),"infantry placed");
        MapClass::Instance.Reveal(house);
        verifyTintPixels(gi,"infantry body tint");
        auto aircraft=static_cast<AircraftClass*>(AircraftTypeClass::Find("ORCA")->CreateObject(house));
        auto airAt=unit->GetCoords();airAt.Z+=512;
        check(aircraft && aircraft->Unlimbo(airAt,DirType::North),"aircraft placed");
        verifyTintPixels(aircraft,"aircraft body tint");
        auto building=static_cast<BuildingClass*>(BuildingTypeClass::Find("GAPOWR")->CreateObject(house));
        CellStruct buildingAt{50,65};
        check(building && building->Unlimbo(MapClass::Instance.GetCellAt(buildingAt)->GetCoordsWithBridge(),DirType::North),"building placed");
        building->DiscoveredBy(house);
        building->QueueMission(Mission::Guard,true);building->NextMission();
        building->BeginMode(BStateType::Idle);
        MapClass::Instance.Reveal(house);
        auto upgrade=static_cast<BuildingClass*>(BuildingTypeClass::Find("GAPILE")->CreateObject(house));
        check(upgrade && upgrade->Unlimbo(building->GetCoords(),DirType::North),"upgrade installed");
        building->PlayAnim("PIFF",BuildingAnimSlot::Upgrade1,false,false);
        auto component=building->GetAnim(BuildingAnimSlot::Upgrade1);
        check(component && component->IsBuildingAnim && !component->OwnerObject,"upgrade component uses native slot");
        const auto original=renderBody(building,component);
        auto& sample=skills.at("sampletint");
        sample.tint=ColorStruct{255,0,255};sample.tintStrength=100;
        grantToUnit(building,PassiveGrant{{"sampletint"},-1});tickStates();
        const auto colored=renderBody(building,component);
        const auto magenta=Drawing::RGB_To_Int(255,0,255);
        sample.tintStrength=50;tickStates();
        const auto half=renderBody(building,component);
        int covered=0,matched=0;
        for(size_t i=0;i<original.size();++i) {
            if(original[i]==0x39E7) continue;
            ++covered;
            if(colored[i]==magenta && half[i]==mixBodyColor(original[i],magenta,50)) ++matched;
        }
        check(covered>8 && matched==covered,"upgrade component pixels inherit tint");
        removeHeldPassive(building,"sampletint");tickStates();
        check(renderBody(building,component)==original,"upgrade component pixels restore");
        building->DestroyNthAnim(BuildingAnimSlot::Upgrade1);
        verifyTintPixels(building,"building body tint");
        grantToUnit(unit,PassiveGrant{{"woundedtint"},-1});tickStates();
        check(passiveTints.at(id).color==ColorStruct{0,0,200},"tint before condition");
        check(!has("animconditional") && has("animalways") && !has("animevent") && has("animonly"),"initial visibility");
    }
    if(frame==21) {
        unit->Health=unit->Type->Strength/2;tickStates();
        check(!has("animconditional") && has("animevent"),"condition and delay");
        check(stateSounds.empty(),"state sound waits for delay");
        check(evaCalls==2,"EVA plays once on state entry");
    }
    if(frame==36) {
        tickStates();
        check(stateSounds.size()==1 && stateSounds.front()==unit->GetCenterCoords(),"one sound on delayed state entry");
        check(passiveTints.at(id).color==ColorStruct{255,0,0} && passiveTints.at(id).strength==75 && !unit->IsIronCurtained(),"combined tint without invulnerability");
        check(has("animconditional") && VisualScale::percent(id)==200,"delayed activation and scale");
        auto& record=attachedAnims.at({id,"animconditional"});AnimFrame resolver;
        auto anim=resolver.resolve(record);check(anim!=nullptr,"animation object");
        auto entry=VisualScale::attachedAnims.extract(anim->UniqueID);
        int normal=animWidth(anim);VisualScale::attachedAnims.insert(std::move(entry));
        int scaled=animWidth(anim);
        check(normal>0 && std::abs(normal*2-scaled)<=2,"animation raster scales");
        VisualScale::base[id]=25;
        int reduced=animWidth(anim);
        check(VisualScale::percent(id)==50 && reduced>0 && reduced<normal,"animation follows live scale");
        VisualScale::base.erase(id);
    }
    if(frame==37 && !loading) check(ScenarioClass::SaveGame("Saved Games\\PassiveAnimations.sav",L"PassiveAnimations"),"saved");
    if(frame==40) {
        tickStates();
        check(stateSounds.size()==(loading?0u:1u) && activeAnimStates.contains({id,"soundstate"}),"active state sound does not repeat");
        check(evaCalls==(loading?0:2) && activeAnimStates.contains({id,"evastate"}),"active EVA does not repeat");
        check(has("animconditional") && has("animalways") && has("animevent") && has("animonly") &&
            VisualScale::attachedAnims.at(attachedAnims.at({id,"animconditional"}).id)==id && VisualScale::percent(id)==200,"retained after save");
        check(passiveTints.at(id).color==ColorStruct{255,0,0} && passiveTints.at(id).strength==75,"tint after load");
        unit->Health=unit->Type->Strength;tickStates();
        check(passiveTints.at(id).color==ColorStruct{0,0,200} && passiveTints.at(id).strength==50,"condition exits restore tint");
        check(!has("animconditional") && has("animalways") && !has("animevent") && has("animonly") && VisualScale::percent(id)==100,"condition exit");
        auto cloak=unit->CloakState;unit->CloakState=CloakState::Cloaked;tickStates();
        check(!has("animalways") && !has("animonly"),"cloak hides animation");
        check(!visibleTint(unit),"cloak hides tint");
        unit->CloakState=cloak;tickStates();
        check(has("animalways") && has("animonly"),"uncloak restores animation");
        warheadGrants[id].skills.erase("animonly");removedPassives[id].insert("animonly");tickStates();
        check(!has("animonly"),"removed passive clears animation");
        unit->IronCurtain(75,house,false);
        check(unit->IsIronCurtained() && !visibleTint(unit),"iron curtain takes precedence");
        removeHeldPassive(unit,"tintonly");tickStates();
        check(!passiveTints.contains(id),"lost passive clears tint");
        TerminateProcess(GetCurrentProcess(),0);
    }
    return 0;
}
