#pragma once
#include <windows.h>
#include <cstdio>

// Local diagnostics only. Never feed clock values back into simulation.
namespace hex::diagnostics {
struct FramePerf {
    enum Stage { Sample, Track, Extra, Advance, Stats, Tail, Count };
    long long frequency{}, last{}, ticks[Count]{};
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
        ticks[stage] += t - last;
        last = t;
    }
    void finish(long long frame, unsigned objects) {
        if (!frequency) return;
        mark(Tail);
        if (objects > maxObjects) maxObjects = objects;
        if (++count < 120) return;
        if (!file) file = std::fopen("HEXCore.log", "a");
        if (file) {
            auto us = [&](Stage stage) { return ticks[stage] * 1000000LL / frequency / count; };
            std::fprintf(file, "HEXCore: PERF end=%lld frames=%u maxObjects=%u avgUs sample=%lld track=%lld extra=%lld advance=%lld stats=%lld tail=%lld\n",
                frame, count, maxObjects, us(Sample), us(Track), us(Extra), us(Advance), us(Stats), us(Tail));
            std::fflush(file);
        }
        for (auto& v : ticks) v = 0;
        maxObjects = count = 0;
    }
};
}
