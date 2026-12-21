#include "MountedAsset.h"
#include <CCFileClass.h>
#include <MixFileClass.h>
#include <FileSystem.h>

bool Resources::validPackedGlyph(const std::vector<unsigned char>& bytes) {
    if(bytes.size()<sizeof(SHPFile)) return false;
    auto shape=reinterpret_cast<const SHPFile*>(bytes.data());
    if(shape->Type || shape->Width<=0 || shape->Height<=0 || shape->Frames<=0) return false;
    const size_t header=sizeof(SHPStruct)+shape->Frames*sizeof(SHPFrame);
    if(header>bytes.size()) return false;
    for(int i=0;i<shape->Frames;++i) {
        const auto& f=shape->GetFrameHeader(i);
        if(f.Left<0 || f.Top<0 || f.Width<=0 || f.Height<=0 ||
           f.Left+f.Width>shape->Width || f.Top+f.Height>shape->Height || (f.Flags&3)!=3 ||
           f.Offset<0 || static_cast<size_t>(f.Offset)<header) return false;
        size_t pos=f.Offset;
        for(int y=0;y<f.Height;++y) {
            if(pos+2>bytes.size()) return false;
            unsigned length=bytes[pos]+256u*bytes[pos+1];
            if(length<2 || length>bytes.size()-pos) return false;
            const size_t end=pos+length;
            pos+=2;
            int width=0;
            while(pos<end) {
                if(bytes[pos++]) ++width;
                else {
                    if(pos==end) return false;
                    width+=bytes[pos++];
                }
                if(width>f.Width) return false;
            }
        }
    }
    return true;
}

std::vector<unsigned char> Resources::mountedBytes(const std::string& name,std::size_t limit) {
    if(name.empty() || name.size()>=MAX_PATH || name.find_first_of("/\\:")!=std::string::npos) return {};
    void* cached=nullptr;
    MixFileClass* archive=nullptr;
    int offset=0,length=0;
    if(!MixFileClass::Offset(name.c_str(),cached,archive,offset,length) || length<=0 ||
       static_cast<std::size_t>(length)>limit) return {};
    if(cached) {
        const auto* first=static_cast<const unsigned char*>(cached);
        return {first,first+length};
    }
    CCFileClass file(name.c_str());
    if(!file.Open(FileAccessMode::Read) || file.GetFileSize()!=length) return {};
    std::vector<unsigned char> data(length);
    if(file.ReadBytes(data.data(),length)!=length) return {};
    return data;
}
