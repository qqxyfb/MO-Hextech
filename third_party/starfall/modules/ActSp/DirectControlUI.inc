// Only this file reads local keyboard, selection, camera and pointer state.
// Commands share the ordered, retryable HUD queue used by active skills.
namespace DirectControl {
namespace {
struct Local {
    unsigned generation=0;
    HouseClass* house=nullptr;
    DWORD locked=0, controlled=0;
    unsigned keys=0;
    bool down=false,tap=false;
    Point2D pressed{};
    Input sent;
    int lastAim=-10;
    void clear() {keys=0;down=tap=false;}
} local;

bool battlefield() {
    return Game::IsActive && Unsorted::TacticalActive && Unsorted::ScenarioStarted &&
        !Unsorted::UserInputLocked && ScenarioClass::Instance && !ScenarioClass::Instance->UserInputLocked &&
        DSurface::Composite && TacticalClass::Instance && WWMouseClass::Instance &&
        !MessageListClass::Instance.IsEdit && !Research::expanded;
}
bool targeting() {
    auto& d=DisplayClass::Instance;
    return ActiveHUD::ui.aiming>=0 || ActiveHUD::ui.barAiming>=0 || d.CurrentSWTypeIndex>=0 ||
        d.CurrentBuilding || d.RepairMode || d.SellMode || d.PlaceBeaconMode || d.PowerToggleMode || d.PlanningMode;
}
TechnoClass* selected() {
    auto& objects=ObjectClass::CurrentObjects;
    return objects.Count==1 ? abstract_cast<TechnoClass*>(objects.Items[0]) : nullptr;
}
void selectOnly(TechnoClass* u) {
    if(selected()==u) return;
    MapClass::UnselectAll();
    u->Select();
}
void send(const Input& next) {
    if(next==local.sent) return;
    ActiveHUD::syncLocalState();
    ActiveHUD::ui.unsent.emplace_back(local.house->ArrayIndex,EventType::Place,
        static_cast<AbstractType>(tag|next.flags),int(next.unit),int(next.target),next.cell);
    ActiveHUD::synchronize();
    local.sent=next;
}
void switchTo(DWORD id) {
    if(local.controlled==id) return;
    if(local.controlled) send({local.controlled});
    local.clear();local.controlled=id;local.lastAim=-10;
    if(id) send({id,0,Active});
}
bool overHUD(Point2D p);
bool keyEvent(unsigned k,bool down,const Point2D* cursor=nullptr) {
    if(types.empty() || !local.house || local.house!=HouseClass::CurrentPlayer || local.generation!=ActiveSkills::generation) return false;
    const auto& keys=playerBindings().codes;
    const unsigned bit=k==keys[Bindings::MoveUp]?Up:k==keys[Bindings::MoveDown]?Down:
        k==keys[Bindings::MoveLeft]?Left:k==keys[Bindings::MoveRight]?Right:0;
    if(!down) {
        local.keys&=~bit;
        if(k==keys[Bindings::Shoot]) local.down=false;
        return false;
    }
    if(!battlefield() || targeting() || (cursor && overHUD(*cursor))) return false;
    const bool toggle=k==keys[Bindings::Toggle];
    if(toggle || (k==VK_ESCAPE && local.controlled)) {
        if(local.controlled) {
            if(local.locked) return toggle;
            switchTo(0);return true;
        }
        auto u=selected();auto opt=eligible(u,local.house);
        if(!opt || !opt->drive || local.locked) return false;
        switchTo(u->UniqueID);return true;
    }
    if(!local.controlled) return false;
    if(k==keys[Bindings::Shoot]) {
        auto opt=eligible(resolve(local.controlled),local.house);
        if(!opt || !opt->aim) return false;
        auto point=cursor?*cursor:WWMouseClass::Instance->XY1;
        if(!cursor && overHUD(point)) return false;
        local.down=local.tap=true;local.pressed=point;
        return true;
    }
    if(!bit) return false;
    local.keys|=bit;
    return true;
}
bool buttonDown(Point2D point,unsigned button) {
    if(keyEvent(button,true,&point)) return true;
    // Keep ordinary map orders out of mouse-aim mode, even if fire was rebound.
    if(button==VK_MBUTTON || !local.controlled || !battlefield() || targeting() || !inside(DSurface::ViewBounds,point)) return false;
    auto opt=eligible(resolve(local.controlled),local.house);
    return opt && opt->aim;
}
bool overHUD(Point2D p) {
    if(!inside(DSurface::ViewBounds,p) || (visible() && hitTest(layout(),p)>=0)) return true;
    if(!ActiveHUD::available()) return false;
    if(ActiveHUD::Bar::hit(p)>=0) return true;
    auto first=ActiveHUD::button(0);
    if(p.Y<first.Y || p.Y>=first.Y+first.Height) return false;
    return ActiveHUD::hitButton(ActiveHUD::groups(),p)!=ActiveHUD::nothing;
}
void sample(const Options& opt,bool enabled) {
    Input next{local.controlled,0,Active|local.keys};
    auto frame=int(Unsorted::CurrentFrame);
    if(enabled && opt.aim) {
        auto p=local.tap?local.pressed:WWMouseClass::Instance->XY1;
        if(!overHUD(p)) {
            auto hit=ActiveHUD::pick(p);
            if(MapClass::Instance.IsWithinUsableArea(hit.cell,false)) {
                next.cell=hit.cell;
                next.flags|=Aim;
                if(hit.unit && hit.unit->Owner && !local.house->IsAlliedWith(hit.unit->Owner)) next.target=hit.unit->UniqueID;
                if((local.down || local.tap) && (!hit.unit || next.target)) next.flags|=Fire;
            }
        }
    }
    local.tap=false;
    if(next.flags==local.sent.flags && frame-local.lastAim<3) return;
    if(next!=local.sent) {send(next);local.lastAim=frame;}
}
}
bool controlling() {
    return local.controlled && local.house==HouseClass::CurrentPlayer && local.generation==ActiveSkills::generation;
}
void localFrame() {
    auto h=HouseClass::CurrentPlayer;
    if(!h || h->IsObserver() || h->Defeated) {local={};return;}
    if(local.generation!=ActiveSkills::generation || local.house!=h) {
        local={};local.house=h;local.generation=ActiveSkills::generation;selectionDirty=true;
        if(auto it=states.find(h->ArrayIndex);it!=states.end()) {
            local.controlled=it->second.input.unit;
            local.sent=it->second.input;
            auto u=resolve(local.controlled);
            if(auto cfg=eligible(u,h)) {
                if(cfg->lock) local.locked=local.controlled;
                selectOnly(u);
            }
        }
    }
    ActiveHUD::synchronize();
    auto unit=resolve(local.locked);
    auto opt=eligible(unit,h);
    if(!opt || !opt->lock) {
        if(local.locked) {local.locked=0;selectionDirty=true;switchTo(0);}
        unit=nullptr;
        if(hasLocks && (selectionDirty || Unsorted::CurrentFrame%30==0)) {
            selectionDirty=false;
            for(auto candidate:TechnoClass::Array) {
                if(!candidate || candidate->Owner!=h) continue;
                auto cfg=eligible(candidate,h);
                if(cfg && cfg->lock && (!unit || candidate->UniqueID<unit->UniqueID)) {
                    unit=candidate;opt=cfg;
                }
            }
            if(unit) local.locked=unit->UniqueID;
        }
    }
    bool enabled=battlefield() && !targeting();
    if(unit) {
        if(enabled) selectOnly(unit);
        switchTo(opt->drive?unit->UniqueID:0);
    } else if(local.controlled) {
        unit=resolve(local.controlled);opt=eligible(unit,h);
        if(!opt || !opt->drive || (enabled && unit!=selected())) {
            switchTo(0);return;
        }
    }
    if(!unit) return;
    const bool acceptsInput=enabled && ActiveSkills::readyCaster(unit,h);
    if(!acceptsInput) local.clear();
    if(enabled && (opt->camera || (local.controlled && follow))) {
        auto coords=unit->GetRenderCoords();
        TacticalClass::Instance->SetTacticalPosition(&coords);
    }
    if(local.controlled) sample(*opt,acceptsInput);
}
}
