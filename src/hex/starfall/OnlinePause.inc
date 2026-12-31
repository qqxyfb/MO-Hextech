// Included by HexRuntime.cpp. Never enter the offline MiniLoop: the original
// multiplayer scheduler must keep pumping chat, heartbeats and the DoList.
bool beginPauseTick() {
    return gPauseClock.beginTick(gMatchPause.paused);
}

bool endPauseTick() {
    return gPauseClock.finishTick();
}

namespace {
struct ScopedFrame {
    int saved=Unsorted::CurrentFrame;
    explicit ScopedFrame(int frame) { Unsorted::CurrentFrame=frame; }
    ~ScopedFrame() { Unsorted::CurrentFrame=saved; }
};
bool dispatchingNetwork=false;
}

// The engine normally shares one clock between its simulation and scheduler.
// After the first frozen tick, dispatch using the uninterrupted wire frame.
bool dispatchPauseNetwork() {
    if(!gPauseClock.offset) return false;
    ScopedFrame clock(gPauseClock.networkFrame(Unsorted::CurrentFrame));
    dispatchingNetwork=true;
    reinterpret_cast<void(__cdecl*)()>(0x647260)();
    dispatchingNetwork=false;
    return true;
}

// 637550 drains the native route queue and calls 652230 to timestamp
// each next leg. A world timestamp would already be late in the DoList.
bool dispatchPausePlans() {
    using Flush=hex::net::PauseClock::PlanFlush;
    const auto mode=gPauseClock.planFlush();
    if(mode==Flush::Native) return false;
    if(mode==Flush::Hold) return true;
    ScopedFrame clock(gPauseClock.networkFrame(Unsorted::CurrentFrame));
    reinterpret_cast<void(__cdecl*)()>(0x637550)();
    return true;
}

// Execute synchronized commands on world time (e.g. starting a production
// timer). Do not expose the scheduler's frame offset to weapons or scripts.
bool dispatchPauseEvent(void* event) {
    if(!dispatchingNetwork) return false;
    ScopedFrame clock(Unsorted::CurrentFrame-gPauseClock.offset);
    reinterpret_cast<void(__thiscall*)(void*)>(0x4C6CB0)(event);
    return true;
}

static bool pauseParticipant(hex::House seat) {
    if(gState!=State::Active || seat>=gHouses.size()) return false;
    const auto* player=gHouses[seat];
    return player && player->IsHumanPlayer && !player->Defeated && !player->IsObserver();
}

static bool ownsPauseKey() {
    return gMatchPause.enabled && gState==State::Active && gSync.ready() &&
        Unsorted::ScenarioStarted && !Unsorted::SpecialDialog && Game::IsActive;
}

static void requestPause() {
    if(gF5Down) return;
    gF5Down=true;
    if(MessageListClass::Instance.IsEdit || GetForegroundWindow()!=Game::hWnd ||
       !gMatchPause.eligible(gSync,gLocal,pauseParticipant(gLocal))) return;
    if(!sendDraft(gMatchPause.request(gSync)))
        MessageListClass::Instance.PrintMessage(L"暂停请求未发送，请重试。",60,-1,true);
}

// Native key queue fallback for input paths that bypass WM_KEYDOWN.
void filterPauseKey(unsigned long* key) {
    if(!key || (*key & 0x7ffu)!=VK_F5 || !ownsPauseKey()) return;
    const bool released=(*key & 0x800u)!=0;
    *key=0;
    if(!released) requestPause();
}

static void receivePause(hex::House seat,hex::net::Packet packet) {
    if(!gMatchPause.accept(gSync,seat,pauseParticipant(seat),packet)) return;
    const auto* name=gHouses[seat]->UIName;
    std::wstring message(name,wcsnlen_s(name,20));
    if(message.empty()) message=L"玩家"+std::to_wstring(seat+1);
    message+=gMatchPause.paused?L" 暂停了游戏。":L" 取消了暂停。";
    MessageListClass::Instance.PrintMessage(message.c_str(),60,-1,true);
    logNet(std::string(gMatchPause.paused?"pause":"resume")+" seat="+std::to_string(seat)+
        " generation="+std::to_string(packet.sequence)+" world="+std::to_string(Unsorted::CurrentFrame)+
        " wire="+std::to_string(gPauseClock.networkFrame(Unsorted::CurrentFrame)));
}

// Run after synchronized skill events, before object logic. The native queue
// already delivered each event, so never resend it to the other peers.
static void resumePlans() {
    if(gHeldPlans.empty()) return;
    hex::net::resumePlans(gHeldPlans,[](EventClass& e) {
        return e.Type==EventType::MegaMission && e.MegaMission.PlanningState==PlanningOrderState::Executing &&
            timeStopActive() && timeStopped(e.MegaMission.Whom.As_Techno());
    },[](EventClass& e) {
        reinterpret_cast<void(__thiscall*)(EventClass*)>(0x4C6CB0)(&e);
    });
}

// Block gameplay before Starfall's order handlers. Do not filter transport,
// chat, surrender, departure, or the control packet needed to resume.
bool blockGameplayOrder(void* ptr) {
    if(!ptr || (!gPauseClock.frozen && !timeStopActive())) return false;
    auto& e=*static_cast<EventClass*>(ptr);
    const bool route=e.Type==EventType::MegaMission && e.MegaMission.PlanningState!=PlanningOrderState::None;
    if(gPauseClock.frozen && (route || e.Type==EventType::PlanConnect ||
       e.Type==EventType::PlanCommit || e.Type==EventType::PlanNodeDelete)) {
        gHeldPlans.emplace_back(e);
        return true;
    }
    if(!gPauseClock.frozen) {
        // Same payload layout as Taunt::blocksOrder. Only inspect the
        // actor, never the target. Keep a leg already issued by a route.
        switch(e.Type) {
        case EventType::MegaMission: case EventType::MegaMissionF: case EventType::Idle:
        case EventType::Scatter: case EventType::Deploy: case EventType::Detonate:
        case EventType::Sell: case EventType::Archive: case EventType::PowerOn: case EventType::PowerOff:
        case EventType::PlanConnect: case EventType::PlanNodeDelete:
            if(!timeStopped(e.MegaMission.Whom.As_Techno())) return false;
            if(route && e.MegaMission.PlanningState==PlanningOrderState::Executing)
                gHeldPlans.emplace_back(e);
            return true;
        default: return false;
        }
    }
    switch(e.Type) {
    case EventType::Place:
        // Draft commands already in flight are settled by the next world tick.
        return !hex::net::owns(unsigned(e.Place.RTTIType));
    case EventType::PowerOn: case EventType::PowerOff: case EventType::Ally:
    case EventType::MegaMission: case EventType::MegaMissionF: case EventType::Idle:
    case EventType::Scatter: case EventType::Deploy: case EventType::Detonate:
    case EventType::Produce: case EventType::Suspend: case EventType::Abandon:
    case EventType::Primary: case EventType::SpecialPlace: case EventType::Repair:
    case EventType::Sell: case EventType::SellCell: case EventType::Special:
    case EventType::AbandonAll: case EventType::AllCheer: return true;
    default: return false;
    }
}
