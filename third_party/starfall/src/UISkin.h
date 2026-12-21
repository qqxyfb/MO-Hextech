#pragma once

#include <array>
#include <map>
#include <string>

namespace UISkin {
enum class Slot { ActiveFrame, ActiveIcon, ResearchButton, ResearchCard, ResearchIcon, Ring, Target, Arrow, Count };
struct Asset {
    const char* key;
    const char* filename;
    int resource;
};
inline constexpr std::array<Asset,static_cast<size_t>(Slot::Count)> assets{{
    {"Active.ButtonFrame","sfframe.png",109},
    {"Active.DefaultIcon","sfactive_default.png",110},
    {"Research.Button","sfrlab.png",101},
    {"Research.Card","sfrcard.png",108},
    {"Research.DefaultIcon","sfrdefault.png",104},
    {"Active.Indicator.Ring","sfindicator_ring.png",111},
    {"Active.Indicator.Target","sfindicator_target.png",112},
    {"Active.Indicator.Arrow","sfindicator_arrow.png",113}
}};
using Paths=std::array<std::string,assets.size()>;
inline Paths shared;
inline std::map<std::string,Paths> sides;
}
