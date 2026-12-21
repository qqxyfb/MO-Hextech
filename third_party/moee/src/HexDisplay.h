#pragma once
#include <windows.h>
#include "../../../src/hex/integration/DisplayApi.h"

// Both plugins are loaded before the first game UI callback and remain
// resident. Cache absence too, so standalone MOEE never probes per frame.
inline const hxdisplay::Api* HexDisplay() {
    static bool resolved = false;
    static const hxdisplay::Api* api = nullptr;
    if (!resolved) {
        resolved = true;
        HMODULE core = GetModuleHandleW(L"HEXCore.dll");
        if (core) {
            auto get = reinterpret_cast<hxdisplay::GetApi>(GetProcAddress(core, "HX_GetDisplayApiV1"));
            if (get) api = get();
        }
    }
    return api;
}
