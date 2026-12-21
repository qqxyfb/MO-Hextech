#pragma once
#include <cstdint>
#include <string_view>

namespace Resources::Builtin {
struct Asset {
    int id;
    std::string_view path;
    constexpr std::string_view name() const { return path.substr(path.rfind('/') + 1); }
};

inline constexpr Asset assets[] = {
    {101, "assets/research/sfrlab.png"}, {104, "assets/research/sfrdefault.png"},
    {108, "assets/research/sfrcard.png"}, {109, "assets/active/sfframe.png"},
    {110, "assets/active/sfactive_default.png"}, {111, "assets/active/sfindicator_ring.png"},
    {112, "assets/active/sfindicator_target.png"}, {113, "assets/active/sfindicator_arrow.png"},
    {201, "assets/sound/Cards.wav"}, {202, "assets/sound/Select.wav"},
    {203, "assets/sound/Available.wav"},
    {401, "examples/ActSp/AreaAttack.shp"}, {402, "examples/ActSp/AutoBoard.shp"},
    {403, "assets/placement/sfexcl.shp"},
    {501, "assets/status/sfbar.png"}, {502, "assets/status/sfbarfill.png"},
    {503, "assets/status/sflevel.png"}
};

// YR MIX uses CRC32 of the uppercase basename with Westwood's partial-word padding.
constexpr std::uint32_t mixId(std::string_view name) {
    std::uint32_t crc = 0xffffffff;
    const auto tail = name.size() % 4;
    for (std::size_t i = 0; i < (name.size() + 3) / 4 * 4; ++i) {
        unsigned char c;
        if (i < name.size()) c = name[i];
        else if (i == name.size()) c = static_cast<unsigned char>(tail);
        else c = name[name.size() - tail];
        if (c >= 'a' && c <= 'z') c -= 'a' - 'A';
        crc ^= c;
        for (int bit = 0; bit < 8; ++bit)
            crc = (crc >> 1) ^ ((crc & 1) ? 0xedb88320u : 0u);
    }
    return ~crc;
}

struct Entry { std::uint32_t id, offset, length; };
static_assert(sizeof(Entry) == 12);
}
