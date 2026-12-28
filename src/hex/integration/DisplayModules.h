#pragma once
#include <windows.h>

namespace hxdisplay {
// Inspect resident modules only. Never resolve a mixed install by load order.
inline HMODULE resident(const wchar_t* released, const wchar_t* development) {
    HMODULE syx = GetModuleHandleW(released);
    HMODULE dll = GetModuleHandleW(development);
    if (syx && dll && syx != dll) {
        OutputDebugStringW(L"MO-Hextech: conflicting .syx and .dll display modules\n");
        return nullptr;
    }
    return syx ? syx : dll;
}
inline HMODULE coreModule() { return resident(L"HEXCore.syx", L"HEXCore.dll"); }
inline HMODULE displayModule() { return resident(L"MOExperience.syx", L"MOExperience.dll"); }
}
