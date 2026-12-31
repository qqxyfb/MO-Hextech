#pragma once
#include "hex/integration/RuntimeRules.h"
#include "hex/integration/DraftPause.h"
#include <initializer_list>
#include <map>
#include <optional>
#include <stdexcept>

namespace hex::ui {
inline std::string countdown(Frame frames) {
    const int seconds=int((std::max<Frame>(0,frames)+TicksPerSecond-1)/TicksPerSecond);
    return (seconds<600?"0":"")+std::to_string(seconds/60)+(seconds%60<10?":0":":")+std::to_string(seconds%60);
}
inline std::string nextBeat(Frame now) {
    for(auto beat:TimeBeatFrames) if(beat>now && beat>0) return countdown(beat-now);
    return {};
}
// Show the first missing prerequisite unless a running timer will pay out sooner.
inline int nextTech(const HouseState& state) {
    int next=-1;
    for(int i=0;i<3;++i) {
        if(state.used & (1u<<(unsigned(Source::N1)+i))) continue;
        if(next<0 || (state.since[i]>=0 && (state.since[next]<0 || state.since[i]<state.since[next]))) next=i;
    }
    return next;
}
struct Rect {
    int x=0,y=0,w=0,h=0;
    bool contains(int px,int py) const {return px>=x && px<x+w && py>=y && py<y+h;}
};
struct Notice {
    unsigned last=0;
    std::uint64_t until=0;
    bool observe(unsigned count,std::uint64_t now) {
        const bool increased=count>last;
        if(increased) until=now+6000;
        if(!count) until=0;
        last=count;
        return increased;
    }
    bool bright(std::uint64_t now) const {return last && now<until;}
};
struct Layout {
    Rect panel, tab, close, preview, action, back, confirm, collection, prevPage, nextPage, detail, sortToggle;
    int columns=0, pitch=0, rowHeight=0, labelWidth=0;
    Rect slot(int row,int col) const {return {panel.x+labelWidth+col*pitch,panel.y+52+row*rowHeight,pitch-4,rowHeight-4};}
    Rect cards[4], buy[3], locks[4];
    Rect option(int i) const {
        const int h=(panel.h-154-(buy[0].h-30))/4;
        return {panel.x+16,panel.y+50+i*h,panel.w-32,h-4};
    }
};
inline Layout layout(Rect v,int count) {
    Layout l{};
    const int n=std::clamp(count,3,4);
    const int gap=v.w<800?8:14;
    const int extra=count?(v.h>=500?22:0):44;
    // Max card width raised 228 -> 288 (card 288x432 on 720p/1080p); aspect & viewport bounds stay enforced.
    const int width=std::max(1,std::min({288,(v.w-60-gap*(n-1))/n,(v.h-190-(count?extra:0))*2/3}));
    const int w=n*width+(n-1)*gap+32, h=164+extra+(count?width*3/2:72);
    const int x=v.x+(v.w-w)/2,y=v.y+(v.h-h)/2;
    l.tab={v.x+v.w-130,v.y+18,116,34};
    l.panel={x,y,w,h};
    l.close={x+w-42,y+9,28,26};
    l.collection={x+w-148,y+9,98,26};
    l.preview={l.collection.x-110,y+9,102,26};
    for(int i=0;i<count && i<4;++i) {
        l.cards[i]={x+16+(n-count)*(width+gap)/2+i*(width+gap),y+51,width,width*3/2};
        const int lw=std::max(30,std::min(44,width/6)), lh=std::max(18,std::min(24,width/12));
        l.locks[i]={l.cards[i].x+l.cards[i].w-lw-8,l.cards[i].y+8,lw,lh}; // 卡片贴图内部右上角
    }
    const int row=y+h-100-extra;
    l.action={x+16,row,132,30};
    l.back={x+154,row,94,30};
    l.confirm={x+w-150,row,134,30};
    const int bw=(w-44)/3;
    for(int i=0;i<3;++i) l.buy[i]={x+16+i*(bw+6),row+38,bw,30+extra};
    return l;
}
inline Layout scoreboard(Rect v,int seats) {
    Layout l{};
    seats=std::clamp(seats,1,8);
    const int w=std::min(882,v.w-24);
    l.rowHeight=std::min(55,(v.h-166)/seats);
    const int h=146+seats*l.rowHeight;
    const int x=v.x+(v.w-w)/2, y=v.y+(v.h-h)/2;
    l.panel={x,y,w,h};
    l.close={x+w-42,y+9,28,26};
    l.collection={x+w-148,y+9,98,26};
    l.prevPage={x+w-273,y+9,40,26};
    l.nextPage={x+w-197,y+9,40,26};
    l.sortToggle={l.prevPage.x-102,y+9,94,26};
    l.detail={x+14,y+h-85,w-28,73};
    l.labelWidth=w<620?138:198;
    l.columns=std::min(12,(w-l.labelWidth-12)/35);
    l.pitch=(w-l.labelWidth-12)/l.columns;
    return l;
}
enum class CardTheme { Universal=0, Allied=1, Soviet=2, Epsilon=3, Foehn=4 };
inline CardTheme cardThemeOf(const std::string& pool) {
    if(pool=="Faction:Allied" || pool=="SubFaction:USA" || pool=="SubFaction:EU" || pool=="SubFaction:Pacific")
        return CardTheme::Allied;
    if(pool=="Faction:Soviet" || pool=="SubFaction:USSR" || pool=="SubFaction:Latin" || pool=="SubFaction:Chinese")
        return CardTheme::Soviet;
    if(pool=="Faction:Epsilon" || pool=="SubFaction:PsiCorps" || pool=="SubFaction:ScorpionCell" ||
       pool=="SubFaction:Headquaters" || pool=="SubFaction:Headquarters")
        return CardTheme::Epsilon;
    if(pool=="Faction:Foehn" || pool=="SubFaction:Guild1" || pool=="SubFaction:Guild2" || pool=="SubFaction:Guild3")
        return CardTheme::Foehn;
    return CardTheme::Universal;
}
// Presenter-only emblem selection: Data cards (496 of them) would otherwise all share
// one Effect::Data icon. Choose from explicit Card fields first, then mechanic keywords
// in the card name, always returning a key present in IconData.
inline const char* dataCardIcon(const Card& c) {
    if(!c.unlockCards.empty()) return "抽";
    if(c.buildLimitAdd!=0) return "冠";
    if(!c.unlockModels.empty()) return "研";
    if(!c.completeUpgrade.empty()) return "升";
    if(!c.completePassengers.empty()) return "援";
    if(c.radarFull) return "图";
    if(c.visionBonus!=0) return "侦";
    if(c.radarImmune) return "预";
    if(c.cryo.active() || c.cryo.radius>0) return "冰";
    if(!c.onHitStatus.empty()) return "靶";
    if(!c.onHitFieldKind.empty() || !c.completeFieldKind.empty()) return "电";
    if(c.suppressDeathEffects || c.noCorpse) return "魂";
    if(c.passengerSlotsAdd!=0 || c.passengerWeaponBP!=10000) return "众";
    if(c.superCooldownBP!=10000) return "核";
    if(c.power.cooldownBP!=10000 || c.cooldownBP!=10000) return "钟";
    if(c.power.priceBP!=10000 || c.power.durationBP!=10000 || c.power.rangeAdd!=0 ||
       c.power.countAdd!=0 || c.power.chargesAdd!=0) return "耀";
    if(!c.powerIds.empty() || !c.activeSkill.empty()) return "耀";
    if(c.powerDrainBP!=10000) return "电";
    if(c.multiTargetAdd!=0 || c.splashAdd!=0) return "爆";
    if(c.weaponRangeAdd!=0) return "靶";
    if(c.reloadBP!=10000) return "补";
    if(c.damageDealtBP!=10000 || c.firepowerBP!=10000)
        return (c.damageDealtBP>10000 || c.firepowerBP>10000) ? "锐" : "破";
    if(c.damageTakenBP!=10000) return "甲";
    if(c.orePriceBP!=10000) return "矿";
    if(c.incomeBP!=10000 || c.deathRefundBP!=0) return "财";
    if(c.priceBP!=10000 && c.buildTimeBP!=10000) return "产";
    if(c.priceBP!=10000) return "训";
    if(c.buildTimeBP!=10000) return "建";
    if(c.speedBP!=10000 || c.speedFlat!=0) return "疾";
    if(c.healthBP!=10000) return c.healthBP>10000 ? "血" : "重";
    if(c.auraFirepowerBP!=10000 || c.auraSpeedBP!=10000) return "闪";
    if(c.auraDamageTakenBP!=10000 || c.auraDamageDealtBP!=10000 || c.auraRadius>0) return "电";
    if(c.veteranUnits || c.completeVeteran) return "冠";
    const auto hasKw=[&](std::initializer_list<const char*> kws) {
        for(const char* kw:kws) if(c.name.find(kw)!=std::string::npos) return true;
        return false;
    };
    if(hasKw({"装填","弹匣","弹链","换弹"})) return "补";
    if(hasKw({"弹射","空降","空投"})) return "降";
    if(hasKw({"折射","光棱","棱镜"})) return "镜";
    if(hasKw({"磁爆","雷电","雷暴","电弧"})) return "电";
    if(hasKw({"铁幕","护盾","动能屏障"})) return "甲";
    if(hasKw({"隐形","潜行","幻影","伪装"})) return "镜";
    if(hasKw({"辐射","核子"})) return "核";
    if(hasKw({"回溯","冷却","充能","急速"})) return "钟";
    if(hasKw({"载员","乘车","要塞"})) return "众";
    if(hasKw({"资本","利息","经济","赏金"})) return "财";
    if(hasKw({"英雄","史诗","传奇","巨兽"})) return "兽";
    return "选";
}
inline const char* cardIconOf(const Card& c,const char* fallbackIcon) {
    return c.effect==Effect::Data ? dataCardIcon(c) : (fallbackIcon ? fallbackIcon : "选");
}
struct Face {Id id; std::string title,summary,icon; Rarity rarity; CardTheme theme=CardTheme::Universal;};
inline Face cardFace(const Card& c) {
    const auto* b=runtime::binding(c.effect);
    if(!b) throw std::logic_error("Unbound offer");
    return {c.id,c.name,c.summary.empty()?runtime::describe(*b,c.base):c.summary,cardIconOf(c,b->icon),c.rarity,cardThemeOf(c.pool)};
}
inline Face tacticFace(const Id& id,Rarity tier) {
    const int t=std::clamp(int(tier),0,2);
    const std::string code=id.substr(0,3);
    if(code=="B01") return {id,"坦克杀手","己方载具对载具伤害 +"+std::to_string(5*(t+1))+"%。","坦",tier,CardTheme::Universal};
    if(code=="B02") return {id,"战地休整","脱战 30 秒后每 30 秒恢复 "+std::to_string(4*(t+1))+"% 最大血量，受击中断。","整",tier,CardTheme::Universal};
    if(code=="B03") return {id,"步兵克星","己方步兵对步兵伤害 +"+std::to_string(5*(t+1))+"%。","步",tier,CardTheme::Universal};
    if(code=="B04") return {id,"紧急包扎","己方步兵低于半血时立即恢复 "+std::to_string(10*(t+1))+"% 最大血量，每单位 120 秒一次。","包",tier,CardTheme::Universal};
    if(code=="B05") return {id,"防御工程","防御建筑血量 +"+std::to_string(10*(t+1))+"%。","防",tier,CardTheme::Universal};
    return {id,"补位战术","补位战术效果。","补",tier,CardTheme::Universal};
}
inline bool hidePicks(House viewer,House owner,const HouseState& state) {
    return viewer!=owner && std::any_of(state.grants.begin(),state.grants.end(),
        [](const Grant& g){return g.card=="HX_U_INT_02";});
}
struct Picked {Face face; Frame when;};
// A public projection of committed cards only. Never expose another seat's hand or finances.
inline std::vector<Picked> picked(const HouseState& p,const Catalog& catalog,std::vector<Picked> tactics) {
    for(const auto& g:p.grants) tactics.push_back({cardFace(catalog.at(g.card)),g.start});
    std::stable_sort(tactics.begin(),tactics.end(),[](const Picked& a,const Picked& b){return a.when>b.when;});
    return tactics;
}
// Display-only ordering for the collection scoreboard; never mutates session/picked state.
inline std::vector<Picked> orderedPicked(const std::vector<Picked>& items,bool sortByRarity) {
    if(!sortByRarity) return items;
    std::vector<Picked> out=items;
    std::stable_sort(out.begin(),out.end(),[](const Picked& a,const Picked& b) {
        return static_cast<int>(a.face.rarity)>static_cast<int>(b.face.rarity);
    });
    return out;
}
struct Collection {
    bool visible=false;
    bool held=false;
    bool sortByRarity=false;
    unsigned page=0;
    void open() {visible=true;page=0;}
    void click(const Layout& l,int x,int y,size_t cards) {
        if(l.sortToggle.contains(x,y)) {sortByRarity=!sortByRarity;page=0;return;}
        if(l.prevPage.contains(x,y) && page) --page;
        else if(l.nextPage.contains(x,y) && l.columns>0 && (page+1)*l.columns<cards) ++page;
    }
};
struct TargetList {
    unsigned limit=0;
    bool exchange=false,trial=false,mirror=false,copy=false,reforge=false,tutor=false;
    TargetMode mode=TargetMode::None;
    std::vector<Face> options;
    std::map<House,std::vector<Face>> stripCards;
    bool strip() const { return mode==TargetMode::StripCommon || mode==TargetMode::StripRare; }
};
struct View {
    House house=0;
    Key token=0,version=0,sequence=0;
    unsigned rerolls=0,queued=0;
    bool alt=false;
    bool campaign=false, fixedDraft=false, canRefresh=false, sixRounds=false;
    unsigned round=0;
    int cooldown=0;
    std::int64_t balance=0;
    std::int64_t rerollCost=0; // 下一次付费重抽价格（免费次数为 0 时使用）
    std::array<std::string,3> disabled;
    std::string buyReadyHint;
    std::vector<Face> cards, previews;
    std::vector<bool> locked; // 与 cards 平行：当前格是否锁定防重抽
    std::array<TargetList,4> targets;
};
inline View present(const CardSession& game,const Catalog& catalog,House h,std::int64_t cash,const Facts* facts=nullptr,const std::vector<Facts>* world=nullptr) {
    const auto& p=game.view(h);
    View v;
    v.house=h; v.balance=cash; v.rerollCost=catalog.paidRerollCost(p.paidRerolls); v.sequence=p.lastSequence+1;
    v.version=p.offer.version; v.alt=p.altActive;
    v.campaign=game.matchConfig().campaign;
    if(v.campaign) {
        v.round=game.campaignRound();
        v.sixRounds=game.matchConfig().campaignSix();
        v.fixedDraft=game.matchConfig().campaignFixed;
        v.canRefresh=facts && facts->campaignPlayable && game.campaignCanReroll(*facts);
        v.rerollCost=0;
    }
    v.queued=unsigned(p.queue.size()); v.rerolls=p.rerolls;
    v.cooldown=int(std::max<Frame>(0,p.buyAfter-game.frame())+14)/15;
    const unsigned buyRounds=game.matchConfig().buyRounds;
    if (buyRounds == 0) {
        v.buyReadyHint.clear();
        for (unsigned i=0;i<3;++i) v.disabled[i]="不可购买";
    } else {
        const Facts empty{};
        const Facts& f = facts ? *facts : empty;
        if (buyRounds > 1) v.buyReadyHint = "第 " + std::to_string(p.buyCompletedRounds + 1) + "/" + std::to_string(buyRounds) + " 轮";
        for (unsigned i=0;i<3;++i) {
            switch (game.validateBuy(h, i+1, f, cash)) {
            case Result::Ok: v.disabled[i].clear(); break;
            case Result::Used: v.disabled[i] = p.buyCompletedRounds >= buyRounds ? "已购满" : "已购"; break;
            case Result::Sequence: v.disabled[i] = i==1 ? "需先购买①" : "需先购买②"; break;
            case Result::Cooldown: v.disabled[i] = std::to_string(v.cooldown) + " 秒"; break;
            case Result::MissingTech: v.disabled[i] = i==0 ? "需要 T2" : (i==1 ? "需要 T3" : "需要 T3.5"); break;
            case Result::NoFunds: v.disabled[i] = "资金不足"; break;
            default: v.disabled[i] = "不可购买"; break;
            }
        }
    }
    if(p.queue.empty()) return v;
    v.token=p.queue.front().id;
    if(!v.campaign) for(const auto& id:game.infiltrationPreviews(h,facts))
        v.previews.push_back(cardFace(catalog.at(id)));
    size_t cardSlot=0;
    for(const auto& id:p.offer.choices) {
        if(catalog.all().count(id)) {
            const auto& c=catalog.at(id);
            auto& list=v.targets.at(v.cards.size());
            const auto target=effectSpec(c.effect).target;
            list.exchange=target==TargetMode::Exchange;
            list.reforge=target==TargetMode::Reforge;
            list.tutor=target==TargetMode::Tutor;
            list.trial=target==TargetMode::Trial;
            list.mirror=target==TargetMode::Mirror;
            list.copy=target==TargetMode::Copy;
            list.mode=target;
            if(list.strip() || target==TargetMode::PlayerGift) {
                for(const auto& choice:game.crossChoicesFor(h,id,world)) {
                    if(target==TargetMode::PlayerGift) {
                        const std::string title="P"+std::to_string(choice.house+1);
                        list.options.push_back({crossPlayerKey(choice.house),title,"给予一次抽卡机会（首格稀有，其余按稀有档概率）。","抽",Rarity::Rare});
                    } else {
                        Face f=cardFace(catalog.at(choice.card));
                        f.id=crossCardKey(choice.house,choice.card);
                        list.stripCards[choice.house].push_back(std::move(f));
                    }
                }
                for(const auto& [seat,cards]:list.stripCards) {
                    list.options.push_back({crossPlayerKey(seat),"P"+std::to_string(seat+1),
                        "可移除 "+std::to_string(cards.size())+" 张"+(target==TargetMode::StripCommon?"普通卡":"普通或稀有卡"),
                        target==TargetMode::StripCommon?"破":"爆",c.rarity});
                }
                list.limit=std::min<unsigned>(unsigned(list.options.size()),1u);
            } else if(list.exchange || list.reforge || list.tutor || list.trial || list.mirror || list.copy) {
                for(const auto& option:game.choicesFor(h,id,facts)) {
                    if(list.trial) {
                        list.options.push_back({option,option,"解锁本局生产权限，仍需对应生产建筑。","研",Rarity::Prismatic});
                        continue;
                    }
                    list.options.push_back(cardFace(catalog.at(option)));
                }
                list.limit=std::min<unsigned>(unsigned(list.options.size()),1u);
            }
            v.cards.push_back(cardFace(c));
        } else {
            v.cards.push_back(tacticFace(id,tacticRarity(id)));
        }
        v.locked.push_back(cardSlot<p.offer.locked.size() && p.offer.locked[cardSlot]);
        ++cardSlot;
    }
    return v;
}

// Input tickets pin the exact hand that was presented, even when the next
// simulation tick changes seats, advances the queue or repairs a stale slot.
struct Controller {
    Collection collection;
    bool visible=false,restorePanel=false;
    void peek(bool down) {
        if(down && !collection.visible && !pending) {
            restorePanel=visible; visible=true; collection.open(); collection.held=true;
        } else if(!down && collection.held) {
            visible=restorePanel; collection={};
        }
    }
    int selected=-1;
    std::optional<Intent> pending;
    unsigned draftSteps = 0;
    hxpause::State draftPause(bool online, bool permitStep) {
        if(online) return hxpause::Online;
        if(!visible || (collection.held && !restorePanel)) return hxpause::Inactive;
        if(!permitStep || !pending) return hxpause::Hold;
        // Allow a short retry for a duplicate tick or a higher-priority command.
        // A stalled hand must not run the simulation forever or block the close button.
        if(draftSteps >= 3) {
            pending.reset();
            clear();
            return hxpause::Hold;
        }
        ++draftSteps;
        return hxpause::Step;
    }
    Key selectedToken=0, selectedVersion=0;
    bool targeting=false,previewing=false;
    const std::vector<Face>& displayed(const View& v) const {
        return previewing ? v.previews : v.cards;
    }
    unsigned page=0;
    std::vector<Id> choices;
    std::optional<House> stripHouse;
    unsigned playerPage=0;
    const std::vector<Face>& options(const TargetList& list) const {
        if(stripHouse) {
            const auto it=list.stripCards.find(*stripHouse);
            if(it!=list.stripCards.end()) return it->second;
        }
        return list.options;
    }
    void backToPlayers() {stripHouse.reset(); page=playerPage; choices.clear();}
    void clear() {previewing=false; selected=-1; targeting=false; playerPage=0; backToPlayers();}
    void choose(const TargetList& list,unsigned index) {
        const auto& rows=options(list);
        if(index>=rows.size()) return;
        const auto& id=rows[index].id;
        auto it=std::find(choices.begin(),choices.end(),id);
        if(it!=choices.end()) choices.erase(it);
        else if(list.limit==1) choices={id};
        else if(choices.size()<list.limit) choices.push_back(id);
    }
    void close() {visible=false; collection={}; clear();}
    void refresh(const View& v) {
        if(previewing && v.previews.empty()) previewing=false;
        if(v.token!=selectedToken || v.version!=selectedVersion || selected>=int(v.cards.size())) clear();
        if(targeting && selected>=0) {
            const auto& list=v.targets[selected];
            if(!list.limit || list.options.empty()) {clear();return;}
            if(stripHouse && !list.stripCards.count(*stripHouse)) backToPlayers();
            const auto& rows=options(list);
            if(page*4>=rows.size()) page=unsigned((rows.size()-1)/4);
            for(const auto& id:choices) {
                if(std::none_of(rows.begin(),rows.end(),[&](const Face& f){return f.id==id;})) {
                    choices.clear(); return;
                }
            }
        }
    }
    void select(const View& v,int index) {
        if(collection.visible || previewing || pending || index<0 || size_t(index)>=v.cards.size()) return;
        clear(); selected=index; selectedToken=v.token; selectedVersion=v.version;
    }
    bool submit(const View& v,Operation op,unsigned arg=0) {
        if(collection.visible || previewing || pending) return false;
        refresh(v);
        if(targeting && op!=Operation::Pick) return false;
        if(v.campaign && op!=Operation::Pick && op!=Operation::Reroll && op!=Operation::Decline) return false;
        if(op==Operation::Decline) {
            if(!v.campaign || v.sixRounds || !v.version || v.cards.size()!=1 || arg) return false;
        } else if(op==Operation::Buy) {
            if(arg<1 || arg>3 || !v.disabled[arg-1].empty()) return false;
        } else if(op==Operation::Open) {
            if(!v.token || v.version) return false;
        } else if(op==Operation::Pick) {
            if(selected<0 || size_t(selected)>=v.cards.size()) return false;
            arg=unsigned(selected);
            if(v.targets[arg].limit) {
                if(!targeting) {targeting=true;return false;}
                if(choices.empty() || choices.size()>v.targets[arg].limit) return false;
            }
        } else if(op==Operation::Lock) {
            if(!v.version || arg>=v.cards.size() || arg>=4) return false;
        } else if(op==Operation::Reroll) {
            if(v.campaign && (!v.rerolls || !v.canRefresh)) return false;
            if(!v.version || (!v.rerolls && v.balance<v.rerollCost)) return false;
            bool anyUnlocked=false;
            for(bool l:v.locked) if(!l) anyUnlocked=true;
            if(!v.locked.empty() && !anyUnlocked) return false;
            arg=0;
        } else if(op!=Operation::Return || !v.alt) return false;
        Intent next{v.house,v.sequence,op,v.token,v.version,arg};
        if(op==Operation::Pick && arg<v.targets.size()) {
            const auto mode=v.targets[arg].mode;
            House dest=0; Id card;
            if(mode==TargetMode::PlayerGift) {
                if(choices.size()!=1 || !parseCrossPlayerKey(choices[0],dest)) return false;
                next.targetHouse=int(dest);
            } else if(mode==TargetMode::StripCommon || mode==TargetMode::StripRare) {
                if(!stripHouse) {
                    if(choices.size()!=1 || !parseCrossPlayerKey(choices[0],dest) ||
                       !v.targets[arg].stripCards.count(dest)) return false;
                    stripHouse=dest;
                    playerPage=page;
                    page=0;
                    choices.clear();
                    return false;
                }
                if(choices.size()!=1 || !parseCrossCardKey(choices[0],dest,card) || dest!=*stripHouse) return false;
                next.targetHouse=int(dest);
                next.targets={card};
            } else {
                next.targets=choices;
            }
        }
        draftSteps=0;
        pending=std::move(next);
        clear();
        return true;
    }
    void openNext(const View& v) {
        if(visible && !collection.visible && !targeting && !pending && v.token && !v.version)
            submit(v,Operation::Open);
    }
    void show(const View& v) { visible=true; openNext(v); }
    void click(const View& v,const Layout& l,int x,int y,size_t cards=0) {
        if(pending) return;
        if(collection.held) return;
        if(l.close.contains(x,y)) {close(); return;}
        if(l.collection.contains(x,y)) {
            if(collection.visible) collection.visible=false;
            else collection.open();
            return;
        }
        if(collection.visible) {collection.click(l,x,y,cards);return;}
        refresh(v);
        if(previewing) {
            if(l.action.contains(x,y)) previewing=false;
            return;
        }
        if(!targeting && !v.previews.empty() && l.preview.contains(x,y)) {
            selectedToken=v.token;
            selectedVersion=v.version;
            previewing=true;
            return;
        }
        if(targeting) {
            const auto& list=v.targets[selected];
            if(l.action.contains(x,y)) {
                if(stripHouse) backToPlayers(); else clear();
            }
            else if(l.confirm.contains(x,y)) submit(v,Operation::Pick);
            else if(l.buy[0].contains(x,y) && page) --page;
            else if(l.buy[2].contains(x,y) && (page+1)*4<options(list).size()) ++page;
            else for(int i=0;i<4;++i) if(l.option(i).contains(x,y)) choose(list,page*4+i);
            return;
        }
        for(int i=0;i<int(v.cards.size()) && i<4;++i)
            if(!v.campaign && l.locks[i].contains(x,y)) {submit(v,Operation::Lock,unsigned(i)); return;}
        for(unsigned i=0;i<3;++i)
            if(!v.campaign && l.buy[i].contains(x,y)) {submit(v,Operation::Buy,i+1); return;}
        if(!v.fixedDraft && l.action.contains(x,y)) submit(v,v.version?Operation::Reroll:Operation::Open);
        else if(l.confirm.contains(x,y)) submit(v,Operation::Pick);
        else if(l.back.contains(x,y)) {
            if(selected>=0) clear();
            else if(v.campaign && !v.sixRounds) submit(v,Operation::Decline);
            else submit(v,Operation::Return);
        } else for(int i=0;i<int(v.cards.size());++i) if(l.cards[i].contains(x,y)) select(v,i);
    }
};
} // namespace hex::ui
