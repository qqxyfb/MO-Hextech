// R03/R04：场景判定、席位映射、只读帧序与战局事实转换（不向引擎提交资金/单位变化）。
#include "hex/starfall/HexRuntime.h"
#include "hex/catalog/Catalog.h"
#include "hex/world/FactsTracker.h"

#include <Windows.h>
#include <Unsorted.h>
#include <ScenarioClass.h>
#include <SessionClass.h>
#include <HouseClass.h>
#include <HouseTypeClass.h>
#include <BuildingClass.h>
#include <UnitClass.h>
#include <AircraftClass.h>
#include <MapClass.h>
#include <TechnoClass.h>

#include <cstdint>
#include <cstring>
#include <exception>
#include <fstream>
#include <map>
#include <memory>
#include <sstream>
#include <string>
#include <vector>

namespace HexRuntime {
namespace {

enum class State { Idle, Active, Disabled };

struct FrameStats {
    bool started = false;
    int zero = 0;
    int last = 0;
    unsigned long long ticks = 0;
    unsigned long long duplicates = 0;
    unsigned long long gaps = 0;
    unsigned pauses = 0;
    unsigned long long lastSummaryTick = 0;
};

State gState = State::Idle;
bool gPaused = false;
bool gPending = false;
bool gPendingLoad = false;
bool gLoadReset = false;
FrameStats gFrames;

std::shared_ptr<hex::Catalog> gCatalog;
std::unique_ptr<hex::FactsTracker> gTracker;
std::unique_ptr<hex::CardSession> gSession;
std::ofstream gRecord;

void log(const std::string& message) {
    std::ofstream out("HEXCore.log", std::ios::app);
    out << "HEXCore: " << message << "\n";
}

std::string safeText(const char* text) {
    if (!text || reinterpret_cast<std::uintptr_t>(text) < 0x10000) return "?";
    std::string value(text);
    if (value.size() > 120) value.resize(120);
    for (char& c : value)
        if (static_cast<unsigned char>(c) < 0x20) c = '?';
    return value.empty() ? "?" : value;
}

std::string trim(const std::string& s) {
    const auto first = s.find_first_not_of(" \t\r\n");
    if (first == std::string::npos) return {};
    return s.substr(first, s.find_last_not_of(" \t\r\n") - first + 1);
}

std::string lower(std::string s) {
    for (char& c : s)
        if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
    return s;
}

std::uint32_t stateDigest(const std::string& bytes) {
    std::uint32_t h = 2166136261u;
    for (unsigned char c : bytes) h = (h ^ c) * 16777619u;
    return h;
}

struct ConfigResult {
    bool enabled = true;
    bool ok = false;
    std::string reason;
    std::shared_ptr<hex::Catalog> catalog;
};

// Reads HEXCore.ini from the game directory. An optional [HX.Match] section carries
// runtime switches (Enabled=0/1) and is removed before the card catalog is parsed.
ConfigResult loadConfig() {
    ConfigResult result;
    std::ifstream in("HEXCore.ini", std::ios::binary);
    if (!in) {
        result.reason = "missing HEXCore.ini";
        return result;
    }
    std::ostringstream buffer;
    buffer << in.rdbuf();
    std::string text = buffer.str();
    if (text.size() >= 3 && static_cast<unsigned char>(text[0]) == 0xEF &&
        static_cast<unsigned char>(text[1]) == 0xBB && static_cast<unsigned char>(text[2]) == 0xBF)
        text.erase(0, 3);
    std::istringstream lines(text);
    std::string line, catalog;
    bool inMatch = false;
    while (std::getline(lines, line)) {
        std::string trimmed = trim(line.substr(0, line.find(';')));
        if (!trimmed.empty() && trimmed.front() == '[' && trimmed.back() == ']') {
            inMatch = lower(trim(trimmed.substr(1, trimmed.size() - 2))) == "hx.match";
            if (inMatch) continue;
        }
        if (inMatch) {
            const auto eq = trimmed.find('=');
            if (eq != std::string::npos) {
                const auto key = lower(trim(trimmed.substr(0, eq)));
                const auto value = lower(trim(trimmed.substr(eq + 1)));
                if (key == "enabled")
                    result.enabled = !(value == "0" || value == "no" || value == "false");
            }
            continue;
        }
        catalog += line;
        catalog += '\n';
    }
    if (!result.enabled) {
        result.ok = true;
        result.reason = "switch";
        return result;
    }
    try {
        std::istringstream ini(catalog);
        result.catalog = std::make_shared<hex::Catalog>(hex::Catalog::parse(ini));
        result.ok = true;
    } catch (const std::exception& e) {
        result.reason = std::string("invalid HEXCore.ini: ") + e.what();
    }
    return result;
}

std::array<std::string, 3> nodeTypesFor(const char* countryId) {
    static const std::map<std::string, std::array<std::string, 3>> table = {
        {"UnitedStates", {"GAMERC", "GATECH", "GAOREP"}},
        {"Europeans", {"GASCEA", "GATECH", "GAOREP"}},
        {"Pacific", {"GASCPF", "GATECH", "GAOREP"}},
        {"USSR", {"NARADR", "NATECHR", "NAINDP"}},
        {"Latin", {"NARADR", "NATECHC", "NAINDP"}},
        {"Chinese", {"NARADR", "NATEK", "NAINDP"}},
        {"PsiCorps", {"YATECH", "YAPVLT", "NACLON"}},
        {"ScorpionCell", {"YATECH", "YACVLT", "NACLON"}},
        {"Headquaters", {"YATECH", "YAGVLT", "NACLON"}},
        {"Guild1", {"FACYBR", "FACYBR_B", "FAREPR"}},
        {"Guild2", {"FACLDP", "FACLDP_B", "FAREPR"}},
        {"Guild3", {"FANANO", "FANANO_B", "FAREPR"}},
    };
    if (!countryId) return {};
    const auto it = table.find(countryId);
    return it == table.end() ? std::array<std::string, 3>{} : it->second;
}

bool isConstructionYard(const std::string& type) {
    return type == "GACNST" || type == "NACNST" || type == "YACNST" || type == "FACNST";
}

std::string sessionDigestHex() {
    if (!gSession) return "0";
    std::ostringstream s;
    s << std::hex << stateDigest(gSession->save());
    return s.str();
}

void logFrameSummary(const char* tag) {
    std::ostringstream s;
    s << tag << " zero=" << gFrames.zero << " last=" << gFrames.last
      << " ticks=" << gFrames.ticks << " duplicates=" << gFrames.duplicates
      << " gaps=" << gFrames.gaps << " pauses=" << gFrames.pauses
      << " digest=" << sessionDigestHex();
    log(s.str());
    if (gRecord.is_open()) {
        gRecord << "D " << sessionDigestHex() << " " << gFrames.last << "\n";
        gRecord.flush();
    }
}

void closeSession() {
    gTracker.reset();
    gSession.reset();
    gCatalog.reset();
    if (gRecord.is_open()) gRecord.close();
}

void teardown(const char* reason) {
    if (gState == State::Active) logFrameSummary(reason);
    gState = State::Idle;
    gPaused = false;
    gFrames = FrameStats{};
    closeSession();
}

void disable(const std::string& reason) {
    gState = State::Disabled;
    gPaused = false;
    gFrames = FrameStats{};
    closeSession();
    log("match disabled reason=" + reason);
}

void recordFrame(int frame, const std::vector<hex::Facts>& facts) {
    if (!gRecord.is_open()) return;
    gRecord << "F " << frame << " " << facts.size();
    for (const auto& f : facts) {
        const int mask = (f.nodes[0] ? 1 : 0) | (f.nodes[1] ? 2 : 0) | (f.nodes[2] ? 4 : 0);
        gRecord << " " << (f.active ? 1 : 0) << " " << f.team << " " << f.balance << " " << mask << " " << f.losses.size();
        for (const auto& l : f.losses) {
            gRecord << " " << (l.building ? 1 : 0) << " " << l.maximumHealth << " " << l.paid << " "
                    << l.x << " " << l.y << " " << (l.aircraft ? 1 : 0) << " " << (l.fighter ? 1 : 0)
                    << " " << (l.epic ? 1 : 0) << " " << (l.t3 ? 1 : 0) << " "
                    << (l.type.empty() ? std::string("-") : l.type);
        }
    }
    gRecord << "\n";
    if (gFrames.ticks % 15 == 0) gRecord.flush();
}

hex::WorldSnapshot sampleWorld() {
    hex::WorldSnapshot snap;
    std::vector<HouseClass*> houses;
    std::map<int, int> ownerMap;
    for (int i = 0; i < HouseClass::Array.Count; ++i) {
        HouseClass* h = HouseClass::Array.GetItem(i);
        if (!h || !h->Type || h->IsObserver() || h->IsNeutral()) continue;
        ownerMap[h->ArrayIndex] = int(houses.size());
        houses.push_back(h);
    }
    for (size_t i = 0; i < houses.size(); ++i) {
        HouseClass* h = houses[i];
        hex::WorldHouse wh;
        wh.active = !h->Defeated && !h->LostConnection;
        int team = -1;
        for (size_t j = 0; j < houses.size(); ++j) {
            if (j == i || !h->IsAlliedWith(houses[j])) continue;
            const int low = int(i < j ? i : j);
            team = team < 0 ? low : (team < low ? team : low);
        }
        wh.team = team;
        wh.balance = static_cast<std::int64_t>(h->Available_Money());
        wh.nodeTypes = nodeTypesFor(h->Type->ID);
        snap.houses.push_back(wh);
    }
    auto add = [&](TechnoClass* t, hex::ObjectKind kind, bool aircraft, bool fighter) {
        if (!t || !t->IsAlive || !t->Owner || !t->GetTechnoType()) return;
        const auto it = ownerMap.find(t->Owner->ArrayIndex);
        if (it == ownerMap.end()) return;
        TechnoTypeClass* type = t->GetTechnoType();
        if (!type->ID || !type->ID[0]) return;
        hex::WorldObject o;
        o.uniqueId = t->UniqueID;
        o.kind = kind;
        o.type = type->ID;
        o.owner = it->second;
        o.maxHealth = type->Strength;
        o.paid = type->GetActualCost(t->Owner);
        CellStruct cell{0, 0};
        if (CellClass* at = MapClass::Instance.TryGetCellAt(t->GetCoords())) cell = at->MapCoords;
        o.x = cell.X;
        o.y = cell.Y;
        o.aircraft = aircraft;
        o.fighter = fighter;
        o.constructionYard = kind == hex::ObjectKind::Building && isConstructionYard(o.type);
        snap.objects.push_back(o);
    };
    for (BuildingClass* b : BuildingClass::Array) add(b, hex::ObjectKind::Building, false, false);
    for (UnitClass* u : UnitClass::Array) add(u, hex::ObjectKind::Vehicle, false, false);
    for (AircraftClass* a : AircraftClass::Array) {
        if (!a) continue;
        const bool fighter = a->Type && a->Type->Fighter;
        add(a, hex::ObjectKind::Aircraft, true, fighter);
    }
    return snap;
}

void activateScenario() {
    gFrames = FrameStats{};
    gPaused = false;
    const bool load = gPendingLoad;
    gPendingLoad = false;

    const GameMode mode = SessionClass::Instance.GameMode;
    if (mode == GameMode::Campaign) {
        disable("campaign");
        return;
    }
    if (mode == GameMode::LAN || mode == GameMode::Internet) {
        disable("multiplayer");
        return;
    }
    if (mode != GameMode::Skirmish) {
        disable("mode=" + std::to_string(static_cast<unsigned>(mode)));
        return;
    }
    ConfigResult config = loadConfig();
    if (!config.enabled) {
        disable("switch");
        return;
    }
    if (!config.ok) {
        disable("config:" + config.reason);
        return;
    }
    const int seed = Game::Seed;
    if (seed == 0) {
        disable("seed=0");
        return;
    }
    if (!HouseClass::CurrentPlayer || HouseClass::CurrentPlayer->IsObserver()) {
        disable("observer");
        return;
    }

    std::vector<std::string> mapping;
    unsigned seats = 0, humans = 0;
    for (int i = 0; i < HouseClass::Array.Count; ++i) {
        HouseClass* house = HouseClass::Array.GetItem(i);
        if (!house || !house->Type || house->IsObserver() || house->IsNeutral()) continue;
        if (seats >= 8) {
            disable("houses>8");
            return;
        }
        std::ostringstream entry;
        entry << seats << ":" << house->ArrayIndex << ":" << (house->Type->ID ? house->Type->ID : "?")
              << ":" << (house->IsHumanPlayer ? "human" : "ai");
        mapping.push_back(entry.str());
        if (house->IsHumanPlayer) ++humans;
        ++seats;
    }
    if (seats == 0) {
        disable("houses=0");
        return;
    }
    if (humans != 1) {
        disable(humans == 0 ? "no-human" : "multi-human");
        return;
    }

    gCatalog = config.catalog;
    hex::Match match;
    match.seed = seed;
    match.houses = seats;
    gTracker = std::make_unique<hex::FactsTracker>();
    gSession = std::make_unique<hex::CardSession>(*gCatalog, match);
    gLoadReset = true;
    if (gRecord.is_open()) gRecord.close();
    gRecord.open("HEXCore.facts", std::ios::binary | std::ios::trunc);
    if (gRecord.is_open()) {
        gRecord << "HXF1 " << seed << " " << seats << " " << gCatalog->fingerprint() << " " << gCatalog->all().size() << "\n";
        gRecord.flush();
    }

    gState = State::Active;
    std::ostringstream s;
    s << "match active kind=" << (load ? "load" : "new") << " mode=Skirmish seed=" << seed
      << " houses=" << seats << " config_cards=" << gCatalog->all().size()
      << " fingerprint=" << gCatalog->fingerprint() << " map=[";
    for (size_t i = 0; i < mapping.size(); ++i) {
        if (i) s << ",";
        s << mapping[i];
    }
    s << "]";
    log(s.str());
}

} // namespace

void onStartScenarioRequest(const char* fileName, bool briefing, int campaignIndex) {
    if (gState == State::Active) teardown("scenario restart");
    gPending = true;
    gPendingLoad = false;
    log("request startScenario file=" + safeText(fileName) +
        " briefing=" + (briefing ? "1" : "0") + " campaign=" + std::to_string(campaignIndex));
}

void onLoadGameRequest(const char* fileName) {
    if (gState == State::Active) teardown("scenario restart");
    gPending = true;
    gPendingLoad = true;
    log("request loadGame file=" + safeText(fileName));
}

void onSaveGameRequest(const char* fileName) {
    log("request saveGame file=" + safeText(fileName));
}

void onPause() {
    if (gState != State::Active) return;
    if (!gPaused) {
        gPaused = true;
        ++gFrames.pauses;
    }
    log("paused frame=" + std::to_string(Unsorted::CurrentFrame));
}

void onResume() {
    if (gState != State::Active) return;
    gPaused = false;
    log("resumed frame=" + std::to_string(Unsorted::CurrentFrame));
}

void onFrame() {
    if (gPending) {
        gPending = false;
        activateScenario();
    }
    if (gState != State::Active) return;
    if (gPaused) return; // 暂停期间不推进计时
    const int current = Unsorted::CurrentFrame;
    try {
        if (gTracker && gSession) {
            hex::WorldSnapshot snap = sampleWorld();
            snap.loadReset = gLoadReset;
            gLoadReset = false;
            const hex::WorldResult result = gTracker->step(snap);
            for (const auto& note : result.notes) log("fact " + note.text);
            gSession->step(result.facts); // R04 只读影子会话：不向引擎提交资金/单位
            recordFrame(current, result.facts);
        }
    } catch (const std::exception& e) {
        log(std::string("adapter error: ") + e.what());
        teardown("scenario error");
        return;
    }
    if (!gFrames.started) {
        gFrames.started = true;
        gFrames.zero = current;
        gFrames.last = current;
        gFrames.ticks = 1;
        gFrames.lastSummaryTick = 1;
        log("frames zero=" + std::to_string(current));
        return;
    }
    ++gFrames.ticks;
    if (current == gFrames.last) {
        ++gFrames.duplicates;
    } else if (current > gFrames.last + 1) {
        gFrames.gaps += static_cast<unsigned long long>(current - gFrames.last - 1);
    } else if (current < gFrames.last) {
        log("frames reset last=" + std::to_string(gFrames.last) + " current=" + std::to_string(current));
    }
    gFrames.last = current;
    if (gFrames.ticks - gFrames.lastSummaryTick >= 900) {
        gFrames.lastSummaryTick = gFrames.ticks;
        logFrameSummary("frames");
    }
}

void onMainLoop() {
    if (gState == State::Active && !Unsorted::ScenarioStarted && gFrames.ticks > 0) {
        teardown("scenario exit");
    }
}

} // namespace HexRuntime
