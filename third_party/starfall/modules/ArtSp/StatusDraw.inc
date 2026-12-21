// Share the native 16-bit surface, PNG/PCX decoding and MIX cache with skill icons.
#include "../../src/BuiltinAssets.h"
namespace ArtSp::Status {
namespace {
using Image=std::shared_ptr<const PngImage>;
struct Hover {const Config* config=nullptr;int stacks=0,remaining=0;Point2D at{};};
Hover tooltip;
Image picture(const std::string& path,const char* fallback="",int builtin=0) {
    if(!path.empty()) {
        const bool png=path.size()>=4 && !_stricmp(path.c_str()+path.size()-4,".png");
        int resource=0;
        if(png) for(const auto& asset:Resources::Builtin::assets) {
            if(!_stricmp(path.c_str(),asset.name().data())) {resource=asset.id;break;}
        }
        auto img=imageFor(path,resource,std::nullopt,png);
        if(!img->pixels.empty() && img->width<=512 && img->height<=512) return img;
    }
    if(!builtin) return {};
    auto img=imageFor(fallback,builtin,std::nullopt,true);
    if(img->pixels.empty() || img->width>512 || img->height>512) return {};
    return img;
}
// Keep the two end pixels when shortening the 17-pip strip for infantry.
Image infantryStrip(const Image& src) {
    if(!src) return {};
    auto out=std::make_shared<PngImage>();
    out->width=18;out->height=4;out->pixels.resize(18*4*4);
    for(int y=0;y<4;++y) {
        auto from=src->pixels.data()+y*36*4;
        auto to=out->pixels.data()+y*18*4;
        memcpy(to,from,17*4);
        memcpy(to+17*4,from+35*4,4);
    }
    return out;
}
Image colorStrip(ColorStruct rgb) {
    auto out=std::make_shared<PngImage>();
    out->width=36;out->height=4;out->pixels.resize(36*4*4);
    for(int y=1;y<=2;++y) for(int x=1;x<=34;++x) {
        auto dest=out->pixels.data()+4*(y*36+x);
        int light=x%2?100:35;
        dest[0]=BYTE(rgb.B*light/100);dest[1]=BYTE(rgb.G*light/100);
        dest[2]=BYTE(rgb.R*light/100);dest[3]=255;
    }
    return out;
}
struct Art {
    Image frame,fill,smallFrame,smallFill;
    bool standard=false;
};
std::map<const Style*,Art> loaded;
const Art& artwork(const Style& style,const Config& c,int kind) {
    auto [it,init]=loaded.try_emplace(&style);
    auto& art=it->second;
    if(init) {
        if(kind==0) {
            art.frame=picture(c.barFrame);
            art.fill=picture(c.texture);
            const bool custom=art.frame || art.fill;
            if(!art.frame) art.frame=picture({},"sfbar.png",501);
            if(!art.fill && !style.color) art.fill=picture({},"sfbarfill.png",502);
            art.standard=!custom && art.frame && art.frame->width==36 && art.frame->height==4 &&
                (style.color || (art.fill && art.fill->width==36 && art.fill->height==4));
            if(art.standard) {
                if(style.color) art.fill=colorStrip(*style.color);
                art.smallFrame=infantryStrip(art.frame);
                art.smallFill=infantryStrip(art.fill);
            }
        } else if(kind==1) art.frame=picture(c.numberFrame,"sflevel.png",503);
        else art.fill=picture(c.icon,"sfactive_default.png",110);
    }
    return art;
}
RectangleStruct bounds() {
    return {0,0,std::min(DSurface::Temp->GetWidth(),DSurface::ViewBounds.Width),
                std::min(DSurface::Temp->GetHeight(),DSurface::ViewBounds.Height)};
}
void fill(RectangleStruct r,int ink) {
    auto limit=bounds();
    int x=std::max(0,r.X),y=std::max(0,r.Y);
    RectangleStruct clipped{x,y,std::min(limit.Width,r.X+r.Width)-x,std::min(limit.Height,r.Y+r.Height)-y};
    if(clipped.Width>0 && clipped.Height>0) DSurface::Temp->FillRect(&clipped,ink);
}
#include "StatusSprites.inc"

// One redraw registration per unit. Keep distant custom offsets separate
// rather than invalidating the entire strip between two small images.
struct DirtyArea {
    RectangleStruct box{};
    void flush() {
        if(box.Width>0) TacticalClass::Instance->RegisterDirtyArea(box,false);
        box={};
    }
    ~DirtyArea() {flush();}
    void add(RectangleStruct r) {
        auto limit=bounds();
        int x=std::max(0,r.X),y=std::max(0,r.Y);
        int right=std::min(limit.Width,r.X+r.Width),bottom=std::min(limit.Height,r.Y+r.Height);
        if(x>=right || y>=bottom) return;
        if(box.Width>0 && (x>box.X+box.Width+32 || y>box.Y+box.Height+32 ||
           box.X>right+32 || box.Y>bottom+32)) flush();
        if(box.Width>0) {
            right=std::max(right,box.X+box.Width);
            bottom=std::max(bottom,box.Y+box.Height);
            x=std::min(x,box.X);y=std::min(y,box.Y);
        }
        box={x,y,right-x,bottom-y};
    }
};
Point2D mouse() {
    if(!WWMouseClass::Instance) return {-1000,-1000};
    return WWMouseClass::Instance->XY1-Point2D{DSurface::ViewBounds.X,DSurface::ViewBounds.Y};
}
void digits(DirtyArea& dirty,const Number& art,int x,int y,bool corner=false) {
    x-=corner?art.width:art.width/2;
    y-=corner?art.height:art.height/2;
    auto box=bounds();
    auto surface=DSurface::Temp;
    if(x<=0 || y<=0 || x+art.width>=box.Width || y+art.height>=box.Height ||
       art.dots.empty() || surface->GetBytesPerPixel()!=2) return;
    auto dest=static_cast<BYTE*>(surface->Lock(x-1,y-1));
    if(!dest) return;
    const int pitch=surface->GetPitch();
    for(auto& dot:art.dots) {
        auto& bg=reinterpret_cast<WORD*>(dest+dot.y*pitch)[dot.x];
        bg=pixelFormat.blend(dot.ink,bg,dot.alpha);
    }
    surface->Unlock();
    dirty.add({x-1,y-1,art.width+2,art.height+2});
}
}
void resetImages() {sprites.clear();numbers.clear();loaded.clear();tooltip={};}
bool overIcons(Point2D p,const RectangleStruct& area,bool building) {
    if(area.Width<=0) return false;
    auto pos=mouse()-p;
    // Project the mouse into the same space as the sloping hover strip.
    if(building) pos.Y+=pos.X/2;
    return inside(area,pos);
}
int filledPips(double ratio,int count) {
    return ratio>0?std::clamp(int(std::round(ratio*count)),1,count):0;
}
void buildingBar(DirtyArea& dirty,Point2D p,int length,double ratio) {
    auto clip=bounds();
    const int filled=filledPips(ratio,length);
    for(int i=0;i<length;++i) {
        // Offset the second strip down and right from the native HP origin (0, 4).
        Point2D at{p.X+3-4*i,p.Y+11+2*i};
        DSurface::Temp->DrawSHP(FileSystem::PALETTE_PAL,FileSystem::PIPS_SHP,i<filled?5:0,
            &at,&clip,BlitterFlags(0x600),0,0,ZGradient::Ground,1000,0,nullptr,0,0,0);
    }
    dirty.add({p.X-4*length-8,p.Y+4,4*length+22,2*length+20});
}
void drawBar(DirtyArea& dirty,const Config& c,Point2D p,double ratio,bool infantry,int buildingPips) {
    const auto& s=c.bar;
    auto& a=artwork(s,c,0);
    p=p+s.offset;
    if(a.standard && buildingPips && !s.color && FileSystem::PIPS_SHP && FileSystem::PIPS_SHP->Frames>5) {
        buildingBar(dirty,p,buildingPips,ratio);
        return;
    }
    if(a.standard) {
        const int count=infantry?8:17;
        // Top of the native health bar is anchor + 4. Leave one clear scanline.
        RectangleStruct r{p.X-count+int(infantry),p.Y+9,2*count+2,4};
        image(infantry?a.smallFrame:a.frame,r);
        int n=filledPips(ratio,count);
        if(n) image(infantry?a.smallFill:a.fill,r,r.X+1+2*n);
        dirty.add(r);
        return;
    }
    // Author-supplied art retains its original dimensions and continuous clipping.
    const int w=a.frame?a.frame->width:36,h=a.frame?a.frame->height:4;
    RectangleStruct r{p.X-w/2,p.Y+10,w,h};
    if(a.frame) image(a.frame,r);else fill(r,color(10,19,30));
    if(a.fill) {
        int fw=a.fill->width,fh=a.fill->height;
        RectangleStruct part{r.X+(w-fw)/2,r.Y+(h-fh)/2,fw,fh};
        image(a.fill,part,part.X+int(std::round(fw*ratio)));
        dirty.add(part);
    } else {
        fill({r.X+2,r.Y+1,int(std::round(std::max(0,w-4)*ratio)),h-2},
            s.color?Drawing::RGB_To_Int(*s.color):color(50,160,255));
    }
    dirty.add(r);
}
int paint(const Settings& opt,const Row& row,Point2D p,TechnoClass* unit,RectangleStruct& iconArea) {
    DirtyArea dirty;
    ensureFormat();
    int lift=0;
    const bool infantry=unit->WhatAmI()==AbstractType::Infantry;
    auto building=abstract_cast<BuildingClass*>(unit);
    const int depth=building?building->Type->GetFoundationHeight(false):0;
    const int buildingPips=depth*15/2;
    const int buildingCorner=p.X-4*buildingPips-4;
    if(row.bar) drawBar(dirty,*row.bar,p,row.ratio,infantry,buildingPips);

    const int size=opt.iconSize,step=size+opt.spacing;
    const int count=int(row.badges.size());
    const int extra=row.extra;
    const int iconsWidth=count?count*step+(extra?24:-opt.spacing):0;
    const auto c=row.number;
    const auto frame=c?artwork(c->number,*c,1).frame:Image{};
    const int w=frame?frame->width:18,h=frame?frame->height:18;
    RectangleStruct numberBox{};
    if(c) {
        const auto& s=c->number;
        auto glyph=numberArt(row.digits,c->fontSize,s.color?Drawing::RGB_To_Int(*s.color):color(255,248,209));
        Point2D number{p.X-(infantry?9:19)-w,p.Y+7-h/2};
        if(building) {
            number={buildingCorner-w-std::max(0,(glyph->width+3-w)/2),p.Y+2*buildingPips+4-h/2};
        }
        numberBox={number.X+s.offset.X,number.Y+s.offset.Y,w,h};
        const auto& r=numberBox;
        if(frame) image(frame,r);else fill(r,color(10,19,30));
        digits(dirty,*glyph,r.X+w/2+c->textOffset.X,r.Y+h/2+c->textOffset.Y);
        dirty.add(r);
        lift=std::max(0,p.Y-r.Y+1);
    }
    if(!count) return lift;
    // The first buff starts above the number's right edge, one pip past the HP strip.
    int x=building?buildingCorner:p.X-iconsWidth/2;
    // Keep each sprite upright. Its lower-right corner is closest to the HP strip.
    const int gap=4;
    int flatBase=p.Y-lift-1;
    if(infantry || unit->WhatAmI()==AbstractType::Unit) {
        // Leave three clear pixels above the native health strip at anchor + 4.
        flatBase=p.Y+1;
        if(c && x+iconsWidth>numberBox.X && x<numberBox.X+w &&
            flatBase>numberBox.Y-1 && flatBase-size<numberBox.Y+h) {
            // Nudge short rows past the frame. Keep long rows centered above it.
            const int shift=numberBox.X+w+1-x;
            if(shift<=8) x+=shift;
            else flatBase=numberBox.Y-1;
        }
    }
    auto iconBottom=[&](int right) {
        return building?p.Y-gap+(p.X-right)/2:flatBase;
    };
    // Keep hover active across the gap from the unit to the displayed icons.
    const int hoverTop=building?-gap-size-(size+1)/2-1:flatBase-size-p.Y;
    iconArea={x-p.X,hoverTop,count*step-opt.spacing,7-hoverTop};
    auto pos=mouse();
    for(int i=0;i<count;++i,x+=step) {
        const auto& b=row.badges[i];
        auto c=b.config;
        auto& a=artwork(c->buff,*c,2);
        if(!a.fill) continue;
        const int base=iconBottom(x+size);
        RectangleStruct icon{x,base-size,size,size};
        int elapsed=c->duration && b.total>0?int(int64_t(size)*(b.total-b.remaining)/b.total):0;
        image(a.fill,icon,INT_MAX,icon.Y+elapsed);
        if(c->stacks && b.stacks>1) digits(dirty,*numberArt(b.stacks,10,color(255,255,239)),x+size,base,true);
        if(inside(icon,pos)) tooltip={c,b.stacks,b.remaining,pos};
        dirty.add(icon);
        lift=std::max(lift,p.Y-icon.Y+2);
    }
    if(extra) {
        auto text=L"+"+std::to_wstring(extra);
        const int base=iconBottom(x+24);
        RectangleStruct r{x,base-size,24,size};
        fill(r,color(11,26,43));
        ResearchText::draw(text.c_str(),x+2,base-size/2-6,color(233,241,255),11,22,DSurface::Temp);
        dirty.add(r);
        if(building) lift=std::max(lift,p.Y-r.Y+2);
    }
    return lift;
}
void drawTooltip() {
    auto h=tooltip;tooltip={};
    auto c=h.config;
    if(!c) return;
    std::vector<std::wstring> lines;
    if(!c->name.empty()) lines.push_back(c->name);
    auto box=bounds();
    int maxWidth=std::min(292,box.Width-20);
    if(maxWidth<40) return;
    for(size_t n=0;n<c->description.size() && lines.size()<10;) {
        size_t len=std::min<size_t>(maxWidth/14,c->description.size()-n);
        lines.push_back(c->description.substr(n,len));
        n+=len;
    }
    std::wstring detail;
    if(c->stacks && h.stacks>1) detail=std::to_wstring(h.stacks)+L" 层  ";
    if(c->duration && h.remaining>0) detail+=L"剩余 "+std::to_wstring(1+(h.remaining-1)/15)+L" 秒";
    if(!detail.empty()) lines.push_back(detail);
    if(lines.empty()) return;
    int w=0;
    for(const auto& line:lines) w=std::max(w,ResearchText::maskFor(line.c_str(),14).w);
    w=std::min(maxWidth,w)+14;
    int height=10+19*int(lines.size());
    if(box.Height<height) return;
    int x=std::clamp(h.at.X+14,0,box.Width-w),y=std::clamp(h.at.Y-height-8,0,box.Height-height);
    RectangleStruct r{x,y,w,height};
    fill(r,color(9,21,36));
    DSurface::Temp->DrawRect(&r,color(75,130,162));
    y+=5;
    for(auto& line:lines) {
        ResearchText::draw(line.c_str(),x+7,y,&line==&lines.front()?color(255,219,136):color(225,239,251),14,w-14,DSurface::Temp);
        y+=19;
    }
    DirtyArea tooltipArea;
    tooltipArea.add(r);
}
}
