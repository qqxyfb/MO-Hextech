// Bind the same additional definitions on all peers before the catalog handshake.
static bool epsilonSpecial(const char* id,bool storm) {
    auto* type=SuperWeaponTypeClass::Find(id);
    if(!type) {
        for(auto* h:gHouses) if(h->Supers.Count!=SuperWeaponTypeClass::Array.Count) return false;
        auto* ini=GameCreate<CCINIClass>();
        auto put=[&](const char* k,const char* v){ini->WriteString(id,k,v);};
        put("Name",storm?"Omega Storm":"Omega Blast");
        // Action=None makes a sidebar click emit SpecialPlace immediately with no target cursor.
        // Launch's native GenericWarhead payload is inert; epsilonPower delivers the real effect on Libra.
        put("Type","GenericWarhead");put("Action","None");
        put("SW.Warhead","DummyWH");put("SW.Damage","0");
        put("SidebarPCX",storm?"psysicon.pcx":"psybicon.pcx");
        // Action=None sends a placeholder cell. No designator or visibility
        // test belongs there. The synced caster is validated at commitment.
        put("IsPowered","no");put("ShowTimer","no");
        put("DisableableFromShell","no");put("SW.FireIntoShroud","yes");
        put("RechargeTime",storm?"3":"1");put("Range","0");
        put("SW.CreateRadarEvent","no");put("SW.AITargeting","None");
        using Make=SuperWeaponTypeClass* (__thiscall*)(void*,const char*);
        type=reinterpret_cast<Make>(0x6CE5B0)(YRMemory::AllocateChecked(sizeof(SuperWeaponTypeClass)),id);
        bool ok=type->LoadFromINI(ini);
        GameDelete(ini);
        if(!ok) return false;
    }
    const auto& p=ep("HX_EP_LIBRA_05");
    // Ares rewrites GenericWarhead to SuperWeaponAllowed (127) while loading.
    // Both the native sidebar and MOEE read the final runtime Action.
    type->Action=Action::None;
    type->RechargeTime=storm?std::max(1,p.v2):std::max(1,p.v1);
    type->UIName=storm?L"终极风暴":L"终结冲击";
    for(auto* h:HouseClass::Array) if(h && h->Supers.Count==type->ArrayIndex) {
        using Make=SuperClass* (__thiscall*)(void*,SuperWeaponTypeClass*,HouseClass*);
        auto* power=reinterpret_cast<Make>(0x6CAF90)(YRMemory::AllocateChecked(sizeof(SuperClass)),type,h);
        if(h->Supers.Count==type->ArrayIndex) h->Supers.AddItem(power);
    }
    for(auto* h:gHouses) if(!h->Supers.GetItemOrDefault(type->ArrayIndex)) return false;
    return true;
}

// Clone a live merged MO rules section through INI so Ares extensions and Versus
// overrides carry over without sharing or mutating the native instance.
// MO's merged rules CCINIClass pointer lives at global 0x887048 (MOEE ADDR_INI_RULES).
// CCINIClass::INI_RA2MD (0x8870C0) is the settings INI (Intro/Options/Video), not rules:
// reading it yields 0 keys and LoadFromINI still returns true with Projectile/Warhead
// left null, which crashes native weapon threat lookups (0x772A90).
template<class T>
static T* epCloneType(const char* dstId,const char* srcId,const char* srcSection,
    const std::vector<std::pair<const char*,std::string>>& overrides={}) {
    auto* srcType=T::Find(srcId);
    if(!srcType) return nullptr;
    if(auto* existing=T::Find(dstId)) return existing;
    auto* srcIni=*reinterpret_cast<CCINIClass**>(0x887048u);
    if(!srcIni) return nullptr;
    const int keys=srcIni->GetKeyCount(srcSection);
    if(keys<=0) return nullptr;
    auto* ini=GameCreate<CCINIClass>();
    char value[1024];
    int copied=0;
    for(int i=0;i<keys;++i) {
        const char* key=srcIni->GetKeyName(srcSection,i);
        if(!key || !*key) continue;
        srcIni->ReadString(srcSection,key,"",value,sizeof(value));
        ini->WriteString(dstId,key,value);
        ++copied;
    }
    for(const auto& [key,val]:overrides) ini->WriteString(dstId,key,val.c_str());
    if(copied<=0) {GameDelete(ini);return nullptr;}
    auto* type=T::FindOrAllocate(dstId);
    const bool ok=type && type->LoadFromINI(ini);
    GameDelete(ini);
    if(!ok || !type) return nullptr;
    if constexpr(std::is_same_v<T,WeaponTypeClass>) {
        // Never expose a half-loaded weapon whose Projectile or Warhead is null.
        if(!type->Projectile || !type->Warhead) return nullptr;
    }
    return type;
}

