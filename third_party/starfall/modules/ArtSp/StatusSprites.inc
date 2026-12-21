// Included by StatusDraw.inc. Cache only foreground pixels, never the terrain
// behind them. Both caches use the same 16-bit channel layout as the game.
struct Sprite {
    struct Pixel {WORD color; BYTE alpha;};
    std::vector<Pixel> pixels;
    bool opaque=true;
};
struct Number {
    struct Dot {WORD x,y,ink; BYTE alpha;};
    int width=0,height=0;
    std::vector<Dot> dots;
};
using SpriteKey=std::tuple<const PngImage*,int,int>;
using NumberKey=std::tuple<int,int,int>;
Resources::Cache<SpriteKey,Sprite> sprites(256,8*1024*1024);
Resources::Cache<NumberKey,Number> numbers(256,2*1024*1024);

struct Format {
    int shift[3]={Drawing::RedShiftLeft,Drawing::GreenShiftLeft,Drawing::BlueShiftLeft};
    int mask[3]={255>>Drawing::RedShiftRight,255>>Drawing::GreenShiftRight,255>>Drawing::BlueShiftRight};
    bool operator==(const Format&) const = default;
    WORD blend(WORD fg,WORD bg,int alpha) const {
        if(alpha==255) return fg;
        int result=0;
        for(int k=0;k<3;++k) {
            int a=(fg>>shift[k])&mask[k],b=(bg>>shift[k])&mask[k];
            result|=((a*alpha+b*(255-alpha)+127)/255)<<shift[k];
        }
        return static_cast<WORD>(result);
    }
};

Format pixelFormat{{},{}};
void ensureFormat() {
    Format current;
    if(current==pixelFormat) return;
    sprites.clear();
    numbers.clear();
    pixelFormat=current;
}

// The decoded images used as keys are owned by loaded until resetImages().
void image(const Image& img,RectangleStruct r,int reveal=INT_MAX,int dimUntilY=INT_MIN) {
    auto surface=DSurface::Temp;
    if(!img || surface->GetBytesPerPixel()!=2) return;
    auto clip=bounds();
    int x=std::max(0,r.X),y=std::max(0,r.Y);
    int right=std::min({clip.Width,reveal,r.X+r.Width}),bottom=std::min(clip.Height,r.Y+r.Height);
    if(right<=x || bottom<=y) return;
    auto sprite=sprites.get({img.get(),r.Width,r.Height},[&]{
        Sprite result;
        result.pixels.reserve(r.Width*r.Height);
        for(int j=0;j<r.Height;++j) for(int i=0;i<r.Width;++i) {
            auto p=&img->pixels[4*((j*img->height/r.Height)*img->width+i*img->width/r.Width)];
            result.pixels.push_back({WORD(color(p[2],p[1],p[0])),p[3]});
            if(p[3]!=255) result.opaque=false;
        }
        return result;
    },[](const auto&,const Sprite& s){return s.pixels.capacity()*sizeof(Sprite::Pixel);});
    auto dest=static_cast<BYTE*>(surface->Lock(x,y));
    if(!dest) return;
    const int pitch=surface->GetPitch();
    const WORD halfMask=WORD(color(127,127,127));
    for(int j=y;j<bottom;++j) {
        auto target=reinterpret_cast<WORD*>(dest+(j-y)*pitch);
        auto src=sprite->pixels.data()+(j-r.Y)*r.Width+(x-r.X);
        if(sprite->opaque && j>=dimUntilY) {
            for(int i=0;i<right-x;++i) target[i]=src[i].color;
            continue;
        }
        for(int i=0;i<right-x;++i) {
            auto [ink,alpha]=src[i];
            if(!alpha) continue;
            if(j<dimUntilY) ink=WORD((ink>>1)&halfMask);
            target[i]=pixelFormat.blend(ink,target[i],alpha);
        }
    }
    surface->Unlock();
}

// Flatten all fully covered pixels. Retain the original blend order on the
// anti-aliased edges so rounding is identical on light and dark backgrounds.
std::shared_ptr<const Number> numberArt(int value,int size,int ink) {
    return numbers.get({value,size,ink},[&]{
        const auto& mask=ResearchText::maskFor(std::to_wstring(value).c_str(),size);
        Number result{mask.w,mask.h};
        auto coverage=[&](int x,int y)->BYTE {
            return x>=0 && x<mask.w && y>=0 && y<mask.h?mask.alpha[y*mask.w+x]:0;
        };
        for(int y=-1;y<=mask.h;++y) for(int x=-1;x<=mask.w;++x) {
            auto add=[&](WORD color,BYTE a){
                if(a) result.dots.push_back({WORD(x+1),WORD(y+1),color,a});
            };
            const BYTE a=coverage(x,y);
            if(a==255) {add(WORD(ink),255);continue;}
            const BYTE outline[]={coverage(x+1,y),coverage(x-1,y),coverage(x,y+1),coverage(x,y-1)};
            if(*std::max_element(std::begin(outline),std::end(outline))==255) {
                add(pixelFormat.blend(WORD(ink),0,a),255);
            } else {
                for(auto shadow:outline) add(0,shadow);
                add(WORD(ink),a);
            }
        }
        return result;
    },[](const auto&,const Number& n){return n.dots.capacity()*sizeof(Number::Dot);});
}
