#pragma once

// HX_DraftPauseV1: local main-thread query. Only the simulation gate may request a step.
namespace hxpause {
enum State : int { Inactive, Online, Hold, Step };

inline bool stop(State draft, bool manual, bool manualStep) {
    return !manualStep && (draft == Hold || (manual && draft != Step));
}
}
