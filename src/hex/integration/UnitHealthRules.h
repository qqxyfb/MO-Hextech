#pragma once

namespace hex::runtime {

// Native "kill object by dealing its current Health" call sites copy native display Health into a
// local int and call ReceiveDamage with IgnoreDefenses=true, PreventPassengerEscape=true. For units
// in a UnitHealth::Pool, native Health is projected onto the base Strength scale while Pool.current
// holds true hit points; Starfall's &obj->Health special case misses the local-copy form.
inline bool isNativeSelfKillDamage(int damageValue, int nativeHealth, int poolCurrent,
                                   bool ignoreDefenses, bool preventPassengerEscape,
                                   bool isC4Warhead, bool isParasiteWarhead) {
    return poolCurrent > 0 && nativeHealth > 0 && damageValue == nativeHealth &&
           ignoreDefenses && preventPassengerEscape && (isC4Warhead || isParasiteWarhead);
}

} // namespace hex::runtime
