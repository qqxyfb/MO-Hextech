#pragma once
#include "hex/ui/CardPanel.h"
#include "hex/draft/DraftPreference.h"

namespace hex::ui {
// Owned by one runtime session. The chooser can open while the simulation is
// paused, so the first render must work even without another simulation tick.
class PreferencePreview {
    using Odds = std::array<std::array<unsigned,4>,4>;
    Frame sampled = -1;
    House seat = 0;
    Key token = 0, sequence = 0;
    bool estimate = false;
    Odds odds{};
    static std::string sourceName(Source source) {
        switch(source) {
        case Source::Initial: return "开局";
        case Source::Buy1: case Source::Buy2: case Source::Buy3: case Source::BuyRepeat: return "购买";
        case Source::Relief: return "翻盘馈赠";
        case Source::N1: case Source::N2: case Source::N3: return "科技奖励";
        case Source::Supply: return "海克斯补给";
        case Source::FateGift: return "命运馈赠";
        case Source::Test: return "测试";
        default: return "时间奖励";
        }
    }
    static Odds illustration(Source source,unsigned percent) {
        Odds rows{};
        for(unsigned i=0;i<rows.size();++i) {
            const auto w=draft::tierWeights(source,{true,true,true},i,percent);
            const unsigned sum=w[0]+w[1]+w[2];
            unsigned acc=0, previous=0;
            for(unsigned t=0;t<3;++t) {
                acc+=w[t]*10000;
                const unsigned next=(acc+sum/2)/sum;
                rows[i][t]=next-previous;
                previous=next;
            }
        }
        return rows;
    }
public:
    void update(View& view,const CardSession& game,const Catalog& catalog,const std::vector<Facts>& world) {
        if(!view.draftPreferences || view.house>=world.size() || view.house>=game.matchConfig().houses) return;
        const auto& player=game.view(view.house);
        const bool fresh=sampled<0 || seat!=view.house || game.frame()<sampled;
        const bool unopened=!player.queue.empty() && !player.offer.version;
        const Source source=player.queue.empty()?Source::Time1:player.queue.front().source;
        // Only the open picker scans live card eligibility. No RNG calls and
        // no full-catalog scan in the normal per-frame panel refresh.
        if(fresh || view.token!=token || view.sequence!=sequence || estimate!=unopened ||
           (unopened && game.frame()!=sampled)) {
            seat=view.house;
            token=view.token;
            sequence=view.sequence;
            sampled=game.frame();
            estimate=unopened;
            odds=estimate ? game.preferenceOdds(seat,&world[seat],&world)
                          : illustration(source,catalog.preferencePercent());
        }
        view.preferenceOdds=odds;
        view.preferenceEstimate=estimate;
        view.preferenceSource=sourceName(source)+(estimate ? " · 首格预估" : " · 比例示例");
        if(estimate && source==Source::Initial) view.preferenceSource=view.preferenceCountry+view.preferenceSource;
    }
};
} // namespace hex::ui
