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
    const bool first=panel.preferenceFirst && v.token && !v.version;
    const bool resume=panel.canResumePreference(v);
    const bool retry=guard.submitted && !wait && !resume && panel.canApplyPreference(v);
    const auto title=v.preference?L"切换抽卡倾向":L"选择抽卡倾向";
    ui.frame(p,90);
    ui.text({p.x+16,p.y+6,l.close.x-p.x-24,32},title,compact?16:18,ui.gold,true);
    ui.button(l.close,L"×",!wait);
    for(int i=0;i<3;++i) {
        const auto& r=l.cards[i];
        const auto name=v.preferenceLabels[i]+"卡";
        HexRuntime::paintPreferenceCard(r.x,r.y,r.w,r.h,i?theme:0,i,name.c_str(),
            v.preference==unsigned(i+1),draft==unsigned(i+1),!wait && r.contains(pointer.X,pointer.Y));
    }
    const auto line=retry?L"未收到确认，请重试":resume?L"上一次选择已生效":
        v.preference?L"下次抽卡或重抽时生效":L"选定后，本局可随时切换";
    ui.text(l.detail,line,compact?14:16,retry?ui.gold:ui.ink);
    ui.button(l.back,v.preference?L"取消":L"稍后选择",!wait);
    ui.button(l.confirm,wait?L"等待确认":resume?L"继续抽卡":first?L"确认并抽卡":L"应用倾向",
              resume || panel.canApplyPreference(v),ui.gold);
}
} // namespace preference_ui
