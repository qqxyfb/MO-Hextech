#include "hex/core/CardSession.h"
#include "hex/integration/CampaignRoster.h"
#include "hex/ui/CardPanel.h"
#include <fstream>
#include <iostream>
#include <stdexcept>

using namespace hex;
using namespace hex::campaign;
static std::string current;
#define REQUIRE(x) do { if(!(x)) throw std::runtime_error(current+" line "+std::to_string(__LINE__)+": " #x); } while(false)

int main() try {
    std::ifstream setup("config/HEXCore.ini");
    REQUIRE(setup && trialMap(setup).empty());
    std::ifstream source("config/HEXCore.ini");
    auto catalog=Catalog::parse(source);
    std::ifstream full("config/HEXCore.ini");
    std::ostringstream malformed;
    malformed<<full.rdbuf()<<"\n[HX.Campaign]\nTrialMap=\nTrialMap=*\n[HX.Campaign.A01]\ninvalid field\n";
    std::istringstream mixed(malformed.str()),trialSettings(malformed.str()),pilotSettings(malformed.str());
    REQUIRE(Catalog::parse(mixed).fingerprint()==catalog.fingerprint());
    Policy pilot;
    REQUIRE(trialMap(trialSettings).empty() && !Policy::parse(pilotSettings,pilot));
    for(const auto* bad:{"*","All","spawnmap.ini","AREDDAWN.MAP","folder/AEAGLESFLY.MAP","AEAGLESFLY.MAP,AROADTRIP.MAP"}) {
        std::istringstream ini(std::string("[HX.Campaign]\nTrialMap=")+bad);
        REQUIRE(trialMap(ini).empty());
    }
    REQUIRE(!lookup("AREDDAWN.MAP") && !lookup("spawnmap.ini"));
    unsigned slots=0, ready=0, masks=0, hands=0, picks=0;
    Models maps;
    const char* sides[]={"Allied","Soviet","Epsilon","Foehn"};
    for(const auto& row:profiles()) {
        current=row.map;
        REQUIRE(maps.insert(row.map).second && lookup(row.map)==&row);
        REQUIRE(row.bytes>0 && row.crc && row.side>=0 && row.side<4);
        REQUIRE(row.cards.size()>=2 && row.cards.size()<=3);
        std::istringstream ini("[HX.Campaign]\nTrialMap="+current+"\n");
        REQUIRE(trialMap(ini)==current);
        for(const auto& card:row.cards) {
            REQUIRE(catalog.all().count(card.id));
            REQUIRE(!(card.difficultyMask & ~row.difficultyMask));
            ++slots;
        }
        Trial trial;
        bool any=false;
        for(unsigned level=0;level<3;++level) {
            Policy policy;
            ++masks;
            const bool prepared=trial.prepare(row,level,policy);
            if(current=="EHUEHUE.MAP" || current=="EBREED.MAP" || current=="EREALITY.MAP") REQUIRE(!prepared);
            if(!prepared) {
                for(const auto& card:row.cards) REQUIRE(!(card.difficultyMask & (1u<<level)) || !implemented(card.id));
                continue;
            }
            any=true;
            REQUIRE(trial.difficulty==(1u<<level) && policy.rounds.size()==1);
            REQUIRE(!policy.cards.empty() && policy.cards.size()<=3);
            World w;
            w.owned=trial.focus;
            REQUIRE(!trial.arrived(w)); // Riding a transport / only defined as a team is not arrival.
            for(const auto& excluded:trial.excluded) REQUIRE(!trial.object(excluded));
            w.deployed=trial.focus;
            for(const auto& group:trial.groups) for(const auto& gate:group)
                if(gate.rfind("__TRIGGER_",0)==0) w.triggered.insert(gate.substr(10));
            w.orders=trial.production;
            w.vsInfantry=w.vsArmor=trial.focus;
            w.mining=true;
            REQUIRE(trial.arrived(w));
            for(const auto& group:trial.groups) {
                World partial=w;
                for(const auto& member:group) {
                    partial.deployed.erase(member);
                    if(member.rfind("__TRIGGER_",0)==0) partial.triggered.erase(member.substr(10));
                    if(member=="__ORDER__") partial.orders.clear();
                    if(member=="__MINING__") partial.mining=false;
                }
                REQUIRE(!trial.arrived(partial));
            }
            Match match;
            match.campaign=match.campaignFixed=true;
            match.sides={row.side};
            match.factions={sides[row.side]};
            match.subfactions={subfaction(row.country)};
            match.campaignRounds=policy.rounds;
            match.campaignId=current+"/"+std::to_string(level)+"/"+std::to_string(policy.fingerprint);
            CardSession base(catalog,match);
            REQUIRE(base.enabled());
            Facts f;
            f.campaignReady=1;
            for(const auto& rule:policy.cards) {
                REQUIRE(!rule.applies(World{}) && rule.applies(w));
                f.campaignEligible.insert(rule.id);
            }
            base.step({f});
            REQUIRE(base.view(0).queue.empty());
            f.campaignPlayable=true;
            for(unsigned bits=0;bits<(1u<<policy.cards.size());++bits) {
                auto live=base;
                f.campaignEligible.clear();
                std::vector<Id> expected;
                for(size_t n=0;n<policy.cards.size();++n) if(bits & (1u<<n)) {
                    expected.push_back(policy.cards[n].id);
                    f.campaignEligible.insert(policy.cards[n].id);
                }
                live.step({f});
                const auto& p=live.view(0);
                REQUIRE(p.offer.choices==expected && p.rerolls==0 && !live.campaignCanReroll(f));
                REQUIRE((live.campaignRound()==0)==expected.empty());
                ++hands;
                auto ui=hex::ui::present(live,catalog,0,100000,&f);
                REQUIRE(ui.fixedDraft && !ui.canRefresh);
                auto saved=live.save();
                auto restored=base;
                REQUIRE(restored.restore(saved) && restored.save()==saved);
                if(expected.empty()) continue;
                for(unsigned n=0;n<expected.size();++n) {
                    auto chosen=restored;
                    chosen.step({f},{{0,1,Operation::Pick,p.queue.front().id,p.offer.version,n}});
                    REQUIRE(!chosen.campaignRound() && chosen.view(0).grants.size()==1);
                    REQUIRE(chosen.view(0).grants.front().card==expected[n]);
                    auto again=base;
                    REQUIRE(again.restore(chosen.save()));
                    again.step({f});
                    REQUIRE(again.view(0).queue.empty() && again.view(0).grants.size()==1);
                    ++picks;
                }
            }
        }
        ready+=any;
    }
    REQUIRE(maps.size()==77 && masks==231 && slots==226 && ready>0 && ready<=75);
    std::cout<<"PASS campaign roster maps="<<maps.size()<<" difficulties="<<masks<<" slots="<<slots
             <<" trial-ready="<<ready<<" dynamic-subsets="<<hands<<" pick-restores="<<picks<<"\n";
} catch(const std::exception& e) {
    std::cerr<<"FAIL "<<e.what()<<"\n";
    return 1;
}
