// Campaign-only armoured production and mobility. The core owns grant order
// and production multipliers. Store just our projection on each native Foot.
struct MissionUniversal {
private:
    using Key = hex::Key;
    struct Speed {
        std::string model;
        double original = 0, projected = 0;
        bool seen = false;
    };
    std::map<Key,Speed> speeds;

    static bool ready() {
        return gDriver && gCatalog && gHouses.size()==1 && gHouses[0] &&
            gHouses[0]==HouseClass::CurrentPlayer && gHouses[0]->IsHumanPlayer &&
            !gHouses[0]->IsObserver();
    }
    static bool held(const char* id) {
        const auto& grants = gDriver->current().view(0).grants;
        return std::any_of(grants.begin(),grants.end(),[id](const auto& g){return g.card==id;});
    }
    static void limit(bool value) {
        if (gSteel[0]==value) return;
        gSteel[0]=value;
        if (gHouses.size()==1 && gHouses[0]) gHouses[0]->RecheckTechTree=true;
        // Same per-house CanBuild path as the regular SteelTorrent effect.
        // Existing factories remain operational. No shared type is modified.
        if (value) Research::Detail::installBuildLimitChecks();
    }
    struct Bonuses {
        bool heavy=held("HX_U_ARM_11"), logistics=held("HX_U_UNI_05");
        bool prome=held("HX_FL_V1C_05"), kappa=held("HX_PA_ART_02");
        explicit operator bool() const {return heavy || logistics;}

        double project(TechnoClass* u,double original) const {
            if (u->Owner!=gHouses[0] || (!usable(u) && !u->Transporter) ||
                original<=0 || !std::isfinite(original)) return original;
            auto* type=static_cast<UnitTypeClass*>(u->GetTechnoType());
            if (!type) return original;
            // PROME already has a reversible speed witness in MissionForces.
            // It adds the heavy penalty there, using the same native base.
            const std::string_view id=type->ID;
            if (prome && id=="PROME" && missionCardApplies("HX_FL_V1C_05",u)) return original;
            int base=10000, flat=0, extra=0;
            if (heavy && missionCardApplies("HX_U_ARM_11",u))
                base+=gCatalog->at("HX_U_ARM_11").base.v2;
            if (logistics && (type->Harvester || hex::runtime::transport(id)) &&
                missionCardApplies("HX_U_UNI_05",u)) {
                const auto& params=gCatalog->at("HX_U_UNI_05").base;
                if (type->Harvester) flat=params.v1;
                if (hex::runtime::transport(id)) extra=params.v2;
            }
            if (base==10000 && !flat && !extra) return original;
            const auto bp=hex::runtime::speedBP(base,flat,extra,type->Speed);
            const double result=original * (bp/10000.0);
            // Leave an existing native slow to MissionAllies. Never turn our
            // own penalty into the new base of its KTNK speed floor.
            if (kappa && id=="KTNK" && missionCardApplies("HX_PA_ART_02",u))
                return original<=1 ? original : std::max(1.0,result);
            return result;
        }
    };
    static double& speed(TechnoClass* u) {return static_cast<FootClass*>(u)->SpeedMultiplier;}
    static void undo(TechnoClass* u,const Speed& entry) {
        if (u->WhatAmI()==AbstractType::Unit && speed(u)==entry.projected)
            speed(u)=entry.original;
    }

public:
    // Run after every pick, cold restore or resumption of control.
    void refresh() const {limit(ready() && held("HX_U_STR_03"));}
    void revokeIfLost(TechnoClass* u) {
        if (!u || speeds.empty()) return;
        const auto it=speeds.find(u->UniqueID);
        if (it==speeds.end() || (ready() && missionOwned(u) &&
            it->second.model==u->GetTechnoType()->ID)) return;
        undo(u,it->second);
        speeds.erase(it);
    }
    void suspend() {
        limit(false);
        if (speeds.empty()) return;
        for (auto* u:TechnoClass::Array) if (UnitHealth::alive(u)) {
            const auto it=speeds.find(u->UniqueID);
            if (it!=speeds.end()) undo(u,it->second);
        }
        speeds.clear();
    }
    // Runs before KTNK and PROME each frame, including the frame of a new
    // grant. A changed native multiplier supersedes our old projection.
    void tick(hex::Frame) {
        if (!ready()) return;
        const Bonuses bonuses;
        if (!bonuses && speeds.empty()) return;
        for (auto& entry:speeds) entry.second.seen=false;
        for (auto* u:TechnoClass::Array) {
            if (!UnitHealth::alive(u) || u->WhatAmI()!=AbstractType::Unit) continue;
            const auto it=speeds.find(u->UniqueID);
            const double native=it!=speeds.end() && speed(u)==it->second.projected
                ? it->second.original : speed(u);
            const double result=bonuses.project(u,native);
            if (result==native || !std::isfinite(result)) {
                if (it!=speeds.end()) undo(u,it->second);
                continue;
            }
            auto& s=speeds[u->UniqueID];
            s.model=u->GetTechnoType()->ID;
            s.original=native; s.projected=result; s.seen=true;
            speed(u)=result;
        }
        std::erase_if(speeds,[](const auto& item){return !item.second.seen;});
    }

    std::string save() const {
        if (!ready() || speeds.size()>8192) return {};
        const Bonuses bonuses;
        size_t count=0;
        if (bonuses || !speeds.empty()) for (auto* u:TechnoClass::Array) {
            if (!UnitHealth::alive(u) || u->WhatAmI()!=AbstractType::Unit) continue;
            const auto it=speeds.find(u->UniqueID);
            if (it==speeds.end()) {
                if (u->Owner==gHouses[0] && bonuses.project(u,speed(u))!=speed(u)) return {};
                continue;
            }
            const auto& s=it->second;
            if (!u->GetTechnoType() || s.model!=u->GetTechnoType()->ID ||
                !std::isfinite(s.original) || !std::isfinite(s.projected) ||
                s.original==s.projected || s.projected!=speed(u) ||
                bonuses.project(u,s.original)!=s.projected) return {};
            ++count;
        }
        if (count!=speeds.size()) return {};
        std::ostringstream out;
        out.imbue(std::locale::classic());
        out<<"MUV1 "<<count<<'\n';
        for (const auto& [key,s]:speeds)
            out<<key<<' '<<s.model<<' '<<std::bit_cast<std::uint64_t>(s.original)
               <<' '<<std::bit_cast<std::uint64_t>(s.projected)<<'\n';
        return out.str();
    }
    bool load(const std::string& data) {
        if (!ready() || data.empty() || data.size()>1024*1024) return false;
        std::istringstream in(data);
        in.imbue(std::locale::classic());
        std::string tag;
        unsigned count;
        if (!(in>>tag>>count) || tag!="MUV1" || count>8192) return false;
        MissionUniversal temp;
        for (unsigned n=0;n<count;++n) {
            Key key;
            std::uint64_t before,after;
            Speed s;
            if (!(in>>key>>s.model>>before>>after) || !key || s.model.size()>31) return false;
            s.original=std::bit_cast<double>(before);
            s.projected=std::bit_cast<double>(after);
            if (!temp.speeds.emplace(key,std::move(s)).second) return false;
        }
        // Revalidate the already-loaded native world before trusting any
        // saved base or changing the production limit. Never multiply twice.
        if (temp.save()!=data) return false;
        speeds.swap(temp.speeds);
        return true;
    }
};
