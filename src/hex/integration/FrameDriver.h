#pragma once
#include "hex/core/CardSession.h"
#include <type_traits>
#include <optional>

namespace hex {
struct WorldPort {
    virtual ~WorldPort() = default;
    // Both calls run on the simulation thread. A rejected batch must have no side effects.
    virtual std::vector<Facts> read(Frame frame) const = 0;
    // Set only for a failed preflight attributable to one seat.
    std::optional<House> rejectedSeat;
    virtual bool tryCommit(Frame frame, const Report& report) = 0;
};
enum class Advance { Applied, Disabled, Duplicate, Gap, Rejected, Busy };

class FrameDriver {
public:
    explicit FrameDriver(CardSession initial) : live_(std::move(initial)) {}
    const CardSession& current() const { return live_; }
    Advance advance(Frame frame, WorldPort& world, std::vector<Intent> commands = {}) {
        return advanceBatch(frame,world,commands,nullptr);
    }
    // Returns exactly the applied inputs for recording. Discarded attempts
    // never publish their RNG, token counters, orders or presentation cues.
    Advance advanceIsolated(Frame frame, WorldPort& world, std::vector<Intent>& commands,
                            std::vector<Intent>& rejected) {
        rejected.clear();
        return advanceBatch(frame,world,commands,&rejected);
    }
private:
    Advance advanceBatch(Frame frame, WorldPort& world, std::vector<Intent>& commands,
                         std::vector<Intent>* rejected) {
        if (!live_.enabled()) return Advance::Disabled;
        if (busy_) return Advance::Busy;
        if (frame <= live_.frame()) return Advance::Duplicate;
        if (frame != live_.frame()+1) return Advance::Gap;
        struct Guard {
            bool& busy;
            ~Guard() { busy=false; }
        } guard{busy_};
        busy_=true;
        const auto facts=world.read(frame);
        for (;;) {
            auto staged=live_;
            auto report=staged.step(facts,commands);
            world.rejectedSeat.reset();
            if (world.tryCommit(frame,report)) {
                static_assert(std::is_nothrow_move_assignable<CardSession>::value, "commit must not throw");
                live_=std::move(staged);
                return Advance::Applied;
            }
            if (!rejected || !world.rejectedSeat) return Advance::Rejected;
            // At most one synchronized command per seat. Also keep any local
            // same-seat test sequence together to preserve dependencies.
            const auto end=std::remove_if(commands.begin(),commands.end(),[&](const Intent& c){
                if (c.house!=*world.rejectedSeat) return false;
                rejected->push_back(c);
                return true;
            });
            if (end==commands.end()) return Advance::Rejected;
            commands.erase(end,commands.end());
        }
    }
    CardSession live_;
    bool busy_=false;
};
} // namespace hex
