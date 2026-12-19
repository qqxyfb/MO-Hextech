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
// Use the supplied PCM voice cues through the normal mixer.
void HexRuntime::playPick(int tier) {
    static constexpr const char* cues[]={"select_common.wav","select_rare.wav","select_prismatic.wav"};
    if(tier<0 || tier>2) return;
    ResearchAudio::playPath(std::string("MO-Hextech/Audio/")+cues[tier]);
}
bool HexRuntime::playArrival(bool firstNotice) {
    ResearchAudio::pump();
    const auto count=ResearchAudio::voices().size();
    return ResearchAudio::playPath(firstNotice?"MO-Hextech/Audio/appear_all.wav":"MO-Hextech/Audio/appear_notify.wav") && ResearchAudio::voices().size()>count;
}
// Break a card description to lines of the requested pixel width. Results are
// cached per (text,size,width), because a card is painted every frame and the
// GDI mask cache is intentionally small.
struct CardWrapKey {
    std::wstring text;
    int size=0,width=0;
    bool operator<(const CardWrapKey& o) const {
        if(size!=o.size) return size<o.size;
        if(width!=o.width) return width<o.width;
        return text<o.text;
    }
};
static const std::vector<std::wstring>& cardWrap(const std::wstring& text,int size,int maxWidth) {
    static std::map<CardWrapKey,std::vector<std::wstring>> cache;
    CardWrapKey key{text,size,maxWidth};
    if(auto it=cache.find(key);it!=cache.end()) return it->second;
    std::vector<std::wstring> lines;
    const int limit=std::max(8,maxWidth);
    size_t pos=0;
    while(pos<=text.size()) {
        const size_t newline=text.find(L'\n',pos);
        const size_t end=newline==std::wstring::npos?text.size():newline;
        std::wstring line;
        for(size_t i=pos;i<end;) {
            std::wstring next=line;next.push_back(text[i]);
            if(!line.empty() && ResearchText::maskFor(next.c_str(),size).w>limit) {
                lines.push_back(line);line.clear();continue;
            }
            line.swap(next);++i;
        }
        lines.push_back(line);
        if(newline==std::wstring::npos) break;
        pos=newline+1;
    }
    if(lines.empty()) lines.emplace_back();
    if(cache.size()>=384) cache.clear();
    auto [it,_]=cache.emplace(std::move(key),std::move(lines));
    return it->second;
}
// Shrink the body until the full description fits. Only when even the
// smallest readable size overflows do we clip and let the hover detail window
// show the rest.
static std::vector<std::wstring> cardBody(const std::wstring& text,int width,int available,
                                          int& bodySize,int& lineHeight) {
    const int maxWidth=std::max(24,width-20);
    for(bodySize=15;bodySize>=11;--bodySize) {
        lineHeight=bodySize+4;
        const int maxLines=std::max(1,available/lineHeight);
        const auto& wrapped=cardWrap(text,bodySize,maxWidth);
        if(int(wrapped.size())<=maxLines) return wrapped;
        if(bodySize>11) continue;
        std::vector<std::wstring> clipped(wrapped.begin(),wrapped.begin()+std::min<size_t>(maxLines,wrapped.size()));
        if(!clipped.empty() && clipped.size()<wrapped.size()) {
            auto& last=clipped.back();
            while(last.size()>1 && ResearchText::maskFor((last+L"…").c_str(),bodySize).w>maxWidth) last.pop_back();
            last+=L"…";
        }
        return clipped;
    }
    bodySize=11;lineHeight=15;return {text};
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
    const int bodyY=titleY+45;
    const int bottom=y+h-(selected?40:22);
    int bodySize=15,lineHeight=19;
    const auto lines=cardBody(ConfigText::displayText(text),w,std::max(16,bottom-bodyY),bodySize,lineHeight);
    for(size_t line=0;line<lines.size();++line) {
        const int ly=bodyY+int(line)*lineHeight;
        if(ly+bodySize>y+h-4) break;
        centered(lines[line],rect,ly,color(205,224,233),bodySize,surface);
    }
    if(selected) centered(L"已选中",rect,y+h-33,edge,14,surface);
}
void HexRuntime::paintCardDetail(int x,int y,int w,int h,const char* title,const char* text,int tier,int& page) {
    auto* surface=DSurface::Composite;
    if(!surface || !text) return;
    const auto& view=DSurface::ViewBounds;
    const auto accent=tier==2?color(253,194,113):tier==1?color(91,209,255):color(200,219,238);
    const auto wideTitle=ConfigText::displayText(title);
    const auto wideText=ConfigText::displayText(text);
    const int boxW=std::min(std::max(120,view.Width-16),std::clamp(w+130,330,460));
    const int maxW=boxW-22;
    constexpr int bodySize=15,lineH=20;
    const auto& wrapped=cardWrap(wideText,bodySize,maxW);
    const int limit=std::max(1,(view.Height-96)/lineH);
    const int pages=std::max(1,(int(wrapped.size())+limit-1)/limit);
    page=std::clamp(page,0,pages-1);
    const auto begin=wrapped.begin()+page*limit;
    std::vector<std::wstring> lines(begin,begin+std::min(limit,int(wrapped.end()-begin)));
    const int boxH=60+int(lines.size())*lineH+12;
    int bx=std::clamp(x+(w-boxW)/2,view.X+6,std::max(view.X+6,view.X+view.Width-boxW-6));
    int by=y-boxH-8;
    if(by<view.Y+6) by=y+h+8;
    if(by+boxH>view.Y+view.Height-6) by=std::clamp(y+(h-boxH)/2,view.Y+6,std::max(view.Y+6,view.Y+view.Height-boxH-6));
    RectangleStruct box{bx,by,boxW,boxH};
    surface->FillRect(&box,color(8,20,33));
    surface->DrawRect(&box,accent);
    RectangleStruct inner{bx+2,by+2,boxW-4,boxH-4};
    surface->DrawRect(&inner,color(38,68,88));
    RectangleStruct top{bx+2,by+2,boxW-4,2};
    surface->FillRect(&top,accent);
    ResearchText::draw(wideTitle.c_str(),bx+11,by+8,color(248,250,252),16,boxW-22,surface);
    std::wstring sub=tier==2?L"★  炫彩  ·  完整说明":tier==1?L"◆  稀有  ·  完整说明":L"●  普通  ·  完整说明";
    if(pages>1) sub+=L"   滚轮翻页  "+std::to_wstring(page+1)+L"/"+std::to_wstring(pages);
    ResearchText::draw(sub.c_str(),bx+11,by+29,accent,12,boxW-22,surface);
    RectangleStruct sep{bx+11,by+47,boxW-22,1};
    surface->FillRect(&sep,color(42,79,101));
    for(size_t i=0;i<lines.size();++i)
        ResearchText::draw(lines[i].c_str(),bx+11,by+54+int(i)*lineH,color(214,230,240),bodySize,boxW-22,surface);
}
