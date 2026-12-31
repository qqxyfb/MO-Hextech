#pragma once
#include "hex/core/CardSession.h"
#include "hex/integration/CampaignRules.h"
#include "hex/integration/RuntimeRules.h"
#include <array>
#include <locale>
#include <sstream>
#include <string_view>

namespace hex::campaign {

// A01's original mobile order whitelist. Other missions authorize their own
// models. The typed factory object decides the lane, never the country.
inline int productionLine(std::string_view model) {
    for (auto id : {"E1","GGI","ADOG","ENGINEER","AMEDIC"}) if (model == id) return 0;
    for (auto id : {"AHMV","ETNK","FV","CMIN"}) if (model == id) return 1;
    return -1;
}

struct ProductionOrder {
    Key factory = 0, object = 0;
    Id model;
    int total = 0, remaining = 0, stage = 0;
    bool suspended = false, onHold = false;
    Key queue = 0;

    bool valid() const {
        return factory && object && !model.empty() && model.size() < 32 && total > 0 &&
               remaining >= 0 && remaining <= total && stage >= 0 && stage <= 54;
    }
    bool same(const ProductionOrder& other) const {
        return object && factory == other.factory && object == other.object &&
               model == other.model && total == other.total;
    }
    bool follows(const ProductionOrder& previous) const {
        return same(previous) && remaining <= previous.remaining && stage >= previous.stage;
    }
    int paid() const { return total - remaining; }
    bool nearCompletion(int timeBP=10000) const {
        // The native handoff clears stage 54. Stacked campaign cards can
        // prepay several steps before the engine takes the final payment.
        // Bound that gap by the fastest native rate and this order's own
        // locked budget, never a later card's improved quote.
        // GetCostPerStep divides the outstanding balance by (54 - stage).
        // Merely advancing a scripted order to 53 after a token payment
        // cannot prove a purchase.
        const auto ceiling = (std::int64_t(total) + 53) / 54;
        return valid() && (stage >= 52 || runtime::prepaidEnd(1,stage,timeBP)==53) &&
               paid() > 0 && remaining <= (54 - stage) * ceiling;
    }
};

struct ProductionLine {
    ProductionRun run;
    ProductionOrder order;
    int timeBP = 10000;
    // Number of formal grants (not tactics) present when this object was
    // ordered. Grants are append-only in campaign mode.
    unsigned opened = 0;

    // A placement can already be visible while the engine is pricing the
    // next object. The quote must not consume a delivery or reset the run.
    ProductionRun preview(bool delivered, bool stillQueued, bool combatBatch) const {
        auto result = run;
        if (order.object && !stillQueued) {
            if (delivered && order.nearCompletion(timeBP)) result.finish(order.model,combatBatch);
            else result = {}; // canceled, handed over or no evidence of payment
        }
        return result;
    }

    template<typename Budget>
    void observe(const ProductionOrder& current, bool delivered, bool combatBatch,
                 unsigned grantCount, Budget budget) {
        if (current.follows(order)) {
            order = current;
            return;
        }
        run = preview(delivered,false,combatBatch);
        order = current;
        opened = order.object ? grantCount : 0;
        if (order.object && order.model != run.model) run = {};
        timeBP = order.object ? budget(run) : 10000;
    }

    // Persist a witness of the native order for validation only. Never write
    // back its balance, queue, timer or object on resume.
    std::string encode(bool six) const {
        std::ostringstream s;
        s.imbue(std::locale::classic());
        s << (run.model.empty() ? "-" : run.model) << ' ' << run.completed << ' '
          << timeBP << ' ' << order.factory << ' ' << order.object << ' '
          << (order.model.empty() ? "-" : order.model) << ' ' << order.total << ' '
          << order.remaining << ' ' << order.stage << ' ' << order.suspended << ' '
          << order.onHold << ' ' << order.queue;
        if (six) s << ' ' << opened << ' ' << run.batch;
        s << '\n';
        return s.str();
    }
};

struct ProductionLedger {
    // The first four entries match lineOf() and gRuns. Buildings need their
    // own locked budgets but must never count toward mobile-unit streaks.
    static constexpr int mobile = 4;
    static constexpr int facilities = 4, defenses = 5, count = 6;
    // The HXM3/HXM4 production section includes any MPS1 controller prefix.
    static constexpr std::size_t maxBytes = Snapshot::maxPart[3];
    std::array<ProductionLine,count> lines;
    using Orders = std::array<ProductionOrder,count>;

    std::string save(const Orders& native) const {
        // Preserve the two-line A01 encoding when there is no additional
        // state. Any extra active queue or completed run requires all lanes.
        const bool extended = std::any_of(lines.begin()+2, lines.end(), [](const auto& line) {
            return line.order.object || line.run.completed;
        });
        const bool six = std::any_of(lines.begin(),lines.end(),[](const auto& line) {
            return line.opened || line.run.batch;
        });
        std::string out = six ? "MPR3\n" : extended ? "MPR2\n" : "MPR1\n";
        for (int i = 0; i < count; ++i) {
            auto line = lines[i];
            // The final time adjustment may have prepaid one or more stages.
            if (native[i].object) {
                if (!native[i].valid() || !native[i].follows(line.order)) return {};
                line.order = native[i];
            } else if (line.order.object) return {};
            if (six || extended || i < 2) out += line.encode(six);
        }
        return out.size() <= maxBytes ? out : std::string{};
    }

    template<typename ResolveLane>
    bool load(const std::string& bytes, const Orders& native, ResolveLane resolve) {
        if (bytes.empty() || bytes.size() > maxBytes) return false;
        ProductionLedger tmp;
        std::istringstream in(bytes);
        in.imbue(std::locale::classic());
        Id magic;
        if (!(in >> magic) || (magic != "MPR1" && magic != "MPR2" && magic != "MPR3")) return false;
        const int length = magic == "MPR1" ? 2 : count;
        for (int i = 0; i < length; ++i) {
            auto& line = tmp.lines[i];
            auto& run = line.run;
            auto& order = line.order;
            if (!(in >> run.model >> run.completed >> line.timeBP >> order.factory >> order.object
                    >> order.model >> order.total >> order.remaining >> order.stage
                    >> order.suspended >> order.onHold >> order.queue)) return false;
            if (magic == "MPR3" && (!(in >> line.opened >> run.batch) ||
                line.opened > 6 || (!order.object && line.opened) ||
                run.batch < 0 || run.batch > 3 ||
                (run.batch && ((i!=1 && i!=2) || run.completed < std::min(run.batch,2))))) return false;
            if (run.model == "-") run.model.clear();
            if (order.model == "-") order.model.clear();
            if (run.completed < 0 || run.completed > 2 || run.model.size() >= 32 ||
                (run.completed ? (i >= mobile || run.model.empty() || resolve(run.model) != i)
                               : !run.model.empty())) return false;
            if (order.object) {
                if (!order.valid() || resolve(order.model) != i || (run.completed && run.model != order.model) ||
                    line.timeBP <= 0 || line.timeBP > 10000) return false;
            } else if (line.timeBP != 10000 || order.factory || !order.model.empty() ||
                       order.total || order.remaining || order.stage ||
                       order.suspended || order.onHold || order.queue) return false;
        }
        if (tmp.save(native) != bytes) return false;
        *this = std::move(tmp);
        return true;
    }
};
} // namespace hex::campaign
