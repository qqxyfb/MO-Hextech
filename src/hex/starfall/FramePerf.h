#pragma once
#include <windows.h>
#include <cstdio>

// Local diagnostics only. Never feed clock values back into simulation.
namespace hex::diagnostics {
struct FramePerf {
    enum Stage { Sample, Track, Extra, Advance, Stats, Tail, Count };
    long long frequency{}, last{}, ticks[Count]{}, maxTicks[Count]{};
    long long weaponTicks{}, damageTicks{};
    unsigned long long weaponCalls{}, damageCalls{};
    unsigned count{}, maxObjects{};
    std::FILE* file{};

    ~FramePerf() { if (file) std::fclose(file); }

    void reset(bool enabled) {
        if (file) { std::fclose(file); file = nullptr; }
        *this = {};
        LARGE_INTEGER f;
        if (enabled && QueryPerformanceFrequency(&f)) frequency = f.QuadPart;
    }
    bool enabled() const { return frequency != 0; }
    static long long now() {
        LARGE_INTEGER t{};
        QueryPerformanceCounter(&t);
        return t.QuadPart;
    }
    void begin() { if (frequency) last = now(); }
    void mark(Stage stage) {
        if (!frequency) return;
        auto t = now();
        const long long dt = t - last;
        ticks[stage] += dt;
        if (dt > maxTicks[stage]) maxTicks[stage] = dt;
        last = t;
    }
    void addWeapon(long long t) { if (frequency) { weaponTicks += t; ++weaponCalls; } }
    void addDamage(long long t) { if (frequency) { damageTicks += t; ++damageCalls; } }
    void finish(long long frame, unsigned objects) {
        if (!frequency) return;
        mark(Tail);
        if (objects > maxObjects) maxObjects = objects;
        if (++count < 120) return;
        if (!file) file = std::fopen("HEXCore.log", "a");
        if (file) {
            auto us = [&](Stage stage) { return ticks[stage] * 1000000LL / frequency / count; };
            auto mus = [&](Stage stage) { return maxTicks[stage] * 1000000LL / frequency; };
            const long long wUs = weaponTicks * 1000000LL / frequency / count;
            const long long dUs = damageTicks * 1000000LL / frequency / count;
            std::fprintf(file, "HEXCore: PERF end=%lld frames=%u maxObjects=%u avgUs sample=%lld track=%lld extra=%lld advance=%lld stats=%lld tail=%lld mxUs mxSample=%lld mxTrack=%lld mxExtra=%lld mxAdvance=%lld mxStats=%lld mxTail=%lld wUs=%lld wCalls=%llu dUs=%lld dCalls=%llu\n",
                frame, count, maxObjects, us(Sample), us(Track), us(Extra), us(Advance), us(Stats), us(Tail),
                mus(Sample), mus(Track), mus(Extra), mus(Advance), mus(Stats), mus(Tail),
                wUs, weaponCalls, dUs, damageCalls);
            std::fflush(file);
        }
        for (auto& v : ticks) v = 0;
        for (auto& v : maxTicks) v = 0;
        weaponTicks = damageTicks = 0;
        weaponCalls = damageCalls = 0;
        maxObjects = count = 0;
    }
};
}
