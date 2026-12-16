// R03：场景判定、席位映射与只读帧序记录（不推进 CardSession，不改资金/单位）。
#include "hex/starfall/HexRuntime.h"
#include "hex/catalog/Catalog.h"

#include <Windows.h>
#include <Unsorted.h>
#include <ScenarioClass.h>
#include <SessionClass.h>
#include <HouseClass.h>
#include <HouseTypeClass.h>

#include <cstdint>
#include <exception>
#include <fstream>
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
FrameStats gFrames;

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

struct ConfigResult {
    bool enabled = true;
    bool ok = false;
    std::string reason;
    size_t cards = 0;
    std::uint32_t fingerprint = 0;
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
        hex::Catalog parsed = hex::Catalog::parse(ini);
        result.ok = true;
        result.cards = parsed.all().size();
        result.fingerprint = parsed.fingerprint();
    } catch (const std::exception& e) {
        result.reason = std::string("invalid HEXCore.ini: ") + e.what();
    }
    return result;
}

void logFrameSummary(const char* tag) {
    std::ostringstream s;
    s << tag << " zero=" << gFrames.zero << " last=" << gFrames.last
      << " ticks=" << gFrames.ticks << " duplicates=" << gFrames.duplicates
      << " gaps=" << gFrames.gaps << " pauses=" << gFrames.pauses;
    log(s.str());
}

void teardown(const char* reason) {
    if (gState == State::Active) logFrameSummary(reason);
    gState = State::Idle;
    gPaused = false;
    gFrames = FrameStats{};
}

void disable(const std::string& reason) {
    gState = State::Disabled;
    gPaused = false;
    gFrames = FrameStats{};
    log("match disabled reason=" + reason);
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
    const ConfigResult config = loadConfig();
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

    gState = State::Active;
    std::ostringstream s;
    s << "match active kind=" << (load ? "load" : "new") << " mode=Skirmish seed=" << seed
      << " houses=" << seats << " config_cards=" << config.cards
      << " fingerprint=" << config.fingerprint << " map=[";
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
