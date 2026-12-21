#pragma once
#include <Windows.h>
#include <optional>
#include <string>

class BulletClass;
class WeaponTypeClass;
class TechnoClass;
namespace ActSp::Decoys {
bool enabled();
bool isLauncher(WeaponTypeClass* weapon);
void readRules();
void bind(WeaponTypeClass* weapon, const std::optional<std::string>& enabled,
          const std::optional<std::string>& duration, const std::optional<std::string>& chance,
          const std::optional<std::string>& radius);
void onLaunch(BulletClass* bullet);
bool isFlare(DWORD id);
DWORD move(BulletClass* bullet);
void forgetBullet(BulletClass* bullet);
void forgetUnit(DWORD id);
void reset();
}
