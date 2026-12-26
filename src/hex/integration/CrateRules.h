#pragma once

#include <algorithm>
#include <cstdlib>
#include <utility>
#include <vector>

namespace hex::runtime {

// YR isometric projection: screenX ~ (X-Y), screenY ~ (X+Y). Offsets with sy=dx+dy>0 are
// strictly below the anchor on screen. Order by |sx|=|dx-dy| first (base centerline), then sy.
inline std::vector<std::pair<int,int>> crateBelowOffsets(int range) {
    std::vector<std::pair<int,int>> out;
    for(int dy=-range;dy<=range;++dy) for(int dx=-range;dx<=range;++dx) {
        if(dx+dy<=0) continue;
        out.emplace_back(dx,dy);
    }
    std::sort(out.begin(),out.end(),[](const auto& a,const auto& b) {
        const int aSx=std::abs(a.first-a.second),bSx=std::abs(b.first-b.second);
        if(aSx!=bSx) return aSx<bSx;
        const int aSy=a.first+a.second,bSy=b.first+b.second;
        if(aSy!=bSy) return aSy<bSy;
        if(a.first!=b.first) return a.first<b.first;
        return a.second<b.second;
    });
    return out;
}

} // namespace hex::runtime
