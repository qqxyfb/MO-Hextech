// Included in Starfall's runtime. No screen or player state enters rule parsing.
namespace StatusHUD {
using namespace ArtSp::Status;
Settings defaults;
bool isField(const string& key) {
    return key.starts_with("statusbar.") || key.starts_with("statusnumber.") || key.starts_with("buff.");
}
bool integer(const string& text,int& value,int lo,int hi) {
    int n{};
    auto end=text.data()+text.size();
    auto result=std::from_chars(text.data(),end,n);
    if(result.ec!=std::errc{} || result.ptr!=end || n<lo || n>hi) return false;
    value=n;return true;
}
bool offset(const string& text,Point2D& point) {
    auto split=text.find(',');
    return split!=string::npos && integer(trim(text.substr(0,split)),point.X,-512,512)
        && integer(trim(text.substr(split+1)),point.Y,-512,512);
}
bool parseColor(const string& value,Style& style) {
    auto rgb=ConfigText::rgb(value);
    if(!rgb) return false;
    style.color=ColorStruct{BYTE((*rgb)[0]),BYTE((*rgb)[1]),BYTE((*rgb)[2])};
    return true;
}
bool display(const string& value,Style& style) {
    if(value=="always") style.display=Display::Always;
    else if(value=="selected") style.display=Display::Selected;
    else if(value=="hover") style.display=Display::Hover;
    else if(value=="selectedorhover") style.display=Display::SelectedOrHover;
    else return false;
    return true;
}
bool audience(const string& value,Style& style) {
    if(value=="self") style.audience=Audience::Self;
    else if(value=="allies") style.audience=Audience::Allies;
    else if(value=="all") style.audience=Audience::All;
    else return false;
    return true;
}
void load() {
    defaults={};
    ArtSp::Status::resetImages();
    auto field=[](const string& key,auto parse) {
        auto value=read("AudioVisual",key.c_str());
        if(!value.empty() && !parse(value)) configLog("[AudioVisual] invalid "+key+"="+value+"; using default");
    };
    auto style=[&](const string& prefix,Style& s,bool colors) {
        field(prefix+".Audience",[&](auto& v){return audience(v,s);});
        if(colors) field(prefix+".Color",[&](auto& v){return parseColor(v,s);});
    };
    style("StatusBar",defaults.bar,true);
    style("StatusNumber",defaults.number,true);
    style("BuffIcons",defaults.buffs,false);
    field("BuffIcons.Display",[](auto& v){return display(v,defaults.buffs);});
    field("BuffIcons.Size",[](auto& v){return integer(v,defaults.iconSize,8,64);});
    field("BuffIcons.Spacing",[](auto& v){return integer(v,defaults.spacing,0,32);});
    field("BuffIcons.MaxCount",[](auto& v){return integer(v,defaults.maxCount,1,24);});
}
bool parse(Skill& skill,const std::set<string>& fields) {
    if(!std::any_of(fields.begin(),fields.end(),isField)) return true;
    auto& c=*(skill.status=std::make_shared<Config>());
    c.bar=defaults.bar;c.number=defaults.number;c.buff=defaults.buffs;
    const auto& id=skill.id;
    auto formula=[&](ConfigFormula& f,const string& key,string value) {
        if(!value.starts_with("$(")) {
            double n{};
            auto end=value.data()+value.size();
            auto result=std::from_chars(value.data(),end,n);
            if(result.ec!=std::errc{} || result.ptr!=end || !std::isfinite(n)) return false;
            value="$("+value+")";
        }
        return f.compile(id,key,value) && !f.expression.usesDamage() && !f.expression.usesSignal()
            && !f.expression.usesTargetValues() && !f.expression.usesDistance();
    };
    for(const auto& key:fields) {
        if(!isField(key)) continue;
        bool buff=key.starts_with("buff."),bar=key.starts_with("statusbar.");
        auto& s=buff?c.buff:bar?c.bar:c.number;
        auto sub=key.substr(key.find('.')+1);
        auto value=read(id,key.c_str());
        auto image=[&](string& dest) {
            dest=readLiteral(id,key.c_str());
            return value.ends_with(".png") || value.ends_with(".pcx");
        };
        auto flag=[&](bool& dest) {
            dest=value=="yes" || value=="true" || value=="1";
            return dest || value=="no" || value=="false" || value=="0";
        };
        bool ok=false;
        if(!buff && sub=="frame") ok=image(bar?c.barFrame:c.numberFrame);
        else if(sub=="priority") ok=integer(value,s.priority,INT_MIN,INT_MAX);
        else if(sub=="audience") ok=audience(value,s);
        else if(!buff && sub=="color") ok=parseColor(value,s);
        else if(!buff && sub=="offset") ok=offset(value,s.offset);
        else if(!buff && sub=="display") ok=true; // Old display overrides cannot bypass selection.
        else if(!buff && sub=="value") ok=formula(bar?c.value:c.digits,key,value);
        else if(key=="statusbar.max") ok=formula(c.maximum,key,value);
        else if(key=="statusbar.texture") ok=image(c.texture);
        else if(key=="statusnumber.textoffset") ok=offset(value,c.textOffset);
        else if(key=="statusnumber.fontsize") ok=integer(value,c.fontSize,8,32);
        else if(key=="buff.icon") ok=image(c.icon);
        else if(key=="buff.name") {c.name=readDisplayText(id,"Buff.Name");ok=true;}
        else if(key=="buff.description") {c.description=readDisplayText(id,"Buff.Description");ok=true;}
        else if(key=="buff.showstacks") ok=flag(c.stacks);
        else if(key=="buff.showduration") ok=flag(c.duration);
        else if(key=="buff.display") {c.owned=value=="owned";ok=c.owned || value=="active";}
        if(!ok) return invalidField(id,key+"="+value);
    }
    for(const auto& key:fields) {
        if(key.starts_with("statusbar.") && c.value.expression.empty()) return invalidField(id,"StatusBar.Value required");
        if(key.starts_with("statusnumber.") && c.digits.expression.empty()) return invalidField(id,"StatusNumber.Value required");
        if(key.starts_with("buff.") && c.icon.empty()) return invalidField(id,"Buff.Icon required");
    }
    return true;
}
bool track(const Skill& s) {
    auto uses=[](const ConfigFormula& f){return f.expression.usesTriggerCount();};
    if(s.status && (uses(s.status->value) || uses(s.status->digits) || uses(s.status->maximum))) return true;
    if(uses(s.conditionFormula) || uses(s.multiShotFormula)) return true;
    for(auto& item:s.stateFormulas) if(uses(item.second)) return true;
    for(auto& part:s.tooltipText) if(uses(part.number)) return true;
    for(auto& a:s.actions) if(uses(a.amountFormula) || uses(a.formula) || uses(a.signalFormula)) return true;
    return false;
}
}
