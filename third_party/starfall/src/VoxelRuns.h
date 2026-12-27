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

// Only the unclipped linear case. Decode to the first zero without reading
// beyond the encoded row, even if long transparent runs compress to two bytes.
template<bool Shadow>
inline void compose(uint8_t* dst,const uint8_t* src,int n,const uint8_t* map,
                    int z,const uint16_t* depth,const int8_t* bias,uint16_t mask) {
    const uint8_t* end=src+word(src-2)-2;
    const auto zero=_mm_setzero_si128();
    int x=0;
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
                    const auto sign=_mm_set1_epi16(-32768);
                    const auto threshold=_mm_set1_epi16(short(z));
                    const auto keep=_mm_set1_epi16(short(mask));
                    auto b=_mm_loadu_si128(reinterpret_cast<const __m128i*>(bias+x));
                    auto neg=_mm_cmpgt_epi8(zero,b);
                    for(int j=0;j<16;j+=8) {
                        auto delta=j?_mm_unpackhi_epi8(b,neg):_mm_unpacklo_epi8(b,neg);
                        auto zbuf=_mm_loadu_si128(reinterpret_cast<const __m128i*>(depth+x+j));
                        auto pass=_mm_cmpgt_epi16(_mm_xor_si128(zbuf,sign),
                            _mm_xor_si128(_mm_sub_epi16(threshold,delta),sign));
                        auto ptr=reinterpret_cast<__m128i*>(dst+2*(x+j));
                        auto old=_mm_loadu_si128(ptr);
                        auto dark=_mm_and_si128(_mm_srli_epi16(old,1),keep);
                        _mm_storeu_si128(ptr,_mm_or_si128(_mm_and_si128(pass,dark),_mm_andnot_si128(pass,old)));
                    }
                }
                x+=16; src+=16; continue;
            }
        }
        if constexpr(Shadow) {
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
