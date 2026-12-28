// Included by ResearchUI.cpp: draws plugin-supplied production icons for special unlock units
// and card-specific unlock clones. Assets live in HEXCore.mix (IDs 616-653), so the
// 29-item zero-overwrite package and official game files stay untouched.
#include <TechnoTypeClass.h>
#include "MountedAsset.h"
#include <fstream>

namespace {

struct HexUnlockCameoEntry {
    const char* typeId;
    int resource;
};

static constexpr HexUnlockCameoEntry kHexUnlockCameoEntries[] = {
    {"HXSTHOR", 616},
    {"HXSHINBT", 617},
    {"HEPH", 618},
    {"HXGRAV", 619},
    {"HXDNOA", 620},
    {"HXYAROCK", 621},
    {"HXCAE02", 622},
    {"YURIX", 623},
    {"HXSMAMM", 624},
    {"HXPERUN", 625},
    {"HXCBRIS", 626},
    {"HXDHANDL", 627},
    {"HXDHANDR", 628},
    {"HXCAHMG", 629},
    {"HXCASSAM", 630},
    {"HXCACANN", 631},
    {"HXCATUR", 632},
    {"HXCAART", 633},
    {"HXCASAM", 634},
    {"HXCADEFB", 635},
    {"HXCASTRF", 636},
    {"HXCAPOWR", 637},
    {"HXCAOILD", 638},
    {"HXCANRCT", 639},
    {"HXCABANK", 640},
    {"HXCASLAB", 641},
    {"HXCAFHOSP", 642},
    {"HXCAAERO", 643},
    {"HXCAACAD", 644},
    {"HXCAAIRP", 645},
    {"HXCAMACH", 646},
    {"HXCADOCK", 647},
    {"HXCAHMCH", 648},
    {"HXCATPAD", 649},
    {"HXCABUNK", 650},
    {"HXCAFORT", 651},
    {"HXCASHLD", 652},
    {"HXCAMISL", 653},
};

static std::shared_ptr<const PngImage> hexUnlockCameoImage(int resource) {
    static std::map<int,std::shared_ptr<const PngImage>> cache;
    if(auto it=cache.find(resource);it!=cache.end() && it->second && !it->second->pixels.empty()) return it->second;
    static ULONG_PTR gdiplusToken=[] {
        ULONG_PTR token=0;
        Gdiplus::GdiplusStartupInput input;
        Gdiplus::GdiplusStartup(&token,&input,nullptr);
        return token;
    }();
    (void)gdiplusToken;
    PngImage img{};
    const auto bytes=Resources::builtinBytes(resource,4*1024*1024);
    if(bytes.empty() || !decodePngMemory(bytes.data(),bytes.size(),img) || img.pixels.empty()) {
        static std::set<int> reported;
        if(reported.insert(resource).second) {
            std::ofstream out("HEXCore.log",std::ios::app);
            out<<"HEXCore: unlock cameo PNG unavailable id="<<resource<<" mix_bytes="<<bytes.size()<<" decoded="<<img.pixels.size()<<"\n";
        }
        return {};
    }
    auto sp=std::make_shared<PngImage>(std::move(img));
    cache[resource]=sp;
    return sp;
}

static TechnoTypeClass* g_hexUnlockCameoDrawType=nullptr;

}

// Right before `mov ecx,ebx; call [eax+0x98]` (GetCameo): EBX holds the cameo TechnoTypeClass*.
// Ends exactly at 0x6A980A, where Ares's StripClass_Draw_TechnoType_PCX hook begins.
DEFINE_HOOK(0x6A9802,HX_UnlockCameoCaptureType,8) {
    g_hexUnlockCameoDrawType=R->EBX<TechnoTypeClass*>();
    return 0;
}

// After native draw-enable check (0x6A99ED) and Ares's SkipSHPForPCX (0x6A99F3, which only
// skips native SHP drawing when the type has a native CameoPCX DSurface). Overwrites only
// xor ecx,ecx / xor eax,eax / push ecx (5 bytes), resumes at 0x6A9A00.
DEFINE_HOOK(0x6A99FB,HX_UnlockCameoDraw,5) {
    auto* type=g_hexUnlockCameoDrawType;
    g_hexUnlockCameoDrawType=nullptr;
    auto* surface=DSurface::Sidebar;
    if(!type || !type->ID || !surface) return 0;
    int resource=0;
    for(const auto& entry:kHexUnlockCameoEntries) {
        if(std::strcmp(type->ID,entry.typeId)==0) { resource=entry.resource; break; }
    }
    if(!resource) return 0;
    auto art=hexUnlockCameoImage(resource);
    if(!art || art->pixels.empty()) return 0;
    const int x=static_cast<int>(R->ESI());
    const int y=static_cast<int>(R->EBP());
    if(!drawPng(*art,RectangleStruct{x,y,60,48},0,255,nullptr,surface,0)) return 0;
    // Skip native CAMEO_PAL SHP draw and join the normal post-cameo path at 0x6A9A43 (Ares DrawPCX
    // is a no-op here because no CameoPCX surface is set), keeping flash/border/darken overlays.
    return 0x6A9A43;
}

// Universal per-slot loop tail (no jumps bypass 0x6AA01C). Overwrites mov eax,[esp+0x50] + inc eax
// (5 bytes, non-branch) and resumes at 0x6AA021. Resets the temporary capture so a skipped draw
// can never leave a stale type for a later slot that bypasses 0x6A9802.
DEFINE_HOOK(0x6AA01C,HX_UnlockCameoResetSlot,5) {
    g_hexUnlockCameoDrawType=nullptr;
    return 0;
}
