// Included at global scope at the end of HexRuntime.cpp under HEX_TEST_INPUT.
#include "GpuRows.h"
#ifdef HEX_GPU_DIAGNOSTIC
#include "GpuRowCheck.h"
#endif
#include <memory>
#include <InfantryTypeClass.h>
#include <AircraftTypeClass.h>
#include <ObjectTypeClass.h>
#include <TacticalClass.h>
#include <emmintrin.h>
#include <intrin.h>
#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <map>
#include <set>
#include <sstream>
#include <string>
#include <unordered_set>
#include <vector>

namespace hex::benchdetail {
inline uint16_t readU16(const void* p) { uint16_t v; std::memcpy(&v, p, 2); return v; }
inline void writeU16(void* p, uint16_t v) { std::memcpy(p, &v, 2); }
inline uint32_t readU32(const void* p) { uint32_t v; std::memcpy(&v, p, 4); return v; }
inline uint32_t readU32Addr(uintptr_t a) { return readU32(reinterpret_cast<const void*>(a)); }
inline void writeU32(void* p, uint32_t v) { std::memcpy(&v, p, 4); }

inline bool noWrapSpanOk(uintptr_t p, uintptr_t tail, int n) {
    if (n <= 0 || n > 65536 || p > tail) return false;
    return (tail - p) >= static_cast<uintptr_t>(n) * 2u;
}

} // namespace hex::benchdetail

