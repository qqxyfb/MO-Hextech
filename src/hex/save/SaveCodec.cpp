#include "hex/core/CardSession.h"
#include <algorithm>
#include <locale>
#include <sstream>

namespace hex {
namespace {
Key checksum(const std::string& s) {
    Key value = 2166136261u;
    for (unsigned char c : s) value = (value ^ c) * 16777619u;
    return value;
}
bool tactic(const Id& code) {
    return code.size()==3 && code[0]=='B' && code[1]=='0' && code[2]>='1' && code[2]<='8';
}
} // namespace

std::string CardSession::save() const {
    if (players_.empty()) return {};
    std::ostringstream s;
    s.imbue(std::locale::classic());
    s << "HX1 " << rules_->fingerprint() << ' ' << players_.size() << ' '
      << match_.noBases << ' ' << match_.infantryOnly << ' ' << frame_ << ' '
      << nextToken_ << ' ' << nextGrant_ << ' ' << rng_ << '\n';
    for (const auto& p : players_) {
        s << p.lastSequence << ' ' << p.used << ' ' << p.buyAfter << ' '
          << p.flexUsed << ' ' << p.sent << ' ' << p.received << ' ' << p.rerolls << ' '
          << (p.previousTactic.empty() ? "-" : p.previousTactic) << '\n';
        for (auto start : p.since) s << start << ' ';
        s << p.queue.size() << '\n';
        for (const auto& t : p.queue)
            s << t.id << ' ' << unsigned(t.source) << ' ' << unsigned(t.rarity) << ' ' << t.origin << '\n';
        s << p.offer.version << ' ' << p.offer.choices.size();
        for (const auto& id : p.offer.choices) s << ' ' << id;
        s << '\n' << p.grants.size() << '\n';
        for (const auto& g : p.grants) s << g.id << ' ' << g.card << ' ' << g.start << '\n';
        s << p.debtExpiry.size();
        for (auto end : p.debtExpiry) s << ' ' << end;
        s << '\n';
    }
    const auto body = s.str();
    return body + "#" + std::to_string(checksum(body));
}

bool CardSession::restore(const std::string& bytes) {
    if (players_.empty() || bytes.size() > 65536) return false;
    auto pos = bytes.rfind('#');
    if (pos == bytes.npos) return false;
    const auto body = bytes.substr(0,pos);
    if (bytes.substr(pos+1) != std::to_string(checksum(body))) return false;
    std::istringstream s(body);
    s.imbue(std::locale::classic());
    CardSession tmp(*rules_,match_);
    std::string version;
    unsigned hash, houses;
    bool noBases, infantryOnly;
    if (!(s >> version >> hash >> houses >> noBases >> infantryOnly >> tmp.frame_
            >> tmp.nextToken_ >> tmp.nextGrant_ >> tmp.rng_) ||
        version != "HX1" || hash != rules_->fingerprint() || houses != players_.size() ||
        noBases != match_.noBases || infantryOnly != match_.infantryOnly) return false;
    for (auto& p : tmp.players_) {
        if (!(s >> p.lastSequence >> p.used >> p.buyAfter >> p.flexUsed >> p.sent
              >> p.received >> p.rerolls >> p.previousTactic)) return false;
        if (p.previousTactic == "-") p.previousTactic.clear();
        for (auto& start : p.since) if (!(s >> start)) return false;
        unsigned n;
        if (!(s >> n) || n > 12) return false;
        for (unsigned i=0; i<n; ++i) {
            unsigned slot, tier, origin, id;
            if (!(s >> id >> slot >> tier >> origin) || slot > 10 || tier > 2 || origin >= houses)
                return false;
            p.queue.push_back({id,Source(slot),Rarity(tier),origin});
        }
        if (!(s >> p.offer.version >> n) || n > 4) return false;
        p.offer.choices.resize(n);
        for (auto& id : p.offer.choices) if (!(s >> id)) return false;
        if (!(s >> n) || n > 12) return false;
        p.grants.resize(n);
        for (auto& g : p.grants) if (!(s >> g.id >> g.card >> g.start)) return false;
        if (!(s >> n) || n > 5) return false;
        p.debtExpiry.resize(n);
        for (auto& end : p.debtExpiry) if (!(s >> end)) return false;
    }
    if (tmp.save() != bytes || !tmp.validState()) return false;
    *this = std::move(tmp);
    return true;
}

bool CardSession::validState() const {
    if (frame_ < -1 || frame_ > 0xffffffffLL || !rng_ || !nextToken_ || !nextGrant_) return false;
    std::set<Key> tokens, grants;
    std::set<std::pair<House,Source>> slots;
    unsigned issued = 0, sent = 0, received = 0;
    for (const auto& p : players_) {
        if (p.used > 2047 || p.rerolls > 5 || p.buyAfter < 0 || p.buyAfter > frame_+900 ||
            (!p.previousTactic.empty() && !tactic(p.previousTactic))) return false;
        for (unsigned bits = p.used; bits; bits >>= 1) issued += bits & 1;
        sent += p.sent;
        received += p.received;
        for (auto start : p.since) if (start < -1 || start > frame_) return false;
        for (const auto& t : p.queue) {
            if (!t.id || t.id >= nextToken_ || !tokens.insert(t.id).second ||
                !slots.emplace(t.origin,t.source).second ||
                !(players_[t.origin].used & (1u << unsigned(t.source)))) return false;
        }
        std::set<Id> held;
        for (const auto& g : p.grants) {
            if (!g.id || g.id >= nextGrant_ || !grants.insert(g.id).second || g.start < 0 ||
                g.start > frame_ || !rules_->all().count(g.card) || !held.insert(g.card).second) return false;
        }
        if (!std::is_sorted(p.debtExpiry.begin(),p.debtExpiry.end())) return false;
        for (auto end : p.debtExpiry) if (end <= frame_ || end > frame_+900) return false;
        const auto& o = p.offer;
        if (!o.version) {
            if (!o.choices.empty()) return false;
            continue;
        }
        if (p.queue.empty() || o.choices.size() != (owns(p,Effect::Intuition) ? 4u : 3u)) return false;
        std::set<Id> seen;
        for (const auto& id : o.choices) {
            if (!seen.insert(id).second) return false;
            auto rarity = p.queue.front().rarity;
            if (rules_->all().count(id)) {
                if (rules_->at(id).rarity != rarity || !legal(p,rules_->at(id))) return false;
            } else if (id.size()!=5 || !tactic(id.substr(0,3)) || id[3]!='-' ||
                       id[4]!="CRP"[unsigned(rarity)]) return false;
        }
    }
    return issued+1 == nextToken_ && grants.size()+1 == nextGrant_ && sent == received;
}
} // namespace hex
