#include "hex/core/CardSession.h"
#include "hex/integration/CampaignRoster.h"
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
    std::cout<<"PASS campaign roster maps="<<maps.size()<<" difficulties="<<masks<<" slots="<<slots
             <<" gated-maps="<<ready<<" eligible-slots="<<admitted<<" forbidden-slots="<<skipped
             <<" unique-grants="<<pickedIds.size()<<" dynamic-subsets="<<hands<<" pick-restores="<<picks<<"\n";
} catch(const std::exception& e) {
    std::cerr<<"FAIL "<<e.what()<<"\n";
    return 1;
}
