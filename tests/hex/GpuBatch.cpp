// Standalone x86 test. No engine calls or hooks. Optional HXR1 input.
#include <d3d11.h>
#include <d3dcompiler.h>
#include <wrl/client.h>
#include <algorithm>
#include <chrono>
#include <random>
#include <stdexcept>
#include <string_view>
#include "FastVxlBlit.h"
#include "GpuRows.h"
#include "GpuBlitCache.h"
#include <memory>
#include <map>

using Microsoft::WRL::ComPtr;
using namespace std::chrono;
using std::vector;
using U = uint32_t;
using Pixel = uint16_t;
static_assert(sizeof(void*)==4);
#define HR(expr) do { HRESULT result=(expr); if(FAILED(result)) { \
    std::fprintf(stderr,"%s: 0x%08lx\n",#expr,result); throw std::runtime_error("D3D11 call failed"); } } while(false)

struct Layout { int w,h,sw,sh; };
struct Draw { int x,y,z,level; };
struct Scene {
    Layout l;
    int nx,ny;
    vector<Pixel> background,depth,light,shades,palette;
    vector<uint8_t> atlas;
    vector<Draw> draws;
    vector<U> offsets,indices,cursor;

    Scene(Layout size,int count,bool coherent=false,bool blank=false) : l(size), nx((l.w+15)/16), ny((l.h+15)/16),
        background(l.w*l.h),depth(background.size()),light(depth.size()),
        shades(256*256),palette(65536),atlas(count*l.sw*l.sh),draws(count),
        offsets(nx*ny+1),cursor(nx*ny) {
        if(blank) return;
        std::mt19937 rng(386989446);
        for(auto& v:background) v=Pixel(rng());
        for(auto& v:depth) v=Pixel(rng());
        for(auto& v:light) v=Pixel(rng()%256);
        for(auto& v:shades) v=Pixel(rng()&0xff00);
        for(auto& v:palette) v=Pixel(rng());
        for(int i=0;i<count;++i) {
            auto& d=draws[i];
            d={int(rng()%(l.w+l.sw))-l.sw,int(rng()%(l.h+l.sh))-l.sh,
               int(rng()%65536),int(rng()%2200)-100};
            for(int y=0;y<l.sh;++y) for(int x=0;x<l.sw;++x) {
                int dx=x*2-l.sw,dy=y*2-l.sh;
                if(dx*dx*l.sh*l.sh+dy*dy*l.sw*l.sw < l.sw*l.sw*l.sh*l.sh)
                    atlas[(i*l.sh+y)*l.sw+x]=uint8_t(rng());
            }
        }
        if(coherent) {
            // Spatially coherent depth avoids random branching at every pixel.
            // Neither distribution is a capture from the game.
            for(int y=0;y<l.h;++y) for(int x=0;x<l.w;++x) {
                depth[y*l.w+x]=Pixel(33000-y/2 + ((x/96+y/48)%7 ? 0 : -128));
                light[y*l.w+x]=Pixel(96+x*64/l.w);
            }
            for(auto& d:draws) {
                d.z=33000-d.y/2-80;
                d.level=800;
            }
        }
        // Overlap, exact depth tie, negative depth, transparent top layer,
        // clipped sprites, out-of-bounds commands and lighting clamps.
        if(count>=5) {
            draws[0]={-1,-1,-1,-65536};
            draws[1]={-1,-1,depth[0],8000000};
            draws[2]={-1,-1,-1,8000000};
            draws[3]={l.w,l.h,0,0};
            draws[4]={l.w-1,l.h-1,-1,2000};
            atlas[l.sw+1]=255;
            atlas[l.sw*l.sh+l.sw+1]=1;
            atlas[2*l.sw*l.sh+l.sw+1]=0;
            atlas[4*l.sw*l.sh]=128;
        }
        bin();
    }

    // Prefix ranges per tile. Append in submission order with no per-tile allocations.
    void bin() {
        auto visit=[&](auto emit) {
            for(U i=0;i<draws.size();++i) {
                auto d=draws[i];
                int right=std::min(d.x+l.sw,l.w),bottom=std::min(d.y+l.sh,l.h);
                for(int y=std::max(d.y,0)/16;y<(bottom+15)/16;++y)
                    for(int x=std::max(d.x,0)/16;x<(right+15)/16;++x)
                        emit(y*nx+x,i);
            }
        };
        std::fill(offsets.begin(),offsets.end(),0);
        visit([&](int tile,U){++offsets[tile+1];});
        for(size_t i=0;i<cursor.size();++i) {
            cursor[i]=offsets[i];
            offsets[i+1]+=offsets[i];
        }
        indices.resize(std::max(1u,offsets.back()));
        visit([&](int tile,U id){indices[cursor[tile]++]=id;});
    }

    void cpu(vector<Pixel>& out,bool fast) {
        out=background;
        U table[3]={0,U(palette.data()),U(shades.data())};
        for(size_t i=0;i<draws.size();++i) {
            auto d=draws[i];
            int x=std::max(0,d.x),n=std::min(l.w,d.x+l.sw)-x;
            if(n<=0) continue;
            for(int y=std::max(0,d.y);y<std::min(l.h,d.y+l.sh);++y) {
                int p=y*l.w+x;
                auto src=atlas.data()+(i*l.sh+y-d.y)*l.sw+x-d.x;
                if(fast) {
                    VisualScale::FastBlit::bodyBlitCore(U(table),out.data()+p,src,n,d.z,
                        depth.data()+p,light.data()+p,d.level);
                } else {
                    int level=std::min(254,261*std::max(0,d.level)/2048);
                    for(int k=0;k<n;++k)
                        if(src[k] && d.z<depth[p+k])
                            out[p+k]=palette[shades[256*level+light[p+k]]|src[k]];
                }
            }
        }
    }
};

struct Device {
    ComPtr<ID3D11Device> dev;
    ComPtr<ID3D11DeviceContext> ctx;
    ComPtr<ID3D11ComputeShader> shader;
    bool software;
    Device(bool warp) : software(warp) {
        D3D_FEATURE_LEVEL level=D3D_FEATURE_LEVEL_11_0;
        HR(D3D11CreateDevice(nullptr,warp?D3D_DRIVER_TYPE_WARP:D3D_DRIVER_TYPE_HARDWARE,
            nullptr,0,&level,1,D3D11_SDK_VERSION,&dev,nullptr,&ctx));
        ComPtr<IDXGIDevice> dx;
        ComPtr<IDXGIAdapter> adapter;
        HR(dev.As(&dx));
        HR(dx->GetAdapter(&adapter));
        DXGI_ADAPTER_DESC desc{};
        HR(adapter->GetDesc(&desc));
        std::printf("adapter=%ls\n",desc.Description);
        ComPtr<ID3DBlob> code,error;
        HRESULT compileResult=D3DCompileFromFile(L"tests/hex/GpuBatch.hlsl",nullptr,nullptr,
            "main","cs_5_0",D3DCOMPILE_OPTIMIZATION_LEVEL3,0,&code,&error);
        if(error) std::fputs(static_cast<char*>(error->GetBufferPointer()),stderr);
        HR(compileResult);
        HR(dev->CreateComputeShader(code->GetBufferPointer(),code->GetBufferSize(),nullptr,&shader));
    }

    ComPtr<ID3D11Buffer> buffer(U bytes,U bind) {
        D3D11_BUFFER_DESC desc{};
        desc.ByteWidth=bytes;
        desc.BindFlags=bind;
        if(!bind) {
            desc.Usage=D3D11_USAGE_STAGING;
            desc.CPUAccessFlags=D3D11_CPU_ACCESS_READ;
        }
        ComPtr<ID3D11Buffer> b;
        HR(dev->CreateBuffer(&desc,nullptr,&b));
        return b;
    }
    ComPtr<ID3D11Query> query(D3D11_QUERY type) {
        D3D11_QUERY_DESC d{type,0};
        ComPtr<ID3D11Query> q;
        HR(dev->CreateQuery(&d,&q));
        return q;
    }
    template<class T> T read(ID3D11Query* q) {
        T value{};
        const auto limit=steady_clock::now()+seconds(10);
        for(;;) {
            HRESULT r=ctx->GetData(q,&value,sizeof(value),0);
            HR(r);
            if(r==S_OK) return value;
            if(steady_clock::now()>=limit) throw std::runtime_error("GPU query timed out");
            Sleep(1);
        }
    }
};

static void verify(const vector<Pixel>& expected,const vector<Pixel>& actual) {
    if(expected!=actual) {
        const auto i=std::mismatch(expected.begin(),expected.end(),actual.begin()).first-expected.begin();
        std::fprintf(stderr,"pixel %zu: expected %u got %u\n",size_t(i),expected[i],actual[i]);
        throw std::runtime_error("pixel mismatch");
    }
}

static void run(Device& gpu,Scene& scene,int repeats) {
    auto& ctx=gpu.ctx;
    ctx->ClearState();
    ctx->CSSetShader(gpu.shader.Get(),nullptr,0);
    auto l=scene.l;
    auto constants=gpu.buffer(sizeof(l),D3D11_BIND_CONSTANT_BUFFER);
    ctx->UpdateSubresource(constants.Get(),0,nullptr,&l,0,0);
    ctx->CSSetConstantBuffers(0,1,constants.GetAddressOf());
    vector<ComPtr<ID3D11Buffer>> inputs;
    auto add=[&](const auto& v,DXGI_FORMAT fmt) {
        auto buf=gpu.buffer(U(v.size()*sizeof(v[0])),D3D11_BIND_SHADER_RESOURCE);
        D3D11_SHADER_RESOURCE_VIEW_DESC desc{};
        desc.Format=fmt;
        desc.ViewDimension=D3D11_SRV_DIMENSION_BUFFER;
        desc.Buffer.NumElements=U(v.size());
        ComPtr<ID3D11ShaderResourceView> srv;
        HR(gpu.dev->CreateShaderResourceView(buf.Get(),&desc,&srv));
        ctx->CSSetShaderResources(U(inputs.size()),1,srv.GetAddressOf());
        inputs.push_back(buf);
    };
    add(scene.background,DXGI_FORMAT_R16_UINT);
    add(scene.depth,DXGI_FORMAT_R16_UINT);
    add(scene.light,DXGI_FORMAT_R16_UINT);
    add(scene.atlas,DXGI_FORMAT_R8_UINT);
    add(scene.shades,DXGI_FORMAT_R16_UINT);
    add(scene.palette,DXGI_FORMAT_R16_UINT);
    add(scene.draws,DXGI_FORMAT_R32G32B32A32_SINT);
    add(scene.offsets,DXGI_FORMAT_R32_UINT);
    add(scene.indices,DXGI_FORMAT_R32_UINT);
    U pairs=((l.w+1)/2)*l.h;
    auto target=gpu.buffer(pairs*4,D3D11_BIND_UNORDERED_ACCESS);
    auto staging=gpu.buffer(pairs*4,0);
    D3D11_UNORDERED_ACCESS_VIEW_DESC desc{};
    desc.ViewDimension=D3D11_UAV_DIMENSION_BUFFER;
    desc.Format=DXGI_FORMAT_R32_UINT;
    desc.Buffer.NumElements=pairs;
    ComPtr<ID3D11UnorderedAccessView> uav;
    HR(gpu.dev->CreateUnorderedAccessView(target.Get(),&desc,&uav));
    ctx->CSSetUnorderedAccessViews(0,1,uav.GetAddressOf(),nullptr);

    vector<Pixel> reference,out;
    scene.cpu(reference,false);
    scene.cpu(out,true);
    verify(reference,out);
    auto dispatch=[&]{ctx->Dispatch(scene.nx,scene.ny,1);};
    auto download=[&] {
        ctx->CopyResource(staging.Get(),target.Get());
        D3D11_MAPPED_SUBRESOURCE mapped{};
        HR(ctx->Map(staging.Get(),0,D3D11_MAP_READ,0,&mapped));
        const auto* src=static_cast<const Pixel*>(mapped.pData);
        for(int y=0;y<l.h;++y)
            std::memcpy(out.data()+y*l.w,src+y*((l.w+1)&~1),l.w*2);
        ctx->Unmap(staging.Get(),0);
    };
    enum class Mode { Full, Sprites, Commands, Attributes };
    const size_t indexCount=scene.indices.size();
    auto upload=[&](Mode mode) {
        // Attributes may change z/lighting only. Existing tile membership stays valid.
        if(mode!=Mode::Attributes) scene.bin();
        if(scene.indices.size()!=indexCount) throw std::runtime_error("tile buffer size changed");
        const void* data[]={scene.background.data(),scene.depth.data(),scene.light.data(),
            scene.atlas.data(),scene.shades.data(),scene.palette.data(),scene.draws.data(),
            scene.offsets.data(),scene.indices.data()};
        for(size_t i=0;i<inputs.size();++i) {
            if(mode==Mode::Full || i==6 || (i>6 && mode!=Mode::Attributes) || (mode==Mode::Sprites && i==3))
                ctx->UpdateSubresource(inputs[i].Get(),0,nullptr,data[i],0,0);
        }
        dispatch();
    };
    auto roundtrip=[&] {
        upload(Mode::Full);
        download();
    };
    roundtrip();
    verify(reference,out);
    if(l.sh>1) {
        // A permutation changes sprite positions while preserving total tile count.
        auto initial=scene.draws;
        vector<Pixel> frame;
        for(int i=0;i<4;++i) {
            if(!(i&1)) std::rotate(scene.draws.begin(),scene.draws.begin()+1,scene.draws.end());
            for(auto& d:scene.draws) {
                d.z=i%2? -1 : 32000;
                d.level=i*700;
            }
            upload(i%2 ? Mode::Attributes : Mode::Commands);
            download();
            scene.cpu(frame,false);
            verify(frame,out);
        }
        scene.draws=initial;
        upload(Mode::Commands);
        download();
        verify(reference,out);
    }
    std::printf("PASS %dx%d draws=%zu pixels=%zu",l.w,l.h,scene.draws.size(),out.size());
    if(!repeats) {std::puts("");return;}
    auto disjoint=gpu.query(D3D11_QUERY_TIMESTAMP_DISJOINT);
    auto first=gpu.query(D3D11_QUERY_TIMESTAMP),last=gpu.query(D3D11_QUERY_TIMESTAMP);
    ctx->Begin(disjoint.Get());
    ctx->End(first.Get());
    for(int i=0;i<repeats;++i) dispatch();
    ctx->End(last.Get());
    ctx->End(disjoint.Get());
    download();
    verify(reference,out);
    auto clock=gpu.read<D3D11_QUERY_DATA_TIMESTAMP_DISJOINT>(disjoint.Get());
    if(clock.Disjoint || !clock.Frequency) throw std::runtime_error("invalid GPU timestamps");
    auto ticks=gpu.read<UINT64>(last.Get())-gpu.read<UINT64>(first.Get());
    std::printf(" resident_gpu_mean_ms=%.3f",1000.*ticks/clock.Frequency/repeats);

    // With resident images, upload only commands and tile ranges. Fence
    // each dispatch, then download outside the timer for exact verification.
    auto done=gpu.query(D3D11_QUERY_EVENT);
    vector<double> cpu,full,resident,sprites;
    auto measure=[&](auto fn,vector<double>& values,int i) {
        auto start=steady_clock::now();
        fn();
        auto end=steady_clock::now();
        verify(reference,out);
        if(i>=0) values.push_back(duration<double,std::milli>(end-start).count());
    };
    auto fast=[&]{scene.cpu(out,true);};
    auto submit=[&](Mode mode,vector<double>& times,int i) {
        auto start=steady_clock::now();
        upload(mode);
        ctx->End(done.Get());
        ctx->Flush();
        BOOL ready=FALSE;
        for(;;) {
            HRESULT hr=ctx->GetData(done.Get(),&ready,sizeof(ready),D3D11_ASYNC_GETDATA_DONOTFLUSH);
            HR(hr);
            if(hr==S_OK && ready) break;
            if(steady_clock::now()-start>seconds(5)) throw std::runtime_error("GPU fence timeout");
            YieldProcessor();
        }
        auto end=steady_clock::now();
        if(i>=0) times.push_back(duration<double,std::milli>(end-start).count());
        download();
        verify(reference,out);
    };
    for(int i=-4;i<repeats;++i) {
        if(i%2==0) {
            submit(Mode::Commands,resident,i);
            submit(Mode::Sprites,sprites,i);
            measure(fast,cpu,i);
            measure(roundtrip,full,i);
        } else {
            measure(roundtrip,full,i);
            measure(fast,cpu,i);
            submit(Mode::Sprites,sprites,i);
            submit(Mode::Commands,resident,i);
        }
    }
    for(auto* values:{&cpu,&full,&sprites,&resident}) {
        std::sort(values->begin(),values->end());
        const char* name=values==&cpu?"cpu":values==&full?"roundtrip":values==&sprites?"sprites":"commands";
        std::printf(" %s_p50_ms=%.3f %s_p95_ms=%.3f",name,
            (*values)[repeats/2],name,(*values)[(95*repeats+99)/100-1]);
    }
    std::puts("");
}

// Preserve pixel aliases and submission order. Start a fresh surface whenever
// an intervening writer or changed depth/light makes a shared batch unsafe.
static void replayOrdered(Device& gpu,const GpuRows::Trace& t,bool refresh) {
    struct State { Pixel initial,depth,light,last; int index,firstRow; };
    using Key=std::pair<int,int>;
    std::map<Key,State> pixels;
    vector<Key> starts;
    int group=0,conflicts=0,objects=0,aliases=0,overwrites=0;
    int refreshed=0,discarded=0;
    // Only final color is observed in this offline experiment. Recover the
    // background after the last external color write at each pixel. Older
    // contributions there are dead. Never cross epoch or depth/light changes.
    for(int i=0;i<GpuRows::Count;++i) {
        const auto& p=t.placement[i];
        const auto& r=t.rows[i];
        if(!i || t.placement[i-1].object!=p.object) ++objects;
        if(i && t.placement[i-1].epoch!=p.epoch) ++group;
        for(int j=0;j<r.n;++j) {
            auto it=pixels.find({group,p.offset+j});
            if(it==pixels.end()) continue;
            const auto& s=it->second;
            if((!refresh && s.last!=r.before[j]) || s.depth!=r.depth[j] || s.light!=r.light[j]) {
                ++conflicts;
                ++group;
                break;
            }
        }
        starts.emplace_back(group,p.offset);
        for(int j=0;j<r.n;++j) {
            auto [it,inserted]=pixels.try_emplace(Key{group,p.offset+j},
                State{r.before[j],r.depth[j],r.light[j],r.before[j],0,i});
            if(refresh && it->second.last!=r.before[j]) {
                ++refreshed;
                it->second.initial=r.before[j];
                it->second.firstRow=i;
            }
            if(!inserted) {
                ++aliases;
                overwrites+=it->second.initial!=r.before[j] && r.before[j]!=r.native[j];
            }
            it->second.last=r.native[j];
        }
    }
    // Adjacent destination pixels retain adjacent ranks. Split at packing seams.
    constexpr int width=1024;
    int n=0;
    for(auto& item:pixels) item.second.index=n++;
    Scene scene({width,(n+width-1)/width,GpuRows::Width,1},0,false,true);
    vector<Pixel> expected(scene.background.size());
    vector<int> firstRow(n);
    for(auto& item:pixels) {
        const auto& s=item.second;
        scene.background[s.index]=s.initial;
        scene.depth[s.index]=s.depth;
        scene.light[s.index]=s.light;
        expected[s.index]=s.last;
        firstRow[s.index]=s.firstRow;
    }
    std::copy_n(t.palette,65536,scene.palette.begin());
    std::copy_n(t.shades,65536,scene.shades.begin());
    for(int i=0;i<GpuRows::Count;++i) {
        const auto& r=t.rows[i];
        int at=pixels.at(starts[i]).index;
        for(int j=0;j<r.n;) {
            int x=(at+j)%width, len=std::min(width-x,r.n-j);
            scene.draws.push_back({x,(at+j)/width,r.z,r.level});
            auto base=scene.atlas.size();
            scene.atlas.resize(base+GpuRows::Width,0);
            for(int k=0;k<len;++k) {
                if(i>=firstRow[at+j+k]) scene.atlas[base+k]=r.src[j+k];
                else ++discarded;
            }
            j+=len;
        }
    }
    scene.bin();
    vector<Pixel> actual;
    scene.cpu(actual,false);
    verify(expected,actual);
    run(gpu,scene,0);
    std::printf("refresh=%d refreshed=%d discarded=%d ",int(refresh),refreshed,discarded);
    std::printf("ordered objects=%d groups=%d conflicts=%d reused_pixels=%d overwrites=%d\n",
                objects,group+1,conflicts,aliases,overwrites);
}

static void replay(Device& gpu,FILE* file) {
    auto trace=std::make_unique<GpuRows::Trace>();
    if(!trace->read(file)) throw std::runtime_error("invalid HXR1/HXR2 trace");
    auto cache=std::make_unique<GpuRows::BlitCache>();
    GpuRows::RowCheck check;
    HR(check.init(gpu.software));
    for(int batch=0;batch<3;++batch) {
        HR(check.submit(*trace));
        if(check.tableBytes!=(batch?0u:262144u) || check.tableUpdates!=(batch?0u:2u))
            throw std::runtime_error("unchanged table upload");
        if(check.submit(*trace)!=E_UNEXPECTED) throw std::runtime_error("busy check");
        const auto until=steady_clock::now()+seconds(5);
        HRESULT status;
        while((status=check.poll(*trace,&cache->rendered))==S_FALSE) {
            if(steady_clock::now()>until) throw std::runtime_error("row timeout");
            Sleep(1);
        }
        HR(status);
    }
    std::printf("async PASS batches=3 pixels=%u changed=%u input_bytes=%u\n",
                check.pixels,check.changed,check.bytes);
    cache->index(*trace);
    unsigned hits=0;
    auto stale=std::make_unique<GpuRows::Trace>(*trace);
    for(auto& r:trace->rows) {
        Pixel dst[GpuRows::Width], expected[GpuRows::Width];
        for(int j=0;j<r.n;++j) {
            dst[j]=r.before[j]^0xffff;
            expected[j]=r.src[j] && r.z<r.depth[j]?r.native[j]:dst[j];
        }
        auto draw=[&]{return cache->draw(*trace,trace->palette,trace->shades,dst,
                             r.src,r.n,r.z,r.depth,r.light,r.level);};
        if(!draw()) continue;
        ++hits;
        if(std::memcmp(dst,expected,r.n*2)) throw std::runtime_error("cached background mismatch");
        int j=0;
        while(j<r.n && (!r.src[j] || r.z>=r.depth[j])) ++j;
        if(j==r.n) throw std::runtime_error("empty cache hit");
        // A single new occluder must prevent the old opaque pixel being drawn.
        Pixel newDepth[GpuRows::Width];
        std::fill_n(newDepth,r.n,65535);
        newDepth[j]=32768;
        dst[j]^=0xffff;
        if(cache->draw(*trace,trace->palette,trace->shades,dst,r.src,r.n,32768,newDepth,r.light,r.level)
           || dst[j]==expected[j]) throw std::runtime_error("stale depth write");
        dst[j]^=0xffff;
        // A visible cache entry may use a different Z only if the mask matches.
        if(cache->draw(*trace,trace->palette,trace->shades,dst,r.src,r.n,32767,newDepth,r.light,r.level)) {
            for(int k=0;k<r.n;++k)
                if(r.src[k] && r.z>=r.depth[k]) throw std::runtime_error("hidden pixel revived");
        }
        int a=std::min(254,261*std::max(0,r.level)/2048)*256+r.light[j];
        int b=trace->shades[a]|r.src[j];
        auto miss=[&] {
            dst[j]^=0xffff;
            if(cache->draw(*trace,stale->palette,stale->shades,dst,r.src,r.n,r.z,r.depth,r.light,r.level)
               || dst[j]==expected[j]) throw std::runtime_error("stale cached pixels");
            dst[j]^=0xffff;
        };
        stale->palette[b]^=1; miss(); stale->palette[b]^=1;
        stale->shades[a]^=1; miss(); stale->shades[a]^=1;
    }
    if(!hits) throw std::runtime_error("no visible cache candidate");
    std::puts("GPU cached write and table invalidation PASS");
    constexpr int w=GpuRows::Width,h=GpuRows::Count;
    Scene scene({w,h,w,1},h,false,true);
    std::copy_n(trace->palette,65536,scene.palette.begin());
    std::copy_n(trace->shades,65536,scene.shades.begin());
    vector<Pixel> expected(w*h);
    size_t pixels=0, changed=0;
    for(int i=0;i<h;++i) {
        auto& r=trace->rows[i];
        scene.draws[i]={0,i,r.z,r.level};
        int start=i*w;
        pixels+=r.n;
        for(int j=0;j<r.n;++j) changed+=r.before[j]!=r.native[j];
        std::copy_n(r.before,r.n,scene.background.data()+start);
        std::copy_n(r.native,r.n,expected.data()+start);
        std::copy_n(r.depth,r.n,scene.depth.data()+start);
        std::copy_n(r.light,r.n,scene.light.data()+start);
        std::copy_n(r.src,r.n,scene.atlas.data()+start);
    }
    scene.bin();
    vector<Pixel> reference;
    scene.cpu(reference,false);
    verify(expected,reference);
    run(gpu,scene,0);
    std::printf("HXR%d rows=%d valid_pixels=%zu changed=%zu\n",trace->ordered()?2:1,h,pixels,changed);
    if(trace->ordered()) {
        replayOrdered(gpu,*trace,false);
        replayOrdered(gpu,*trace,true);
    }
    if(!changed) throw std::runtime_error("inconclusive: no changed pixels");
}

static void testRows(Device& gpu) {
    auto c=std::make_unique<GpuRows::Collector>();
    Pixel dst[256]{},depth[256]{},light[256]{},expected[256]{};
    uint8_t src[256]{};
    Pixel palette[]={0,123,456},shades[]={0};
    for(int i=0;i<256;++i) {
        depth[i]=Pixel(i%2);
        dst[i]=Pixel(i+1);
        src[i]=uint8_t(i%3);
        expected[i]=depth[i] && src[i] ? palette[src[i]] : dst[i];
    }
    auto append=[&](int n){return c->append(palette,shades,dst,src,n,0,depth,light,0,expected);};
    if(append(257) || !append(256)) throw std::runtime_error("span bounds");
    ++palette[1];
    if(append(2)) throw std::runtime_error("palette conflict");
    --palette[1];
    for(int i=1;i<GpuRows::Count;++i)
        if(!append(i%256+1)) throw std::runtime_error("capture");
    std::unique_ptr<FILE,decltype(&std::fclose)> f(std::tmpfile(),std::fclose);
    if(!f || !c->trace.write(f.get())) throw std::runtime_error("trace temporary file");
    std::rewind(f.get());
    std::printf("synthetic rows ");
    replay(gpu,f.get());
    // Reuse pixels, change a visible color and force a depth discontinuity.
    c->trace.magic=0x32525848;
    for(int i=0;i<GpuRows::Count;++i)
        c->trace.placement[i]={i<3?0:i*256,unsigned(i+1),0};
    auto& rows=c->trace.rows;
    rows[1].before[1]=expected[1];
    rows[1].src[1]=2;
    rows[1].native[1]=palette[2];
    rows[2].depth[0]=10;
    // An external write restores pixel 1. Earlier writes there must disappear.
    c->trace.placement[3].offset=0;
    rows[3].depth[0]=10;
    rows[3].src[1]=0;
    rows[3].native[1]=rows[3].before[1];
    std::rewind(f.get());
    if(!c->trace.write(f.get())) throw std::runtime_error("HXR2 write");
    std::rewind(f.get());
    replay(gpu,f.get());
    // Exercise visible palette changes, the last page, odd lengths, and the
    // fragmented fallback using a single persistent device and fresh inputs.
    GpuRows::RowCheck resident;
    HR(resident.init(gpu.software));
    auto mutate=[&](UINT bytes,UINT updates) {
        auto& t=c->trace;
        UINT readBytes=0;
        for(auto& r:t.rows) {
            readBytes+=4*((r.n+1)/2);
            for(int j=0;j<r.n;++j)
                r.native[j]=r.src[j] && r.z<r.depth[j] ?
                    t.palette[t.shades[r.light[j]]|r.src[j]] : r.before[j];
        }
        HR(resident.submit(t));
        if(resident.tableBytes!=bytes || resident.tableUpdates!=updates || resident.readBytes!=readBytes)
            throw std::runtime_error("resident transfer count mismatch");
        const auto until=steady_clock::now()+seconds(5);
        HRESULT pollResult;
        while((pollResult=resident.poll(t))==S_FALSE) {
            if(steady_clock::now()>until) throw std::runtime_error("resident timeout");
            Sleep(1);
        }
        HR(pollResult);
    };
    mutate(262144,2);
    c->trace.palette[1]=567;
    mutate(512,1);
    c->trace.shades[0]=0xff00;
    c->trace.palette[0xff01]=631;
    c->trace.palette[0xfe01]=816;
    mutate(1536,2);
    for(int i=0;i<17;++i) ++c->trace.palette[512*i];
    mutate(131072,1);
    mutate(0,0);
    std::puts("resident tables PASS");
    // A corrupt expected pixel must fail even if CPU/GPU input packing agrees.
    GpuRows::RowCheck negative;
    HR(negative.init(gpu.software));
    c->trace.rows[0].native[1]^=1;
    HR(negative.submit(c->trace));
    const auto deadline=steady_clock::now()+seconds(5);
    HRESULT status;
    while((status=negative.poll(c->trace))==S_FALSE) {
        if(steady_clock::now()>deadline) throw std::runtime_error("negative test timeout");
        Sleep(1);
    }
    if(status!=HRESULT_FROM_WIN32(ERROR_INVALID_DATA) || negative.badIndex!=1)
        throw std::runtime_error("corrupt reference accepted");
    c->trace.rows[0].light[0]=256;
    if(negative.submit(c->trace)!=E_INVALIDARG) throw std::runtime_error("invalid light accepted");
    if(c->trace.valid() || append(1)) throw std::runtime_error("invalid trace accepted");
}

int main(int argc,char** argv) try {
    bool warp=false;
    const char* path=nullptr;
    for(int i=1;i<argc;++i) {
        std::string_view arg(argv[i]);
        if(arg=="--warp" && !warp) warp=true;
        else if(arg=="--replay" && !path && i+1<argc) path=argv[++i];
        else throw std::runtime_error("usage: GpuBatch.exe [--warp] [--replay FILE]");
    }
    Device gpu(warp);
    if(path) {
        std::unique_ptr<FILE,decltype(&std::fclose)> file(std::fopen(path,"rb"),std::fclose);
        replay(gpu,file.get());
        return 0;
    }
    testRows(gpu);
    Scene edges({37,19,17,9},8);
    run(gpu,edges,0);
    std::fill(edges.atlas.begin(),edges.atlas.end(),0);
    run(gpu,edges,0);
    for(bool smooth:{true,false}) for(int count:{500,1200}) {
        std::printf("%s ",smooth?"gradient":"random");
        Scene scene({1920,1080,100,80},count,smooth);
        run(gpu,scene,warp?0:31);
    }
} catch(const std::exception& error) {
    std::fprintf(stderr,"%s\n",error.what());
    return 1;
}
