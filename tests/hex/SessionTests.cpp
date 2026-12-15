#include "hex/core/CardSession.h"
#include "hex/integration/FrameDriver.h"
#include <algorithm>
#include <fstream>
#include <iostream>
#include <sstream>
#include <stdexcept>

namespace {
using namespace hex;
#define CHECK(expr) do { if (!(expr)) throw std::runtime_error(std::string(#expr) + " at line " + std::to_string(__LINE__)); } while (false)
Catalog catalog;
struct Game {
    CardSession session;
    std::vector<Facts> facts;
    explicit Game(Match m = {}, const Catalog& defs = catalog) : session(defs,m), facts(m.houses) {
        for (auto& f : facts) f.balance = 100000;
    }
    Report step(std::vector<Intent> commands = {}) {
        auto out = session.step(facts,commands);
        for (size_t i = 0; i < out.cashDelta.size(); ++i) {
            facts[i].balance += out.cashDelta[i];
            facts[i].losses.clear();
            facts[i].initialBaseKilled = false;
        }
        return out;
    }
    const HouseState& state() const { return session.view(0); }
    void until(Frame target) {
        CHECK(session.frame() <= target);
        while (session.frame() < target) step();
    }
    Report act(Operation op, unsigned argument=0, Result expected=Result::Ok) {
        const auto& p = state();
        auto out = step({{0,p.lastSequence+1,op,p.queue.empty()?0:p.queue.front().id,p.offer.version,argument}});
        CHECK(out.results.at(0).second == expected);
        return out;
    }
    void open() { act(Operation::Open); }
    void pick(const Id& id) {
        const auto& cards = state().offer.choices;
        auto it = std::find(cards.begin(),cards.end(),id);
        CHECK(it != cards.end());
        act(Operation::Pick, unsigned(it-cards.begin()));
    }
    bool has(const Id& id) const {
        const auto& cards = state().offer.choices;
        return std::find(cards.begin(),cards.end(),id) != cards.end();
    }
};
Catalog parse(const std::string& txt) {
    std::istringstream ini(txt);
    return Catalog::parse(ini);
}
void catalogSuite() {
    CHECK(catalog.all().size()==12);
    CHECK(catalog.at("HX_U_STR_13").evolves=="HX_U_UNI_11");
    for (auto suffix : {"Effect=Blitz","Unknown=Value","Prereq=HX_U_A","BranchOf=HX_U_MISSING",
                        "Weight=0","EvolveFrom=HX_U_A","[HX_U_A]"}) {
        bool failed=false;
        try { parse(std::string("[HX_U_A]\nName=Demo\nRarity=Rare\nEffect=Heavy\n")+suffix); }
        catch (const std::invalid_argument&) {failed=true;}
        CHECK(failed);
    }
    Match off;
    off.campaign=true;
    Game disabled(off);
    CHECK(disabled.step().cashDelta.empty() && disabled.session.save().empty());
}
void timeline() {
    Game g;
    for (int f=0; f<=12600; ++f) {
        if (f==100 || f==200 || f==300) g.facts[0].nodes[f/100-1]=true;
        if (f==500) g.act(Operation::Buy,3);
        else if (f==501) g.act(Operation::Buy,1,Result::Cooldown);
        else if (f==1400) g.act(Operation::Buy,1);
        else if (f==2300) g.act(Operation::Buy,2);
        else if (f==1) g.open();
        else g.step();
        if (f==4599) CHECK(g.state().queue.size()==5);
        if (f==4600 || f==4700 || f==4800) CHECK(g.state().queue.size()==unsigned(f/100-40));
    }
    CHECK(g.facts[0].balance==77500);
    CHECK(g.state().queue.size()==10 && g.state().used==1023);
    std::array<int,3> tiers{};
    for (const auto& t:g.state().queue) ++tiers[unsigned(t.rarity)];
    CHECK(tiers[0]==4 && tiers[1]==3 && tiers[2]==3);
    for (int i=0;i<10;++i) {
        if (i) g.open();
        CHECK(g.state().offer.choices.size()>=3);
        g.act(Operation::Pick);
    }
    CHECK(g.state().queue.empty());
    Game reset;
    reset.until(99);
    reset.facts[0].nodes[0]=true;
    reset.until(4599);
    reset.facts[0].nodes[0]=false;
    reset.until(4699);
    reset.facts[0].nodes[0]=true;
    reset.until(9199);
    CHECK(reset.state().queue.size()==3);
    reset.step();
    CHECK(reset.state().queue.back().source==Source::N1);
    Game buy;
    buy.facts[0].balance=1;
    buy.act(Operation::Buy,1,Result::NoFunds);
    buy.facts[0].balance=5000;
    Intent same{0,2,Operation::Buy,0,0,1};
    auto r=buy.step({same,same});
    CHECK(r.cashDelta[0]==-5000 && r.results[1].second==Result::Duplicate);
    buy.act(Operation::Buy,1,Result::Used);
    Match m;
    m.houses=2;
    Game team(m);
    team.facts[0].team=team.facts[1].team=0;
    team.step();
    team.act(Operation::Gift,1);
    CHECK(team.state().queue.empty() && team.session.view(1).queue.size()==2);
    team.facts[0].initialBaseKilled=true;
    team.step();
    team.facts[0].initialBaseKilled=true;
    team.step();
    CHECK(team.state().queue.size()==1 && team.state().queue.front().source==Source::Relief);
    team.act(Operation::Gift,1,Result::Used);
}
void draft() {
    auto tiny=parse("[HX_U_DRF_01]\nName=Intuition\nRarity=Common\nEffect=Intuition");
    Game g({},tiny);
    g.step();
    g.open();
    g.pick("HX_U_DRF_01");
    CHECK(g.state().rerolls==4);
    g.act(Operation::Buy,3);
    g.open();
    for (int i=0;i<4;++i) {
        auto old=g.state().offer.choices;
        CHECK(old.size()==4 && std::set<Id>(old.begin(),old.end()).size()==4);
        g.act(Operation::Reroll);
        for (const auto& id:old) CHECK(!g.has(id) && id.back()=='P');
    }
    g.act(Operation::Reroll,0,Result::Used);
    auto outdated=g.step({{0,20,Operation::Pick,g.state().queue.front().id,1,0}});
    CHECK(outdated.results[0].second==Result::Stale);
    auto report=g.act(Operation::Pick);
    CHECK(report.recon.size()==2 && report.recon[0].frames==225 && g.state().grants.size()==1);
    Game armor;
    armor.step();
    armor.open();
    if (!armor.has("HX_U_ECO_04")) armor.act(Operation::Reroll);
    armor.pick("HX_U_ECO_04");
    armor.facts[0].initialBaseKilled=true;
    armor.step();
    armor.open();
    if (!armor.has("HX_U_ARM_10")) armor.act(Operation::Reroll);
    armor.pick("HX_U_ARM_10");
    auto stats=armor.session.query(0,Category::Vehicle);
    CHECK(stats.price(1000)==850 && stats.speedBP==12500 && stats.healthBP==9000 && stats.firepowerBP==11000);
    armor.until(7200);
    armor.open();
    armor.act(Operation::Pick);
    armor.open();
    CHECK(!armor.has("HX_U_ARM_11") && !armor.has("HX_U_UNI_11"));
}
void initial(Game& g,const Id& id) {
    g.step();
    g.open();
    if (!g.has(id)) g.act(Operation::Reroll);
    g.pick(id);
}
void effects() {
    Game master;
    initial(master,"HX_U_ECO_04");
    master.act(Operation::Buy,1);
    master.open();
    if (!master.has("HX_U_DRF_01")) master.act(Operation::Reroll);
    master.pick("HX_U_DRF_01");
    auto remaining=master.state().rerolls;
    master.until(master.state().buyAfter-1);
    master.act(Operation::Buy,3);
    master.open();
    master.pick("HX_U_STR_15");
    CHECK(master.state().rerolls==remaining+1);
    CHECK(master.session.query(0,Category::Vehicle).price(1000)==700);
    master.until(2700);
    master.open();
    master.pick("HX_U_UNI_08");
    CHECK(master.session.query(0,Category::Vehicle).healthBP==13000);
    Game heavy;
    initial(heavy,"HX_U_ECO_04");
    heavy.facts[0].initialBaseKilled=true;
    heavy.step();
    heavy.open();
    if (!heavy.has("HX_U_ARM_11")) heavy.act(Operation::Reroll);
    heavy.pick("HX_U_ARM_11");
    CHECK(heavy.session.query(0,Category::Vehicle).speedBP==9000);
    CHECK(heavy.session.query(0,Category::Vehicle).healthBP==13000);
    Game g;
    initial(g,"HX_U_ECO_02");
    auto start=g.session.frame();
    g.until(start+149);
    CHECK(g.step().cashDelta[0]==100);
    g.act(Operation::Buy,3);
    g.open();
    g.pick("HX_U_STR_01");
    CHECK(g.facts[0].balance==135100);
    const auto due=g.session.frame()+9000;
    g.until(due-1);
    CHECK(g.session.query(0,Category::Vehicle).price(1000)==1000);
    g.step();
    CHECK(g.session.query(0,Category::Vehicle).price(1000)==2000);
    g.act(Operation::Buy,1);
    Game e;
    initial(e,"HX_U_UNI_06");
    CHECK(e.session.query(0,Category::Infantry).healthBP==11000);
    e.facts[0].initialBaseKilled=true;
    e.step();
    e.open();
    if (!e.has("HX_U_UNI_11")) e.act(Operation::Reroll);
    e.pick("HX_U_UNI_11");
    e.facts[0].losses.push_back({false,800,600,2,3});
    CHECK(e.step().repairs.at(0).amount==160);
    e.act(Operation::Buy,3);
    e.open();
    e.pick("HX_U_STR_13");
    e.facts[0].losses.push_back({false,800,600,2,3});
    auto evolved=e.step();
    CHECK(evolved.repairs.size()==1 && evolved.repairs[0].amount==200 && evolved.cashDelta[0]==300);
    Game blood;
    initial(blood,"HX_U_UNI_08");
    blood.facts[0].initialBaseKilled=true;
    blood.step();
    blood.open();
    if (!blood.has("HX_U_GAM_11")) blood.act(Operation::Reroll);
    blood.pick("HX_U_GAM_11");
    for (int i=0;i<6;++i) {
        blood.facts[0].losses.push_back({true});
        blood.step();
    }
    CHECK(blood.session.query(0,Category::Vehicle).firepowerBP==12500);
    auto first=blood.state().debtExpiry.front();
    blood.until(first);
    CHECK(blood.session.query(0,Category::Vehicle).firepowerBP==12000);
    blood.until(first+4);
    CHECK(blood.session.query(0,Category::Vehicle).firepowerBP==10000);
}
void saveSuite() {
    Game a,b;
    initial(a,"HX_U_ECO_04");
    a.act(Operation::Buy,3);
    a.open();
    a.pick("HX_U_STR_01");
    a.until(2700);
    a.open();
    const auto snapshot=a.session.save();
    b.facts=a.facts;
    for (int i=0;i<3;++i) CHECK(b.session.restore(snapshot) && b.session.save()==snapshot);
    CHECK(!b.session.restore(snapshot.substr(1)) && b.session.save()==snapshot);
    Game changed({},parse("[HX_U_TEST]\nName=Demo\nRarity=Rare\nEffect=Debt"));
    CHECK(!changed.session.restore(snapshot));
    for (Game* game : {&a,&b}) {
        game->act(Operation::Reroll);
        game->act(Operation::Pick);
        game->until(9010);
    }
    CHECK(a.session.save()==b.session.save() && a.facts[0].balance==b.facts[0].balance);
    CHECK(b.session.query(0,Category::Vehicle).price(1000)==1700);
}
void integration() {
    struct MockWorld final : WorldPort {
        bool accept=false;
        Facts facts;
        int calls=0;
        std::vector<Facts> read(Frame) const override { return {facts}; }
        bool tryCommit(Frame, const Report& report) override {
            ++calls;
            if (!accept) return false;
            facts.balance+=report.cashDelta.at(0);
            return true;
        }
    } world;
    world.facts.balance=8000;
    FrameDriver driver(CardSession(catalog,{}));
    const auto before=driver.current().save();
    Intent buy{0,1,Operation::Buy,0,0,2};
    CHECK(driver.advance(1,world)==Advance::Gap);
    CHECK(driver.advance(0,world,{buy})==Advance::Rejected);
    CHECK(driver.current().save()==before && world.facts.balance==8000);
    world.accept=true;
    CHECK(driver.advance(0,world,{buy})==Advance::Applied);
    CHECK(driver.advance(0,world,{buy})==Advance::Duplicate);
    CHECK(world.calls==2 && world.facts.balance==500);
    Game direct;
    direct.step({buy});
    CHECK(direct.session.save()==driver.current().save());
}
void replay() {
    int elevated=0;
    for (Key seed=1;seed<=100;++seed) {
        Match m;
        m.seed=seed;
        m.houses=2;
        Game a(m),b(m);
        std::vector<Intent> buy{{0,1,Operation::Buy,0,0,2},{1,1,Operation::Buy,0,0,1}};
        auto purchase=a.step(buy);
        CHECK(purchase.cashDelta[0]==-7500 && purchase.cashDelta[1]==-5000);
        std::reverse(buy.begin(),buy.end());
        b.step(buy);
        if (a.state().flexUsed) ++elevated;
        for (int i=0;i<2;++i) {
            for (auto g:{&a,&b}) {
                g->open();
                g->act(Operation::Reroll);
                g->act(Operation::Pick,seed%3);
            }
            CHECK(a.session.save()==b.session.save());
            CHECK(a.facts[0].balance==b.facts[0].balance);
        }
    }
    CHECK(elevated>0 && elevated<100);
}
} // namespace

int main(int argc,char** argv) {
    try {
        if (argc!=3) throw std::runtime_error("usage: hex_tests all|suite HEXCore.ini");
        std::ifstream f(argv[2]);
        catalog=hex::Catalog::parse(f);
        int ran=0;
        for (const auto& suite:std::map<std::string,void(*)()>{
            {"catalog",catalogSuite},{"timeline",timeline},{"draft",draft},
            {"effects",effects},{"save",saveSuite},{"replay",replay},{"integration",integration}}) {
            if (argv[1]!=suite.first && std::string(argv[1])!="all") continue;
            suite.second();
            std::cout<<"PASS "<<suite.first<<'\n';
            ++ran;
        }
        return ran ? 0 : 2;
    } catch(const std::exception& e) {
        std::cerr<<"FAILED: "<<e.what()<<'\n';
        return 1;
    }
}
