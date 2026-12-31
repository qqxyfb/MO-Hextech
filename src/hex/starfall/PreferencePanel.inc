// Local presentation only. The chooser and regular hand share the same
// chassis and buttons. CardSkin draws the actual house frame and pixel icon.
namespace preference_ui {
using Rect=hex::ui::Rect;
static int rgb(int r,int g,int b) {return Drawing::RGB_To_Int(r,g,b);}
struct PanelArt {
    DSurface* surface;
    Point2D pointer;
    const int ink=rgb(234,242,248), muted=rgb(149,168,183), gold=rgb(255,206,121), cyan=rgb(98,225,243);
    void bar(int x,int y,int w,int h,int color) const {
        RectangleStruct r{x,y,w,h};
        surface->FillRect(&r,color);
    }
    void box(Rect r,int fill,int edge) const {
        RectangleStruct native{r.x,r.y,r.w,r.h};
        surface->FillRect(&native,fill);
        surface->DrawRect(&native,edge);
    }
    void text(Rect r,const std::wstring& s,int size,int tint,bool left=false) const {
        while(size>11 && ResearchText::maskFor(s.c_str(),size).w>r.w-8) --size;
        const auto& m=ResearchText::maskFor(s.c_str(),size);
        const int x=left?r.x:r.x+(r.w-std::min(r.w-8,m.w))/2;
        ResearchText::draw(s.c_str(),x,r.y+(r.h-m.h)/2,tint,size,r.w-4,surface);
    }
    void frame(Rect p,int phase) const {
        box(p,rgb(6,15,26),rgb(58,114,148));
        for(int row=0;row<8;++row) bar(p.x+1,p.y+1+row*5,p.w-2,5,rgb(13-row,36-row*2,53-row*3));
        bar(p.x+2,p.y+1,p.w-4,2,rgb(37,96,127));
        bar(p.x+3+(p.w-68)*phase/180,p.y+1,62,2,cyan);
        for(int dx:{0,p.w-34}) {
            bar(p.x+dx,p.y,34,3,gold);
            bar(p.x+dx,p.y+p.h-3,34,3,gold);
        }
        bar(p.x+16,p.y+43,p.w-32,1,rgb(44,76,98));
    }
    void button(Rect r,const std::wstring& label,bool enabled=true,int accent=0) const {
        const bool hover=enabled && r.contains(pointer.X,pointer.Y);
        const int edge=!enabled?rgb(45,62,75):hover?ink:accent?accent:rgb(66,115,145);
        box(r,hover?rgb(34,85,105):enabled?rgb(18,41,60):rgb(14,26,38),edge);
        if(enabled && accent) bar(r.x+2,r.y+3,3,r.h-6,accent);
        if(hover) bar(r.x+5,r.y+r.h-3,r.w-10,2,cyan);
        text(r,label,14,!enabled?muted:accent&&!hover?accent:ink);
    }
};
static std::wstring percent(unsigned bp) {
    std::wstring s=std::to_wstring(bp/100);
    if(bp%100) {
        s+=L'.';
        s+=wchar_t(L'0'+bp/10%10);
        if(bp%10) s+=wchar_t(L'0'+bp%10);
    }
    return s+L'%';
}
// Win32 may deliver the second press as either DOWN or DBLCLK. Remember a
// page transition until the OS double-click window expires, including while
// a local or network command is being acknowledged.
struct ClickGuard {
    Point2D point{};
    std::uint64_t until=0;
    bool escape=false,submitted=false;
    void arm(Point2D p) {
        point=p;
        until=GetTickCount64()+GetDoubleClickTime();
    }
    bool repeated(Point2D p) const {
        return until && GetTickCount64()<=until &&
            std::abs(p.X-point.X)<=std::max(4,GetSystemMetrics(SM_CXDOUBLECLK)) &&
            std::abs(p.Y-point.Y)<=std::max(4,GetSystemMetrics(SM_CYDOUBLECLK));
    }
};
static ClickGuard guard;
static void paint(DSurface* surface,const hex::ui::Layout& l,const hex::ui::Controller& panel,
                  const hex::ui::View& v,Point2D pointer,int theme) {
    const auto& p=l.panel;
    const PanelArt ui{surface,pointer};
    const bool compact=p.w<620;
    const bool wait=panel.pending.has_value() || panel.preferenceSequence;
    const unsigned draft=std::min(3u,panel.preferenceDraft);
    const auto& odds=v.preferenceOdds[draft];
    const bool first=panel.preferenceFirst && v.token && !v.version;
    const bool resume=panel.canResumePreference(v);
    const bool retry=guard.submitted && !wait && !resume && panel.canApplyPreference(v);
    const auto source=ConfigText::displayText(v.preferenceSource);
    const auto title=panel.preferenceHelp?L"概率说明":v.preference?L"切换抽卡倾向":L"选择抽卡倾向";
    ui.frame(p,90);
    ui.text({p.x+16,p.y+6,l.help.x-p.x-18,32},title,compact?16:18,ui.gold,true);
    ui.button(l.close,L"×",!wait);
    if(panel.preferenceHelp) {
        const int left=l.detail.x,w=l.detail.w,y=l.cards[0].y;
        const int step=std::min(50,(l.cards[0].h-32)/5);
        const int start=y+(l.cards[0].h-step*5-26)/2;
        ui.text({left,start,w,24},source,compact?15:18,ui.ink);
        const bool reserves=std::any_of(v.preferenceOdds.begin(),v.preferenceOdds.end(),
            [](const auto& row){return row[3]!=0;});
        const int columns=reserves?5:4, cw=w/columns;
        constexpr const wchar_t* labels[]={L"倾向",L"通用",L"阵营通用",L"专属",L"补位"};
        for(int row=0;row<5;++row) {
            const int ry=start+28+row*step;
            const bool picked=row==int(draft)+1;
            ui.bar(left,ry,w,step-1,!row?rgb(23,52,73):picked?rgb(24,62,82):rgb(13,29,44));
            if(picked) ui.bar(left,ry,3,step-1,ui.cyan);
            for(int col=0;col<columns;++col) {
                const auto label=!row?std::wstring(labels[col]):!col?
                    std::wstring(row==1?L"原比例":labels[row-1]):percent(v.preferenceOdds[row-1][col-1]);
                ui.text({left+cw*col,ry,cw,step-1},label,compact?14:17,
                        !row?ui.muted:picked?ui.cyan:ui.ink);
            }
        }
        ui.text(l.detail,L"所选类别可抽时，分配 "+std::to_wstring(v.preferencePercent)+
            L"% 给它，其余按原比例分配。",compact?14:16,ui.ink);
        ui.button(l.confirm,L"返回选择",true,ui.cyan);
        return;
    }
    ui.button(l.help,L"概率说明",!wait,ui.cyan);
    for(int i=0;i<3;++i) {
        const auto& r=l.cards[i];
        const auto value=percent(odds[i]);
        const auto name=v.preferenceLabels[i]+"卡";
        HexRuntime::paintPreferenceCard(r.x,r.y,r.w,r.h,i?theme:0,i,name.c_str(),value.c_str(),
            v.preference==unsigned(i+1),draft==unsigned(i+1),!wait && r.contains(pointer.X,pointer.Y));
    }
    std::wstring line=source;
    if(odds[3]) line+=L"    补位 "+percent(odds[3]);
    else if(v.preferenceEstimate) line+=L"概率";
    else line+=L"（三类均可用时）";
    if(retry) line=L"未收到确认，请重试";
    else if(resume) line=L"上一次选择已生效";
    else if(v.preference && !v.preferenceEstimate && !odds[3])
        line=source+L"（三类均可用）    下次抽卡或重抽生效";
    ui.text(l.detail,line,compact?14:16,retry?ui.gold:ui.ink);
    ui.button(l.back,v.preference?L"取消":L"稍后选择",!wait);
    ui.button(l.confirm,wait?L"等待确认":resume?L"继续抽卡":first?L"确认并抽卡":L"应用倾向",
              resume || panel.canApplyPreference(v),ui.gold);
}
} // namespace preference_ui
