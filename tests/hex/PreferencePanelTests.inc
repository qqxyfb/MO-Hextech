// Included by SessionTests.cpp, using its real session and catalog fixtures.
static void preferencePanelTests() {
    const auto inside=[](ui::Rect outer,ui::Rect r) {
        return r.w>0 && r.h>0 && outer.contains(r.x,r.y) && outer.contains(r.x+r.w-1,r.y+r.h-1);
    };
    const auto disjoint=[](ui::Rect a,ui::Rect b) {
        return a.x+a.w<=b.x || b.x+b.w<=a.x || a.y+a.h<=b.y || b.y+b.h<=a.y;
    };
    for(ui::Rect bounds: {ui::Rect{0,0,480,400},{18,32,640,480},{21,7,799,499},{7,13,800,500},
                           {0,0,800,600},{1,1,1280,400},{0,0,1024,768},{0,0,1280,720},{48,15,1920,1080}}) {
        const auto page=ui::preferenceLayout(bounds);
        const auto three=ui::layout(bounds,3);
        CHECK(inside(bounds,page.panel));
        CHECK(page.panel.w>=450 && page.panel.w<=924 && page.panel.h>=365 && page.panel.h<=596);
        const ui::Rect controls[]={page.close,page.cards[0],page.cards[1],page.cards[2],
                                   page.detail,page.back,page.confirm};
        for(const auto& a:controls) {
            CHECK(inside(page.panel,a));
            for(const auto& b:controls) if(&a!=&b) CHECK(disjoint(a,b));
        }
        for(int i=0;i<3;++i) {
            const auto& r=page.cards[i];
            CHECK(r.w>=134 && r.w<=288 && r.h*2==r.w*3);
            CHECK(r.w==page.cards[0].w && r.y==page.panel.y+51);
            CHECK(r.w<=three.cards[i].w && three.cards[i].w-r.w<=1);
            CHECK(r.y+r.h+8<=page.detail.y);
        }
        if(bounds.w==480) CHECK(page.cards[0].w==134 && page.cards[0].h==201);
        if(bounds.w>=1024 && bounds.h>=720) CHECK(page.cards[0].w==288 && page.cards[0].h==432);
        CHECK(page.detail.h>=32 && page.detail.y+page.detail.h+12<=page.confirm.y);
        CHECK(page.detail.x==page.cards[0].x && page.detail.x+page.detail.w==page.cards[2].x+page.cards[2].w);
        CHECK(page.back.h>=30 && page.back.y==page.confirm.y && page.back.x+page.back.w+12<=page.confirm.x);
        CHECK(page.confirm.w>=150 && page.confirm.h>=32);
        CHECK(page.confirm.x==page.panel.x+(page.panel.w-page.confirm.w)/2);
        for(int count:{0,3,4}) {
            const auto l=ui::layout(bounds,count);
            CHECK(inside(bounds,l.preferenceTab) && disjoint(l.preferenceTab,l.tab));
            CHECK(inside(l.panel,l.preference) && disjoint(l.preference,page.confirm));
            CHECK(disjoint(l.preferenceTab,page.confirm) && page.confirm.x+page.confirm.w+8<=l.preference.x);
            for(const auto& buy:l.buy) CHECK(buy.y+buy.h+4<=l.preference.y);
        }
    }

    Match match;
    match.draftPreferences=true;
    match.factions={"Allied","Foehn"};
    match.subfactions={"USA","Guild2"};
    match.houses=2;
    match.aiMask=2;
    auto defs=testCatalog();
    defs.restrictTo([](const Card& c) {
        return runtime::binding(c.effect) && effectSpec(c.effect).target==TargetMode::None;
    });
    Game g(match,defs);
    g.step();
    auto read=[&] {return ui::present(g.session,defs,0,g.facts[0].balance,&g.facts[0],&g.facts);};
    auto v=read();
    CHECK(v.draftPreferences && v.preference==0 && v.token && !v.version);
    CHECK(v.preferenceLabels[1]=="盟军通用" && v.preferenceLabels[2]=="美国专属");
    CHECK(!ui::present(g.session,defs,1,0).draftPreferences);
    const ui::Rect bounds{0,0,480,400};
    const auto page=ui::preferenceLayout(bounds);
    ui::Controller panel;
    auto click=[&](const ui::Layout& l,ui::Rect r){panel.click(v,l,r.x+r.w/2,r.y+r.h/2);};
    auto choose=[&](unsigned option){click(page,page.cards[option-1]);};
    auto commit=[&](Operation op) {
        CHECK(panel.pending && panel.pending->op==op && panel.pending->sequence==v.sequence);
        const auto out=g.step({*panel.pending});
        CHECK(out.results.size()==1 && out.results[0].second==Result::Ok);
        panel.pending.reset();
        v=read();
        panel.refresh(v);
        panel.openNext(v);
    };
    // No automatic Open from a peek, the ordinary entry, or an accidental
    // action on the hand beneath the chooser. No default selection.
    panel.peek(true); panel.openNext(v); panel.peek(false);
    CHECK(!panel.visible && !panel.pending);
    {
        // First use through the HUD still means "confirm and draw".
        ui::Controller direct;
        CHECK(direct.showPreference(v) && direct.preferenceFromHUD);
        direct.click(v,page,page.cards[0].x,page.cards[0].y);
        direct.click(v,page,page.confirm.x,page.confirm.y);
        CHECK(direct.pending && direct.pending->op==Operation::SetPreference);
        auto accepted=v;
        accepted.preference=1;
        ++accepted.sequence;
        direct.preferenceResult(true,accepted);
        direct.openNext(accepted);
        CHECK(direct.visible && !direct.choosingPreference && direct.pending);
        CHECK(direct.pending->op==Operation::Open && direct.pending->sequence==accepted.sequence);
    }
    panel.show(v);
    CHECK(panel.visible && panel.choosingPreference && !panel.preferenceDraft && !panel.pending);
    CHECK(!panel.submit(v,Operation::Open) && !panel.canApplyPreference(v));
    click(page,page.confirm);
    CHECK(!panel.pending);
    choose(2);
    panel.peek(true);
    panel.refresh(v); panel.openNext(v);
    CHECK(!panel.collection.visible && panel.preferenceDraft==2 && panel.canApplyPreference(v));
    // Only the close button is interactive in the header. The footer text
    // and spaces between choices must not submit or change an active draft.
    for(int x=page.panel.x;x<page.close.x;++x) {
        panel.click(v,page,x,page.close.y+page.close.h/2);
        CHECK(panel.canApplyPreference(v) && panel.preferenceDraft==2);
    }
    click(page,page.detail);
    panel.click(v,page,page.confirm.x-1,page.confirm.y);
    CHECK(panel.canApplyPreference(v) && panel.preferenceDraft==2);
    for(unsigned i=0;i<3;++i) {
        const auto r=page.cards[i];
        const unsigned before=panel.preferenceDraft;
        panel.click(v,page,r.x-1,r.y);
        CHECK(panel.preferenceDraft==before);
        panel.click(v,page,r.x+r.w-1,r.y+r.h-1);
        CHECK(panel.preferenceDraft==i+1 && panel.canApplyPreference(v));
    }
    click(page,page.back);
    CHECK(!panel.visible && !panel.choosingPreference && !panel.pending && !g.state().preference);
    panel.show(v); choose(3); choose(3);
    CHECK(!panel.submit(v,Operation::SetPreference,2));
    click(page,page.confirm); click(page,page.confirm);
    CHECK(panel.pending && panel.pending->argument==3 && !panel.pending->token && !panel.pending->version);
    CHECK(!panel.canApplyPreference(v) && !panel.submit(v,Operation::Open));
    {
        auto stalled=panel;
        for(int i=0;i<3;++i) CHECK(stalled.draftPause(false,true)==hxpause::Step);
        CHECK(stalled.draftPause(false,true)==hxpause::Hold && !stalled.pending);
        CHECK(stalled.choosingPreference && stalled.canApplyPreference(v));
        auto rejected=panel;
        rejected.preferenceResult(false,v);
        rejected.openNext(v);
        CHECK(!rejected.pending && rejected.preferenceDraft==3 && rejected.canApplyPreference(v));
        auto late=v;
        late.preference=3;
        ++late.sequence;
        auto cancelled=rejected;
        cancelled.cancelPreference();
        cancelled.refresh(late); cancelled.openNext(late);
        CHECK(!cancelled.visible && !cancelled.pending);
        auto retry=rejected;
        retry.click(v,page,page.cards[1].x,page.cards[1].y);
        retry.click(v,page,page.confirm.x,page.confirm.y);
        CHECK(retry.pending && retry.pending->sequence==v.sequence && retry.pending->argument==2);
        retry.preferenceResult(false,v); // previous, different command won the sequence
        retry.refresh(late); retry.openNext(late);
        CHECK(retry.preferenceDraft==2 && retry.canApplyPreference(late) && !retry.canResumePreference(late));
        retry.click(late,page,page.confirm.x,page.confirm.y);
        CHECK(retry.pending && retry.pending->op==Operation::SetPreference && retry.pending->sequence==late.sequence);
        rejected.refresh(late); rejected.openNext(late);
        CHECK(!rejected.pending && !rejected.canApplyPreference(late) && rejected.canResumePreference(late));
        rejected.click(late,page,page.confirm.x,page.confirm.y);
        CHECK(rejected.pending && rejected.pending->op==Operation::Open && rejected.pending->sequence==late.sequence);
        auto delayed=panel;
        delayed.preferenceResult(true,v); // ack before the authoritative player state
        delayed.openNext(v);
        CHECK(delayed.choosingPreference && !delayed.canApplyPreference(v) && !delayed.pending);
        auto closed=panel;
        closed.close();
        closed.pending.reset();
        closed.openNext(v);
        CHECK(!closed.visible && !closed.pending);
    }
    commit(Operation::SetPreference);
    CHECK(v.preference==3 && !v.version && panel.visible && !panel.choosingPreference);
    CHECK(panel.pending && panel.pending->op==Operation::Open && panel.pending->token==v.token);
    commit(Operation::Open);
    CHECK(v.version && v.cards.size()==3 && !panel.pending);
    auto hand=ui::layout(bounds,int(v.cards.size()));
    click(hand,hand.locks[0]);
    commit(Operation::Lock);
    click(hand,hand.cards[1]);
    CHECK(v.locked[0] && panel.selected==1);
    const auto previous=g.state().offer;
    const auto rerolls=v.rerolls;
    const auto cash=v.balance;
    click(hand,hand.preference);
    CHECK(panel.choosingPreference && !panel.preferenceFromHUD && !panel.canApplyPreference(v));
    choose(1); click(page,page.close);
    CHECK(panel.visible && !panel.choosingPreference && panel.selected==1 && !panel.pending);
    click(hand,hand.preference);
    choose(2);
    CHECK(!panel.submit(v,Operation::Pick) && !panel.submit(v,Operation::Reroll));
    CHECK(!panel.submit(v,Operation::Buy,1) && !panel.submit(v,Operation::Lock,0));
    {
        auto repaired=panel;
        auto newer=v;
        ++newer.version;
        repaired.refresh(newer);
        CHECK(repaired.selected==-1 && repaired.preferenceDraft==2 && repaired.choosingPreference);
        ++newer.house;
        repaired.refresh(newer);
        CHECK(!repaired.visible && !repaired.choosingPreference);
    }
    click(page,page.confirm);
    commit(Operation::SetPreference);
    CHECK(panel.selected==1 && !panel.pending && v.preference==2 && v.version==previous.version);
    CHECK(g.state().offer.choices==previous.choices && g.state().offer.locked==previous.locked);
    CHECK(v.rerolls==rerolls && v.balance==cash);
    click(hand,hand.action);
    commit(Operation::Reroll);
    CHECK(v.rerolls+1==rerolls && v.balance==cash && v.locked[0] && v.cards[0].id==previous.choices[0]);
    CHECK(g.state().offer.rarities==previous.rarities);
    click(hand,hand.cards[0]); click(hand,hand.confirm);
    commit(Operation::Pick);
    CHECK(!v.token && !v.queued && v.preference==2 && !panel.pending);
    const auto empty=ui::layout(bounds,0);
    click(empty,empty.preference);
    choose(1); click(page,page.confirm);
    commit(Operation::SetPreference);
    CHECK(panel.visible && v.preference==1 && !v.token && !panel.pending);

    // A mid-game HUD adjustment must not consume the queued opportunity,
    // even if a reward arrives while the overlay is open.
    panel.close();
    CHECK(panel.showPreference(v) && panel.preferenceFromHUD);
    choose(3);
    reliefToken(g);
    v=read();
    panel.refresh(v); panel.openNext(v);
    CHECK(v.token && panel.preferenceDraft==3 && !panel.pending);
    panel.cancelPreference();
    CHECK(!panel.visible && !panel.pending);
    CHECK(panel.showPreference(v));
    choose(3); click(page,page.confirm);
    commit(Operation::SetPreference);
    CHECK(!panel.visible && v.preference==3 && !v.version && v.token && !panel.pending);
    panel.show(v);
    CHECK(panel.pending && panel.pending->op==Operation::Open);
    CHECK(!panel.showPreference(v));
    panel.pending.reset();
    panel.previewing=true;
    CHECK(!panel.showPreference(v));
    panel.previewing=false; panel.targeting=true;
    CHECK(!panel.showPreference(v));
    panel.targeting=false; panel.collection.open();
    CHECK(!panel.showPreference(v));
}
