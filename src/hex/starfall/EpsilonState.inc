// World state uses engine IDs and simulation frames only. Recreated on scenario reset.
struct EpsilonUnit {
    using Tick=hex::Frame;
    hex::epsilon::Shields shields;
    WeaponStruct mounts[2]{};
    CellStruct cell{};
    int radius=0; Tick nextPulse=0;
    int owner=-1,capacity=-1,charge=0,reload=0,ammo=-1,raid=-1,form=0;
    int baseRegen=0,baseReload=0;
    bool detonate=false,platform=false;
    bool beast=false,fortress=false,cloak=false,larva=false,wing=false,full=false;
    bool submerged=false,landing=false,manifest=false,clone=false,copy=false,hidden=false;
    bool volley=false,extra=false,boost=false,initialized=false,stolen=false,blast=false;
    hex::Key master=0,target=0,shieldAnim=0,magnetAnim=0;
    Tick lastDamage=0,lastFire=-10000,ready=0,relay=0,returnAt=0,expire=0,hide=0;
    Tick exit=0,repair=0,nextHeal=0,nextArmor=0,rage=0,hunt=0,field=0,exposed=0;
    Tick nextBurst=0,nextGuard=0,guard=0,rocket=0,swift=0,barrage=0,slowReady=0;
    bool vortex=false,haze=false;
    Tick garrison=0,shotBonus=0,grounded=0,airReload=0,cloakUntil=0,attackAt=0;
    hex::epsilon::DomeAmbush ambush;
    Tick stormEnd=0;
    std::array<Tick,2> omegaReady{};
    int release=-1,recipient=-1;
    struct Mark { Tick air=0,oxidized=0,dissolve=0,ruin=0; };
    std::array<Mark,8> marks{};
    std::string lastWarhead;
    int cause=-1;
    // Independent stealth source for HX_E_STL_11. Never reuse hide/cloakUntil.
    hex::epsilon::StillClock stillClock;
    bool stillCloak=false,cardCloakApplied=false;
    CoordStruct stillPos{};
    bool stillPosValid=false;
};
struct EpsilonWorld {
    using Tick=hex::Frame;
    bool active=false;
    std::set<hex::Key> charged;
    std::set<Armor> yuriGroundArmor;
    struct Seat {
        int licenses=0,limits=0;
        std::vector<Tick> wings;
        int lastRaid=-1;
        std::array<hex::epsilon::OmegaChoice,2> omega{};
        std::vector<hex::Key> emitters,fleet,libras;
    };
    std::array<Seat,8> seats;
    enum Kind { Magnetic, Vortex, Nightmare, Suppression, Storm };
    struct Zone {
        Kind kind;int h;CellStruct cell;Tick end;
        hex::Key excluded=0,animation=0;
        Tick nextVisual=0;
        std::vector<hex::Key> extraAnims;
    };
    struct Spawn { int h;CellStruct cell;Tick life;bool larva=false,explode=false; };
    struct Mutation { int h;CellStruct cell;Tick end;hex::Key shooter;bool mine; };
    struct Blast { int h;CellStruct cell;hex::Key source;const char* wh;int damage; };
    struct Domination { int h;CellStruct cell;Tick start;hex::Key building;bool fired=false;std::vector<std::pair<hex::Key,int>> controlled; };
    std::vector<Zone> zones;
    std::vector<Spawn> spawns;
    std::vector<Blast> blasts;
    std::vector<Mutation> mutations;
    std::vector<Domination> dominations;
    std::vector<std::pair<hex::Key,hex::Key>> copies;
    std::vector<std::pair<int,hex::Key>> flights;
    std::map<hex::Key,std::pair<int,hex::Frame>> salvos;
    std::map<std::pair<hex::Key,hex::Frame>,std::pair<hex::Key,int>> hits;
    struct QuietEmitter { hex::Key key;int h;CellStruct cell;int radius;bool haze; };
    std::vector<QuietEmitter> quietEmitters;
};
static EpsilonWorld epsilonWorld;
// Rebuilt/updated by frame simulation. Only card-owned sources, never shared type flags.
static std::set<hex::Key> cardCloakableIds;
static int gMindPeriodicDepth=0,gMindPaybackDepth=0;
struct MindPeriodicScope {
    MindPeriodicScope() { ++gMindPeriodicDepth; }
    ~MindPeriodicScope() { --gMindPeriodicDepth; }
};
struct MindPaybackScope {
    MindPaybackScope() { ++gMindPaybackDepth; }
    ~MindPaybackScope() { --gMindPaybackDepth; }
};
static std::map<hex::Key,std::pair<hex::Key,int>> fixedStepKeys;
struct MindPaySnapshot {
    TechnoClass* victim=nullptr;
    hex::Key controller=0,source=0;
    int srcSeat=-1,before=0;
    std::vector<hex::Key> nodes;
};
static std::map<unsigned long,MindPaySnapshot> mindSnapshots;
struct MindPayJob {
    hex::Key controller=0,source=0;
    int srcSeat=-1,amount=0;
    std::vector<hex::Key> nodes;
};
static std::vector<MindPayJob> mindPayJobs;
static void resetEpsilonExtraState() {
    cardCloakableIds.clear();
    fixedStepKeys.clear();
    mindSnapshots.clear();
    mindPayJobs.clear();
    gMindPeriodicDepth=0;gMindPaybackDepth=0;
}
