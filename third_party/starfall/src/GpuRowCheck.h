#pragma once
// Shared by optional runtime rendering, diagnostic builds and replay tests.
// Never accesses engine memory or writes to a game surface.
#include "GpuRows.h"
#include <memory>
#include <d3d11.h>
#include <d3dcompiler.h>
#include <wrl/client.h>


namespace GpuRows {
using Microsoft::WRL::ComPtr;
struct Rendered { P pixels[Count][Width]; };
class RowCheck {
    // Keep the runtime loadable on systems without a compatible D3D stack.
    struct Library {
        HMODULE handle=nullptr;
        ~Library() { if(handle) FreeLibrary(handle); }
        FARPROC load(const wchar_t* name,const char* entry) {
            if(!handle) handle=LoadLibraryExW(name,nullptr,LOAD_LIBRARY_SEARCH_SYSTEM32);
            return handle?GetProcAddress(handle,entry):nullptr;
        }
    } runtime,compiler; // released after all COM references
    static_assert(Width==256 && Count==512);
    static constexpr UINT MaxWords=Count*(5+2*Width);
    static constexpr UINT OutputBytes=Count*Width*2;
    static constexpr UINT TableSize=65536;
    struct Tables { P values[2][TableSize]; };
    std::unique_ptr<Tables> cached;
    bool cold=true;
    ComPtr<ID3D11Buffer> tables[2];
    ComPtr<ID3D11ShaderResourceView> views[2];
    ComPtr<ID3D11Device> device;
    ComPtr<ID3D11DeviceContext> context;
    ComPtr<ID3D11ComputeShader> shader;
    ComPtr<ID3D11Buffer> input,output,staging;
    ComPtr<ID3D11ShaderResourceView> srv;
    ComPtr<ID3D11UnorderedAccessView> uav;
    bool busy=false;

    // Merge consecutive dirty pages and bound API calls on fragmented updates.
    void updateTable(UINT slot,const P* src) {
        constexpr UINT page=256, maxRanges=16;
        auto* prev=cached->values[slot];
        D3D11_BOX ranges[maxRanges]{};
        UINT count=0;
        for(UINT i=0;!cold && i<TableSize;i+=page) {
            if(!std::memcmp(prev+i,src+i,page*2)) continue;
            if(count && ranges[count-1].right==2*i) {
                ranges[count-1].right+=2*page;
            } else if(count==maxRanges) {
                ++count;
                break;
            } else ranges[count++]={2*i,0,0,2*(i+page),1,1};
        }
        if(cold || count>maxRanges) {
            ranges[0]={0,0,0,TableSize*2,1,1};
            count=1;
        }
        for(UINT i=0;i<count;++i) {
            auto& box=ranges[i];
            const UINT first=box.left/2, size=box.right-box.left;
            context->UpdateSubresource(tables[slot].Get(),0,&box,src+first,0,0);
            std::memcpy(prev+first,src+first,size);
            tableBytes+=size;
        }
        tableUpdates+=count;
    }
    static constexpr char source[]=R"(
Buffer<uint> data : register(t0);
Buffer<uint> shades : register(t1);
Buffer<uint> palette : register(t2);
RWBuffer<uint> colors : register(u0);
uint draw(uint h,uint x) {
    uint at=data[h+3]+2*x;
    uint a=data[at], b=data[at+1], src=b&255;
    if(src==0 || asint(data[h+1])>=int(a>>16)) return a&65535;
    int level=min(254,(261*max(0,asint(data[h+2])))>>11);
    return palette[shades[256*level+(b>>8)]|src];
}
[numthreads(64,1,1)]
void main(uint3 id:SV_DispatchThreadID) {
    uint h=5*id.y, x=2*id.x;
    if(x>=data[h]) return;
    uint pair=draw(h,x);
    if(x+1<data[h]) pair|=draw(h,x+1)<<16;
    colors[data[h+4]+id.x]=pair;
}
)";
public:
    UINT pixels=0,changed=0,bytes=0,badIndex=0;
    UINT tableBytes=0,tableUpdates=0,readBytes=0;
    HRESULT init(bool warp=false) {
        if(device) return E_UNEXPECTED;
        D3D_FEATURE_LEVEL level=D3D_FEATURE_LEVEL_11_0;
        const auto createDevice=reinterpret_cast<decltype(&D3D11CreateDevice)>(
            runtime.load(L"d3d11.dll","D3D11CreateDevice"));
        const auto compileShader=reinterpret_cast<decltype(&D3DCompile)>(
            compiler.load(L"d3dcompiler_47.dll","D3DCompile"));
        if(!createDevice || !compileShader) return HRESULT_FROM_WIN32(ERROR_MOD_NOT_FOUND);
        HRESULT hr=createDevice(nullptr,warp?D3D_DRIVER_TYPE_WARP:D3D_DRIVER_TYPE_HARDWARE,
            nullptr,0,&level,1,D3D11_SDK_VERSION,&device,nullptr,&context);
        if(FAILED(hr)) return hr;
        ComPtr<ID3DBlob> code;
        hr=compileShader(source,sizeof(source)-1,nullptr,nullptr,nullptr,"main","cs_5_0",
                      D3DCOMPILE_OPTIMIZATION_LEVEL3,0,&code,nullptr);
        if(FAILED(hr)) return hr;
        hr=device->CreateComputeShader(code->GetBufferPointer(),code->GetBufferSize(),nullptr,&shader);
        if(FAILED(hr)) return hr;
        D3D11_BUFFER_DESC d{};
        d.ByteWidth=MaxWords*4;
        d.BindFlags=D3D11_BIND_SHADER_RESOURCE;
        d.Usage=D3D11_USAGE_DYNAMIC;
        d.CPUAccessFlags=D3D11_CPU_ACCESS_WRITE;
        if(FAILED(hr=device->CreateBuffer(&d,nullptr,&input))) return hr;
        D3D11_SHADER_RESOURCE_VIEW_DESC s{};
        s.Format=DXGI_FORMAT_R32_UINT;
        s.ViewDimension=D3D11_SRV_DIMENSION_BUFFER;
        s.Buffer.NumElements=MaxWords;
        if(FAILED(hr=device->CreateShaderResourceView(input.Get(),&s,&srv))) return hr;
        cached.reset(new(std::nothrow) Tables);
        if(!cached) return E_OUTOFMEMORY;
        d.ByteWidth=TableSize*2;
        d.Usage=D3D11_USAGE_DEFAULT;
        d.CPUAccessFlags=0;
        s.Format=DXGI_FORMAT_R16_UINT;
        s.Buffer.NumElements=TableSize;
        for(UINT i=0;i<2;++i) {
            if(FAILED(hr=device->CreateBuffer(&d,nullptr,&tables[i]))) return hr;
            if(FAILED(hr=device->CreateShaderResourceView(tables[i].Get(),&s,&views[i]))) return hr;
        }
        d.ByteWidth=OutputBytes;
        d.BindFlags=D3D11_BIND_UNORDERED_ACCESS;
        d.Usage=D3D11_USAGE_DEFAULT;
        d.CPUAccessFlags=0;
        if(FAILED(hr=device->CreateBuffer(&d,nullptr,&output))) return hr;
        D3D11_UNORDERED_ACCESS_VIEW_DESC u{};
        u.Format=DXGI_FORMAT_R32_UINT;
        u.ViewDimension=D3D11_UAV_DIMENSION_BUFFER;
        u.Buffer.NumElements=OutputBytes/4;
        if(FAILED(hr=device->CreateUnorderedAccessView(output.Get(),&u,&uav))) return hr;
        d.BindFlags=0;
        d.Usage=D3D11_USAGE_STAGING;
        d.CPUAccessFlags=D3D11_CPU_ACCESS_READ;
        return device->CreateBuffer(&d,nullptr,&staging);
    }

