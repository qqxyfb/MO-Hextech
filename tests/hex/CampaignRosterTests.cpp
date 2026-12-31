#include "hex/core/CardSession.h"
#include "hex/integration/CampaignRoster.h"
#include "hex/integration/CampaignSix.h"
#include "hex/integration/RuntimeRules.h"
#include "hex/ui/CardPanel.h"
#include <fstream>
#include <iostream>
#include <stdexcept>

using namespace hex;
using namespace hex::campaign;
static std::string current;
#define REQUIRE(x) do { if(!(x)) throw std::runtime_error(current+" line "+std::to_string(__LINE__)+": " #x); } while(false)

static void eligibility(const Rule& rule, const World& full) {
    REQUIRE(rule.applies(full) && !rule.applies(World{}));
    World missing=full;
    if(rule.condition=="AnyInfantry") missing.safeInfantry=false;
    else if(rule.condition=="AnyShooter") missing.safeShooter=false;
    else if(rule.condition=="Mining") missing.mining=false;
    else if(rule.condition=="Order") {
        missing.orders.clear();
        // Owning every type, with no legal purchase, cannot authorize an order.
        missing.owned.insert(rule.models.begin(),rule.models.end());
    } else if(rule.condition=="Pair" || rule.condition=="Crew") {
        REQUIRE(!rule.partners.empty());
        for(const auto& id:rule.partners) {
            missing.owned.erase(id);
            missing.orders.erase(id);
        }
        REQUIRE(!rule.applies(missing));
        if(rule.condition=="Pair") {
            missing.orders.insert(rule.partners.begin(),rule.partners.end());
            REQUIRE(!rule.applies(missing)); // A partner must actually be present.
        }
        missing=full;
        for(const auto& id:rule.models) {
            missing.orders.erase(id);
            missing.owned.erase(id);
        }
    } else if(rule.condition=="AmmoInfantry") missing.vsInfantry.clear();
    else if(rule.condition=="AmmoArmor") missing.vsArmor.clear();
    else {
        REQUIRE(rule.condition=="Combat");
        for(const auto& id:rule.models) {
            missing.orders.erase(id);
            missing.owned.erase(id);
        }
    }
    REQUIRE(!rule.applies(missing));
}

static void malformedProfile() {
    auto row=profiles()[0];
    Trial trial;
    Policy plan;
    REQUIRE(trial.prepare(row,0,plan));
    REQUIRE(!trial.prepare(row,3,plan) && !trial.row && plan.cards.empty());
    const auto refuse=[&](CampaignProfile bad) {
        REQUIRE(!trial.prepare(bad,0,plan) && !trial.row && trial.groups.empty() && plan.cards.empty());
    };
    auto bad=row; bad.cards[0].kind="order"; refuse(bad);
    bad=row; bad.cards[0].id="HX_U_ECO_02"; refuse(bad);
    bad=row; bad.cards[1]=bad.cards[0]; refuse(bad);
    bad=row; bad.cards[0].models=row.excluded; refuse(bad);
    bad=row; bad.entryGroups="__TRIGGER_not_in_signals"; refuse(bad);
    bad=row; bad.entryGroups="__ORDER__"; refuse(bad);
    bad=row; bad.combatOrders="UNKNOWN"; refuse(bad);
    bad=row; bad.combatOrders=row.excluded; refuse(bad);
    bad=row; bad.entryGroups="__LOCAL_7__"; refuse(bad);
    bad=row; bad.entryGroups="__MISSING__"; refuse(bad);
    bad=row; bad.crc=0; refuse(bad);
    bad=row; bad.difficultyMask=8; refuse(bad);
    REQUIRE(!implemented("HX_U_ECO_02") && !implemented(""));
}

// Exercise production-generated campaign plans and the real draft, controller
// and HX5 codec. The engine's per-frame facts are injected. These cases check
// the offer contract, not the existence of a particular unit in a live map.
struct SixCoverage {
    unsigned maps=0, mixedPicks=0, repeatPicks=0, restores=0, stale=0, roots=0;
};

static void coldSix(CardSession& live,const CardSession& pristine,SixCoverage& totals) {
    const auto data=live.save();
    auto cold=pristine;
    REQUIRE(!data.empty() && cold.restore(data) && cold.save()==data);
    live=std::move(cold);
    ++totals.restores;
}

