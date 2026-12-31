// Included by SessionTests.cpp inside its anonymous namespace. Use the real
// simulator, live catalog and recording reader, including ordinary HX5 games.
namespace preference_checks {
using Weights = std::array<unsigned,3>;
using Odds = std::array<unsigned,4>;

Match match(unsigned seats=1) {
    Match m;
    m.draftPreferences=true;
    m.houses=seats;
    m.sides.assign(seats,0);
    m.factions.assign(seats,"Allied");
    m.subfactions.assign(seats,"USA");
    return m;
}

Catalog commonPool(unsigned percent) {
    return subset({"HX_U_UNI_01","HX_U_UNI_02","HX_U_UNI_06","HX_U_UNI_08",
                   "HX_A_INF_01","HX_A_ECO_01","HX_A_IFV_01","HX_A_IFV_02",
                   "HX_US_ARM_01","HX_US_ARM_02","HX_US_ARM_03","HX_US_INF_01"},
                  kFixedDraftIni+"PreferencePercent="+std::to_string(percent)+"\n");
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

void weights() {
    using S=Source;
    // Check proportions independently of the common divisor chosen by the
    // sampler. Eliminate empty buckets *before* assigning preference mass.
    for(auto source:{S::Initial,S::Buy1,S::Buy2,S::Buy3,S::BuyRepeat,S::Relief,
                     S::Time1,S::Time2,S::Time3,S::Time4,S::Time5,S::N1,S::N2,S::N3,
                     S::ExtraTime,S::Supply,S::Test,S::FateGift}) {
        const bool buy=source==S::Buy1 || source==S::Buy2 || source==S::Buy3 || source==S::BuyRepeat;
        const bool relief=source==S::Relief;
        const Weights base=buy || source==S::Initial ? Weights{1,1,1} :
                           relief ? Weights{3,2,1} : Weights{1,2,3};
        const auto groups=hex::draft::groupWeights(source);
        CHECK(groups[0]==(buy?1u:2u) && groups[1]==(buy||relief?1u:3u));
        for(unsigned mask=0;mask<8;++mask) {
            const std::array<bool,3> available{bool(mask&1),bool(mask&2),bool(mask&4)};
            unsigned original=0;
            for(unsigned i=0;i<3;++i) if(available[i]) original+=base[i];
            for(unsigned pref=0;pref<=3;++pref) for(unsigned pct:{0u,1u,17u,40u,50u,99u,100u}) {
                const auto result=hex::draft::tierWeights(source,available,pref,pct);
                const auto total=result[0]+result[1]+result[2];
                CHECK((total==0)==(mask==0));
                const unsigned bias=pref && available[pref-1] ? pct : 0;
                for(unsigned i=0;i<3;++i) {
                    const auto expected=available[i] ? base[i]*(100-bias)+(i+1==pref?bias*original:0) : 0u;
                    CHECK(result[i]*100*original==expected*total);
                    if(!bias) CHECK(result[i]==(available[i]?base[i]:0u));
                }
            }
        }
    }
}

void probabilities(const Catalog& defs) {
    CHECK(defs.preferencePercent()==40);
    const auto implicit=subset({"HX_U_UNI_01"});
    const auto specified=subset({"HX_U_UNI_01"},kFixedDraftIni+"PreferencePercent=40\n");
    CHECK(implicit.preferencePercent()==40 && implicit.fingerprint()==specified.fingerprint());
    CHECK(commonPool(0).fingerprint()!=commonPool(100).fingerprint());
    for(auto bad:{"-1","101","40.5","40%","1\nPreferencePercent=2"}) {
        bool rejected=false;
        try { (void)subset({"HX_U_UNI_01"},kFixedDraftIni+"PreferencePercent="+bad+"\n"); }
        catch(const std::invalid_argument&) { rejected=true; }
        CHECK(rejected);
    }
    auto m=match();
    Game usa(m,defs);
    usa.step();
    const auto before=usa.session.save();
    const auto odds=usa.session.preferenceOdds(0,&usa.facts[0],&usa.facts);
    CHECK(odds[0]==(Odds{3750,3750,2500,0}));
    CHECK(odds[1]==(Odds{6250,2250,1500,0}));
    CHECK(odds[2]==(Odds{2250,6250,1500,0}));
    CHECK(odds[3]==(Odds{2750,2750,4500,0}));
    CHECK(usa.session.preferenceOdds(0,&usa.facts[0],&usa.facts)==odds && usa.session.save()==before);
    Game empty(m,subset({"HX_U_STR_01"}));
    empty.step();
    for(const auto& row:empty.session.preferenceOdds(0)) CHECK(row==(Odds{0,0,0,10000}));
    choose(empty,3);
    empty.open();
    for(const auto& id:empty.state().offer.choices) CHECK(isTactic(id) && id.back()=='C');

    // Only one universal and one faction card survive. The absence of
    // exclusive cards must not divert the draw to another rarity or country.
    const auto sparse=subset({"HX_U_UNI_06","HX_A_INF_01","HX_EU_ARM_01","HX_U_STR_01"},
                             kFixedDraftIni+"PreferencePercent=100\n");
    Game missing(m,sparse);
    missing.step();
    CHECK(missing.session.preferenceOdds(0)[3]==(Odds{5000,5000,0,0}));
    choose(missing,3);
    missing.open();
    CHECK(missing.has("HX_U_UNI_06") && missing.has("HX_A_INF_01") &&
          !missing.has("HX_EU_ARM_01") && isTactic(missing.state().offer.choices[2]));

    // Enabling the preference system at zero intensity must be bit-identical
    // to the legacy random sequence, including the draw within each class.
    auto legacy=m;
    legacy.draftPreferences=false;
    const auto zero=commonPool(0);
    for(unsigned i=1;i<=32;++i) {
        m.seed=legacy.seed=2654435761u*i;
        Game a(m,zero),b(legacy,zero);
        a.step(); b.step();
        choose(a,1); b.step();
        a.open(); b.open();
        CHECK(sameHand(a.state().offer,b.state().offer) && rng(a)==rng(b));
    }
}

void previewVsDeal(const Catalog& defs) {
    // No held card means exactly one successor group on the first slot.
    // At 40% all initial category denominators divide 30 (15, 10, 3, 2, 1).
    // Stratify the first two RNG draws to cover every tier interval in each
    // rarity. Compare the UI with the actual dealt records, not a simulation
    // of eligibility or a probabilistic tolerance on a small random sample.
    std::array<std::array<Key,30>,3> seeds{};
    auto next=[](Key x) { x^=x<<13; x^=x>>17; x^=x<<5; return x; };
    unsigned remaining=90;
    for(Key i=1;i<100000 && remaining;++i) {
        const Key seed=i*2654435761u;
        const Key a=next(seed), b=next(a);
        if(a>UINT32_MAX-UINT32_MAX%100u || b>UINT32_MAX-UINT32_MAX%30u) continue;
        const auto roll=(a-1)%100;
        auto& slot=seeds[roll<75?0:roll<95?1:2][(b-1)%30];
        if(!slot) { slot=seed; --remaining; }
    }
    CHECK(!remaining);
    const char* factions[]={"Allied","Soviet","Epsilon","Foehn"};
    const char* countries[]={"USA","EU","Pacific","USSR","Latin","Chinese",
                             "PsiCorps","ScorpionCell","Headquaters","Guild1","Guild2","Guild3"};
    const unsigned mass[]={75,20,5};
    for(int i=0;i<12;++i) {
        auto m=match();
        m.sides={i/3}; m.factions={factions[i/3]}; m.subfactions={countries[i]};
        Game reference(m,defs);
        reference.step();
        ui::PreferencePreview preview;
        auto v=ui::present(reference.session,defs,0,reference.facts[0].balance,&reference.facts[0],&reference.facts);
        preview.update(v,reference.session,defs,reference.facts);
        CHECK(v.preferenceEstimate && v.preferenceCountry!="本方");
        std::array<Odds,4> hits{};
        for(unsigned rarity=0;rarity<3;++rarity) for(auto seed:seeds[rarity]) {
            m.seed=seed;
            Game base(m,defs);
            base.step();
            for(unsigned pref=1;pref<=3;++pref) {
                auto g=base;
                choose(g,pref);
                g.open();
                const auto& row=g.state().offer;
                CHECK(row.choices.size()==3 && unsigned(row.rarities.front())==rarity);
                const auto& first=row.choices.front();
                unsigned tier=3;
                if(!isTactic(first)) {
                    const auto& pool=defs.at(first).pool;
                    if(pool=="Universal") tier=0;
                    else if(pool=="Faction:"+m.factions[0]) tier=1;
                    else if(pool=="SubFaction:"+m.subfactions[0]) tier=2;
                    else CHECK(false);
                }
                hits[pref][tier]+=mass[rarity];
            }
        }
        for(unsigned pref=1;pref<=3;++pref) for(unsigned t=0;t<4;++t) {
            const int difference=int(hits[pref][t]*10000)-int(v.preferenceOdds[pref][t]*3000);
            CHECK(difference>-3000 && difference<3000); // UI rounds to one basis point
        }
    }
}

void commands() {
    auto m=match();
    const auto defs=commonPool(100);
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

void switching() {
    auto m=match();
    m.initialRerolls=1;
    const auto defs=commonPool(100);
    Game g(m,defs);
    g.step();
    choose(g,3);
    g.open();
    const auto first=g.state().offer;
    for(const auto& id:first.choices) CHECK(defs.at(id).pool=="SubFaction:USA");
    g.act(Operation::Lock,0);
    choose(g,1);
    g.act(Operation::Reroll);
    CHECK(!g.state().rerolls && !g.state().paidRerolls && g.state().offer.rarities==first.rarities);
    for(size_t i:{1u,2u}) CHECK(defs.at(g.state().offer.choices[i]).pool=="Universal");
    choose(g,2);
    const auto saved=g.session.save();
    Game restored(m,defs);
    restored.facts=g.facts;
    CHECK(restored.session.restore(saved) && restored.session.save()==saved);
    for(auto* game:{&g,&restored}) {
        const auto fee=game->act(Operation::Reroll);
        const auto& row=game->state().offer;
        CHECK(fee.cashDelta[0]==-3000 && game->state().paidRerolls==1);
        CHECK(row.locked[0] && row.choices[0]==first.choices[0] && row.rarities==first.rarities);
        for(size_t i:{1u,2u}) CHECK(defs.at(row.choices[i]).pool=="Faction:Allied");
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
        game->open();
        for(const auto& id:game->state().offer.choices) CHECK(defs.at(id).pool=="SubFaction:USA");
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
    stepIntent(gifted,1,Operation::Open);
    for(const auto& id:gifted.session.view(1).offer.choices) CHECK(defs.at(id).pool=="SubFaction:USA");
    CHECK(gifted.state().preference==1);

    // Each successor group is selected first. A 100% preference for USA
    // cannot divert the 50% Buy draw reserved for a universal successor.
    const auto groupDefs=parseRaw(section("HX_U_UNI_06")+section("HX_US_ARM_01")+
        "[HX_TEST_NEXT]\nName=Next\nRarity=Common\nEffect=Data\nPrereq=HX_U_UNI_06\n"+
        kFixedDraftIni+"PreferencePercent=100\n");
    Game groups(m,groupDefs);
    groups.step(); choose(groups,1); groups.open(); groups.pick("HX_U_UNI_06");
    groups.act(Operation::Buy,1);
    CHECK(groups.session.preferenceOdds(0)[3]==(Odds{5000,0,5000,0}));
}

void pages() {
    const auto m=match();
    const std::string prismatic="[HX.DRAFT]\nCommonWeights=0,0,100\nPreferencePercent=100\n";
    // A lost production permission invalidates only the affected slot.
    const auto cards=subset({"HX_A_T4_01","HX_US_ARM_20","HX_US_ARM_21","HX_US_ARM_22",
                             "HX_US_ARM_23","HX_U_STR_05"},prismatic);
    Game repair(m,cards);
    repair.step();
    repair.facts[0].buildable={"QUICK"};
    CHECK(repair.session.preferenceOdds(0,&repair.facts[0])[2]==(Odds{0,10000,0,0}));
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
                            "HX_A_INF_01","HX_A_ECO_01","HX_A_IFV_01","HX_A_IFV_02"},
                           kFixedDraftIni+"PreferencePercent=100\n");
    Game four(m,defs);
    four.step(); choose(four,1); four.open(); four.pick("HX_U_DRF_01");
    four.act(Operation::Buy,1);
    choose(four,3); four.open();
    CHECK(four.state().offer.choices.size()==4);
    for(const auto& id:four.state().offer.choices) CHECK(defs.at(id).pool=="SubFaction:USA");
    four.act(Operation::Lock,3);
    const auto hand=four.state().offer;
    choose(four,2);
    four.act(Operation::Reroll);
    const auto& updated=four.state().offer;
    CHECK(updated.locked==hand.locked && updated.choices[3]==hand.choices[3] && updated.rarities==hand.rarities);
    for(unsigned i=0;i<3;++i) CHECK(defs.at(updated.choices[i]).pool=="Faction:Allied");
    CHECK(four.session.restore(four.session.save()));

    // Preferences operate only at the category lottery. The Master's two
    // direct grants and CardCopy's explicit targets bypass this lottery.
    const std::string prism="[HX.DRAFT]\nCommonWeights=0,0,100\nPreferencePercent=100\n";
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

void snapshots() {
    const auto defs=commonPool(40);
    auto m=match(3); m.aiMask=4;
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
    CHECK(bytes.find("HX6 ")==0);
    const auto pos=bytes.find("\nP 4 3 2 0\n");
    CHECK(pos!=bytes.npos);
    for(auto replacement:{"P 4 0 2 0","P 4 4 2 0","P 4 3 2 1","P 0 3 2 0","P 4 3 2","P 4 3 2 0 0","Q 4 3 2 0"}) {
        auto body=bytes.substr(0,bytes.rfind('#'));
        body.replace(pos+1,9,replacement);
        CHECK(!g.session.restore(withSaveChecksum(body)) && g.session.save()==bytes);
    }
    auto wrong=m; wrong.aiMask=0;
    CHECK(!CardSession(defs,wrong).restore(bytes) && !CardSession(commonPool(41),m).restore(bytes));
    m.draftPreferences=false;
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
    const auto defs=commonPool(100);
    const auto signature=net::signature(m,defs.fingerprint(),"USA USA USA");
    auto old=m; old.draftPreferences=false;
    static_assert(net::protocol==11 && net::simulationRevision==10);
    CHECK(net::signature(old,defs.fingerprint(),"USA USA USA")!=signature);
    CHECK(net::signature(m,commonPool(0).fingerprint(),"USA USA USA")!=signature);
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
    CHECK(defs.at(left.state().offer.choices.front()).pool=="SubFaction:USA");
    CHECK(defs.at(left.session.view(1).offer.choices.front()).pool=="Universal");
    send(op(0,Operation::Lock),command(left,1,3));
    send(command(left,0,2),op(1,Operation::Reroll));
    send(op(0,Operation::Pick),op(1,Operation::Pick));
    CHECK(left.state().queue.empty() && left.session.view(1).queue.empty());
    send(command(left,0,1),command(left,1,2));
    CHECK(left.state().preference==1 && left.session.view(1).preference==2);
}

void recordings(const Catalog& original) {
    for(bool online:{false,true}) {
        auto m=match(2);
        auto defs=original;
        const int format=online?21:20;
        defs.restrictTo([&](const Card& c) {
            return online ? net::enabled(c.effect) : runtime::available(c.effect,true,0,format);
        });
        std::stringstream trace;
        recording::header(trace,online,true,0,m,defs);
        CHECK(trace.str().find(online?"HXF21 ":"HXF20 ")==0);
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
    preference_checks::probabilities(definitions);
    preference_checks::previewVsDeal(definitions);
    preference_checks::commands();
    preference_checks::switching();
    preference_checks::pages();
    preference_checks::specialDraws();
    preference_checks::snapshots();
    preference_checks::network();
    preference_checks::recordings(definitions);
}
