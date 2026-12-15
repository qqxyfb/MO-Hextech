#include "hex/catalog/Catalog.h"
#include <algorithm>
#include <functional>
#include <set>
#include <stdexcept>

namespace hex {
namespace {
std::string trim(const std::string& s) {
    auto first = s.find_first_not_of(" \t\r");
    return first == s.npos ? "" : s.substr(first, s.find_last_not_of(" \t\r") - first + 1);
}
std::vector<Id> refs(const std::string& s) {
    std::vector<Id> ids;
    for (size_t start = 0; start < s.size();) {
        auto sep = s.find(',', start);
        ids.push_back(trim(s.substr(start, sep - start)));
        if (sep == s.npos) break;
        start = sep + 1;
    }
    return ids;
}
const std::map<std::string,Effect> handlers{
    {"Allowance",Effect::Allowance}, {"Discount",Effect::Discount},
    {"InfantryHealth",Effect::InfantryHealth}, {"VehicleHealth",Effect::VehicleHealth},
    {"Intuition",Effect::Intuition}, {"Blitz",Effect::Blitz}, {"Heavy",Effect::Heavy},
    {"Mantis",Effect::Mantis}, {"Debt",Effect::Debt}, {"Bonds",Effect::Bonds},
    {"Immortal",Effect::Immortal}, {"Master",Effect::Master}
};
} // namespace

Catalog Catalog::parse(std::istream& ini) {
    Catalog out;
    using Fields = std::map<std::string,std::string>;
    std::map<Id,Fields> sections;
    std::string line, id;
    int number = 0;
    while (std::getline(ini, line)) {
        if (++number == 1 && line.compare(0,3,"\xef\xbb\xbf") == 0) line.erase(0,3);
        line = trim(line.substr(0,line.find(';')));
        if (line.empty()) continue;
        if (line.front() == '[' && line.back() == ']') {
            id = line.substr(1,line.size()-2);
            if (id.find("HX_U_") != 0 || id.size() > 64 ||
                id.find_first_not_of("ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_") != id.npos ||
                !sections.emplace(id, Fields{}).second)
                throw std::invalid_argument("Invalid or duplicate section " + id);
            continue;
        }
        auto pos = line.find('=');
        if (id.empty() || pos == line.npos || trim(line.substr(pos+1)).empty() ||
            !sections.at(id).emplace(trim(line.substr(0,pos)), trim(line.substr(pos+1))).second)
            throw std::invalid_argument("Invalid field at line " + std::to_string(number));
    }
    if (ini.bad() || sections.empty()) throw std::invalid_argument("Cannot read card catalog");
    out.fingerprint_ = 2166136261u;
    auto hash = [&](const std::string& text) {
        for (unsigned char ch : text) out.fingerprint_ = (out.fingerprint_ ^ ch) * 16777619u;
        out.fingerprint_ *= 16777619u;
    };
    std::set<std::string> names;
    std::set<Effect> used;
    for (auto& entry : sections) {
        auto& f = entry.second;
        Card c;
        c.id = entry.first;
        hash(c.id);
        for (const auto& pair : f) {
            static const std::set<std::string> known{"Name","Rarity","Effect","Weight","Early",
                "BranchOf","ExcludeGroup","Prereq","PrereqAny","EvolveFrom"};
            if (!known.count(pair.first)) throw std::invalid_argument("Unknown field " + pair.first);
            hash(pair.first);
            hash(pair.second);
        }
        c.name = f["Name"];
        if (c.name.empty() || !names.insert(c.name).second || !handlers.count(f["Effect"]))
            throw std::invalid_argument("Missing name, duplicate name or unknown effect in " + c.id);
        c.effect = handlers.at(f["Effect"]);
        if (!used.insert(c.effect).second) throw std::invalid_argument("Duplicate handler " + c.id);
        if (f["Rarity"] == "Common") c.rarity = Rarity::Common;
        else if (f["Rarity"] == "Rare") c.rarity = Rarity::Rare;
        else if (f["Rarity"] == "Prismatic") c.rarity = Rarity::Prismatic;
        else throw std::invalid_argument("Invalid rarity " + c.id);
        if (f.count("Weight")) {
            auto w = f.at("Weight");
            if (w.size() > 5 || w.find_first_not_of("0123456789") != w.npos || std::stoi(w) == 0)
                throw std::invalid_argument("Invalid weight " + c.id);
            c.weight = std::stoi(w);
        }
        if (f.count("Early") && f.at("Early") != "1" && f.at("Early") != "0")
            throw std::invalid_argument("Invalid Early " + c.id);
        c.early = f["Early"] == "1";
        c.group = f["ExcludeGroup"];
        c.branch = f["BranchOf"];
        c.all = refs(f["Prereq"]);
        c.any = refs(f["PrereqAny"]);
        c.evolves = f["EvolveFrom"];
        out.cards_.emplace(c.id,c);
    }
    std::set<Id> visiting, checked;
    std::function<void(const Id&)> visit = [&](const Id& key) {
        if (checked.count(key)) return;
        if (!visiting.insert(key).second) throw std::invalid_argument("Prerequisite cycle " + key);
        const auto& c = out.at(key);
        if (!c.branch.empty() && (key == c.branch || !out.all().count(c.branch)))
            throw std::invalid_argument("Bad recommendation " + key);
        if (!c.evolves.empty() && std::find(c.all.begin(), c.all.end(), c.evolves) == c.all.end())
            throw std::invalid_argument("Missing evolution prerequisite " + key);
        std::set<Id> groups;
        if (!c.group.empty()) groups.insert(c.group);
        for (const auto& ref : c.all) {
            if (!out.all().count(ref)) throw std::invalid_argument("Unknown prerequisite " + ref);
            const auto& g = out.at(ref).group;
            if (!g.empty() && !groups.insert(g).second) throw std::invalid_argument("Exclusive chain " + key);
            visit(ref);
        }
        for (const auto& ref : c.any) {
            if (!out.all().count(ref)) throw std::invalid_argument("Unknown alternative " + ref);
            visit(ref);
        }
        visiting.erase(key);
        checked.insert(key);
    };
    for (const auto& pair : out.all()) visit(pair.first);
    return out;
}
} // namespace hex