// Prepare Target Painter clone warheads and Recall field visual capability.
static void prepareAlliedP0(std::set<hex::Id>& failed) {
    if(!gCatalog) return;
    auto enabled=[&](const char* id){auto it=gCatalog->all().find(id);return it!=gCatalog->all().end() && !it->second.deferred;};
    const bool needPainter=enabled("HX_US_SAT_02") || enabled("HX_US_SAT_11") || enabled("HX_US_SAT_21");
    if(needPainter) {
        // Ares AttachEffect reads these keys in LoadFromINI. Clone whole warheads and
        // swap SW.Warhead only inside the synchronous GenericWarhead vtable RAII scope
        // so ArmorMultiplier comes solely from Ares AttachEffect (no manual damage stacking).
        const bool base=epCloneType<WarheadTypeClass>("HXPainterBaseAreaWH","TargetPainterWH","TargetPainterWH",
            {{"AttachEffect.ArmorMultiplier","0.8"},{"AttachEffect.Duration","600"},{"CellSpread","3"},{"AttachEffect.ForceDecloak","yes"}})!=nullptr;
        const bool t2=epCloneType<WarheadTypeClass>("HXPainterT2WH","TargetPainterWH","TargetPainterWH",
            {{"AttachEffect.ArmorMultiplier","0.7"},{"AttachEffect.Duration","750"},{"CellSpread","4"},{"AttachEffect.ForceDecloak","no"}})!=nullptr;
        const bool a50=epCloneType<WarheadTypeClass>("HXPainterArea50WH","TargetPainterWH","TargetPainterWH",
            {{"AttachEffect.ArmorMultiplier","0.7"},{"AttachEffect.Duration","750"},{"CellSpread","3"},{"AttachEffect.ForceDecloak","no"}})!=nullptr;
        const bool a40=epCloneType<WarheadTypeClass>("HXPainterArea40WH","TargetPainterWH","TargetPainterWH",
            {{"AttachEffect.ArmorMultiplier","0.7"},{"AttachEffect.Duration","600"},{"CellSpread","3"},{"AttachEffect.ForceDecloak","no"}})!=nullptr;
        const bool clonesOk=base && t2 && a50 && a40 && SuperWeaponTypeClass::Find("TargetPainterSpecial")!=nullptr;
        const bool hookOk=clonesOk && installPainterGenericWarheadHook();
        if(!hookOk)
            for(const char* id:{"HX_US_SAT_02","HX_US_SAT_11","HX_US_SAT_21"}) if(enabled(id)) failed.insert(id);
    }
    if(enabled("HX_A_CHR_14") && (!AnimTypeClass::Find("BCKWRPFX") || !AnimTypeClass::Find("BCKWRP"))) failed.insert("HX_A_CHR_14");
    if(enabled("HX_A_CHR_13") && !WarheadTypeClass::Find("ChronoBeam")) failed.insert("HX_A_CHR_13");
}

