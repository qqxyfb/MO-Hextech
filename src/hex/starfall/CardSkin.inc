// Included by ResearchUI.cpp; draws the faction card frames and crisp icon glyphs on the composite surface.
#include "MountedAsset.h"
#include <fstream>
struct HexIconEntry {const char* key; const char* pixels;};
static const char* hexIconPixels(const char* key) {
    static constexpr HexIconEntry table[]={
#include "hex/starfall/IconData.inc"
    };
    const char* pixels=table[std::size(table)-1].pixels;
    const char* safeKey=key?key:"";
    for(const auto& entry:table) if(!std::strcmp(safeKey,entry.key)) {pixels=entry.pixels;break;}
    return pixels;
}
void HexRuntime::paintIcon(int x,int y,int size,const char* key,int tint,bool clean) {
    const char* pixels=hexIconPixels(key);
    auto* surface=DSurface::Composite;
    if(!surface || size<=0 || x<0 || y<0 || x+size>surface->Width || y+size>surface->Height ||
       surface->GetBytesPerPixel()!=2) return;
    const int palette[]={0,color(17,43,65),color(49,97,122),tint,color(240,251,255),
                         color(255,200,104),color(240,113,66),color(97,236,175)};
    const int cleanPalette[]={0,0,0,tint,color(240,248,255),
                              color(255,210,120),color(232,140,250),color(120,240,205)};
    auto* data=static_cast<BYTE*>(surface->Lock(x,y));
    if(!data) return;
    const int pitch=surface->GetPitch();
    for(int row=0;row<size;++row) {
        auto* out=reinterpret_cast<WORD*>(data+row*pitch);
        for(int col=0;col<size;++col) {
            const int index=pixels[((row*32+16)/size)*32+(col*32+16)/size]-'0';
            if(clean) {
                if(index>=3) out[col]=WORD(cleanPalette[index]);
            } else if(index) out[col]=WORD(palette[index]);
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
static bool cardTokenChar(wchar_t ch) {
    return (ch>=L'0' && ch<=L'9') || ch==L'+' || ch==L'-' || ch==L'−' || ch==L'.' || ch==L'%' || ch==L'×';
}
static bool cardClosingPunct(const std::wstring& tok) {
    return tok.size()==1 && std::wstring_view(L"，。！？、；：）」】》”’").find(tok[0])!=std::wstring_view::npos;
}
static const std::vector<std::wstring>& cardWrap(const std::wstring& text,int size,int maxWidth) {
    static std::map<CardWrapKey,std::vector<std::wstring>> cache;
    CardWrapKey key{text,size,maxWidth};
    if(auto it=cache.find(key);it!=cache.end()) return it->second;
    const int limit=std::max(8,maxWidth);
    const int minTailW=std::min(limit/2,size*4);
    const auto widthOf=[&](const std::vector<std::wstring>& parts) {
        std::wstring joined;
        for(const auto& p:parts) joined+=p;
        return ResearchText::maskFor(joined.c_str(),size).w;
    };
    std::vector<std::wstring> lines;
    size_t pos=0;
    while(pos<=text.size()) {
        const size_t newline=text.find(L'\n',pos);
        const size_t end=newline==std::wstring::npos?text.size():newline;
        std::vector<std::vector<std::wstring>> paraLines;
        std::vector<std::wstring> cur;
        for(size_t i=pos;i<end;) {
            size_t j=i+1;
            if(cardTokenChar(text[i])) while(j<end && cardTokenChar(text[j])) ++j;
            std::wstring tok=text.substr(i,j-i);
            i=j;
            std::vector<std::wstring> cand=cur;
            cand.push_back(tok);
            if(!cur.empty() && !cardClosingPunct(tok) && widthOf(cand)>limit) {
                paraLines.push_back(std::move(cur));
                cur.clear();
            }
            cur.push_back(std::move(tok));
        }
        paraLines.push_back(std::move(cur));

        // Avoid a tiny orphan tail (e.g. just "%。") by pulling trailing tokens from previous line.
        if(paraLines.size()>=2) {
            auto& last=paraLines.back();
            auto& prev=paraLines[paraLines.size()-2];
            while(widthOf(last)<minTailW && prev.size()>2) {
                last.insert(last.begin(),prev.back());
                prev.pop_back();
            }
        }
        for(const auto& parts:paraLines) {
            std::wstring joined;
            for(const auto& p:parts) joined+=p;
            lines.push_back(std::move(joined));
        }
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
static std::vector<std::wstring> cardBody(const std::wstring& text,int maxWidth,int available,
                                          int maxSize,int& bodySize,int& lineHeight) {
    maxWidth=std::max(24,maxWidth);
    maxSize=std::clamp(maxSize,11,17);
    for(bodySize=maxSize;bodySize>=11;--bodySize) {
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
// Decoded built-in frame PNGs (15 entries) and scaled RGB565/alpha buffers keyed by (resource, w, h).
static std::shared_ptr<const PngImage> hexFrameImage(int resource) {
    static std::map<int,std::shared_ptr<const PngImage>> cache;
    if(auto it=cache.find(resource);it!=cache.end() && it->second && !it->second->pixels.empty()) return it->second;
    // GDI+ must be started explicitly: Starfall's lazy GdiplusStartup lives in loadPng(), which we bypass.
    static ULONG_PTR gdiplusToken=[] {
        ULONG_PTR token=0;
        Gdiplus::GdiplusStartupInput input;
        Gdiplus::GdiplusStartup(&token,&input,nullptr);
        return token;
    }();
    (void)gdiplusToken;
    PngImage img{};
    const auto bytes=Resources::builtinBytes(resource,128*1024*1024);
    if(bytes.empty() || !decodePngMemory(bytes.data(),bytes.size(),img) || img.pixels.empty()) {
        static std::set<int> reported;
        if(reported.insert(resource).second) {
            std::ofstream out("HEXCore.log",std::ios::app);
            out<<"HEXCore: card frame PNG unavailable id="<<resource<<" mix_bytes="<<bytes.size()<<" decoded="<<img.pixels.size()<<"\n";
        }
        return {};
    }
    auto sp=std::make_shared<PngImage>(std::move(img));
    cache[resource]=sp;
    return sp;
}
struct HexFrameScaled {
    const PngImage* source=nullptr;
    std::vector<WORD> pixels;
    std::vector<BYTE> alpha;
};
static HexFrameScaled* getHexFrameScaled(int resource,int width,int height) {
    auto art=hexFrameImage(resource);
    if(!art || art->pixels.empty() || width<=0 || height<=0) return nullptr;
    const auto key=(static_cast<long long>(resource)<<32) |
                   (static_cast<long long>(static_cast<unsigned int>(width))<<16) |
                   static_cast<unsigned int>(height);
    static std::map<long long,HexFrameScaled> cache;
    auto it=cache.find(key);
    if(it==cache.end()) {
        if(cache.size()>=96) cache.clear();
        it=cache.emplace(key,HexFrameScaled{}).first;
    }
    auto& entry=it->second;
    if(entry.source!=art.get()) {
        entry.pixels.resize(static_cast<size_t>(width)*height);
        entry.alpha.resize(entry.pixels.size());
        for(int py=0;py<height;++py) for(int px=0;px<width;++px) {
            auto p=&art->pixels[4*((py*art->height/height)*art->width+px*art->width/width)];
            entry.pixels[py*width+px]=static_cast<WORD>(color(p[2],p[1],p[0]));
            entry.alpha[py*width+px]=p[3];
        }
        entry.source=art.get();
    }
    return &entry;
}
static bool drawHexCardFrame(DSurface* surface,RectangleStruct rect,int theme,int tier) {
    if(!surface || rect.Width<=0 || rect.Height<=0 || surface->GetBytesPerPixel()!=2 ||
       static_cast<size_t>(rect.Width)*rect.Height>1024*1024) return false;
    theme=std::clamp(theme,0,4);
    tier=std::clamp(tier,0,2);
    auto* entry=getHexFrameScaled(601+theme*3+tier,rect.Width,rect.Height);
    if(!entry) return false;
    const int left=std::max(0,rect.X),top=std::max(0,rect.Y);
    const int right=std::min(surface->GetWidth(),rect.X+rect.Width),bottom=std::min(surface->GetHeight(),rect.Y+rect.Height);
    if(left>=right || top>=bottom) return true;
    auto* base=static_cast<BYTE*>(surface->Lock(left,top));
    if(!base) return false;
    const int pitch=surface->GetPitch();
    const int shifts[]={Drawing::RedShiftLeft,Drawing::GreenShiftLeft,Drawing::BlueShiftLeft};
    const int masks[]={255>>Drawing::RedShiftRight,255>>Drawing::GreenShiftRight,255>>Drawing::BlueShiftRight};
    for(int py=top;py<bottom;++py) {
        auto* row=reinterpret_cast<WORD*>(base+(py-top)*pitch);
        for(int px=left;px<right;++px) {
            const size_t index=static_cast<size_t>(py-rect.Y)*rect.Width+px-rect.X;
            const int a=entry->alpha[index];
            if(!a) continue;
            if(a==255) {row[px-left]=entry->pixels[index];continue;}
            int result=0;
            for(int k=0;k<3;++k) {
                const int fg=(entry->pixels[index]>>shifts[k])&masks[k],bg=(row[px-left]>>shifts[k])&masks[k];
                result|=((fg*a+bg*(255-a)+127)/255)<<shifts[k];
            }
            row[px-left]=static_cast<WORD>(result);
        }
    }
    surface->Unlock();
    return true;
}
// Frame + icon drawn in a single surface Lock/Unlock pair (halves lock churn on candidate cards).
static bool drawHexFaceBase(DSurface* surface,RectangleStruct rect,int theme,int tier,int iconSize,const char* iconKey,int tint,int trimTop=0) {
    if(!surface || rect.Width<=0 || rect.Height<=0 || surface->GetBytesPerPixel()!=2 ||
       static_cast<size_t>(rect.Width)*rect.Height>1024*1024) return false;
    theme=std::clamp(theme,0,4);
    tier=std::clamp(tier,0,2);
    auto* entry=getHexFrameScaled(601+theme*3+tier,rect.Width,rect.Height);
    if(!entry) return false;
    const char* iconPixels=hexIconPixels(iconKey);
    const int iconLeft=rect.X+rect.Width*180/360-iconSize/2;
    const int iconTop=rect.Y+rect.Height*129/540-iconSize/2;
    const int palette[8]={0,0,0,tint,color(240,248,255),color(255,210,120),color(232,140,250),color(120,240,205)};
    const int left=std::max(0,rect.X),top=std::max(0,rect.Y+trimTop);
    const int right=std::min(surface->GetWidth(),rect.X+rect.Width),bottom=std::min(surface->GetHeight(),rect.Y+rect.Height);
    if(left>=right || top>=bottom) return true;
    auto* base=static_cast<BYTE*>(surface->Lock(left,top));
    if(!base) return false;
    const int pitch=surface->GetPitch();
    const int shifts[]={Drawing::RedShiftLeft,Drawing::GreenShiftLeft,Drawing::BlueShiftLeft};
    const int masks[]={255>>Drawing::RedShiftRight,255>>Drawing::GreenShiftRight,255>>Drawing::BlueShiftRight};
    for(int py=top;py<bottom;++py) {
        auto* row=reinterpret_cast<WORD*>(base+(py-top)*pitch);
        for(int px=left;px<right;++px) {
            const size_t index=static_cast<size_t>(py-rect.Y)*rect.Width+px-rect.X;
            const int a=entry->alpha[index];
            if(a==255) row[px-left]=entry->pixels[index];
            else if(a>0) {
                int result=0;
                for(int k=0;k<3;++k) {
                    const int fg=(entry->pixels[index]>>shifts[k])&masks[k],bg=(row[px-left]>>shifts[k])&masks[k];
                    result|=((fg*a+bg*(255-a)+127)/255)<<shifts[k];
                }
                row[px-left]=static_cast<WORD>(result);
            }
            if(iconSize>0 && px>=iconLeft && px<iconLeft+iconSize && py>=iconTop && py<iconTop+iconSize) {
                const int col=px-iconLeft,ir=py-iconTop;
                const int ic=iconPixels[((ir*32+16)/iconSize)*32+(col*32+16)/iconSize]-'0';
                if(ic>=3) row[px-left]=static_cast<WORD>(palette[ic]);
            }
        }
    }
    surface->Unlock();
    return true;
}
static void drawHexCardPolyline(DSurface* surface,const RectangleStruct& r,const int (&offsets)[16],int ink) {
    Point2D pts[8];
    for(int i=0;i<8;++i) {
        pts[i].X=r.X+offsets[i*2]*r.Width/360;
        pts[i].Y=r.Y+offsets[i*2+1]*r.Height/540;
    }
    for(int i=0;i<8;++i) surface->DrawLine(&pts[i],&pts[(i+1)%8],ink);
}
static constexpr int hexFrameInnerPoly[16]={36,32,312,32,332,52,332,496,320,508,38,508,28,498,28,40};
static constexpr int hexFrameInnerPolyInset[16]={40,38,310,38,326,54,326,492,316,502,42,502,34,494,34,44};
static int hexThemePrimary(int theme) {
    switch(theme) {
        case 1: return color(64,162,245);
        case 2: return color(232,68,58);
        case 3: return color(180,86,248);
        case 4: return color(42,214,170);
        default: return color(226,172,78);
    }
}
static int hexThemeAccent(int theme) {
    switch(theme) {
        case 1: return color(126,210,255);
        case 2: return color(255,130,96);
        case 3: return color(228,140,255);
        case 4: return color(128,248,210);
        default: return color(255,210,118);
    }
}
// Preference tile: same cached metal frame, icon palette and selection
// outline as a dealt card. Cover the baked rarity and collector marks,
// since a direction has neither a rarity nor an entry in the collection.
void HexRuntime::paintPreferenceCard(int x,int y,int w,int h,int theme,int index,const char* name,
                                     bool active,bool selected,bool hover) {
    auto* surface=DSurface::Composite;
    if(!surface || w<=0 || h<=0 || index<0 || index>2) return;
    const int lift=selected?std::max(3,h*5/270):0;
    RectangleStruct rect{x,y-lift,w,h};
    const int hi=hexThemeAccent(theme),base=color(20,25,33),bright=color(238,248,255);
    const int gold=color(255,206,121);
    const char* icons[]={"抽","众","冠"};
    const int side=std::max(18,w/5);
    // The top six source rows of the Allied common frame contain a stray
    // emblem outside the metal rim. Leave the panel divider underneath intact.
    if(!drawHexFaceBase(surface,rect,theme,0,side,icons[index],hi,theme==1?(6*h+539)/540:0)) {
        surface->FillRect(&rect,base);
        surface->DrawRect(&rect,hi);
        paintIcon(x+(w-side)/2,rect.Y+h*129/540-side/2,side,icons[index],hi,true);
    }
    auto bar=[&](int left,int top,int width,int height,int tint) {
        RectangleStruct box{x+w*left/360,rect.Y+h*top/540,
            std::max(1,w*(left+width)/360-w*left/360),
            std::max(1,h*(top+height)/540-h*top/540)};
        surface->FillRect(&box,tint);
    };
    // Keep the original house insignia. The indicators repeat the
    // active/selected state without relying on the caption alone.
    bar(54,34,219,18,base);
    bar(42,182,65,14,color(23,32,46));
    bar(40,480,281,15,base);
    bar(120,210,120,40,base);
    for(int i=0;i<3;++i) {
        bar(144+26*i,220,20,11,color(68,82,99));
        bar(145+26*i,221,18,8,color(7,15,25));
        bar(147+26*i,223,14,4,selected?gold:active?hi:color(73,88,105));
    }
    auto label=[&](std::wstring s,int at,int width,int size,int tint) {
        const int maxWidth=w*width/360;
        while(size>11 && ResearchText::maskFor(s.c_str(),size).w>maxWidth-8) --size;
        const int height=ResearchText::maskFor(s.c_str(),size).h;
        centered(s,{x+(w-maxWidth)/2,rect.Y,maxWidth,h},rect.Y+h*at/540-height/2,tint,size,surface);
    };
    const auto heading=ConfigText::displayText(name);
    label(heading,265,304,w>=260?22:w>=190?19:16,bright);
    // Only the tentative choice carries a check. The live card keeps
    // its lamp and status until the command is confirmed.
    const int cx=x+w/2,cy=rect.Y+h*((active || selected)?361:384)/540;
    const int radius=std::clamp(w/13,10,22);
    const int rim=selected?gold:(active || hover)?hi:color(117,142,164);
    const int well=color(6,15,26);
    for(int dy=-radius;dy<=radius;++dy) {
        const int half=std::min(radius,radius+radius/2-std::abs(dy));
        RectangleStruct strip{cx-half,cy+dy,2*half+1,1};
        surface->FillRect(&strip,dy<0?rim:color(68,84,100));
        if(std::abs(dy)<radius-1) {
            strip.X+=2; strip.Width-=4;
            surface->FillRect(&strip,selected?color(70,53,20):well);
        }
    }
    if(selected) {
        for(int offset=-1;offset<=1;++offset) {
            Point2D left{cx-radius/2,cy+offset},mid{cx-radius/7,cy+radius/3+offset},
                    right{cx+radius/2,cy-radius/3+offset};
            surface->DrawLine(&left,&mid,rim);
            surface->DrawLine(&mid,&right,rim);
        }
    }
    if(active || selected) {
        // The lamp strip and status are inside the card, never separate
        // click targets. Current and tentative selections can differ.
        const int edge=active?hi:gold;
        const int height=std::max(20,h*33/540),width=std::max(60,w*100/360);
        RectangleStruct status{x+(w-width)/2,rect.Y+h*427/540-height/2,width,height};
        surface->FillRect(&status,color(15,33,48));
        surface->DrawRect(&status,edge);
        label(active?L"生效中":L"已选中",427,200,w>=210?15:12,edge);
    }
    if(selected || hover) {
        drawHexCardPolyline(surface,rect,hexFrameInnerPoly,selected?bright:hi);
        if(selected) drawHexCardPolyline(surface,rect,hexFrameInnerPolyInset,gold);
    }
}
void HexRuntime::paintMiniFrame(int x,int y,int w,int h,int theme,int tier) {
    auto* surface=DSurface::Composite;
    if(!surface) return;
    RectangleStruct rect{x,y,w,h};
    if(!drawHexCardFrame(surface,rect,theme,tier)) {
        surface->FillRect(&rect,color(16,22,32));
        surface->DrawRect(&rect,hexThemePrimary(theme));
    }
}
void HexRuntime::paintFace(int x,int y,int w,int h,const char* icon,const char* title,
                           const char* text,int tier,int theme,bool selected,bool hover) {
    auto* surface=DSurface::Composite;
    if(!surface || w<=0 || h<=0) return;
    tier=std::clamp(tier,0,2);
    theme=std::clamp(theme,0,4);
    const int lift=selected?std::max(3,h*5/270):0;
    RectangleStruct rect{x,y-lift,w,h};
    const int hi=hexThemeAccent(theme);
    const int iconSize=std::max(18,int(w*(tier==0?0.20:tier==1?0.225:0.25)));
    if(!drawHexFaceBase(surface,rect,theme,tier,iconSize,icon,hi)) {
        surface->FillRect(&rect,color(16,21,30));
        surface->DrawRect(&rect,hexThemePrimary(theme));
        paintIcon(rect.X+w*180/360-iconSize/2,rect.Y+h*129/540-iconSize/2,iconSize,icon,hi,true);
    }

    const auto titleText=ConfigText::displayText(title);
    const RectangleStruct titleBounds{rect.X+w*28/360,rect.Y,w*304/360,h};
    int titleSize=w>=260?22:(w>=190?20:18);
    while(titleSize>12 && ResearchText::maskFor(titleText.c_str(),titleSize).w>titleBounds.Width-10) --titleSize;
    centered(titleText,titleBounds,rect.Y+h*258/540,color(242,246,252),titleSize,surface);

    const int bodyPanelY=rect.Y+h*306/540,bodyPanelH=h*156/540;
    const int bodyLeft=rect.X+rect.Width*54/360;
    const int bodyMaxW=std::max(32,int(w*252/360));
    const int maxBody=w>=265?17:(w>=215?16:15);
    int bodySize=maxBody,lineHeight=maxBody+4;
    const auto lines=cardBody(ConfigText::displayText(text),bodyMaxW,std::max(16,bodyPanelH-22),maxBody,bodySize,lineHeight);
    const int blockH=std::max(1,int(lines.size())*lineHeight-4);
    const int startY=bodyPanelY+std::max(6,(bodyPanelH-blockH)/2);
    for(size_t line=0;line<lines.size();++line) {
        const int ly=startY+int(line)*lineHeight;
        if(ly+bodySize>bodyPanelY+bodyPanelH-6) break;
        ResearchText::draw(lines[line].c_str(),bodyLeft,ly,color(214,226,240),bodySize,bodyMaxW,surface);
    }

    if(selected || hover) {
        drawHexCardPolyline(surface,rect,hexFrameInnerPoly,selected?color(238,248,255):hi);
        if(selected) drawHexCardPolyline(surface,rect,hexFrameInnerPolyInset,hi);
    }
    if(selected)
        centered(L"已选中",RectangleStruct{rect.X+w*60/360,rect.Y,w*240/360,h},rect.Y+h*37/540,hi,11,surface);
}
static void fillChamferBox(DSurface* surface,RectangleStruct box,int cut,int fill) {
    RectangleStruct mid{box.X,box.Y+cut,box.Width,std::max(0,box.Height-2*cut)};
    RectangleStruct top{box.X+cut,box.Y,std::max(0,box.Width-2*cut),cut};
    RectangleStruct bot{box.X+cut,box.Y+box.Height-cut,std::max(0,box.Width-2*cut),cut};
    surface->FillRect(&mid,fill);
    surface->FillRect(&top,fill);
    surface->FillRect(&bot,fill);
}
static void strokeChamferBox(DSurface* surface,RectangleStruct box,int cut,int ink) {
    Point2D pts[8]={{box.X+cut,box.Y},{box.X+box.Width-cut,box.Y},{box.X+box.Width,box.Y+cut},
                    {box.X+box.Width,box.Y+box.Height-cut},{box.X+box.Width-cut,box.Y+box.Height},
                    {box.X+cut,box.Y+box.Height},{box.X,box.Y+box.Height-cut},{box.X,box.Y+cut}};
    for(int i=0;i<8;++i) surface->DrawLine(&pts[i],&pts[(i+1)%8],ink);
}
void HexRuntime::paintCardDetail(int x,int y,int w,int h,const char* title,const char* text,int tier,int theme,int& page) {
    auto* surface=DSurface::Composite;
    if(!surface || !text) return;
    tier=std::clamp(tier,0,2);
    theme=std::clamp(theme,0,4);
    const auto& view=DSurface::ViewBounds;
    const auto accent=hexThemeAccent(theme);
    const auto wideTitle=ConfigText::displayText(title);
    const auto wideText=ConfigText::displayText(text);
    const int boxW=std::min(std::max(120,view.Width-16),std::clamp(w+130,330,460));
    const int maxW=boxW-40;
    constexpr int bodySize=15,lineH=20;
    const auto& wrapped=cardWrap(wideText,bodySize,maxW);
    const int limit=std::max(1,(view.Height-96)/lineH);
    const int pages=std::max(1,(int(wrapped.size())+limit-1)/limit);
    page=std::clamp(page,0,pages-1);
    const auto begin=wrapped.begin()+page*limit;
    std::vector<std::wstring> lines(begin,begin+std::min(limit,int(wrapped.end()-begin)));
    const int boxH=64+int(lines.size())*lineH+12;
    int bx=std::clamp(x+(w-boxW)/2,view.X+6,std::max(view.X+6,view.X+view.Width-boxW-6));
    int by=y-boxH-8;
    if(by<view.Y+6) by=y+h+8;
    if(by+boxH>view.Y+view.Height-6) by=std::clamp(y+(h-boxH)/2,view.Y+6,std::max(view.Y+6,view.Y+view.Height-boxH-6));
    RectangleStruct box{bx,by,boxW,boxH};
    constexpr int cut=12;
    fillChamferBox(surface,box,cut,color(13,20,30));
    strokeChamferBox(surface,box,cut,accent);
    RectangleStruct innerBox{bx+3,by+3,boxW-6,boxH-6};
    strokeChamferBox(surface,innerBox,std::max(3,cut-3),color(34,52,70));
    RectangleStruct top{bx+cut+4,by+2,boxW-2*cut-8,2};
    surface->FillRect(&top,accent);
    // Quality emblem mark: common square / rare diamond / prismatic four-point star.
    const int gx=bx+13,gy=by+16;
    if(tier==0) {RectangleStruct sq{gx-4,gy-4,8,8};surface->FillRect(&sq,accent);}
    else {
        Point2D p0{gx,gy-6},p1{gx+6,gy},p2{gx,gy+6},p3{gx-6,gy};
        if(tier==1) {surface->DrawLine(&p0,&p1,accent);surface->DrawLine(&p1,&p2,accent);surface->DrawLine(&p2,&p3,accent);surface->DrawLine(&p3,&p0,accent);}
        else {Point2D pl{gx,gy-7},pr{gx,gy+7},pt{gx-7,gy},pb{gx+7,gy};surface->DrawLine(&pl,&pr,accent);surface->DrawLine(&pt,&pb,accent);
              surface->DrawLine(&p0,&p1,accent);surface->DrawLine(&p1,&p2,accent);surface->DrawLine(&p2,&p3,accent);surface->DrawLine(&p3,&p0,accent);}
    }
    ResearchText::draw(wideTitle.c_str(),bx+25,by+8,color(248,250,252),16,boxW-40,surface);
    std::wstring sub=tier==2?L"炫彩  ·  完整说明":tier==1?L"稀有  ·  完整说明":L"普通  ·  完整说明";
    if(pages>1) sub+=L"   滚轮翻页  "+std::to_wstring(page+1)+L"/"+std::to_wstring(pages);
    ResearchText::draw(sub.c_str(),bx+25,by+30,accent,12,boxW-40,surface);
    RectangleStruct sep{bx+14,by+49,boxW-28,1};
    surface->FillRect(&sep,color(42,66,88));
    for(size_t i=0;i<lines.size();++i)
        ResearchText::draw(lines[i].c_str(),bx+14,by+55+int(i)*lineH,color(214,230,240),bodySize,boxW-28,surface);
}
