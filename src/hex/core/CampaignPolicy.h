#pragma once
#include "hex/core/CardSession.h"
#include <string_view>

namespace hex::campaign {

inline constexpr unsigned RerollCount = 30;

// 开局 0:00 起每 4 分钟一次，共 7 次（0/4/8/12/16/20/24 分钟）。
inline constexpr Frame BeatFrames[] = {
    0, 4 * 60 * TicksPerSecond, 8 * 60 * TicksPerSecond, 12 * 60 * TicksPerSecond,
    16 * 60 * TicksPerSecond, 20 * 60 * TicksPerSecond, 24 * 60 * TicksPerSecond
};
inline constexpr Source BeatSources[] = {
    Source::Initial, Source::Time1, Source::Time2, Source::Time3,
    Source::Time4, Source::Time5, Source::CampaignTime
};
inline constexpr unsigned BeatCount = sizeof(BeatFrames) / sizeof(BeatFrames[0]);
static_assert(BeatCount == sizeof(BeatSources) / sizeof(BeatSources[0]));

inline unsigned dueMask(Frame frame) {
    unsigned mask = 0;
    for (unsigned i = 0; i < BeatCount; ++i)
        if (BeatFrames[i] <= frame) mask |= 1u << unsigned(BeatSources[i]);
    return mask;
}

// A hostile campaign house participates in combat without owning a draft seat.
struct DeathRoles {
    bool combat;
    bool creditKill;
    bool recordLoss;
};
inline DeathRoles deathRoles(bool campaign, bool hostile, int killer, int victim) {
    const bool combat = hostile && (campaign ? killer >= 0 || victim >= 0 : killer >= 0 && victim >= 0);
    return {combat, combat && killer >= 0, victim >= 0};
}

inline void configureMatch(Match& m) {
    m.campaign = true;
    m.houses = 1;
    m.aiMask = 0;
    m.noBases = false;
    m.infantryOnly = false;
    m.extraTimeCards = 0;
    m.buyRounds = 0;
    m.initialRerolls = 0;
    m.testMode = false;
    m.draftPreferences = false;
}

inline std::string_view subPoolFaction(std::string_view pool) {
    if (pool.rfind("SubFaction:", 0) != 0) return {};
    const std::string_view suffix = pool.substr(11);
    if (suffix == "USA" || suffix == "EU" || suffix == "Pacific") return "Allied";
    if (suffix == "USSR" || suffix == "Chinese" || suffix == "Latin") return "Soviet";
    if (suffix == "PsiCorps" || suffix == "ScorpionCell" || suffix == "Headquaters") return "Epsilon";
    if (suffix == "Guild1" || suffix == "Guild2" || suffix == "Guild3") return "Foehn";
    return {};
}

inline bool sideMatchesFaction(int side, std::string_view faction) {
    if (side < 0) return true;
    if (faction == "Allied") return side == 0;
    if (faction == "Soviet") return side == 1;
    if (faction == "Epsilon") return side == 2;
    if (faction == "Foehn") return side == 3;
    return false;
}

inline bool poolAllows(const HouseState& p, const Card& c) {
    const std::string_view pool(c.pool);
    if (pool == "Universal") return true;
    if (pool.rfind("Faction:", 0) == 0) {
        const std::string_view faction = pool.substr(8);
        return faction == p.faction && !faction.empty() && sideMatchesFaction(p.side, faction);
    }
    const std::string_view faction = subPoolFaction(pool);
    return !faction.empty() && faction == p.faction && sideMatchesFaction(p.side, faction);
}

inline Frame nextBeatAfter(Frame now) {
    for (Frame f : BeatFrames) if (f > now && f > 0) return f;
    return -1;
}

} // namespace hex::campaign
