// Optional display-only adapter. The engine owns this fixed-size display
// copy. Keep MOEE's storage, formatting, prices and power numbers intact.
// Ares may replace the native array of sidebar buttons. Match the
// localized title against the active tab's types, ignoring inserted wraps.
// Duplicate localized names are safe only if all matches use the same rule.
static TechnoTypeClass* tooltipType(std::wstring_view text,int defense,int facility,int infantry) {
    const int tab=SidebarClass::Instance.ActiveTabIndex;
    if(tab<0 || tab>3) return nullptr;
    wchar_t title[256]{};
    size_t n=0;
    for(wchar_t c:text) {
        if(c==L'$' || (c>=0xE000 && c<=0xE00F)) break;
        if(c>L' ') {
            if(n>=std::size(title)) return nullptr;
            title[n++]=c;
        }
    }
    if(!n) return nullptr;
    TechnoTypeClass* found=nullptr;
    auto match=[&](TechnoTypeClass* type) {
        if(!type || !type->UIName) return true;
        size_t j=0;
        for(auto* c=type->UIName;*c;++c) {
            if(*c<=L' ') continue;
            if(j>=n || title[j++]!=*c) return true;
        }
        if(j!=n) return true;
        if(found && timeFactor(found,defense,facility)!=timeFactor(type,defense,facility)) return false;
        found=type;
        return true;
    };
    if(tab==3) {
        for(auto* type:UnitTypeClass::Array) if(!match(type)) return nullptr;
        for(auto* type:AircraftTypeClass::Array) if(!match(type)) return nullptr;
    } else if(tab==2) {
        for(auto* type:InfantryTypeClass::Array) if(!match(type)) return nullptr;
    } else {
        for(auto* type:BuildingTypeClass::Array) if(!match(type)) return nullptr;
    }
    return found;
}

void beforeTooltipDraw(void* data) {
    if(!gMoee || gState!=State::Active || !gDriver || !data) return;
    if(gDisplayV1 && (!gameCards.hoverType || !gameCards.batchActive ||
       SidebarClass::Instance.ActiveTabIndex!=3)) return;
    auto* tip=CCToolTip::Instance;
    if(!tip || !tip->CurrentToolTip || !tip->IsActive) return;
    // Use the exact data about to be drawn, including the first paint.
    auto& buffer=static_cast<ToolTipManagerData*>(data)->HelpText;
    auto* end=std::find(std::begin(buffer),std::end(buffer),L'\0');
    if(end==std::end(buffer)) return;
    std::wstring_view text(buffer,end-buffer);
    const int displayed=hex::runtime::tooltipSeconds(text);
    const auto gadget=tip->CurrentToolTip->GadgetID;
    if(displayed<0) {
        if(traceEnabled && gadget!=gTooltip.gadget)
            log("tooltip gadget="+std::to_string(gadget)+" length="+std::to_string(text.size())+" clock=0");
        gTooltip.gadget=gadget;
        return;
    }
    const auto& session=gDriver->current();
    const int defense=session.query(gLocal,hex::Category::Defense).buildTimeBP;
    const int facility=session.query(gLocal,hex::Category::Production).buildTimeBP;
    const int infantry=session.query(gLocal,hex::Category::Infantry).buildTimeBP;
    if(SidebarClass::Instance.ActiveTabIndex<2 && !traceEnabled && defense==10000 && facility==10000 && infantry==10000) return;
    auto* type=tooltipType(text,defense,facility,infantry);
    if(!type) {
        if(traceEnabled && gadget!=gTooltip.gadget) {
            std::ostringstream detail;
            detail<<"tooltip gadget="<<gadget<<" clock=1 unmatched tab="<<SidebarClass::Instance.ActiveTabIndex<<" utf16=";
            for(wchar_t c:text.substr(0,32)) detail<<std::hex<<int(c)<<',';
            log(detail.str());
        }
        gTooltip.gadget=gadget;
        return;
    }
    const int bp=timeFactor(type,defense,facility);
    // MOEE can reuse the same tooltip while the pointer stays over a queued unit.
    // Recompute from the unscaled engine frames, never from the formatted seconds.
    if(gDisplayV1) {
        if(type==gameCards.hoverType && gameCards.hoverFrames>0) {
            const auto seconds=displaySeconds(type,gameCards.hoverFrames);
            if(seconds>=0 && seconds!=displayed) hex::runtime::putSeconds(end-5,seconds);
        }
        return;
    }
    const int base=text==gTooltip.shown ? gTooltip.original : displayed;
    if(base<=0 || bp<=0 || bp>10000) return;
    // Native estimates have already been rounded down to whole seconds.
    const int seconds=std::max(1,(base*bp+5000)/10000);
    if(displayed!=seconds) hex::runtime::putSeconds(end-5,seconds);
    if(text==gTooltip.shown && bp==gTooltip.bp && gadget==gTooltip.gadget && gTooltip.version==gView.version) return;
    gTooltip={std::wstring(text),base,bp,gadget,gView.version};
    if(traceEnabled || bp<10000)
        log("tooltip predraw=1 type="+std::string(type->ID)+" baseSec="+std::to_string(base)+
            " shownSec="+std::to_string(seconds)+" bp="+std::to_string(bp));
}
