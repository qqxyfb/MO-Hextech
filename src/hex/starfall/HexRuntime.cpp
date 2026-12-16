// R03/R04/R05：场景判定、席位映射、只读帧序、战局事实转换与整帧命令提交。
#include "hex/starfall/HexRuntime.h"
#include "hex/catalog/Catalog.h"
#include "hex/world/FactsTracker.h"
#include "hex/integration/FrameDriver.h"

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

#include <algorithm>
#include <cstdint>
#include <cstring>
#include <exception>
#include <fstream>
#include <map>
#include <memory>
#include <set>
#include <sstream>
#include <string>
#include <tuple>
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
std::unique_ptr<hex::FrameDriver> gDriver;
std::ofstream gRecord;
std::vector<HouseClass*> gHouses;
std::vector<hex::Facts> gFrameFacts;

struct TestCommand {
    std::int64_t frame = 0;
    hex::Intent intent;
    bool autoRef = false;
};
std::vector<TestCommand> gTestCommands;
size_t gTestCursor = 0;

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

const char* opName(hex::Operation op) {
    switch (op) {
    case hex::Operation::Open: return "Open";
    case hex::Operation::Reroll: return "Reroll";
    case hex::Operation::Pick: return "Pick";
    case hex::Operation::Buy: return "Buy";
    case hex::Operation::Gift: return "Gift";
    case hex::Operation::Return: return "Return";
    }
    return "?";
}

const char* resultName(hex::Result r) {
    switch (r) {
    case hex::Result::Ok: return "Ok";
    case hex::Result::Duplicate: return "Duplicate";
    case hex::Result::NotActive: return "NotActive";
    case hex::Result::Invalid: return "Invalid";
    case hex::Result::Stale: return "Stale";
    case hex::Result::NoFunds: return "NoFunds";
    case hex::Result::Cooldown: return "Cooldown";
    case hex::Result::Used: return "Used";
    }
    return "?";
}

const char* advanceName(hex::Advance a) {
    switch (a) {
    case hex::Advance::Applied: return "Applied";
    case hex::Advance::Disabled: return "Disabled";
    case hex::Advance::Duplicate: return "Duplicate";
    case hex::Advance::Gap: return "Gap";
    case hex::Advance::Rejected: return "Rejected";
    case hex::Advance::Busy: return "Busy";
    }
    return "?";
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
    if (!gDriver) return "0";
    std::ostringstream s;
    s << std::hex << stateDigest(gDriver->current().save());
    return s.str();
}

void logFrameSummary(const char* tag) {
    const std::int64_t driverFrame = static_cast<std::int64_t>(gFrames.last) - gFrames.zero;
    std::ostringstream s;
    s << tag << " zero=" << gFrames.zero << " last=" << gFrames.last
      << " ticks=" << gFrames.ticks << " duplicates=" << gFrames.duplicates
      << " gaps=" << gFrames.gaps << " pauses=" << gFrames.pauses
      << " digest=" << sessionDigestHex();
    log(s.str());
    if (gRecord.is_open()) {
        gRecord << "D " << sessionDigestHex() << " " << driverFrame << "\n";
        gRecord.flush();
    }
}

