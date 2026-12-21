#include "MountedAsset.h"
#include "BuiltinAssets.h"
#include <fstream>

namespace {
std::vector<unsigned char> readBuiltin(std::uint32_t id,std::size_t limit) {
    std::ifstream file("Starfall.mix",std::ios::binary | std::ios::ate);
    const std::streamoff size=file.tellg();
    if(size<10) return {};
    file.seekg(0);
    auto read=[&](auto& value) { return bool(file.read(reinterpret_cast<char*>(&value),sizeof(value))); };
    std::uint32_t flags,total;
    std::uint16_t count;
    if(!read(flags) || flags!=0 || !read(count) || !read(total)) return {};
    const std::streamoff start=10+sizeof(Resources::Builtin::Entry)*count;
    if(start+total!=size) return {};
    for(unsigned i=0;i<count;++i) {
        Resources::Builtin::Entry entry;
        if(!read(entry) || entry.offset>total || entry.length>total-entry.offset) return {};
        if(entry.id!=id) continue;
        if(!entry.length || entry.length>limit) return {};
        std::vector<unsigned char> data(entry.length);
        if(!file.seekg(start+entry.offset).read(reinterpret_cast<char*>(data.data()),entry.length)) return {};
        return data;
    }
    return {};
}
}

std::vector<unsigned char> Resources::builtinBytes(int resource,std::size_t limit) {
    for(const auto& asset:Builtin::assets) {
        if(asset.id!=resource) continue;
        auto data=readBuiltin(Builtin::mixId(asset.name()),limit);
        if(data.empty()) {
            static const bool reported=[] {
                std::ofstream("Starfall.log",std::ios::app)<<"Starfall: missing or incomplete Starfall.mix; install it beside gamemd.exe.\n";
                return true;
            }();
        }
        return data;
    }
    return {};
}
