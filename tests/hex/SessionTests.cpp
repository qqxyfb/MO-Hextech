#include "hex/ui/CardPanel.h"
#include "hex/integration/NetworkDraft.h"
#include "hex/integration/CampaignRules.h"
#include "hex/integration/CampaignSignals.h"
#include "hex/integration/Recording.h"
#include "hex/integration/MatchParams.h"
#include "hex/integration/InfiltrationRules.h"
#include "hex/integration/MatchPause.h"
#include "hex/integration/CryoFields.h"
#include "hex/integration/RuntimeRules.h"
#include "hex/integration/UnitHealthRules.h"
#include "hex/integration/CrateRules.h"
#include "hex/integration/AlliedRules.h"
#include "hex/integration/SovietRules.h"
#include "hex/integration/FoehnRules.h"
#include "hex/integration/EpsilonRules.h"
#include "hex/integration/TechNodes.h"
#include "hex/integration/DisplayApi.h"
#include "../../third_party/moee/src/sidebar/BuildQueueLimit.h"
#include "hex/core/CardSession.h"
#include "hex/integration/FrameDriver.h"
#include "hex/world/FactsTracker.h"
#include "hex/integration/SpatialIndex.h"
#include "hex/integration/FrameTypeCache.h"
#include <algorithm>
#include <fstream>
#include <iostream>
#include <sstream>
#include <stdexcept>

namespace {
using namespace hex;
#define CHECK(expr) do { if (!(expr)) throw std::runtime_error(std::string(#expr) + " at line " + std::to_string(__LINE__)); } while (false)
Catalog catalog;
std::string rawConfig;
std::string replayPath;
const Catalog& testCatalog();
struct Game {
    CardSession session;
    std::vector<Facts> facts;
    explicit Game(Match m = {}, const Catalog& defs = testCatalog()) : session(defs,m), facts(m.houses) {
        for (auto& f : facts) f.balance = 100000;
    }
    Report step(std::vector<Intent> commands = {}) {
        auto out = session.step(facts,commands);
        for (size_t i = 0; i < out.cashDelta.size(); ++i) {
            facts[i].balance += out.cashDelta[i];
            facts[i].losses.clear();
            facts[i].initialBaseKilled = false;
            facts[i].kills.clear();
            facts[i].unloads.clear();
        }
        return out;
    }
    const HouseState& state() const { return session.view(0); }
    void until(Frame target) {
        CHECK(session.frame() <= target);
        while (session.frame() < target) step();
    }
    Report act(Operation op, unsigned argument=0, Result expected=Result::Ok, int caller=__LINE__) {
        const auto& p = state();
        const auto previous=facts[0].nodes;
        if(op==Operation::Buy && argument>=1 && argument<=3 && expected!=Result::MissingTech)
            facts[0].nodes[argument-1]=true;
        auto out = step({{0,p.lastSequence+1,op,p.queue.empty()?0:p.queue.front().id,p.offer.version,argument}});
        facts[0].nodes=previous;
        if (out.results.at(0).second != expected) {
            std::cerr << "act mismatch at line " << caller << " op=" << int(op) << " arg=" << argument
                      << " expected=" << int(expected) << " actual=" << int(out.results.at(0).second)
                      << " frame=" << session.frame() << " queue=" << p.queue.size() << " offerVer=" << p.offer.version << '\n';
        }
        CHECK(out.results.at(0).second == expected);
        return out;
    }
    void open(int caller=__LINE__) { act(Operation::Open,0,Result::Ok,caller); }
    Report pick(const Id& id) {
        const auto& cards = state().offer.choices;
        auto it = std::find(cards.begin(),cards.end(),id);
        if (it == cards.end()) {
            std::cerr << "pick missing " << id << " choices:";
            for (const auto& c : cards) std::cerr << ' ' << c;
            std::cerr << " frame=" << session.frame() << " queue=" << state().queue.size() << '\n';
        }
        CHECK(it != cards.end());
        return act(Operation::Pick, unsigned(it-cards.begin()));
    }
    Report pickTargets(const Id& id, std::vector<Id> targets) {
        const auto& cards = state().offer.choices;
        auto it = std::find(cards.begin(),cards.end(),id);
        if (it == cards.end()) {
            std::cerr << "pickTargets missing " << id << " choices:";
            for (const auto& c : cards) std::cerr << ' ' << c;
            std::cerr << " frame=" << session.frame() << " queue=" << state().queue.size() << '\n';
        }
        CHECK(it != cards.end());
        const auto& p = state();
        Intent cmd{0, p.lastSequence+1, Operation::Pick, p.queue.front().id, p.offer.version,
                   unsigned(it-cards.begin()), targets};
        auto out = step({cmd});
        CHECK(out.results.at(0).second == Result::Ok);
        return out;
    }
    Report command(Operation op, unsigned arg, std::vector<Id> targets, Result expected=Result::Ok) {
        const auto& p = state();
        Intent cmd{0, p.lastSequence+1, op, p.queue.empty()?0:p.queue.front().id, p.offer.version, arg, targets};
        auto out = step({cmd});
        CHECK(out.results.at(0).second == expected);
        return out;
    }
    bool has(const Id& id) const {
        const auto& cards = state().offer.choices;
        return std::find(cards.begin(),cards.end(),id) != cards.end();
    }
};
const std::string kFixedDraftIni = "[HX.DRAFT]\nCommonWeights=100,0,0\nRareWeights=0,100,0\nPrismaticWeights=0,0,100\nPaidRerollBase=3000\nPaidRerollStep=1000\n";
Catalog parseRaw(const std::string& txt) {
    std::istringstream ini(txt);
    return Catalog::parse(ini);
}
Catalog parse(const std::string& txt) {
    return parseRaw(txt + "\n" + kFixedDraftIni);
}
std::string section(const Id& id) {
    auto pos = rawConfig.find("[" + id + "]");
    if (pos == std::string::npos) throw std::runtime_error("Missing section " + id);
    auto end = rawConfig.find("\n[", pos + 1);
    return rawConfig.substr(pos, end == std::string::npos ? std::string::npos : end - pos) + "\n";
}
Catalog subset(std::initializer_list<Id> ids, const std::string& draftIni = kFixedDraftIni) {
    std::set<Id> have(ids.begin(), ids.end());
    std::string text;
    for (const auto& id : ids) {
        auto s = section(id);
        for (const char* key : {"Prereq=", "PrereqAny=", "EvolveFrom=", "BranchOf="}) {
            size_t pos = 0;
            while ((pos = s.find(key, pos)) != std::string::npos) {
                if (pos != 0 && s[pos - 1] != '\n') { pos += 1; continue; }
                auto eol = s.find('\n', pos);
                auto val = s.substr(pos + std::char_traits<char>::length(key),
                                    eol == std::string::npos ? std::string::npos : eol - pos - std::char_traits<char>::length(key));
                bool missing = false;
                size_t start = 0;
                while (start <= val.size()) {
                    auto comma = val.find(',', start);
                    auto item = val.substr(start, comma == std::string::npos ? std::string::npos : comma - start);
                    while (!item.empty() && (item.back()=='\r' || item.back()==' ' || item.back()=='\t')) item.pop_back();
                    while (!item.empty() && (item.front()==' ' || item.front()=='\t')) item.erase(item.begin());
                    if (!item.empty() && !have.count(item)) missing = true;
                    if (comma == std::string::npos) break;
                    start = comma + 1;
                }
                if (missing) s.erase(pos, eol == std::string::npos ? std::string::npos : eol - pos + 1);
                else pos += std::char_traits<char>::length(key);
            }
        }
        text += s;
    }
    return parseRaw(text + "\n" + draftIni);
}
const Catalog& testCatalog() {
    static const Catalog fixed = []() {
        std::string text = rawConfig;
        const auto pos = text.find("[HX.DRAFT]");
        if (pos != std::string::npos) {
            const auto next = text.find("\n[", pos + 1);
            text.erase(pos, (next == std::string::npos ? text.size() : next) - pos);
        }
        return parseRaw(text + "\n" + kFixedDraftIni);
    }();
    return fixed;
}
void initPick(Game& g, const Id& id) {
    g.step();
    g.open();
    g.pick(id);
}
void reliefToken(Game& g) {
    g.facts[0].initialBaseKilled = true;
    g.step();
}
// 无普通正式卡时，初始普通令牌用补位战术清空
void clearInitial(Game& g) {
    g.step();
    g.open();
    g.act(Operation::Pick);
}
bool isTactic(const Id& id) {
    return id.size()>=5 && id[0]=='B' && id[3]=='-';
}
bool isFoehnPool(const Card& c) {
    return c.pool=="Faction:Foehn" || c.pool.rfind("SubFaction:Guild",0)==0;
}
void consumeTactic(Game& g) {
    g.open();
    const auto& cards=g.state().offer.choices;
    auto it=std::find_if(cards.begin(),cards.end(),isTactic);
    CHECK(it!=cards.end());
    g.act(Operation::Pick,unsigned(it-cards.begin()));
}
// 按新规则依次购买到目标档位；中间档位的令牌用补位战术清空，避免影响卡效测试。
void buyTier(Game& g,int target) {
    for(int tier=1;tier<=target;++tier) {
        const unsigned bit=1u<<(unsigned(Source::Buy1)+tier-1);
        if(g.state().used & bit) continue;
        if(tier>1) g.until(g.state().buyAfter);
        g.act(Operation::Buy,unsigned(tier));
        if(tier<target) consumeTactic(g);
    }
}
void rarePick(Game& g, const Id& id) {
    clearInitial(g);
    reliefToken(g);
    g.open();
    g.pick(id);
}
void prismaticPick(Game& g, const Id& id) {
    clearInitial(g);
    buyTier(g,3);
    g.open();
    g.pick(id);
}
void stepIntent(Game& g, House h, Operation op, unsigned arg=0, std::vector<Id> targets={}, int targetHouse=-1, Result expected=Result::Ok) {
    const auto& st = g.session.view(h);
    Intent cmd{h, st.lastSequence + 1, op, st.queue.empty() ? 0 : st.queue.front().id, st.offer.version, arg, std::move(targets)};
    cmd.targetHouse = targetHouse;
    auto out = g.session.step(g.facts, {cmd});
    if (out.results.at(0).second != expected)
        std::cerr << "stepIntent mismatch h=" << h << " op=" << int(op) << " expected=" << int(expected) << " actual=" << int(out.results.at(0).second) << '\n';
    CHECK(out.results.at(0).second == expected);
}
void giveTestTokens(Game& g, House h) {
    if (g.session.view(h).used & TestUsed) return;
    stepIntent(g, h, Operation::Test, 0, {}, -1, Result::Ok);
}
void pickAnyConsumable(Game& g, House h) {
    const auto& st = g.session.view(h);
    for (unsigned i = 0; i < st.offer.choices.size(); ++i) {
        if (isTactic(st.offer.choices[i])) {
            stepIntent(g, h, Operation::Pick, i, {}, -1, Result::Ok);
            return;
        }
    }
    for (unsigned i = 0; i < st.offer.choices.size(); ++i) {
        const auto& id = st.offer.choices[i];
        if (catalog.all().count(id) && effectSpec(catalog.at(id).effect).target == TargetMode::None) {
            stepIntent(g, h, Operation::Pick, i, {}, -1, Result::Ok);
            return;
        }
    }
    stepIntent(g, h, Operation::Pick, 0, {}, -1, Result::Ok);
}
void openForNewCard(Game& g, House h, const Id& target) {
    giveTestTokens(g, h);
    const Rarity want = catalog.at(target).rarity;
    for (int guard = 0; guard < 200; ++guard) {
        const auto& st = g.session.view(h);
        CHECK(!st.queue.empty());
        if (!st.offer.version) stepIntent(g, h, Operation::Open);
        const auto& cur = g.session.view(h);
        const auto& ch = cur.offer.choices;
        if (std::find(ch.begin(), ch.end(), target) != ch.end()) return;
        const bool allLocked = !cur.offer.locked.empty() &&
            std::all_of(cur.offer.locked.begin(), cur.offer.locked.end(), [](bool l){ return l; });
        if (cur.queue.front().rarity == want && cur.rerolls > 0 && !allLocked) stepIntent(g, h, Operation::Reroll);
        else pickAnyConsumable(g, h);
    }
    throw std::runtime_error("openForNewCard could not find " + target);
}
unsigned slotOf(Game& g, House h, const Id& id) {
    const auto& ch = g.session.view(h).offer.choices;
    auto it = std::find(ch.begin(), ch.end(), id);
    CHECK(it != ch.end());
    return unsigned(it - ch.begin());
}
void draftFor(Game& g, House h, const Id& target) {
    openForNewCard(g, h, target);
    stepIntent(g, h, Operation::Pick, slotOf(g, h, target), {}, -1, Result::Ok);
}
bool crossHas(const std::vector<CrossChoice>& list, House house, const Id& card) {
    return std::any_of(list.begin(), list.end(), [&](const CrossChoice& c){ return c.house == house && c.card == card; });
}
bool holdsCard(const CardSession& s, House h, const Id& id) {
    const auto& gs = s.view(h).grants;
    return std::any_of(gs.begin(), gs.end(), [&](const Grant& g){ return g.card == id; });
}
static const char* const expectedSummary[16] = {
        "跃迁载具载员位 +2，载员可对外开火，射程 +1 格。",
        "狮心王轰炸机血量 +10%，消灭敌方载具后可补充 1 枚弹药。",
        "超时空监狱每成功收押 1 辆敌方载具，获得自身最大血量 10% 的护盾，持续 60 秒，最多持有 5 层。",
        "未来坦克阿尔法预热充能时间 −50%，最高档时伤害 +25%。",
        "轰鸣防空导弹部署后每次发射 5 枚导弹，单枚导弹伤害降低 75%。",
        "天启坦克受到的 EMP 瘫痪时间 −50%，可同时对空和对地开火。",
        "镰刃摩托车每 60 秒自动获得持续 10 秒的铁幕。",
        "铁龙坦克移除最小射程，铁幕粒子持续时间 +50%。",
        "清道夫坦克汲取敌方武器后，额外随机解锁 1 项武器，并与本次汲取的武器同时开火。",
        "虫群女王满弹药齐射的最后一道闪电落下后，在落点留下持续 10 秒、半径 4 格的磁力场，使范围内敌方地面步兵与载具移速降低 70%，并对 2.5 格范围造成一次中心 80 点的心灵震荡伤害。每次触发后须重新装满弹药才能再次触发。",
        "恶灵摄魂师因敌方伤害死亡时，在原地空降一名心灵专家。每成功心控 1 个敌方单位获得 1 层心灵护盾，每层可免疫一次受到的伤害，最多持有 5 层，持续 60 秒。",
        "被火蜥蜴空中战舰的迷惑射线命中的敌方单位受到的伤害 +40%，持续 6 秒。",
        "幻光多管火箭炮的每枚火箭命中后，向 5 格内最近的另一个敌方单位弹射 1 次，造成原伤害的 80%。若该单位与原目标分别位于空中和地面，则造成原伤害的 150%。",
        "塞泰龙弩炮移速 +20%，电磁脉冲炮造成的 EMP 瘫痪时间 +2 秒。",
        "恐龟突击炮隐形后首次开火时，炮弹伤害 +20%，爆炸半径由 3 格增至 5 格。处在纳米云中时，每秒回复 5 点血量。",
        "公羊射程 +1 格，部署时受到的伤害 −50%。",
    };
void infiltrationRuleTests() {
    using namespace hex::inf;
    // Card ID list and native model order stay aligned.
    static const char* const pools[4]={"Faction:Allied","Faction:Soviet","Faction:Epsilon","Faction:Foehn"};
    for(int i=0;i<16;++i) {
        const auto& c=catalog.at(kCardIds[i]);
        CHECK(!c.deferred && c.rarity==Rarity::Prismatic && c.effect==Effect::Data);
        CHECK(c.requiresBuildable==runtime::infiltration[i].id);
        CHECK(c.pool==pools[runtime::infiltration[i].side]);
        CHECK(c.summary==expectedSummary[i]);
        CHECK(c.summary.find("建造权限")==Id::npos);
        CHECK(!c.name.empty());
    }
    // Config parameters map to runtime formulas.
    CHECK(catalog.at("HX_A_T4_01").passengerSlotsAdd==2 && catalog.at("HX_A_T4_01").weaponRangeAdd==1);
    CHECK(catalog.at("HX_A_T4_02").healthBP==11000);
    CHECK(catalog.at("HX_F_V1P_15").speedBP==12000 && catalog.at("HX_F_V1P_15").base.v1==30);
    CHECK(catalog.at("HX_F_V1P_16").base.v3==5);
    CHECK(catalog.at("HX_S_T4_04").base.v1==50);

    // SEIZER per-hit block pool: full damage blocked once per layer, 5 max, independent 60s expiry.
    {
        BlockShieldPool pool;
        for(int i=0;i<5;++i) CHECK(pool.grant(0,900,5)==i+1);
        pool.grant(10,900,5); // 6th layer replaces earliest-expiring layer (end 900 -> 910)
        CHECK(pool.layers(10)==5);
        for(int i=0;i<5;++i) CHECK(pool.tryBlock(11));
        CHECK(!pool.tryBlock(11)); // 6th hit not blocked
        BlockShieldPool expPool;
        for(int i=0;i<5;++i) expPool.grant(0,900,5);
        expPool.grant(50,900,5); // replaces one end=900 layer with end=950
        CHECK(expPool.layers(899)==5 && expPool.layers(900)==1);
        CHECK(expPool.layers(949)==1 && expPool.layers(950)==0);
    }
    // CHRP HP shield pool: 95 HP per layer (10% of 950), max 5 layers, absorb across layers, expiry.
    {
        TimedShieldPool pool;
        for(int i=0;i<5;++i) pool.grant(95,0,900,5);
        CHECK(pool.total(10)==475);
        CHECK(pool.absorb(100,10)==0 && pool.total(10)==375); // consumes earliest slot 95 + 5
        CHECK(pool.absorb(400,10)==25 && pool.total(10)==0);
        pool.grant(95,50,900,5);
        CHECK(pool.total(949)==95 && pool.total(950)==0);
    }
    // WORMQ: full-mag volley triggers once; partial reload never re-arms; refill to full re-arms.
    {
        WormqueenSalvo s;
        s.onAmmo(6,6);
        CHECK(s.ready);
        // Full 6-bolt volley within BurstDelay 2 frames: 6 shots at t=0,2,4,6,8,10
        int tracked=0;
        for(int b=0;b<6;++b) if(s.onFire(b*2,6,15)) ++tracked;
        CHECK(tracked==6 && !s.ready);
        for(int b=0;b<5;++b) { s.onBulletLeftFlight(); CHECK(!s.consumeIfDone(12,15)); }
        // Last (6th) bolt lands after firing window: triggers exactly once.
        s.onBulletLeftFlight();
        CHECK(s.done(25,15) && s.consumeIfDone(25,15));
        CHECK(!s.consumeIfDone(30,15));
        // Partial reload 1..5 ammo: never ready, never tracked.
        for(int a=1;a<=5;++a) { s.onAmmo(a,6); CHECK(!s.ready); }
        for(int shot=0;shot<5;++shot) CHECK(!s.onFire(200+shot*2,6,15));
        CHECK(s.active==false);
        // Refill to full 6 -> re-arms and next full volley works again.
        s.onAmmo(6,6);
        CHECK(s.ready);
        for(int b=0;b<6;++b) CHECK(s.onFire(500+b*2,6,15));
        for(int b=0;b<6;++b) s.onBulletLeftFlight();
        CHECK(s.consumeIfDone(510,15));
    }
    {
        WormqueenSalvo w;
        w.onAmmo(2,6); CHECK(!w.onFire(100,6,45));
        w.onAmmo(6,6); CHECK(w.onFire(200,6,45)); w.onBulletLeftFlight();
        CHECK(!w.consumeIfDone(245,45));
        w.onAmmo(6,6);
        for(int j=0;j<6;++j) { CHECK(w.onFire(300+j,6,45)); w.onBulletLeftFlight(false); }
        CHECK(!w.consumeIfDone(305,45));
        Deployment d; d.discharge(25); CHECK(d.protectedAt(25));
        d.tick(true); CHECK(!d.protectedAt(26)); d.tick(false);
        d.tick(true); CHECK(d.protectedAt(28)); d.tick(false); CHECK(!d.protectedAt(29));
        CHECK(!newCapture(false,{},4) && !newCapture(true,{4},4) && newCapture(true,{4},5));
        CHECK(!parallelAA(true,true,true) && !parallelAA(false,true,false) && parallelAA(true,true,false));
        CHECK(!bounceTarget(true,false) && !bounceTarget(false,true) && bounceTarget(false,false));
        CHECK(tractorPartnerSlot(0,3,4)==-1 && tractorPartnerSlot(5,3,4)==-1);
    }
    // ARCH ambush qualification only on transition into full cloak; consumed on first shot.
    {
        CloakAmbush c;
        c.onCloak(false); CHECK(!c.consume());
        c.onCloak(true); CHECK(c.consume() && !c.consume());
        c.onCloak(true); CHECK(!c.consume()); // staying cloaked after firing does not re-arm
        c.onCloak(false); c.onCloak(true);
        CHECK(c.consume());
    }
    // SYCKLE 60s cycle / 10s iron, fixed period and never shortens existing iron.
    {
        SyckleCycle sc;
        CHECK(sc.poll(0,900,150,0)==0);
        CHECK(sc.poll(899,900,150,0)==0);
        CHECK(sc.poll(900,900,150,0)==150); // first trigger at 60s
        CHECK(sc.poll(950,900,150,120)==0); // does not shorten 120 left
        CHECK(sc.poll(1800,900,150,0)==150); // next fixed cycle at 120s (not 170s)
    }
    // TRACTOR: only new slots count; bonus drawn from un-unlocked candidates; pool exhaustion.
    {
        std::uint32_t mask=1u;
        for(int roll=0;roll<18;++roll) {
            unsigned slots=1;
            auto got=tractorOnSlot(slots,1,21,roll,1u<<14);
            CHECK(got.bonusSlot==(roll<12?roll+2:roll+3));
            CHECK(!(slots&(1u<<14)));
        }
        auto r1=tractorOnSlot(mask,3,21,0); // slot 3 new; candidates after mask update are {1,2,4..20}
        CHECK(r1.newAbsorb && r1.bonusSlot==1);
        CHECK(mask & (1u<<3));
        CHECK(mask & (1u<<1));
        CHECK(!tractorOnSlot(mask,3,21,0).newAbsorb); // re-select same slot is not new absorb
        CHECK(!tractorOnSlot(mask,0,21,0).newAbsorb); // slot 0 never a stolen slot
        auto r2=tractorOnSlot(mask,4,21,1);
        CHECK(r2.newAbsorb && r2.bonusSlot>=2);
        // Exhaust all 20 non-initial slots.
        for(int s=1;s<21;++s) tractorOnSlot(mask,s,21,0);
        CHECK(tractorCandidates(mask,21).empty());
        CHECK(tractorOnSlot(mask,5,21,0).bonusSlot==-1 || !tractorOnSlot(mask,5,21,0).newAbsorb);
        CHECK(tractorPartnerSlot(3,3,4)==4 && tractorPartnerSlot(4,3,4)==3);
    }
    // AHVYBOT2 warmup boost: native +10 progress increments become +20 -> half warmup beats.
    {
        int prev=-1;
        CHECK(gattWarmupStep(0,prev,50,480)==0 && prev==0); // first observation initializes baseline
        CHECK(gattWarmupStep(10,prev,50,480)==20); // native 10 -> 20 progress
        CHECK(gattWarmupStep(30,prev,50,480)==40); // next native +10 on cur=30 with prev=20 -> out 40
        CHECK(gattWarmupStep(35,prev,50,480)==35); // decay never boosted
        // Full ramp: native 36 steps of +10 reach 360; boosted reaches cap in 19 native steps.
        prev=-1; int cur=0, nativeSteps=0;
        while(cur<360 && nativeSteps<40) { cur+=10; cur=gattWarmupStep(cur,prev,50,480); ++nativeSteps; }
        CHECK(nativeSteps==19 && cur==370);
    }
    // Iron cloud extension: 120 base advances + exactly 60 extra advances = 180 advances.
    {
        int extra=60, end=120, advances=0;
        // Our global tick rewinds before native AnimClass update advances Value by 1.
        int value=0;
        for(int tick=0; tick<400; ++tick) {
            value=ironCloudRewindValue(value,end,extra);
            value=std::min(end,value+1);
            ++advances;
            if(value>=end) break;
        }
        CHECK(advances==180 && extra==0);
    }
    // Global iron particle non-stacking: N clouds same target same frame -> 1 damage allowed.
    {
        int cloud=0, cannon=0;
        CHECK(damageEnabled(true,false,&cloud,&cloud));
        CHECK(!damageEnabled(true,false,&cannon,&cloud));
        CHECK(!damageEnabled(true,false,nullptr,nullptr));
        CHECK(!damageEnabled(false,true,&cloud,&cloud));
        CHECK(damageEnabled(true,true,&cannon,&cloud));
        IronResidueDedup d;
        CHECK(d.allow(100,42)); // first cloud tick on target 42
        for(int k=0;k<20;++k) CHECK(!d.allow(100,42)); // 20 overlapping clouds do not stack this frame
        CHECK(d.allow(100,43)); // different target still gets its own particle hit
        CHECK(d.allow(101,42)); // next simulation frame resumes normal per-frame tick
        CHECK(!d.allow(101,42));
    }
    // PHNT bounce ratios & LIONH ammo refund caps.
    CHECK(bouncePercent(false,80,150)==80 && bouncePercent(true,80,150)==150);
    CHECK(scalePercent(50,80)==40 && scalePercent(50,150)==75);
    CHECK(ammoRefund(0,1,1)==1 && ammoRefund(1,1,1)==1 && ammoRefund(0,1,2)==1);
    CHECK(lionKill(true,false,7,7,130,100));
    CHECK(!lionKill(true,false,8,7,101,100)); // another unit finished the target
    CHECK(!lionKill(false,false,7,7,100,100));
    CHECK(!lionKill(true,true,7,7,100,100));
    CHECK(!lionKill(true,false,7,7,131,100));
    // MAMM EMP time halving via shared empTime formula on Ares EMPLockRemaining increments.
    {
        CHECK(hex::soviet::empTime(300,0,5000)==150); // fresh 300-tick lock scales to 150
        CHECK(hex::soviet::empTime(149,150,5000)==149); // countdown never re-scaled
        CHECK(hex::soviet::empTime(150,149,5000)==150); // +1 tick increase scales by 50% rounded up (0.5 -> 1)
    }
}

void infiltrationPreviewTests() {
    using hex::inf::kCardIds;
    infiltrationRuleTests();
    // Real catalog: all 16 implemented (non-deferred) so preview list is empty.
    CHECK(catalog.previews().empty());

    // Preview page mechanism regression uses synthetic Deferred=1 fixtures.
    std::string previewIni;
    for(int i=0;i<16;++i) {
        std::string s=section(kCardIds[i]);
        const auto firstNl=s.find('\n');
        s.insert(firstNl+1,"Deferred=1\n");
        previewIni+=s;
    }
    Match m;
    m.houses=4;
    m.sides={0,1,2,3};
    m.factions={"Allied","Soviet","Epsilon","Foehn"};
    const auto previewDefs=parseRaw(previewIni+"[HX.DRAFT]\nCommonWeights=0,0,100\n");
    CHECK(previewDefs.previews().size()==16);
    Game g(m,previewDefs);
    for(const auto& model:runtime::infiltration) g.facts[model.side].buildable.insert(model.id);
    g.step();
    for(House h=0;h<4;++h) {
        stepIntent(g,h,Operation::Open);
        auto& f=g.facts[h];
        auto view=ui::present(g.session,previewDefs,h,0,&f);
        CHECK(view.cards.size()==3 && view.previews.size()==4);
        for(const auto& face:view.cards) CHECK(face.id[0]=='B');
        const auto before=g.session.save();
        ui::Controller panel;
        const auto layout=ui::layout({0,0,800,600},3);
        panel.select(view,0);
        panel.click(view,layout,layout.preview.x,layout.preview.y);
        panel.refresh(view);
        CHECK(panel.previewing && panel.displayed(view).size()==4);
        const auto page=ui::layout({0,0,800,600},4);
        panel.click(view,page,page.cards[3].x,page.cards[3].y);
        panel.click(view,page,page.confirm.x,page.confirm.y);
        CHECK(!panel.submit(view,Operation::Pick) && !panel.submit(view,Operation::Lock));
        CHECK(!panel.pending && panel.selected==0 && g.session.save()==before);
        panel.click(view,page,page.action.x,page.action.y);
        CHECK(!panel.previewing && panel.selected==0);
        panel.click(view,layout,layout.preview.x,layout.preview.y);
        f.fielded=f.buildable;
        f.buildable.clear();
        panel.refresh(ui::present(g.session,previewDefs,h,0,&f));
        CHECK(!panel.previewing && g.session.infiltrationPreviews(h,&f).empty());
        for(const auto& model:runtime::infiltration) {
            f.buildable={model.id};
            const auto ids=g.session.infiltrationPreviews(h,&f);
            if(model.side!=int(h)) { CHECK(ids.empty()); continue; }
            CHECK(ids.size()==1 && previewDefs.at(ids[0]).requiresBuildable==model.id);
            CHECK(previewDefs.at(ids[0]).summary.find(model.name)!=Id::npos);
            CHECK(g.session.infiltrationPreviews(h,nullptr).empty());
        }
    }

    // Implemented cards: RequiresBuildable gate works for draft, free choice and network in both modes.
    for(int idx=0;idx<16;++idx) {
        const Id id=kCardIds[idx];
        const auto& model=runtime::infiltration[idx];
        // All implemented cards are network-encodable and decode to card IDs.
        auto packet=net::encode({0,1,Operation::Pick,7,4,0,{id}},&catalog);
        CHECK(packet.has_value());
        net::Sync peer{7,3,3};
        CHECK(peer.accept(0,*packet,HouseState{},&catalog));
        CHECK(peer.inbox.front().targets==std::vector<Id>{id});

        Match gm;
        gm.houses=1;
        gm.sides={model.side};
        gm.factions={model.side==0?"Allied":model.side==1?"Soviet":model.side==2?"Epsilon":"Foehn"};

        // Draft offer draws the card iff production permission is present; revoking -> Stale + repair.
        const auto draftDefs=parseRaw(section(id)+"\n[HX.DRAFT]\nCommonWeights=0,0,100\n");
        {
            Game unlicensed(gm,draftDefs);
            unlicensed.step(); unlicensed.open();
            CHECK(!unlicensed.has(id));
        }
        Game draft(gm,draftDefs);
        draft.facts[0].buildable={model.id};
        draft.step(); draft.open();
        CHECK(draft.has(id));
        draft.facts[0].buildable.clear();
        draft.step();
        draft.act(Operation::Pick,slotOf(draft,0,id),Result::Stale);
        CHECK(!draft.has(id));

        // Free-copy choice (HX_U_STR_25) follows hasProductionAccess via freeChoiceAllowed.
        const auto copyDefs=parseRaw(section(id)+section("HX_U_STR_25")+"\n[HX.DRAFT]\nCommonWeights=0,0,100\n");
        Game copy(gm,copyDefs);
        copy.facts[0].buildable={model.id};
        copy.facts[0].copyable={id};
        copy.step(); copy.open();
        CHECK(copy.session.choicesFor(0,"HX_U_STR_25",&copy.facts[0])==std::vector<Id>{id});
        copy.facts[0].buildable.clear();
        copy.step();
        CHECK(copy.session.choicesFor(0,"HX_U_STR_25",&copy.facts[0]).empty());
    }
    {
        const auto defs=parseRaw(section("HX_S_RAVA_01")+"\n[HX.DRAFT]\nCommonWeights=0,100,0\n");
        Match matchRava; matchRava.houses=1; matchRava.sides={1}; matchRava.factions={"Soviet"};
        Game prison(matchRava,defs); prison.step(); prison.open(); CHECK(prison.has("HX_S_RAVA_01")); prison.pick("HX_S_RAVA_01");
        matchRava.infantryOnly=true;
        Game inf(matchRava,defs); inf.step(); inf.open(); CHECK(!inf.has("HX_S_RAVA_01"));
    }
    // Wrong faction pool cannot pick another faction's infiltration card even with model buildable.
    {
        const auto defs=parseRaw(section("HX_A_T4_01")+section("HX_U_STR_25")+"\n[HX.DRAFT]\nCommonWeights=0,0,100\n");
        Match gm; gm.houses=1; gm.sides={1}; gm.factions={"Soviet"};
        Game wrong(gm,defs);
        wrong.facts[0].buildable={"QUICK"};
        wrong.facts[0].copyable={"HX_A_T4_01"};
        wrong.step(); wrong.open();
        CHECK(!wrong.has("HX_A_T4_01"));
        CHECK(wrong.session.choicesFor(0,"HX_U_STR_25",&wrong.facts[0]).empty());
    }
    // Infantry-only mode blocks buildable-gated cards.
    {
        Match gm; gm.houses=1; gm.sides={0}; gm.factions={"Allied"}; gm.infantryOnly=true;
        const auto defs=parseRaw(section("HX_A_T4_01")+section("HX_U_STR_25")+"\n[HX.DRAFT]\nCommonWeights=0,0,100\n");
        Game inf(gm,defs);
        inf.facts[0].buildable={"QUICK"};
        inf.facts[0].copyable={"HX_A_T4_01"};
        inf.step(); inf.open();
        CHECK(!inf.has("HX_A_T4_01"));
        CHECK(inf.session.choicesFor(0,"HX_U_STR_25",&inf.facts[0]).empty());
    }
    // Network target index table: QUICK is a T4 model target and roundtrips; forged indices rejected.
    {
        auto modelPacket=net::encode({0,1,Operation::Pick,7,4,0,{"QUICK"}},&catalog);
        CHECK(modelPacket.has_value());
        net::Sync modelPeer{7,3,3};
        CHECK(modelPeer.accept(0,*modelPacket,HouseState{},&catalog));
        CHECK(modelPeer.inbox.front().targets==std::vector<Id>{"QUICK"});

        auto forged=net::encode({0,1,Operation::Pick,7,4,0,{kCardIds[0]}},&catalog);
        CHECK(forged.has_value());
        const Key totalTargets=Key(catalog.all().size()+16);
        forged->token=((totalTargets+1)<<16)|(forged->token&0xffffu);
        net::Sync peer2{7,3,3};
        CHECK(!peer2.accept(0,*forged,HouseState{},&catalog));

        // Deferred catalog slots have empty wire targets: encode refuses them and accept rejects slot 1.
        CHECK(!net::encode({0,1,Operation::Pick,7,4,0,{kCardIds[0]}},&previewDefs));
        net::Packet rawDef{net::tag|(Key(Operation::Pick)<<4)|0x100u,1,(1u<<16)|7u,4};
        net::Sync peer3{7,3,3};
        CHECK(!peer3.accept(0,rawDef,HouseState{},&previewDefs));
    }
}

void catalogSuite() {
    infiltrationPreviewTests();
    CHECK(catalog.all().size()==600);
    int count[3]={0,0,0};
    for (const auto& e : catalog.all()) ++count[int(e.second.rarity)];
    CHECK(count[0]==196 && count[1]==189 && count[2]==215);
    { // 四张新解锁卡：已开放非暂缓，品质/池/关系/克隆型号与固定造价工时参数锁定
        CHECK(!catalog.at("HX_EU_ARM_24").deferred && catalog.at("HX_EU_ARM_24").rarity==Rarity::Prismatic &&
              catalog.at("HX_EU_ARM_24").pool=="SubFaction:EU" &&
              catalog.at("HX_EU_ARM_24").unlockModels==std::vector<Id>{"HXSTHOR"} &&
              catalog.at("HX_EU_ARM_24").base.v1==3000 && catalog.at("HX_EU_ARM_24").base.v2==2700);
        CHECK(catalog.at("HX_EU_ARM_24").base.v3==2000 && catalog.at("HX_EU_ARM_24").base.v4==2 &&
              catalog.at("HX_EU_ARM_24").base.v5==15);
        CHECK(!catalog.at("HX_PA_ROB_22").deferred && catalog.at("HX_PA_ROB_22").rarity==Rarity::Prismatic &&
              catalog.at("HX_PA_ROB_22").pool=="SubFaction:Pacific" &&
              catalog.at("HX_PA_ROB_22").unlockModels==std::vector<Id>{"HXSHINBT"} &&
              catalog.at("HX_PA_ROB_22").base.v1==3200 && catalog.at("HX_PA_ROB_22").base.v2==2700 &&
              catalog.at("HX_PA_ROB_22").base.v3==3000);
        CHECK(!catalog.at("HX_F_V1C_29").deferred && catalog.at("HX_F_V1C_29").rarity==Rarity::Common &&
              catalog.at("HX_F_V1C_29").pool=="Faction:Foehn" &&
              catalog.at("HX_F_V1C_29").unlockModels==std::vector<Id>({"KTNK","HOWI","HTK","ARMA"}));
        CHECK(!catalog.at("HX_F_V1R_20").deferred && catalog.at("HX_F_V1R_20").rarity==Rarity::Rare &&
              catalog.at("HX_F_V1R_20").pool=="Faction:Foehn" &&
              catalog.at("HX_F_V1R_20").unlockModels==std::vector<Id>({"DESOR","EMPR"}));
        CHECK(catalog.at("HX_PA_ROB_22").summary=="解锁史诗单位新型长剑毁灭装甲的建造权限（需要 T3 科技）。");
        CHECK(catalog.at("HX_EU_ARM_24").summary=="解锁史诗单位超级雷神炮艇的建造权限（需要 T3 科技），舱内载员对外开火射程 +2 格，西格弗里德可登艇并对外开火。");
        CHECK(runtime::superThorCapacityAllows(0,2,15,2) &&
              runtime::superThorCapacityAllows(13,2,15,2) &&
              !runtime::superThorCapacityAllows(14,2,15,2) &&
              !runtime::superThorCapacityAllows(0,3,15,2) &&
              !runtime::superThorCapacityAllows(0,2,0,2));
        CHECK(runtime::superThorSiegfriedOpenFire(true,true,true,"SIEG","HXSTHOR") &&
              !runtime::superThorSiegfriedOpenFire(false,true,true,"SIEG","HXSTHOR") &&
              !runtime::superThorSiegfriedOpenFire(true,false,true,"SIEG","HXSTHOR") &&
              !runtime::superThorSiegfriedOpenFire(true,true,false,"SIEG","HXSTHOR") &&
              !runtime::superThorSiegfriedOpenFire(true,true,true,"E1","HXSTHOR") &&
              !runtime::superThorSiegfriedOpenFire(true,true,true,"SIEG","THOR"));
        {
            Match m; m.houses=2; m.factions={"Allied","Allied"}; m.sides={0,0}; m.subfactions={"EU","Pacific"};
            Game g(m,subset({"HX_EU_ARM_24"}));
            prismaticPick(g,"HX_EU_ARM_24");
            CHECK(g.session.unlocks(0,"HXSTHOR") && !g.session.unlocks(1,"HXSTHOR") && !g.session.unlocks(0,"HXSHINBT"));
        }
        {
            Match m; m.houses=1; m.factions={"Allied"}; m.sides={0}; m.subfactions={"Pacific"};
            Game g(m,subset({"HX_PA_ROB_22"}));
            prismaticPick(g,"HX_PA_ROB_22");
            CHECK(g.session.unlocks(0,"HXSHINBT") && !g.session.unlocks(0,"HXSTHOR"));
        }
        for(auto id:{"HX_EU_ARM_24","HX_PA_ROB_22","HX_F_V1C_29","HX_F_V1R_20"}) {
            const auto& c=catalog.at(id);
            CHECK(c.effect==Effect::Data && c.all.empty() && c.any.empty() &&
                  c.summary.find("限造")==std::string::npos);
        }
        CHECK(runtime::isFoehnUnlockCrossModel("KTNK") && runtime::isFoehnUnlockCrossModel("EMPR"));
        {
            // 四张苏系/厄普西隆通用独立解锁卡（太空特种兵为稀有，其余炫彩）：品质/池/参数/解锁型号/中文卡面与席位隔离
            struct Expect { const char* id; const char* name; const char* pool; const char* summary;
                std::vector<Id> models; int hp, frames, cost; Rarity rarity; };
            const Expect exps[]={
                {"HX_S_EPIC_01","疯狂巨兽","Faction:Soviet","解锁史诗单位超级天启坦克的建造权限（需要 T3 科技）。",{"HXSMAMM"},3000,2700,3500,Rarity::Prismatic},
                {"HX_S_EPIC_02","佩龙旗舰","Faction:Soviet","解锁史诗单位佩龙旗舰的建造权限（需要 T3 科技）。",{"HXPERUN"},2000,2700,3000,Rarity::Prismatic},
                {"HX_E_SPACE_01","太空特种兵","Faction:Epsilon","解锁英雄单位太空特种兵的建造权限（需要 T3 科技）。",{"HXCBRIS"},500,1350,0,Rarity::Rare},
                {"HX_E_DHAND_01","死神之手","Faction:Epsilon","解锁史诗单位埃列什基伽勒之手的建造权限（需要 T3 科技）。",{"HXDHANDL","HXDHANDR"},2000,1200,2000,Rarity::Prismatic},
            };
            for(const auto& e:exps) {
                const auto& c=catalog.at(e.id);
                CHECK(!c.deferred && c.rarity==e.rarity && c.pool==e.pool && c.name==e.name);
                CHECK(c.effect==Effect::Data && c.all.empty() && c.any.empty() && c.unlockModels==e.models);
                CHECK(c.summary==e.summary && c.summary.find("限造")==std::string::npos);
                CHECK(c.base.v2==e.frames);
                if(e.hp) CHECK(c.base.v1==e.hp);
                if(e.cost) CHECK(c.base.v3==e.cost);
            }
            {
                Match m; m.houses=2; m.factions={"Soviet","Soviet"}; m.sides={1,1}; m.subfactions={"Chinese","USSR"};
                Game g(m,subset({"HX_S_EPIC_01"}));
                prismaticPick(g,"HX_S_EPIC_01");
                CHECK(g.session.unlocks(0,"HXSMAMM") && !g.session.unlocks(1,"HXSMAMM") && !g.session.unlocks(0,"HXPERUN"));
            }
            {
                Match m; m.houses=2; m.factions={"Soviet","Soviet"}; m.sides={1,1}; m.subfactions={"Latin","USSR"};
                Game g(m,subset({"HX_S_EPIC_02"}));
                prismaticPick(g,"HX_S_EPIC_02");
                CHECK(g.session.unlocks(0,"HXPERUN") && !g.session.unlocks(1,"HXPERUN") && !g.session.unlocks(0,"HXSMAMM"));
            }
            for(const char* sub : {"PsiCorps","ScorpionCell","Headquaters"}) {
                Match m; m.houses=2; m.factions={"Epsilon","Epsilon"}; m.sides={2,2}; m.subfactions={sub,sub};
                Game gs(m,subset({"HX_E_SPACE_01"}));
                rarePick(gs,"HX_E_SPACE_01");
                CHECK(gs.session.unlocks(0,"HXCBRIS") && !gs.session.unlocks(1,"HXCBRIS"));
                Game gd(m,subset({"HX_E_DHAND_01"}));
                prismaticPick(gd,"HX_E_DHAND_01");
                CHECK(gd.session.unlocks(0,"HXDHANDL") && gd.session.unlocks(0,"HXDHANDR") &&
                      !gd.session.unlocks(1,"HXDHANDL") && !gd.session.unlocks(1,"HXDHANDR"));
            }
        }
        { // 13 张通用科技建筑解锁卡：品质/池/前置关系/克隆解锁列表/固定工时帧/Summary 与跨阵营席位隔离
            struct BldExpect { const char* id; Rarity rarity; bool early; const char* relPrereq; const char* summary; std::vector<Id> models; int v1, v2, v3; };
            const std::vector<BldExpect> blds={
                {"HX_U_BLD_01",Rarity::Common,true,"","解锁科技重机枪塔、科技防空导弹和科技炮台的建造权限（需要 T1 科技）。",{"HXCAHMG","HXCASSAM","HXCACANN"},480,600,480},
                {"HX_U_BLD_02",Rarity::Rare,false,"HX_U_BLD_01","解锁科技加农炮阵地、科技重型火炮和科技防空阵地的建造权限（需要 T2 科技）。",{"HXCATUR","HXCAART","HXCASAM"},780,1140,900},
                {"HX_U_BLD_03",Rarity::Prismatic,false,"HX_U_BLD_02","解锁科技防卫局和科技建筑维护中心的建造权限（需要 T3 科技，各限造 1 座）。",{"HXCADEFB","HXCASTRF"},1200,1200,0},
                {"HX_U_BLD_04",Rarity::Rare,false,"","解锁科技发电厂与科技钻油井的建造权限（需要 T2 科技，钻油井限造 6 座）。",{"HXCAPOWR","HXCAOILD"},540,600,0},
                {"HX_U_BLD_05",Rarity::Prismatic,false,"HX_U_BLD_04","解锁科技核电站与科技银行的建造权限（需要 T3 科技，分别限造 2 座与 6 座）。",{"HXCANRCT","HXCABANK"},900,1200,0},
                {"HX_U_BLD_06",Rarity::Common,true,"","解锁秘密科技实验室的建造权限（需要 T1 科技，限造 1 座）。",{"HXCASLAB"},600,0,0},
                {"HX_U_BLD_07",Rarity::Rare,false,"HX_U_BLD_06","解锁科技医院的建造权限（需要 T2 科技，限造 2 座）。",{"HXCAFHOSP"},660,0,0},
                {"HX_U_BLD_08",Rarity::Prismatic,false,"HX_U_BLD_07","解锁科技航空学院、科技步兵学院和科技机场的建造权限（需要 T3 科技，各限造 1 座）。",{"HXCAAERO","HXCAACAD","HXCAAIRP"},900,900,1050},
                {"HX_U_BLD_09",Rarity::Rare,false,"HX_U_BLD_06","解锁科技机械维修车间的建造权限（需要 T2 科技，限造 2 座）。",{"HXCAMACH"},780,0,0},
                {"HX_U_BLD_10",Rarity::Prismatic,false,"HX_U_BLD_09","解锁科技军事码头、科技重机械厂和科技增援平台的建造权限（需要 T3 科技，各限造 1 座）。",{"HXCADOCK","HXCAHMCH","HXCATPAD"},900,900,1050},
                {"HX_U_BLD_11",Rarity::Common,true,"","解锁科技混凝土碉堡的建造权限（可进驻 8 名步兵）。",{"HXCABUNK"},450,0,0},
                {"HX_U_BLD_12",Rarity::Rare,false,"HX_U_BLD_11","解锁科技混凝土要塞的建造权限（可进驻 20 名步兵）。",{"HXCAFORT"},840,0,0},
                {"HX_U_BLD_13",Rarity::Rare,false,"","解锁科技保护伞与科技导弹发射井的建造权限（需要 T3 科技，分别限造 2 座与 1 座）。",{"HXCASHLD","HXCAMISL"},750,1200,0},
            };
            std::vector<Id> allModels;
            for(const auto& e:blds) {
                const auto& c=catalog.at(e.id);
                CHECK(!c.deferred && c.rarity==e.rarity && c.pool=="Universal" && c.early==e.early && c.name.size()>0);
                CHECK(c.effect==Effect::Data && c.any.empty() && c.exclude.empty() && c.group.empty() && c.unlockModels==e.models);
                if(e.relPrereq[0]) CHECK(c.all==std::vector<Id>{e.relPrereq}); else CHECK(c.all.empty());
                CHECK(c.summary==e.summary && ui::cardFace(c).summary==e.summary);
                CHECK(c.summary.find("→")==std::string::npos && c.summary.find("`")==std::string::npos);
                CHECK(c.base.v1==e.v1);
                if(!e.models.empty() && e.v2>0) CHECK(c.base.v2==e.v2);
                if(e.v3>0) CHECK(c.base.v3==e.v3);
                for(const auto& m:e.models) { allModels.push_back(m); CHECK(c.unlockModels.size()==e.models.size()); }
            }
            CHECK(allModels.size()==25);
            { std::set<Id> uniq(allModels.begin(),allModels.end()); CHECK(uniq.size()==25); }
            // 无前置卡（根/独立）在四大阵营（含焚风）均可被对应席位抽取并授予解锁，且席位间隔离。
            for(const char* rootId:{"HX_U_BLD_01","HX_U_BLD_06","HX_U_BLD_11","HX_U_BLD_13","HX_U_BLD_04"}) {
                Match m; m.houses=4; m.seed=17; m.testMode=true;
                m.factions={"Allied","Soviet","Epsilon","Foehn"}; m.sides={0,1,2,3};
                m.subfactions={"UnitedStates","USSR","PsiCorps","Guild1"};
                Game g(m);
                const auto& req=catalog.at(rootId).unlockModels;
                for(House h=0;h<4;++h) {
                    draftFor(g,h,rootId);
                    for(const auto& mid:req) {
                        CHECK(g.session.unlocks(h,mid));
                        for(House other=0;other<4;++other) if(other!=h && !holdsCard(g.session,other,rootId)) CHECK(!g.session.unlocks(other,mid));
                    }
                }
            }
            // 完整三级火力链前置验证：未持有前置时后续卡不能经 draftFor 取得（另用 all 字段锁定），持有后逐级解锁。
            {
                Match m; m.houses=2; m.seed=23; m.testMode=true; m.factions={"Allied","Soviet"}; m.sides={0,1}; m.subfactions={"USA","USSR"};
                Game g(m);
                draftFor(g,0,"HX_U_BLD_01");
                draftFor(g,0,"HX_U_BLD_02");
                draftFor(g,0,"HX_U_BLD_03");
                for(const char* mid:{"HXCAHMG","HXCASSAM","HXCACANN","HXCATUR","HXCAART","HXCASAM","HXCADEFB","HXCASTRF"}) {
                    CHECK(g.session.unlocks(0,mid)); CHECK(!g.session.unlocks(1,mid));
                }
            }
        }
        CHECK(!runtime::isFoehnUnlockCrossModel("SCAR") && !runtime::isFoehnUnlockCrossModel("ARMAW"));
        CHECK(std::string_view(runtime::crossFactionUnlockCard("HOWI"))=="HX_F_V1C_29");
        CHECK(std::string_view(runtime::crossFactionUnlockCard("DESOR"))=="HX_F_V1R_20");
        CHECK(runtime::crossFactionFactoryBuilding("DESOR","FABARR") && !runtime::crossFactionFactoryBuilding("DESOR","FAWEAP"));
        CHECK(runtime::crossFactionFactoryBuilding("KTNK","FAWEAP") && !runtime::crossFactionFactoryBuilding("KTNK","GAWEAP"));
        CHECK(std::string_view(runtime::crossFactionPrimaryFactory("EMPR"))=="FAWEAP");
        CHECK(runtime::isFoehnExtensionModule("FACYBR_B") && runtime::isFoehnExtensionModule("FACLDP_B") &&
              runtime::isFoehnExtensionModule("FANANO_B") && !runtime::isFoehnExtensionModule("FACYBR"));
        CHECK(runtime::isAlliedEpicFactoryBuilding("GAWEAP") && runtime::isAlliedEpicFactoryBuilding("GAWEAPB") &&
              !runtime::isAlliedEpicFactoryBuilding("FAWEAP"));
    }
    {
        for(int total : {450,600,702,900,1050,1052,2700}) {
            int budgetSum=0,timerSum=0;
            for(int s=0;s<54;++s) {
                budgetSum+=hex::runtime::fixedStepBudget(total,s);
                timerSum+=hex::runtime::fixedStepTimer(total,s);
            }
            CHECK(budgetSum==total && timerSum==total);
        }
        // CDTimerClass::GetTimeLeft() = max(0, TimeLeft - (now - StartTime)); the step
        // advances natively when GetTimeLeft() reaches 0. Verify a full 54-step order
        // takes exactly `total` simulation frames regardless of hook tick order.
        for(int total : {450,600,702,900,1050,1052,2700}) for(bool afterNative : {false,true}) {
            int now=0,value=0,startTime=0,timeLeft=13770;
            while(value<54 && now<=total*3) {
                auto writeStep=[&](){ if(value<54) timeLeft=hex::runtime::fixedStepTimer(total,value); };
                auto nativeStep=[&](){
                    if(std::max(0,timeLeft-(now-startTime))<=0) {
                        ++value;
                        if(value<54) { startTime=now; timeLeft=13770; }
                    }
                };
                if(afterNative) { nativeStep(); writeStep(); }
                else { writeStep(); nativeStep(); }
                if(value>=54) break;
                ++now;
            }
            CHECK(value==54 && now==total);
        }
        hex::epsilon::DomeAmbush ambush;
        ambush.reveal(42,true);
        CHECK(ambush.firing(42,false) && ambush.until==0);
        CHECK(ambush.shot(42,false,80,30) && ambush.until==110);
        CHECK(ambush.firing(42,true) && !ambush.firing(0,true));
        CHECK(ambush.shot(42,false,109,30) && !ambush.shot(42,false,110,30));
        ambush.reveal(42,true);
        CHECK(!ambush.firing(43,false) && !ambush.shot(43,false,120,30));
        ambush.reveal(42,true);
        CHECK(!ambush.firing(0,false) && !ambush.shot(42,false,125,30));
        CHECK(ambush.shot(42,true,130,30) && ambush.until==160);
        hex::epsilon::StillClock clock;
        // 450 actual non-displacement frames enter in exactly 450 ticks (no grace penalty).
        for(int i=0;i<449;++i) CHECK(clock.step(false,450,75,6)==0);
        CHECK(!clock.active && clock.step(false,450,75,6)==1 && clock.active);
        // Infantry step pattern (1 XY move frame + 2 stationary frames, pause <= grace)
        // advances one continuous episode every tick and ends at frame 75.
        for(int i=0;i<74;++i) CHECK(clock.step(i%3==0,450,75,6)==0);
        CHECK(clock.active && clock.step(false,450,75,6)==-1 && !clock.active);
        // Re-enter, then walk 30 frames and stop long enough to break the episode:
        // partial moving progress must not carry into a later walk.
        for(int i=0;i<449;++i) clock.step(false,450,75,6);
        CHECK(clock.step(false,450,75,6)==1 && clock.active);
        for(int i=0;i<30;++i) CHECK(clock.step(true,450,75,6)==0);
        for(int i=0;i<8;++i) CHECK(clock.step(false,450,75,6)==0);
        for(int i=0;i<74;++i) CHECK(clock.step(true,450,75,6)==0);
        CHECK(clock.active && clock.step(true,450,75,6)==-1 && !clock.active);
        // Mining/repair/blocked with zero displacement (moved=false) always accumulate stillness.
        for(int i=0;i<449;++i) CHECK(clock.step(false,450,75,6)==0);
        CHECK(clock.step(false,450,75,6)==1 && clock.active);
        clock.reset();
        const unsigned long ares=0x10000000UL;
        CHECK(!hex::epsilon::stillUncloakClearsSource(false,0x52071CUL,ares));
        for(unsigned long ra:{0x418358UL,0x41862FUL,0x44B28FUL,0x52071CUL,0x737049UL,ares+0x5CE01UL})
            CHECK(hex::epsilon::stillUncloakClearsSource(true,ra,ares));
        CHECK(!hex::epsilon::stillUncloakClearsSource(true,0x51A61EUL,ares));
        CHECK(!hex::epsilon::stillUncloakClearsSource(true,0x70385AUL,ares));
        CHECK(!hex::epsilon::stillUncloakClearsSource(true,0x6FBA39UL,ares));
        CHECK(!hex::epsilon::stillUncloakClearsSource(true,ares+0x586C6UL,ares));
        CHECK(!hex::epsilon::stillUncloakClearsSource(true,ares+0x5CE01UL,0));
        CHECK(hex::epsilon::stormTrailerZone({100,40,40},1000)==1);
        CHECK(hex::epsilon::stormTrailerZone({-1,2000,50},1000)==2);
        CHECK(hex::epsilon::stormTrailerZone({-1,2000},1000)==-1);
        const auto picked=hex::epsilon::omegaTargets({{40,9},{10,30},{10,20},{5,50}},2);
        CHECK(picked==std::vector<hex::Key>({50,20}));
        CHECK(hex::epsilon::omegaTargets({{10,1},{5,2}},5)==std::vector<hex::Key>({2,1}));
        CHECK(hex::epsilon::omegaTargets({{10,1}},0).empty());
        CHECK(hex::epsilon::occupationLethal(400,400,true,false));
        CHECK(hex::epsilon::occupationLethal(450,400,true,false));
        CHECK(!hex::epsilon::occupationLethal(399,400,true,false));
        CHECK(!hex::epsilon::occupationLethal(500,400,false,false));
        CHECK(!hex::epsilon::occupationLethal(500,400,true,true));
        CHECK(!hex::epsilon::occupationLethal(500,0,true,false));
        CHECK(hex::epsilon::occupationWindowMatch(true,77,77,100,100));
        CHECK(hex::epsilon::occupationWindowMatch(true,77,77,101,100));
        CHECK(hex::epsilon::occupationWindowMatch(true,77,77,130,100));
        CHECK(!hex::epsilon::occupationWindowMatch(true,77,77,131,100));
        CHECK(!hex::epsilon::occupationWindowMatch(true,77,77,99,100));
        CHECK(!hex::epsilon::occupationWindowMatch(false,77,77,100,100));
        CHECK(!hex::epsilon::occupationWindowMatch(true,0,77,100,100));
        CHECK(!hex::epsilon::occupationWindowMatch(true,78,77,100,100));
        CHECK(hex::epsilon::omegaStormHolding(true,149,150));
        CHECK(!hex::epsilon::omegaStormHolding(true,150,150));
        CHECK(!hex::epsilon::omegaStormHolding(false,149,150));
        CHECK(!hex::epsilon::omegaStormHolding(true,149,0));
        CHECK(hex::epsilon::omegaCasterModel("LIBRA") && !hex::epsilon::omegaCasterModel("LIBRC"));
        CHECK(hex::epsilon::omegaStormImmuneTarget(true,true,false,false));
        CHECK(hex::epsilon::omegaStormImmuneTarget(true,true,true,true));
        CHECK(!hex::epsilon::omegaStormImmuneTarget(true,true,true,false));
        CHECK(!hex::epsilon::omegaStormImmuneTarget(true,false,false,false));
        CHECK(!hex::epsilon::omegaStormImmuneTarget(false,true,false,false));
        CHECK(hex::epsilon::licenseTechPlug("HEPH")=="YAGVLT" &&
              hex::epsilon::licenseTechPlug("YURIX")=="YAPVLT" &&
              hex::epsilon::licenseTechPlug("RHAD")=="YACVLT" &&
              hex::epsilon::licenseTechPlug("LIBRA").empty());
        CHECK(catalog.at("HX_EH_HADES_01").summary.find("需要 T3 科技")!=std::string::npos);
        {
            const auto offs=hex::runtime::crateBelowOffsets(18);
            CHECK(!offs.empty() && offs[0].first==1 && offs[0].second==1);
            std::set<std::pair<int,int>> uniq;
            std::pair<int,int> firstFree{-1,-1};
            for(const auto& [dx,dy]:offs) {
                CHECK(dx+dy>0);
                uniq.emplace(dx,dy);
                if(firstFree.first<0 && (std::abs(dx)>1 || std::abs(dy)>1)) firstFree={dx,dy};
            }
            CHECK(uniq.size()==offs.size());
            CHECK(firstFree.first==2 && firstFree.second==2);
            const auto sx=[](const std::pair<int,int>& p){return std::abs(p.first-p.second);};
            for(size_t i=1;i<offs.size();++i)
                CHECK(sx(offs[i-1])<sx(offs[i]) ||
                      (sx(offs[i-1])==sx(offs[i]) && offs[i-1].first+offs[i-1].second<=offs[i].first+offs[i].second));
        }
    }
    {
        const auto shares=hex::epsilon::mindShares(50,3);
        CHECK(shares==std::vector<int>({17,17,16}));
        // First 17-point node dies after absorbing 5: 12 transfers; the rest absorb fully.
        CHECK(hex::epsilon::mindUnabsorbed({17,17,16},{5,17,16},{true,false,false})==12);
        CHECK(hex::epsilon::mindUnabsorbed({17,17,16},{0,0,0},{true,true,true})==50);
    }
    CHECK(catalog.at("HX_U_INT_02").rarity==Rarity::Common && catalog.at("HX_U_INT_10").rarity==Rarity::Rare);
    CHECK(!catalog.at("HX_U_INT_02").summary.empty() && !catalog.at("HX_U_INT_10").summary.empty());
    CHECK(catalog.at("HX_U_STR_13").evolves=="HX_U_UNI_11");
    CHECK(catalog.at("HX_U_STR_13").all.size()==1 && catalog.at("HX_U_STR_13").all[0]=="HX_U_UNI_11");
    CHECK(catalog.at("HX_U_ECO_04").base.v1==1500);
    CHECK(catalog.at("HX_U_STR_03").all.size()==1 && catalog.at("HX_U_STR_03").all[0]=="HX_U_ARM_11");
    CHECK(catalog.at("HX_U_STR_16").groups.size()==1 && catalog.at("HX_U_STR_16").groups[0]=="DraftCapstone");
    CHECK(catalog.at("HX_U_ECO_02").early && !catalog.at("HX_U_STR_01").early);
    for (auto suffix : {"Effect=Blitz","Unknown=Value","Value5=abc","Value7=1","Prereq=HX_U_A","BranchOf=HX_U_MISSING",
                        "Weight=0","EvolveFrom=HX_U_A","[HX_U_A]","Value=abc","MaxStack=0",
                        "Pool=Alien","Deferred=x","Exclude=HX_U_MISSING","Upgrade=100"}) {
        bool failed=false;
        try { parse(std::string("[HX_U_A]\nName=Demo\nRarity=Rare\nEffect=Heavy\n")+suffix); }
        catch (const std::invalid_argument&) {failed=true;}
        CHECK(failed);
    }
    bool duplicate=false;
    try { parse("[HX_U_A]\nName=A\nRarity=Common\nEffect=Heavy\n[HX_U_B]\nName=B\nRarity=Common\nEffect=Heavy"); }
    catch (const std::invalid_argument&) { duplicate=true; }
    CHECK(duplicate);
    Match off;
    off.campaign=true;
    Game disabled(off);
    CHECK(disabled.step().cashDelta.empty() && disabled.session.save().empty());
}
void timeline() {
    { // 购买顺序：必须从①到③依次购买，不可跳档
        Game gated;
        auto denied=gated.act(Operation::Buy,1,Result::MissingTech);
        CHECK(!denied.cashDelta[0] && !gated.state().buyAfter && gated.state().queue.size()==1);
        gated.facts[0].nodes[0]=true;
        gated.facts[0].balance=BuyPrices[0]-1;
        gated.act(Operation::Buy,1,Result::NoFunds);
        gated.facts[0].nodes[0]=false;
        gated.facts[0].balance++;
        gated.act(Operation::Buy,1,Result::MissingTech);
        gated.facts[0].nodes[0]=true;
        gated.act(Operation::Buy,1);
        CHECK(!gated.facts[0].balance && gated.state().queue.size()==2);
        for(unsigned tier=2;tier<=3;++tier) {
            Game skip;
            skip.facts[0].nodes={true,true,true};
            skip.facts[0].balance=100000;
            skip.act(Operation::Buy,tier,Result::Sequence);
            CHECK(skip.state().queue.size()==1 && !(skip.state().used & (1u<<unsigned(Source::Buy1))));
        }
        Game order;
        order.facts[0].nodes={true,true,true};
        order.act(Operation::Buy,1);
        order.act(Operation::Buy,2,Result::Cooldown);
        order.act(Operation::Buy,3,Result::Sequence);
        order.until(order.state().buyAfter);
        order.act(Operation::Buy,2);
        order.act(Operation::Buy,3,Result::Cooldown);
        order.until(order.state().buyAfter);
        order.act(Operation::Buy,3);
        CHECK((order.state().used & (7u<<unsigned(Source::Buy1)))==(7u<<unsigned(Source::Buy1)) && order.facts[0].balance==60000);
    }
    {
        Match match;
        match.houses=4; match.aiMask=14;
        Game bots(match);
        for(unsigned h=1;h<4;++h) bots.facts[h].nodes={true,true,true};
        std::array<int,4> picks{};
        for(int frame=0;frame<TimeBeatFrames[5]+15;++frame) {
            std::vector<Intent> commands;
            if(frame==1) commands.push_back({0,1,Operation::Open,bots.state().queue.front().id,0});
            bots.session.appendAiCommands(bots.facts,commands);
            auto report=bots.step(commands);
            for(const auto& e:report.events) CHECK(e.kind=="CooldownScale" || e.kind=="GrantSuperweapon");
            for(const auto& [cmd,result]:report.results) {
                CHECK(result==Result::Ok);
                if(cmd.op==Operation::Pick) ++picks[cmd.house];
            }
        }
        CHECK(!picks[0] && bots.state().offer.version);
        for(unsigned h=1;h<4;++h) CHECK(picks[h]>=9 && bots.session.view(h).queue.empty());
    }
    {
        Game chain;
        chain.until(TimeBeatFrames[1]);
        CHECK(chain.state().queue.size()==2);
        ui::Controller panel;
        auto view=ui::present(chain.session,catalog,0,0);
        panel.peek(true); panel.openNext(view); CHECK(!panel.pending);
        CHECK(panel.draftPause(false,true)==hxpause::Inactive);
        panel.peek(false); panel.show(view);
        for(int n=2;n>=1;--n) {
            CHECK(panel.pending && panel.pending->op==Operation::Open);
            CHECK(panel.draftPause(true,true)==hxpause::Online && !panel.draftSteps);
            CHECK(panel.draftPause(false,false)==hxpause::Hold && !panel.draftSteps);
            CHECK(panel.draftPause(false,true)==hxpause::Step && panel.draftSteps==1);
            chain.step({*panel.pending}); panel.pending.reset();
            view=ui::present(chain.session,catalog,0,0);
            panel.openNext(view); CHECK(!panel.pending && !view.cards.empty());
            CHECK(panel.draftPause(false,true)==hxpause::Hold);
            panel.select(view,0); CHECK(panel.submit(view,Operation::Pick));
            CHECK(panel.draftPause(false,true)==hxpause::Step && panel.draftSteps==1);
            chain.step({*panel.pending}); panel.pending.reset();
            view=ui::present(chain.session,catalog,0,0);
            panel.refresh(view); panel.openNext(view);
            CHECK(view.queued==unsigned(n-1) && panel.visible);
        }
        CHECK(!panel.pending);
        CHECK(panel.draftPause(false,true)==hxpause::Hold);
        panel.close();
        CHECK(panel.draftPause(false,true)==hxpause::Inactive);
    }
    Game g;
    for (int f=0; f<=TimeBeatFrames[5]; ++f) {
        if (f==100 || f==200 || f==300) g.facts[0].nodes[f/100-1]=true;
        if (f==500) g.act(Operation::Buy,1);
        else if (f==501) g.act(Operation::Buy,2,Result::Cooldown);
        else if (f==502) g.act(Operation::Buy,3,Result::Sequence);
        else if (f==1400) g.act(Operation::Buy,2);
        else if (f==2300) g.act(Operation::Buy,3);
        else if (f==1) g.open();
        else g.step();
        if (f==4599) CHECK(g.state().queue.size()==4);
        if (f==4600 || f==4700 || f==4800) CHECK(g.state().queue.size()==unsigned(f/100-41));
        if (f==TimeBeatFrames[1]-1) CHECK(g.state().queue.size()==7);
        if (f==TimeBeatFrames[1]) CHECK(g.state().queue.size()==8);
        if (f==TimeBeatFrames[2]-1) CHECK(g.state().queue.size()==8);
        if (f==TimeBeatFrames[2]) CHECK(g.state().queue.size()==9);
        if (f==TimeBeatFrames[3]-1) CHECK(g.state().queue.size()==9);
        if (f==TimeBeatFrames[3]) CHECK(g.state().queue.size()==10);
        if (f==TimeBeatFrames[4]-1) CHECK(g.state().queue.size()==10);
        if (f==TimeBeatFrames[4]) CHECK(g.state().queue.size()==11);
        if (f==TimeBeatFrames[5]-1) CHECK(g.state().queue.size()==11);
        if (f==TimeBeatFrames[5]) CHECK(g.state().queue.size()==12);
    }
    CHECK(g.facts[0].balance==60000);
    CHECK(g.state().queue.size()==12 && g.state().used==25599);
    std::array<int,3> tiers{};
    for (const auto& t:g.state().queue) ++tiers[unsigned(t.rarity)];
    auto tokenOf=[&](Source source)->const Token& {
        for(const auto& token:g.state().queue) if(token.source==source) return token;
        throw std::runtime_error("missing token");
    };
    CHECK(tiers[0]==5 && tiers[1]==4 && tiers[2]==3);
    CHECK(tokenOf(Source::Time1).rarity==Rarity::Common);
    CHECK(tokenOf(Source::Time2).rarity==Rarity::Rare);
    CHECK(tokenOf(Source::Time3).rarity==Rarity::Common);
    CHECK(tokenOf(Source::Time4).rarity==Rarity::Rare);
    CHECK(tokenOf(Source::Time5).rarity==Rarity::Prismatic);
    CHECK(tokenOf(Source::Buy2).rarity==Rarity::Rare);
    CHECK(g.state().rerolls==2);
    for (int i=0;i<12 || !g.state().queue.empty();++i) {
        CHECK(i<20);
        if (i) g.open();
        CHECK(g.state().offer.choices.size()>=3);
        const auto id=g.state().offer.choices.front();
        std::vector<Id> targets;
        if (catalog.all().count(id)) {
            auto options=g.session.choicesFor(0,id,&g.facts[0]);
            if (!options.empty()) targets.push_back(options.front());
        }
        g.command(Operation::Pick,0,targets);
        if (g.state().altActive) {
            const auto alt=g.state().offer.choices.front();
            std::vector<Id> altTargets;
            if (catalog.all().count(alt)) {
                auto options=g.session.choicesFor(0,alt,&g.facts[0]);
                if (!options.empty()) altTargets.push_back(options.front());
            }
            g.command(Operation::Pick,0,altTargets);
        }
    }
    CHECK(g.state().queue.empty());
    // 入队 10% 升档与 flexUsed 机动名额已移除；混品质与首格保底见 draft() 专项。
    Game reset;
    reset.until(99);
    reset.facts[0].nodes[0]=true;
    reset.until(4599);
    reset.facts[0].nodes[0]=false;
    reset.until(4699);
    reset.facts[0].nodes[0]=true;
    reset.until(9199);
    CHECK(reset.state().queue.size()==2);
    reset.step();
    CHECK(reset.state().queue.size()==3 && reset.state().queue.back().source==Source::N1);
    Game buy;
    buy.facts[0].balance=1;
    buy.act(Operation::Buy,1,Result::NoFunds);
    buy.facts[0].nodes[0]=true;
    buy.facts[0].balance=7500;
    Intent same{0,2,Operation::Buy,0,0,1};
    auto r=buy.step({same,same});
    CHECK(r.cashDelta[0]==-7500 && r.results[1].second==Result::Duplicate);
    buy.act(Operation::Buy,1,Result::Used);
    { // 购买按钮在未买前置档位时禁用
        Game ui;
        ui.facts[0].nodes={true,true,true};
        ui.step();
        auto v=ui::present(ui.session,catalog,0,100000,&ui.facts[0]);
        CHECK(v.disabled[0].empty() && v.disabled[1]=="需先购买①" && v.disabled[2]=="需先购买②");
        ui.act(Operation::Buy,1);
        v=ui::present(ui.session,catalog,0,100000,&ui.facts[0]);
        CHECK(v.disabled[0]=="已购" && v.disabled[1].find("秒")!=std::string::npos && v.disabled[2]=="需先购买②");
        ui.until(ui.state().buyAfter);
        v=ui::present(ui.session,catalog,0,100000,&ui.facts[0]);
        CHECK(v.disabled[0]=="已购" && v.disabled[1].empty() && v.disabled[2]=="需先购买②");
        ui.act(Operation::Buy,2);
        ui.until(ui.state().buyAfter);
        v=ui::present(ui.session,catalog,0,100000,&ui.facts[0]);
        CHECK(v.disabled[0]=="已购" && v.disabled[1]=="已购" && v.disabled[2].empty());
    }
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
    auto tiny=parse("[HX_U_DRF_01]\nName=Intuition\nRarity=Common\nEffect=Intuition\nValue=5");
    Game g({},tiny);
    g.step();
    g.open();
    g.pick("HX_U_DRF_01");
    CHECK(g.state().rerolls==7); // 默认初始 2 + 直觉 5
    buyTier(g,3);
    g.open();
    for (int i=0;i<4;++i) {
        auto old=g.state().offer.choices;
        const Key oldVer=g.state().offer.version;
        CHECK(old.size()==4 && std::set<Id>(old.begin(),old.end()).size()==4);
        g.act(Operation::Reroll);
        const auto& cur=g.state().offer.choices;
        CHECK(cur.size()==4 && std::set<Id>(cur.begin(),cur.end()).size()==4);
        for (const auto& id:cur) CHECK(isTactic(id) && id.back()=='P');
        CHECK(g.state().offer.version!=oldVer);
        CHECK(std::all_of(g.state().offer.locked.begin(),g.state().offer.locked.end(),[](bool l){return !l;}));
    }
    while (g.state().rerolls) g.act(Operation::Reroll);
    g.facts[0].balance=2999;
    g.act(Operation::Reroll,0,Result::NoFunds);
    CHECK(g.facts[0].balance==2999 && g.state().paidRerolls==0);
    g.facts[0].balance=100000;
    auto outdated=g.step({{0,g.state().lastSequence+1,Operation::Pick,g.state().queue.front().id,g.state().offer.version-1,0}});
    CHECK(outdated.results[0].second==Result::Stale);
    const Id tacticPicked=g.state().offer.choices[0];
    auto report=g.act(Operation::Pick);
    CHECK(report.recon.empty() && g.state().tactics.count(tacticPicked.substr(0,3)) && g.state().grants.size()==1);
    Game armor({},subset({"HX_U_ECO_04","HX_U_ARM_10","HX_U_ARM_11","HX_U_UNI_11"}));
    initPick(armor,"HX_U_ECO_04");
    reliefToken(armor);
    armor.open();
    armor.pick("HX_U_ARM_10");
    auto stats=armor.session.query(0,Category::Vehicle);
    CHECK(stats.price(1000)==850 && stats.speedBP==12500 && stats.healthBP==9000 && stats.firepowerBP==11000);
    armor.until(TimeBeatFrames[2]);
    armor.open();
    CHECK(!armor.has("HX_U_ARM_11") && !armor.has("HX_U_UNI_11"));
    { // 补位战术：无合法正式卡时出现，可重复获取并累计 X，存档往返
        auto valueOf=[](const Id& code,int tier) {
            if(code=="B01" || code=="B03") return 5*(tier+1);
            if(code=="B02") return 4*(tier+1);
            if(code=="B04" || code=="B05") return 10*(tier+1);
            return 0;
        };
        Game tactics({}, subset({"HX_U_STR_01"}));
        tactics.step(); tactics.open();
        CHECK(tactics.state().offer.choices.size()==3);
        for(const auto& id:tactics.state().offer.choices) CHECK(isTactic(id) && id.back()=='C');
        const Id first=tactics.state().offer.choices[0];
        tactics.pick(first);
        CHECK(tactics.state().tactics.size()==1 &&
              tactics.state().tactics.at(first.substr(0,3))==valueOf(first.substr(0,3),0));
        reliefToken(tactics); tactics.open();
        for(const auto& id:tactics.state().offer.choices)
            CHECK(id.size()==5 && id[0]=='B' && id.back()=='R');
        const Id second=tactics.state().offer.choices[0];
        tactics.pick(second);
        const auto expected=[&](const Id& code) {
            int total=0;
            if(first.substr(0,3)==code) total+=valueOf(code,0);
            if(second.substr(0,3)==code) total+=valueOf(code,1);
            return total;
        };
        for(const auto& [code,total]:tactics.state().tactics) CHECK(total==expected(code));
        CHECK(tactics.state().tactics.size()==(first.substr(0,3)==second.substr(0,3)?1u:2u));
        const auto saved=tactics.session.save();
        Game restored({}, subset({"HX_U_STR_01"}));
        CHECK(restored.session.restore(saved) && restored.session.save()==saved);
        CHECK(restored.state().tactics==tactics.state().tactics);
        Game partial({}, subset({"HX_U_STR_01"}));
        partial.step(); partial.open();
        const auto& ps = partial.state();
        Intent bad{0, ps.lastSequence+1, Operation::Pick, ps.queue.front().id, ps.offer.version, 0};
        bad.targetX = 1;
        CHECK(partial.step({bad}).results[0].second == Result::Invalid);
        CHECK(partial.state().queue.size() == 1 && partial.state().tactics.empty());
        Game card({}, subset({"HX_U_ECO_04"}));
        card.step(); card.open();
        const auto& cs = card.state();
        Intent cardPick{0, cs.lastSequence+1, Operation::Pick, cs.queue.front().id, cs.offer.version, 0};
        cardPick.targetX = 1; cardPick.targetY = 2;
        CHECK(card.step({cardPick}).results[0].second == Result::Invalid);
        CHECK(card.state().queue.size() == 1 && card.state().grants.empty());
    }
    { // 补位战术卡面：显示新名称与对应品质 X 数值，不再显示方向侦察
        Match m; m.houses=1; m.sides={0}; m.factions={"Allied"}; m.subfactions={"USA"};
        auto defs=subset({"HX_U_STR_01"});
        Game faceGame(m,defs); faceGame.step(); faceGame.open();
        const auto v=ui::present(faceGame.session,defs,0,100000);
        const std::set<std::string> expected={"坦克杀手","战地休整","步兵克星","紧急包扎","防御工程"};
        CHECK(v.cards.size()==3);
        for(const auto& f:v.cards) {
            CHECK(expected.count(f.title) && f.summary.find("侦察")==std::string::npos);
            CHECK(f.theme==ui::CardTheme::Universal);
        }
        CHECK(ui::tacticFace("B02-C",Rarity::Common).summary.find("4%")!=std::string::npos);
        CHECK(ui::tacticFace("B04-P",Rarity::Prismatic).summary.find("30%")!=std::string::npos);
        CHECK(ui::tacticFace("B05-R",Rarity::Rare).summary.find("20%")!=std::string::npos);
        for(const auto* id : {"B01-C","B02-R","B03-C","B04-P","B05-R","unknown"})
            CHECK(ui::tacticFace(id,Rarity::Common).theme==ui::CardTheme::Universal);
    }
    { // 五套阵营卡框风格：主阵营与子阵营 Pool 映射，通用与补位统一 Universal
        using CT=ui::CardTheme;
        CHECK(ui::cardThemeOf("Universal")==CT::Universal);
        for(const auto* p : {"Faction:Allied","SubFaction:USA","SubFaction:EU","SubFaction:Pacific"})
            CHECK(ui::cardThemeOf(p)==CT::Allied);
        for(const auto* p : {"Faction:Soviet","SubFaction:USSR","SubFaction:Latin","SubFaction:Chinese"})
            CHECK(ui::cardThemeOf(p)==CT::Soviet);
        for(const auto* p : {"Faction:Epsilon","SubFaction:PsiCorps","SubFaction:ScorpionCell","SubFaction:Headquaters"})
            CHECK(ui::cardThemeOf(p)==CT::Epsilon);
        for(const auto* p : {"Faction:Foehn","SubFaction:Guild1","SubFaction:Guild2","SubFaction:Guild3"})
            CHECK(ui::cardThemeOf(p)==CT::Foehn);
        CHECK(ui::cardThemeOf("SubFaction:Unknown")==CT::Universal);
        Card uc{}; uc.effect=Effect::OrePrice; uc.pool="SubFaction:Guild2"; uc.rarity=Rarity::Rare;
        CHECK(ui::cardFace(uc).theme==CT::Foehn);
        uc.pool="Universal";
        CHECK(ui::cardFace(uc).theme==CT::Universal);
    }
    { // 初始选卡：通用1 : 阵营通用1 : 专属1，与卡数无关
        std::string text;
        for (int i=0;i<10;++i) text += "[HX_T_E"+std::to_string(i)+"]\nName=E"+std::to_string(i)+"\nRarity=Common\nPool=SubFaction:USA\nEffect=Data\n";
        for (int i=0;i<5;++i) text += "[HX_T_F"+std::to_string(i)+"]\nName=F"+std::to_string(i)+"\nRarity=Common\nPool=Faction:Allied\nEffect=Data\n";
        text += "[HX_T_U0]\nName=U0\nRarity=Common\nPool=Universal\nEffect=Data\n";
        auto cat=parse(text);
        int u=0,f=0,s=0;
        for (Key seed=1; seed<=3000; ++seed) {
            Match m; m.seed=seed; m.houses=1; m.sides={0}; m.factions={"Allied"}; m.subfactions={"USA"};
            Game sample(m,cat);
            sample.step(); sample.open();
            const auto& card=cat.at(sample.state().offer.choices.front());
            if (card.pool=="Universal") ++u;
            else if (card.pool.rfind("Faction:",0)==0) ++f;
            else ++s;
        }
        CHECK(u>850 && u<1150 && f>850 && f<1150 && s>850 && s<1150);
    }
    { // 其他来源保持默认：通用1 : 阵营通用2 : 专属3
        auto cat=parse(
            "[HX_T_X]\nName=X\nRarity=Common\nPool=Universal\nEffect=Data\nEarly=1\n"
            "[HX_T_U]\nName=U\nRarity=Common\nPool=Universal\nEffect=Data\n"
            "[HX_T_F]\nName=F\nRarity=Common\nPool=Faction:Allied\nEffect=Data\n"
            "[HX_T_S]\nName=S\nRarity=Common\nPool=SubFaction:USA\nEffect=Data\n");
        int u=0,f=0,s=0;
        for (Key seed=1; seed<=1200; ++seed) {
            Match m; m.seed=seed; m.houses=1; m.sides={0}; m.factions={"Allied"}; m.subfactions={"USA"}; m.testMode=true;
            Game sample(m,cat);
            initPick(sample,"HX_T_X");
            sample.act(Operation::Test,0);
            sample.open();
            const auto& card=cat.at(sample.state().offer.choices.front());
            if (card.pool=="Universal") ++u;
            else if (card.pool.rfind("Faction:",0)==0) ++f;
            else ++s;
        }
        CHECK(u>150 && u<250 && f>340 && f<460 && s>540 && s<660);
    }
    { // 购买：已有前置1 : 非前置1，且通用1 : 阵营通用1 : 专属1
        auto groupCat=parse(
            "[HX_T_X]\nName=X\nRarity=Common\nPool=Universal\nEffect=Data\nEarly=1\n"
            "[HX_T_B]\nName=B\nRarity=Common\nPool=Universal\nEffect=Data\nPrereq=HX_T_X\n"
            "[HX_T_C]\nName=C\nRarity=Common\nPool=Universal\nEffect=Data\n"
            "[HX_T_D]\nName=D\nRarity=Common\nPool=Universal\nEffect=Data\n"
            "[HX_T_E]\nName=E\nRarity=Common\nPool=Universal\nEffect=Data\n");
        int succ=0;
        for (Key seed=1; seed<=1200; ++seed) {
            Match m; m.seed=seed; m.houses=1; m.sides={0}; m.factions={"Allied"}; m.subfactions={"USA"};
            Game sample(m,groupCat);
            initPick(sample,"HX_T_X");
            sample.facts[0].nodes[0]=true;
            sample.act(Operation::Buy,1);
            sample.open();
            if (sample.state().offer.choices.front()=="HX_T_B") ++succ;
        }
        CHECK(succ>540 && succ<660);
        auto tierCat=parse(
            "[HX_T_X]\nName=X\nRarity=Common\nPool=Universal\nEffect=Data\nEarly=1\n"
            "[HX_T_U]\nName=U\nRarity=Common\nPool=Universal\nEffect=Data\n"
            "[HX_T_F]\nName=F\nRarity=Common\nPool=Faction:Allied\nEffect=Data\n"
            "[HX_T_S]\nName=S\nRarity=Common\nPool=SubFaction:USA\nEffect=Data\n");
        int u=0,f=0,s=0;
        for (Key seed=1; seed<=1200; ++seed) {
            Match m; m.seed=seed; m.houses=1; m.sides={0}; m.factions={"Allied"}; m.subfactions={"USA"};
            Game sample(m,tierCat);
            initPick(sample,"HX_T_X");
            sample.facts[0].nodes[0]=true;
            sample.act(Operation::Buy,1);
            sample.open();
            const auto& card=tierCat.at(sample.state().offer.choices.front());
            if (card.pool=="Universal") ++u;
            else if (card.pool.rfind("Faction:",0)==0) ++f;
            else ++s;
        }
        CHECK(u>340 && u<460 && f>340 && f<460 && s>340 && s<460);
    }
    { // 翻盘馈赠：已有前置1 : 非前置2，且通用3 : 阵营通用2 : 专属1
        auto groupCat=parse(
            "[HX_T_X]\nName=X\nRarity=Common\nPool=Universal\nEffect=Data\nEarly=1\n"
            "[HX_T_B]\nName=B\nRarity=Rare\nPool=Universal\nEffect=Data\nPrereq=HX_T_X\n"
            "[HX_T_C]\nName=C\nRarity=Rare\nPool=Universal\nEffect=Data\n"
            "[HX_T_D]\nName=D\nRarity=Rare\nPool=Universal\nEffect=Data\n"
            "[HX_T_E]\nName=E\nRarity=Rare\nPool=Universal\nEffect=Data\n");
        int succ=0;
        for (Key seed=1; seed<=1200; ++seed) {
            Match m; m.seed=seed; m.houses=1; m.sides={0}; m.factions={"Allied"}; m.subfactions={"USA"};
            Game sample(m,groupCat);
            initPick(sample,"HX_T_X");
            reliefToken(sample);
            sample.open();
            if (sample.state().offer.choices.front()=="HX_T_B") ++succ;
        }
        CHECK(succ>340 && succ<460);
        auto tierCat=parse(
            "[HX_T_X]\nName=X\nRarity=Common\nPool=Universal\nEffect=Data\nEarly=1\n"
            "[HX_T_U]\nName=U\nRarity=Rare\nPool=Universal\nEffect=Data\n"
            "[HX_T_F]\nName=F\nRarity=Rare\nPool=Faction:Allied\nEffect=Data\n"
            "[HX_T_S]\nName=S\nRarity=Rare\nPool=SubFaction:USA\nEffect=Data\n");
        int u=0,f=0,s=0;
        for (Key seed=1; seed<=1200; ++seed) {
            Match m; m.seed=seed; m.houses=1; m.sides={0}; m.factions={"Allied"}; m.subfactions={"USA"};
            Game sample(m,tierCat);
            initPick(sample,"HX_T_X");
            reliefToken(sample);
            sample.open();
            const auto& card=tierCat.at(sample.state().offer.choices.front());
            if (card.pool=="Universal") ++u;
            else if (card.pool.rfind("Faction:",0)==0) ++f;
            else ++s;
        }
        CHECK(u>540 && u<660 && f>340 && f<460 && s>150 && s<250);
    }
    { // 其他来源默认：已有前置3 : 非前置2
        auto cat=parse(
            "[HX_T_X]\nName=X\nRarity=Common\nPool=Universal\nEffect=Data\nEarly=1\n"
            "[HX_T_B]\nName=B\nRarity=Common\nPool=Universal\nEffect=Data\nPrereq=HX_T_X\n"
            "[HX_T_C]\nName=C\nRarity=Common\nPool=Universal\nEffect=Data\n"
            "[HX_T_D]\nName=D\nRarity=Common\nPool=Universal\nEffect=Data\n"
            "[HX_T_E]\nName=E\nRarity=Common\nPool=Universal\nEffect=Data\n");
        int succ=0;
        for (Key seed=1; seed<=1200; ++seed) {
            Match m; m.seed=seed; m.houses=1; m.sides={0}; m.factions={"Allied"}; m.subfactions={"USA"}; m.testMode=true;
            Game sample(m,cat);
            initPick(sample,"HX_T_X");
            sample.act(Operation::Test,0);
            sample.open();
            if (sample.state().offer.choices.front()=="HX_T_B") ++succ;
        }
        CHECK(succ>660 && succ<780);
    }
    { // [HX.DRAFT] 配置解析、首格固定权重与指纹绑定
        const auto cw = catalog.slotRarityWeights(Rarity::Common,2);
        CHECK(cw[0]==75 && cw[1]==20 && cw[2]==5);
        const auto r0 = catalog.slotRarityWeights(Rarity::Rare,0);
        const auto r2 = catalog.slotRarityWeights(Rarity::Rare,3);
        CHECK(r0[0]==0 && r0[1]==100 && r0[2]==0);
        CHECK(r2[0]==20 && r2[1]==70 && r2[2]==10);
        const auto p0 = catalog.slotRarityWeights(Rarity::Prismatic,0);
        const auto p1 = catalog.slotRarityWeights(Rarity::Prismatic,1);
        CHECK(p0[2]==100 && p0[0]==0 && p0[1]==0);
        CHECK(p1[0]==5 && p1[1]==25 && p1[2]==70);
        const std::string baseCard = section("HX_U_ECO_01");
        auto wA = parseRaw(baseCard + "\n[HX.DRAFT]\nCommonWeights=80,15,5\n");
        auto wB = parseRaw(baseCard + "\n[HX.DRAFT]\nCommonWeights=10,80,10\n");
        CHECK(wA.fingerprint() != wB.fingerprint());
        CHECK(wA.slotRarityWeights(Rarity::Common,1)[0]==80 && wB.slotRarityWeights(Rarity::Common,1)[1]==80);
        Match sm; sm.houses=1;
        CHECK(net::signature(sm,wA.fingerprint(),"S|") != net::signature(sm,wB.fingerprint(),"S|"));
        CHECK(wA.paidRerollBase()==3000 && wA.paidRerollStep()==1000 && wA.paidRerollCost(2)==5000); // 缺省默认
        auto pA = parseRaw(baseCard + "\n[HX.DRAFT]\nPaidRerollBase=5000\nPaidRerollStep=1500\n");
        auto pB = parseRaw(baseCard + "\n[HX.DRAFT]\nPaidRerollBase=5000\nPaidRerollStep=2000\n");
        CHECK(pA.paidRerollBase()==5000 && pA.paidRerollStep()==1500 && pA.paidRerollCost(3)==9500);
        CHECK(pA.fingerprint()!=pB.fingerprint() && net::signature(sm,pA.fingerprint(),"S|")!=net::signature(sm,pB.fingerprint(),"S|"));
        for(const std::string& bad : {"CommonWeights=0,0,0", "CommonWeights=101,0,0", "CommonWeights=50,50", "BadKey=1,2,3",
                                     "PaidRerollBase=0", "PaidRerollBase=-5", "PaidRerollBase=1000001",
                                     "PaidRerollStep=-1", "PaidRerollStep=1000001", "PaidRerollStep=abc"}) {
            bool threw=false;
            try { auto t=parseRaw(baseCard+"\n[HX.DRAFT]\n"+bad+"\n"); (void)t; } catch(const std::exception&) { threw=true; }
            CHECK(threw);
        }
    }
    { // 真实目录权重下普通/稀有/炫彩令牌逐格品质分布与首格保底
        std::string poolIni;
        for(int i=0;i<40;++i) {
            for(int r=0;r<3;++r) {
                const char* rn = r==0?"Common":r==1?"Rare":"Prismatic";
                poolIni += "[HX_T_"+std::to_string(r)+"_"+std::to_string(i)+"]\nName=PoolCard"+std::to_string(r)+"_"+std::to_string(i)+
                           "\nRarity="+rn+"\nPool=Universal\nEffect=Data\n";
            }
        }
        auto poolCat = parseRaw(poolIni + "\n[HX.DRAFT]\nCommonWeights=75,20,5\nRareWeights=20,70,10\nPrismaticWeights=5,25,70\n");
        std::array<int,3> cntC{};
        const unsigned N=4000;
        for(Key seed=1;seed<=N;++seed) {
            Match m; m.seed=seed;
            Game gg(m,poolCat);
            gg.step(); gg.open();
            const auto& o=gg.state().offer;
            CHECK(o.choices.size()==3 && o.rarities.size()==3);
            CHECK(std::set<Id>(o.choices.begin(),o.choices.end()).size()==3);
            for(unsigned i=0;i<3;++i) {
                ++cntC[unsigned(o.rarities[i])];
                CHECK(poolCat.at(o.choices[i]).rarity==o.rarities[i]);
            }
            Game r(m,poolCat);
            CHECK(r.session.restore(gg.session.save()) && r.session.save()==gg.session.save() &&
                  r.state().offer.rarities==o.rarities);
        }
        CHECK(cntC[0]>8600 && cntC[0]<9400 && cntC[1]>2150 && cntC[1]<2650 && cntC[2]>450 && cntC[2]<750);
        std::array<int,3> cntR{};
        for(Key seed=1;seed<=N;++seed) {
            Match m; m.seed=seed;
            Game gg(m,poolCat);
            gg.facts[0].initialBaseKilled=true;
            gg.step();
            gg.open(); gg.act(Operation::Pick,0);
            CHECK(gg.state().queue.front().rarity==Rarity::Rare);
            gg.open();
            const auto& o=gg.state().offer;
            CHECK(o.rarities[0]==Rarity::Rare);
            for(unsigned i=0;i<3;++i) {
                CHECK(poolCat.at(o.choices[i]).rarity==o.rarities[i]);
                if(i>0) ++cntR[unsigned(o.rarities[i])];
            }
        }
        CHECK(cntR[0]>1350 && cntR[0]<1850 && cntR[1]>5300 && cntR[1]<5900 && cntR[2]>550 && cntR[2]<1050);
        std::array<int,3> cntP{};
        for(Key seed=1;seed<=N;++seed) {
            Match m; m.seed=seed; m.legacyPurchases=true;
            Game gg(m,poolCat);
            gg.step(); gg.open(); gg.act(Operation::Pick,0);
            gg.facts[0].balance=100000;
            gg.act(Operation::Buy,3);
            while(gg.state().queue.front().rarity!=Rarity::Prismatic) { gg.open(); gg.act(Operation::Pick,0); }
            gg.open();
            const auto& o=gg.state().offer;
            CHECK(o.rarities[0]==Rarity::Prismatic);
            for(unsigned i=0;i<3;++i) {
                CHECK(poolCat.at(o.choices[i]).rarity==o.rarities[i]);
                if(i>0) ++cntP[unsigned(o.rarities[i])];
            }
        }
        CHECK(cntP[0]>240 && cntP[0]<560 && cntP[1]>1750 && cntP[1]<2250 && cntP[2]>5350 && cntP[2]<5850);
    }
    { // 补位战术品质由格品质决定，数值档位按 ID 尾字母而非令牌品质
        std::string ini = "[HX_T_C0]\nName=C0\nRarity=Common\nPool=Universal\nEffect=Data\n"
                          "[HX.DRAFT]\nCommonWeights=0,100,0\nRareWeights=0,100,0\nPrismaticWeights=0,0,100\n";
        auto cat = parseRaw(ini);
        Match m; m.seed=7;
        Game gtg(m,cat); gtg.step(); gtg.open();
        CHECK(gtg.state().queue.front().rarity==Rarity::Common);
        for(unsigned i=0;i<3;++i) {
            CHECK(gtg.state().offer.rarities[i]==Rarity::Rare);
            CHECK(isTactic(gtg.state().offer.choices[i]) && gtg.state().offer.choices[i].back()=='R');
        }
        auto v=ui::present(gtg.session,cat,0,100000,&g.facts[0]);
        CHECK(v.cards.size()==3 && v.cards[0].rarity==Rarity::Rare);
        const Id picked=gtg.state().offer.choices[0];
        gtg.act(Operation::Pick,0);
        auto code=picked.substr(0,3);
        int expected = (code=="B01" || code=="B03") ? 10 : (code=="B02" ? 8 : 20);
        CHECK(gtg.state().tactics.at(code)==expected);
    }
    { // 卡片锁定 + 整手重抽只刷未锁格（核心、持久化、UI 几何与联机编解码）
        Match lm; lm.seed=99;
        Game lockGame(lm,catalog);
        lockGame.step(); lockGame.open();
        const auto before=lockGame.state().offer.choices;
        const auto rar=lockGame.state().offer.rarities;
        const Key ver=lockGame.state().offer.version;
        const unsigned rr=lockGame.state().rerolls;
        CHECK(rr==2);
        lockGame.act(Operation::Reroll,1,Result::Invalid); // Reroll argument 必须为 0
        lockGame.act(Operation::Lock,3,Result::Invalid);
        Intent staleL{0,lockGame.state().lastSequence+1,Operation::Lock,lockGame.state().queue.front().id,ver-1,0};
        CHECK(lockGame.step({staleL}).results[0].second==Result::Stale);
        CHECK(lockGame.state().offer.choices==before && lockGame.state().rerolls==rr);

        lockGame.act(Operation::Lock,0);
        CHECK(lockGame.state().offer.locked[0] && lockGame.state().offer.version==ver && lockGame.state().rerolls==rr);
        lockGame.act(Operation::Lock,2);
        CHECK(lockGame.state().offer.locked[2]);
        lockGame.act(Operation::Lock,2);
        CHECK(!lockGame.state().offer.locked[2]);
        lockGame.act(Operation::Lock,2);

        const std::string lockedId0=lockGame.state().offer.choices.at(0), lockedId2=lockGame.state().offer.choices.at(2);
        const Key preRerollVer=lockGame.state().offer.version;
        lockGame.act(Operation::Reroll);
        const auto& after=lockGame.state().offer;
        CHECK(after.choices.at(0)==lockedId0 && after.choices.at(2)==lockedId2);
        CHECK(after.rarities==rar);
        CHECK(after.locked==std::vector<bool>({true,false,true}));
        CHECK(after.version!=preRerollVer && lockGame.state().rerolls==rr-1);
        for(unsigned i=0;i<3;++i) {
            const auto& id=after.choices[i];
            if(catalog.all().count(id)) CHECK(catalog.at(id).rarity==after.rarities[i]);
            else CHECK(id[4]=="CRP"[unsigned(after.rarities[i])]);
        }
        CHECK(std::set<Id>(after.choices.begin(),after.choices.end()).size()==3);
        auto lv=ui::present(lockGame.session,catalog,0,100000,&lockGame.facts[0]);
        CHECK(lv.locked==std::vector<bool>({true,false,true}));
        const auto lockSnap=lockGame.session.save();
        Game lockRestored(lm,catalog);
        CHECK(lockRestored.session.restore(lockSnap) && lockRestored.session.save()==lockSnap &&
              lockRestored.state().offer.locked==std::vector<bool>({true,false,true}));

        lockGame.act(Operation::Lock,1);
        CHECK(lockGame.state().offer.locked[0] && lockGame.state().offer.locked[1] && lockGame.state().offer.locked[2]);
        const auto allLockedChoices=lockGame.state().offer.choices;
        lockGame.act(Operation::Reroll,0,Result::Invalid);
        CHECK(lockGame.state().offer.choices==allLockedChoices && lockGame.state().rerolls==rr-1);
        ui::Controller lockedPanel;
        CHECK(!lockedPanel.submit(ui::present(lockGame.session,catalog,0,100000,&lockGame.facts[0]),Operation::Reroll));
        lockGame.act(Operation::Lock,1);
        while (lockGame.state().rerolls) lockGame.act(Operation::Reroll);
        lockGame.facts[0].balance=0;
        lockGame.act(Operation::Reroll,0,Result::NoFunds);
        CHECK(lockGame.state().paidRerolls==0);
        lockGame.facts[0].balance=100000;
        CHECK(lockGame.state().offer.locked[0] && lockGame.state().offer.locked[2]);
        lockGame.act(Operation::Lock,0);
        CHECK(!lockGame.state().offer.locked[0]);

        auto pv=ui::present(lockGame.session,catalog,0,100000,&lockGame.facts[0]);
        unsigned pickIdx=0;
        for(unsigned i=0;i<pv.locked.size() && i<pv.cards.size();++i)
            if(!pv.locked[i]) { pickIdx=i; break; }
        const auto& pid=lockGame.state().offer.choices.at(pickIdx);
        auto pTargets=catalog.all().count(pid)?lockGame.session.choicesFor(0,pid,&lockGame.facts[0]):std::vector<Id>{};
        if(pTargets.size()>1) pTargets.resize(1);
        lockGame.command(Operation::Pick,pickIdx,pTargets);
        CHECK(lockGame.state().offer.locked.empty() && lockGame.state().offer.version==0);
        lockGame.facts[0].nodes[0]=true;
        lockGame.act(Operation::Buy,1);
        lockGame.open();
        CHECK(std::all_of(lockGame.state().offer.locked.begin(),lockGame.state().offer.locked.end(),[](bool l){return !l;}));

        auto lay=ui::layout({0,0,1280,720},3);
        for(int i=0;i<3;++i) {
            const auto& cr=lay.cards[i]; const auto& lrect=lay.locks[i];
            CHECK(lrect.x>cr.x && lrect.y>cr.y && lrect.x+lrect.w<cr.x+cr.w && lrect.y+lrect.h<cr.y+cr.h);
            CHECK(lrect.x>cr.x+cr.w/2 && lrect.y<cr.y+cr.h/4);
            if(i) CHECK(lay.locks[i-1].x+lay.locks[i-1].w<lrect.x);
        }
        auto defs=testCatalog();
        Game ug(lm,defs); ug.step(); ug.open();
        auto uv=ui::present(ug.session,defs,0,100000,&ug.facts[0]);
        ui::Controller uc;
        const auto& lb1=lay.locks[1];
        uc.click(uv,lay,lb1.x+lb1.w/2,lb1.y+lb1.h/2);
        CHECK(uc.pending && uc.pending->op==Operation::Lock && uc.pending->argument==1);
        ug.step({*uc.pending}); uc.pending.reset();
        CHECK(ug.state().offer.locked[1]);
        auto uv2=ui::present(ug.session,defs,0,100000,&ug.facts[0]);
        uc.click(uv2,lay,lay.action.x+5,lay.action.y+5);
        CHECK(uc.pending && uc.pending->op==Operation::Reroll && uc.pending->argument==0);
        uc.pending.reset();

        auto lpkt=net::encode({0,1,Operation::Lock,1,1,3});
        CHECK(lpkt && (lpkt->code & 15u)==3 && ((lpkt->code>>4)&15u)==unsigned(Operation::Lock));
        CHECK(!net::encode({0,1,Operation::Reroll,1,1,1}));
        net::Sync sync; sync.humans=sync.received=1;
        HouseState hs; hs.lastSequence=0;
        CHECK(sync.accept(0,*lpkt,hs) && sync.inbox.size()==1 && sync.inbox[0].op==Operation::Lock && sync.inbox[0].argument==3);
        Match m3; m3.seed=78; m3.houses=2;
        Game sa(m3,catalog),sb(m3,catalog);
        sa.step(); sb.step();
        auto runBoth=[&](Operation op,unsigned arg) {
            std::vector<Intent> cmds;
            for(unsigned seat=0;seat<2;++seat) {
                const auto& st=sa.session.view(seat);
                cmds.push_back({seat,st.lastSequence+1,op,st.queue.empty()?0:st.queue.front().id,st.offer.version,arg});
            }
            auto ra=sa.step(cmds), rb=sb.step(cmds);
            CHECK(ra.results.size()==2 && rb.results.size()==2);
            for(size_t i=0;i<2;++i) {
                if(ra.results[i].second!=Result::Ok || rb.results[i].second!=Result::Ok)
                    std::cerr << "runBoth failed op=" << int(op) << " seat=" << i << " ra=" << int(ra.results[i].second) << " rb=" << int(rb.results[i].second) << '\n';
                CHECK(ra.results[i].second==Result::Ok && rb.results[i].second==Result::Ok);
            }
            CHECK(sa.session.save()==sb.session.save());
        };
        runBoth(Operation::Open,0);
        CHECK(sa.session.view(0).offer.choices.size()==3 && sa.session.view(1).offer.choices.size()==3);
        runBoth(Operation::Lock,1);
        runBoth(Operation::Lock,2);
        CHECK(sa.session.view(0).offer.locked[1] && sa.session.view(1).offer.locked[2]);
        const auto sLocked0=sa.session.view(0).offer.choices.at(1), sLocked1=sa.session.view(1).offer.choices.at(2);
        runBoth(Operation::Reroll,0);
        CHECK(sa.session.view(0).offer.choices.at(1)==sLocked0 && sa.session.view(1).offer.choices.at(2)==sLocked1);
        // Pick on seat 0 and seat 1 with valid targets clears locks after success
        for(unsigned seat=0;seat<2;++seat) {
            const auto& st=sa.session.view(seat);
            unsigned idx=0;
            for(unsigned k=0;k<st.offer.choices.size();++k)
                if(!catalog.all().count(st.offer.choices[k]) || catalog.at(st.offer.choices[k]).effect!=Effect::ChosenOne) { idx=k; break; }
            const auto& cid=st.offer.choices[idx];
            auto tg=catalog.all().count(cid)?sa.session.choicesFor(seat,cid,&sa.facts[seat]):std::vector<Id>{};
            if(tg.size()>1) tg.resize(1);
            Intent pcmd{seat,st.lastSequence+1,Operation::Pick,st.queue.front().id,st.offer.version,idx,tg};
            sa.step({pcmd});
        }
        CHECK(sa.session.view(0).offer.locked.empty() && sa.session.view(1).offer.locked.empty());
    }
    { // 免费次数耗尽后的金币付费重抽：INI 价格、整局累计、锁定保留、边界与联机一致
        const std::string customDraft = "[HX.DRAFT]\nCommonWeights=100,0,0\nRareWeights=0,100,0\nPrismaticWeights=0,0,100\nPaidRerollBase=2000\nPaidRerollStep=500\n";
        auto customCat = subset({"HX_U_ECO_01","HX_U_ECO_02","HX_U_ECO_05"}, customDraft);
        Match cm; cm.initialRerolls=0; cm.houses=2;
        Game gc(cm, customCat);
        gc.step(); gc.open();
        const auto r1 = gc.act(Operation::Reroll); // 0 免费开局即可付费，第 1 次扣 2000
        CHECK(r1.cashDelta[0]==-2000 && gc.facts[0].balance==98000 && gc.state().paidRerolls==1 && gc.state().rerolls==0);
        const auto r2 = gc.act(Operation::Reroll); // 第 2 次扣 2500
        CHECK(r2.cashDelta[0]==-2500 && gc.facts[0].balance==95500 && gc.state().paidRerolls==2);
        gc.act(Operation::Lock,0);
        const Id lockedPaidId=gc.state().offer.choices[0];
        const Key lockedPaidVer=gc.state().offer.version;
        auto pv = ui::present(gc.session, customCat, 0, gc.facts[0].balance, &gc.facts[0]);
        CHECK(pv.rerollCost==3000 && pv.rerolls==0); // 2000 + 500*2
        ui::Controller pc;
        CHECK(pc.submit(pv, Operation::Reroll) && pc.pending && pc.pending->op==Operation::Reroll && pc.pending->argument==0);
        pc.pending.reset();
        auto poorView = ui::present(gc.session, customCat, 0, 2999, &gc.facts[0]);
        ui::Controller poorCtrl;
        CHECK(!poorCtrl.submit(poorView, Operation::Reroll));
        const auto r3 = gc.act(Operation::Reroll); // 锁定 0 号格后付费重抽仍保留锁卡并扣 3000
        CHECK(r3.cashDelta[0]==-3000 && gc.facts[0].balance==92500 && gc.state().paidRerolls==3 &&
              gc.state().offer.choices[0]==lockedPaidId && gc.state().offer.locked[0] && gc.state().offer.version!=lockedPaidVer);
        for(size_t i=1;i<gc.state().offer.locked.size();++i) gc.act(Operation::Lock,unsigned(i));
        const auto allLockBal=gc.facts[0].balance;
        const auto allLockChoices=gc.state().offer.choices;
        const Key allLockVer=gc.state().offer.version;
        gc.act(Operation::Reroll,0,Result::Invalid); // 全锁时即使有钱也拒绝
        CHECK(gc.facts[0].balance==allLockBal && gc.state().paidRerolls==3 &&
              gc.state().offer.choices==allLockChoices && gc.state().offer.version==allLockVer);
        ui::Controller lockCtrl;
        CHECK(!lockCtrl.submit(ui::present(gc.session,customCat,0,gc.facts[0].balance,&gc.facts[0]),Operation::Reroll));

        // 默认 INI 价格 3000/4000/5000、免费优先、Pick 不清零与快照往返
        Match m; m.initialRerolls=1; m.seed=777; Game pgMain(m,catalog);
        pgMain.step(); pgMain.open();
        const auto startBal=pgMain.facts[0].balance;
        pgMain.act(Operation::Reroll); // 先用免费次数
        CHECK(pgMain.state().rerolls==0 && pgMain.state().paidRerolls==0 && pgMain.facts[0].balance==startBal);
        pgMain.act(Operation::Lock,0);
        const Id keep=pgMain.state().offer.choices[0];
        pgMain.act(Operation::Reroll);
        CHECK(pgMain.facts[0].balance==startBal-3000 && pgMain.state().paidRerolls==1 && pgMain.state().offer.choices[0]==keep);
        pgMain.act(Operation::Reroll);
        CHECK(pgMain.facts[0].balance==startBal-7000 && pgMain.state().paidRerolls==2 && pgMain.state().offer.choices[0]==keep);
        pgMain.act(Operation::Reroll);
        CHECK(pgMain.facts[0].balance==startBal-12000 && pgMain.state().paidRerolls==3 && pgMain.state().offer.choices[0]==keep);
        const auto snapPaid=pgMain.session.save();
        CHECK(snapPaid.rfind("HX5 ",0)==0);
        Game gRestore(m,catalog);
        CHECK(gRestore.session.restore(snapPaid) && gRestore.session.save()==snapPaid && gRestore.state().paidRerolls==3);
        // 旧版本提交 Stale 且不重复扣费
        Intent stalePaid{0,pgMain.state().lastSequence+1,Operation::Reroll,pgMain.state().queue.front().id,pgMain.state().offer.version-1,0};
        CHECK(pgMain.step({stalePaid}).results[0].second==Result::Stale && pgMain.state().paidRerolls==3);
        // Pick 成功后付费计数不清零：独立无目标卡池下一手继续累加（第 2 次付费扣 4000）
        auto simpleCat=subset({"HX_U_ECO_01","HX_U_ECO_02","HX_U_ECO_05"});
        Match pm; pm.initialRerolls=0; pm.seed=123; Game gp(pm,simpleCat);
        gp.step(); gp.open();
        gp.act(Operation::Reroll); // 第 1 次付费 3000
        gp.act(Operation::Pick,0);
        CHECK(gp.state().paidRerolls==1 && gp.state().offer.version==0 && gp.facts[0].balance==97000);
        gp.facts[0].nodes[0]=true;
        gp.act(Operation::Buy,1);
        gp.open();
        const auto beforeNextPaid=gp.facts[0].balance;
        gp.act(Operation::Reroll); // 跨手第 2 次付费扣 4000
        CHECK(gp.state().paidRerolls==2 && gp.facts[0].balance==beforeNextPaid-4000);

        // 资金恰好足够 vs 差钱 NoFunds：不扣钱、不改牌面版本、不推进随机
        Match bm; bm.initialRerolls=0; bm.seed=4242;
        Game b1(bm,catalog), b2(bm,catalog);
        b1.step(); b1.open(); b2.step(); b2.open();
        b1.facts[0].balance=3000; b2.facts[0].balance=3000;
        b1.act(Operation::Reroll); b2.act(Operation::Reroll);
        CHECK(b1.facts[0].balance==0 && b1.state().paidRerolls==1);
        const Key vBefore=b1.state().offer.version;
        const auto choicesBefore=b1.state().offer.choices;
        b1.act(Operation::Reroll,0,Result::NoFunds);
        CHECK(b1.facts[0].balance==0 && b1.state().paidRerolls==1 &&
              b1.state().offer.version==vBefore && b1.state().offer.choices==choicesBefore);
        b1.facts[0].balance=4000; b2.facts[0].balance=4000;
        b1.act(Operation::Reroll); b2.act(Operation::Reroll);
        CHECK(b1.state().offer.choices==b2.state().offer.choices && b1.state().offer.version==b2.state().offer.version &&
              b1.facts[0].balance==0 && b2.facts[0].balance==0 && b1.state().paidRerolls==2);

        // 付费中途再获免费次数（测试赠送）：先免费用完，再按已累计档位继续付费
        Match tm; tm.initialRerolls=0; tm.testMode=true; tm.seed=55; Game gt(tm,catalog);
        gt.step(); gt.open();
        gt.act(Operation::Reroll);
        CHECK(gt.state().paidRerolls==1 && gt.facts[0].balance==97000);
        gt.act(Operation::Test);
        const auto tb=gt.facts[0].balance;
        gt.act(Operation::Reroll);
        CHECK(gt.state().rerolls==59 && gt.state().paidRerolls==1 && gt.facts[0].balance==tb);
        while(gt.state().rerolls) gt.act(Operation::Reroll);
        gt.act(Operation::Reroll);
        CHECK(gt.state().paidRerolls==2 && gt.facts[0].balance==tb-4000);

        // 联机同帧不同席位各自计费、双实例状态一致，Reroll arg 仍只允许 0
        Match nm; nm.houses=2; nm.initialRerolls=0; nm.seed=88;
        Game na(nm,catalog), nb(nm,catalog);
        na.step(); nb.step();
        for(House seat:{0u,1u}) {
            for(Game* inst : {&na,&nb}) {
                const auto& sv=inst->session.view(seat);
                auto ro=inst->step({{seat,sv.lastSequence+1,Operation::Open,sv.queue.front().id,0,0}});
                CHECK(ro.results[0].second==Result::Ok);
            }
        }
        CHECK(net::encode({0,1,Operation::Reroll,na.session.view(0).queue.front().id,na.session.view(0).offer.version,0}).has_value());
        CHECK(!net::encode({0,1,Operation::Reroll,na.session.view(0).queue.front().id,na.session.view(0).offer.version,1}).has_value());
        std::vector<Intent> netCmds{
            {0,na.session.view(0).lastSequence+1,Operation::Reroll,na.session.view(0).queue.front().id,na.session.view(0).offer.version,0},
            {1,na.session.view(1).lastSequence+1,Operation::Reroll,na.session.view(1).queue.front().id,na.session.view(1).offer.version,0}
        };
        auto ra=na.step(netCmds), rb=nb.step(netCmds);
        CHECK(ra.cashDelta==rb.cashDelta && ra.cashDelta[0]==-3000 && ra.cashDelta[1]==-3000 && ra.results.size()==2);
        for(size_t i=0;i<2;++i) CHECK(ra.results[i].second==Result::Ok && ra.results[i].second==rb.results[i].second);
        CHECK(na.session.view(0).paidRerolls==1 && na.session.view(1).paidRerolls==1);
    }
}
std::string qcStripPrereq(const std::string& s) {
    std::string out, line;
    std::istringstream in(s);
    while (std::getline(in, line)) {
        if (line.rfind("Prereq=", 0) == 0 || line.rfind("PrereqAny=", 0) == 0) continue;
        out += line;
        out += '\n';
    }
    return out;
}

void qcGrantOne(CardSession& s, std::vector<Facts>& facts, House h, const Id& id, Rarity rarity) {
    for (const auto& g : s.view(h).grants) if (g.card == id) return;
    if (!(s.view(h).used & TestUsed)) {
        Intent cmd{h, s.view(h).lastSequence + 1, Operation::Test};
        CHECK(s.step(facts, {cmd}).results.at(0).second == Result::Ok);
    }
    bool done = false;
    for (int tokenTry = 0; tokenTry < 30 && !done; ++tokenTry) {
        if (!s.view(h).offer.version) {
            if (s.view(h).queue.empty()) break;
            Intent cmd{h, s.view(h).lastSequence + 1, Operation::Open, s.view(h).queue.front().id, 0, 0};
            CHECK(s.step(facts, {cmd}).results.at(0).second == Result::Ok);
        }
        const bool raritySlot = std::find(s.view(h).offer.rarities.begin(), s.view(h).offer.rarities.end(), rarity) !=
                                s.view(h).offer.rarities.end();
        for (int rr = 0; rr < (raritySlot ? 30 : 0) && !done; ++rr) {
            const auto& ch = s.view(h).offer.choices;
            auto it = std::find(ch.begin(), ch.end(), id);
            if (it != ch.end()) {
                Intent cmd{h, s.view(h).lastSequence + 1, Operation::Pick,
                           s.view(h).queue.empty() ? 0 : s.view(h).queue.front().id,
                           s.view(h).offer.version, static_cast<unsigned>(it - ch.begin())};
                CHECK(s.step(facts, {cmd}).results.at(0).second == Result::Ok);
                done = true;
            } else {
                if (!s.view(h).rerolls) break;
                Intent cmd{h, s.view(h).lastSequence + 1, Operation::Reroll,
                           s.view(h).queue.empty() ? 0 : s.view(h).queue.front().id,
                           s.view(h).offer.version, 0};
                if (s.step(facts, {cmd}).results.at(0).second != Result::Ok) break;
            }
        }
        if (!done) {
            Intent cmd{h, s.view(h).lastSequence + 1, Operation::Pick,
                       s.view(h).queue.empty() ? 0 : s.view(h).queue.front().id,
                       s.view(h).offer.version, 0};
            CHECK(s.step(facts, {cmd}).results.at(0).second == Result::Ok);
        }
    }
    if (!done) {
        std::cerr << "qcGrantOne failed id=" << id << " house=" << h << " queue=" << s.view(h).queue.size()
                  << " rerolls=" << s.view(h).rerolls << " grants=" << s.view(h).grants.size() << "\n";
    }
    CHECK(done);
    CHECK(!s.view(h).offer.version);
}

void qcSameStats(const Stats& a, const Stats& b) {
    CHECK(a.priceBP==b.priceBP && a.healthBP==b.healthBP && a.speedBP==b.speedBP && a.firepowerBP==b.firepowerBP &&
          a.buildTimeBP==b.buildTimeBP && a.powerDrainBP==b.powerDrainBP && a.cooldownBP==b.cooldownBP &&
          a.superCooldownBP==b.superCooldownBP && a.speedFlat==b.speedFlat && a.visionBonus==b.visionBonus &&
          a.buildLimitBonus==b.buildLimitBonus && a.orePriceBP==b.orePriceBP &&
          a.genericOrePriceBP==b.genericOrePriceBP && a.incomeBP==b.incomeBP &&
          a.antiInfantry==b.antiInfantry && a.antiArmor==b.antiArmor &&
          a.radarFull==b.radarFull && a.radarImmune==b.radarImmune && a.veteranInfantry==b.veteranInfantry &&
          a.infantryRegen==b.infantryRegen && a.vehicleNanoRepair==b.vehicleNanoRepair &&
          a.t2SupportSW==b.t2SupportSW && a.t2OffensiveSW==b.t2OffensiveSW &&
          a.heroEpicMultiFactory==b.heroEpicMultiFactory && a.productionLimitOne==b.productionLimitOne &&
          a.rapidDeployBP==b.rapidDeployBP && a.rapidDeployFrames==b.rapidDeployFrames);
    CHECK(a.infantryAmmo.v1==b.infantryAmmo.v1 && a.infantryAmmo.v2==b.infantryAmmo.v2 && a.infantryAmmo.v3==b.infantryAmmo.v3);
    CHECK(a.armorAmmo.v1==b.armorAmmo.v1 && a.armorAmmo.v2==b.armorAmmo.v2 && a.armorAmmo.v3==b.armorAmmo.v3);
}

void qcSameWeapon(const WeaponStats& a, const WeaponStats& b) {
    CHECK(a.reloadBP==b.reloadBP && a.rangeAdd==b.rangeAdd && a.splashAdd==b.splashAdd &&
          a.multiTargetAdd==b.multiTargetAdd && a.passengerSlotsAdd==b.passengerSlotsAdd &&
          a.passengerWeaponBP==b.passengerWeaponBP && a.moveFire==b.moveFire && a.simultaneousFire==b.simultaneousFire);
}

WeaponStats qcRefWeapon(const Catalog& cat, const HouseState& p, const Id& model, const std::vector<Id>& traits) {
    WeaponStats out;
    for (const auto& g : p.grants) {
        const auto& c = cat.at(g.card);
        if (!c.target.matches(model, traits)) continue;
        out.reloadBP = int(std::int64_t(out.reloadBP) * c.reloadBP / 10000);
        out.passengerWeaponBP = int(std::int64_t(out.passengerWeaponBP) * c.passengerWeaponBP / 10000);
        out.rangeAdd += c.weaponRangeAdd;
        out.splashAdd += c.splashAdd;
        out.multiTargetAdd += c.multiTargetAdd;
        out.passengerSlotsAdd += c.passengerSlotsAdd;
        out.moveFire = out.moveFire || c.moveFire;
        out.simultaneousFire = out.simultaneousFire || c.simultaneousFire;
    }
    return out;
}

int qcRefLimit(const Catalog& cat, const HouseState& p, const Id& model, const std::vector<Id>& traits) {
    int bonus = 0;
    for (const auto& g : p.grants) {
        const auto& c = cat.at(g.card);
        if (!c.buildLimitAdd || !c.target.matches(model, traits)) continue;
        bonus += c.buildLimitAdd;
    }
    return bonus;
}

CombatMods qcRefCombat(const Catalog& cat, const CardSession& s, House attacker, House defender, const CombatContext& ctx) {
    CombatMods out;
    const size_t houses = s.matchConfig().houses;
    const auto attackerTraits = productTraits(ctx.attackerCategory, ctx.attackerTags);
    const auto defenderTraits = productTraits(ctx.defenderCategory, ctx.defenderTags);
    if (attacker < houses) {
        for (const auto& g : s.view(attacker).grants) {
            const auto& c = cat.at(g.card);
            if (c.damageDealtBP == 10000) continue;
            if (!c.source.matches(ctx.attackerModel, attackerTraits)) continue;
            if (!c.target.matches(ctx.defenderModel, defenderTraits)) continue;
            out.damageBP = int(std::int64_t(out.damageBP) * c.damageDealtBP / 10000);
        }
    }
    if (defender < houses) {
        for (const auto& g : s.view(defender).grants) {
            const auto& c = cat.at(g.card);
            if (c.damageTakenBP == 10000) continue;
            if (!c.source.matches(ctx.attackerModel, attackerTraits)) continue;
            if (!c.target.matches(ctx.defenderModel, defenderTraits)) continue;
            out.damageTakenBP = int(std::int64_t(out.damageTakenBP) * c.damageTakenBP / 10000);
        }
    }
    return out;
}

Stats qcRefDataQuery(const Catalog& cat, const HouseState& p, Category category, const Id& model, const ProductTags& tags) {
    Stats s;
    int64_t priceBP = 10000, timeBP = 10000, powerBP = 10000;
    int healthAdd = 0, fireAdd = 0, speedAdd = 0;
    auto mul = [](int64_t& acc, int factorBP) { acc = acc * factorBP / 10000; };
    const auto traits = productTraits(category, tags);
    for (const auto& g : p.grants) {
        const auto& c = cat.at(g.card);
        bool replaced = false;
        for (const auto& g2 : p.grants) {
            const auto& o = cat.at(g2.card);
            if (std::find(o.replaces.begin(), o.replaces.end(), c.id) != o.replaces.end()) { replaced = true; break; }
        }
        if (replaced) continue;
        if (!c.target.matches(model, traits)) continue;
        mul(priceBP, c.priceBP);
        mul(timeBP, c.buildTimeBP);
        mul(powerBP, c.powerDrainBP);
        healthAdd += c.healthBP - 10000;
        fireAdd += c.firepowerBP - 10000;
        speedAdd += c.speedBP - 10000;
    }
    priceBP = std::max<int64_t>(priceBP, 4000);
    timeBP = std::max<int64_t>(timeBP, 1);
    s.priceBP = int(priceBP);
    s.buildTimeBP = int(timeBP);
    s.powerDrainBP = int(std::max<int64_t>(powerBP, 0));
    s.healthBP = int(std::max<int64_t>(1000, 10000 + healthAdd));
    s.firepowerBP = int(std::max<int64_t>(1000, 10000 + fireAdd));
    s.speedBP = int(std::max<int64_t>(1000, 10000 + speedAdd));
    return s;
}

void queryCacheEquivalence() {
    std::string dataIni;
    const auto addData = [&](const std::string& id, const std::string& body) {
        dataIni += "[" + id + "]\nName=" + id + "\nRarity=Common\nPool=Universal\nEffect=Data\n" + body + "\n";
    };
    addData("HX_QC_D01", "TargetModels=MTNK\nPriceBP=9000\nHealthBP=11000\nReloadBP=9000");
    addData("HX_QC_D02", "TargetTags=vehicle\nSpeedBP=11000\nRangeAdd=1\nDamageDealtBP=11000");
    addData("HX_QC_D03", "TargetTags=infantry\nBuildLimitAdd=1\nDamageTakenBP=9000\nFirepowerBP=10500");
    addData("HX_QC_D04", "Replaces=HX_QC_D01\nTargetModels=MTNK\nPriceBP=8000\nBuildTimeBP=8500");
    addData("HX_QC_D05", "Replaces=HX_QC_D04\nTargetModels=MTNK\nPriceBP=7500\nRangeAdd=2");
    addData("HX_QC_D06", "TargetModels=MTNK\nBuildLimitAdd=2\nReloadBP=8000");
    addData("HX_QC_D07", "TargetTags=vehicle\nPriceBP=7000\nSpeedBP=12000");
    addData("HX_QC_D08", "TargetModels=GGI,E1\nHealthBP=11500\nDamageTakenBP=9500");

    Match m;
    m.houses = 2;
    m.seed = 4242;
    m.testMode = true;
    m.aiMask = 0;

    auto checkWeaponsCombat = [&](CardSession& s, const Catalog& cat) {
        const std::vector<std::vector<Id>> traitSets{{}, {"vehicle"}, {"vehicle", "harvester"}, {"infantry"}, {"vehicle", "infantry"}};
        for (const Id& model : {Id("MTNK"), Id("E1"), Id("GGI")}) {
            for (const auto& traits : traitSets) {
                for (House h = 0; h < 2; ++h) {
                    const auto ref = qcRefWeapon(cat, s.view(h), model, traits);
                    qcSameWeapon(s.weapon(h, model, traits), ref);
                    qcSameWeapon(s.weapon(h, model, traits), ref);
                    CHECK(s.buildLimitBonus(h, model, traits) == qcRefLimit(cat, s.view(h), model, traits));
                    CHECK(s.buildLimitBonus(h, model, traits) == qcRefLimit(cat, s.view(h), model, traits));
                }
            }
        }
        for (House a = 0; a < 3; ++a) for (House d = 0; d < 3; ++d) {
            CombatContext ctx;
            ctx.attackerCategory = Category::Vehicle;
            ctx.defenderCategory = Category::Vehicle;
            ctx.attackerModel = "MTNK";
            ctx.defenderModel = "E1";
            ctx.attackerTags.traits = {"vehicle"};
            ctx.defenderTags.traits = {"vehicle"};
            const auto ref = qcRefCombat(cat, s, a, d, ctx);
            CHECK(s.combat(a, d, ctx).totalBP() == ref.totalBP());
            CHECK(s.combat(a, d, ctx).totalBP() == ref.totalBP());
            const auto viaTraits = s.combatTraits(a, d, ctx.attackerModel, ctx.defenderModel,
                productTraits(ctx.attackerCategory, ctx.attackerTags),
                productTraits(ctx.defenderCategory, ctx.defenderTags));
            CHECK(viaTraits.totalBP() == ref.totalBP());
            CHECK(viaTraits.damageBP == ref.damageBP && viaTraits.damageTakenBP == ref.damageTakenBP);
        }
        CHECK(s.weapon(99, "MTNK").reloadBP == 10000 && s.weapon(99, "MTNK").rangeAdd == 0);
        CHECK(s.buildLimitBonus(99, "MTNK") == 0);
        bool threw = false;
        try { (void)s.query(99, Category::Vehicle); } catch (const std::out_of_range&) { threw = true; }
        CHECK(threw);
    };

    { // Pure Data cards: independent formula reference across supersession chain and repeated memo hits.
        Catalog cat = parse(dataIni);
        CardSession s(cat, m);
        std::vector<Facts> facts(2);
        for (auto& f : facts) f.balance = 100000;
        checkWeaponsCombat(s, cat);
        const std::vector<Id> order = {"HX_QC_D01","HX_QC_D04","HX_QC_D05","HX_QC_D02","HX_QC_D07","HX_QC_D03","HX_QC_D06","HX_QC_D08"};
        for (const auto& id : order) {
            qcGrantOne(s, facts, 0, id, Rarity::Common);
            for (const Category catg : {Category::Vehicle, Category::Infantry}) {
                for (const Id& model : {Id("MTNK"), Id("E1"), Id("GGI")}) {
                    ProductTags tags;
                    if (catg == Category::Vehicle) tags.traits = {"vehicle"};
                    else tags.traits = {"infantry"};
                    const auto ref = qcRefDataQuery(cat, s.view(0), catg, model, tags);
                    qcSameStats(s.query(0, catg, model, nullptr, tags), ref);
                    qcSameStats(s.query(0, catg, model, nullptr, tags), ref);
                }
            }
        }
        qcGrantOne(s, facts, 1, "HX_QC_D01", Rarity::Common);
        qcGrantOne(s, facts, 1, "HX_QC_D04", Rarity::Common);
        qcGrantOne(s, facts, 1, "HX_QC_D05", Rarity::Common);
        for (const auto& model : {Id("MTNK"), Id("E1")}) {
            ProductTags tags; tags.traits = {"vehicle"};
            const auto ref = qcRefDataQuery(cat, s.view(1), Category::Vehicle, model, tags);
            qcSameStats(s.query(1, Category::Vehicle, model, nullptr, tags), ref);
            qcSameStats(s.query(1, Category::Vehicle, model, nullptr, tags), ref);
        }
    }

    { // Mixed real + Data catalog: warm memo vs fresh cold restore on every state, plus restore failure and frame/Debt changes.
        const std::string realSections =
            qcStripPrereq(section("HX_U_STR_01")) + qcStripPrereq(section("HX_U_GAM_11")) +
            qcStripPrereq(section("HX_U_UNI_11")) + qcStripPrereq(section("HX_U_STR_13")) + "Prereq=HX_U_UNI_11\n";
        Catalog cat = parse(dataIni + realSections);
        CardSession s(cat, m);
        std::vector<Facts> facts(2);
        for (auto& f : facts) f.balance = 100000;

        struct QCase { Category c; Id model; bool hasRun; ProductionRun run; ProductTags tags; };
        const std::vector<QCase> cases = {
            {Category::Vehicle, "MTNK", false, {}, {}},
            {Category::Vehicle, "MTNK", true, {"MTNK", 2, 3}, {}},
            {Category::Vehicle, "MTNK", true, {"MTNK", 1, 1}, {}},
            {Category::Vehicle, "MTNK", false, {}, []{ ProductTags t; t.traits={"vehicle"}; return t; }()},
            {Category::Vehicle, "MTNK", false, {}, []{ ProductTags t; t.ace=true; t.epic=true; t.traits={"harvester","vehicle"}; t.factories=3; t.multipleBP=8000; return t; }()},
            {Category::Infantry, "GGI", false, {}, {}},
            {Category::Infantry, "E1", true, {"E1", 3, 2}, {}},
            {Category::Building, "GAREFN", false, {}, {}},
            {Category::Building, "GAREFN", false, {}, []{ ProductTags t; t.traits={"building"}; return t; }()},
            {Category::Vehicle, "", false, {}, {}},
        };
        const auto checkAll = [&]() {
            const std::string saved = s.save();
            for (const auto& qc : cases) {
                CardSession cold(cat, m);
                CHECK(cold.restore(saved));
                const auto expected = cold.query(0, qc.c, qc.model, qc.hasRun ? &qc.run : nullptr, qc.tags);
                qcSameStats(s.query(0, qc.c, qc.model, qc.hasRun ? &qc.run : nullptr, qc.tags), expected);
                qcSameStats(s.query(0, qc.c, qc.model, qc.hasRun ? &qc.run : nullptr, qc.tags), expected);
                qcSameStats(s.query(0, qc.c, qc.model, qc.hasRun ? &qc.run : nullptr, qc.tags), expected);
            }
            for (House h = 0; h < 2; ++h) {
                CardSession cold(cat, m);
                CHECK(cold.restore(saved));
                const auto we = cold.weapon(h, "MTNK", {"vehicle"});
                const auto w1 = s.weapon(h, "MTNK", {"vehicle"});
                const auto w2 = s.weapon(h, "MTNK", {"vehicle"});
                qcSameWeapon(w1, we);
                qcSameWeapon(w2, we);
                CardSession coldQ(cat, m);
                CHECK(coldQ.restore(saved));
                const auto qe = coldQ.query(h, Category::Vehicle, "MTNK");
                qcSameStats(s.query(h, Category::Vehicle, "MTNK"), qe);
                qcSameStats(s.query(h, Category::Vehicle, "MTNK"), qe);
            }
            checkWeaponsCombat(s, cat);
        };

        checkAll();
        qcGrantOne(s, facts, 0, "HX_QC_D01", Rarity::Common); checkAll();
        qcGrantOne(s, facts, 0, "HX_QC_D04", Rarity::Common); checkAll();
        qcGrantOne(s, facts, 0, "HX_QC_D05", Rarity::Common); checkAll();
        qcGrantOne(s, facts, 0, "HX_U_UNI_11", cat.at("HX_U_UNI_11").rarity); checkAll();
        qcGrantOne(s, facts, 0, "HX_U_STR_13", cat.at("HX_U_STR_13").rarity); checkAll();
        qcGrantOne(s, facts, 0, "HX_U_STR_01", Rarity::Prismatic); checkAll();
        qcGrantOne(s, facts, 0, "HX_U_GAM_11", Rarity::Rare); checkAll();
        qcGrantOne(s, facts, 1, "HX_QC_D01", Rarity::Common); checkAll();
        qcGrantOne(s, facts, 1, "HX_QC_D04", Rarity::Common); checkAll();
        qcGrantOne(s, facts, 0, "HX_QC_D07", Rarity::Common); checkAll();

        const std::string goodSave = s.save();
        s.step(facts);
        checkAll();
        const Stats keepStats = s.query(0, Category::Vehicle, "MTNK");
        const WeaponStats keepWeapon = s.weapon(0, "MTNK");
        (void)keepStats; (void)keepWeapon;

        const Stats beforeBadRestore = s.query(0, Category::Vehicle, "MTNK");
        const WeaponStats beforeBadWeapon = s.weapon(0, "MTNK");
        CHECK(!s.restore(goodSave.substr(0, goodSave.size() - 2) + "xx"));
        qcSameStats(s.query(0, Category::Vehicle, "MTNK"), beforeBadRestore);
        qcSameWeapon(s.weapon(0, "MTNK"), beforeBadWeapon);
        checkAll();
        CHECK(s.restore(goodSave));
        checkAll();

        // Bonds frame timing and Debt expiry change session fields without changing grants.
        for (int chunk = 0; chunk < 12; ++chunk) {
            for (int k = 0; k < 40; ++k) s.step(facts);
            checkAll();
        }
    }
}

void effects() {
    { // 海克斯大师：立即获得两张随机未持有普通卡
        Game g({},subset({"HX_U_DRF_01","HX_U_ECO_04","HX_U_UNI_06","HX_U_ECO_03","HX_U_STR_15"}));
        initPick(g,"HX_U_DRF_01");
        CHECK(g.state().rerolls==7 && g.state().intuitionGranted==5);
        g.act(Operation::Buy,1); g.open(); g.pick("HX_U_ECO_04");
        g.until(g.state().buyAfter); g.act(Operation::Buy,2); consumeTactic(g);
        g.until(g.state().buyAfter); g.act(Operation::Buy,3); g.open();
        CHECK(g.has("HX_U_STR_15"));
        g.pick("HX_U_STR_15");
        CHECK(g.state().rerolls==7 && g.state().intuitionGranted==5);
        CHECK(g.state().grants.size()==5);
        auto hasCard=[&](const Id& id){return std::any_of(g.state().grants.begin(),g.state().grants.end(),[&](const Grant& x){return x.card==id;});};
        CHECK(hasCard("HX_U_DRF_01") && hasCard("HX_U_ECO_04") && hasCard("HX_U_STR_15"));
        CHECK(hasCard("HX_U_UNI_06") && hasCard("HX_U_ECO_03"));
        CHECK(g.session.query(0,Category::Vehicle).priceBP==8500);
        CHECK(g.session.query(0,Category::Infantry).priceBP==8000);
        CHECK(g.session.query(0,Category::Infantry).healthBP==11000);
    }
    Game heavy({},subset({"HX_U_ECO_04","HX_U_ARM_11"}));
    initPick(heavy,"HX_U_ECO_04");
    reliefToken(heavy);
    heavy.open();
    heavy.pick("HX_U_ARM_11");
    CHECK(heavy.session.query(0,Category::Vehicle).speedBP==9000);
    CHECK(heavy.session.query(0,Category::Vehicle).healthBP==13000);
    Game g({},subset({"HX_U_ECO_02","HX_U_STR_01"}));
    initPick(g,"HX_U_ECO_02");
    auto start=g.session.frame();
    g.until(start+149);
    CHECK(g.step().cashDelta[0]==100);
    buyTier(g,3);
    g.open();
    g.pick("HX_U_STR_01");
    CHECK(g.facts[0].balance==106300);
    const auto due=g.session.frame()+9000;
    g.until(due-1);
    CHECK(g.session.query(0,Category::Vehicle).price(1000)==1000);
    g.step();
    CHECK(g.session.query(0,Category::Vehicle).price(1000)==1300);
    CHECK(g.session.query(0,Category::Vehicle).priceBP==13000);
    CHECK(catalog.at("HX_U_STR_01").base.v3==3000);
    {
        const auto* b=hex::runtime::binding(Effect::Bonds);
        CHECK(b && hex::runtime::describe(*b,catalog.at("HX_U_STR_01").base)==
              "立即获得 $45000。10 分钟后生产与建造的价格上涨 30%，持续至本局结束。");
    }
    g.act(Operation::Buy,1,Result::Used);
    Game e({},subset({"HX_U_UNI_06","HX_U_UNI_11","HX_U_STR_13"}));
    initPick(e,"HX_U_UNI_06");
    CHECK(e.session.query(0,Category::Infantry).healthBP==11000);
    reliefToken(e);
    e.open();
    e.pick("HX_U_UNI_11");
    e.facts[0].losses.push_back({false,800,600,2,3});
    CHECK(e.step().repairs.at(0).amount==160);
    buyTier(e,3);
    e.open();
    e.pick("HX_U_STR_13");
    e.facts[0].losses.push_back({false,800,600,2,3});
    auto evolved=e.step();
    CHECK(evolved.cues.size()==1 && evolved.cues[0].effect==Effect::Immortal &&
          evolved.cues[0].value==300 && evolved.repairs.at(0).evolved);
    CHECK(evolved.repairs.size()==1 && evolved.repairs[0].amount==200 && evolved.cashDelta[0]==300);
    Game blood({},subset({"HX_U_UNI_08","HX_U_GAM_11"}));
    initPick(blood,"HX_U_UNI_08");
    reliefToken(blood);
    blood.open();
    blood.pick("HX_U_GAM_11");
    for (int i=0;i<6;++i) {
        blood.facts[0].losses.push_back({true});
        auto cue=blood.step().cues;
        CHECK(cue.size()==1 && cue[0].effect==Effect::Debt && cue[0].value==std::min(5,i+1));
    }
    CHECK(blood.session.query(0,Category::Vehicle).firepowerBP==12500);
    auto first=blood.state().debtExpiry.front();
    blood.until(first);
    CHECK(blood.session.query(0,Category::Vehicle).firepowerBP==12000);
    blood.until(first+4);
    CHECK(blood.session.query(0,Category::Vehicle).firepowerBP==10000);
    queryCacheEquivalence();
}
void general() {
    { // 矿石提价
        Game g({},subset({"HX_U_ECO_01"}));
        initPick(g,"HX_U_ECO_01");
        CHECK(g.session.query(0,Category::Vehicle).orePriceBP==14000);
    }
    { // 轻装征召
        Game g({},subset({"HX_U_ECO_03"}));
        initPick(g,"HX_U_ECO_03");
        auto s=g.session.query(0,Category::Infantry);
        CHECK(s.priceBP==8000 && s.buildTimeBP==10000);
    }
    { // 生产设施速建
        Game g({},subset({"HX_U_PRO_03"}));
        initPick(g,"HX_U_PRO_03");
        CHECK(g.session.query(0,Category::Production).buildTimeBP==8000);
        CHECK(g.session.query(0,Category::Vehicle).buildTimeBP==10000);
    }
    { // 流水线节拍
        Game g({},subset({"HX_U_PRO_01"}));
        initPick(g,"HX_U_PRO_01");
        g.facts[0].streakType="GI"; g.facts[0].streak=2; g.step();
        CHECK(g.session.query(0,Category::Production).buildTimeBP==10000);
        g.facts[0].streak=3; g.step();
        CHECK(g.session.query(0,Category::Infantry,"GI").buildTimeBP==8000);
        CHECK(g.session.query(0,Category::Infantry,"DOG").buildTimeBP==10000);
        CHECK(g.session.query(0,Category::Production,"GI").buildTimeBP==10000);
    }
    { // 流水线量产
        Game g({},subset({"HX_U_ECO_12"}));
        initPick(g,"HX_U_ECO_12");
        g.facts[0].streakType="MTNK"; g.facts[0].streak=3; g.step();
        CHECK(g.session.query(0,Category::Vehicle,"MTNK").priceBP==7500);
        CHECK(g.session.query(0,Category::Vehicle,"CMIN").priceBP==10000);
    }
    { // 战机加固
        Game g({},subset({"HX_U_UNI_07"}));
        initPick(g,"HX_U_UNI_07");
        CHECK(g.session.query(0,Category::Aircraft).healthBP==15000);
    }
    { // 加固结构
        Game g({},subset({"HX_U_UNI_03"}));
        initPick(g,"HX_U_UNI_03");
        CHECK(g.session.query(0,Category::Building).healthBP==15000);
        CHECK(g.session.query(0,Category::Vehicle).healthBP==10000);
    }
    { // 后勤引擎
        Game g({},subset({"HX_U_UNI_05"}));
        initPick(g,"HX_U_UNI_05");
        CHECK(g.session.query(0,Category::Harvester).speedFlat==1);
        CHECK(g.session.query(0,Category::Amphibious).speedBP==12500);
    }
    { // 工事速成 + 要塞化（要塞化需先持有工事速成）
        Game g({},subset({"HX_U_PRO_02","HX_U_UNI_04"}));
        initPick(g,"HX_U_PRO_02");
        CHECK(g.session.query(0,Category::Defense).buildTimeBP==8000);
        g.act(Operation::Buy,1);
        g.open();
        g.pick("HX_U_UNI_04");
        auto d=g.session.query(0,Category::Defense);
        CHECK(d.firepowerBP==12000 && d.healthBP==12000);
    }
    { // 节能改造
        Game g({},subset({"HX_U_UNI_09"}));
        initPick(g,"HX_U_UNI_09");
        CHECK(g.session.query(0,Category::Building).powerDrainBP==7500);
        CHECK(g.session.query(0,Category::Defense).powerDrainBP==7500);
        CHECK(g.session.query(0,Category::Vehicle).powerDrainBP==10000);
    }
    { // 超武预研
        Game g({},subset({"HX_U_TEC_02"}));
        initPick(g,"HX_U_TEC_02");
        auto s=g.session.query(0,Category::Superweapon);
        CHECK(s.buildTimeBP==7500 && s.t2SupportSW && !s.t2OffensiveSW);
    }
    { // 全面提价
        Game g({},subset({"HX_U_ECO_01","HX_U_ECO_10"}));
        initPick(g,"HX_U_ECO_01");
        reliefToken(g);
        g.open();
        g.pick("HX_U_ECO_10");
        CHECK(g.session.query(0,Category::Vehicle).incomeBP==12000);
        g.facts[0].income=1000;
        g.facts[0].unloads={{1000,true,42}};
        CHECK(g.step().cashDelta[0]==680);
        g.facts[0].income=0;
        CHECK(g.step().cashDelta[0]==0);
        CHECK(g.session.query(0,Category::Vehicle).orePriceBP==14000);
    }
    { // 精锐征召
        Game g({},subset({"HX_U_INF_10"}));
        rarePick(g,"HX_U_INF_10");
        auto s=g.session.query(0,Category::Infantry);
        CHECK(s.buildTimeBP==7000 && s.veteranInfantry && s.priceBP==10000);
    }
    { // 医疗协议
        Game g({},subset({"HX_U_UNI_10"}));
        rarePick(g,"HX_U_UNI_10");
        CHECK(g.session.query(0,Category::Infantry).infantryRegen);
        CHECK(!g.session.query(0,Category::Vehicle).infantryRegen);
    }
    { // 纳米回流
        Game g({},subset({"HX_U_UNI_12"}));
        rarePick(g,"HX_U_UNI_12");
        CHECK(g.session.query(0,Category::Vehicle).vehicleNanoRepair);
    }
    { // 制空权
        Game g({},subset({"HX_U_UNI_07","HX_U_AIR_10"}));
        initPick(g,"HX_U_UNI_07");
        reliefToken(g);
        g.open();
        g.pick("HX_U_AIR_10");
        auto s=g.session.query(0,Category::Aircraft);
        CHECK(s.priceBP==8000 && s.buildTimeBP==8000 && s.visionBonus==2 && s.healthBP==15000);
        ProductTags t; t.flying=true;
        auto air=g.session.query(0,Category::Vehicle,"SHAD",nullptr,t);
        CHECK(air.priceBP==8000 && air.buildTimeBP==8000 && air.visionBonus==2 && air.healthBP==10000);
    }
    { // 指挥加速
        Game g({},subset({"HX_U_PRO_10"}));
        rarePick(g,"HX_U_PRO_10");
        auto s=g.session.query(0,Category::Vehicle);
        CHECK(s.cooldownBP==6000 && s.superCooldownBP==10000);
    }
    { // 超武预备
        Game g({},subset({"HX_U_TEC_10"}));
        rarePick(g,"HX_U_TEC_10");
        auto s=g.session.query(0,Category::Superweapon);
        CHECK(s.powerDrainBP==5000 && s.t2OffensiveSW);
    }
    { // 快速部署
        Game g({},subset({"HX_U_TAC_10"}));
        rarePick(g,"HX_U_TAC_10");
        auto s=g.session.query(0,Category::Vehicle);
        CHECK(s.rapidDeployBP==4000 && s.rapidDeployFrames==450);
    }
    { // 战利品
        Game g({},subset({"HX_U_ECO_05"}));
        initPick(g,"HX_U_ECO_05");
        g.facts[0].kills.push_back({false,1000,false,false,{}});
        CHECK(g.step().cashDelta[0]==100);
        g.facts[0].kills.push_back({true,1000,false,false,{}});
        CHECK(g.step().cashDelta[0]==50);
    }
    { // 空投补给箱
        Game g({},subset({"HX_U_ECO_02","HX_U_ECO_11"}));
        initPick(g,"HX_U_ECO_02");
        reliefToken(g);
        g.open();
        g.pick("HX_U_ECO_11");
        auto due=g.state().crateNext;
        g.until(due-1);
        auto r=g.step();
        bool found=false;
        for (const auto& e:r.events)
            if (e.kind=="Crate") { found=true; CHECK(e.value==2000 && e.count>=1 && e.count<=3); }
        CHECK(found && g.state().crateNext==due+2400);
    }
    { // 前线补给
        Game g({},subset({"HX_U_ECO_02","HX_U_PRO_11"}));
        initPick(g,"HX_U_ECO_02");
        reliefToken(g);
        g.open();
        g.pick("HX_U_PRO_11");
        auto due=g.state().supplyNext;
        g.until(due-1);
        auto r=g.step();
        bool found=false;
        for (const auto& e:r.events) if (e.kind=="UnitCrate") found=true;
        CHECK(found);
    }
    { // 缴获基地车
        Game g({},subset({"HX_U_INT_01","HX_U_SPC_10"}));
        initPick(g,"HX_U_INT_01");
        reliefToken(g);
        g.open();
        auto r=g.pick("HX_U_SPC_10");
        bool found=false;
        for (const auto& e:r.events) if (e.kind=="MCV" && e.count>=1 && e.count<=3) found=true;
        CHECK(found);
    }
    { // 超武加速
        Game g({},subset({"HX_U_TEC_02","HX_U_STR_06"}));
        initPick(g,"HX_U_TEC_02");
        buyTier(g,3);
        g.open();
        auto r=g.pick("HX_U_STR_06");
        bool found=false;
        for (const auto& e:r.events) if (e.kind=="CooldownScale" && e.value==6000) found=true;
        CHECK(found);
        auto s=g.session.query(0,Category::Superweapon);
        CHECK(s.superCooldownBP==6000 && s.healthBP==12500 && s.buildTimeBP==7500);
    }
    { // 双倍矿脉
        Game g({},subset({"HX_U_STR_05"}));
        prismaticPick(g,"HX_U_STR_05");
        g.facts[0].unloads.push_back({1000,true});
        CHECK(g.step().cashDelta[0]==0);
        g.facts[0].unloads.push_back({1000,true});
        CHECK(g.step().cashDelta[0]==0);
        g.facts[0].unloads.push_back({1000,true});
        CHECK(g.step().cashDelta[0]==1000);
        g.facts[0].unloads.push_back({1000,false});
        CHECK(g.step().cashDelta[0]==0);
    }
    { // 全民动员
        Game g({},subset({"HX_U_STR_02"}));
        prismaticPick(g,"HX_U_STR_02");
        ProductTags soldier;
        soldier.nonCombat=!runtime::combatInfantry("E1",true,false);
        auto i=g.session.query(0,Category::Infantry,"E1",nullptr,soldier);
        CHECK(!runtime::combatInfantry("AMEDIC",true,false) && !runtime::combatInfantry("CIV1",false,false));
        CHECK(!runtime::combatInfantry("ENGINEER",true,true));
        soldier.ace=true;
        CHECK(g.session.query(0,Category::Infantry,"TANY",nullptr,soldier).priceBP==10000);
        CHECK(i.priceBP==5000 && i.buildTimeBP==5000);
        CHECK(g.session.query(0,Category::Vehicle).priceBP==11500);
        ProductTags t; t.logistics=true;
        CHECK(g.session.query(0,Category::Vehicle,"UMIN",nullptr,t).priceBP==10000);
        t.nonCombat=true;
        CHECK(g.session.query(0,Category::Infantry,"ENGINEER",nullptr,t).buildTimeBP==10000);
        CHECK(g.session.query(0,Category::MCV).priceBP==10000);
        CHECK(g.session.query(0,Category::Harvester).priceBP==10000);
    }
    { // 钢铁洪流
        Game g({},subset({"HX_U_ARM_11","HX_U_STR_03"}));
        clearInitial(g);
        reliefToken(g);
        g.open();
        g.pick("HX_U_ARM_11");
        buyTier(g,3);
        g.open();
        g.pick("HX_U_STR_03");
        auto s=g.session.query(0,Category::Vehicle);
        CHECK(s.priceBP==5000 && s.buildTimeBP==5000 && s.productionLimitOne);
    }
    { // 死亡行军
        Game g({},subset({"HX_U_ARM_10","HX_U_STR_07"}));
        clearInitial(g);
        reliefToken(g);
        g.open();
        g.pick("HX_U_ARM_10");
        buyTier(g,3);
        g.open();
        g.pick("HX_U_STR_07");
        CHECK(g.session.query(0,Category::Vehicle).healthBP==9000); // Blitz only
        g.facts[0].losses.push_back({false,800,600,2,3});
        auto r=g.step();
        CHECK(r.cues.size()==1 && r.cues[0].effect==Effect::DeathMarch && r.cues[0].value==0);
        CHECK(r.events.size()==1 && r.events[0].kind=="Explode" && r.events[0].value==400 &&
              r.events[0].radius==1500 && r.events[0].x==2 && g.step().events.empty());
        CHECK(runtime::marchRange(r.events[0],3,4) && !runtime::marchRange(r.events[0],4,3));
        CHECK(runtime::marchTarget(false,false,true,false,false));
        CHECK(runtime::marchTarget(false,false,false,true,false));
        CHECK(!runtime::marchTarget(false,true,false,true,false));
        CHECK(!runtime::marchTarget(true,false,false,true,false));
        CHECK(!runtime::marchTarget(false,false,true,false,true));
        Loss infantry{false,600,500,3,4};
        infantry.infantry=true;
        g.facts[0].losses.push_back(infantry);
        auto death=g.step();
        CHECK(death.cues.empty() && death.repairs.empty() && death.cashDelta[0]==0);
        Loss environmental{false,600,0,3,4};
        environmental.marchOnly=true;
        g.facts[0].losses.push_back(environmental);
        auto delayed=g.step();
        CHECK(delayed.events.size()==1 && delayed.events[0].kind=="Explode" && delayed.events[0].value==300 &&
              g.step().events.empty());
    }
    { // 制空霸权
        Game g({},subset({"HX_U_UNI_07","HX_U_AIR_10","HX_U_STR_19"}));
        initPick(g,"HX_U_UNI_07");
        reliefToken(g);
        g.open();
        g.pick("HX_U_AIR_10");
        buyTier(g,3);
        g.open();
        g.pick("HX_U_STR_19");
        auto s=g.session.query(0,Category::Aircraft);
        CHECK(s.priceBP==6000 && s.buildTimeBP==6000);
        std::vector<Frame> respawnFrames;
        for (int i=0;i<300;++i) {
            g.facts[0].losses.push_back({false,500,500,0,0,true,true});
            auto r=g.step();
            for (const auto& e:r.events) if (e.kind=="RespawnFighter") respawnFrames.push_back(g.session.frame());
        }
        CHECK(respawnFrames.size()>=2 && respawnFrames.back()-respawnFrames.front()<900);
    }
    { // 批次生产
        Game g({},subset({"HX_U_ECO_12","HX_U_STR_08"}));
        initPick(g,"HX_U_ECO_12");
        buyTier(g,3);
        g.open();
        g.pick("HX_U_STR_08");
        g.facts[0].streakType="MTNK"; g.facts[0].streak=3; g.facts[0].batchReady=true; g.step();
        auto s=g.session.query(0,Category::Vehicle,"MTNK");
        CHECK(s.priceBP==7500 && s.buildTimeBP==5000);
    }
    {
        CHECK(ui::nextBeat(0)=="08:00" && ui::nextBeat(7199)=="00:01");
        CHECK(ui::nextBeat(7200)=="06:00" && ui::nextBeat(12600)=="06:00");
        CHECK(ui::nextBeat(18000)=="05:00" && ui::nextBeat(22500)=="05:00");
        CHECK(ui::nextBeat(27000).empty() && ui::countdown(TechHoldFrames)=="05:00");
        HouseState p;
        CHECK(ui::nextTech(p)==0);
        p.since={-1,45,30};
        CHECK(ui::nextTech(p)==2);
        p.used=1u<<unsigned(Source::N3);
        CHECK(ui::nextTech(p)==1);
        p.used|=(1u<<unsigned(Source::N1))|(1u<<unsigned(Source::N2));
        CHECK(ui::nextTech(p)==-1);
    }
    { // 战争巨兽
        Game g({},subset({"HX_U_PRO_04","HX_U_STR_14"}));
        initPick(g,"HX_U_PRO_04");
        buyTier(g,3);
        g.open();
        g.pick("HX_U_STR_14");
        auto s=g.session.query(0,Category::Epic);
        CHECK(s.priceBP==8500 && s.buildLimitBonus==1 && s.heroEpicMultiFactory);
        ProductTags t; t.epic=true; t.multipleBP=8500;
        CHECK(g.session.query(0,Category::Vehicle,"CNTR",nullptr,t).buildTimeBP==10000);
        t.factories=3;
        const auto epic=g.session.query(0,Category::Vehicle,"CNTR",nullptr,t);
        CHECK(epic.priceBP==8500 && epic.buildTimeBP==7225 && epic.buildLimitBonus==1);
        t.epic=false; t.ace=true;
        const auto hero=g.session.query(0,Category::Infantry,"TANY",nullptr,t);
        CHECK(hero.buildTimeBP==7225 && hero.buildLimitBonus==1 && hero.priceBP==10000);
        CHECK(g.session.query(0,Category::Hero).buildLimitBonus==1);
        CHECK(g.session.query(0,Category::Infantry,"E1").buildLimitBonus==0);
        CHECK(g.session.query(0,Category::Vehicle,"MWF").buildLimitBonus==0);

        ProductTags gotter; gotter.epic=true; gotter.multipleBP=8500; gotter.factories=2;
        const auto g2=g.session.query(0,Category::Vehicle,"GOTTER",nullptr,gotter);
        CHECK(g2.heroEpicMultiFactory && g2.buildTimeBP==8500);
        gotter.factories=3;
        CHECK(g.session.query(0,Category::Vehicle,"GOTTER",nullptr,gotter).buildTimeBP==7225);
        gotter.multipleBP=10000;
        CHECK(g.session.query(0,Category::Vehicle,"GOTTER",nullptr,gotter).buildTimeBP==10000);
    }
    { // Native multi-factory formula and allowIfInProduction cap re-checks
        CHECK(runtime::multiFactorySpeedBP(2,8500,false)==10000);
        CHECK(runtime::multiFactorySpeedBP(1,8500,true)==10000);
        CHECK(runtime::multiFactorySpeedBP(4,10000,true)==10000);
        CHECK(runtime::multiFactorySpeedBP(4,11000,true)==10000);
        CHECK(runtime::multiFactorySpeedBP(2,8500,true)==8500);
        CHECK(runtime::multiFactorySpeedBP(3,8500,true)==7225);
        CHECK(runtime::multiFactorySpeedBP(4,8500,true)==6141);
        CHECK(runtime::scaledFixedBudget(1200,10000)==1200);
        CHECK(runtime::scaledFixedBudget(1200,8500)==1020);
        CHECK(runtime::scaledFixedBudget(2700,8500)==2295);
        const int scaled=runtime::scaledFixedBudget(2700,runtime::multiFactorySpeedBP(3,8500,true));
        int budgetSum=0;
        for(int s=0;s<54;++s) budgetSum+=runtime::fixedStepTimer(scaled,s);
        CHECK(scaled>0 && budgetSum==scaled);
        CHECK(runtime::aceMultiFactoryEpic("GOTTER") && runtime::aceMultiFactoryEpic("HEPH"));
        CHECK(runtime::aceMultiFactoryEpic("HXSMAMM") && runtime::aceMultiFactoryEpic("HXPERUN"));
        CHECK(runtime::aceMultiFactoryEpic("HXDHANDL") && runtime::aceMultiFactoryEpic("HXDHANDR"));
        CHECK(!runtime::aceMultiFactoryEpic("MWF") && !runtime::aceMultiFactoryEpic("HXCBRIS"));

        // Cap=1 with one unit already in a factory: sidebar/queue clicks stay blocked,
        // native re-evaluation (FindFactory, allowIfInProduction=true) keeps order alive.
        CHECK(runtime::licenseLimitAdmission(0,1,1,false,false)==-1);
        CHECK(runtime::licenseLimitAdmission(0,1,1,true,false)==-1);
        CHECK(runtime::licenseLimitAdmission(0,1,1,true,true)==1);
        CHECK(runtime::licenseLimitAdmission(1,0,1,false,false)==-1);
        CHECK(runtime::licenseLimitAdmission(1,0,1,true,false)==-1);
        CHECK(runtime::licenseLimitAdmission(0,1,2,false,false)==1);
        CHECK(runtime::licenseLimitAdmission(1,1,2,false,false)==-1);
        CHECK(runtime::licenseLimitAdmission(1,1,2,true,true)==1);
        CHECK(runtime::licenseLimitAdmission(0,0,INT_MAX,false,false)==1);
        CHECK(runtime::licenseLimitAdmission(5,5,INT_MAX,false,false)==1);
    }
    { // T4 试产
        Game g({},subset({"HX_U_STR_11"}));
        clearInitial(g);
        g.facts[0].t4Options={"U_T4_A","U_T4_B"};
        buyTier(g,3);
        g.open();
        const auto slot=unsigned(std::find(g.state().offer.choices.begin(),g.state().offer.choices.end(),"HX_U_STR_11")-g.state().offer.choices.begin());
        g.command(Operation::Pick,slot,{},Result::Invalid);
        g.command(Operation::Pick,slot,{"FOREIGN"},Result::Invalid);
        const auto defs=subset({"HX_U_STR_11"});
        auto v=ui::present(g.session,defs,0,0,&g.facts[0]);
        CHECK(v.targets[slot].trial && v.targets[slot].limit==1 && v.targets[slot].options.size()==2);
        CHECK(v.targets[slot].options[1].id=="U_T4_B");
        auto r=g.pickTargets("HX_U_STR_11",{"U_T4_B"});
        bool found=false;
        for (const auto& e:r.events)
            if (e.kind=="GrantT4" && e.subject=="U_T4_B") found=true;
        CHECK(found);
    }
    { // 逆向工程
        CHECK(catalog.at("HX_U_STR_10").base.v1==2);
        Game g({},subset({"HX_U_INT_01","HX_U_STR_10"}));
        initPick(g,"HX_U_INT_01");
        for(const char* type:{"T3_A","T3_B","T3_C"}) g.facts[0].kills.push_back({false,2000,true,false,type});
        g.step();
        buyTier(g,3);
        g.open();
        auto r=g.pick("HX_U_STR_10");
        std::vector<Id> unlocked;
        for(const auto& e:r.events) if(e.kind=="ReverseEngineer") {
            CHECK(e.count==1 && (e.subject=="T3_A" || e.subject=="T3_B" || e.subject=="T3_C"));
            unlocked.push_back(e.subject);
        }
        CHECK(unlocked.size()==2 && unlocked[0]!=unlocked[1]);
        CHECK(g.state().killedTypes.size()==3);
    }
    { // 反步兵弹 / 穿甲弹芯
        Game g({},subset({"HX_U_UNI_01","HX_U_UNI_02"}));
        initPick(g,"HX_U_UNI_01");
        g.act(Operation::Buy,1);
        g.open();
        g.pick("HX_U_UNI_02");
        auto s=g.session.query(0,Category::Vehicle);
        CHECK(s.ammoPercent(true,0)==100 && s.ammoPercent(true,1999)==140);
        CHECK(s.ammoPercent(false,5001)==105 && s.ammoPercent(false,5000)==120);
        CHECK(s.ammoBP(true,0)==0);
        CHECK(s.ammoBP(true,1000)==1400);
        CHECK(s.ammoBP(true,2000)==2400);
        CHECK(s.ammoBP(true,5000)==6000);
        CHECK(s.ammoBP(true,8000)==8400);
        CHECK(s.ammoBP(false,1000)==1400);
    }
    { // 情报网络
        Game g({},subset({"HX_U_INT_01"}));
        initPick(g,"HX_U_INT_01");
        auto s=g.session.query(0,Category::Vehicle);
        CHECK(s.radarFull && s.radarImmune && s.visionBonus==0);
    }
    { // 固若金汤：独立稀有持续卡
        Game g({},subset({"HX_U_UNI_13"}));
        rarePick(g,"HX_U_UNI_13");
        CHECK(g.state().grants.size()==1 && g.state().grants.front().card=="HX_U_UNI_13");
        CHECK(catalog.at("HX_U_UNI_13").rarity==Rarity::Rare);
    }
    { // 超武权柄：立即获得随机支援型与攻击型一次性超武
        Game g({},subset({"HX_U_STR_22"}));
        clearInitial(g);
        buyTier(g,3);
        g.open();
        auto r=g.pick("HX_U_STR_22");
        CHECK(r.events.size()==1 && r.events.front().kind=="GrantSuperweapon");
        CHECK(r.events.front().house==0 && r.events.front().value>=0 && r.events.front().value<4);
        CHECK(r.events.front().count>=0 && r.events.front().count<4);
        Report bad; bad.cashDelta={0,0}; bad.events.push_back({0,"GrantSuperweapon",0,0,4,0});
        CHECK(!runtime::supportedBatch(bad,2));
        bad.events.front().value=1; bad.events.front().count=4;
        CHECK(!runtime::supportedBatch(bad,2));
        bad.events.front().count=2;
        CHECK(runtime::supportedBatch(bad,2));
    }
    { // 赛博格计划：解锁半机械特种兵建造权限
        Game g({},subset({"HX_U_STR_23"}));
        clearInitial(g);
        buyTier(g,3);
        g.open();
        g.pick("HX_U_STR_23");
        CHECK(g.state().grants.size()==1 && g.state().grants.front().card=="HX_U_STR_23");
        CHECK(catalog.at("HX_U_STR_23").rarity==Rarity::Prismatic);
    }
    { // 不动如山：所有步兵和载具免疫所有碾压
        Game g({},subset({"HX_U_STR_24"}));
        CHECK(!g.session.hasEffect(0,Effect::CrushImmunity));
        prismaticPick(g,"HX_U_STR_24");
        CHECK(g.session.hasEffect(0,Effect::CrushImmunity));
        CHECK(!g.session.hasEffect(0,Effect::CaptureImmunity));
        Game copy({},subset({"HX_U_STR_24"}));
        CHECK(!copy.session.hasEffect(0,Effect::CrushImmunity));
        CHECK(copy.session.restore(g.session.save()));
        CHECK(copy.session.hasEffect(0,Effect::CrushImmunity));
        CHECK(g.state().grants.size()==1 && g.state().grants.front().card=="HX_U_STR_24");
        CHECK(catalog.at("HX_U_STR_24").rarity==Rarity::Prismatic);
    }
    { // 万象摹本：复制任意玩家未持有的卡，本卡不入手、不计入卡片上限，复制卡无视前置
        Game g({},subset({"HX_U_ECO_04","HX_U_ARM_11","HX_U_DRF_10","HX_U_STR_03","HX_U_STR_25"}));
        initPick(g,"HX_U_ECO_04");
        g.facts[0].copyable={"HX_U_ECO_04","HX_U_DRF_10","HX_U_STR_03","HX_U_STR_03","HX_U_STR_25"};
        const auto choices=g.session.choicesFor(0,"HX_U_STR_25",&g.facts[0]);
        CHECK(choices.size()==1 && choices.front()=="HX_U_STR_03");
        buyTier(g,3);
        g.open();
        CHECK(g.has("HX_U_STR_25"));
        const auto slot=unsigned(std::find(g.state().offer.choices.begin(),g.state().offer.choices.end(),"HX_U_STR_25")-g.state().offer.choices.begin());
        g.command(Operation::Pick,slot,{},Result::Invalid);
        g.command(Operation::Pick,slot,{"HX_U_ECO_04"},Result::Invalid);
        g.command(Operation::Pick,slot,{"HX_U_STR_25"},Result::Invalid);
        g.pickTargets("HX_U_STR_25",{"HX_U_STR_03"});
        CHECK(g.state().grants.size()==2 && g.state().grants.back().card=="HX_U_STR_03");
        CHECK(std::none_of(g.state().grants.begin(),g.state().grants.end(),
            [](const Grant& x){return x.card=="HX_U_STR_25";}));
        CHECK(g.session.query(0,Category::Vehicle).productionLimitOne);
        CHECK(g.session.query(0,Category::Vehicle).priceBP==4250 && g.session.query(0,Category::Vehicle).buildTimeBP==5000);
    }
}
void draftOps() {
    { // 命运重铸：弃一张普通卡，随机换一张未持有的普通卡
        Game g({},subset({"HX_U_ECO_04","HX_U_UNI_06","HX_U_DRF_10"}));
        initPick(g,"HX_U_ECO_04");
        reliefToken(g); g.open();
        const auto targets=g.session.choicesFor(0,"HX_U_DRF_10",&g.facts[0]);
        CHECK(targets.size()==1 && targets.front()=="HX_U_ECO_04");
        g.pickTargets("HX_U_DRF_10",{"HX_U_ECO_04"});
        CHECK(g.state().grants.size()==2);
        auto hasCard=[&](const Id& id){return std::any_of(g.state().grants.begin(),g.state().grants.end(),[&](const Grant& x){return x.card==id;});};
        CHECK(hasCard("HX_U_DRF_10") && hasCard("HX_U_UNI_06") && !hasCard("HX_U_ECO_04"));
        CHECK(g.session.query(0,Category::Vehicle).priceBP==10000);
        CHECK(g.session.query(0,Category::Infantry).healthBP==11000);
    }
    { // 卡牌精炼：自选一张未持有普通卡加入手牌（忽略前置，保留互斥/阵营）
        Game g({},subset({"HX_U_ECO_04","HX_U_UNI_06","HX_U_ECO_03","HX_U_DRF_11"}));
        initPick(g,"HX_U_ECO_04");
        reliefToken(g); g.open();
        const auto options=g.session.choicesFor(0,"HX_U_DRF_11",&g.facts[0]);
        CHECK(options.size()==2 && std::find(options.begin(),options.end(),"HX_U_UNI_06")!=options.end()
              && std::find(options.begin(),options.end(),"HX_U_ECO_03")!=options.end());
        g.pickTargets("HX_U_DRF_11",{"HX_U_ECO_03"});
        CHECK(g.state().grants.size()==3);
        CHECK(g.session.query(0,Category::Infantry).priceBP==8000);
        CHECK(g.session.query(0,Category::Infantry).healthBP==10000);
    }
    { // 海克斯补给：追加一次普通选牌，不升星
        Game g({},subset({"HX_U_ECO_04","HX_U_UNI_06","HX_U_ECO_03","HX_U_DRF_12"}));
        initPick(g,"HX_U_ECO_04");
        g.act(Operation::Buy,1); g.open(); g.pick("HX_U_UNI_06");
        reliefToken(g); g.open(); g.pick("HX_U_DRF_12");
        CHECK(g.state().queue.size()==1 && g.state().queue.front().source==Source::Supply);
        g.open();
        CHECK(g.has("HX_U_ECO_03"));
        g.pick("HX_U_ECO_03");
        CHECK(g.session.query(0,Category::Infantry).priceBP==8000);
        CHECK(g.session.query(0,Category::Infantry).healthBP==11000);
    }
    { // 海克斯大师：立即获得两张随机未持有普通卡
        Game g({},subset({"HX_U_DRF_01","HX_U_ECO_04","HX_U_UNI_06","HX_U_ECO_03","HX_U_STR_15"}));
        initPick(g,"HX_U_DRF_01");
        g.act(Operation::Buy,1); g.open(); g.pick("HX_U_ECO_04");
        g.until(g.state().buyAfter); g.act(Operation::Buy,2); consumeTactic(g);
        g.until(g.state().buyAfter); g.act(Operation::Buy,3); g.open();
        g.pick("HX_U_STR_15");
        CHECK(g.state().rerolls==7 && g.state().grants.size()==5);
        auto hasCard=[&](const Id& id){return std::any_of(g.state().grants.begin(),g.state().grants.end(),[&](const Grant& x){return x.card==id;});};
        CHECK(hasCard("HX_U_UNI_06") && hasCard("HX_U_ECO_03"));
    }
    { // 自由选择：命运升格忽略前置，但抽取仍保留前置
        Game g({},subset({"HX_U_ECO_04","HX_U_ECO_03","HX_U_UNI_06","HX_U_ARM_10","HX_U_ARM_11","HX_U_DRF_10","HX_U_STR_16","HX_U_STR_03"}));
        initPick(g,"HX_U_ECO_04");
        g.act(Operation::Buy,1); g.open(); g.pick("HX_U_UNI_06");
        reliefToken(g); g.open(); g.pickTargets("HX_U_DRF_10",{"HX_U_UNI_06"});
        g.until(g.state().buyAfter); g.act(Operation::Buy,2); g.open(); g.pick("HX_U_ARM_10");
        g.until(g.state().buyAfter); g.act(Operation::Buy,3); g.open();
        CHECK(g.has("HX_U_STR_16") && !g.has("HX_U_STR_03"));
        g.pickTargets("HX_U_STR_16",{"HX_U_ARM_10"});
        auto hasCard=[&](const Id& id){return std::any_of(g.state().grants.begin(),g.state().grants.end(),[&](const Grant& x){return x.card==id;});};
        CHECK(hasCard("HX_U_STR_03") && !hasCard("HX_U_ARM_10"));
        CHECK(g.session.query(0,Category::Vehicle).productionLimitOne);
    }
    { // 自由选择保留互斥与阵营限制
        Game ex({},subset({"HX_U_ECO_10","HX_U_STR_05","HX_U_STR_25"}));
        rarePick(ex,"HX_U_ECO_10");
        ex.facts[0].copyable={"HX_U_STR_05"};
        CHECK(ex.session.choicesFor(0,"HX_U_STR_25",&ex.facts[0]).empty());
        Game mirror({},subset({"HX_U_DRF_01","HX_U_ARM_10","HX_U_ARM_11","HX_U_STR_17"}));
        initPick(mirror,"HX_U_DRF_01");
        reliefToken(mirror); mirror.open(); mirror.pick("HX_U_ARM_10");
        mirror.facts[0].mirrorable={"HX_U_ARM_11"};
        CHECK(mirror.session.choicesFor(0,"HX_U_STR_17",&mirror.facts[0]).empty());
        Game prereq({},subset({"HX_U_DRF_01","HX_U_ECO_02","HX_U_ECO_11","HX_U_STR_17","HX_U_STR_25"}));
        prereq.facts[0].mirrorable={"HX_U_ECO_11"};
        prereq.facts[0].copyable={"HX_U_ECO_11"};
        CHECK(prereq.session.choicesFor(0,"HX_U_STR_17",&prereq.facts[0]).size()==1);
        CHECK(prereq.session.choicesFor(0,"HX_U_STR_25",&prereq.facts[0]).size()==1);
        Match eu; eu.sides={0}; eu.factions={"Allied"}; eu.subfactions={"EU"};
        Game copy(eu);
        auto& facts=copy.facts[0];
        facts.mirrorable=facts.copyable={"HX_US_ARM_01","HX_EU_ARM_01","HX_A_ECO_01"};
        const std::vector<Id> eligible={"HX_EU_ARM_01","HX_A_ECO_01"};
        Match soviet; soviet.sides={1}; soviet.factions={"Soviet"};
        Game other(soviet);
        for(auto card:{"HX_U_STR_25","HX_U_STR_17"}) {
            CHECK(copy.session.choicesFor(0,card,&facts)==eligible);
            CHECK(other.session.choicesFor(0,card,&facts).empty());
        }
        Match foehn; foehn.houses=1; foehn.sides={3};
        Game f(foehn,subset({"HX_U_UNI_07","HX_U_STR_25"}));
        f.facts[0].copyable={"HX_U_UNI_07"};
        CHECK(f.session.choicesFor(0,"HX_U_STR_25",&f.facts[0]).empty());
    }
    { // 天选之子：换页、返回原页、本卡不入手
        Game g({},subset({"HX_U_STR_21","HX_U_STR_05"}));
        clearInitial(g);
        buyTier(g,3);
        g.open();
        CHECK(g.has("HX_U_STR_21"));
        const auto origVersion=g.state().offer.version;
        g.pick("HX_U_STR_21");
        CHECK(g.state().altActive && g.state().chosenUsed && g.state().grants.empty());
        CHECK(!g.has("HX_U_STR_21") && !g.has("HX_U_STR_05"));
        CHECK(g.state().queue.size()==1 && g.state().offer.version!=origVersion);
        g.command(Operation::Return,0,{});
        CHECK(!g.state().altActive && !g.has("HX_U_STR_21"));
        CHECK(g.state().offer.choices.size()==3 && g.has("HX_U_STR_05"));
        g.pick("HX_U_STR_05");
        CHECK(g.state().grants.size()==1 && g.state().grants[0].card=="HX_U_STR_05");
        CHECK(g.state().queue.empty());
    }
    { // 命运升格：消耗机动炫彩名额替换稀有
        Game g({},subset({"HX_U_ECO_04","HX_U_ECO_03","HX_U_UNI_06","HX_U_ARM_10","HX_U_DRF_10","HX_U_STR_16","HX_U_STR_05"}));
        initPick(g,"HX_U_ECO_04");
        reliefToken(g);
        g.open();
        g.pick("HX_U_ARM_10");
        g.until(TimeBeatFrames[1]);
        g.open(); g.pick("HX_U_UNI_06"); // Time1 普通令牌：保留 ECO_04 作为 ARM_10 前置
        g.until(TimeBeatFrames[2]);
        g.open();
        g.pickTargets("HX_U_DRF_10",{"HX_U_UNI_06"});
        buyTier(g,3);
        g.open();
        CHECK(g.has("HX_U_STR_16"));
        g.pickTargets("HX_U_STR_16",{"HX_U_ARM_10"});
        bool hasArm=false, hasVein=false;
        for (const auto& gr:g.state().grants) {
            if (gr.card=="HX_U_ARM_10") hasArm=true;
            if (gr.card=="HX_U_STR_05") hasVein=true;
        }
        CHECK(!hasArm && hasVein);
        CHECK(g.session.query(0,Category::Vehicle).speedBP==10000);
    }
    { // 镜像协议：复制对手可用的持续卡
        Game g({},subset({"HX_U_DRF_01","HX_U_ARM_10","HX_U_STR_17"}));
        initPick(g,"HX_U_DRF_01");
        g.facts[0].mirrorable={"HX_U_DRF_01","HX_U_STR_17","HX_U_ARM_10","HX_U_ARM_10"};
        const auto copies=g.session.choicesFor(0,"HX_U_STR_17",&g.facts[0]);
        CHECK(copies.size()==1 && copies.front()=="HX_U_ARM_10");
        buyTier(g,3);
        g.open();
        g.command(Operation::Pick,0,{"HX_U_STR_17"},Result::Invalid);
        g.pickTargets("HX_U_STR_17",{"HX_U_ARM_10"});
        CHECK(g.state().grants.size()==3 && g.state().grants.back().card=="HX_U_ARM_10");
        CHECK(g.session.query(0,Category::Vehicle).speedBP==12500);
    }
    { // 第二张奖励的前置是刚丢弃的卡，自由选择仍应允许这对奖励。
        Game g({},parse(section("HX_U_DRF_10")+section("HX_U_STR_18")+
            "[HX_U_A]\nName=A\nRarity=Common\nEffect=Data\n"
            "[HX_U_B]\nName=B\nRarity=Common\nEffect=Data\n"
            "[HX_U_C]\nName=C\nRarity=Common\nEffect=Data\nPrereq=HX_U_A\n"));
        initPick(g,"HX_U_A");
        CHECK(g.session.choicesFor(0,"HX_U_STR_18",&g.facts[0])==std::vector<Id>{"HX_U_A"});
    }
    { // 孤注一掷：弃一张普通卡换两张同品质兼容卡
        Game g({},subset({"HX_U_ECO_04","HX_U_UNI_06","HX_U_ECO_03","HX_U_DRF_10","HX_U_STR_18"}));
        initPick(g,"HX_U_ECO_04");
        reliefToken(g);
        g.open();
        g.pickTargets("HX_U_DRF_10",{"HX_U_ECO_04"});
        auto hasCard=[&](const Id& id){return std::any_of(g.state().grants.begin(),g.state().grants.end(),[&](const Grant& x){return x.card==id;});};
        const Id lost = hasCard("HX_U_UNI_06") ? "HX_U_UNI_06" : "HX_U_ECO_03";
        const Id other = lost=="HX_U_UNI_06" ? "HX_U_ECO_03" : "HX_U_UNI_06";
        buyTier(g,3);
        g.open();
        g.pickTargets("HX_U_STR_18",{lost});
        CHECK(!hasCard(lost) && hasCard(other) && hasCard("HX_U_ECO_04"));
    }
    { // 三张新通用独立卡：卡面文本、关系与元数据登记，以及旧卡“基础槽/卡片上限”文案清理
        CHECK(catalog.at("HX_U_DRF_13").name=="卡牌剥离" && catalog.at("HX_U_DRF_13").rarity==Rarity::Rare &&
              catalog.at("HX_U_DRF_13").effect==Effect::CardStrip && catalog.at("HX_U_DRF_13").pool=="Universal" &&
              catalog.at("HX_U_DRF_13").all.empty() && catalog.at("HX_U_DRF_13").any.empty());
        CHECK(catalog.at("HX_U_STR_26").name=="构筑崩解" && catalog.at("HX_U_STR_26").rarity==Rarity::Prismatic &&
              catalog.at("HX_U_STR_26").effect==Effect::CardStripRare && catalog.at("HX_U_STR_26").pool=="Universal" &&
              catalog.at("HX_U_STR_26").all.empty() && catalog.at("HX_U_STR_26").any.empty());
        CHECK(catalog.at("HX_U_DRF_14").name=="命运馈赠" && catalog.at("HX_U_DRF_14").rarity==Rarity::Rare &&
              catalog.at("HX_U_DRF_14").effect==Effect::FateGift && catalog.at("HX_U_DRF_14").pool=="Universal" &&
              catalog.at("HX_U_DRF_14").all.empty() && catalog.at("HX_U_DRF_14").any.empty());
        CHECK(ui::cardFace(catalog.at("HX_U_DRF_13")).summary=="选择一名其他玩家的一张普通卡，将其移除。");
        CHECK(ui::cardFace(catalog.at("HX_U_STR_26")).summary=="选择一名其他玩家的一张普通或稀有卡，将其移除。");
        CHECK(ui::cardFace(catalog.at("HX_U_DRF_14")).summary=="给予一名其他玩家一次抽卡机会，首格固定为稀有卡，其余格概率为普通 20%、稀有 70%、炫彩 10%。");
        CHECK(ui::cardFace(catalog.at("HX_U_DRF_12")).summary=="追加一次普通选牌。");
        CHECK(ui::cardFace(catalog.at("HX_U_STR_15")).summary=="立即获得两张随机未持有的普通卡（不受前置限制）。");
        const auto copySummary=ui::cardFace(catalog.at("HX_U_STR_25")).summary;
        CHECK(copySummary.find("卡片上限")==std::string::npos && copySummary.find("本卡不入手，每局一次")!=std::string::npos);
        CHECK(runtime::describe(*runtime::binding(Effect::CardCopy),catalog.at("HX_U_STR_25").base)==catalog.at("HX_U_STR_25").summary);
        for(auto e:{Effect::CardStrip,Effect::CardStripRare,Effect::FateGift}) {
            const auto& s=effectSpec(e);
            CHECK(!s.ai && !s.copyable && !s.revocable && s.exchangeExcluded && s.target!=TargetMode::None);
        }
    }
    { // 卡牌剥离 / 构筑崩解：跨玩家枚举、不排除前置依赖、只移出当前持有、被动回落与自卡留置
        const std::initializer_list<Id> ids={"HX_U_ECO_04","HX_U_UNI_06","HX_U_DRF_01","HX_U_DRF_13","HX_U_DRF_14",
                                             "HX_U_ARM_11","HX_U_DRF_11","HX_U_STR_26","HX_U_STR_24"};
        auto defs=subset(ids);
        Match m; m.houses=3; m.testMode=true; m.seed=42;
        Game g(m,defs);
        draftFor(g,1,"HX_U_ECO_04");  // 装甲折扣：普通，被重型装甲前置依赖
        draftFor(g,1,"HX_U_UNI_06");  // 步兵体格：普通，同时让另一名玩家也持有它验证跨玩家区分
        draftFor(g,1,"HX_U_ARM_11");  // 重型装甲：稀有，前置←装甲折扣
        draftFor(g,1,"HX_U_DRF_01");  // 海克斯直觉：普通但 revocable=false（DRF_11 仅在目录中用于精炼候选查询，无需持有）
        draftFor(g,2,"HX_U_STR_24");  // 玩家2只持炫彩
        draftFor(g,0,"HX_U_UNI_06");  // 施卡者自己持普通卡，也不能作为目标

        auto expectedCount=[&](House viewer,bool allowRare) {
            size_t n=0;
            for(House other=0;other<3;++other) {
                if(other==viewer || !g.facts[other].active) continue;
                for(const auto& gr:g.session.view(other).grants) {
                    const auto& c=defs.at(gr.card);
                    if(!effectSpec(c.effect).revocable) continue;
                    if(allowRare ? (c.rarity==Rarity::Common || c.rarity==Rarity::Rare) : c.rarity==Rarity::Common) ++n;
                }
            }
            return n;
        };
        auto commonStrip=g.session.crossChoicesFor(0,"HX_U_DRF_13",&g.facts);
        CHECK(crossHas(commonStrip,1,"HX_U_ECO_04") && crossHas(commonStrip,1,"HX_U_UNI_06"));
        CHECK(!crossHas(commonStrip,1,"HX_U_DRF_01"));   // 不可撤销普通卡排除
        CHECK(!crossHas(commonStrip,1,"HX_U_ARM_11"));   // 稀有卡不在卡牌剥离范围
        CHECK(!crossHas(commonStrip,1,"HX_U_STR_24"));
        std::set<std::pair<House,Id>> uniq;
        for(const auto& c:commonStrip) {
            CHECK(c.house!=0 && g.facts[c.house].active && !c.card.empty());
            CHECK(defs.at(c.card).rarity==Rarity::Common && effectSpec(defs.at(c.card).effect).revocable);
            CHECK(uniq.insert({c.house,c.card}).second);
        }
        CHECK(commonStrip.size()==expectedCount(0,false) && !commonStrip.empty());
        auto rareStrip=g.session.crossChoicesFor(0,"HX_U_STR_26",&g.facts);
        CHECK(crossHas(rareStrip,1,"HX_U_ECO_04") && crossHas(rareStrip,1,"HX_U_ARM_11"));
        CHECK(!crossHas(rareStrip,1,"HX_U_DRF_01") && !crossHas(rareStrip,1,"HX_U_STR_24"));
        for(const auto& c:rareStrip) CHECK(c.house!=0 && defs.at(c.card).rarity!=Rarity::Prismatic);
        CHECK(rareStrip.size()==expectedCount(0,true));

        // 目标席位淘汰（active=false）时不进入候选；恢复活跃后重新出现
        g.facts[1].active=false;
        CHECK(g.session.crossChoicesFor(0,"HX_U_DRF_13",&g.facts).size()==expectedCount(0,false));
        for(const auto& c:g.session.crossChoicesFor(0,"HX_U_DRF_13",&g.facts)) CHECK(c.house!=1);
        g.facts[1].active=true;
        CHECK(g.session.crossChoicesFor(0,"HX_U_DRF_13",&g.facts).size()==commonStrip.size());

        // 全场其他玩家均无可拆普通卡时，卡牌剥离 legal=false 不进候选手牌
        {
            Match m2; m2.houses=2; m2.testMode=true; m2.seed=5;
            auto cleanDefs=subset({"HX_U_DRF_13","HX_U_STR_24"});
            Game gc(m2,cleanDefs);
            draftFor(gc,1,"HX_U_STR_24");
            CHECK(gc.session.crossChoicesFor(0,"HX_U_DRF_13",&gc.facts).empty());
            stepIntent(gc,0,Operation::Open);
            const auto& ch=gc.session.view(0).offer.choices;
            CHECK(std::find(ch.begin(),ch.end(),"HX_U_DRF_13")==ch.end());
        }

        // 打开卡牌剥离手牌，负例拒绝不消耗令牌、不改目标持卡
        openForNewCard(g,0,"HX_U_DRF_13");
        const unsigned stripSlot=slotOf(g,0,"HX_U_DRF_13");
        const auto openVer=g.session.view(0).offer.version;
        const auto frontToken=g.session.view(0).queue.front().id;
        auto badPick=[&](int th,std::vector<Id> targets) {
            const auto& st=g.session.view(0);
            Intent cmd{0,st.lastSequence+1,Operation::Pick,frontToken,openVer,stripSlot,std::move(targets)};
            cmd.targetHouse=th;
            auto out=g.session.step(g.facts,{cmd});
            CHECK(out.results.at(0).second==Result::Invalid);
            CHECK(g.session.view(0).offer.version==openVer && g.session.view(0).queue.front().id==frontToken);
            CHECK(holdsCard(g.session,1,"HX_U_ECO_04"));
        };
        badPick(-1,{"HX_U_ECO_04"});
        badPick(0,{"HX_U_ECO_04"});                 // 不能选自己
        badPick(2,{"HX_U_STR_24"});                 // 炫彩不能拆
        badPick(1,{"HX_U_ARM_11"});                 // 卡牌剥离不能拆稀有
        badPick(1,{"HX_U_DRF_01"});                 // 海克斯直觉不可撤销不能拆
        badPick(1,{"HX_U_ECO_03"});                 // 目标未持有的卡
        badPick(1,{});                              // 缺少目标卡
        badPick(1,{"HX_U_ECO_04","HX_U_UNI_06"});   // 只能选 1 张
        badPick(99,{"HX_U_ECO_04"});                // 越界席位
        // 非跨玩家卡携带 targetHouse 也拒绝
        for(unsigned j=0;j<g.session.view(0).offer.choices.size();++j) {
            const auto& id=g.session.view(0).offer.choices[j];
            if(isTactic(id) || (catalog.all().count(id) && effectSpec(catalog.at(id).effect).target==TargetMode::None)) {
                const auto& st=g.session.view(0);
                Intent cmd{0,st.lastSequence+1,Operation::Pick,frontToken,openVer,j};
                cmd.targetHouse=1;
                CHECK(g.session.step(g.facts,{cmd}).results.at(0).second==Result::Invalid);
                break;
            }
        }
        // 正例：剥离被依赖的普通前置卡 ECO_04；重型装甲保留且独立生效，价格倍率立即回落
        {
            const auto beforeRefine=g.session.choicesFor(1,"HX_U_DRF_11",&g.facts[1]);
            CHECK(std::find(beforeRefine.begin(),beforeRefine.end(),"HX_U_ECO_04")==beforeRefine.end()); // 移除前因持有不可再选
        }
        CHECK(g.session.query(1,Category::Vehicle).priceBP==8500);
        stepIntent(g,0,Operation::Pick,stripSlot,{"HX_U_ECO_04"},1,Result::Ok);
        CHECK(!holdsCard(g.session,1,"HX_U_ECO_04") && holdsCard(g.session,1,"HX_U_ARM_11"));
        CHECK(g.session.query(1,Category::Vehicle).priceBP==10000 && g.session.query(1,Category::Vehicle).healthBP==13000);
        CHECK(holdsCard(g.session,0,"HX_U_DRF_13") && g.session.view(0).offer.version==0);
        // 不进入永久黑名单：被移除的 ECO_04 重新出现在玩家1的合法精炼选择列表中
        const auto refineOptions=g.session.choicesFor(1,"HX_U_DRF_11",&g.facts[1]);
        CHECK(std::find(refineOptions.begin(),refineOptions.end(),"HX_U_ECO_04")!=refineOptions.end());
        CHECK(g.session.choicesFor(0,"HX_U_DRF_13",&g.facts[0]).empty()); // 跨玩家卡不返回纯卡 ID 列表，走 crossChoicesFor

        // 构筑崩解：普通与稀有均可拆，炫彩不可拆；跨队伍不限制
        Game g2(m,defs);
        draftFor(g2,1,"HX_U_ECO_04");
        draftFor(g2,1,"HX_U_ARM_11");
        draftFor(g2,1,"HX_U_STR_24");
        g2.facts[0].team=1; g2.facts[1].team=2;
        auto sr=g2.session.crossChoicesFor(0,"HX_U_STR_26",&g2.facts);
        CHECK(crossHas(sr,1,"HX_U_ECO_04") && crossHas(sr,1,"HX_U_ARM_11") && !crossHas(sr,1,"HX_U_STR_24"));
        openForNewCard(g2,0,"HX_U_STR_26");
        const unsigned sSlot=slotOf(g2,0,"HX_U_STR_26");
        stepIntent(g2,0,Operation::Pick,sSlot,{"HX_U_STR_24"},1,Result::Invalid); // 炫彩不可被拆
        stepIntent(g2,0,Operation::Pick,sSlot,{"HX_U_ARM_11"},1,Result::Ok);      // 跨队伍拆稀有卡
        CHECK(!holdsCard(g2.session,1,"HX_U_ARM_11") && holdsCard(g2.session,1,"HX_U_ECO_04") &&
              holdsCard(g2.session,1,"HX_U_STR_24") && holdsCard(g2.session,0,"HX_U_STR_26"));
        CHECK(g2.session.query(1,Category::Vehicle).healthBP==10000 && g2.session.query(1,Category::Vehicle).priceBP==8500);
    }
    { // 命运馈赠：目标范围（排除本人和淘汰席位，允许跨队）、固定稀有档令牌、不占 p.used、不可手动转赠、多人重复入队存档
        const std::initializer_list<Id> ids={"HX_U_ECO_04","HX_U_UNI_06","HX_U_ECO_05","HX_U_DRF_14","HX_U_DRF_13","HX_U_DRF_12"};
        auto defs=subset(ids);
        Match m; m.houses=3; m.testMode=true; m.seed=7;
        Game g(m,defs);
        openForNewCard(g,0,"HX_U_DRF_14");
        const unsigned slot=slotOf(g,0,"HX_U_DRF_14");
        stepIntent(g,0,Operation::Pick,slot,{},-1,Result::Invalid);  // 必须指定目标玩家
        stepIntent(g,0,Operation::Pick,slot,{},9,Result::Invalid);   // 越界
        stepIntent(g,0,Operation::Pick,slot,{"HX_U_ECO_04"},1,Result::Invalid); // 不能携带卡 targets
        g.facts[2].active=false;
        stepIntent(g,0,Operation::Pick,slot,{},2,Result::Invalid);   // 淘汰席位不可给
        g.facts[2].active=true;
        g.facts[0].team=0; g.facts[1].team=1;
        const auto available=g.session.crossChoicesFor(0,"HX_U_DRF_14",&g.facts);
        CHECK(available.size()==2 && available[0].house==1 && available[1].house==2);
        auto alone=g.facts;
        alone[1].active=alone[2].active=false;
        CHECK(g.session.crossChoicesFor(0,"HX_U_DRF_14",&alone).empty());
        const auto senderQueue=g.session.view(0).queue.size();
        stepIntent(g,0,Operation::Pick,slot,{},0,Result::Invalid);
        CHECK(g.session.view(0).queue.size()==senderQueue && !holdsCard(g.session,0,"HX_U_DRF_14"));
        const unsigned usedBefore=g.session.view(2).used;
        const size_t queueBefore=g.session.view(2).queue.size();
        stepIntent(g,0,Operation::Pick,slot,{},2,Result::Ok);
        const auto& recipient=g.session.view(2);
        CHECK(recipient.used==usedBefore && recipient.queue.size()==queueBefore+1);
        CHECK(recipient.queue.back().source==Source::FateGift && recipient.queue.back().rarity==Rarity::Rare &&
              recipient.queue.back().origin==2);
        CHECK(holdsCard(g.session,0,"HX_U_DRF_14"));

        // 两名不同玩家可向同一席位赠送令牌。
        openForNewCard(g,1,"HX_U_DRF_14");
        stepIntent(g,1,Operation::Pick,slotOf(g,1,"HX_U_DRF_14"),{},2,Result::Ok);
        CHECK(g.session.view(2).used==usedBefore);
        Key fateToken=0; unsigned fateCount=0;
        for(const auto& t:g.session.view(2).queue) if(t.source==Source::FateGift) { ++fateCount; if(!fateToken) fateToken=t.id; }
        CHECK(fateCount==2 && fateToken!=0);
        const auto snap=g.session.save();
        Game restored(m,defs);
        CHECK(restored.session.restore(snap) && restored.session.save()==snap);

        // 手动 Gift 禁止转赠 FateGift 令牌
        {
            const auto& st=g.session.view(2);
            Intent cmd{2,st.lastSequence+1,Operation::Gift,fateToken,0,1};
            CHECK(g.session.step(g.facts,{cmd}).results.at(0).second==Result::Invalid);
        }

        // 命运馈赠不影响基础时间渠道：推进到 8:00 时间①照常发放 Time1 并置位
        while (g.session.frame() < TimeBeatFrames[1]) g.step();
        CHECK((g.session.view(0).used & (1u<<unsigned(Source::Time1)))!=0);
        CHECK(std::any_of(g.session.view(0).queue.begin(),g.session.view(0).queue.end(),
            [](const Token& t){ return t.source==Source::Time1; }));
    }
    { // 命运馈赠开牌概率：首格固定稀有，其余格按 [HX.DRAFT] RareWeights（默认 20/70/10）
        const auto p0=rawConfig.find("[HX.DRAFT]");
        CHECK(p0!=std::string::npos);
        const auto p1=rawConfig.find("\n[",p0+1);
        const std::string realDraft=rawConfig.substr(p0,p1==std::string::npos?std::string::npos:p1-p0);
        auto defs=subset({"HX_U_ECO_04","HX_U_UNI_06","HX_U_ECO_05","HX_U_DRF_14","HX_U_DRF_13","HX_U_ARM_11"},realDraft);
        unsigned firstRare=0, n=0; unsigned tally[3]={0,0,0};
        for(Key seed=1;seed<=90;++seed) {
            Match m; m.houses=2; m.seed=seed; m.testMode=true;
            Game g(m,defs);
            openForNewCard(g,0,"HX_U_DRF_14");
            stepIntent(g,0,Operation::Pick,slotOf(g,0,"HX_U_DRF_14"),{},1,Result::Ok);
            // 席位1消费掉队首非 FateGift 令牌（初始令牌），直到队首为刚收到的 FateGift 令牌
            for(int guard=0;guard<10 && !g.session.view(1).queue.empty() &&
                g.session.view(1).queue.front().source!=Source::FateGift;++guard) {
                if(!g.session.view(1).offer.version) stepIntent(g,1,Operation::Open);
                pickAnyConsumable(g,1);
            }
            CHECK(!g.session.view(1).queue.empty() && g.session.view(1).queue.front().source==Source::FateGift);
            stepIntent(g,1,Operation::Open);
            const auto& off=g.session.view(1).offer;
            CHECK(off.rarities.size()==off.choices.size() && off.choices.size()>=3);
            if(off.rarities[0]==Rarity::Rare) ++firstRare;
            for(size_t i=1;i<off.choices.size();++i) {
                ++tally[unsigned(off.rarities[i])]; ++n;
                if(defs.all().count(off.choices[i])) CHECK(defs.at(off.choices[i]).rarity==off.rarities[i]);
            }
        }
        CHECK(firstRare==90 && n==180);
        // 20% / 70% / 10% 固定种子区间断言（期望约 36 / 126 / 18）
        CHECK(tally[0]>=18 && tally[0]<=60 && tally[1]>=80 && tally[1]<=165 && tally[2]>=6 && tally[2]<=36);
    }
}
std::uint32_t stateDigest(const std::string& bytes) {
    std::uint32_t h = 2166136261u;
    for (unsigned char c : bytes) h = (h ^ c) * 16777619u;
    return h;
}
void networkDraft() {
    for (unsigned rounds:{1u,2u}) {
        Match match; match.houses=2; match.buyRounds=rounds;
        auto rules=subset({"HX_U_ECO_02"});
        Game g(match,rules);
        initPick(g,"HX_U_ECO_02");
        g.until(151);
        for (int cash:{7399,7400,7499,7500,7600}) {
            auto copy=g;
            for(auto& f:copy.facts) { f.nodes[0]=true; f.balance=cash; }
            net::Sync sync; sync.received=sync.humans=3;
            for(House h:{1u,0u}) {
                const auto seq=copy.session.view(h).lastSequence+1;
                auto packet=net::encode({h,seq,Operation::Buy,0,0,1});
                CHECK(packet && sync.accept(h,*packet,copy.session.view(h)));
            }
            auto result=copy.step(sync.inbox);
            CHECK(result.results[0].second==(cash>=7400 ? Result::Ok:Result::NoFunds));
            CHECK(result.results[1].second==(cash>=7500 ? Result::Ok:Result::NoFunds));
            CHECK(result.cashDelta[0]==(cash>=7400 ? -7400:100));
            CHECK(result.cashDelta[1]==(cash>=7500 ? -7500:0));
        }
    }
    auto defs=catalog;
    defs.restrictTo([](const Card& c){return net::enabled(c.effect);});
    unsigned active=0;
    for(const auto& [id,c]:defs.all()) if(!c.deferred) ++active;
    unsigned foehn=0;
    for(auto& [id,c]:defs.all()) if(!c.deferred && isFoehnPool(c)) ++foehn;
    CHECK(!defs.at("HX_CN_CENT_03").deferred && active==600 && foehn==114);
    unsigned epCount=0,epDeferred=0;
    for(const auto& [id,c]:defs.all()) if(epsilon::card(id)) {
        ++epCount;
        if(c.deferred) {++epDeferred;continue;}
        CHECK(net::enabled(c.effect));
        auto packet=net::encode({0,1,Operation::Pick,7,4,1,{id}},&defs);
        net::Sync peer{7,3,3};
        CHECK(packet && peer.accept(1,*packet,HouseState{},&defs));
        CHECK(peer.inbox.front().targets==std::vector<Id>{id});
        CHECK(!peer.accept(1,*packet,HouseState{},&defs));
    }
    CHECK(epCount==133 && epDeferred==0);
    for(auto id:{"HX_E_MIND_09","HX_A_CHR_23","HX_EU_ARM_20","HX_US_ARM_20",
                 "HX_PA_ARM_10","HX_US_SAT_10","HX_A_CHR_14","HX_A_CHR_13","HX_A_AIR_01","HX_U_INT_10",
                 "HX_A_IFV_21","HX_A_CHR_04","HX_PA_CRYO_12","HX_U_INT_02","HX_F_V1P_12","HX_ES_RASH_01","HX_E_STL_03","HX_USR_HERO_01",
                 "HX_EP_YURI_01","HX_F_V1R_17","HX_F_V1P_04","HX_FC_V1P_10"}) {
        auto packet=net::encode({0,1,Operation::Pick,7,4,1,{id}},&defs);
        net::Sync peer{7,3,3};
        CHECK(packet && peer.accept(1,*packet,HouseState{},&defs));
        CHECK(peer.inbox.front().house==1 && peer.inbox.front().targets==std::vector<Id>{id});
        CHECK(!peer.accept(1,*packet,HouseState{},&defs));
    }
    {
        Match m; m.houses=2;
        Game g(m,subset({"HX_U_INT_02"}));
        initPick(g,"HX_U_INT_02");
        CHECK(ui::hidePicks(1,0,g.state()) && !ui::hidePicks(0,0,g.state()));
        CHECK(!ui::hidePicks(0,1,g.session.view(1)));
        auto removed=g.state(); removed.grants.clear();
        CHECK(!ui::hidePicks(1,0,removed));
    }
    {
        Match m;m.houses=2;m.sides={2,2};m.factions={"Epsilon","Epsilon"};
        m.subfactions={"PsiCorps","ScorpionCell"};
        const auto pool=subset({"HX_EP_TNK_01","HX_ES_TNK_01","HX_EH_TNK_01"});
        Game left(m,pool),right(m,pool);
        for(auto* g:{&left,&right}) {
            g->step();g->open();
            CHECK(!g->has("HX_ES_TNK_01") && !g->has("HX_EH_TNK_01"));
            g->pick("HX_EP_TNK_01");
            CHECK(g->session.query(0,Category::Vehicle,"LTNK").healthBP==11500);
            CHECK(g->session.query(1,Category::Vehicle,"LTNK").healthBP==10000);
        }
        m.subfactions[0]="Headquaters";
        Game guard(m,pool);initPick(guard,"HX_EH_TNK_01");
        CHECK(guard.session.query(0,Category::Vehicle,"STNK").healthBP==12000);
        m.subfactions[0]="ScorpionCell";
        Game cell(m,pool);initPick(cell,"HX_ES_TNK_01");
        CHECK(cell.session.query(0,Category::Vehicle,"QTNK").priceBP==8000);
        epsilon::Shields shield;
        for(int i=0;i<6;++i) shield.grant(epsilon::Hunt,10);
        shield.grant(epsilon::Barrier,25,720);
        CHECK(shield.total()==75 && !shield.absorb(20));
        shield.expire(720);shield.expire(27000);
        CHECK(shield.total()==50 && shield.absorb(55)==5);
    }
    for(const char* id:{"HX_S_IRON_01","HX_S_NUK_04","HX_S_NUK_05","HX_S_NUK_06",
            "HX_S_NUK_07","HX_S_NUK_08","HX_S_APC_03","HX_USR_ANTI_01","HX_USR_VOLK_03",
            "HX_USR_HERO_02","HX_USR_HERO_03","HX_LC_MORA_02","HX_LC_MORA_03","HX_LC_MORA_04"}) {
        CHECK(!defs.at(id).deferred && net::enabled(defs.at(id).effect));
        auto packet=net::encode({0,1,Operation::Pick,7,4,1,{id}},&defs);
        net::Sync peer{7,3,3};
        CHECK(packet && peer.accept(1,*packet,HouseState{},&defs));
        CHECK(peer.inbox.front().house==1 && peer.inbox.front().targets==std::vector<Id>{id});
        CHECK(!peer.accept(1,*packet,HouseState{},&defs));
    }
    // 完整通用池均进入联机；阵营限定由核心按席位判定。
    for(auto e:{Effect::ProductionTime,Effect::DefenseTime,Effect::PowerSaving,Effect::CommandAccel,
                Effect::SuperweaponResearch,Effect::SuperweaponPrep,Effect::SuperweaponAccel,
                Effect::AceProduction,Effect::WarBehemoth,Effect::AntiInfantryAmmo,Effect::AntiArmorAmmo,
                Effect::TotalMobilization,Effect::SteelTorrent,Effect::EliteConscription,
                Effect::MedicalProtocol,Effect::NanoRepair,Effect::RapidDeploy,Effect::RadarNetwork,
                Effect::StreakTime,Effect::StreakCost,Effect::BatchProduction,Effect::Immortal,
                Effect::OrePrice,Effect::GlobalPrice,Effect::DoubleVein,Effect::SupplyCrates,
                Effect::FrontlineSupply,Effect::CaptureMCV,Effect::T4Trial,Effect::ReverseEngineering,
                Effect::FateReforge,Effect::CardRefine,Effect::FateAscension,Effect::MirrorProtocol,
                Effect::AllIn,Effect::DeathMarch,Effect::AirSupremacy,Effect::AircraftHealth,
                Effect::AirSuperiority,Effect::CaptureImmunity,Effect::SuperweaponGrant,Effect::CyborgUnlock,
                Effect::CrushImmunity,Effect::CardCopy})
        CHECK(net::enabled(e));
    { // T4 IDs have stable positions on both peers even when a model is unavailable.
        for(const auto& model:runtime::infiltration) {
            Intent pick{0,1,Operation::Pick,2,3,0,{model.id}};
            auto packet=net::encode(pick,&defs);
            net::Sync peer{1,1,1};
            CHECK(packet && peer.accept(0,*packet,HouseState{},&defs));
            CHECK(peer.inbox.front().targets==pick.targets);
        }
        CHECK(!net::encode({0,1,Operation::Pick,2,3,0,{"UNKNOWN"}},&defs));
    }
    { // 目标卡联机编码：卡片索引打包进 token/version 高位
        Intent pick{0,5,Operation::Pick,3,7,1,{"HX_U_ECO_04","HX_U_UNI_06"}};
        CHECK(!net::encode(pick));
        auto packet=net::encode(pick,&catalog);
        CHECK(packet);
        net::Sync sync{0x1234u,1};
        sync.received=1;
        HouseState hs; hs.lastSequence=4;
        CHECK(sync.accept(0,*packet,hs,&catalog));
        CHECK(sync.inbox.size()==1 && sync.inbox[0].token==3 && sync.inbox[0].version==7 &&
              sync.inbox[0].argument==1 && sync.inbox[0].targets==pick.targets);
        net::Sync bad{0x1234u,1}; bad.received=1;
        auto corrupt=*packet; corrupt.code|=3u<<8;
        CHECK(!bad.accept(0,corrupt,hs,&catalog));
        Intent one{0,5,Operation::Pick,3,7,0,{"HX_U_ECO_04"}};
        auto onePacket=net::encode(one,&catalog);
        CHECK(onePacket);
        net::Sync oneSync{0x1234u,1}; oneSync.received=1;
        CHECK(oneSync.accept(0,*onePacket,hs,&catalog));
        CHECK(oneSync.inbox.size()==1 && oneSync.inbox[0].targets.size()==1 &&
              oneSync.inbox[0].targets[0]=="HX_U_ECO_04");
    }
    { // 阵营限定：焚风（side=3）不出现战机相关卡，盟军可出现
        Match sm; sm.houses=2; sm.sides={0,3};
        Catalog ac=subset({"HX_U_UNI_07"});
        CardSession cs(ac,sm);
        std::vector<Facts> w(2); w[0].balance=w[1].balance=100000;
        auto token0=cs.view(0).queue.empty()?0u:0u; (void)token0;
        cs.step(w);
        std::vector<Intent> opens;
        for(House h:{0u,1u}) opens.push_back({h,1,Operation::Open,cs.view(h).queue.front().id,0});
        auto opened=cs.step(w,opens);
        CHECK(opened.results[0].second==Result::Ok && opened.results[1].second==Result::Ok);
        auto has=[&](House h,const Id& id){const auto& c=cs.view(h).offer.choices;return std::find(c.begin(),c.end(),id)!=c.end();};
        CHECK(has(0,"HX_U_UNI_07") && !has(1,"HX_U_UNI_07"));
    }
    Match m; m.houses=3; m.aiMask=4; m.seed=321;
    Game a(m,defs), b(m,defs);
    const auto signature=net::signature(m,defs.fingerprint(),"USA|Russia|AI");
    CHECK(signature!=net::signature(m,defs.fingerprint(),"Russia|USA|AI"));
    net::Sync x{signature,3}, y{signature,3}, bad{signature^1u,3};
    CHECK(!bad.accept(0,x.greeting(),a.state()) && bad.mismatch);
    for(Key version:{5u,7u}) {
        net::Sync outdated{signature,3};
        CHECK(!outdated.accept(0,{net::hello,version,signature,3},a.state()) && outdated.mismatch);
    }
    CHECK(!x.accept(2,x.greeting(),a.state()));
    auto early=net::encode({0,1,Operation::Buy,0,0,1});
    CHECK(early && !x.accept(0,*early,a.state()));
    for(House h:{0u,1u}) {
        CHECK(x.accept(h,y.greeting(),a.state()));
        CHECK(y.accept(1-h,x.greeting(),b.state()));
        CHECK(x.ready()==(h==1));
    }
    CHECK(y.ready() && !net::encode({0,1,Operation::Gift}));
    // Once the handshake is complete, late greetings must not invalidate it.
    CHECK(!x.accept(1,{net::hello,7,signature,3},a.state()) && x.ready());
    // Retransmitted greetings before ready are idempotent and converge symmetrically.
    CHECK(net::helloIntervalFrames>0 && net::handshakeTimeoutFrames>net::helloIntervalFrames);
    net::Sync retrans{signature,3};
    CHECK(retrans.accept(0,y.greeting(),a.state()));
    CHECK(retrans.accept(0,y.greeting(),a.state()) && retrans.received==1 && !retrans.ready() && !retrans.mismatch);
    CHECK(retrans.accept(1,y.greeting(),a.state()) && retrans.ready() && retrans.received==3);
    CHECK(!retrans.accept(0,{net::hello,99,signature^1u,3},a.state()) && retrans.ready() && !retrans.mismatch);
    CHECK(!net::encode({0,1,Operation::Pick,1,1,0,{"unavailable"}}));
    auto tick=[](Game& game,net::Sync& sync) {
        game.session.appendAiCommands(game.facts,sync.inbox);
        auto r=game.step(sync.inbox);
        sync.inbox.clear();
        return r;
    };
    tick(a,x); tick(b,y);
    for(auto op:{Operation::Open,Operation::Reroll,Operation::Pick,Operation::Buy}) {
        std::array<net::Packet,2> packets{};
        for(House h:{0u,1u}) {
            auto& p=a.session.view(h);
            const unsigned arg=op==Operation::Buy?1u:op==Operation::Pick?h:0u;
            auto packet=net::encode({h,p.lastSequence+1,op,p.queue.empty()?0:p.queue.front().id,p.offer.version,arg});
            CHECK(packet);
            packets[h]=*packet;
            CHECK(x.accept(h,*packet,p) && !x.accept(h,*packet,p));
            a.facts[h].nodes[0]=b.facts[h].nodes[0]=true;
        }
        for(House h:{1u,0u}) CHECK(y.accept(h,packets[h],b.session.view(h)));
        auto r=tick(a,x);
        tick(b,y);
        CHECK(a.session.save()==b.session.save());
        for(House h:{0u,1u}) {
            CHECK(r.results.at(h).second==Result::Ok);
            CHECK(a.facts[h].balance==b.facts[h].balance);
            CHECK(!y.accept(h,packets[h],b.session.view(h)));
            if(op==Operation::Buy) CHECK(r.cashDelta[h]==-7500);
        }
    }
    CHECK(a.session.view(2).lastSequence>=2);
    auto stale=net::encode({0,a.state().lastSequence+1,Operation::Open,99999,0});
    CHECK(stale && x.accept(0,*stale,a.state()));
    CHECK(tick(a,x).results.at(0).second==Result::Stale);

    { // 跨玩家选目标卡联机编码：targetHouse 编进 code 位 10–13（位13为有效标志），含 0 席位边界与负例
        CHECK(net::enabled(Effect::CardStrip) && net::enabled(Effect::CardStripRare) && net::enabled(Effect::FateGift));
        for(int th : {0, 3, 7}) {
            Intent pick{2,5,Operation::Pick,7,9,1,{"HX_U_ECO_04"}};
            pick.targetHouse=th;
            auto packet=net::encode(pick,&catalog);
            CHECK(packet && (packet->code&0x2000u) && !(packet->code&0xc000u));
            net::Sync sync; sync.humans=sync.received=(1u<<2);
            HouseState hs; hs.lastSequence=4;
            CHECK(sync.accept(2,*packet,hs,&catalog));
            CHECK(sync.inbox.size()==1 && sync.inbox[0].targetHouse==th &&
                  sync.inbox[0].targets==std::vector<Id>{"HX_U_ECO_04"} &&
                  sync.inbox[0].token==7 && sync.inbox[0].version==9 && sync.inbox[0].argument==1);
        }
        // 命运馈赠只带 targetHouse、targets 为空也可编码解码
        {
            Intent giftPick{0,5,Operation::Pick,11,12,0,{}}; giftPick.targetHouse=1;
            auto packet=net::encode(giftPick,&catalog);
            net::Sync sync; sync.humans=sync.received=1; HouseState hs; hs.lastSequence=4;
            CHECK(packet && sync.accept(0,*packet,hs,&catalog));
            CHECK(sync.inbox.front().targetHouse==1 && sync.inbox.front().targets.empty());
        }
        for(int badTh : {-2, 8, 99}) {
            Intent badHouseCmd{0,1,Operation::Pick,1,1,0,{"HX_U_ECO_04"}}; badHouseCmd.targetHouse=badTh;
            CHECK(!net::encode(badHouseCmd,&catalog));
        }
        {
            Intent nonPick{0,1,Operation::Open,1,1,0,{}}; nonPick.targetHouse=1;
            CHECK(!net::encode(nonPick,&catalog));
            Intent openOk{0,1,Operation::Pick,1,1,0,{"HX_U_ECO_04"}}; // targetHouse=-1 不置有效位
            auto plain=net::encode(openOk,&catalog);
            CHECK(plain && !(plain->code&0x3c00u));
            net::Sync badSync; badSync.humans=badSync.received=1; HouseState hs;
            auto tamper=*plain; tamper.code|=0x0400u; // 无有效位却置席位列号位
            CHECK(!badSync.accept(0,tamper,hs,&catalog));
            auto tamperHigh=*plain; tamperHigh.code|=0x4000u;
            CHECK(!badSync.accept(0,tamperHigh,hs,&catalog));
            // 构造 op=Open 且带 targetFlag 的包
            net::Packet forged=*plain; forged.code=net::tag|(Key(Operation::Open)<<4)|0x2000u;
            CHECK(!badSync.accept(0,forged,hs,&catalog));
        }
        // 双端经 NetworkDraft 编码/解码后执行同一跨玩家 Pick 结果完全一致（单机与联机共用核心结算）
        auto crossDefs=subset({"HX_U_ECO_04","HX_U_ARM_11","HX_U_DRF_13"});
        Match crossMatch; crossMatch.houses=2; crossMatch.testMode=true; crossMatch.seed=77;
        Game sa(crossMatch,crossDefs), sb(crossMatch,crossDefs);
        for(Game* gptr:{&sa,&sb}) {
            draftFor(*gptr,1,"HX_U_ECO_04");
            draftFor(*gptr,1,"HX_U_ARM_11");
            openForNewCard(*gptr,0,"HX_U_DRF_13");
        }
        CHECK(sa.session.save()==sb.session.save());
        const unsigned slot=slotOf(sa,0,"HX_U_DRF_13");
        const auto& st=sa.session.view(0);
        Intent crossPick{0,st.lastSequence+1,Operation::Pick,st.queue.front().id,st.offer.version,slot,{"HX_U_ECO_04"}};
        crossPick.targetHouse=1;
        auto pkt=net::encode(crossPick,&crossDefs);
        CHECK(pkt);
        net::Sync syncA, syncB; syncA.humans=syncA.received=1; syncB.humans=syncB.received=1;
        CHECK(syncA.accept(0,*pkt,sa.session.view(0),&crossDefs) && syncB.accept(0,*pkt,sb.session.view(0),&crossDefs));
        CHECK(syncA.inbox.at(0).targetHouse==1 && syncB.inbox.at(0).targetHouse==1);
        auto ra=sa.session.step(sa.facts,syncA.inbox);
        auto rb=sb.session.step(sb.facts,syncB.inbox);
        CHECK(ra.results.at(0).second==Result::Ok && rb.results.at(0).second==Result::Ok);
        CHECK(sa.session.save()==sb.session.save() && !holdsCard(sa.session,1,"HX_U_ECO_04"));

        // Both strip effects must reject a hidden card even when sent directly over the network.
        auto protectedDefs=subset({"HX_U_ECO_04","HX_U_INT_02","HX_U_DRF_13","HX_U_STR_26"});
        for(const Id stripId:{"HX_U_DRF_13","HX_U_STR_26"}) {
            Game guarded(crossMatch,protectedDefs);
            draftFor(guarded,1,"HX_U_ECO_04");
            draftFor(guarded,1,"HX_U_INT_02");
            openForNewCard(guarded,0,stripId);
            auto choices=guarded.session.crossChoicesFor(0,stripId,&guarded.facts);
            CHECK(choices.size()==1 && crossHas(choices,1,"HX_U_INT_02"));
            const auto pickSlot=slotOf(guarded,0,stripId);
            const auto& view=guarded.session.view(0);
            Intent hidden{0,view.lastSequence+1,Operation::Pick,view.queue.front().id,view.offer.version,pickSlot,{"HX_U_ECO_04"}};
            hidden.targetHouse=1;
            auto packet=net::encode(hidden,&protectedDefs);
            net::Sync sync;
            sync.humans=sync.received=1;
            CHECK(packet && sync.accept(0,*packet,view,&protectedDefs));
            auto rejected=guarded.session.step(guarded.facts,sync.inbox);
            CHECK(rejected.results.at(0).second==Result::Invalid);
            stepIntent(guarded,0,Operation::Pick,pickSlot,{"HX_U_INT_02"},1);
            choices=guarded.session.crossChoicesFor(0,stripId,&guarded.facts);
            CHECK(choices.size()==1 && crossHas(choices,1,"HX_U_ECO_04"));
        }

        // A self-targeted packet must fail even when it bypasses the panel.
        auto giftDefs=subset({"HX_U_ECO_04","HX_U_UNI_06","HX_U_ECO_05","HX_U_DRF_14","HX_U_DRF_13","HX_U_ARM_11"});
        Game giftGame(crossMatch,giftDefs);
        openForNewCard(giftGame,0,"HX_U_DRF_14");
        const auto& giver=giftGame.session.view(0);
        Intent giftPick{0,giver.lastSequence+1,Operation::Pick,giver.queue.front().id,
                        giver.offer.version,slotOf(giftGame,0,"HX_U_DRF_14")};
        giftPick.targetHouse=0;
        auto giftPacket=net::encode(giftPick,&giftDefs);
        CHECK(giftPacket);
        net::Sync giftSync;
        giftSync.humans=giftSync.received=1;
        CHECK(giftSync.accept(0,*giftPacket,giver,&giftDefs));
        CHECK(giftGame.session.step(giftGame.facts,giftSync.inbox).results.at(0).second==Result::Invalid);
        CHECK(!holdsCard(giftGame.session,0,"HX_U_DRF_14"));
    }
}
void replayRecording(std::istream& f) {
    std::string tag; f >> tag;
    if(tag.size()<4 || tag.substr(0,3)!="HXF" || tag.size()>5)
        throw std::runtime_error("bad recording header");
    const int format=std::stoi(tag.substr(3));
    if(format!=18 && format!=19) throw std::runtime_error("bad recording format");
    const bool online=format==19;
    auto defs=catalog;
    if(tag!="HXF1") {
        bool mcv=false;
        f>>mcv;
        int side=-1;
        if(tag!="HXF2") f>>side;
        defs.restrictTo([&](const Card& c){return online ? net::enabled(c.effect) : runtime::available(c.effect,mcv,side,format);});
    }
    std::uint32_t seed = 0, houses = 0, fp = 0; size_t cards = 0;
    f >> seed >> houses >> fp >> cards;
    CHECK(fp == defs.fingerprint() && cards == defs.all().size());
    Match m; m.seed = seed; m.houses = houses;
    if(format>=5) { f>>m.infantryOnly; CHECK(f); }
    m.legacyPurchases=format<7;
    if(!m.legacyPurchases) { f>>m.aiMask; CHECK(f); }
    if(format>=12) CHECK(recording::readSeats(f,m));
    unsigned testFlag=0;
    if(!(f>>m.extraTimeCards>>m.buyRounds>>m.initialRerolls>>testFlag)) throw std::runtime_error("bad match params header");
    m.testMode=testFlag!=0;
    CardSession session(defs, m);
    std::string line; int frames = 0; bool matched = false;
    std::vector<Intent> pending;
    while (std::getline(f, line)) {
        std::istringstream in(line);
        std::string kind; in >> kind;
        if (kind == "C") {
            Frame frame; int n;
            in >> frame >> n;
            pending.clear();
            for (int i = 0; i < n; ++i) {
                Intent it; int op = 0, targetCount = 0;
                in >> it.house >> it.sequence >> op >> it.argument >> it.token >> it.version;
                if(format>=2) in >> it.targetX >> it.targetY;
                in >> targetCount;
                CHECK(in && targetCount>=0 && targetCount<=64);
                it.op = static_cast<Operation>(op);
                for (int t = 0; t < targetCount; ++t) { std::string target; in >> target; it.targets.push_back(target); }
                in >> it.targetHouse;
                CHECK(in && it.targetHouse >= -1 && it.targetHouse < 8);
                pending.push_back(std::move(it));
            }
        } else if (kind == "F") {
            Frame frame; int n;
            in >> frame >> n;
            CHECK(n == int(houses));
            std::vector<Facts> facts(n);
            for (int h = 0; h < n; ++h) {
                int active, team, nodes, lossCount; long long balance;
                in >> active >> team >> balance >> nodes;
                if(tag!="HXF1") in >> facts[h].initialBaseKilled;
                in >> lossCount;
                CHECK(in && lossCount>=0);
                facts[h].active = active != 0; facts[h].team = team; facts[h].balance = balance;
                for (int i = 0; i < 3; ++i) facts[h].nodes[i] = ((nodes >> i) & 1) != 0;
                for (int l = 0; l < lossCount; ++l) {
                    Loss loss; int building, aircraft, fighter, epic, t3;
                    in >> building >> loss.maximumHealth >> loss.paid >> loss.x >> loss.y
                       >> aircraft >> fighter >> epic >> t3 >> loss.type;
                    if(format>=8) in>>loss.marchOnly;
                    if(format>=12) in>>loss.infantry;
                    loss.building = building != 0; loss.aircraft = aircraft != 0;
                    loss.fighter = fighter != 0; loss.epic = epic != 0; loss.t3 = t3 != 0;
                    facts[h].losses.push_back(loss);
                }
                if(format>=4) {
                    int count=0;
                    in>>count;
                    CHECK(in && count>=0 && count<=65536);
                    for(int i=0;i<count;++i) {
                        Kill k;
                        in>>k.building>>k.cost>>k.t3>>k.epic>>k.type;
                        CHECK(in && k.cost>=0);
                        facts[h].kills.push_back(k);
                    }
                }
                if(format>=6) {
                    auto& entry=facts[h];
                    int items=0;
                    in>>entry.income>>items;
                    CHECK(in && items>=0 && items<=65536);
                    entry.unloads.resize(items);
                    for(auto& u:entry.unloads) {
                        in>>u.baseValue>>u.full>>u.miner>>u.loadValue;
                        if(format>=14) in>>u.mite;
                    }
                    for(auto* list:{&entry.t4Options,&entry.mirrorable}) {
                        in>>items;
                        CHECK(in && items>=0 && items<=256);
                        list->resize(items);
                        for(auto& id:*list) in>>id;
                    }
                    if(format>=10) {
                        in>>items;
                        CHECK(in && items>=0 && items<=256);
                        entry.copyable.resize(items);
                        for(auto& id:entry.copyable) in>>id;
                        if(format>=14) for(auto* set:{&entry.fielded,&entry.buildable}) {
                            in>>items; CHECK(in && items>=0 && items<=1024);
                            for(int j=0;j<items;++j) {Id model; in>>model; set->insert(model);}
                        }
                    }
                }
            }
            CHECK(in && session.frame()+1 == frame);
            session.step(facts, std::move(pending));
            pending.clear();
            ++frames;
        } else if (kind == "D") {
            std::string hexDigest; Frame frame;
            in >> hexDigest >> frame;
            const std::uint32_t digest = static_cast<std::uint32_t>(std::stoul(hexDigest, nullptr, 16));
            const auto got = stateDigest(session.save());
            if (got != digest) {
                std::cerr << "digest mismatch at frame=" << frame << " recorded=" << std::hex << digest
                          << " replay=" << got << std::dec << " sessionFrame=" << session.frame()
                          << " queue=" << session.view(0).queue.size() << "\n";
            }
            CHECK(got == digest);
            matched = true;
        }
    }
    CHECK(frames > 0 && matched);
}
void replayRecording() {
    std::ifstream f(replayPath);
    if (!f) throw std::runtime_error("cannot open recording " + replayPath);
    replayRecording(f);
}
void displaySuite() {
    using namespace hxdisplay;
    Health hp{135,135,135}, pool{148,148,135};
    Api api{1,sizeof(Api),[](void* obj,Health* value) -> int32_t {
        *value=*static_cast<Health*>(obj);
        return 1;
    },[](void*,int32_t frames) -> int32_t { return estimate(frames,1000); }};
    CHECK(!has_rangeDetails(&api));
    api.rangeDetails=[](void*,int32_t* lo,int32_t* rider) { *lo=0; *rider=6*256; };
    CHECK(has_rangeDetails(&api));
    api.size=offsetof(Api,rangeDetails);
    CHECK(!has_rangeDetails(&api));
    api.size=sizeof(Api);
    CHECK(!read(nullptr,&pool,hp) && hp.maximum==135);
    CHECK(!read(&api,nullptr,hp));
    CHECK(read(&api,&pool,hp) && hp.maximum==148 && hp.maximum-hp.base==13);
    pool.current=71;
    CHECK(read(&api,&pool,hp) && hp.current==71 && hp.maximum==148);
    pool.current=150;
    CHECK(!read(&api,&pool,hp) && hp.current==71);
    CHECK(seconds(&api,&pool,260)==2 && seconds(nullptr,&pool,260)==17);
    CHECK(estimate(260,8000)==14 && estimate(54,1000)==1);
    CHECK(estimate(269,10000)==17 && estimate(0,1000)==0);
    CHECK(estimate(160,14000)==15);
    api.drain=[](int32_t native)->int32_t{return runtime::powerDrain(native,7500);};
    CHECK(drain(&api,100)==75 && drain(&api,-100)==-100);
    api.typedDrain=[](void*,int32_t native)->int32_t{return runtime::powerDrain(native,3750);};
    CHECK(drain(&api,200,&pool)==75);
    api.size=offsetof(Api,typedDrain);
    CHECK(drain(&api,200,&pool)==150);
    api.size=offsetof(Api,drain);
    CHECK(compatible(&api) && drain(&api,100)==100 && seconds(&api,&pool,260)==2);
    api.version=2;
    CHECK(!compatible(&api) && seconds(&api,&pool,260)==17);
    api.version=1;
    api.size=4;
    CHECK(!compatible(&api));
    api.size=sizeof(Api);
    api.seconds=[](void*,int32_t) -> int32_t { return -1; };
    CHECK(seconds(&api,&pool,260)==17);
    api.ranges=[](void*,int32_t*,int32_t*){};
    api.shield=[](void*,int32_t*)->int32_t{return 1;};
    api.support=[](void*,int32_t,int32_t*)->int32_t{return 1;};
    api.healthVisible=[](void*)->int32_t{return 0;};
    api.fieldRadius=[](void*)->int32_t{return 4;};
    api.buildLimit=[](void* house,void* type,int32_t native)->int32_t {
        return *static_cast<int*>(house) ? *static_cast<int*>(type) : native;
    };
#define CHECK_FIELD(member) do { \
    api.size=offsetof(Api,member); CHECK(!has_##member(&api)); \
    api.size+=sizeof(api.member)-1; CHECK(!has_##member(&api)); \
    ++api.size; CHECK(has_##member(&api)); \
    auto callback=api.member; api.member=nullptr; CHECK(!has_##member(&api)); api.member=callback; \
} while(false)
    CHECK_FIELD(drain); CHECK_FIELD(typedDrain); CHECK_FIELD(ranges);
    CHECK_FIELD(shield); CHECK_FIELD(support); CHECK_FIELD(healthVisible); CHECK_FIELD(fieldRadius);
    CHECK_FIELD(buildLimit);
#undef CHECK_FIELD
    int holder=1, other=0, cap=2;
    CHECK(buildLimit(nullptr,&holder,&cap,1)==1);
    api.size=offsetof(Api,buildLimit);
    CHECK(buildLimit(&api,&holder,&cap,1)==1);
    api.size=sizeof(Api);
    CHECK(buildLimit(&api,&other,&cap,1)==1 && buildLimit(&api,&holder,&cap,1)==2);
    CHECK(buildLimit(&api,nullptr,&cap,-2)==-2 && buildLimit(&api,&holder,nullptr,1)==1);
    cap=4;
    CHECK(buildLimit(&api,&holder,&cap,4)==4); // fixed clone: no second addition
    CHECK(BQ_Remaining(4,2,1,1,0,50)==2); // factory object already counted
    CHECK(BQ_Remaining(4,2,2,1,1,50)==0); // plus one queued and one local
    CHECK(BQ_Remaining(-2,2,0,0,0,50)==0 && BQ_Remaining(0,3,0,0,0,50)==50);
    api.size=offsetof(Api,healthVisible);
    CHECK(healthVisible(&api,&pool) && !fieldRadius(&api,&pool));
    api.size=sizeof(Api);
    CHECK(!healthVisible(&api,&pool) && fieldRadius(&api,&pool)==4);
    api.health=nullptr;
    CHECK(!compatible(&api));
}

void runtimeSuite() {
    {
        struct Point {int X,Y,Z;};
        const Point impact{100,200,300};
        const auto sky=runtime::cloudOrigin(impact,480);
        CHECK(sky.X==impact.X && sky.Y==impact.Y && sky.Z==780 && impact.Z==300);
        struct Hit {Key id; const char* visual;};
        std::vector<Hit> fringe{{10,"BLIMPEXP"},{11,"BLIMPEXP"}};
        runtime::removeNativeHit(fringe,10);
        CHECK(fringe.size()==1 && fringe.front().id==11);
        runtime::removeNativeHit(fringe,11);
        CHECK(fringe.empty());
        const auto disk=runtime::diskOffsets(4);
        CHECK(disk.size()==49 && runtime::diskOffsets(3).size()==29);
        for(int x=-5;x<=5;++x) for(int y=-5;y<=5;++y)
            CHECK(std::count(disk.begin(),disk.end(),std::make_pair(x,y))==(x*x+y*y<=16?1:0));
        for(int duration:{30,45,67,90}) {
            int hits=0,next=60,end=60+duration;
            bool retained=true;
            for(int now=0;now<=end;++now) {
                CHECK((retained && runtime::fireVisible(now,60,end))==(now>=60 && now<end));
                if(now<end && now>=next) {
                    ++hits; next=now+15;
                    retained=runtime::keepZone(true,now,next,end);
                }
            }
            CHECK(hits==(duration+14)/15 && !runtime::keepZone(true,end,next,end));
            CHECK(!runtime::keepZone(false,end-1,next,end));
        }
        CHECK(!runtime::sufferedLoss(100,100) && !runtime::sufferedLoss(80,100));
        CHECK(runtime::sufferedLoss(100,80) && runtime::sufferedLoss(10,0));
        runtime::CombatFeedback fx;
        fx.add({1,10,20,420,0,30,"YURICNTL"});
        fx.add({1,11,21,421,0,36,"YURICNTL"});
        CHECK(fx.flashes.size()==1 && fx.flashes[0].end==36 && fx.flashes[0].z==420);
        fx.add({2,10,20,420,0,30,"YURICNTL"});
        fx.add({1,10,20,420,0,20,"FINPIFF"});
        CHECK(fx.flashes.size()==3);
        fx.prune(30); CHECK(fx.flashes.size()==1);
        for(Key i=1;i<=300;++i) fx.add({i,1,2,3,36,55,"FINPIFF"});
        CHECK(fx.flashes.size()==256);
        fx.prune(55); CHECK(fx.flashes.empty());
        runtime::ImpactSounds sounds;
        CHECK(sounds.allow(1,1,10,10) && !sounds.allow(1,2,14,10));
        CHECK(!sounds.allow(5,1,20,20) && sounds.allow(6,1,10,10));
        CHECK(sounds.allow(6,2,20,10) && sounds.allow(6,3,30,10) && sounds.allow(6,4,40,10));
        CHECK(!sounds.allow(6,5,50,10));
    }
    CHECK(runtime::isNativeSelfKillDamage(100,100,150,true,true,true,false));
    CHECK(runtime::isNativeSelfKillDamage(100,100,150,true,true,false,true));
    CHECK(!runtime::isNativeSelfKillDamage(99,100,150,true,true,true,true));
    CHECK(!runtime::isNativeSelfKillDamage(100,100,150,false,true,true,true));
    CHECK(!runtime::isNativeSelfKillDamage(100,100,150,true,false,true,true));
    CHECK(!runtime::isNativeSelfKillDamage(100,100,150,true,true,false,false));
    CHECK(!runtime::isNativeSelfKillDamage(100,100,0,true,true,true,true));
    CHECK(!runtime::isNativeSelfKillDamage(100,0,100,true,true,true,true));
    runtime::RadarWatch watch;
    CHECK(!watch.probeDue(0) && watch.firstReveal(42));
    CHECK(!watch.probeDue(42) && watch.probeDue(43) && !watch.probeDue(44));
    CHECK(watch.probeDue(58));
    for(Frame f=43;f<4500;++f) CHECK(!watch.firstReveal(f));
    CHECK(runtime::available(Effect::AircraftHealth,true,0) && !runtime::available(Effect::AircraftHealth,true,3));
    CHECK(!runtime::available(Effect::ProductionTime,true,0,2));
    CHECK(runtime::available(Effect::ProductionTime,true,0));
    CHECK(runtime::trainVeteran(true,true,true,53) && !runtime::trainVeteran(true,true,false,53));
    CHECK(!runtime::trainVeteran(true,false,true,23) && !runtime::trainVeteran(false,true,true,0));
    CHECK(runtime::orderBP(8000,true,true)==1000 && runtime::orderBP(10000,true,true)==10000);
    CHECK(runtime::orderBP(8000,false,true)==8000 && runtime::orderBP(8000,true,false)==8000);
    for(int rate : {1,2,4,6,10,25,255}) for(int bp : {1000,7000,8000,10000}) {
        int total=0;
        for(int step=0;step<54;++step) total+=runtime::stageDuration(rate,step,bp);
        CHECK(total==std::max(54,(rate*54*bp+5000)/10000));
    }
    CHECK(runtime::fortification(true,false,false) && runtime::fortification(false,true,false));
    CHECK(runtime::fortification(false,false,true) && !runtime::fortification(false,false,false));
    int mixed=0;
    for(int step=0;step<54;++step) {
        const int nativeRate=step>=15 && step<35 ? 9:4;
        mixed+=runtime::stageDuration(nativeRate,step,8000);
    }
    CHECK(mixed==253); // 34 normal and 20 low-power steps, once at 80%.
    CHECK(runtime::freshStage(4,4,3,1) && runtime::freshStage(9,9,8,1));
    CHECK(!runtime::freshStage(4,4,2,1) && !runtime::freshStage(4,1,0,1));
    CHECK(!runtime::freshStage(4,4,3,4));
    for(int rate : {2,4,6,10,25,255}) for(int bp : {10001,12000,14000,20000}) {
        int total=0;
        for(int step=0;step<54;++step) total+=runtime::stageDuration(rate,step,bp);
        CHECK(total==runtime::orderFrames(rate,bp));
    }
    CHECK(runtime::stageDuration(4,0,10000)==4 && runtime::stageDuration(4,0,14000)==6);
    CHECK(runtime::freshSlowStage(4,4,3,6) && !runtime::freshSlowStage(4,6,5,6));
    CHECK(!runtime::freshSlowStage(4,4,2,6) && !runtime::freshSlowStage(4,4,3,4));
    for(int rate=1;rate<=20;++rate) for(int bp:{1,100,1000,2000,3000,7500,8000,9999,10000}) {
        int ticks=0, wallet=1000, remaining=403;
        auto cost=[](int stage,int balance){return balance/(54-stage);};
        auto pay=[&](int due){if(wallet<due) return false; wallet-=due;return true;};
        for(int stage=0;stage<54;++stage) {
            int end=runtime::prepaidEnd(rate,stage,bp);
            CHECK(end>=stage && end<54);
            stage=runtime::prepay(stage,end,remaining,cost,pay);
            ticks+=runtime::stageDuration(rate,stage,bp);
            const int due=cost(stage,remaining);
            CHECK(pay(due));
            remaining-=due;
        }
        CHECK(ticks==runtime::orderFrames(rate,bp) && remaining==0 && wallet==597);
    }
    int outstanding=400;
    CHECK(runtime::prepay(0,4,outstanding,[](int,int){return 7;},[](int){return false;})==0);
    CHECK(outstanding==400 && runtime::orderFrames(4,1000)==22);
    std::wstring hint=L"Tower\n$500\n\uE00201:09";
    CHECK(runtime::tooltipSeconds(hint)==69);
    runtime::putSeconds(hint.data()+hint.size()-5,11);
    CHECK(hint==L"Tower\n$500\n\uE00200:11");
    CHECK(runtime::tooltipSeconds(L"Other 00:22")==-1);
    CHECK(runtime::tooltipSeconds(L"x\uE00200:60")==-1);
    CHECK(runtime::tooltipSeconds(L"")==-1);
    CHECK(runtime::stageDuration(4,54,8000)==4);
    CHECK(runtime::stageDuration(0,0,8000)==0);
    Match m;
    m.houses=2; m.seed=522734;
    Game g(m, subset({"HX_U_INT_01","HX_U_PRO_02","HX_U_SPC_10"}));
    g.step(); g.open();
    g.pick("HX_U_INT_01");
    CHECK(g.session.query(0,Category::Other).radarFull && g.session.query(0,Category::Other).radarImmune);
    CHECK(!g.session.query(1,Category::Other).radarFull);
    g.until(TimeBeatFrames[1]); g.open();
    g.pick("HX_U_PRO_02");
    CHECK(g.session.query(0,Category::Defense).buildTimeBP==8000);
    CHECK(g.session.query(0,Category::Building).buildTimeBP==10000);
    reliefToken(g); g.open();
    CHECK(g.has("HX_U_SPC_10"));
    // Two synchronized captures contend for the one irreversible placement.
    // The other player's purchase survives and the effective command replay is exact.
    {
        Match match; match.houses=3;
        Game both(match,subset({"HX_U_INT_01","HX_U_SPC_10"}));
        both.step();
        auto act=[&](House h,Operation op) {
            const auto& s=both.session.view(h);
            return Intent{h,s.lastSequence+1,op,s.queue.front().id,s.offer.version,0};
        };
        both.step({act(0,Operation::Open),act(1,Operation::Open)});
        both.step({act(0,Operation::Pick),act(1,Operation::Pick)});
        both.facts[0].initialBaseKilled=both.facts[1].initialBaseKilled=true;
        both.step();
        both.step({act(0,Operation::Open),act(1,Operation::Open)});
        for(House h:{0u,1u}) CHECK(both.session.view(h).offer.choices.front()=="HX_U_SPC_10");
        struct CapturePort:WorldPort {
            int spawned=0;
            std::vector<Facts> read(Frame) const override {
                std::vector<Facts> f(3); f[2].balance=7500; f[2].nodes[0]=true; return f;
            }
            bool tryCommit(Frame,const Report& r) override {
                House bad=3;
                if(!runtime::supportedBatch(r,3,&bad)) { rejectedSeat=bad; return false; }
                CHECK(r.cashDelta[2]==-7500 && r.events.size()==1 && r.events.front().house==0);
                ++spawned;
                return true;
            }
        } portA,portB;
        std::vector<Intent> cmds{act(1,Operation::Pick),{2,1,Operation::Buy,0,0,1},act(0,Operation::Pick)}, refused;
        FrameDriver a(both.session),b(both.session);
        Frame n=both.session.frame()+1;
        CHECK(a.advanceIsolated(n,portA,cmds,refused)==Advance::Applied);
        CHECK(portA.spawned==1 && refused.size()==1 && refused[0].house==1);
        CHECK(a.current().view(1).offer.version==both.session.view(1).offer.version);
        CHECK(b.advance(n,portB,cmds)==Advance::Applied && a.current().save()==b.current().save());
    }
    struct Port:WorldPort {
        bool accept=false;
        int spawned=0;
        std::vector<Facts> read(Frame) const override {return std::vector<Facts>(2);}
        bool tryCommit(Frame,const Report& r) override {
            CHECK(runtime::supportedBatch(r,2));
            CHECK(r.events.size()==1 && r.events.front().count==1);
            if(!accept) return false;
            ++spawned;
            return true;
        }
    } port;
    const auto& st=g.state();
    const Intent pick{0,st.lastSequence+1,Operation::Pick,st.queue.front().id,st.offer.version,0,{}};
    const Frame next=g.session.frame()+1;
    FrameDriver d(g.session);
    CHECK(d.advance(next,port,{pick})==Advance::Rejected);
    CHECK(port.spawned==0 && d.current().save()==g.session.save());
    struct NoSpace:WorldPort {
        int commits=0;
        std::vector<Facts> read(Frame) const override {
            std::vector<Facts> f(2); f[1].balance=7500; f[1].nodes[0]=true; return f;
        }
        bool tryCommit(Frame,const Report& r) override {
            if (!r.events.empty()) { rejectedSeat=r.events.front().house; return false; }
            CHECK(r.cashDelta[1]==-7500);
            ++commits;
            return true;
        }
    } blocked;
    Intent buy{1,1,Operation::Buy,0,0,1};
    std::vector<Intent> commands{buy,pick}, failed;
    FrameDriver isolated(g.session), reference(g.session);
    CHECK(isolated.advanceIsolated(next,blocked,commands,failed)==Advance::Applied);
    CHECK(commands.size()==1 && commands[0].house==1 && failed.size()==1 && failed[0].house==0);
    CHECK(blocked.commits==1 && reference.advance(next,blocked,{buy})==Advance::Applied);
    CHECK(isolated.current().save()==reference.current().save());
    port.accept=true;
    CHECK(d.advance(next,port,{pick})==Advance::Applied);
    CHECK(d.advance(next,port,{pick})==Advance::Duplicate && port.spawned==1);
    CHECK(d.current().view(0).queue.empty());
    for(int side=0;side<4;++side) {
        std::set<Id> foreign;
        for(int roll=0;roll<3;++roll) {
            auto* id=runtime::foreignVehicle(side,roll);
            foreign.insert(id);
            int matches=0;
            for(const auto& origin:runtime::capturedOrigins)
                if(std::string_view(id)==origin.vehicle && origin.yard[0] && origin.country[0]) ++matches;
            CHECK(matches==1);
        }
        CHECK(foreign.size()==3 && !foreign.count(runtime::baseVehicles[side]));
    }
    Report bad; bad.cashDelta={100,0}; bad.events.push_back({0,"unknown"});
    CHECK(!runtime::supportedBatch(bad,2));
    auto defs=catalog;
    defs.restrictTo([](const Card& c){return runtime::binding(c.effect)!=nullptr;});
    CHECK(!defs.at("HX_U_ECO_01").deferred && !defs.at("HX_U_INT_01").deferred);
    CHECK(!CardSession(defs,m).restore(g.session.save()));
    for(unsigned seed=1;seed<=100;++seed) {
        m.seed=seed; Game x(m,defs); x.step(); x.open();
        for(int pass=0;pass<3;++pass) {
            if(pass) x.act(Operation::Reroll);
            auto v=ui::present(x.session,defs,0,1000);
            CHECK(v.cards.size()==3);
            for(const auto& c:v.cards) CHECK(!c.title.empty() && !c.summary.empty() &&
                (!defs.all().count(c.id) || !defs.at(c.id).deferred));
        }
    }
}

void panelSuite() {
    CHECK(!hxpause::stop(hxpause::Inactive,false,false));
    CHECK(!hxpause::stop(hxpause::Online,false,false));
    CHECK(hxpause::stop(hxpause::Hold,false,false));
    CHECK(hxpause::stop(hxpause::Inactive,true,false)); // F5 survives closing the panel
    CHECK(!hxpause::stop(hxpause::Step,true,false));
    CHECK(!hxpause::stop(hxpause::Hold,true,true));
    Match m; m.houses=2;
    Game g(m); g.step();
    g.facts[1].nodes[0]=true;
    auto v=ui::present(g.session,catalog,1,7500,&g.facts[1]);
    auto l=ui::layout({0,0,1280,720},0);
    ui::Controller panel; panel.visible=true;
    panel.click(v,l,l.buy[1].x+4,l.buy[1].y+4);
    CHECK(!panel.pending);
    panel.click(v,l,l.buy[0].x+4,l.buy[0].y+4);
    CHECK(panel.pending && panel.pending->house==1 && panel.pending->op==Operation::Buy);
    auto stalled=panel;
    for(int i=0;i<3;++i) CHECK(stalled.draftPause(false,true)==hxpause::Step);
    CHECK(stalled.draftPause(false,true)==hxpause::Hold && !stalled.pending);
    stalled.click(v,l,l.close.x+1,l.close.y+1);
    CHECK(!stalled.visible);
    CHECK(panel.draftPause(false,true)==hxpause::Step);
    g.step({*panel.pending}); panel.pending.reset();
    CHECK(g.session.view(1).queue.size()==2 && g.state().queue.size()==1);
    g.open();
    auto defs=catalog;
    defs.restrictTo([](const Card& c){return runtime::binding(c.effect)!=nullptr;});
    Game filtered(m,defs); filtered.step(); filtered.open();
    v=ui::present(filtered.session,defs,0,10000);
    panel.select(v,0);
    CHECK(!panel.pending);
    auto stale=v; ++stale.version;
    CHECK(!panel.submit(stale,Operation::Pick));
    panel.select(v,1); panel.close();
    CHECK(!panel.pending && panel.selected==-1);
    panel.select(v,1);
    CHECK(panel.submit(v,Operation::Pick) && !panel.submit(v,Operation::Pick));
    CHECK(panel.pending->argument==1 && panel.pending->version==v.version && panel.pending->token==v.token);
    filtered.step({*panel.pending});
    panel.pending.reset();
    const auto committed=ui::picked(filtered.state(),defs,{});
    CHECK(committed.size()==1 && committed.front().face.id==v.cards[1].id);
    CHECK(ui::picked(filtered.session.view(1),defs,{}).empty());
    const auto withScout=ui::picked(filtered.state(),defs,{{ui::tacticFace("B01-C",Rarity::Common),999}});
    CHECK(withScout.size()==2 && withScout.front().face.title=="坦克杀手" &&
          withScout.front().face.summary.find("5%")!=std::string::npos);
    panel.visible=true;
    panel.select(v,2);
    ui::Notice cue;
    CHECK(!cue.observe(0,0) && cue.observe(1,0) && cue.bright(5999));
    CHECK(!cue.observe(1,6000) && !cue.bright(6000) && cue.observe(2,7000));
    CHECK(!cue.observe(1,7010) && !cue.observe(0,7011) && !cue.bright(7012));
    auto board=ui::scoreboard({0,0,1280,720},2);
    panel.peek(true);panel.peek(true);
    CHECK(panel.draftPause(false,true)==hxpause::Hold);
    CHECK(panel.collection.held && panel.collection.visible && panel.visible);
    panel.peek(false);
    CHECK(panel.visible && !panel.collection.visible && panel.selected==2);
    panel.click(v,l,l.collection.x+1,l.collection.y+1);
    CHECK(panel.collection.visible);
    CHECK(panel.draftPause(false,true)==hxpause::Hold);
    auto next=board.nextPage;
    for(int i=0;i<3;++i) panel.click(v,board,next.x,next.y,25);
    CHECK(panel.collection.page==2 && !panel.submit(v,Operation::Buy,1));
    panel.click(v,board,board.sortToggle.x+2,board.sortToggle.y+2,25);
    CHECK(panel.collection.sortByRarity && panel.collection.page==0);
    panel.click(v,board,board.sortToggle.x+2,board.sortToggle.y+2,25);
    CHECK(!panel.collection.sortByRarity);
    CHECK(!panel.submit(v,Operation::Pick));
    {
        std::vector<ui::Picked> pin(3);
        pin[0].face.rarity=Rarity::Common; pin[0].face.title="c";
        pin[1].face.rarity=Rarity::Prismatic; pin[1].face.title="p";
        pin[2].face.rarity=Rarity::Rare; pin[2].face.title="r";
        auto srt=ui::orderedPicked(pin,true);
        CHECK(srt.size()==3 && srt[0].face.title=="p" && srt[1].face.title=="r" && srt[2].face.title=="c");
        auto orig=ui::orderedPicked(pin,false);
        CHECK(orig[0].face.title=="c" && pin[0].face.rarity==Rarity::Common);
    }
    panel.click(v,board,board.collection.x,board.collection.y);
    CHECK(!panel.collection.visible && panel.selected==2 && !panel.pending);
    panel.close(); panel.peek(true); panel.peek(false);
    CHECK(!panel.visible && !panel.collection.visible);
    CHECK(ui::layout({0,0,1920,1080},3).cards[0].w==288 && ui::layout({0,0,1920,1080},4).cards[3].w==288);
    for(auto bounds:{ui::Rect{0,0,480,400},ui::Rect{0,0,857,507},ui::Rect{0,0,1280,720},ui::Rect{48,15,1920,1080}}) {
        for(int seats=1;seats<=8;++seats) {
            const auto table=ui::scoreboard(bounds,seats);
            const auto last=table.slot(seats-1,table.columns-1);
            CHECK(table.columns>=8 && table.prevPage.x+table.prevPage.w<table.nextPage.x);
            CHECK(table.sortToggle.x>table.panel.x+30 && table.sortToggle.x+table.sortToggle.w<table.prevPage.x);
            CHECK(last.y+last.h<table.detail.y && last.x+last.w<table.panel.x+table.panel.w);
            CHECK(bounds.contains(table.panel.x,table.panel.y));
            CHECK(bounds.contains(table.panel.x+table.panel.w-1,table.panel.y+table.panel.h-1));
        }
        for(int n:{3,4}) {
            auto r=ui::layout(bounds,n);
            CHECK(bounds.contains(r.panel.x,r.panel.y));
            CHECK(bounds.contains(r.panel.x+r.panel.w-1,r.panel.y+r.panel.h-1));
            CHECK(r.collection.x+r.collection.w<r.close.x);
            CHECK(r.buy[0].y+r.buy[0].h<=r.panel.y+r.panel.h-30);
            for(int i=0;i<n;++i) {
                CHECK(r.cards[i].y+r.cards[i].h<r.action.y);
                if(i) CHECK(r.cards[i-1].x+r.cards[i-1].w<r.cards[i].x);
            }
        }
    }
    { // 跨玩家目标 UI 选择：同 ID 卡分属不同玩家消歧、面板提交 targetHouse 与纯净卡 ID，端到端 Pick 成功
        auto uiDefs=subset({"HX_U_ECO_04","HX_U_ARM_11","HX_U_DRF_13","HX_U_DRF_14","HX_U_STR_26","HX_U_STR_24"});
        Match uiMatch; uiMatch.houses=3; uiMatch.testMode=true; uiMatch.seed=19;
        Game uiGame(uiMatch,uiDefs);
        draftFor(uiGame,1,"HX_U_ECO_04");
        draftFor(uiGame,2,"HX_U_ECO_04"); // 两个不同玩家持有同一张普通卡
        draftFor(uiGame,1,"HX_U_ARM_11");
        openForNewCard(uiGame,0,"HX_U_DRF_13");
        auto uiView=ui::present(uiGame.session,uiDefs,0,100000,&uiGame.facts[0],&uiGame.facts);
        unsigned cardIdx=0;
        for(unsigned i=0;i<uiView.cards.size();++i) if(uiView.cards[i].id=="HX_U_DRF_13") cardIdx=i;
        const auto& tl=uiView.targets[cardIdx];
        CHECK(tl.mode==TargetMode::StripCommon && tl.limit==1 && !tl.options.empty());
        CHECK(tl.options.size()==2 && tl.options[0].id==crossPlayerKey(1) && tl.options[1].id==crossPlayerKey(2));
        for(House h:{1u,2u}) {
            CHECK(tl.stripCards.at(h).size()==1);
            CHECK(tl.stripCards.at(h).front().id==crossCardKey(h,"HX_U_ECO_04"));
        }
        ui::Controller pc;
        const auto lay=ui::layout({0,0,1280,720},int(uiView.cards.size()));
        pc.select(uiView,int(cardIdx));
        CHECK(!pc.submit(uiView,Operation::Pick) && pc.targeting && !pc.pending); // 首次确认进入选目标态
        pc.choose(tl,0);
        CHECK(!pc.submit(uiView,Operation::Pick) && !pc.pending && pc.stripHouse==1u);
        CHECK(pc.choices.empty() && pc.options(tl).size()==1);
        pc.choose(tl,0);
        auto staleTarget=pc;
        auto remaining=uiGame.facts;
        remaining[1].active=false;
        const auto updated=ui::present(uiGame.session,uiDefs,0,100000,&remaining[0],&remaining);
        CHECK(!staleTarget.submit(updated,Operation::Pick) && !staleTarget.pending && !staleTarget.stripHouse);
        CHECK(staleTarget.choices.empty() && staleTarget.options(updated.targets[cardIdx]).size()==1);
        pc.click(uiView,lay,lay.action.x+1,lay.action.y+1);
        CHECK(pc.targeting && !pc.stripHouse && pc.choices.empty() && !pc.pending);
        pc.choose(tl,1);
        CHECK(!pc.submit(uiView,Operation::Pick) && pc.stripHouse==2u && !pc.pending);
        pc.choose(tl,0);
        CHECK(pc.submit(uiView,Operation::Pick) && pc.pending && pc.pending->targetHouse==2);
        CHECK(pc.pending->op==Operation::Pick && pc.pending->argument==cardIdx &&
              pc.pending->targets==std::vector<Id>{"HX_U_ECO_04"} && pc.pending->targetHouse!=-1 && pc.pending->targetHouse!=0);
        const House chosenHouse=House(pc.pending->targetHouse);
        auto out=uiGame.session.step(uiGame.facts,{*pc.pending});
        CHECK(out.results.at(0).second==Result::Ok);
        CHECK(!holdsCard(uiGame.session,chosenHouse,"HX_U_ECO_04"));
        const House otherHouse=chosenHouse==1?2u:1u;
        CHECK(holdsCard(uiGame.session,otherHouse,"HX_U_ECO_04")); // 另一名玩家的同名卡不受影响

        // 命运馈赠 UI：排除自己，提交后 targets 为空、targetHouse 为所选玩家
        openForNewCard(uiGame,0,"HX_U_DRF_14");
        auto vg=ui::present(uiGame.session,uiDefs,0,100000,&uiGame.facts[0],&uiGame.facts);
        unsigned giftIdx=0;
        for(unsigned i=0;i<vg.cards.size();++i) if(vg.cards[i].id=="HX_U_DRF_14") giftIdx=i;
        CHECK(vg.targets[giftIdx].mode==TargetMode::PlayerGift && vg.targets[giftIdx].limit==1);
        bool hasSelf=false, hasOther=false;
        unsigned pickOtherIdx=0;
        for(unsigned i=0;i<vg.targets[giftIdx].options.size();++i) {
            const auto& opt=vg.targets[giftIdx].options[i];
            if(opt.id==crossPlayerKey(0)) hasSelf=true;
            if(opt.id==crossPlayerKey(2)) { hasOther=true; pickOtherIdx=i; }
        }
        CHECK(!hasSelf && hasOther);
        ui::Controller gc;
        gc.select(vg,int(giftIdx));
        gc.submit(vg,Operation::Pick);
        gc.choose(vg.targets[giftIdx],pickOtherIdx);
        CHECK(gc.submit(vg,Operation::Pick) && gc.pending);
        CHECK(gc.pending->targetHouse==2 && gc.pending->targets.empty());
        CHECK(uiGame.session.step(uiGame.facts,{*gc.pending}).results.at(0).second==Result::Ok);
        CHECK(uiGame.session.view(2).queue.back().source==Source::FateGift);

        // 构筑崩解 UI 模式与候选范围（普通与稀有可选、炫彩不出现）
        Game g2(uiMatch,uiDefs);
        draftFor(g2,1,"HX_U_ECO_04");
        draftFor(g2,1,"HX_U_ARM_11");
        draftFor(g2,1,"HX_U_STR_24");
        openForNewCard(g2,0,"HX_U_STR_26");
        auto v2=ui::present(g2.session,uiDefs,0,100000,&g2.facts[0],&g2.facts);
        unsigned sIdx=0;
        for(unsigned i=0;i<v2.cards.size();++i) if(v2.cards[i].id=="HX_U_STR_26") sIdx=i;
        CHECK(v2.targets[sIdx].mode==TargetMode::StripRare && v2.targets[sIdx].limit==1);
        bool hasRareOpt=false, hasPrismOpt=false;
        ui::Controller rarePanel;
        rarePanel.select(v2,int(sIdx));
        CHECK(!rarePanel.submit(v2,Operation::Pick) && rarePanel.targeting);
        const auto& rareList=v2.targets[sIdx];
        CHECK(rareList.options.size()==1 && rareList.options.front().id==crossPlayerKey(1));
        rarePanel.choose(rareList,0);
        CHECK(!rarePanel.submit(v2,Operation::Pick) && rarePanel.stripHouse==1u && !rarePanel.pending);
        for(const auto& opt:rarePanel.options(rareList)) {
            hasRareOpt=hasRareOpt || opt.title.find("重型装甲")!=std::string::npos;
            hasPrismOpt=hasPrismOpt || opt.title.find("不动如山")!=std::string::npos;
        }
        CHECK(hasRareOpt && !hasPrismOpt);
        const auto& rows=rarePanel.options(rareList);
        for(unsigned i=0;i<rows.size();++i)
            if(rows[i].id==crossCardKey(1,"HX_U_ARM_11")) rarePanel.choose(rareList,i);
        CHECK(rarePanel.submit(v2,Operation::Pick) && rarePanel.pending);
        CHECK(rarePanel.pending->targetHouse==1 && rarePanel.pending->targets==std::vector<Id>{"HX_U_ARM_11"});
    }
}
void universalRuntime() {
    struct TestIcon {const char* key; const char* pixels;};
    static constexpr TestIcon iconAtlas[]={
#include "hex/starfall/IconData.inc"
    };
    const auto iconExists=[&](const std::string& icon) {
        for(const auto& entry:iconAtlas) if(icon==entry.key) return true;
        return false;
    };
    CHECK(iconExists("数") && iconExists("坦") && iconExists("整") && iconExists("步") && iconExists("包") && iconExists("冰"));
    CHECK(ui::tacticFace("B01-C",Rarity::Common).icon=="坦" &&
          ui::tacticFace("B02-C",Rarity::Common).icon=="整" &&
          ui::tacticFace("B03-C",Rarity::Common).icon=="步" &&
          ui::tacticFace("B04-C",Rarity::Common).icon=="包");
    {
        Card dc{}; dc.effect=Effect::Data;
        dc.visionBonus=2; CHECK(ui::cardIconOf(dc,"数")==std::string("侦"));
        dc={}; dc.effect=Effect::Data; dc.healthBP=11500; CHECK(ui::cardIconOf(dc,"数")==std::string("血"));
        dc={}; dc.effect=Effect::Data; dc.priceBP=8000; CHECK(ui::cardIconOf(dc,"数")==std::string("训"));
        dc={}; dc.effect=Effect::Data; dc.unlockModels={"CLEG"}; CHECK(ui::cardIconOf(dc,"数")==std::string("研"));
        dc={}; dc.effect=Effect::Data; dc.name="光棱折射"; CHECK(ui::cardIconOf(dc,"数")==std::string("镜"));
    }
    unsigned enabled=0;
    for(const auto& entry:catalog.all()) {
        const auto& c=entry.second;
        if(!runtime::available(c.effect,true,0)) continue;
        if(!c.deferred) ++enabled;
        auto face=ui::cardFace(c);
        CHECK(iconExists(face.icon));
        for(auto tag:{"%1","%2","%3"}) CHECK(face.summary.find(tag)==std::string::npos);
    }
    CHECK(enabled==600);
    CHECK(!runtime::available(Effect::OrePrice,true,0,5));
    runtime::Cycle sw;
    CHECK(sw.observe(100,6000,false)==60 && sw.observe(59,6000,false)==59);
    CHECK(sw.observe(100,6000,false)==100 && sw.observe(99,6000,false)==99);
    CHECK(sw.observe(0,6000,true)==0 && sw.observe(200,6000,false)==120);
    CHECK(runtime::majorPower("NukeSpecial") && !runtime::majorPower("ParadropSpecial"));
    runtime::Cargo cargo;
    CHECK(!cargo.observe(9,1000,true).baseValue);
    CHECK(!cargo.observe(9,500,false).full);
    auto drop=cargo.observe(9,0,false);
    CHECK(drop.full && drop.loadValue==1000 && drop.baseValue==500);
    Game vein({},subset({"HX_U_STR_05"}));
    prismaticPick(vein,"HX_U_STR_05");
    for(unsigned id:{1u,2u,1u,2u}) {
        vein.facts[0].unloads={{1000,true,id}};
        CHECK(vein.step().cashDelta[0]==0);
    }
    CHECK(vein.session.restore(vein.session.save()));
    vein.facts[0].unloads={{500,true,1,1000},{1000,false,2}};
    CHECK(vein.step().cashDelta[0]==1000);
    vein.facts[0].unloads={{800,true,2}};
    CHECK(vein.step().cashDelta[0]==800);
    Report mixed; mixed.cashDelta={0};
    mixed.events={{0,"Explode",2,2,200,0,1500},{0,"Crate",0,0,2000,3},{0,"MCV",0,0,1,1}};
    CHECK(runtime::supportedBatch(mixed,1));
    mixed.events.push_back(mixed.events.back());
    CHECK(!runtime::supportedBatch(mixed,1));
    mixed.cashDelta.resize(2);
    mixed.events.back().house=1;
    House rejected=0;
    CHECK(!runtime::supportedBatch(mixed,2,&rejected) && rejected==1);
    CHECK(!runtime::available(Effect::AceProduction,true,0,4));
    CHECK(!runtime::available(Effect::AirSuperiority,true,3));
    CHECK(runtime::epic("GOTTER") && !runtime::epic("MWF") && runtime::hero("TANY"));
    CHECK(runtime::logistics("AMCV",false) && runtime::logistics("UMIN",true));
    runtime::Recovery med;
    med.hit(5);
    CHECK(!med.tick(454,true,100,20,55,100));
    CHECK(med.tick(455,true,100,20,55,100)==20);
    CHECK(!med.tick(456,true,100,20,75,100));
    CHECK(med.tick(555,true,100,20,95,100)==5);
    CHECK(!med.tick(655,true,100,20,0,100));
    CHECK(runtime::powerDrain(100,6500)==65 && runtime::powerDrain(30,7500)==23);
    CHECK(runtime::rulesSpeed(10)==4 && runtime::rulesSpeed(15)==6);
    CHECK(runtime::speedBP(10000,1,0,10)==12500 && runtime::speedBP(10000,1,0,15)==11667);
    CHECK(runtime::speedBP(12500,3,4000,15)==16000 && runtime::speedBP(10000,1,0,0)==10000);
    CHECK(runtime::transport("SEAT") && !runtime::transport("MTNK"));
    runtime::Order delayed;
    delayed.observe(0,4); delayed.observe(800,5); delayed.observe(0,10);
    CHECK(delayed.price==800 && delayed.started==4 && !delayed.deploy(10,false,0));
    CHECK(delayed.deploy(11,true,0) && !delayed.deploy(12,true,0));
    runtime::Order recruit;
    recruit.observe(0,58);
    CHECK(recruit.deploy(58,true,450) && recruit.until==508 && recruit.refundBasis()==0);
    CHECK(!recruit.deploy(59,true,450) && !recruit.queued);
    runtime::Order order;
    CHECK(!order.deploy(0,true,450));
    order.observe(850);
    order.observe(250);
    order.observe(0);
    CHECK(!order.deploy(1,false,450) && order.refundBasis()==0);
    CHECK(order.deploy(50,true,450) && order.refundBasis()==850 && order.until==500);
    CHECK(!order.deploy(60,true,450) && order.until==500);
    Report r; r.cashDelta={0}; r.repairs={{0,10,10,3,120}};
    CHECK(runtime::supportedBatch(r,1));
    CHECK(runtime::inRadius(r.repairs[0],13,10) && !runtime::inRadius(r.repairs[0],13,11));
    r.repairs[0].house=1;
    CHECK(!runtime::supportedBatch(r,1));
    {
        Game g({},subset({"HX_U_PRO_01","HX_U_ECO_12","HX_U_STR_08"}));
        initPick(g,"HX_U_PRO_01");
        g.act(Operation::Buy,1); g.open(); g.pick("HX_U_ECO_12");
        g.until(g.state().buyAfter);
        buyTier(g,3); g.open(); g.pick("HX_U_STR_08");
        ProductionRun run;
        for(int i=1;i<=8;++i) {
            auto next=g.session.query(0,Category::Vehicle,"MTNK",&run);
            CHECK(next.buildTimeBP==(i<3?10000:i%4==0?4000:8000));
            CHECK(next.priceBP==(i<3?10000:7500));
            CHECK(g.session.query(0,Category::Vehicle,"CMIN",&run).priceBP==10000);
            run.finish("MTNK",true);
        }
        run.finish("CMIN",false);
        CHECK(g.session.query(0,Category::Vehicle,"MTNK",&run).priceBP==10000);
    }
    {
        auto defs=subset({"HX_U_DRF_01","HX_U_UNI_09","HX_U_ECO_03","HX_U_DRF_10"});
        Game g({},defs);
        initPick(g,"HX_U_DRF_01");
        g.act(Operation::Buy,1); g.open(); g.pick("HX_U_UNI_09");
        reliefToken(g); g.open();
        auto v=ui::present(g.session,defs,0,10000);
        int i=int(std::find(g.state().offer.choices.begin(),g.state().offer.choices.end(),"HX_U_DRF_10")-g.state().offer.choices.begin());
        CHECK(i<4 && v.targets[i].reforge && v.targets[i].limit==1 && v.targets[i].options.size()==2);
        g.command(Operation::Pick,i,{},Result::Invalid);
        g.command(Operation::Pick,i,{"HX_U_DRF_01","HX_U_UNI_09"},Result::Invalid);
        g.command(Operation::Pick,i,{"bad"},Result::Invalid);
        v=ui::present(g.session,defs,0,10000);
        auto layout=ui::layout({0,0,640,480},4);
        ui::Controller c;
        c.select(v,i); CHECK(!c.submit(v,Operation::Pick) && c.targeting);
        c.choose(v.targets[i],0);
        c.click(v,layout,layout.action.x,layout.action.y);
        CHECK(!c.targeting && c.choices.empty() && !c.pending);
        c.select(v,i); c.submit(v,Operation::Pick);
        c.choose(v.targets[i],0);
        CHECK(c.submit(v,Operation::Pick) && c.pending->targets.size()==1);
        auto stale=*c.pending; --stale.version;
        CHECK(g.step({stale}).results.front().second==Result::Stale);
        g.pickTargets("HX_U_DRF_10",c.pending->targets);
        CHECK(g.state().grants.size()==3);
        auto hasCard=[&](const Id& id){return std::any_of(g.state().grants.begin(),g.state().grants.end(),[&](const Grant& x){return x.card==id;});};
        CHECK(hasCard("HX_U_DRF_10") && hasCard("HX_U_UNI_09") && hasCard("HX_U_ECO_03") && !hasCard("HX_U_DRF_01"));
        CHECK(g.session.query(0,Category::Defense).powerDrainBP==7500);
    }
    {
        Game g({},subset({"HX_U_DRF_01","HX_U_STR_21"}));
        initPick(g,"HX_U_DRF_01"); buyTier(g,3); g.open();
        auto orig=g.state().offer.choices;
        g.pick("HX_U_STR_21");
        for(int i=0;i<4;++i) {
            g.act(Operation::Reroll);
            const auto& cur=g.state().offer.choices;
            CHECK(cur.size()==4 && std::set<Id>(cur.begin(),cur.end()).size()==4);
            for(auto& id:cur) CHECK(isTactic(id));
        }
        g.act(Operation::Return);
        for(auto& id:orig) if(id!="HX_U_STR_21") CHECK(g.has(id));
    }
    {
        Game g({},subset({"HX_U_ECO_04","HX_U_UNI_06","HX_U_DRF_10","HX_U_STR_18"}));
        initPick(g,"HX_U_ECO_04"); reliefToken(g); g.open();
        g.pickTargets("HX_U_DRF_10",{"HX_U_ECO_04"});
        buyTier(g,3); g.open();
        CHECK(!g.has("HX_U_STR_18") && g.session.query(0,Category::Vehicle).priceBP==10000);
    }
    {
        Game g({},subset({"HX_U_ECO_04","HX_U_UNI_06","HX_U_ECO_03","HX_U_DRF_11","HX_U_DRF_12"}));
        initPick(g,"HX_U_ECO_04"); reliefToken(g); g.open();
        g.pickTargets("HX_U_DRF_11",{"HX_U_ECO_03"});
        CHECK(g.session.query(0,Category::Infantry).priceBP==8000);
        buyTier(g,2); g.open(); g.pick("HX_U_DRF_12");
        g.open(); g.pick("HX_U_UNI_06");
        CHECK(g.session.query(0,Category::Infantry).healthBP==11000);
        CHECK(g.session.query(0,Category::Infantry).priceBP==8000);
    }
}
void foehnSuite() {
    using namespace hex::foehn;
    struct Owned {
        std::string_view card;
        bool has(std::string_view query) const {return query==card;}
    };
    for(auto [power,price,card]:std::array<std::tuple<const char*,int,const char*>,3>{{
        {"SpinbladeSpecial",-500,"HX_F_V1C_12"},
        {"DevourerSpecial",-1000,"HX_F_V1R_15"},
        {"MegaarenaSpecial",-1000,"HX_FH_V1P_01"}}}) {
        CHECK(powerAmount(power,price,Owned{card},false)==0);
        CHECK(powerAmount(power,price,Owned{""},false)==price);
        CHECK(powerAmount(power,100,Owned{card},true)==100);
        CHECK(powerAmount("BlackoutMissileSpecial",price,Owned{card},true)==price);
    }
    CHECK(corridorSpeed(1.75*1.45,true)==2.0);
    CHECK(corridorSpeed(1.45,true)==1.45 && corridorSpeed(0,true)==0);
    CHECK(corridorSpeed(2.5,false)==2.5);
    CHECK(gatePass(true,true,false) && !gatePass(true,false,false));
    CHECK(!gatePass(false,true,false) && !gatePass(true,true,true));
    CHECK(foundersHero("RHAD") && foundersHero("TANY") && foundersHero("YUNRU") && !foundersHero("YURIX"));
    std::vector<std::pair<int,int>> gas;
    auto record=[&](int x,int y){gas.emplace_back(x,y);};
    routeGas(1,1,1,1,record);routeGas(1,1,2,1,record);
    CHECK(gas.empty());
    routeGas(7,1,1,7,record);
    CHECK((gas==std::vector<std::pair<int,int>>{{5,3},{3,5}}));
    Owned gift{"HX_F_V1P_04"};
    CHECK(powerAmount("SpinbladeSpecial",-500,gift,true)==0);
    CHECK(powerAmount("SpinbladeSpecial",-500,gift,false)==-500);
    CHECK(powerAmount("DevourerSpecial",-1000,gift,true)==-1000);
    CHECK(payout(160,true)==320 && payout(160,false)==160 && payout(-50,true)==-50);
    CHECK(payout(0,true)==0 && payout(INT32_MAX,true)==INT32_MAX);
    CHECK(jammerRange(9,false)==9 && jammerRange(9,true)==11 && jammerRange(8,true)==10);
    CHECK(madChild("MadEMPWH","MadWH") && madChild("MadWH","Mad2WH"));
    CHECK(!madChild("MadMineWH","Mad2WH") && !madChild("Mad2WH","Mad2WH"));
    CHECK(madWarhead("MadWH") && madWarhead("Mad2WH") && !madWarhead("MadEMPWH"));
    Shields hunt;
    hunt.grant(Hunter,120,50);CHECK(hunt.total()==60);
    hunt.grant(Hunter,120,50);hunt.grant(Hunter,120,50);CHECK(hunt.total()==120);
    Shields arena;
    arena.grant(Jammer,500,20);arena.grant(Arena,500,100);
    CHECK(arena.total()==500 && arena.layers[Arena].hp==400);
    arena.layers[Arena]={};CHECK(arena.total()==100);
    hex::runtime::SpareCharge charges;
    for(int i=0;i<50;++i) charges.advance(true,true,20);
    CHECK(charges.ticks==20 && charges.spend(10)==0 && charges.ticks==10);
    CHECK(charges.spend(10)==0 && charges.spend(10)==10);
    Shields s;
    for(int i=0;i<5;++i) s.grant(Knight,1000,10);
    CHECK(s.total()==300);
    s.grant(Tower,1000,30,225);
    CHECK(s.total()==500 && s.absorb(120)==0);
    s.expire(225);
    CHECK(s.total()==300);
    for(int i=0;i<5;++i) s.grant(Mega,1000,25);
    CHECK(s.total()==1000 && s.absorb(1100)==100 && !s.total());
    CHECK(syncRadius(0,0) && syncRadius(-2,1) && syncRadius(1,2));
    CHECK(!syncRadius(2,2) && !syncRadius(0,-3));
    Slash slash;
    for(int i=1;i<=5;++i) {
        CHECK(slash.hit(i) && !slash.hit(i));
        CHECK(slash.bonus==std::min(90,(i-1)*33));
    }
    CHECK(corridor(5,3,0,0,10,0) && !corridor(5,4,0,0,10,0));
    CHECK(!corridor(11,0,0,0,10,0) && !corridor(0,0,0,0,0,0));
    Flight flight;
    for(int i=0;i<119;++i) CHECK(!flight.sample(10,1));
    CHECK(flight.sample(10,-1) && !flight.sample(-10,0) && !flight.sample(0,0));
    std::map<Id,int> pools;
    for(const auto& [id,c]:catalog.all()) if(isFoehnPool(c)) {
        ++pools[c.pool];
        CHECK(c.branch.empty());
    }
    CHECK(pools["Faction:Foehn"]==43 && pools["SubFaction:Guild1"]==23);
    CHECK(pools["SubFaction:Guild2"]==24 && pools["SubFaction:Guild3"]==24);
    CHECK(catalog.at("HX_FL_V1P_12").groups==catalog.at("HX_FL_V1P_11").groups);
    CHECK(!catalog.at("HX_FL_V1P_12").groups.empty());
    const Id cyclops="HX_FH_V1C_01";
    auto text=section(cyclops);
    if(auto pos=text.find("Deferred=1");pos!=Id::npos) text.erase(pos,10);
    auto defs=parse(text);
    Match m;
    m.factions={"Foehn"};m.sides={3};m.subfactions={"Guild1"};
    {
        const Id id="HX_F_V1R_22";
        const auto& c=catalog.at(id);
        CHECK(c.rarity==Rarity::Rare && c.pool=="Faction:Foehn" && !c.deferred);
        CHECK(c.all.empty() && c.any.empty() && c.groups.empty() && c.exclude.empty());
        CHECK(c.base.v1==9);
        auto match=m;
        match.testMode=true;
        Game tempest(match,subset({"HX_F_V1R_22"}));
        draftFor(tempest,0,id);
        const auto power=tempest.session.queryPower(0,"GreatTempestSpecial");
        CHECK(power.cooldownBP==8500 && power.countAdd==6);
        CHECK(tempest.session.queryPower(0,"SpinbladeSpecial").cooldownBP==10000);
    }
    {
        const Id id="HX_F_V1R_21";
        const auto& c=catalog.at(id);
        CHECK(c.rarity==Rarity::Rare && c.pool=="Faction:Foehn" && !c.deferred);
        CHECK(c.all.empty() && c.any.empty() && c.groups.empty() && c.exclude.empty());
        CHECK(c.base.v1==300 && c.base.v2==15);
        auto match=m;
        match.testMode=true;
        Game cutting(match,subset({"HX_F_V1R_21"}));
        draftFor(cutting,0,id);
        CHECK(cutting.session.query(0,Category::Defense,"FACOMP").healthBP==12000);
        CHECK(cutting.session.query(0,Category::Defense,"FACOMPAI").healthBP==12000);
        CHECK(cutting.session.query(0,Category::Defense,"FARAIL").healthBP==10000);
        CutterLock first,second;
        first.fire(0,11,10,15);
        first.fire(0,11,10,15);
        first.fire(0,11,24,15);
        second.fire(0,11,12,15);
        CHECK(!first.due(24,15) && first.due(25,15) && !first.due(25,15));
        CHECK(!second.due(25,15) && second.due(27,15));
        CHECK(first.due(40,15));
        first.fire(0,22,54,15);
        CHECK(!first.due(55,15) && first.due(69,15));
        first.fire(1,22,70,15);
        CHECK(!first.due(84,15) && first.due(85,15));
        CHECK(cutterDamage(1000,300)==30 && cutterDamage(1650,300)==49);
        CHECK(cutterDamage(10,300)==1 && cutterDamage(10000000,300)==300000);
    }
    auto ore=section("HX_F_V1C_25");
    if(auto pos=ore.find("Deferred=1");pos!=Id::npos) ore.erase(pos,10);
    auto mine=parse(ore);
    Game mining(m,mine);
    initPick(mining,"HX_F_V1C_25");
    for(int i=0;i<6;++i) {
        mining.facts[0].unloads={{30,false,1,600,true},{50,true,2,600,false},{50,true,3,600,true}};
        CHECK(mining.step().cashDelta[0]==(i<5?200:0));
    }
    Game saved(m,mine);
    CHECK(saved.session.restore(mining.session.save()) && saved.state().miteDeliveries==5);
    Game late(m,mine);
    late.facts[0].nodes[1]=true;
    late.step();
    late.facts[0].nodes[1]=false;
    late.open();
    CHECK(!late.has("HX_F_V1C_25"));
    auto reverse=section("HX_F_V1P_02");
    if(auto pos=reverse.find("Deferred=1");pos!=Id::npos) reverse.erase(pos,10);
    // The opening offer is common. Exercise the merged skill in this isolated pool.
    reverse.replace(reverse.find("Rarity=Prismatic"),sizeof("Rarity=Prismatic")-1,"Rarity=Common");
    Game uniforms(m,parse(reverse));
    initPick(uniforms,"HX_F_V1P_02");
    Intent cast{0,uniforms.state().lastSequence+1,Operation::Activate,0,0,1};
    cast.targetX=32;cast.targetY=45;
    CHECK(uniforms.step({cast}).results.at(0).second==Result::Invalid && uniforms.state().skillReady.empty());
    cast.sequence=uniforms.state().lastSequence+1;
    uniforms.facts[0].fielded.insert("!reverse.32.45");
    CHECK(uniforms.step({cast}).results.at(0).second==Result::Ok);
    CHECK(uniforms.state().skillReady.at("HX_F_V1P_02")==uniforms.session.frame()+900);
    Game allowed(m,defs);
    initPick(allowed,cyclops);
    auto stats=allowed.session.query(0,Category::Vehicle,"CYCL");
    CHECK(stats.priceBP==7500 && stats.buildTimeBP==7500);
    CHECK(allowed.session.query(0,Category::Vehicle,"MEGA").priceBP==10000);
    auto vehicle=section("HX_FH_V1C_02");
    if(auto pos=vehicle.find("Deferred=1");pos!=Id::npos) vehicle.erase(pos,10);
    // 无科技/无可用型号也可抽取，且抽取后不因 facts 变化被判失效。
    Game noTech(m,parse(vehicle));
    noTech.step();noTech.open();
    CHECK(noTech.has("HX_FH_V1C_02"));
    Game stale(m,defs);
    stale.step();stale.open();
    CHECK(stale.has(cyclops));
    stale.pick(cyclops);
    CHECK(stale.state().grants.size()==1 && stale.state().grants.front().card==cyclops);
    for(auto country:{"Guild2","Guild3"}) {
        m.subfactions={country};
        Game denied(m,defs);
        denied.step();denied.open();
        CHECK(!denied.has(cyclops));
    }
    CHECK((catalog.at("HX_F_V1C_27").unlockModels==std::vector<Id>{"ADOG","DOG"}));
    CHECK((catalog.at("HX_F_V1P_12").unlockCards==std::vector<Id>{"HX_CN_YUN_01","HX_CN_YUN_02","HX_CN_YUN_03","HX_CN_YUN_04"}));
    CHECK((catalog.at("HX_F_V1C_28").target.models==std::vector<Id>{"KNIGHT","COVE"}));
    CHECK(catalog.at("HX_F_V1C_27").priceBP==5000 && catalog.at("HX_F_V1C_27").buildTimeBP==5000);
    CHECK(catalog.at("HX_F_V1R_18").buildTimeBP==7000 && catalog.at("HX_F_V1P_12").healthBP==15000 &&
          catalog.at("HX_F_V1P_12").buildTimeBP==7500);
    CHECK(catalog.at("HX_FC_V1R_10").reloadBP==7000 && catalog.at("HX_FC_V1P_12").splashAdd==1);
    {
        Match fm; fm.houses=2; fm.factions={"Foehn","Foehn"}; fm.sides={3,3}; fm.subfactions={"Guild1","Guild1"};
        std::string cardsText;
        for(auto id:{"HX_F_V1P_12","HX_CN_YUN_01","HX_CN_YUN_02","HX_CN_YUN_03","HX_CN_YUN_04","HX_US_INF_01"}) cardsText+=section(id);
        auto rarity=cardsText.find("Rarity=Prismatic");
        CHECK(rarity!=Id::npos);
        cardsText.replace(rarity,sizeof("Rarity=Prismatic")-1,"Rarity=Common");
        auto unlocked=parse(cardsText);
        Game denied(fm,unlocked);
        denied.step(); denied.open();
        CHECK(!denied.has("HX_CN_YUN_01") && !denied.has("HX_US_INF_01"));
        Game g(fm,unlocked);
        initPick(g,"HX_F_V1P_12");
        for(auto model:{"RHAD","TANY","YUNRU"}) {
            CHECK(g.session.unlocks(0,model));
            const auto heroStats=g.session.query(0,Category::Infantry,model);
            CHECK(heroStats.priceBP==(std::string_view(model)=="RHAD"?15000:10000));
            CHECK(heroStats.healthBP==15000 && heroStats.buildTimeBP==7500);
            CHECK(!g.session.unlocks(1,model) && g.session.query(1,Category::Infantry,model).healthBP==10000);
        }
        g.until(TimeBeatFrames[1]); g.open();
        int authorizedCount=0;
        for(const auto& c:g.state().offer.choices) {
            CHECK(c!="HX_US_INF_01");
            if(c=="HX_CN_YUN_01" || c=="HX_CN_YUN_02" || c=="HX_CN_YUN_03" || c=="HX_CN_YUN_04") ++authorizedCount;
        }
        CHECK(authorizedCount>0);
    }
}
void sovietSuite() {
    using namespace hex::soviet;
    const std::vector<Id> nations={"USSR","Chinese","Latin"};
    const std::vector<Id> local={"HX_USR_TNK_01","HX_CN_GYRO_01","HX_LC_CATA_01"};
    for(size_t i=0;i<nations.size();++i) {
        CHECK(country(1,nations[i])==nations[i]);
        CHECK(Id(country(0,nations[i])).empty());
        Match m; m.sides={1}; m.factions={"Soviet"}; m.subfactions={nations[i]};
        Game g(m,subset({"HX_S_INF_01","HX_USR_TNK_01","HX_CN_GYRO_01","HX_LC_CATA_01","HX_A_ECO_01"}));
        g.step(); g.open();
        CHECK(g.has("HX_S_INF_01") && !g.has("HX_A_ECO_01"));
        for(size_t j=0;j<local.size();++j) CHECK(g.has(local[j])==(i==j));
        Facts f; f.copyable=f.mirrorable={"HX_A_ECO_01","HX_USR_TNK_01","HX_CN_GYRO_01","HX_LC_CATA_01","HX_S_INF_01"};
        Game copy(m);
        const std::vector<Id> valid={local[i],"HX_S_INF_01"};
        for(auto id:{"HX_U_STR_25","HX_U_STR_17"}) CHECK(copy.session.choicesFor(0,id,&f)==valid);
        m.sides={0}; m.factions={"Allied"};
        Game mismatch(m);
        for(auto id:{"HX_U_STR_25","HX_U_STR_17"})
            CHECK(mismatch.session.choicesFor(0,id,&f)==std::vector<Id>{"HX_A_ECO_01"});
    }
    CHECK(Id(country(1,"UNKNOWN")).empty());
    {
        // HX_LC_BURA_02 烈焰强化：伤害 +25%、无血量加成、火焰翻倍与烟雾由运行时分支消费。
        // HX_LC_BURA_03 弹链扩容：保留弹药效果，独立新增 BURA 血量 +15%。
        Match m; m.sides={1}; m.factions={"Soviet"}; m.subfactions={"Latin"};
        Game g2(m,subset({"HX_LC_BURA_02"}));
        rarePick(g2,"HX_LC_BURA_02");
        const auto& c2=catalog.at("HX_LC_BURA_02");
        CHECK(c2.summary=="布拉提诺伤害 +25%，火焰持续时间翻倍；每轮齐射首次命中释放烟雾弹，使 2 格内受影响的敌军伤害 −50%，持续 8 秒。");
        CHECK(ui::cardFace(c2).summary==c2.summary);
        const auto b2=g2.session.query(0,Category::Vehicle,"BURA");
        CHECK(b2.firepowerBP==12500 && b2.healthBP==10000);
        CHECK(g2.session.query(0,Category::Vehicle,"HTNK").firepowerBP==10000);

        Game g3(m,subset({"HX_LC_BURA_03"}));
        prismaticPick(g3,"HX_LC_BURA_03");
        const auto& c3=catalog.at("HX_LC_BURA_03");
        CHECK(c3.summary=="布拉提诺弹药容量翻倍，单轮齐射打完扩容后的全部火箭；血量 +15%。");
        CHECK(ui::cardFace(c3).summary==c3.summary);
        const auto b3=g3.session.query(0,Category::Vehicle,"BURA");
        CHECK(b3.healthBP==11500);
        CHECK(g3.session.query(0,Category::Vehicle,"HTNK").healthBP==10000);

        Game both(m,subset({"HX_LC_BURA_02","HX_LC_BURA_03"}));
        rarePick(both,"HX_LC_BURA_02");
        buyTier(both,3); both.open(); both.pick("HX_LC_BURA_03");
        const auto bb=both.session.query(0,Category::Vehicle,"BURA");
        CHECK(bb.firepowerBP==12500 && bb.healthBP==11500);
        Game root(m,subset({"HX_LC_BURA_01"}));
        initPick(root,"HX_LC_BURA_01");
        for(auto model:{"BURA","BURA2"}) {
            const auto cost=root.session.query(0,Category::Vehicle,model);
            CHECK(cost.priceBP==8500 && cost.buildTimeBP==8000);
            const auto stats=both.session.query(0,Category::Vehicle,model);
            CHECK(stats.firepowerBP==12500 && stats.healthBP==11500);
            for(auto weapon:{"BuratinoStrike","BuratinoStrikeE","BuratinoStrikeSpread","BuratinoStrikeSpreadE"})
                CHECK(buratinoRocket(model,weapon));
            CHECK(!buratinoRocket(model,"SmokeCannon"));
        }
        CHECK(!buratinoRocket("HTNK","BuratinoStrike"));
        std::shared_ptr<SmokeSalvo> current,other;
        std::array<std::shared_ptr<SmokeSalvo>,16> shots;
        for(int i=0;i<8;++i) {
            beginRocket(current,i,0);
            shots[2*i]=shots[2*i+1]=current;
        }
        beginRocket(other,0,0);
        beginRocket(current,0,0); // next salvo fired before delayed impacts
        CHECK(!shots[15]->ready(1) && shots[15]->ready(0));
        shots[15]->spent=true;
        for(auto& shot:shots) CHECK(!shot->ready(0));
        CHECK(current->ready(0) && other->ready(0));
    }
    {
        // Pure helpers for the three new Latin prismatic follow-ups.
        for(int i=0;i<4;++i) {
            const int expected[4]={80,60,40,20};
            CHECK(chainBouncePercent(i)==expected[i]);
        }
        CHECK(chainBouncePercent(-1)==0 && chainBouncePercent(4)==0);
        CHECK(!jaguarPilot(false,false));
        CHECK(Id(jaguarPilot(true,false))=="TERROR");
        CHECK(Id(jaguarPilot(true,true))=="IVAN" && Id(jaguarPilot(false,true))=="IVAN");
        CHECK(vultureBomb("SCHP","VultureBombsWH") && vultureBomb("SCHP","VultureBombsWHE"));
        CHECK(!vultureBomb("SCHP","IvanFire") && !vultureBomb("MOTOR","VultureBombsWH"));
        CHECK(vultureCloud(true,true,"NapalmCloudPart","IvanFire"));
        CHECK(!vultureCloud(false,true,"NapalmCloudPart","IvanFire"));
        CHECK(!vultureCloud(true,false,"NapalmCloudPart","IvanFire"));
        CHECK(!vultureCloud(true,true,"Other","IvanFire"));
        CHECK(vultureCanAct(true,false,false) && !vultureCanAct(true,true,false));
        CHECK(!vultureCanAct(false,false,false) && !vultureCanAct(true,false,true));
        CHECK(mortarGround(true,false,false,false,false,false));
        CHECK(mortarGround(false,true,false,false,false,false));
        CHECK(!mortarGround(false,false,false,false,false,false)); // building
        CHECK(!mortarGround(false,true,false,true,false,false)); // ship
        CHECK(!mortarGround(false,true,false,false,true,false)); // landed aircraft
        CHECK(!mortarGround(true,false,true,false,false,false));
        CHECK(!mortarGround(true,false,false,false,false,true));
        for(auto weapon:{"QuadMortar","QuadMortarE","QuadMortar2","QuadMortar2E"}) {
            CHECK(mortarHit(weapon,"QuadMortarWH",55,204,0,204));
            CHECK(!mortarHit(weapon,"QuadMortarWH",55,205,0,204));
            CHECK(!mortarHit(weapon,"QuadMortarWH",0,0,0,204));
            CHECK(!mortarHit(weapon,"AP",60,0,0,204));
        }
        CHECK(!mortarHit("Other","QuadMortarWH",60,0,0,204));
        for(int damage:{55,60}) {
            MortarChain chain(10);
            CHECK(!chain.candidate(10,0,0) && !chain.candidate(11,4,4));
            CHECK(chain.candidate(11,-3,4) && !chain.land(11,damage));
            for(int i=1;i<=4;++i) {
                CHECK(chain.launch(10+i));
                CHECK(!chain.candidate(20,1,1) && !chain.launch(20));
                CHECK(chain.land(10+i,damage)==damage*(5-i)/5);
                CHECK(!chain.land(10+i,damage) && !chain.launch(10+i));
            }
            CHECK(!chain.launch(15));
            MortarChain missed(10);
            CHECK(missed.launch(11) && !missed.land(12,damage) && !missed.land(11,damage));
        }

        // MoveGate: turning in place never latches; acceleration latches at >=32 leptons;
        // stops shorter than 15 frames stay latched without jitter; 15 frames stops it.
        {
            MoveGate g;
            CHECK(!updateMoveGate(g,0,0,0));
            CHECK(!updateMoveGate(g,8,0,1));   // anchor stays 0 until 32 leptons cumulative
            CHECK(!updateMoveGate(g,16,0,2));
            CHECK(!updateMoveGate(g,24,0,3));
            CHECK(updateMoveGate(g,32,0,4));   // anchor=32, lastMove=4
            CHECK(updateMoveGate(g,64,0,5));   // anchor=64, lastMove=5
            for(std::int64_t now=6;now<=19;++now)
                CHECK(updateMoveGate(g,64,0,now)); // 1..14 frames without travel stay latched
            CHECK(!updateMoveGate(g,64,0,20));     // 15 frames without travel -> unlatch
            CHECK(!updateMoveGate(g,64,0,21));
            for(int k=1;k<=3;++k) CHECK(!updateMoveGate(g,64+8*k,0,21+k));
            CHECK(updateMoveGate(g,96,0,25));      // 32 leptons travel from anchor 64 -> moving again

            MoveGate turn;
            CHECK(!updateMoveGate(turn,1000,1000,0));
            for(int now=1;now<=200;++now)
                CHECK(!updateMoveGate(turn,1000+(now%2?6:-6),1000+(now%3)-1,now));
        }

        const struct { const char* id; const char* name; const char* prereq; } defs3[3]={
            {"HX_LC_JAG_02","捷豹战斗坦克·伊万近卫","HX_LC_JAG_01"},
            {"HX_LC_HIJACK_02","劫掠者·掠空火雨","HX_LC_HIJACK_01"},
            {"HX_LC_QUAD_02","火炮机车·连环爆燃","HX_LC_QUAD_01"}
        };
        for(const auto& d:defs3) {
            const auto& c=catalog.at(d.id);
            CHECK(!c.deferred && c.rarity==Rarity::Prismatic && c.pool=="SubFaction:Latin" &&
                  c.name==d.name && c.effect==Effect::Data);
            CHECK(std::find(c.all.begin(),c.all.end(),Id(d.prereq))!=c.all.end());
            CHECK(!c.summary.empty() && c.summary.find("前置")==std::string::npos);
            CHECK(ui::cardFace(c).summary==c.summary && net::enabled(c.effect));
            CHECK(catalog.at(d.prereq).name.find("·")!=std::string::npos);
        }
        CHECK(catalog.at("HX_LC_JAG_02").summary=="捷豹战斗坦克伤害 +15%，建造时间 −15%；死亡时改为弹出 1 名疯狂伊文。");
        CHECK(catalog.at("HX_LC_HIJACK_02").summary=="劫掠者武装直升机血量 +20%；移动时自动释放部署武器，主武器仍可开火；部署武器不伤害己方与盟友单位。");
        CHECK(catalog.at("HX_LC_QUAD_02").summary=="火炮机车迫击炮命中敌方地面步兵或载具后，向上一目标 5 格内的随机敌方地面步兵或载具弹射，最多 4 次且目标不重复，依次造成原伤害的 80%、60%、40%、20%。");

        Match m; m.sides={1}; m.factions={"Soviet"}; m.subfactions={"Latin"};
        // Standalone (no prerequisites) must work for every prismatic card.
        {
            Game g(m,subset({"HX_LC_JAG_02"}));
            prismaticPick(g,"HX_LC_JAG_02");
            const auto s=g.session.query(0,Category::Vehicle,"JTNK");
            CHECK(s.firepowerBP==11500 && s.buildTimeBP==8500 && s.healthBP==10000 && s.priceBP==10000);
            CHECK(g.session.query(0,Category::Vehicle,"HTNK").firepowerBP==10000);
        }
        {
            Game g(m,subset({"HX_LC_HIJACK_02"}));
            prismaticPick(g,"HX_LC_HIJACK_02");
            CHECK(g.session.query(0,Category::Vehicle,"SCHP").healthBP==12000);
            CHECK(g.session.query(0,Category::Vehicle,"JTNK").healthBP==10000);
        }
        {
            Game g(m,subset({"HX_LC_QUAD_02"}));
            prismaticPick(g,"HX_LC_QUAD_02");
            CHECK(g.session.query(0,Category::Vehicle,"MOTOR").firepowerBP==10000);
        }
        // Real prerequisite chain: base -> prismatic stacks cleanly on base stats.
        for(const auto& pair: {std::pair<const char*,const char*>{"HX_LC_JAG_01","HX_LC_JAG_02"},
                              {"HX_LC_HIJACK_01","HX_LC_HIJACK_02"},{"HX_LC_QUAD_01","HX_LC_QUAD_02"}}) {
            Game g(m,subset({pair.first,pair.second}));
            if(catalog.at(pair.first).rarity==Rarity::Rare) rarePick(g,pair.first);
            else initPick(g,pair.first);
            buyTier(g,3); g.open(); g.pick(pair.second);
            if(Id(pair.second)==Id("HX_LC_JAG_02")) {
                const auto st=g.session.query(0,Category::Vehicle,"JTNK");
                CHECK(st.healthBP==11000 && st.priceBP==9000 && st.firepowerBP==11500 && st.buildTimeBP==8500);
            } else if(Id(pair.second)==Id("HX_LC_HIJACK_02")) {
                CHECK(g.session.query(0,Category::Vehicle,"SCHP").healthBP==12000);
            } else {
                const auto st=g.session.query(0,Category::Vehicle,"MOTOR");
                CHECK(st.healthBP==12000 && st.priceBP==8500);
            }
        }
    }
    {
        // HX_S_RAVA_01 德拉库夫·移动兵营：独立稀有、纯规则谓词、按席位隔离与联机编码。
        CHECK(drakuvPrison("RAVA") && !drakuvPrison("HTK"));
        CHECK(drakuvCapacity(8,true,5)==13 && drakuvCapacity(8,false,5)==8 && drakuvCapacity(8,true,0)==8);
        CHECK(drakuvPassengerActive(true,true,"RAVA",true,true));
        CHECK(!drakuvPassengerActive(false,true,"RAVA",true,true));
        CHECK(!drakuvPassengerActive(true,false,"RAVA",true,true));
        CHECK(!drakuvPassengerActive(true,true,"HTK",true,true));
        CHECK(!drakuvPassengerActive(true,true,"RAVA",false,true));
        CHECK(!drakuvPassengerActive(true,true,"RAVA",true,false));
        CHECK(drakuvPassengerRangeAdd(true,true,"RAVA",true,true,1)==1);
        CHECK(drakuvPassengerRangeAdd(true,false,"RAVA",true,true,1)==0);
        CHECK(drakuvPassengerRangeAdd(true,true,"RAVA",false,true,1)==0);
        CHECK(drakuvPassengerRangeAdd(true,true,"RAVA",true,false,1)==0);

        const auto& rc=catalog.at("HX_S_RAVA_01");
        CHECK(!rc.deferred && rc.rarity==Rarity::Rare && rc.pool=="Faction:Soviet" &&
              rc.name=="德拉库夫·移动兵营" && rc.effect==Effect::Data);
        CHECK(rc.all.empty() && rc.any.empty() && rc.group.empty() && rc.groups.empty() &&
              rc.unlockModels.empty() && rc.powerIds.empty());
        CHECK(rc.target.models==std::vector<Id>{"RAVA"} && rc.healthBP==12500 &&
              rc.passengerSlotsAdd==5 && rc.base.v4==1 && rc.weaponRangeAdd==0);
        const std::string expectedText="德拉库夫机动监狱血量 +25%，被绑架的步兵可在监狱内对外开火，载员位容量 +5，载员位射程 +1 格。";
        CHECK(rc.summary==expectedText);
        CHECK(ui::cardFace(rc).summary==expectedText && net::enabled(rc.effect));

        {
            Match m; m.houses=2; m.sides={1,1}; m.factions={"Soviet","Soviet"};
            m.subfactions={"Latin","USSR"};
            Game g(m,subset({"HX_S_RAVA_01"}));
            rarePick(g,"HX_S_RAVA_01");
            CHECK(holdsCard(g.session,0,"HX_S_RAVA_01") && !holdsCard(g.session,1,"HX_S_RAVA_01"));
            CHECK(g.session.query(0,Category::Vehicle,"RAVA").healthBP==12500);
            CHECK(g.session.query(0,Category::Vehicle,"HTNK").healthBP==10000);
            CHECK(g.session.query(1,Category::Vehicle,"RAVA").healthBP==10000);
            CHECK(g.session.weapon(0,"RAVA").passengerSlotsAdd==5 &&
                  g.session.weapon(1,"RAVA").passengerSlotsAdd==0 &&
                  g.session.weapon(0,"HTNK").passengerSlotsAdd==0);
            CHECK(g.session.weapon(0,"RAVA").rangeAdd==0);
        }
        for(const char* sub:{"USSR","Chinese","Latin"}) {
            Match m; m.houses=1; m.sides={1}; m.factions={"Soviet"}; m.subfactions={sub};
            Game g(m,subset({"HX_S_RAVA_01","HX_U_STR_25"}));
            Facts f; f.copyable={"HX_S_RAVA_01"};
            CHECK(g.session.choicesFor(0,"HX_U_STR_25",&f)==std::vector<Id>{"HX_S_RAVA_01"});
        }
        {
            Match m; m.houses=1; m.sides={0}; m.factions={"Allied"}; m.subfactions={"USA"};
            Game g(m,subset({"HX_S_RAVA_01","HX_U_STR_25"}));
            Facts f; f.copyable={"HX_S_RAVA_01"};
            CHECK(g.session.choicesFor(0,"HX_U_STR_25",&f).empty());
        }
        {
            auto packet=net::encode({0,1,Operation::Pick,7,4,1,{"HX_S_RAVA_01"}},&catalog);
            CHECK(packet.has_value());
            net::Sync peer{7,3,3};
            CHECK(peer.accept(0,*packet,HouseState{},&catalog));
            CHECK(peer.inbox.front().targets==std::vector<Id>{"HX_S_RAVA_01"});
            CHECK(!peer.accept(0,*packet,HouseState{},&catalog));
        }
    }
    {
        Match match; match.houses=2; match.sides={1,1}; match.factions={"Soviet","Soviet"};
        match.subfactions={"USSR","Chinese"};
        const auto defs=subset({"HX_S_NUK_04","HX_S_NUK_05","HX_S_NUK_06"});
        Game left(match,defs),right(match,defs);
        initPick(left,"HX_S_NUK_04");initPick(right,"HX_S_NUK_04");
        for(auto* game:{&left,&right}) {
            reliefToken(*game);game->open();game->pick("HX_S_NUK_05");
            CHECK(game->session.queryPower(0,"PackAttackSpecial").formationFactor==2);
            buyTier(*game,3);game->open();
        }
        auto& state=left.state();
        auto& offer=state.offer;
        auto choice=std::find(offer.choices.begin(),offer.choices.end(),"HX_S_NUK_06");
        CHECK(choice!=offer.choices.end());
        auto packet=net::encode({0,state.lastSequence+1,Operation::Pick,state.queue.front().id,
            offer.version,unsigned(choice-offer.choices.begin())},&defs);
        for(auto* game:{&left,&right}) {
            net::Sync sync{7,3,3};
            CHECK(packet && sync.accept(0,*packet,game->state(),&defs));
            CHECK(game->step(sync.inbox).results.at(0).second==Result::Ok);
            for(auto power:{"RadAttackSpecial","PackAttackSpecial"}) {
                auto p=game->session.queryPower(0,power),other=game->session.queryPower(1,power);
                CHECK(p.approachSteps==4 && p.exposureBP==12000 && p.cooldownBP==7500);
                CHECK(formation(2,p.formationFactor,p.countAdd)==6 && formation(4,p.formationFactor,p.countAdd)==10);
                CHECK(formation(4,other.formationFactor,other.countAdd)==4 && other.approachSteps==1);
            }
        }
        CHECK(left.session.save()==right.session.save());
        Game solo(match,subset({"HX_S_NUK_06"}));
        prismaticPick(solo,"HX_S_NUK_06");
        auto p=solo.session.queryPower(0,"PackAttackSpecial");
        CHECK(p.approachSteps==1 && formation(4,p.formationFactor,p.countAdd)==6);
        Game nuke(match,subset({"HX_S_NUK_07"}));
        prismaticPick(nuke,"HX_S_NUK_07");
        CHECK(nuke.session.buildLimitBonus(0,"NAMISL")==1 && nuke.session.buildLimitBonus(1,"NAMISL")==0);
        CHECK(nuke.session.queryPower(0,"NukeSpecial").cooldownBP==7500);
        Game tower(match,subset({"HX_USR_ANTI_01","HX_S_NUK_02"}));
        initPick(tower,"HX_USR_ANTI_01");
        CHECK(tower.session.queryPower(0,"DisruptorSpecial").priceBP==8000);
        reliefToken(tower);tower.open();tower.pick("HX_S_NUK_02");
        auto cost=tower.session.queryPower(0,"DisruptorSpecial");
        CHECK(cost.priceBP==4000 && cost.cooldownBP==5100);
        Game iron(match,subset({"HX_S_IRON_01"}));
        initPick(iron,"HX_S_IRON_01");
        auto shield=iron.session.queryPower(0,"IronCurtainSpecial");
        CHECK(shield.durationBP==12500 && shield.cooldownBP==7500);
    }
    CHECK(ironFrames(13000)==780);
    Silos pair;
    CHECK(!pair.update(10,20) && !pair.update(10,20) && pair.update(20,0));
    CHECK(!pair.update(20,30) && !pair.update(20,0));
    CHECK(empTime(90,0,5000)==45 && empTime(44,45,5000)==44 && empTime(74,44,5000)==59);
    CHECK(tierTwoDriver(5,"ROADR") && tierTwoDriver(11,"ARMAW") && !tierTwoDriver(9,"APOC"));
    Magazine clip;
    clip.sync(1,2);CHECK(clip.rounds==2 && clip.fire());
    clip.sync(1,2);CHECK(clip.rounds==1 && !clip.fire());
    clip.sync(0,2);CHECK(clip.rounds==0);
    clip.sync(1,2);CHECK(clip.rounds==2);
    std::set<std::pair<int,int>> fireCells;
    fireLine(7,2,3,4,[&](int x,int y){fireCells.emplace(x,y);});
    CHECK(fireCells.size()==5 && fireCells.count({7,2}) && fireCells.count({3,4}));
    CHECK(catalog.at("HX_USR_HERO_02").groups==catalog.at("HX_USR_HERO_03").groups);
    CHECK(catalog.at("HX_LC_MORA_03").groups==catalog.at("HX_LC_MORA_04").groups);
    CHECK(catalog.at("HX_LC_MORA_04").base.v1==225 && catalog.at("HX_LC_MORA_04").base.v2==30);
    CHECK(catalog.at("HX_CN_GYRO_01").priceBP==6000 && catalog.at("HX_CN_GYRO_01").healthBP==12000);
    CHECK(catalog.at("HX_S_TER_03").priceBP==7000 && catalog.at("HX_S_TER_03").buildTimeBP==7500);
    CHECK(catalog.at("HX_S_TER_04").healthBP==12500 && catalog.at("HX_USR_MAG_03").power.durationBP==20000);
    CHECK(catalog.at("HX_S_INF_05").effect==Effect::Data && !catalog.at("HX_S_INF_05").deferred &&
          catalog.at("HX_CN_BUNK_01").effect==Effect::Data && !catalog.at("HX_CN_BUNK_01").deferred);
    {
        Match dm;dm.houses=1;dm.sides={1};dm.factions={"Soviet"};dm.subfactions={"USSR"};
        Game drone(dm,subset({"HX_S_TER_02","HX_S_TER_03"}));
        rarePick(drone,"HX_S_TER_02");
        buyTier(drone,3);
        drone.open();drone.pick("HX_S_TER_03");
        CHECK(drone.session.query(0,Category::Vehicle,"DRON").priceBP==5950);
        Match gm;gm.houses=1;gm.sides={1};gm.factions={"Soviet"};gm.subfactions={"Chinese"};
        Game gyro(gm,subset({"HX_CN_GYRO_01"}));
        initPick(gyro,"HX_CN_GYRO_01");
        CHECK(gyro.session.query(0,Category::Infantry,"GYRO").priceBP==6000);
    }
    CHECK(catalog.at("HX_S_NUK_08").base.v1==2 && catalog.at("HX_S_NUK_08").base.v2==2500);
    CHECK(catalog.at("HX_S_KIR_03").base.v1==40000);
    CHECK(catalog.at("HX_USR_HERO_01").buildTimeBP==10000);
    CHECK(catalog.at("HX_EP_YURI_01").buildTimeBP==10000 && catalog.at("HX_EP_YURI_01").healthBP==15000 &&
          catalog.at("HX_ES_RASH_01").healthBP==15000);
    for(auto model:{"REZNOV","KRUKOV"}) {
        CHECK(runtime::hero(model));
        CHECK(std::string_view(runtime::heroTimeReference(model))=="CHITZ");
    }
    CHECK(std::string_view(runtime::heroTimeReference("YURIX"))=="LIBRA");
    CHECK(!runtime::heroTimeReference("RHAD") && !runtime::heroTimeReference("TANY"));
    CHECK(runtime::heroBaseLimit("RHAD",INT_MAX,true)==1);
    CHECK(runtime::heroBaseLimit("RHAD",INT_MAX,false)==INT_MAX);
    CHECK(runtime::heroBaseLimit("RHAD",1,true)==1);
    CHECK(runtime::heroBaseLimit("DOG",INT_MAX,true)==INT_MAX);
    CHECK(catalog.at("HX_E_GENE_08").name=="英雄复制" && catalog.at("HX_E_GENE_09").name=="记忆继承");
    CHECK(catalog.at("HX_E_GENE_08").rarity==Rarity::Prismatic && catalog.at("HX_E_GENE_08").all.empty() &&
          catalog.at("HX_E_GENE_08").exclude==std::vector<Id>{"HX_E_GENE_09"});
    CHECK(catalog.at("HX_E_GENE_09").rarity==Rarity::Prismatic && catalog.at("HX_E_GENE_09").all.empty() &&
          catalog.at("HX_E_GENE_09").powerIds.empty() && catalog.at("HX_E_GENE_09").buildLimitAdd==1 &&
          catalog.at("HX_E_GENE_09").exclude==std::vector<Id>{"HX_E_GENE_08"});
    CHECK(!catalog.all().count("HX_E_GENE_07") && !catalog.all().count("HX_E_STL_02"));
    for(auto* id:{"HX_E_STL_01","HX_E_STL_11","HX_E_GENE_12","HX_E_MIND_12","HX_E_BLD_04","HX_E_BLD_05"})
        CHECK(!catalog.at(id).deferred && catalog.at(id).pool=="Faction:Epsilon");
    CHECK(!catalog.at("HX_E_GENE_08").deferred && !catalog.at("HX_E_GENE_09").deferred &&
          catalog.at("HX_E_GENE_08").base.v1==30 && catalog.at("HX_E_GENE_08").priceBP==5000 &&
          catalog.at("HX_E_GENE_08").buildTimeBP==5000);
    CHECK(catalog.at("HX_E_STL_01").name=="静默领域" && catalog.at("HX_E_STL_01").rarity==Rarity::Rare &&
          catalog.at("HX_E_STL_01").all.empty());
    CHECK(catalog.at("HX_E_STL_03").all.empty() && !catalog.at("HX_E_STL_03").deferred);
    for(auto* id:{"HX_E_STL_11","HX_E_GENE_12","HX_E_MIND_12"}) {
        CHECK(catalog.at(id).rarity==Rarity::Prismatic && catalog.at(id).all.empty() && catalog.at(id).any.empty());
    }
    // Fixed model/building panel specs live in Value slots, not Summary; limits and effect deltas stay on cards.
    CHECK(catalog.at("HX_E_GENE_12").unlockModels==std::vector<Id>{"HXDNOA"} && catalog.at("HX_E_GENE_12").buildLimitAdd==0 &&
          catalog.at("HX_E_GENE_12").base.v1==800 && catalog.at("HX_E_GENE_12").base.v2==600 &&
          catalog.at("HX_E_GENE_12").base.v3==1500 && catalog.at("HX_E_GENE_12").base.v4==100);
    CHECK(catalog.at("HX_E_BLD_04").rarity==Rarity::Rare && catalog.at("HX_E_BLD_04").all.empty() &&
          catalog.at("HX_E_BLD_04").unlockModels==std::vector<Id>({"HXYAROCK","HXLUNR","HXGRAV"}) &&
          catalog.at("HX_E_BLD_04").base.v1==1000 && catalog.at("HX_E_BLD_04").base.v2==900 &&
          catalog.at("HX_E_BLD_04").base.v3==450 && catalog.at("HX_E_BLD_04").base.v4==800);
    CHECK(catalog.at("HX_E_STL_11").base.v1==450 && catalog.at("HX_E_STL_11").base.v2==75 &&
          catalog.at("HX_E_STL_11").base.v3==6);
    CHECK(catalog.at("HX_EP_FIELD_01").base.v1==150 && catalog.at("HX_EP_FIELD_01").base.v2==30);
    CHECK(catalog.at("HX_E_BLD_05").rarity==Rarity::Prismatic && catalog.at("HX_E_BLD_05").all.empty() &&
          catalog.at("HX_E_BLD_05").unlockModels==std::vector<Id>{"HXCAE02"} &&
          catalog.at("HX_E_BLD_05").buildLimitAdd==4 &&
          catalog.at("HX_E_BLD_05").base.v1==2000 && catalog.at("HX_E_BLD_05").base.v2==900);
    for(auto* wh:{"MagnetShiftWH","MagnetShift2WH","MagneticStop","MagneticStopE","MagneticHold"})
        CHECK(hex::epsilon::isMagneticControlWarhead(wh));
    for(auto* wh:{"MagneShakeWH","GeneburstWH","DummyWH",""})
        CHECK(!hex::epsilon::isMagneticControlWarhead(wh));
    CHECK(catalog.at("HX_U_STR_14").effect==Effect::WarBehemoth && catalog.at("HX_U_STR_14").base.v2==1);
    {
        using namespace hex::runtime;
        // Direct state-machine checks with CDTimer Start/GetTimeLeft frame semantics.
        SniperMagazine mag;
        CHECK(mag.afterShot(100)==3 && mag.afterShot(103)==3 && mag.afterShot(106)==3);
        CHECK(mag.rounds==1);
        CHECK(mag.afterShot(109)>=2 && mag.rounds==0 && mag.emptyPhase && mag.refillAt==169);
        CHECK(mag.tick(168)>=2 && mag.rounds==0);
        CHECK(mag.tick(169)==-1 && mag.rounds==1 && mag.refillAt==169+45 && mag.emptyPhase);
        // Idle refill from 1 to full on 45-frame cadence and stops at capacity, clearing emptyPhase.
        CHECK(mag.tick(169+45-1)==-1 && mag.rounds==1);
        CHECK(mag.tick(169+45)==-1 && mag.rounds==2);
        CHECK(mag.tick(169+90)==-1 && mag.rounds==3);
        CHECK(mag.tick(169+135)==-1 && mag.rounds==4 && mag.refillAt==0 && !mag.emptyPhase);
        // Kill reload adds 1 round immediately, respects 3s cooldown, never wastes cooldown at full mag.
        SniperMagazine fullMag; const int fullBefore=fullMag.rounds;
        CHECK(!fullMag.onKill(200) && fullMag.killReadyAt==0 && fullMag.rounds==fullBefore);
        fullMag.afterShot(200); // 3 rounds left
        CHECK(fullMag.onKill(201) && fullMag.rounds==4);
        fullMag.afterShot(202); // 3 rounds left
        CHECK(!fullMag.onKill(201+44));
        CHECK(fullMag.onKill(201+45) && fullMag.rounds==4);
        // Full trigger simulation under BOTH frame-hook orders: native fire check before or after tick.
        // Mirrors CDTimerClass::Start(d): GetTimeLeft = max(0, d - (now - startFrame)).
        struct FakeRearm {
            Frame startFrame=-1; int dur=0;
            void begin(Frame now,int d){startFrame=now;dur=d;}
            int left(Frame now) const { if(startFrame<0) return 0; int l=dur-int(now-startFrame); return l>0?l:0; }
        };
        for(int order=0;order<2;++order) {
            SniperMagazine m2;
            FakeRearm timer;
            std::vector<long long> shots;
            long long now=0;
            size_t resumeIdx=0;
            auto fireIfReady=[&]() {
                if(timer.left(now)>0) return;
                CHECK(m2.rounds>0); // native must NEVER fire an unchambered round
                shots.push_back(now);
                int d=m2.afterShot(now);
                timer.begin(now,std::max(1,d));
            };
            for(now=0; now<700; ++now) {
                const bool holdFire=(now>=200 && now<400);
                if(now==400) {
                    CHECK(m2.rounds==hex::runtime::SniperMagazine::capacity && !m2.emptyPhase && m2.refillAt==0);
                    resumeIdx=shots.size();
                }
                if(order==0) {
                    if(!holdFire) fireIfReady();
                    int ov=m2.tick(now);
                    if(ov>=0) timer.begin(now,std::max(1,ov));
                } else {
                    int ov=m2.tick(now);
                    if(ov>=0) timer.begin(now,std::max(1,ov));
                    if(!holdFire) fireIfReady();
                }
            }
            CHECK(shots.size()>=resumeIdx+5 && resumeIdx>=7);
            CHECK(shots[1]-shots[0]==3 && shots[2]-shots[1]==3 && shots[3]-shots[2]==3); // 0.2s burst cadence
            CHECK(shots[4]-shots[3]>=60 && shots[4]-shots[3]<=62); // ~4s empty-first round
            CHECK(shots[5]-shots[4]==45 && shots[6]-shots[5]==45);   // sustained 3s refill cadence, not 4s loop
            CHECK(shots[resumeIdx+1]-shots[resumeIdx]==3 && shots[resumeIdx+2]-shots[resumeIdx+1]==3 &&
                  shots[resumeIdx+3]-shots[resumeIdx+2]==3);        // recovered full magazine bursts again
            CHECK(shots[resumeIdx+4]-shots[resumeIdx+3]>=60 && shots[resumeIdx+4]-shots[resumeIdx+3]<=62);
        }
        // All 8 painter card combinations map to a prepared clone with matching spec values.
        for(int mask=0;mask<8;++mask) {
            const auto p=painterSpec(mask&1,mask&2,mask&4);
            const std::string id=painterCloneId(p);
            if(!(mask&7)) {CHECK(p.radius==4 && !p.weakenAttack);continue;}
            CHECK(p.radius==((mask&2) && !(mask&4)?3:4));
            CHECK(p.durationFrames==(mask&1?750:600));
            CHECK(p.decloakFrames==((mask&1 || mask&4)?150:0));
            CHECK(p.weakenAttack==bool(mask&6));
            if(mask&4) {
                CHECK(p.armorPercent==70 && p.radius==4 && p.weakenAttack && p.decloakFrames==150);
                CHECK(id==((mask&1)?"HXPainterFull50WH":"HXPainterFull40WH"));
            } else if(!(mask&2)) CHECK(id=="HXPainterT2WH" && p.armorPercent==70);
            else if(mask&1) CHECK(id=="HXPainterArea50WH" && p.armorPercent==70);
            else CHECK(id=="HXPainterBaseAreaWH" && p.armorPercent==80 && p.decloakFrames==0);
        }
        // Mingwei auto-aim: Guard/Area_Guard/Move/AttackMove yes; manual Attack/Capture/Repair no.
        CHECK(mingweiAutoAcquireMission(5) && mingweiAutoAcquireMission(11) &&
              mingweiAutoAcquireMission(2) && mingweiAutoAcquireMission(29));
        CHECK(!mingweiAutoAcquireMission(1) && !mingweiAutoAcquireMission(8) && !mingweiAutoAcquireMission(20));
    }
    {
        const std::map<Id,std::string> expectedSummaries={
            {"HX_E_BLD_04","解锁火箭发射平台，建造后可以生产月球飞行兵和力神飞碟。"},
            {"HX_E_GENE_12","解锁暴龙（需要合成缸），攻击时可恢复周围友方暴龙的血量。"},
            {"HX_E_BLD_05","解锁防御建筑尤里雕像（需要 T3 科技，限造 4 座）。"},
            {"HX_EP_YURI_01","解锁英雄单位尤里本尊（需要 T3 科技），自身血量 +50%，同时只能控制 1 个目标，还可控制敌方建筑、半机械步兵和地面无人单位。"},
            {"HX_ES_RASH_01","解锁英雄单位拉什迪（需要 T3 科技），自身血量 +50%。"},
            {"HX_EH_HADES_01","解锁史诗载具冥府守护神（需要 T3 科技）。"},
            {"HX_E_MIND_05","心灵专家类单位可多控制 1 个目标。"},
            {"HX_EP_LIBRA_05","天秤伤害 +20%，解锁终结冲击和终极风暴。"},
            {"HX_E_STL_11","己方地面单位静止 30 秒后隐形，连续移动 5 秒或攻击时解除。"},
            {"HX_EP_FIELD_01","己方单位免疫所有磁力效果；己方载具死亡时，在原地留下持续 10 秒的减速磁力场。"},
        };
        for(const auto& [id,text]:expectedSummaries) {
            const auto& s=catalog.at(id).summary;
            CHECK(s==text);
            for(auto* bad:{"$","帧","原生","高科","科技前置","自动索敌","同马尔翁","与天秤相同","不限制生产数量","每名天秤均可适用"})
                CHECK(s.find(bad)==std::string::npos);
        }
        // Unified player-card terminology lock-in across INI Summary and template-generated faces.
    for(const auto& [id,c]:catalog.all()) {
        const auto* b=hex::runtime::binding(c.effect);
        const std::string face=c.summary.empty()?(b?hex::runtime::describe(*b,c.base):std::string()):c.summary;
        for(auto* bad:{"CD","造价","建造价格","费用","生命","训练时间","生产时间","帧","**"," / ","→","高科","建筑死亡","阵亡","击杀","攻击力","火力","攻速","移动速度","我方","友军","减伤","易伤","冷却时间","射速","被毁"}) {
            if(face.find(bad)!=std::string::npos)
                std::cerr << "TERM_LOCK_FAIL id=" << id << " bad=" << bad << " face=" << face << "\n";
            CHECK(face.find(bad)==std::string::npos);
        }
    }
    CHECK(catalog.at("HX_E_STL_01").summary.find("−40%")!=std::string::npos &&
              catalog.at("HX_E_STL_01").summary.find("−10%")!=std::string::npos);
        CHECK(catalog.at("HX_E_MIND_12").summary.find("50%")!=std::string::npos);
        for(auto* id:{"HX_E_MIND_10","HX_EP_CTRL_05","HX_EP_LIBRA_04","HX_EH_LARIN_03"})
            CHECK(catalog.at(id).summary.find("若已持有")!=std::string::npos);
        CHECK(catalog.at("HX_EP_YURI_01").summary.find("限造") == std::string::npos &&
              catalog.at("HX_EP_YURI_01").summary.find("建造上限") == std::string::npos);
    }
    {
        Match m; m.houses=1; m.sides={2}; m.factions={"Epsilon"}; m.subfactions={"PsiCorps"};
        Game a(m,subset({"HX_E_GENE_08","HX_E_GENE_09","HX_U_STR_25"}));
        prismaticPick(a,"HX_E_GENE_08");
        a.facts[0].copyable={"HX_E_GENE_09"};
        CHECK(std::any_of(a.state().grants.begin(),a.state().grants.end(),[](const Grant& x){return x.card=="HX_E_GENE_08";}) &&
              a.session.choicesFor(0,"HX_U_STR_25",&a.facts[0]).empty());
        CHECK(a.session.query(0,Category::Building,"NACLON").priceBP==5000 &&
              a.session.query(0,Category::Building,"NACLON").buildTimeBP==5000);
        Game b(m,subset({"HX_E_GENE_08","HX_E_GENE_09","HX_U_STR_25"}));
        prismaticPick(b,"HX_E_GENE_09");
        b.facts[0].copyable={"HX_E_GENE_08"};
        CHECK(std::any_of(b.state().grants.begin(),b.state().grants.end(),[](const Grant& x){return x.card=="HX_E_GENE_09";}) &&
              b.session.choicesFor(0,"HX_U_STR_25",&b.facts[0]).empty());
        CHECK(b.session.buildLimitBonus(0,"NACLON")==1);
    }
    CHECK(catalog.at("HX_EP_TNK_02").base.v3==450);
    CHECK(catalog.at("HX_EP_YURI_01").buildLimitAdd==1 && catalog.at("HX_EP_YURI_01").unlockModels==std::vector<Id>{"YURIX"});
    CHECK(catalog.at("HX_EH_HADES_01").base.v1==3000 && catalog.at("HX_EH_HADES_01").base.v2==3600 &&
          catalog.at("HX_EH_HADES_01").base.v3==16 && catalog.at("HX_EH_HADES_01").base.v4==4000 &&
          catalog.at("HX_EH_HADES_01").speedBP==10000 && catalog.at("HX_EH_HADES_01").speedFlat==0);
    CHECK(catalog.at("HX_EP_LIBRA_05").base.v1==900 && catalog.at("HX_EP_LIBRA_05").base.v2==2700);
    CHECK(catalog.at("HX_EP_LIBRA_05").base.v3==150 && catalog.at("HX_EP_LIBRA_05").base.v4==80);
    CHECK(catalog.at("HX_EP_LIBRA_05").base.v5==16 && catalog.at("HX_EP_LIBRA_05").base.v6==5);
    CHECK(epsilon::omegaSlot("HXOmegaBlast")==0 && epsilon::omegaSlot("HXOmegaStorm")==1);
    CHECK(epsilon::omegaSlot("HXOmegaWH")==-1);
    {
        epsilon::OmegaChoice blast,storm;
        blast.consider(17,1300,400);
        blast.consider(23,0,400);
        storm.consider(23,3100,400);
        storm.consider(17,2200,400);
        CHECK(blast.caster==23 && blast.due==0);
        CHECK(storm.caster==17 && storm.due==2200);
        epsilon::OmegaChoice ready;
        ready.consider(23,0,1300);
        ready.consider(17,1300,1300);
        CHECK(ready.caster==17 && ready.due==0);
    }
    CHECK(catalog.at("HX_USR_VOLK_03").firepowerBP==10000 &&
          catalog.at("HX_USR_VOLK_03").base.v3==5000);
    CHECK(catalog.at("HX_USR_HERO_02").base.v1==3000 &&
          catalog.at("HX_USR_HERO_03").base.v1==4000);
    CHECK(catalog.at("HX_S_AIR_01").healthBP==12500 &&
          catalog.at("HX_S_AIR_01").firepowerBP==12000);
    Match m; m.sides={1}; m.factions={"Soviet"}; m.subfactions={"USSR"};
    Game g(m,subset({"HX_S_INF_01","HX_S_INF_02","HX_S_INF_03","HX_S_KIR_01","HX_S_KIR_02"}));
    initPick(g,"HX_S_INF_01");
    CHECK(g.session.query(0,Category::Infantry,"E2").priceBP==8000);
    CHECK(g.session.query(0,Category::Infantry,"SHK").priceBP==10000);
    reliefToken(g); g.open(); CHECK(!g.has("HX_S_KIR_02")); g.pick("HX_S_INF_02");
    buyTier(g,3); g.open(); g.pick("HX_S_INF_03");
    CHECK(g.session.query(0,Category::Infantry,"E2").priceBP==800);
    CHECK(catalog.at("HX_USR_ABN_04").all==std::vector<Id>{"HX_USR_ABN_02"});
    CHECK(!catalog.at("HX_USR_ABN_04").groups.empty());
    CHECK(catalog.at("HX_USR_ABN_03").groups==catalog.at("HX_USR_ABN_04").groups);
    CHECK(catalog.at("HX_S_IRON_02").all==std::vector<Id>{"HX_S_IRON_01"});
    int count=0;
    CHECK(!conscript(count,false,false) && !count);
    CHECK(!conscript(count,true,false) && count==1);
    CHECK(conscript(count,true,false) && !count);
    CHECK(conscript(count,true,true) && !count);
    CHECK(!thirdHit(count) && !thirdHit(count) && thirdHit(count)==30 && !count);
    CHECK(capacity("HTK",2,true,false,false)==3 && capacity("SCAR",2,true,false,false)==3);
    CHECK(capacity("CNTR",5,true,true,false)==8 && capacity("APOC",1,false,false,true)==0);
    CHECK(capacity("FV",1,true,true,true)==1);
    CHECK(sharedFunds(100,3,0)==34 && sharedFunds(100,3,1)==33 && sharedFunds(100,3,2)==33);
    CHECK(sharedFunds(1,0,0)==0);
    for(bool wide:{false,true}) {
        int cells=0;
        for(int x=-3;x<=3;x++) for(int y=-3;y<=3;y++) cells+=ironArea(x,y,wide);
        CHECK(cells==(wide?16:9));
    }
    Overdrive first,second;
    CHECK(first.trigger(1,false) && first.active(300) && !first.active(301));
    CHECK(first.trigger(751,false));
    CHECK(second.trigger(1,true) && second.active(225) && !second.active(226));
    CHECK(!second.trigger(600,true));
    // B1: duration is base 600 scaled by aggregated PowerDurationBP; two +25% cards multiply to 15625 -> 938 (rounded).
    CHECK(ironFrames(10000)==600 && ironFrames(12500)==750 && ironFrames(15625)==938);
    const auto heavy=tanks(true,true,false),rain=tanks(true,false,true),base=tanks(false,false,false);
    CHECK(base.hydra==2 && base.killer==2 && !base.elite);
    CHECK(heavy.hydra==3 && heavy.killer==5 && heavy.tesla==2 && heavy.elite);
    CHECK(rain.hydra==4 && rain.killer==4 && !rain.tesla && rain.elite);
    CHECK(ivanChainPlantMode(true,true,false)==IvanChainPlant::AresRegistered);
    CHECK(ivanChainPlantMode(true,true,true)==IvanChainPlant::Skip);
    CHECK(ivanChainPlantMode(true,false,false)==IvanChainPlant::Skip);
    CHECK(ivanChainPlantMode(false,false,false)==IvanChainPlant::NativeOnly);
    CHECK(ivanChainPlantMode(false,true,true)==IvanChainPlant::Skip);
}
void standaloneSuite() {
    // 规范门禁：每张可被动授予/复制的卡，在没有任何前置卡时也能独立授予并结算。
    int checked=0;
    for (const auto& entry:catalog.all()) {
        const auto& c=entry.second;
        if (c.deferred || c.effect==Effect::CardCopy || !copyableEffect(c.effect)) continue;
        Catalog isolated=catalog;
        isolated.restrictTo([&](const Card& x){return x.id=="HX_U_STR_25" || x.id==c.id;});
        Match m; m.houses=1; m.seed=1;
        if(c.pool.rfind("Faction:",0)==0) m.factions={c.pool.substr(8)};
        if(c.pool.rfind("SubFaction:",0)==0) m.subfactions={c.pool.substr(11)};
        if(isFoehnPool(c)) m.factions={"Foehn"};
        if(epsilon::card(c.id)) {m.factions={"Epsilon"};m.sides={2};}
        Game g(m,isolated);
        if(!c.requiresBuildable.empty()) g.facts[0].buildable.insert(c.requiresBuildable);
        g.step(); g.open();
        const auto& first=g.state().offer.choices;
        auto tactic=std::find_if(first.begin(),first.end(),isTactic);
        CHECK(tactic!=first.end());
        g.act(Operation::Pick,unsigned(tactic-first.begin()));
        if(c.id=="HX_F_V1C_25") {
            // Buying tier 2 would permanently close the early mining window.
            for(int i=1;i<=5;++i) {
                g.until(TimeBeatFrames[i]);
                if(i<5) consumeTactic(g);
            }
        } else buyTier(g,3);
        g.facts[0].copyable={c.id};
        g.open();
        CHECK(g.has("HX_U_STR_25"));
        g.pickTargets("HX_U_STR_25",{c.id});
        bool granted=false;
        for(const auto& x:g.state().grants) {
            CHECK(x.card!="HX_U_STR_25");
            if(x.card==c.id) granted=true;
        }
        CHECK(granted && g.state().grants.size()==1);
        if(c.buildLimitAdd>0 && c.unlockModels.empty()) {
            CHECK(runtime::changesProduction(c));
            for(const auto& model:c.target.models) {
                const int bonus=g.session.buildLimitBonus(0,model);
                CHECK(bonus==c.buildLimitAdd);
                const int native=model=="NAIRDM"?2:1;
                const int cap=native+bonus;
                CHECK(BQ_Remaining(cap,native,0,0,0,50)==bonus);
                CHECK(BQ_Remaining(cap,cap,0,0,0,50)==0);
                CHECK(BQ_Remaining(cap,cap-1,0,0,0,50)==1); // destroyed or sold
                CHECK(BQ_Remaining(cap,cap-1,0,0,1,50)==0); // replacement reserved
                CHECK(BQ_Remaining(cap,cap,1,1,0,50)==0); // awaiting placement
            }
        }
        if(c.id=="HX_FC_V1P_10") {
            CHECK(g.session.weapon(0,"EUREKA").rangeAdd==4);
            CHECK(g.session.weapon(0,"AHVYBOT2B").rangeAdd==0);
            CHECK(g.session.weapon(1,"EUREKA").rangeAdd==0);
        }
        if(c.id=="HX_ES_RASH_01") {
            auto stats=g.session.query(0,Category::Infantry,"RHAD");
            CHECK(g.session.unlocks(0,"RHAD") && stats.priceBP==15000 && stats.buildTimeBP==10000 &&
                  stats.healthBP==15000);
            CHECK(c.base.v1==1050 && hxdisplay::estimate(c.base.v1,stats.buildTimeBP)==70);
        }
        if(c.id=="HX_F_V1P_12") {
            auto stats=g.session.query(0,Category::Infantry,"RHAD");
            CHECK(g.session.unlocks(0,"RHAD") && stats.priceBP==15000 && stats.buildTimeBP==7500 &&
                  stats.healthBP==15000);
            CHECK(c.base.v1==1050 && hxdisplay::estimate(c.base.v1,stats.buildTimeBP)==53);
        }
        if(c.id=="HX_S_RAVA_01") {
            CHECK(g.session.query(0,Category::Vehicle,"RAVA").healthBP==12500);
            CHECK(g.session.query(0,Category::Vehicle,"HTNK").healthBP==10000);
            CHECK(g.session.weapon(0,"RAVA").passengerSlotsAdd==5);
            CHECK(g.session.weapon(0,"RAVA").rangeAdd==0);
        }
        for(Category cat:{Category::Infantry,Category::Vehicle,Category::Aircraft,Category::Building,
                          Category::Defense,Category::Production,Category::Superweapon,Category::Other})
            (void)g.session.query(0,cat);
        g.step();
        ++checked;
    }
    int extra=0;
    for(auto& [id,c]:catalog.all()) if(!c.deferred && isFoehnPool(c)) ++extra;
    int expectedChecked=0;
    for(const auto& [id,c]:catalog.all())
        if(!c.deferred && c.effect!=Effect::CardCopy && copyableEffect(c.effect)) ++expectedChecked;
    CHECK(checked==expectedChecked && checked==585 && extra==114);
}
void cryoSuite() {
    Match pacific; pacific.sides={0}; pacific.factions={"Allied"}; pacific.subfactions={"Pacific"};
    Game g(pacific,subset({"HX_PA_CRYO_03","HX_PA_ART_10"}));
    initPick(g,"HX_PA_CRYO_03");
    CHECK(g.session.query(0,Category::Defense,"GACRYOS").priceBP==7500);
    CHECK(g.session.query(0,Category::Building,"GACRYO").priceBP==10000);
    CHECK(g.session.query(0,Category::Building,"GAPOWR").priceBP==10000);
    CHECK(!runtime::cryoFor(catalog,g.state(),"HOWI",{}).active());
    reliefToken(g); g.open(); g.pick("HX_PA_ART_10");
    const auto mine=runtime::cryoFor(catalog,g.state(),"GACRYO",{});
    const auto gun=runtime::cryoFor(catalog,g.state(),"HOWI",{});
    CHECK(!runtime::cryoFor(catalog,g.state(),"MTNK",{}).active());
    CHECK(mine.duration==5*TicksPerSecond && gun.duration==3*TicksPerSecond);
    CHECK(mine.radius==2 && gun.radius==2);
    runtime::CryoField a({0,mine,true},10,10,100), b({0,gun},10,10,100);
    int pulses=0;
    for(int frame=100;frame<=176;++frame) {
        pulses+=a.damageDue(frame);
        CHECK(!b.damageDue(frame));
    }
    CHECK(pulses==5 && a.damageDue(101) && !a.damageDue(176));
    CHECK(!a.contains(100,10,10,true,true) && a.contains(101,10,10,true,true));
    CHECK(a.contains(175,12,10,true,true) && !a.contains(176,12,10,true,true));
    CHECK(!a.contains(101,12,11,true,true) && !a.contains(101,10,10,false,true));
    CHECK(!a.contains(101,10,10,true,false));
    CHECK(b.contains(145,10,10,true,true) && !b.contains(146,10,10,true,true));
    runtime::CryoMods inf,vehicle;
    inf.include(gun,true); vehicle.include(gun,false);
    CHECK(inf.speedBP==6000 && inf.takenBP==12000 && vehicle.takenBP==10000);
    inf.include(mine,true); inf.include(gun,true);
    CHECK(inf.speedBP==5000 && inf.takenBP==12000);
    runtime::CryoMods mineOnly; mineOnly.include(mine,true);
    CHECK(mineOnly.speedBP==5000 && mineOnly.takenBP==10000);
    Match us=pacific; us.subfactions={"USA"};
    Game foreign(us,subset({"HX_PA_CRYO_03","HX_PA_ART_10","HX_U_STR_25"}));
    foreign.facts[0].copyable={"HX_PA_CRYO_03","HX_PA_ART_10"};
    CHECK(foreign.session.choicesFor(0,"HX_U_STR_25",&foreign.facts[0]).empty());
    for(auto fields:{"CryoDuration=45","SourceModels=HOWI\nCryoSpeedBP=5000\nCryoRadius=0\nCryoDuration=45"}) {
        bool rejected=false;
        try { parse(std::string("[HX_U_BAD]\nName=Invalid\nRarity=Rare\nEffect=Data\n")+fields); }
        catch(const std::invalid_argument&) { rejected=true; }
        CHECK(rejected);
    }
}
void alliedSuite() {
    CHECK(runtime::thorChain(false,false).targets==0);
    CHECK(runtime::thorChain(true,false).targets==2 && runtime::thorChain(true,false).percent==50);
    CHECK(runtime::thorChain(false,true).targets==4 && runtime::thorChain(false,true).percent==60);
    CHECK(runtime::thorChain(true,true).targets==4 && runtime::thorChain(true,true).percent==60);
    CHECK(runtime::ifvPassengerDamageBonus(false,false,false)==0);
    CHECK(runtime::ifvPassengerDamageBonus(true,false,false)==10);
    CHECK(runtime::ifvPassengerDamageBonus(false,true,false)==20);
    CHECK(runtime::ifvPassengerDamageBonus(true,true,true)==50);
    CHECK(runtime::paladinCampaignRange(2176)==1792 && runtime::paladinCampaignRange(2304)==1920);
    { // 盟军平衡调整：卡面参数、品质与前置、选择器范围锁定
        CHECK(catalog.at("HX_EU_INF_22").priceBP==13000 && catalog.at("HX_EU_INF_22").buildTimeBP==11000);
        CHECK(catalog.at("HX_EU_INF_22").speedFlat==0 && catalog.at("HX_EU_INF_22").visionBonus==0);
        CHECK(catalog.at("HX_US_INF_10").priceBP==9000 && catalog.at("HX_US_INF_10").healthBP==12500);
        CHECK(catalog.at("HX_US_INF_01").priceBP==7500 && catalog.at("HX_US_INF_01").buildTimeBP==7500 &&
              catalog.at("HX_US_INF_01").healthBP==12500 &&
              catalog.at("HX_US_INF_01").target.models==std::vector<Id>({"TANY","GHOST"}));
        CHECK(catalog.at("HX_A_IFV_20").healthBP==12000 && catalog.at("HX_A_IFV_20").simultaneousFire);
        CHECK(catalog.at("HX_A_IFV_21").passengerWeaponBP==10000 && catalog.at("HX_A_IFV_21").passengerSlotsAdd==1);
        CHECK(catalog.at("HX_A_IFV_02").target.models==std::vector<Id>({"FV","AMC","TENGU"}));
        CHECK(catalog.at("HX_A_IFV_11").target.models==std::vector<Id>({"FV","AMC","TENGU"}));
        CHECK(catalog.at("HX_A_INF_20").rarity==Rarity::Rare && catalog.at("HX_A_INF_10").rarity==Rarity::Prismatic);
        CHECK(catalog.at("HX_A_INF_20").all==std::vector<Id>{"HX_A_INF_01"});
        CHECK(catalog.at("HX_A_INF_10").all==std::vector<Id>{"HX_A_INF_20"});
        CHECK(catalog.at("HX_A_INF_20").target.tags==std::vector<Id>{"infantry"} &&
              catalog.at("HX_A_INF_20").target.excludeTags.empty());
        CHECK(catalog.at("HX_A_INF_10").target.tags==std::vector<Id>{"infantry"} &&
              catalog.at("HX_A_INF_10").target.excludeTags.empty());
        Match eu; eu.houses=1; eu.sides={0}; eu.factions={"Allied"}; eu.subfactions={"EU"};
        Match us=eu; us.subfactions={"USA"};
        ProductTags normalInf, heroInf; heroInf.ace=true;
        { Game g(eu,subset({"HX_EU_INF_22"})); prismaticPick(g,"HX_EU_INF_22");
          const auto s=g.session.query(0,Category::Vehicle,"PANTHER");
          CHECK(s.priceBP==13000 && s.buildTimeBP==11000 && s.healthBP==10000); }
        { Game g(us,subset({"HX_US_INF_10"})); initPick(g,"HX_US_INF_10");
          const auto s=g.session.query(0,Category::Infantry,"RIOT");
          CHECK(s.priceBP==9000 && s.healthBP==12500); }
        { Game g(us,subset({"HX_US_INF_01"})); initPick(g,"HX_US_INF_01");
          const auto s=g.session.query(0,Category::Infantry,"TANY");
          const auto seal=g.session.query(0,Category::Infantry,"GHOST");
          CHECK(s.priceBP==7500 && s.buildTimeBP==7500 && s.healthBP==12500);
          CHECK(seal.priceBP==7500 && seal.buildTimeBP==7500 && seal.healthBP==12500); }
        { Game g(eu,subset({"HX_A_IFV_20"})); prismaticPick(g,"HX_A_IFV_20");
          CHECK(g.session.query(0,Category::Vehicle,"FV").healthBP==12000); }
        { Game g(eu,subset({"HX_A_INF_20"})); rarePick(g,"HX_A_INF_20");
          const auto e1=g.session.query(0,Category::Infantry,"E1",nullptr,normalInf);
          const auto tany=g.session.query(0,Category::Infantry,"TANY",nullptr,heroInf);
          CHECK(e1.healthBP==11500 && e1.firepowerBP==11000 && e1.buildTimeBP==10000);
          CHECK(tany.healthBP==11500 && tany.firepowerBP==11000 && tany.buildTimeBP==10000); }
        { Game g(eu,subset({"HX_A_INF_10"})); prismaticPick(g,"HX_A_INF_10");
          const auto e1=g.session.query(0,Category::Infantry,"E1",nullptr,normalInf);
          const auto tany=g.session.query(0,Category::Infantry,"TANY",nullptr,heroInf);
          CHECK(e1.buildTimeBP==7500 && e1.healthBP==10000 && e1.firepowerBP==10000);
          CHECK(tany.buildTimeBP==7500 && tany.healthBP==10000 && tany.firepowerBP==10000); }
    }
    // Phase erasure Plan A strict CLEG/Temporal conflict guards:
    // args: warpable, chronoEffective, beingTargeted, isTargetingOthers, warping, inTransport, isCleg, alive
    CHECK(!runtime::phaseTargetEligible(true,true,false,false,false,false,true,true));   // CLEG target never eligible
    CHECK(!runtime::phaseTargetEligible(true,true,false,true,false,false,false,true));  // target firing its own chrono beam (TemporalImUsing)
    CHECK(!runtime::phaseTargetEligible(true,true,true,false,false,false,false,true));  // target already locked by chrono beam
    CHECK(!runtime::phaseTargetEligible(true,true,false,false,true,false,false,true));  // warping/beingWarpedOut
    CHECK(!runtime::phaseTargetEligible(true,true,false,false,false,true,false,true));  // inside transport
    CHECK(!runtime::phaseTargetEligible(false,true,false,false,false,false,false,true)); // non-warpable
    CHECK(!runtime::phaseTargetEligible(true,false,false,false,false,false,false,true)); // ChronoBeam ineffective on armor
    CHECK(runtime::phaseTargetEligible(true,true,false,false,false,false,false,true));   // ordinary warpable target
    // Killer guards: no CLEG killer, no ChronoBeam warhead, must hold card and be enemy.
    CHECK(runtime::phaseKillerEligible(false,false,true,true));
    CHECK(!runtime::phaseKillerEligible(true,false,true,true));   // CLEG killer
    CHECK(!runtime::phaseKillerEligible(false,true,true,true));   // chrono weapon warhead
    CHECK(!runtime::phaseKillerEligible(false,false,false,true)); // no card
    {
        struct MockBeam { int uniqueId; };
        MockBeam b0{-1},b1{-1},b2{-1},other{-1};
        MockBeam* beams[3]={&b0,&b1,&b2};
        // All beams share UniqueID -1: lookup must use pointer identity, never return Array[0] for b2.
        CHECK(runtime::findBeamByPointer(beams,&b2)==&b2);
        CHECK(runtime::findBeamByPointer(beams,&b1)==&b1);
        CHECK(runtime::findBeamByPointer(beams,&other)==nullptr);
        CHECK(runtime::findBeamByPointer(beams,static_cast<MockBeam*>(nullptr))==nullptr);
    }
    CHECK(!runtime::temporalFireShouldSkip(true,true));
    CHECK(runtime::temporalFireShouldSkip(true,false));
    CHECK(runtime::temporalFireShouldSkip(false,true));
    CHECK(runtime::temporalFireShouldSkip(false,false));
    {
        struct MockTimer { int duration=0; void Start(int d){ duration=d; } };
        struct MockType { bool MissileSpawn=false; } plane,missile{true};
        struct MockChild {
            Key UniqueID;
            MockChild* SpawnOwner=nullptr;
            MockType* Type=nullptr;
            int* Owner=nullptr;
            int Health=10;
            bool IsAlive=true,IsOnMap=true,InLimbo=false,IsCrashing=false,Transporter=false;
            bool TemporalTargetingMe=false,TemporalImUsing=false,BeingWarpedOut=false,WarpingOut=false;
        };
        struct MockSlot { MockChild* Unit; int Status; MockTimer SpawnTimer; bool IsSpawnMissile=false; };
        int house=1,otherHouse=2;
        MockChild carrier{10,nullptr,&plane,&house},otherCarrier{11,nullptr,&plane,&house};
        MockChild cA{1,&carrier,&plane,&house},cB{2,&carrier,&plane,&house},cOther{3,&otherCarrier,&plane,&house};
        MockSlot s0{&cA,3,{5}}, sEmpty{nullptr,7,{9}}, sOther{&cOther,4,{11}}, sDup{&cA,4,{6}}, sB{&cB,3,{5}};
        MockChild* aircraft[]={&cB,&cA,&cOther};
        MockChild* technos[]={&carrier,&otherCarrier,&cA,&cB,&cOther};
        MockSlot unregistered{&otherCarrier,3,{}};
        MockSlot* mixed[]={&s0,nullptr,&sEmpty,&sB,&sOther,&sDup,&unregistered};
        using Identity=runtime::PhaseIdentity<MockChild>;
        const Identity host{&carrier,carrier.UniqueID};
        auto collect=[&] {
            std::vector<Identity> flights;
            runtime::collectPhaseFlights(mixed,aircraft,&carrier,flights);
            return flights;
        };
        const auto collected=collect();
        CHECK(collected.size()==2 && collected[0].ptr==&cA && collected[1].ptr==&cB);
        CHECK(s0.Unit==&cA && s0.Status==3 && sB.Unit==&cB);               // snapshot is pure read
        for(int status:{0,1,6,7}) {sB.Status=status;CHECK(collect().size()==1);}
        sB.Status=2;CHECK(collect().size()==2);
        sB.IsSpawnMissile=true;CHECK(collect().size()==1);sB.IsSpawnMissile=false;
        cB.Type=&missile;CHECK(collect().size()==1);cB.Type=&plane;
        auto resolve=[&] { return runtime::resolvePhaseFlight(collected.front(),aircraft,host,technos,&house); };
        CHECK(resolve()==&cA);
        cA.SpawnOwner=nullptr;CHECK(resolve()==&cA); // native handoff
        cA.SpawnOwner=&otherCarrier;CHECK(!resolve());
        cA.SpawnOwner=&carrier;carrier.UniqueID++;CHECK(!resolve());carrier.UniqueID--;
        cA.Owner=&otherHouse;CHECK(!resolve());cA.Owner=&house;
        cA.UniqueID++;CHECK(!resolve());cA.UniqueID--; // same address reused after Fire
        aircraft[1]=nullptr;CHECK(!resolve());aircraft[1]=&cA;
        for(auto* conflict:{&cA.InLimbo,&cA.IsCrashing,&cA.Transporter,&cA.TemporalTargetingMe,
                            &cA.TemporalImUsing,&cA.BeingWarpedOut,&cA.WarpingOut}) {
            *conflict=true;CHECK(!resolve() && collect().size()==1);*conflict=false;
        }
        cA.Health=0;CHECK(!resolve());cA.Health=10;
        cA.IsOnMap=false;CHECK(!resolve());cA.IsOnMap=true;
        cA.IsAlive=false;CHECK(!resolve());cA.IsAlive=true; // child job already ran
        runtime::PhaseRemoval removal{&carrier,carrier.UniqueID};
        CHECK(!removal.confirmed(false) && !removal.confirmed(true)); // refused or cancelled
        CHECK(!removal.observe(&cB,cB.UniqueID) && !removal.observe(&carrier,99));
        CHECK(removal.observe(&carrier,carrier.UniqueID) && !removal.observe(&carrier,carrier.UniqueID));
        CHECK(!removal.confirmed(true) && removal.confirmed(false)); // only actual downline commits
        struct Entry {MockChild* Item;};
        struct List : std::vector<Entry*> { int Count=0; };
        struct KamikazeMock {
            List Nodes;
            bool stuck=false;
            void Remove(MockChild* child) {
                if(stuck) return;
                for(auto it=Nodes.begin();it!=Nodes.end();++it) if((*it)->Item==child) {
                    Nodes.erase(it);--Nodes.Count;return;
                }
            }
        } manager;
        Entry first{&cA},second{&cB},duplicate{&cA};
        manager.Nodes.assign({&first,&second,&duplicate});manager.Nodes.Count=3;
        CHECK(runtime::removePhaseKamikaze(manager,&cA) && manager.Nodes.Count==1 && manager.Nodes[0]==&second);
        CHECK(runtime::removePhaseKamikaze(manager,&cA) && manager.Nodes.Count==1);
        manager.stuck=true;CHECK(!runtime::removePhaseKamikaze(manager,&cB));
        MockSlot* multiRef[4]={&s0,&sDup,&sOther,&sEmpty};
        CHECK(runtime::detachSpawnSlotsForUnit(multiRef,&cA,75,7)==2);     // detaches both references to cA
        CHECK(s0.Unit==nullptr && s0.Status==7 && s0.SpawnTimer.duration==75);
        CHECK(sDup.Unit==nullptr && sDup.Status==7 && sDup.SpawnTimer.duration==75);
        CHECK(runtime::detachSpawnSlotsForUnit(multiRef,&cA,90,7)==0 && s0.SpawnTimer.duration==75);
        CHECK(sOther.Unit==&cOther && sOther.Status==4 && sOther.SpawnTimer.duration==11); // untouched
        CHECK(sEmpty.Unit==nullptr && sEmpty.Status==7 && sEmpty.SpawnTimer.duration==9);  // untouched
        CHECK(runtime::detachSpawnSlotsForUnit(multiRef,static_cast<MockChild*>(nullptr),30,7)==0); // null target never detaches null slots
        CHECK(sEmpty.SpawnTimer.duration==9 && sOther.Unit==&cOther);
    }
    // Recall A1 beneficiary predicate.
    CHECK(!runtime::recallBeneficiary(true,false,false,false));
    CHECK(runtime::recallBeneficiary(false,false,false,false));
    CHECK(runtime::recallBeneficiary(true,true,false,false));
    CHECK(runtime::recallBeneficiary(true,false,true,false));
    CHECK(runtime::recallBeneficiary(true,false,false,true));
    CHECK(catalog.at("HX_A_CHR_23").activeCooldown==10800);
    CHECK(catalog.at("HX_A_CHR_23").base.v1==10*15);
    CHECK(catalog.at("HX_US_ARM_20").base.v1==2500);
    CHECK(ui::countdown(10800)=="12:00");
    {
        Game g(Match{},subset({"HX_U_ECO_05"}));
        initPick(g,"HX_U_ECO_05");
        g.facts[0].kills={{false,1000,false,false,"MTNK",12,19},{true,2000,false,false,"GATECH",10,8}};
        auto reward=g.step();
        CHECK(reward.cues.size()==2 && reward.cues[0].x==12 && reward.cues[1].y==8);
        CHECK(reward.cues[0].value+reward.cues[1].value==reward.cashDelta[0]);
    }
    {
        Match p; p.factions={"Allied"}; p.subfactions={"Pacific"};
        Game g(p,subset({"HX_U_ECO_02","HX_PA_ROB_11"}));
        initPick(g,"HX_U_ECO_02");
        reliefToken(g); g.open(); g.pick("HX_PA_ROB_11");
        CHECK(g.session.unlocks(0,"AHVYBOT") && !g.session.unlocks(0,"ABRM") && !g.session.unlocks(0,"PANTHER"));
    }
    {
        Match mt; mt.testMode=true;
        Game g(mt);
        g.step();
        g.act(Operation::Test);
        CHECK(g.state().queue.size()==31);
        CHECK(g.state().rerolls==62); // 初始 2 次 + 测试追加 60 次
        for(unsigned i=0;i<30;++i) CHECK(g.state().queue[i+1].rarity==Rarity(i%3));
        g.act(Operation::Test,0,Result::Used);
        CHECK(g.state().queue.size()==31 && net::encode({0,1,Operation::Test,0,0,0}));
        CHECK(!net::valid(Operation::Test,1));
        CHECK(net::valid(Operation::Reroll,0) && !net::valid(Operation::Reroll,1));
        CHECK(net::valid(Operation::Lock,0) && net::valid(Operation::Lock,3) && !net::valid(Operation::Lock,4));
        net::Sync sync; sync.humans=sync.received=1;
        Game restored(mt);
        CHECK(sync.accept(0,*net::encode({0,1,Operation::Test,0,0,0}),restored.state()));
        CHECK(sync.inbox.size()==1 && sync.inbox.front().op==Operation::Test);
        auto bytes=g.session.save();
        CHECK(restored.session.restore(bytes) && restored.session.save()==bytes);
    }
    {
        Match m; m.factions={"Allied"}; m.subfactions={"EU"};
        Game g(m,subset({"HX_U_ECO_02","HX_EU_DEF_01","HX_PA_ROB_01"}));
        g.step(); g.open();
        auto& choices=g.state().offer.choices;
        CHECK(std::find(choices.begin(),choices.end(),"HX_EU_DEF_01")!=choices.end());
        CHECK(std::find(choices.begin(),choices.end(),"HX_PA_ROB_01")==choices.end());
        CHECK(runtime::domeRange(11,2,1) && !runtime::domeRange(11,3,1));
        CHECK(!runtime::domeRange(11,2,0) && runtime::domeRange(15,0,3));
    }
    {
        runtime::SpareCharge mercury,infantry,hounds;
        for(int i=0;i<20;++i) {
            mercury.advance(true,true,15);
            infantry.advance(true,true,5);
            hounds.advance(true,true,7);
        }
        CHECK(mercury.ticks==15 && infantry.ticks==5 && hounds.ticks==7);
        CHECK(infantry.spend(5)==0 && infantry.ticks==0 && hounds.ticks==7);
        CHECK(mercury.spend(5)==0 && mercury.spend(5)==0 && mercury.spend(5)==0);
        CHECK(mercury.spend(5)==5 && hounds.spend(7)==0);
        runtime::SpareCharge reserve;
        reserve.advance(true,false,5);
        CHECK(!reserve.ticks);
        for(int i=0;i<3;++i) reserve.advance(true,true,5);
        CHECK(reserve.spend(5)==2);
        CHECK(reserve.spend(5)==5);
        for(int i=0;i<10;++i) reserve.advance(true,true,5);
        CHECK(reserve.ticks==5 && reserve.spend(5)==0);
        reserve.advance(true,true,5);
        reserve.advance(false,true,5);
        CHECK(!reserve.ticks);
        CHECK(runtime::prismPercent(true,true,false)==35);
        CHECK(runtime::prismPercent(true,true,true)==40);
        CHECK(runtime::prismDamage(300,8,35)==380);
        CHECK(runtime::prismDamage(400,12,40)==580);
        CHECK(runtime::prismDamage(100,0,40)==100);
        for(int size:{3,4,5}) {
            int count=0;
            for(int x=-4;x<=4;++x) for(int y=-4;y<=4;++y)
                count+=runtime::chronoFootprint(x,y,size);
            CHECK(count==size*size);
        }
        CHECK(runtime::alliedFlier("FORTRESS") && runtime::alliedFlier("HBIRD"));
        CHECK(!runtime::alliedFlier("CLEG"));
        CHECK(runtime::airTrainingFlier("COMA") && !runtime::airTrainingFlier("CLEG"));
    }
    {
        Match p; p.factions={"Allied"}; p.subfactions={"Pacific"};
        Game g(p,subset({"HX_PA_ROB_01","HX_PA_ROB_10","HX_PA_ROB_20"}));
        initPick(g,"HX_PA_ROB_01");
        CHECK(g.session.queryPower(0,"HunterSeekerSpecial").countAdd==1);
        reliefToken(g);g.open();g.pick("HX_PA_ROB_10");
        CHECK(g.session.queryPower(0,"HunterSeekerSpecial").countAdd==3);
        buyTier(g,3);g.open();g.pick("HX_PA_ROB_20");
        auto power=g.session.queryPower(0,"HunterSeekerSpecial");
        CHECK(power.countAdd==6 && power.priceBP==8000 && power.cooldownBP==6400);
    }
    {
        Match p; p.factions={"Allied"}; p.subfactions={"Pacific"};
        Game g(p,subset({"HX_PA_ROB_20"}));
        prismaticPick(g,"HX_PA_ROB_20");
        const auto power=g.session.queryPower(0,"HunterSeekerSpecial");
        CHECK(power.countAdd==3 && power.cooldownBP==8000);
        CHECK(g.session.queryPower(0,"ZephyrBeaconSpecial").countAdd==0);
    }
    {
        Match m; m.factions={"Allied"}; m.subfactions={"Pacific"};
        Game g(m,subset({"HX_PA_ART_01","HX_PA_ART_10","HX_PA_ART_20"}));
        initPick(g,"HX_PA_ART_01");
        CHECK(g.session.queryPower(0,"ZephyrBeaconSpecial").durationBP==15000);
        reliefToken(g);g.open();g.pick("HX_PA_ART_10");
        buyTier(g,3);g.open();g.pick("HX_PA_ART_20");
        CHECK(g.session.queryPower(0,"ZephyrBeaconSpecial").durationBP==30000);
    }
    {
        Match m; m.factions={"Allied"}; m.subfactions={"EU"};
        Game g(m,subset({"HX_EU_ARM_02","HX_EU_ARM_11","HX_EU_ARM_22"}));
        initPick(g,"HX_EU_ARM_02");
        reliefToken(g);g.open();g.pick("HX_EU_ARM_11");
        const int rareBP=g.session.weapon(0,"CHRTNK").reloadBP;
        CHECK(rareBP==4000);
        buyTier(g,3);g.open();g.pick("HX_EU_ARM_22");
        CHECK(g.session.weapon(0,"CHRTNK").reloadBP==rareBP);
    }
    {
        Match m; m.factions={"Allied"};m.subfactions={"USA"};
        Game station(m,subset({"HX_US_ABN_03"}));
        initPick(station,"HX_US_ABN_03");
        const auto upgrade=station.session.query(0,Category::Building,"GAAIRC_D");
        CHECK(upgrade.priceBP==5000 && upgrade.buildTimeBP==5000);
        CHECK(station.session.queryPower(0,"AmericanParaDropSpecial").chargesAdd==1);
        CHECK(station.session.queryPower(0,"BloodhoundsSpecial").chargesAdd==1);
        CHECK(station.session.queryPower(0,"MercurySpecial").chargesAdd==0);
        CHECK(catalog.at("HX_US_SAT_21").power.rangeAdd==1);
        Game g(m,subset({"HX_US_SAT_01","HX_US_SAT_10","HX_US_SAT_20"}));
        initPick(g,"HX_US_SAT_01");
        reliefToken(g);g.open();g.pick("HX_US_SAT_10");
        buyTier(g,3);g.open();g.pick("HX_US_SAT_20");
        const auto power=g.session.queryPower(0,"MercurySpecial");
        CHECK(power.chargesAdd==3 && power.cooldownBP==4760 && power.priceBP==5600);
        CHECK(g.session.queryPower(0,"TargetPainterSpecial").cooldownBP==8000);
    }
    {
        Match m; m.factions={"Allied"};m.subfactions={"EU"};
        Game g(m,subset({"HX_A_CHR_03","HX_A_CHR_12","HX_A_CHR_20"}));
        initPick(g,"HX_A_CHR_03");
        reliefToken(g);g.open();g.pick("HX_A_CHR_12");
        buyTier(g,3);g.open();g.pick("HX_A_CHR_20");
        CHECK(g.session.queryPower(0,"ChronoSphereSpecial").cooldownBP==6000);
        CHECK(g.session.queryPower(0,"ChronoliftSpecial").cooldownBP==5000);
        CHECK(g.session.queryPower(0,"ChronoboostSpecial").cooldownBP==3750);
        CHECK(g.session.queryPower(0,"ChronoboostSpecial").durationBP==15600);
        CHECK(g.session.queryPower(0,"ChronoSphereSpecial").durationBP==10000);
    }
    using namespace runtime;
    CHECK(alliedFactoryLicense("PANTHER","GAWEAP",true) && alliedFactoryLicense("PANTHER","GAWEAPB",true));
    CHECK(alliedFactoryLicense("AHVYBOT","GAWEAP",true) && alliedFactoryLicense("AHVYBOT","GAWEAPB",true));
    CHECK(sniperBlock==225);
    {
        const auto& p=catalog.at("HX_PA_INF_20").base;
        CHECK(p.v1==12 && p.v2==75 && p.v5==8 && p.v6==26);
        NorioCharge one,two;
        for(int i=0;i<12;++i) CHECK(!one.fire(0,i<6?"IceBeam":"ArmorMissileStrike",i,p));
        CHECK(!one.fire(0,"IceBeamNerf",12,p) && one.shots==12);
        CHECK(one.fire(0,"ArmorMissileStrikeE",13,p) && one.shots==0);
        CHECK(!two.fire(0,"IceBeamE",13,p) && two.shots==1);
        for(int i=14;i<88;++i) CHECK(!one.fire(0,"IceBeamE",i,p));
        CHECK(one.shots==12 && one.fire(0,"IceBeam",88,p));
        CHECK(!two.fire(1,"IceBeam",90,p) && two.shots==1);
        CHECK(norioDamage(p,false)==150 && norioDamage(p,true)==75);
        CHECK(norioInRange(665,0,p.v6) && !norioInRange(666,0,p.v6));
        CHECK(norioInRange(-256,512,p.v6) && !norioInRange(512,512,p.v6));
    }
    CHECK(holdTowerVisible(true,0,50) && holdTowerVisible(false,51,50) && !holdTowerVisible(false,50,50));
    CHECK(!alliedFactoryLicense("PANTHER","GAWEAP",false) && !alliedFactoryLicense("AHVYBOT","GAWEAP",false));
    CHECK(!alliedFactoryLicense("PANTHER","GAHPAD",true) && !alliedFactoryLicense("AHVYBOT","ALLWEAP",true));
    CHECK(!alliedFactoryLicense("ABRM","GAWEAP",true));
    CHECK(reverseAdmission(3,0,false,INT_MAX,0)==1);
    CHECK(reverseAdmission(3,3,false,INT_MAX,0)==-1);
    CHECK(reverseAdmission(3,3,true,INT_MAX,0)==1);
    CHECK(reverseAdmission(3,2,false,INT_MAX,0)==1);
    CHECK(reverseAdmission(1,1,false,INT_MAX,0)==-1);
    CHECK(reverseAdmission(0,0,false,INT_MAX,0)==0);
    CHECK(reverseAdmission(3,0,false,1,1)==-1 && reverseAdmission(3,1,false,-2,1)==-1);
    CHECK(reverseAdmission(-1,0,false,INT_MAX,0)==1);
    CHECK(reverseAdmission(-1,80,false,INT_MAX,0)==1);
    CHECK(reverseAdmission(-1,0,false,1,1)==-1);
    CHECK(houndManifest(5,2,3) && !houndManifest(5,3,2) && !houndManifest(7,2,3));
    CHECK(hex::soviet::radiationDuration(30,1,90,90)==91);
    CHECK(hex::soviet::radiationDuration(75,1,90,90)==91);
    CHECK(hex::soviet::radiationDuration(90,1,90,90)==91);
    CHECK(hex::soviet::radiationDuration(100,2,90,120)==200);
    CHECK(hex::soviet::radiationDuration(30,1,90,0)==0);
    CHECK(americanManifest(10,6,4) && !americanManifest(10,7,3));
    CHECK(!americanManifest(14,6,4) && !americanManifest(9,5,4));
    CHECK(catalog.at("HX_US_ABN_11").power.countAdd==int(std::size(houndExtras)) && std::string_view(houndExtras[2])=="FV");
    CHECK(catalog.at("HX_US_ABN_21").power.countAdd==int(std::size(cavalryExtras)) && std::string_view(cavalryExtras[2])=="BASS");
    CHECK(catalog.at("HX_US_ABN_20").power.countAdd==5 && std::string_view(legionExtra)=="CLEG");
    CHECK(airbornePairsFor(false,false)==0 && airbornePairsFor(true,false)==2);
    CHECK(airbornePairsFor(true,true)==4 && airbornePairsFor(false,true)==4);
    CHECK(std::string_view(airbornePairs[0])=="GHOST" && std::string_view(airbornePairs[1])=="ENFO");
    CHECK(std::string_view(airbornePairs[2])=="RIOT" && std::string_view(airbornePairs[3])=="AMEDIC");
    CHECK(alliedAirfield("GAAIRC") && alliedAirfield("GAHPAD") && !alliedAirfield("GAWEAP"));
    CHECK(runwayCapacity(4,4,true,false)==8 && runwayCapacity(4,8,true,true)==8);
    CHECK(runwayCapacity(4,4,false,false)==4 && runwayCapacity(4,8,false,true)==8);
    CHECK(runwayCapacity(4,8,false,false)==4 && runwayCapacity(6,6,true,false)==6);
    for(int slot=-1;slot<=8;++slot) {
        const bool overflow=slot>=4 && slot<8;
        CHECK(expandedRunwaySlot("GAAIRC",4,8,8,slot)==overflow);
        CHECK(expandedRunwaySlot("GAHPAD",4,8,8,slot)==overflow);
        // Another house can share the larger type table while retaining four links.
        CHECK(!expandedRunwaySlot("GAAIRC",4,4,8,slot));
        CHECK(!expandedRunwaySlot("GAAIRC",4,8,4,slot));
        CHECK(!expandedRunwaySlot("GAAIRC",8,8,8,slot));
        CHECK(!expandedRunwaySlot("OTHER",4,8,8,slot));
    }
    CHECK(expandedRunwaySlot("GAAIRC",4,runwayCapacity(4,8,false,true),8,7));
    CHECK(!expandedRunwaySlot("GAAIRC",4,runwayCapacity(4,8,false,false),8,7));
    CHECK(runwayOverflowOffset(-1).first==0 && runwayOverflowOffset(-1).second==0);
    CHECK(runwayOverflowOffset(3).first==0 && runwayOverflowOffset(3).second==0);
    CHECK(runwayOverflowOffset(8).first==0 && runwayOverflowOffset(8).second==0);
    {
        // Foundation centers sit at (W*128,H*128) from the origin corner (GetCoords at 0x447AC0).
        // Screen linear part is px=30*(x-y)/256, py=15*(x+y)/256 (CoordsToScreen at 0x6D1F10).
        const struct { int w,h,native[4][2]; } fields[2]={
            {3,5,{{40,-400},{40,150},{220,-150},{220,400}}},
            {2,5,{{-40,-400},{-40,150},{140,-150},{140,400}}}
        };
        for(const auto& f:fields) {
            int ox[8],oy[8];
            for(int i=0;i<4;++i) { ox[i]=f.native[i][0]; oy[i]=f.native[i][1]; }
            for(int i=0;i<4;++i) {
                const auto o=runwayOverflowOffset(4+i);
                ox[4+i]=o.first; oy[4+i]=o.second;
            }
            bool seen[8][8]={};
            auto screenSq=[](int dx,int dy)->long long {
                const long long sx=30LL*(dx-dy), sy=15LL*(dx+dy);
                return sx*sx+sy*sy;
            };
            long long nativeScreenMin=0x7fffffffffffffffLL;
            for(int i=0;i<8;++i) {
                const int wx=f.w*128+ox[i], wy=f.h*128+oy[i];
                const int cx=wx/256, cy=wy/256;
                CHECK(wx>=0 && wy>=0 && cx>=0 && cx<f.w && cy>=0 && cy<f.h);
                CHECK(!seen[cx][cy]);
                seen[cx][cy]=true;
            }
            for(int i=0;i<4;++i) for(int j=i+1;j<4;++j) {
                const long long s=screenSq(ox[i]-ox[j],oy[i]-oy[j]);
                if(s<nativeScreenMin) nativeScreenMin=s;
            }
            for(int i=4;i<8;++i) for(int j=0;j<8;++j) if(i!=j) {
                const long long s=screenSq(ox[i]-ox[j],oy[i]-oy[j]);
                const long long w=static_cast<long long>(ox[i]-ox[j])*(ox[i]-ox[j])+
                                  static_cast<long long>(oy[i]-oy[j])*(oy[i]-oy[j]);
                CHECK(s>=nativeScreenMin);
                CHECK(s>=28LL*28LL*256LL*256LL);
                CHECK(w>=200LL*200LL);
            }
        }
    }
    {
        const int duration=catalog.at("HX_A_CHR_23").base.v1;
        TimeStop stop;
        auto enemy0=[](House seat){return seat==0;};
        auto enemy1=[](House seat){return seat==1;};
        stop.cast(0,100,duration);
        CHECK(stop.affects(100,enemy0) && !stop.affects(100,enemy1));
        stop.cast(1,160,duration);
        CHECK(stop.affects(249,enemy0) && !stop.affects(250,enemy0));
        CHECK(stop.affects(250,enemy1) && !stop.affects(310,enemy1));
        stop.cast(1,200,duration);
        CHECK(stop.affects(349,enemy1) && !stop.affects(350,enemy1));
        CHECK(!stop.affects(225,[](House){return false;}));
        CHECK(!offensiveWeapon("FakeEye",12*256,0,false,false));
        CHECK(offensiveWeapon("RedEye2",12*256,45,false,false));
        CHECK(offensiveWeapon("AvalonBlast",21*256,100,false,false));
        CHECK(offensiveWeapon("Control",8*256,0,false,true));
        CHECK(!offensiveWeapon("NuclearPathWeapon",256,1,false,false));
        CHECK(!offensiveWeapon("SensorSpotLight",10*256,1,false,false));
        CHECK(!offensiveWeapon("ShieldGenerator",384*256,0,false,false));
        CHECK(!offensiveWeapon("Disabled",8*256,100,true,false));
    }
    CHECK(freezeAmbient(0)==95 && freezeAmbient(5)==92 && freezeAmbient(45)==75 && freezeAmbient(75)==75);
    for(bool trained:{false,true}) {
        int credit=0,steps=0;
        for(int i=0;i<200;++i) steps+=auxiliaryStep(credit,trained);
        CHECK(steps==(trained?165:140) && credit==0);
    }
    CHECK(ifvCapacity(1,true)==2 && ifvCapacity(1,false)==1);
    CHECK(ifvCapacity(0,true)==0 && ifvCapacity(2,true)==2);
    CHECK(legionRange(4608,3456)==3456 && legionRange(3000,3456)==3000);
    CHECK(legionRange(3456,2816)==2816 && legionRange(3456,0)==3456);
    CHECK(independentIFVWeapon(4,2,true,false,true));
    CHECK(independentIFVWeapon(15,15,false,false,true));
    CHECK(independentIFVWeapon(12,12,false,true,true));
    CHECK(!independentIFVWeapon(1,1,false,false,false));
    CHECK(!independentIFVWeapon(2,5,false,false,true));
    CHECK(ifvPassengerWeaponSlot(2,56)==2 && ifvPassengerWeaponSlot(56,56)==-1 && ifvPassengerWeaponSlot(-1,56)==-1);
    CHECK(runwayLicense("STORM","USA",false,false));
    CHECK(!runwayLicense("STORM","EU",true,true));
    CHECK(runwayLicense("ORCA","EU",false,false));
    CHECK(!runwayLicense("ORCA","USA",false,false));
    CHECK(runwayLicense("BEAG","Pacific",false,false));
    CHECK(!runwayLicense("HBIRD","Pacific",true,false));
    CHECK(!runwayLicense("FORTRESS","EU",false,true));
    CHECK(runwayLicense("FORTRESS","USA",true,false));
    CHECK(runwayLicense("HBIRD","Pacific",false,true));
    int shield=150;
    CHECK(shieldWidth(100,100,16)==16 && shieldWidth(150,150,34)==34);
    CHECK(shieldWidth(75,150,34)==17 && shieldWidth(1,150,34)==1);
    CHECK(!shieldWidth(0,100,16) && !shieldWidth(40,0,34) && shieldWidth(200,150,34)==34);
    StatusArrows arrows;
    CHECK(!arrows.positive() && !arrows.negative());
    arrows.include(8000,10000,8500,10000);
    CHECK(std::string_view(arrows.positive())=="AE-D-X" && std::string_view(arrows.negative())=="AE-X-S");
    arrows.include(10000,12000,11500,8000);
    CHECK(std::string_view(arrows.positive())=="AE-FD-X" && std::string_view(arrows.negative())=="AE-X-FDS");
    CHECK(shieldLoss(shield,100)==0 && shield==50);
    CHECK(shieldLoss(shield,75)==25 && !shield);
    CHECK(needsAirSlot(false,false) && !needsAirSlot(true,false) && !needsAirSlot(false,true));
    CHECK(cometCount(5,true,"CometFragment")==7 && cometCount(5,true,"SuperCometFragment")==7);
    CHECK(cometCount(2,true,"SuperCometFragmentB")==2 && cometCount(5,false,"CometFragment")==5);
    CHECK(laserTargetDamage(120,true,2500)==30 && laserTargetDamage(120,false,2500)==120);
    CHECK(laserTargetDamage(1,true,2500)==1 && laserTargetDamage(0,true,2500)==0);
    CHECK(legionDamage(100,100,220)==110 && legionDamage(120,100,220)==132);
    CharonClip clip;
    for(int i=0;i<4;++i) {clip.fire(i*3,196);CHECK(clip.rounds==3-i);}
    CHECK(clip.ready==205);
    clip.tick(204);CHECK(clip.rounds==0);
    clip.tick(205);CHECK(clip.rounds==1);
    clip.fire(205,196);CHECK(clip.ready==401 && clip.rounds==0);
    clip.tick(400);CHECK(clip.rounds==0);
    clip.tick(401);CHECK(clip.rounds==1);
    clip.tick(989);CHECK(clip.rounds==4);
    ZephyrDecay storm{30000}, baseBeacon{15000};
    int timed=0, strengthened=0;
    for(int i=0;i<450;++i) {
        timed+=storm.apply(4,"Fire2");
        strengthened+=baseBeacon.apply(1,"ZTargetKill");
    }
    CHECK(timed==600 && strengthened==300 && storm.apply(20,"HowitzerBeaconWH")==20);
    int rounds=4;
    for(int i=0;i<8;++i) CHECK(rankInterval(100,rounds)==(i%4==3?100:3));
    CHECK(passengerRescue(50,35,35) && !passengerRescue(50,35,36));
    CHECK(passengerRescue(70,35,30));
    struct Bin {
        float ore[4]{};
        float GetAmount(int i) {return ore[i];}
        float GetTotalAmount() {return ore[0]+ore[1]+ore[2]+ore[3];}
        void AddAmount(float x,int i) {ore[i]+=x;}
        void RemoveAmount(float x,int i) {ore[i]-=x;}
    };
    for(int level=1;level<=4;++level) {
        ExtraCargo hold;
        Bin bin;
        int harvested=0;
        do {
            bin.AddAmount(1,harvested++%2);
            hold.balance(bin,10,level,false);
            CHECK(harvested==bin.GetTotalAmount()+hold.amount());
            CHECK(harvested<=30);
        } while(bin.GetTotalAmount()<10);
        CHECK(harvested==10+5*level);
        int paid[2]{};
        while(bin.GetTotalAmount()>0) {
            int i=bin.GetAmount(0)>0?0:1;
            bin.RemoveAmount(1,i);++paid[i];
            hold.balance(bin,10,level,true);
            CHECK(bin.GetTotalAmount()<=10);
        }
        CHECK(!hold.amount() && paid[0]==(harvested+1)/2 && paid[1]==harvested/2);
    }
    Match m; m.factions={"Allied"}; m.subfactions={"Pacific"};
    {
        Game g(m,subset({"HX_PA_ROB_02"}));
        initPick(g,"HX_PA_ROB_02");
        auto bstats=g.session.query(0,Category::Building,"GASCPF");
        auto ustats=g.session.query(0,Category::Vehicle,"ROBO");
        CHECK(bstats.priceBP==7500 && bstats.buildTimeBP==7500 && bstats.healthBP==12500);
        CHECK(ustats.priceBP==7500 && ustats.buildTimeBP==7500 && ustats.healthBP==12500);
        CHECK(g.session.query(0,Category::Vehicle,"FV").priceBP==10000);
        Loss loss; loss.type="GASCPF"; loss.building=true; loss.paid=901;
        g.facts[0].losses={loss};
        CHECK(g.step().cashDelta[0]==0);
    }
    {
        Game g(m,subset({"HX_A_ECO_02"}));
        initPick(g,"HX_A_ECO_02");
        CHECK(g.session.query(0,Category::Building,"GAREFN").powerDrainBP==0);
        CHECK(g.session.query(0,Category::Building,"GAWEAP").powerDrainBP==10000);
        CHECK(g.session.unlocks(0,"CMIN") && !g.session.unlocks(0,"UMIN"));
    }
    {
        Game g(m,subset({"HX_PA_ARM_01","HX_PA_ARM_10"}));
        initPick(g,"HX_PA_ARM_01"); reliefToken(g); g.open(); g.pick("HX_PA_ARM_10");
        CHECK(g.session.query(0,Category::Vehicle,"BFRT").healthBP==12000);
        CHECK(g.session.query(0,Category::Vehicle,"BFRT").priceBP==12500);
        CHECK(g.session.query(0,Category::Vehicle,"FV").priceBP==10000);
        auto riders=catalog.at("HX_PA_ARM_10").completePassengers;
        CHECK(riders==std::vector<Id>({"GGI","GGI","GHOST","SUPR"}));
    }
    {
        Game g(m,subset({"HX_PA_CRYO_01","HX_PA_CRYO_10"}));
        initPick(g,"HX_PA_CRYO_01");
        CHECK(cryoFor(catalog,g.state(),"BEAG",{}).duration==30);
        reliefToken(g); g.open(); g.pick("HX_PA_CRYO_10");
        auto cloud=cryoFor(catalog,g.state(),"BLZZ",{});
        CHECK(cloud.duration==60 && cloud.speedBP==5000 && !cryoFor(catalog,g.state(),"KTNK",{}).active());
        CHECK(cloudVulnerability(true,true,true)==13000);
    }
    m.subfactions={"USA"};
    {
        Game g(m,subset({"HX_US_SAT_01"})); initPick(g,"HX_US_SAT_01");
        auto laser=g.session.queryPower(0,"MercurySpecial");
        CHECK(laser.priceBP==8000 && laser.cooldownBP==8500);
        CHECK(g.session.queryPower(0,"TargetPainterSpecial").cooldownBP==8000);
        CHECK(g.session.queryPower(0,"LightningRodSpecial").cooldownBP==10000);
    }
    m.subfactions={"EU"};
    {
        Game g(m,subset({"HX_EU_DEF_01","HX_EU_DEF_10"}));
        initPick(g,"HX_EU_DEF_01"); reliefToken(g); g.open(); g.pick("HX_EU_DEF_10");
        CHECK(g.session.buildLimitBonus(0,"GASTAS",{})==2);
        CHECK(g.session.query(0,Category::Building,"GASTAS").powerDrainBP==0);
    }
}
void capabilitiesSuite() {
    alliedSuite();
    cryoSuite();
    {
        Card c;
        CHECK(!runtime::hasCompletionEffect(c) && !runtime::changesDamage(c));
        c.passengerWeaponBP=8000;
        CHECK(runtime::changesDamage(c));
        CHECK(runtime::changesProduction(catalog.at("HX_A_INF_21")));
        CHECK(!runtime::changesProduction(catalog.at("HX_A_INF_11")));
    }
    { // EffectSpec：62 张通用卡全部登记，且分散清单与统一表一致
        for(int i=0;i<int(Effect::Count);++i) CHECK(effectSpec(Effect(i)).defined);
        CHECK(effectSpec(Effect::AircraftHealth).sideRestricted);
        CHECK(!effectSpec(Effect::Discount).sideRestricted);
        CHECK(effectSpec(Effect::Discount).copyable && !effectSpec(Effect::CardCopy).copyable);
        CHECK(effectSpec(Effect::FateAscension).target==TargetMode::Exchange);
        CHECK(effectSpec(Effect::FateReforge).target==TargetMode::Reforge);
        CHECK(effectSpec(Effect::CardRefine).target==TargetMode::Tutor);
        CHECK(effectSpec(Effect::T4Trial).target==TargetMode::Trial);
        CHECK(effectSpec(Effect::MirrorProtocol).target==TargetMode::Mirror);
        CHECK(effectSpec(Effect::CardCopy).target==TargetMode::Copy);
        CHECK(effectSpec(Effect::Blitz).ai && !effectSpec(Effect::FateReforge).ai);
        CHECK(effectSpec(Effect::CardCopy).exchangeExcluded && !effectSpec(Effect::Discount).exchangeExcluded);
        CHECK(effectSpec(Effect::CardStrip).target==TargetMode::StripCommon &&
              effectSpec(Effect::CardStripRare).target==TargetMode::StripRare &&
              effectSpec(Effect::FateGift).target==TargetMode::PlayerGift);
    }
    { // TargetSelector：按型号/标签/排除标签过滤查询
        auto defs=parse(
            "[HX_U_CAP_01]\nName=CapModel\nRarity=Common\nEffect=Discount\nValue=5000\nTargetModels=MTNK\n"
            "[HX_U_CAP_02]\nName=CapHero\nRarity=Common\nEffect=InfantryDiscount\nValue=2500\nTargetTags=hero\nExcludeTags=noncombat\n");
        Game g({},defs);
        initPick(g,"HX_U_CAP_01");
        g.act(Operation::Buy,1); g.open(); g.pick("HX_U_CAP_02");
        CHECK(g.session.query(0,Category::Vehicle,"MTNK").priceBP==5000);
        CHECK(g.session.query(0,Category::Vehicle,"GRIZZLY").priceBP==10000);
        CHECK(g.session.query(0,Category::Vehicle).priceBP==10000);
        ProductTags hero; hero.ace=true;
        CHECK(g.session.query(0,Category::Infantry,"TANY",nullptr,hero).priceBP==7500);
        CHECK(g.session.query(0,Category::Infantry,"E1").priceBP==10000);
        ProductTags noncombat=hero; noncombat.nonCombat=true;
        CHECK(g.session.query(0,Category::Infantry,"TANY",nullptr,noncombat).priceBP==10000);
        // 运行时标签也可直接参与选择器
        ProductTags tagged; tagged.traits={"hero"};
        CHECK(g.session.query(0,Category::Infantry,"CUSTOM",nullptr,tagged).priceBP==7500);
    }
    { // 支援技能/超武覆盖层：通配 + 指定技能叠加
        auto defs=parse(
            "[HX_U_CAP_03]\nName=CapPowerAll\nRarity=Common\nEffect=Discount\nPowerIds=*\nPowerCooldownBP=5000\n"
            "[HX_U_CAP_04]\nName=CapPowerChrono\nRarity=Common\nEffect=InfantryDiscount\nPowerIds=CHRONOSHIFT\n"
            "PowerPriceBP=8000\nPowerCooldownBP=5000\nPowerDurationBP=12000\nPowerRangeAdd=2\nPowerCountAdd=1\nPowerChargesAdd=1\n");
        Game g({},defs);
        initPick(g,"HX_U_CAP_03");
        g.act(Operation::Buy,1); g.open(); g.pick("HX_U_CAP_04");
        const auto chrono=g.session.queryPower(0,"CHRONOSHIFT");
        CHECK(chrono.priceBP==8000 && chrono.cooldownBP==2500 && chrono.durationBP==12000);
        CHECK(chrono.rangeAdd==2 && chrono.countAdd==1 && chrono.chargesAdd==1);
        const auto other=g.session.queryPower(0,"OTHER");
        CHECK(other.priceBP==10000 && other.cooldownBP==5000 && other.durationBP==10000 &&
              other.rangeAdd==0 && other.countAdd==0 && other.chargesAdd==0);
    }
    { // 伤害管线：造成伤害与受到伤害按来源/目标选择器匹配
        auto defs=parse(
            "[HX_U_CAP_05]\nName=CapDealt\nRarity=Common\nEffect=Discount\nDamageDealtBP=15000\nSourceModels=MTNK\nTargetTags=vehicle\n"
            "[HX_U_CAP_06]\nName=CapTaken\nRarity=Common\nEffect=InfantryDiscount\nDamageTakenBP=8000\nTargetModels=MTNK\n");
        Match m; m.houses=2;
        Game g(m,defs);
        g.step();
        const auto t0=g.session.view(0).queue.front().id, t1=g.session.view(1).queue.front().id;
        g.step({{0,1,Operation::Open,t0,0},{1,1,Operation::Open,t1,0}});
        auto slot=[&](House h,const Id& id){
            const auto& c=g.session.view(h).offer.choices;
            return unsigned(std::find(c.begin(),c.end(),id)-c.begin());
        };
        g.step({{0,2,Operation::Pick,t0,g.session.view(0).offer.version,slot(0,"HX_U_CAP_05")},
                {1,2,Operation::Pick,t1,g.session.view(1).offer.version,slot(1,"HX_U_CAP_06")}});
        CombatContext ctx;
        ctx.attackerCategory=ctx.defenderCategory=Category::Vehicle;
        ctx.attackerModel=ctx.defenderModel="MTNK";
        auto both=g.session.combat(0,1,ctx);
        CHECK(both.damageBP==15000 && both.damageTakenBP==8000 && both.totalBP()==12000);
        ctx.attackerModel="GRIZZLY";
        auto noDealt=g.session.combat(0,1,ctx);
        CHECK(noDealt.damageBP==10000 && noDealt.damageTakenBP==8000 && noDealt.totalBP()==8000);
        ctx.attackerModel="MTNK"; ctx.defenderModel="GRIZZLY";
        auto noTaken=g.session.combat(0,1,ctx);
        CHECK(noTaken.damageBP==15000 && noTaken.damageTakenBP==10000);
    }
    { // 死亡管线：返还、亡语封锁与残骸标记
        auto defs=parse(
            "[HX_U_CAP_07]\nName=CapRefund\nRarity=Common\nEffect=Discount\nDeathRefundBP=5000\nTargetModels=MTNK\n"
            "[HX_U_CAP_08]\nName=CapErase\nRarity=Common\nEffect=InfantryDiscount\nSuppressDeathEffects=1\nNoCorpse=1\nTargetModels=MTNK\n");
        Match m; m.houses=2;
        Game g(m,defs);
        g.step();
        const auto t0=g.session.view(0).queue.front().id, t1=g.session.view(1).queue.front().id;
        g.step({{0,1,Operation::Open,t0,0},{1,1,Operation::Open,t1,0}});
        auto slot=[&](House h,const Id& id){
            const auto& c=g.session.view(h).offer.choices;
            return unsigned(std::find(c.begin(),c.end(),id)-c.begin());
        };
        g.step({{0,2,Operation::Pick,t0,g.session.view(0).offer.version,slot(0,"HX_U_CAP_07")},
                {1,2,Operation::Pick,t1,g.session.view(1).offer.version,slot(1,"HX_U_CAP_08")}});
        DeathContext ctx; ctx.victimCategory=Category::Vehicle; ctx.victimModel="MTNK";
        const auto victim=g.session.death(House(-1),0,ctx);
        CHECK(victim.refundBP==5000 && !victim.suppressDeathEffects);
        const auto killer=g.session.death(1,0,ctx);
        CHECK(killer.suppressDeathEffects && killer.noCorpse);
        ctx.victimModel="OTHER";
        CHECK(g.session.death(1,0,ctx).refundBP==0 && !g.session.death(1,0,ctx).suppressDeathEffects);
        Loss loss; loss.maximumHealth=800; loss.paid=600; loss.type="MTNK";
        loss.x=47; loss.y=56;
        g.facts[0].losses.push_back(loss);
        const auto refunded=g.step();
        CHECK(refunded.cashDelta[0]==300 && refunded.cues.size()==1);
        CHECK(refunded.cues[0].value==300 && refunded.cues[0].x==47 && refunded.cues[0].y==56);
    }
    { // Replaces：显式替换通用生效
        auto defs=parse(
            "[HX_U_CAP_09]\nName=CapOld\nRarity=Common\nEffect=Discount\nValue=5000\n"
            "[HX_U_CAP_10]\nName=CapNew\nRarity=Common\nEffect=InfantryDiscount\nValue=2500\nReplaces=HX_U_CAP_09\n");
        Game g({},defs);
        initPick(g,"HX_U_CAP_09");
        g.act(Operation::Buy,1); g.open(); g.pick("HX_U_CAP_10");
        CHECK(g.session.query(0,Category::Vehicle,"MTNK").priceBP==10000);
        CHECK(g.session.query(0,Category::Infantry,"E1").priceBP==7500);
        CHECK(catalog.at("HX_U_STR_13").replaces.size()==1 && catalog.at("HX_U_STR_13").replaces[0]=="HX_U_UNI_11");
    }
    { // 生产许可与建造上限
        auto defs=parse(
            "[HX_U_CAP_11]\nName=CapUnlock\nRarity=Common\nEffect=Discount\nUnlockModels=CYCOM,MTNK\nBuildLimitAdd=1\nTargetModels=MTNK\n"
            "[HX_U_CAP_12]\nName=CapLimitTag\nRarity=Common\nEffect=InfantryDiscount\nBuildLimitAdd=2\nTargetTags=hero\n");
        Game g({},defs);
        initPick(g,"HX_U_CAP_11");
        g.act(Operation::Buy,1); g.open(); g.pick("HX_U_CAP_12");
        CHECK(g.session.unlocks(0,"CYCOM") && g.session.unlocks(0,"MTNK") && !g.session.unlocks(0,"E1"));
        CHECK(g.session.buildLimitBonus(0,"MTNK")==1);
        CHECK(g.session.buildLimitBonus(0,"E1",{"hero"})==2);
        CHECK(g.session.buildLimitBonus(0,"E1")==0);
    }
    { // 武器与载员查询层
        auto defs=parse(
            "[HX_U_CAP_13]\nName=CapWeapon\nRarity=Common\nEffect=Discount\nTargetModels=MTNK\n"
            "ReloadBP=5000\nRangeAdd=1\nSplashAdd=1\nMultiTargetAdd=2\n"
            "PassengerSlotsAdd=1\nPassengerWeaponBP=5000\nMoveFire=1\nSimultaneousFire=1\n");
        Game g({},defs);
        initPick(g,"HX_U_CAP_13");
        const auto w=g.session.weapon(0,"MTNK");
        CHECK(w.reloadBP==5000 && w.rangeAdd==1 && w.splashAdd==1 && w.multiTargetAdd==2 &&
              w.passengerSlotsAdd==1 && w.passengerWeaponBP==5000 && w.moveFire && w.simultaneousFire);
        const auto other=g.session.weapon(0,"GRIZZLY");
        CHECK(other.reloadBP==10000 && other.rangeAdd==0 && other.passengerSlotsAdd==0 &&
              !other.moveFire && !other.simultaneousFire);
    }
    { // 通用状态/区域场/光环字段解析
        auto defs=parse(
            "[HX_U_CAP_14]\nName=CapAura\nRarity=Common\nEffect=Discount\n"
            "AuraRadius=3\nAuraModels=MTNK\nExcludeAuraTags=aircraft\nAuraSourceModels=IFV\n"
            "AuraSpeedBP=9000\nAuraFirepowerBP=11000\nAuraDamageTakenBP=9000\nAuraDamageDealtBP=10500\nAuraEnemy=0\n"
            "OnHitStatus=slow\nOnHitStatusValueBP=5000\nOnHitStatusDuration=45\n"
            "OnHitFieldKind=vulnerable\nOnHitFieldRadius=1\nOnHitFieldDuration=45\nOnHitFieldValueBP=11000\nOnHitFieldFriendly=0\n");
        const auto& c=defs.at("HX_U_CAP_14");
        CHECK(c.auraRadius==3 && c.auraSpeedBP==9000 && c.auraFirepowerBP==11000);
        CHECK(c.auraDamageTakenBP==9000 && c.auraDamageDealtBP==10500 && !c.auraEnemy);
        CHECK(c.auraTarget.models.size()==1 && c.auraTarget.models[0]=="MTNK");
        CHECK(c.auraTarget.excludeTags.size()==1 && c.auraTarget.excludeTags[0]=="aircraft");
        CHECK(c.auraSource.models.size()==1 && c.auraSource.models[0]=="IFV");
        CHECK(c.onHitStatus=="slow" && c.onHitStatusValueBP==5000 && c.onHitStatusDuration==45);
        CHECK(c.onHitFieldKind=="vulnerable" && c.onHitFieldRadius==1 &&
              c.onHitFieldDuration==45 && c.onHitFieldValueBP==11000 && !c.onHitFieldFriendly);
        bool failed=false;
        try { parse("[HX_U_CAP_15]\nName=CapBad\nRarity=Common\nEffect=Discount\nOnHitStatus=slow\nOnHitStatusDuration=0\n"); }
        catch(const std::invalid_argument&) { failed=true; }
        CHECK(failed);
    }
    { // 完工事件字段解析
        auto defs=parse(
            "[HX_U_CAP_16]\nName=CapComplete\nRarity=Common\nEffect=Discount\n"
            "CompleteVeteran=1\nCompleteFieldKind=slow\nCompleteFieldRadius=2\n"
            "CompleteFieldDuration=60\nCompleteFieldValueBP=8000\nCompleteFieldFriendly=0\n");
        const auto& c=defs.at("HX_U_CAP_16");
        CHECK(c.completeVeteran && c.completeFieldKind=="slow" && c.completeFieldRadius==2 &&
              c.completeFieldDuration==60 && c.completeFieldValueBP==8000 && !c.completeFieldFriendly);
        bool failed=false;
        try { parse("[HX_U_CAP_17]\nName=CapBad2\nRarity=Common\nEffect=Discount\nCompleteFieldKind=slow\nCompleteFieldDuration=0\n"); }
        catch(const std::invalid_argument&) { failed=true; }
        CHECK(failed);
    }
    { // 预装载员字段解析
        auto defs=parse(
            "[HX_U_CAP_18]\nName=CapPreload\nRarity=Common\nEffect=Discount\n"
            "CompletePassengers=GGI,GGI,GHOST,REVTR\n");
        const auto& c=defs.at("HX_U_CAP_18");
        CHECK(runtime::hasCompletionEffect(c));
        CHECK(c.completePassengers.size()==4 && c.completePassengers[0]=="GGI" &&
              c.completePassengers[2]=="GHOST" && c.completePassengers[3]=="REVTR");
    }
    { // 主动技能命令入口：冷却、排序、联机编码与存档
        auto defs=parse(
            "[HX_U_CAP_19]\nName=CapSkillA\nRarity=Common\nEffect=Discount\nActiveSkill=Freeze\nActiveCooldown=100\n"
            "[HX_U_CAP_20]\nName=CapSkillB\nRarity=Common\nEffect=InfantryDiscount\nActiveSkill=Buff\nActiveCooldown=50\n");
        Game g({},defs);
        initPick(g,"HX_U_CAP_19");
        g.act(Operation::Buy,1); g.open(); g.pick("HX_U_CAP_20");
        auto r=g.command(Operation::Activate,1,{});
        CHECK(r.events.size()==1 && r.events[0].kind=="ActiveSkill" && r.events[0].subject=="Freeze");
        g.command(Operation::Activate,1,{},Result::Cooldown);
        g.command(Operation::Activate,3,{},Result::Invalid);
        auto r2=g.command(Operation::Activate,2,{});
        CHECK(r2.events.size()==1 && r2.events[0].subject=="Buff");
        g.until(g.session.frame()+50);
        g.command(Operation::Activate,2,{});
        g.command(Operation::Activate,1,{},Result::Cooldown);
        g.until(g.session.frame()+50);
        g.command(Operation::Activate,1,{});
        const auto snap=g.session.save();
        Game h({},defs); h.facts=g.facts;
        CHECK(h.session.restore(snap) && h.session.save()==snap);
        CHECK(h.state().skillReady.count("HX_U_CAP_19") && h.state().skillReady.count("HX_U_CAP_20"));
        const auto packet=hex::net::encode({0,1,Operation::Activate,0,0,1});
        CHECK(packet && hex::net::valid(Operation::Activate,1) && !hex::net::valid(Operation::Activate,4));
        bool failed=false;
        try { parse("[HX_U_CAP_21]\nName=CapBadSkill\nRarity=Common\nEffect=Discount\nActiveSkill=Freeze\n"); }
        catch(const std::invalid_argument&) { failed=true; }
        CHECK(failed);
    }
    { // Same time stop via direct activation and a synchronized packet.
        auto defs=parse("[HX_A_CHR_23]\nName=TimeStop\nRarity=Common\nEffect=Data\nActiveSkill=TimeFreeze\nActiveCooldown=10800\nValue=150\n");
        Match m; m.houses=2;
        Game solo(m,defs),peer(m,defs);
        initPick(solo,"HX_A_CHR_23");
        initPick(peer,"HX_A_CHR_23");
        Intent cast{0,solo.state().lastSequence+1,Operation::Activate,0,0,1};
        auto packet=net::encode(cast);
        net::Sync sync; sync.humans=sync.received=3;
        CHECK(packet && sync.accept(0,*packet,peer.state()));
        auto direct=solo.step({cast}),wire=peer.step(sync.inbox);
        CHECK(direct.events.size()==1 && wire.events.size()==1);
        CHECK(wire.events[0].subject=="TimeFreeze" && direct.events[0].subject==wire.events[0].subject);
        CHECK(solo.session.save()==peer.session.save());
        runtime::TimeStop window;
        window.cast(wire.events[0].house,peer.session.frame(),defs.at("HX_A_CHR_23").base.v1);
        net::PauseClock clock;
        using Flush=net::PauseClock::PlanFlush;
        CHECK(clock.planFlush()==Flush::Native);
        for(int n=0;n<60;++n) {
            CHECK(clock.beginTick(true) && clock.planFlush()==Flush::Hold);
            CHECK(clock.finishTick());
        }
        CHECK(!clock.beginTick(false) && clock.planFlush()==Flush::Wire);
        CHECK(clock.networkFrame(159)==219);
        CHECK(window.end-peer.session.frame()==150);
        solo.until(window.end);
        peer.until(window.end);
        CHECK(solo.session.save()==peer.session.save());
        CHECK(peer.state().skillReady.at("HX_A_CHR_23")==window.end+10800-150);
    }
    { // 目标型主动技能：核心坐标校验与联机编码
        auto defs=parse("[HX_U_CAP_22]\nName=CapSkillT\nRarity=Common\nEffect=Discount\nActiveSkill=Freeze\nActiveCooldown=100\n");
        Game g({},defs);
        initPick(g,"HX_U_CAP_22");
        Intent cmd{0,g.state().lastSequence+1,Operation::Activate,0,0,1,{},10,20};
        auto r=g.step({cmd});
        CHECK(r.results[0].second==Result::Ok && r.events.size()==1 &&
              r.events[0].kind=="ActiveSkill" && r.events[0].x==10 && r.events[0].y==20);
        Intent bad{0,g.state().lastSequence+1,Operation::Activate,0,0,1,{},10,-1};
        CHECK(g.step({bad}).results[0].second==Result::Invalid);
        const auto packet=hex::net::encode({0,1,Operation::Activate,0,0,1,{},10,20});
        CHECK(packet);
        hex::net::Sync sync; sync.humans=1; sync.received=1;
        HouseState state; state.lastSequence=0;
        CHECK(sync.accept(0,*packet,state) && sync.inbox.size()==1 &&
              sync.inbox[0].targetX==10 && sync.inbox[0].targetY==20);
        CHECK(!hex::net::encode({0,1,Operation::Activate,0,0,1,{},10,-1}));
    }
    { // 建筑完工自动升级字段解析
        auto defs=parse("[HX_U_CAP_23]\nName=CapUpgrade\nRarity=Common\nEffect=Discount\nCompleteUpgrade=GAPOWRUP\n");
        CHECK(runtime::hasCompletionEffect(defs.at("HX_U_CAP_23")));
        CHECK(defs.at("HX_U_CAP_23").completeUpgrade=="GAPOWRUP");
    }
    { // Data 共享 handler、通用数值修正与阵营/子阵营卡池过滤
        auto defs=parse(
            "[HX_A_CAP_01]\nName=DataAllied\nRarity=Common\nEffect=Data\nPool=Faction:Allied\nPriceBP=9000\nHealthBP=12000\nTargetModels=MTNK\n"
            "[HX_US_CAP_02]\nName=DataUSA\nRarity=Common\nEffect=Data\nPool=SubFaction:USA\nTargetModels=MTNK\n"
            "[HX_EU_CAP_03]\nName=DataEU\nRarity=Common\nEffect=Data\nPool=SubFaction:EU\nTargetModels=MTNK\n");
        Match m; m.factions={"Allied"}; m.subfactions={"USA"};
        Game g(m,defs);
        g.step(); g.open();
        CHECK(g.has("HX_A_CAP_01") && g.has("HX_US_CAP_02") && !g.has("HX_EU_CAP_03"));
        g.pick("HX_A_CAP_01");
        CHECK(g.session.query(0,Category::Vehicle,"MTNK").priceBP==9000);
        CHECK(g.session.query(0,Category::Vehicle,"MTNK").healthBP==12000);
        CHECK(g.session.query(0,Category::Vehicle,"GRIZZLY").priceBP==10000);
        CHECK(g.session.query(0,Category::Vehicle,"GRIZZLY").healthBP==10000);
    }
    { // 首批盟军卡：通用数值/英雄/IFV/矿石收益/武器装填
        Match allied; allied.factions={"Allied"}; allied.subfactions={"USA"};
        {
            Game g(allied,subset({"HX_A_ECO_01"}));
            initPick(g,"HX_A_ECO_01");
            g.facts[0].unloads.push_back({1000,true});
            CHECK(g.step().cashDelta[0]==120);
        }
        {
            Game g(allied,subset({"HX_U_ECO_01","HX_A_ECO_01"}));
            initPick(g,"HX_U_ECO_01");
            g.act(Operation::Buy,1); g.open(); g.pick("HX_A_ECO_01");
            g.facts[0].unloads.push_back({1000,true});
            CHECK(g.step().cashDelta[0]==568);
        }
        {
            Game g(allied,subset({"HX_A_IFV_03"}));
            initPick(g,"HX_A_IFV_03");
            for(auto id:{"FV","AMC","TENGU"})
                CHECK(g.session.query(0,Category::Vehicle,id).priceBP==7500 &&
                      g.session.query(0,Category::Vehicle,id).buildTimeBP==7500);
            CHECK(g.session.query(0,Category::Vehicle,"MTNK").priceBP==10000);
        }
        {
            Game g(allied,subset({"HX_A_INF_03"}));
            initPick(g,"HX_A_INF_03");
            for(auto id:{"E1","GGI","JUMPJET"})
                CHECK(g.session.query(0,Category::Infantry,id).veteranInfantry);
            CHECK(!g.session.query(0,Category::Infantry,"CLEG").veteranInfantry);
        }
        {
            Game g(allied,subset({"HX_A_INF_11","HX_A_INF_21"}));
            initPick(g,"HX_A_INF_11");
            reliefToken(g); g.open(); g.pick("HX_A_INF_21");
            const auto inf=g.session.query(0,Category::Infantry,"TANY");
            CHECK(inf.priceBP==5625 && inf.buildTimeBP==5625 && inf.healthBP==15000 && inf.firepowerBP==12500);
            CHECK(g.session.buildLimitBonus(0,"TANY")==1);
            CombatContext ctx; ctx.attackerCategory=ctx.defenderCategory=Category::Infantry;
            ctx.attackerModel="E1"; ctx.defenderModel="TANY";
            CHECK(g.session.combat(0,0,ctx).damageTakenBP==9000);
            Loss loss; loss.maximumHealth=1000; loss.paid=1000; loss.type="TANY"; loss.infantry=true;
            g.facts[0].losses.push_back(loss);
            CHECK(g.step().cashDelta[0]==500);
        }
        {
            Game g(allied,subset({"HX_US_ARM_01","HX_US_ARM_10"}));
            initPick(g,"HX_US_ARM_01");
            const auto solo=g.session.query(0,Category::Vehicle,"ABRM");
            CHECK(solo.priceBP==9000 && solo.buildTimeBP==9000 && solo.healthBP==10000);
            CHECK(g.session.weapon(0,"ABRM").reloadBP==9000);
            reliefToken(g); g.open(); g.pick("HX_US_ARM_10");
            const auto tank=g.session.query(0,Category::Vehicle,"ABRM");
            CHECK(tank.priceBP==9000 && tank.buildTimeBP==9000);
            CHECK(tank.healthBP==12000 && tank.firepowerBP==11000);
            CHECK(g.session.weapon(0,"ABRM").reloadBP==8100);
            CHECK(g.session.query(0,Category::Vehicle,"MTNK").healthBP==10000);
            CHECK(g.session.query(0,Category::Vehicle,"MTNK").priceBP==10000);
        }
        Match eu; eu.factions={"Allied"}; eu.subfactions={"EU"};
        {
            Game g(eu,subset({"HX_EU_ARM_01"}));
            initPick(g,"HX_EU_ARM_01");
            CHECK(g.session.query(0,Category::Vehicle,"SREF").priceBP==8500);
            CHECK(g.session.weapon(0,"SREF").reloadBP==8000);
        }
    }
}
static void spatialQueries() {
    unsigned seed=7781;
    auto coord=[&]() { seed=seed*1664525u+1013904223u; return int(seed>>23); };
    for (int mode=0;mode<6;++mode) {
        std::vector<std::pair<int,int>> points{{0,0},{7,8},{8,7},{8,8},{511,511},{8,8}};
        if(mode!=0) for(int i=0;i<512;++i)
            points.emplace_back(coord(),coord());
        if(mode==2) points.back()={-1,5};
        if(mode==3) std::fill(points.begin(),points.end(),std::make_pair(8,8));
        if(mode==4) points.clear();
        hex::runtime::SpatialIndex grid(points.size(),mode==5?1:512,[&](size_t i){return points[i];});
        for(int q=0;q<512;++q) {
            int x=coord(),y=coord(),r=coord()%36;
            if(q<5) { x=y=q==0?0:q==1?511:q==2?8:q==3?-1:512; r=3; }
            if(q==5) r=800;
            if(q==6) { x=y=8; r=0; }
            if(q>=7 && !points.empty()) {
                x=points[q%points.size()].first;
                y=points[q%points.size()].second;
            }
            for(size_t cap:{1u,2u,1000u}) {
                std::vector<size_t> expected,actual;
                auto match=[&](size_t i) {
                    int dx=points[i].first-x, dy=points[i].second-y;
                    return dx*dx+dy*dy<=r*r;
                };
                for(size_t i=0;i<points.size() && expected.size()<cap;++i)
                    if(match(i)) expected.push_back(i);
                grid.visit(x,y,r,[&](size_t i) {
                    if(match(i)) actual.push_back(i);
                    return actual.size()<cap;
                });
                CHECK(expected==actual);
            }
        }
    }
}

void worldFacts() {
    spatialQueries();
    {
        int types[200]{}, builds=0;
        for(int frame=0;frame<2;++frame) {
            hex::runtime::FrameTypeCache cache(2);
            for(int pass=0;pass<3;++pass) for(int i=0;i<200;++i) for(int seat=0;seat<2;++seat) {
                auto build=[&] {
                    ++builds;
                    hex::Stats stats;
                    stats.speedFlat=frame*1000+seat*200+i;
                    return hex::runtime::FrameTypeCache::Entry{hex::Category::Vehicle,stats};
                };
                auto local=cache.get(seat,&types[i],build);
                CHECK(local.stats.speedFlat==frame*1000+seat*200+i);
                local.stats.speedFlat=-1;
                CHECK(cache.get(seat,&types[i],build).stats.speedFlat>=0);
            }
        }
        CHECK(builds==800);
    }
    {
        FactsTracker tracker;
        WorldSnapshot s;
        s.houses.resize(2);
        s.houses[0].nodeTypes[1] = s.houses[1].nodeTypes[1] = "UP";
        WorldObject a; a.owner=0; a.uniqueId=91; a.type="A";
        a.kind=ObjectKind::Building; a.upgrades[2]="UP";
        WorldObject b=a; b.uniqueId=5; b.type="B"; b.operational=false;
        s.objects={a,b};
        CHECK(tracker.step(s).facts[0].nodes[1]);
        CHECK(tracker.step(s).notes.empty());
        a.owner=1; s.objects={b,a};
        auto captured=tracker.step(s);
        CHECK(!captured.facts[0].nodes[1] && captured.facts[1].nodes[1]);
        a.owner=0; a.x=42; s.objects={a,b}; tracker.step(s);
        s.objects.clear();
        auto gone=tracker.step(s);
        CHECK(gone.facts[0].losses.size()==2);
        CHECK(gone.facts[0].losses[0].type=="B" && gone.facts[0].losses[1].x==42);
        CHECK(!tracker.tracked(91) && tracker.step(s).facts[0].losses.empty());
        s.objects={a}; tracker.step(s); CHECK(tracker.generation(91)==2);
        s.loadReset=true; tracker.step(s); CHECK(tracker.generation(91)==3);
        tracker.reset(); CHECK(!tracker.tracked(91) && !tracker.generation(91));
    }
    {
        FactsTracker tracker;
        WorldSnapshot s; s.houses.resize(1); s.confirmDeaths=true;
        WorldObject yard; yard.owner=0; yard.kind=ObjectKind::Building;
        yard.constructionYard=true; yard.uniqueId=11; yard.type="GACNST";
        s.objects={yard}; tracker.step(s);
        s.objects.clear(); CHECK(!tracker.step(s).facts[0].initialBaseKilled);
        yard.uniqueId=12; s.objects={yard}; tracker.step(s);
        s.deaths.insert(12); tracker.step(s);
        s.objects.clear(); s.deaths.clear();
        CHECK(tracker.step(s).facts[0].initialBaseKilled);
    }
    using namespace hex;
    { // 统一 T2 科技定义：盟军任一 T2 建筑、苏军雷达、厄普西隆雷达旋塔、焚风穿云尖塔
        for (const char* country : {"UnitedStates", "Europeans", "Pacific"}) {
            auto nodes = runtime::nodeTypesFor(country);
            CHECK(nodes[0] == "GAAIRC" && nodes[1] == "GATECH" && nodes[2] == "GAOREP");
        }
        for (const char* country : {"USSR", "Latin", "Chinese"}) {
            auto nodes = runtime::nodeTypesFor(country);
            CHECK(nodes[0] == "NARADR" && nodes[2] == "NAINDP");
        }
        for (const char* country : {"PsiCorps", "ScorpionCell", "Headquaters"}) {
            auto nodes = runtime::nodeTypesFor(country);
            CHECK(nodes[0] == "YAPSIS" && nodes[2] == "NACLON");
        }
        for (const char* country : {"Guild1", "Guild2", "Guild3"}) {
            auto nodes = runtime::nodeTypesFor(country);
            CHECK(nodes[0] == "FACLDP" && nodes[2] == "FAREPR");
        }
        CHECK(runtime::nodeTypesFor(nullptr)[0].empty() && runtime::nodeTypesFor("Unknown")[0].empty());
        for (const char* building : {"GAAIRC", "GAMERC", "GASCEA", "GASCPF"}) {
            FactsTracker tracker;
            WorldSnapshot world;
            world.houses.resize(1);
            world.houses[0].nodeTypes = {"GAAIRC", "GATECH", "GAOREP"};
            WorldObject node;
            node.owner = 0; node.uniqueId = 1; node.kind = ObjectKind::Building; node.type = building;
            world.objects.push_back(node);
            auto facts = tracker.step(world).facts[0];
            CHECK(facts.nodes[0] == (node.type=="GAAIRC") && !facts.nodes[1] && !facts.nodes[2]);
            world.objects[0].operational = false;
            CHECK(!tracker.step(world).facts[0].nodes[0]);
        }
        {
            FactsTracker tracker;
            WorldSnapshot world;
            world.houses.resize(1);
            world.houses[0].nodeTypes = {"GAAIRC", "GATECH", "GAOREP"};
            WorldObject other;
            other.owner = 0; other.uniqueId = 2; other.kind = ObjectKind::Building; other.type = "GAPILE";
            world.objects.push_back(other);
            CHECK(!tracker.step(world).facts[0].nodes[0]);
        }
    }
    { // 12 席位快照转换：active/team/balance/节点原样映射
        WorldSnapshot snap;
        for (int h = 0; h < 12; ++h) {
            WorldHouse wh; wh.active = (h % 5 != 4); wh.team = (h < 4 ? 0 : (h < 8 ? 1 : -1));
            wh.balance = 1000 * (h + 1);
            wh.nodeTypes = {"N1_" + std::to_string(h), "N2_" + std::to_string(h), "N3_" + std::to_string(h)};
            snap.houses.push_back(wh);
            if (h % 3 == 0) {
                WorldObject o; o.uniqueId = 100 + h; o.kind = ObjectKind::Building;
                o.type = "N2_" + std::to_string(h); o.owner = h; snap.objects.push_back(o);
            }
        }
        FactsTracker tracker;
        auto r = tracker.step(snap);
        CHECK(r.facts.size() == 12);
        for (int h = 0; h < 12; ++h) {
            CHECK(r.facts[h].active == (h % 5 != 4));
            CHECK(r.facts[h].balance == 1000 * (h + 1));
            CHECK(r.facts[h].team == (h < 4 ? 0 : (h < 8 ? 1 : -1)));
            CHECK(r.facts[h].nodes[1] == (h % 3 == 0));
            CHECK(!r.facts[h].nodes[0] && !r.facts[h].nodes[2]);
        }
    }
    {
        FactsTracker tracker;
        WorldSnapshot world;
        world.houses.resize(1);
        world.houses[0].nodeTypes={"YATECH","YAPVLT","NACLON"};
        WorldObject host;
        host.owner=0; host.uniqueId=1; host.kind=ObjectKind::Building;
        host.type="YATECH"; host.upgrades[2]="YAPVLT"; host.operational=false;
        world.objects.push_back(host);
        CHECK(!tracker.step(world).facts[0].nodes[1]);
        world.objects[0].operational=true;
        auto online=tracker.step(world).facts[0];
        CHECK(online.nodes[0] && online.nodes[1] && !online.nodes[2]);
        world.objects[0].upgrades[2].clear();
        CHECK(!tracker.step(world).facts[0].nodes[1]);
    }
    { // 节点最后实例 / 易主 / 初始基地失守 / 死亡去重 / 出售 / 读档重建 / 代次
        FactsTracker t;
        WorldSnapshot base;
        base.houses.resize(2);
        base.houses[0].nodeTypes = {"GATECH", "GAOREP", "GAOREP2"};
        base.houses[1].nodeTypes = {"GATECH", "NAINDP", "NAINDP2"};
        auto obj = [](Key id, ObjectKind k, const Id& type, int owner, bool cy=false) {
            WorldObject o; o.uniqueId=id; o.kind=k; o.type=type; o.owner=owner;
            o.maxHealth=500; o.paid=1000; o.x=3; o.y=4; o.constructionYard=cy; return o;
        };
        auto s = base;
        s.objects = { obj(1, ObjectKind::Building, "GACNST", 0, true), obj(2, ObjectKind::Building, "GATECH", 0),
                      obj(3, ObjectKind::Building, "GATECH", 0), obj(4, ObjectKind::Building, "GAREFN", 0),
                      obj(7, ObjectKind::Vehicle, "MTNK", 1) };
        auto r = t.step(s);
        CHECK(r.facts[0].nodes[0] && !r.facts[0].initialBaseKilled);
        CHECK(t.generation(1) == 1);
        s.objects = { obj(1, ObjectKind::Building, "GACNST", 0, true), obj(3, ObjectKind::Building, "GATECH", 0), obj(4, ObjectKind::Building, "GAREFN", 0) };
        r = t.step(s);
        CHECK(r.facts[0].nodes[0]);
        CHECK(r.facts[0].losses.size() == 1 && r.facts[0].losses[0].building &&
              r.facts[0].losses[0].maximumHealth == 500 && r.facts[0].losses[0].paid == 1000 && r.facts[0].losses[0].x == 3);
        CHECK(r.facts[1].losses.size() == 1 && !r.facts[1].losses[0].building && r.facts[1].losses[0].type == "MTNK");
        r = t.step(s); // 重复同一帧不再产生损失
        CHECK(r.facts[0].losses.empty() && r.facts[1].losses.empty());
        auto s2 = s; s2.soldBuildings = {4};
        s2.objects = { obj(9, ObjectKind::Building, "GAREFN", 0) };
        r = t.step(s2);
        CHECK(!r.facts[0].nodes[0]);
        CHECK(r.facts[0].initialBaseKilled);
        CHECK(r.facts[0].losses.size() == 2); // 被毁的 GATECH(id3) 与 GACNST(id1)；出售的 GAREFN(id4) 不计
        bool sold=false, baseLost=false, gatechLost=false;
        for (const auto& n : r.notes) {
            if (n.text.rfind("sold GAREFN",0)==0) sold=true;
            if (n.text.rfind("initialBaseLost GACNST",0)==0) baseLost=true;
        }
        for (const auto& l : r.facts[0].losses) if (l.type == "GATECH") gatechLost=true;
        CHECK(sold && baseLost && gatechLost);
        auto s3 = s2; s3.objects = { obj(9, ObjectKind::Building, "GATECH", 0) };
        t.step(s3);
        CHECK(t.generation(9) == 1);
        auto s4 = s3; s4.objects.clear();
        t.step(s4);
        auto s5 = s4; s5.objects = { obj(9, ObjectKind::Vehicle, "MTNK", 1) };
        t.step(s5);
        CHECK(t.generation(9) == 2);
        FactsTracker t2;
        WorldSnapshot a; a.houses.resize(2);
        a.houses[0].nodeTypes = {"GATECH","",""}; a.houses[1].nodeTypes = {"GATECH","",""};
        a.objects = { obj(20, ObjectKind::Building, "GATECH", 0) };
        r = t2.step(a);
        CHECK(r.facts[0].nodes[0] && !r.facts[1].nodes[0]);
        auto b = a; b.objects = { obj(20, ObjectKind::Building, "GATECH", 1) };
        r = t2.step(b);
        CHECK(!r.facts[0].nodes[0] && r.facts[1].nodes[0]);
        CHECK(r.facts[0].losses.empty() && r.facts[1].losses.empty());
        auto c = b; c.loadReset = true; c.objects = { obj(30, ObjectKind::Building, "GACNST", 0, true) };
        r = t2.step(c);
        CHECK(r.facts[0].losses.empty() && r.facts[1].losses.empty());
        CHECK(!r.facts[0].initialBaseKilled);
        auto d = c; d.loadReset = false; d.objects.clear();
        r = t2.step(d);
        CHECK(r.facts[0].initialBaseKilled && r.facts[0].losses.size() == 1 && r.facts[0].losses[0].type == "GACNST");
    }
    { // 与 CardSession 联动：节点丢失重置充能、初始基地失守触发翻盘馈赠
        auto cat = subset({"HX_U_ECO_02", "HX_U_ECO_11"});
        Match m; m.seed = 7; m.houses = 1;
        CardSession session(cat, m);
        FactsTracker t;
        WorldSnapshot s; s.houses.resize(1); s.houses[0].balance = 100000; s.houses[0].nodeTypes = {"N1","N2","N3"};
        WorldObject cy{1, ObjectKind::Building, "GACNST", 0, 500, 3000, 1, 1, false, false, false, false, true};
        WorldObject node{2, ObjectKind::Building, "N1", 0, 500, 1500, 2, 2};
        s.objects = { cy, node };
        session.step(t.step(s).facts);
        CHECK(session.view(0).queue.size() == 1);
        bool gotN1 = false;
        for (int f = 1; f <= 4700; ++f) {
            if (f == 100) s.objects = { cy };
            if (f == 200) s.objects = { cy, node };
            auto r = t.step(s);
            session.step(r.facts);
            if (f == 4599) CHECK(session.view(0).queue.size() == 1); // 仅初始牌，时间①延后至 7200 帧
            if (f == 4699) CHECK(session.view(0).queue.size() == 1);
            if (f == 4700) {
                CHECK(session.view(0).queue.size() == 2 && session.view(0).queue.back().source == Source::N1);
                gotN1 = true;
            }
        }
        CHECK(gotN1);
        s.objects.clear();
        auto r = t.step(s);
        CHECK(r.facts[0].initialBaseKilled);
        session.step(r.facts);
        CHECK(session.view(0).queue.back().source == Source::Relief);
    }
    { // 基地车展开为建造场属于形态转换，不计为载具损失
        FactsTracker t;
        WorldSnapshot s; s.houses.resize(1); s.houses[0].nodeTypes = {"", "", ""};
        WorldObject mcv; mcv.uniqueId = 50; mcv.kind = ObjectKind::Vehicle; mcv.type = "AMCV";
        mcv.owner = 0; mcv.maxHealth = 1000; mcv.paid = 3000;
        s.objects = { mcv };
        t.step(s);
        WorldObject cy; cy.uniqueId = 51; cy.kind = ObjectKind::Building; cy.type = "GACNST";
        cy.owner = 0; cy.maxHealth = 1000; cy.paid = 3000; cy.constructionYard = true;
        s.objects = { cy };
        auto r = t.step(s);
        CHECK(r.facts[0].losses.empty());
        bool deployed = false;
        for (const auto& n : r.notes) if (n.text.rfind("deployed AMCV", 0) == 0) deployed = true;
        CHECK(deployed);
    }
    if (!replayPath.empty()) replayRecording();
}
std::string withSaveChecksum(const std::string& body);

void campaignStoryTests() {
    using hex::campaign::Story;
    CHECK(Story::inTowerArea(140,95) && Story::inTowerArea(145,100));
    CHECK(!Story::inTowerArea(139,95) && !Story::inTowerArea(145,101));
    CHECK(Story::ordinary("JUMPJET",true,true,false,""));
    for(auto model:{"SP_FAKE","PENTGENX","MDUMMY3","CDUMMY","TALENT05"})
        CHECK(!Story::ordinary(model,true,true,false,""));
    CHECK(!Story::ordinary("E1",true,true,false,"SP_LibraHeal"));
    CHECK(!Story::ordinary("JUMPJET",false,true,false,""));
    CHECK(!Story::ordinary("JUMPJET",true,true,true,""));
    CHECK(!Story::ordinary("JUMPJET",true,false,false,""));
    unsigned state=0;
    CHECK(!Story::observeReactors(state,0,true) && state==0);
    CHECK(!Story::observeReactors(state,5,false) && state==Story::reactorsSeen);
    CHECK(!Story::observeReactors(state,1,true));
    CHECK(Story::observeReactors(state,0,true));
    CHECK(Story::observeReactors(state,0,false));
    CHECK(!Story::valid("EDILEMMA.MAP",Story::nextObjective,false));
    CHECK(Story::valid("EDILEMMA.MAP",state,false) && !Story::valid("EBREED.MAP",state,false));
    CHECK(Story::valid("AHYST.MAP",Story::spireVisited,false));
    CHECK(Story::valid("EBREED.MAP",Story::yardRecaptured,false));
    CHECK(!Story::valid("AREDDAWN.MAP",Story::stagedTrigger,false));
    CHECK(Story::valid("APANIC.MAP",Story::stagedTrigger,true));
    CHECK(!Story::valid("APANIC.MAP",0xffffffffu,true));
}

void campaignRulesTests() {
    campaignStoryTests();
    using namespace hex::campaign;
    Policy policy;
    const auto load = [&](const std::string& config, Policy& out) {
        std::istringstream ini(config);
        return Policy::parse(ini,out);
    };
    CHECK(load(rawConfig,policy));
    CHECK(policy.cards.size() == 22 && policy.rounds.size() == 3 && policy.rounds[0].size() == 7 &&
          policy.rounds[1].size() == 20 && policy.rounds[2].size() == 22);
    CHECK(crc32("123456789") == 0xCBF43926u);
    CHECK(std::string(Policy::map) == "AREDDAWN.MAP" && std::string(Policy::house) == "UnitedStates House" &&
          Policy::bytes == 427052 && Policy::checksum == 0x71EC8835u);
    CHECK(Policy::unit("ETNK") && Policy::unit("ETNK2") && !Policy::unit("CAWA2A") && !Policy::unit("CARRIER"));

    const auto start = rawConfig.find("[HX.Campaign.A01]");
    const auto end = rawConfig.find("\n[",start+1);
    CHECK(start != std::string::npos && end != std::string::npos);
    const auto metadata = rawConfig.substr(start,end-start);
    auto without = rawConfig;
    without.erase(start,end-start);
    Policy other;
    CHECK(!load(without,other));
    auto ordinary = parseRaw(without);
    CHECK(ordinary.fingerprint() == catalog.fingerprint() && ordinary.all().size() == catalog.all().size());
    CHECK(CardSession(ordinary,{}).save() == CardSession(catalog,{}).save());
    CHECK(net::signature({},ordinary.fingerprint(),"USA") == net::signature({},catalog.fingerprint(),"USA"));

    const auto changed = [&](const std::string& key, const std::string& value) {
        auto text = metadata;
        const auto pos = text.find("\n"+key+"=");
        CHECK(pos != text.npos);
        const auto newline = text.find('\n',pos+1);
        text.replace(pos+1,newline-(pos+1),value.empty() ? "" : key+"="+value);
        return text;
    };
    const auto fp = policy.fingerprint;
    for (const auto& bad : {metadata+"\n"+metadata, metadata+"\nHX_A_INF_01=1,Combat,E1,GGI",
             changed("Map","AEAGLESFLY.MAP"), changed("MapVersion","427052,71EC8834"),
             changed("Controller","EuropeanAlliance House"), changed("Difficulty","0,1"),
             changed("Excluded",""), changed("R1","InputUnlocked,Common,2"),
             changed("R2","InputUnlocked,Common,1"), changed("HX_A_IFV_03","1,Combat,FV"),
             changed("HX_US_ARM_01","3,Order,ABRM"), metadata+"\nHX_U_STR_15=1,Combat,E1"}) {
        CHECK(!load(bad,policy) && policy.fingerprint == fp && policy.cards.size() == 22);
    }
    CHECK(load(changed("HX_A_IFV_02",""),other) && other.fingerprint != fp && other.cards.size() == 21);
    CHECK(load(changed("AllowPrismatic","1"),other) && other.rounds.back().size()==23 && other.prismatic);
    CHECK(other.cards.size()==23 && other.cards.back().id=="HX_U_STR_24");
    CHECK(!load(changed("AllowPrismatic","2"),other));
    CHECK(load("; local comment\n"+metadata,other) && other.fingerprint == fp);

    auto eligible = [&](const World& w) {
        Models cards;
        for (const auto& rule : policy.cards) if (rule.applies(w)) cards.insert(rule.id);
        return cards;
    };
    World w;
    CHECK(eligible(w).empty());
    w.mining = true;
    CHECK(eligible(w)==Models({"HX_U_ECO_01","HX_A_ECO_01"}));
    w.mining = false;
    w.consumers=true;
    CHECK(eligible(w)==Models({"HX_U_UNI_09"}));
    w.consumers=false;
    w.owned={"AERO2","CMON"};
    CHECK(eligible(w)==Models({"HX_US_ARM_02","HX_A_CHR_01","HX_U_UNI_08"}));
    w.orders={"GAPOWR"};
    CHECK(eligible(w).count("HX_A_BLD_01"));
    w.orders.clear();
    w.owned = {"FV"};
    CHECK(eligible(w) == Models({"HX_U_UNI_08","HX_A_IFV_01"}));
    w.owned.insert("ENGINEER");
    CHECK(!eligible(w).count("HX_A_IFV_02") && !eligible(w).count("HX_U_ECO_03"));
    w.orders = {"E1","FV"};
    w.vsInfantry = {"E1"};
    w.vsArmor = {"ETNK"};
    CHECK(eligible(w) == Models({"HX_A_INF_01","HX_U_UNI_06","HX_U_UNI_08","HX_U_UNI_01",
                               "HX_A_IFV_01","HX_A_IFV_02","HX_U_ECO_03","HX_U_ECO_04","HX_A_IFV_03","HX_U_PRO_01","HX_U_ECO_12","HX_A_INF_03"}));
    w.orders.clear();
    w.owned = {"ETNK2"};
    CHECK(eligible(w) == Models({"HX_U_UNI_08"})); // ETNK's weapon evidence cannot authorize ETNK2.
    w.vsArmor.insert("ETNK2");
    CHECK(eligible(w).count("HX_U_UNI_02"));
    w.owned.clear();
    w.orders = {"ABRM","GAWEAP","GAWALL"};
    CHECK(!eligible(w).count("HX_US_ARM_01") && eligible(w).count("HX_U_PRO_02") && eligible(w).count("HX_U_PRO_03"));
    for (auto model : {"GAGUN","GAGATE_C","GAGATE_D"}) {
        w.orders={model};
        CHECK(eligible(w)==Models({"HX_U_PRO_02"}));
    }
    w.owned.insert("ABRM");
    CHECK(eligible(w).count("HX_US_ARM_01"));
    w.orders.clear();
    w.owned = {"CAWA2A","CAWA2B","CAWA2C","CAWA2D","CARRIER"};
    CHECK(eligible(w).empty());

    // A real policy + live facts must round-trip together with binary native state.
    Match scenario;
    scenario.campaign = true;
    scenario.sides = {0};
    scenario.factions = {"Allied"};
    scenario.subfactions = {"USA"};
    scenario.campaignId = std::string(Policy::map)+"/"+std::to_string(policy.fingerprint);
    scenario.campaignRounds = policy.rounds;
    // Exercise every pilot card through eligibility, award and the real core
    // restore path. A disabled quality must not be forced via forged facts.
    Policy extended;
    CHECK(load(changed("AllowPrismatic","1"),extended));
    for(const auto& rule:extended.cards) {
        auto authorized=scenario;
        authorized.campaignRounds=extended.rounds;
        Game proposal(authorized,catalog);
        auto& live=proposal.facts[0];
        live.campaignPlayable=true;
        live.campaignReady=1u<<(rule.round-1);
        live.campaignSkip=live.campaignReady-1;
        live.campaignEligible.insert(rule.id);
        proposal.step();
        CHECK(proposal.has(rule.id));
        proposal.pick(rule.id);
        auto stored=proposal.session.save();
        CardSession restored(catalog,authorized);
        CHECK(restored.restore(stored) && restored.view(0).grants.at(0).card==rule.id);
        if(rule.id=="HX_U_STR_24") {
            Game off(scenario,catalog);
            off.facts[0]=live;
            off.step();
            CHECK(!off.has(rule.id));
            CHECK(!off.session.restore(stored));
        }
    }
    Game game(scenario,catalog);
    w.owned = {"E1","FV"};
    game.facts[0].campaignEligible = eligible(w);
    game.facts[0].campaignPlayable = true;
    game.facts[0].campaignReady = 1;
    game.step();
    CHECK(game.state().offer.choices.size() == 3 && !game.has("HX_A_IFV_03"));
    Snapshot data;
    data.engineFrame = 3700;
    data.sawLock = true;
    data.core = game.session.save();
    data.health = std::string("HP\0\n",4);
    data.mining = "MOR0";
    data.production = "queue";
    data.allies = "test-a"; data.epsilon = "test-e"; data.forces = "test-f"; data.observations=1;
    const auto blob = data.encode();
    Snapshot read;
    CHECK(read.decode(blob) && read.engineFrame == 3700 && read.sawLock && read.health == data.health &&
          read.production == data.production && read.mining == data.mining &&
          read.allies==data.allies && read.epsilon==data.epsilon && read.forces==data.forces &&
          read.observations==data.observations);
    for(auto field:{&Snapshot::forces,&Snapshot::epsilon,&Snapshot::production,&Snapshot::allies}) {
        auto large=data;
        const auto size=field==&Snapshot::production?1024u:field==&Snapshot::allies?2097152u:1048576u;
        (large.*field).resize(size,'x');
        Snapshot check;
        CHECK(check.decode(large.encode()));
        (large.*field)+='x';
        CHECK(large.encode().empty());
    }
    for(auto missing:{&Snapshot::allies,&Snapshot::epsilon,&Snapshot::forces,&Snapshot::mining,&Snapshot::health}) {
        auto cut=data; (cut.*missing).clear(); CHECK(cut.encode().empty());
    }
    CardSession restored(catalog,scenario);
    CHECK(restored.restore(read.core) && restored.save() == game.session.save());
    for (const std::string& bad : std::vector<std::string>{
             blob.substr(0,blob.size()-1), blob+"x", "HXM3 0 0 0 1 1 1 1 1 1 0\n123456",
             "HXM3 0 0 0 1 1 1 1 1 1 4294967295\nabcdef", "HXM3 0 0 0 65537 1 1 1 1 1 1\n"+std::string(65543,'a'), "HXM2 0 0 1 1\nab",
             "HXM2 0 1 1 1 0 2\nabcd", "HXM2 0 1 1 1 2 0\nabcd", "HXM2 0 1 1 1 4294967295 3\nabcd",
             "HXM2 0 1 65537 1 1 1\n"+std::string(65540,'a'), "HXM1 -1 0 1 1\nab",
             "HXM1 0001 0 1 1\nab", "HXM1 1 2 1 1\nab", "HXM1 1 1 0 1\na",
             "HXM1 1 1 1 0\na", "HXM1 1 0 65537 1\n"+std::string(65538,'a'),
             "HXM1 1 0 1 4194304\n"+std::string(4194305,'a')}) {
        CHECK(!read.decode(bad) && read.encode() == blob);
    }
}

// Use the Soviet 19 candidate order from docs/32 to exercise mixed rarities.
// Synthetic facts probe the core; the live adapter still gates each ability.
void fixedCampaignTests() {
    Match fixed;
    fixed.campaign = fixed.campaignFixed = true;
    fixed.campaignId = "SRED.MAP:test:USSR";
    fixed.sides = {1};
    fixed.factions = {"Soviet"};
    fixed.subfactions = {"USSR"};
    fixed.seed = 1234567;
    const std::vector<Id> list{"HX_USR_AKU_01","HX_USR_TNK_01","HX_S_APC_01"};
    fixed.campaignRounds = {list};
    for (int i=0; i<4; ++i) {
        auto bad = fixed;
        if (i==0) bad.campaign = false;
        if (i==1) bad.campaignRounds.emplace_back(list);
        if (i==2) bad.campaignRounds[0].push_back("HX_U_UNI_08");
        if (i==3) bad.campaignRounds[0].clear();
        CHECK(!CardSession(catalog,bad).enabled());
    }
    auto sameSeed = [&](const CardSession& session) {
        const auto bytes = session.save();
        const auto end = bytes.find('\n');
        const auto start = bytes.rfind(' ',end)+1;
        CHECK(bytes.substr(start,end-start) == std::to_string(fixed.seed));
    };
    // All ordered subsets, including a missing middle slot and a completely
    // empty hand, must survive save/load without new draws or cooldowns.
    for (unsigned mask=0; mask<8; ++mask) {
        Game x(fixed,catalog);
        auto& live = x.facts[0];
        live.campaignReady = 1;
        std::vector<Id> expected;
        for (unsigned i=0; i<list.size(); ++i) if (mask & (1u<<i)) {
            expected.push_back(list[i]);
            live.campaignEligible.insert(list[i]);
        }
        x.step();
        CHECK(x.state().queue.empty()); // still in briefing
        live.campaignPlayable = true;
        x.step();
        CHECK(x.state().offer.choices == expected && !x.state().rerolls && !x.session.campaignCanReroll(live));
        sameSeed(x.session);
        const auto bytes = x.session.save();
        Game y(fixed,catalog);
        y.facts = x.facts;
        CHECK(y.session.restore(bytes) && y.session.save()==bytes);
        y.step();
        CHECK(y.state().offer.choices == expected && y.state().offer.version == x.state().offer.version);
        if (!expected.empty()) {
            y.act(Operation::Reroll,0,Result::Invalid);
            y.act(Operation::Lock,0,Result::Invalid);
            CHECK(y.state().offer.choices==expected && !y.state().lastSequence && y.facts[0].balance==100000);
            if (expected.size()==1) y.act(Operation::Decline);
            else {
                y.act(Operation::Decline,0,Result::Invalid);
                y.pick(expected.front());
            }
        }
        y.facts[0].campaignEligible.insert(list.begin(),list.end());
        y.step(); // an empty, declined or picked round must never reopen
        CHECK(y.state().queue.empty() && y.state().grants.size()==size_t(expected.size()>1));
        CHECK(y.session.campaignRound()==0 && x.session.restore(y.session.save()));
        sameSeed(x.session);
    }

    // ESANDS: MARA and TELE arrive first, BASIL is a later reinforcement.
    // The same token stays open while the middle choice becomes usable.
    {
        auto sands = fixed;
        sands.campaignId = "ESANDS.MAP:test:PsiCorps";
        sands.sides = {2};
        sands.factions = {"Epsilon"};
        sands.subfactions = {"PsiCorps"};
        const std::vector<Id> roster{"HX_EP_RAID_01","HX_E_STL_10","HX_EP_MAG_01"};
        sands.campaignRounds = {roster};
        Game x(sands,catalog);
        auto& f = x.facts[0];
        f.campaignPlayable = true;
        f.campaignReady = 1;
        f.campaignEligible = {roster[0],roster[2]};
        x.step();
        const auto initial = x.state().offer;
        CHECK(initial.choices == std::vector<Id>({roster[0],roster[2]}));
        const auto token = x.state().queue.front().id;
        f.campaignPlayable = false;
        f.campaignReady = 0;
        f.campaignEligible.insert(roster[1]);
        x.step();
        CHECK(x.state().offer.version == initial.version && x.state().offer.choices == initial.choices);
        Game cold(sands,catalog);
        cold.facts = x.facts;
        CHECK(cold.session.restore(x.session.save()) && cold.state().offer.choices == initial.choices);
        for (auto* game : {&x,&cold}) {
            auto& facts = game->facts[0];
            facts.campaignPlayable = true;
            game->act(Operation::Pick,1,Result::Stale);
            CHECK(game->state().queue.size() == 1 && game->state().queue.front().id == token);
            CHECK(game->state().offer.choices == roster && game->state().offer.version == initial.version+1);
            CHECK(game->state().offer.rarities[1] == Rarity::Rare && !game->state().lastSequence);
            CHECK(!game->session.campaignCanReroll(facts) && !game->state().rerolls);
            facts.campaignEligible.insert("HX_A_INF_01"); // out-of-pool change
            game->step();
            CHECK(game->state().offer.version == initial.version+1 && game->state().grants.empty());
            sameSeed(game->session);
            CHECK(game->session.restore(game->session.save()));
            game->pick(roster[1]);
            game->step();
            CHECK(!game->session.campaignRound() && game->state().grants.size() == 1);
        }
        CHECK(x.session.save() == cold.session.save());
    }
    {
        Game single(fixed,catalog);
        auto& f = single.facts[0];
        f.campaignReady = 1;
        f.campaignPlayable = true;
        f.campaignEligible = {list[2]};
        single.step();
        f.campaignEligible.insert(list[0]);
        single.act(Operation::Decline,0,Result::Stale);
        CHECK(single.state().offer.choices == std::vector<Id>({list[0],list[2]}));
        CHECK(single.state().offer.version == 2 && single.state().lastSequence == 0);
        sameSeed(single.session);
        CHECK(single.session.restore(single.session.save()));
    }
    Game g(fixed,catalog);
    auto& live = g.facts[0];
    live.campaignReady = 1;
    live.campaignPlayable = true;
    live.campaignEligible = {list[0],list[1]};
    g.step();
    CHECK(g.state().offer.rarities == std::vector<Rarity>({Rarity::Rare,Rarity::Common}));
    const auto original = g.session.save();
    auto dynamic = fixed;
    dynamic.campaignFixed = false;
    CHECK(!CardSession(catalog,dynamic).restore(original));
    CHECK(!g.session.restore(CardSession(catalog,dynamic).save()));
    auto reject = [&](const std::string& key, const std::string& value) {
        auto body = original.substr(0,original.rfind('#'));
        const auto offset = body.find(key);
        CHECK(offset!=body.npos);
        body.replace(offset,key.size(),value);
        CHECK(!g.session.restore(withSaveChecksum(body)) && g.session.save()==original);
    };
    reject("1 0 HX_USR_AKU_01 0 0 HX_USR_TNK_01","0 0 HX_USR_TNK_01 1 0 HX_USR_AKU_01");
    reject("\n0 0 0 0 0 0 0 ","\n0 0 0 0 0 1 0 ");
    const auto version = g.state().offer.version;
    live.campaignEligible = {list[1],list[2]};
    g.act(Operation::Pick,0,Result::Stale);
    CHECK(g.state().offer.version>version && g.state().offer.choices==std::vector<Id>({list[1],list[2]}));
    CHECK(!g.state().lastSequence && g.state().grants.empty());
    sameSeed(g.session);
    CHECK(g.session.restore(g.session.save()));
}

void campaignSuite() {
    campaignRulesTests();
    fixedCampaignTests();
    Match m;
    m.campaign = true;
    m.sides = {0};
    m.factions = {"Allied"};
    m.subfactions = {"USA"};
    m.campaignId = "AREDDAWN.MAP:version:1:UnitedStates";
    m.testMode = true;
    m.extraTimeCards = 9;
    m.buyRounds = 4;
    m.initialRerolls = 10;
    m.campaignRounds = {
        {"HX_A_INF_01","HX_A_IFV_01","HX_A_IFV_02","HX_U_UNI_01","HX_U_UNI_02","HX_U_UNI_06","HX_U_UNI_08"},
        {"HX_A_IFV_03","HX_U_ECO_03","HX_U_ECO_04"},
        {"HX_US_ARM_01","HX_US_ARM_02","HX_A_IFV_10"}
    };
    auto cold = [](const Game& g) {
        const auto bytes = g.session.save();
        Game loaded(g.session.matchConfig(), catalog);
        loaded.facts = g.facts;
        CHECK(!bytes.empty() && loaded.session.restore(bytes) && loaded.session.save() == bytes);
        return loaded;
    };
    for (int i = 0; i < 6; ++i) {
        auto bad = m;
        if (i == 0) bad.aiMask = 1;
        if (i == 1) bad.houses = 2;
        if (i == 2) bad.campaignId.clear();
        if (i == 3) bad.campaignRounds.clear();
        if (i == 4) bad.campaignRounds[0].push_back("HX_A_INF_01");
        if (i == 5) bad.sides.clear();
        CHECK(!CardSession(catalog,bad).enabled());
    }
    Game g(m,catalog);
    auto& f = g.facts[0];
    CHECK(g.session.enabled() && g.session.campaignRound() == 1 && !g.session.testMode());
    CHECK(g.session.validateBuy(0,1,f,100000) == Result::Invalid);
    f.nodes = {true,true,true};
    f.initialBaseKilled = true;
    f.campaignReady = 5; // Rescue happened before the handover, while input was locked.
    f.campaignEligible = {"HX_A_INF_01","HX_A_IFV_01","HX_U_UNI_01","HX_A_IFV_03","HX_US_ARM_01"};
    g.step();
    CHECK(g.state().queue.empty() && !g.state().rerolls);
    auto resumed = cold(g);
    for (auto game : {&g,&resumed}) {
        auto& live = game->facts[0];
        live.campaignReady = 0;
        live.campaignPlayable = true;
        game->step();
        const auto& p = game->state();
        CHECK(p.queue.size() == 1 && p.queue.front().source == Source::Campaign && p.queue.front().id == 1);
        CHECK(p.offer.choices.size() == 3 && p.rerolls == 1 && !game->session.campaignCanReroll(live));
        CHECK(!game->has("HX_A_IFV_03") && !game->has("HX_US_ARM_01"));
    }
    CHECK(g.session.save() == resumed.session.save());
    std::vector<Intent> ai;
    g.session.appendAiCommands(g.facts, ai);
    CHECK(ai.empty() && !net::encode({0,1,Operation::Decline,1,1}));
    CHECK(g.step({{1,1,Operation::Pick,1,1}}).results[0].second == Result::NotActive);
    resumed.step();
    for (auto op : {Operation::Open,Operation::Buy,Operation::Gift,Operation::Return,
                    Operation::Activate,Operation::Test,Operation::Lock,Operation::BenchGrant,
                    Operation::Decline,Operation::Reroll}) {
        g.act(op,0,Result::Invalid);
        resumed.step();
    }
    g.command(Operation::Pick,0,{"HX_U_STR_15"},Result::Invalid);
    resumed.step();
    g.act(Operation::Pick,3,Result::Invalid);
    resumed.step();
    CHECK(g.session.save() == resumed.session.save() && g.facts[0].balance == 100000);
    const auto old = g.state().offer;
    f.campaignEligible.erase(old.choices[1]);
    f.campaignEligible.insert("HX_U_UNI_08");
    g.act(Operation::Pick,0,Result::Stale);
    CHECK(g.state().offer.version > old.version && g.state().rerolls == 1);
    CHECK(g.state().offer.choices[0] == old.choices[0] && g.state().offer.choices[1] == "HX_U_UNI_08" &&
          g.state().offer.choices[2] == old.choices[2]);
    f.campaignEligible.insert("HX_U_UNI_02");
    CHECK(g.session.campaignCanReroll(f));
    auto twin = cold(g);
    for (auto game : {&g,&twin}) {
        game->act(Operation::Reroll);
        CHECK(game->has("HX_U_UNI_02") && game->state().offer.choices.size() == 3);
        CHECK(!game->state().rerolls && !game->state().paidRerolls);
        game->facts[0].campaignEligible.insert("HX_U_UNI_06");
        game->act(Operation::Reroll,0,Result::Invalid);
        CHECK(game->facts[0].balance == 100000);
    }
    CHECK(g.session.save() == twin.session.save());
    auto round2 = cold(g);
    for (auto game : {&g,&round2}) {
        auto& live = game->facts[0];
        live.campaignReady = 2;
        const auto version = game->state().offer.version;
        game->pick("HX_U_UNI_02");
        CHECK(game->state().grants.size() == 1 && game->state().queue.empty());
        CHECK(game->session.query(0,Category::Vehicle).antiArmor != 0);
        CHECK(game->session.query(House(-1),Category::Vehicle).antiArmor == 0);
        live.campaignEligible = {"HX_A_IFV_03","HX_U_ECO_03"};
        CHECK(game->step({{0,2,Operation::Pick,1,version}}).results[0].second == Result::Duplicate);
        CHECK(game->session.campaignRound() == 2 && game->state().rerolls == 1 &&
              game->state().queue.front().id == 2 && game->state().offer.choices.size() == 2);
        live.campaignEligible.erase("HX_A_IFV_03"); // Paid factory destroyed.
        game->act(Operation::Pick,0,Result::Stale);
        CHECK(game->has("HX_U_ECO_03") && game->state().offer.choices.size() == 1);
        game->act(Operation::Decline);
        live.campaignReady = 0;
        live.campaignEligible = {"HX_US_ARM_01","HX_A_IFV_10"}; // No AERO; no prerequisite IFV card.
        game->step();
        CHECK(game->state().queue.front().id == 3 && game->state().offer.choices.size() == 1);
        game->pick("HX_US_ARM_01");
        CHECK(game->session.weapon(0,"ABRM").reloadBP == 9000 && game->session.weapon(1,"ABRM").reloadBP == 10000);
        live.campaignReady = 7;
        game->step();
        CHECK(!game->session.campaignRound() && game->state().queue.empty() && game->state().grants.size() == 2);
    }
    CHECK(g.session.save() == round2.session.save());
    cold(g);

    // Only actual slots accept clicks. The UI must never fall back to the paid
    // reroll, testing or lock paths, even with ample money in the current frame.
    {
        Game uiGame(m,catalog);
        auto& live = uiGame.facts[0];
        live.campaignPlayable = true;
        live.campaignReady = 7;
        live.campaignEligible = {"HX_A_IFV_01","HX_U_UNI_02","HX_A_IFV_10"};
        uiGame.step();
        const auto present = [&] { return ui::present(uiGame.session,catalog,0,live.balance,&live); };
        auto v = present();
        ui::Controller panel;
        panel.show(v);
        CHECK(v.campaign && v.round == 1 && !v.canRefresh && !v.rerollCost && v.previews.empty());
        CHECK(!panel.pending && !panel.submit(v,Operation::Decline) && !panel.submit(v,Operation::Reroll));
        CHECK(!panel.submit(v,Operation::Buy,1) && !panel.submit(v,Operation::Lock,0));
        panel.select(v,2);
        CHECK(!panel.submit(v,Operation::Pick));
        live.campaignEligible.insert("HX_A_INF_01");
        v = present();
        CHECK(v.canRefresh && panel.submit(v,Operation::Reroll));
        CHECK(uiGame.step({*panel.pending}).results[0].second == Result::Ok);
        panel.pending.reset();
        v = present();
        CHECK(v.cards.size() == 3 && !v.canRefresh && !panel.submit(v,Operation::Reroll));
        uiGame.pick("HX_A_IFV_01");
        live.campaignEligible = {"HX_U_ECO_03","HX_A_IFV_10"};
        uiGame.step();
        v = present();
        CHECK(v.round == 2 && v.cards.size() == 1);
        const auto layout = ui::layout({0,0,1280,720},1);
        panel.click(v,layout,layout.back.x+5,layout.back.y+5);
        CHECK(panel.pending && panel.pending->op == Operation::Decline);
        CHECK(uiGame.step({*panel.pending}).results[0].second == Result::Ok);
        panel.pending.reset();
        uiGame.step();
        v = present();
        CHECK(v.round == 3 && v.cards.size() == 1 && v.cards[0].rarity == Rarity::Rare);
        panel.select(v,0);
        CHECK(panel.submit(v,Operation::Pick));
        CHECK(uiGame.step({*panel.pending}).results[0].second == Result::Ok);
        CHECK(cold(uiGame).state().grants.back().card == "HX_A_IFV_10");
    }

    // Width, decline, explicit skip and a zero-candidate node survive cold restore.
    for (size_t width = 0; width <= 3; ++width) {
        Game x(m,catalog);
        auto& facts = x.facts[0];
        facts.campaignPlayable = true;
        facts.campaignReady = 5;
        facts.campaignSkip = 2;
        for (size_t i = 0; i < width; ++i) facts.campaignEligible.insert(m.campaignRounds[0][i]);
        x.step();
        CHECK(x.state().offer.choices.size() == width);
        auto y = cold(x);
        if (width) {
            if (width == 1) {
                y.facts[0].campaignEligible.insert("HX_A_IFV_02");
                y.act(Operation::Reroll);
                CHECK(y.state().offer.choices.size() == 2 && y.has("HX_A_IFV_02") && y.has("HX_A_INF_01"));
            }
            y.act(Operation::Pick);
        }
        CHECK(y.session.campaignRound() == 3);
        y.facts[0].campaignEligible = {"HX_US_ARM_02"};
        y.step();
        CHECK(y.has("HX_US_ARM_02"));
        y.facts[0].campaignEnded = true;
        y.step();
        CHECK(!y.session.campaignRound() && y.state().queue.empty() && !y.state().offer.version);
        cold(y);
    }

    // These are core capabilities only. The scenario adapter must still verify
    // each real target, engine effect, ownership and persistence before enabling it.
    auto limits = m;
    limits.campaignRounds[1] = {"HX_U_ECO_03","HX_U_PRO_01","HX_U_ECO_12","HX_U_ECO_01",
        "HX_A_ECO_01","HX_A_CHR_01","HX_U_ECO_04","HX_A_IFV_03","HX_U_PRO_03","HX_U_PRO_02","HX_U_UNI_09"};
    limits.campaignRounds[2] = {"HX_US_ARM_01","HX_US_ARM_02"};
    for (unsigned r = 0; r < 3; ++r) for (const auto& id : limits.campaignRounds[r]) {
        Game x(limits,catalog);
        auto& facts = x.facts[0];
        facts.campaignReady = 1u << r;
        facts.campaignSkip = (1u << r) - 1;
        facts.campaignPlayable = true;
        x.step();
        CHECK(x.state().queue.empty());
        facts.campaignEligible.insert(id);
        x.step();
        CHECK(x.state().queue.empty()); // Empty round consumed once.
        Game y(limits,catalog);
        y.facts = x.facts;
        y.step();
        CHECK(y.has(id) && y.state().offer.choices.size() == 1);
        y.pick(id);
        y.facts[0].campaignEligible.clear();
        y.step();
        CHECK(cold(y).state().grants.front().card == id);
    }
    auto blocked = m;
    blocked.campaignRounds = {{"HX_A_INF_03","HX_A_BLD_01","HX_U_STR_24","HX_U_DRF_01","HX_U_STR_15",
                               "HX_U_ECO_02","HX_A_IFV_10","HX_US_ARM_01"}};
    blocked.subfactions = {"EU"};
    Game locked(blocked,catalog);
    locked.facts[0].campaignPlayable = true;
    locked.facts[0].campaignReady = 1;
    for (const auto& id : blocked.campaignRounds[0]) locked.facts[0].campaignEligible.insert(id);
    locked.step();
    CHECK(locked.state().queue.empty() && !locked.session.campaignRound());

    // Corrupt copies with a fresh checksum: semantic rejection must be atomic.
    auto snapshot = m;
    snapshot.campaignRounds = {{"HX_A_INF_01"}};
    Game s(snapshot,catalog);
    s.facts[0].campaignReady = 1;
    s.facts[0].campaignEligible = {"HX_A_INF_01"};
    s.facts[0].campaignPlayable = true;
    s.step();
    const auto good = s.session.save();
    CHECK(!CardSession(catalog,{}).restore(good));
    CHECK(!s.session.restore(CardSession(catalog,{}).save()));
    for (int change = 0; change < 3; ++change) {
        auto other = snapshot;
        if (change == 0) other.campaignId += ":other";
        if (change == 1) other.subfactions = {"EU"};
        if (change == 2) other.campaignRounds[0].push_back("HX_A_IFV_01");
        CHECK(!CardSession(catalog,other).restore(good));
    }
    auto reject = [&](const std::string& original, const std::string& needle, const std::string& replacement) {
        auto body = original.substr(0,original.rfind('#'));
        const auto start = body.find(needle);
        CHECK(start != std::string::npos);
        body.replace(start,needle.size(),replacement);
        CHECK(!s.session.restore(withSaveChecksum(body)) && s.session.save() == original);
    };
    reject(good,"HX_A_INF_01","B01-C");
    reject(good,"HX_A_INF_01","HX_U_UNI_01");
    reject(good,"1 1 0 0 HX_A_INF_01","1 1 0 1 HX_A_INF_01");
    reject(good,"1 1 0 0 HX_A_INF_01","1 2 0 0 HX_A_INF_01 0 0 HX_A_INF_01");
    reject(good,"\n0 0 0 0 0 1 0 ","\n0 0 0 0 0 1 1 ");
    const auto token = "1 " + std::to_string(unsigned(Source::Campaign)) + " 0 0\n";
    reject(good,token,"1 0 0 0\n");
    reject(good,"-1 -1 -1 1\n" + token,"-1 -1 -1 2\n" + token + token);
    s.pick("HX_A_INF_01");
    reject(s.session.save(),"HX_A_INF_01","HX_A_IFV_01");
}

void saveSuite() {
    campaignSuite();
    auto cat=subset({"HX_U_ECO_04","HX_U_STR_01"});
    Game a({},cat),b({},cat);
    initPick(a,"HX_U_ECO_04");
    buyTier(a,3);
    a.open();
    a.pick("HX_U_STR_01");
    a.until(TimeBeatFrames[1]);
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
        game->until(10810);
    }
    CHECK(a.session.save()==b.session.save() && a.facts[0].balance==b.facts[0].balance);
    CHECK(b.session.query(0,Category::Vehicle).price(1000)==1105);
    CHECK(b.session.query(0,Category::Vehicle).priceBP==11050);
    // 通用卡扩展状态往返：直觉、补给箱计时、海克斯大师授予
    auto ext=subset({"HX_U_ECO_02","HX_U_ECO_11","HX_U_DRF_01","HX_U_UNI_06","HX_U_STR_15"});
    Game x({},ext),y({},ext);
    initPick(x,"HX_U_ECO_02");
    reliefToken(x);
    x.open();
    x.pick("HX_U_ECO_11");
    x.until(x.state().crateNext+1);
    x.until(TimeBeatFrames[1]);
    x.open();
    x.pick("HX_U_DRF_01");
    buyTier(x,3);
    x.open();
    x.pick("HX_U_STR_15");
    const auto extSnap=x.session.save();
    y.facts=x.facts;
    CHECK(y.session.restore(extSnap) && y.session.save()==extSnap);
    CHECK(y.state().intuitionGranted==5 && y.state().crateNext==x.state().crateNext && y.state().grants.size()==5);
    x.until(x.session.frame()+300);
    y.until(y.session.frame()+300);
    CHECK(x.session.save()==y.session.save() && x.facts[0].balance==y.facts[0].balance);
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
    world.facts.balance=13000; world.facts.nodes[0]=true;
    FrameDriver driver(CardSession(catalog,{}));
    const auto before=driver.current().save();
    Intent buy{0,1,Operation::Buy,0,0,1};
    CHECK(driver.advance(1,world)==Advance::Gap);
    CHECK(driver.advance(0,world,{buy})==Advance::Rejected);
    CHECK(driver.current().save()==before && world.facts.balance==13000);
    world.accept=true;
    CHECK(driver.advance(0,world,{buy})==Advance::Applied);
    CHECK(driver.advance(0,world,{buy})==Advance::Duplicate);
    CHECK(world.calls==2 && world.facts.balance==5500);
    Game direct({},catalog);
    direct.facts[0].nodes[0]=true;
    direct.step({buy});
    CHECK(direct.session.save()==driver.current().save());
}
void replay() {
    for(bool online:{false,true}) {
        auto defs=catalog;
        defs.restrictTo([&](const Card& c){return online ? net::enabled(c.effect) : runtime::available(c.effect,true,0);});
        Match m; m.houses=2; m.sides={0,3}; m.factions={"Allied","Foehn"}; m.subfactions={"USA",""};
        std::stringstream trace;
        recording::header(trace,online,true,0,m,defs);
        Game g(m,defs);
        g.facts[0].nodes[0]=true;
        auto frame=[&](std::vector<Intent> commands) {
            auto n=g.session.frame()+1;
            for(const auto& c:commands)
                trace<<"C "<<n<<" 1 0 "<<c.sequence<<" "<<int(c.op)<<" "<<c.argument<<" "<<c.token<<" "<<c.version<<" -1 -1 0 "<<c.targetHouse<<"\n";
            trace<<"F "<<n<<" 2";
            for(auto& f:g.facts) {
                trace<<" 1 -1 "<<f.balance<<" "<<f.nodes[0]<<" 0";
                if(n==1 && &f==&g.facts[0]) {
                    f.losses.push_back({false,600,500,3,4,false,false,false,false,"TANY",false,true});
                    trace<<" 1 0 600 500 3 4 0 0 0 0 TANY 0 1";
                } else trace<<" 0";
                trace<<" 0 0 0 0 0 0 0 0";
            }
            g.step(commands);
            trace<<"\nD "<<std::hex<<stateDigest(g.session.save())<<std::dec<<" "<<n<<"\n";
        };
        frame({});
        frame({{0,1,Operation::Open,g.state().queue.front().id}});
        unsigned pickSlot=0;
        {
            auto pv=ui::present(g.session,defs,0,100000,&g.facts[0]);
            for(size_t k=0;k<pv.targets.size() && k<g.state().offer.choices.size();++k)
                if(!pv.targets[k].limit) { pickSlot=unsigned(k); break; }
        }
        frame({{0,2,Operation::Pick,g.state().queue.front().id,g.state().offer.version,pickSlot}});
        frame({{0,3,Operation::Buy,0,0,1}});
        frame({{0,4,Operation::Reroll,g.state().queue.front().id,g.state().offer.version,0}});
        replayRecording(trace);
    }
    int elevated=0;
    for (Key seed=1;seed<=100;++seed) {
        Match m;
        m.seed=seed;
        m.houses=2;
        Game a(m,catalog),b(m,catalog);
        a.facts[0].nodes=b.facts[0].nodes={true,true,true};
        a.facts[1].nodes=b.facts[1].nodes={true,true,true};
        std::vector<Intent> first{{0,1,Operation::Buy,0,0,1},{1,1,Operation::Buy,0,0,1}};
        auto purchase=a.step(first);
        CHECK(purchase.cashDelta[0]==-7500 && purchase.cashDelta[1]==-7500);
        std::reverse(first.begin(),first.end());
        b.step(first);
        for(int f=1;f<900;++f) { a.step(); b.step(); }
        Intent second{0,2,Operation::Buy,0,0,2};
        auto upgrade=a.step({second});
        CHECK(upgrade.cashDelta[0]==-12500);
        b.step({second});
        bool sawMixed=false;
        for (int i=0;i<3;++i) {
            for (auto g:{&a,&b}) {
                g->open();
                for(size_t k=0;k<g->state().offer.rarities.size();++k)
                    if(g->state().offer.rarities[k]!=g->state().queue.front().rarity) sawMixed=true;
                if(i==0) g->act(Operation::Reroll);
                unsigned idx=0;
                for(unsigned k=0;k<g->state().offer.choices.size();++k) {
                    const auto& cid=g->state().offer.choices[k];
                    if(!catalog.all().count(cid) || (catalog.at(cid).effect!=Effect::ChosenOne && effectSpec(catalog.at(cid).effect).target==TargetMode::None)) { idx=k; break; }
                }
                const auto& id=g->state().offer.choices[idx];
                auto targets=catalog.all().count(id)?g->session.choicesFor(0,id,&g->facts[0]):std::vector<Id>{};
                if(targets.size()>1) targets.resize(1);
                g->command(Operation::Pick,idx,targets);
            }
            CHECK(a.session.save()==b.session.save());
            CHECK(a.facts[0].balance==b.facts[0].balance);
        }
        if (sawMixed) ++elevated;
    }
    CHECK(elevated>50);
}

size_t countTokens(const HouseState& s, Source src) {
    size_t n=0;
    for(const auto& t:s.queue) if(t.source==src) ++n;
    return n;
}
std::string withSaveChecksum(const std::string& body) {
    std::uint32_t h=2166136261u;
    for(unsigned char c:body) h=(h^c)*16777619u;
    return body+"#"+std::to_string(h);
}
void matchParamsSuite() {
    // A. spawn.ini [Settings] pure parser (defaults, sections, clamp, invalid)
    {
        auto parseText=[](const std::string& txt){ std::istringstream in(txt); return parseMatchParamsFromSpawn(in); };
        auto d=parseText("");
        CHECK(!d.allowPause);
        CHECK(parseText("[Settings]\nHexAllowPause=1\n").allowPause);
        CHECK(!parseText("[Other]\nHexAllowPause=1\n[Settings]\nHexAllowPause=maybe\n").allowPause);
        CHECK(!parseText("[Settings]\nHexAllowPause=0\n").allowPause);
        CHECK(d.extraTimeCards==0 && d.buyRounds==1 && d.initialRerolls==2 && !d.testMode);
        d=parseText("[Other1]\nHexBuyRounds=4\nHexTestMode=1\n[Settings]\nHexExtraTimeCards=5\nHexBuyRounds=3\nHexRerollCount=7\nHexTestMode=YES\n");
        CHECK(d.extraTimeCards==5 && d.buyRounds==3 && d.initialRerolls==7 && d.testMode);
        d=parseText("[Settings]\nHexExtraTimeCards=99\nHexBuyRounds=-2\nHexRerollCount=11\nHexTestMode=false ; off\n");
        CHECK(d.extraTimeCards==9 && d.buyRounds==0 && d.initialRerolls==10 && !d.testMode);
        d=parseText("[Settings]\nHexExtraTimeCards=-1\nHexBuyRounds=99\nHexRerollCount=-3\nHexTestMode=maybe\n");
        CHECK(d.extraTimeCards==0 && d.buyRounds==4 && d.initialRerolls==0 && !d.testMode);
        d=parseText("[settings]\nhexbuyrounds = 2xyz\nHexTestMode=0\n");
        CHECK(d.buyRounds==1 && !d.testMode);
    }

    // B. P1 Extra time cards 0..9: schedule, cycle rarity, cap, noBases position, symmetry
    {
        Match m0; Game g0(m0);
        g0.until(75*60*TicksPerSecond+900);
        CHECK(g0.state().extraTimeIssued==0 && countTokens(g0.state(),Source::ExtraTime)==0);

        Match m; m.extraTimeCards=9; Game g(m);
        g.until(TimeBeatFrames[5]);
        CHECK(g.state().extraTimeIssued==0 && countTokens(g.state(),Source::ExtraTime)==0);
        g.until(TimeBeatFrames[5]+ExtraTimeIntervalFrames-1);
        CHECK(g.state().extraTimeIssued==0);
        g.until(TimeBeatFrames[5]+ExtraTimeIntervalFrames);
        CHECK(g.state().extraTimeIssued==1 && countTokens(g.state(),Source::ExtraTime)==1);

        const Frame due[] = {36000,40500,45000,49500,54000,58500,63000,67500};
        for(int k=0;k<8;++k) {
            g.until(due[k]);
            std::vector<Rarity> got;
            for(const auto& t:g.state().queue) if(t.source==Source::ExtraTime) got.push_back(t.rarity);
            CHECK(got.size()==size_t(k+2));
            bool ok=true;
            for(size_t i=0;i<got.size();++i) {
                const unsigned j=unsigned(i+1);
                const Rarity expected=(j%3==1)?Rarity::Common:((j%3==2)?Rarity::Rare:Rarity::Prismatic);
                if(got[i]!=expected) ok=false;
            }
            CHECK(ok && g.state().extraTimeIssued==unsigned(k+2));
        }
        g.until(67500+9000);
        CHECK(g.state().extraTimeIssued==9 && countTokens(g.state(),Source::ExtraTime)==9);

        Match mnb; mnb.extraTimeCards=3; mnb.noBases=true;
        Game gn(mnb); gn.facts[0].nodes={true,true,true};
        gn.until(40500);
        CHECK(gn.state().extraTimeIssued==3 && countTokens(gn.state(),Source::ExtraTime)==3);
        CHECK(!(gn.state().used & (1u<<unsigned(Source::N1))));

        // Open some queued extra cards, ensure counter is not derived from queue length
        Game go(m); go.until(45000); go.open(); go.act(Operation::Pick);
        const unsigned issuedBefore=go.state().extraTimeIssued;
        go.until(54000);
        CHECK(go.state().extraTimeIssued==issuedBefore+2);

        // Two sessions with same params stay byte-identical
        Match ms; ms.extraTimeCards=7; Game ga(ms),gb(ms);
        ga.until(58500); gb.until(58500);
        CHECK(ga.session.save()==gb.session.save());
    }

    // C. P3 initial rerolls 0..10 and stacking with Intuition (+5) and Test (+60); lock free at 0 rerolls
    {
        Match m; m.initialRerolls=0; Game g(m);
        g.step(); g.open();
        const auto before=g.state().offer.choices;
        g.facts[0].balance=2999;
        g.act(Operation::Reroll,0,Result::NoFunds); // 0 免费且资金不足 3000 时不可重抽
        CHECK(g.state().offer.choices==before && g.state().rerolls==0 && g.facts[0].balance==2999);
        g.act(Operation::Lock,0);
        CHECK(g.state().offer.locked[0] && g.state().rerolls==0); // 0 重抽仍可锁定

        Match m10; m10.initialRerolls=10; Game g10(m10);
        g10.step(); g10.open();
        CHECK(g10.state().rerolls==10);
        for(int i=0;i<10;++i) g10.act(Operation::Reroll);
        CHECK(g10.state().rerolls==0 && g10.facts[0].balance==100000); // 前 10 次全部走免费不扣钱
        g10.facts[0].balance=0;
        g10.act(Operation::Reroll,0,Result::NoFunds);

        Match mi; mi.initialRerolls=0;
        Game gint(mi,subset({"HX_U_DRF_01","HX_U_ECO_04","HX_U_UNI_06"}));
        initPick(gint,"HX_U_DRF_01");
        CHECK(gint.state().intuitionGranted==5 && gint.state().rerolls==5);

        Match mt; mt.initialRerolls=10; mt.testMode=true; Game gt(mt);
        gt.step(); gt.act(Operation::Test);
        CHECK(gt.state().rerolls==70);
        auto snap=gt.session.save();
        Game rt(mt);
        CHECK(rt.session.restore(snap) && rt.session.save()==snap && rt.state().rerolls==70);
    }

    // D. P2 buy rounds 0..4 (Q2=A)
    {
        Match m0; m0.buyRounds=0; Game g0(m0);
        g0.act(Operation::Buy,1,Result::Invalid);
        g0.act(Operation::Buy,2,Result::Invalid);
        g0.act(Operation::Buy,3,Result::Invalid);
        CHECK(g0.state().queue.size()==1 && g0.state().buyAfter==0 && g0.facts[0].balance==100000);
        auto v0=ui::present(g0.session,catalog,0,g0.facts[0].balance,&g0.facts[0]);
        CHECK(v0.disabled[0]=="不可购买" && v0.disabled[1]=="不可购买" && v0.disabled[2]=="不可购买" && v0.buyReadyHint.empty());

        Match m1; m1.buyRounds=1; Game g1(m1);
        g1.act(Operation::Buy,1); g1.until(g1.state().buyAfter); g1.act(Operation::Buy,2);
        g1.until(g1.state().buyAfter); g1.act(Operation::Buy,3);
        g1.until(g1.state().buyAfter); g1.act(Operation::Buy,1,Result::Used);

        Match m; m.buyRounds=2; Game g(m);
        g.facts[0].nodes={true,true,true}; g.facts[0].balance=1000000;
        auto nowBuy=[&](unsigned t,Result exp){
            const auto& p=g.state();
            auto out=g.step({{0,p.lastSequence+1,Operation::Buy,0,0,t}});
            CHECK(out.results.at(0).second==exp);
        };
        auto cdBuy=[&](unsigned t,Result exp){
            if(g.session.frame()<g.state().buyAfter) g.until(g.state().buyAfter);
            nowBuy(t,exp);
        };
        // Sequence & repeat checks
        nowBuy(2,Result::Sequence);
        cdBuy(1,Result::Ok);
        nowBuy(1,Result::Used);
        nowBuy(3,Result::Sequence);
        cdBuy(2,Result::Ok);
        auto mid=ui::present(g.session,catalog,0,g.facts[0].balance,&g.facts[0]);
        CHECK(mid.disabled[0]=="已购" && mid.disabled[1]=="已购" && mid.disabled[2]=="60 秒");
        g.until(g.state().buyAfter);
        auto midReady=ui::present(g.session,catalog,0,g.facts[0].balance,&g.facts[0]);
        CHECK(midReady.buyReadyHint=="第 1/2 轮" && midReady.disabled[2].empty());
        cdBuy(3,Result::Ok); // completes round 1
        CHECK(g.state().buyCompletedRounds==1 && g.state().buyRoundProgress==0 && g.state().buyTotalIssued==3);
        nowBuy(1,Result::Cooldown); // cooldown shared across rounds (Q2 A)
        cdBuy(1,Result::Ok); cdBuy(2,Result::Ok); cdBuy(3,Result::Ok); // round 2 complete
        CHECK(g.state().buyCompletedRounds==2 && g.state().buyRoundProgress==0 && g.state().buyTotalIssued==6);
        nowBuy(1,Result::Used);
        auto end=ui::present(g.session,catalog,0,g.facts[0].balance,&g.facts[0]);
        CHECK(end.disabled[0]=="已购满" && end.disabled[1]=="已购满" && end.disabled[2]=="已购满");
        CHECK(countTokens(g.state(),Source::BuyRepeat)==6);

        // Tech & funds checks
        Match m2; m2.buyRounds=2; Game gt(m2);
        gt.facts[0].nodes={true,true,false};
        gt.until(0); gt.step({{0,gt.state().lastSequence+1,Operation::Buy,0,0,1}});
        gt.facts[0].balance=0;
        gt.until(gt.state().buyAfter);
        auto nof=gt.step({{0,gt.state().lastSequence+1,Operation::Buy,0,0,2}});
        CHECK(nof.results.at(0).second==Result::NoFunds);
        gt.facts[0].balance=100000; gt.facts[0].nodes[1]=false;
        gt.until(gt.state().buyAfter+1);
        // buy round progress still 1, next must be tier 2; clear node 1
        auto nom=gt.step({{0,gt.state().lastSequence+1,Operation::Buy,0,0,2}});
        CHECK(nom.results.at(0).second==Result::MissingTech);

        // 4 rounds full capacity -> 12 tokens, SaveCodec round-trip with BuyRepeat in queue
        Match m4; m4.buyRounds=4; Game g4(m4); g4.facts[0].nodes={true,true,true}; g4.facts[0].balance=1000000;
        for(int r=0;r<4;++r) for(unsigned t=1;t<=3;++t) {
            if(g4.session.frame()<g4.state().buyAfter) g4.until(g4.state().buyAfter);
            const auto& p=g4.state();
            auto out=g4.step({{0,p.lastSequence+1,Operation::Buy,0,0,t}});
            CHECK(out.results.at(0).second==Result::Ok);
        }
        CHECK(g4.state().buyTotalIssued==12 && countTokens(g4.state(),Source::BuyRepeat)==12);
        Game r4(m4);
        CHECK(r4.session.restore(g4.session.save()) && r4.session.save()==g4.session.save());

        // buyRounds default struct field check
        CHECK(Match{}.buyRounds==1 && Match{}.extraTimeCards==0 && Match{}.initialRerolls==2 && !Match{}.testMode);
    }

    // E. P4 test mode default off, explicit on (Q3 B)
    {
        Game def;
        def.step();
        const auto q=def.state().queue.size();
        def.act(Operation::Test,0,Result::Invalid);
        CHECK(def.state().queue.size()==q && !(def.state().used&TestUsed) && def.state().rerolls==2);
        def.act(Operation::Test,0,Result::Invalid);
        Match m; m.testMode=true; Game on(m);
        on.step(); on.act(Operation::Test);
        CHECK(on.state().queue.size()==31 && on.state().rerolls==62);
    }

    // F. Network protocol 10 and signature binding of all 4 params
    {
        CHECK(net::protocol==10);
        Match m; m.houses=2;
        const Key base=net::signature(m,12345,"S|");
        { Match x=m; x.extraTimeCards=1; CHECK(net::signature(x,12345,"S|")!=base); }
        { Match x=m; x.buyRounds=2; CHECK(net::signature(x,12345,"S|")!=base); }
        { Match x=m; x.initialRerolls=3; CHECK(net::signature(x,12345,"S|")!=base); }
        { Match x=m; x.testMode=true; CHECK(net::signature(x,12345,"S|")!=base); }

        Game g;
        net::Sync good; good.humans=3; good.received=1; good.expected=base;
        CHECK(good.accept(1,good.greeting(),g.state()) && good.ready() && !good.mismatch);

        net::Sync oldProto; oldProto.humans=3; oldProto.received=1; oldProto.expected=base;
        auto pkt=oldProto.greeting(); pkt.sequence=8;
        CHECK(!oldProto.accept(1,pkt,g.state()) && oldProto.mismatch);

        net::Sync badTok; badTok.humans=3; badTok.received=1; badTok.expected=base;
        auto pkt2=badTok.greeting(); pkt2.token^=1u;
        CHECK(!badTok.accept(1,pkt2,g.state()) && badTok.mismatch);
    }

    // Synchronized pause: competing requests, a delayed duplicate, different
    // resume issuer, and scheduler advancement without a world-frame tick.
    {
        Game game;
        Match m; m.houses=3; m.aiMask=4;
        net::Sync sync; sync.humans=3; sync.received=1;
        sync.expected=net::signature(m,12345,"A|B|AI",true);
        auto previous=sync; previous.expected=net::signature(m,12345,"A|B|AI",true,9);
        CHECK(!previous.accept(1,sync.greeting(),game.state()) && previous.mismatch);
        auto old=sync; old.expected=net::signature(m,12345,"A|B|AI");
        CHECK(!old.accept(1,sync.greeting(),game.state()) && old.mismatch);
        net::MatchPause pause; pause.enabled=true;
        const auto first=pause.request(sync);
        CHECK(!pause.accept(sync,0,true,first));
        CHECK(sync.accept(1,sync.greeting(),game.state()) && sync.ready());
        CHECK(!sync.accept(1,first,game.state()) && sync.inbox.empty());
        CHECK(!pause.accept(sync,2,true,first) && !pause.accept(sync,8,true,first));
        CHECK(!pause.accept(sync,1,false,first));
        pause.enabled=false;
        CHECK(!pause.accept(sync,0,true,first));
        pause.enabled=true;
        auto invalid=first; invalid.token=2;
        CHECK(!pause.accept(sync,1,true,invalid));
        invalid=first; invalid.version^=1;
        CHECK(!pause.accept(sync,1,true,invalid));
        invalid=first; invalid.code=net::hello;
        CHECK(!pause.accept(sync,1,true,invalid));

        // Planned orders in flight survive pause and are replayed exactly once.
        std::vector<int> pending{1,2,3,4},delivered;
        auto dispatch=[&](int id){delivered.push_back(id);};
        net::resumePlans(pending,[](int id){return id==2 || id==4;},dispatch);
        CHECK((delivered==std::vector<int>{1,3}) && (pending==std::vector<int>{2,4}));
        net::resumePlans(pending,[](int){return true;},dispatch);
        CHECK(delivered.size()==2 && pending.size()==2);
        net::resumePlans(pending,[](int){return false;},dispatch);
        net::resumePlans(pending,[](int){return false;},dispatch);
        CHECK((delivered==std::vector<int>{1,3,2,4}) && pending.empty());
        struct Peer { net::MatchPause state; net::PauseClock clock; int world=110; };
        Peer peers[2];
        for(auto& p:peers) p.state=pause;
        int wire=110;
        for(int round=0;round<100;++round) {
            const int frozenTicks=round==0?54000:15;
            const int initial=peers[0].world;
            for(int tick=0;tick<=frozenTicks;++tick,++wire) {
                const auto packet=peers[0].state.request(sync);
                for(auto& p:peers) {
                    CHECK(p.clock.beginTick(p.state.paused)==(tick!=0));
                    CHECK(p.clock.networkFrame(p.world)==wire);
                    using Flush=net::PauseClock::PlanFlush;
                    CHECK(p.clock.planFlush()==(tick ? Flush::Hold : round ? Flush::Wire : Flush::Native));
                    if(!tick || tick==frozenTicks) {
                        const House issuer=tick?0:1;
                        CHECK(p.state.accept(sync,issuer,true,packet));
                        CHECK(!p.state.accept(sync,1-issuer,true,packet));
                        CHECK(p.state.actor==issuer && p.state.paused==(!tick));
                    }
                    CHECK(!p.state.accept(sync,1,true,first));
                    if(!p.clock.finishTick()) ++p.world;
                    CHECK(p.world==initial+1 && p.clock.networkFrame(p.world)==wire+1);
                }
            }
        }
        CHECK(peers[0].state.generation==201 && peers[1].world==210);
    }
    // G. SaveCodec HX5 params & counters round-trip, restore independence from caller Match, invariant guard
    {
        Match m; m.extraTimeCards=4; m.buyRounds=3; m.initialRerolls=6; m.testMode=true;
        Game g(m); g.facts[0].nodes={true,true,true};
        g.until(36000); // 2 ExtraTime tokens (Common, Rare) queued
        const auto& p=g.state();
        g.step({{0,p.lastSequence+1,Operation::Buy,0,0,1}}); // 1 BuyRepeat queued -> buyTotalIssued=1, progress=1
        const auto snap=g.session.save();
        CHECK(snap.find("HX5 ")==0);
        Match other=m; other.extraTimeCards=1; other.buyRounds=4; other.initialRerolls=1; other.testMode=false;
        Game r(other);
        CHECK(r.session.restore(snap) && r.session.save()==snap);
        CHECK(r.session.matchConfig().extraTimeCards==4 && r.session.matchConfig().buyRounds==3 &&
              r.session.matchConfig().initialRerolls==6 && r.session.matchConfig().testMode);
        CHECK(r.state().buyTotalIssued==1 && r.state().extraTimeIssued==2);

        // Tamper buyTotalIssued (token index 10 in player line, after paidRerolls) and recompute checksum -> restore must reject
        std::string body = snap.substr(0, snap.rfind('#'));
        std::istringstream in(body);
        std::string header, line;
        std::getline(in, header);
        std::getline(in, line);
        std::istringstream pl(line);
        std::vector<std::string> tok; std::string t;
        while (pl >> t) tok.push_back(t);
        CHECK(tok.size() > 11);
        tok[10] = "9"; // breaks buyTotalIssued == 3*buyCompletedRounds + buyRoundProgress
        std::ostringstream clean;
        clean << header << '\n';
        for (size_t i = 0; i < tok.size(); ++i) { if (i) clean << ' '; clean << tok[i]; }
        clean << '\n';
        std::string restLine;
        while (std::getline(in, restLine)) clean << restLine << '\n';
        Game bad(m);
        CHECK(!bad.session.restore(withSaveChecksum(clean.str())));
    }

    // H. Recording HXF18 / HXF19 round-trip with non-default params (Test, initial rerolls, buy rounds)
    {
        for(bool online:{false,true}) {
            auto defs=catalog;
            defs.restrictTo([&](const Card& c){return online ? net::enabled(c.effect) : runtime::available(c.effect,true,0);});
            Match m; m.houses=2; m.sides={0,3}; m.factions={"Allied","Foehn"}; m.subfactions={"USA",""};
            m.extraTimeCards=2; m.buyRounds=2; m.initialRerolls=0; m.testMode=true;
            std::stringstream trace;
            recording::header(trace,online,true,0,m,defs);
            std::string headerLine;
            { std::stringstream copy(trace.str()); std::getline(copy,headerLine); CHECK(headerLine.find(online?"HXF19 ":"HXF18 ")==0); }
            Game g(m,defs);
            g.facts[0].nodes[0]=true;
            auto frame=[&](std::vector<Intent> commands) {
                auto n=g.session.frame()+1;
                for(const auto& c:commands)
                    trace<<"C "<<n<<" 1 0 "<<c.sequence<<" "<<int(c.op)<<" "<<c.argument<<" "<<c.token<<" "<<c.version<<" -1 -1 0 "<<c.targetHouse<<"\n";
                trace<<"F "<<n<<" 2";
                for(auto& f:g.facts) {
                    int nodes=(f.nodes[0]?1:0)|(f.nodes[1]?2:0)|(f.nodes[2]?4:0);
                    trace<<" 1 -1 "<<f.balance<<" "<<nodes<<" 0"; // active team balance nodes initialBaseKilled
                    trace<<" 0"; // lossCount=0
                    trace<<" 0 0 0 0 0 0 0 0"; // kills,income/unload,t4/mirror,copy,fielded/buildable
                }
                g.step(commands);
                trace<<"\nD "<<std::hex<<stateDigest(g.session.save())<<std::dec<<" "<<n<<"\n";
            };
            frame({}); // frame 0: Initial token
            frame({{0,1,Operation::Test,0,0,0}}); // frame 1: Test allowed by recorded testMode=true
            frame({{0,2,Operation::Open,g.state().queue.front().id, g.state().offer.version}}); // Open uses token/version
            frame({{0,3,Operation::Reroll,g.state().queue.front().id,g.state().offer.version,0}}); // uses Test-granted reroll
            frame({{0,4,Operation::Buy,0,0,1}}); // buyRounds=2 -> BuyRepeat token
            frame({}); frame({});
            std::stringstream input(trace.str());
            replayRecording(input);
        }
    }
}
} // namespace

int main(int argc,char** argv) {
    try {
        if (argc < 3) throw std::runtime_error("usage: hex_tests all|suite HEXCore.ini [recording.facts] | replayfacts CONFIG.ini RECORDING.facts");
        if (std::string(argv[1]) == "replayfacts") {
            if (argc != 4) throw std::runtime_error("usage: hex_tests replayfacts CONFIG.ini RECORDING.facts");
            std::ifstream f(argv[2], std::ios::binary);
            std::ostringstream buf;
            buf << f.rdbuf();
            rawConfig = buf.str();
            { std::istringstream in(rawConfig); catalog = hex::Catalog::parse(in); }
            replayPath = argv[3];
            replayRecording();
            std::cout << "PASS replayfacts\n";
            return 0;
        }
        if (argc!=3 && argc!=4) throw std::runtime_error("usage: hex_tests all|suite HEXCore.ini [recording.facts]");
        if (argc==4) replayPath=argv[3];
        std::ifstream f(argv[2], std::ios::binary);
        std::ostringstream buf;
        buf << f.rdbuf();
        rawConfig = buf.str();
        { std::istringstream in(rawConfig); catalog = hex::Catalog::parse(in); }
        int ran=0;
        for (const auto& suite:std::map<std::string,void(*)()>{
            {"foehn",foehnSuite},{"soviet",sovietSuite},{"network",networkDraft},{"catalog",catalogSuite},{"timeline",timeline},{"draft",draft},
            {"effects",effects},{"general",general},{"draftops",draftOps},{"universal",universalRuntime},{"standalone",standaloneSuite},{"capabilities",capabilitiesSuite},{"worldfacts",worldFacts},{"display",displaySuite},{"runtime",runtimeSuite},{"panel",panelSuite},
            {"save",saveSuite},{"replay",replay},{"integration",integration},{"matchparams",matchParamsSuite}}) {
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
