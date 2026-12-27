#pragma once
#include <cstdint>
#include <cstdio>
#include <cstring>

// Little-endian x86 diagnostic format. Never serialize engine addresses.
namespace GpuRows {
using P = uint16_t;
constexpr int Width = 256, Count = 512;
struct Row {
    int32_t n, z, level;
    uint8_t src[Width];
    P before[Width], depth[Width], light[Width], native[Width];
};
// HXR2 extends HXR1 with relative destination pixels and draw order.
struct Placement {
    int32_t offset;
    uint32_t object, epoch;
};
struct Trace {
    uint32_t magic = 0x31525848; // HXR1
    uint32_t count = 0;
    P shades[65536]{}, palette[65536]{};
    Row rows[Count]{};
    Placement placement[Count]{};
    bool ordered() const { return magic==0x32525848; }
    size_t bytes() const { return sizeof(*this)-(ordered()?0:sizeof(placement)); }

    bool valid() const {
        if ((!ordered() && magic != 0x31525848) || count != Count) return false;
        if (ordered()) {
            for (int i=0; i<Count; ++i) {
                const auto& p=placement[i];
                if (!p.object || p.offset < -16777216 || p.offset > 16777216 ||
                    (i && (p.object<placement[i-1].object || p.epoch<placement[i-1].epoch))) return false;
            }
        }
        for (auto& r : rows) {
            if (r.n < 1 || r.n > Width || r.level < -65536 || r.level > 8000000) return false;
            for (int i=0; i<r.n; ++i) if (r.light[i] > 255) return false;
        }
        return true;
    }
    bool read(FILE* f) {
        if (!f || std::fread(&magic,sizeof(magic),1,f)!=1) return false;
        size_t rest=bytes()-sizeof(magic);
        return std::fread(reinterpret_cast<unsigned char*>(this)+sizeof(magic),1,rest,f)==rest
            && std::fgetc(f)==EOF && !std::ferror(f) && valid();
    }
    bool write(FILE* f) const {
        return f && valid() && std::fwrite(this,1,bytes(),f)==bytes();
    }
};
static_assert(sizeof(Trace)==8+262144+Count*(12+9*Width+sizeof(Placement)));

struct Collector {
    Trace trace;
    bool seenShade[65536]{}, seenColor[65536]{};
    unsigned skipped = 0;

    // Caller has already validated native spans. Only read entries that native
    // actually needed. Reject rows incompatible with the frozen lookup tables.
    bool append(const P* palette,const P* shades,const P* dst,const uint8_t* src,
                int n,int z,const P* depth,const P* light,int level,const P* native) {
        if (trace.count>=Count) return false;
        ++skipped;
        if (n<1 || n>Width || level < -65536 || level>8000000) return false;
        int band = (level>0 ? level*261 : 0)>>11;
        int base = (band>254 ? 254 : band)*256;
        for (int i=0;i<n;++i) {
            if (light[i]>255) return false;
            if (!src[i] || z>=depth[i]) continue;
            int a=base+light[i], b=shades[a]|src[i];
            if ((seenShade[a] && trace.shades[a]!=shades[a]) ||
                (seenColor[b] && trace.palette[b]!=palette[b])) return false;
        }
        for (int i=0;i<n;++i) {
            if (!src[i] || z>=depth[i]) continue;
            int a=base+light[i], b=shades[a]|src[i];
            trace.shades[a]=shades[a];
            trace.palette[b]=palette[b];
            seenShade[a]=seenColor[b]=true;
        }
        auto& r=trace.rows[trace.count++];
        r.n=n; r.z=z; r.level=level;
        std::memcpy(r.src,src,n);
        std::memcpy(r.before,dst,n*2);
        std::memcpy(r.depth,depth,n*2);
        std::memcpy(r.light,light,n*2);
        std::memcpy(r.native,native,n*2);
        --skipped;
        return true;
    }
};
}
