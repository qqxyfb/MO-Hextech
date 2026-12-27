#pragma once
#include <algorithm>
#include <cstddef>
#include <vector>

namespace hex::runtime {
// A short-lived broad phase. Callback returns false to stop, e.g. at an aura cap.
// No game pointers are stored. The candidate scratch space belongs to one query.
class SpatialIndex {
    static constexpr int Width=512, Tile=8, Side=Width/Tile;
    using Index=std::size_t;
    Index size_;
    struct Bucket { Index first, count; };
    std::vector<Bucket> buckets_;
    std::vector<Index> next_, candidates_;

    static bool inside(int x,int y) {
        return x>=0 && x<Width && y>=0 && y<Width;
    }
public:
    template<class Position>
    SpatialIndex(Index count,Index queries,Position position):size_(count) {
        if (count<16 || queries<4) return;
        buckets_.assign(Side*Side,Bucket{count,0});
        next_.resize(count);
        for (Index i=0;i<count;++i) {
            const auto [x,y]=position(i);
            if (!inside(x,y)) {
                buckets_.clear();
                return;
            }
            auto& bucket=buckets_[(y/Tile)*Side+x/Tile];
            next_[i]=bucket.first;
            bucket.first=i;
            ++bucket.count;
        }
    }

    template<class Visit>
    void visit(int x,int y,int radius,Visit fn) {
        auto scan=[&] {
            for(Index i=0;i<size_;++i) if(!fn(i)) break;
        };
        if(buckets_.empty() || !inside(x,y) || radius<0 || radius>=Width) return scan();
        const int left=std::max(0,x-radius)/Tile, right=std::min(Width-1,x+radius)/Tile;
        const int top=std::max(0,y-radius)/Tile, bottom=std::min(Width-1,y+radius)/Tile;
        if(Index((right-left+1)*(bottom-top+1))>=size_) return scan();
        // Decide before following any list. A dense aura can hit its cap
        // after the very first source in the original order.
        Index total=0;
        for(int row=top;row<=bottom;++row) for(int col=left;col<=right;++col) {
            total+=buckets_[row*Side+col].count;
            if(total>size_/4) return scan();
        }
        if(!total) return;
        candidates_.clear();
        for(int row=top;row<=bottom;++row) for(int col=left;col<=right;++col)
            for(Index i=buckets_[row*Side+col].first;i!=size_;i=next_[i])
                candidates_.push_back(i);
        std::sort(candidates_.begin(),candidates_.end());
        for(auto i:candidates_) if(!fn(i)) break;
    }
};
}
