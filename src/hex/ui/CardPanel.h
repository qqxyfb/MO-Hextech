#pragma once
#include "hex/integration/RuntimeRules.h"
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
    Rect panel, tab, close, action, back, confirm, collection, prevPage, nextPage, detail;
    int columns=0, pitch=0, rowHeight=0, labelWidth=0;
    Rect slot(int row,int col) const {return {panel.x+labelWidth+col*pitch,panel.y+52+row*rowHeight,pitch-4,rowHeight-4};}
    Rect cards[4], buy[3];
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
    const int width=std::min({228,(v.w-60-gap*(n-1))/n,(v.h-190-(count?extra:0))*2/3});
    const int w=n*width+(n-1)*gap+32, h=164+extra+(count?width*3/2:72);
    const int x=v.x+(v.w-w)/2,y=v.y+(v.h-h)/2;
    l.tab={v.x+v.w-130,v.y+18,116,34};
    l.panel={x,y,w,h};
    l.close={x+w-42,y+9,28,26};
    l.collection={x+w-148,y+9,98,26};
    for(int i=0;i<count && i<4;++i) l.cards[i]={x+16+i*(width+gap),y+51,width,width*3/2};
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
struct Face {Id id; std::string title,summary,icon; Rarity rarity; CardTheme theme=CardTheme::Universal;};
inline Face cardFace(const Card& c) {
    const auto* b=runtime::binding(c.effect);
    if(!b) throw std::logic_error("Unbound offer");
    return {c.id,c.name,c.summary.empty()?runtime::describe(*b,c.base):c.summary,b->icon,c.rarity,cardThemeOf(c.pool)};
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
struct Picked {Face face; Frame when;};
// A public projection of committed cards only. Never expose another seat's hand or finances.
inline std::vector<Picked> picked(const HouseState& p,const Catalog& catalog,std::vector<Picked> tactics) {
    for(const auto& g:p.grants) tactics.push_back({cardFace(catalog.at(g.card)),g.start});
    std::stable_sort(tactics.begin(),tactics.end(),[](const Picked& a,const Picked& b){return a.when>b.when;});
    return tactics;
}
struct Collection {
    bool visible=false;
    bool held=false;
    unsigned page=0;
    void open() {visible=true;page=0;}
    void click(const Layout& l,int x,int y,size_t cards) {
        if(l.prevPage.contains(x,y) && page) --page;
        else if(l.nextPage.contains(x,y) && l.columns>0 && (page+1)*l.columns<cards) ++page;
    }
};
struct TargetList {
    unsigned limit=0;
    bool exchange=false,trial=false,mirror=false,copy=false,reforge=false,tutor=false;
    std::vector<Face> options;
};
struct View {
    House house=0;
    Key token=0,version=0,sequence=0;
    unsigned rerolls=0,queued=0;
    bool alt=false;
    int cooldown=0;
    std::int64_t balance=0;
    std::array<std::string,3> disabled;
    std::string buyReadyHint;
    std::vector<Face> cards;
    std::array<TargetList,4> targets;
};
inline View present(const CardSession& game,const Catalog& catalog,House h,std::int64_t cash,const Facts* facts=nullptr) {
    const auto& p=game.view(h);
    View v;
    v.house=h; v.balance=cash; v.sequence=p.lastSequence+1;
    v.version=p.offer.version; v.alt=p.altActive;
    v.queued=unsigned(p.queue.size()); v.rerolls=p.rerolls;
    v.cooldown=int(std::max<Frame>(0,p.buyAfter-game.frame())+14)/15;
    const unsigned buyRounds=game.matchConfig().buyRounds;
    if (buyRounds == 0) {
        v.buyReadyHint.clear();
        for (unsigned i=0;i<3;++i) v.disabled[i]="不可购买";
    } else if (buyRounds == 1) {
        for (unsigned i=0;i<3;++i) {
            if(p.used & (1u<<(unsigned(Source::Buy1)+i))) v.disabled[i]="已购";
            else if(i>0 && !(p.used & (1u<<(unsigned(Source::Buy1)+i-1)))) v.disabled[i]=i==1?"需先购买①":"需先购买②";
            else if(v.cooldown) v.disabled[i]=std::to_string(v.cooldown)+" 秒";
            else if(!facts || !facts->nodes[i]) v.disabled[i]=i==0?"需要 T2":i==1?"需要 T3":"需要 T3.5";
            else if(cash<BuyPrices[i]) v.disabled[i]="资金不足";
        }
    } else {
        const Facts empty{};
        const Facts& f = facts ? *facts : empty;
        v.buyReadyHint = "第 " + std::to_string(p.buyCompletedRounds + 1) + "/" + std::to_string(buyRounds) + " 轮";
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
            if(list.exchange || list.reforge || list.tutor || list.trial || list.mirror || list.copy) {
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
            v.cards.push_back(tacticFace(id,p.queue.front().rarity));
        }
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
    Key selectedToken=0, selectedVersion=0;
    bool targeting=false;
    unsigned page=0;
    std::vector<Id> choices;
    void clear() {selected=-1; targeting=false; page=0; choices.clear();}
    void choose(const TargetList& list,unsigned index) {
        if(index>=list.options.size()) return;
        const auto& id=list.options[index].id;
        auto it=std::find(choices.begin(),choices.end(),id);
        if(it!=choices.end()) choices.erase(it);
        else if(list.limit==1) choices={id};
        else if(choices.size()<list.limit) choices.push_back(id);
    }
    void close() {visible=false; collection={}; clear();}
    void refresh(const View& v) {
        if(v.token!=selectedToken || v.version!=selectedVersion || selected>=int(v.cards.size())) clear();
        if(targeting && selected>=0) {
            const auto& list=v.targets[selected];
            if(!list.limit || page*4>=list.options.size()) {clear();return;}
            for(const auto& id:choices) {
                if(std::none_of(list.options.begin(),list.options.end(),[&](const Face& f){return f.id==id;})) {
                    clear(); return;
                }
            }
        }
    }
    void select(const View& v,int index) {
        if(collection.visible || pending || index<0 || size_t(index)>=v.cards.size()) return;
        clear(); selected=index; selectedToken=v.token; selectedVersion=v.version;
    }
    bool submit(const View& v,Operation op,unsigned arg=0) {
        if(collection.visible || pending) return false;
        refresh(v);
        if(targeting && op!=Operation::Pick) return false;
        if(op==Operation::Buy) {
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
        } else if(op==Operation::Reroll) {
            if(!v.version || !v.rerolls) return false;
        } else if(op!=Operation::Return || !v.alt) return false;
        pending=Intent{v.house,v.sequence,op,v.token,v.version,arg,choices};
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
        if(targeting) {
            const auto& list=v.targets[selected];
            if(l.action.contains(x,y)) clear();
            else if(l.confirm.contains(x,y)) submit(v,Operation::Pick);
            else if(l.buy[0].contains(x,y) && page) --page;
            else if(l.buy[2].contains(x,y) && (page+1)*4<list.options.size()) ++page;
            else for(int i=0;i<4;++i) if(l.option(i).contains(x,y)) choose(list,page*4+i);
            return;
        }
        for(unsigned i=0;i<3;++i)
            if(l.buy[i].contains(x,y)) {submit(v,Operation::Buy,i+1); return;}
        if(l.action.contains(x,y)) submit(v,v.version?Operation::Reroll:Operation::Open);
        else if(l.confirm.contains(x,y)) submit(v,Operation::Pick);
        else if(l.back.contains(x,y)) {
            if(selected>=0) clear(); else submit(v,Operation::Return);
        } else for(int i=0;i<int(v.cards.size());++i) if(l.cards[i].contains(x,y)) select(v,i);
    }
};
} // namespace hex::ui
