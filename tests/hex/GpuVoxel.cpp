#include "VoxelModel.h"
#include <d3d11.h>
#include <d3dcompiler.h>
#include <wrl/client.h>
#include <cstdio>
#include <cmath>
#include <fstream>
#include <string>

using Microsoft::WRL::ComPtr;
using std::vector;
using View=ComPtr<ID3D11ShaderResourceView>;
using Texture=ComPtr<ID3D11Texture2D>;
struct Unit { float x,y,hull,turret,recoil,pad[3]; };
struct Color { float r,g,b,a; };
static_assert(sizeof(Unit)==32 && sizeof(model::Voxel)==16);
constexpr UINT W=1280,H=720;

void check(HRESULT hr) {
    if(FAILED(hr)) { std::fprintf(stderr,"HRESULT %08lx\n",hr); throw std::runtime_error("D3D11 failure"); }
}
ComPtr<ID3DBlob> shader(const char* name,const char* target) {
    ComPtr<ID3DBlob> code,errors;
    HRESULT hr=D3DCompileFromFile(L"tests/hex/GpuVoxel.hlsl",nullptr,nullptr,name,target,
                                  D3DCOMPILE_OPTIMIZATION_LEVEL3,0,&code,&errors);
    if(errors) std::fprintf(stderr,"%s",static_cast<char*>(errors->GetBufferPointer()));
    check(hr);
    return code;
}

