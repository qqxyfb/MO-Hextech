#include <algorithm>
#include "../../third_party/starfall/src/VoxelRuns.h"
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <random>
#include <vector>
#include "hex/world/FactsTracker.h"
#include "hex/integration/FrameTypeCache.h"
#include "hex/integration/SpatialIndex.h"
#include "perf/FrameTimes.h"
#include "perf/ViewTiming.h"

#define CHECK(expr) do { if (!(expr)) { std::fprintf(stderr,"FAIL line %d: %s\n",__LINE__,#expr); std::exit(1); } } while (0)

static void intervals() {
    FrameTimes t{};
    CHECK(t.percentile(99)==0);
    for (unsigned i=1;i<=100;++i) t.add(i*1000);
    CHECK(t.percentile(50)==50000 && t.percentile(95)==95000 && t.percentile(99)==99000);
    CHECK(t.over33==67 && t.over50==50 && t.over100==0);
    t.add(33001);
    CHECK(t.over33==68);
    t.add(50001);
    CHECK(t.over50==51);
    t.add(250001);
    t.add(700000);
    CHECK(t.percentile(99)==700000 && t.over100==2);
    CHECK(t.histogram[FrameTimes::Bins]==2);
    t.clear();
    t.add(16667);
    t.add(33334);
    CHECK(t.samples==2 && t.percentile(50)==16700 && t.longest==33334 && !t.over50);
    CHECK(t.histogram[FrameTimes::Bins]==0);
    std::puts("PASS interval thresholds, percentiles, overflow, reset");
}

static void viewTiming() {
    ViewTiming timing{};
    CHECK(timing.finish(ViewTiming::Gap,10)==0);
    timing.begin(ViewTiming::Map,20);
    CHECK(timing.finish(ViewTiming::Map,45)==25);
    CHECK(timing.finish(ViewTiming::Map,46)==0);
    timing.begin(ViewTiming::UI,50);
    CHECK(timing.finish(ViewTiming::Gap,70)==0);
    CHECK(timing.finish(ViewTiming::UI,80)==0);
    timing.begin(ViewTiming::Gap,0);
    CHECK(timing.finish(ViewTiming::Gap,90)==0);
    std::puts("PASS ViewTiming pairing and invalidation");
}

static void spatialCorrectness() {
    std::mt19937 rng(887);
    for (int mode = 0; mode < 6; ++mode) {
        std::vector<std::pair<int,int>> points{{0,0},{7,8},{8,7},{8,8},{511,511},{8,8}};
        if (mode != 0) for (int i = 0; i < 512; ++i)
            points.emplace_back(int(rng()%512), int(rng()%512));
        if (mode == 2) points.back() = {-1,5};
        if (mode == 3) std::fill(points.begin(), points.end(), std::make_pair(8,8));
        if (mode == 4) points.clear();
        hex::runtime::SpatialIndex grid(points.size(), mode==5?1:512, [&](size_t i){ return points[i]; });
        for (int q = 0; q < 256; ++q) {
            int x = int(rng()%512), y = int(rng()%512), r = int(rng()%36);
            if (q < 5) { x = y = q==0?0:q==1?511:q==2?8:q==3?-1:512; r = 3; }
            if (q == 5) r = 800;
            if (q == 6) { x = y = 8; r = 0; }
            for (size_t cap : {size_t(1), size_t(2), size_t(1000)}) {
                std::vector<size_t> expected, actual;
                auto match = [&](size_t i) {
                    int dx = points[i].first - x, dy = points[i].second - y;
                    return dx*dx + dy*dy <= r*r;
                };
                for (size_t i = 0; i < points.size() && expected.size() < cap; ++i)
                    if (match(i)) expected.push_back(i);
                grid.visit(x, y, r, [&](size_t i) {
                    if (match(i)) actual.push_back(i);
                    return actual.size() < cap;
                });
                CHECK(expected == actual);
            }
        }
    }
    std::puts("PASS spatial index ordered exact query equivalence");
}

static void typeCacheAndFacts() {
    int types[200]{}, builds = 0;
    for (int frame = 0; frame < 2; ++frame) {
        hex::runtime::FrameTypeCache cache(2);
        for (int pass = 0; pass < 3; ++pass) for (int i = 0; i < 200; ++i) for (int seat = 0; seat < 2; ++seat) {
            auto build = [&] {
                ++builds;
                hex::Stats stats;
                stats.speedFlat = frame*1000 + seat*200 + i;
                return hex::runtime::FrameTypeCache::Entry{hex::Category::Vehicle, stats};
            };
            auto local = cache.get(seat, &types[i], build);
            CHECK(local.stats.speedFlat == frame*1000 + seat*200 + i);
            local.stats.speedFlat = -1;
            CHECK(cache.get(seat, &types[i], build).stats.speedFlat >= 0);
        }
    }
    CHECK(builds == 800);
    std::puts("PASS FrameTypeCache per-frame and per-copy semantics");
}

