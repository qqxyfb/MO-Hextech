namespace SuperMessages {
std::map<SuperWeaponTypeClass*,PlayerMessage> messages;

bool field(const string& key) {
    return key=="starfall.message" || key=="starfall.message.allies" || key=="starfall.message.enemies";
}
void configure(SuperWeaponTypeClass* type,const ScriptFields& settings) {
    auto text=[&](const char* key) -> std::wstring {
        auto it=settings.find(key);
        if(it==settings.end() || it->second.empty()) return {};
        std::wstring value;
        if(!PlayerMessage::decode(it->second,value)) invalidField(type->ID,key);
        return value;
    };
    PlayerMessage lines{text("starfall.message"),text("starfall.message.allies"),text("starfall.message.enemies")};
    if(!lines.self.empty() || !lines.allies.empty() || !lines.enemies.empty())
        messages.emplace(type,std::move(lines));
}

// Presentation only. Each client reads its own relation at launch time.
void show(SuperClass* sw) {
    if(messages.empty() || !sw || !sw->Owner) return;
    auto it=messages.find(sw->Type);
    if(it==messages.end()) return;
    it->second.show(sw->Owner);
}
}
