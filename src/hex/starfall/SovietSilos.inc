// One shared definition, one native SuperClass per house. As with reverse
// sync, add the type to every house in the same order on every client.
static constexpr const char* secondNuke="HXSecondNuke";
static bool prepareSecondNuke() {
    auto* base=SuperWeaponTypeClass::Find("NukeSpecial");
    if(!base || !WeaponTypeClass::Find("NukeCarrier") || !WeaponTypeClass::Find("NukePayload")) return false;
    auto* type=SuperWeaponTypeClass::Find(secondNuke);
    if(!type) {
        for(auto* owner:gHouses) if(owner->Supers.Count!=SuperWeaponTypeClass::Array.Count) return false;
        auto* ini=GameCreate<CCINIClass>();
        auto put=[&](const char* key,const char* value){ini->WriteString(secondNuke,key,value);};
        put("Name","Tactical Nuke II");put("UIName","NAME:Nuke");put("Type","MultiMissile");
        put("Action","Nuke");put("Cursor","Nuke");put("NoCursor","NoCanDo");
        put("SidebarPCX","nukeicon.pcx");put("ShowTimer","yes");put("IsPowered","true");
        put("RechargeTime","10");put("WeaponType","NukeCarrier");put("Nuke.Payload","NukePayload");
        put("Nuke.SiloLaunch","yes");put("SW.ActivationSound","NukeSiren");put("Range","9");
        put("LineMultiplier","3");put("SW.AITargeting","Nuke");put("AIDefendAgainst","yes");
        put("SW.Inhibitors","CACEAS,FAINHI,FAINHIB,RACC,COON,FAJAMM");
        put("SW.CreateRadarEvent","yes");put("EVA.Ready","EVA_BattlePowerReady");
        put("Message.Launch","NAME:NUKEACTIVE");put("Message.FirerColor","yes");
        put("Light.Ambient","90");put("Light.Blue","25");put("Light.Green","70");put("Light.Red","120");
        put("DisableableFromShell","no");
        using Constructor=SuperWeaponTypeClass* (__thiscall*)(void*,const char*);
        type=reinterpret_cast<Constructor>(0x6CE5B0)(YRMemory::AllocateChecked(sizeof(SuperWeaponTypeClass)),secondNuke);
        const bool ok=type->LoadFromINI(ini);
        GameDelete(ini);
        if(!ok) return false;
    }
    type->UIName=L"核弹攻击 II";
    type->RechargeTime=base->RechargeTime;
    for(auto* house:HouseClass::Array) if(house && house->Supers.Count==type->ArrayIndex) {
        using Constructor=SuperClass* (__thiscall*)(void*,SuperWeaponTypeClass*,HouseClass*);
        auto* power=reinterpret_cast<Constructor>(0x6CAF90)(YRMemory::AllocateChecked(sizeof(SuperClass)),type,house);
        if(house->Supers.Count==type->ArrayIndex) house->Supers.AddItem(power);
    }
    for(auto* owner:gHouses) if(!owner->Supers.GetItemOrDefault(type->ArrayIndex)) return false;
    return true;
}
static void syncSilos(int h) {
    auto& state=sovietHouses[h];
    bool active=alliedSeats[h].has("HX_S_NUK_07");
    if(!active && !state.silos.ids[0]) return;
    auto* owner=gHouses[h];
    auto* base=SuperWeaponTypeClass::Find("NukeSpecial");
    auto* type=SuperWeaponTypeClass::Find(secondNuke);
    if(!base || !type) return;
    auto* first=owner->Supers.GetItemOrDefault(base->ArrayIndex);
    auto* second=owner->Supers.GetItemOrDefault(type->ArrayIndex);
    if(!first || !second) return;
    std::array<BuildingClass*,2> silos{};
    int n=0;
    if(active) for(auto* b:owner->Buildings) {
        if(operational(b) && b->Owner==owner && std::string_view(b->Type->ID)=="NAMISL") {
            silos[n++]=b;
            if(n==2) break;
        }
    }
    const auto previous=state.silos.ids;
    if(n==2 && (silos[1]->UniqueID==previous[0] || (silos[0]->UniqueID!=previous[0] && silos[1]->UniqueID==previous[1]))) std::swap(silos[0],silos[1]);
    const auto key=[&](int idx){return (std::uint64_t(h)<<32)|unsigned(idx);};
    if(state.silos.update(n?silos[0]->UniqueID:0,n>1?silos[1]->UniqueID:0) && second->IsPresent) {
        const int left=second->RechargeTimer.GetTimeLeft();
        first->SetCharge(second->IsReady?100:0);
        first->SetReadiness(second->IsReady);
        first->RechargeTimer.Start(left);
        gameCards.cycles[key(base->ArrayIndex)]=gameCards.cycles[key(type->ArrayIndex)];
    }
    if(n!=2 || previous[1]!=state.silos.ids[1] || !first->IsPresent) {
        if(second->IsPresent) {SuperClass::ShowTimers.Remove(second);second->Lose();}
        gameCards.cycles.erase(key(type->ArrayIndex));
        if(n!=2 || !first->IsPresent) return;
    }
    // A one-time grant survives native prerequisite sweeps for unlisted
    // supers. A successful cast consumes it. Reissue with a fresh full cycle.
    if(!second->IsPresent) {
        if(!second->Grant(true,false,false)) return;
        second->SetCharge(0);
        second->SetReadiness(false);
        second->RechargeTimer.Start(type->RechargeTime);
        gameCards.cycles.erase(key(type->ArrayIndex));
        SuperClass::ShowTimers.AddUnique(second);
        if(owner->IsCurrentPlayer()) {
            SidebarClass::Instance.AddCameo(AbstractType::Special,type->ArrayIndex);
            SidebarClass::Instance.RepaintSidebar(1);
        }
    }
    // Ares normally considers all buildings granting the same power.
    // With two silos each timer must observe its own building's status.
    auto suspend=[&](SuperClass* power,BuildingClass* b) {
        const bool hold=owner->HasLowPower() || b->IsUnderEMP() || b->Deactivated || !b->IsPowerOnline();
        if(power->IsSuspended!=hold) power->SetOnHold(hold);
    };
    suspend(first,silos[0]);
    suspend(second,silos[1]);
}
static BYTE* aresBase=nullptr;
// Ares normally sends one-time grants straight to the payload path.
// Route only our second charge through the regular silo selection loop.
static bool __fastcall secondCharge(SuperClass* sw) {
    return gState==State::Active && sw && sw->Type && std::string_view(sw->Type->ID)==secondNuke;
}
static __declspec(naked) void requireSilo() {
    __asm {
        pushad
        mov ecx,edi
        call secondCharge
        test al,al
        jz normal
        cmp al,al
        jmp finish
    normal:
        cmp byte ptr [edi+6dh],0
    finish:
        popad
        mov eax,[esp+28h]
        ret
    }
}
// Ares MultiMissile.Activate calls the launch-site predicate before it
// queues Mission::Missile. Validate the second silo against NukeSpecial's
// native requirements without changing NAMISL or the shared SWTypeExt.
static bool __fastcall siloPredicate(void* handler,void*,BYTE* ext,CellStruct target,BuildingClass* b,bool ignoreRange) {
    using Check=bool(__thiscall*)(void*,BYTE*,CellStruct,BuildingClass*,bool);
    const auto check=reinterpret_cast<Check>(aresBase+0x6da20);
    auto* type=*reinterpret_cast<SuperWeaponTypeClass**>(ext);
    if(gState!=State::Active || !type || !b || !b->Owner) return check(handler,ext,target,b,ignoreRange);
    const std::string_view id=type->ID;
    const int h=seatOf(b->Owner);
    if(h<0 || (id!="NukeSpecial" && id!=secondNuke) || !alliedSeats[h].has("HX_S_NUK_07"))
        return check(handler,ext,target,b,ignoreRange);
    const auto bound=sovietHouses[h].silos.ids[id==secondNuke];
    if(!bound || b->UniqueID!=bound) return false;
    if(id==secondNuke) {
        using Lookup=BYTE*(__thiscall*)(void*,SuperWeaponTypeClass*);
        ext=reinterpret_cast<Lookup>(aresBase+0x57c70)(aresBase+0xc1c54,SuperWeaponTypeClass::Find("NukeSpecial"));
    }
    if(!ext || !check(handler,ext,target,b,ignoreRange)) return false;
    auto& m=gUnitMods[b->UniqueID].soviet;
    m.nukeTarget=target;
    m.launchOwner=h;
    return true;
}