int main(int argc,char** argv) try {
    bool warp=false,preview=false;
    int count=500;
    vector<model::Voxel> modelData;
    for(int i=1;i<argc;++i) {
        std::string arg=argv[i];
        if(arg=="--warp") warp=true;
        else if(arg=="--preview") preview=true;
        else if(arg=="--large") count=1200;
        else if(arg=="--vxl" && i+3<argc && modelData.empty()) {
            for(int part=0;part<3;++part) {
                std::ifstream f(argv[++i],std::ios::binary|std::ios::ate);
                auto size=f.tellg();
                model::require(size>0 && size<=64*1024*1024);
                vector<uint8_t> bytes(static_cast<size_t>(size));
                model::require(bool(f.seekg(0).read(reinterpret_cast<char*>(bytes.data()),bytes.size())));
                model::load(modelData,bytes,part);
            }
            model::require(!modelData.empty());
        } else throw std::runtime_error("usage: [--warp] [--large] [--preview] [--vxl hull turret barrel]");
    }
    bool fixture=modelData.empty();
    if(fixture) {
        model::box(modelData,10,6,3,0);
        model::box(modelData,5,4,2,1);
        model::box(modelData,6,1,1,2);
        model::require(modelData.size()==226);
        try { model::section(modelData,vector<uint8_t>(10),0,4,8,1,1,1,0); return 2; }
        catch(const std::runtime_error&) {}
    }
    if(modelData.size()*uint64_t(count)>16000000) throw std::runtime_error("scene exceeds dispatch budget");

    HWND window=CreateWindowW(L"STATIC",L"HEX GPU voxel test",WS_OVERLAPPEDWINDOW,
        CW_USEDEFAULT,CW_USEDEFAULT,W,H,nullptr,nullptr,GetModuleHandleW(nullptr),nullptr);
    if(!window) throw std::runtime_error("window creation failed");
    DXGI_SWAP_CHAIN_DESC swap{};
    swap.BufferDesc.Width=W; swap.BufferDesc.Height=H;
    swap.BufferDesc.Format=DXGI_FORMAT_R8G8B8A8_UNORM;
    swap.BufferUsage=DXGI_USAGE_RENDER_TARGET_OUTPUT;
    swap.SampleDesc.Count=1; swap.BufferCount=2; swap.Windowed=TRUE; swap.OutputWindow=window;
    ComPtr<IDXGISwapChain> chain;
    ComPtr<ID3D11Device> dev;
    ComPtr<ID3D11DeviceContext> ctx;
    D3D_FEATURE_LEVEL level=D3D_FEATURE_LEVEL_11_0;
    check(D3D11CreateDeviceAndSwapChain(nullptr,warp?D3D_DRIVER_TYPE_WARP:D3D_DRIVER_TYPE_HARDWARE,
        nullptr,0,&level,1,D3D11_SDK_VERSION,&swap,&chain,&dev,nullptr,&ctx));
    Texture back;
    check(chain->GetBuffer(0,IID_PPV_ARGS(&back)));
    ComPtr<ID3D11RenderTargetView> target;
    check(dev->CreateRenderTargetView(back.Get(),nullptr,&target));
    auto cs=shader("project","cs_5_0"),vs=shader("fullscreenVS","vs_5_0"),ps=shader("compose","ps_5_0");
    ComPtr<ID3D11ComputeShader> project;
    ComPtr<ID3D11VertexShader> fullscreenVS;
    ComPtr<ID3D11PixelShader> compose;
    check(dev->CreateComputeShader(cs->GetBufferPointer(),cs->GetBufferSize(),nullptr,&project));
    check(dev->CreateVertexShader(vs->GetBufferPointer(),vs->GetBufferSize(),nullptr,&fullscreenVS));
    check(dev->CreatePixelShader(ps->GetBufferPointer(),ps->GetBufferSize(),nullptr,&compose));

    auto buffer=[&](const auto& input,View& view) {
        D3D11_BUFFER_DESC d{};
        d.StructureByteStride=sizeof(input[0]); d.ByteWidth=d.StructureByteStride*input.size();
        d.BindFlags=D3D11_BIND_SHADER_RESOURCE; d.MiscFlags=D3D11_RESOURCE_MISC_BUFFER_STRUCTURED;
        D3D11_SUBRESOURCE_DATA init{input.data()};
        ComPtr<ID3D11Buffer> resource;
        check(dev->CreateBuffer(&d,&init,&resource));
        check(dev->CreateShaderResourceView(resource.Get(),nullptr,&view));
        return resource;
    };
    vector<Unit> instances(count);
    vector<Color> colors(256);
    for(unsigned i=0;i<256;++i) colors[i]={i/255.f,.4f,.6f,1};
    colors[1]={1,0,0,1}; colors[2]={0,1,0,1}; colors[3]={0,0,1,1};
    colors[4]={.8f,.8f,.8f,1}; colors[5]={1,1,0,1};
    View vox,units,palette,terrain,vehicle,shadow;
    buffer(modelData,vox); buffer(colors,palette);
    auto dynamicUnits=buffer(instances,units);
    vector<UINT> ground(W*H,(30000u<<16)|4u);
    for(UINT y=0;y<H;++y) for(UINT x=600;x<640;++x) ground[y*W+x]=(60000u<<16)|5u;
    D3D11_TEXTURE2D_DESC d{};
    d.Width=W; d.Height=H; d.MipLevels=d.ArraySize=d.SampleDesc.Count=1;
    d.Format=DXGI_FORMAT_R32_UINT; d.BindFlags=D3D11_BIND_SHADER_RESOURCE;
    d.Usage=D3D11_USAGE_IMMUTABLE;
    Texture base;
    D3D11_SUBRESOURCE_DATA init{ground.data(),W*4};
    check(dev->CreateTexture2D(&d,&init,&base));
    check(dev->CreateShaderResourceView(base.Get(),nullptr,&terrain));
    d.Usage=D3D11_USAGE_DEFAULT; d.BindFlags|=D3D11_BIND_UNORDERED_ACCESS;
    auto layer=[&](View& view) {
        Texture t;
        ComPtr<ID3D11UnorderedAccessView> uav;
        check(dev->CreateTexture2D(&d,nullptr,&t));
        check(dev->CreateShaderResourceView(t.Get(),nullptr,&view));
        check(dev->CreateUnorderedAccessView(t.Get(),nullptr,&uav));
        return uav;
    };
    auto body=layer(vehicle),shade=layer(shadow);

    D3D11_VIEWPORT vp{0,0,float(W),float(H),0,1};
    ctx->RSSetViewports(1,&vp);
    ctx->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    ctx->CSSetShader(project.Get(),nullptr,0);
    ctx->VSSetShader(fullscreenVS.Get(),nullptr,0);
    ctx->PSSetShader(compose.Get(),nullptr,0);
    ID3D11ShaderResourceView* input[]={vox.Get(),units.Get()};
    ctx->CSSetShaderResources(0,2,input);
    auto draw=[&](int frame) {
        int cols=count==500?25:40;
        for(int i=0;i<count;++i) {
            float angle=i*.14f+frame*.02f;
            instances[i]={(i%cols+.5f)*W/cols,(i/cols+.5f)*H/(count/cols),
                          angle,-angle*.65f,1+std::sin(angle),{}};
        }
        ctx->UpdateSubresource(dynamicUnits.Get(),0,nullptr,instances.data(),0,0);
        ID3D11ShaderResourceView* empty[4]{};
        ctx->PSSetShaderResources(2,4,empty);
        UINT zero[4]{};
        ctx->ClearUnorderedAccessViewUint(body.Get(),zero);
        ctx->ClearUnorderedAccessViewUint(shade.Get(),zero);
        ID3D11UnorderedAccessView* output[]={body.Get(),shade.Get()},*none[2]{};
        ctx->CSSetUnorderedAccessViews(0,2,output,nullptr);
        ctx->Dispatch((modelData.size()+63)/64,count,1);
        ctx->CSSetUnorderedAccessViews(0,2,none,nullptr);
        ID3D11ShaderResourceView* layers[]={terrain.Get(),vehicle.Get(),shadow.Get(),palette.Get()};
        ctx->PSSetShaderResources(2,4,layers);
        ctx->OMSetRenderTargets(1,target.GetAddressOf(),nullptr);
        ctx->Draw(3,0);
        ctx->OMSetRenderTargets(0,nullptr,nullptr);
    };
    if(fixture) {
        draw(0);
        Texture read;
        back->GetDesc(&d);
        d.Usage=D3D11_USAGE_STAGING; d.BindFlags=d.MiscFlags=0; d.CPUAccessFlags=D3D11_CPU_ACCESS_READ;
        check(dev->CreateTexture2D(&d,nullptr,&read));
        ctx->CopyResource(read.Get(),back.Get());
        D3D11_MAPPED_SUBRESOURCE map{};
        check(ctx->Map(read.Get(),0,D3D11_MAP_READ,0,&map));
        int hits[4]{},bad=0;
        uint32_t hash=2166136261u;
        for(UINT y=0;y<H;++y) {
            auto row=reinterpret_cast<UINT*>(static_cast<uint8_t*>(map.pData)+y*map.RowPitch);
            for(UINT x=0;x<W;++x) {
                UINT c=row[x]&0xffffff;
                hash=(hash^c)*16777619u;
                if(x>=600 && x<640) { bad+=c!=0xffff; continue; }
                switch(c) {
                    case 0xff: ++hits[0]; break;
                    case 0xff00: ++hits[1]; break;
                    case 0xff0000: ++hits[2]; break;
                    case 0x666666: ++hits[3]; break;
                    case 0xcccccc: break;
                    default: ++bad;
                }
            }
        }
        ctx->Unmap(read.Get(),0);
        std::printf("hull=%d turret=%d barrel=%d shadow=%d bad=%d hash=%08x\n",hits[0],hits[1],hits[2],hits[3],bad,hash);
        if(bad || !hits[0] || !hits[1] || !hits[2] || !hits[3]) return 3;
    }
    if(preview) ShowWindow(window,SW_SHOW);
    int frames=preview?300:warp?5:120,visible=0;
    for(int frame=0;frame<frames;++frame) {
        MSG msg;
        while(PeekMessage(&msg,nullptr,0,0,PM_REMOVE)) DispatchMessage(&msg);
        if(!IsWindow(window)) return 4;
        draw(frame);
        HRESULT hr=chain->Present(preview?1:0,0);
        check(hr);
        visible+=hr==S_OK;
    }
    if(visible!=frames) throw std::runtime_error("not every Present returned S_OK");
    std::printf("PASS driver=%s units=%d voxels=%zu presentCalls=%d S_OK=%d loopReadbacks=0\n",
        warp?"WARP":"hardware",count,modelData.size(),frames,visible);
    DestroyWindow(window);
    return 0;
} catch(const std::exception& e) {
    std::fprintf(stderr,"%s\n",e.what());
    return 1;
}
