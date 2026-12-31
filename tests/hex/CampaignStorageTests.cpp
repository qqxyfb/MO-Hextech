// Uses real OLE structured storage in memory, without starting the game or
// touching any player saves. The game-world sections are opaque binary fixtures.
#include "hex/core/CardSession.h"
#include "hex/integration/CampaignRoster.h"
#include "hex/integration/CampaignSignals.h"
#include "hex/starfall/CampaignStorage.h"
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <sstream>
#include <tuple>

#define CHECK(expr) do { if (!(expr)) { std::fprintf(stderr, "FAIL line %d: %s\n", __LINE__, #expr); std::exit(1); } } while (0)

namespace {
using hex::campaign::Snapshot;
std::string snapshot, staged;
bool captureOk = true, stageOk = true;
unsigned calls = 0;
}

namespace HexRuntime {
bool captureCampaign(std::string& data) {
    data = snapshot;
    return captureOk;
}
bool stageCampaign(const std::string& data) {
    ++calls;
    if (!stageOk) return false;
    staged = data;
    return true;
}
}

namespace {
using namespace HexRuntime::CampaignStorage;

void reject(IStorage* storage, bool hasPassives = true) {
    const auto before = calls;
    const auto prior = staged;
    CHECK(!load(storage, hasPassives));
    CHECK(calls == before && staged == prior);
}

void reopen(ILockBytes* bytes, IStorage*& storage, DWORD access) {
    CHECK(storage->Commit(STGC_DEFAULT) == S_OK);
    storage->Release();
    storage = nullptr;
    CHECK(StgOpenStorageOnILockBytes(bytes, nullptr, access | STGM_SHARE_EXCLUSIVE,
                                    nullptr, 0, &storage) == S_OK);
}

void roundTrip(ILockBytes* bytes, IStorage*& storage) {
    staged = "previous game";
    CHECK(load(storage, false) && staged.empty());
    CHECK(writeStream(storage, L"CONTENTS", "world"));
    CHECK(save(storage));
    CHECK(load(storage, true) && staged.empty());
    snapshot = std::string("HX5\0binary\xff", 11);
    CHECK(save(storage));
    reopen(bytes, storage, STGM_READWRITE);
    CHECK(load(storage, true) && staged == snapshot);
    reject(storage, false); // No vanilla fallback without Starfall.Passives.
    CHECK(load(storage, true) && staged == snapshot);

    captureOk = false;
    snapshot = "uncommitted frame";
    CHECK(writeStream(storage,L"Starfall.Passives","old health"));
    const auto overwrite = [&] { return writeStream(storage,L"Starfall.Passives","new health"); };
    CHECK(!save(storage,overwrite));
    std::string witness;
    CHECK(readStream(storage,L"Starfall.Passives",16,witness) && witness=="old health");
    captureOk = true;
    CHECK(!save(storage,[] { return false; })); // Starfall rejected, no new campaign stream
    CHECK(load(storage, true) && staged != snapshot);
    stageOk = false;
    CHECK(!load(storage, true));
    stageOk = true;

    snapshot = "x";
    CHECK(save(storage,overwrite));
    CHECK(readStream(storage,L"Starfall.Passives",16,witness) && witness=="new health");
    CHECK(load(storage, true) && staged == snapshot);
    snapshot.clear();
    CHECK(save(storage));
    reopen(bytes, storage, STGM_READWRITE);
    CHECK(load(storage, false) && staged.empty());
    std::string world;
    CHECK(readStream(storage, L"CONTENTS", 16, world) && world == "world");
    CHECK(readStream(storage, markerName, markerBytes, world) && world.empty());
    CHECK(readStream(storage, dataName, maxBytes, world) && world.empty());
    std::puts("PASS campaign storage: vanilla, reopen, binary, callbacks, overwrite");
}

void corruption(IStorage* storage) {
    snapshot = "ordered hand";
    CHECK(save(storage));
    CHECK(storage->DestroyElement(dataName) == S_OK);
    reject(storage);
    CHECK(save(storage));
    CHECK(storage->DestroyElement(markerName) == S_OK);
    reject(storage);
    CHECK(save(storage));
    for (const auto& content : {std::string(), snapshot.substr(1), snapshot + "!", std::string("ordered sand")}) {
        CHECK(writeStream(storage, dataName, content));
        reject(storage);
    }
    CHECK(writeStream(storage, dataName, snapshot));
    const auto tag = marker(snapshot);
    CHECK(tag.size() == markerBytes && tag.substr(0, 4) == "HXC\1");
    CHECK(tag.substr(4, 4) == std::string("\x0c\0\0\0", 4));
    for (const auto& content : {std::string(), tag.substr(1), tag + "!"}) {
        CHECK(writeStream(storage, markerName, content));
        reject(storage);
    }
    for (size_t i = 0; i < markerBytes; ++i) {
        std::string bad = tag;
        bad[i] ^= 1;
        CHECK(writeStream(storage, markerName, bad));
        reject(storage);
    }
    CHECK(save(storage));
    CHECK(load(storage, true) && staged == snapshot);
    std::puts("PASS campaign storage: missing stream, truncation, trailing bytes, checksum, marker");
}

// The real runtime also reconstructs Match from the current mission before
// restoring HX5. These are the actual A01 / EDILEMMA policies for difficulty 1.
hex::Match scenario(const std::string& key) {
    using namespace hex::campaign;
    const auto* row = lookup(key);
    Policy plan;
    if (row) {
        Trial trial;
        CHECK(trial.prepare(*row,1,plan));
    } else {
        std::ifstream file("config/HEXCore.ini",std::ios::binary);
        CHECK(key == Policy::map && Policy::parse(file,plan));
    }
    hex::Match match;
    match.campaign = true;
    match.campaignFixed = row != nullptr;
    match.sides = {row ? row->side : 0};
    match.factions = {row ? "Epsilon" : "Allied"};
    match.subfactions = {row ? subfaction(row->country) : "USA"};
    match.campaignId = key + "/" + std::to_string(row ? row->crc : Policy::checksum) +
        "/70B6AECF/" + std::to_string(row ? row->houseIndex : 0) + "/1/" +
        std::to_string(plan.fingerprint);
    match.campaignRounds = plan.rounds;
    return match;
}

Snapshot sections(const hex::CardSession& session, unsigned observations) {
    Snapshot s;
    s.engineFrame = 1200 + int(session.frame());
    s.sawLock = session.frame()>=0;
    s.observations = observations;
    s.core = session.save();
    CHECK(s.core.find("HX5 ") == 0);
    if (session.matchConfig().campaignSix()) {
        CHECK(s.core.find("\nC2 ") != std::string::npos);
        s.tactics = std::string("timers\0\n",8);
        s.universal = std::string("effects\0",8);
    } else CHECK(s.core.find("\nC1 ") != std::string::npos);
    s.health = std::string("health\0\n",8);
    s.mining = std::string("ore\xff\0",5);
    s.production = std::string("\0queue",6);
    s.allies = std::string("allied\n\0",8);
    s.epsilon = std::string("eps\0\0\x80",6);
    s.forces = std::string("forces\r\n\0",9);
    return s;
}

struct Restored {
    Snapshot envelope;
    std::unique_ptr<hex::CardSession> session;

