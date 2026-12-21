#pragma once
#include "ConfigText.h"
#include <Windows.h>
#include <array>
#include <fstream>

// Personal bindings are local UI state. Rules, maps, saves and network events
// contain no key codes. Use the loose file next to gamemd.exe, never a MIX.
namespace DirectControl {
struct Bindings {
    enum Slot { Toggle, MoveUp, MoveDown, MoveLeft, MoveRight, Shoot, Count };
    std::array<unsigned,Count> codes{'F','W','S','A','D',VK_LBUTTON};
    static constexpr int PageKey=6;
    std::array<unsigned,PageKey+1> skills{'Q','E','R','T','G','V',VK_TAB};
    bool quickCast=false,priority=true;
    static unsigned parse(const std::string& value) {
        if(value.size()==1) {
            if(value[0]>='a' && value[0]<='z') return value[0]-'a'+'A';
            if(value[0]>='0' && value[0]<='9') return value[0];
        }
        if(value.starts_with("f")) {
            int n=ConfigText::number(value.substr(1));
            if(n>=1 && n<=12) return VK_F1+n-1;
        }
        static constexpr struct { const char* name; unsigned code; } names[]={
            {"up",VK_UP},{"down",VK_DOWN},{"left",VK_LEFT},{"right",VK_RIGHT},
            {"tab",VK_TAB},{"space",VK_SPACE},{"shift",VK_SHIFT},{"ctrl",VK_CONTROL},{"alt",VK_MENU},
            {"mouseleft",VK_LBUTTON},{"mouseright",VK_RBUTTON},{"mousemiddle",VK_MBUTTON}
        };
        for(auto& entry:names) if(value==entry.name) return entry.code;
        return 0;
    }
    static std::wstring label(unsigned k) {
        if(k>=VK_F1 && k<=VK_F12) return L"F"+std::to_wstring(k-VK_F1+1);
        switch(k) {
        case VK_TAB:return L"Tab";
        case VK_UP:return L"Up";
        case VK_DOWN:return L"Dn";
        case VK_LEFT:return L"Lt";
        case VK_RIGHT:return L"Rt";
        case VK_SPACE:return L"Spc";
        case VK_SHIFT:return L"Shift";
        case VK_CONTROL:return L"Ctrl";
        case VK_MENU:return L"Alt";
        default:return std::wstring(1,wchar_t(k));
        }
    }
    template<size_t N>
    static void resolveConflicts(std::array<unsigned,N>& keys,const std::array<unsigned,N>& defaults,
                                 const char* const (&fields)[N]) {
        // Check the final layout, allowing swaps regardless of line order.
        for(;;) {
            std::array<bool,N> conflict{};
            for(size_t i=0;i<N;++i) for(size_t j=0;j<i;++j)
                if(keys[i] && keys[i]==keys[j]) conflict[i]=conflict[j]=true;
            bool changed=false;
            for(size_t i=0;i<N;++i) if(conflict[i] && keys[i]!=defaults[i]) {
                ConfigText::configLog(std::string("keyboardmd.ini [Starfall] duplicate ")+fields[i]+", using default");
                keys[i]=defaults[i];
                changed=true;
            }
            if(!changed) return;
        }
    }
    static Bindings read(std::istream& input) {
        static constexpr const char* fields[]={"directcontrol.toggle","directcontrol.up","directcontrol.down",
            "directcontrol.left","directcontrol.right","directcontrol.fire"};
        static constexpr const char* slots[]={"activeskill.slot1","activeskill.slot2","activeskill.slot3",
            "activeskill.slot4","activeskill.slot5","activeskill.slot6","activeskill.nextpage"};
        const Bindings defaults;
        Bindings result;
        bool active=false;
        std::string line;
        while(std::getline(input,line)) {
            if(line.starts_with("\xEF\xBB\xBF")) line.erase(0,3);
            line=ConfigText::lower(ConfigText::trim(line.substr(0,line.find(';'))));
            if(line.starts_with("[")) {active=line=="[starfall]";continue;}
            if(!active) continue;
            auto split=line.find('=');
            if(split==std::string::npos) continue;
            auto name=ConfigText::trim(line.substr(0,split));
            auto value=ConfigText::trim(line.substr(split+1));
            auto invalid=[&]{ConfigText::configLog("keyboardmd.ini [Starfall] invalid "+name+", using default");};
            if(name=="activeskill.quickcast" || name=="activeskill.priority") {
                const bool priority=name=="activeskill.priority";
                bool& flag=priority?result.priority:result.quickCast;
                if(value=="yes" || value=="true" || value=="1") flag=true;
                else if(value=="no" || value=="false" || value=="0") flag=false;
                else {invalid();flag=priority;}
            } else if(name.starts_with("activeskill.")) {
                for(size_t i=0;i<result.skills.size();++i) if(name==slots[i]) {
                    auto code=parse(value);
                    if(value=="none") result.skills[i]=0;
                    else if(code>VK_MBUTTON) result.skills[i]=code;
                    else {invalid();result.skills[i]=defaults.skills[i];}
                    break;
                }
            } else if(name.starts_with("directcontrol.")) {
                for(int i=0;i<Count;++i) if(name==fields[i]) {
                    auto code=parse(value);
                    if(!code) invalid();
                    result.codes[i]=code?code:defaults.codes[i];
                    break;
                }
            }
        }
        resolveConflicts(result.codes,defaults.codes,fields);
        resolveConflicts(result.skills,defaults.skills,slots);
        return result;
    }
    static Bindings load() {
        wchar_t exe[MAX_PATH];
        auto size=GetModuleFileNameW(nullptr,exe,MAX_PATH);
        if(!size || size>=MAX_PATH) return {};
        std::wstring path(exe,size);
        path.resize(path.find_last_of(L"\\/")+1);
        path+=L"keyboardmd.ini";
        std::ifstream input(path.c_str());
        return read(input);
    }
};
}
