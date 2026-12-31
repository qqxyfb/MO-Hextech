// Included in HexRuntime's private namespace. Starfall serializes the actual
// health pools. We own only the extra points contributed by the player's cards.
struct MissionHealth {
private:
    struct Contribution {
        int points;
        bool seen;
    };
    using Contributions = std::map<DWORD, Contribution>;
    Contributions applied;

    static bool ready() {
        return gDriver && gCatalog && gHouses.size() == 1 && gLocal == 0 && gHouses[0];
    }

    struct Bonuses {
        struct Profile {
            int ceiling = 10000;
            std::vector<std::pair<const hex::Card*, int>> modifiers;
        };
        std::vector<const hex::Card*> held;
        std::unordered_map<TechnoTypeClass*, Profile> cache;

        Bonuses() {
            for (const auto& grant : gDriver->current().view(gLocal).grants) {
                const auto& card = gCatalog->at(grant.card);
                if (card.effect == hex::Effect::InfantryHealth ||
                    card.effect == hex::Effect::VehicleHealth || card.effect == hex::Effect::Heavy ||
                    card.effect == hex::Effect::AircraftHealth ||
                    (card.effect == hex::Effect::Data && card.healthBP > 10000 && !card.target.models.empty()))
                    held.push_back(&card);
            }
        }
        Profile describe(TechnoTypeClass* type) const {
            Profile profile;
            const auto category = categoryOf(type);
            if (category != hex::Category::Infantry && category != hex::Category::Vehicle &&
                category != hex::Category::Aircraft) return profile;
            const auto tags = productTags(gLocal, type);
            const auto traits = hex::productTraits(category, tags);
            for (auto* card : held) {
                if (!card->target.matches(type->ID, traits)) continue;
                int add = card->healthBP - 10000;
                if ((card->effect == hex::Effect::InfantryHealth && category == hex::Category::Infantry) ||
                    (card->effect == hex::Effect::AircraftHealth && category == hex::Category::Aircraft) ||
                    ((card->effect == hex::Effect::Heavy || card->effect == hex::Effect::VehicleHealth) &&
                     category == hex::Category::Vehicle))
                    add += card->base.v1;
                if (add > 0) profile.modifiers.emplace_back(card, add);
            }
            if (!profile.modifiers.empty())
                profile.ceiling = gDriver->current().query(gLocal, category, type->ID, nullptr, tags).healthBP;
            return profile;
        }
        int points(TechnoClass* unit) {
            if (held.empty() || !missionOwned(unit) || ((!unit->IsOnMap || unit->InLimbo) && !unit->Transporter))
                return 0;
            auto* type = unit->GetTechnoType();
            if (!type || type->Strength <= 0) return 0;
            auto [it, inserted] = cache.try_emplace(type);
            if (inserted) it->second = describe(type);
            // A mission can protect a particular object or allow a different
            // subset for a generic and a model-specific grant. Never cache
            // these decisions by type or apply the whole seat's health bonus.
            std::int64_t bp = 10000;
            for (const auto& [card, add] : it->second.modifiers)
                if (missionCardApplies(card->id, unit)) bp += add;
            const auto target = std::int64_t(type->Strength) *
                std::min<std::int64_t>(bp, it->second.ceiling) / 10000;
            return target > type->Strength && target <= INT_MAX ? int(target) - type->Strength : 0;
        }
    };

    // Preserve native/map changes and any unrelated Starfall point modifiers.
    // Round to the nearest hit point so a transfer out and back cannot chip
    // away at a wounded unit. Never resurrect a dead unit or edit shared types.
    static bool resize(TechnoClass* unit, int before, int after) {
        const auto* type = unit->GetTechnoType();
        if (!type || type->Strength <= 0 || !UnitHealth::alive(unit)) return false;
        const int strength = type->Strength;
        const auto hp = UnitHealth::read(unit, strength);
        const auto target = std::int64_t(hp.maximum) - before + after;
        if (hp.maximum <= 0 || target < 1 || target > INT_MAX) return false;
        const int maximum = static_cast<int>(target);
        const int current = static_cast<int>(std::clamp<std::int64_t>(
            (std::int64_t(hp.current) * maximum + hp.maximum / 2) / hp.maximum, 1, maximum));
        if (!after && maximum == strength) {
            UnitHealth::pools.erase(unit->UniqueID);
            unit->Health = unit->EstimatedHealth = current;
        } else {
            auto& pool = UnitHealth::pools[unit->UniqueID];
            pool.base = strength;
            pool.maximum = maximum;
            pool.set(unit, current);
        }
        unit->MarkForRedraw();
        return true;
    }