    bool read(IStorage* storage, const hex::Catalog& catalog, const hex::Match& expected) {
        if (!load(storage,true)) return false;
        if (staged.empty()) {
            envelope = {};
            session.reset();
            return true;
        }
        Snapshot pending;
        if (!pending.decode(staged) || (expected.campaignSix() && pending.tactics.empty())) return false;
        const auto name = expected.campaignId.substr(0,expected.campaignId.find('/'));
        auto* profile=hex::campaign::lookup(name);
        const bool trigger=profile && std::string_view(profile->entryGroups).find("__TRIGGER_")!=std::string_view::npos;
        if (!hex::campaign::Story::valid(name,pending.observations,trigger)) return false;
        auto core = std::make_unique<hex::CardSession>(catalog,expected);
        if (!core->restore(pending.core)) return false;
        envelope = std::move(pending);
        session = std::move(core);
        return true;
    }
};

using Edits = std::vector<std::tuple<int,int,std::string>>;
// Re-encode the checksum so these examples reach the semantic validation.
std::string mutate(const std::string& core, const Edits& changes) {
    std::istringstream in(core.substr(0,core.rfind('#')));
    std::string body;
    int row = 0;
    size_t edited = 0;
    for (std::string line; std::getline(in,line); ++row) {
        std::istringstream fields(line);
        int col = 0;
        for (std::string value; fields>>value; ++col) {
            for (const auto& [r,c,next] : changes) if (row == r && col == c) {
                value = next;
                ++edited;
            }
            if (col) body += ' ';
            body += value;
        }
        body += '\n';
    }
    CHECK(edited == changes.size());
    hex::Key sum = 2166136261u;
    for (unsigned char c : body) sum = (sum ^ c) * 16777619u;
    return body + "#" + std::to_string(sum);
}

void frameChecks() {
    int zero = -1;
    CHECK(alignFrame(0,0,-1,zero) && zero==0);
    CHECK(alignFrame(1,0,-1,zero) && zero==1);
    for (int last : {1742,1845,15012}) {
        CHECK(alignFrame(last+1,last,last,zero) && zero==0);
        CHECK(alignFrame(last,last,last,zero) && zero==0);
        CHECK(alignFrame(last+1,last,last-100,zero) && zero==100);
        CHECK(!alignFrame(last-1,last,last,zero) && zero==100);
        CHECK(!alignFrame(last+2,last,last,zero) && zero==100);
        CHECK(!alignFrame(last,last,last+1,zero) && zero==100);
    }
    CHECK(!alignFrame(INT_MIN,INT_MAX,0,zero));
    CHECK(!alignFrame(INT_MAX,INT_MIN,-1,zero));
    CHECK(!alignFrame(0,-1,-1,zero));
    CHECK(!alignFrame(1,1,-2,zero));
    CHECK(!alignFrame(INT_MAX,INT_MAX,INT_MAX,zero));
    CHECK(alignFrame(INT_MAX,INT_MAX-1,INT_MAX-1,zero) && !zero);
    std::puts("PASS campaign frames: pristine restart, repeat, next, offset, gap and overflow");
}

void semanticChecks() {
    std::ifstream ini("config/HEXCore.ini");
    const auto catalog = hex::Catalog::parse(ini);
    const auto pilot = scenario("AREDDAWN.MAP");
    hex::CardSession live(catalog,pilot);
    hex::Facts facts;
    unsigned failures=0;
    const auto check = [&](const char* name, const Edits& changes) {
        const auto original = live.save();
        CHECK(mutate(original,{}) == original);
        auto loaded=live;
        if (loaded.restore(mutate(original,changes)) || loaded.save()!=original) {
            std::fprintf(stderr,"unexpected restore: %s\n",name);
            ++failures;
        }
    };
    live.step({facts});
    check("version before first event",{{2,23,"1"}});
    facts.campaignReady = 1;
    facts.campaignPlayable = true;
    facts.campaignEligible.insert("HX_A_INF_01");
    hex::CardSession start(catalog,pilot);
    start.step({facts});
    CHECK(live.restore(start.save()));
    check("hidden hand",{{6,1,"1 0 0 HX_A_INF_01"}});
    check("foreign streak",{{2,19,"3"},{2,21,"FV"}});
    check("foreign batch",{{2,20,"1"}});
    check("impossible second version",{{2,23,"2"},{5,0,"2"}});
    facts.campaignReady = 3;
    live.step({facts},{{0,1,hex::Operation::Pick,1,1,0}});
    facts.campaignEligible = {"HX_U_ECO_03"};
    live.step({facts});
    CHECK(live.view(0).grants.size()==1 && live.view(0).offer.version==2);
    check("grant and next hand on same frame",{{8,2,std::to_string(live.frame())}});
    CHECK(!failures);
    std::puts("PASS HX5 campaign: impossible versions, orders, hidden hand and grant chronology");
}

void campaignIntegration(ILockBytes* bytes, IStorage*& storage) {
    using hex::campaign::Story;
    std::ifstream ini("config/HEXCore.ini");
    const auto catalog = hex::Catalog::parse(ini);
    const auto pilot = scenario("AREDDAWN.MAP");
    hex::CardSession live(catalog,pilot);
    hex::Facts facts;
    facts.campaignReady = 1;
    facts.campaignPlayable = true;
    facts.campaignEligible.insert(pilot.campaignRounds.front().begin(),pilot.campaignRounds.front().end());
    live.step({facts});
    const auto& initial = live.view(0);
    CHECK(initial.offer.choices.size() == 3 && initial.rerolls == 1 && live.campaignCanReroll(facts));
    const hex::Intent refresh{0,1,hex::Operation::Reroll,initial.queue.front().id,initial.offer.version};
    const auto result = live.step({facts},{refresh});
    CHECK(result.results.size() == 1 && result.results.front().second == hex::Result::Ok);
    const auto hand = sections(live,0);
    const auto write = [&](const std::string& data) {
        CHECK(!data.empty());
        snapshot = data;
        CHECK(save(storage));
        reopen(bytes,storage,STGM_READWRITE);
        snapshot.clear();
        staged.clear();
    };
    Restored loaded;
    write(hand.encode());
    CHECK(loaded.read(storage,catalog,pilot) && loaded.session);
    CHECK(loaded.envelope.encode() == hand.encode() && loaded.session->save() == hand.core);
    const auto& pending = loaded.session->view(0);
    CHECK(pending.offer.choices == live.view(0).offer.choices && pending.rerolls == 0 &&
          !pending.paidRerolls && pending.offer.version == live.view(0).offer.version);
    const hex::Intent pick{0,2,hex::Operation::Pick,pending.queue.front().id,pending.offer.version,1};
    live.step({facts},{pick});
    loaded.session->step({facts},{pick});
    CHECK(loaded.session->save() == live.save() && loaded.session->view(0).grants.size() == 1);
    const auto picked = sections(live,0);
    write(picked.encode());
    for (int i=0; i<3; ++i) {
        CHECK(loaded.read(storage,catalog,pilot) && loaded.session->save() == picked.core);
        CHECK(loaded.session->view(0).grants.size() == 1 && loaded.session->view(0).queue.empty());
        reopen(bytes,storage,STGM_READWRITE);
    }
    std::puts("PASS HXM3 storage: real HX5/C1 hand, spent reroll, cold resume, pick, repeated reopen");

    const auto rejectLoad = [&](const hex::Match& m) {
        const auto envelope = loaded.envelope.encode();
        const auto core = loaded.session->save();
        CHECK(!loaded.read(storage,catalog,m));
        CHECK(loaded.envelope.encode() == envelope && loaded.session->save() == core);
    };
    auto wrong = pilot;
    wrong.campaignId.replace(0,wrong.campaignId.find('/'),"AEAGLESFLY.MAP");
    rejectLoad(wrong);
    wrong = pilot;
    std::reverse(wrong.campaignRounds[0].begin(),wrong.campaignRounds[0].end());
    rejectLoad(wrong); // same map and ID, different C1 policy digest
    auto bad = picked;
    bad.core.back() ^= 1;
    write(bad.encode()); // valid outer checksum, invalid HX5 checksum
    rejectLoad(pilot);
    bad = picked;
    bad.observations = Story::reactorsSeen;
    write(bad.encode());
    rejectLoad(pilot);
    std::puts("PASS HXM3 storage: reject wrong map, policy, inner checksum and foreign observations");

    const auto fixed = scenario("EDILEMMA.MAP");
    hex::CardSession other(catalog,fixed);
    unsigned story = 0;
    CHECK(!Story::observeReactors(story,5,false));
    CHECK(Story::observeReactors(story,0,true));
    facts.campaignEligible.clear();
    facts.campaignEligible.insert(fixed.campaignRounds[0].begin(),fixed.campaignRounds[0].end());
    other.step({facts});
    const auto branch = sections(other,story);
    CHECK(!other.view(0).offer.choices.empty());
    write(branch.encode());
    CHECK(loaded.read(storage,catalog,fixed));
    CHECK(loaded.envelope.observations == (Story::reactorsSeen | Story::nextObjective) &&
          loaded.envelope.engineFrame == branch.engineFrame && loaded.envelope.sawLock &&
          loaded.envelope.encode() == branch.encode() && loaded.session->save() == branch.core);
    bad = branch;
    bad.observations = Story::nextObjective;
    write(bad.encode());
    rejectLoad(fixed);

    // Test each omitted section even with a newly committed, valid marker.
    // A separate bit flip checks the outer checksum over every binary payload.
    constexpr std::array<std::string Snapshot::*,7> fields{{&Snapshot::core, &Snapshot::health,
        &Snapshot::mining, &Snapshot::production, &Snapshot::allies, &Snapshot::epsilon, &Snapshot::forces}};
    const auto good = branch.encode();
    size_t offset = good.find('\n') + 1;
    for (auto field : fields) {
        auto cut = branch;
        (cut.*field).clear();
        CHECK(cut.encode().empty());
        std::string header = "HXM3 " + std::to_string(cut.engineFrame) + " 1 " + std::to_string(story);
        std::string body;
        for (auto part : fields) {
            header += " " + std::to_string((cut.*part).size());
            body += cut.*part;
        }
        write(header + "\n" + body);
        rejectLoad(fixed);
        write(good);
        auto flipped = good;
        flipped.at(offset) ^= 1;
        CHECK(writeStream(storage,dataName,flipped));
        reopen(bytes,storage,STGM_READWRITE);
        reject(storage);
        offset += (branch.*field).size();
    }
    CHECK(offset == good.size());
    write(good);
    CHECK(loaded.read(storage,catalog,fixed));
    snapshot.clear();
    CHECK(save(storage));
    reopen(bytes,storage,STGM_READWRITE);
    CHECK(loaded.read(storage,catalog,fixed) && !loaded.session && staged.empty());
    std::string value;
    CHECK(readStream(storage,dataName,maxBytes,value) && value.empty());
    CHECK(readStream(storage,markerName,markerBytes,value) && value.empty());
    CHECK(readStream(storage,L"CONTENTS",16,value) && value == "world");
    std::puts("PASS HXM3 storage: seven missing/corrupt sections, story witnesses, ordinary overwrite");
}

// Exercise real C2 picks and HUD history across cold OLE reopen, including
// an empty formal pool. No engine object or world timer is reconstructed here.
void sixRoundStorage(ILockBytes* bytes, IStorage*& storage) {
    using namespace hex;
    std::ifstream ini("config/HEXCore.ini");
    const auto catalog = Catalog::parse(ini);
    const auto pilot = scenario("AREDDAWN.MAP");
    auto single = scenario("EREALITY.MAP");
    single.campaignRounds.assign(6, {});
    CardSession run(catalog,single);
    CHECK(run.enabled());
    Facts facts;
    facts.campaignPlayable = true;
    facts.campaignReady = 63;
    const auto cold = [&](CardSession& live) {
        const auto flags = live.matchConfig().campaignFixed && live.frame()>=0 ?
            campaign::Story::stagedTrigger : 0u;
        const auto envelope = sections(live,flags);
        snapshot = envelope.encode();
        CHECK(snapshot.rfind("HXM4 ",0)==0 && save(storage));
        reopen(bytes,storage,STGM_READWRITE);
        Restored loaded;
        CHECK(loaded.read(storage,catalog,live.matchConfig()) && loaded.session);
        CHECK(loaded.envelope.encode()==snapshot && loaded.session->save()==envelope.core);
        live = std::move(*loaded.session);
    };
    const auto bad = [](CardSession& live,const Edits& edits) {
        const auto original = live.save();
        CHECK(mutate(original,{}) == original);
        CHECK(!live.restore(mutate(original,edits)) && live.save()==original);
    };
    const auto pick = [&](CardSession& live, const Id& name) {
        const auto& p = live.view(0);
        auto at = std::find(p.offer.choices.begin(),p.offer.choices.end(),name);
        CHECK(at!=p.offer.choices.end() && p.queue.size()==1);
        Intent click{0,p.lastSequence+1,Operation::Pick,p.queue.front().id,p.offer.version,
                     unsigned(at-p.offer.choices.begin())};
        auto result = live.step({facts},{click});
        CHECK(result.results.size()==1 && result.results[0].second==Result::Ok);
    };
    cold(run);
    CHECK(!run.restore(CardSession(catalog,pilot).save()));
    auto old = scenario("EREALITY.MAP");
    CHECK(!CardSession(catalog,old).restore(run.save()));
    CHECK(!run.restore(CardSession(catalog,old).save()));
    for (unsigned round=1; round<=6; ++round) {
        const auto id = std::string("B02-")+"CRP"[(round-1)%3];
        facts.campaignEligible = {id};
        run.step({facts});
        cold(run);
        const auto& seat = run.view(0);
        CHECK(seat.queue.size()==1 && seat.queue.front().id==round &&
              seat.queue.front().rarity==campaignTier(round) && !seat.rerolls);
        CHECK(seat.offer.choices.size()==1 && seat.offer.choices[0]==id);
        if (round==1) {
            bad(run,{{1,0,"C1"}});
            bad(run,{{5,2,"1"}});                   // wrong token grade
            bad(run,{{6,2,"1"},{6,4,"B02-R"}});     // well-formed but off-tier
            bad(run,{{6,4,"B05-C"}});               // forbidden defensive fallback
            bad(run,{{1,4,"2"}});                   // invented skipped round
            const auto version = seat.offer.version;
            facts.campaignEligible.clear();
            run.step({facts});
            CHECK(run.view(0).queue.empty() && run.campaignRound()==1);
            cold(run);
            facts.campaignEligible = {id};
            const auto reply=run.step({facts},{{0,1,Operation::Pick,1,version,0}});
            CHECK(reply.results.size()==1 && reply.results[0].second==Result::Stale);
            CHECK(run.view(0).offer.version>version && !run.view(0).lastSequence);
        }
        pick(run,id);
        cold(run);
        const auto& current = run.view(0);
        CHECK(current.campaignTactics.size()==round && current.grants.empty() &&
              current.campaignTactics.back().id==round && current.campaignTactics.back().card==id);
    }
    CHECK(!run.campaignRound() && run.view(0).tactics.at("B02")==48);
    bad(run,{{2,0,"7"}});               // overlarge history count
    bad(run,{{2,4,"1"}});               // duplicate narrative ID
    bad(run,{{2,2,"B02-P"}});           // wrong grade
    bad(run,{{2,2,"B04-C"}});           // forged source without changing totals
    bad(run,{{2,6,"0"}});               // non-chronological second pick
    bad(run,{{11,3,"47"}});             // forged aggregate with valid grants
    bad(run,{{1,5,"31"},{1,6,"32"}});   // forced decline
    bad(run,{{1,7,"1"},{3,0,"7"}});     // no free reroll in this mission
    auto broken = sections(run,0);
    broken.tactics.clear();
    CHECK(broken.encode().empty());
    broken.universal.clear();
    snapshot = broken.encode(); // legitimate HXM3 bytes, not enough for C2
    CHECK(!snapshot.empty() && save(storage));
    Restored rejected;
    CHECK(!rejected.read(storage,catalog,single));
    broken = sections(run,0);
    broken.universal.clear();
    CHECK(broken.encode().empty());
    std::puts("PASS HXM4/C2: six repeatable picks, withdrawn slots, stale input, tiers, totals and C1 isolation");

    auto mixed = pilot;
    mixed.campaignRounds = {{"HX_U_UNI_06","HX_U_UNI_08","HX_U_UNI_01","HX_U_UNI_02"},
                            {"HX_U_UNI_10"},{},{},{},{}};
    CardSession chain(catalog,mixed);
    CHECK(chain.enabled());
    facts.campaignEligible = {"HX_U_UNI_06","HX_U_UNI_08","HX_U_UNI_01","B02-C"};
    chain.step({facts});
    CHECK(chain.view(0).offer.choices.size()==3 && !chain.campaignCanReroll(facts));
    const auto unchanged = chain.view(0).offer.version;
    auto noChange = chain.step({facts},{{0,1,Operation::Reroll,1,unchanged}});
    CHECK(noChange.results.size()==1 && noChange.results[0].second==Result::Invalid);
    cold(chain);
    CHECK(chain.view(0).rerolls==1 && !chain.view(0).lastSequence &&
          chain.view(0).offer.version==unchanged);
    facts.campaignEligible.insert("HX_U_UNI_02");
    CHECK(chain.campaignCanReroll(facts));
    const auto reroll=chain.step({facts},{{0,1,Operation::Reroll,1,chain.view(0).offer.version}});
    CHECK(reroll.results.size()==1 && reroll.results[0].second==Result::Ok);
    cold(chain);
    CHECK(!chain.view(0).rerolls);
    facts.campaignEligible.clear();
    chain.step({facts});
    CHECK(chain.view(0).queue.empty());
    cold(chain);
    facts.campaignEligible={"HX_U_UNI_06"};
    chain.step({facts});
    cold(chain);
    CHECK(!chain.view(0).rerolls);
    pick(chain,"HX_U_UNI_06");
    facts.campaignEligible={"HX_U_UNI_10"};
    chain.step({facts});
    cold(chain);
    pick(chain,"HX_U_UNI_10");
    cold(chain);
    bad(chain,{{8,1,"HX_U_UNI_08"}}); // valid first pick, no longer permits the second
    bad(chain,{{9,0,"3"}});           // formal IDs are independent of tactics
    for (const Id name : {"B02-P","B02-C","B02-R","B02-P"}) {
        facts.campaignEligible={name};
        chain.step({facts});
        cold(chain);
        pick(chain,name);
        cold(chain);
    }
    CHECK(!chain.campaignRound() && chain.view(0).grants.size()==2 &&
          chain.view(0).campaignTactics.size()==4 && chain.view(0).tactics.at("B02")==36);
    bad(chain,{{2,3,"0"}}); // a tactic cannot predate a formal prerequisite chain
    std::puts("PASS HXM4/C2: spent reroll and target loss, formal prerequisites, mixed chronology");

    // Start with tactics, then pick two formal cards. Their IDs remain
    // consecutive even though their actual rounds are 4 and 5.
    auto late = pilot;
    late.campaignRounds = {{},{},{},{"HX_U_UNI_08"},{"HX_U_UNI_12"},{}};
    CardSession arriving(catalog,late);
    unsigned n=0;
    for (const Id name : {"B04-C","B03-R","B02-P","HX_U_UNI_08","HX_U_UNI_12","B01-P"}) {
        facts.campaignEligible={name};
        arriving.step({facts});
        pick(arriving,name);
        cold(arriving);
        ++n;
        if (n==3) {
            auto end=arriving;
            auto done=facts;
            done.campaignEnded=true;
            end.step({done});
            cold(end);
            CHECK(!end.campaignRound() && end.view(0).campaignTactics.size()==3);
            bad(end,{{1,4,"48"}}); // allow terminal suffix, not a skipped gap
        }
    }
    const auto& final=arriving.view(0);
    CHECK(final.grants.size()==2 && final.grants[0].id==1 && final.grants[1].id==2);
    CHECK(final.campaignTactics.size()==4 && final.campaignTactics.back().id==6);
    CHECK(final.tactics.at("B04")==10 && final.tactics.at("B03")==10 &&
          final.tactics.at("B02")==12 && final.tactics.at("B01")==15);
    std::puts("PASS HXM4/C2: all four reserves, formal cards at 4/5, terminal unspent suffix");
}

void limits(ILockBytes* bytes, IStorage*& storage) {
    snapshot.assign(maxBytes, '\x80');
    CHECK(save(storage));
    CHECK(load(storage, true) && staged == snapshot);
    snapshot.push_back('!');
    CHECK(!save(storage));
    CHECK(writeStream(storage, dataName, snapshot));
    CHECK(writeStream(storage, markerName, marker(snapshot)));
    reject(storage);
    snapshot = "valid";
    CHECK(save(storage));
    reopen(bytes, storage, STGM_READ);
    CHECK(load(storage, true) && staged == snapshot);
    CHECK(!save(storage));
    snapshot.clear();
    CHECK(!save(storage));
    CHECK(load(storage, true) && staged == "valid");
    CHECK(!save(nullptr));
    reject(nullptr);
    std::puts("PASS campaign storage: size limits, read-only container, null storage");
}
}

int main() {
    CHECK(SUCCEEDED(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED)));
    ILockBytes* bytes = nullptr;
    IStorage* storage = nullptr;
    CHECK(CreateILockBytesOnHGlobal(nullptr, TRUE, &bytes) == S_OK);
    CHECK(StgCreateDocfileOnILockBytes(bytes, STGM_CREATE | STGM_READWRITE | STGM_SHARE_EXCLUSIVE,
                                      0, &storage) == S_OK);
    roundTrip(bytes, storage);
    corruption(storage);
    campaignIntegration(bytes, storage);
    sixRoundStorage(bytes, storage);
    semanticChecks();
    frameChecks();
    limits(bytes, storage);
    storage->Release();
    bytes->Release();
    CoUninitialize();
}
