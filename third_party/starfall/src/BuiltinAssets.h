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
    {503, "assets/status/sflevel.png"},
    {601, "assets/hexcards/hxframe_universal_common.png"},
    {602, "assets/hexcards/hxframe_universal_rare.png"},
    {603, "assets/hexcards/hxframe_universal_prismatic.png"},
    {604, "assets/hexcards/hxframe_allied_common.png"},
    {605, "assets/hexcards/hxframe_allied_rare.png"},
    {606, "assets/hexcards/hxframe_allied_prismatic.png"},
    {607, "assets/hexcards/hxframe_soviet_common.png"},
    {608, "assets/hexcards/hxframe_soviet_rare.png"},
    {609, "assets/hexcards/hxframe_soviet_prismatic.png"},
    {610, "assets/hexcards/hxframe_epsilon_common.png"},
    {611, "assets/hexcards/hxframe_epsilon_rare.png"},
    {612, "assets/hexcards/hxframe_epsilon_prismatic.png"},
    {613, "assets/hexcards/hxframe_foehn_common.png"},
    {614, "assets/hexcards/hxframe_foehn_rare.png"},
    {615, "assets/hexcards/hxframe_foehn_prismatic.png"},
    {616, "assets/hexcameos/hx_cameo_sthor.png"},
    {617, "assets/hexcameos/hx_cameo_shinbt.png"},
    {618, "assets/hexcameos/hx_cameo_heph.png"},
    {619, "assets/hexcameos/hx_cameo_grav.png"},
    {620, "assets/hexcameos/hx_cameo_dnoa.png"},
    {621, "assets/hexcameos/hx_cameo_yarock.png"},
    {622, "assets/hexcameos/hx_cameo_caest02.png"},
    {623, "assets/hexcameos/hx_cameo_yurix.png"},
    {624, "assets/hexcameos/hx_cameo_smamm.png"},
    {625, "assets/hexcameos/hx_cameo_perun.png"},
    {626, "assets/hexcameos/hx_cameo_cbris.png"},
    {627, "assets/hexcameos/hx_cameo_dhandl.png"},
    {628, "assets/hexcameos/hx_cameo_dhandr.png"},
    {629, "assets/hexcameos/hx_cameo_cahmg.png"},
    {630, "assets/hexcameos/hx_cameo_cassam.png"},
    {631, "assets/hexcameos/hx_cameo_cacann.png"},
    {632, "assets/hexcameos/hx_cameo_catur.png"},
    {633, "assets/hexcameos/hx_cameo_caart.png"},
    {634, "assets/hexcameos/hx_cameo_casam.png"},
    {635, "assets/hexcameos/hx_cameo_cadefb.png"},
    {636, "assets/hexcameos/hx_cameo_castrf.png"},
    {637, "assets/hexcameos/hx_cameo_capowr.png"},
    {638, "assets/hexcameos/hx_cameo_caoild.png"},
    {639, "assets/hexcameos/hx_cameo_canrct.png"},
    {640, "assets/hexcameos/hx_cameo_cabank.png"},
    {641, "assets/hexcameos/hx_cameo_caslab.png"},
    {642, "assets/hexcameos/hx_cameo_cafhosp.png"},
    {643, "assets/hexcameos/hx_cameo_caaero.png"},
    {644, "assets/hexcameos/hx_cameo_caacad.png"},
    {645, "assets/hexcameos/hx_cameo_caairp.png"},
    {646, "assets/hexcameos/hx_cameo_camach.png"},
    {647, "assets/hexcameos/hx_cameo_cadock.png"},
    {648, "assets/hexcameos/hx_cameo_cahmch.png"},
    {649, "assets/hexcameos/hx_cameo_catpad.png"},
    {650, "assets/hexcameos/hx_cameo_cabunk.png"},
    {651, "assets/hexcameos/hx_cameo_cafort.png"},
    {652, "assets/hexcameos/hx_cameo_cashld.png"},
    {653, "assets/hexcameos/hx_cameo_camisl.png"}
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
