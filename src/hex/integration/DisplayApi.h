#pragma once
#include <stdint.h>

// Main-thread, synchronous and read-only. Pointers are borrowed from the engine
// for one call. No ownership, STL objects or exception state cross the DLL ABI.
#if defined(_WIN32)
#define HX_DISPLAY_CALL __cdecl
#else
#define HX_DISPLAY_CALL
#endif
namespace hxdisplay {
struct Health {
    int32_t current, maximum, base;
};
using ReadHealth = int32_t (HX_DISPLAY_CALL *)(void*, Health*);
using BuildSeconds = int32_t (HX_DISPLAY_CALL *)(void*, int32_t);
struct Api {
    uint32_t version, size;
    ReadHealth health;
    BuildSeconds seconds;
};
using GetApi = const Api* (HX_DISPLAY_CALL *)();

inline bool compatible(const Api* api) {
    return api && api->version==1 && api->size>=sizeof(Api) && api->health && api->seconds;
}
inline bool read(const Api* api, void* unit, Health& out) {
    Health value{};
    if (!unit || !compatible(api) || !api->health(unit,&value) ||
        value.base<=0 || value.maximum<=0 || value.current<0 || value.current>value.maximum) return false;
    out=value;
    return true;
}
inline int estimate(int frames,int bp) {
    if (frames<=0 || bp<=0 || bp>=10000) return frames/15;
    const int seconds=int((int64_t(frames)*bp + 75000)/150000);
    return seconds>0 ? seconds : 1;
}
inline int seconds(const Api* api,void* type,int frames) {
    if (type && frames>0 && compatible(api)) {
        const int result=api->seconds(type,frames);
        if (result>=0) return result;
    }
    return frames/15;
}
}
#undef HX_DISPLAY_CALL