static Id checkSixOffer(const Catalog& catalog,const CardSession& game,const Facts& facts,unsigned round,
                        bool repeatOnly,Intent& pick) {
    const auto& p=game.view(0);
    const auto& match=game.matchConfig();
    const auto& hand=p.offer;
    const auto expectedTier=Rarity((round-1)%3);
    REQUIRE(game.campaignRound()==round && p.queue.size()==1 && p.queue.front().id==round);
    REQUIRE(p.queue.front().source==Source::Campaign && p.queue.front().rarity==expectedTier);
    REQUIRE(p.rerolls==unsigned(!match.campaignFixed && round%2==1) && !p.paidRerolls);
    REQUIRE(hand.version && !hand.choices.empty() && hand.choices.size()<=3);
    REQUIRE(hand.rarities.size()==hand.choices.size() && hand.locked.size()==hand.choices.size());
    const auto& allowed=match.campaignRounds.at(round-1);
    const auto ui=hex::ui::present(game,catalog,0,5000,&facts);
    REQUIRE(ui.campaign && ui.sixRounds && ui.round==round && ui.cards.size()==hand.choices.size());
    REQUIRE(ui.version==hand.version && ui.token==round && !ui.rerollCost);
    Models seen;
    int selected=-1;
    const auto held=[&](const Id& id){
        return std::any_of(p.grants.begin(),p.grants.end(),[&](const auto& g){return g.card==id;});
    };
    for(size_t i=0;i<hand.choices.size();++i) {
        const auto& id=hand.choices[i];
        REQUIRE(facts.campaignEligible.count(id) && seen.emplace(id).second && !hand.locked[i]);
        REQUIRE(ui.cards[i].id==id && ui.cards[i].rarity==expectedTier && hand.rarities[i]==expectedTier);
        if(catalog.all().count(id)) {
            const auto& card=catalog.at(id);
            REQUIRE(!repeatOnly && !held(id) && card.rarity==expectedTier);
            REQUIRE(std::find(allowed.begin(),allowed.end(),id)!=allowed.end());
            REQUIRE(std::all_of(card.all.begin(),card.all.end(),held));
            REQUIRE(card.any.empty() || std::any_of(card.any.begin(),card.any.end(),held));
            for(const auto& grant:p.grants) {
                const auto& previous=catalog.at(grant.card);
                for(const auto& group:card.groups)
                    REQUIRE(std::find(previous.groups.begin(),previous.groups.end(),group)==previous.groups.end());
                REQUIRE(std::find(previous.exclude.begin(),previous.exclude.end(),id)==previous.exclude.end());
                REQUIRE(std::find(card.exclude.begin(),card.exclude.end(),grant.card)==card.exclude.end());
            }
            if(selected<0) selected=int(i);
        } else {
            REQUIRE(id.size()==5 && id.substr(0,2)=="B0" && id[2]>='1' && id[2]<='4');
            REQUIRE(id[3]=='-' && id[4]=="CRP"[(round-1)%3]);
        }
    }
    if(repeatOnly) {
        REQUIRE(hand.choices.size()==1 && !ui.canRefresh);
        REQUIRE(hand.choices.front()==Id("B02-")+"CRP"[(round-1)%3]);
    }
    if(selected<0) selected=0;
    hex::ui::Controller panel;
    panel.show(ui);
    REQUIRE(!panel.submit(ui,Operation::Buy,1) && !panel.submit(ui,Operation::Lock,0));
    REQUIRE(!panel.submit(ui,Operation::Decline));
    panel.select(ui,selected);
    REQUIRE(panel.submit(ui,Operation::Pick) && panel.pending);
    pick=*panel.pending;
    REQUIRE(pick.token==round && pick.version==hand.version && pick.sequence==p.lastSequence+1);
    return hand.choices[selected];
}

