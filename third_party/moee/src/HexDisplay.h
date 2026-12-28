#pragma once
#include <windows.h>
#include "../../../src/hex/integration/DisplayApi.h"

#include "../../../src/hex/integration/DisplayModules.h"

// Recheck a missing or ambiguous module on the next scenario edge only.
inline const hxdisplay::Api* HexDisplay(bool refresh = false) {
    static bool resolved = false;
    static const hxdisplay::Api* api = nullptr;
    if (!resolved || refresh) {
        resolved = true;
        api = nullptr;
        if (HMODULE core = hxdisplay::coreModule()) {
            auto get = reinterpret_cast<hxdisplay::GetApi>(GetProcAddress(core, "HX_GetDisplayApiV1"));
            if (get) api = get();
        }
    }
    return api;
}