namespace HexRuntime {
namespace bench {
namespace {

struct StageStat {
    unsigned depth = 0;
    unsigned maxDepth = 0;
    unsigned calls = 0;
    long long enterQpc = 0;
    long long totalQpc = 0;
};

enum ProbeIdx { P_Vxl = 0, P_Obj, P_Blit, P_Shad, P_Shp, P_Count };

bool s_isolated = false;
bool s_inited = false;
bool s_benchActive = false;
bool s_probeActive = false;

long long s_qpcFreq = 0;
unsigned long long s_probeStartMs = 0;
long long s_probeStartQpc = 0;
StageStat s_stages[P_Count];
long long s_vxlSegLast = 0;
long long s_vxlSegTicks[6]{};
struct VoxelTiming {
    long long start=0, elapsed=0;
    unsigned calls=0;
    void begin() { start=qpcNowImpl(); }
    void finish() {
        if(start) { elapsed+=qpcNowImpl()-start; ++calls; start=0; }
    }
    void clear() { elapsed=0; calls=0; }
    static long long qpcNowImpl() { LARGE_INTEGER v{}; QueryPerformanceCounter(&v); return v.QuadPart; }
};
VoxelTiming s_hitTime,s_projectTime,s_cacheCopy;
std::map<unsigned,unsigned> s_cacheVtables;
long long s_presentT0 = 0, s_presentQpc = 0, s_uiQpc = 0;
unsigned s_presentN = 0;
unsigned s_unbalanced = 0;
unsigned s_objBucketCalls[3]{};
long long s_objBucketTicks[3]{};
unsigned s_objOuterBucket = 0;
std::map<unsigned, unsigned> s_otherObjCallers;
std::map<uint32_t, unsigned> s_blitVtables;
std::map<unsigned, unsigned> s_blitCallers;

inline long long qpcNow() {
    LARGE_INTEGER t{};
    QueryPerformanceCounter(&t);
    return t.QuadPart;
}

void writeBenchLine(const std::string& line) {
    static std::FILE* f = std::fopen("HEXCore.log", "a");
    if (!f) return;
    std::fprintf(f, "HEXCore: %s\n", line.c_str());
    std::fflush(f);
}

void flushProbeIfDue(bool force) {
    if (!s_probeActive || !s_qpcFreq) return;
    const auto nowMs = GetTickCount64();
    if (!s_probeStartMs) {
        s_probeStartMs = nowMs;
        s_probeStartQpc = qpcNow();
        return;
    }
    const auto wallMs = nowMs - s_probeStartMs;
    if (!force && wallMs < 2000) return;
    if (wallMs < 200) { s_probeStartMs = nowMs; return; }
    const long long wallQpc = qpcNow() - s_probeStartQpc;
    auto us = [&](long long q) { return s_qpcFreq ? q * 1000000LL / s_qpcFreq : 0LL; };

    std::vector<std::pair<uint32_t, unsigned>> vts(s_blitVtables.begin(), s_blitVtables.end());
    std::sort(vts.begin(), vts.end(), [](const auto& a, const auto& b) { return a.second > b.second; });

    std::ostringstream os;
    os << "RPROBE frame=" << Unsorted::CurrentFrame << " ms=" << wallMs
       << " wallUs=" << us(wallQpc)
       << " vxlN=" << s_stages[P_Vxl].calls << " vxlUs=" << us(s_stages[P_Vxl].totalQpc)
       << " objN=" << s_stages[P_Obj].calls << " objUs=" << us(s_stages[P_Obj].totalQpc)
       << " objVN=" << s_objBucketCalls[0] << " objVUs=" << us(s_objBucketTicks[0])
       << " objSN=" << s_objBucketCalls[1] << " objSUs=" << us(s_objBucketTicks[1])
       << " objON=" << s_objBucketCalls[2] << " objOUs=" << us(s_objBucketTicks[2])
       << " blitN=" << s_stages[P_Blit].calls << " blitUs=" << us(s_stages[P_Blit].totalQpc)
       << " shadN=" << s_stages[P_Shad].calls << " shadUs=" << us(s_stages[P_Shad].totalQpc)
       << " shpN=" << s_stages[P_Shp].calls << " shpUs=" << us(s_stages[P_Shp].totalQpc)
       << " uiDrawUs=" << us(s_uiQpc) << " presentN=" << s_presentN << " presentUs=" << us(s_presentQpc)
       << " segUs=";
    for (int i = 0; i < 6; ++i) { if (i) os << ','; os << us(s_vxlSegTicks[i]); }
    os << " unb=" << s_unbalanced
       << " maxD=" << s_stages[0].maxDepth << ',' << s_stages[1].maxDepth << ',' << s_stages[2].maxDepth
       << ',' << s_stages[3].maxDepth << ',' << s_stages[4].maxDepth
       << " vt=";
    for (size_t i = 0; i < vts.size() && i < 10; ++i) {
        if (i) os << ',';
        char hexbuf[16];
        std::snprintf(hexbuf, sizeof(hexbuf), "%08X", vts[i].first);
        os << hexbuf << ':' << vts[i].second;
    }
    os << " oc=";
    size_t oi = 0;
    for (const auto& [ret, cnt] : s_otherObjCallers) {
        if (oi++ >= 4) break;
        if (oi > 1) os << ',';
        char hexbuf[16];
        std::snprintf(hexbuf, sizeof(hexbuf), "%08X", ret);
        os << hexbuf << ':' << cnt;
    }
    std::vector<std::pair<unsigned, unsigned>> bcs(s_blitCallers.begin(), s_blitCallers.end());
    std::sort(bcs.begin(), bcs.end(), [](const auto& a, const auto& b) { return a.second > b.second; });
    os << " bc=";
    for (size_t i = 0; i < bcs.size() && i < 6; ++i) {
        if (i) os << ',';
        char hexbuf[16];
        std::snprintf(hexbuf, sizeof(hexbuf), "%08X", bcs[i].first);
        os << hexbuf << ':' << bcs[i].second;
    }
    os << " hitN=" << s_hitTime.calls << " hitUs=" << us(s_hitTime.elapsed)
       << " projectN=" << s_projectTime.calls << " projectUs=" << us(s_projectTime.elapsed)
       << " copyN=" << s_cacheCopy.calls << " copyUs=" << us(s_cacheCopy.elapsed)
       << " cacheVt=";
    for(auto [vt,n]:s_cacheVtables) os << std::hex << vt << ':' << std::dec << n << ',';
    writeBenchLine(os.str());
    s_hitTime.clear(); s_projectTime.clear(); s_cacheCopy.clear(); s_cacheVtables.clear();

    for (auto& st : s_stages) { st.calls = 0; st.totalQpc = 0; st.maxDepth = 0; }
    s_unbalanced = 0;
    for (int i = 0; i < 3; ++i) { s_objBucketCalls[i] = 0; s_objBucketTicks[i] = 0; }
    s_otherObjCallers.clear();
    s_blitVtables.clear();
    s_blitCallers.clear();
    for (auto& t : s_vxlSegTicks) t = 0;
    s_presentQpc = 0;
    s_presentN = 0;
    s_uiQpc = 0;
    s_probeStartMs = nowMs;
    s_probeStartQpc = qpcNow();
}

void slotEnter(StageStat& s) {
    if (!s_probeActive) return;
    if (s.depth == 0) { s.enterQpc = qpcNow(); ++s.calls; }
    ++s.depth;
    if (s.depth > s.maxDepth) s.maxDepth = s.depth;
}

void slotExit(StageStat& s) {
    if (!s_probeActive) return;
    if (!s.depth) { ++s_unbalanced; return; }
    --s.depth;
    if (s.depth == 0) s.totalQpc += qpcNow() - s.enterQpc;
}

enum class ActKind { Spawn, Order, Camera, Mark, Grant };
struct BenchAction {
    long long frame = 0;
    int seq = 0;
    ActKind kind = ActKind::Mark;
    int house = -2;
    std::string model;
    int count = 0;
    int maxR = 40;
    int cx = 0, cy = 0;
    bool hasCenter = false;
    int facingMode = 0;
    Mission mission = Mission::Guard;
    std::string tag;
    int spawnGroup = 0;
};

struct PendingGrant { int house; std::vector<hex::Id> targets; };
std::vector<PendingGrant> s_readyGrants;

std::vector<BenchAction> s_actions;
size_t s_actionCursor = 0;
std::vector<std::pair<short, short>> s_ringOffsets;
std::map<int, size_t> s_groupCursors;
std::unordered_set<uint32_t> s_spawnedIds;
int s_nextSeq = 0;
int s_nextGroup = 1;

Mission parseMission(std::string s, bool* ok = nullptr) {
    for (auto& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    if (s == "guard") { if (ok) *ok = true; return Mission::Guard; }
    if (s == "areaguard" || s == "area_guard") { if (ok) *ok = true; return Mission::Area_Guard; }
    if (s == "hunt") { if (ok) *ok = true; return Mission::Hunt; }
    if (s == "attack") { if (ok) *ok = true; return Mission::Attack; }
    if (s == "move") { if (ok) *ok = true; return Mission::Move; }
    if (s == "qmove") { if (ok) *ok = true; return Mission::QMove; }
    if (s == "stop") { if (ok) *ok = true; return Mission::Stop; }
    if (ok) *ok = false;
    return Mission::Guard;
}

void buildRingOffsets(int maxR) {
    s_ringOffsets.clear();
    for (int r = 0; r <= maxR; ++r) {
        for (int dy = -r; dy <= r; ++dy) {
            for (int dx = -r; dx <= r; ++dx) {
                if (std::max(std::abs(dx), std::abs(dy)) == r)
                    s_ringOffsets.emplace_back(static_cast<short>(dx), static_cast<short>(dy));
            }
        }
    }
}

int resolveHouse(int houseSpec) {
    if (houseSpec == -2) return gLocal;
    if (houseSpec == -1) {
        auto* localOwner = (gLocal >= 0 && gLocal < int(gHouses.size())) ? gHouses[gLocal] : nullptr;
        for (size_t h = 0; h < gHouses.size() && h < 8; ++h) {
            auto* o = gHouses[h];
            if (!o || int(h) == gLocal) continue;
            if (!localOwner || !o->IsAlliedWith(localOwner)) return int(h);
        }
        for (size_t h = 0; h < gHouses.size() && h < 8; ++h)
            if (gHouses[h] && int(h) != gLocal) return int(h);
        return gLocal;
    }
    if (houseSpec >= 0 && houseSpec < int(gHouses.size())) return houseSpec;
    return gLocal;
}

int countMoeePerfWindows() {
    std::ifstream in("MOExperience.log");
    if (!in) return -1;
    std::string line;
    int n = 0;
    while (std::getline(in, line))
        if (line.rfind("perf: ms=", 0) == 0) ++n;
    return n;
}

void executeSpawn(BenchAction& a) {
    const int hIdx = resolveHouse(a.house);
    auto* owner = (hIdx >= 0 && hIdx < int(gHouses.size())) ? gHouses[hIdx] : nullptr;
    if (!owner) return;
    ObjectTypeClass* ot = nullptr;
    TechnoTypeClass* tt = nullptr;
    const char* kindName = "unit";
    if (auto* ut = UnitTypeClass::Find(a.model.c_str())) { ot = ut; tt = ut; kindName = "unit"; }
    else if (auto* it = InfantryTypeClass::Find(a.model.c_str())) { ot = it; tt = it; kindName = "inf"; }
    else if (auto* at = AircraftTypeClass::Find(a.model.c_str())) { ot = at; tt = at; kindName = "air"; }
    if (!ot || !tt) {
        writeBenchLine("BENCH spawn failed model=" + a.model + " reason=unknown-model");
        return;
    }
    const CellStruct c0 = a.hasCenter ? CellStruct{static_cast<short>(a.cx), static_cast<short>(a.cy)}
                                      : ownerStartCell(owner);
    auto& map = MapClass::Instance;
    size_t& cursorRef = s_groupCursors[a.spawnGroup];
    size_t cur = cursorRef % s_ringOffsets.size();
    const size_t ringSize = s_ringOffsets.size();
    int added = 0;
    for (size_t step = 0; step < ringSize && added < a.count; ++step) {
        const auto off = s_ringOffsets[cur];
        cur = (cur + 1) % ringSize;
        CellStruct pos{static_cast<short>(c0.X + off.first), static_cast<short>(c0.Y + off.second)};
        if (!map.IsWithinUsableArea(pos, false)) continue;
        auto* cell = map.TryGetCellAt(pos);
        if (!cell || cell->GetBuilding() || cell->GetContent() || cell->ContainsBridge() ||
            !cell->IsClearToMove(tt->SpeedType, false, false, -1, MovementZone::Normal, -1, false)) continue;
        auto* obj = ot->CreateObject(owner);
        if (!obj) break;
        DirType facing = DirType::North;
        if (a.facingMode == 1) facing = static_cast<DirType>(((added % 32) * 8) & 0xFF);
        else if (a.facingMode > 1) facing = static_cast<DirType>((a.facingMode * 8) & 0xFF);
        if (!obj->Unlimbo(cell->GetCoordsWithBridge(), facing)) {
            obj->UnInit();
            continue;
        }
        auto* unit = static_cast<TechnoClass*>(obj);
        unit->QueueMission(a.mission, false);
        s_spawnedIds.insert(unit->UniqueID);
        ++added;
    }
    cursorRef = cur;
    std::ostringstream os;
    os << "BENCH spawn frame=" << a.frame << " group=" << a.spawnGroup << " house=" << hIdx
       << " model=" << a.model << " kind=" << kindName << " added=" << added << " requested=" << a.count
       << " mission=" << static_cast<int>(a.mission) << " cx=" << int(c0.X) << " cy=" << int(c0.Y);
    writeBenchLine(os.str());
}

void executeAction(BenchAction& a) {
    if (a.kind == ActKind::Spawn) {
        executeSpawn(a);
    } else if (a.kind == ActKind::Order) {
        int n = 0;
        for (auto* u : TechnoClass::Array) {
            if (!u || !u->IsAlive || !s_spawnedIds.count(u->UniqueID)) continue;
            u->QueueMission(a.mission, false);
            ++n;
        }
        std::ostringstream os;
        os << "BENCH order frame=" << a.frame << " mission=" << static_cast<int>(a.mission) << " units=" << n;
        writeBenchLine(os.str());
    } else if (a.kind == ActKind::Camera) {
        if (!TacticalClass::Instance) return;
        auto* cell = MapClass::Instance.TryGetCellAt(CellStruct{static_cast<short>(a.cx), static_cast<short>(a.cy)});
        if (!cell) return;
        auto pos = cell->GetCoordsWithBridge();
        TacticalClass::Instance->SetTacticalPosition(&pos);
        std::ostringstream os;
        os << "BENCH camera frame=" << a.frame << " x=" << a.cx << " y=" << a.cy
           << " tick=" << GetTickCount64();
        writeBenchLine(os.str());
    } else if (a.kind == ActKind::Grant) {
        const int hIdx = resolveHouse(a.house);
        std::vector<hex::Id> ids;
        std::istringstream ss(a.tag);
        std::string cid;
        while (std::getline(ss, cid, ','))
            if (!cid.empty()) ids.push_back(cid);
        if (!ids.empty() && hIdx >= 0 && hIdx < 8) s_readyGrants.push_back({hIdx, std::move(ids)});
    } else if (a.kind == ActKind::Mark) {
        std::ostringstream os;
        os << "BENCH mark frame=" << a.frame << " windows=" << countMoeePerfWindows()
           << " tag=" << a.tag << " tick=" << GetTickCount64();
        writeBenchLine(os.str());
    }
}

void loadBenchScript() {
    s_actions.clear();
    s_actionCursor = 0;
    std::ifstream in("HEXCore.bench");
    if (!in) { writeBenchLine("BENCH enabled but HEXCore.bench missing"); return; }
    buildRingOffsets(80);
    std::string line;
    int bad = 0;
    int groupCounter = 0;
    while (std::getline(in, line)) {
        const auto hash = line.find('#');
        if (hash != std::string::npos) line.resize(hash);
        std::istringstream ss(line);
        std::vector<std::string> tok;
        for (std::string t; ss >> t;) tok.push_back(t);
        if (tok.empty()) continue;
        try {
            const std::string cmd = tok[0];
            if (cmd == "spawn") {
                if (tok.size() < 7) { ++bad; continue; }
                long long f0 = std::stoll(tok[1]);
                int house = (tok[2] == "local" ? -2 : (tok[2] == "enemy" ? -1 : std::stoi(tok[2])));
                std::string model = tok[3];
                int count = std::stoi(tok[4]);
                bool mok = false;
                Mission m = parseMission(tok[5], &mok);
                if (!mok || count <= 0) { ++bad; continue; }
                int maxR = std::stoi(tok[6]);
                bool hasC = tok.size() >= 9;
                int cx = hasC ? std::stoi(tok[7]) : 0, cy = hasC ? std::stoi(tok[8]) : 0;
                int fm = tok.size() >= 10 ? std::stoi(tok[9]) : 0;
                const int group = ++groupCounter;
                int left = count, batch = 0;
                while (left > 0) {
                    BenchAction a;
                    a.frame = f0 + batch;
                    a.seq = s_nextSeq++;
                    a.kind = ActKind::Spawn;
                    a.house = house; a.model = model;
                    a.count = std::min(left, 100);
                    a.maxR = maxR; a.hasCenter = hasC; a.cx = cx; a.cy = cy;
                    a.facingMode = fm; a.mission = m; a.spawnGroup = group;
                    s_actions.push_back(std::move(a));
                    left -= std::min(left, 100);
                    ++batch;
                }
            } else if (cmd == "order") {
                if (tok.size() < 3) { ++bad; continue; }
                BenchAction a;
                a.frame = std::stoll(tok[1]); a.seq = s_nextSeq++;
                a.kind = ActKind::Order;
                bool mok = false; a.mission = parseMission(tok[2], &mok);
                if (!mok) { ++bad; continue; }
                s_actions.push_back(std::move(a));
            } else if (cmd == "camera") {
                if (tok.size() < 4) { ++bad; continue; }
                BenchAction a;
                a.frame = std::stoll(tok[1]); a.seq = s_nextSeq++;
                a.kind = ActKind::Camera;
                a.cx = std::stoi(tok[2]); a.cy = std::stoi(tok[3]);
                s_actions.push_back(std::move(a));
            } else if (cmd == "mark") {
                if (tok.size() < 3) { ++bad; continue; }
                BenchAction a;
                a.frame = std::stoll(tok[1]); a.seq = s_nextSeq++;
                a.kind = ActKind::Mark; a.tag = tok[2];
                s_actions.push_back(std::move(a));
            } else if (cmd == "grant") {
                if (tok.size() < 4) { ++bad; continue; }
                BenchAction a;
                a.frame = std::stoll(tok[1]); a.seq = s_nextSeq++;
                a.kind = ActKind::Grant;
                a.house = (tok[2] == "local" ? -2 : (tok[2] == "enemy" ? -1 : std::stoi(tok[2])));
                a.tag = tok[3];
                s_actions.push_back(std::move(a));
            } else {
                ++bad;
            }
        } catch (...) {
            ++bad;
        }
    }
    std::stable_sort(s_actions.begin(), s_actions.end(), [](const BenchAction& a, const BenchAction& b) {
        return std::tie(a.frame, a.seq) < std::tie(b.frame, b.seq);
    });
    std::ostringstream os;
    os << "BENCH loaded actions=" << s_actions.size() << " bad=" << bad;
    writeBenchLine(os.str());
}

} // namespace
} // namespace bench
} // namespace HexRuntime

// External-linkage entry points declared in BenchSupport.h
namespace HexRuntime {
namespace bench {

bool gpuRowsArmed = false, gpuRowsPending = false;
static std::unique_ptr<GpuRows::Collector> gpuRows;
static unsigned captureDepth=0, captureObject=0, captureEpoch=0;
static bool captureVxl=false;
static uintptr_t captureBase=0;

#ifdef HEX_GPU_DIAGNOSTIC
// One bounded request in flight. The game continues drawing natively.
static std::unique_ptr<GpuRows::RowCheck> gpuCheck;
static int64_t submittedAt=-1;
static unsigned completed=0;

static void beginGpuCheck() {
    gpuCheck.reset();
    submittedAt=-1;
    completed=0;
    char flag[8]{};
    if (!gpuRowsPending || GetEnvironmentVariableA("HEX_GPU_CHECK",flag,sizeof(flag))!=1 || flag[0]!='1')
        return;
    gpuCheck.reset(new(std::nothrow) GpuRows::RowCheck{});
    HRESULT hr=gpuCheck ? gpuCheck->init() : E_OUTOFMEMORY;
    if (FAILED(hr)) {
        writeBenchLine("GPU check init FAIL hr="+std::to_string(hr));
        gpuCheck.reset();
    } else writeBenchLine("GPU check ready hardware=1");
}

static void advanceGpuCheck(int64_t frame) {
    if (!gpuCheck) return;
    const auto& trace=gpuRows->trace;
    if (submittedAt<0) {
        HRESULT hr=gpuCheck->submit(trace);
        if (SUCCEEDED(hr)) { submittedAt=frame; return; }
        writeBenchLine("GPU check submit FAIL hr="+std::to_string(hr));
    } else {
        HRESULT hr=gpuCheck->poll(trace);
        if (hr==S_FALSE && frame-submittedAt<30) return;
        bool pass=hr==S_OK && gpuCheck->changed!=0;
        std::ostringstream os;
        os << "GPU check " << (pass?"PASS":"FAIL") << " batch=" << (completed+1)
           << " frame=" << frame << " lagFrames=" << frame-submittedAt
           << " pixels=" << gpuCheck->pixels << " changed=" << gpuCheck->changed
           << " bytes=" << gpuCheck->bytes << " tableBytes=" << gpuCheck->tableBytes
           << " updates=" << gpuCheck->tableUpdates << " readBytes=" << gpuCheck->readBytes
           << " hr=" << hr << " badIndex=" << gpuCheck->badIndex;
        writeBenchLine(os.str());
        if (pass && ++completed<4) {
            // Reuse GPU resources, clear snapshot and lookup provenance.
            auto& c=*gpuRows;
            c.trace.count=0;
            c.skipped=0;
            std::memset(c.seenShade,0,sizeof(c.seenShade));
            std::memset(c.seenColor,0,sizeof(c.seenColor));
            // Only the first batch is archived. Later transfers are bounded
            // by each new row length and overwrite all referenced table entries.
            captureDepth=captureObject=captureEpoch=0;
            captureVxl=false;
            submittedAt=-1;
            gpuRowsArmed=true;
            return;
        }
    }
    gpuCheck.reset();
    gpuRows.reset();
}
#endif

void captureRow(const uint16_t* palette,const uint16_t* shades,const uint16_t* dst,
                const uint8_t* src,int n,int z,const uint16_t* depth,const uint16_t* light,
                int level,const uint16_t* native) {
    if (!gpuRowsArmed || gOnline) return;
    if (captureDepth!=1 || !captureVxl) { ++captureEpoch; return; }
    const auto index=gpuRows->trace.count;
    const auto address=reinterpret_cast<uintptr_t>(dst);
    if (!index) captureBase=address;
    const int64_t delta=int64_t(address)-captureBase;
    if (delta%2 || delta < -33554432 || delta > 33554432 ||
        !gpuRows->append(palette,shades,dst,src,n,z,depth,light,level,native)) {
        ++captureEpoch;
        return;
    }
    gpuRows->trace.placement[index]={int32_t(delta/2),captureObject,captureEpoch};
    if (gpuRows->trace.count == GpuRows::Count) gpuRowsArmed=false;
}

void onScenarioStart() {
    if (!s_inited) {
        s_inited = true;
        s_isolated = GetFileAttributesW(L".hex-isolated") != INVALID_FILE_ATTRIBUTES;
        LARGE_INTEGER f{};
        if (QueryPerformanceFrequency(&f)) s_qpcFreq = f.QuadPart;
        char v[16]{};
        const bool wantBench = GetEnvironmentVariableA("HEX_BENCH", v, sizeof(v)) == 1 && v[0] == '1';
        char pv[16]{};
        const bool wantProbe = GetEnvironmentVariableA("HEX_RENDER_PROBE", pv, sizeof(pv)) == 1 && pv[0] == '1';
        s_benchActive = s_isolated && !gOnline && wantBench;
        s_probeActive = s_isolated && wantProbe;
        std::ostringstream os;
        os << "BENCH init isolated=" << s_isolated << " online=" << gOnline
           << " bench=" << s_benchActive << " probe=" << s_probeActive;
        writeBenchLine(os.str());
        if (s_benchActive) loadBenchScript();
    }
    gpuRowsArmed=gpuRowsPending=false;
    gpuRows.reset();
    char flag[8]{};
    if (s_benchActive && !gOnline && GetFileAttributesW(L".hex-isolated") != INVALID_FILE_ATTRIBUTES &&
        GetEnvironmentVariableA("HEX_GPU_CAPTURE",flag,sizeof(flag))==1 && flag[0]=='1') {
        gpuRows.reset(new(std::nothrow) GpuRows::Collector{});
        if (gpuRows) gpuRows->trace.magic=0x32525848;
        captureDepth=captureObject=captureEpoch=0;
        captureVxl=false;
        gpuRowsPending=bool(gpuRows);
        writeBenchLine(gpuRowsPending ? "GPU rows pending" : "GPU rows allocation failed");
    }
#ifdef HEX_GPU_DIAGNOSTIC
    beginGpuCheck();
#endif
}

void onLogicFrame(std::int64_t driverFrame) {
#ifdef HEX_GPU_DIAGNOSTIC
    if (gpuCheck && (gOnline || GetFileAttributesW(L".hex-isolated")==INVALID_FILE_ATTRIBUTES ||
                     (gpuRowsArmed && driverFrame>180))) {
        writeBenchLine("GPU check cancelled batches="+std::to_string(completed));
        gpuCheck.reset();
        gpuRows.reset();
        gpuRowsArmed=gpuRowsPending=false;
    }
#endif
    if (gpuRowsArmed) ++captureEpoch;
    if (gpuRowsPending && !gOnline && driverFrame>=120) {
        gpuRowsPending=false;
        gpuRowsArmed=true;
        writeBenchLine("GPU rows armed frame=" + std::to_string(driverFrame));
    }
    if (gpuRows && (gOnline || (!gpuRowsArmed && !gpuRowsPending))) {
        gpuRowsArmed=gpuRowsPending=false;
        bool archive=true;
#ifdef HEX_GPU_DIAGNOSTIC
        archive=!gpuCheck || (!completed && submittedAt<0);
#endif
        if (archive && !gOnline && GetFileAttributesW(L".hex-isolated") != INVALID_FILE_ATTRIBUTES) {
            FILE* file=std::fopen("HEXCore.gpurows","wbx");
            bool ok=gpuRows->trace.write(file);
            if (file && std::fclose(file)!=0) ok=false;
            writeBenchLine(std::string(ok ? "GPU rows saved" : "GPU rows save failed") +
                           " frame=" + std::to_string(driverFrame) + " skipped=" + std::to_string(gpuRows->skipped));
        }
#ifdef HEX_GPU_DIAGNOSTIC
        if (gpuCheck) advanceGpuCheck(driverFrame);
        else gpuRows.reset();
#else
        gpuRows.reset();
#endif
    }
    if (s_probeActive) flushProbeIfDue(false);
    if (driverFrame % 300 == 0 && gDriver && gLocal >= 0 && size_t(gLocal) < gHouses.size()) {
        const auto& grants = gDriver->current().view(gLocal).grants;
        uint32_t h = 2166136261u;
        std::ostringstream ids;
        for (const auto& g : grants) {
            for (unsigned char c : g.card) { h ^= c; h = h * 16777619u; }
            ids << g.card << ',';
        }
        std::ostringstream os;
        os << "BENCH deck frame=" << driverFrame << " count=" << grants.size()
           << " hash=" << std::hex << h << std::dec << " ids=" << ids.str();
        writeBenchLine(os.str());
    }
    if (!s_benchActive || s_actions.empty()) return;
    static const bool traceCombat=GetEnvironmentVariableA("HEX_COMBAT_TRACE",nullptr,0)>0;
    if(traceCombat && !gOnline && driverFrame>=0 && driverFrame<=990) {
        // Keep per-frame diagnostics in memory until after the timed phases.
        static std::ostringstream states;
        if(!driverFrame) { states.str(""); states.clear(); }
        unsigned hash=2166136261u, alive=0;
        auto mix=[&](unsigned value) { hash=(hash^value)*16777619u; };
        for(auto* u:TechnoClass::Array) {
            if(!u || !u->IsAlive || !s_spawnedIds.count(u->UniqueID)) continue;
            ++alive;
            mix(u->UniqueID); mix(u->Target?u->Target->UniqueID:0);
            mix(unsigned(u->CurrentMission)); mix(u->Health); mix(u->Ammo);
            mix(u->Location.X); mix(u->Location.Y); mix(u->Location.Z);
        }
        states<<"BENCH state "<<driverFrame<<" "<<alive<<" "<<hash<<"\n";
        if(driverFrame==990) {
            writeBenchLine("BENCH combatReference="+std::to_string(combatReference)+
                " experimentalThreat="+std::to_string(experimentalThreat));
            writeBenchLine(states.str());
        }
    }
    int skipped = 0;
    while (s_actionCursor < s_actions.size() && s_actions[s_actionCursor].frame < driverFrame) {
        ++s_actionCursor;
        ++skipped;
    }
    if (skipped) {
        std::ostringstream os;
        os << "BENCH skipped-late-actions count=" << skipped << " frame=" << driverFrame;
        writeBenchLine(os.str());
    }
    while (s_actionCursor < s_actions.size() && s_actions[s_actionCursor].frame == driverFrame) {
        executeAction(s_actions[s_actionCursor]);
        ++s_actionCursor;
    }
}

void appendBenchIntents(std::int64_t driverFrame, std::vector<hex::Intent>& commands) {
    if (s_readyGrants.empty() || !gDriver) return;
    if (!s_isolated || gOnline) { s_readyGrants.clear(); return; }
    int submitted = 0;
    for (auto& g : s_readyGrants) {
        hex::Key seq = gDriver->current().view(static_cast<hex::House>(g.house)).lastSequence;
        for (const auto& c : commands)
            if (int(c.house) == g.house && c.sequence > seq) seq = c.sequence;
        hex::Intent in{};
        in.house = static_cast<hex::House>(g.house);
        in.sequence = seq + 1;
        in.op = hex::Operation::BenchGrant;
        in.argument = 0;
        in.targets = std::move(g.targets);
        commands.push_back(std::move(in));
        ++submitted;
    }
    s_readyGrants.clear();
    std::ostringstream os;
    os << "BENCH grant-submit frame=" << driverFrame << " commands=" << submitted;
    writeBenchLine(os.str());
}

void probeVoxelStage(int stage,bool enter,void* blitter) {
    if(!s_probeActive || s_stages[P_Vxl].depth!=1) return;
    auto& stat=stage==0?s_hitTime:stage==1?s_projectTime:s_cacheCopy;
    if(enter) {
        if(blitter) ++s_cacheVtables[hex::benchdetail::readU32(blitter)];
        stat.begin();
    } else stat.finish();
}

void probeVxlEnter() {
    slotEnter(s_stages[P_Vxl]);
    if (s_probeActive && s_stages[P_Vxl].depth == 1) s_vxlSegLast = s_stages[P_Vxl].enterQpc;
    flushProbeIfDue(false);
}
void probeVxlExit() {
    if (s_probeActive && s_stages[P_Vxl].depth == 1) {
        const long long now = qpcNow();
        s_vxlSegTicks[5] += now - s_vxlSegLast;
        s_vxlSegLast = now;
    }
    slotExit(s_stages[P_Vxl]);
}
void probeUiDrawBegin() {
    if (!s_probeActive) return;
    s_presentT0 = qpcNow(); // reused as QPC mark for UI start, moved to present T0 at end
}
void probeUiDrawEnd() {
    if (!s_probeActive || !s_presentT0) return;
    const long long now = qpcNow();
    s_uiQpc += now - s_presentT0;
    s_presentT0 = now; // presentTail starts when UI draw hook finishes
}
void probePresentExit() {
    if (!s_probeActive || !s_presentT0) return;
    s_presentQpc += qpcNow() - s_presentT0;
    ++s_presentN;
    s_presentT0 = 0;
}
void probeVxlSegMark(int segIdx, bool skipAccum) {
    if (!s_probeActive || s_stages[P_Vxl].depth != 1 || segIdx < 0 || segIdx > 4) return;
    const long long now = qpcNow();
    if (!skipAccum) s_vxlSegTicks[segIdx] += now - s_vxlSegLast;
    s_vxlSegLast = now;
}
void probeObjEnter(unsigned callerRet) {
    if (gpuRowsArmed && captureDepth++==0) {
        captureVxl=callerRet==0x73C1ABu;
        if (captureVxl) ++captureObject;
        else ++captureEpoch;
    }
    if (!s_probeActive) return;
    auto& s = s_stages[P_Obj];
    if (s.depth == 0) {
        const unsigned b = callerRet == 0x73C1ABu ? 0u : (callerRet == 0x73CDE1u ? 1u : 2u);
        s_objOuterBucket = b;
        ++s_objBucketCalls[b];
        if (b == 2) ++s_otherObjCallers[callerRet];
    }
    slotEnter(s);
    flushProbeIfDue(false);
}
void probeObjExit() {
    if (gpuRowsArmed && captureDepth) --captureDepth;
    if (!s_probeActive) return;
    auto& s = s_stages[P_Obj];
    if (s.depth) {
        --s.depth;
        if (s.depth == 0) {
            const long long dt = qpcNow() - s.enterQpc;
            s.totalQpc += dt;
            s_objBucketTicks[s_objOuterBucket] += dt;
        }
    } else ++s_unbalanced;
}
void probeBlitEnter(void* blitter, unsigned callerRet) {
    if (!s_probeActive) return;
    ++s_blitCallers[callerRet];
    if (blitter && reinterpret_cast<uintptr_t>(blitter) > 0x10000u) {
        const uint32_t vt = hex::benchdetail::readU32(blitter);
        ++s_blitVtables[vt];
    }
    slotEnter(s_stages[P_Blit]);
    flushProbeIfDue(false);
}
void probeBlitExit() { slotExit(s_stages[P_Blit]); }
void probeShadEnter() { slotEnter(s_stages[P_Shad]); }
void probeShadExit() { slotExit(s_stages[P_Shad]); }
void probeShpEnter() { slotEnter(s_stages[P_Shp]); flushProbeIfDue(false); }
void probeShpExit() { slotExit(s_stages[P_Shp]); }

} // namespace bench
} // namespace HexRuntime
