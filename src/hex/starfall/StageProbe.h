#pragma once
#if defined(HEX_STAGE_COST) && defined(HEX_GAP_DIAG)
#include <windows.h>
#if defined(HEX_VOXEL_SPANS)
#error Stage comparison needs original rows by default. Build the standalone candidate separately.
#endif
// Main thread only. No callbacks, allocations or per-scanline clocks in the renderer.
namespace StageProbe {
struct Rows {
    unsigned calls, accepted, shortRows, pixels, transparentStart, clipped, depthFallback;
    void add(int n) {
        ++calls;
        if(n>0 && n<=65536) { pixels+=n; shortRows+=(n<16); }
    }
};
struct Frame {
    long long begin[3], end[3];
    int depth, pass, invalid;
    unsigned ranges, viaGetter, viaCheck, needMods;
    long long layers[6], rangeTicks;
    unsigned nestedMounts, rangeDepth;
    bool trial;
    Rows rows[4][3]; // pass 0..2 or outside, fast/indexed/shadow
    Rows& draw(int kind) { return rows[depth==1 ? pass : 3][kind]; }
};
inline Frame* current=nullptr;
inline long long ticks() {
    LARGE_INTEGER t;
    QueryPerformanceCounter(&t);
    return t.QuadPart;
}
inline void layer(unsigned n) {
    if(current && current->pass==2 && current->depth==1)
        current->layers[n]=ticks();
}
struct RangeScope {
    Frame* f=current;
    long long start=0;
    RangeScope() { if(f && !f->rangeDepth++) start=ticks(); }
    ~RangeScope() { if(f && !--f->rangeDepth) f->rangeTicks+=ticks()-start; }
};
}
#endif
