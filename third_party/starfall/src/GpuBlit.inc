// Included by VisualScale.cpp only.
#include "GpuBlit.h"
#include "GpuBlitCache.h"

namespace VisualScale {
namespace {
struct GpuBlitSession {
    GpuRows::RowCheck device;
    GpuRows::BlitCache cache;
    GpuRows::Collector banks[2];
    int ready=-1, pending=-1, submitted=0, tick=0;
    unsigned batches=0, hits=0, attempts=0, verified=0;
    unsigned long long pixels=0;
    bool verify=false,failed=false;

    void report(const char* reason,HRESULT hr=S_OK) const {
        char msg[256];
        std::snprintf(msg,sizeof(msg),
            "GpuBlit %s hr=%08lx tick=%d batches=%u attempts=%u hits=%u pixels=%llu verified=%u",
            reason,hr,tick,batches,attempts,hits,pixels,verified);
        FastBlit::writeLogLine(msg);
    }
    void advance() {
        ++tick;
        if(pending>=0) {
            auto& t=banks[pending].trace;
            HRESULT hr=device.poll(t,&cache.rendered);
            if(hr==S_FALSE && tick-submitted<30) return;
            if(hr!=S_OK) {failed=true; report("poll-failed",hr); return;}
            // No engine addresses are retained. Publish only a fully checked batch.
            cache.index(t);
            ready=pending;
            pending=-1;
            ++batches;
            auto& next=banks[1-ready];
            next.trace.count=0;
            next.skipped=0;
            std::memset(next.seenShade,0,sizeof(next.seenShade));
            std::memset(next.seenColor,0,sizeof(next.seenColor));
        }
        int bank=ready==0?1:0;
        if(banks[bank].trace.count==GpuRows::Count) {
            HRESULT hr=device.submit(banks[bank].trace);
            if(FAILED(hr)) {failed=true;report("submit-failed",hr);return;}
            pending=bank;
            submitted=tick;
        }
        if(tick%60==0) report("sample");
    }
};
GpuBlitSession* gpuBlit=nullptr;
bool envOne(const char* name) {
    char value[8]{};
    return GetEnvironmentVariableA(name,value,sizeof(value))==1 && value[0]=='1';
}
}

static bool voxelRunsEnabled=false;
void endGpuBlit() {
    FastBlit::sessionEnabled=false;
    voxelRunsEnabled=false;
    if(!gpuBlit) return;
    gpuBlit->report("end");
    delete gpuBlit;
    gpuBlit=nullptr;
}
void beginGpuBlit(bool online) {
    endGpuBlit();
    FastBlit::sessionEnabled=!online && FastBlit::defaultOn("HEX_FAST_BLIT");
    voxelRunsEnabled=FastBlit::sessionEnabled && FastBlit::defaultOn("HEX_VXL_RUNS");
    FastBlit::writeLogLine(!FastBlit::sessionEnabled ? "FastBlit session=off VoxelRuns=off" :
        (voxelRunsEnabled ? "FastBlit session=on VoxelRuns=on" : "FastBlit session=on VoxelRuns=off"));
    if(!FastBlit::sessionEnabled || !envOne("HEX_GPU_BLIT") ||
       envOne("HEX_GPU_CAPTURE")) return;
    auto* s=new(std::nothrow) GpuBlitSession;
    if(!s) { FastBlit::writeLogLine("GpuBlit allocation failed"); return; }
    const HRESULT hr=s->device.init();
    if(FAILED(hr)) { s->report("init-failed",hr); delete s; return; }
    s->verify=envOne("HEX_GPU_BLIT_VERIFY");
    gpuBlit=s;
    s->report("ready");
}
void tickGpuBlit(bool online) {
    if(online) {
        FastBlit::sessionEnabled=false;
        voxelRunsEnabled=false;
    }
    if(!gpuBlit) return;
    if(!online && !gpuBlit->failed) gpuBlit->advance();
    if(online || gpuBlit->failed) endGpuBlit();
}

namespace FastBlit {
bool gpuDraw(uint32_t self,uint16_t* dst,const uint8_t* src,int n,int z,
             uint16_t* depth,uint16_t* light,int level) {
    auto* s=gpuBlit;
    if(!s || s->failed || n<16 || n>GpuRows::Width) return false;

    // Skip sparse outlines; a cache probe costs more than their CPU blit.
    if(n<48 || !src[n/2] || !(src[n/3] | src[n*2/3])) return false;
    auto* palette=reinterpret_cast<const uint16_t*>(load32(self+4));
    auto* shades=reinterpret_cast<const uint16_t*>(load32(self+8));
    ++s->attempts;
    if(s->ready>=0) {
        alignas(16) uint16_t check[GpuRows::Width];
        if(s->verify) std::memcpy(check,dst,n*2);
        int written=s->cache.draw(s->banks[s->ready].trace,palette,shades,dst,src,n,z,depth,light,level);
        if(written) {
            if(s->verify) {
                state().nativeFn(reinterpret_cast<void*>(self),check,const_cast<uint8_t*>(src),
                                 n,z,depth,light,level,0);
                if(std::memcmp(check,dst,n*2)) {
                    std::memcpy(dst,check,n*2);
                    s->failed=true;
                    s->report("mismatch");
                    return true;
                }
                ++s->verified;
            }
            ++s->hits;
            s->pixels+=written;
            return true;
        }
    }
    // Throttle snapshots. The first occurrence is drawn immediately by CPU;
    // the GPU result can only be used on a subsequent identical input.
    if(s->pending>=0 || (s->ready>=0 && s->tick-s->submitted<15)) return false;
    auto& bank=s->banks[s->ready==0?1:0];
    if(bank.trace.count>=GpuRows::Count) return false;
    int j=0;
    while(j<n && (!src[j] || z>=depth[j])) ++j;
    if(j==n || !bank.append(palette,shades,dst,src,n,z,depth,light,level,dst)) return false;
    bodyBlitCore(self,dst,src,n,z,depth,light,level);
    std::memcpy(bank.trace.rows[bank.trace.count-1].native,dst,n*2);
    return true;
}
}
}