    HRESULT submit(const Trace& t) {
        if(busy || !staging) return E_UNEXPECTED;
        if(!t.valid()) return E_INVALIDARG;
        D3D11_MAPPED_SUBRESOURCE m{};
        HRESULT hr=context->Map(input.Get(),0,D3D11_MAP_WRITE_DISCARD,0,&m);
        if(FAILED(hr)) return hr;
        auto* words=static_cast<UINT*>(m.pData);
        UINT pos=5*Count;
        readBytes=tableBytes=tableUpdates=0;
        pixels=changed=badIndex=0;
        for(int i=0;i<Count;++i) {
            const auto& r=t.rows[i];
            UINT h=5*i;
            words[h]=r.n; words[h+1]=UINT(r.z); words[h+2]=UINT(r.level); words[h+3]=pos;
            words[h+4]=readBytes/4;
            readBytes+=4*((r.n+1)/2);
            pixels+=r.n;
            for(int j=0;j<r.n;++j) {
                words[pos++]=UINT(r.before[j])|(UINT(r.depth[j])<<16);
                words[pos++]=UINT(r.src[j])|(UINT(r.light[j])<<8);
            }
        }
        context->Unmap(input.Get(),0);
        updateTable(0,t.shades);
        updateTable(1,t.palette);
        cold=false;
        bytes=pos*4+tableBytes;
        context->CSSetShader(shader.Get(),nullptr,0);
        ID3D11ShaderResourceView* inputs[]={srv.Get(),views[0].Get(),views[1].Get()};
        context->CSSetShaderResources(0,3,inputs);
        context->CSSetUnorderedAccessViews(0,1,uav.GetAddressOf(),nullptr);
        context->Dispatch(Width/128,Count,1);
        D3D11_BOX box{0,0,0,readBytes,1,1};
        context->CopySubresourceRegion(staging.Get(),0,0,0,0,output.Get(),0,&box);
        context->Flush();
        busy=true;
        return S_OK;
    }

    // Caller retains the same immutable trace until completion. S_FALSE means
    // retry on a subsequent frame. No spinning or synchronous readback.
    HRESULT poll(const Trace& t,Rendered* rendered=nullptr) {
        if(!busy || !t.valid()) return E_UNEXPECTED;
        D3D11_MAPPED_SUBRESOURCE m{};
        HRESULT hr=context->Map(staging.Get(),0,D3D11_MAP_READ,D3D11_MAP_FLAG_DO_NOT_WAIT,&m);
        if(hr==DXGI_ERROR_WAS_STILL_DRAWING) return S_FALSE;
        busy=false;
        if(FAILED(hr)) return hr;
        auto* colors=static_cast<const P*>(m.pData);
        for(int i=0;i<Count && SUCCEEDED(hr);++i) {
            const auto& r=t.rows[i];
            for(int j=0;j<r.n;++j) {
                if(colors[j]!=r.native[j]) {
                    badIndex=i*Width+j;
                    hr=HRESULT_FROM_WIN32(ERROR_INVALID_DATA);
                    break;
                }
                changed+=r.native[j]!=r.before[j];
            }
            if(rendered && SUCCEEDED(hr)) std::memcpy(rendered->pixels[i],colors,r.n*2);
            colors+=(r.n+1)&~1;
        }
        context->Unmap(staging.Get(),0);
        return hr;
    }
};
}
