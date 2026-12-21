namespace InfantryCastArt {
// Indexed by the native Sequence enum. Timing is in simulation ticks per art frame.
struct Entry {const char* name;unsigned ticks;};
constexpr Entry sequences[]={
    {"ready",1},{"guard",1},{"prone",6},{"walk",3},{"fireup",1},{"down",1},{"crawl",1},{"up",1},
    {"fireprone",1},{"idle1",3},{"idle2",3},{"die1",1},{"die2",1},{"die3",1},{"die4",1},{"die5",1},
    {"tread",3},{"swim",1},{"wetidle1",3},{"wetidle2",3},{"wetdie1",1},{"wetdie2",1},{"wetattack",1},
    {"hover",2},{"fly",1},{"tumble",1},{"firefly",1},{"deploy",1},{"deployed",1},{"deployedfire",1},
    {"deployedidle",1},{"undeploy",1},{"cheer",3},{"paradrop",1},{"airdeathstart",3},{"airdeathfalling",1},
    {"airdeathfinish",3},{"panic",4},{"shovel",6},{"carry",3},{"secondaryfire",1},{"secondaryprone",1}
};
static_assert(std::size(sequences)==static_cast<size_t>(Sequence::SecondaryProne)+1);
Sequence parse(const string& name) {
    for(size_t i=0;i<std::size(sequences);++i)
        if(name==sequences[i].name) return static_cast<Sequence>(i);
    return Sequence::Nothing;
}
struct Playback {Sequence sequence;DWORD start;bool scripted;};
std::map<DWORD,Playback> playing;

int frameCount(InfantryClass* unit,Sequence sequence) {
    if(sequence==Sequence::Nothing || !unit->Type->Sequence) return 0;
    const auto& art=unit->Type->Sequence->GetSequence(sequence);
    return art.StartFrame>=0?std::max(0,art.CountFrames):0;
}
bool play(InfantryClass* unit,Sequence sequence,bool scripted) {
    if(!frameCount(unit,sequence)) return false;
    DWORD now=Unsorted::CurrentFrame;
    auto& pose=playing[unit->UniqueID];
    // Active casts apply their default pose after executing the script.
    if(!scripted && pose.scripted && pose.start==now) return true;
    pose={sequence,now,scripted};
    unit->MarkForRedraw();
    return true;
}
unsigned frame(const Playback& pose) {
    return (static_cast<DWORD>(Unsorted::CurrentFrame)-pose.start)/sequences[static_cast<int>(pose.sequence)].ticks;
}
void tick() {
    for(auto it=playing.begin();it!=playing.end();) {
        TargetClass handle;
        handle.m_RTTI=static_cast<unsigned char>(AbstractType::Abstract);
        handle.m_ID=it->first;
        auto unit=abstract_cast<InfantryClass*>(handle.As_Techno());
        if(unit) unit->MarkForRedraw();
        if(!alive(unit) || unit->InLimbo || frame(it->second)>=static_cast<unsigned>(frameCount(unit,it->second.sequence)))
            it=playing.erase(it);
        else ++it;
    }
}
}
