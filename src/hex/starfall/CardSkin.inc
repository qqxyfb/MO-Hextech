// Included by ResearchUI.cpp so that card skins and text use the same assets
// and metrics as the stock research overlay, without touching research state.
void HexRuntime::paintIcon(int x,int y,int size,const char* key,int tint) {
    struct Icon {const char* key; const char* pixels;};
    static constexpr Icon atlas[]={
#include "hex/starfall/IconData.inc"
    };
    const char* pixels=atlas[std::size(atlas)-1].pixels;
    for(const auto& entry:atlas) if(!std::strcmp(key,entry.key)) {pixels=entry.pixels;break;}
    auto* surface=DSurface::Composite;
    if(!surface || size<=0 || x<0 || y<0 || x+size>surface->Width || y+size>surface->Height ||
       surface->GetBytesPerPixel()!=2) return;
    const int palette[]={0,color(17,43,65),color(49,97,122),tint,color(240,251,255),
                         color(255,200,104),color(240,113,66),color(97,236,175)};
    auto* data=static_cast<BYTE*>(surface->Lock(x,y));
    if(!data) return;
    const int pitch=surface->GetPitch();
    for(int row=0;row<size;++row) {
        auto* out=reinterpret_cast<WORD*>(data+row*pitch);
        for(int col=0;col<size;++col) {
            const int index=pixels[((row*32+16)/size)*32+(col*32+16)/size]-'0';
            if(index) out[col]=WORD(palette[index]);
        }
    }
    surface->Unlock();
}
// Generate one short, cached PCM cue per tier. Use the normal mixer for volume and voice lifetime.
void HexRuntime::playPick(int tier) {
    if(tier<0 || tier>2) return;
    const auto key=std::string("builtin:hex-pick-")+std::to_string(tier);
    ResearchAudio::sampleCache().get(key,[tier] {
        constexpr int rate=22050;
        constexpr double tau=6.283185307179586;
        constexpr double notes[]={523.25,783.99,1046.50,1318.51,1567.98,2093.00};
        ResearchAudio::Sample sample;
        sample.format={WAVE_FORMAT_PCM,1,rate,rate*2,2,16,0};
        const int frames=rate*(42+28*tier)/100;
        sample.data.resize(frames*2);
        for(int i=0;i<frames;++i) {
            const double t=double(i)/rate;
            double wave=0.31*std::exp(-32*t)*std::sin(tau*(88*t+3*(1-std::exp(-46*t))));
            for(int n=0;n<2+tier*2;++n) {
                const double age=t-0.056*n;
                if(age<0) break;
                const double phase=tau*notes[n]*age;
                const double envelope=(1-std::exp(-700*age))*std::exp(-(13-3*tier)*age);
                wave+=0.22*envelope*(std::sin(phase)+0.23*std::sin(2.01*phase));
            }
            const auto value=short(29000*std::tanh(wave)*std::min(1.0,(frames-i)/440.0));
            std::memcpy(sample.data.data()+i*2,&value,2);
        }
        return sample;
    },[](const std::string& path,const ResearchAudio::Sample& s) {
        return sizeof(s)+s.data.capacity()+2*(path.size()+1);
    });
    ResearchAudio::playPath(key);
}
bool HexRuntime::playArrival() {
    ResearchAudio::pump();
    const auto count=ResearchAudio::voices().size();
    return ResearchAudio::playPath("builtin:available") && ResearchAudio::voices().size()>count;
}
void HexRuntime::paintFace(int x,int y,int w,int h,const char* icon,const char* title,
                           const char* text,int tier,bool selected,bool hover) {
    auto* surface=DSurface::Composite;
    RectangleStruct rect{x,y,w,h};
    drawCardSkin(rect,surface);
    const int accent=tier==2?color(253,194,113):tier==1?color(91,209,255):color(200,219,238);
    auto strip=[&](int px,int py,int width,int height,int tint) {
        RectangleStruct line{px,py,width,height};surface->FillRect(&line,tint);
    };
    const int phase=int((GetTickCount64()/18+x)%144);
    const int pulse=std::abs(72-phase);
    const int light=selected?color(90,175+pulse,160+pulse):hover?color(176+pulse,192+pulse/2,240):accent;
    const int edge=selected?color(88,254,191):hover?color(252,250,220):accent;
    surface->DrawRect(&rect,edge);
    for(int side:{0,1}) {
        strip(x+(side?w-6:4),y+12,2,28,light);
        strip(x+(side?w-38:10),y+h-7,28,2,light);
    }
    if(selected || hover || tier==2)
        strip(x+10+(w-46)*phase/144,y+5,26,2,light);
    if(selected || hover) {
        RectangleStruct inset{x+3,y+3,w-6,h-6};
        surface->DrawRect(&inset,edge);
    }
    const auto rarity=tier==2?Research::Rarity::Epic:tier==1?Research::Rarity::Rare:Research::Rarity::Common;
    const int size=std::min(88,h/4);
    RectangleStruct badge{x+(w-size)/2,y+h/4-size/2,size,size};
    drawSkin(Slot::ResearchIcon,badge,0,rarity);
    const int emblem=size*4/5;
    paintIcon(badge.X+(size-emblem)/2,badge.Y+(size-emblem)/2,emblem,icon,
              tier==0?color(88,205,238):accent);
    const int titleY=y+h*43/100;
    const int wing=std::max(4,(w-104)/2);
    strip(x+14,titleY+33,wing,1,accent);
    strip(x+w-14-wing,titleY+33,wing,1,accent);
    centered(ConfigText::displayText(title),rect,titleY,color(252,251,241),w<162?16:20,surface);
    centered(tier==2?L"★  炫彩":tier==1?L"◆  稀有":L"●  普通",
             rect,y+h*43/100+26,accent,14,surface);
    const int bodySize=w<162?13:15;
    const int bodyY=titleY+49;
    const int lines=std::clamp((y+h-9-bodyY)/(bodySize+4),1,4);
    cardLines(ConfigText::displayText(text),rect,bodyY,bodySize,color(205,224,233),lines,surface);
    if(selected && bodyY+lines*(bodySize+4)<=y+h-35) centered(L"已选中",rect,y+h-35,edge,14,surface);
}
