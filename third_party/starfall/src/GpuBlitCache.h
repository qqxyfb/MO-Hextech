#pragma once
#include "GpuRowCheck.h"
#include <emmintrin.h>

namespace GpuRows {
// Only cache opaque pixels that passed the depth test. Never replay a
// destination snapshot: transparent and occluded pixels belong to this frame.
class BlitCache {
    static constexpr unsigned Slots=4096;
    struct Span { P start, length; };
    struct Entry {
        P shadeIndex[Width], colorIndex[Width];
        Span spans[Width/2];
        int shadeCount, colorCount, spanCount;
        bool unclipped;
        int first,last;
    };
    Entry entries[Count];
    P slots[Slots]{};
    // Different screen positions have different Z values. Reuse a fully
    // visible sprite only when every opaque texel still passes live depth.
    static bool visible(const uint8_t* src,int n,int z,const P* depth) {
        if(z<0) return true;
        if(z>=65535) return false;
        const auto cutoff=_mm_set1_epi16(static_cast<short>(z));
        const auto zero=_mm_setzero_si128();
        int j=0;
        for(;j+16<=n;j+=16) {
            auto a=_mm_loadu_si128(reinterpret_cast<const __m128i*>(depth+j));
            auto b=_mm_loadu_si128(reinterpret_cast<const __m128i*>(depth+j+8));
            auto skip=_mm_packs_epi16(_mm_cmpeq_epi16(_mm_subs_epu16(a,cutoff),zero),
                                      _mm_cmpeq_epi16(_mm_subs_epu16(b,cutoff),zero));
            auto colors=_mm_loadu_si128(reinterpret_cast<const __m128i*>(src+j));
            if(_mm_movemask_epi8(_mm_andnot_si128(_mm_cmpeq_epi8(colors,zero),skip))) return false;
        }
        for(;j<n;++j) if(src[j] && z>=depth[j]) return false;
        return true;
    }
    static unsigned key(const uint8_t* src,int n,int level) {
        // Mix interior words, not just low bits of sparse outer pixels.
        unsigned h=unsigned(level)*31u+n;
        if(n>=16) {
            uint32_t left,center,right;
            std::memcpy(&left,src+n/4-2,4);
            std::memcpy(&center,src+n/2-2,4);
            std::memcpy(&right,src+n*3/4-2,4);
            h=(h+left)*31u+center*131u+right;
        }
        return (h*2654435761u)>>20;
    }
public:
    Rendered rendered;
    void index(const Trace& t) {
        P shadeSeen[256]{};
        // Tags are local to each index build, not shared between batches.
        std::memset(colorSeen,0,sizeof(colorSeen));
        std::memset(slots,0,sizeof(slots));
        for(int i=0;i<Count;++i) {
            const auto& r=t.rows[i];
            auto& e=entries[i];
            e.spanCount=e.colorCount=e.shadeCount=0;
            int level=r.level>0?(r.level*261)>>11:0;
            int base=(level>254?254:level)*256;
            e.unclipped=visible(r.src,r.n,r.z,r.depth);
            bool consecutive=false;
            for(int j=0;j<r.n;++j) {
                if(!r.src[j] || r.z>=r.depth[j]) {consecutive=false; continue;}
                if(!consecutive) e.spans[e.spanCount++]={P(j),0};
                ++e.spans[e.spanCount-1].length;
                consecutive=true;
                int light=r.light[j], a=base+light, b=t.shades[a]|r.src[j];
                if(shadeSeen[light]!=i+1) {
                    shadeSeen[light]=P(i+1);
                    e.shadeIndex[e.shadeCount++]=P(a);
                }
                if(colorSeen[b]!=i+1) {
                    colorSeen[b]=P(i+1);
                    e.colorIndex[e.colorCount++]=P(b);
                }
            }
            if(e.spanCount) {
                e.first=e.spans[0].start;
                auto tail=e.spans[e.spanCount-1];
                e.last=tail.start+tail.length;
                auto& slot=slots[key(r.src,r.n,r.level)];
                if(!slot || e.unclipped || !entries[slot-1].unclipped) slot=P(i+1);
            }
        }
    }

    // Hash collisions and changed tables always fall back before any writes.
    int draw(const Trace& t,const P* palette,const P* shades,P* dst,const uint8_t* src,
             int n,int z,const P* depth,const P* light,int level) const {
        if(n<1 || n>Width) return 0;
        int id=slots[key(src,n,level)]-1;
        if(id<0) return 0;
        const auto& r=t.rows[id];
        if(r.level!=level || r.n!=n || std::memcmp(src,r.src,n)) return 0;
        const auto& e=entries[id];
        // Outer transparent pixels can never read depth or light.
        if(e.unclipped) {
            if(!visible(src+e.first,e.last-e.first,z,depth+e.first)) return 0;
        } else if(z!=r.z || std::memcmp(depth,r.depth,n*2)) return 0;
        if(std::memcmp(light+e.first,r.light+e.first,(e.last-e.first)*2)) return 0;
        for(int j=0;j<e.shadeCount;++j) {
            auto a=e.shadeIndex[j];
            if(shades[a]!=t.shades[a]) return 0;
        }
        for(int j=0;j<e.colorCount;++j) {
            auto b=e.colorIndex[j];
            if(palette[b]!=t.palette[b]) return 0;
        }
        int written=0;
        for(int j=0;j<e.spanCount;++j) {
            auto span=e.spans[j];
            std::memcpy(dst+span.start,rendered.pixels[id]+span.start,span.length*2);
            written+=span.length;
        }
        return written;
    }
private:
    P colorSeen[65536];
};
}
