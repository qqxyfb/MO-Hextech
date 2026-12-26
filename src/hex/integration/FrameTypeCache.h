#pragma once
#include "hex/core/CardSession.h"
#include <unordered_map>
#include <vector>

namespace hex::runtime {
// Native types are stable for the duration of a single attribute pass.
// Addresses are used only for lookup; callers retain the native traversal order.
class FrameTypeCache {
public:
    struct Entry { Category category; Stats stats; };
    explicit FrameTypeCache(std::size_t seats):bySeat_(seats) {}

    template<class Build>
    const Entry& get(std::size_t seat,const void* type,Build build) {
        auto& row=bySeat_[seat];
        if(row.last && row.type==type) return *row.last;
        auto it=row.types.find(type);
        if(it==row.types.end()) it=row.types.emplace(type,build()).first;
        row.type=type;
        row.last=&it->second;
        return *row.last;
    }
    FrameTypeCache(const FrameTypeCache&)=delete;
    FrameTypeCache& operator=(const FrameTypeCache&)=delete;
private:
    struct Row {
        std::unordered_map<const void*,Entry> types;
        const void* type=nullptr;
        const Entry* last=nullptr;
    };
    std::vector<Row> bySeat_;
};
}
