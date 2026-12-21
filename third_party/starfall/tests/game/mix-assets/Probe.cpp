#include "../../../src/ResearchUI.cpp"
#include "../../../src/PassiveRules.h"
#include "../../../src/BuiltinAssets.h"
#include <UnitClass.h>
#include <Unsorted.h>
#include <fstream>

namespace {
void check(bool ok,const char* label) {
    std::ofstream("mix-assets.log",std::ios::app)<<(ok?"PASS ":"FAIL ")<<label<<"\n";
    if(!ok) TerminateProcess(GetCurrentProcess(),2);
}
}

DEFINE_HOOK(0x55B4EB,SF_TestMixAssets,5) {
    if(GetFileAttributesA("Starfall.test")==INVALID_FILE_ATTRIBUTES || Unsorted::CurrentFrame!=45) return 0;
    Research::ensureReady();
    for(const auto& asset:Resources::Builtin::assets) {
        if(asset.id<200) {
            PngImage image;
            check(loadPng("missing-packed-default.png",asset.id,image) && !image.pixels.empty(),"default PNG from Starfall.mix");
        } else if(asset.name().ends_with(".wav")) check(!ResearchAudio::loadBuiltin(asset.id).data.empty(),"default audio from Starfall.mix");
        else if(asset.id==403) {
            check(Resources::validPackedGlyph(Resources::builtinBytes(asset.id,1024*1024)),"packed exclusion tile");
        } else {
            CommandBarOrders::Entry entry{};
            entry.image=ConfigText::lower(std::string(asset.name()));
            check(!CCFileClass(entry.image.c_str()).Exists(),"button glyph unavailable to native file search");
            auto shape=ActiveHUD::Bar::icon(entry);
            check(shape && shape->Frames==2 && shape->Width==52 && shape->Height==32,"packed command glyph");
        }
    }
    PngImage overrideImage;
    check(loadPng("sfmix.png",104,overrideImage) && overrideImage.width==1,"mounted skin overrides default pack");
    check(MoveFileA("Starfall.mix","Starfall.test-hidden.mix"),"hide isolated resource pack");
    PngImage missing;
    check(!loadPng("missing-packed-default.png",104,missing) && ResearchAudio::load("builtin:select").data.empty(),"missing pack skips artwork and sound");
    imageCache().clear();
    auto surface=DSurface::Composite;
    RectangleStruct area{32,32,64,64};
    Point2D inside{area.X+12,area.Y+13};
    surface->FillRect(&area,0);
    drawCardSkin(area);
    check(surface->GetPixel(&inside)==color(16,28,46),"missing pack draws plain research card");
    surface->FillRect(&area,0);
    drawResearchButton(area,0,0);
    check(surface->GetPixel(&inside)==color(17,29,48),"missing pack draws research button");
    surface->FillRect(&area,0);
    ActiveHUD::drawButtonArt(ActiveSkills::Spec{},area,true);
    check(surface->GetPixel(&inside)==color(17,29,48),"missing pack draws active button");
    check(MoveFileA("Starfall.test-hidden.mix","Starfall.mix"),"restore isolated resource pack");
    imageCache().clear();
    for(auto name:{"sfmix.png","sfmix.pcx","sfmix.wav","sfmix.lua","sflegacy.lua"})
        check(GetFileAttributesA(name)==INVALID_FILE_ATTRIBUTES,"archive-only fixture");
    auto png=imageFor("sfmix.png",0,{},true);
    check(png->width==1 && png->height==1 && png->pixels.size()==4 && png->pixels[3]==128,"packed PNG pixels");
    auto pcx=imageFor("sfmix.pcx",0,{},false);
    check(pcx->width>0 && pcx->height>0 && !pcx->pixels.empty(),"packed PCX pixels");
    check(ResearchAudio::load("sfmix.wav").data.size()==4,"packed PCM WAV");
    auto shadow=PassiveRules::scriptFunctions("sfshadow.lua");
    check(shadow && std::find(shadow->begin(),shadow->end(),"looseOnly")!=shadow->end(),"loose script overrides MIX");
    check(PassiveRules::findSkill("mixlegacy")!=nullptr,"listed legacy script registered");
    check(!PassiveRules::scriptFunctions("../sfmix.lua"),"root-only module names");
    auto& specs=ActiveSkills::specs;
    auto skill=std::find_if(specs.begin(),specs.end(),[](const auto& s){return s.id=="packedactive";});
    check(skill!=specs.end(),"INI resolves packed script");
    UnitClass* caster=nullptr;
    for(auto u:UnitClass::Array) if(u->Owner==HouseClass::CurrentPlayer && !_stricmp(u->Type->ID,"MTNK")) {caster=u;break;}
    check(caster!=nullptr,"active caster");
    caster->Health=12;
    check(ActiveSkills::execute(caster->Owner->ArrayIndex,int(skill-specs.begin()),caster->UniqueID,0,{}) &&
        caster->Health==19,"packed Lua executes once");
    check(true,"packed resources and script execution");
    TerminateProcess(GetCurrentProcess(),0);
    return 0;
}