// Scope changes to the native instance update. Restore even if the object was
// removed by the update. The type lives until scenario teardown.
template<class T> struct EpsilonUpdate {
    using Update=void(__thiscall*)(T*);
    static inline Update previous=nullptr;
    static void __fastcall update(T* u,void*) {
        if(gState!=State::Active || !epsilonWorld.active || !u->Type || !u->Owner) return previous(u);
        auto* t=u->Type;
        const std::string_view id=t->ID;
        const auto& a=alliedFor(u->Owner);
        if constexpr(std::is_same_v<T,UnitClass>) {
            if(id=="HEPH" && a.has("HX_EH_HADES_01")) {
                // E24's stage thresholds are only read during this unit's update.
                const int stages=t->WeaponStages,count=t->WeaponCount,up=t->RateUp,down=t->RateDown;
                int normal[6],elite[6];
                for(int i=0;i<6;++i) {
                    normal[i]=t->WeaponStage[i];elite[i]=t->EliteStage[i];
                    t->WeaponStage[i]=t->EliteStage[i]=i+1;
                }
                t->WeaponStages=6;t->WeaponCount=12;t->RateUp=t->RateDown=1;
                previous(u);
                t->WeaponStages=stages;t->WeaponCount=count;t->RateUp=up;t->RateDown=down;
                for(int i=0;i<6;++i) {t->WeaponStage[i]=normal[i];t->EliteStage[i]=elite[i];}
                return;
            }
            if((id=="YMIN" || id=="YMON") && a.has("HX_E_STL_05")) {
                const int before=t->Storage;
                t->Storage=hex::epsilon::scale(before,ep("HX_E_STL_05").v1);
                previous(u);t->Storage=before;return;
            }
        } else if constexpr(std::is_same_v<T,AircraftClass>) {
            if((id=="BLIGHT" && a.has("HX_E_STL_06")) || (id=="YAPLN" && a.has("HX_EP_HELI_03"))) {
                const int before=t->Ammo;
                t->Ammo=id=="BLIGHT"?ep("HX_E_STL_06").v1:before*ep("HX_EP_HELI_03").v2;
                previous(u);t->Ammo=before;return;
            }
        } else if constexpr(std::is_same_v<T,BuildingClass>) {
            if(id=="YAMPSI" && a.has("HX_E_MIND_02")) {
                const int before=t->PsychicDetectionRadius;
                const bool powered=t->Powered;
                t->PsychicDetectionRadius=ep("HX_E_MIND_02").v1;t->Powered=false;
                previous(u);t->Powered=powered;t->PsychicDetectionRadius=before;return;
            }
        }
        previous(u);
    }
    static bool install() {
        if(previous) return true;
        // AbstractClass::Update is slot 23 of the primary YRpp x86 vtable.
        auto* slot=reinterpret_cast<Update*>(T::AbsVTable+23*sizeof(Update));
        DWORD protection;
        if(!VirtualProtect(slot,sizeof(Update),PAGE_READWRITE,&protection)) return false;
        previous=*slot;
        *slot=reinterpret_cast<Update>(&update);
        VirtualProtect(slot,sizeof(Update),protection,&protection);
        return true;
    }
};

