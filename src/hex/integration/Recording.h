#pragma once
#include "hex/core/CardSession.h"
#include <array>
#include <istream>
#include <ostream>

namespace hex::recording {
// Each offline/online pair keeps the same command fields. The tag selects
// the sampling rules and snapshot digest: HX5, weighted HX6 or fixed HX7. HXF24 is offline campaign only.
inline constexpr std::array<const char*,7> formats{
    "HXF18", "HXF19", "HXF20", "HXF21", "HXF22", "HXF23", "HXF24"
};
inline bool readFormat(const std::string& tag, int& format, bool& online, Match& m) {
    for (std::size_t i=0; i<formats.size(); ++i) {
        if (tag != formats[i]) continue;
        format = 18 + int(i);
        online = (i & 1) != 0;
        m.campaign = format == 24;
        m.draftPreferences = format >= 20 && !m.campaign;
        m.legacyPreferenceWeights = format == 20 || format == 21;
        return true;
    }
    return false;
}
inline void header(std::ostream& out, bool online, bool mcv, int side, const Match& m, const Catalog& catalog) {
    const unsigned pair = !m.draftPreferences ? 0 : m.legacyPreferenceWeights ? 2 : 4;
    if (m.campaign) online = false;
    out << formats[m.campaign ? 6 : pair + unsigned(online)] << ' ' << (!online && mcv) << ' ' << (online ? -1 : side)
        << ' ' << m.seed << ' ' << m.houses << ' ' << catalog.fingerprint() << ' '
        << catalog.all().size() << ' ' << m.infantryOnly << ' ' << m.aiMask;
    for (House h=0; h<m.houses; ++h) {
        out << ' ' << (h<m.sides.size() ? m.sides[h] : -1);
        for (const auto* pools : {&m.factions, &m.subfactions})
            out << ' ' << (h<pools->size() && !(*pools)[h].empty() ? (*pools)[h] : "-");
    }
    out << ' ' << m.extraTimeCards << ' ' << m.buyRounds << ' ' << m.initialRerolls << ' ' << (m.testMode ? 1 : 0) << '\n';
}
inline bool readSeats(std::istream& in, Match& m) {
    if (!m.houses || m.houses>8) return false;
    m.sides.resize(m.houses);
    m.factions.resize(m.houses);
    m.subfactions.resize(m.houses);
    for (House h=0; h<m.houses; ++h) {
        if (!(in >> m.sides[h] >> m.factions[h] >> m.subfactions[h])) return false;
        if (m.factions[h]=="-") m.factions[h].clear();
        if (m.subfactions[h]=="-") m.subfactions[h].clear();
    }
    return true;
}

// Parse exactly one command; a C line may contain multiple seats. Read the
// wire integers signed first so a negative textual value cannot wrap to 1..3.
inline bool readCommand(std::istream& in, const Match& m, Intent& out) {
    std::int64_t seat, sequence, arg, token, version;
    int op, count;
    Intent cmd{};
    if (!(in >> seat >> sequence >> op >> arg >> token >> version >>
          cmd.targetX >> cmd.targetY >> count) ||
        !m.houses || m.houses>8 || seat<0 || seat>=m.houses ||
        sequence<=0 || sequence>UINT32_MAX || arg<0 || arg>UINT32_MAX ||
        token<0 || token>UINT32_MAX || version<0 || version>UINT32_MAX ||
        op<0 || op>int(Operation::SetPreference) || count<0 || count>64) return false;
    cmd.house = House(seat);
    cmd.sequence = Key(sequence);
    cmd.op = Operation(op);
    cmd.argument = unsigned(arg);
    cmd.token = Key(token);
    cmd.version = Key(version);
    if (cmd.op == Operation::SetPreference &&
        (!m.draftPreferences || (m.aiMask & (1u << cmd.house)) || arg<1 || arg>3 ||
         token || version || count || cmd.targetX!=-1 || cmd.targetY!=-1)) return false;
    cmd.targets.resize(count);
    for (auto& id : cmd.targets) if (!(in >> id)) return false;
    if (!(in >> cmd.targetHouse) || cmd.targetHouse < -1 || cmd.targetHouse >= 8 ||
        (cmd.op == Operation::SetPreference && cmd.targetHouse != -1)) return false;
    out = std::move(cmd);
    return true;
}
} // namespace hex::recording
