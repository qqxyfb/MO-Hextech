// R03/R04/R05：场景判定、席位映射、只读帧序、战局事实转换与整帧命令提交。
#include "hex/starfall/HexRuntime.h"
#include "hex/catalog/Catalog.h"
#include "hex/world/FactsTracker.h"
#include "hex/integration/FrameDriver.h"
#include "UnitHealth.h"
#include "ResearchText.h"
#include "ConfigText.h"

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
#include <TechnoTypeClass.h>
#include <CellClass.h>
#include <FootClass.h>
#include <FactoryClass.h>
#include <Surface.h>
#include <Drawing.h>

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
std::array<std::uint32_t, 8> gQueryState{};
int gPriceLogCount = 0;
int gBuildLogCount = 0;
int gStatLogCount = 0;
struct UnitMods { double fireBase = 0, fireLast = 0; double speedBase = 0, speedLast = 0; bool fireInit = false, speedInit = false; };
std::map<hex::Key, UnitMods> gUnitMods;

struct PanelCard { std::string id, name; };
struct PanelRects {
    RectangleStruct panel{}, close{}, tab{}, open{}, reroll{}, card[4]{}, buy[3]{};
};
struct PendingInput { bool has = false; hex::Operation op = hex::Operation::Open; unsigned argument = 0; int targetX = -1, targetY = -1; };
bool gPanelVisible = true;
bool gPanelLogged = false;
std::vector<PanelCard> gPanelCards;
unsigned gPanelOfferVersion = 0;
int gPanelQueue = 0, gPanelRerolls = 0, gPanelCooldown = 0, gPanelBalance = 0;
unsigned gPanelUsed = 0;
std::string gPanelStatus;
PendingInput gPendingInput;
std::map<int, bool> gKeyPrev;

struct ActiveRecon {
    int house = 0, sector = 0, x = 0, y = 0, radius = 0;
    std::int64_t expireFrame = 0;
};
std::vector<ActiveRecon> gActiveRecon;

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

