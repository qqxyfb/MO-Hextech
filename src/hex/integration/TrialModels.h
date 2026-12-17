#pragma once

namespace hex::runtime {
struct Model { const char* id; const char* name; int side; const char* country; };
// Protocol order. Append models or bump net::protocol when changing this list.
// The infiltration rewards are shared across the three countries of each side.
constexpr Model infiltration[]={
    {"QUICK","跃迁载具",0,""},{"LIONH","狮心王轰炸机",0,""},
    {"CHRP","超时空监狱",0,""},{"AHVYBOT2","未来坦克阿尔法",0,""},
    {"GRUMBLE","轰鸣防空导弹",1,""},{"MAMM","天启坦克",1,""},
    {"SYCKLE","镰刃摩托车",1,""},{"IDRAG","铁龙坦克",1,""},
    {"TRACTOR","清道夫坦克",2,""},{"WORMQ","虫群女王",2,""},
    {"SEIZER","恶灵摄魂师",2,""},{"SALA","火蜥蜴空中战舰",2,""},
    {"PHNT","幻光多管火箭炮",3,""},{"SEITAAD","塞泰龙弩炮",3,""},
    {"ARCH","恐龟突击炮",3,""},{"RAMW","公羊",3,""}
};
} // namespace hex::runtime
