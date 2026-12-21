#include "../../../src/Starfall.cpp"
namespace {
void check(bool ok,const char* label) {
    std::ofstream("aura.log",std::ios::app)<<(ok?"PASS ":"FAIL ")<<label<<"\n";
    if(!ok) TerminateProcess(GetCurrentProcess(),2);
}
UnitClass* tank(HouseClass* house,CellStruct pos) {
    auto u=static_cast<UnitClass*>(UnitTypeClass::Find("MTNK")->CreateObject(house));
    auto c=MapClass::Instance.TryGetCellAt(pos);
    check(c && u && u->Unlimbo(c->GetCoordsWithBridge(),DirType::North),"placed tank");
    u->QueueMission(Mission::Guard,false);return u;
}
InfantryClass* infantry(const char* type,HouseClass* house,CellStruct cell) {
    auto u=static_cast<InfantryClass*>(InfantryTypeClass::Find(type)->CreateObject(house));
    auto at=MapClass::Instance.GetCellAt(cell)->GetCoordsWithBridge();
    check(u && u->Unlimbo(at,DirType::North),"placed infantry");
    u->QueueMission(Mission::Guard,false);return u;
}
void moveTo(UnitClass* u,CellStruct pos) {
    auto c=MapClass::Instance.TryGetCellAt(pos);
    check(c && u->Limbo() && u->Unlimbo(c->GetCoordsWithBridge(),DirType::North),"moved tank");
}
bool has(TechnoClass* u,const char* id) {
    vector<string> ids;extraSkills(u,&ids);return includes(ids,id);
}
void settle() {refreshAuras();tickGains();tickStates();dispatch();}
}
DEFINE_HOOK(0x55B4EB,SF_TestAura,5) {
    if(GetFileAttributesA("Starfall.test")==INVALID_FILE_ATTRIBUTES) return 0;
    const bool loading=GetFileAttributesA("reload.flag")!=INVALID_FILE_ATTRIBUTES;
    const int frame=Unsorted::CurrentFrame;
    if(!loading && frame!=20) return 0;
    if(loading && frame!=24 && frame!=30 && frame!=45) return 0;
    auto owner=HouseClass::CurrentPlayer;
    auto foe=HouseClass::FindByPlayerAt(HouseClass::PlayerAtB);
    if(!loading) {
        check(skills.contains("beacon") && skills.contains("enemybeacon") && skills.contains("selfbeacon") &&
            !skills.contains("invalidnested") && !skills.contains("invalidrange") && !skills.contains("unknowngift") &&
            !skills.contains("invalidkind") && !skills.contains("invalidhouse") && !skills.contains("wrongtrigger") &&
            skills.contains("stackbeacon") && !skills.contains("invalidstack"),"configuration");
        CellStruct anchor{};
        bool vacant=false;
        for(short y=52;!vacant && y<77;++y) for(short x=48;!vacant && x<70;++x) {
            vacant=true;
            for(short offset=0;offset<=7;++offset) {
                CellStruct p{short(x+offset),y};auto c=MapClass::Instance.TryGetCellAt(p);
                if(!c || !MapClass::Instance.IsWithinUsableArea(p,false) || c->FirstObject) {vacant=false;break;}
            }
            for(short dy:{short(-1),short(1)}) {
                CellStruct p{short(x+1),short(y+dy)};auto c=MapClass::Instance.TryGetCellAt(p);
                if(!c || c->FirstObject || !MapClass::Instance.IsWithinUsableArea(p,false)) vacant=false;
            }
            if(vacant) anchor={x,y};
        }
        check(vacant,"clear fixture area");
        auto rowCell=[&](int x) {return CellStruct{short(anchor.X+x),anchor.Y};};
        auto first=tank(owner,rowCell(0)),target=tank(owner,rowCell(3)),second=tank(owner,rowCell(6));
        CellStruct distant{};
        bool foundFar=false;
        for(short y=4;!foundFar && y<120;++y) for(short x=4;!foundFar && x<120;++x) {
            int dx=x-anchor.X,dy=y-anchor.Y;
            if(dx*dx+dy*dy<=35*35) continue;
            CellStruct p{x,y};auto c=MapClass::Instance.TryGetCellAt(p);
            if(c && MapClass::Instance.IsWithinUsableArea(p,false) && !c->FirstObject) {distant=p;foundFar=true;}
        }
        check(foundFar,"distant fixture cell");
        auto hostile=tank(foe,distant);
        auto gi=infantry("E1",owner,{short(anchor.X+1),short(anchor.Y-1)});
        auto conscript=infantry("E2",owner,{short(anchor.X+1),short(anchor.Y+1)});
        check(auraTargets(conscript,skills.at("researchbeacon").aura).empty() &&
            !has(conscript,"researchstackgift"),"aura recipient requires research");
        check(Research::grantNamed(owner->ArrayIndex,owner->Type->ID,"auratestresearch")>=0,"grant aura research");
        discoverAuras=true;settle();
        check(unitStacks(conscript,"researchstackgift")==1 && conscript->FirepowerMultiplier==1.0,
            "lone researched conscript has no bonus");
        const auto ownerAllies=owner->Allies,foeAllies=foe->Allies;
        owner->Allies.Add(foe);foe->Allies.Add(owner);
        auto ally=infantry("E2",foe,rowCell(2));
        discoverAuras=true;settle();
        check(unitStacks(conscript,"researchstackgift")==2 && std::abs(conscript->FirepowerMultiplier-1.05)<0.00001 &&
            std::abs(conscript->ArmorMultiplier-1.05)<0.00001 && !has(ally,"researchstackgift"),
            "unresearched ally supplies a layer without receiving the bonus");
        ally->UnInit();
        owner->Allies=ownerAllies;foe->Allies=foeAllies;
        settle();
        check(unitStacks(conscript,"researchstackgift")==1 && conscript->FirepowerMultiplier==1.0,
            "withdrawing the allied layer returns to zero bonus");
        grantToUnit(first,PassiveGrant{{"beacon","enemybeacon","selfbeacon","stackbeacon","duplicatestackbeacon"},-1});
        grantToUnit(second,PassiveGrant{{"beacon","stackbeacon"},-1});
        passiveStacks[first->UniqueID]["beacon"]=passiveStacks[second->UniqueID]["beacon"]=1;
        passiveStacks[first->UniqueID]["stackbeacon"]=passiveStacks[second->UniqueID]["stackbeacon"]=1;
        settle();
        check(has(target,"armorgift") && !has(first,"armorgift") && !has(hostile,"armorgift") &&
            auraGrants.at(target->UniqueID).at("armorgift").sources==2 && std::abs(target->ArmorMultiplier-1.2)<0.00001 &&
            triggerTotals[target->UniqueID]["welcome"]==1,"local range and overlap");
        auto snapshot=eventSnapshot("onfire",target,hostile,target,hostile,0);
        check(auraGrants.at(target->UniqueID).at("stackgift").layers()==2 && snapshot.heldStacks("stackgift")==2 &&
            std::abs(target->SpeedMultiplier-1.2)<0.00001,"distinct stack providers and event snapshot");
        check(!changeStacks(target->UniqueID,"stackgift",1,2),"aura layers respect stack cap");
        PassiveAction reduction{};
        reduction.action="changepassivestack";reduction.target="self";reduction.passive="stackgift";reduction.amount=-10;
        Objects live{{target->UniqueID,target}};
        check(!apply(reduction,snapshot,target,live,0) && unitStacks(target,"stackgift")==2,"aura layers survive manual reduction");
        passiveStacks[second->UniqueID].erase("stackbeacon");settle();
        check(unitStacks(target,"stackgift")==1 && std::abs(target->SpeedMultiplier-1.1)<0.00001,"stack source withdrawal");
        passiveStacks[second->UniqueID]["stackbeacon"]=1;settle();
        check(has(gi,"armorgift") && !has(conscript,"armorgift"),"specific infantry in mixed target list");
        check(has(hostile,"enemymark") && !has(first,"enemymark") && !has(hostile,"firegift") &&
            has(first,"firegift") && has(target,"firegift"),"global filters");
        auto before=Research::balance(foe->ArrayIndex);
        capture("onfire",hostile,target,hostile,target,0);dispatch();
        check(Research::balance(foe->ArrayIndex)==before+1,"global event passive");
        passiveStacks[second->UniqueID].erase("beacon");settle();
        passiveStacks[first->UniqueID].erase("beacon");passiveStacks[second->UniqueID]["beacon"]=1;settle();
        check(has(target,"armorgift") && triggerTotals[target->UniqueID]["welcome"]==1,"atomic handoff");
        moveTo(target,rowCell(2)); // Outside source two, but still covered until the next 15-frame scan.
        check(has(target,"armorgift"),"membership cached");
        std::ofstream("aura.ids")<<second->UniqueID<<" "<<target->UniqueID<<" "<<anchor.X<<" "<<anchor.Y;
        check(ScenarioClass::SaveGame("Saved Games\\Aura.sav",L"Aura"),"saved");
        TerminateProcess(GetCurrentProcess(),0);
    } else {
        DWORD sourceID=0,targetID=0;CellStruct pos{};
        std::ifstream("aura.ids")>>sourceID>>targetID>>pos.X>>pos.Y;
        UnitClass *source=nullptr,*target=nullptr;
        for(auto u:UnitClass::Array) {if(u->UniqueID==sourceID) source=u;if(u->UniqueID==targetID) target=u;}
        check(source && target,"restored units");
        if(frame==24) {
            check(has(target,"armorgift") && triggerTotals[targetID]["welcome"]==1,"loaded sample");
            check(unitStacks(target,"stackgift")==2 && std::abs(target->SpeedMultiplier-1.2)<0.00001,"loaded stack layers before refresh");
        }
        if(frame==30) {
            check(!has(target,"armorgift") && target->ArmorMultiplier==1.0,"sampled exit");
            check(unitStacks(target,"stackgift")==1 && std::abs(target->SpeedMultiplier-1.1)<0.00001,"stack layer withdrawn on sampled exit");
            pos.X+=3;moveTo(target,pos);
        }
        if(frame==45) {
            check(has(target,"armorgift") && triggerTotals[targetID]["welcome"]==2,"real reacquisition");
            grantToUnit(target,PassiveGrant{{"armorgift"},-1});
            int damage=INT_MAX/4;
            source->ReceiveDamage(&damage,0,RulesClass::Instance->C4Warhead,nullptr,true,false,nullptr);
            check(!has(target,"welcome") && has(target,"armorgift"),"source destruction");
            check(unitStacks(target,"stackgift")==1,"destroyed aura source withdraws its layer");
            TerminateProcess(GetCurrentProcess(),0);
        }
    }
    return 0;
}
