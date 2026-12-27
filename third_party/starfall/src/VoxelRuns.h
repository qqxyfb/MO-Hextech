#pragma once
#include <cstdint>
#include <cstring>
#include <emmintrin.h>

// Native cached VXL rows: a nonzero index draws a pixel, zero and a
// following byte skip a run. The prefix includes its own two bytes.
namespace VoxelRuns {
inline uint16_t word(const void* p) {
    uint16_t w;
    std::memcpy(&w,p,2);
    return w;
}

// Compare unsigned depths after the sign-bit flip. Load and write exactly
// eight pixels, including on the short tail of a longer opaque span.
inline void shadow8(uint8_t* dst,const uint16_t* depth,__m128i delta,int z,uint16_t mask) {
    const auto sign=_mm_set1_epi16(-32768);
    const auto zbuf=_mm_loadu_si128(reinterpret_cast<const __m128i*>(depth));
    const auto pass=_mm_cmpgt_epi16(_mm_xor_si128(zbuf,sign),
        _mm_xor_si128(_mm_sub_epi16(_mm_set1_epi16(short(z)),delta),sign));
    auto ptr=reinterpret_cast<__m128i*>(dst);
    auto old=_mm_loadu_si128(ptr);
    auto dark=_mm_and_si128(_mm_srli_epi16(old,1),_mm_set1_epi16(short(mask)));
    _mm_storeu_si128(ptr,_mm_or_si128(_mm_and_si128(pass,dark),_mm_andnot_si128(pass,old)));
}

// Only the unclipped linear case. Decode to the first zero without reading
// beyond the encoded row, even if long transparent runs compress to two bytes.
#ifdef HEX_VOXEL_SPANS
inline constexpr bool defaultSpans=true;
#else
inline constexpr bool defaultSpans=false;
#endif
template<bool Shadow,bool Spans=defaultSpans>
inline void compose(uint8_t* dst,const uint8_t* src,int n,const uint8_t* map,
                    int z,const uint16_t* depth,const int8_t* bias,uint16_t mask) {
    const uint8_t* end=src+word(src-2)-2;
    const auto zero=_mm_setzero_si128();
    int x=0;
    // The cached raster usually starts with a transparent run.
    if(Spans && end-src>=2 && src[0]==0) {
        if(!src[1] || src[1]>=n) return;
        x=src[1];
        src+=2;
    }
    while(x<n && src<end) {
        if(!*src) {
            if(end-src<2 || !src[1]) return;
            x+=src[1]; src+=2; continue;
        }
        if(x+16<=n && end-src>=16) {
            auto v=_mm_loadu_si128(reinterpret_cast<const __m128i*>(src));
            if(!_mm_movemask_epi8(_mm_cmpeq_epi8(v,zero))) {
                if constexpr(!Shadow) {
                    for(int j=0;j<16;++j) dst[x+j]=map[src[j]];
                } else {
                    // Caller restricts z so subtraction cannot wrap a WORD.
                    auto b=_mm_loadu_si128(reinterpret_cast<const __m128i*>(bias+x));
                    auto neg=_mm_cmpgt_epi8(zero,b);
                    shadow8(dst+2*x,depth+x,_mm_unpacklo_epi8(b,neg),z,mask);
                    shadow8(dst+2*(x+8),depth+x+8,_mm_unpackhi_epi8(b,neg),z,mask);
                }
                x+=16; src+=16; continue;
            }
        }
        if constexpr(Shadow) {
            if(Spans && x+8<=n && end-src>=8) {
                const auto bytes=_mm_loadl_epi64(reinterpret_cast<const __m128i*>(src));
                if(!(_mm_movemask_epi8(_mm_cmpeq_epi8(bytes,zero))&255)) {
                    const auto b=_mm_loadl_epi64(reinterpret_cast<const __m128i*>(bias+x));
                    shadow8(dst+2*x,depth+x,_mm_unpacklo_epi8(b,_mm_cmpgt_epi8(zero,b)),z,mask);
                    x+=8; src+=8; continue;
                }
            }
            if(z-bias[x]<int(word(depth+x))) {
                auto p=dst+2*x;
                uint16_t c=uint16_t((word(p)>>1)&mask);
                std::memcpy(p,&c,2);
            }
        } else dst[x]=map[*src];
        ++src; ++x;
    }
}
}
