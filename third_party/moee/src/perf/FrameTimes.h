#pragma once

// Static storage in MOEE. Each bin represents (lower, upper] microseconds.
// Overflow is conservatively reported as the longest observed interval.
struct FrameTimes {
    enum { Width=50, Bins=5000 };
    unsigned histogram[Bins+1];
    unsigned samples, longest, over33, over50, over100;

    void add(unsigned us) {
        unsigned i=us ? (us-1)/Width : 0;
        ++histogram[i>Bins ? Bins : i];
        ++samples;
        if (us>longest) longest=us;
        if (us>33000) ++over33;
        if (us>50000) ++over50;
        if (us>100000) ++over100;
    }
    unsigned percentile(unsigned percent) const {
        if (!samples) return 0;
        unsigned rank=(samples*percent+99)/100;
        for (unsigned i=0;i<Bins;++i) {
            if (rank<=histogram[i]) {
                unsigned upper=(i+1)*Width;
                return upper<longest ? upper : longest;
            }
            rank-=histogram[i];
        }
        return longest;
    }
    void clear() {
        for (unsigned i=0;i<=Bins;++i) histogram[i]=0;
        samples=longest=over33=over50=over100=0;
    }
};