static void benchmark(unsigned count) {
    using Clock = std::chrono::steady_clock;
    hex::WorldSnapshot snap;
    snap.houses.resize(5);
    for (auto& h : snap.houses) h.nodeTypes = {"NODE1","NODE2","NODE3"};
    for (unsigned i = 0; i < count; ++i) {
        hex::WorldObject o;
        o.uniqueId = i + 1;
        o.type = i % 4 ? "MTNK" : "GAPOWR";
        o.owner = i % 5;
        o.kind = i % 4 ? hex::ObjectKind::Vehicle : hex::ObjectKind::Building;
        o.maxHealth = 250;
        o.x = i % 150;
        o.y = i / 150;
        snap.objects.push_back(o);
    }
    std::mt19937 rng(887);
    std::shuffle(snap.objects.begin(), snap.objects.end(), rng);
    hex::FactsTracker tracker;
    std::vector<double> times;
    for (int i = -40; i < 400; ++i) {
        auto start = Clock::now();
        auto result = tracker.step(snap);
        auto end = Clock::now();
        CHECK(result.facts.size() == 5 && result.notes.empty());
        if (i >= 0) times.push_back(std::chrono::duration<double,std::milli>(end - start).count());
    }
    std::sort(times.begin(), times.end());
    std::printf("FactsTracker n=%u p50=%.3f p95=%.3f ms\n", count, times[199], times[379]);
}

static void voxelRuns() {
    std::mt19937 rng(12345);
    for(int i=0;i<10000;++i) {
        int n=1+rng()%510, z=i%4==0?127:i%4==1?65407:127+rng()%65281;
        uint8_t colors[256],encoded[1024]{},idx[512],ref[512];
        int8_t bias[512];
        uint16_t depth[512],image[512],expected[512];
        for(auto& c:colors) c=uint8_t(rng());
        int pos=2;
        uint16_t mask=i&1?0x7bef:0x3def;
        for(int x=0;x<n;) {
            bool gap=rng()%((i%7)*8+2)==0;
            int count=gap?1+int(rng()%80):1;
            uint8_t value=uint8_t(1+rng()%255);
            if(gap) {encoded[pos++]=0;encoded[pos++]=uint8_t(count);}
            else encoded[pos++]=value;
            for(int j=0;j<count && x<n;++j,++x) {
                idx[x]=uint8_t(rng());
                ref[x]=gap?idx[x]:colors[value];
                bias[x]=int8_t(rng());
                depth[x]=uint16_t(x%4?rng():z-bias[x]);
                image[x]=uint16_t(rng());
                expected[x]=!gap && z-bias[x]<depth[x]?uint16_t((image[x]>>1)&mask):image[x];
            }
        }
        encoded[0]=uint8_t(pos);encoded[1]=uint8_t(pos>>8);
        uint8_t trialIndex[512];
        uint16_t trialImage[512];
        std::memcpy(trialIndex,idx,n);
        std::memcpy(trialImage,image,2*n);
        VoxelRuns::compose<false,true>(trialIndex,encoded+2,n,colors,z,nullptr,nullptr,0);
        VoxelRuns::compose<true,true>(reinterpret_cast<uint8_t*>(trialImage),encoded+2,n,nullptr,z,depth,bias,mask);
        CHECK(!std::memcmp(trialIndex,ref,n) && !std::memcmp(trialImage,expected,2*n));
        VoxelRuns::compose<false,false>(idx,encoded+2,n,colors,z,nullptr,nullptr,0);
        VoxelRuns::compose<true,false>(reinterpret_cast<uint8_t*>(image),encoded+2,n,nullptr,z,depth,bias,mask);
        CHECK(!std::memcmp(idx,ref,n) && !std::memcmp(image,expected,2*n));
    }
    std::puts("PASS 10000 cached VXL indexed/shadow rows (original and spans)");
}

int main() {
    voxelRuns();
    intervals();
    viewTiming();
    spatialCorrectness();
    typeCacheAndFacts();
    for (unsigned n : {250u, 500u, 1000u, 2000u, 4000u}) benchmark(n);
    std::puts("ALL frame perf tests PASS");
    return 0;
}
