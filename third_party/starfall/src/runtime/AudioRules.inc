// Audio banks live across scenarios. Key by native entry, not by scenario ID.
// VocClass::Array actually holds handles whose first word points to the sound.
namespace AudioRules {
using Bank=std::map<const void*,AudioAudience>;
Bank sounds,voices;
void load(Bank& bank,const void* entry,const char* name,CCINIClass* ini) {
    if(!entry || !name || !*name || !ini) return;
    char buffer[64]{};
    ini->ReadString(name,"Audience","",buffer,sizeof(buffer));
    auto value=lower(trim(buffer));
    AudioAudience audience=AudioAudience::All;
    if(!value.empty() && !readAudience(value,audience))
        configLog(string(&bank==&sounds?"soundmd.ini":"evamd.ini")+" ["+name+"] Audience="+value+" (expected Self, Allies or All)");
    if(audience==AudioAudience::All) bank.erase(entry);
    else bank[entry]=audience;
}
AudioAudience lookup(const Bank& bank,int index) {
    if(bank.empty() || index<0) return AudioAudience::All;
    const void* entry=nullptr;
    if(&bank==&sounds) {
        if(index<VocClass::Array.Count) entry=VocClass::Array[index];
    } else if(index<VoxClass::Array.Count) entry=VoxClass::Array[index];
    auto it=bank.find(entry);
    return it==bank.end()?AudioAudience::All:it->second;
}
bool allowed(const Bank& bank,int index,HouseClass* owner,AudioAudience overrideValue=AudioAudience::Inherit) {
    auto audience=overrideValue==AudioAudience::Inherit?lookup(bank,index):overrideValue;
    return hearsAudio(audience,owner,HouseClass::CurrentPlayer);
}
void playAt(int index,const CoordStruct& at,HouseClass* owner,AudioAudience audience=AudioAudience::Inherit) {
    if(allowed(sounds,index,owner,audience)) VocClass::PlayAt(index,at);
}
void playVoice(int index,HouseClass* owner,AudioAudience audience=AudioAudience::Inherit) {
    if(allowed(voices,index,owner,audience)) VoxClass::PlayIndex(index);
}
}
