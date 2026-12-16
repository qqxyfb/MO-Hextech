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
    Rect panel, tab, close, action, back, confirm, collection, prevSeat, nextSeat, prevPage, nextPage;
    Rect cards[4], buy[3];
};
inline Layout layout(Rect v,int count) {
    Layout l{};
    const int n=std::clamp(count,3,4);
    const int gap=v.w<800?8:14;
    const int width=std::min({228,(v.w-60-gap*(n-1))/n,(v.h-190)*2/3});
    const int w=n*width+(n-1)*gap+32, h=164+(count?width*3/2:72);
    const int x=v.x+(v.w-w)/2,y=v.y+(v.h-h)/2;
    l.tab={v.x+v.w-130,v.y+18,116,34};
    l.panel={x,y,w,h};
    l.close={x+w-42,y+9,28,26};
    l.collection={x+w-148,y+9,98,26};
    l.prevSeat={x+16,y+h-94,84,30};
    l.nextSeat={x+106,y+h-94,84,30};
    l.prevPage={x+w-190,y+h-94,84,30};
    l.nextPage={x+w-100,y+h-94,84,30};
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
inline Face cardFace(const Card& c,bool upgraded=false) {
    const auto* b=runtime::binding(c.effect);
    if(!b || c.deferred) throw std::logic_error("Unbound offer");
    return {c.id,c.name+(upgraded?" ★":""),runtime::describe(*b,upgraded?c.up:c.base),b->icon,c.rarity};
}
inline Face reconFace(const Id& id,Rarity tier) {
    static const char* names[]={"北","东北","东","东南","南","西南","西","西北"};
    const int sector=id.at(2)-'1';
    return {id,std::string(names[sector])+"向侦察",
        "探查该方向 7 格区域，持续 "+std::to_string(reconSeconds(sector,tier))+" 秒。","侦",tier};
}
struct Picked {Face face; Frame when;};
// A public projection of committed cards only. Never expose another seat's hand or finances.
inline std::vector<Picked> picked(const HouseState& p,const Catalog& catalog,std::vector<Picked> tactics) {
    for(const auto& g:p.grants) tactics.push_back({cardFace(catalog.at(g.card),g.upgraded),g.start});
    std::stable_sort(tactics.begin(),tactics.end(),[](const Picked& a,const Picked& b){return a.when>b.when;});
    return tactics;
}
struct Collection {
    bool visible=false;
    unsigned seat=0,page=0;
    void open(House h) {visible=true;seat=h;page=0;}
    void click(const Layout& l,int x,int y,unsigned seats,size_t cards) {
        if(!seats) return;
        if(l.prevSeat.contains(x,y) || l.nextSeat.contains(x,y)) {
            seat=(seat+(l.prevSeat.contains(x,y)?seats-1:1))%seats;
            page=0;
        } else if(l.prevPage.contains(x,y) && page) --page;
        else if(l.nextPage.contains(x,y) && (page+1)*3<cards) ++page;
    }
};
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
            v.cards.push_back(cardFace(catalog.at(id)));
        } else {
            v.cards.push_back(reconFace(id,p.queue.front().rarity));
        }
    }
    return v;
}

// Input tickets pin the exact hand that was presented, even when the next
// simulation tick changes seats, advances the queue or repairs a stale slot.
struct Controller {
    Collection collection;
    bool visible=false;
    int selected=-1;
    std::optional<Intent> pending;
    Key selectedToken=0, selectedVersion=0;
    void clear() {selected=-1;}
    void close() {visible=false; collection.visible=false; clear();}
    void refresh(const View& v) {
        if(v.token!=selectedToken || v.version!=selectedVersion) clear();
    }
    void select(const View& v,int index) {
        if(collection.visible || pending || index<0 || size_t(index)>=v.cards.size()) return;
        selected=index; selectedToken=v.token; selectedVersion=v.version;
    }
    bool submit(const View& v,Operation op,unsigned arg=0) {
        if(collection.visible || pending) return false;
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
    void click(const View& v,const Layout& l,int x,int y,unsigned seats=1,size_t cards=0) {
        if(pending) return;
        if(l.close.contains(x,y)) {close(); return;}
        if(l.collection.contains(x,y)) {
            if(collection.visible) collection.visible=false;
            else collection.open(v.house);
            return;
        }
        if(collection.visible) {collection.click(l,x,y,seats,cards);return;}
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