static void sixRun(const Catalog& catalog,const CardSession& pristine,bool repeatOnly,SixCoverage& totals) {
    auto game=pristine;
    Facts facts;
    facts.campaignPlayable=true;
    facts.balance=5000;
    // The core must reject unsolicited tactics, malformed tiers and cards
    // outside this policy even if a caller mistakenly reports them as live.
    facts.campaignEligible={"B00-C","B02-X","B02-CX","B05-C","HX_U_DRF_10","HX_U_STR_16"};
    game.step({facts});
    REQUIRE(game.view(0).queue.empty() && game.campaignRound()==1);
    unsigned nFormal=0;
    for(unsigned round=1;round<=6;++round) {
        const auto before=game.view(0).lastSequence;
        // Mirror the live adapter. Most maps bank six on entry. A01 banks
        // two on unlock, one on handover and three at rescue; the rescue
        // can precede handover. Never re-send an already unlocked stage.
        if(game.matchConfig().campaignFixed) facts.campaignReady=round==1 ? 63u : 0u;
        else {
            facts.campaignReady=round==1 ? 3u : round==3 ? 4u : 0u;
            if(round==(repeatOnly ? 1u : 4u)) facts.campaignReady|=56u;
        }
        facts.campaignPlayable=false;
        game.step({facts});
        REQUIRE(game.view(0).queue.empty() && game.campaignRound()==round);
        facts.campaignPlayable=true;
        game.step({facts});
        REQUIRE(game.view(0).queue.empty() && game.campaignRound()==round);
        facts.campaignReady=0;
        const auto invalid=facts.campaignEligible;
        for(char tier:std::string("CRP")) {
            facts.campaignEligible.insert(Id("B02-")+tier);
            if(!repeatOnly) for(auto code:{"B01-","B03-","B04-"})
                facts.campaignEligible.insert(Id(code)+tier);
        }
        if(!repeatOnly) for(const auto& allowed:game.matchConfig().campaignRounds)
            facts.campaignEligible.insert(allowed.begin(),allowed.end());
        game.step({facts});
        Intent pick{};
        auto id=checkSixOffer(catalog,game,facts,round,repeatOnly,pick);
        if(repeatOnly) {
            const auto live=facts.campaignEligible;
            facts.campaignEligible=invalid;
            const auto stale=game.step({facts},{pick});
            REQUIRE(stale.results.size()==1 && stale.results.front().second==Result::Stale);
            REQUIRE(game.campaignRound()==round && game.view(0).lastSequence==before);
            REQUIRE(game.view(0).queue.empty() && game.view(0).campaignTactics.size()==round-1);
            ++totals.stale;
            if(round==2 || round==5) coldSix(game,pristine,totals);
            facts.campaignEligible=live;
            game.step({facts});
            const auto oldVersion=pick.version;
            REQUIRE(checkSixOffer(catalog,game,facts,round,true,pick)==id && pick.version>oldVersion);
        }
        coldSix(game,pristine,totals);
        // Submit exactly the ticket prepared before the save. A wrong seat
        // cannot take it, and a second click cannot duplicate either grant.
        auto ai=pick; ai.house=1;
        const auto result=game.step({facts},{pick,pick,ai});
        REQUIRE(result.results.size()==3 && result.results[0].second==Result::Ok &&
                result.results[1].second==Result::Duplicate && result.results[2].second==Result::NotActive);
        REQUIRE(result.cashDelta.size()==1 && !result.cashDelta[0]);
        const auto& p=game.view(0);
        if(!repeatOnly && p.side==3 && round==3) REQUIRE(id=="HX_U_STR_24");
        REQUIRE(p.lastSequence==before+1 && p.queue.empty() && p.offer.choices.empty());
        REQUIRE(game.campaignRound()==(round==6 ? 0 : round+1));
        if(catalog.all().count(id)) {
            ++nFormal;
            REQUIRE(!p.grants.empty() && p.grants.back().card==id && p.grants.back().start==game.frame());
        } else {
            REQUIRE(!p.campaignTactics.empty());
            const auto& last=p.campaignTactics.back();
            REQUIRE(last.id==round && last.card==id && last.start==game.frame());
        }
        REQUIRE(p.grants.size()==nFormal && p.grants.size()+p.campaignTactics.size()==round);
        if(repeatOnly) {
            static constexpr int healing[]={4,12,24,28,36,48};
            REQUIRE(p.grants.empty() && p.tactics.size()==1 && p.tactics.at("B02")==healing[round-1]);
            ++totals.repeatPicks;
        } else ++totals.mixedPicks;
        coldSix(game,pristine,totals);
        facts.campaignEligible=invalid;
    }
    if(!repeatOnly) REQUIRE(nFormal>0);
    facts.campaignReady=63;
    facts.campaignEligible={"B02-C","B02-R","B02-P"};
    for(int i=0;i<3;++i) game.step({facts});
    REQUIRE(game.campaignRound()==0 && game.view(0).queue.empty());
    REQUIRE(game.view(0).grants.size()+game.view(0).campaignTactics.size()==6);
}

