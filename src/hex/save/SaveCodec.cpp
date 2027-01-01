#include "hex/core/CardSession.h"
#include "hex/core/CampaignPolicy.h"
#include <algorithm>
#include <locale>
#include <sstream>

namespace hex {
namespace {
const char* snapshotVersion(const Match& match) {
    if (match.campaign) return "HXC1";
    if (!match.draftPreferences) return "HX5";
    // Same seat data, different lottery for the next hand or reroll.
    return match.legacyPreferenceWeights ? "HX6" : "HX7";
}
Key checksum(const std::string& s) {
    Key value = 2166136261u;
    for (unsigned char c : s) value = (value ^ c) * 16777619u;
    return value;
}
bool tactic(const Id& code) {
    return code.size()==3 && code[0]=='B' && code[1]=='0' && code[2]>='1' && code[2]<='5';
}
void writeOffer(std::ostringstream& s, const Offer& o) {
    s << o.version << ' ' << o.choices.size();
    for (size_t i = 0; i < o.choices.size(); ++i)
        s << ' ' << unsigned(o.rarities.at(i)) << ' ' << (o.locked.at(i) ? 1 : 0) << ' ' << o.choices[i];
    s << '\n';
}
bool readOffer(std::istream& s, Offer& o) {
    unsigned n;
    if (!(s >> o.version >> n) || n > 4) return false;
    o.choices.clear();
    o.rarities.clear();
    o.locked.clear();
    for (unsigned i = 0; i < n; ++i) {
        unsigned r = 0, l = 0;
        Id id;
        if (!(s >> r >> l >> id) || r > 2 || l > 1) return false;
        o.rarities.push_back(Rarity(r));
        o.locked.push_back(l != 0);
        o.choices.push_back(id);
    }
    return true;
}
} // namespace

std::string CardSession::save() const {
    if (players_.empty()) return {};
    std::ostringstream s;
    s.imbue(std::locale::classic());
    s << snapshotVersion(match_) << ' ' << rules_->fingerprint() << ' ' << players_.size() << ' '
      << match_.noBases << ' ' << match_.infantryOnly << ' '
      << match_.extraTimeCards << ' ' << match_.buyRounds << ' ' << match_.initialRerolls << ' ' << (match_.testMode ? 1 : 0) << ' '
      << frame_ << ' ' << nextToken_ << ' ' << nextGrant_ << ' ' << rng_ << '\n';
    if (match_.draftPreferences) {
        s << "P " << match_.aiMask;
        for (const auto& p : players_) s << ' ' << p.preference;
        s << '\n';
    }
    for (const auto& p : players_) {
        s << p.lastSequence << ' ' << p.used << ' ' << p.buyAfter << ' '
          << p.sent << ' ' << p.received << ' ' << p.rerolls << ' ' << p.paidRerolls << ' '
          << p.extraTimeIssued << ' ' << p.buyCompletedRounds << ' ' << p.buyRoundProgress << ' ' << p.buyTotalIssued << ' '
          << (p.previousTactic.empty() ? "-" : p.previousTactic) << ' '
          << p.chosenUsed << ' ' << p.cardCopyUsed << ' '
          << p.intuitionGranted << ' ' << p.crateNext << ' ' << p.supplyNext << ' '
          << p.airReady << ' ' << p.veinCount << ' ' << p.streak << ' '
          << p.batchReady << ' ' << (p.streakType.empty() ? "-" : p.streakType) << ' '
          << p.altActive << ' ' << p.offerSerial << ' ' << p.skillReady.size();
        for (const auto& [id, ready] : p.skillReady) s << ' ' << id << ' ' << ready;
        s << '\n';
        for (auto start : p.since) s << start << ' ';
        s << p.queue.size() << '\n';
        for (const auto& t : p.queue)
            s << t.id << ' ' << unsigned(t.source) << ' ' << unsigned(t.rarity) << ' ' << t.origin << '\n';
        writeOffer(s, p.offer);
        writeOffer(s, p.savedOffer);
        s << p.grants.size() << '\n';
        for (const auto& g : p.grants) s << g.id << ' ' << g.card << ' ' << g.start << '\n';
        s << p.debtExpiry.size();
        for (auto end : p.debtExpiry) s << ' ' << end;
        s << '\n' << p.blasts.size();
        for (const auto& b : p.blasts) s << ' ' << b.due << ' ' << b.x << ' ' << b.y << ' ' << b.radiusBP << ' ' << b.damage;
        s << '\n' << p.killedTypes.size();
        for (const auto& id : p.killedTypes) s << ' ' << id;
        s << '\n';
    }
    // Leave the original bytes intact for older recordings with no per-miner data.
    for(size_t i=0;i<players_.size();++i) for(auto [id,n]:players_[i].fullLoads)
        s<<"M "<<i<<' '<<id<<' '<<n<<'\n';
    for(size_t i=0;i<players_.size();++i) {
        const auto& p=players_[i];
        if(p.miteGiftGranted) s<<"MG "<<i<<'\n';
        if(p.extensionBuilt || p.miteDeliveries) s<<"F "<<i<<' '<<p.extensionBuilt<<' '<<p.miteDeliveries<<'\n';
        for(const auto& [code,value]:p.tactics) s<<"T "<<i<<' '<<code<<' '<<value<<'\n';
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
    unsigned hash, houses, extraCards, buyRounds, initRerolls, testFlag;
    bool noBases, infantryOnly;
    if (!(s >> version >> hash >> houses >> noBases >> infantryOnly
            >> extraCards >> buyRounds >> initRerolls >> testFlag >> tmp.frame_
            >> tmp.nextToken_ >> tmp.nextGrant_ >> tmp.rng_) ||
        version != snapshotVersion(match_) ||
        hash != rules_->fingerprint() || houses != players_.size() ||
        noBases != match_.noBases || infantryOnly != match_.infantryOnly ||
        (match_.campaign && (extraCards || buyRounds || initRerolls || testFlag)) ||
        extraCards > 9 || buyRounds > 4 || initRerolls > 10 || testFlag > 1) return false;
    tmp.match_.extraTimeCards = extraCards;
    tmp.match_.buyRounds = buyRounds;
    tmp.match_.initialRerolls = initRerolls;
    tmp.match_.testMode = testFlag != 0;
    if (match_.draftPreferences) {
        std::string marker;
        unsigned aiMask;
        if (!(s >> marker >> aiMask) || marker != "P" || aiMask != match_.aiMask) return false;
        for (auto& p : tmp.players_) if (!(s >> p.preference)) return false;
    }
    for (auto& p : tmp.players_) {
        if (!(s >> p.lastSequence >> p.used >> p.buyAfter >> p.sent
              >> p.received >> p.rerolls >> p.paidRerolls >> p.extraTimeIssued >> p.buyCompletedRounds
              >> p.buyRoundProgress >> p.buyTotalIssued >> p.previousTactic
              >> p.chosenUsed >> p.cardCopyUsed >> p.intuitionGranted
              >> p.crateNext >> p.supplyNext >> p.airReady >> p.veinCount >> p.streak
              >> p.batchReady >> p.streakType >> p.altActive >> p.offerSerial)) return false;
        unsigned skillCount = 0;
        if (!(s >> skillCount) || skillCount > 64) return false;
        for (unsigned i = 0; i < skillCount; ++i) {
            Id id; Frame ready = 0;
            if (!(s >> id >> ready) || !rules_->all().count(id) || rules_->at(id).activeSkill.empty())
                return false;
            p.skillReady[id] = ready;
        }
        if (p.previousTactic == "-") p.previousTactic.clear();
        if (p.streakType == "-") p.streakType.clear();
        for (auto& start : p.since) if (!(s >> start)) return false;
        unsigned n;
        if (!(s >> n) || n > 256) return false;
        for (unsigned i=0; i<n; ++i) {
            unsigned slot, tier, origin, id;
            if (!(s >> id >> slot >> tier >> origin) || tier > 2 || origin >= houses) return false;
            if (slot > unsigned(Source::CampaignTime)) return false;
            p.queue.push_back({id,Source(slot),Rarity(tier),origin});
        }
        if (!readOffer(s, p.offer) || !readOffer(s, p.savedOffer)) return false;
        if (!(s >> n) || n > 64) return false;
        p.grants.resize(n);
        for (auto& g : p.grants)
            if (!(s >> g.id >> g.card >> g.start)) return false;
        if (!(s >> n) || n > 5) return false;
        p.debtExpiry.resize(n);
        for (auto& end : p.debtExpiry) if (!(s >> end)) return false;
        if (!(s >> n) || n > 1024) return false;
        p.blasts.resize(n);
        for (auto& b : p.blasts)
            if (!(s >> b.due >> b.x >> b.y >> b.radiusBP >> b.damage)) return false;
        if (!(s >> n) || n > 256) return false;
        p.killedTypes.resize(n);
        for (auto& id : p.killedTypes) if (!(s >> id)) return false;
    }
    std::string marker;
    while(s>>marker) {
        unsigned seat=0,id=0; int n=0;
        if(marker=="MG") {
            if(!(s>>seat) || seat>=houses || tmp.players_[seat].miteGiftGranted) return false;
            tmp.players_[seat].miteGiftGranted=true;
            continue;
        }
        if(marker=="F") {
            bool built=false;
            if(!(s>>seat>>built>>n) || seat>=houses || n<0 || n>5) return false;
            tmp.players_[seat].extensionBuilt=built;
            tmp.players_[seat].miteDeliveries=n;
            continue;
        }
        if(marker=="T") {
            Id code;
            if(!(s>>seat>>code>>n) || seat>=houses || !tactic(code) || n<=0 || n>100000 ||
               !tmp.players_[seat].tactics.emplace(code,n).second) return false;
            continue;
        }
        if(marker!="M" || !(s>>seat>>id>>n) || seat>=houses || !id || n<=0 ||
           !tmp.players_[seat].fullLoads.emplace(id,n).second) return false;
    }
    if (tmp.save() != bytes || !tmp.validState()) return false;
    *this = std::move(tmp);
    resetCaches();
    return true;
}

bool CardSession::validState() const {
    if (frame_ < -1 || frame_ > 0xffffffffLL || !rng_ || !nextToken_ || !nextGrant_) return false;
    std::set<Key> tokens, grants;
    std::set<std::pair<House,Source>> slots;
    unsigned sent = 0, received = 0, extraIssuedSum = 0, buyIssuedSum = 0, extraInQueue = 0, buyRepeatInQueue = 0;
    const unsigned dueBeats = frame_ > TimeBeatFrames[5] ? static_cast<unsigned>((frame_ - TimeBeatFrames[5]) / ExtraTimeIntervalFrames) : 0u;
    for (House h = 0; h < players_.size(); ++h) {
        const auto& p = players_[h];
        if (match_.draftPreferences) {
            const bool ai = (match_.aiMask & (1u << h)) != 0;
            if (p.preference > 3 || (p.preference && (ai || !p.lastSequence || frame_ < 0))) return false;
            // Only a Chosen One page can retain a previous hand. A switch
            // does not change the displayed version or create a hidden page.
            if ((p.offer.version && p.offer.version != p.offerSerial) ||
                bool(p.savedOffer.version) != p.altActive ||
                (!p.savedOffer.version && !p.savedOffer.choices.empty()) ||
                (p.altActive && (!p.chosenUsed || p.savedOffer.version >= p.offer.version))) return false;
            // The queue can be empty before the first draw or after a gift.
            // offerSerial survives a completed pick, even if no grant remains.
            if (!ai && !p.preference && (p.offerSerial || p.offer.version || p.savedOffer.version ||
                p.altActive || p.paidRerolls || p.chosenUsed)) return false;
        }
        const unsigned allowed = match_.campaign ? campaign::dueMask(frame_) :
            (BasicUsedMask | TestUsed | TimeUsed) & ~(1u << unsigned(Source::CampaignTime));
        if ((p.used & ~allowed) || p.rerolls > 256 || p.paidRerolls > 1000000 || p.buyAfter < 0 || p.buyAfter > frame_+900 ||
            (!p.previousTactic.empty() && !tactic(p.previousTactic))) return false;
        extraIssuedSum += p.extraTimeIssued;
        buyIssuedSum += p.buyTotalIssued;
        if (p.extraTimeIssued > match_.extraTimeCards || p.extraTimeIssued > std::min(dueBeats, 9u)) return false;
        if (match_.buyRounds >= 2) {
            if (p.buyCompletedRounds > match_.buyRounds || p.buyRoundProgress > 2 ||
                p.buyTotalIssued != 3 * p.buyCompletedRounds + p.buyRoundProgress) return false;
        } else if (p.buyCompletedRounds != 0 || p.buyRoundProgress != 0 || p.buyTotalIssued != 0) return false;
        for(const auto& [code,value]:p.tactics)
            if(!tactic(code) || value<=0 || value>100000) return false;
        sent += p.sent;
        received += p.received;
        for (auto start : p.since) if (start < -1 || start > frame_) return false;
        unsigned testCount=0;
        for (const auto& t : p.queue) {
            if (!t.id || t.id >= nextToken_ || !tokens.insert(t.id).second) return false;
            if (match_.campaign && t.source != Source::Supply &&
                !(allowed & (1u << unsigned(t.source)))) return false;
            if(t.source==Source::Test) {
                if(!(p.used&TestUsed) || ++testCount>30 || &players_[t.origin]!=&p) return false;
            } else if (t.source == Source::Supply) {
                if (t.rarity != Rarity::Common) return false;
            } else if (t.source == Source::FateGift) {
                if (t.rarity != Rarity::Rare) return false;
            } else if (t.source == Source::ExtraTime) {
                ++extraInQueue;
            } else if (t.source == Source::BuyRepeat) {
                ++buyRepeatInQueue;
            } else {
                if (unsigned(t.source) > unsigned(Source::Relief) &&
                    t.source != Source::Time4 && t.source != Source::Time5 &&
                    t.source != Source::CampaignTime) return false;
                if (!slots.emplace(t.origin,t.source).second ||
                    !(players_[t.origin].used & (1u << unsigned(t.source)))) return false;
            }
        }
        std::set<Id> held;
        for (const auto& g : p.grants) {
            if (!g.id || g.id >= nextGrant_ || !grants.insert(g.id).second || g.start < 0 ||
                g.start > frame_ || !rules_->all().count(g.card) || rules_->at(g.card).deferred || !held.insert(g.card).second) return false;
        }
        if (!std::is_sorted(p.debtExpiry.begin(),p.debtExpiry.end())) return false;
        for (auto end : p.debtExpiry) if (end <= frame_ || end > frame_+900) return false;
        auto checkOffer = [&](const Offer& o, bool allowEmpty) {
            if (!o.version) return o.choices.empty() && o.rarities.empty() && o.locked.empty();
            if (o.choices.empty() || o.rarities.size() != o.choices.size() || o.locked.size() != o.choices.size()) return false;
            if (allowEmpty && p.queue.empty()) return false;
            if (p.queue.empty()) return false;
            std::set<Id> seen;
            for (size_t i = 0; i < o.choices.size(); ++i) {
                const auto& id = o.choices[i];
                const unsigned rarity = unsigned(o.rarities[i]);
                if (rarity > 2 || !seen.insert(id).second) return false;
                if (rules_->all().count(id)) {
                    const auto& c = rules_->at(id);
                    if (c.rarity != o.rarities[i] || c.deferred) return false;
                } else if (id.size()!=5 || !tactic(id.substr(0,3)) || id[3]!='-' ||
                           id[4]!="CRP"[rarity]) {
                    return false;
                }
            }
            return true;
        };
        if (!checkOffer(p.offer, false)) return false;
        if (p.altActive) {
            if (!p.savedOffer.version || p.queue.empty()) return false;
        }
        if (p.savedOffer.version && !checkOffer(p.savedOffer, true)) return false;
        if (p.offer.version && p.queue.empty()) return false;
        if (p.offer.version && p.offer.choices.size() != (owns(p,Effect::Intuition) ? 4u : 3u)) return false;
    }
    return sent == received && extraInQueue <= extraIssuedSum && buyRepeatInQueue <= buyIssuedSum;
}
} // namespace hex
