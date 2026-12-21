namespace LabUI {
constexpr UINT reloadMessage=WM_APP+0x534;
enum Control { ResearchQuery=100,ResearchList,Grant,UnitQuery,UnitList,House,Count,Elite,Place,Reset,Status };
HWND panel=nullptr;
std::optional<ResearchLab::Command> placement;
std::vector<std::string> projects,units;
bool consumeRelease=false, reopenAfterClick=false;

std::wstring wideId(const std::string& id) {return {id.begin(),id.end()};}
std::wstring text(HWND control) {
    wchar_t buffer[129]{};
    GetWindowTextW(control,buffer,static_cast<int>(std::size(buffer)));
    return buffer;
}
bool contains(const std::wstring& match,const std::wstring& query) {
    return std::search(match.begin(),match.end(),query.begin(),query.end(),
        [](wchar_t a,wchar_t b){return std::towlower(a)==std::towlower(b);})!=match.end() || query.empty();
}
std::wstring displayName(const AbstractTypeClass* type) {
    return type && type->UIName?type->UIName:L"";
}
bool matchesUnit(const std::string& id,const std::wstring& query) {
    return !id.empty() && (contains(wideId(id),query) || contains(displayName(TechnoTypeClass::Find(id.c_str())),query));
}
bool matchesProject(const Research::Option& option,const std::wstring& query) {
    return contains(option.name,query) || contains(wideId(option.id),query) || contains(option.targetLabel,query) ||
        std::any_of(option.technologies.begin(),option.technologies.end(),[&](const auto& id){return matchesUnit(id,query);}) ||
        std::any_of(option.effects.begin(),option.effects.end(),[&](const auto& effect) {
            return std::any_of(effect.technologies.begin(),effect.technologies.end(),[&](const auto& id){return matchesUnit(id,query);}) ||
                matchesUnit(effect.from,query) || matchesUnit(effect.to,query) ||
                std::any_of(effect.types.begin(),effect.types.end(),[&](const auto& type){return matchesUnit(type,query);});
        });
}
void add(HWND list,const std::wstring& label) {SendMessageW(list,LB_ADDSTRING,0,reinterpret_cast<LPARAM>(label.c_str()));}
void updateProjects() {
    auto list=GetDlgItem(panel,ResearchList);
    const auto query=text(GetDlgItem(panel,ResearchQuery));
    SendMessageW(list,LB_RESETCONTENT,0,0);
    projects.clear();
    for(const auto& option:Research::options) if(matchesProject(option,query)) {
        add(list,option.name+L"  ["+wideId(option.id)+L"]");
        projects.push_back(option.id);
    }
    if(!projects.empty()) SendMessageW(list,LB_SETCURSEL,0,0);
}
void updateUnits() {
    auto list=GetDlgItem(panel,UnitList);
    const auto query=text(GetDlgItem(panel,UnitQuery));
    SendMessageW(list,LB_RESETCONTENT,0,0);
    units.clear();
    auto collect=[&](const auto& types) {
        for(auto type:types) if(type && type->ID[0] && matchesUnit(type->ID,query)) {
            add(list,displayName(type)+L"  ["+wideId(type->ID)+L"]");
            units.emplace_back(type->ID);
        }
    };
    collect(InfantryTypeClass::Array);collect(UnitTypeClass::Array);
    collect(AircraftTypeClass::Array);collect(BuildingTypeClass::Array);
    if(!units.empty()) SendMessageW(list,LB_SETCURSEL,0,0);
}
void updateHouses() {
    const auto control=GetDlgItem(panel,House);
    auto current=SendMessageW(control,CB_GETCURSEL,0,0);
    const auto previous=current==CB_ERR?HouseClass::CurrentPlayer->ArrayIndex:SendMessageW(control,CB_GETITEMDATA,current,0);
    SendMessageW(control,CB_RESETCONTENT,0,0);
    for(auto house:HouseClass::Array) {
        if(!house || house->Defeated || house->IsObserver() || !house->Type || house->Type->MultiplayPassive) continue;
        std::wstring name=house->UIName;
        if(name.empty()) name=displayName(house->Type);
        const auto index=SendMessageW(control,CB_ADDSTRING,0,reinterpret_cast<LPARAM>(name.c_str()));
        if(index<0) continue;
        SendMessageW(control,CB_SETITEMDATA,index,house->ArrayIndex);
        if(previous==house->ArrayIndex) SendMessageW(control,CB_SETCURSEL,index,0);
    }
    if(SendMessageW(control,CB_GETCURSEL,0,0)==CB_ERR) SendMessageW(control,CB_SETCURSEL,0,0);
}
void command(ResearchLab::Kind kind) {
    if(!ResearchLab::enabled()) return;
    auto house=GetDlgItem(panel,House);
    auto selected=SendMessageW(house,CB_GETCURSEL,0,0);
    if(selected==CB_ERR) return;
    const bool spawning=kind==ResearchLab::Kind::Spawn;
    const auto& ids=spawning?units:projects;
    const auto row=SendDlgItemMessageW(panel,spawning?UnitList:ResearchList,LB_GETCURSEL,0,0);
    if(row<0 || static_cast<size_t>(row)>=ids.size()) return;
    ResearchLab::Command action{kind,static_cast<int>(SendMessageW(house,CB_GETITEMDATA,selected,0)),ids[row]};
    if(!spawning) {ResearchLab::enqueue(std::move(action));return;}
    action.count=_wtoi(text(GetDlgItem(panel,Count)).c_str());
    action.elite=SendDlgItemMessageW(panel,Elite,BM_GETCHECK,0,0)==BST_CHECKED;
    placement=std::move(action);
    ShowWindow(panel,SW_HIDE);
    SetForegroundWindow(Game::hWnd);
    MessageListClass::Instance.PrintMessage(L"左键选择投放位置，右键取消。",160,HouseClass::CurrentPlayer->ColorSchemeIndex,true);
}
HWND child(HWND window,const wchar_t* type,const wchar_t* caption,int id,DWORD style,int x,int y,int w,int h) {
    const auto control=CreateWindowExW((style&WS_BORDER)?WS_EX_CLIENTEDGE:0,type,caption,WS_CHILD|WS_VISIBLE|style,
        x,y,w,h,window,reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)),GetModuleHandleW(nullptr),nullptr);
    SendMessageW(control,WM_SETFONT,reinterpret_cast<WPARAM>(GetStockObject(DEFAULT_GUI_FONT)),TRUE);
    return control;
}
LRESULT CALLBACK windowProc(HWND window,UINT message,WPARAM key,LPARAM parameter) {
    switch(message) {
    case WM_CREATE:
        child(window,L"STATIC",L"目标玩家",0,0,14,14,65,22);
        child(window,L"COMBOBOX",L"",House,CBS_DROPDOWNLIST|WS_VSCROLL,83,10,260,240);
        child(window,L"BUTTON",L"重置到开局",Reset,BS_PUSHBUTTON,630,10,146,28);
        child(window,L"STATIC",L"科技 · 中文名 / ID / 作用单位",0,0,14,51,367,20);
        child(window,L"STATIC",L"测试阵容 · 单位名 / ID",0,0,400,51,370,20);
        child(window,L"EDIT",L"",ResearchQuery,WS_BORDER|ES_AUTOHSCROLL,14,73,373,26);
        child(window,L"EDIT",L"",UnitQuery,WS_BORDER|ES_AUTOHSCROLL,400,73,376,26);
        child(window,L"LISTBOX",L"",ResearchList,WS_BORDER|WS_VSCROLL|LBS_NOTIFY|LBS_NOINTEGRALHEIGHT,14,104,373,270);
        child(window,L"LISTBOX",L"",UnitList,WS_BORDER|WS_VSCROLL|LBS_NOTIFY|LBS_NOINTEGRALHEIGHT,400,104,376,270);
        child(window,L"BUTTON",L"授予选中科技",Grant,BS_PUSHBUTTON,14,383,150,28);
        child(window,L"STATIC",L"数量",0,0,400,388,38,22);
        child(window,L"EDIT",L"1",Count,WS_BORDER|ES_NUMBER,441,384,45,26);
        child(window,L"BUTTON",L"精英",Elite,BS_AUTOCHECKBOX,498,384,66,26);
        child(window,L"BUTTON",L"选择地图落点",Place,BS_PUSHBUTTON,626,383,150,28);
        child(window,L"STATIC",L"",Status,SS_LEFT,14,424,762,40);
        SetTimer(window,1,200,nullptr);
        return 0;
    case WM_CLOSE:
        ShowWindow(window,SW_HIDE);
        return 0;
    case WM_TIMER:
        if(!ResearchLab::enabled()) ShowWindow(window,SW_HIDE);
        SetDlgItemTextW(window,Status,ResearchLab::status().c_str());
        EnableWindow(GetDlgItem(window,Reset),ResearchLab::hasBaseline());
        return 0;
    case WM_COMMAND:
        if(!panel) return 0;
        if(LOWORD(key)==ResearchQuery && HIWORD(key)==EN_CHANGE) updateProjects();
        if(LOWORD(key)==UnitQuery && HIWORD(key)==EN_CHANGE) updateUnits();
        if((LOWORD(key)==Grant && HIWORD(key)==BN_CLICKED) ||
           (LOWORD(key)==ResearchList && HIWORD(key)==LBN_DBLCLK)) command(ResearchLab::Kind::Grant);
        if((LOWORD(key)==Place && HIWORD(key)==BN_CLICKED) ||
           (LOWORD(key)==UnitList && HIWORD(key)==LBN_DBLCLK)) command(ResearchLab::Kind::Spawn);
        if(LOWORD(key)==Reset && HIWORD(key)==BN_CLICKED && ResearchLab::hasBaseline()) {
            placement.reset();
            ShowWindow(window,SW_HIDE);
            PostMessageW(Game::hWnd,reloadMessage,0,0);
        }
        return 0;
    case WM_DESTROY:
        panel=nullptr;
        return 0;
    }
    return DefWindowProcW(window,message,key,parameter);
}
void toggle(HWND parent) {
    placement.reset();
    if(!ResearchLab::enabled()) return;
    if(panel && IsWindowVisible(panel)) {ShowWindow(panel,SW_HIDE);return;}
    if(!panel) {
        WNDCLASSW cls{};
        cls.lpfnWndProc=windowProc;
        cls.hInstance=GetModuleHandleW(nullptr);
        cls.hCursor=LoadCursorW(nullptr,MAKEINTRESOURCEW(32512));
        cls.hbrBackground=reinterpret_cast<HBRUSH>(COLOR_BTNFACE+1);
        cls.lpszClassName=L"StarfallResearchLab";
        if(!RegisterClassW(&cls) && GetLastError()!=ERROR_CLASS_ALREADY_EXISTS) return;
        RECT client{0,0,790,465};
        constexpr DWORD style=WS_CAPTION|WS_SYSMENU|WS_POPUP;
        AdjustWindowRectEx(&client,style,FALSE,WS_EX_TOOLWINDOW);
        panel=CreateWindowExW(WS_EX_TOOLWINDOW,cls.lpszClassName,L"海克斯试验场",style,
            28,50,client.right-client.left,client.bottom-client.top,parent,nullptr,cls.hInstance,nullptr);
        if(!panel) return;
    }
    Research::ensureReady();
    updateHouses();updateProjects();updateUnits();
    ShowWindow(panel,SW_SHOW);
    SetForegroundWindow(panel);
    SetFocus(GetDlgItem(panel,ResearchQuery));
}
bool handle(HWND parent,UINT message,WPARAM key,LPARAM parameter) {
    if(message==reloadMessage) {ResearchLab::reloadBaseline();return true;}
    if(message==WM_KEYDOWN && key==VK_F8 && ResearchLab::enabled()) {
        if(!(parameter&(1L<<30))) toggle(parent);
        return true;
    }
    if(message==WM_LBUTTONUP && consumeRelease) {
        consumeRelease=false;
        if(reopenAfterClick && panel && ResearchLab::enabled()) ShowWindow(panel,SW_SHOW);
        reopenAfterClick=false;
        return true;
    }
    if(!placement) return false;
    if(!ResearchLab::enabled()) {placement.reset();return false;}
    if(message==WM_RBUTTONDOWN || (message==WM_KEYDOWN && key==VK_ESCAPE)) {
        placement.reset();return true;
    }
    if(message!=WM_LBUTTONDOWN) return false;
    consumeRelease=true;
    const Point2D pointer{static_cast<short>(LOWORD(parameter)),static_cast<short>(HIWORD(parameter))};
    if(!DSurface::Composite || !inside(DSurface::ViewBounds,pointer) || !TacticalClass::Instance) return true;
    const auto target=ActiveHUD::pick(pointer).cell;
    if(!MapClass::Instance.IsWithinUsableArea(target,false)) return true;
    placement->location=target;
    ResearchLab::enqueue(std::move(*placement));
    placement.reset();
    reopenAfterClick=true;
    return true;
}
}
