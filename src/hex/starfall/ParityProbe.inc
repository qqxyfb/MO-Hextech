// Dedicated offline profile build. HEX_HOOK_COST samples callbacks separately.
#if defined(HEX_MOUNT_AUDIT) && defined(HEX_HOOK_COST)
#error Audit and timing must use separate builds
#endif
// Start just before CurrentFrame changes. A row ending at counter F measures
// the transition F -> F+1 (same indexing as the external poller).
namespace ParityProbe {
enum Stage { Start, Render, Ui, Msg, Present, DisplayDone, RenderDone, Logic,
             Sf, AfterHex, AfterSf, Objects, ObjectsDone, LogicDone, End, Count };
struct Stamp { long long qpc; unsigned long long cycles; };
#ifdef HEX_HOOK_COST
struct Cost {
    unsigned samples;
    long long blank, body;
};
#endif
struct Row {
#ifdef HEX_STAGE_COST
    StageProbe::Frame stages;
#endif
#ifdef HEX_MOUNT_AUDIT
    unsigned checked[2], conflicts[2];
#endif
#ifdef HEX_HOOK_COST
    Cost cost[5]; // mount, select, candidate, fire, mount through card lookup
    unsigned inLoop, overrides;
#endif
    Stamp point[Count];
    int frame, objects, repeats, mismatch, eligible, variant;
    unsigned mount, select, candidate, fire;
};
static Row rows[240];
static Row* current=nullptr;

static long long freq=0;
static bool active=false, useSummary=false;
static int experiment=0;
#ifdef HEX_STAGE_COST
static int voxelOrder=0;
#endif
#ifdef HEX_MOUNT_AUDIT
static void audit(unsigned which,bool changed) {
    if(!current || HexRuntime::checkMountCards) return;
    ++current->checked[which];
    if(changed) ++current->conflicts[which];
}
#endif
#ifdef HEX_HOOK_COST
// The getter saves ESI and EDI before arriving at its common epilogue.
// Store only caller addresses in the game image. No game RNG or allocation.
struct Source { unsigned address, hits; };
static Source sources[2][256];
static long long ticks() {
    LARGE_INTEGER t;
    QueryPerformanceCounter(&t);
    return t.QuadPart;
}
struct Sample {
    Cost* cost=nullptr;
    long long start;
    Sample(int kind, unsigned Row::*counter, REGISTERS* regs) {
        auto* r=current;
        if(!r) return;
        const unsigned call=++(r->*counter);
        const bool loop=r->point[Objects].qpc && !r->point[ObjectsDone].qpc;
        if(kind==0 && loop) ++r->inLoop;
        // Sample disjoint mount visits for the full callback and its prefix.
        const unsigned index=(call+unsigned(r->frame)*173u)&511u;
        if(index && (kind || index!=256)) return;
        if(!kind) {
            const unsigned caller=regs->Stack<unsigned>(8);
            auto& table=sources[int(loop)];
            unsigned key=caller>=0x400000 && caller<0x800000 ? caller : 1;
            for(auto& slot:table) {
                if(!slot.address || slot.address==key) {
                    slot.address=key;
                    ++slot.hits;
                    break;
                }
            }
        }
        cost=&r->cost[index ? 4 : kind];
        ++cost->samples;
        const auto t=ticks();
        cost->blank+=ticks()-t;
        start=ticks();
    }
    void finish() {
        cost->body+=ticks()-start;
        cost=nullptr;
    }
    void prefix() {
        if(cost && cost==&current->cost[4]) finish();
    }
    ~Sample() { if(cost) finish(); }
};
#endif
static Stamp now() {
    LARGE_INTEGER t{};
    QueryPerformanceCounter(&t);
    ULONG64 cycles=0;
    QueryThreadCycleTime(GetCurrentThread(),&cycles);
    return {t.QuadPart,cycles};
}
static void mark(Stage stage) {
    if(!current) return;
    if(stage==Objects) current->eligible=!HexRuntime::checkMountCards;
    if(int(Unsorted::CurrentFrame)!=current->frame) ++current->mismatch;
    if(current->point[stage].qpc) { ++current->repeats; return; }
    current->point[stage]=now();
}
static void save() {
    if(auto* f=std::fopen("HEXCore.log","a")) {
        std::fprintf(f,"HEXCore: PARITY1 freq=%lld\n",freq);
#ifdef HEX_HOOK_COST
        for(int loop=0;loop<2;++loop)
            for(auto s:sources[loop]) if(s.hits)
                std::fprintf(f,"HXS %d %x %u\n",loop,s.address,s.hits);
#endif
        for(const auto& r:rows) {
#ifdef HEX_STAGE_COST
            const auto& s=r.stages;
            std::fprintf(f,"HXL %d %d %lld %u",r.frame,int(s.trial),s.rangeTicks,s.nestedMounts);
            for(auto t:s.layers) std::fprintf(f," %lld",t ? t-s.begin[2] : -1LL);
            std::fputc('\n',f);
            std::fprintf(f,"HXD %d %d %u %u %u %u",r.frame,s.invalid || s.depth,s.ranges,s.viaGetter,s.viaCheck,s.needMods);
            for(int p=0;p<3;++p) std::fprintf(f," %lld %lld",s.begin[p]-r.point[Start].qpc,s.end[p]-r.point[Start].qpc);
            for(auto& pass:s.rows) for(auto& v:pass)
                std::fprintf(f," %u %u %u %u %u %u %u",v.calls,v.accepted,v.shortRows,v.pixels,v.transparentStart,v.clipped,v.depthFallback);
            std::fputc('\n',f);
#endif
#ifdef HEX_MOUNT_AUDIT
            std::fprintf(f,"HXA %d %u %u %u %u\n",r.frame,r.checked[0],r.checked[1],r.conflicts[0],r.conflicts[1]);
#endif
#ifdef HEX_HOOK_COST
            std::fprintf(f,"HXC %d %u %u",r.frame,r.inLoop,r.overrides);
            for(auto c:r.cost) std::fprintf(f," %u %lld %lld",c.samples,c.blank,c.body);
            std::fputc('\n',f);
#endif
            std::fprintf(f,"HXM %d %d %d\n",r.frame,r.eligible,r.variant);
            std::fprintf(f,"HXSTAT %d %d %d",r.frame,r.repeats,r.mismatch);
            for(auto t:r.point) std::fprintf(f," %lld",t.qpc ? t.qpc-r.point[0].qpc : -1LL);
            std::fputc('\n',f);
            if(!r.point[End].qpc) continue;
            std::fprintf(f,"HXQ %d %d %u %u %u %u",r.frame,r.objects,r.mount,r.select,r.candidate,r.fire);
            for(int j=1;j<Count;++j)
                std::fprintf(f," %lld/%llu",r.point[j].qpc-r.point[j-1].qpc,
                    r.point[j].cycles-r.point[j-1].cycles);
            std::fputc('\n',f);
        }
        std::fclose(f);
    }
}
static void boundary() {
    int frame=Unsorted::CurrentFrame;
    if(frame==559) {
        char value[8]{};
        LARGE_INTEGER f{};
        current=nullptr;
        active=HexRuntime::allowParityProbe() &&
            GetFileAttributesW(L".hex-isolated")!=INVALID_FILE_ATTRIBUTES &&
            GetEnvironmentVariableA("HEX_GAP_PROBE",value,sizeof(value))==1 &&
            value[0]=='1' && QueryPerformanceFrequency(&f);
        if(!active) return;
        experiment=GetEnvironmentVariableA("HEX_MOUNT_AB",value,sizeof(value))==1 ? value[0]-'0' : 0;
#ifdef HEX_STAGE_COST
        voxelOrder=GetEnvironmentVariableA("HEX_VOX_AB",value,sizeof(value))==1 ? value[0]-'0' : 0;
        if(voxelOrder) experiment=0;
#endif
        freq=f.QuadPart;
        for(auto& r:rows) r={};
#ifdef HEX_HOOK_COST
        for(auto& table:sources) for(auto& s:table) s={};
#endif
    }
    if(!active) return;
#ifdef HEX_STAGE_COST
    StageProbe::current=nullptr;
#endif
    if(!HexRuntime::allowParityProbe() || frame<559 || frame>800) {
        active=false;useSummary=false;current=nullptr;return;
    }
    auto t=now();
    if(current && current->frame==frame) current->point[End]=t;
    current=nullptr;
    if(frame<799) {
        current=&rows[frame-559];
        current->frame=frame+1;
#ifdef HEX_STAGE_COST
        StageProbe::current=&current->stages;
#endif
        // AABB/BBAA pairs, balanced within each 8 frames. No game RNG.
        int i=frame-559;
        bool b=((i+2)%8)<4;
#ifdef HEX_STAGE_COST
        current->stages.trial=(voxelOrder==1 && b) || (voxelOrder==2 && !b);
#endif
        useSummary=(experiment==1 && b) || (experiment==2 && !b);
#ifdef HEX_MOUNT_AUDIT
        useSummary=false;
#endif
        current->variant=int(useSummary);
        current->point[Start]=t;
        current->point[Render]=t; // Reserved in PARITY1. Render entry is bypassed by some builds.
    } else if(frame==799) {
        useSummary=false;
    } else if(frame==800) {
        active=false;
        save();
        useSummary=false;
    }
}
}
#ifdef HEX_STAGE_COST
DEFINE_HOOK(0x6D462C,HXD_LayerStart,5) { StageProbe::layer(0); return 0; }
DEFINE_HOOK(0x6D46F4,HXD_LayerLate,5) { StageProbe::layer(4); return 0; }
DEFINE_HOOK(0x6D4941,HXD_LayerEnd,6) { StageProbe::layer(5); return 0; }
// The three calls share one entry and one epilogue. Reject nested views
// and non-main return sites rather than attributing their work twice.
DEFINE_HOOK(0x6D3D10,HXD_MapEnter,6) {
    if(auto* s=StageProbe::current) {
        int p=R->Stack<int>(12);
        static constexpr unsigned callers[]={0x4F44E4,0x4F44F9,0x4F451A};
        if(++s->depth!=1 || unsigned(p)>=3 || R->Stack<unsigned>(0)!=callers[p] || s->begin[p]) {
            s->invalid=1;
        } else {
            s->pass=p;
            LARGE_INTEGER t;
            QueryPerformanceCounter(&t);
            s->begin[p]=t.QuadPart;
        }
    }
    return 0;
}
DEFINE_HOOK(0x6D4B42,HXD_MapLeave,6) {
    if(auto* s=StageProbe::current) {
        if(--s->depth!=0) s->invalid=1;
        else {
            LARGE_INTEGER t;
            QueryPerformanceCounter(&t);
            s->end[s->pass]=t.QuadPart;
        }
    }
    return 0;
}
#endif
DEFINE_HOOK(0x55DE73,HXQ_Frame,6) { ParityProbe::boundary(); return 0; }
DEFINE_HOOK(0x4F4547,HXQ_UI,6) { ParityProbe::mark(ParityProbe::Ui); return 0; }
DEFINE_HOOK(0x4F4562,HXQ_Msg,6) { ParityProbe::mark(ParityProbe::Msg); return 0; }
DEFINE_HOOK(0x4F4573,HXQ_Present,5) { ParityProbe::mark(ParityProbe::Present); return 0; }
DEFINE_HOOK(0x4F4596,HXQ_Display,7) { ParityProbe::mark(ParityProbe::DisplayDone); return 0; }
DEFINE_HOOK(0x55DBC3,HXQ_RenderEnd,5) { ParityProbe::mark(ParityProbe::RenderDone); return 0; }
DEFINE_HOOK(0x55DC99,HXQ_Logic,5) { ParityProbe::mark(ParityProbe::Logic); return 0; }
DEFINE_HOOK(0x55B5FB,HXQ_Objects,6) { ParityProbe::mark(ParityProbe::Objects); return 0; }
DEFINE_HOOK(0x55B61B,HXQ_ObjectsEnd,5) {
    if(ParityProbe::current) ParityProbe::current->objects=R->ESI<int>();
    ParityProbe::mark(ParityProbe::ObjectsDone); return 0;
}
DEFINE_HOOK(0x55DCA3,HXQ_LogicEnd,5) { ParityProbe::mark(ParityProbe::LogicDone); return 0; }
