#pragma once

// Only pair adjacent main-view boundaries. A skipped hook invalidates its interval.
struct ViewTiming {
    enum Stage { Idle, Map, UI, Gap };
    Stage pending;
    long long start;
    void begin(Stage stage, long long tick) {
        pending = tick ? stage : Idle;
        start = tick;
    }
    long long finish(Stage stage, long long tick) {
        const bool valid = pending == stage && tick > start;
        pending = Idle;
        return valid ? tick - start : 0;
    }
};
