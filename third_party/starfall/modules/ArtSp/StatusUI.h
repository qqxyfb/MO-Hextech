#pragma once
#include "../../src/PassiveTypes.h"

namespace ArtSp::Status {
using PassiveRules::ConfigFormula;
enum class Display { Always, Selected, Hover, SelectedOrHover };
enum class Audience { Self, Allies, All };
struct Style {
    Display display=Display::Selected;
    Audience audience=Audience::Self;
    int priority=0;
    Point2D offset{};
    std::optional<ColorStruct> color;
};
struct Settings {
    Style bar,number,buffs;
    int iconSize=16,spacing=2,maxCount=6;
};
struct Config {
    Style bar,number,buff;
    ConfigFormula value,maximum,digits;
    std::string barFrame,numberFrame,texture,icon;
    std::wstring name,description;
    Point2D textOffset{};
    int fontSize=12;
    bool stacks=true,duration=true,owned=false;
};
struct Badge {
    const Config* config;
    int stacks,total,remaining;
};
struct Row {
    const Config* bar=nullptr;
    const Config* number=nullptr;
    double ratio=0;
    int digits=0;
    int extra=0;
    std::vector<Badge> badges;
};
void resetImages();
bool overIcons(Point2D,const RectangleStruct&,bool building);
int paint(const Settings&,const Row&,Point2D,TechnoClass*,RectangleStruct&);
void drawTooltip();
}
