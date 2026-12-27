#include "VoxelRuns.h"

namespace VoxelRuns {
using Native=void(__thiscall*)(void*,uint8_t*,const uint8_t*,int,int,int,const uint16_t*,int,int,int,const int8_t*);
struct Proxy {
    uintptr_t* table;
    void* original;
    unsigned left;
    bool disabled;
};

template<bool Shadow>
void __fastcall row(Proxy* proxy,void*,uint8_t* dst,const uint8_t* src,int n,int skip,int z,
                    const uint16_t* depth,int seventh,int eighth,int ninth,const int8_t* bias) {
    auto* original=proxy->original;
    auto native=reinterpret_cast<Native>((*reinterpret_cast<uintptr_t**>(original))[1]);
    auto fallback=[&](uint8_t* out) {
        native(original,out,src,n,skip,z,depth,seventh,eighth,ninth,bias);
    };
#if defined(HEX_STAGE_COST) && defined(HEX_GAP_DIAG)
    auto* stat=StageProbe::current ? &StageProbe::current->draw(Shadow?2:1) : nullptr;
    if(stat) { stat->add(n); stat->clipped+=(skip!=0); }
#endif
    if(proxy->disabled || !dst || !src || n<=0 || n>1024 || skip!=0 || word(src-2)<3) {
        fallback(dst); return;
    }
#if defined(HEX_STAGE_COST) && defined(HEX_GAP_DIAG)
    if(stat) stat->transparentStart+=(*src==0);
#endif
    auto* map=*reinterpret_cast<const uint8_t**>(static_cast<uint8_t*>(original)+4);
    if constexpr(Shadow) {
        auto* zb=ZBuffer::Instance;
        if(!depth || !bias || !zb || !zb->BufferTail || z<127 || z>65407 ||
           !VisualScale::FastBlit::noWrapSpan(uintptr_t(depth),uintptr_t(zb->BufferTail),n)) {
#if defined(HEX_STAGE_COST) && defined(HEX_GAP_DIAG)
            if(stat) ++stat->depthFallback;
#endif
            fallback(dst); return;
        }
    } else if(!map) {fallback(dst);return;}
    const uint16_t mask=Shadow?word(static_cast<uint8_t*>(original)+4):0;
    if(proxy->left) {
        alignas(16) uint8_t check[2048];
        size_t size=Shadow?2*n:n;
        std::memcpy(check,dst,size);
#if defined(HEX_STAGE_COST) && defined(HEX_GAP_DIAG)
        // Validate the new span path during warmup, before the timed split.
        compose<Shadow,true>(check,src,n,map,z,depth,bias,mask);
#else
        compose<Shadow>(check,src,n,map,z,depth,bias,mask);
#endif
        fallback(dst);
        if(std::memcmp(dst,check,size)) {
            proxy->disabled=true;
            VisualScale::FastBlit::writeLogLine(Shadow?"VoxelRuns shadow FAIL":"VoxelRuns indexed FAIL");
        } else if(!--proxy->left) {
            VisualScale::FastBlit::writeLogLine(Shadow?"VoxelRuns shadow PASS rows=100000":"VoxelRuns indexed PASS rows=100000");
        }
        return;
    }
#if defined(HEX_STAGE_COST) && defined(HEX_GAP_DIAG)
    if(stat) ++stat->accepted;
    if(StageProbe::current && StageProbe::current->trial) {
        compose<Shadow,true>(dst,src,n,map,z,depth,bias,mask);
        return;
    }
#endif
    compose<Shadow>(dst,src,n,map,z,depth,bias,mask);
}

// The engine's optional extra-argument variants forward to slot 1. Keep
// their calling convention and only substitute the local row-loop receiver.
template<bool Shadow>
Proxy* select(void* original) {
    constexpr uintptr_t vt=Shadow?0x7E5540:0x7E5B00;
    auto* entries=reinterpret_cast<const uintptr_t*>(vt);
    if(entries[1]!=(Shadow?0x496820u:0x491820u) ||
       entries[2]!=(Shadow?0x4968F0u:0x4918A0u)) return nullptr;
    static uintptr_t dispatch[]={0,reinterpret_cast<uintptr_t>(&row<Shadow>),entries[2]};
    static thread_local Proxy proxy{dispatch,nullptr,100000,false};
    if(proxy.disabled) return nullptr;
    proxy.original=original;
    return &proxy;
}
}

// Ares may wrap the internal blit return site. Mark the exact receiver
// during the cached draw call, and never match by a relocated return address.
#ifndef HEX_NO_VXLRUNS_HOOKS
static thread_local void* cachedVoxelReceiver=nullptr;
DEFINE_HOOK(0x707730, SF_VoxelRunsBegin, 6) {
    if(VisualScale::voxelRunsEnabled && VisualScale::FastBlit::state().active) cachedVoxelReceiver=R->Stack<void*>(0x10);
    return 0;
}
DEFINE_HOOK(0x707744, SF_VoxelRunsEnd, 7) {
    cachedVoxelReceiver=nullptr;
#if defined(HEX_TEST_INPUT) && !defined(HEX_NO_BENCH_HOOKS)
    HexRuntime::bench::probeVoxelStage(2,false,nullptr);
#endif
    return 0;
}

DEFINE_HOOK(0x437D8F, SF_VoxelCachedRuns, 7) {
    if(!cachedVoxelReceiver) return 0;
    auto* original=R->Stack<void*>(0x90);
    if(original!=cachedVoxelReceiver) return 0;
    cachedVoxelReceiver=nullptr;
    auto vt=VisualScale::FastBlit::load32(original);
    VoxelRuns::Proxy* proxy=nullptr;
    if(vt==0x7E5B00u) proxy=VoxelRuns::select<false>(original);
    if(vt==0x7E5540u) proxy=VoxelRuns::select<true>(original);
    if(proxy) R->Stack<void*>(0x90,proxy);
    return 0;
}
#endif
