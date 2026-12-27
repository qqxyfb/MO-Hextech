#pragma once
#include <cstdint>
#include <cstring>
#include <span>
#include <vector>
#include <stdexcept>

namespace model {
struct Voxel { float x,y,z; uint32_t material; };
using Bytes=std::span<const uint8_t>;

inline void require(bool ok) {
    if(!ok) throw std::runtime_error("invalid or unsupported VXL");
}
inline uint32_t read32(Bytes data,size_t offset) {
    require(offset<=data.size() && data.size()-offset>=4);
    uint32_t value;
    std::memcpy(&value,data.data()+offset,4);
    return value;
}

// VXL body offsets are relative to the section's span data. Retain the
// normal byte for a future lighting pass. No HVA animation in this viewer.
inline void section(std::vector<Voxel>& out,Bytes body,uint32_t starts,uint32_t ends,
                    uint32_t data,int w,int h,int d,unsigned part) {
    require(w>0 && h>0 && d>0 && w<=255 && h<=255 && d<=255 && part<3);
    size_t bytes=size_t(w*h)*4;
    require(data<=body.size() && bytes<=body.size() &&
            starts<=body.size()-bytes && ends<=body.size()-bytes);
    auto spans=body.subspan(data);
    for(int col=0;col<w*h;++col) {
        size_t i=read32(body,starts+4*col), last=read32(body,ends+4*col);
        if(i==UINT32_MAX && last==UINT32_MAX) continue;
        require(i<=last && last<spans.size());
        int z=0;
        while(i<=last) {
            require(last-i>=2);
            z+=spans[i++];
            unsigned len=spans[i++];
            require(len*2<=last-i && z+int(len)<=d);
            for(unsigned j=0;j<len;++j,++z) {
                unsigned index=spans[i++], normal=spans[i++];
                require(out.size()<1024*1024);
                out.push_back({col%w-(w-1)*.5f+(part==2?5.f:0.f),col/w-(h-1)*.5f,
                    z+(part==0?0.f:part==1?3.f:4.f),index|(normal<<8)|(part<<16)});
            }
            require(spans[i++]==len);
        }
    }
}

inline void load(std::vector<Voxel>& out,Bytes file,unsigned part) {
    require(file.size()>=802 && file.size()<=64*1024*1024 &&
            !std::memcmp(file.data(),"Voxel Animation",15) && read32(file,16)==1);
    unsigned count=read32(file,20),size=read32(file,28);
    require(count>0 && count<=256 && read32(file,24)==count);
    size_t base=802+count*28;
    require(base+count*92<=file.size() && size<=file.size()-base-count*92);
    for(unsigned j=0;j<count;++j) {
        auto tail=file.subspan(base+size+j*92,92);
        section(out,file.subspan(base,size),read32(tail,0),read32(tail,4),read32(tail,8),
                tail[88],tail[89],tail[90],part);
    }
}

// Build real span tables for an original three-part test vehicle.
inline void box(std::vector<Voxel>& out,int w,int h,int d,unsigned part) {
    unsigned n=w*h;
    std::vector<uint8_t> data(n*8);
    for(unsigned i=0;i<n;++i) {
        unsigned first=data.size()-8*n;
        data.insert(data.end(),{0,uint8_t(d)});
        for(int z=0;z<d;++z) data.insert(data.end(),{uint8_t(part+1),0});
        data.push_back(uint8_t(d));
        unsigned last=data.size()-8*n-1;
        std::memcpy(data.data()+4*i,&first,4);
        std::memcpy(data.data()+4*(n+i),&last,4);
    }
    constexpr size_t base=802+28;
    std::vector<uint8_t> file(base+data.size()+92);
    std::memcpy(file.data(),"Voxel Animation",15);
    auto put=[&](size_t pos,uint32_t v) { std::memcpy(file.data()+pos,&v,4); };
    put(16,1); put(20,1); put(24,1); put(28,data.size());
    std::memcpy(file.data()+base,data.data(),data.size());
    size_t tail=base+data.size();
    put(tail+4,4*n); put(tail+8,8*n);
    file[tail+88]=uint8_t(w); file[tail+89]=uint8_t(h); file[tail+90]=uint8_t(d);
    load(out,file,part);
}
}