    // Derive a canonical witness from the already-restored world. Matching
    // bytes validates both directions (including missing/extra units), without
    // treating a save-supplied ID, model, count or hit point as authoritative.
    static std::string snapshot(Contributions& expected) {
        if (!ready()) return {};
        Bonuses bonuses;
        std::map<DWORD, TechnoClass*> units;
        for (auto* unit : TechnoClass::Array) {
            if (!UnitHealth::alive(unit)) continue;
            const int points = bonuses.points(unit);
            if (!points) continue;
            if (units.size() >= 32768 || !units.emplace(unit->UniqueID, unit).second) return {};
            expected.emplace(unit->UniqueID, Contribution{points, true});
        }
        std::string data = "MHP\1";
        auto word = [&](std::uint32_t n) {
            for (unsigned shift = 0; shift < 32; shift += 8)
                data.push_back(static_cast<char>((n >> shift) & 0xff));
        };
        word(static_cast<std::uint32_t>(units.size()));
        for (const auto& [id, unit] : units) {
            auto* type = unit->GetTechnoType();
            const auto* pool = UnitHealth::find(id);
            const int points = expected.at(id).points;
            if (!pool || pool->base != type->Strength || pool->maximum <= points ||
                pool->current < 1 || pool->current > pool->maximum || pool->native != unit->Health ||
                pool->native != pool->project(pool->current)) return {};
            const std::string_view model(type->ID);
            if (model.empty() || model.size() > 31) return {};
            word(id);
            word(static_cast<std::uint32_t>(categoryOf(type)));
            word(static_cast<std::uint32_t>(model.size()));
            data.append(model);
            word(unit->Owner->ArrayIndex);
            word(unit->Transporter ? unit->Transporter->UniqueID : 0);
            word(points);
            word(pool->base);
            word(pool->maximum);
            word(pool->current);
            word(pool->native);
        }
        return data;
    }

public:
    void apply() {
        if (!ready()) return;
        Bonuses bonuses;
        if (applied.empty() && bonuses.held.empty()) return;
        for (auto& entry : applied) entry.second.seen = false;
        for (auto* unit : TechnoClass::Array) {
            if (!UnitHealth::alive(unit)) continue;
            const int after = bonuses.points(unit);
            const auto it = applied.find(unit->UniqueID);
            const int before = it == applied.end() ? 0 : it->second.points;
            if (before != after && !resize(unit, before, after)) {
                if (before) it->second.seen = true;
                continue;
            }
            if (after) applied[unit->UniqueID] = {after, true};
        }
        // Starfall owns destruction of the corresponding pool on native UnInit.
        std::erase_if(applied, [](const auto& entry) { return !entry.second.seen; });
    }

    // Ownership changes and damage can happen in the same frame.
    void revokeIfLost(TechnoClass* unit) {
        if (applied.empty() || !UnitHealth::alive(unit)) return;
        const auto it = applied.find(unit->UniqueID);
        if (it != applied.end() && !missionOwned(unit) && resize(unit, it->second.points, 0))
            applied.erase(it);
    }

    std::string save() const {
        Contributions expected;
        const auto data = snapshot(expected);
        if (expected.size() != applied.size()) return {};
        for (const auto& [id, item] : expected) {
            const auto it = applied.find(id);
            if (it == applied.end() || it->second.points != item.points) return {};
        }
        return data;
    }

    bool load(const std::string& data) {
        Contributions restored;
        if (data.empty() || snapshot(restored) != data) return false;
        applied.swap(restored);
        return true;
    }
};
