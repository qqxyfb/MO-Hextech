#include "../../../src/Starfall.cpp"
#include <TacticalClass.h>
#include <Surface.h>
#include <WWMouseClass.h>
#include <Drawing.h>
#include "../../../src/ResearchText.h"
#include "../WindowMouse.h"
EXPORT_FUNC(SF_ResearchDraw);
namespace {
int strikes=0;
std::set<DWORD> shotOwners;
DWORD cheeringEngineer=0;
DWORD castingDrone=0;
int infantryDrawFrame(InfantryClass* unit) {
    return reinterpret_cast<int(__thiscall*)(InfantryClass*)>(0x518D80)(unit);
}
void check(bool ok,const char* label) {
    std::ofstream("active.log",std::ios::app)<<(ok?"PASS ":"FAIL ")<<label<<"\n";
    if(!ok) TerminateProcess(GetCurrentProcess(),2);
}
bool input(Point2D p,int flags) {
    return WindowMouse::button(p,flags);
}
void click(Point2D p) {check(input(p,1) && input(p,4),"click captured");}
Point2D button(int slot) {
    auto v=DSurface::ViewBounds;return {v.X+25+slot*64,v.Y+v.Height-30};
}
Point2D screen(CoordStruct at) {
    auto tactical=TacticalClass::Instance;
    auto screen=tactical->CoordsToScreen(at);
    auto view=DSurface::ViewBounds;
    tactical->TacticalPos={screen.X-view.Width/2,screen.Y-view.Height/2};
    auto p=tactical->CoordsToClient(at).first;
    return {view.X+p.X,view.Y+p.Y};
}
void capturePreview(const char* filename) {
    auto aim=WWMouseClass::Instance->XY1;
    MapClass::Instance.MarkNeedsRedraw(2);
    GScreenClass::Instance.Render();
    WWMouseClass::Instance->XY1=aim;
    SF_ResearchDraw(nullptr);
    auto surface=DSurface::Composite;auto r=DSurface::ViewBounds;
    auto base=static_cast<const BYTE*>(surface->Lock(r.X,r.Y));check(base!=nullptr,"preview capture lock");
    std::ofstream out(filename,std::ios::binary);out<<"P6\n"<<r.Width<<" "<<r.Height<<"\n255\n";
    int pitch=surface->GetPitch();
    const int shifts[]={Drawing::RedShiftLeft,Drawing::GreenShiftLeft,Drawing::BlueShiftLeft};
    const int masks[]={255>>Drawing::RedShiftRight,255>>Drawing::GreenShiftRight,255>>Drawing::BlueShiftRight};
    for(int y=0;y<r.Height;++y) for(int x=0;x<r.Width;++x) {
        auto p=reinterpret_cast<const WORD*>(base+y*pitch)[x];
        for(int k=0;k<3;++k) out.put(static_cast<char>(((p>>shifts[k])&masks[k])*255/masks[k]));
    }
    surface->Unlock();
}
}
DEFINE_HOOK(0x4690D4,SF_TestActiveImpact,6) {
    auto b=R->ESI<BulletClass*>();
    if(applyingDamage && b->WH==WarheadTypeClass::Find("HE")) ++strikes;
    return 0;
}
DEFINE_HOOK(0x55B4EB,SF_TestActiveOrders,5) {
    if(GetFileAttributesA("Starfall.test")==INVALID_FILE_ATTRIBUTES) return 0;
    int frame=Unsorted::CurrentFrame;
    bool loading=GetFileAttributesA("reload.flag")!=INVALID_FILE_ATTRIBUTES;
    if(frame<18) return 0;
    if(frame>=61 && frame<=66) {
        DWORD id=0;int ammo=0;std::ifstream("fire-pose.txt")>>id>>ammo;
        InfantryClass* gi=nullptr;
        for(auto u:InfantryClass::Array) if(u->UniqueID==id) gi=u;
        check(gi && gi->SequenceAnim!=Sequence::FireUp && gi->Ammo==ammo,"visual firing keeps simulation and ammo intact");
        const auto& art=gi->Type->Sequence->GetSequence(Sequence::FireUp);
        auto offset=infantryDrawFrame(gi)-art.StartFrame;
        if(frame<66)
            check(offset>=0 && offset<8*art.FacingMultiplier && offset%art.FacingMultiplier==frame-60,"FireUp draw advances on original timeline");
        else check(!InfantryCastArt::playing.contains(id) && (offset<0 || offset>=8*art.FacingMultiplier),"FireUp restores native drawing");
    }
    if(frame==63 || frame==64 || frame==71 || frame==72) {
        DWORD id=0;std::ifstream("delay-spawn.txt")>>id;
        TechnoClass* spawned=nullptr;
        for(auto unit:InfantryClass::Array) if(unit->UniqueID==id) spawned=unit;
        check(spawned && ownsPassive(spawned,"zzz_infantryonly")==(frame>=64) &&
              ownsPassive(spawned,"zzz_castvisual")==(frame>=72),"delays resume on exact frames with original spawned unit");
    }
    if(!loading && frame>60) {
        if(frame==70) {
            bool ended=false;
            for(auto u:UnitClass::Array) if(u->UniqueID==castingDrone) ended=u->CurrentFiringFrame==-1;
            check(ended,"vehicle firing frames return to idle");
        }
        if(frame==160) {
            bool finished=false;
            for(auto u:InfantryClass::Array) if(u->UniqueID==cheeringEngineer) finished=alive(u) && u->SequenceAnim!=Sequence::Cheer;
            check(finished,"engineer resumes normal sequence");
            TerminateProcess(GetCurrentProcess(),0);
        }
        return 0;
    }
    auto h=HouseClass::CurrentPlayer;UnitClass *tank=nullptr,*v3=nullptr;
    for(auto u:UnitClass::Array) if(u->Owner==h) {
        if(!strcmp(u->Type->ID,"MTNK") && u->GetMapCoords().X==59) tank=u;
        if(!strcmp(u->Type->ID,"V3") && u->GetMapCoords().Y==61) v3=u;
    }
    if(!tank || !v3) check(false,"casters present");
    const auto& specs=ActiveSkills::specs;
    auto cd=[&](UnitClass* u,int slot){return ActiveSkills::remaining(u,specs.at(slot));};
    if(loading) {
        if(frame==65 || frame==76)
            check(ActiveSkills::conditionsMet(v3,specs.at(9),true)==(frame==76),"nearby active delay resumes after load");
        if(frame==65) check(cd(tank,0)>0 && !cd(v3,0) && cd(tank,1)>0 && cd(v3,1)>0,"cooldown after load");
        if(frame==124) {
            int before=0;std::ifstream("hits.txt")>>before;
            check(before>0 && strikes>0 && before+strikes==20,"resumed barrage");
            TerminateProcess(GetCurrentProcess(),0);
        }
        return 0;
    }
    if(frame==18) {
        Research::ensureReady();
        check(!ownsPassive(tank,"test_point") && !skills.contains("z_invalidcast"),"INI binding overrides legacy");
        check(specs.at(7).name==L"战地维修" && specs.at(7).description==L"为选定的载具单位完全修复。" &&
              specs.at(7).icon=="维修图标.png" && skills.at("zz_repair").scriptParams.at("text")=="保持中文 ABC",
              "Chinese display text, icon path and script parameter from native INI include");
        grantToUnit(tank,PassiveGrant{{"test_point"},-1});
        check(specs.size()==16 && ActiveSkills::held(tank).size()==5 && ActiveSkills::held(v3).size()==2,"both skills bound");
        check(!skills.contains("zzz_invalidsequence") && !skills.contains("zzz_invalidanim"),"invalid caster visuals rejected");
        check(specs[0].name==L"区域轰炸" && specs[0].description==L"在选定区域连续引爆二十次弹头。" &&
              specs[1].description.empty() && specs[0].radius==3 && specs[0].range==16 &&
              skills.at("sf_activebarrage").scriptParams.at("warhead")=="HE","INI display and parameters");
        auto point=std::find_if(specs.begin(),specs.end(),[](const auto& s){return s.id=="test_point";});
        check(point!=specs.end() && point->indicatorTexture=="missing-preview.png" && point->indicatorOpacity==80 &&
              point->arrowWidth==1.25 && point->arrowHead==22 && point->arrowTail==32,"indicator configuration parsed");
        grantToUnit(v3,PassiveGrant{{"z_pointvariant"},-1});
        check(ActiveSkills::execute(h->ArrayIndex,5,v3->UniqueID,0,v3->GetMapCoords()) &&
              cd(v3,5)==77 && scriptTimers.state.at({v3->UniqueID,"z_pointvariant","value"}).integer==23,"shared script variant");
        removeHeldPassive(v3,"z_pointvariant");
        ObjectClass::CurrentObjects.Clear();v3->Select();tank->Select();
        check(ObjectClass::CurrentObjects.Count==2,"mixed selection");
        MapClass::Instance.Reveal(h);
        tank->IronCurtain(600,h,false);v3->IronCurtain(600,h,false);
        auto surface=DSurface::Composite;
        const auto& view=DSurface::ViewBounds;
        int textWidth=ResearchText::maskFor(specs[0].description.c_str(),15).w;
        RectangleStruct sample{view.X+8,view.Y+view.Height-98,textWidth+25,24};
        const auto backdrop=Drawing::RGB_To_Int(13,25,37);
        Point2D left{sample.X,sample.Y},last{sample.X+textWidth+15,sample.Y},outside{last.X+1,last.Y};
        surface->FillRect(&sample,0);
        WWMouseClass::Instance->XY1=button(1);SF_ResearchDraw(nullptr);
        check(!surface->GetPixel(&left),"no tooltip without configured description");
        WWMouseClass::Instance->XY1=button(0);SF_ResearchDraw(nullptr);
        check(textWidth>0 && surface->GetPixel(&left)==backdrop && surface->GetPixel(&last)==backdrop &&
              !surface->GetPixel(&outside),"tooltip fits only configured Chinese description");
        click(button(0));
        auto location=screen(tank->GetCoords());
        check(input(location,0x10) && input(location,0x40) && !cd(tank,0),"canceled without orders");
        check(!ActiveSkills::execute(h->ArrayIndex,0,tank->UniqueID,0,{76,80}),"outside cast range rejected");
        check(!ActiveSkills::execute(h->ArrayIndex,2,tank->UniqueID,0,{}),"missing unit rejected");
    }
    if(frame==21 || frame==35) {
        CellStruct at=frame==21?CellStruct{62,63}:CellStruct{65,66};
        screen(MapClass::Instance.GetCellAt(at)->GetCoordsWithBridge());
    }
    if(frame==22) {
        click(button(0));
        auto cell=tank->GetMapCoords();cell.X+=3;cell.Y+=2;
        auto p=screen(MapClass::Instance.GetCellAt(cell)->GetCoordsWithBridge());
        auto oldMouse=WWMouseClass::Instance->XY1;WWMouseClass::Instance->XY1=p;
        capturePreview("active-area-preview.ppm");WWMouseClass::Instance->XY1=oldMouse;click(p);
    }
    if(frame==36) {
        check(cd(tank,0)>0 && !cd(v3,0) && strikes>0,"single nearest caster");
        click(button(1));
        CellStruct aim{65,66};auto p=screen(MapClass::Instance.GetCellAt(aim)->GetCoordsWithBridge());
        auto oldMouse=WWMouseClass::Instance->XY1;WWMouseClass::Instance->XY1=p;
        capturePreview("active-direction-preview.ppm");WWMouseClass::Instance->XY1=oldMouse;click(p);
    }
    if(frame>36 && frame<48) for(auto b:BulletClass::Array) {
        if(b->Owner && b->WeaponType==WeaponTypeClass::Find("120mm") && passiveBullets.contains(b->UniqueID) && b->Target) {
            CellStruct endpoint{};
            check(ActiveSkills::aim(specs[1],b->Owner,nullptr,{65,66},endpoint) &&
                CellClass::Coord2Cell(b->Target->GetCoords())==endpoint,"projectile endpoint");
            shotOwners.insert(b->Owner->UniqueID);
        }
    }
    if(frame==48) {
        check(cd(v3,1)>0 && cd(tank,1)>0,"both directional cooldowns");
        check(shotOwners.contains(tank->UniqueID) && shotOwners.contains(v3->UniqueID),"both directional shots");
        check(ObjectClass::CurrentObjects.Count==2,"directional cast preserves selection");
        capturePreview("active-cooldown-preview.ppm");
        click(button(2));click(screen(v3->GetCenterCoords()));
    }
    if(frame==52) {
        check(cd(tank,2)>0,"unit target");
        click(button(3));
        click(screen(MapClass::Instance.GetCellAt(CellStruct{70,70})->GetCoordsWithBridge()));
        click(screen(MapClass::Instance.GetCellAt(CellStruct{61,64})->GetCoordsWithBridge()));
        click(button(4));click(button(4));
        grantToUnit(v3,PassiveGrant{{"zz_wait"},-1});
        check(!ActiveSkills::conditionsMet(v3,specs.at(9),true) && !nearbySamples.contains({v3->UniqueID,"zz_wait"}),
              "active preview does not start sampling");
    }
    if(frame==56) {
        grantToUnit(v3,PassiveGrant{{"zzzz_delay"},-1});
        check(ActiveSkills::execute(h->ArrayIndex,13,v3->UniqueID,0,{62,68}) && cd(v3,13)==40 &&
              delayedResults.size()==1 && delayedResults.begin()->second.spawned.size()==1,"queued delay starts cooldown once");
        std::ofstream("delay-spawn.txt")<<delayedResults.begin()->second.spawned.front();
    }
    if(frame==60) {
        check(scriptTimers.state.at({tank->UniqueID,"test_point","value"}).integer==11,"independent skill parameters");
        const auto& point=scriptTimers.state.at({tank->UniqueID,"test_point","point"});
        check(point.fields.at("x").integer==61 && point.fields.at("y").integer==64,"exact clicked cell");
        check(scriptTimers.state.at({tank->UniqueID,"test_pulse","pulses"}).integer==1 && cd(tank,4)>0,"immediate cast once");
        std::ofstream("hits.txt")<<strikes;
        auto gi=abstract_cast<InfantryClass*>(spawnUnit(InfantryTypeClass::Find("E1"),h,tank->GetCenterCoords()));
        check(gi && grantToUnit(gi,PassiveGrant{{"zzzz_firepose","zzzz_turnpose"},-1}),"armed GI ready for cast");
        auto& fire=gi->Type->Sequence->GetSequence(Sequence::FireUp);
        check(fire.CountFrames==6 && fire.FacingMultiplier==6,"GI has six native firing frames");
        gi->SetDestination(MapClass::Instance.GetCellAt(CellStruct{62,72}),true);
        auto destination=gi->Destination;
        auto sequence=gi->SequenceAnim;
        int value=gi->Animation.Value;
        auto bullets=BulletClass::Array.Count;
        const CellStruct castCell{65,67};
        auto expected=gi->GetTargetDirection(MapClass::Instance.GetCellAt(castCell));
        DirStruct away=expected;
        away.Raw+=0x8000;
        gi->PrimaryFacing.SetCurrent(away);
        check(destination && ActiveSkills::execute(h->ArrayIndex,14,gi->UniqueID,0,castCell) && gi->Destination==destination &&
              gi->PrimaryFacing.Current()==away &&
              gi->SequenceAnim==sequence && gi->Animation.Value==value && BulletClass::Array.Count==bullets &&
              infantryDrawFrame(gi)>=fire.StartFrame,"FireUp cast preserves orders and native weapon state");
        check(specs[15].infantrySequence==Sequence::FireUp && specs[15].vehicleFire &&
              ActiveSkills::execute(h->ArrayIndex,15,gi->UniqueID,0,castCell) && !gi->Destination &&
              gi->PrimaryFacing.Current()==expected && gi->SecondaryFacing.Current()==expected &&
              InfantryCastArt::playing.at(gi->UniqueID).sequence==Sequence::FireUp &&
              BulletClass::Array.Count==bullets,"interrupting cast faces point and plays default firing pose");
        std::ofstream("fire-pose.txt")<<gi->UniqueID<<" "<<gi->Ammo;
        check(ScenarioClass::SaveGame("Saved Games\\Active.sav",L"Active Skills"),"saved");
        // Ordinary terrain must still accept a real move order after exiting skill mode.
        auto ground=screen(MapClass::Instance.GetCellAt(CellStruct{64,64})->GetCoordsWithBridge());
        int before=EventClass::OutList.Count;
        bool forwarded=!input(ground,1);
        forwarded &= !input(ground,4);
        if(EventClass::OutList.Count==before) {input(ground,16);input(ground,64);}
        bool mission=false;
        for(int i=before;i<EventClass::OutList.Count;++i) {
            auto type=EventClass::OutList[i].Type;
            mission|=type==EventType::MegaMission || type==EventType::MegaMissionF;
        }
        check(forwarded && mission,"ordinary terrain issues a native order");
        check(specs[0].interruptOrders && !specs[5].interruptOrders,"interrupt settings parsed");
        grantToUnit(v3,PassiveGrant{{"z_pointvariant"},-1});
        counts[v3->UniqueID][specs[5].id].next=0;
        v3->SetTarget(tank);
        check(!ActiveSkills::execute(h->ArrayIndex,5,v3->UniqueID,0,{0,0}) && v3->Target==tank,"invalid cast preserves orders");
        check(ActiveSkills::execute(h->ArrayIndex,5,v3->UniqueID,0,v3->GetMapCoords()) && v3->Target==tank,"configured cast preserves orders");
        counts[v3->UniqueID][specs[5].id].next=0;
        ActiveSkills::specs[5].interruptOrders=true;
        v3->SetDestination(MapClass::Instance.GetCellAt(CellStruct{63,65}),true);
        check(ActiveSkills::execute(h->ArrayIndex,5,v3->UniqueID,0,v3->GetMapCoords()) && !v3->Target && !v3->Destination && !v3->NavQueue.Count,"default cast interrupts attack and movement");
        grantToUnit(tank,PassiveGrant{{"zz_repair","zz_call","zz_visual"},-1});
        const auto caster=tank->UniqueID;
        auto flashes=[&] {
            int count=0;
            for(auto a:AnimClass::Array) if(a->Type==AnimTypeClass::Find("PIFF") && a->OwnerObject==v3) ++count;
            return count;
        };
        const int beforeRepair=flashes();
        soundIndices.erase("hornetlanding");
        UnitHealth::heal(v3,UnitHealth::read(v3).maximum);
        check(!ActiveSkills::execute(h->ArrayIndex,7,caster,v3->UniqueID,{}) && !cd(tank,7),"full health keeps active repair ready");
        check(flashes()==beforeRepair && !soundIndices.contains("hornetlanding"),"failed active skips animation and sound");
        const auto full=UnitHealth::read(v3).current;
        UnitHealth::heal(v3,full-25);
        check(ActiveSkills::execute(h->ArrayIndex,7,caster,v3->UniqueID,{}) && UnitHealth::read(v3).current==full-8 &&
              cd(tank,7)==30 && !ActiveSkills::execute(h->ArrayIndex,7,caster,v3->UniqueID,{}),"targeted INI repair and cooldown");
        check(flashes()==beforeRepair+1 && soundIndices.contains("hornetlanding"),"successful active plays animation and sound once");
        const CellStruct rally{62,64};
        const int beforeVisual=AnimClass::Array.Count;
        check(ActiveSkills::execute(h->ArrayIndex,8,caster,0,rally) && cd(tank,8)==15 &&
              AnimClass::Array.Count==beforeVisual+1 && AnimClass::Array.Items[beforeVisual]->GetMapCoords()==rally,
              "animation-only active at selected cell");
        check(ActiveSkills::execute(h->ArrayIndex,6,caster,0,rally),"cast ordered point results");
        bool trained=false;
        for(auto unit:InfantryClass::Array)
            if(unit->Owner==h && ownsPassive(unit,"zz_repair") && unit->GetMapCoords()==rally) trained=true;
        check(trained,"spawned unit at cast point receives follow-up");
        auto makeEngineer=[&] {
            auto u=spawnUnit(InfantryTypeClass::Find("ENGINEER"),h,tank->GetCenterCoords());
            check(u && grantToUnit(u,PassiveGrant{{"zz_wounded"},-1}),"conditional caster created");
            return u;
        };
        auto a=makeEngineer(),b=makeEngineer();
        ObjectClass::CurrentObjects.Clear();a->Select();b->Select();
        auto queued=EventClass::OutList.Count;
        click(button(0));
        check(EventClass::OutList.Count==queued && ownsPassive(a,"zz_wounded"),"unavailable button consumes click without order");
        const int half=UnitHealth::read(b).maximum/2;
        UnitHealth::heal(b,half);
        click(button(0));
        check(EventClass::OutList.Count==queued+1 && EventClass::OutList[queued].Place.HeapID==b->UniqueID,
              "mixed selection queues only eligible caster");
        UnitHealth::heal(b,half+1);
        check(!ActiveSkills::execute(h->ArrayIndex,10,b->UniqueID,0,{}) && !ActiveSkills::remaining(b,specs[10]),
              "order rechecks health before casting");
        UnitHealth::heal(b,half);
        check(ActiveSkills::execute(h->ArrayIndex,10,b->UniqueID,0,{}) && !ActiveSkills::conditionsMet(b,specs[10],true),
              "conditional cast at inclusive boundary");
        UnitHealth::heal(b,half);
        check(ActiveSkills::remaining(b,specs[10])==30 && !ActiveSkills::execute(h->ArrayIndex,10,b->UniqueID,0,{}),
              "regaining condition preserves cooldown");
        removeHeldPassive(tank,"zz_repair");
        removeHeldPassive(tank,"zz_call");
        grantToUnit(a,PassiveGrant{{"zzz_castvisual"},-1});
        auto engineer=abstract_cast<InfantryClass*>(a);
        check(ActiveSkills::execute(h->ArrayIndex,11,a->UniqueID,0,{}) && engineer->SequenceAnim!=Sequence::Cheer &&
              InfantryCastArt::playing.at(a->UniqueID).sequence==Sequence::Cheer &&
              ActiveSkills::remaining(a,specs[11])==15,"engineer plays native cast gesture");
        cheeringEngineer=a->UniqueID;
        auto coilType=BuildingTypeClass::Find("TESLA");
        check(coilType!=nullptr,"tesla coil fixture type exists");
        auto building=static_cast<BuildingClass*>(coilType->CreateObject(h));
        check(building && building->Unlimbo(MapClass::Instance.GetCellAt(CellStruct{58,70})->GetCoords(),DirType::North),"placed casting building");
        auto castVisual=[&](TechnoClass* unit) {
            grantToUnit(unit,PassiveGrant{{"zzz_castvisual"},-1});
            return ActiveSkills::execute(h->ArrayIndex,11,unit->UniqueID,0,{});
        };
        auto drone=abstract_cast<UnitClass*>(spawnUnit(UnitTypeClass::Find("DRON"),h,tank->GetCenterCoords()));
        check(drone && drone->Type->FiringFrames==4,"placed native SHP vehicle");
        const int shots=BulletClass::Array.Count,anims=AnimClass::Array.Count;
        check(castVisual(drone) && drone->CurrentFiringFrame==7 && !drone->Target &&
              BulletClass::Array.Count==shots && AnimClass::Array.Count==anims,"vehicle plays own attack without firing");
        castingDrone=drone->UniqueID;
        // Give the fixture tank a visible native turret travel even when the mod supplies no recoil art.
        tank->Type->TurretRecoil=true;
        tank->TurretRecoil.Turret={8,2,4,1};
        check(castVisual(tank) && tank->TurretRecoil.State==RecoilData::RecoilState::Compressing &&
              BulletClass::Array.Count==shots && AnimClass::Array.Count==anims,"voxel turret uses native recoil");
        auto slot=BuildingAnimSlot::Special;
        check(castVisual(building) && building->GetAnim(slot) &&
              building->GetAnim(slot)->Type==AnimTypeClass::Find(building->Type->GetBuildingAnim(slot).Anim),
              "building plays its native special slot");
        auto first=building->GetAnim(slot)->UniqueID;
        counts[building->UniqueID][specs[11].id].next=0;
        check(castVisual(building) && building->GetAnim(slot)->UniqueID!=first,"recast restarts the building slot");
        grantToUnit(tank,PassiveGrant{{"zzz_infantryonly"},-1});
        tank->SetTarget(v3);
        check(!ActiveSkills::conditionsMet(tank,specs[12],true) && !ActiveSkills::execute(h->ArrayIndex,12,caster,0,{}) &&
              !cd(tank,12) && tank->Target==v3,"unavailable caster visual preserves orders and cooldown");
    }
    return 0;
}