void closeSession() {
    gTracker.reset();
    gDriver.reset();
    gCatalog.reset();
    gHouses.clear();
    gFrameFacts.clear();
    gTestCommands.clear();
    gTestCursor = 0;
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

void loadTestCommands() {
    gTestCommands.clear();
    gTestCursor = 0;
    std::ifstream in("HEXCore.testcmds");
    if (!in) return;
    std::string line;
    while (std::getline(in, line)) {
        const auto hash = line.find('#');
        if (hash != std::string::npos) line.resize(hash);
        std::istringstream ss(line);
        std::vector<std::string> tokens;
        for (std::string token; ss >> token;) tokens.push_back(token);
        if (tokens.size() < 5) continue;
        try {
            TestCommand tc;
            tc.frame = std::stoll(tokens[0]);
            tc.intent.house = static_cast<hex::House>(std::stoul(tokens[1]));
            tc.intent.sequence = static_cast<hex::Key>(std::stoul(tokens[2]));
            const std::string op = lower(tokens[3]);
            if (op == "open") tc.intent.op = hex::Operation::Open;
            else if (op == "reroll") tc.intent.op = hex::Operation::Reroll;
            else if (op == "pick") tc.intent.op = hex::Operation::Pick;
            else if (op == "buy") tc.intent.op = hex::Operation::Buy;
            else if (op == "gift") tc.intent.op = hex::Operation::Gift;
            else if (op == "return") tc.intent.op = hex::Operation::Return;
            else continue;
            tc.intent.argument = static_cast<unsigned>(std::stoul(tokens[4]));
            if (tokens.size() >= 7) {
                tc.intent.token = static_cast<hex::Key>(std::stoul(tokens[5]));
                tc.intent.version = static_cast<hex::Key>(std::stoul(tokens[6]));
                tc.autoRef = false;
            } else {
                tc.autoRef = true;
            }
            for (size_t i = 7; i < tokens.size(); ++i) tc.intent.targets.push_back(tokens[i]);
            gTestCommands.push_back(std::move(tc));
        } catch (...) {
            log("testcmd parse error: " + line);
        }
    }
    std::stable_sort(gTestCommands.begin(), gTestCommands.end(), [](const TestCommand& a, const TestCommand& b) {
        return std::tie(a.frame, a.intent.house, a.intent.sequence) < std::tie(b.frame, b.intent.house, b.intent.sequence);
    });
}

std::vector<hex::Intent> collectCommands(std::int64_t driverFrame) {
    std::vector<hex::Intent> commands;
    std::set<hex::House> seen;
    while (gTestCursor < gTestCommands.size()) {
        const TestCommand& tc = gTestCommands[gTestCursor];
        if (tc.frame < driverFrame) {
            ++gTestCursor; // 暂停或未激活帧的命令不补发
            continue;
        }
        if (tc.frame > driverFrame) break;
        ++gTestCursor;
        if (seen.count(tc.intent.house)) {
            log("cmd rejected frame=" + std::to_string(driverFrame) + " house=" + std::to_string(tc.intent.house) +
                " seq=" + std::to_string(tc.intent.sequence) + " reason=multiple-per-frame");
            continue;
        }
        seen.insert(tc.intent.house);
        hex::Intent it = tc.intent;
        if (tc.autoRef && gDriver && it.house < gHouses.size()) {
            const auto& state = gDriver->current().view(it.house);
            if (!state.queue.empty()) it.token = state.queue.front().id;
            it.version = state.offer.version;
        }
        commands.push_back(std::move(it));
    }
    return commands;
}

void recordFrame(std::int64_t frame, const std::vector<hex::Intent>& commands, const std::vector<hex::Facts>& facts) {
    if (!gRecord.is_open()) return;
    if (!commands.empty()) {
        gRecord << "C " << frame << " " << commands.size();
        for (const auto& c : commands) {
            gRecord << " " << c.house << " " << c.sequence << " " << static_cast<int>(c.op) << " "
                    << c.argument << " " << c.token << " " << c.version << " " << c.targets.size();
            for (const auto& t : c.targets) gRecord << " " << t;
        }
        gRecord << "\n";
    }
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

struct EngineWorldPort final : hex::WorldPort {
    std::vector<hex::Facts> read(hex::Frame) const override {
        return gFrameFacts;
    }
    bool tryCommit(hex::Frame frame, const hex::Report& report) override {
        // 先校验全部目标席位，失败时不产生任何副作用
        for (size_t h = 0; h < report.cashDelta.size(); ++h) {
            if (report.cashDelta[h] != 0 && (h >= gHouses.size() || !gHouses[h])) return false;
        }
        for (const auto& [intent, result] : report.results) {
            std::ostringstream s;
            s << "cmd frame=" << frame << " house=" << intent.house << " seq=" << intent.sequence
              << " op=" << opName(intent.op) << " arg=" << intent.argument
              << " result=" << resultName(result);
            log(s.str());
        }
        for (size_t h = 0; h < report.cashDelta.size(); ++h) {
            const std::int64_t delta = report.cashDelta[h];
            if (!delta) continue;
            HouseClass* house = gHouses[h];
            const long before = house->Available_Money();
            if (delta > 0) house->GiveMoney(static_cast<int>(delta));
            else house->TakeMoney(static_cast<int>(-delta));
            const long after = house->Available_Money();
            std::ostringstream s;
            s << "commit frame=" << frame << " house=" << h << " cash=" << delta
              << " balance=" << before << "->" << after;
            log(s.str());
        }
        return true;
    }
};

hex::WorldSnapshot sampleWorld() {
    hex::WorldSnapshot snap;
    std::map<int, int> ownerMap;
    for (size_t i = 0; i < gHouses.size(); ++i) ownerMap[gHouses[i]->ArrayIndex] = int(i);
    for (size_t i = 0; i < gHouses.size(); ++i) {
        HouseClass* h = gHouses[i];
        hex::WorldHouse wh;
        wh.active = !h->Defeated && !h->LostConnection;
        int team = -1;
        for (size_t j = 0; j < gHouses.size(); ++j) {
            if (j == i || !h->IsAlliedWith(gHouses[j])) continue;
            const int low = int(i < j ? i : j);
            team = team < 0 ? low : (team < low ? team : low);
        }
        wh.team = team;
        wh.balance = static_cast<std::int64_t>(h->Available_Money());
        wh.nodeTypes = nodeTypesFor(h->Type ? h->Type->ID : nullptr);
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

    gHouses.clear();
    std::vector<std::string> mapping;
    unsigned humans = 0;
    for (int i = 0; i < HouseClass::Array.Count; ++i) {
        HouseClass* house = HouseClass::Array.GetItem(i);
        if (!house || !house->Type || house->IsObserver() || house->IsNeutral()) continue;
        if (gHouses.size() >= 8) {
            disable("houses>8");
            return;
        }
        std::ostringstream entry;
        entry << gHouses.size() << ":" << house->ArrayIndex << ":" << (house->Type->ID ? house->Type->ID : "?")
              << ":" << (house->IsHumanPlayer ? "human" : "ai");
        mapping.push_back(entry.str());
        if (house->IsHumanPlayer) ++humans;
        gHouses.push_back(house);
    }
    if (gHouses.empty()) {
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
    match.houses = static_cast<unsigned>(gHouses.size());
    gTracker = std::make_unique<hex::FactsTracker>();
    gDriver = std::make_unique<hex::FrameDriver>(hex::CardSession(*gCatalog, match));
    gFrameFacts.clear();
    gLoadReset = true;
    loadTestCommands();
    if (gRecord.is_open()) gRecord.close();
    gRecord.open("HEXCore.facts", std::ios::binary | std::ios::trunc);
    if (gRecord.is_open()) {
        gRecord << "HXF1 " << seed << " " << match.houses << " " << gCatalog->fingerprint() << " " << gCatalog->all().size() << "\n";
        gRecord.flush();
    }

    gState = State::Active;
    std::ostringstream s;
    s << "match active kind=" << (load ? "load" : "new") << " mode=Skirmish seed=" << seed
      << " houses=" << match.houses << " config_cards=" << gCatalog->all().size()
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
    if (gPaused) return; // 暂停期间拒绝提交且不推进
    const int current = Unsorted::CurrentFrame;
    if (!gFrames.started) {
        gFrames.started = true;
        gFrames.zero = current;
        gFrames.last = current;
        gFrames.ticks = 1;
        gFrames.lastSummaryTick = 1;
        log("frames zero=" + std::to_string(current));
    } else {
        ++gFrames.ticks;
        if (current == gFrames.last) {
            ++gFrames.duplicates;
        } else if (current > gFrames.last + 1) {
            gFrames.gaps += static_cast<unsigned long long>(current - gFrames.last - 1);
        } else if (current < gFrames.last) {
            log("frames reset last=" + std::to_string(gFrames.last) + " current=" + std::to_string(current));
        }
        gFrames.last = current;
    }
    const std::int64_t driverFrame = static_cast<std::int64_t>(current) - gFrames.zero;
    try {
        if (gTracker) {
            hex::WorldSnapshot snap = sampleWorld();
            snap.loadReset = gLoadReset;
            gLoadReset = false;
            const hex::WorldResult result = gTracker->step(snap);
            for (const auto& note : result.notes) log("fact " + note.text);
            gFrameFacts = result.facts;
        }
        if (gDriver) {
            std::vector<hex::Intent> commands = collectCommands(driverFrame);
            EngineWorldPort port;
            const hex::Advance adv = gDriver->advance(driverFrame, port, commands);
            if (adv == hex::Advance::Applied) {
                recordFrame(driverFrame, commands, gFrameFacts);
            } else {
                std::ostringstream s;
                s << "advance rejected frame=" << driverFrame << " result=" << advanceName(adv);
                log(s.str());
            }
        }
    } catch (const std::exception& e) {
        log(std::string("adapter error: ") + e.what());
        teardown("scenario error");
        return;
    }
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
