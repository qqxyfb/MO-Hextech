// Mental Omega's Ares 3.0. Read the original Money.Amount for each query.
// Never rewrite the shared SWTypeExt, House balance or SW targeting rules.
static bool requiresFoehnNative(std::string_view id) {
    return id=="HX_F_V1C_12" || id=="HX_F_V1R_15" || id=="HX_F_V1P_04" ||
           id=="HX_F_V1P_10" || id=="HX_FH_V1P_01" || id=="HX_FH_V1P_05";
}
static int supportAmount(const SuperWeaponTypeClass* type,HouseClass* owner,int amount) {
    if(!type || !owner || gState!=State::Active || amount>=0) return amount;
    const int h=seatOf(owner);
    if(h<0 || h>=8) return amount;
    return hex::foehn::powerAmount(type->ID,amount,alliedSeats[h],foehnHouses[h].freeSpin && !foehnHouses[h].spinSpent);
}
static int __fastcall nativePowerAmount(const BYTE* ext,HouseClass* owner) {
    const int amount=*reinterpret_cast<const int*>(ext+0x1a0);
    if(gState!=State::Active || amount>=0) return amount;
    const auto* type=*reinterpret_cast<SuperWeaponTypeClass* const*>(ext);
    return supportAmount(type,owner,amount);
}
// Only the successful Ares activation reaches this call. A cancelled cursor,
// a rejected cell or an AI affordability query cannot consume the gift.
static int __fastcall committedPowerAmount(const BYTE* ext,HouseClass* owner) {
    const int amount=nativePowerAmount(ext,owner);
    const auto* type=*reinterpret_cast<SuperWeaponTypeClass* const*>(ext);
    if(gState==State::Active && type && std::string_view(type->ID)=="SpinbladeSpecial") {
        const int h=seatOf(owner);
        if(h>=0 && h<8 && foehnHouses[h].freeSpin) foehnHouses[h].spinSpent=true;
    }
    return amount;
}
static int __fastcall nativeBounty(int paid,HouseClass* killer) {
    return hex::foehn::payout(paid,gState==State::Active && alliedFor(killer).has("HX_F_V1P_10"));
}
static int __fastcall nativeInhibitor(int range,TechnoClass* unit) {
    if(gState!=State::Active || !unit || !unit->GetTechnoType() ||
       std::string_view(unit->GetTechnoType()->ID)!="FAJAMM") return range;
    return hex::foehn::jammerRange(range,alliedFor(unit->Owner).has("HX_FH_V1P_05"));
}
static float __fastcall nativePreview(SuperWeaponTypeClass* type) {
    if(gState==State::Active && std::string_view(type->ID)=="SignalJammerSpecial" &&
       alliedFor(HouseClass::CurrentPlayer).has("HX_FH_V1P_05")) return type->Range+2.0f;
    return type->Range;
}
// Exact register contracts at the original reads. PUSHAD stores EDI, ESI,
// EBP, ESP, EBX, EDX, ECX, EAX in ascending stack order. The following
// native TESTs set flags, except for the tooltip which replaces a CMP.
static __declspec(naked) void priceSidebar() {
    __asm {
        pushad
        mov ecx,esi
        mov edx,[edi+2ch]
        call nativePowerAmount
        mov [esp+8],eax
        popad
        ret
    }
}
static __declspec(naked) void priceGrey() {
    __asm {
        pushad
        mov ecx,edi
        mov edx,[ebp+2ch]
        call nativePowerAmount
        mov [esp+4],eax
        popad
        ret
    }
}
static __declspec(naked) void priceTip() {
    __asm {
        pushad
        mov ecx,edi
        mov edx,dword ptr ds:[0A83D4Ch]
        call nativePowerAmount
        cmp eax,0
        popad
        ret
    }
}
static __declspec(naked) void priceClick() {
    __asm {
        pushad
        mov edx,ecx
        mov ecx,ebx
        call nativePowerAmount
        mov [esp+28],eax
        popad
        ret
    }
}
static __declspec(naked) void priceAI() {
    __asm {
        pushad
        mov ecx,esi
        mov edx,ebp
        call nativePowerAmount
        mov [esp],eax
        popad
        ret
    }
}
static __declspec(naked) void priceCommit() {
    __asm {
        pushad
        mov ecx,ebx
        mov edx,ebp
        call committedPowerAmount
        mov [esp+28],eax
        popad
        ret
    }
}
// RegisterDestruction_Bounty already checked allegiance, GivesBounty,
// BountyEnablers and veteran level. EDI feeds BOTH GiveMoney and the popup.
static __declspec(naked) void bountyCommit() {
    __asm {
        mov ebp,[eax+2fch]
        pushad
        mov ecx,edi
        mov edx,esi
        call nativeBounty
        mov [esp],eax
        popad
        ret
    }
}
static __declspec(naked) void inhibitorRead() {
    __asm {
        pushad
        mov ecx,[edi+3e8h]
        mov edx,[esi]
        call nativeInhibitor
        mov [esp],eax
        popad
        ret
    }
}
static __declspec(naked) void previewRead() {
    __asm {
        pushad
        mov ecx,edi
        call nativePreview
        popad
        ret
    }
}
static bool installFoehnNative() {
    static bool installed=false;
    if(installed) return true;
    auto* base=reinterpret_cast<BYTE*>(GetModuleHandleW(L"Ares.dll"));
    if(!base) return false;
    auto* dos=reinterpret_cast<const IMAGE_DOS_HEADER*>(base);
    if(dos->e_magic!=IMAGE_DOS_SIGNATURE) return false;
    auto* nt=reinterpret_cast<const IMAGE_NT_HEADERS32*>(base+dos->e_lfanew);
    if(nt->Signature!=IMAGE_NT_SIGNATURE || nt->FileHeader.TimeDateStamp!=0x5fc37ef6 ||
       nt->OptionalHeader.SizeOfImage!=0xda000) return false;
    struct Site {
        BYTE* address;
        void (*read)();
        BYTE original[7];
        int size=6;
    };
    const Site sites[]={
        {base+0x34e29,priceSidebar,{0x8b,0xae,0xa0,1,0,0}},
        {base+0x34f23,priceGrey,{0x8b,0xb7,0xa0,1,0,0}},
        {base+0x34f97,priceTip,{0x83,0xbf,0xa0,1,0,0,0},7},
        {base+0x352b3,priceClick,{0x8b,0x83,0xa0,1,0,0}},
        {base+0x382f2,priceAI,{0x8b,0xbe,0xa0,1,0,0}},
        {base+0x32fdf,priceCommit,{0x8b,0x83,0xa0,1,0,0}},
        {base+0x4332f,bountyCommit,{0x8b,0xa8,0xfc,2,0,0}},
        {base+0x6d613,inhibitorRead,{0x8b,0xbf,0xe8,3,0,0}},
        {reinterpret_cast<BYTE*>(0x6dc1c6),previewRead,{0xd9,0x87,0xf8,0,0,0}}
    };
    // No partial installs on a different build or an occupied hook.
    for(const auto& site:sites) if(std::memcmp(site.address,site.original,site.size)) {
        log("Foehn: native site mismatch index="+std::to_string(&site-sites));
        return false;
    }
    auto write=[](const Site& site,const BYTE* bytes) {
        DWORD old;
        if(!VirtualProtect(site.address,site.size,PAGE_EXECUTE_READWRITE,&old)) return false;
        std::memcpy(site.address,bytes,site.size);
        VirtualProtect(site.address,site.size,old,&old);
        FlushInstructionCache(GetCurrentProcess(),site.address,site.size);
        return true;
    };
    for(const auto& site:sites) {
        BYTE code[]={0xe8,0,0,0,0,0x90,0x90};
        const auto delta=reinterpret_cast<std::uintptr_t>(site.read)-reinterpret_cast<std::uintptr_t>(site.address+5);
        static_assert(sizeof(delta)==4);
        std::memcpy(code+1,&delta,4);
        if(!write(site,code)) {
            for(auto prior=sites;prior!=&site;++prior) write(*prior,prior->original);
            return false;
        }
    }
    installed=true;
    log("Foehn: Ares 3.0 native costs, bounty, jammer and preview active");
    return true;
}