bool inBounds(int x, int y) {
    if (x < 0 || y < 0 || x > 511 || y > 511) return false;
    const RectangleStruct& rect = MapClass::Instance.MapRect;
    if (rect.Width > 0 && rect.Height > 0)
        return x >= rect.X && y >= rect.Y && x < rect.X + rect.Width && y < rect.Y + rect.Height;
    return true;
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
    gActiveRecon.clear();
    gUnitMods.clear();
    gPanelVisible = true;
    gPanelLogged = false;
    gPanelCards.clear();
    gPanelOfferVersion = 0;
    gPanelQueue = gPanelRerolls = gPanelCooldown = gPanelBalance = 0;
    gPanelUsed = 0;
    gPanelStatus.clear();
    gPendingInput = PendingInput{};
    gKeyPrev.clear();
    gQueryState.fill(0);
    gPriceLogCount = 0;
    gBuildLogCount = 0;
    gStatLogCount = 0;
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
            std::vector<std::string> rest;
            for (size_t i = 5; i < tokens.size(); ++i) {
                const std::string& tok = tokens[i];
                if (!tok.empty() && tok[0] == '@') {
                    const auto comma = tok.find(',');
                    if (comma != std::string::npos) {
                        tc.intent.targetX = std::stoi(tok.substr(1, comma - 1));
                        tc.intent.targetY = std::stoi(tok.substr(comma + 1));
                    }
                    continue;
                }
                rest.push_back(tok);
            }
            if (rest.size() >= 2) {
                tc.intent.token = static_cast<hex::Key>(std::stoul(rest[0]));
                tc.intent.version = static_cast<hex::Key>(std::stoul(rest[1]));
                tc.autoRef = false;
                for (size_t i = 2; i < rest.size(); ++i) tc.intent.targets.push_back(rest[i]);
            } else {
                tc.autoRef = true;
                for (const auto& item : rest) tc.intent.targets.push_back(item);
            }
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
        if (it.targetX != -1 || it.targetY != -1) {
            if (it.targetX < 0 || it.targetY < 0 || it.targetX > 32767 || it.targetY > 32767) {
                log("cmd rejected frame=" + std::to_string(driverFrame) + " house=" + std::to_string(it.house) +
                    " seq=" + std::to_string(it.sequence) + " reason=invalid-target x=" + std::to_string(it.targetX) +
                    " y=" + std::to_string(it.targetY));
                continue;
            }
            const CellStruct cell{static_cast<short>(it.targetX), static_cast<short>(it.targetY)};
            if (!inBounds(it.targetX, it.targetY)) {
                log("cmd rejected frame=" + std::to_string(driverFrame) + " house=" + std::to_string(it.house) +
                    " seq=" + std::to_string(it.sequence) + " reason=target-out-of-bounds x=" + std::to_string(it.targetX) +
                    " y=" + std::to_string(it.targetY));
                continue;
            }
        }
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



int panelColor(int r, int g, int b) { return Drawing::RGB_To_Int(r, g, b); }
bool panelInside(const RectangleStruct& r, int x, int y) {
    return x >= r.X && x < r.X + r.Width && y >= r.Y && y < r.Y + r.Height;
}

PanelRects panelLayout() {
    const RectangleStruct& vb = DSurface::ViewBounds;
    PanelRects r;
    r.panel = {vb.X + vb.Width - 300, vb.Y + 10, 288, 300};
    r.tab = {vb.X + vb.Width - 36, vb.Y + 10, 30, 26};
    r.close = {r.panel.X + r.panel.Width - 26, r.panel.Y + 6, 20, 20};
    const int y = r.panel.Y + 56;
    r.open = {r.panel.X + 14, y, 260, 30};
    r.reroll = {r.panel.X + 14, y + 4 * 30 + 6, 260, 28};
    for (int i = 0; i < 4; ++i) r.card[i] = {r.panel.X + 14, y + i * 30, 260, 28};
    for (int i = 0; i < 3; ++i) r.buy[i] = {r.panel.X + 10 + i * 92, r.panel.Y + r.panel.Height - 66, 86, 28};
    return r;
}

void syncPanel() {
    if (!gDriver) return;
    const auto& session = gDriver->current();
    const auto& st = session.view(0);
    gPanelOfferVersion = st.offer.version;
    gPanelQueue = int(st.queue.size());
    gPanelRerolls = int(st.rerolls);
    gPanelUsed = st.used;
    gPanelCooldown = int(std::max<std::int64_t>(0, st.buyAfter - session.frame()));
    if (!gFrameFacts.empty()) gPanelBalance = int(gFrameFacts[0].balance);
    gPanelCards.clear();
    if (st.offer.version) {
        for (const auto& id : st.offer.choices) {
            PanelCard card;
            card.id = id;
            if (id.empty()) card.name = "-";
            else if (gCatalog && gCatalog->all().count(id)) card.name = gCatalog->all().at(id).name;
            else if (id.size() >= 3 && id[0] == 'B' && id[1] == '0') card.name = "战术 " + id;
            else card.name = id;
            gPanelCards.push_back(std::move(card));
        }
    }
}

void pollPanelKeys() {
    if (gState != State::Active || !gDriver) return;
    static const int keys[] = {'H', 'O', 'R', '1', '2', '3', '4', VK_F1, VK_F2, VK_F3};
    for (int vk : keys) {
        const bool down = (GetAsyncKeyState(vk) & 0x8000) != 0;
        const bool was = gKeyPrev[vk];
        gKeyPrev[vk] = down;
        if (!down || was) continue;
        if (vk == 'H') { gPanelVisible = !gPanelVisible; continue; }
        if (!gPanelVisible || gPendingInput.has) continue;
        syncPanel();
        if (vk == 'O') {
            if (gPanelOfferVersion == 0 && gPanelQueue > 0) gPendingInput = {true, hex::Operation::Open, 0, -1, -1};
        } else if (vk == 'R') {
            if (gPanelOfferVersion != 0 && gPanelRerolls > 0) gPendingInput = {true, hex::Operation::Reroll, 0, -1, -1};
        } else if (vk >= '1' && vk <= '4') {
            const size_t index = size_t(vk - '1');
            if (gPanelOfferVersion != 0 && index < gPanelCards.size() && !gPanelCards[index].id.empty())
                gPendingInput = {true, hex::Operation::Pick, unsigned(index), -1, -1};
        } else if (vk >= VK_F1 && vk <= VK_F3) {
            const int tier = vk - VK_F1 + 1;
            const bool used = ((gPanelUsed >> (7 + tier - 1)) & 1u) != 0;
            if (!used && gPanelCooldown == 0) gPendingInput = {true, hex::Operation::Buy, unsigned(tier), -1, -1};
        }
    }
}

hex::Category categoryOf(TechnoTypeClass* type) {
    if (!type) return hex::Category::Other;
    const AbstractType what = type->WhatAmI();
    if (what == AbstractType::InfantryType) return hex::Category::Infantry;
    if (what == AbstractType::UnitType) return hex::Category::Vehicle;
    return hex::Category::Other;
}

CellStruct ownerStartCell(HouseClass* owner) {
    if (ScenarioClass::Instance && owner) {
        const int pos = owner->GetSpawnPosition();
        if (pos >= 0 && pos < 8) {
            const CellStruct c = ScenarioClass::Instance->HouseHomeCells[pos];
            if ((c.X != 0 || c.Y != 0) && inBounds(c.X, c.Y)) return c;
        }
    }
    if (owner) {
        for (BuildingClass* b : BuildingClass::Array) {
            if (!b || !b->IsAlive || b->Owner != owner) continue;
            CellStruct c{0, 0};
            if (CellClass* at = MapClass::Instance.TryGetCellAt(b->GetCoords())) c = at->MapCoords;
            if (inBounds(c.X, c.Y)) return c;
        }
        for (UnitClass* u : UnitClass::Array) {
            if (!u || !u->IsAlive || u->Owner != owner) continue;
            CellStruct c{0, 0};
            if (CellClass* at = MapClass::Instance.TryGetCellAt(u->GetCoords())) c = at->MapCoords;
            if (inBounds(c.X, c.Y)) return c;
        }
    }
    const RectangleStruct& rect = MapClass::Instance.MapRect;
    return CellStruct{static_cast<short>(rect.X + (rect.Width > 0 ? rect.Width / 2 : 0)),
                      static_cast<short>(rect.Y + (rect.Height > 0 ? rect.Height / 2 : 0))};
}

void applyStatsToEngine() {
    if (!gDriver) return;
    const auto& session = gDriver->current();
    std::map<hex::Key, bool> seen;
    for (TechnoClass* unit : TechnoClass::Array) {
        if (!unit || !unit->IsAlive || !unit->Owner || !unit->GetTechnoType()) continue;
        int mapped = -1;
        for (size_t i = 0; i < gHouses.size(); ++i) {
            if (gHouses[i] == unit->Owner) { mapped = int(i); break; }
        }
        if (mapped < 0) continue;
        TechnoTypeClass* type = unit->GetTechnoType();
        const int strength = type->Strength;
        if (strength <= 0) continue;
        const auto stats = session.query(hex::House(mapped), categoryOf(type));
        // 最大生命：经 Starfall UnitHealth 池换算，按原生命比例限制在存活范围
        const int targetMax = std::max(1, int(std::int64_t(strength) * stats.healthBP / 10000));
        auto poolIt = UnitHealth::pools.find(unit->UniqueID);
        const int oldMax = poolIt != UnitHealth::pools.end() ? poolIt->second.maximum : strength;
        if (targetMax != oldMax || (poolIt == UnitHealth::pools.end() && targetMax != strength)) {
            int current = unit->Health;
            if (poolIt != UnitHealth::pools.end()) {
                poolIt->second.sync(unit, strength);
                current = poolIt->second.current;
            }
            const int scaled = current <= 0 ? 0 :
                static_cast<int>(std::clamp<std::int64_t>(std::int64_t(current) * targetMax / oldMax, 1, targetMax));
            if (targetMax == strength) {
                if (poolIt != UnitHealth::pools.end()) UnitHealth::pools.erase(poolIt);
                unit->Health = unit->EstimatedHealth = scaled;
            } else {
                auto& p = UnitHealth::pools[unit->UniqueID];
                p.base = strength;
                p.maximum = targetMax;
                p.set(unit, scaled);
            }
            if (gStatLogCount < 20) {
                ++gStatLogCount;
                log("health type=" + std::string(type->ID ? type->ID : "?") + " unit=" + std::to_string(unit->UniqueID) +
                    " max=" + std::to_string(oldMax) + "->" + std::to_string(targetMax) +
                    " current=" + std::to_string(scaled));
            }
        }
        // 火力与移速：原生单位倍率字段（与 Starfall 被动属性修饰同一入口）
        auto& mods = gUnitMods[unit->UniqueID];
        const double fireFactor = stats.firepowerBP / 10000.0;
        if (!mods.fireInit) {
            mods.fireBase = mods.fireLast = unit->FirepowerMultiplier;
            mods.fireInit = true;
        } else if (unit->FirepowerMultiplier != mods.fireLast) {
            mods.fireBase = unit->FirepowerMultiplier;
        }
        unit->FirepowerMultiplier = mods.fireBase * fireFactor;
        mods.fireLast = unit->FirepowerMultiplier;
        if ((stats.firepowerBP != 10000 || stats.speedBP != 10000) && gStatLogCount < 20) {
            ++gStatLogCount;
            log("stat type=" + std::string(type->ID ? type->ID : "?") + " unit=" + std::to_string(unit->UniqueID) +
                " fire=" + std::to_string(mods.fireBase) + "->" + std::to_string(unit->FirepowerMultiplier) +
                " fireBP=" + std::to_string(stats.firepowerBP) + " speedBP=" + std::to_string(stats.speedBP));
        }
        if ((unit->AbstractFlags & AbstractFlags::Foot) != AbstractFlags::None) {
            auto* foot = static_cast<FootClass*>(unit);
            const double speedFactor = stats.speedBP / 10000.0;
            if (!mods.speedInit) {
                mods.speedBase = mods.speedLast = foot->SpeedMultiplier;
                mods.speedInit = true;
            } else if (foot->SpeedMultiplier != mods.speedLast) {
                mods.speedBase = foot->SpeedMultiplier;
            }
            foot->SpeedMultiplier = mods.speedBase * speedFactor;
            mods.speedLast = foot->SpeedMultiplier;
        }
        seen[unit->UniqueID] = true;
    }
    for (auto it = gUnitMods.begin(); it != gUnitMods.end(); ) {
        if (!seen.count(it->first)) it = gUnitMods.erase(it);
        else ++it;
    }
}

void applyRepairs(std::int64_t frame, const hex::Report& report) {
    for (const auto& r : report.repairs) {
        if (r.house >= gHouses.size() || !gHouses[r.house] || !gDriver) {
            log("repair rejected frame=" + std::to_string(frame) + " house=" + std::to_string(r.house) + " reason=invalid-house");
            continue;
        }
        HouseClass* owner = gHouses[r.house];
        int targets = 0, healedTotal = 0;
        for (UnitClass* unit : UnitClass::Array) {
            if (!unit || !unit->IsAlive || unit->Owner != owner || !unit->GetTechnoType()) continue;
            CellStruct cell{0, 0};
            if (CellClass* at = MapClass::Instance.TryGetCellAt(unit->GetCoords())) cell = at->MapCoords;
            const int dx = int(cell.X) - r.x, dy = int(cell.Y) - r.y;
            if (dx * dx + dy * dy > r.radius * r.radius) continue;
            ++targets;
            const auto hp = UnitHealth::read(unit, unit->GetTechnoType()->Strength);
            const int after = std::min(hp.maximum, hp.current + r.amount);
            if (after > hp.current) {
                UnitHealth::heal(unit, after);
                healedTotal += after - hp.current;
                unit->MarkForRedraw();
            }
        }
        std::ostringstream s;
        s << "repair frame=" << frame << " house=" << r.house << " x=" << r.x << " y=" << r.y
          << " radius=" << r.radius << " amount=" << r.amount << " targets=" << targets << " healed=" << healedTotal;
        log(s.str());
    }
}

CellStruct reconCenter(const hex::Recon& rc, HouseClass* owner, bool& usedDefault) {
    usedDefault = false;
    if (rc.sector >= 0 && rc.x >= 0 && rc.y >= 0)
        return CellStruct{static_cast<short>(rc.x), static_cast<short>(rc.y)};
    const CellStruct start = ownerStartCell(owner);
    if (rc.sector < 0) return start;
    usedDefault = true;
    static constexpr int dxs[8] = {0, 1, 1, 1, 0, -1, -1, -1};
    static constexpr int dys[8] = {-1, -1, 0, 1, 1, 1, 0, -1};
    const int dir = std::clamp(rc.sector, 0, 7);
    CellStruct best = start;
    for (int step = 1; step <= 256; ++step) {
        const CellStruct c{static_cast<short>(start.X + dxs[dir] * step), static_cast<short>(start.Y + dys[dir] * step)};
        if (!inBounds(c.X, c.Y)) break;
        best = c;
    }
    return best;
}

void applyRecon(std::int64_t frame, const hex::Report& report) {
    for (const auto& rc : report.recon) {
        if (rc.house >= gHouses.size() || !gHouses[rc.house]) {
            log("recon rejected frame=" + std::to_string(frame) + " house=" + std::to_string(rc.house) + " reason=invalid-house");
            continue;
        }
        HouseClass* owner = gHouses[rc.house];
        bool usedDefault = false;
        const bool explicitTarget = rc.sector >= 0 && rc.x >= 0 && rc.y >= 0;
        const CellStruct centerCell = reconCenter(rc, owner, usedDefault);
        if (!inBounds(centerCell.X, centerCell.Y)) {
            std::ostringstream s;
            s << "recon rejected frame=" << frame << " house=" << rc.house << " sector=" << rc.sector
              << " target=" << rc.x << "," << rc.y << " reason=target-out-of-bounds";
            log(s.str());
            continue;
        }
        CoordStruct center = CellClass::Cell2Coord(centerCell, 0);
        if (CellClass* cell = MapClass::Instance.TryGetCellAt(centerCell)) center = cell->GetCoordsWithBridge();
        // 原生 RevealArea2 两次 pass（与 Starfall revealarea 一致）；不消除隐形
        for (BYTE pass : {0, 1}) MapClass::Instance.RevealArea2(&center, rc.radius, owner, 0, 0, 0, 1, pass);
        gActiveRecon.push_back({int(rc.house), rc.sector, centerCell.X, centerCell.Y, rc.radius, frame + rc.frames});
        std::ostringstream s;
        s << "recon frame=" << frame << " house=" << rc.house << " sector=" << rc.sector
          << " radius=" << rc.radius << " frames=" << rc.frames << " center=" << centerCell.X << "," << centerCell.Y
          << " target=" << (explicitTarget ? (std::to_string(rc.x) + "," + std::to_string(rc.y)) : std::string("-"))
          << " default=" << (usedDefault ? 1 : 0) << " result=ok";
        log(s.str());
    }
}

void logQueryCache(std::int64_t frame) {
    if (!gDriver) return;
    const auto& session = gDriver->current();
    for (size_t h = 0; h < gHouses.size() && h < 8; ++h) {
        const auto& st = session.view(hex::House(h));
        const std::uint32_t sig = static_cast<std::uint32_t>(st.grants.size()) ^
            (static_cast<std::uint32_t>(st.queue.size()) << 8) ^
            (static_cast<std::uint32_t>(st.offer.version) << 16) ^ (st.used << 24);
        if (sig == gQueryState[h]) continue;
        gQueryState[h] = sig;
        const auto inf = session.query(hex::House(h), hex::Category::Infantry);
        const auto veh = session.query(hex::House(h), hex::Category::Vehicle);
        const auto oth = session.query(hex::House(h), hex::Category::Other);
        std::ostringstream s;
        s << "query frame=" << frame << " house=" << h
          << " inf.price=" << inf.priceBP << " inf.health=" << inf.healthBP
          << " veh.price=" << veh.priceBP << " veh.health=" << veh.healthBP
          << " veh.speed=" << veh.speedBP << " veh.fire=" << veh.firepowerBP << " veh.time=" << veh.buildTimeBP
          << " oth.price=" << oth.priceBP;
        log(s.str());
    }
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
            if (intent.house == 0) gPanelStatus = resultName(result);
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
        applyRepairs(frame, report);
        applyRecon(frame, report);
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
            for (const auto& note : result.notes) log("fact house=" + std::to_string(note.house) + " " + note.text);
            gFrameFacts = result.facts;
        }
        if (gDriver) {
            applyStatsToEngine();
            std::vector<hex::Intent> commands = collectCommands(driverFrame);
            if (gPendingInput.has) {
                const auto& st = gDriver->current().view(0);
                bool taken = false;
                for (const auto& c : commands) if (c.house == 0) taken = true;
                if (!taken) {
                    hex::Intent it;
                    it.house = 0;
                    it.sequence = st.lastSequence + 1;
                    it.op = gPendingInput.op;
                    it.argument = gPendingInput.argument;
                    it.targetX = gPendingInput.targetX;
                    it.targetY = gPendingInput.targetY;
                    if (!st.queue.empty()) it.token = st.queue.front().id;
                    it.version = st.offer.version;
                    commands.push_back(std::move(it));
                }
                gPendingInput = PendingInput{};
            }
            EngineWorldPort port;
            const hex::Advance adv = gDriver->advance(driverFrame, port, commands);
            if (adv == hex::Advance::Applied) {
                recordFrame(driverFrame, commands, gFrameFacts);
                if (gRecord.is_open() && driverFrame % 150 == 0) {
                    gRecord << "D " << sessionDigestHex() << " " << driverFrame << "\n";
                    gRecord.flush();
                }
                logQueryCache(driverFrame);
                for (auto it = gActiveRecon.begin(); it != gActiveRecon.end(); ) {
                    if (driverFrame >= it->expireFrame) {
                        std::ostringstream s;
                        s << "recon expired frame=" << driverFrame << " house=" << it->house
                          << " sector=" << it->sector << " x=" << it->x << " y=" << it->y;
                        log(s.str());
                        it = gActiveRecon.erase(it);
                    } else {
                        ++it;
                    }
                }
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
    pollPanelKeys();
}

void onMainLoop() {
    if (gState == State::Active && !Unsorted::ScenarioStarted && gFrames.ticks > 0) {
        teardown("scenario exit");
    }
}


void drawPanel() {
    if (gState != State::Active || !gDriver) return;
    if (!Unsorted::TacticalActive || !Unsorted::ScenarioStarted || !DSurface::Composite) return;
    syncPanel();
    PanelRects rects = panelLayout();
    Surface* surface = DSurface::Composite;
    const int bg = panelColor(12, 18, 28);
    const int border = panelColor(96, 160, 200);
    const int ink = panelColor(220, 236, 248);
    const int muted = panelColor(140, 160, 175);
    if (!gPanelVisible) {
        surface->FillRect(&rects.tab, bg);
        surface->DrawRect(&rects.tab, border);
        ResearchText::draw(L"HX", rects.tab.X + 5, rects.tab.Y + 5, ink, 14, 22, surface);
        return;
    }
    surface->FillRect(&rects.panel, bg);
    surface->DrawRect(&rects.panel, border);
    if (!gPanelLogged) {
        gPanelLogged = true;
        log("panel rect=" + std::to_string(rects.panel.X) + "," + std::to_string(rects.panel.Y) + "," +
            std::to_string(rects.panel.Width) + "," + std::to_string(rects.panel.Height));
    }
    ResearchText::draw(L"海克斯卡片", rects.panel.X + 12, rects.panel.Y + 8, ink, 16, 140, surface);
    ResearchText::draw(L"×", rects.close.X + 5, rects.close.Y + 1, ink, 16, 16, surface);
    std::wstring info = L"资金 " + std::to_wstring(gPanelBalance) + L"  令牌 " + std::to_wstring(gPanelQueue) +
        L"  重抽 " + std::to_wstring(gPanelRerolls);
    ResearchText::draw(info.c_str(), rects.panel.X + 12, rects.panel.Y + 32, ink, 13, 264, surface);
    if (gPanelOfferVersion == 0) {
        surface->FillRect(&rects.open, panelColor(30, 54, 72));
        surface->DrawRect(&rects.open, border);
        ResearchText::draw(gPanelQueue > 0 ? L"开牌 (O)" : L"暂无令牌", rects.open.X + 10, rects.open.Y + 6,
            gPanelQueue > 0 ? ink : muted, 15, 240, surface);
    } else {
        for (size_t i = 0; i < gPanelCards.size() && i < 4; ++i) {
            auto& r = rects.card[i];
            const bool clickable = !gPanelCards[i].id.empty();
            surface->FillRect(&r, panelColor(24, 36, 50));
            surface->DrawRect(&r, clickable ? border : panelColor(60, 70, 80));
            std::wstring line = std::to_wstring(i + 1) + L". " + ConfigText::displayText(gPanelCards[i].name);
            ResearchText::draw(line.c_str(), r.X + 8, r.Y + 6, clickable ? ink : muted, 14, r.Width - 16, surface);
        }
        auto& rr = rects.reroll;
        surface->FillRect(&rr, panelColor(30, 54, 72));
        surface->DrawRect(&rr, border);
        std::wstring rl = L"重抽 (R) 剩余 " + std::to_wstring(gPanelRerolls);
        ResearchText::draw(rl.c_str(), rr.X + 8, rr.Y + 6, gPanelRerolls > 0 ? ink : muted, 14, rr.Width - 16, surface);
    }
    static const wchar_t* labels[3] = {L"买① 5000", L"买② 7500", L"买③ 10000"};
    for (int i = 0; i < 3; ++i) {
        auto& b = rects.buy[i];
        const bool used = ((gPanelUsed >> (7 + i)) & 1u) != 0;
        const bool enabled = !used && gPanelCooldown == 0;
        surface->FillRect(&b, enabled ? panelColor(30, 54, 72) : panelColor(28, 32, 38));
        surface->DrawRect(&b, enabled ? border : panelColor(60, 70, 80));
        ResearchText::draw(labels[i], b.X + 4, b.Y + 6, enabled ? ink : muted, 12, b.Width - 8, surface);
    }
    std::wstring status;
    if (gPanelCooldown > 0) status = L"购买冷却 " + std::to_wstring(gPanelCooldown) + L"f";
    else if (!gPanelStatus.empty()) status = L"上次: " + ConfigText::displayText(gPanelStatus);
    ResearchText::draw(status.c_str(), rects.panel.X + 12, rects.panel.Y + rects.panel.Height - 32, muted, 12, 264, surface);
}

bool panelMouse(void* window, unsigned msg, unsigned key, long coordinates) {
    (void)window; (void)key;
    if (gState != State::Active || !gDriver) return false;
    if (!Unsorted::TacticalActive || !Unsorted::ScenarioStarted || !DSurface::Composite) return false;
    if (msg != WM_LBUTTONDOWN && msg != WM_LBUTTONDBLCLK) return false;
    const int x = short(LOWORD(coordinates));
    const int y = short(HIWORD(coordinates));
    PanelRects rects = panelLayout();
    if (!gPanelVisible) {
        if (panelInside(rects.tab, x, y)) { gPanelVisible = true; return true; }
        return false;
    }
    if (!panelInside(rects.panel, x, y)) return false;
    if (panelInside(rects.close, x, y)) { gPanelVisible = false; return true; }
    if (gPendingInput.has) return true; // 提交期间禁用重复确认
    syncPanel();
    if (gPanelOfferVersion == 0) {
        if (panelInside(rects.open, x, y) && gPanelQueue > 0)
            gPendingInput = {true, hex::Operation::Open, 0, -1, -1};
        return true;
    }
    for (size_t i = 0; i < gPanelCards.size() && i < 4; ++i) {
        if (!gPanelCards[i].id.empty() && panelInside(rects.card[i], x, y)) {
            gPendingInput = {true, hex::Operation::Pick, unsigned(i), -1, -1};
            return true;
        }
    }
    if (panelInside(rects.reroll, x, y) && gPanelRerolls > 0) {
        gPendingInput = {true, hex::Operation::Reroll, 0, -1, -1};
        return true;
    }
    for (int i = 0; i < 3; ++i) {
        const bool used = ((gPanelUsed >> (7 + i)) & 1u) != 0;
        if (panelInside(rects.buy[i], x, y) && !used && gPanelCooldown == 0) {
            gPendingInput = {true, hex::Operation::Buy, unsigned(i + 1), -1, -1};
            return true;
        }
    }
    return true; // 面板区域吞掉点击，避免穿透到地图
}

int adjustProductionPrice(int price, void* housePtr, void* typePtr) {
    if (price <= 0 || gState != State::Active || !gDriver || !housePtr || !typePtr) return price;
    auto* house = static_cast<HouseClass*>(housePtr);
    auto* type = static_cast<TechnoTypeClass*>(typePtr);
    int mapped = -1;
    for (size_t i = 0; i < gHouses.size(); ++i) {
        if (gHouses[i] == house) { mapped = int(i); break; }
    }
    if (mapped < 0) return price;
    hex::Category category = hex::Category::Other;
    const AbstractType what = type->WhatAmI();
    if (what == AbstractType::InfantryType) category = hex::Category::Infantry;
    else if (what == AbstractType::UnitType) category = hex::Category::Vehicle;
    const auto stats = gDriver->current().query(hex::House(mapped), category);
    if (stats.priceBP == 10000) return price;
    const int adjusted = static_cast<int>(std::int64_t(price) * stats.priceBP / 10000);
    if (gPriceLogCount < 12) {
        ++gPriceLogCount;
        log("price type=" + std::string(type->ID ? type->ID : "?") + " base=" + std::to_string(price) +
            " adjusted=" + std::to_string(adjusted) + " bp=" + std::to_string(stats.priceBP));
    }
    return adjusted;
}

int buildTimeFrames(void* factoryPtr) {
    auto* factory = static_cast<FactoryClass*>(factoryPtr);
    TechnoClass* object = factory ? factory->Object : nullptr;
    if (!object || !object->Owner || !object->GetTechnoType()) return 1;
    const int raw = object->TimeToBuild();
    // 复现 FactoryClass::GetBuildTimeFrames：TimeToBuild()/54 并限制在 1..255
    int frames = static_cast<int>((static_cast<std::int64_t>(raw) * 0x4bda12f7LL) >> 36);
    if (frames < 1) frames = 1;
    if (frames > 255) frames = 255;
    if (gState == State::Active && gDriver) {
        int mapped = -1;
        for (size_t i = 0; i < gHouses.size(); ++i) {
            if (gHouses[i] == object->Owner) { mapped = int(i); break; }
        }
        if (mapped >= 0) {
            const auto stats = gDriver->current().query(hex::House(mapped), categoryOf(object->GetTechnoType()));
            if (stats.buildTimeBP != 10000) {
                const int adjusted = std::max(1, static_cast<int>(std::int64_t(frames) * stats.buildTimeBP / 10000));
                if (gBuildLogCount < 12) {
                    ++gBuildLogCount;
                    log("buildtime type=" + std::string(object->GetTechnoType()->ID ? object->GetTechnoType()->ID : "?") +
                        " base=" + std::to_string(frames) + " adjusted=" + std::to_string(adjusted) +
                        " bp=" + std::to_string(stats.buildTimeBP));
                }
                frames = adjusted;
            }
        }
    }
    return frames;
}

} // namespace HexRuntime
