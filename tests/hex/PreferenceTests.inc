// Included by SessionTests.cpp inside its anonymous namespace. Use the real
// simulator, live catalog and recording reader, including ordinary HX5 games.
namespace preference_checks {
using Weights = std::array<unsigned,3>;

Match match(unsigned seats=1) {
    Match m;
    m.draftPreferences=true;
    m.houses=seats;
    m.sides.assign(seats,0);
    m.factions.assign(seats,"Allied");
    m.subfactions.assign(seats,"USA");
    return m;
}

Catalog commonPool() {
    return subset({"HX_U_UNI_01","HX_U_UNI_02","HX_U_UNI_06","HX_U_UNI_08",
                   "HX_A_INF_01","HX_A_ECO_01","HX_A_IFV_01","HX_A_IFV_02",
                   "HX_US_ARM_01","HX_US_ARM_02","HX_US_ARM_03","HX_US_INF_01"});
}

Intent command(const Game& g, House h, unsigned tier) {
    return {h,g.session.view(h).lastSequence+1,Operation::SetPreference,0,0,tier};
}

Key rng(const Game& g) {
    const auto bytes=g.session.save();
    const auto end=bytes.find('\n');
    return Key(std::stoul(bytes.substr(bytes.rfind(' ',end)+1,end)));
}

bool sameHand(const Offer& a,const Offer& b) {
    return a.version==b.version && a.choices==b.choices &&
           a.rarities==b.rarities && a.locked==b.locked;
}

void choose(Game& g,unsigned tier,House h=0) {
    const auto before=g.session.view(h);
    const auto seed=rng(g);
    const auto out=g.step({command(g,h,tier)});
    const auto& after=g.session.view(h);
    CHECK(out.results.size()==1 && out.results.front().second==Result::Ok);
    CHECK(!out.cashDelta[h] && after.preference==tier && rng(g)==seed);
    CHECK(after.lastSequence==before.lastSequence+1 && after.offerSerial==before.offerSerial);
    CHECK(sameHand(before.offer,after.offer) && sameHand(before.savedOffer,after.savedOffer));
    CHECK(after.rerolls==before.rerolls && after.paidRerolls==before.paidRerolls &&
          after.altActive==before.altActive && after.queue.size()==before.queue.size() &&
          after.grants.size()==before.grants.size());
    for(size_t i=0;i<before.queue.size();++i) {
        const auto& a=before.queue[i];
        const auto& b=after.queue[i];
        CHECK(a.id==b.id && a.source==b.source && a.origin==b.origin && a.rarity==b.rarity);
    }
}

Weights baseWeights(Source s) {
    switch(s) {
    case Source::Initial: case Source::Buy1: case Source::Buy2:
    case Source::Buy3: case Source::BuyRepeat: return {1,1,1};
    case Source::Relief: return {3,2,1};
    default: return {1,2,3};
    }
}

void weights() {
    using S=Source;
    for(auto source:{S::Initial,S::Buy1,S::Buy2,S::Buy3,S::BuyRepeat,S::Relief,
                     S::Time1,S::Time2,S::Time3,S::Time4,S::Time5,S::N1,S::N2,S::N3,
                     S::ExtraTime,S::Supply,S::Test,S::FateGift}) {
        const bool buy=source==S::Buy1 || source==S::Buy2 || source==S::Buy3 || source==S::BuyRepeat;
        const auto groups=hex::draft::groupWeights(source);
        CHECK(groups[0]==(buy?1u:2u) && groups[1]==(buy||source==S::Relief?1u:3u));
        for(unsigned mask=0;mask<8;++mask) {
            const std::array<bool,3> available{bool(mask&1),bool(mask&2),bool(mask&4)};
            for(unsigned preference=0;preference<=3;++preference) {
                auto expected=baseWeights(source);
                for(unsigned i=0;i<3;++i) {
                    if(preference) expected[i]=i+1==preference?3u:1u;
                    if(!available[i]) expected[i]=0;
                }
                CHECK(hex::draft::tierWeights(source,available,preference)==expected);
            }
        }
    }
}

unsigned category(const Catalog& defs,const HouseState& player,size_t slot=0) {
    const auto& card=defs.at(player.offer.choices.at(slot));
    if(card.pool=="Universal") return 0;
    if(card.pool=="Faction:"+player.faction) return 1;
    CHECK(card.pool=="SubFaction:"+player.subfaction);
    return 2;
}

// Prime only the RNG in a real pending snapshot. Each case uses an actual
// token acquired through the ordinary timeline, order, AI or gift path.
// With no successors available, the first draw sets rarity and the second
// chooses the category. Cover every residue once without a sampling margin.
Key seedFor(unsigned bound,unsigned residue,bool reroll=false) {
    const auto next=[](Key x) { x^=x<<13; x^=x>>17; x^=x<<5; return x; };
    for(Key seed=1;seed<100000;++seed) {
        const auto a=next(seed), b=next(a);
        if(reroll) {
            if(a<=UINT32_MAX-UINT32_MAX%bound && (a-1)%bound==residue) return seed;
            continue;
        }
        if(a>UINT32_MAX-UINT32_MAX%100u || b>UINT32_MAX-UINT32_MAX%bound) continue;
        if((a-1)%100<75 && (b-1)%bound==residue) return seed;
    }
    throw std::runtime_error("no seed for tier fixture");
}

void prime(Game& g,Key seed) {
    auto body=g.session.save();
    body.resize(body.rfind('#'));
    const auto end=body.find('\n');
    const auto start=body.rfind(' ',end)+1;
    body.replace(start,end-start,std::to_string(seed));
    CHECK(g.session.restore(withSaveChecksum(body)));
}

void verifyDeal(const Game& pending,const Catalog& defs,Source source,unsigned mask=7,House h=0) {
    const auto& p=pending.session.view(h);
    CHECK(!p.offer.version && !p.queue.empty() && p.queue.front().source==source);
    const auto& config=pending.session.matchConfig();
    const bool ai=(config.aiMask & (1u<<h))!=0;
    const bool legacy=config.legacyPreferenceWeights;
    const bool human=config.draftPreferences && !ai;
    for(unsigned preference=human?1u:0u;preference<=(human?3u:0u);++preference) {
        auto expected=baseWeights(source);
        const unsigned sum=expected[0]+expected[1]+expected[2];
        for(unsigned i=0;i<3;++i) {
            if(human && legacy) {
                CHECK(mask==7);
                expected[i]=3*expected[i]+(i+1==preference?2*sum:0);
            } else if(human) expected[i]=(i+1==preference?3u:1u);
            if(!(mask & (1u<<i))) expected[i]=0;
        }
        const auto bound=expected[0]+expected[1]+expected[2];
        Weights hits{};
        for(unsigned residue=0;residue<bound;++residue) {
            auto g=pending;
            prime(g,seedFor(bound,residue));
            if(human) choose(g,preference,h);
            if(ai) {
                std::vector<Intent> commands;
                g.session.appendAiCommands(g.facts,commands);
                CHECK(commands.size()==1 && commands.front().house==h && commands.front().op==Operation::Open);
                CHECK(g.step(commands).results.at(0).second==Result::Ok);
            } else stepIntent(g,h,Operation::Open);
            const auto& after=g.session.view(h);
            CHECK(after.offer.rarities.front()==p.queue.front().rarity);
            const auto actual=category(defs,after);
            ++hits[actual];
            CHECK(actual==(residue<expected[2]?2u:residue<expected[1]+expected[2]?1u:0u));
        }
        CHECK(hits==expected);
    }
}

Catalog sourcePool(unsigned mask=7,const std::string& extra={}) {
    std::string data=extra;
    const char* pools[]={"Universal","Faction:Allied","SubFaction:USA"};
    for(unsigned i=0;i<3;++i) if(mask & (1u<<i)) {
        for(auto rarity:{"Common","Rare","Prismatic"}) for(unsigned j=0;j<7;++j) {
            const auto name=std::to_string(i)+rarity[0]+std::to_string(j);
            data+="[HX_TEST_"+name+"]\nName=Test"+name+"\nEffect=Data\nPool="+pools[i]+
                  "\nRarity="+rarity+"\n";
        }
    }
    return parse(data);
}

void sources(const Catalog& original) {
    const char* factions[]={"Allied","Soviet","Epsilon","Foehn"};
    const char* countries[]={"USA","EU","Pacific","USSR","Latin","Chinese",
                             "PsiCorps","ScorpionCell","Headquaters","Guild1","Guild2","Guild3"};
    for(int i=0;i<12;++i) {
        auto m=match();
        m.sides={i/3}; m.factions={factions[i/3]}; m.subfactions={countries[i]};
        Game g(m,original);
        g.step();
        verifyDeal(g,original,Source::Initial);
    }
    const auto defs=sourcePool();
    auto m=match();
    m.extraTimeCards=1;
    m.testMode=true;
    Game timed(m,defs);
    timed.facts[0].nodes={true,true,true};
    timed.facts[0].initialBaseKilled=true;
    timed.step();
    choose(timed,2);
    for(unsigned tier=1;tier<=3;++tier) {
        timed.until(std::max(timed.session.frame(),timed.state().buyAfter));
        timed.act(Operation::Buy,tier);
    }
    timed.until(TimeBeatFrames[5]+ExtraTimeIntervalFrames);
    timed.act(Operation::Test);
    std::set<Source> seen;
    while(!timed.state().queue.empty()) {
        const auto source=timed.state().queue.front().source;
        if(!seen.insert(source).second) break;
        verifyDeal(timed,defs,source);
        timed.open(); timed.act(Operation::Pick);
    }
    for(auto source:{Source::Initial,Source::Time1,Source::Time2,Source::Time3,Source::Time4,Source::Time5,
                     Source::N1,Source::N2,Source::N3,Source::Buy1,Source::Buy2,Source::Buy3,Source::Relief,
                     Source::ExtraTime,Source::Test}) CHECK(seen.count(source));
    m.buyRounds=2;
    Game repeat(m,defs);
    repeat.step(); choose(repeat,2); repeat.open(); repeat.act(Operation::Pick);
    repeat.act(Operation::Buy,1);
    verifyDeal(repeat,defs,Source::BuyRepeat);

    // A missing preferred category leaves two equal weights, even for
    // Relief and Time1, whose legacy source weights were not equal.
    for(unsigned mask:{1u,2u,3u,4u,5u,6u}) {
        const auto partial=sourcePool(mask);
        Game g(match(),partial);
        g.step(); choose(g,3); g.open(); g.act(Operation::Pick);
        reliefToken(g);
        verifyDeal(g,partial,Source::Relief,mask);
        g.open(); g.act(Operation::Pick);
        g.until(TimeBeatFrames[1]);
        verifyDeal(g,partial,Source::Time1,mask);
    }

    // The same sources must retain the old integer bounds for HX6
    // recordings. AI gets unmodified source weights under both rules.
    for(bool legacy:{false,true}) for(bool ai:{false,true}) {
        if(!legacy && !ai) continue;
        auto profile=match();
        profile.legacyPreferenceWeights=legacy;
        profile.aiMask=unsigned(ai);
        Game g(profile,defs);
        g.step();
        if(!ai) choose(g,2);
        g.open(); g.act(Operation::Pick);
        reliefToken(g);
        verifyDeal(g,defs,Source::Relief);
        g.open(); g.act(Operation::Pick);
        g.until(TimeBeatFrames[1]);
        verifyDeal(g,defs,Source::Time1);
    }
    for(bool gift:{false,true}) {
        const Id card=gift?"HX_U_DRF_14":"HX_U_DRF_12";
        const auto grantPool=sourcePool(7,section(card));
        auto two=match(2);
        two.initialRerolls=10;
        Game g(two,grantPool);
        g.step(); choose(g,1); g.open(); g.act(Operation::Pick);
        choose(g,2,1);
        stepIntent(g,1,Operation::Open);
        stepIntent(g,1,Operation::Pick);
        reliefToken(g);
        g.open();
        for(int i=0;!g.has(card) && i<25;++i) g.act(Operation::Reroll);
        CHECK(g.has(card));
        if(gift) stepIntent(g,0,Operation::Pick,slotOf(g,0,card),{},1);
        else g.pick(card);
        verifyDeal(g,grantPool,gift?Source::FateGift:Source::Supply,7,gift?1:0);
    }

    Game empty(match(),subset({"HX_U_STR_01"}));
    empty.step(); choose(empty,3); empty.open();
    for(const auto& id:empty.state().offer.choices) CHECK(isTactic(id) && id.back()=='C');
    const auto sparse=subset({"HX_U_UNI_06","HX_A_INF_01","HX_EU_ARM_01","HX_U_STR_01"});
    Game missing(match(),sparse);
    missing.step(); choose(missing,3); missing.open();
    CHECK(missing.has("HX_U_UNI_06") && missing.has("HX_A_INF_01") &&
          !missing.has("HX_EU_ARM_01") && isTactic(missing.state().offer.choices[2]));
}

void commands() {
    auto m=match();
    const auto defs=commonPool();
    Game g(m,defs);
    g.step();
    const auto first=g.state().queue.front().id;
    const auto originalRng=rng(g);
    g.act(Operation::Open,0,Result::Invalid);
    CHECK(!g.state().offer.version && g.state().queue.front().id==first && rng(g)==originalRng);
    for(unsigned n=0;n<8;++n) {
        auto bad=command(g,0,1);
        switch(n) {
        case 0: bad.argument=0; break;
        case 1: bad.argument=4; break;
        case 2: bad.token=first; break;
        case 3: bad.version=1; break;
        case 4: bad.targets={"HX_U_UNI_06"}; break;
        case 5: bad.targetHouse=0; break;
        case 6: bad.targetX=5; break;
        case 7: bad.targetY=7; break;
        }
        CHECK(!net::encode(bad,&defs));
        CHECK(g.step({bad}).results.front().second==Result::Invalid);
        CHECK(!g.state().preference && !g.state().offer.version && rng(g)==originalRng);
    }
    const auto cmd=command(g,0,3);
    const auto batch=g.step({{0,cmd.sequence+1,Operation::Open,first,0},cmd});
    CHECK(batch.results.size()==2 && batch.results[0].second==Result::Ok && batch.results[1].second==Result::Ok);
    CHECK(g.state().preference==3 && g.state().offer.version);
    const auto opened=g.state().offer;
    CHECK(g.step({cmd}).results.front().second==Result::Duplicate);
    choose(g,3);
    CHECK(sameHand(opened,g.state().offer));
    auto inactive=command(g,0,1);
    g.facts[0].active=false;
    CHECK(g.step({inactive}).results.front().second==Result::NotActive && g.state().preference==3);
    inactive.house=8;
    CHECK(!net::encode(inactive) && g.step({inactive}).results.front().second==Result::NotActive);

    m.draftPreferences=false;
    Game old(m,defs);
    old.step();
    CHECK(old.step({command(old,0,1)}).results.front().second==Result::Invalid);
    old.open();
    CHECK(!old.state().preference && old.state().offer.version && old.session.save().find("HX5 ")==0);
    m.aiMask=1;
    Game oldAi(m,defs);
    m.draftPreferences=true;
    Game ai(m,defs);
    ai.step(); oldAi.step();
    CHECK(ai.step({command(ai,0,2)}).results.front().second==Result::Invalid);
    oldAi.step({command(oldAi,0,2)});
    for(int step=0;step<2;++step) {
        std::vector<Intent> a,b;
        ai.session.appendAiCommands(ai.facts,a);
        oldAi.session.appendAiCommands(oldAi.facts,b);
        CHECK(a.size()==1 && b.size()==1 && net::sameIntent(a.front(),b.front()));
        ai.step(a); oldAi.step(b);
        CHECK(!ai.state().preference && rng(ai)==rng(oldAi) && sameHand(ai.state().offer,oldAi.state().offer));
    }
    CHECK(ai.state().grants.front().card==oldAi.state().grants.front().card);
}

void verifyReroll(const Game& opened,const Catalog& defs) {
    // commonPool has four choices per category. Excluding the old three
    // never empties a category before the first unlocked slot. Unlike Open,
    // the first draw here is already the category roll (no rarity draw).
    for(unsigned pref=1;pref<=3;++pref) {
        Weights hits{};
        for(unsigned residue=0;residue<5;++residue) {
            auto g=opened;
            prime(g,seedFor(5,residue,true));
            choose(g,pref);
            const auto& before=opened.state().offer;
            const auto result=g.act(Operation::Reroll);
            CHECK(result.cashDelta[0]==(opened.state().rerolls?0:-3000));
            CHECK(g.state().offer.rarities==before.rarities && g.state().offer.locked==before.locked);
            CHECK(g.state().offer.choices[0]==before.choices[0]);
            ++hits[category(defs,g.state(),1)];
        }
        for(unsigned t=0;t<3;++t) CHECK(hits[t]==(t+1==pref?3u:1u));
    }
}

void switching() {
    auto m=match();
    m.initialRerolls=1;
    const auto defs=commonPool();
    Game g(m,defs);
    g.step();
    choose(g,3);
    g.open();
    const auto first=g.state().offer;
    CHECK(first.choices.size()==3);
    g.act(Operation::Lock,0);
    verifyReroll(g,defs);
    choose(g,1);
    g.act(Operation::Reroll);
    CHECK(!g.state().rerolls && !g.state().paidRerolls && g.state().offer.rarities==first.rarities);
    for(size_t i:{1u,2u}) CHECK(!g.has(first.choices[i]));
    verifyReroll(g,defs);
    choose(g,2);
    const auto saved=g.session.save();
    Game restored(m,defs);
    restored.facts=g.facts;
    CHECK(restored.session.restore(saved) && restored.session.save()==saved);
    for(auto* game:{&g,&restored}) {
        const auto previous=game->state().offer;
        const auto fee=game->act(Operation::Reroll);
        const auto& row=game->state().offer;
        CHECK(fee.cashDelta[0]==-3000 && game->state().paidRerolls==1);
        CHECK(row.locked[0] && row.choices[0]==first.choices[0] && row.rarities==first.rarities);
        for(size_t i:{1u,2u}) CHECK(!game->has(previous.choices[i]));
        game->act(Operation::Lock,1);
        game->act(Operation::Lock,2);
        choose(*game,1);
        const auto seed=rng(*game);
        CHECK(!game->act(Operation::Reroll,0,Result::Invalid).cashDelta[0] && rng(*game)==seed);
        game->act(Operation::Pick);
        CHECK(game->state().queue.empty());
        choose(*game,2);
        game->act(Operation::Buy,1);
        choose(*game,3);
        verifyDeal(*game,defs,Source::Buy1);
        game->open();
    }
    CHECK(restored.session.save()==g.session.save());

    // A transferred token keeps its source but uses the recipient's current
    // preference and eligibility, even when it was queued before they chose.
    Game gifted(match(2),defs);
    gifted.facts[0].team=gifted.facts[1].team=4;
    gifted.step();
    choose(gifted,1);
    gifted.act(Operation::Gift,1);
    CHECK(gifted.session.view(1).queue.size()==2 && !gifted.session.view(1).preference);
    choose(gifted,2,1);
    stepIntent(gifted,1,Operation::Open);
    stepIntent(gifted,1,Operation::Pick);
    CHECK(!gifted.session.view(1).queue.front().origin);
    choose(gifted,3,1);
    verifyDeal(gifted,defs,Source::Initial,7,1);
    CHECK(gifted.state().preference==1);

    // Changing the selected category cannot shift the 1:1 successor
    // lottery on a Buy token. There is one card in each group.
    const auto groupDefs=parse(section("HX_U_UNI_06")+section("HX_US_ARM_01")+
        "[HX_TEST_NEXT]\nName=Next\nRarity=Common\nEffect=Data\nPrereq=HX_U_UNI_06\n");
    for(unsigned i=1;i<=16;++i) {
        m.seed=i;
        Game a(m,groupDefs);
        a.step(); choose(a,1); a.open(); a.pick("HX_U_UNI_06");
        a.act(Operation::Buy,1);
        auto b=a;
        choose(a,1); choose(b,3);
        a.open(); b.open();
        CHECK(sameHand(a.state().offer,b.state().offer) && rng(a)==rng(b));
    }
}

void pages() {
    auto m=match();
    m.seed=5; // The initial faction roll takes the only buildable infiltration card.
    const std::string prismatic="[HX.DRAFT]\nCommonWeights=0,0,100\n";
    // A lost production permission invalidates only the affected slot.
    const auto cards=subset({"HX_A_T4_01","HX_US_ARM_20","HX_US_ARM_21","HX_US_ARM_22",
                             "HX_US_ARM_23","HX_U_STR_05"},prismatic);
    Game repair(m,cards);
    repair.step();
    repair.facts[0].buildable={"QUICK"};
    choose(repair,2);
    repair.open();
    CHECK(repair.state().offer.choices[0]=="HX_A_T4_01");
    choose(repair,3);
    const auto prior=repair.state().offer;
    repair.facts[0].buildable.clear();
    repair.act(Operation::Pick,0,Result::Stale);
    CHECK(repair.state().offer.version>prior.version && !repair.has("HX_A_T4_01"));
    CHECK(cards.at(repair.state().offer.choices[0]).pool=="SubFaction:USA");
    for(size_t i:{1u,2u}) CHECK(repair.state().offer.choices[i]==prior.choices[i]);
    CHECK(repair.state().offer.rarities==prior.rarities);

    m.seed=2; // Both universal cards appear on the original page.
    Game alt(m,subset({"HX_U_STR_21","HX_U_STR_05","HX_US_ARM_20","HX_US_ARM_21",
                       "HX_US_ARM_22","HX_US_ARM_23","HX_US_ARM_24"},prismatic));
    alt.step();
    choose(alt,1);
    alt.open();
    CHECK(alt.has("HX_U_STR_21") && alt.has("HX_U_STR_05"));
    const auto original=alt.state().offer;
    choose(alt,3);
    alt.pick("HX_U_STR_21");
    CHECK(alt.state().altActive && sameHand(alt.state().savedOffer,original));
    for(const auto& id:alt.state().offer.choices) CHECK(id.rfind("HX_US_",0)==0);
    choose(alt,2);
    const auto saved=alt.session.save();
    CHECK(alt.session.restore(saved) && alt.session.save()==saved);
    alt.act(Operation::Return);
    CHECK(!alt.state().altActive && !alt.has("HX_U_STR_21") && alt.has("HX_U_STR_05"));
    for(size_t i=0;i<original.choices.size();++i)
        if(original.choices[i]!="HX_U_STR_21") CHECK(alt.state().offer.choices[i]==original.choices[i]);
}

void specialDraws() {
    const auto m=match();
    const auto defs=subset({"HX_U_DRF_01","HX_US_ARM_01","HX_US_ARM_02","HX_US_ARM_03","HX_US_INF_01",
                            "HX_A_INF_01","HX_A_ECO_01","HX_A_IFV_01","HX_A_IFV_02"});
    Game four(m,defs);
    four.step(); choose(four,1); four.open(); four.pick("HX_U_DRF_01");
    four.act(Operation::Buy,1);
    choose(four,3); four.open();
    CHECK(four.state().offer.choices.size()==4);
    CHECK(std::set<Id>(four.state().offer.choices.begin(),four.state().offer.choices.end()).size()==4);
    four.act(Operation::Lock,3);
    const auto hand=four.state().offer;
    choose(four,2);
    four.act(Operation::Reroll);
    const auto& updated=four.state().offer;
    CHECK(updated.locked==hand.locked && updated.choices[3]==hand.choices[3] && updated.rarities==hand.rarities);
    for(unsigned i=0;i<3;++i) CHECK(!four.has(hand.choices[i]));
    CHECK(four.session.restore(four.session.save()));

    // Preferences operate only at the category lottery. The Master's two
    // direct grants and CardCopy's explicit targets bypass this lottery.
    const std::string prism="[HX.DRAFT]\nCommonWeights=0,0,100\n";
    Game a(m,subset({"HX_U_STR_15","HX_U_UNI_01","HX_A_IFV_01","HX_US_ARM_01","HX_U_ECO_03"},prism));
    a.step(); choose(a,1); a.open();
    auto b=a;
    choose(a,1); choose(b,3);
    a.pick("HX_U_STR_15"); b.pick("HX_U_STR_15");
    CHECK(a.state().grants.size()==3 && b.state().grants.size()==3 && rng(a)==rng(b));
    for(size_t i=0;i<3;++i) CHECK(a.state().grants[i].card==b.state().grants[i].card);

    Game copy(m,subset({"HX_U_STR_25","HX_U_UNI_01","HX_A_IFV_01","HX_US_ARM_01","HX_EU_ARM_01"},prism));
    copy.facts[0].copyable={"HX_U_UNI_01","HX_A_IFV_01","HX_US_ARM_01","HX_EU_ARM_01"};
    copy.step(); choose(copy,3); copy.open();
    const auto options=copy.session.choicesFor(0,"HX_U_STR_25",&copy.facts[0]);
    CHECK(options.size()==3 && std::find(options.begin(),options.end(),"HX_EU_ARM_01")==options.end());
    choose(copy,1);
    CHECK(options==copy.session.choicesFor(0,"HX_U_STR_25",&copy.facts[0]));
    copy.pickTargets("HX_U_STR_25",{"HX_US_ARM_01"});
    CHECK(copy.state().grants.size()==1 && copy.state().grants[0].card=="HX_US_ARM_01");
}

void snapshots(bool legacyWeights) {
    const auto defs=commonPool();
    auto m=match(3); m.aiMask=4;
    m.legacyPreferenceWeights=legacyWeights;
    Game g(m,defs);
    g.step();
    CHECK(g.session.restore(g.session.save()));
    const auto invalid=[&](const std::string& needle,const std::string& replacement) {
        const auto original=g.session.save();
        auto body=original.substr(0,original.rfind('#'));
        const auto offset=body.find(needle);
        CHECK(offset!=body.npos);
        body.replace(offset,needle.size(),replacement);
        CHECK(!g.session.restore(withSaveChecksum(body)) && g.session.save()==original);
    };
    // A zero version cannot hide a populated saved hand, even before any
    // command has been accepted. Recompute the checksum to reach validation.
    invalid("\n0 0\n0 0\n0\n","\n0 0\n0 1 0 0 HX_U_UNI_06\n0\n");
    invalid("\nP 4 0 0 0\n","\nP 4 1 0 0\n");
    choose(g,3);
    choose(g,2,1);
    g.open();
    invalid("\n1 3 0 0 ","\n2 3 0 0 "); // version must agree with offerSerial
    invalid("\n0 0\n0\n","\n1 1 0 0 HX_U_UNI_06\n0\n"); // no inactive backup page
    const auto bytes=g.session.save();
    CHECK(bytes.find(legacyWeights?"HX6 ":"HX7 ")==0);
    const auto pos=bytes.find("\nP 4 3 2 0\n");
    CHECK(pos!=bytes.npos);
    for(auto replacement:{"P 4 0 2 0","P 4 4 2 0","P 4 3 2 1","P 0 3 2 0","P 4 3 2","P 4 3 2 0 0","Q 4 3 2 0"}) {
        auto body=bytes.substr(0,bytes.rfind('#'));
        body.replace(pos+1,9,replacement);
        CHECK(!g.session.restore(withSaveChecksum(body)) && g.session.save()==bytes);
    }
    auto wrong=m; wrong.aiMask=0;
    CHECK(!CardSession(defs,wrong).restore(bytes) && !CardSession(sourcePool(),m).restore(bytes));
    wrong=m; wrong.legacyPreferenceWeights=!legacyWeights;
    CHECK(!CardSession(defs,wrong).restore(bytes));
    m.draftPreferences=false;
    m.legacyPreferenceWeights=false;
    CardSession legacy(defs,m);
    CHECK(!legacy.restore(bytes) && !g.session.restore(legacy.save()));
    CHECK(g.session.save()==bytes && g.session.restore(bytes));
    g.act(Operation::Pick);
    CHECK(!g.state().offer.version && g.state().offerSerial);
    invalid("\nP 4 3 2 0\n","\nP 4 0 2 0\n"); // cannot unchoose after finishing the first offer
    Game fresh(match(3),defs);
    for(House h=0;h<3;++h) CHECK(!fresh.session.view(h).preference);
}

void network() {
    auto m=match(3); m.aiMask=4;
    const auto defs=commonPool();
    const auto signature=net::signature(m,defs.fingerprint(),"USA USA USA");
    auto old=m; old.draftPreferences=false;
    static_assert(net::protocol==11 && net::simulationRevision==13);
    CHECK(net::signature(old,defs.fingerprint(),"USA USA USA")!=signature);
    old.draftPreferences=old.legacyPreferenceWeights=true;
    CHECK(net::signature(old,defs.fingerprint(),"USA USA USA")!=signature);
    Game left(m,defs),right(m,defs);
    left.step(); right.step();
    net::Sync a,b;
    a.draftPreferences=b.draftPreferences=true;
    a.humans=b.humans=3;
    a.expected=b.expected=signature;
    const auto control=command(left,0,3);
    const auto packet=net::encode(control);
    CHECK(packet && packet->code==(net::tag|0xa3u));
    net::Delivery delivery;
    unsigned attempts=0;
    auto busy=[&](net::Packet wire) {
        CHECK(wire.code==packet->code && wire.sequence==control.sequence);
        return ++attempts==3;
    };
    for(int t:{10,11,12,13,461}) CHECK(delivery.update(t,control,&defs,busy));
    CHECK(attempts==3 && !delivery.update(462,control,&defs,busy) && !left.state().preference);
    delivery={};
    auto full=[](net::Packet){return false;};
    CHECK(delivery.update(10,control,&defs,full) && !delivery.update(460,control,&defs,full));
    CHECK(!a.accept(0,*packet,left.state(),&defs));
    auto stale=a.greeting();
    --stale.sequence;
    auto mismatch=a;
    CHECK(!mismatch.accept(0,stale,left.state()) && mismatch.mismatch);
    for(auto* sync:{&a,&b}) {
        for(House h:{1u,0u}) CHECK(sync->accept(h,a.greeting(),left.session.view(h)));
        CHECK(sync->ready());
    }
    auto disabled=a; disabled.draftPreferences=false;
    CHECK(!disabled.accept(0,*packet,left.state()));
    CHECK(!a.accept(2,*packet,left.session.view(2)) && !a.accept(8,*packet,left.state()));
    const auto premature=net::encode({0,1,Operation::Open,left.state().queue.front().id});
    CHECK(premature && !a.accept(0,*premature,left.state()));
    for(Key mask:{0x100u,0x200u,0x400u,0x2000u,0x4000u,0x8000u}) {
        auto bad=*packet;
        bad.code|=mask;
        CHECK(!a.accept(0,bad,left.state(),&defs));
    }
    for(const auto& bad:std::vector<net::Packet>{{packet->code,0,0,0},{packet->code,2,0,0},
             {packet->code,1,1,0},{packet->code,1,0,1},{net::tag|0xa0u,1,0,0},{net::tag|0xa4u,1,0,0}})
        CHECK(!a.accept(0,bad,left.state(),&defs));
    CHECK(a.inbox.empty());

    auto send=[&](const Intent& x,const Intent& y) {
        for(auto* sync:{&a,&b}) {
            auto& g=sync==&a?left:right;
            for(const auto* cmd:{sync==&a?&x:&y,sync==&a?&y:&x}) {
                const auto wire=net::encode(*cmd,&defs);
                const auto& seat=g.session.view(cmd->house);
                CHECK(wire && sync->accept(cmd->house,*wire,seat,&defs));
                CHECK(net::sameIntent(*cmd,sync->inbox.back()));
                CHECK(!sync->accept(cmd->house,*wire,seat,&defs));
            }
            const auto report=g.step(sync->inbox);
            sync->inbox.clear();
            CHECK(report.results.size()==2);
            for(const auto& entry:report.results) CHECK(entry.second==Result::Ok);
        }
        CHECK(left.session.save()==right.session.save());
    };
    auto late=control;
    late.argument=2;
    CHECK(!net::sameIntent(late,control));
    send(control,command(left,1,1));
    CHECK(!a.accept(0,*packet,left.state()) && !left.session.view(2).preference);
    const auto op=[&](House h,Operation operation) {
        const auto& p=left.session.view(h);
        return Intent{h,p.lastSequence+1,operation,p.queue.front().id,p.offer.version};
    };
    send(op(0,Operation::Open),op(1,Operation::Open));
    CHECK(left.state().preference==3 && left.session.view(1).preference==1);
    send(op(0,Operation::Lock),command(left,1,3));
    send(command(left,0,2),op(1,Operation::Reroll));
    send(op(0,Operation::Pick),op(1,Operation::Pick));
    CHECK(left.state().queue.empty() && left.session.view(1).queue.empty());
    send(command(left,0,1),command(left,1,2));
    CHECK(left.state().preference==1 && left.session.view(1).preference==2);
}

void recordings(const Catalog& original) {
    for(bool weighted:{false,true}) for(bool online:{false,true}) {
        auto m=match(2);
        m.legacyPreferenceWeights=weighted;
        auto defs=original;
        const int format=(weighted?20:22)+int(online);
        defs.restrictTo([&](const Card& c) {
            return online ? net::enabled(c.effect) : runtime::available(c.effect,true,0,format);
        });
        std::stringstream trace;
        recording::header(trace,online,true,0,m,defs);
        CHECK(trace.str().find("HXF"+std::to_string(format)+" ")==0);
        Game g(m,defs);
        const auto frame=[&](std::vector<Intent> commands) {
            const auto n=g.session.frame()+1;
            if(!commands.empty()) {
                trace<<"C "<<n<<' '<<commands.size();
                for(const auto& cmd:commands)
                    trace<<' '<<cmd.house<<' '<<cmd.sequence<<' '<<int(cmd.op)<<' '<<cmd.argument
                         <<' '<<cmd.token<<' '<<cmd.version<<" -1 -1 0 -1";
                trace<<'\n';
            }
            trace<<"F "<<n<<" 2";
            for(const auto& f:g.facts) trace<<" 1 -1 "<<f.balance<<" 0 0 0 0 0 0 0 0 0 0 0";
            const auto report=g.step(commands);
            for(const auto& r:report.results) CHECK(r.second==Result::Ok);
            trace<<"\nD "<<std::hex<<stateDigest(g.session.save())<<std::dec<<' '<<n<<'\n';
        };
        frame({});
        frame({command(g,1,3),command(g,0,1)});
        frame({{0,2,Operation::Open,g.state().queue.front().id},
               {1,2,Operation::Open,g.session.view(1).queue.front().id}});
        frame({{0,3,Operation::Lock,g.state().queue.front().id,g.state().offer.version,1},command(g,1,1)});
        frame({command(g,0,3)});
        frame({{0,5,Operation::Reroll,g.state().queue.front().id,g.state().offer.version}});
        std::istringstream input(trace.str());
        replayRecording(input);
        const auto invalid=[&](const Match& settings,const char* line) {
            std::istringstream in(line);
            auto out=command(g,0,1);
            const auto before=out;
            CHECK(!recording::readCommand(in,settings,out) && net::sameIntent(before,out));
        };
        for(const auto* text:{"0 1 10 0 0 0 -1 -1 0 -1","0 1 10 -4294967295 0 0 -1 -1 0 -1",
             "0 1 10 1 1 0 -1 -1 0 -1","0 1 10 1 0 0 -1 -1 1 HX_U_UNI_06 -1",
             "1 1 10 1 0 0 -1 -1 0 0","2 1 10 1 0 0 -1 -1 0 -1"}) invalid(m,text);
        m.aiMask=2;
        invalid(m,"1 1 10 1 0 0 -1 -1 0 -1");
        m.draftPreferences=false;
        invalid(m,"0 1 10 1 0 0 -1 -1 0 -1");
    }
}
} // namespace preference_checks

static void preferenceTests(const hex::Catalog& definitions) {
    preference_checks::weights();
    preference_checks::sources(definitions);
    preference_checks::commands();
    preference_checks::switching();
    preference_checks::pages();
    preference_checks::specialDraws();
    preference_checks::snapshots(false);
    preference_checks::snapshots(true);
    preference_checks::network();
    preference_checks::recordings(definitions);
}
