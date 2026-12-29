#pragma once
#include <stdint.h>

// ownedOrProduced already includes the factory objects counted by duplicate.
inline int BQ_Remaining(int limit, int ownedOrProduced, int simulated, int duplicate,
                        int local, int capacity)
{
    if (!limit) return capacity;
    const int64_t cap = limit > 0 ? limit : -int64_t(limit);
    const int64_t room = cap - ownedOrProduced - (simulated - duplicate) - local;
    return room <= 0 ? 0 : room >= capacity ? capacity : int(room);
}
