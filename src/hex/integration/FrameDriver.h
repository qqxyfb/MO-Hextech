#pragma once
#include "hex/core/CardSession.h"
#include <type_traits>

namespace hex {
struct WorldPort {
    virtual ~WorldPort() = default;
    // Both calls run on the simulation thread. A rejected batch must have no side effects.
    virtual std::vector<Facts> read(Frame frame) const = 0;
    virtual bool tryCommit(Frame frame, const Report& report) = 0;
};
enum class Advance { Applied, Disabled, Duplicate, Gap, Rejected, Busy };

class FrameDriver {
public:
    explicit FrameDriver(CardSession initial) : live_(std::move(initial)) {}
    const CardSession& current() const { return live_; }
    Advance advance(Frame frame, WorldPort& world, std::vector<Intent> commands = {}) {
        if (!live_.enabled()) return Advance::Disabled;
        if (busy_) return Advance::Busy;
        if (frame <= live_.frame()) return Advance::Duplicate;
        if (frame != live_.frame()+1) return Advance::Gap;
        struct Guard {
            bool& busy;
            ~Guard() { busy=false; }
        } guard{busy_};
        busy_=true;
        auto staged=live_; // definitions are immutable and shared
        auto report=staged.step(world.read(frame),std::move(commands));
        if (!world.tryCommit(frame,report)) return Advance::Rejected;
        static_assert(std::is_nothrow_move_assignable<CardSession>::value, "commit must not throw");
        live_=std::move(staged);
        return Advance::Applied;
    }
private:
    CardSession live_;
    bool busy_=false;
};
} // namespace hex