static void prepareEpsilon(std::set<hex::Id>& failed) {
    bool found=false;
    for(const auto& [id,c]:gCatalog->all()) if(hex::epsilon::card(id) && !c.deferred) {
        found=true;
        for(const auto& model:c.target.models) if(!TechnoTypeClass::Find(model.c_str())) failed.insert(id);
        for(const auto& name:c.powerIds) if(!SuperWeaponTypeClass::Find(name.c_str())) failed.insert(id);
        for(const auto& model:c.completePassengers) if(!InfantryTypeClass::Find(model.c_str())) failed.insert(id);
    }
    if(!found) return;
    if(!EpsilonUpdate<UnitClass>::install()) {failed.insert("HX_E_STL_05");failed.insert("HX_EH_HADES_01");}
    if(!EpsilonUpdate<AircraftClass>::install()) {
        failed.insert("HX_E_STL_06");failed.insert("HX_EP_HELI_03");
    }
    if(!EpsilonUpdate<BuildingClass>::install()) failed.insert("HX_E_MIND_02");
    auto requireWarheads=[&](const char* card,std::initializer_list<const char*> list) {
        for(auto* name:list) if(!WarheadTypeClass::Find(name)) {failed.insert(card);break;}
    };
    requireWarheads("HX_E_MIND_03",{"PsiPulse"});
    requireWarheads("HX_E_MIND_06",{"PsiPulse"});
    requireWarheads("HX_E_MIND_08",{"RageInductorWH"});
    for(auto* id:{"HX_E_MIND_09","HX_E_MIND_10","HX_E_MIND_11"}) requireWarheads(id,{"DominatorWH"});
    requireWarheads("HX_E_GENE_03",{"GeneticGasWH","GeneburstWH"});
    requireWarheads("HX_E_GENE_10",{"VirusGas","Gas","SpiderBombWH"});
    requireWarheads("HX_E_TOX_02",{"VirusWH","VirusWHE"});
    requireWarheads("HX_E_STL_03",{"StealthGeneratorWH","StealthHazequadWH"});
    requireWarheads("HX_E_STL_01",{"StealthGeneratorWH","StealthHazequadWH"});
    requireWarheads("HX_E_BLD_02",{"RegenWH","WonderWH"});
    requireWarheads("HX_EP_FIELD_01",{"MagnetShiftWH","MagnetShift2WH","MagneticStop","MagneticStopE","MagneticHold"});
    if(!AnimTypeClass::Find("MSHIFT") || !AnimTypeClass::Find("TELEMAG")) failed.insert("HX_EP_FIELD_01");
    if(sovietEnabled("HX_EH_COLOSSUS_04")) {
        // Rahn's native conversion: killing warhead InfDeath=9 (Mutate) plays Rules->InfantryMutate
        // (GENDEATH, Report=GeneticMutatorActivate) whose MakeInfantry=0 spawns AnimToInfantry[0]=BRUTE.
        auto* wh=epCloneType<WarheadTypeClass>("HXColossusMutateWH","ColossusWH","ColossusWH",{{"InfDeath","9"}});
        auto* gun=epCloneType<WeaponTypeClass>("HXColossusCannon","ColossusCannon","ColossusCannon",
            {{"Warhead","HXColossusMutateWH"}});
        auto* gunE=epCloneType<WeaponTypeClass>("HXColossusCannonE","ColossusCannonE","ColossusCannonE",
            {{"Warhead","HXColossusMutateWH"}});
        if(!AnimTypeClass::Find("GENDEATH") || !InfantryTypeClass::Find("BRUTE") || !wh ||
           !gun || gun->Warhead!=wh || !gun->Projectile || !gunE || gunE->Warhead!=wh || !gunE->Projectile)
            failed.insert("HX_EH_COLOSSUS_04");
    }
    if(sovietEnabled("HX_EP_YURI_01")) {
        // Keep ControllerBuilding's building verses, but never inherit permanent
        // house ownership. Temporary control must go through CaptureManager.
        std::vector<std::pair<const char*,std::string>> overrides{
            {"MindControl.Permanent","no"},{"MindControl","yes"}};
        // Derive the eligibility check and the projectile verses from one list.
        // ProtectedDriver alone also matches miners, ships and aircraft.
        static constexpr std::pair<const char*,const char*> ground[]={
            {"CYBO","Versus.cyborg"},{"CLAIR","Versus.n_clair"},
            {"DRON","Versus.tdrn"},{"SDRN","Versus.sdrn"},
            {"ROBO","Versus.r_light"},{"AHVYBOT","Versus.r_heavy"},
            {"QUAD","Versus.r_haze"},{"TERA","Versus.r_tera"},
            {"SWPR","Versus.spin_r_light"},{"NMIN","Versus.nmin"},{"ROADR","Versus.roadr"}
        };
        epsilonWorld.yuriGroundArmor.clear();
        for(const auto& [model,versus]:ground) if(auto* unit=TechnoTypeClass::Find(model)) {
            epsilonWorld.yuriGroundArmor.insert(unit->Armor);
            overrides.emplace_back(versus,"100%");
        }
        auto* wh=epCloneType<WarheadTypeClass>("HXControllerYurix","ControllerBuilding","ControllerBuilding",overrides);
        auto* gun=epCloneType<WeaponTypeClass>("HXSuperMindControlYurix","SuperMindControl","SuperMindControl",
            {{"Warhead","HXControllerYurix"},{"Damage","1"},{"InfiniteMindControl","no"}});
        if(!wh || !wh->MindControl || !gun || gun->Warhead!=wh || !gun->Projectile)
            failed.insert("HX_EP_YURI_01");
    }
    requireWarheads("HX_EP_GRAV_02",{"RepulsorWH"});
    requireWarheads("HX_ES_BURA_03",{"PlagueWH","SpiderBombWH"});
    requireWarheads("HX_ES_SERUM_01",{"Gas","VirusGas"});
    requireWarheads("HX_EH_BARRIER_01",{"KineticBarrierWH"});
    requireWarheads("HX_EH_LARIN_03",{"GeneburstWH"});
    if(!InfantryTypeClass::Find("KAOS"))
        for(auto* id:{"HX_E_TOX_03","HX_ES_BURA_03","HX_ES_FAKE_01","HX_ES_TYR_03"}) failed.insert(id);
    if(!InfantryTypeClass::Find("BRUTE")) failed.insert("HX_EH_COLOSSUS_04");
    if(!AircraftTypeClass::Find("YAPLN"))
        for(auto* id:{"HX_EP_HELI_01","HX_EP_HELI_02","HX_EP_HELI_03"}) failed.insert(id);
    if(!WarheadTypeClass::Find("DummyWH")) {
        failed.insert("HX_E_MIND_11");failed.insert("HX_EP_FIELD_01");failed.insert("HX_EP_LIBRA_05");
    }
    if(!WeaponTypeClass::Find("PsiWave")) {failed.insert("HX_E_MIND_03");failed.insert("HX_E_MIND_06");}
    if(!InfantryTypeClass::Find("LIBRA") || !InfantryTypeClass::Find("LIBRC")) {
        failed.insert("HX_EP_LIBRA_02");failed.insert("HX_EP_LIBRA_03");failed.insert("HX_EP_LIBRA_04");
    }
    if(!InfantryTypeClass::Find("HIJACKER")) failed.insert("HX_ES_HIJACK_01");
    if(!AnimTypeClass::Find("IRKLSHLD")) failed.insert("HX_EH_ILK_01");
    if(sovietEnabled("HX_EP_LIBRA_05") &&
       (!sovietDefinition<WarheadTypeClass>("HXOmegaWH",{
           {"Verses","100%,100%,100%,100%,100%,100%,100%,100%,100%,100%,100%"},
           {"CellSpread","3.5"},{"AffectsAllies","no"},
           {"EMP.Duration","45"},{"EMP.Cap","45"},{"EMP.Sparkles","EMP_FX01"}}) ||
        !AnimTypeClass::Find("LIBRALIGHT2") || !AnimTypeClass::Find("LIBRALIGHTX2") ||
        !AnimTypeClass::Find("OMGARING2") ||
        !epsilonSpecial("HXOmegaBlast",false) ||
        !epsilonSpecial("HXOmegaStorm",true))) failed.insert("HX_EP_LIBRA_05");
    if(sovietEnabled("HX_E_MIND_11") && !sovietDefinition<WarheadTypeClass>("HXShockWH",{
        {"Verses","100%,100%,100%,100%,100%,100%,100%,100%,100%,100%,100%"},
        {"CellSpread","0"},
        {"PercentAtMax",".02"},{"PsychicDamage","yes"},{"InfDeath","6"},{"Ripple.Radius","300"},
        {"AffectsAllies","no"},{"Particle","PromeLightSys"}})) failed.insert("HX_E_MIND_11");
    if(sovietEnabled("HX_E_GENE_11") && !sovietDefinition<WarheadTypeClass>("HXPsiDeath",{
        {"Verses","105%,105%,95%,100%,100%,100%,50%,50%,50%,50%,50%"},{"CellSpread","2.5"},
        {"Rocker","yes"},{"AffectsAllies","no"},{"Ripple.Radius","90"},{"AnimList","RESRING2"},
        {"Wood","yes"},{"InfDeath","6"}})) failed.insert("HX_E_GENE_11");
    if(sovietEnabled("HX_EH_LARIN_03")) {
        // Preserve the beam and reports. Only the killing warhead loses InfDeath=9.
        auto* wh=sovietDefinition<WarheadTypeClass>("HXAssnWH",{
            {"Verses","200%,190%,180%,90%,80%,70%,85%,80%,70%,200%,100%"},
            {"AnimList","RAHNEXP"},{"CellSpread",".3"},{"PercentAtMax",".3"},
            {"AffectsAllies","no"},{"InfDeath","1"}});
        for(bool elite:{false,true}) {
            auto* src=WeaponTypeClass::Find(elite?"MutationRailgunE":"MutationRailgun");
            auto* dst=WeaponTypeClass::FindOrAllocate(elite?"HXAssnE":"HXAssn");
            if(!src || !dst || !wh) {failed.insert("HX_EH_LARIN_03");break;}
            dst->Warhead=wh;dst->Damage=src->Damage;dst->Range=src->Range;
            dst->ROF=src->ROF;dst->Projectile=src->Projectile;dst->Speed=src->Speed;
            dst->AmbientDamage=src->AmbientDamage;dst->IsRailgun=src->IsRailgun;
            dst->IsLaser=src->IsLaser;dst->LaserDuration=src->LaserDuration;
            dst->LaserInnerColor=src->LaserInnerColor;dst->LaserOuterColor=src->LaserOuterColor;
            dst->LaserOuterSpread=src->LaserOuterSpread;dst->AttachedParticleSystem=src->AttachedParticleSystem;
            if(!dst->Report.Count) for(auto sound:src->Report) dst->Report.AddItem(sound);
            if(!dst->Anim.Count) for(auto anim:src->Anim) dst->Anim.AddItem(anim);
        }
    }
    if(!UnitTypeClass::Find("HEPH") || !WeaponTypeClass::Find("Megalaser") ||
       !WeaponTypeClass::Find("MegalaserAA")) failed.insert("HX_EH_HADES_01");
    Research::Detail::installBuildLimitChecks();
}