// A second link can be absent for a few frames. It must displace a
// reserve when it becomes legal; the old slot then needs a fresh ticket.
static void sixPriorities(const CardSession& pristine,const Id& name) {
    Facts facts;
    facts.campaignReady=63;
    facts.campaignPlayable=true;
    auto live=pristine;
    const auto hand=[&]() -> const std::vector<Id>& {return live.view(0).offer.choices;};
    const auto has=[&](const Id& card){return std::find(hand().begin(),hand().end(),card)!=hand().end();};
    const auto pick=[&](const Id& card) {
        REQUIRE(has(card));
        const auto& p=live.view(0);
        const auto index=unsigned(std::find(hand().begin(),hand().end(),card)-hand().begin());
        const auto result=live.step({facts},{{0,p.lastSequence+1,Operation::Pick,p.queue.front().id,p.offer.version,index}});
        REQUIRE(result.results.size()==1 && result.results.front().second==Result::Ok);
    };
    if(name==Policy::map) {
        facts.campaignEligible={"HX_U_UNI_06","HX_U_UNI_08","HX_U_UNI_01","B02-C"};
        live.step({facts});
        REQUIRE(hand().size()==3 && !has("B02-C") && !live.campaignCanReroll(facts));
        const auto version=live.view(0).offer.version;
        const Intent refresh{0,1,Operation::Reroll,1,version};
        auto failed=live.step({facts},{refresh});
        REQUIRE(failed.results.front().second==Result::Invalid && live.view(0).rerolls==1);
        REQUIRE(!live.view(0).lastSequence && live.view(0).offer.version==version);
        facts.campaignEligible.insert("HX_U_UNI_02");
        REQUIRE(live.campaignCanReroll(facts));
        auto changed=live.step({facts},{refresh});
        REQUIRE(changed.results.front().second==Result::Ok && has("HX_U_UNI_02"));
        REQUIRE(live.view(0).offer.version>version && !live.view(0).rerolls && !changed.cashDelta[0]);
    } else if(name=="FEMPIRE.MAP") {
        facts.campaignEligible={"HX_U_UNI_01","HX_U_UNI_02","HX_U_UNI_06","HX_U_UNI_08",
                                "HX_F_V1C_07","HX_U_UNI_07","B02-C"};
        live.step({facts});
        REQUIRE(hand().size()==3 && has("HX_F_V1C_07") && !has("HX_U_UNI_07") && !has("B02-C"));
        REQUIRE(std::count_if(hand().begin(),hand().end(),[](const auto& id){return id.rfind("HX_U_",0)==0;})==2);
    } else if(name=="AHAMARTIA.MAP") {
        facts.campaignEligible={"HX_US_ARM_01","HX_U_UNI_01","HX_U_UNI_02","HX_U_UNI_08","B02-C"};
        live.step({facts});
        pick("HX_US_ARM_01");
        facts.campaignEligible={"B01-R","B02-R","B03-R","HX_US_ARM_11","HX_U_UNI_12"};
        live.step({facts});
        REQUIRE(hand().size()==3 && !has("HX_US_ARM_11") && !has("HX_U_UNI_12"));
        const auto version=live.view(0).offer.version;
        facts.campaignEligible.insert("HX_US_ARM_10");
        auto stale=live.step({facts},{{0,2,Operation::Pick,2,version,0}});
        REQUIRE(stale.results.front().second==Result::Stale && has("HX_US_ARM_10") && hand().size()==3);
        pick("HX_US_ARM_10");
        facts.campaignEligible={"HX_US_ARM_21","HX_US_ARM_22","B01-P","B02-P","B03-P"};
        live.step({facts});
        REQUIRE(!has("HX_US_ARM_22"));
        pick("HX_US_ARM_21");
        REQUIRE(live.view(0).grants.size()==3);
        facts.campaignEligible={"HX_US_ARM_01","B02-C","B02-R","B02-P","HX_US_ARM_20"};
        live.step({facts}); REQUIRE(!has("HX_US_ARM_01")); pick("B02-C");
        live.step({facts}); pick("B02-R");
        live.step({facts});
        REQUIRE(!has("HX_US_ARM_20"));
        pick("B02-P");
        auto restored=pristine;
        REQUIRE(restored.restore(live.save()) && !restored.campaignRound());
        REQUIRE(restored.view(0).grants.size()==3 && restored.view(0).campaignTactics.size()==3);
    }
}

// A broad pool can hide an unreachable card behind the three-slot limit.
// Isolate every authored root on its first assigned tier. Prior reserve picks
// must not be mistaken for formal prerequisites. A01 base and rescue roots
// are withheld from its opening hand except the paid barracks discount.
static void sixRoots(const CardSession& pristine,const Policy& policy,SixCoverage& totals) {
    const auto& match=pristine.matchConfig();
    for(const auto& rule:policy.cards) {
        auto live=pristine;
        Facts facts;
        facts.campaignPlayable=true;
        facts.campaignReady=63;
        facts.campaignEligible={rule.id,"B02-C","B02-R","B02-P"};
        bool selected=false;
        for(unsigned round=1;round<=6;++round) {
            live.step({facts});
            const auto& p=live.view(0);
            const auto& hand=p.offer.choices;
            REQUIRE(p.queue.size()==1 && !hand.empty());
            auto at=std::find(hand.begin(),hand.end(),rule.id);
            const auto& allowed=match.campaignRounds.at(round-1);
            selected=at!=hand.end();
            REQUIRE(selected==(std::find(allowed.begin(),allowed.end(),rule.id)!=allowed.end()));
            if(!match.campaignFixed && rule.round>1 && round==1)
                REQUIRE(selected==(rule.id=="HX_U_ECO_03"));
            const auto index=selected ? unsigned(at-hand.begin()) : 0u;
            const auto result=live.step({facts},{{0,p.lastSequence+1,Operation::Pick,round,p.offer.version,index}});
            REQUIRE(result.results.size()==1 && result.results.front().second==Result::Ok);
            if(!selected) continue;
            const auto& end=live.view(0);
            REQUIRE(end.grants.size()==1 && end.grants.front().card==rule.id &&
                    end.campaignTactics.size()+1==round);
            ++totals.roots;
            break;
        }
        REQUIRE(selected);
    }
}

