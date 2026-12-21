// Piggyback on the normal passive state pass. No extra map walk or timer sampling.
namespace StatusHUD {
struct Source {const Skill* skill;bool active;};
struct Candidate {
    TechnoClass* unit=nullptr;
    std::vector<Source> sources;
    std::vector<size_t> iconOrder;
    size_t used=0;
    bool selectionOnly=true;
    unsigned stamp=0;
    int lift=0;
    RectangleStruct iconArea{};
};
std::map<DWORD,Candidate> rows;
unsigned stamp=0;
void collect(TechnoClass* unit,const Skill& s,bool active) {
    auto& item=rows[unit->UniqueID];
    if(item.stamp!=stamp) {
        item.stamp=stamp;
        item.unit=unit;
        item.used=0;
        item.selectionOnly=true;
    }
    const auto& config=*s.status;
    if((active || config.owned) && !config.icon.empty() && config.buff.display!=Display::Selected)
        item.selectionOnly=false;
    if(item.used==item.sources.size()) {
        item.iconOrder.clear();
        item.sources.push_back({&s,active});
    } else {
        auto& slot=item.sources[item.used];
        if(slot.skill!=&s) item.iconOrder.clear();
        slot={&s,active};
    }
    ++item.used;
}
void retain(DWORD uid) {
    if(auto it=rows.find(uid);it!=rows.end()) it->second.stamp=stamp;
}
void finish() {
    for(auto it=rows.begin();it!=rows.end();) {
        auto& item=it->second;
        if(item.stamp!=stamp) {it=rows.erase(it);continue;}
        if(item.sources.size()!=item.used) {
            item.sources.resize(item.used);
            item.iconOrder.clear();
        }
        ++it;
    }
}
int lift(DWORD uid) {
    auto it=rows.find(uid);
    return it==rows.end()?0:it->second.lift;
}
bool visibleTo(const Style& s,TechnoClass* u,HouseClass* viewer) {
    return viewer->IsObserver() || viewer==u->Owner || s.audience==Audience::All ||
        (s.audience==Audience::Allies && u->Owner && viewer->IsAlliedWith(u->Owner));
}
bool showBadge(const Style& s,TechnoClass* u,HouseClass* viewer,bool hover) {
    if(!visibleTo(s,u,viewer)) return false;
    switch(s.display) {
    case Display::Selected:return u->IsSelected;
    case Display::Hover:return hover;
    case Display::SelectedOrHover:return hover || u->IsSelected;
    default:return true;
    }
}
void draw() {
    auto viewer=HouseClass::CurrentPlayer;
    if(rows.empty() || !viewer || !DSurface::Temp || !TacticalClass::Instance) return;
    Row row;
    for(auto& [uid,item]:rows) {
        auto u=item.unit;
        auto previousIcons=item.iconArea;
        item.iconArea={};
        item.lift=0;
        if(item.selectionOnly && !u->IsSelected) continue;
        Point2D p;
        if(!ArtSp::TipsLabel::project(u,viewer,p)) continue;
        bool hover=!item.selectionOnly && (u->IsMouseHovering || ArtSp::Status::overIcons(p,previousIcons,u->WhatAmI()==AbstractType::Building));
        row.bar=row.number=nullptr;row.badges.clear();row.extra=0;
        // Only the source list determines priority. Active state, visibility and
        // counters stay live. Keep the original order for tied bars and numbers.
        if(item.iconOrder.empty()) {
            for(size_t i=0;i<item.sources.size();++i)
                if(!item.sources[i].skill->status->icon.empty()) item.iconOrder.push_back(i);
            if(item.iconOrder.size()>1) std::stable_sort(item.iconOrder.begin(),item.iconOrder.end(),[&](size_t a,size_t b){
                return item.sources[a].skill->status->buff.priority>item.sources[b].skill->status->buff.priority;
            });
        }
        for(auto i:item.iconOrder) {
            const auto& source=item.sources[i];
            const auto& c=*source.skill->status;
            if((!source.active && !c.owned) || c.icon.empty() || !showBadge(c.buff,u,viewer,hover)) continue;
            if(row.badges.size()>=size_t(defaults.maxCount)) {++row.extra;continue;}
            const auto& id=source.skill->id;
            auto time=timer(uid,id);
            row.badges.push_back({&c,heldUnitStacks(u,id,GrantRead::Snapshot),time.duration,time.remaining(Unsorted::CurrentFrame)});
        }
        auto eval=[&](const ConfigFormula& f,const string& id) {
            return stateFormulaValue(f,u,nullptr,UnitHealth::snapshot(u),id,true);
        };
        if(u->IsSelected) for(auto& source:item.sources) {
            if(!source.active) continue;
            const auto& id=source.skill->id;
            const auto& c=*source.skill->status;
            if(!c.value.expression.empty() && (!row.bar || c.bar.priority>row.bar->bar.priority) && visibleTo(c.bar,u,viewer)) {
                auto v=eval(c.value,id);
                auto m=c.maximum.expression.empty()?std::optional<double>{100}:eval(c.maximum,id);
                if(v && m && *m>0) {row.bar=&c;row.ratio=std::clamp(*v / *m,0.,1.);}
            }
            if(!c.digits.expression.empty() && (!row.number || c.number.priority>row.number->number.priority) && visibleTo(c.number,u,viewer)) {
                if(auto v=eval(c.digits,id)) {
                    row.number=&c;
                    row.digits=int(std::clamp(std::floor(*v),double(INT_MIN),double(INT_MAX)));
                }
            }
        }
        if(!row.bar && !row.number && row.badges.empty()) continue;
        item.lift=ArtSp::Status::paint(defaults,row,p,u,item.iconArea);
    }
    ArtSp::Status::drawTooltip();
}
}
