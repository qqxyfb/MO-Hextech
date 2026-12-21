#pragma once

#include <GeneralStructures.h>
class TechnoClass;
class HouseClass;

namespace ArtSp::TipsLabel {
void readRules();
void clear();
void refresh(TechnoClass* unit);
void forget(TechnoClass* unit);
bool project(TechnoClass*,HouseClass*,Point2D&);
void draw(int (*lift)(DWORD)=nullptr);
}
