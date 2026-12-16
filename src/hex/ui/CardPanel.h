#pragma once
#include "hex/integration/RuntimeRules.h"
#include <optional>
#include <stdexcept>

namespace hex::ui {
struct Rect {
    int x=0,y=0,w=0,h=0;
    bool contains(int px,int py) const {return px>=x && px<x+w && py>=y && py<y+h;}
};
struct Layout {
    Rect panel, tab, close, action, back, confirm;
    Rect cards[4], buy[3];
};
inline Layout layout(Rect v,int count) {
    Layout l{};
    const int n=std::clamp(count,3,4);
    const int gap=v.w<800?8:14;
    const int width=std::min({228,(v.w-60-gap*(n-1))/n,(v.h-190)*2/3});
    const int w=n*width+(n-1)*gap+32, h=164+(count?width*3/2:0);
    const int x=v.x+(v.w-w)/2,y=v.y+(v.h-h)/2;
    l.tab={v.x+v.w-130,v.y+18,116,34};
    l.panel={x,y,w,h};
    l.close={x+w-42,y+9,28,26};
    for(int i=0;i<count && i<4;++i) l.cards[i]={x+16+i*(width+gap),y+51,width,width*3/2};
    const int row=y+h-100;
    l.action={x+16,row,132,30};
    l.back={x+154,row,94,30};
    l.confirm={x+w-150,row,134,30};
    const int bw=(w-44)/3;
    for(int i=0;i<3;++i) l.buy[i]={x+16+i*(bw+6),row+38,bw,30};
    return l;
}
struct Face {Id id; std::string title,summary,icon; Rarity rarity;};
struct View {
    House house=0;
    Key token=0,version=0,sequence=0;
    unsigned rerolls=0,queued=0;
    bool alt=false;
    int cooldown=0;
    std::int64_t balance=0;
    std::array<std::string,3> disabled;
    std::vector<Face> cards;
};
inline View present(const CardSession& game,const Catalog& catalog,House h,std::int64_t cash) {
    const auto& p=game.view(h);
    View v;
    v.house=h; v.balance=cash; v.sequence=p.lastSequence+1;
    v.version=p.offer.version; v.alt=p.altActive;
    v.queued=unsigned(p.queue.size()); v.rerolls=p.rerolls;
    v.cooldown=int(std::max<Frame>(0,p.buyAfter-game.frame())+14)/15;
    for (unsigned i=0;i<3;++i) {
        if(p.used & (1u<<(unsigned(Source::Buy1)+i))) v.disabled[i]="已购";
        else if(v.cooldown) v.disabled[i]=std::to_string(v.cooldown)+" 秒";
        else if(cash<BuyPrices[i]) v.disabled[i]="资金不足";
    }
    if(p.queue.empty()) return v;
    v.token=p.queue.front().id;
    for(const auto& id:p.offer.choices) {
        if(catalog.all().count(id)) {
            const auto& card=catalog.at(id);
            const auto* b=runtime::binding(card.effect);
            if(!b || card.deferred) throw std::logic_error("Unbound offer");
            v.cards.push_back({id, card.name, runtime::describe(*b,card.base), b->icon,card.rarity});
        } else {
            static const char* names[]={"北","东北","东","东南","南","西南","西","西北"};
            const int sector=id.at(2)-'1';
            const auto tier=p.queue.front().rarity;
            v.cards.push_back({id,std::string(names[sector])+"向侦察",
                "揭示出生点与该方向区域。区域视野持续 "+std::to_string(reconSeconds(sector,tier))+" 秒。","侦",tier});
        }
    }
    return v;
}

// Input tickets pin the exact hand that was presented, even when the next
// simulation tick changes seats, advances the queue or repairs a stale slot.
struct Controller {
    bool visible=false;
    int selected=-1;
    std::optional<Intent> pending;
    Key selectedToken=0, selectedVersion=0;
    void clear() {selected=-1;}
    void close() {visible=false; clear();}
    void refresh(const View& v) {
        if(v.token!=selectedToken || v.version!=selectedVersion) clear();
    }
    void select(const View& v,int index) {
        if(pending || index<0 || size_t(index)>=v.cards.size()) return;
        selected=index; selectedToken=v.token; selectedVersion=v.version;
    }
    bool submit(const View& v,Operation op,unsigned arg=0) {
        if(pending) return false;
        refresh(v);
        if(op==Operation::Buy) {
            if(arg<1 || arg>3 || !v.disabled[arg-1].empty()) return false;
        } else if(op==Operation::Open) {
            if(!v.token || v.version) return false;
        } else if(op==Operation::Pick) {
            if(selected<0 || size_t(selected)>=v.cards.size()) return false;
            arg=unsigned(selected);
        } else if(op==Operation::Reroll) {
            if(!v.version || !v.rerolls) return false;
        } else if(op!=Operation::Return || !v.alt) return false;
        pending=Intent{v.house,v.sequence,op,v.token,v.version,arg,{}};
        clear();
        return true;
    }
    void click(const View& v,const Layout& l,int x,int y) {
        if(pending) return;
        if(l.close.contains(x,y)) {close(); return;}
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
