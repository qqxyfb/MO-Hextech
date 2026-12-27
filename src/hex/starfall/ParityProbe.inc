// Compiled only into the dedicated offline profile build. No per-object timers.
// Start just before CurrentFrame changes. A row ending at counter F measures
// the transition F -> F+1 (same indexing as the external poller).
namespace ParityProbe {
enum Stage { Start, Render, Ui, Msg, Present, DisplayDone, RenderDone, Logic,
             Sf, AfterHex, AfterSf, Objects, ObjectsDone, LogicDone, End, Count };
struct Stamp { long long qpc; unsigned long long cycles; };
struct Row {
    Stamp point[Count];
    int frame, objects, repeats, mismatch, eligible, variant;
    unsigned mount, select, candidate, fire;
};
static Row rows[240];
static Row* current=nullptr;

static long long freq=0;
static bool active=false, useSummary=false;
static int experiment=0;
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
        for(const auto& r:rows) {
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
        freq=f.QuadPart;
        for(auto& r:rows) r={};
    }
    if(!active) return;
    if(!HexRuntime::allowParityProbe() || frame<559 || frame>800) {
        active=false;useSummary=false;current=nullptr;return;
    }
    auto t=now();
    if(current && current->frame==frame) current->point[End]=t;
    current=nullptr;
    if(frame<799) {
        current=&rows[frame-559];
        current->frame=frame+1;
        // AABB/BBAA pairs, balanced within each 8 frames. No game RNG.
        int i=frame-559;
        bool b=((i+2)%8)<4;
        useSummary=(experiment==1 && b) || (experiment==2 && !b);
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
