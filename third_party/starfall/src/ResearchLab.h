#pragma once
#include <GeneralStructures.h>
#include <string>

namespace ResearchLab {
enum class Kind { Grant, Spawn };
struct Command {
    Kind kind;
    int house;
    std::string id;
    CellStruct location{};
    int count=1;
    bool elite=false;
};
void setGlobalEnabled(bool enabled);
bool enabled();
bool enqueue(Command command);
bool hasBaseline();
bool reloadBaseline();
const std::wstring& status();
}
