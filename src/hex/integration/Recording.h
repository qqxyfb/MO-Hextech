#pragma once
#include "hex/core/CardSession.h"
#include <istream>
#include <ostream>

namespace hex::recording {
// HXF20/21 retain the HXF18/19 command fields. The header selects the
// simulation rules; player choices arrive only as committed C commands.
inline bool readFormat(const std::string& tag, int& format, bool& online, Match& m) {
    if (tag!="HXF18" && tag!="HXF19" && tag!="HXF20" && tag!="HXF21") return false;
    online = tag=="HXF19" || tag=="HXF21";
    m.draftPreferences = tag=="HXF20" || tag=="HXF21";
    format = (m.draftPreferences ? 20 : 18) + int(online);
    return true;
}
inline void header(std::ostream& out, bool online, bool mcv, int side, const Match& m, const Catalog& catalog) {
    out << (m.draftPreferences ? (online ? "HXF21 " : "HXF20 ") : (online ? "HXF19 " : "HXF18 "))
        << (!online && mcv) << ' ' << (online ? -1 : side)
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