// Synthetic six-tier policy, independent of any map's reinforcement order.
// Exercise a fourth formal card arriving when three valid formal slots are
// already visible. The prior hand might also have just been restored.
static void lateSuccessor(const Catalog& catalog) {
    current="full hand / late successor";
    Match match;
    match.campaign=true;
    match.campaignId="AREDDAWN.MAP/test-late-successor";
    match.sides={0}; match.factions={"Allied"}; match.subfactions={"USA"};
    match.campaignRounds={{"HX_US_ARM_01"},{"HX_US_ARM_10"},{},
                          {"HX_US_ARM_02"},{"HX_US_ARM_11"},
                          {"HX_US_ARM_20","HX_US_ARM_21","HX_U_STR_24","HX_US_ARM_22"}};
    CardSession game(catalog,match);
    REQUIRE(game.enabled());
    Facts facts;
    facts.campaignPlayable=true;
    facts.campaignReady=63;
    for(const auto* id:{"HX_US_ARM_01","HX_US_ARM_10","B02-P","HX_US_ARM_02","HX_US_ARM_11"}) {
        facts.campaignEligible={id};
        game.step({facts});
        const auto& p=game.view(0);
        REQUIRE(p.queue.size()==1 && p.offer.choices==std::vector<Id>{id});
        const auto r=game.step({facts},{{0,p.lastSequence+1,Operation::Pick,p.queue.front().id,p.offer.version,0}});
        REQUIRE(r.results.size()==1 && r.results.front().second==Result::Ok);
    }
    facts.campaignEligible={"HX_US_ARM_20","HX_US_ARM_21","HX_U_STR_24"};
    game.step({facts});
    const auto before=game.view(0).offer;
    REQUIRE(before.choices.size()==3 && game.campaignRound()==6);
    CardSession restored(catalog,match);
    REQUIRE(restored.restore(game.save()));
    facts.campaignEligible.insert("HX_US_ARM_22");
    const auto stale=restored.step({facts},{{0,6,Operation::Pick,6,before.version,2}});
    REQUIRE(stale.results.size()==1 && stale.results.front().second==Result::Stale);
    const auto after=restored.view(0).offer;
    REQUIRE(after.version==before.version+1 && after.choices.size()==3);
    REQUIRE(after.choices[0]==before.choices[0] && after.choices[1]==before.choices[1]);
    REQUIRE(after.choices[2]=="HX_US_ARM_22" && restored.view(0).lastSequence==5);
    restored.step({facts});
    REQUIRE(restored.view(0).offer.version==after.version && restored.view(0).offer.choices==after.choices);
    const auto success=restored.step({facts},{{0,6,Operation::Pick,6,after.version,2}});
    REQUIRE(success.results.size()==1 && success.results.front().second==Result::Ok);
    REQUIRE(game.restore(restored.save()) && game.view(0).grants.back().card=="HX_US_ARM_22");
    REQUIRE(!game.campaignRound());
}

static void sixMap(const Catalog& catalog,const Trial& trial,const Policy& policy,unsigned level,
                   SixCoverage& totals) {
    const auto* row=trial.row;
    const int side=row ? row->side : 0;
    const char* factions[]={"Allied","Soviet","Epsilon","Foehn"};
    current=Id(row ? row->map : Policy::map)+"/six/"+std::to_string(level);
    Match match;
    match.campaign=true;
    match.campaignFixed=row!=nullptr;
    match.sides={side};
    match.factions={factions[side]};
    match.subfactions={row ? subfaction(row->country) : "USA"};
    match.campaignId=current+"/"+std::to_string(policy.fingerprint);
    match.campaignRounds=sixRounds(trial,policy);
    REQUIRE(match.campaignSix() && match.campaignRounds.size()==6);
    for(unsigned round=1;round<=6;++round) {
        const auto& allowed=match.campaignRounds[round-1];
        REQUIRE(Models(allowed.begin(),allowed.end()).size()==allowed.size());
        const bool crush=std::find(allowed.begin(),allowed.end(),"HX_U_STR_24")!=allowed.end();
        REQUIRE(crush==(side==3 && round%3==0));
        for(const auto& id:allowed) {
            REQUIRE(catalog.all().count(id) && catalog.at(id).rarity==Rarity((round-1)%3));
            REQUIRE(sixSupported(id) && tierOf(id)==catalog.at(id).rarity);
            REQUIRE(hex::runtime::available(catalog.at(id).effect,false,side));
            REQUIRE(id!="HX_ES_TYR_01");
        }
    }
    CardSession pristine(catalog,match);
    REQUIRE(pristine.enabled());
    sixRoots(pristine,policy,totals);
    sixPriorities(pristine,row ? row->map : Policy::map);
    sixRun(catalog,pristine,true,totals);
    sixRun(catalog,pristine,false,totals);
    ++totals.maps;
}

