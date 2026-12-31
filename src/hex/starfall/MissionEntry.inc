// Shared by native startup, cold restore and the simulated mission worlds.
// Files are read through CCFileClass in game so expansions and overrides use
// the same bytes as the engine, never just an on-disk filename.
template<class FileMatches>
static bool missionPlan(ScenarioClass* scenario, HouseClass* player, bool load, const std::string& request,
                        std::istream& settings, unsigned seed, FileMatches fileMatches,
                        MissionState& state, hex::Match& match) {
    if(!scenario || !missionController(player) || !player->Type) return false;
    const auto file=std::string(scenario->FileName,strnlen(scenario->FileName,sizeof(scenario->FileName)));
    const auto house=std::string(player->PlainName,strnlen(player->PlainName,sizeof(player->PlainName)));
    const auto key=hex::campaign::normalized(file);
    const auto* row=hex::campaign::lookup(key);
    if(!row && key!=MissionPolicy::map) return false;
    if(row && !hex::campaign::allowsMap(settings,key)) return false;
    const auto index=row?row->houseIndex:0;
    const auto side=row?row->side:0;
    const auto country=row?row->country:"UnitedStates";
    const auto crc=row?row->crc:MissionPolicy::checksum;
    if(index<0 || player->ArrayIndex!=index || index>=HouseClass::Array.Count ||
       HouseClass::Array.GetItem(index)!=player ||
       (!load && hex::campaign::normalized(request)!=key) ||
       scenario->Difficulty1>2 ||
       side<0 || side>3 || player->Type->SideIndex!=side || std::string_view(player->Type->ID)!=country ||
       house!=(row?row->house:MissionPolicy::house) ||
       !fileMatches(key.c_str(),row?row->bytes:MissionPolicy::bytes,crc) ||
       !fileMatches("rulesmo.ini",2290353,0x70B6AECFu)) return false;
    for(auto* other:HouseClass::Array)
        if(other && other!=player && other->IsHumanPlayer) return false;
    if(row) {
        if(!state.trial.prepare(*row,scenario->Difficulty1,state.policy)) return false;
    } else if(!MissionPolicy::parse(settings,state.policy)) return false;
    match={};
    match.campaign=true;
    match.campaignFixed=row!=nullptr;
    match.seed=seed ? seed : crc;
    constexpr const char* factions[]={"Allied","Soviet","Epsilon","Foehn"};
    match.sides={side}; match.factions={factions[side]};
    match.subfactions={hex::campaign::subfaction(country)};
    match.campaignId=key+"/"+std::to_string(crc)+"/70B6AECF/"+std::to_string(index)+
        "/"+std::to_string(scenario->Difficulty1)+"/"+std::to_string(state.policy.fingerprint);
    return true;
}

// A saved offer is evidence that entry has already happened. Live models
// may have died or changed hands, but the lock and story witnesses cannot
// be missing. A pristine native restart has no observations at all.
static bool missionHistory(const hex::campaign::Trial& trial,const hex::campaign::Snapshot& saved,
                           const hex::CardSession& session) {
    using Story=hex::campaign::Story;
    const auto* row=trial.row;
    const std::string_view key=row ? row->map : MissionPolicy::map;
    const bool trigger=row && std::string_view(row->entryGroups).find("__TRIGGER_")!=std::string_view::npos;
    if(!Story::valid(key,saved.observations,trigger)) return false;
    if(session.frame()<0) return !saved.sawLock && !saved.observations && !session.view(0).offerSerial;
    if(!session.view(0).offerSerial && !(session.campaignReadyMask() & 1u)) return true;
    if((!row || (row->lockMask & trial.difficulty)) && !saved.sawLock) return false;
    unsigned required=trigger ? Story::stagedTrigger : 0;
    if(key=="EDILEMMA.MAP") required|=Story::reactorsSeen|Story::nextObjective;
    if(key=="AHYST.MAP") required|=Story::spireVisited;
    if(key=="EBREED.MAP") required|=Story::yardRecaptured;
    return (saved.observations & required)==required;
}
