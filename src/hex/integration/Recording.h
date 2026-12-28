#pragma once
#include "hex/core/CardSession.h"
#include <istream>
#include <ostream>

namespace hex::recording {
// HXF18/19 append match params and per-command targetHouse on C lines.
inline void header(std::ostream& out, bool online, bool mcv, int side, const Match& m, const Catalog& catalog) {
    out << (online ? "HXF19 " : "HXF18 ") << (!online && mcv) << ' ' << (online ? -1 : side)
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
} // namespace hex::recording
