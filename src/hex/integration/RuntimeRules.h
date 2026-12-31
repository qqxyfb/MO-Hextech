#pragma once
#include "hex/core/CardSession.h"
#include <algorithm>
#include <climits>
#include <string_view>
#include <vector>
#include <utility>

namespace hex::runtime {
template<class Point> Point cloudOrigin(Point impact,int lift) {
    impact.Z+=lift;
    return impact;
}
template<class Hit> void removeNativeHit(std::vector<Hit>& fringe,Key id) {
    fringe.erase(std::remove_if(fringe.begin(),fringe.end(),[id](const Hit& hit){return hit.id==id;}),fringe.end());
}
inline bool inDisk(int x,int y,int radius) {
    return std::int64_t(x)*x+std::int64_t(y)*y<=std::int64_t(radius)*radius;
}
inline std::vector<std::pair<int,int>> diskOffsets(int radius) {
    std::vector<std::pair<int,int>> result;
    for(int x=-radius;x<=radius;++x) for(int y=-radius;y<=radius;++y)
        if(inDisk(x,y,radius)) result.emplace_back(x,y);
    return result;
}
inline bool fireVisible(Frame now,Frame start,Frame end) { return start<=now && now<end; }
inline bool keepZone(bool fire,Frame now,Frame next,Frame end) {
    return fire ? now<end : next<end;
}
struct Flash {
    Key target;
    int x,y,z;
    Frame start,end;
    const char* animation; // static animation IDs only
};
struct CombatFeedback {
    std::vector<Flash> flashes;
    Frame lastPrune=-1;
    void prune(Frame now) {
        if(now==lastPrune) return;
        lastPrune=now;
        flashes.erase(std::remove_if(flashes.begin(),flashes.end(),[now](const Flash& f){return f.end<=now;}),flashes.end());
    }
    void add(Flash f) {
        prune(f.start);
        for(auto i=flashes.rbegin();i!=flashes.rend() && i->start==f.start;++i) {
            if(i->target==f.target && std::string_view(i->animation)==f.animation &&
               (f.target || (i->x==f.x && i->y==f.y && i->z==f.z))) {
                i->end=std::max(i->end,f.end);
                return;
            }
        }
        if(flashes.size()>=256) flashes.erase(flashes.begin());
        flashes.push_back(f);
    }
};
struct ImpactSounds {
    struct Cue {Frame frame; Key target; int x,y;};
    std::vector<Cue> recent;
    bool allow(Frame now,Key target,int x,int y) {
        recent.erase(std::remove_if(recent.begin(),recent.end(),[now](const Cue& c){return now-c.frame>=5;}),recent.end());
        if(recent.size()>=4) return false;
        for(const auto& c:recent) if(c.target==target || inDisk(x-c.x,y-c.y,4)) return false;
        recent.push_back({now,target,x,y});
        return true;
    }
};
inline bool sufferedLoss(int before,int after) { return before>after; }
// SpySatActive belongs to the engine. An unpowered or absent satellite must
// never cause repeated satellite acquisition and loss notifications.
struct RadarWatch {
    Frame first=-1,next=0;
    bool firstReveal(Frame now) {
        if(first>=0) return false;
        first=now; next=now+1; return true;
    }
    bool probeDue(Frame now) {
        if(first<0 || now<next) return false;
        next=now+TicksPerSecond;
        return true;
    }
};
// Native orders retain 54 progress and payment steps. A fast simulation
// frame pays the extra steps, then leaves the last one to the factory.
inline int orderFrames(int rate,int bp) {
    return std::max(1,int((std::int64_t(rate)*54*bp+5000)/10000));
}
inline int prepaidEnd(int rate,int stage,int bp) {
    if(rate<=0 || stage<0 || stage>=54 || bp>=10000 || bp<=0) return stage;
    const int frames=orderFrames(rate,bp);
    if(frames>=54) return stage;
    const int group=stage*frames/54;
    return ((group+1)*54+frames-1)/frames-1;
}
template<class Cost,class Pay>
inline int prepay(int stage,int end,int& balance,Cost cost,Pay pay) {
    while(stage<end && stage<53 && balance>=0) {
        const int due=cost(stage,balance);
        if(due<0 || due>balance || (due && !pay(due))) break;
        balance-=due;
        ++stage;
    }
    return stage;
}
// Round cumulative time instead of truncating the discount on every step.
// The native timer continues to provide the current power-dependent rate.
// Fixed-length 54-step budgets distribute cumulative rounding exactly.
inline int fixedStepBudget(int totalFrames,int stage) {
    if(totalFrames<=0 || stage<0 || stage>=54) return 0;
    return int(std::int64_t(totalFrames)*(stage+1)/54 - std::int64_t(totalFrames)*stage/54);
}
// CDTimerClass::GetTimeLeft() subtracts (CurrentFrame - StartTime) from TimeLeft,
// so TimeLeft is the full interval length of the current step. Writing the full
// step budget keeps the deadline at StartTime + budget and totals totalFrames.
inline int fixedStepTimer(int totalFrames,int stage) {
    return std::max(1,fixedStepBudget(totalFrames,stage));
}
inline int multiFactorySpeedBP(int factories,int multipleBP,bool enabled) {
    int bp=10000;
    if(enabled && multipleBP>0 && multipleBP<10000)
        for(int n=1;n<factories && bp>1;++n) bp=std::max(1,int(std::int64_t(bp)*multipleBP/10000));
    return bp;
}
inline int scaledFixedBudget(int baseFrames,int factorBP) {
    if(baseFrames<=0) return 0;
    return std::max(1,int((std::int64_t(baseFrames)*std::max(1,factorBP)+5000)/10000));
}
inline int stageDuration(int rate,int stage,int bp) {
    if(rate<=1 || stage<0 || stage>=54 || bp<=0 || bp==10000) return rate;
    auto elapsed=[&](int steps){return (std::int64_t(rate)*steps*bp+5000)/10000;};
    return std::max(1,int(elapsed(stage+1)-elapsed(stage)));
}
// At the end-of-frame callback the first tick has already elapsed.
// A one-tick step must be allowed to finish on the next engine update.
inline bool freshStage(int rate,int stored,int left,int duration) {
    return rate>1 && stored==rate && left>=rate-1 && left<=rate && duration>0 && duration<rate;
}
// Slowdown counterpart for bp>10000: writing duration>rate changes stored away from rate,
// so the same step cannot trigger twice. No prepay is needed when steps get longer.
inline bool freshSlowStage(int rate,int stored,int left,int duration) {
    return rate>1 && stored==rate && left>=rate-1 && left<=rate && duration>rate;
}
// MOEE appends a private-use clock glyph and exactly MM:SS. Never
// reinterpret a price, power value or an arbitrary localized time.
inline int tooltipSeconds(std::wstring_view text) {
    if(text.size()<7 || text[text.size()-6]!=0xE002) return -1;
    auto t=text.substr(text.size()-5);
    auto digit=[](wchar_t ch){return ch>=L'0' && ch<=L'9';};
    if(!digit(t[0]) || !digit(t[1]) || t[2]!=L':' || !digit(t[3]) || t[3]>L'5' || !digit(t[4])) return -1;
    return (t[0]-L'0')*600+(t[1]-L'0')*60+(t[3]-L'0')*10+t[4]-L'0';
}
inline void putSeconds(wchar_t* p,int seconds) {
    p[0]=wchar_t('0'+seconds/600); p[1]=wchar_t('0'+seconds/60%10);
    p[3]=wchar_t('0'+seconds/10%6); p[4]=wchar_t('0'+seconds%10);
}
// A missing binding is a closed gate. Card text and illustration metadata
// belong to the presenter; the renderer never dispatches an effect.
struct Binding {
    Effect effect;
    const char* icon;
    const char* description;
    int since=2;
};
inline constexpr Binding bindings[] = {
    {Effect::OrePrice,"矿","矿石价格 +%1%。",6},
    {Effect::GlobalPrice,"财","经济收入额外提高 %1%，与矿石价格加成乘算。",6},
    {Effect::DoubleVein,"脉","每辆矿车第 %1 次满载卸矿时，额外获得基础矿值的 %2%。",6},
    {Effect::SupplyCrates,"箱","每 %1 秒主基地旁出现 1–3 个现金箱，每箱 $%2，双方均可拾取。",6},
    {Effect::FrontlineSupply,"降","每 %1 秒主基地旁出现一个随机单位箱（不含英雄、基地车和渗透单位）。",6},
    {Effect::CommandAccel,"钟","支援技能冷却 −%1%，超武与渗透重置的当前周期除外。",6},
    {Effect::SuperweaponResearch,"预","达到 T2 科技可建造支援超武，所有超武建筑建造时间 −%1%。",6},
    {Effect::SuperweaponPrep,"核","达到 T2 科技可建造攻击超武，所有超武建筑耗电 −%1%。",6},
    {Effect::SuperweaponAccel,"耀","超武剩余倒计时与后续冷却 −%1%，超武建筑血量 +%2%。",6},
    {Effect::DeathMarch,"爆","载具死亡后立即对 1.5 格内敌军和中立目标造成死亡载具最大血量 %1% 的伤害。",6},
    {Effect::AirSupremacy,"翔","飞行器价格和建造时间 −%1%。战机死亡有 %2% 概率在机场重生。",6},
    {Effect::T4Trial,"研","选择一种尚未解锁的本阵营渗透单位，本局可生产。",6},
    {Effect::ReverseEngineering,"逆","随机解锁两种敌方本局损失过的 T3 及以上非史诗单位型号，拥有对应生产设施后可重复生产（仍遵守原生建造上限）。",6},
    {Effect::MirrorProtocol,"镜","复制一张敌方非炫彩持续卡（忽略前置，保留互斥与阵营限制）。",6},
    {Effect::AntiInfantryAmmo,"靶","对步兵攻击时，原伤害修正高于 50%、20%～50%、低于 20% 时，伤害分别为原值的 %1%、%2%、%3%（无原伤害时不加成）。",5},
    {Effect::AntiArmorAmmo,"破","对载具攻击时，原伤害修正高于 50%、20%～50%、低于 20% 时，伤害分别为原值的 %1%、%2%、%3%（无原伤害时不加成）。",5},
    {Effect::AceProduction,"冠","英雄和史诗单位享受多厂加速。",5},
    {Effect::MedicalProtocol,"医","己方步兵脱战 30 秒后持续恢复血量。",5},
    {Effect::NanoRepair,"纳","现有和新造的载具持续自我修复。",5},
    {Effect::AirSuperiority,"空","战机和空中载具价格 −%1%，建造时间 −%2%，视野 +%3。",5},
    {Effect::TotalMobilization,"众","普通战斗步兵价格和建造时间 −%1%。载具价格上涨 %2%，矿车和基地车除外。",5},
    {Effect::SteelTorrent,"钢","载具价格和建造时间 −%1%，各类生产建筑限 1 座，已有建筑保留。",5},
    {Effect::WarBehemoth,"兽","每种史诗单位和英雄上限 +%2，史诗单位价格 −%1%。",5},
    {Effect::Allowance,"资","每 10 秒获得 $%1。"},
    {Effect::Discount,"产","载具价格 −%1%。建造时间不变。"},
    {Effect::InfantryDiscount,"训","步兵价格 −%1%。"},
    {Effect::InfantryHealth,"兵","步兵最大血量 +%1%。"},
    {Effect::VehicleHealth,"甲","载具最大血量 +%1%。"},
    {Effect::AircraftHealth,"翼","战机最大血量 +%1%。",3},
    {Effect::ProductionTime,"建","兵营、战争工厂、机场与船坞建造时间 −%1%。",3},
    {Effect::EliteConscription,"锐","步兵建造时间 −%1%，可晋升步兵出厂即为老兵级。",3},
    {Effect::DefenseTime,"速","防御建筑、围墙和闸门建造时间 −%1%。"},
    {Effect::Fortify,"防","防御建筑伤害 +%1%、血量 +%2%。"},
    {Effect::StructureHealth,"固","非防御建筑血量 +%1%，建造场除外。"},
    {Effect::RadarNetwork,"图","揭示全图，免疫雷达干扰和黑雾箱。"},
    {Effect::Intuition,"抽","获得 %1 次重抽。此后每手多一个选择。"},
    {Effect::Blitz,"闪","载具移速 +%1%，伤害 +%2%，血量 %3%。"},
    {Effect::Heavy,"重","载具血量 +%1%，移速 %2%。"},
    {Effect::CaptureMCV,"援","在己方基地附近获得一辆其他阵营的基地车。"},
    {Effect::Bonds,"债","立即获得 $%1。%2 分钟后生产与建造的价格上涨 %3%，持续至本局结束。"},
    {Effect::ChosenOne,"选","另看一手炫彩。可返回原页，最终只选一张。"},
    {Effect::FateReforge,"铸","选一张已持有的普通卡，随机替换为另一张未持有的普通卡。",4},
    {Effect::CardRefine,"炼","选一张未持有的普通卡，直接加入手牌。",4},
    {Effect::HexSupply,"补","追加一次普通选牌。",4},
    {Effect::Master,"师","立即获得两张随机未持有的普通卡（不受前置限制）。",4},
    {Effect::FateAscension,"升","弃一张稀有卡，随机获得一张炫彩卡（忽略前置，保留互斥与阵营限制）。",4},
    {Effect::AllIn,"赌","弃一张普通或稀有卡，随机获得两张同品质卡（忽略前置，保留互斥与阵营限制）。",4},
    {Effect::LogisticsEngine,"运","采矿车固定移速 +%1 点，气垫运输艇移速 +%2%。",4},
    {Effect::RapidDeploy,"疾","地面单位出厂后 %2 秒内移速 +%1%。",4},
    {Effect::PowerSaving,"电","建筑耗电 −%1%（发电量不变）。",4},
    {Effect::Loot,"赏","消灭敌方单位获得其价格的 %1%，建筑为 %2%。",4},
    {Effect::Debt,"血","敌方消灭己方建筑时全军伤害 +%1%，持续 %2 秒，最多 %3 层。",4},
    {Effect::Mantis,"螳","载具死亡时，%2 格内每辆友方载具恢复死亡载具最大血量的 %1%。",4},
    {Effect::Immortal,"魂","载具死亡返还实付的 %1%，%3 格内每辆友方载具恢复死亡载具最大血量的 %2%。",4},
    {Effect::StreakTime,"拍","同一产线连续生产同型号单位，第 3 个起建造时间 −%1%。",4},
    {Effect::StreakCost,"量","同一产线连续生产同型号单位，第 3 个起价格 −%1%。",4},
    {Effect::BatchProduction,"批","连续付费生产 3 辆同型号作战载具，下一辆同型建造时间 −%1%。",4},
    {Effect::CaptureImmunity,"锁","己方建筑永久免疫敌方工程师占领与间谍渗透。",6},
    {Effect::SuperweaponGrant,"权","立即随机获得一次支援型和一次攻击型超级武器的使用权（无需超武建筑）。",6},
    {Effect::CyborgUnlock,"械","解锁半机械特种兵的建造，仍需兵营。",6},
    {Effect::CrushImmunity,"稳","己方所有步兵和载具免疫所有碾压。",6},
    {Effect::CardCopy,"摹","自选任意其他玩家已持有的一张你未持有的海克斯卡，获得一张无视前置条件的复制；本卡不入手，每局一次；不可复制选牌/目标选择类卡。",6},
    {Effect::CardStrip,"破","选择一名其他玩家的一张普通卡，将其移除。",6},
    {Effect::CardStripRare,"爆","选择一名其他玩家的一张普通或稀有卡，将其移除。",6},
    {Effect::FateGift,"抽","给予一名其他玩家一次抽卡机会，首格固定为稀有卡，其余格概率为普通 20%、稀有 70%、炫彩 10%。",6},
    {Effect::Data,"数","数据驱动卡牌效果。",6}
};
inline const Binding* binding(Effect effect) {
    for (const auto& b : bindings) if (b.effect == effect) return &b;
    return nullptr;
}

// HXF2 recordings were made before these factory and aircraft bindings.
inline bool available(Effect e,bool mcv,int side,int version=6) {
    const auto* b=binding(e);
    if(!b || b->since>version) return false;
    switch(e) {
    case Effect::CaptureMCV: return mcv;
    case Effect::AirSuperiority: case Effect::AirSupremacy:
    case Effect::AircraftHealth: return side>=0 && side<3;
    default: return true;
    }
}
inline int powerDrain(int cost,int bp) {
    return cost<=0 ? cost : int((std::int64_t(cost)*bp+5000)/10000);
}
inline bool transport(std::string_view id) {
    return id=="LCRF" || id=="SAPC" || id=="YHVR" || id=="SEAT";
}
// Engine Speed is stored in 1/256 units, while the rules and panel use hundredths.
inline int rulesSpeed(int native) {
    return native>0 ? int((std::int64_t(native)*100+128)/256) : 0;
}
inline int speedBP(int base,int flat,int extra,int native) {
    const int speed=rulesSpeed(native);
    const int fixed=speed>0 ? (flat*10000+speed/2)/speed : 0;
    return std::clamp(base+extra+fixed,1000,16000);
}
inline bool marchTarget(bool same,bool allied,bool neutral,bool participant,bool protectedTarget) {
    return !same && !allied && !protectedTarget && (neutral || participant);
}
inline bool marchRange(const Event& e,int x,int y) {
    const auto dx=std::int64_t(x)-e.x,dy=std::int64_t(y)-e.y;
    return (dx*dx+dy*dy)*1000000<=std::int64_t(e.radius)*e.radius;
}
inline bool inRadius(const Repair& r,int x,int y) {
    const auto dx=std::int64_t(x)-r.x,dy=std::int64_t(y)-r.y;
    return dx*dx+dy*dy<=std::int64_t(r.radius)*r.radius;
}
struct Order {
    int price=0;
    bool queued=false,delivered=false;
    Frame until=-1, started=-1, observed=-1;
    int adjustedSteps=0;
    void observe(int paid,Frame now=0) {
        // Balance holds the full price at stage zero and falls to zero.
        if(delivered) return;
        if(!queued) started=now;
        observed=now;
        queued=true;
        if(!price && paid>0) price=paid;
    }
    bool deploy(Frame now,bool onMap,int duration) {
        if(!queued || !onMap) return false;
        queued=false; delivered=true; until=now+duration;
        return true;
    }
    int refundBasis() const {return delivered?price:0;}
};
inline bool fortification(bool baseDefense,bool wall,bool gate) {
    return baseDefense || wall || gate;
}
inline int orderBP(int bp,bool defense,bool stress) {
    return stress && defense && bp<10000 ? 1000 : bp;
}
inline bool hasCompletionEffect(const Card& c) {
    return c.completeVeteran || !c.completeFieldKind.empty() ||
           !c.completePassengers.empty() || !c.completeUpgrade.empty();
}
inline bool changesProduction(const Card& c) {
    return c.buildLimitAdd!=0 || !c.unlockModels.empty() || c.id=="HX_A_AIR_02";
}
inline bool changesDamage(const Card& c) {
    return c.damageDealtBP!=10000 || c.damageTakenBP!=10000 || c.passengerWeaponBP!=10000;
}
inline bool trainVeteran(bool enabled,bool trainable,bool rookie,int progress) {
    return enabled && trainable && rookie && progress>=0 && progress<54;
}
inline std::string describe(const Binding& b, const Params& p) {
    std::string result = b.description;
    int values[] = {p.v1, p.v2, p.v3};
    for (int i=0; i<3; ++i) {
        auto token = "%" + std::to_string(i+1);
        const auto at = result.find(token);
        if (at == std::string::npos) continue;
        int divisor=100;
        switch(b.effect) {
        case Effect::AntiInfantryAmmo: case Effect::AntiArmorAmmo: divisor=1; break;
        case Effect::ReverseEngineering: divisor=1; break;
        case Effect::SupplyCrates: case Effect::FrontlineSupply: divisor=i==0?TicksPerSecond:1; break;
        case Effect::DoubleVein: if(i==0) divisor=1; break;
        case Effect::AirSuperiority: if(i==2) divisor=1; break;
        case Effect::WarBehemoth: if(i==1) divisor=1; break;
        case Effect::Allowance: case Effect::Intuition: divisor=1; break;
        case Effect::Bonds: divisor=i==1 ? 60*TicksPerSecond : (i==2?100:1); break;
        case Effect::LogisticsEngine: if(i==0) divisor=1; break;
        case Effect::Immortal: if(i==2) divisor=1; break;
        case Effect::Mantis: if(i==1) divisor=1; break;
        case Effect::Debt: case Effect::RapidDeploy:
            if(i==1) divisor=TicksPerSecond;
            if(i==2) divisor=1;
            break;
        default: break;
        }
        auto num=std::to_string(values[i]/divisor);
        // Normalize negative sign to the card table's Unicode minus (U+2212).
        for(size_t pos=num.find('-');pos!=std::string::npos;pos=num.find('-',pos+3))
            num.replace(pos,1,"\xe2\x88\x92");
        result.replace(at, token.size(), num);
    }
    if(b.effect==Effect::AceProduction && p.v1>0)
        result+="建造时间再降 "+std::to_string(p.v1/100)+"%。";
    if(b.effect==Effect::RadarNetwork && p.v1>0)
        result+="全军视野 +"+std::to_string(p.v1)+"。";
    return result;
}

inline constexpr const char* baseVehicles[]{"AMCV","SMCV","PCV","FMCV"};
inline bool epic(std::string_view id) {
    return id=="HEPH" || id=="CNTR" || id=="GOTTER" || id=="MAD" || id=="BOID";
}
inline bool aceMultiFactoryEpic(std::string_view id) {
    return epic(id) || id=="HXSMAMM" || id=="HXPERUN" || id=="HXDHANDL" || id=="HXDHANDR";
}
inline bool hero(std::string_view id) {
    for(auto name:{"TANY","SIEG","ARMR","VOLKOV","CHITZ","REZNOV","KRUKOV","MORALES","YUNRU","ASSN",
                   "UNDER","LIBRA","YURIX","RHAD","SIBFIN","SICALI","EUREKA","URAGAN","CYCOM"})
        if(id==name) return true;
    return false;
}
inline const char* heroTimeReference(std::string_view id) {
    if(id=="YURIX") return "LIBRA";
    if(id=="REZNOV" || id=="KRUKOV") return "CHITZ";
    return nullptr;
}
inline int heroBaseLimit(std::string_view id,int native,bool unlocked) {
    return id=="RHAD" && unlocked && native==INT_MAX ? 1 : native;
}
inline bool combatInfantry(std::string_view id,bool armed,bool support) {
    if(!armed || support) return false;
    for(auto special:{"ENGINEER","SENGINEER","YENGINEER","FENGINEER","AMEDIC","SPY",
                      "SBTR","ARSO","INTRUDER","HIJACKER","CLAIR","MOTHRA"})
        if(id==special) return false;
    return true;
}
inline bool logistics(std::string_view id,bool harvester) {
    if(harvester) return true;
    for(auto base:baseVehicles) if(id==base) return true;
    return false;
}
inline int superIndex(std::string_view id) {
    constexpr std::string_view ids[]={"GACSPH","GAWEAT","NAIRON","NAMISL","YAGNTC","YAPPET","FABLST","FAELEV"};
    for(int i=0;i<8;++i) if(id==ids[i]) return i;
    return -1;
}
inline bool majorPower(std::string_view id) {
    for(auto name:{"ChronoSphereSpecial","LightningStormSpecial","IronCurtainSpecial","NukeSpecial",
                   "RageInductorSpecial","PsychicDominatorSpecial","BlasticadeSpecial","GreatTempestSpecial"})
        if(id==name) return true;
    return false;
}
struct Cycle {
    int previous=0,applied=10000;
    bool reset=false,wasReady=false;
    int observe(int left,int factor,bool ready) {
        if(ready || left<=0) {
            previous=0; applied=10000; reset=false; wasReady=ready;
            return left;
        }
        if(previous && left>previous+1 && !wasReady) reset=true;
        wasReady=false;
        if(!reset && factor!=applied && factor>0) {
            left=std::max(1,int((std::int64_t(left)*factor+applied/2)/applied));
            applied=factor;
        }
        previous=left;
        return left;
    }
};
struct Cargo {
    int value=0,peak=0;
    bool full=false;
    Unload observe(Key key,int next,bool loaded) {
        Unload result{std::max(0,value-next),full && !next,key,peak};
        if(next>value) {full=loaded;peak=next;}
        value=next;
        if(!next) full=false;
        return result;
    }
};
struct Recovery {
    Frame lastCombat=-1, next=-1;
    void hit(Frame now) { lastCombat=now; next=-1; }
    int tick(Frame now,bool infantry,int interval,int amount,int hp,int cap) {
        if(hp<=0 || hp>=cap || interval<=0 || amount<=0) { next=-1; return 0; }
        if(infantry && lastCombat>=0 && now-lastCombat<30*TicksPerSecond) return 0;
        if(next<0) next=infantry && lastCombat>=0 ? lastCombat+30*TicksPerSecond : now+interval;
        if(now<next) return 0;
        next=now+interval;
        return std::min(cap-hp,amount);
    }
};
struct CapturedOrigin { const char* vehicle; const char* yard; const char* country; };
inline constexpr CapturedOrigin capturedOrigins[]={
    {"AMCV","GACNST","UnitedStates"},{"SMCV","NACNST","USSR"},
    {"PCV","YACNST","PsiCorps"},{"FMCV","FACNST","Guild1"}
};
inline const char* foreignVehicle(int side, int roll) {
    if (side<0 || side>=4 || roll<0 || roll>=3) return nullptr;
    return baseVehicles[roll >= side ? roll+1 : roll];
}

// The single-player adapter admits at most one fallible spawn per frame.
// Refuse unbound operations before touching a wallet or an engine object.
inline bool supportedBatch(const Report& report, size_t seats, House* rejected=nullptr) {
    const auto fail=[&](House h){ if(rejected) *rejected=h; return false; };
    if (report.cashDelta.size()!=seats) return false;
    bool vehicle=false;
    for (const auto& r:report.repairs)
        if (r.house>=seats || r.radius<0 || r.radius>511 || r.amount<=0 ||
            r.x<0 || r.y<0 || r.x>511 || r.y>511) return fail(r.house);
    for (const auto& r:report.recon)
        if (r.house>=seats || r.sector < -1 || r.sector>7 || r.frames<=0) return fail(r.house);
    for (const auto& e:report.events) {
        if(e.house>=seats) return fail(e.house);
        if(e.kind=="GrantSuperweapon") {
            if(e.value<0 || e.value>3 || e.count<0 || e.count>3) return fail(e.house);
        } else if(e.kind=="MCV") {
            if(vehicle || e.count!=1 || e.value<0 || e.value>2) return fail(e.house);
            vehicle=true;
        } else if(e.kind=="Crate") {
            if(e.value<=0 || e.count<1 || e.count>3) return fail(e.house);
        } else if(e.kind=="MiteDelivery") {
            if(e.count!=3 || e.subject!="NMIN") return fail(e.house);
        } else if(e.kind=="UnitCrate") {
            if(e.count!=1) return fail(e.house);
        } else if(e.kind=="CooldownScale") {
            if(e.value<=0 || e.value>10000) return fail(e.house);
        } else if(e.kind=="Explode") {
            if(e.value<0 || e.radius<=0 || e.radius>32000 || e.x<0 || e.x>511 || e.y<0 || e.y>511) return fail(e.house);
        } else if(e.kind=="ReverseEngineer" || e.kind=="GrantT4" || e.kind=="RespawnFighter") {
            if(e.subject.empty() || e.count<=0) return fail(e.house);
        } else if(e.kind=="ActiveSkill") {
            if(e.subject.empty() || e.count!=1) return fail(e.house);
        } else return fail(e.house);
    }
    return true;
}
} // namespace hex::runtime
