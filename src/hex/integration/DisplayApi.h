#pragma once
#include <stdint.h>
#include <stddef.h>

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
    // Optional extension. V1 clients and cores with the original prefix still work.
    int32_t (HX_DISPLAY_CALL *drain)(int32_t)=nullptr;
    int32_t (HX_DISPLAY_CALL *typedDrain)(void*,int32_t)=nullptr;
    void (HX_DISPLAY_CALL *ranges)(void*,int32_t*,int32_t*)=nullptr;
    // Absorbable points and remaining protection frames use different units.
    int32_t (HX_DISPLAY_CALL *shield)(void*,int32_t*)=nullptr;
    // Signed Ares amount. A nonnegative remaining time denotes local reverse targeting.
    int32_t (HX_DISPLAY_CALL *support)(void*,int32_t,int32_t*)=nullptr;
    // Optional: 0 hides the object's health from the local viewer (伪装大师).
    int32_t (HX_DISPLAY_CALL *healthVisible)(void*)=nullptr;
    // Optional: non-weapon field/aura radius in map cells (0 = none). Appended in V1.
    int32_t (HX_DISPLAY_CALL *fieldRadius)(void*)=nullptr;
    // Final signed limit for (ordering house, type, native limit), not a delta.
    int32_t (HX_DISPLAY_CALL *buildLimit)(void*,void*,int32_t)=nullptr;
    // Optional: remaining per-hit immunity shield layers (0..5). Appended in V1.
    int32_t (HX_DISPLAY_CALL *shieldBlocks)(void*)=nullptr;
    void (HX_DISPLAY_CALL *rangeDetails)(void*,int32_t*,int32_t*)=nullptr;
};
using GetApi = const Api* (HX_DISPLAY_CALL *)();

inline bool compatible(const Api* api) {
    return api && api->version==1 && api->size>=offsetof(Api,drain) && api->health && api->seconds;
}
// A short V1 table may end exactly at the start of any optional member.
#define HX_OPTIONAL(name) inline bool has_##name(const Api* api) { \
    return compatible(api) && api->size >= offsetof(Api, name) + sizeof(api->name) && api->name; \
}
HX_OPTIONAL(drain)
HX_OPTIONAL(typedDrain)
HX_OPTIONAL(ranges)
HX_OPTIONAL(shield)
HX_OPTIONAL(support)
HX_OPTIONAL(healthVisible)
HX_OPTIONAL(fieldRadius)
HX_OPTIONAL(buildLimit)
HX_OPTIONAL(shieldBlocks)
HX_OPTIONAL(rangeDetails)
#undef HX_OPTIONAL
inline int buildLimit(const Api* api,void* house,void* type,int native) {
    return house && type && has_buildLimit(api) ? api->buildLimit(house,type,native) : native;
}
inline bool read(const Api* api, void* unit, Health& out) {
    Health value{};
    if (!unit || !compatible(api) || !api->health(unit,&value) ||
        value.base<=0 || value.maximum<=0 || value.current<0 || value.current>value.maximum) return false;
    out=value;
    return true;
}
inline int drain(const Api* api,int native,void* type=nullptr) {
    if(native<=0 || !has_drain(api)) return native;
    const auto adjusted=type && has_typedDrain(api) ? api->typedDrain(type,native) : api->drain(native);
    return adjusted>=0 && adjusted<=native ? adjusted : native;
}
inline int estimate(int frames,int bp) {
    if (frames<=0 || bp<=0 || bp==10000) return frames/15;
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
inline int fieldRadius(const Api* api,void* object) {
    if(!object || !has_fieldRadius(api)) return 0;
    const int value=api->fieldRadius(object);
    return value>0 && value<=64 ? value : 0;
}
inline int shieldBlocks(const Api* api,void* unit) {
    const int value=unit && has_shieldBlocks(api) ? api->shieldBlocks(unit) : 0;
    return value>0 ? value : 0;
}
inline bool healthVisible(const Api* api,void* unit) {
    if (!unit || !has_healthVisible(api)) return true;
    return api->healthVisible(unit)!=0;
}
}
#undef HX_DISPLAY_CALL