int main(int argc, char** argv) try {
    std::ifstream setup("config/HEXCore.ini");
    REQUIRE(setup && trialMap(setup).empty());
    std::ifstream source("config/HEXCore.ini");
    auto catalog=Catalog::parse(source);
    REQUIRE(argc==1 || argc==2);
    if(argc==2) {
        std::ifstream dev(argv[1]), pilotIni(argv[1]), devCards(argv[1]);
        REQUIRE(dev && trialMap(dev)=="ALL");
        Policy primary;
        REQUIRE(Policy::parse(pilotIni,primary) && primary.rounds.size()==3 &&
                primary.rounds[0].size()==7 && primary.rounds[1].size()==20 &&
                primary.rounds[2].size()==22 && !primary.prismatic);
        REQUIRE(Catalog::parse(devCards).fingerprint()==catalog.fingerprint());
    }
    std::ifstream full("config/HEXCore.ini");
    std::ostringstream malformed;
    malformed<<full.rdbuf()<<"\n[HX.Campaign]\nTrialMap=\nTrialMap=*\n[HX.Campaign.A01]\ninvalid field\n";
    std::istringstream mixed(malformed.str()),trialSettings(malformed.str()),pilotSettings(malformed.str());
    REQUIRE(Catalog::parse(mixed).fingerprint()==catalog.fingerprint());
    Policy pilot;
    REQUIRE(trialMap(trialSettings).empty() && !Policy::parse(pilotSettings,pilot));
    malformedProfile();
    lateSuccessor(catalog);
    SixCoverage six;
    std::ifstream pilotSource(argc==2 ? argv[1] : "config/HEXCore.ini");
    REQUIRE(Policy::parse(pilotSource,pilot));
    for(unsigned level=0;level<3;++level) sixMap(catalog,Trial{},pilot,level,six);
    current.clear();
    for(const auto* bad:{"*","Off","All.MAP","spawnmap.ini","AREDDAWN.MAP","folder/AEAGLESFLY.MAP","AEAGLESFLY.MAP,AROADTRIP.MAP"}) {
        std::istringstream ini(std::string("[HX.Campaign]\nTrialMap=")+bad);
        REQUIRE(trialMap(ini).empty());
    }
    REQUIRE(!lookup("AREDDAWN.MAP") && !lookup("spawnmap.ini"));
    const auto enabled=[](std::string setting,std::string_view map) {
        std::istringstream ini("[HX.Campaign]\r\nTrialMap="+setting+"\r\n");
        return allowsMap(ini,map);
    };
    REQUIRE(!enabled("All","spawnmap.ini") && !enabled("All","CUSTOM.MAP"));
    REQUIRE(!enabled("All","AREDDAWN.MAP") && !enabled("All","../AEAGLESFLY.MAP"));
    REQUIRE(!enabled("All\nTrialMap=AEAGLESFLY.MAP","AEAGLESFLY.MAP"));
    REQUIRE(!enabled("All\n[HX.Campaign]\nTrialMap=All","AEAGLESFLY.MAP"));
    unsigned slots=0, ready=0, masks=0, hands=0, picks=0, admitted=0, skipped=0;
    Models maps, ids, pickedIds;
    const std::map<Id,Id> requiredGates={
        {"AROADTRIP.MAP","__MINING__"}, {"AHYST.MAP","__SPIRE__"},
        {"EDILEMMA.MAP","__REACTORS__"}, {"EBREED.MAP","__LOCAL_7__"},
        {"ASUNLIGHT.MAP","__ORDER__"}, {"AGHOST.MAP","__ORDER__"},
        {"SHBD.MAP","__ORDER__"}, {"SDRAGON.MAP","__ORDER__"}, {"SEXIST.MAP","__ORDER__"},
        {"SJUGGER.MAP","__ORDER__"}, {"SMELT.MAP","__ORDER__"},
        {"APANIC.MAP","__TRIGGER_01000125"}, {"ASTORM.MAP","__TRIGGER_01000754"},
        {"ESCRAP.MAP","__TRIGGER_01000079"}, {"EDIVER.MAP","__TRIGGER_01000096"},
        {"EHEAD.MAP","__TRIGGER_01000044"}, {"EREALITY.MAP","__TRIGGER_01000469"},
        {"EMIGDAL.MAP","__TRIGGER_01000897"}, {"FEMPIRE.MAP","__TRIGGER_01000333"},
        {"ELORD.MAP","__TRIGGER_01000069"}, {"SFIRE.MAP","__TRIGGER_01000217"},
        {"SRED.MAP","__TRIGGER_01001029"}, {"AHAMARTIA.MAP","__TRIGGER_01000982"},
        {"ESHIP.MAP","__TRIGGER_01000020"}, {"FBEYOND.MAP","__TRIGGER_01000097"},
    };
    const char* sides[]={"Allied","Soviet","Epsilon","Foehn"};
    for(const auto& row:profiles()) {
        current=row.map;
        REQUIRE(maps.insert(row.map).second && lookup(row.map)==&row);
        REQUIRE(row.bytes>0 && row.crc && row.side>=0 && row.side<4);
        REQUIRE(row.cards.size()>=2 && row.cards.size()<=3);
        std::istringstream ini("[HX.Campaign]\nTrialMap="+current+"\n");
        REQUIRE(trialMap(ini)==current);
        REQUIRE(enabled("All",current) && enabled("all",current) && enabled(current,current));
        REQUIRE(!enabled("Off",current) && !enabled("*",current));
        REQUIRE(enabled("aeaglesfly.map",current)==(current=="AEAGLESFLY.MAP"));
        for(const auto& card:row.cards) {
            REQUIRE(catalog.all().count(card.id) && implemented(card.id));
            ids.insert(card.id);
            REQUIRE(!(card.difficultyMask & ~row.difficultyMask));
            ++slots;
        }
        Trial trial;
        bool any=false;
        for(unsigned level=0;level<3;++level) {
            Policy policy;
            ++masks;
            REQUIRE(trial.prepare(row,level,policy));
            sixMap(catalog,trial,policy,level,six);
            current=row.map;
            REQUIRE(row.lockMask & (1u<<level));
            if(const auto it=requiredGates.find(current);it!=requiredGates.end()) {
                const Models required{it->second};
                REQUIRE(std::find(trial.groups.begin(),trial.groups.end(),required)!=trial.groups.end());
            }
            std::vector<Id> ceiling;
            for(const auto& card:row.cards) {
                const bool allowed=(card.difficultyMask & (1u<<level))!=0;
                REQUIRE(trial.admits(card)==allowed);
                if(allowed) {
                    REQUIRE(hex::runtime::available(catalog.at(card.id).effect,false,row.side));
                    ceiling.push_back(card.id);
                    ++admitted;
                } else {
                    ++skipped;
                    REQUIRE(current=="ELIZARD.MAP" && std::string_view(card.id)=="HX_ES_TYR_01");
                    for(const auto& id:words(card.models)) REQUIRE(!trial.affects(card.id,id));
                }
            }
            REQUIRE(policy.rounds.size()==1 && policy.rounds.front()==ceiling);
            REQUIRE(policy.cards.size()==ceiling.size());
            if(current=="ELIZARD.MAP") {
                REQUIRE(!trial.object("SCAV") && !trial.affects("HX_ES_TYR_01","SCAV"));
                REQUIRE(std::find(ceiling.begin(),ceiling.end(),"HX_ES_TYR_01")==ceiling.end());
            }
            if(current=="EREALITY.MAP") {
                REQUIRE(!trial.object("LIBRA") && !trial.object("ASSN") && !trial.object("MDUMMY2"));
                REQUIRE(policy.cards.size()==2);
            }
            any=true;
            REQUIRE(trial.difficulty==(1u<<level) && policy.rounds.size()==1);
            REQUIRE(!policy.cards.empty() && policy.cards.size()<=3);
            World w;
            w.owned=trial.focus;
            REQUIRE(!trial.arrived(w)); // Riding a transport / only defined as a team is not arrival.
            for(const auto& excluded:trial.excluded) REQUIRE(!trial.object(excluded));
            REQUIRE(trial.combatOrders==words(row.combatOrders));
            if(!trial.combatOrders.empty()) {
                auto prior=row;
                prior.combatOrders="";
                Policy original;
                Trial old;
                REQUIRE(old.prepare(prior,level,original) && original.fingerprint!=policy.fingerprint);
            }
            for(const auto& model:trial.combatOrders)
                REQUIRE(trial.focus.count(model) && !trial.production.count(model) && !trial.excluded.count(model));
            if(current=="ELORD.MAP" || current=="SFIRE.MAP" || current=="SRED.MAP" || current=="ESHIP.MAP") {
                // The previous objective may have consumed its only engineer
                // or cost us every member of the first combat group.
                World later;
                const auto* arrived=current=="ELORD.MAP" ? "ARTY" : current=="SFIRE.MAP" ? "SDRN" :
                    current=="SRED.MAP" ? "SCAR" : "SUB";
                later.owned.insert(arrived);
                later.deployed=later.owned;
                REQUIRE(!trial.arrived(later));
                later.triggered.insert(requiredGates.at(current).substr(10));
                REQUIRE(trial.arrived(later));
            }
            w.deployed=trial.focus;
            for(const auto& group:trial.groups) for(const auto& gate:group)
                if(gate.rfind("__TRIGGER_",0)==0) w.triggered.insert(gate.substr(10));
            w.orders=trial.production;
            w.vsInfantry=w.vsArmor=trial.focus;
            w.mining=w.reactors=w.spire=w.recaptured=w.safeInfantry=w.safeShooter=true;
            REQUIRE(trial.arrived(w));
            if(current=="SHBD.MAP" || current=="ASUNLIGHT.MAP" || current=="SJUGGER.MAP") {
                World wrongLine=w;
                wrongLine.orders=trial.combatOrders;
                REQUIRE(!wrongLine.orders.empty() && !trial.arrived(wrongLine));
            }
            for(const auto& group:trial.groups) {
                World partial=w;
                for(const auto& member:group) {
                    partial.deployed.erase(member);
                    if(member.rfind("__TRIGGER_",0)==0) partial.triggered.erase(member.substr(10));
                    if(member=="__ORDER__") partial.orders.clear();
                    if(member=="__MINING__") partial.mining=false;
                    if(member=="__REACTORS__") partial.reactors=false;
                    if(member=="__SPIRE__") partial.spire=false;
                    if(member=="__LOCAL_7__") partial.recaptured=false;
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
                eligibility(rule,w);
                for(const auto& model:rule.models) REQUIRE(trial.affects(rule.id,model));
                for(const auto& model:trial.excluded) REQUIRE(!trial.affects(rule.id,model));
                if(rule.id=="HX_F_V1C_07") for(const auto& partner:rule.partners)
                    REQUIRE(trial.affects(rule.id,partner));
                if(rule.id=="HX_E_GENE_01" || rule.id=="HX_F_V1R_15") {
                    const auto* alternate=rule.id=="HX_E_GENE_01"?"SAVG":"DEVI";
                    REQUIRE(trial.affects(rule.id,alternate) && trial.object(alternate));
                    World converted;
                    converted.owned.insert(alternate);
                    REQUIRE(!rule.applies(converted));
                }
                if(rule.id=="HX_F_V1C_28") {
                    REQUIRE(trial.affects(rule.id,"KINGS") && trial.affects(rule.id,"RAIL"));
                    World alternates;
                    alternates.owned={"KINGS","RAIL"};
                    REQUIRE(!rule.applies(alternates));
                }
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
                    pickedIds.insert(expected[n]);
                    ++picks;
                }
            }
        }
        ready+=any;
    }
    for(const auto& item:requiredGates) REQUIRE(maps.count(item.first));
    REQUIRE(maps.size()==77 && masks==231 && slots==226 && ready==77 && ids.size()==51);
    REQUIRE(admitted==675 && skipped==3 && admitted+skipped==slots*3);
    REQUIRE(hands==1776 && picks==2628);
    REQUIRE(!pickedIds.count("HX_ES_TYR_01") && pickedIds.size()+1==ids.size());
    ids.erase("HX_ES_TYR_01");
    REQUIRE(ids==pickedIds);
    REQUIRE(six.maps==78*3 && six.mixedPicks==six.maps*6 && six.repeatPicks==six.mixedPicks);
    REQUIRE(six.roots==admitted+3*pilot.cards.size());
    REQUIRE(six.stale==six.repeatPicks && six.restores>=4*six.repeatPicks);
    std::cout<<"PASS six-round campaign: "<<six.maps<<" map/difficulty pairs, "
             <<six.mixedPicks<<" mixed picks, "<<six.repeatPicks<<" repeated reserve picks, "
             <<six.stale<<" stale tickets, "<<six.restores<<" cold restores, "<<six.roots<<" isolated roots\n";
    std::cout<<"PASS campaign roster maps="<<maps.size()<<" difficulties="<<masks<<" slots="<<slots
             <<" gated-maps="<<ready<<" eligible-slots="<<admitted<<" forbidden-slots="<<skipped
             <<" unique-grants="<<pickedIds.size()<<" dynamic-subsets="<<hands<<" pick-restores="<<picks<<"\n";
} catch(const std::exception& e) {
    std::cerr<<"FAIL "<<e.what()<<"\n";
    return 1;
}
